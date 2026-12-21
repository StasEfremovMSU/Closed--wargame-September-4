#include "RegimentFieldScenery.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "RegimentMergon.h"

#include <algorithm>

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGoldenLionFortressScaleTest, "RegimentBattle.Mergon.FortressScale",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentGoldenLionFortressScaleTest::RunTest(const FString&)
{
    const FGuid GoldenLion(0x18627BCD, 0x68974E3C, 0xA25685F0, 0x263244F1);
    const auto* Layout = RegimentMergon::FindLayout(GoldenLion);
    if (!TestTrue(TEXT("Golden Lion supplies its authored fortress"), Layout && Layout->Fortress))
        return false;
    const auto& Fort = *Layout->Fortress;
    std::vector<battle::Obstacle> Areas;
    RegimentMergon::AppendTerrain(GoldenLion, Areas);
    FRegimentFieldScenery Scenery;
    Scenery.Mergon(*Layout, battle::MarchTerrain::OpenField, Areas,
        [&](const FVector2D& At) { return Fort.GroundHeightCm(At); });

    const auto* Towers = Scenery.Instances.Find(TEXT("AntiqueFortress/FortTowerHighEnd"));
    TestTrue(TEXT("The northwest tower grows to 110 percent in every dimension and meets the widened court"),
        Towers && Towers->ContainsByPredicate([](const FTransform& Tower)
        {
            return Tower.GetLocation().Equals(FVector(2450.5, -550., 605.), .1) &&
                Tower.GetScale3D().Equals(FVector(1.1), .001);
        }));
    const auto* Walls = Scenery.Instances.Find(TEXT("AntiqueFortress/FortWallHigh"));
    TestTrue(TEXT("The high walls grow in depth and height as well as along the perimeter"), Walls &&
        Walls->ContainsByPredicate([](const FTransform& Wall)
        {
            return FMath::IsNearlyEqual(Wall.GetScale3D().Y, 1.1, .001) &&
                FMath::IsNearlyEqual(Wall.GetScale3D().Z, 1.1, .001);
        }));
    TestTrue(TEXT("The west gatehouse enlarges around the original entry axis"), Scenery.OpenFortressGatehouse &&
        Scenery.OpenFortressGatehouse->GetLocation().Equals(FVector(1895., 0., -20.9), .1) &&
        Scenery.OpenFortressGatehouse->GetScale3D().Equals(FVector(1.188, .748, 1.1), .001));
    TestTrue(TEXT("The higher upper court is walkable at its expanded eastern edge"),
        FMath::IsNearlyEqual(Fort.WalkingHeightCm({5420., 550.}), 1254., .1));
    const auto Blocked = [&](float X, float Y)
    {
        return std::ranges::any_of(Areas, [&](const battle::Obstacle& Area)
        {
            return battle::TerrainBlocksMovement(Area) && X >= Area.min_x && X <= Area.max_x &&
                Y >= Area.min_y && Y <= Area.max_y;
        });
    };
    TestTrue(TEXT("The expanded eastern drum blocks troops along its widened footprint"), Blocked(56.7f, -3.96f));
    TestTrue(TEXT("Both drawbridge lanes stay open through their resized crossings"),
        !Blocked(15.375f, 0.f) && !Blocked(36.605f, 33.55f));
    TestTrue(TEXT("The lower drawbridge joins the moat banks at the rescaled deck height"),
        FMath::IsNearlyEqual(Fort.WalkingHeightCm({3660.5, 3355.}), 8.8, .1) &&
            Fort.GroundHeightCm({3660.5, 3355.}) < -400.);
    return !HasAnyErrors();
}

#endif
