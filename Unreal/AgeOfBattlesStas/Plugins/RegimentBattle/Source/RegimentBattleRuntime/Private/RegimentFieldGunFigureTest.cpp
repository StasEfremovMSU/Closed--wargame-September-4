#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentAncientFigures.h"
#include "RegimentBattlefieldEffects.h"
#include "RegimentFieldGunFigure.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "StaticMeshResources.h"

THIRD_PARTY_INCLUDES_START
#include "battle/MarchMission.h"
#include "battle/World.h"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFieldGunFigureTest,
    "RegimentBattle.Presentation.FieldGunFigure",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFieldGunFigureTest::RunTest(const FString&)
{
    using F = ERegimentAncientFeature;
    using P = ERegimentAncientPrimitive;
    const auto Cannon = BuildRegimentAncientPlatform(battle::BattlePlatform::FieldGun);
    TestEqual(TEXT("Two open wheels frame the carriage"), Cannon.Count(F::WheelRim), 2);
    TestEqual(TEXT("Spokes span both complete wheels"), Cannon.Count(F::WheelSpoke), 24);
    TestEqual(TEXT("Gunner and loader are modeled into the batch"), Cannon.Count(F::EngineCrew), 2);
    for (const auto& Crew : {Cannon, RegimentFieldGun::BuildLightGunCrew()})
    {
        for (const auto& Part : Crew.Parts)
        {
            if (Part.Feature != F::EngineCrew)
                continue;
            TestTrue(TEXT("Gunners have the infantry square face"), Part.Primitive == P::BeveledBlock &&
                Part.Transform.GetScale3D().Equals(FVector(30, 27, 30), .01));
            for (double Side : {-1., 1.})
            {
                const FVector Eye = Part.Transform.GetLocation() +
                    Part.Transform.GetRotation().RotateVector(FVector(16.15, Side * 5.6, 4.45));
                TestTrue(TEXT("Both gunner pupils are seated on the turned face"), Crew.Parts.ContainsByPredicate(
                    [&](const auto& Detail) { return Detail.Material == ERegimentAncientMaterial::Dark &&
                        Detail.Transform.GetLocation().Equals(Eye, .01); }));
            }
        }
    }
    TestTrue(TEXT("The carriage and crew fit their 3.8 m slot spacing"),
        Cannon.Bounds.GetSize().X < 380.0 && Cannon.Bounds.GetSize().Y < 380.0);
    const auto* Lip = Cannon.Parts.FindByPredicate([](const auto& Part) { return Part.Feature == F::MuzzleLip; });
    if (!TestNotNull(TEXT("The barrel has a leading muzzle ring"), Lip))
        return false;
    TestTrue(TEXT("The muzzle has a recessed opening"), Lip->Primitive == P::Ring);
    TestTrue(TEXT("The model and firing effect share the same muzzle endpoint"),
        Lip->Transform.TransformPosition(FVector(0, 0, .5)).Equals(RegimentFieldGun::MuzzleOffset(), .01));

    auto* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (!TestNotNull(TEXT("The cannon painting material is available"), Material))
        return false;
    int32 PaintSlot = INDEX_NONE;
    const auto* Mesh = MakeRegimentAncientMesh(*GetTransientPackage(), Cannon, Material, PaintSlot);
    if (!TestNotNull(TEXT("The cannon bakes into one instanced mesh"), Mesh))
        return false;
    if (!TestTrue(TEXT("Faction paint is retained and the mesh has an LOD"),
        Mesh->GetStaticMaterials().IsValidIndex(PaintSlot) && Mesh->GetRenderData() &&
        Mesh->GetRenderData()->LODResources.IsValidIndex(0)))
        return false;
    const auto& Sections = Mesh->GetRenderData()->LODResources[0].Sections;
    uint32 Triangles = 0;
    for (const auto& Section : Sections)
        Triangles += Section.NumTriangles;
    TestTrue(TEXT("Artillery stays in a compact mesh and material budget"),
        Triangles > 0 && Triangles <= 3500 && Sections.Num() <= 8);

    battle::World World;
    World.tick = 3;
    battle::UnitState Gun;
    Gun.id = {1};
    Gun.platform = battle::BattlePlatform::FieldGun;
    Gun.pose.yaw = battle::Pi / 2;
    World.units = {Gun};
    battle::BattleEvent Smoke;
    Smoke.kind = battle::EventKind::SmokeCreated;
    Smoke.source = Gun.id;
    World.events = {Smoke};
    FRegimentBattlefieldEffects Effects;
    TArray<FRegimentEffectSprite> Sprites;
    const FVector Root(120, -300, 18);
    const FRegimentEffectView View{Root + FVector(-600, 0, 120)};
    Effects.ObserveStep(World, Root, battle::MarchTerrain::OpenField, View.Location);
    Effects.Collect(World, Root, View, Sprites);
    if (!TestEqual(TEXT("A confirmed shot creates one cannon puff"), Sprites.Num(), 1))
        return false;
    TestTrue(TEXT("The cannon puff starts at the muzzle after yaw and translation"),
        Sprites[0].Center.Equals(RegimentFieldGun::MuzzleAt(Root, Gun.pose.yaw), .01));
    TestTrue(TEXT("The instanced recoil settles within half a second"),
        RegimentFieldGun::RecoilAt(0.0) > RegimentFieldGun::RecoilAt(3.0) &&
        RegimentFieldGun::RecoilAt(3.0) > 0.0 && RegimentFieldGun::RecoilAt(10.0) == 0.0);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFieldGunTrainTest,
    "RegimentBattle.Presentation.FieldGunTrain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFieldGunTrainTest::RunTest(const FString&)
{
    using F = ERegimentAncientFeature;
    using P = battle::BattlePlatform;
    using namespace RegimentFieldGun;
    TestTrue(TEXT("Napoleonic field guns receive a train"), HasTrain(P::FieldGun, TEXT("napoleonic")));
    TestFalse(TEXT("Ancient siege engines never receive an artillery train"), HasTrain(P::Catapult, TEXT("ancient")) ||
        HasTrain(P::Ballista, TEXT("ancient")));
    TestFalse(TEXT("Napoleonic infantry never receive an artillery train"), HasTrain(P::None, TEXT("napoleonic")));
    TestTrue(TEXT("Every gun in the authored single-rank battery has room for a train"),
        StagesTrainBehindSlot(0, 4, 4) && StagesTrainBehindSlot(3, 4, 4));
    TestTrue(TEXT("A legacy deeper battery stages trains only behind the last gun in each file"),
        !StagesTrainBehindSlot(0, 3, 4) && StagesTrainBehindSlot(1, 3, 4) && StagesTrainBehindSlot(3, 3, 4));

    const auto Limber = BuildTrainVehicle(ETrainVehicle::Limber);
    const auto Caisson = BuildTrainVehicle(ETrainVehicle::Caisson);
    if (!TestTrue(TEXT("Each vehicle has visible paired draft horses"), Limber.Count(F::Horse) == 2 && Caisson.Count(F::Horse) == 2))
        return false;
    TestEqual(TEXT("The limber has one pair of spoked wheels"), Limber.Count(F::WheelRim), 2);
    TestEqual(TEXT("The caisson has its own rear axle behind the front wheels"), Caisson.Count(F::WheelRim), 4);
    TestTrue(TEXT("The box-bodied caisson is longer than the limber"), Caisson.Bounds.GetSize().X > Limber.Bounds.GetSize().X + 80.0);

    const auto Gun = BuildRegimentAncientPlatform(P::FieldGun);
    const auto LightGun = BuildLightGun(false);
    const auto LimberedGun = BuildLightGun(true);
    TestEqual(TEXT("A deployed light gun has its firing crew"), LightGun.Count(F::EngineCrew), 2);
    TestEqual(TEXT("The limbered gun shows a paired draft team"), LimberedGun.Count(F::Horse), 2);
    TestEqual(TEXT("The limbered gun has wheels on both carriages"), LimberedGun.Count(F::WheelRim), 4);
    TestEqual(TEXT("Moving light guns do not show a second stationary crew"), LimberedGun.Count(F::EngineCrew), 0);
    const auto* LightLip = LightGun.Parts.FindByPredicate([](const auto& Part) { return Part.Feature == F::MuzzleLip; });
    const auto* HeavyLip = Gun.Parts.FindByPredicate([](const auto& Part) { return Part.Feature == F::MuzzleLip; });
    if (TestNotNull(TEXT("The light gun has its own muzzle ring"), LightLip) &&
        TestNotNull(TEXT("The heavy gun has its muzzle ring"), HeavyLip))
    {
        TestTrue(TEXT("The light piece has a narrower bore"), LightLip->Transform.GetScale3D().X < HeavyLip->Transform.GetScale3D().X);
        TestTrue(TEXT("The light piece uses the same shot origin"), LightLip->Transform.TransformPosition(
            FVector(0, 0, .5)).Equals(MuzzleOffset(), .01));
    }
    TestTrue(TEXT("The limbered piece fits the battery's width"), LimberedGun.Bounds.GetSize().Y < 280.0);
    TestTrue(TEXT("The gun carriage extends behind the limber"), LimberedGun.Bounds.Min.X < Limber.Bounds.Min.X - 175.0);
    const FVector Start(230, -90, 18);
    const FTransform GunPose(FRotator(0, 63, 0), Start);
    const auto LimberPose = TrainPose(ETrainVehicle::Limber, Start, GunPose.GetRotation());
    const auto CaissonPose = TrainPose(ETrainVehicle::Caisson, Start, GunPose.GetRotation());
    const auto LimberLocal = Limber.Bounds.TransformBy(LimberPose.GetRelativeTransform(GunPose));
    const auto CaissonLocal = Caisson.Bounds.TransformBy(CaissonPose.GetRelativeTransform(GunPose));
    TestTrue(TEXT("Horse teams stay clear of neighboring gun files"), LimberLocal.GetSize().Y < 280.0 &&
        CaissonLocal.GetSize().Y < 280.0);
    TestTrue(TEXT("The limber is clear of the gun even at full recoil"), LimberLocal.Max.X + 25.0 <
        Gun.Bounds.Min.X - MaxRecoilCm);
    TestTrue(TEXT("The caisson has its own space behind the limber"), CaissonLocal.Max.X + 25.0 < LimberLocal.Min.X);
    // Authored batteries have a 1.7 m body radius and one rank. Their command row is 3.7 m behind the guns.
    // Reserve another 85 cm for the post tolerance and the clearance around the officer and staff models.
    constexpr double RearCommandClearance = 455.0;
    for (const auto Vehicle : {ETrainVehicle::Limber, ETrainVehicle::Caisson})
    {
        const auto& Model = Vehicle == ETrainVehicle::Limber ? Limber : Caisson;
        auto Local = TrainPose(Vehicle, Start, GunPose.GetRotation()).GetRelativeTransform(GunPose);
        for (const double Pitch : {-20.0, 0.0, 20.0})
        {
            Local.SetRotation(FRotator(Pitch, 0, 0).Quaternion());
            TestTrue(TEXT("Wagon and horse geometry clears the rear command row on level or sloped ground"),
                Model.Bounds.TransformBy(Local).Max.X < -RearCommandClearance);
        }
    }
    TestTrue(TEXT("Both vehicles face the same way as the gun"), LimberPose.GetRotation().Equals(GunPose.GetRotation()) &&
        CaissonPose.GetRotation().Equals(GunPose.GetRotation()));
    const FVector Step(44, 93, 6);
    TestTrue(TEXT("The support train follows a moving battery without changing its offset"),
        TrainPose(ETrainVehicle::Caisson, Start + Step, GunPose.GetRotation()).GetTranslation().Equals(
            CaissonPose.GetTranslation() + Step, .01));

    for (const auto* Figure : {&Limber, &Caisson, &LimberedGun})
        for (const double Lane : {-39., 39.})
        {
            const auto* Neck = Figure->Parts.FindByPredicate([Lane](const auto& Piece)
            {
                return Piece.Feature == F::HorseNeck && FMath::IsNearlyEqual(Piece.Transform.GetLocation().Y, Lane);
            });
            const auto* Head = Figure->Parts.FindByPredicate([Lane](const auto& Piece)
            {
                return Piece.Feature == F::HorseHead && FMath::IsNearlyEqual(Piece.Transform.GetLocation().Y, Lane);
            });
            if (!TestNotNull(TEXT("Both draft horses have a neck"), Neck) ||
                !TestNotNull(TEXT("Both draft horses have a head"), Head))
                continue;

            const auto Shoulder = FVector(TrainHorseCenterCm + 36., Lane, 103.);
            const auto NeckBase = Neck->Transform.TransformPosition(FVector(0, 0, .5));
            const auto Poll = Neck->Transform.TransformPosition(FVector(0, 0, -.5));
            TestTrue(TEXT("The base of the neck overlaps the shoulder and leans forward towards the poll"),
                FVector::Dist(Shoulder, NeckBase) < 20. && Poll.X > NeckBase.X + 20. &&
                Poll.Z > NeckBase.Z + 40. && Poll.Z < NeckBase.Z + 66.);
            TestTrue(TEXT("The top of the neck sits inside the head where the two mesh shapes join"),
                Head->Transform.InverseTransformPosition(Poll).SizeSquared() < .16);
            TestTrue(TEXT("The draft neck is wider in the crest-to-throat direction than across the horse"),
                Neck->Transform.GetScale3D().X > Neck->Transform.GetScale3D().Y);
            for (const double Scale : {.72, 1.0})
            {
                // Supply wagons are reduced copies of the caisson and travel over graded ground.
                const FTransform Moving(FRotator(19., 63., 0.), Start + Step, FVector(Scale));
                const FVector MovingPoll = Moving.TransformPosition(Poll);
                TestTrue(TEXT("Moving and scaled teams keep the same neck-to-head overlap"),
                    Head->Transform.InverseTransformPosition(Moving.InverseTransformPosition(MovingPoll)).SizeSquared() < .16);
            }
        }

    auto* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    for (const auto* Figure : {&Limber, &Caisson, &LightGun, &LimberedGun})
    {
        int32 Paint = INDEX_NONE;
        const auto* Mesh = MakeRegimentAncientMesh(*GetTransientPackage(), *Figure, Material, Paint);
        if (!TestNotNull(TEXT("Each train vehicle bakes into one instanced mesh"), Mesh) ||
            !TestTrue(TEXT("The wagon retains a team paint section and its render data"),
                Mesh->GetStaticMaterials().IsValidIndex(Paint) && Mesh->GetRenderData() &&
                Mesh->GetRenderData()->LODResources.IsValidIndex(0)))
            continue;
        const auto& LodResources = Mesh->GetRenderData()->LODResources;
        TestEqual(TEXT("The train has near and far geometry"), LodResources.Num(), Figure == &LightGun ? 1 : 2);
        uint32 PreviousTriangles = 0;
        for (int32 LodIndex = 0; LodIndex < LodResources.Num(); ++LodIndex)
        {
            const auto& Sections = LodResources[LodIndex].Sections;
            uint32 Triangles = 0;
            for (const auto& Section : Sections)
                Triangles += Section.NumTriangles;
            TestTrue(TEXT("Close and distant wagon meshes respect their triangle and material budgets"),
                Triangles > 0 && Triangles <= (LodIndex == 0 ? 6000u : 3500u) && Sections.Num() <= 8);
            if (LodIndex > 0)
                TestTrue(TEXT("Distant geometry reduces the train triangle count"), Triangles < PreviousTriangles);
            PreviousTriangles = Triangles;
        }
    }
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFieldGunTransitionsTest,
    "RegimentBattle.Presentation.FieldGunTransitions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFieldGunTransitionsTest::RunTest(const FString&)
{
    using namespace RegimentFieldGun;
    using F = ERegimentAncientFeature;
    const double Started = AdvanceCoupling(0., true, 1.);
    const double Towed = AdvanceCoupling(Started, true, 20.);
    const double Unhooking = AdvanceCoupling(Towed, false, 8.);
    TestTrue(TEXT("The first movement tick starts a gradual hookup"), Started > 0 && Started < .15);
    TestTrue(TEXT("A sustained move couples the limber"), Towed == 1.0);
    TestTrue(TEXT("Stopping gradually unhooks the carriage"), Unhooking < Towed && Unhooking > 0.);
    TestEqual(TEXT("The gun is aimed again before it may fire"), AdvanceCoupling(Towed, false, 41.), 0.);
    TestTrue(TEXT("The limber starts behind the firing position"), LimberPose(0.).GetTranslation().X < -750.0);
    TestTrue(TEXT("The limber closes on the carriage"), LimberPose(1.).GetTranslation().IsNearlyZero());
    TestTrue(TEXT("The completed tow reverses the carriage into the hitch"), CarriagePose(1.).
        TransformPosition(FVector(-164, 0, 8)).Equals(FVector(-89, 0, 47), 18.0));
    TestTrue(TEXT("Deployment restores the original shot origin"), CarriagePose(0.).Equals(FTransform::Identity));

    const auto Wheel = BuildWreckPart(EWreckPart::LeftWheel);
    const auto Barrel = BuildWreckPart(EWreckPart::Barrel);
    TestTrue(TEXT("The loose wheel is baked independently"), Wheel.Count(F::WheelRim) == 1 &&
        Wheel.Count(F::MuzzleLip) == 0);
    TestTrue(TEXT("The detached barrel retains its bore"), Barrel.Count(F::MuzzleLip) == 1 &&
        Barrel.Count(F::WheelRim) == 0);
    const auto Left = WreckPose(EWreckPart::LeftWheel, WreckSettleTicks, 1.);
    const auto Right = WreckPose(EWreckPart::RightWheel, WreckSettleTicks, 1.);
    TestTrue(TEXT("Loose wheels settle on separate sides"), Left.GetTranslation().Y < -95.0 &&
        Right.GetTranslation().Y > 95.0);
    TestTrue(TEXT("Detached barrel changes orientation and location"), !WreckPose(EWreckPart::Barrel, 0., 1.).
        Equals(WreckPose(EWreckPart::Barrel, WreckSettleTicks, 1.), .1));
    TestTrue(TEXT("Wreck pieces stop changing and persist"), Left.Equals(WreckPose(EWreckPart::LeftWheel, 1000., 1.)));
    return !HasAnyErrors();
}
#endif
