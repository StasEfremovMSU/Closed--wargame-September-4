#include "battle/MarchMission.h"
#include "battle/Navigation.h"
#include "doctest.h"

TEST_CASE("navigation.palaepaphos_rear_houses_leave_the_wall_lane_clear") {
    using namespace battle;
    const MarchField field{200, 122};
    constexpr auto terrain = MarchTerrain::Palaepaphos;
    const auto obstacles = MarchObstacles(terrain, field);
    const GridNavigationService grid(obstacles, .5f, 401, 245, {-100, -61, 0});
    CHECK_FALSE(grid.CanTraverse({{76, -39, 0}, 0}, {{84, -39, 0}, 0}, {1, 1}));
    CHECK(EvaluateTerrainShot({73, -39, 0}, {86, -39, 0}, obstacles).blocked);
    CHECK(grid.CanTraverse({{68, -49, 0}, 0}, {{68, 51, 0}, 0}, {2, 2}));
    CHECK(grid.CanTraverse({{66, 7, 0}, 0}, {{98, 7, 0}, 0}, {2, 2}));
    const auto fort = MarchFortressLayout(field, terrain);
    CHECK(FortressHasLineOfFire(fort, {66, 7, 0}, {98, 7, 0}, obstacles));
}

TEST_CASE("navigation.palaepaphos dogleg remains sealed until both gates open") {
    using namespace battle;
    const MarchField field{200, 122};
    constexpr auto terrain = MarchTerrain::Palaepaphos;
    const auto areas = MarchTerrainAreas(terrain, field);
    CHECK_FALSE(MarchHasWaterCrossings(terrain));
    CHECK(std::ranges::any_of(areas, [](const auto &area) { return area.feature == TerrainFeature::RedoubtRamp; }));
    CHECK(std::ranges::any_of(areas, [](const auto &area) { return area.feature == TerrainFeature::StoneWall; }));
    const auto layout = MarchFortressLayout(field, terrain);
    const auto generic = MarchFortressLayout(field);
    CHECK(layout.half_height > generic.half_height);
    CHECK(layout.half_width < generic.half_width);
    const auto segments = MarchFortressSegments(layout);
    const auto gate = std::ranges::find(segments, SiegeSegmentKind::Gate, &SiegeSegmentSpec::kind);
    const auto outer = std::ranges::find(segments, SiegeSegmentKind::OuterGate, &SiegeSegmentSpec::kind);
    REQUIRE(gate != segments.end());
    REQUIRE(outer != segments.end());
    const float gate_y = (gate->bounds.min_y + gate->bounds.max_y) * .5f;
    const float outer_y = (outer->bounds.min_y + outer->bounds.max_y) * .5f;
    CHECK(gate_y > layout.center.y + 3.f);
    const Vec3 origin{-field.HalfWidth(), -field.HalfHeight(), 0};
    const Pose outside{{outer->bounds.min_x - 30.f, outer_y, 0}, 0};
    const Pose courtyard{{layout.center.x, gate_y, 0}, 0};
    auto obstacles = MarchObstacles(terrain, field);
    const GridNavigationService closed(obstacles, .5f, 401, 245, origin);
    const PathRequest request{outside, courtyard.position, {1, 1}};
    CHECK(closed.FindPath(request).status == Status::NoPath);
    CHECK(std::erase(obstacles, outer->bounds) == 1);
    const GridNavigationService outer_breached(obstacles, .5f, 401, 245, origin);
    CHECK(outer_breached.FindPath(request).status == Status::NoPath);
    CHECK(std::erase(obstacles, gate->bounds) == 1);
    const GridNavigationService breached(obstacles, .5f, 401, 245, origin);
    const auto route = breached.FindPath(request);
    REQUIRE(route.status == Status::Ok);
    REQUIRE_FALSE(route.waypoints.empty());
    CHECK(route.waypoints.back().position == courtyard.position);
    CHECK(std::ranges::any_of(route.waypoints, [outer_y](const Pose &waypoint) {
        return waypoint.position.y > outer_y + 1.f;
    }));
}

TEST_CASE("navigation.palaepaphos northern ladder company fits between the return and the bank") {
    using namespace battle;
    const MarchField field{200, 122};
    const auto obstacles = MarchObstacles(MarchTerrain::Palaepaphos, field);
    const GridNavigationService grid(obstacles, .5f, 401, 245, {-100, -61, 0});
    CHECK(grid.CanTraverse({{5, 23, 0}, 0}, {{20, 23, 0}, 0}, {6, 4}));
    CHECK_FALSE(grid.CanTraverse({{5, 17, 0}, 0}, {{20, 17, 0}, 0}, {1, 1}));
    CHECK_FALSE(grid.CanTraverse({{5, 30, 0}, 0}, {{22, 30, 0}, 0}, {1, 1}));
}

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

TEST_CASE("navigation.antique_fortress_gate_is_the_only_barrier_in_its_opening") {
    using namespace battle;
    const MarchField field{160, 108};
    const auto layout = MarchFortressLayout(field);
    auto obstacles = MarchObstacles(MarchTerrain::AntiqueFortress, field);
    const auto segments = MarchFortressSegments(layout);
    const auto closed = std::ranges::find(segments, SiegeSegmentKind::Gate, &SiegeSegmentSpec::kind);
    REQUIRE(closed != segments.end());
    const auto gate = closed->bounds;
    CHECK(std::erase(obstacles, gate) == 1);
    const GridNavigationService navigation(obstacles, .5f, 321, 217, {-80, -54, 0});
    CHECK(navigation.CanTraverse({{gate.min_x - 2.f, layout.center.y, 0.f}, 0.f},
                                 {layout.center, 0.f}, {1.f, 1.f}));
    CHECK_FALSE(navigation.CanTraverse({{gate.min_x - 2.f, layout.center.y + 3.f, 0.f}, 0.f},
                                       {{layout.center.x, layout.center.y + 3.f, 0.f}, 0.f}, {1.f, 1.f}));
    CHECK(std::ranges::none_of(MarchTerrainAreas(MarchTerrain::AntiqueFortress, field), [](const auto &area) {
        return area.feature == TerrainFeature::Road;
    }));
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
