#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "RegimentBattleGround.h"
#include "RegimentPalaepaphosEarthworks.h"

THIRD_PARTY_INCLUDES_START
#include "battle/MarchMission.h"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosEarthworksTest, "RegimentBattle.Presentation.PalaepaphosEarthworks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosEarthworksTest::RunTest(const FString&)
{
    using F = battle::TerrainFeature;
    using G = ERegimentGroundMaterial;
    constexpr battle::MarchField Field{200, 122};
    constexpr auto Map = battle::MarchTerrain::Palaepaphos;
    const auto Areas = battle::MarchTerrainAreas(Map, Field);
    const auto Ramp = std::ranges::find(Areas, F::RedoubtRamp, &battle::Obstacle::feature);
    if (!TestTrue(TEXT("The battle supplies the siege mound bounds"), Ramp != Areas.end()))
        return false;
    const auto Site = [&](double X, double Y)
    {
        return FVector2D(100.0 * FMath::Lerp(double(Ramp->min_x), double(Ramp->max_x), X),
            100.0 * FMath::Lerp(double(Ramp->min_y), double(Ramp->max_y), Y));
    };
    const auto Sample = [&](double X, double Y) { return RegimentPalaepaphosEarthworkAt(*Ramp, Site(X, Y)); };
    TestTrue(TEXT("The mound rises behind an excavated fosse"),
        Sample(.28, .5).HeightCm < -65.0 && Sample(.70, .5).HeightCm > 55.0);
    TestTrue(TEXT("The excavation fades at its tapered ends and side"),
        FMath::Abs(Sample(.28, .04).HeightCm) < 14.0 && FMath::Abs(Sample(.05, .5).HeightCm) < 8.0 &&
        Sample(.02, .02).Material == G::Meadow);
    TestTrue(TEXT("Paint follows the recessed floor and raised fill with soft verges"),
        Sample(.28, .5).FosseFloor > .70 && Sample(.70, .5).ExposedSoil > .65 &&
        Sample(.28, .04).ExposedSoil < .12 && Sample(.02, .02).Scree < .020);
    const FVector Origin(30.0, -235.0, 174.0);
    const FVector Bottom = Origin + FVector(Site(.28, .50), Sample(.28, .50).HeightCm);
    const FVector Eye = Bottom + FVector(-130.0, 0.0, 720.0);
    const auto Hit = RegimentGroundPoint(Eye, (Bottom - Eye).GetSafeNormal(), Origin, std::nullopt, {&*Ramp, 1});
    TestTrue(TEXT("An oblique pick reaches the visible ditch floor"), Hit && Hit->Equals(Bottom, .25));
    const auto Bank = std::ranges::find(Areas, F::RedoubtBank, &battle::Obstacle::feature);
    if (!TestTrue(TEXT("The battle supplies the detached bank bounds"), Bank != Areas.end()))
        return false;
    for (const FVector2D Margin : {FVector2D(.075, .5), FVector2D(.925, .5), FVector2D(.5, .075), FVector2D(.5, .925)})
    {
        const FVector2D Point(100.0 * FMath::Lerp(double(Bank->min_x), double(Bank->max_x), Margin.X),
            100.0 * FMath::Lerp(double(Bank->min_y), double(Bank->max_y), Margin.Y));
        const auto Ground = RegimentPalaepaphosEarthworkAt(*Bank, Point);
        TestTrue(TEXT("The bank's toes extend close to each edge of its obstacle bounds"),
            Ground.Material != G::Meadow && Ground.HeightCm > 12.0);
    }

    const auto Mesh = BuildRegimentGroundMesh(nullptr, 100.0 * Field.HalfWidth(), 100.0 * Field.HalfHeight(),
        Areas, false, false, true);
    TestTrue(TEXT("The actual ground mesh carries the deepest cut and the raised mound"),
        Mesh.GetBounds().Min.Z < -65.0 && Mesh.GetBounds().Max.Z > 55.0);
    TSet<int32> Materials;
    for (const int32 Face : Mesh.TriangleIndicesItr())
        Materials.Add(Mesh.Attributes()->GetMaterialID()->GetValue(Face));
    TestTrue(TEXT("The cut exposes compacted soil, loose stone and isolated limestone"),
        Materials.Contains(int32(G::Ditch)) && Materials.Contains(int32(G::EarthBank)) &&
        Materials.Contains(int32(G::Scree)) && Materials.Contains(int32(G::Limestone)));

    const auto Masonry = BuildRegimentPalaepaphosMasonry(nullptr, Areas);
    TestTrue(TEXT("The approach returns are formed of multiple courses of irregular individual stones"),
        Masonry.TriangleCount() > 900 && Masonry.GetBounds().Max.Z > 110.0);
    const auto Fort = battle::MarchFortressLayout(Field, Map);
    const double GateYcm = 100.0 * (Fort.center.y + Fort.gate_y_offset);
    bool bAllBounded = true;
    bool bUnderWallCameraCrest = true;
    for (const int32 Vertex : Masonry.VertexIndicesItr())
    {
        const FVector Point = Masonry.GetVertex(Vertex);
        if (FMath::Abs(Point.Y - GateYcm) < 310.0)
            return TestTrue(TEXT("The approach masonry and rubble leave the ram corridor empty"), false);
        bAllBounded &= std::ranges::any_of(Areas, [&](const auto& Area)
        {
            return (Area.feature == F::StoneWall || Area.feature == F::RedoubtRamp || Area.feature == F::RedoubtBank) &&
                Point.X >= 100.0 * Area.min_x && Point.X <= 100.0 * Area.max_x &&
                Point.Y >= 100.0 * Area.min_y && Point.Y <= 100.0 * Area.max_y;
        });
        for (const auto& Area : Areas)
            if (Area.feature == F::StoneWall &&
                Point.X >= 100.0 * Area.min_x && Point.X <= 100.0 * Area.max_x &&
                Point.Y >= 100.0 * Area.min_y && Point.Y <= 100.0 * Area.max_y)
                bUnderWallCameraCrest &= Point.Z <= RegimentPalaepaphosWallCrestCm(Area) + .01;
    }
    TestTrue(TEXT("All handmade stones stay in their authored approach areas"), bAllBounded);
    TestTrue(TEXT("The officer camera's crest envelope contains the actual wall stones"), bUnderWallCameraCrest);
    return !HasAnyErrors();
}
#endif
