#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentGrassPresentation.h"

#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "StaticMeshResources.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBattlefieldGrassTest, "RegimentBattle.Presentation.BattlefieldGrass",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBattlefieldGrassTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    using F = battle::TerrainFeature;
    const battle::MarchField SmallField{120, 76};
    const battle::Obstacle Areas[] = {
        {-60.f, -3.f, 60.f, 3.f, false, F::Road},
        {-4.f, -38.f, 4.f, 38.f, true, F::River},
        {-42.f, 12.f, -11.f, 32.f, false, F::PloughedField},
        {20.f, -32.f, 49.f, -14.f, false, F::Marsh}
    };
    const auto Hill = battle::MarchHill(T::Hill, SmallField);
    const auto Grass = BuildRegimentGrassTransforms(T::Hill, SmallField, &Hill.value(), Areas);
    const auto Repeated = BuildRegimentGrassTransforms(T::Hill, SmallField, &Hill.value(), Areas);
    TestTrue(TEXT("The meadow receives ample grass"), Grass.Num() > 650);
    TestEqual(TEXT("Repeat generation yields the same count"), Repeated.Num(), Grass.Num());

    bool bRaised = false;
    for (int32 Index = 0; Index < Grass.Num(); ++Index)
    {
        const FVector Point = Grass[Index].GetLocation();
        if (!Repeated.IsValidIndex(Index) || !Grass[Index].Equals(Repeated[Index], 0.0))
            return TestTrue(TEXT("Grass placement is deterministic"), false);
        if (FMath::Abs(Point.X) >= 6000.0 || FMath::Abs(Point.Y) >= 3800.0)
            return TestTrue(TEXT("Every clump stays inside the field"), false);
        for (const auto& Area : Areas)
            if (Point.X > 100.0 * Area.min_x - 60.0 && Point.X < 100.0 * Area.max_x + 60.0 &&
                Point.Y > 100.0 * Area.min_y - 60.0 && Point.Y < 100.0 * Area.max_y + 60.0)
                return TestTrue(TEXT("Clumps leave clearance at roads, water, crops and marsh"), false);

        const double Surface = 100.0 * battle::HillHeight(*Hill, {float(Point.X / 100), float(Point.Y / 100), 0.f});
        if (Point.Z > Surface || Point.Z < Surface - 10.0)
            return TestTrue(TEXT("Roots are sunk into the hill rather than floating above it"), false);
        bRaised |= Point.Z > 100.0;
    }
    TestTrue(TEXT("Grass follows the rising terrain"), bRaised);

    auto RenderedGround = BuildRegimentGroundMesh(nullptr, 6000.0, 3800.0, {});
    for (const int32 Id : RenderedGround.VertexIndicesItr())
    {
        const auto Point = RenderedGround.GetVertex(Id);
        RenderedGround.SetVertex(Id, FVector(Point.X, Point.Y, 125.0 + Point.X * .012));
    }
    const auto SurveyGrass = BuildRegimentGrassTransforms(T::Borodino, SmallField, nullptr, {}, {}, &RenderedGround);
    TestTrue(TEXT("The surveyed meadow received grass"), !SurveyGrass.IsEmpty());
    for (const auto& Tuft : SurveyGrass)
    {
        const double Depth = 125.0 + Tuft.GetLocation().X * .012 - Tuft.GetLocation().Z;
        if (Depth < 0.0 || Depth > 7.0)
            return TestTrue(TEXT("Grass roots sit just inside the rendered triangles"), false);
    }

    const auto RiverAreas = battle::MarchTerrainAreas(T::River, SmallField);
    const auto River = BuildRegimentGrassTransforms(T::River, SmallField, nullptr, RiverAreas);
    TestTrue(TEXT("Grass grows on the river meadows"), !River.IsEmpty());
    for (const auto& Instance : River)
        if (FMath::Abs(Instance.GetLocation().X) < 100.0 * battle::MarchRiverHalfWidth + 60.0)
            return TestTrue(TEXT("The entire river channel and its crossings are clear"), false);

    for (const auto Winter : {T::Peipus, T::Narva})
        TestTrue(TEXT("Snow and ice have no green grass"),
            BuildRegimentGrassTransforms(Winter, {600, 400}, nullptr, {}).IsEmpty());
    TestTrue(TEXT("Fraustadt's winter terrain also stays clear of green grass"),
        BuildRegimentGrassTransforms(T::Fraustadt, {600, 400}, nullptr, {}).IsEmpty());
    const auto Large = BuildRegimentGrassTransforms(T::Waterloo, {600, 400}, nullptr, {});
    TestTrue(TEXT("A large battlefield has gaps and stays under the 12,000-clump budget"),
        Large.Num() > 6500 && Large.Num() < 11000);
    TestTrue(TEXT("Grass is culled outside the near camera view"), RegimentGrassCullDistanceCm <= 5200);
    const auto Details = BuildRegimentMeadowDetails(T::Waterloo, Large, {});
    TestTrue(TEXT("Grassland has sparse, budgeted seed heads"),
        Details.SeedHeads.Num() > 100 && Details.SeedHeads.Num() <= 720);
    TestTrue(TEXT("Warm terrain receives a small batch of butterflies"),
        Details.Butterflies.Num() > 10 && Details.Butterflies.Num() <= 48);
    TestTrue(TEXT("Autumn Borodino receives seed heads with no butterflies"),
        BuildRegimentMeadowDetails(T::Borodino, Large, {}).Butterflies.IsEmpty() &&
        !BuildRegimentMeadowDetails(T::Borodino, Large, {}).SeedHeads.IsEmpty());
    const battle::Obstacle Flood{-310.f, -210.f, 310.f, 210.f, true, F::River};
    const auto Wet = BuildRegimentMeadowDetails(T::Waterloo, Large, {&Flood, 1});
    TestTrue(TEXT("The meadow detail layer skips flooded ground"),
        Wet.Butterflies.IsEmpty() && Wet.SeedHeads.IsEmpty());

    auto* Material = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/Battle/Materials/Terrain/M_RegimentMeadow.M_RegimentMeadow"));
    if (!TestNotNull(TEXT("The bundled grass material is available"), Material))
        return false;
    UStaticMesh* Mesh = MakeRegimentGrassMesh(*GetTransientPackage(), *Material);
    if (!TestNotNull(TEXT("The single opaque tuft mesh builds"), Mesh))
        return false;
    const auto& Lods = Mesh->GetRenderData()->LODResources;
    return TestTrue(TEXT("The single-section clump covers a metre with varied silhouettes under a low triangle budget"),
        Lods.Num() == 1 && Lods[0].Sections.Num() == 1 &&
        Lods[0].GetNumTriangles() >= 20 && Lods[0].GetNumTriangles() <= 28 &&
        Mesh->GetBounds().BoxExtent.X >= 55.0 && Mesh->GetBounds().BoxExtent.Z >= 28.0);
}
#endif
