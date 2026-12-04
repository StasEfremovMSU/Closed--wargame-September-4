#include "RegimentFieldScenery.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFieldSceneryDressingTest, "RegimentBattle.Presentation.FieldSceneryDressing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFieldSceneryDressingTest::RunTest(const FString&)
{
    using Map = battle::MarchTerrain;
    using Feature = battle::TerrainFeature;
    const auto Ground = [](const FVector2D& Point) { return Point.X * .06 + Point.Y * .03; };

    FRegimentFieldScenery Grove;
    const battle::Obstacle Woods{-24.f, -9.f, 24.f, 10.f, false, Feature::Forest};
    Grove.TerrainArea(Map::Poltava, Woods, {}, Ground);
    const auto* Shrubs = Grove.Instances.Find(TEXT("HazelShrub"));
    const auto* Pebbles = Grove.Instances.Find(TEXT("FieldFlints"));
    TestTrue(TEXT("A large grove has visible groups of shrubs and stones"),
        Shrubs && Pebbles && Shrubs->Num() >= 15 && Pebbles->Num() >= 15);
    TestEqual(TEXT("Visual infill preserves the existing shrub cover"), int32(Grove.ScreenCover.size()), 9);

    FRegimentFieldScenery Verges;
    const battle::Obstacle Road{-56.f, -2.f, 56.f, 2.f, false, Feature::Road};
    const battle::Obstacle Stream{-6.f, -25.f, 6.f, 25.f, false, Feature::River};
    const battle::Obstacle Areas[] = {Road, Stream};
    TestFalse(TEXT("Verge decoration leaves road rendering to the caller"),
        Verges.TerrainArea(Map::Waterloo, Road, Areas, Ground));
    const auto* Stones = Verges.Instances.Find(TEXT("FieldFlints"));
    if (!TestNotNull(TEXT("The road has visible stone groups on its verges"), Stones))
        return false;
    TestTrue(TEXT("Several verges along the road carry detail"), Stones->Num() >= 6);
    for (const FTransform& Stone : *Stones)
    {
        const auto Point = Stone.GetLocation();
        TestTrue(TEXT("Stones clear the road and the stream crossing"),
            FMath::Abs(Point.Y) > 250. && FMath::Abs(Point.X) > 700.);
        TestTrue(TEXT("Verge stones follow the sloping terrain"),
            FMath::Abs(Point.Z - Ground(FVector2D(Point.X, Point.Y))) < 6.);
    }
    TestTrue(TEXT("Verge props do not add tactical cover"), Verges.ScreenCover.empty());
    return !HasAnyErrors();
}

#endif
