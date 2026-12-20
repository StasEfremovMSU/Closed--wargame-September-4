#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentGrassPresentation.h"
#include "RegimentHillPresentation.h"
#include "RegimentLandscapePresentation.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "StaticMeshResources.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBorodinoLandscapeTest, "RegimentBattle.Presentation.BorodinoLandscape",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBorodinoLandscapeTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    using F = battle::TerrainFeature;
    const battle::MarchField Field{540, 360};
    const auto Hill = battle::MarchHill(T::Borodino, Field);
    const auto NativeAreas = battle::MarchTerrainAreas(T::Borodino, Field);
    const auto SceneryAreas = RegimentVisualTerrainAreas(T::Borodino, Field);
    if (!TestTrue(TEXT("Borodino includes the underlying battlefield relief and adds agricultural plots"),
            Hill.has_value() && SceneryAreas.size() > NativeAreas.size()))
        return false;
    for (size_t Index = NativeAreas.size(); Index < SceneryAreas.size(); ++Index)
    {
        const auto& Area = SceneryAreas[Index];
        TestTrue(TEXT("New surface features are visual-only crops or copse regions"),
            !Area.blocks_projectiles && (Area.feature == F::PloughedField || Area.feature == F::Forest));
    }
    const battle::MarchField BattleField{820, 535};
    const auto BattleHill = battle::MarchHill(T::Borodino, BattleField);
    const auto BattleAreas = RegimentVisualTerrainAreas(T::Borodino, BattleField);
    const auto NativeBattleAreas = battle::MarchTerrainAreas(T::Borodino, BattleField);
    int32 BatteryCopses = 0;
    for (size_t Index = NativeBattleAreas.size(); Index < BattleAreas.size(); ++Index)
    {
        const auto& Area = BattleAreas[Index];
        if (Area.feature != F::Forest)
            continue;
        const FVector2D Center((Area.min_x + Area.max_x) * .5, (Area.min_y + Area.max_y) * .5);
        const double FromBattery = FVector2D::Distance(Center, FVector2D(17, 0));
        BatteryCopses += Center.X > 0.0 && FromBattery >= 45.0 && FromBattery <= 70.0 ? 1 : 0;
    }
    TestEqual(TEXT("Two cosmetic copses frame the battery approach"), BatteryCopses, 2);

    if (!TestTrue(TEXT("The live battle board has its own height profile"), BattleHill.has_value()))
        return false;
    auto Ground = BuildRegimentGroundMesh(&*BattleHill, BattleField.HalfWidth() * 100.,
        BattleField.HalfHeight() * 100., BattleAreas);
    const int32 OriginalFaces = Ground.TriangleCount();
    ApplyRegimentBorodinoGroundPattern(Ground, BattleAreas);
    TestEqual(TEXT("Meadow and crop variations add no new triangles"), Ground.TriangleCount(), OriginalFaces);
    TSet<int32> Tones;
    for (const int32 Face : Ground.TriangleIndicesItr())
    {
        const int32 Material = Ground.Attributes()->GetMaterialID()->GetValue(Face);
        if (Material >= RegimentBorodinoFirstGroundTone)
            Tones.Add(Material);
    }
    TestEqual(TEXT("Both meadow shades and both crop stripe tints are present"), Tones.Num(), 4);

    const auto Tracks = BuildRegimentBorodinoTracks(Field);
    TestEqual(TEXT("Only two extra foot-cart tracks"), Tracks.Num(), 2);
    const auto Roads = BuildRegimentScenicTrackMesh(&*Hill, Tracks);
    TestTrue(TEXT("Both tracks render an economical continuous ground ribbon"),
        Roads.TriangleCount() >= 120 && Roads.TriangleCount() < 1800 && Roads.IsCompact());
    TestTrue(TEXT("Road surfaces have a continuous textured material"),
        Roads.HasAttributes() && Roads.Attributes()->GetMaterialID() != nullptr);
    double MinHeight = TNumericLimits<double>::Max(), MaxHeight = -MinHeight;
    for (const int32 Id : Roads.VertexIndicesItr())
    {
        const FVector At = Roads.GetVertex(Id);
        const double Z = 100.0 * battle::HillHeight(*Hill, {float(At.X / 100.0), float(At.Y / 100.0), 0.f});
        MinHeight = FMath::Min(MinHeight, Z);
        MaxHeight = FMath::Max(MaxHeight, Z);
        if (!FMath::IsNearlyEqual(At.Z - Z, RegimentScenicRoadLiftCm, .20))
            return TestTrue(TEXT("Every road cross-section follows the ground"), false);
    }
    TestTrue(TEXT("Road paths traverse actual terrain relief"), MaxHeight > MinHeight + 90.0);
    const auto Grass = BuildRegimentGrassTransforms(T::Borodino, Field, &*Hill, SceneryAreas, Tracks);
    const auto Repeated = BuildRegimentGrassTransforms(T::Borodino, Field, &*Hill, SceneryAreas, Tracks);
    TestTrue(FString::Printf(TEXT("Sparse clumps stay under the Borodino draw budget (%d)"), Grass.Num()),
        Grass.Num() >= 180 && Grass.Num() <= 2300);
    const auto NativeTracks = BuildRegimentBorodinoTracks(BattleField);
    const auto NativeGrass = BuildRegimentGrassTransforms(T::Borodino, BattleField, &*BattleHill, BattleAreas,
        NativeTracks, &Ground);
    TestTrue(FString::Printf(TEXT("The rendered native-size field stays under the same draw budget (%d)"), NativeGrass.Num()),
        NativeGrass.Num() >= 180 && NativeGrass.Num() <= 2300);
    int32 NativeLow = 0, NativeHigh = 0;
    for (const auto& Tuft : NativeGrass)
    {
        NativeLow += Tuft.GetScale3D().Z < .60;
        NativeHigh += Tuft.GetScale3D().Z > 1.;
    }
    TestTrue(TEXT("The rendered native-size field has both short tufts and taller patches"), NativeLow > 25 && NativeHigh > 20);
    AddInfo(FString::Printf(TEXT("Borodino clumps: %d on 540 x 360 and %d on the rendered 820 x 535 field, with %d low and %d high"),
        Grass.Num(), NativeGrass.Num(), NativeLow, NativeHigh));
    if (!TestEqual(TEXT("Grass placement repeats the same number of clumps"), Grass.Num(), Repeated.Num()))
        return false;
    for (int32 Index = 0; Index < Grass.Num(); ++Index)
        if (!Grass[Index].Equals(Repeated[Index], 0.0))
            return TestTrue(TEXT("Grass placement and sizing are deterministic"), false);
    int32 Tall = 0, Short = 0;
    for (const auto& Tuft : Grass)
    {
        if (Tuft.GetScale3D().Z < .6)
            ++Short;
        else
            ++Tall;
        const auto Point = Tuft.GetLocation();
        if (RegimentNearScenicTrack(FVector2D(Point.X, Point.Y), Tracks, 85.0))
            return TestTrue(TEXT("The visual roads are clear of grass"), false);
    }
    TestTrue(TEXT("The grass map includes both sparse low tufts and taller patches"), Tall > 20 && Short > 25);
    auto* Basic = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (!TestNotNull(TEXT("Stock terrain material"), Basic))
        return false;
    const auto* Canopy = MakeRegimentFacetedCanopy(*GetTransientPackage(), *Basic);
    if (!TestNotNull(TEXT("The faceted broadleaf canopy builds"), Canopy))
        return false;
    const auto& Lods = Canopy->GetRenderData()->LODResources;
    if (!TestEqual(TEXT("The procedural canopy builds one LOD"), Lods.Num(), 1))
        return false;
    const auto& Lod = Lods[0];
    TestTrue(TEXT("Broadleaf instances render a single low-poly canopy"),
        Lod.Sections.Num() == 1 && Lod.GetNumTriangles() >= 12 && Lod.GetNumTriangles() <= 32);
    return !HasAnyErrors();
}
#endif
