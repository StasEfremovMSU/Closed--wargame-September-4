#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSingleNodeInstance.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "RegimentGameModules.h"
#include "RegimentMarchBoard.h"
#include "RegimentMissionAuthoring.h"

namespace
{
constexpr auto Flags = EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext |
    EAutomationTestFlags::EngineFilter;
const FGuid GoldenLion(0x18627BCD, 0x68974E3C, 0xA25685F0, 0x263244F1);

TArray<FBox> MeshFootprints(AActor& Owner, FName MeshName)
{
    TArray<FBox> Boxes;
    for (const auto* Component : TInlineComponentArray<UInstancedStaticMeshComponent*>(&Owner))
    {
        const auto* Mesh = Component->GetStaticMesh().Get();
        if (!Mesh || Mesh->GetFName() != MeshName)
            continue;
        for (int32 Index = 0; Index < Component->GetInstanceCount(); ++Index)
        {
            FTransform Transform;
            if (Component->GetInstanceTransform(Index, Transform, true))
                Boxes.Add(Mesh->GetBoundingBox().TransformBy(Transform));
        }
    }
    return Boxes;
}

bool Covers(TConstArrayView<FBox> Footprints, double X, double Y)
{
    return Footprints.ContainsByPredicate([&](const FBox& Bounds)
    {
        return Bounds.IsInsideOrOnXY(FVector(100. * X, 100. * Y, 0.));
    });
}

TOptional<double> RenderedGroundHeight(AActor& Owner, FVector2D At, bool bSoilOnly = false, bool bWaterOnly = false)
{
    TOptional<double> Highest;
    for (auto* Surface : TInlineComponentArray<UDynamicMeshComponent*>(&Owner))
    {
        UTexture* Atlas = nullptr;
        const auto* Material = Surface->GetMaterial(0);
        FLinearColor Flow;
        if (bWaterOnly && (!Material || !Material->GetVectorParameterValue(
                FMaterialParameterInfo(TEXT("FlowDirection")), Flow)))
            continue;
        if (bSoilOnly && (!Material || !Material->GetTextureParameterValue(
                FMaterialParameterInfo(TEXT("SurveyAtlas")), Atlas) || !Atlas))
            continue;
        Surface->GetDynamicMesh()->ProcessMesh([&](const UE::Geometry::FDynamicMesh3& Mesh)
        {
            if (Mesh.TriangleCount() == 0)
                return;
            const UE::Geometry::FDynamicMeshAABBTree3 Tree(&Mesh, true);
            double Distance = 0.;
            int32 Face = INDEX_NONE;
            if (Tree.FindNearestHitTriangle(FRay3d(FVector(100. * At, 5000.), -FVector::UpVector),
                    Distance, Face) && (!Highest || 5000. - Distance > *Highest))
                Highest = 5000. - Distance;
        });
    }
    return Highest;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGoldenLionBoardTest, "RegimentBattle.Mergon.FortressBoard", Flags)

bool FRegimentGoldenLionBoardTest::RunTest(const FString&)
{
    const auto Menu = RegimentGameModules::PlayablePresets(MagicalMedievalEraId, FString{});
    const auto* Item = Menu.FindByPredicate([](const auto& Entry) { return Entry.Id == GoldenLion; });
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("The campaign menu opens the existing Golden Lion battle"), Item &&
            RegimentGameModules::LoadPlayable(MagicalMedievalEraId, FString{}, *Item, Preset, Error)))
        return false;
    TestTrue(TEXT("The campaign still starts with the authored elimination objective"), Preset.StartsInBattle() &&
        Preset.Id == GoldenLion && Preset.Objective.Goal == EMissionGoal::Eliminate &&
        Preset.Objective.TimeLimitSeconds == 360);

    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector, false);
        Board.SetTerrain(Preset.Terrain, Preset.Field, Preset.Id, Preset.PaintedTerrain);
        const auto WoodenBridge = MeshFootprints(*Owner, TEXT("BridgeSpan"));
        TestTrue(TEXT("The wooden bridge projects west from the entry along Y=0"),
            Covers(WoodenBridge, 13., 0.) && !Covers(WoodenBridge, 14., 5.));
        const auto Arches = MeshFootprints(*Owner, TEXT("FortWalkBridge"));
        const auto UpperArches = Arches.FilterByPredicate(
            [](const FBox& Bounds) { return Bounds.Min.Z > 1120. && Bounds.Min.Z < 1220.; });
        TestTrue(TEXT("Both internal arches remain above the high court"),
            UpperArches.Num() == 2 && !Covers(Arches, 22., 0.) && Covers(UpperArches, 40., 5.25) &&
            Covers(UpperArches, 45.5, 13.5));
        const auto Masonry = TInlineComponentArray<UDynamicMeshComponent*>(Owner);
        const auto Gates = TInlineComponentArray<USkeletalMeshComponent*>(Owner);
        const auto* WestGate = Gates.FindByPredicate([](const USkeletalMeshComponent* Component)
        {
            const auto* Mesh = Component->GetSkeletalMeshAsset();
            const auto At = Component->GetComponentLocation();
            return Mesh && Mesh->GetFName() == TEXT("FortGatehouse") && At.X > 1700. && At.X < 2300. &&
                FMath::Abs(At.Y) < 10. && FMath::Abs(At.Z) < 30. && Component->Bounds.BoxExtent.Z > 350.;
        });
        if (TestNotNull(TEXT("A full square gate tower stands on the eastern bridge landing"), WestGate))
        {
            auto* Pose = (*WestGate)->GetSingleNodeInstance();
            TestTrue(TEXT("The western gate is held at the end of its open pose"), Pose && Pose->GetCurrentAsset() &&
                Pose->GetCurrentAsset()->GetFName() == TEXT("GateOpen") && !Pose->IsPlaying() &&
                Pose->GetCurrentTime() >= Pose->GetLength() - .02f);
        }
        const auto* LowerGate = Gates.FindByPredicate([](const USkeletalMeshComponent* Component)
        {
            const auto* Mesh = Component->GetSkeletalMeshAsset();
            const auto At = Component->GetComponentLocation();
            return Mesh && Mesh->GetFName() == TEXT("FortGatehouse") && FMath::Abs(At.X - 3900.) < 40. &&
                FMath::Abs(At.Y - 3050.) < 40. && FMath::Abs(At.Z) < 30.;
        });
        if (TestNotNull(TEXT("The lower gatehouse stands on the original gate footprint at field height"), LowerGate))
        {
            auto* Pose = (*LowerGate)->GetSingleNodeInstance();
            TestTrue(TEXT("The lower gatehouse is held open across the moat"), Pose && Pose->GetCurrentAsset() &&
                Pose->GetCurrentAsset()->GetFName() == TEXT("GateOpen") && !Pose->IsPlaying() &&
                Pose->GetCurrentTime() >= Pose->GetLength() - .02f);
        }
        for (const FVector2D At : {FVector2D(43., 1.), FVector2D(47., 6.), FVector2D(45.5, 12.)})
        {
            const auto Surface = RenderedGroundHeight(*Owner, At);
            TestTrue(TEXT("The paved court is eleven metres and forty centimetres above the field"), Surface &&
                FMath::IsNearlyEqual(*Surface, 1140., 4.));
        }
        TestTrue(TEXT("The upper court uses the cooked stone paving material"),
            TInlineComponentArray<UDynamicMeshComponent*>(Owner).ContainsByPredicate([](const auto* Surface)
            {
                const auto* Material = Surface->GetMaterial(0);
                return Material && Material->GetFName() == TEXT("M_FortPaving");
            }));
        const auto WesternTerrace = RenderedGroundHeight(*Owner, {28., 2.5});
        TestTrue(TEXT("The western court has a separate intermediate landing"), WesternTerrace &&
            FMath::IsNearlyEqual(*WesternTerrace, 750., 20.));
        const auto AscendingBridge = RenderedGroundHeight(*Owner, {44.5, 22.});
        TestTrue(TEXT("The stone bridge rises from the lower gate toward the high court"), AscendingBridge &&
            FMath::IsNearlyEqual(*AscendingBridge, 515., 12.));
        const auto CheckTread = [&](FVector2D A, FVector2D B, FVector2D C, const TCHAR* Label)
        {
            const auto First = RenderedGroundHeight(*Owner, A);
            const auto SameTread = RenderedGroundHeight(*Owner, B);
            const auto NextTread = RenderedGroundHeight(*Owner, C);
            TestTrue(Label, First && SameTread && NextTread && FMath::IsNearlyEqual(*First, *SameTread, 1.) &&
                FMath::IsWithinInclusive(FMath::Abs(*NextTread - *First), 18., 22.));
        };
        CheckTread({30.02, 2.5}, {30.15, 2.5}, {30.35, 2.5}, TEXT("The western ascent has level treads and short stone risers"));
        CheckTread({45.5, 22.1}, {45.5, 22.2}, {45.5, 22.32}, TEXT("The rising bridge has level treads and short stone risers"));
        const auto Floor = RenderedGroundHeight(*Owner, {15.7, 0.}, true);
        const auto Bank = RenderedGroundHeight(*Owner, {6., 0.});
        TestTrue(TEXT("The rendered soil drops at least four metres below the bridge"),
            Floor && Bank && *Bank - *Floor >= 400.);
        const auto River = RenderedGroundHeight(*Owner, {14.15, 0.});
        const auto Riverbed = RenderedGroundHeight(*Owner, {14.15, 0.}, true);
        TestTrue(TEXT("The west river lies inside the gorge below exposed banks"),
            Riverbed && Bank && River && *River > *Riverbed + 35. && *Bank - *River > 300.);
        TestTrue(TEXT("The river runs five and a half metres below the field"), River &&
            FMath::IsNearlyEqual(*River, -550., 4.));
        const FVector2D RiverCourse[] = {{16., -51.5}, {15.7, -9.}, {14.15, 0.}, {15.7, 9.},
            {21., 16.}, {29.5, 19.3}, {38.75, 20.}, {45.5, 20.}, {51., 20.},
            {58., 20.35}, {65., 21.75}, {72., 24.15}, {78.5, 27.1}};
        for (const FVector2D At : RiverCourse)
        {
            const auto Water = RenderedGroundHeight(*Owner, At, false, true);
            const auto Bed = RenderedGroundHeight(*Owner, At, true);
            TestTrue(FString::Printf(TEXT("Continuous river water over a cut bed at (%.2f, %.2f)"), At.X, At.Y),
                Water && Bed && FMath::IsNearlyEqual(*Water, -550., 4.) && *Bed < *Water - 25.);
        }
        for (const FVector2D At : {FVector2D(38.75, 20.), FVector2D(45.3, 20.), FVector2D(51., 20.)})
        {
            TestTrue(FString::Printf(TEXT("A low stock river arch straddles the channel at X=%.2f"), At.X),
                Arches.ContainsByPredicate([&](const FBox& Bounds)
                {
                    return FMath::IsNearlyEqual(Bounds.GetCenter().X, 100. * At.X, 35.) &&
                        Bounds.IsInsideOrOnXY(FVector(100. * At, 0.)) &&
                        FMath::IsNearlyEqual(Bounds.GetCenter().Y, 100. * At.Y, 45.) &&
                        Bounds.Min.Z < -540. && Bounds.Max.Z > 80.;
                }));
        }
        bool bHitMasonry = false;
        for (auto* Surface : Masonry)
        {
            const auto* Material = Surface->GetMaterial(0);
            if (!Material || Material->GetFName() != TEXT("M_FortAshlar"))
                continue;
            Surface->GetDynamicMesh()->ProcessMesh([&](const UE::Geometry::FDynamicMesh3& Mesh)
            {
                const UE::Geometry::FDynamicMeshAABBTree3 Tree(&Mesh, true);
                double ControlDistance = 0.;
                int32 ControlFace = INDEX_NONE;
                bHitMasonry |= Tree.FindNearestHitTriangle(FRay3d({3630., 2000., 350.}, FVector::ForwardVector),
                    ControlDistance, ControlFace) && ControlDistance < 300.;
                for (const double Y : {1965., 2000., 2035.})
                {
                    for (const double Z : {-500., -250.})
                    {
                        double Distance = 0.;
                        int32 Face = INDEX_NONE;
                        const bool bHit = Tree.FindNearestHitTriangle(FRay3d({3630., Y, Z}, FVector::ForwardVector),
                            Distance, Face);
                        TestTrue(TEXT("River passage is open through both curtains and staircase foundations"),
                            !bHit || Distance > 1740.);
                    }
                }
            });
        }
        TestTrue(TEXT("The river-passage rays probe the stone curtain below its upper wall"), bHitMasonry);
        const auto Moat = RenderedGroundHeight(*Owner, {34.85, 26.5});
        TestTrue(TEXT("A separate deep moat surrounds the lower gatework"), Moat && *Moat < -400.);
        Board.SetTerrain(Preset.Terrain, Preset.Field);
        TestTrue(TEXT("Switching to an ordinary field with the same dimensions removes the fortress"),
            MeshFootprints(*Owner, TEXT("FortWalkBridge")).IsEmpty() &&
            !TInlineComponentArray<USkeletalMeshComponent*>(Owner).ContainsByPredicate([](const auto* Component)
            {
                return Component->GetSkeletalMeshAsset() &&
                    Component->GetSkeletalMeshAsset()->GetFName() == TEXT("FortGatehouse");
            }));
    }
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGoldenLionDeploymentPlanTest, "RegimentBattle.Mergon.FortressDeploymentPlan", Flags)

bool FRegimentGoldenLionDeploymentPlanTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The existing battle opens in the editor"), RegimentMissionPresets::LoadBuiltIn(GoldenLion, Preset)))
        return false;
    FText Error;
    const auto Plan = BuildMissionAuthoringPreview(Preset, Error);
    if (!TestTrue(TEXT("The editor builds a tactical deployment map"), Plan && Plan->bTactical))
        return false;
    TestTrue(TEXT("Umbrelstadt keeps its northern towers at the top of the deployment map"), Plan->bPositiveYDown);
    const auto ShowsAt = [&](battle::TerrainFeature Feature, float X, float Y)
    {
        return Plan->Terrain.ContainsByPredicate([&](const battle::Obstacle& Area)
        {
            return Area.feature == Feature && X >= Area.min_x && X <= Area.max_x &&
                Y >= Area.min_y && Y <= Area.max_y;
        });
    };
    TestTrue(TEXT("The plan includes a bridge tied into the road on both banks"),
        ShowsAt(battle::TerrainFeature::Bridge, 13.f, 0.f) && ShowsAt(battle::TerrainFeature::Road, 6.f, 0.f) &&
        ShowsAt(battle::TerrainFeature::Road, 22.f, 0.f));
    TestFalse(TEXT("The road surface stops at the deck"), ShowsAt(battle::TerrainFeature::Road, 16.f, 0.f));
    TestTrue(TEXT("The deployment map marks the riverbed on both sides of the western bridge"),
        ShowsAt(battle::TerrainFeature::Barrier, 15.7f, -9.f) &&
        ShowsAt(battle::TerrainFeature::Barrier, 15.7f, 9.f) &&
        !ShowsAt(battle::TerrainFeature::Barrier, 15.7f, 0.f) &&
        ShowsAt(battle::TerrainFeature::River, 15.7f, -9.f));
    TestTrue(TEXT("The deployment map identifies the lower drawbridge separately from the moat"),
        ShowsAt(battle::TerrainFeature::Bridge, 35.f, 30.5f) &&
        !ShowsAt(battle::TerrainFeature::Barrier, 35.f, 30.5f) &&
        ShowsAt(battle::TerrainFeature::Barrier, 34.85f, 26.5f));
    for (const FVector2f At : {FVector2f(22.f, 0.f), FVector2f(40.f, 5.25f),
            FVector2f(45.5f, 13.5f), FVector2f(39.f, 30.5f)})
    {
        TestTrue(TEXT("The plan marks the bridge and all four through lanes"),
            ShowsAt(battle::TerrainFeature::Road, At.X, At.Y));
        TestFalse(TEXT("The plan leaves each of those through lanes open"),
            ShowsAt(battle::TerrainFeature::Barrier, At.X, At.Y));
    }
    TestTrue(TEXT("The plan marks tower masses and the perimeter of the three courts"),
        ShowsAt(battle::TerrainFeature::Barrier, 24.f, -5.f) && ShowsAt(battle::TerrainFeature::Barrier, 28.75f, 12.5f) &&
        ShowsAt(battle::TerrainFeature::Barrier, 50.f, 33.f) && ShowsAt(battle::TerrainFeature::Barrier, 51.f, -3.6f) &&
        ShowsAt(battle::TerrainFeature::Barrier, 45.5f, -3.6f) && ShowsAt(battle::TerrainFeature::Barrier, 51.f, 22.f));
    for (int32 Team = 0; Team < 2; ++Team)
        for (int32 Slot = 0; Slot < 10; ++Slot)
            TestTrue(FString::Printf(TEXT("The editor retains team %d company %d"), Team, Slot),
                Plan->Spawns.ContainsByPredicate([&](const FMissionAuthoringSpawn& Spawn)
                {
                    return Spawn.Slot == MissionRosterIndex(Team, Slot);
                }));
    return !HasAnyErrors();
}

#endif
