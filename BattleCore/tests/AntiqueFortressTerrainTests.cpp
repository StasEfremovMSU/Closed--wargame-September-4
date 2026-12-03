#include "battle/MarchMission.h"
#include "battle/Navigation.h"
#include "doctest.h"

TEST_CASE("navigation.antique_fortress_has_no_ground_entrance") {
    using namespace battle;
    const MarchField field{120, 76};
    const auto walls = MarchObstacles(MarchTerrain::AntiqueFortress, field);
    const auto layout = MarchFortressLayout(field);
    REQUIRE_FALSE(walls.empty());
    CHECK_FALSE(MarchHasWaterCrossings(MarchTerrain::AntiqueFortress));
    const GridNavigationService navigation(walls, .5f, 241, 153, {-60, -38, 0});
    for (const Vec3 outside : {Vec3{-18, 0, 0}, Vec3{59, 0, 0},
                               Vec3{26, -33, 0}, Vec3{26, 33, 0}}) {
        CHECK_FALSE(navigation.CanTraverse({outside, 0}, {layout.center, 0}, {1, 1}));
        CHECK_FALSE(EvaluateTerrainShot(outside, layout.center, walls).blocked);
    }
    MarchRegiment attackers{{1}, 0, {{-18, 0, 0}, 0}};
    MarchMission march({attackers}, MarchTerrain::AntiqueFortress, true, field);
    CHECK_FALSE(march.PreviewWaypoint(attackers.id, layout.center));
}

TEST_CASE("navigation.antique_fortress_cannot_walk_under_the_corner_tower") {
    using namespace battle;
    const MarchField field{120, 76};
    const auto walls = MarchObstacles(MarchTerrain::AntiqueFortress, field);
    const auto layout = MarchFortressLayout(field);
    const Vec3 under_tower = layout.center + Vec3{-layout.half_width + 1.5f, -layout.half_height - 1.5f, 0.f};
    const GridNavigationService navigation(walls, .5f, 241, 153, {-60, -38, 0});
    CHECK_FALSE(navigation.CanTraverse({under_tower, 0}, {under_tower, 0}, {1, 1}));
}

TEST_CASE("terrain.antique_fortress_ladders_reach_the_walk_from_the_courtyard") {
    using namespace battle;
    const MarchField field{300, 180};
    const auto layout = MarchFortressLayout(field);
    REQUIRE(layout.center.x > 0);
    const auto walls = MarchObstacles(MarchTerrain::AntiqueFortress, field);
    const Vec3 from_court[] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}};
    for (std::size_t side = 0; side < layout.ladder_feet.size(); ++side) {
        const auto foot = layout.ladder_feet[side];
        const auto top = layout.ladder_tops[side];
        const auto run = top - foot;
        CHECK(foot.z == 0.f);
        CHECK(top.z == doctest::Approx(4.8f)); // Deck of the authored FortWall asset.
        CHECK(Dot(from_court[side], run) > layout.wall_half_thickness);
        CHECK(std::ranges::none_of(walls, [foot](const auto &wall) {
            return TerrainAreaOverlaps(wall, {foot, 0}, .25f, .25f);
        }));
        CHECK(std::ranges::any_of(walls, [top](const auto &wall) {
            return TerrainAreaOverlaps(wall, {top, 0}, .25f, .25f);
        }));
    }
}
