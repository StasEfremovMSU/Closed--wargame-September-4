#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/SkeletalMesh.h"
#include "RegimentAncientFigures.h"
#include "RegimentBattlePlayback.h"
#include "RegimentEraCatalog.h"
#include "RegimentFallenPresentation.h"
#include "RegimentFieldGunFigure.h"
#include "RegimentFigureAppearance.h"
#include "RegimentFigureEquipment.h"
#include "RegimentFigureIdle.h"
#include "RegimentFigureRig.h"
#include "Rendering/SkeletalMeshRenderData.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFigureMeleeReactionTest, "RegimentBattle.Graphics.PersonalCombatReactions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFigureMeleeReactionTest::RunTest(const FString&)
{
    using A = ERegimentFigureAnchor;
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Captain.Mercenary_Captain"));
    if (!TestNotNull(TEXT("The captain's skeleton loads"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    if (!TestTrue(TEXT("The captain has a working rig"), Rig.IsValid()))
        return false;
    TArray<FTransform> Local;
    FRegimentFigureAnchors Guard, Deflected, DeflectedOtherSide, Standing, Settling, Staggered;
    FRegimentFigureMotion Motion;
    Motion.bParrying = true;
    Rig.Evaluate(Motion, Local, &Guard);
    Motion.GuardRecoil = FVector(-.8, .6, 0.);
    Rig.Evaluate(Motion, Local, &Deflected);
    Motion.GuardRecoil.Y = -.6;
    Rig.Evaluate(Motion, Local, &DeflectedOtherSide);
    TestFalse(TEXT("A contact deflects the raised left arm"),
        Guard.At(A::LeftHand).Equals(Deflected.At(A::LeftHand), .01));
    TestFalse(TEXT("The attached shield follows the direction of contact"),
        Rig.LeftShieldDelta(Deflected).Equals(Rig.LeftShieldDelta(DeflectedOtherSide), .01));
    Motion = {};
    Rig.Evaluate(Motion, Local, &Standing);
    Motion.GuardRecoil = FVector(-.03, .02, 0.);
    Rig.Evaluate(Motion, Local, &Settling);
    const FVector StandingHand = Standing.At(A::LeftHand).GetLocation();
    TestTrue(TEXT("A fading deflection brings the arm back toward rest before the envelope ends"),
        FVector::Dist(StandingHand, Settling.At(A::LeftHand).GetLocation()) <
            .25 * FVector::Dist(StandingHand, Deflected.At(A::LeftHand).GetLocation()));
    Motion = {};
    Motion.StaggerRecoil = FVector(-.8, .6, 0.);
    Rig.Evaluate(Motion, Local, &Staggered);
    TestFalse(TEXT("A stagger throws the torso off balance"),
        Standing.At(A::Torso).Equals(Staggered.At(A::Torso), .01));
    TestFalse(TEXT("The stagger moves the weapon arm as well as the torso"),
        Standing.At(A::RightHand).Equals(Staggered.At(A::RightHand), .01));
    for (const A Foot : {A::LeftFoot, A::RightFoot})
        TestTrue(TEXT("A grounded stagger leaves both feet planted"), Standing.At(Foot).Equals(Staggered.At(Foot), .001));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentStandingFigureTest, "RegimentBattle.Graphics.StandingFigureMotion",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentStandingFigureTest::RunTest(const FString&)
{
    const FString Folder = TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/");
    for (const TCHAR* Name : {TEXT("Mercenary_Swordsman"), TEXT("Mercenary_Archer"), TEXT("Mercenary_Captain")})
    {
        const auto* Mesh = LoadObject<USkeletalMesh>(nullptr, *(Folder + Name + TEXT(".") + Name));
        if (!TestNotNull(Name, Mesh))
            return false;
        const auto& Skeleton = Mesh->GetRefSkeleton();
        const FRegimentFigureRig Rig(Skeleton);
        if (!TestTrue(TEXT("The figure has a working rig"), Rig.IsValid()))
            return false;
        const auto ComponentPose = [&](const TArray<FTransform>& Pose, const TCHAR* Bone)
        {
            FTransform Result = FTransform::Identity;
            for (int32 Index = Skeleton.FindBoneIndex(Bone); Index != INDEX_NONE; Index = Skeleton.GetParentIndex(Index))
                Result *= Pose[Index];
            return Result;
        };
        FRegimentFigureMotion Motion;
        Motion.bArcher = FStringView(Name) == TEXT("Mercenary_Archer");
        TArray<FTransform> Rest, Breathing;
        FRegimentFigureAnchors RestAttachments, BreathingAttachments;
        const auto RestGrip = Rig.Evaluate(Motion, Rest, &RestAttachments);
        const auto Sample = RegimentIdle::Sample(1.0, RegimentInitialStridePhase(17), 1.0);
        Motion.IdleSway = Sample.Sway;
        Motion.IdleBreath = Sample.Breath;
        const auto BreathingGrip = Rig.Evaluate(Motion, Breathing, &BreathingAttachments);
        for (const TCHAR* Foot : {TEXT("foot_L"), TEXT("foot_R")})
            TestTrue(TEXT("Idle keeps the boot planted"), ComponentPose(Rest, Foot).Equals(ComponentPose(Breathing, Foot), .001));
        TestFalse(TEXT("The torso and its armor move while standing"),
            RestAttachments.At(ERegimentFigureAnchor::Torso).Equals(BreathingAttachments.At(ERegimentFigureAnchor::Torso), .001));
        TestFalse(TEXT("A carried weapon follows the moving grip"), RestGrip.Equals(BreathingGrip, .01));

        using A = ERegimentFigureAnchor;
        Motion.GaitWeight = .65f;
        Motion.StridePhase = .75f;
        const auto Grip = Rig.Evaluate(Motion, Breathing, &BreathingAttachments);
        const auto VerifyAnchor = [&](A Anchor, const TCHAR* Bone)
        {
            const auto Bind = ComponentPose(Skeleton.GetRefBonePose(), Bone);
            const auto Attached = Bind * BreathingAttachments.At(Anchor);
            TestTrue(Bone, Attached.Equals(ComponentPose(Breathing, Bone), .001));
            return Attached.GetLocation();
        };
        const FVector LeftHand = VerifyAnchor(A::LeftHand, TEXT("hand_L"));
        const FVector RightHand = VerifyAnchor(A::RightHand, TEXT("hand_R"));
        VerifyAnchor(A::LeftFoot, TEXT("foot_L"));
        VerifyAnchor(A::RightFoot, TEXT("foot_R"));
        TestTrue(TEXT("The carried prop starts at the animated hand anchor"),
            Grip.GetLocation().Equals(Motion.bArcher ? LeftHand : RightHand, .001));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOrcChiefAxeGripTest, "RegimentBattle.Graphics.OrcChiefAxeGrips",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOrcChiefAxeGripTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Captain.Mercenary_Captain"));
    if (!TestNotNull(TEXT("The chief's rig loads"), Mesh))
        return false;
    const auto& Skeleton = Mesh->GetRefSkeleton();
    const FRegimentFigureRig Rig(Skeleton);
    if (!TestTrue(TEXT("The chief's rig is valid"), Rig.IsValid()))
        return false;
    FRegimentFigureMotion Motion;
    Motion.bOrcGait = true;
    Motion.StrikeWeapon = ERegimentStrikeWeapon::Blade;
    TArray<FTransform> Pose;
    FRegimentFigureAnchors Anchors;
    for (const float Phase : {0.f, .2f, .5f, .8f})
    {
        Motion.GaitWeight = Phase;
        Motion.StridePhase = 4.f * Phase;
        Motion.AttackPhase = Phase;
        const auto Right = Rig.Evaluate(Motion, Pose, &Anchors);
        const auto Left = Rig.LeftAxeGrip(Anchors);
        FTransform Palm = FTransform::Identity;
        for (int32 Bone = Skeleton.FindBoneIndex(TEXT("hand_L")); Bone != INDEX_NONE;
            Bone = Skeleton.GetParentIndex(Bone))
            Palm *= Pose[Bone];
        TestTrue(TEXT("The offhand axe follows the animated left palm"), Left.GetLocation().Equals(Palm.GetLocation(), .01));
        TestFalse(TEXT("The axes stay in separate hands"), Left.GetLocation().Equals(Right.GetLocation(), 5.));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBerserkerAxePoseTest, "RegimentBattle.Graphics.BerserkerAxePose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBerserkerAxePoseTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Swordsman.Mercenary_Swordsman"));
    if (!TestNotNull(TEXT("The berserker's rig loads"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    if (!TestTrue(TEXT("The berserker's rig is valid"), Rig.IsValid()))
        return false;
    using A = ERegimentFigureAnchor;
    FRegimentFigureMotion Motion;
    Motion.bDualAxes = true;
    FRegimentFigureAnchors Anchors;
    TArray<FTransform> Bones;
    const auto Sample = [&](float Phase)
    {
        Motion.AttackPhase = Phase;
        const auto Right = Rig.Evaluate(Motion, Bones, &Anchors);
        return TPair<FTransform, FTransform>(Right, Rig.LeftAxeGrip(Anchors, Motion));
    };
    const auto Rest = Sample(0.f);
    const auto RestTorso = Anchors.At(A::Torso);
    TestTrue(TEXT("The cutting edges point in the same forward direction at rest"),
        Rest.Key.GetRotation().GetAxisY().Equals(Rest.Value.GetRotation().GetAxisY(), .01) &&
        (Rest.Key.GetRotation().GetAxisY() | Rig.GetMeshForward()) > .7);
    const auto RightContact = Sample(.50f);
    const auto RightTorso = Anchors.At(A::Torso);
    const auto LeftContact = Sample(.70f);
    const auto Front = [&](const FTransform& Grip) { return Grip.GetLocation() | Rig.GetMeshForward(); };
    TestTrue(TEXT("Right axe extends first"), Front(RightContact.Key) > Front(RightContact.Value) + 10.);
    TestTrue(TEXT("Left axe extends on the second contact"), Front(LeftContact.Value) > Front(LeftContact.Key) + 10.);
    TestFalse(TEXT("Torso rotates through the two strikes"), RightTorso.GetRotation().Equals(Anchors.At(A::Torso).GetRotation(), .04));
    const auto Recovery = Sample(1.f);
    TestTrue(TEXT("Both hands recover to the carry pose"), Recovery.Key.Equals(Rest.Key, .05) &&
        Recovery.Value.Equals(Rest.Value, .05) && Anchors.At(A::Torso).Equals(RestTorso, .05));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentStandingInstanceTest, "RegimentBattle.Graphics.StandingFigureInstances",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentStandingInstanceTest::RunTest(const FString&)
{
    const float Phase = RegimentInitialStridePhase(17);
    const double Rest = RegimentIdle::BreathAt(0., Phase);
    const double Later = RegimentIdle::BreathAt(1.6, Phase);
    TestFalse(TEXT("A distant figure still breathes over simulation time"), FMath::IsNearlyEqual(Rest, Later, .01));
    TestFalse(TEXT("Neighbors carry distinct phases"),
        FMath::IsNearlyEqual(Rest, RegimentIdle::BreathAt(0., RegimentInitialStridePhase(18)), .001));
    FRegimentBattlePlayback Playback;
    uint64 AnimationTick = 0;
    const auto SampleAfter = [&](double DeltaSeconds)
    {
        Playback.AddTime(DeltaSeconds);
        while (Playback.TakeStep())
            ++AnimationTick;
        return RegimentIdle::BreathAt(double(AnimationTick) * FRegimentBattlePlayback::StepSeconds, Phase);
    };
    const double Playing = SampleAfter(.22);
    Playback.SetPaused(true);
    TestEqual(TEXT("Render refreshes during a paused battle hold the sampled idle pose"), SampleAfter(1.0), Playing);
    Playback.SetPaused(false);
    TestFalse(TEXT("Resuming play advances the same sample clock"), FMath::IsNearlyEqual(SampleAfter(.53), Playing, .01));
    TestEqual(TEXT("Consecutive proxy frames reuse the last sampled tick"), RegimentIdle::ProxyTick(501), RegimentIdle::ProxyTick(502));
    TestTrue(TEXT("An attacking figure can suppress the idle overlay"),
        RegimentIdle::Sample(.9, Phase, 0.).Sway == 0. && RegimentIdle::Sample(.9, Phase, 0.).Breath == 0.);
    const FTransform Ground(FRotator(0, 37, 0), FVector(600, -210, 45));
    const auto AtRest = RegimentStandingFigurePose(Ground, Rest, .018);
    const auto AtLater = RegimentStandingFigurePose(Ground, Later, .018);
    const FVector Boot(3, -17, 0);
    const FVector Shoulder(12, 4, 120);
    TestTrue(TEXT("The scale pulse leaves the contact plane fixed and moves higher clothing"),
        AtRest.TransformPosition(Boot).Equals(AtLater.TransformPosition(Boot), .001) &&
        !AtRest.TransformPosition(Shoulder).Equals(AtLater.TransformPosition(Shoulder), .1));

    using F = ERegimentAncientFeature;
    using P = battle::BattlePlatform;
    for (const auto Platform : {P::Catapult, P::Ballista, P::FieldGun, P::ScythedChariot})
    {
        const auto Model = BuildRegimentAncientPlatform(Platform);
        const auto Crew = RegimentPlatformSection(Model, true);
        const auto Frame = RegimentPlatformSection(Model, false);
        TestTrue(TEXT("All crew figures and their equipment are carried in the moving section"),
            Crew.Count(F::EngineCrew) > 0 && Crew.Parts.Num() > Crew.Count(F::EngineCrew));
        TestTrue(TEXT("No geometry is lost while the engine remains still"),
            Crew.Parts.Num() + Frame.Parts.Num() == Model.Parts.Num() && Frame.Count(F::EngineCrew) == 0);
        if (Platform == P::ScythedChariot)
            TestTrue(TEXT("The chariot team moves independently from the wheels"),
                Crew.Count(F::Horse) == 4 && Frame.Count(F::WheelRim) == 2 && Crew.Count(F::WheelRim) == 0);
    }
    const auto LightCrew = RegimentFieldGun::BuildLightGunCrew();
    const auto LightGun = RegimentFieldGun::BuildLightGunCarriage();
    TestTrue(TEXT("The light gun retains its own independent two-man crew"),
        LightCrew.Count(F::EngineCrew) == 2 && LightGun.Count(F::EngineCrew) == 0);
    for (const auto Vehicle : {RegimentFieldGun::ETrainVehicle::Limber, RegimentFieldGun::ETrainVehicle::Caisson})
    {
        const auto Model = RegimentFieldGun::BuildTrainVehicle(Vehicle);
        const auto Team = RegimentPlatformSection(Model, true);
        const auto Wagon = RegimentPlatformSection(Model, false);
        TestTrue(TEXT("Two draft horses and their harnesses move apart from the wagon"),
            Team.Count(F::Horse) == 2 && Team.Count(F::HorseHead) == 2 && Team.Count(F::WheelRim) == 0 &&
            Wagon.Count(F::Horse) == 0 && Wagon.Count(F::WheelRim) >= 2);
    }
    const auto StretchesFromGround = [&](double Height, double Amplitude)
    {
        const auto First = RegimentStandingFigurePose(Ground, Rest, Amplitude);
        const auto Second = RegimentStandingFigurePose(Ground, Later, Amplitude);
        return First.TransformPosition(Boot).Equals(Second.TransformPosition(Boot), .001) &&
            FVector::Dist(First.TransformPosition(FVector(0, 0, Height)),
                          Second.TransformPosition(FVector(0, 0, Height))) > .03;
    };
    for (const auto Platform : {P::IndianElephant, P::AfricanElephant})
    {
        const auto Model = BuildRegimentAncientPlatform(Platform);
        TestTrue(TEXT("A war elephant moves with its howdah and crew above fixed ground contact"),
            Model.Count(F::Driver) == 1 && Model.Count(F::TowerCrew) == 2 && StretchesFromGround(Model.Bounds.Max.Z, .016));
    }
    using S = ERegimentHistoricalFigure;
    for (const auto Crawler : {S::GraveZombieCrawler, S::GravePlagueZombieCrawler})
    {
        const auto Near = RegimentHistoricalDressSegment(BuildRegimentHistoricalDress(Crawler), ERegimentFigureAnchor::Torso);
        const auto Far = BuildRegimentHistoricalProxy(Crawler);
        TestTrue(TEXT("Both crawling undead poses breathe above the ground at either detail level"),
            !Near.Parts.IsEmpty() && !Far.Parts.IsEmpty() && StretchesFromGround(Near.Bounds.Max.Z, .035) &&
            StretchesFromGround(Far.Bounds.Max.Z, .035));
    }
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Captain.Mercenary_Captain"));
    if (!TestNotNull(TEXT("Mounted rider uses the captain rig"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    struct FMountCase
    {
        S Style;
        bool bFlying;
        bool bGeneratedMount;
        const TCHAR* Name;
    };
    constexpr FMountCase MountCases[] = {
        {S::MedievalKnight, false, false, TEXT("medieval knight with a stock near mount")},
        {S::LivonianKnight, false, true, TEXT("Livonian knight with a fitted near mount")},
        {S::ElfRider, false, true, TEXT("grounded Pegasus with a lancer")},
        {S::ElfRider, true, true, TEXT("airborne Pegasus with a lancer")},
        {S::ElfBowRider, false, true, TEXT("grounded Pegasus with an archer")},
        {S::ElfBowRider, true, true, TEXT("airborne Pegasus with an archer")}
    };
    for (const auto& Entry : MountCases)
    {
        const auto Mount = BuildRegimentHistoricalMount(Entry.Style, Entry.bFlying);
        const auto Proxy = BuildRegimentHistoricalProxy(Entry.Style, ERegimentSarissaRank::None, Entry.bFlying);
        TestEqual(FString::Printf(TEXT("Expected near mount type for %s"), Entry.Name), !Mount.Parts.IsEmpty(), Entry.bGeneratedMount);
        TestTrue(FString::Printf(TEXT("Distant pose moves for %s"), Entry.Name),
            !Proxy.Parts.IsEmpty() && StretchesFromGround(Proxy.Bounds.Max.Z, .012));
        if (!Entry.bGeneratedMount)
            TestEqual(TEXT("The baked proxy still contains a fallback horse"), Proxy.Count(F::Horse), 1);
        const FTransform First = RegimentStandingFigurePose(Ground, Rest, .027);
        const FTransform Second = RegimentStandingFigurePose(Ground, Later, .027);
        const FVector Seat = RegimentHistoricalRiderTack(Entry.Style).Seat;
        const FVector RiderShift = Rig.SeatMountedRider(Second, Ground, Seat) - Rig.SeatMountedRider(First, Ground, Seat);
        TestTrue(FString::Printf(TEXT("Mounted idle keeps the rider seated and hooves fixed for %s"), Entry.Name),
            RiderShift.Equals(Second.TransformPosition(Seat) - First.TransformPosition(Seat), .001) &&
            !RiderShift.IsNearlyZero(.03) && First.TransformPosition(Boot).Equals(Second.TransformPosition(Boot), .001));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFigureRigTest, "RegimentBattle.Figures",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFigureRigTest::RunTest(const FString& Parameters)
{
    const FString Folder = TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/");
    for (const TCHAR* Name : { TEXT("Mercenary_Swordsman"), TEXT("Mercenary_Archer"), TEXT("Mercenary_Captain") })
    {
        const auto* Mesh = LoadObject<USkeletalMesh>(nullptr, *(Folder + Name + TEXT(".") + Name));
        if (!TestNotNull(Name, Mesh))
            return false;
        const auto& Skeleton = Mesh->GetRefSkeleton();
        const FRegimentFigureRig Rig(Skeleton);
        if (!TestTrue(TEXT("LOWPO character has all driven bones"), Rig.IsValid()))
            return false;

        const FQuat MeshYaw(FVector::UpVector, -Rig.GetMeshForwardYaw());
        TestTrue(TEXT("Mesh forward is corrected to engine X"),
            MeshYaw.RotateVector(Rig.GetMeshForward()).Equals(FVector::ForwardVector, 0.01));
        const bool bArcher = FStringView(Name) == TEXT("Mercenary_Archer");
        TArray<FTransform> Idle;
        TArray<FTransform> Walking;
        TArray<FTransform> Attacking;
        const FTransform IdleGrip = Rig.Evaluate({ 0.f, 0.f, 0.f, bArcher }, Idle);
        Rig.Evaluate({ HALF_PI, 1.f, 0.f, bArcher }, Walking);
        const FTransform AttackGrip = Rig.Evaluate({ 0.f, 0.f, 0.55f, bArcher }, Attacking);
        if (bArcher)
        {
            FRegimentFigureMotion Ancient{0.f, 0.f, .55f, true};
            Ancient.bAncientBow = true;
            const auto Bow = Rig.Evaluate(Ancient, Attacking);
            int32 Bone = Skeleton.FindBoneIndex(TEXT("hand_L"));
            FTransform Hand = Attacking[Bone];
            while ((Bone = Skeleton.GetParentIndex(Bone)) != INDEX_NONE)
                Hand *= Attacking[Bone];
            const double Scale = Bow.GetScale3D().Z / IdleGrip.GetScale3D().Z;
            TestTrue(TEXT("An ancient bow is enlarged around the actual left-hand grip"),
                Scale >= 1.5 && Scale <= 2. && Bow.GetLocation().Equals(Hand.GetLocation(), .01));
            TestTrue(TEXT("The ancient bow string faces back toward the archer"),
                FVector::DotProduct(Bow.GetRotation().GetAxisX(), Rig.GetMeshForward()) > .95);
        }
        const int32 Arm = Skeleton.FindBoneIndex(TEXT("upper_arm_R"));
        const int32 Leg = Skeleton.FindBoneIndex(TEXT("thigh_L"));
        TestFalse(TEXT("Idle lowers the arms from rest pose"), Idle[Arm].Equals(Skeleton.GetRefBonePose()[Arm]));
        TestFalse(TEXT("Movement drives the legs"), Walking[Leg].Equals(Idle[Leg]));
        TestFalse(TEXT("Attack animates the weapon grip"), AttackGrip.Equals(IdleGrip, 0.1));
        TestFalse(TEXT("Attack changes the arm pose"), Attacking[Arm].Equals(Idle[Arm]));

        const int32 Pelvis = Skeleton.FindBoneIndex(TEXT("spine"));
        if (!TestTrue(TEXT("The character mesh has a pelvis bone"), Pelvis != INDEX_NONE))
            continue;
        FTransform PelvisPose = Skeleton.GetRefBonePose()[Pelvis];
        for (int32 Parent = Skeleton.GetParentIndex(Pelvis); Parent != INDEX_NONE; Parent = Skeleton.GetParentIndex(Parent))
            PelvisPose *= Skeleton.GetRefBonePose()[Parent];
        const FTransform Horse(FRotator(0, 48, 0), FVector(130, 260, 9), FVector(.93));
        FTransform Rider(FRotator(14, 48, -8), FVector::ZeroVector, FVector(1.12));
        Rider.SetTranslation(Rig.SeatMountedRider(Horse, Rider, 140.0));
        const FVector SeatedPelvis = Rider.TransformPosition(PelvisPose.GetTranslation());
        TestTrue(TEXT("The rider's hips stay in the saddle when the figure leans"),
            SeatedPelvis.Equals(Horse.TransformPosition(FVector(0, 0, 140)), .01));

        const int32 StockHead = Skeleton.FindBoneIndex(TEXT("spine_006"));
        if (!TestTrue(TEXT("Every dressed body mesh has a separately hideable stock head"), Rig.HasStockHead()))
            return false;
        const auto* Render = Mesh->GetResourceForRendering();
        if (TestTrue(TEXT("The dressed body has render geometry"), Render && Render->LODRenderData.Num() > 0))
        {
            const auto& Lod = Render->LODRenderData[0];
            const auto& Positions = Lod.StaticVertexBuffers.PositionVertexBuffer;
            const auto* Weights = Lod.GetSkinWeightVertexBuffer();
            float Ground = TNumericLimits<float>::Max();
            float Crown = -Ground;
            for (uint32 Vertex = 0; Vertex < Positions.GetNumVertices(); ++Vertex)
            {
                const float Z = Positions.VertexPosition(Vertex).Z;
                Ground = FMath::Min(Ground, Z);
                Crown = FMath::Max(Crown, Z);
            }
            const float HeadStart = FMath::Lerp(Ground, Crown, .88f);
            const auto ComponentPose = [&Skeleton](TConstArrayView<FTransform> Bones)
            {
                TArray<FTransform> Component;
                Component.Reserve(Bones.Num());
                for (int32 Bone = 0; Bone < Bones.Num(); ++Bone)
                {
                    const int32 Parent = Skeleton.GetParentIndex(Bone);
                    Component.Add(Parent == INDEX_NONE ? Bones[Bone] : Bones[Bone] * Component[Parent]);
                }
                return Component;
            };
            const auto Bind = ComponentPose(Skeleton.GetRefBonePose());
            using FPosedMatrices = TArray<FMatrix>;
            const TPair<float, bool> Poses[] = {{0.f, false}, {.55f, false}, {0.f, true}};
            constexpr int32 MotionCount = 2 * UE_ARRAY_COUNT(Poses);
            TArray<FPosedMatrices, TInlineAllocator<MotionCount>> MotionSkin;
            TArray<FVector, TInlineAllocator<MotionCount>> HeadPivots;
            for (const bool bMounted : {false, true})
                for (const auto& [Phase, bParrying] : Poses)
                {
                    TArray<FTransform> Local;
                    FRegimentFigureMotion Motion;
                    Motion.bMounted = bMounted;
                    Motion.bParrying = bParrying;
                    Motion.bArcher = bArcher;
                    Motion.AttackPhase = Phase;
                    Motion.bHideStockHead = true;
                    Rig.Evaluate(Motion, Local);
                    const auto Posed = ComponentPose(Local);
                    HeadPivots.Add(Posed[StockHead].GetLocation());
                    auto& Matrices = MotionSkin.AddDefaulted_GetRef();
                    for (int32 Bone = 0; Bone < Posed.Num(); ++Bone)
                        Matrices.Add(Bind[Bone].ToInverseMatrixWithScale() * Posed[Bone].ToMatrixWithScale());
                }
            uint32 HeadVertices = 0;
            double Residual = 0.0;
            for (const auto& Section : Lod.RenderSections)
                for (uint32 Vertex = Section.BaseVertexIndex; Vertex < Section.BaseVertexIndex + Section.NumVertices; ++Vertex)
                {
                    const FVector Position(Positions.VertexPosition(Vertex));
                    if (Position.Z < HeadStart)
                        continue;
                    ++HeadVertices;
                    FVector Posed[MotionCount]{};
                    double TotalWeight = 0.0;
                    for (uint32 Influence = 0; Influence < Weights->GetMaxBoneInfluences(); ++Influence)
                    {
                        const auto Weight = Weights->GetBoneWeight(Vertex, Influence);
                        if (!Weight)
                            continue;
                        const int32 Bone = Section.BoneMap[Weights->GetBoneIndex(Vertex, Influence)];
                        TotalWeight += Weight;
                        for (int32 State = 0; State < MotionSkin.Num(); ++State)
                            Posed[State] += FVector(MotionSkin[State][Bone].TransformPosition(Position)) * Weight;
                    }
                    if (TotalWeight > 0.0)
                        for (int32 State = 0; State < MotionSkin.Num(); ++State)
                            Residual = FMath::Max(Residual, FVector::Distance(Posed[State] / TotalWeight, HeadPivots[State]));
                }
            TestTrue(FString::Printf(TEXT("%s has weighted head geometry to replace"), Name), HeadVertices > 0);
            TestTrue(FString::Printf(TEXT("%s stock crown collapses within 3 cm throughout combat poses (%.2f cm)"),
                Name, Residual), Residual < 3.0);
        }
        FRegimentFigureAnchors Stock, Replacement;
        TArray<FTransform> Visible, Hidden;
        Rig.Evaluate({}, Visible, &Stock);
        FRegimentFigureMotion Costume;
        Costume.bHideStockHead = true;
        Rig.Evaluate(Costume, Hidden, &Replacement);
        if (Visible.IsValidIndex(StockHead) && Hidden.IsValidIndex(StockHead))
        {
            TestFalse(TEXT("The stock cap remains on an unmodified figure"), Visible[StockHead].GetScale3D().IsNearlyZero());
            TestTrue(TEXT("An authored costume removes the stock cap after sampling its attachment"),
                Hidden[StockHead].GetScale3D().IsNearlyZero() &&
                Replacement.At(ERegimentFigureAnchor::Head).Equals(Stock.At(ERegimentFigureAnchor::Head), .001));
            TestTrue(TEXT("The remaining body keeps its original pose"), Hidden[Arm].Equals(Visible[Arm]));
        }

        for (const FRotator& Lean : {FRotator::ZeroRotator, FRotator(7, 0, -11)})
        {
            Rider.SetRotation(Horse.GetRotation() * Lean.Quaternion() * MeshYaw);
            Rider.SetTranslation(Rig.SeatMountedRider(Horse, Rider, FVector(-5, 0, 140)));
            const auto Boots = Rig.MountedBoots(Horse, Rider, FVector(11, 29, 110));
            FRegimentFigureMotion Mounted;
            Mounted.bMounted = true;
            Mounted.MountedBoots = Boots;
            Mounted.bCourier = true;
            TArray<FTransform> MountedPose;
            Rig.Evaluate(Mounted, MountedPose);
            for (int32 Side : {-1, 1})
            {
                const int32 Foot = Skeleton.FindBoneIndex(Side < 0 ? TEXT("foot_L") : TEXT("foot_R"));
                FTransform BootPose = MountedPose[Foot];
                for (int32 Parent = Skeleton.GetParentIndex(Foot); Parent != INDEX_NONE;
                     Parent = Skeleton.GetParentIndex(Parent))
                    BootPose *= MountedPose[Parent];
                TestTrue(FString::Printf(TEXT("%s boot %d meets the stirrup at lean %g"), Name, Side, Lean.Roll),
                    Rider.TransformPosition(BootPose.GetTranslation()).Equals(
                        Horse.TransformPosition(FVector(11, Side * 29, 110)), .2));
            }
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDressPoseTest, "RegimentBattle.Graphics.HistoricalDressPose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDressPoseTest::RunTest(const FString&)
{
    const FQuat Lean = FRotator(14, 51, -8).Quaternion();
    const FQuat MeshYaw(FVector::UpVector, HALF_PI);
    const FVector Feet(807, 190, 35);
    const FTransform Figure(Lean * MeshYaw.Inverse(), Feet + Lean.RotateVector(FVector(0, 0, 4)), FVector(1.1));
    const auto Dress = RegimentHistoricalDressPose(Figure, HALF_PI, 4.0, 198.0);
    TestTrue(TEXT("The clothing uses the same ground pivot after translation and lean"), Dress.GetTranslation().Equals(Feet));
    TestTrue(TEXT("A tall officer's headwear and armor inherit both the lean and stature"),
        Dress.TransformPosition(FVector(-5, 8, 153)).Equals(Feet + Lean.RotateVector(FVector(-6, 9.6, 183.6)), .01) &&
        Dress.TransformPosition(FVector(0, 0, 107)).Equals(Feet + Lean.RotateVector(FVector(0, 0, 128.4)), .01));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFigureAppearanceTest, "RegimentBattle.Graphics.FigureAppearance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFigureAppearanceTest::RunTest(const FString& Parameters)
{
    for (uint64 First : {1ull, 2501ull})
    {
        TSet<FColor> SkinTones;
        TSet<FColor> Coats;
        TSet<FColor> Points;
        float LightestSkin = 0.f;
        float DarkestSkin = 1.f;
        float MinCloth = 1.f;
        float MaxCloth = 1.f;
        float MinLeather = 1.f;
        float MaxLeather = 1.f;
        for (uint64 Id = First; Id < First + 80; ++Id)
        {
            const auto Look = RegimentFigureAppearance(Id);
            const auto Same = RegimentFigureAppearance(Id);
            TestEqual(TEXT("Skin color is stable by unit ID"), Look.Skin, Same.Skin);
            TestEqual(TEXT("Horse coat is stable by unit ID"), Look.Coat.Body, Same.Coat.Body);
            SkinTones.Add(Look.Skin.ToFColorSRGB());
            Coats.Add(Look.Coat.Body.ToFColorSRGB());
            Points.Add(Look.Coat.Points.ToFColorSRGB());
            LightestSkin = FMath::Max(LightestSkin, Look.Skin.GetLuminance());
            DarkestSkin = FMath::Min(DarkestSkin, Look.Skin.GetLuminance());
            MinCloth = FMath::Min(MinCloth, Look.ClothShade);
            MaxCloth = FMath::Max(MaxCloth, Look.ClothShade);
            MinLeather = FMath::Min(MinLeather, Look.LeatherShade);
            MaxLeather = FMath::Max(MaxLeather, Look.LeatherShade);
        }
        TestTrue(TEXT("Both sides contain a substantial range of skin tones"),
            SkinTones.Num() >= 6 && LightestSkin > .45f && DarkestSkin < .09f);
        TestTrue(TEXT("Both sides contain distinct horse coats and points"), Coats.Num() >= 4 && Points.Num() >= 3);
        TestTrue(TEXT("Cloth varies subtly within the team color"),
            MaxCloth - MinCloth > .12f && MinCloth >= .85f && MaxCloth <= 1.15f);
        TestTrue(TEXT("Straps have visibly different shades"), MaxLeather - MinLeather > .2f);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAnimatedEquipmentTest, "RegimentBattle.Graphics.AnimatedEquipment",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAnimatedEquipmentTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Swordsman.Mercenary_Swordsman"));
    if (!TestNotNull(TEXT("Swordsman"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    TArray<FTransform> Local;
    FRegimentFigureAnchors Idle, Strike, Guard;
    Rig.Evaluate({}, Local, &Idle);
    FRegimentFigureMotion Swing;
    Swing.AttackPhase = .55f;
    Rig.Evaluate(Swing, Local, &Strike);
    FRegimentFigureMotion Parry;
    Parry.bParrying = true;
    Rig.Evaluate(Parry, Local, &Guard);
    TestFalse(TEXT("The sword-arm plate rotates with a strike"),
        Strike.At(ERegimentFigureAnchor::RightShoulder).Equals(Idle.At(ERegimentFigureAnchor::RightShoulder), .01));
    TestFalse(TEXT("The shield anchor follows the parrying arm"),
        Guard.At(ERegimentFigureAnchor::LeftForearm).Equals(Idle.At(ERegimentFigureAnchor::LeftForearm), .01));
    const FTransform Rider(FRotator(0, 34, 0), FVector(140, -73, 15), FVector(1.1));
    const FTransform Outfit(FRotator(0, 69, 0), {135, -73, 142}, FVector(1.2));
    const FTransform Relative = Outfit.GetRelativeTransform(Rider);
    const auto Posed = Relative * Guard.At(ERegimentFigureAnchor::LeftShoulder);
    const FTransform Fallen(FRotator(11, 34, -84), {144, -78, 9}, Rider.GetScale3D());
    TestTrue(TEXT("A fallen shoulder plate retains its last pose relative to its wearer"),
        (Posed * Fallen).GetRelativeTransform(Fallen).Equals(Posed, .01));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSarissaRanksTest, "RegimentBattle.Graphics.SarissaRanks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSarissaRanksTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Swordsman.Mercenary_Swordsman"));
    if (!TestNotNull(TEXT("Swordsman"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    TArray<FTransform> Pose;
    FRegimentFigureMotion Motion;
    Motion.bPolearm = true;
    const auto Grip = [&](ERegimentSarissaRank Rank)
    {
        Motion.SarissaRank = Rank;
        return Rig.Evaluate(Motion, Pose);
    };
    using R = ERegimentSarissaRank;
    const auto Front = Grip(R::Front);
    const auto Second = Grip(R::Second);
    const auto Third = Grip(R::Third);
    const auto Carry = Grip(R::Carry);
    const auto Forward = Rig.GetMeshForward();
    TestTrue(TEXT("All three engaged ranks aim forward even between attack animations"),
        (Front.GetRotation().GetAxisZ() | Forward) > .95 &&
        (Second.GetRotation().GetAxisZ() | Forward) > .95 &&
        (Third.GetRotation().GetAxisZ() | Forward) > .95);
    TestTrue(TEXT("The second and third ranks raise their hands above the rank ahead"),
        Second.GetLocation().Z - Front.GetLocation().Z > 20.0 &&
        Third.GetLocation().Z - Second.GetLocation().Z > 7.0);
    TestTrue(TEXT("The shafts rise by rank and the reserve rank carries its sarissa upright"),
        Front.GetRotation().GetAxisZ().Z < Second.GetRotation().GetAxisZ().Z &&
        Second.GetRotation().GetAxisZ().Z < Third.GetRotation().GetAxisZ().Z &&
        Carry.GetRotation().GetAxisZ().Z > .9);
    Motion.AttackPhase = .5f;
    const auto Strike = Grip(R::Second);
    TestTrue(TEXT("The second rank thrusts along its raised sarissa while staying aimed forward"),
        ((Strike.GetLocation() - Second.GetLocation()) | Forward) > 6.0 &&
        Strike.GetRotation().Equals(Second.GetRotation(), .001));
    Motion.StrikeWeapon = ERegimentStrikeWeapon::Pike;
    const FVector Across = FVector::CrossProduct(FVector::UpVector, Forward);
    for (const float Phase : {.22f, .35f, .5f, .62f, .74f, .9f})
    {
        Motion.AttackPhase = Phase;
        Motion.StrikeVariant = ERegimentStrikeVariant::Second;
        const auto SecondHigh = Grip(R::Second);
        Motion.StrikeVariant = ERegimentStrikeVariant::Third;
        const auto ThirdLow = Grip(R::Third);
        TestTrue(FString::Printf(TEXT("At %.2f the third rank's low thrust stays above the second rank's high thrust"), Phase),
            ThirdLow.GetLocation().Z > SecondHigh.GetLocation().Z &&
            ThirdLow.GetRotation().GetAxisZ().Z > SecondHigh.GetRotation().GetAxisZ().Z);
        TestTrue(FString::Printf(TEXT("At %.2f both spear shafts stay aligned with their files"), Phase),
            FMath::Abs(SecondHigh.GetRotation().GetAxisZ() | Across) < .001 &&
            FMath::Abs(ThirdLow.GetRotation().GetAxisZ() | Across) < .001);
    }
    for (const auto Rank : {R::Front, R::Second, R::Third, R::Carry})
    {
        const auto Proxy = BuildRegimentHistoricalProxy(ERegimentHistoricalFigure::Sarissa, Rank);
        const FVector GripCenter = RegimentSarissaProxyShoulder + RegimentSarissaStance(Rank).HandOffset;
        TestTrue(TEXT("The distant pike grip is attached to the hand of a matching rank silhouette"),
            Proxy.Parts.ContainsByPredicate([&](const auto& Part)
            {
                return Part.Material == ERegimentAncientMaterial::Skin &&
                    Part.Transform.GetLocation().Equals(GripCenter, .01);
            }));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentRiderBootPoseTest, "RegimentBattle.Graphics.RiderBootPose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentRiderBootPoseTest::RunTest(const FString&)
{
    const FVector Hip(0, 11, 126);
    const FVector Ankle(11, 32, 63);
    const auto Leg = SolveRegimentLimb(Hip, Ankle, 39, 38, FVector::ForwardVector);
    TestTrue(TEXT("A reachable stirrup is met by the ankle"), Leg.End.Equals(Ankle, .01));
    TestTrue(TEXT("The knee leads the ankle while preserving the upper and lower segments"),
        Leg.Joint.X > Ankle.X && FMath::IsNearlyEqual(FVector::Dist(Hip, Leg.Joint), 39.0, .01) &&
        FMath::IsNearlyEqual(FVector::Dist(Leg.Joint, Leg.End), 38.0, .01));
    const auto Extended = SolveRegimentLimb(Hip, {12, 35, -20}, 39, 38, FVector::ForwardVector);
    TestTrue(TEXT("An unreachable stirrup keeps the leg inside the maximum reach"),
        FVector::Dist(Hip, Extended.End) < 77.0 && !Extended.Joint.ContainsNaN());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFigureMotionVariationTest, "RegimentBattle.Graphics.FigureMotionVariation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFigureMotionVariationTest::RunTest(const FString& Parameters)
{
    TSet<int32> PhaseBuckets;
    for (uint64 Id = 1; Id <= 24; ++Id)
    {
        const float Phase = RegimentInitialStridePhase(Id);
        TestEqual(TEXT("Gait starts at a stable phase"), Phase, RegimentInitialStridePhase(Id));
        PhaseBuckets.Add(FMath::FloorToInt(Phase * 12.f / (2.f * UE_PI)));
    }
    TestTrue(TEXT("A rank uses most of the stride cycle"), PhaseBuckets.Num() >= 9);
    const FRotator AtRest = RegimentStandardFlutter(3.0, 4.f, FMath::Square(10000.0));
    TestTrue(TEXT("Standards remain still out of flutter range"), AtRest.IsNearlyZero());
    const FRotator Nearby = RegimentStandardFlutter(3.0, 4.f, 100.0);
    TestTrue(TEXT("Nearby standards move gently"),
        !Nearby.IsNearlyZero() && FMath::Abs(Nearby.Yaw) < 10.0 && FMath::Abs(Nearby.Pitch) < 5.0);
    TestTrue(TEXT("Nearby standards keep moving when the bearer stands"),
        !Nearby.Equals(RegimentStandardFlutter(3.5, 4.f, 100.0)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMeleeStrikeVariationTest, "RegimentBattle.Graphics.MeleeStrikeVariation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMeleeStrikeVariationTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Swordsman.Mercenary_Swordsman"));
    if (!TestNotNull(TEXT("Swordsman"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    if (!TestTrue(TEXT("Swordsman rig is valid"), Rig.IsValid()))
        return false;

    TSet<ERegimentStrikeVariant> Selected;
    for (uint64 AttackId = 30; AttackId < 60; ++AttackId)
    {
        const auto Variant = RegimentStrikeVariant(AttackId);
        Selected.Add(Variant);
        TestTrue(TEXT("Replaying an attack selects the same variant"), Variant == RegimentStrikeVariant(AttackId));
    }
    TestEqual(TEXT("An attack sequence can use every variant"), Selected.Num(), 3);

    using W = ERegimentStrikeWeapon;
    using R = ERegimentSarissaRank;
    struct FWeaponCase
    {
        const TCHAR* Name;
        W Weapon;
        R Rank;
    };
    const FWeaponCase Cases[] = {
        {TEXT("Sword"), W::Blade, R::None}, {TEXT("Dagger"), W::Dagger, R::None},
        {TEXT("Spear"), W::Spear, R::None}, {TEXT("Pike"), W::Pike, R::None},
        {TEXT("Second-rank sarissa"), W::Pike, R::Second}, {TEXT("Bayonet"), W::Bayonet, R::None},
    };
    for (const auto& Weapon : Cases)
    {
        FRegimentFigureMotion Motion;
        Motion.StrikeWeapon = Weapon.Weapon;
        Motion.bPolearm = Weapon.Weapon == W::Spear || Weapon.Weapon == W::Pike || Weapon.Weapon == W::Bayonet;
        Motion.SarissaRank = Weapon.Rank;
        TArray<FTransform> Local;
        const FTransform Rest = Rig.Evaluate(Motion, Local);
        FTransform Grips[3];
        FQuat Shoulders[3];
        for (int32 Variant = 0; Variant < UE_ARRAY_COUNT(Grips); ++Variant)
        {
            Motion.StrikeVariant = ERegimentStrikeVariant(Variant);
            Motion.AttackPhase = 0.f;
            TestTrue(FString::Printf(TEXT("%s shares one rest pose"), Weapon.Name), Rig.Evaluate(Motion, Local).Equals(Rest, .001));
            Motion.AttackPhase = .5f;
            FRegimentFigureAnchors Anchors;
            Grips[Variant] = Rig.Evaluate(Motion, Local, &Anchors);
            Shoulders[Variant] = Anchors.At(ERegimentFigureAnchor::RightShoulder).GetRotation();
            if (Weapon.Rank != R::None)
            {
                TestTrue(TEXT("An engaged sarissa points down its own file during the strike"),
                    (Grips[Variant].GetRotation().GetAxisZ() | Rig.GetMeshForward()) > .9);
                TestTrue(TEXT("Every sarissa thrust advances the grip visibly along the file"),
                    ((Grips[Variant].GetLocation() - Rest.GetLocation()) | Rig.GetMeshForward()) > 15.0);
            }
            if (Weapon.Weapon == W::Spear || Weapon.Weapon == W::Pike)
            {
                Motion.AttackPhase = .22f;
                const FTransform Draw = Rig.Evaluate(Motion, Local);
                TestTrue(TEXT("The extended spear moves forward from the drawn position"),
                    ((Grips[Variant].GetLocation() - Draw.GetLocation()) | Rig.GetMeshForward()) > 20.0);
                Motion.AttackPhase = 1.f;
                TestTrue(TEXT("The spear returns to its original guard"), Rig.Evaluate(Motion, Local).Equals(Rest, .001));
            }
            for (int32 Previous = 0; Previous < Variant; ++Previous)
            {
                const double HandDifference = FVector::Dist(Grips[Variant].GetLocation(), Grips[Previous].GetLocation());
                const double AxisDifference = Grips[Variant].GetRotation().AngularDistance(Grips[Previous].GetRotation());
                TestTrue(FString::Printf(TEXT("%s strikes %d and %d have distinct weapon poses"), Weapon.Name, Previous, Variant),
                    HandDifference > 5.0 || AxisDifference > .12);
                TestTrue(FString::Printf(TEXT("%s strikes %d and %d move the arm differently"), Weapon.Name, Previous, Variant),
                    Shoulders[Variant].AngularDistance(Shoulders[Previous]) > .07);
            }
        }
    }
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMountedFirearmPoseTest, "RegimentBattle.Graphics.MountedFirearm",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMountedFirearmPoseTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Swordsman.Mercenary_Swordsman"));
    if (!TestNotNull(TEXT("Swordsman"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    if (!TestTrue(TEXT("The rider rig is valid"), Rig.IsValid()))
        return false;
    FRegimentEraFirearm Firearm;
    Firearm.Kind = ERegimentFirearmKind::Pistol;
    TestFalse(TEXT("A melee launch keeps the blade"), RegimentShowsMountedFirearm(&Firearm, false, 1));
    TestFalse(TEXT("A spent animation returns to the blade"),
        RegimentShowsMountedFirearm(&Firearm, true, RegimentMountedFirearmPoseTicks));
    TestFalse(TEXT("A rider without a profile cannot display a firearm"), RegimentShowsMountedFirearm(nullptr, true, 1));
    TestTrue(TEXT("A projectile launch displays the firearm even if this was the last cartridge"),
        RegimentShowsMountedFirearm(&Firearm, true, 1));
    const auto& PistolModel = RegimentMountedFirearmModel(ERegimentFirearmKind::Pistol);
    const auto& CarbineModel = RegimentMountedFirearmModel(ERegimentFirearmKind::Carbine);
    TestTrue(TEXT("The pistol is shorter and has no long shoulder stock"),
        PistolModel.Muzzle + 20 < CarbineModel.Muzzle && PistolModel.Parts[2].Size.X < CarbineModel.Parts[2].Size.X);

    TArray<FTransform> Local;
    FRegimentFigureAnchors Idle, Pistol, Carbine;
    FRegimentFigureMotion Motion;
    Motion.bMounted = true;
    Rig.Evaluate(Motion, Local, &Idle);
    Motion.MountedFirearmAim = 1.f;
    const auto CarbineGrip = Rig.Evaluate(Motion, Local, &Carbine);
    Motion.bMountedPistol = true;
    const auto PistolGrip = Rig.Evaluate(Motion, Local, &Pistol);
    const auto Forward = Rig.GetMeshForward();
    TestTrue(TEXT("Both gun barrels aim forward from the right hand"),
        (CarbineGrip.GetRotation().GetAxisZ() | Forward) > .98 && (PistolGrip.GetRotation().GetAxisZ() | Forward) > .98);
    TestTrue(TEXT("The one-handed pistol extends ahead of the supported carbine"),
        ((PistolGrip.GetLocation() - CarbineGrip.GetLocation()) | Forward) > 5.0);
    TestTrue(TEXT("Only the carbine calls the left hand off the reins"),
        Pistol.At(ERegimentFigureAnchor::LeftForearm).Equals(Idle.At(ERegimentFigureAnchor::LeftForearm), .001) &&
        !Carbine.At(ERegimentFigureAnchor::LeftForearm).Equals(Idle.At(ERegimentFigureAnchor::LeftForearm), .001));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentKneelingMusketTest, "RegimentBattle.Graphics.KneelingMusket",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentKneelingMusketTest::RunTest(const FString&)
{
    for (const TCHAR* Name : {TEXT("Mercenary_Archer"), TEXT("Mercenary_Swordsman")})
    {
        const FString Path = FString::Printf(TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/%s.%s"), Name, Name);
        const auto* Mesh = LoadObject<USkeletalMesh>(nullptr, *Path);
        if (!TestNotNull(Name, Mesh))
            return false;
        const auto& Skeleton = Mesh->GetRefSkeleton();
        const FRegimentFigureRig Rig(Skeleton);
        if (!TestTrue(TEXT("Shooter rig is valid"), Rig.IsValid()))
            return false;

        const auto At = [&](const TArray<FTransform>& Pose, const TCHAR* BoneName)
        {
            int32 Bone = Skeleton.FindBoneIndex(BoneName);
            FTransform Result = Pose[Bone];
            while (Bone != 0)
            {
                Bone = Skeleton.GetParentIndex(Bone);
                Result *= Pose[Bone];
            }
            return Result.GetLocation();
        };
        const FVector Forward = Rig.GetMeshForward();
        TArray<FTransform> Idle;
        TArray<FTransform> Firing;
        FRegimentFigureMotion Motion;
        Motion.bArcher = FStringView(Name) == TEXT("Mercenary_Archer");
        Rig.Evaluate(Motion, Idle);
        Motion.KneelingMusket = 1.f;
        const auto Grip = Rig.Evaluate(Motion, Firing);
        const double FootZ = At(Idle, TEXT("foot_L")).Z;
        const double LegLength = At(Idle, TEXT("thigh_R")).Z - FootZ;
        TestTrue(TEXT("The firing head drops visibly"), At(Idle, TEXT("spine_006")).Z -
            At(Firing, TEXT("spine_006")).Z > LegLength * .32);
        TestTrue(TEXT("The left foot stays planted"), FMath::Abs(At(Firing, TEXT("foot_L")).Z - FootZ) < LegLength * .08);
        TestTrue(TEXT("The right knee drops near ground"), FMath::Abs(At(Firing, TEXT("shin_R")).Z - FootZ) < LegLength * .13);
        TestTrue(TEXT("The supporting left foot is ahead of the down knee"),
            ((At(Firing, TEXT("foot_L")) - At(Firing, TEXT("shin_R"))) | Forward) > LegLength * .23);
        TestTrue(TEXT("The musket grip stays in the shooting hand"), Grip.GetLocation().Equals(At(Firing, TEXT("hand_R")), .01));
        TestTrue(TEXT("The front hand supports the aimed musket"),
            ((At(Firing, TEXT("hand_L")) - Grip.GetLocation()) | Forward) > LegLength * .16);
        TestTrue(TEXT("The musket points forward at release"), (Grip.GetRotation().GetAxisZ() | Forward) > .98);
        Motion.MusketRecoil = 1.f;
        const auto RecoilGrip = Rig.Evaluate(Motion, Firing);
        TestTrue(TEXT("Recoil brings the musket back into the shoulder"),
            ((Grip.GetLocation() - RecoilGrip.GetLocation()) | Forward) > LegLength * .025);
        const auto Release = RegimentKneelingMusketPose(.05, 0.f);
        Motion.KneelingMusket = Release.Kneel;
        Motion.KneelingMusketAim = Release.Aim;
        Motion.MusketRecoil = Release.Recoil;
        const auto ReleaseGrip = Rig.Evaluate(Motion, Firing);
        TestTrue(TEXT("The trigger grip is attached at the first displayed release sample"),
            ReleaseGrip.GetLocation().Equals(At(Firing, TEXT("hand_R")), .01));
        TestTrue(TEXT("The support hand reaches under the barrel during the release blend"),
            ((At(Firing, TEXT("hand_L")) - ReleaseGrip.GetLocation()) | Forward) > LegLength * .16);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentKneelingFireTimingTest, "RegimentBattle.Graphics.KneelingFireTiming",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentKneelingFireTimingTest::RunTest(const FString&)
{
    const auto Preparing = RegimentKneelingMusketPose(-.30, 0.f);
    TestTrue(TEXT("The shooter lowers a knee and raises the musket before release"),
        FMath::IsNearlyEqual(Preparing.Kneel, .5f) && Preparing.Aim > .4f);
    TestEqual(TEXT("The musket does not recoil before release"), Preparing.Recoil, 0.f);
    const auto Release = RegimentKneelingMusketPose(.05, 0.f);
    TestTrue(TEXT("At release the shooter is kneeling with the gun shouldered"),
        Release.Kneel > .95f && Release.Aim > .95f && Release.Recoil > .9f);
    TestTrue(TEXT("The shooter remains fully kneeling through the recovery pause"),
        RegimentKneelingMusketPose(.65, 0.f).Kneel == 1.f && RegimentKneelingMusketPose(1.75, 0.f).Kneel == 1.f);
    TestTrue(TEXT("Standing back up takes nearly a second"),
        FMath::IsNearlyEqual(RegimentKneelingMusketPose(2.25, 0.f).Kneel, .5f));
    TestEqual(TEXT("The pose returns to the standing carry"), RegimentKneelingMusketPose(2.80, 0.f).Kneel, 0.f);
    TestEqual(TEXT("A jogging skirmisher keeps the feet under the body"), RegimentKneelingMusketPose(.8, .45f).Kneel, 0.f);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentKneelingFireProfilesTest, "RegimentBattle.Graphics.KneelingFireProfiles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentKneelingFireProfilesTest::RunTest(const FString&)
{
    const auto* Era = RegimentEraCatalog::Find(TEXT("napoleonic"));
    if (!TestNotNull(TEXT("Napoleonic module"), Era))
        return false;
    for (const TCHAR* Id : {TEXT("france"), TEXT("russia"), TEXT("britain"), TEXT("austria"), TEXT("spain"), TEXT("portugal")})
    {
        const auto* Faction = RegimentEraCatalog::FindFaction(*Era, Id);
        if (!TestNotNull(Id, Faction))
            return false;
        const auto* Line = RegimentEraCatalog::RangedTroop(*Faction, ERegimentRangedClass::FactionDefault);
        const auto* Variant = RegimentEraCatalog::RangedTroop(*Faction, ERegimentRangedClass::Musket);
        if (!TestNotNull(TEXT("Line troop"), Line) || !TestNotNull(TEXT("Musket troop"), Variant))
            return false;
        TestFalse(FString::Printf(TEXT("%s line troops stand to fire"), Id), Line->bKneelingFire);
        TestTrue(FString::Printf(TEXT("%s light musket variant kneels"), Id), Variant->bKneelingFire);
    }
    const auto* French = RegimentEraCatalog::FindFaction(*Era, TEXT("france"));
    for (const TCHAR* Id : {TEXT("chasseurs"), TEXT("young_guard")})
    {
        const auto* Profile = French->InfantryProfiles.Find(Id);
        if (!TestNotNull(Id, Profile))
            return false;
        TestTrue(FString::Printf(TEXT("The named %s profile kneels"), Id), Profile->Troop.bKneelingFire);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOrcGaitTest, "RegimentBattle.Graphics.OrcGait",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOrcGaitTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Swordsman.Mercenary_Swordsman"));
    if (!TestNotNull(TEXT("Orc base mesh"), Mesh))
        return false;
    const auto& Skeleton = Mesh->GetRefSkeleton();
    const FRegimentFigureRig Rig(Skeleton);
    if (!TestTrue(TEXT("Orc rig is valid"), Rig.IsValid()))
        return false;

    const auto Foot = [&](const TArray<FTransform>& Pose, const TCHAR* Name)
    {
        int32 Index = Skeleton.FindBoneIndex(Name);
        FTransform Transform = Pose[Index];
        while (Index > 0)
        {
            Index = Skeleton.GetParentIndex(Index);
            Transform *= Pose[Index];
        }
        return Transform;
    };
    const auto& Bind = Skeleton.GetRefBonePose();
    const FVector Right = FVector::CrossProduct(FVector::UpVector, Rig.GetMeshForward());
    const FTransform BindLeft = Foot(Bind, TEXT("foot_L"));
    const FTransform BindRight = Foot(Bind, TEXT("foot_R"));
    TArray<FTransform> Pose;
    FRegimentFigureMotion Motion;
    Motion.bOrcGait = true;
    Rig.Evaluate(Motion, Pose);
    const FTransform IdleLeft = Foot(Pose, TEXT("foot_L"));
    const FTransform IdleRight = Foot(Pose, TEXT("foot_R"));
    TestTrue(TEXT("Orcs stand with both feet flat on the ground"),
        FMath::IsNearlyEqual(IdleLeft.GetLocation().Z, BindLeft.GetLocation().Z, .1) &&
        FMath::IsNearlyEqual(IdleRight.GetLocation().Z, BindRight.GetLocation().Z, .1) &&
        IdleLeft.GetRotation().Equals(BindLeft.GetRotation(), .001) &&
        IdleRight.GetRotation().Equals(BindRight.GetRotation(), .001));
    TestTrue(TEXT("Orcs stand wider than the stock infantry"),
        ((IdleRight.GetLocation() - IdleLeft.GetLocation()) | Right) >
        ((BindRight.GetLocation() - BindLeft.GetLocation()) | Right) + 8.0);

    Motion.GaitWeight = 1.f;
    Motion.StridePhase = UE_PI * .5f;
    Rig.Evaluate(Motion, Pose);
    const FTransform StanceLeft = Foot(Pose, TEXT("foot_L"));
    const FTransform SwingRight = Foot(Pose, TEXT("foot_R"));
    TestTrue(TEXT("A heavy step keeps its support foot flat while the other lifts"),
        FMath::IsNearlyEqual(StanceLeft.GetLocation().Z, BindLeft.GetLocation().Z, .1) &&
        StanceLeft.GetRotation().Equals(BindLeft.GetRotation(), .001) &&
        SwingRight.GetLocation().Z > BindRight.GetLocation().Z + 4.);
    Motion.StridePhase += UE_PI;
    Rig.Evaluate(Motion, Pose);
    TestTrue(TEXT("The two legs alternate between support and swing"),
        FMath::IsNearlyEqual(Foot(Pose, TEXT("foot_R")).GetLocation().Z, BindRight.GetLocation().Z, .1) &&
        Foot(Pose, TEXT("foot_L")).GetLocation().Z > BindLeft.GetLocation().Z + 4.);

    Motion.bAirborne = true;
    Rig.Evaluate(Motion, Pose);
    const FTransform Airborne = Foot(Pose, TEXT("foot_L"));
    Motion.bOrcGait = false;
    Rig.Evaluate(Motion, Pose);
    TestTrue(TEXT("Ground gait cannot override airborne leg pose"),
        Foot(Pose, TEXT("foot_L")).Equals(Airborne, .001));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTrollClubStrikeTest, "RegimentBattle.Graphics.TrollClubStrike",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTrollClubStrikeTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Swordsman.Mercenary_Swordsman"));
    if (!TestNotNull(TEXT("Swordsman"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    if (!TestTrue(TEXT("Troll's shared animation rig is valid"), Rig.IsValid()))
        return false;

    FRegimentFigureMotion Motion;
    Motion.StrikeWeapon = ERegimentStrikeWeapon::Club;
    TArray<FTransform> Local;
    const FTransform Rest = Rig.Evaluate(Motion, Local);
    const FVector Forward = Rig.GetMeshForward();
    const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
    FTransform Contacts[int32(ERegimentStrikeVariant::Count)];
    double WidestSwing = 0.0;
    for (int32 Variant = 0; Variant < UE_ARRAY_COUNT(Contacts); ++Variant)
    {
        Motion.StrikeVariant = ERegimentStrikeVariant(Variant);
        Motion.AttackPhase = .22f;
        const FTransform Draw = Rig.Evaluate(Motion, Local);
        Motion.AttackPhase = .5f;
        const FTransform Contact = Rig.Evaluate(Motion, Local);
        Contacts[Variant] = Contact;
        Motion.AttackPhase = .74f;
        const FTransform Follow = Rig.Evaluate(Motion, Local);
        const FString Case = FString::Printf(TEXT("Club swing %d"), Variant + 1);
        TestTrue(Case + TEXT(" raises the club above the grip at windup"),
            Draw.GetRotation().GetAxisZ().Z > .78 && Draw.GetLocation().Z - Rest.GetLocation().Z > 45.);
        TestTrue(Case + TEXT(" drives the club down towards the target at impact"),
            Contact.GetRotation().GetAxisZ().Z < -.54 && (Contact.GetRotation().GetAxisZ() | Forward) > .40);
        TestTrue(Case + TEXT(" carries through below the impact hand position"),
            Follow.GetLocation().Z < Contact.GetLocation().Z - 13.);
        WidestSwing = FMath::Max(WidestSwing, FMath::Abs((Follow.GetLocation() - Draw.GetLocation()) | Right));
        Motion.AttackPhase = 1.f;
        TestTrue(Case + TEXT(" returns to its carry pose"), Rig.Evaluate(Motion, Local).Equals(Rest, .001));
    }
    Motion.bOrcGait = true;
    Motion.AttackPhase = 0.f;
    FRegimentFigureAnchors TrollIdle;
    Rig.Evaluate(Motion, Local, &TrollIdle);
    Motion.AttackPhase = .50f;
    FRegimentFigureAnchors TrollImpact;
    Rig.Evaluate(Motion, Local, &TrollImpact);
    TestTrue(TEXT("A grounded club impact carries the troll's upper body through the blow"),
        !TrollImpact.At(ERegimentFigureAnchor::Torso).GetRotation().Equals(
            TrollIdle.At(ERegimentFigureAnchor::Torso).GetRotation(), .05));
    TestTrue(TEXT("A diagonal club strike travels across the body"), WidestSwing > 48.);
    TestTrue(TEXT("Left and right diagonal impacts point across opposite sides"),
        (Contacts[0].GetRotation().GetAxisZ() | Right) < -.16 &&
        (Contacts[2].GetRotation().GetAxisZ() | Right) > .16);
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentElvenDressAnchorsTest, "RegimentBattle.Graphics.ElvenDressAnchors",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentElvenDressAnchorsTest::RunTest(const FString&)
{
    using A = ERegimentFigureAnchor;
    using F = ERegimentAncientFeature;
    using M = ERegimentAncientMaterial;
    using S = ERegimentHistoricalFigure;
    for (const auto Style : {S::ElfSword, S::ElfSwordMail, S::ElfSpear, S::ElfHalberd, S::ElfVeteranSword,
            S::ElfVeteranHalberd, S::ElfWarden, S::ElfBow, S::ElfVeteranBow, S::ElfRider, S::ElfBowRider})
    {
        const auto Near = BuildRegimentHistoricalDress(Style);
        const auto Head = RegimentHistoricalDressSegment(Near, A::Head);
        const auto Far = BuildRegimentHistoricalProxy(Style);
        TestFalse(TEXT("The near rig uses the shared costume face"), RegimentHistoricalHasCustomFace(Style));
        TestFalse(TEXT("Elven headwear leaves the shared face exposed"),
            RegimentHeadgearCoversFace(Style, ERegimentEraVisual::Classic));
        TestFalse(TEXT("The headwear has no separate skin geometry except pointed ears"), Head.Parts.ContainsByPredicate(
            [](const FRegimentAncientPart& Piece)
            {
                return Piece.Material == M::Skin && Piece.Feature != F::Ear;
            }));
        const bool bMounted = Style == S::ElfRider || Style == S::ElfBowRider;
        const FVector RiderOffset = bMounted
            ? FVector(RegimentHistoricalRiderTack(Style).Seat.X, 0, RegimentHistoricalSeatOffset(Style))
            : FVector::ZeroVector;
        const auto Fallen = BuildRegimentFallenBody(Style);
        const auto HasClassicProxyFace = [](const FRegimentAncientFigure& Model, M Skin, const FVector& Offset)
        {
            int32 Heads = 0;
            int32 Necks = 0;
            for (const auto& Piece : Model.Parts)
            {
                if (Piece.Material != Skin || Piece.Primitive != ERegimentAncientPrimitive::BeveledBlock)
                    continue;
                const FVector At = Piece.Transform.GetLocation() - Offset;
                const FVector Size = Piece.Transform.GetScale3D();
                Heads += At.Equals({2, 0, 144}, .01) && Size.Equals({27, 26, 27}, .01);
                Necks += At.Equals({0, 0, 123}, .01) && Size.Equals({24, 23, 30}, .01);
            }
            return Heads == 1 && Necks == 1;
        };
        TestTrue(TEXT("The proxy contains one classic head and neck at rider height when mounted"),
            HasClassicProxyFace(Far, M::Skin, RiderOffset));
        TestTrue(TEXT("The dismounted fallen figure keeps one classic head and neck with tintable skin"),
            HasClassicProxyFace(Fallen, M::Hide, FVector::ZeroVector));
        const bool bFootArcher = Style == S::ElfBow || Style == S::ElfVeteranBow;
        if (bFootArcher)
        {
            TestEqual(TEXT("Bareheaded archers have two close-set ears"), Head.Count(F::Ear), 2);
            TestFalse(TEXT("Archer ear tips stay close to the head"), Head.Parts.ContainsByPredicate(
                [](const FRegimentAncientPart& Piece)
                {
                    if (Piece.Feature != F::Ear)
                        return false;
                    const auto Bounds = FBox(FVector(-.5), FVector(.5)).TransformBy(Piece.Transform);
                    return Bounds.Min.Y < -17.5 || Bounds.Max.Y > 17.5;
                }));
            TestEqual(TEXT("The distant foot archer retains a quiver"), Far.Count(F::Quiver), 1);
        }
        for (const auto Anchor : {A::LeftShin, A::RightShin})
        {
            const auto Segment = RegimentHistoricalDressSegment(Near, Anchor);
            TestEqual(TEXT("Metal greaves move with each shin and leave foot archers in leather"),
                Segment.Parts.ContainsByPredicate([](const FRegimentAncientPart& Piece)
                {
                    return Piece.Material == M::Bronze;
                }), !bFootArcher);
        }
        for (const auto Anchor : {A::LeftHand, A::RightHand})
        {
            const auto Segment = RegimentHistoricalDressSegment(Near, Anchor);
            TestTrue(TEXT("A dressed hand follows each actual grip"), Segment.Parts.ContainsByPredicate(
                [](const FRegimentAncientPart& Piece) { return Piece.Material == M::Skin; }));
        }
        for (const auto Anchor : {A::LeftFoot, A::RightFoot})
        {
            const auto Segment = RegimentHistoricalDressSegment(Near, Anchor);
            TestTrue(TEXT("Each articulated boot reaches the standing contact plane"),
                Segment.Bounds.IsValid && FMath::Abs(Segment.Bounds.Min.Z) < .5);
        }
    }
    return !HasAnyErrors();
}
#endif
