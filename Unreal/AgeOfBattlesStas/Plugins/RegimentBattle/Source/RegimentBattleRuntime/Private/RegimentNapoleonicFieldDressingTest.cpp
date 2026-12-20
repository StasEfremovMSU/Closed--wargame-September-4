#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "RegimentHillPresentation.h"
#include "RegimentLandscapePresentation.h"
#include "RegimentMarchBoard.h"

#include <algorithm>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentNapoleonicFieldDressingTest, "RegimentBattle.Presentation.NapoleonicFieldDressing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentNapoleonicFieldDressingTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    using F = battle::TerrainFeature;
    struct FSite
    {
        T Terrain;
        battle::MarchField Field;
        FName LowAccent;
        FName UprightAccent;
    };
    const FSite Sites[] = {
        {T::Austerlitz, {790, 510}, TEXT("Snowbank"), TEXT("Sedge")},
        {T::Borodino, {820, 535}, TEXT("FieldFlints"), TEXT("MeadowTuft")},
        {T::Waterloo, {790, 535}, TEXT("MeadowTuft"), TEXT("HazelShrub")},
        {T::Wachau, {820, 535}, TEXT("FieldFlints"), TEXT("MeadowTuft")},
        {T::Marengo, {790, 510}, TEXT("ShaleChips"), TEXT("DryThorn")},
    };
    UPackage* Package = CreatePackage(TEXT("/Game/Battle/Maps/UEDPIE_153_RegimentField"));
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("NapoleonicAccentWorld"), Package);
    World->StreamingLevelsPrefix = TEXT("UEDPIE_153_");
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    AActor* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector, false);
        const FGuid Custom(0x788422DD, 0x9AB54474, 0xA6FB874D, 0x54BD6622);
        for (const auto& Site : Sites)
        {
            const FVector2D Half(100. * Site.Field.HalfWidth(), 100. * Site.Field.HalfHeight());
            const FString Map = FString::Printf(TEXT("Napoleonic map %d"), int32(Site.Terrain));
            const auto Collect = [&](FName Name)
            {
                TArray<FTransform> Instances;
                for (const auto* Component : TInlineComponentArray<UInstancedStaticMeshComponent*>(Owner))
                {
                    if (!Component->GetStaticMesh() || Component->GetStaticMesh()->GetFName() != Name)
                        continue;
                    for (int32 I = 0; I < Component->GetInstanceCount(); ++I)
                    {
                        FTransform Transform;
                        if (!Component->GetInstanceTransform(I, Transform, true))
                            continue;
                        const FVector P = Transform.GetLocation();
                        if (FMath::Abs(P.X) < Half.X && FMath::Abs(P.Y) < Half.Y)
                            Instances.Add(Transform);
                    }
                }
                return Instances;
            };
            Board.SetTerrain(Site.Terrain, Site.Field, Custom);
            const auto BaseLow = Collect(Site.LowAccent);
            const auto BaseUpright = Collect(Site.UprightAccent);
            const auto CustomCover = Board.GetScreenCover();
            const std::vector<battle::SceneryCover> BaseCover(CustomCover.begin(), CustomCover.end());
            Board.SetTerrain(Site.Terrain, Site.Field);
            TestTrue(Map + TEXT(" preserves all tactical cover positions and radii"), std::ranges::equal(
                Board.GetScreenCover(), BaseCover, [](const auto& A, const auto& B)
                {
                    return A.center == B.center && A.radius == B.radius;
                }));

            const auto Areas = RegimentVisualTerrainAreas(Site.Terrain, Site.Field);
            const auto Hill = battle::MarchHill(Site.Terrain, Site.Field);
            const auto Core = BuildRegimentGroundMesh(Hill ? &*Hill : nullptr, Half.X, Half.Y, Areas);
            const auto Tracks = Site.Terrain == T::Borodino ? BuildRegimentBorodinoTracks(Site.Field)
                : TArray<FRegimentScenicTrack>{};
            const UE::Geometry::FDynamicMeshAABBTree3 Ground(&Core, true);
            const double RayZ = Core.GetBounds().Max.Z + 50.;
            for (const auto& [Name, Base] : {std::pair{Site.LowAccent, &BaseLow}, std::pair{Site.UprightAccent, &BaseUpright}})
            {
                auto Instances = Collect(Name);
                Instances.RemoveAll([&](const FTransform& Instance)
                {
                    return Base->ContainsByPredicate([&](const FTransform& Prior) { return Prior.Equals(Instance); });
                });
                TestTrue(Map + TEXT(" batches visible groups of ") + Name.ToString() + FString::Printf(TEXT(" (%d)"), Instances.Num()),
                    Instances.Num() >= 8 && Instances.Num() <= 110);
                bool bClear = true, bGrounded = true;
                for (const FTransform& Instance : Instances)
                {
                    const FVector P = Instance.GetLocation();
                    for (const auto& Area : Areas)
                    {
                        if (Area.feature == F::Forest || Area.feature == F::PloughedField)
                            continue;
                        const FBox2D Bounds({100. * Area.min_x, 100. * Area.min_y}, {100. * Area.max_x, 100. * Area.max_y});
                        bClear &= !Bounds.ExpandBy(165.).IsInside(FVector2D(P));
                    }
                    bClear &= !RegimentNearScenicTrack(FVector2D(P), Tracks, 165.);
                    if (Site.Terrain == T::Borodino && P.X < -.88 * Half.X)
                        bClear &= FMath::Abs(P.Y - .28 * Half.Y) > .01 * Half.Y + 165.;
                    double Time = 0.;
                    int32 Triangle = INDEX_NONE;
                    const double RayDepth = RayZ - P.Z;
                    bGrounded &= Ground.FindNearestHitTriangle(FRay3d({P.X, P.Y, RayZ}, -FVector::UpVector), Time, Triangle) &&
                        RayDepth - Time >= -2. && RayDepth - Time <= 50.;
                }
                TestTrue(Map + TEXT(" keeps its water, roads and earthworks clear"), bClear);
                TestTrue(Map + TEXT(" grounds the accents against the rendered mesh"), bGrounded);
            }
            if (Site.Terrain == T::Wachau)
            {
                const battle::Obstacle Paint[] = {{14.f, 19.f, 32.f, 22.f, false, F::Road}};
                Board.SetTerrain(Site.Terrain, Site.Field, {}, Paint);
                TestEqual(TEXT("Painted Wachau keeps its original field accents"), Collect(Site.LowAccent).Num(), BaseLow.Num());
            }
        }
    }
    World->DestroyWorld(false);
    GEngine->DestroyWorldContext(World);
    return !HasAnyErrors();
}
#endif
