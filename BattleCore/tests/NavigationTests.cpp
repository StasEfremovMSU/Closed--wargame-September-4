#include "JsonBindings.h"
#include "TestSupport.h"
#include "battle/Formation.h"
#include "battle/MarchMission.h"
#include "battle/Spatial.h"
#include "doctest.h"
#include <limits>
using namespace battle;
namespace {
class CountingBridgeGrid : public GridNavigationService {
  public:
    explicit CountingBridgeGrid(const Scenario &scenario)
        : GridNavigationService(scenario.obstacles, 1.f, 301, 161, {-150.f, -80.f, 0.f}) {}

    PathResult FindPath(const PathRequest &request) const override {
        ++searches;
        return GridNavigationService::FindPath(request);
    }

    mutable unsigned searches{};
};

Scenario BridgeDuel(Pose start, Pose enemy) {
    auto scenario = test::Duel();
    scenario.field_bounds = TerrainFieldBounds{150.f, 80.f};
    scenario.obstacles = MarchTerrainAreas(MarchTerrain::SinenaBridge, MarchField{300, 160});
    // The UE mission avoids the normal crossing formation changes by marking the span as road.
    for (auto &area : scenario.obstacles)
        if (area.feature == TerrainFeature::Bridge)
            area.feature = TerrainFeature::Road;
    scenario.regiments[0].pose = scenario.units[0].pose = start;
    scenario.regiments[1].pose = scenario.units[1].pose = enemy;
    return scenario;
}
} // namespace

TEST_CASE("navigation.Sinena ground attack on an elevated tower avoids a grid search") {
    auto scenario = BridgeDuel({{82.f, -14.f, 0.f}, Pi}, {{63.6f, -14.f, 11.f}, 0.f});
    scenario.regiments[1].wall_detachment = true;
    scenario.regiments[1].speed = 0.f;
    scenario.regiments[1].formation = {5, .82f, .29f};
    const auto defender = scenario.units[1];
    for (uint64_t id = 3; id <= 21; ++id) {
        scenario.units.push_back(defender);
        scenario.units.back().id = {id};
    }
    const auto world = CreateWorld(scenario, 42);
    REQUIRE(world);
    const CountingBridgeGrid navigation(scenario);
    const auto &moving = world.value.regiments[0];
    const auto &tower = world.value.regiments[1];
    CHECK(FindAttackRoute(navigation, world.value, moving, tower.pose, tower.id).status == Status::NoPath);
    CHECK(navigation.searches == 0);
}

TEST_CASE("navigation.Sinena ground attack stages through the bridge opening with a swept route") {
    const auto scenario = BridgeDuel({{80.f, 34.f, 0.f}, Pi}, {{45.f, 0.f, 0.f}, 0.f});
    const auto world = CreateWorld(scenario, 42);
    REQUIRE(world);
    const CountingBridgeGrid navigation(scenario);
    const auto &moving = world.value.regiments[0];
    const auto &enemy = world.value.regiments[1];
    const auto footprint = Footprint(moving);
    CHECK_FALSE(navigation.CanTraverse(moving.pose, {{48.f, 0.f, 0.f}, Pi}, footprint));
    const auto route = FindAttackRoute(navigation, world.value, moving, enemy.pose, enemy.id);
    REQUIRE(route.status == Status::Ok);
    REQUIRE(route.waypoints.size() > 1);
    CHECK(navigation.searches == 0);
    const std::array occupied{FormationBlock{enemy.pose, Footprint(enemy)}};
    auto from = moving.pose;
    for (const auto point : route.waypoints) {
        CHECK(point.position.z == 0.f);
        CHECK(navigation.CanTraverse(from, point, footprint, occupied));
        from = point;
    }
    CHECK(Distance(from.position, enemy.pose.position) < 2.f);
}

TEST_CASE("navigation.Sinena attack falls back around additional blocking terrain") {
    auto scenario = BridgeDuel({{-100.f, 0.f, 0.f}, 0.f}, {{90.f, 0.f, 0.f}, Pi});
    scenario.obstacles.push_back({-86.f, -9.f, -80.f, 9.f});
    const auto world = CreateWorld(scenario, 42);
    REQUIRE(world);
    const CountingBridgeGrid navigation(scenario);
    const auto &moving = world.value.regiments[0];
    const auto &enemy = world.value.regiments[1];

    const auto route = FindAttackRoute(navigation, world.value, moving, enemy.pose, enemy.id);
    REQUIRE(route.status == Status::Ok);
    CHECK(navigation.searches > 0);
    auto from = moving.pose;
    for (const auto waypoint : route.waypoints) {
        CHECK(navigation.CanTraverse(from, waypoint, Footprint(moving)));
        from = waypoint;
    }
}

TEST_CASE("navigation.a field flank cannot enter contact through a fire wall") {
    auto scenario = test::Duel();
    scenario.regiments[0].pose = {{0.f, -8.f, 0.f}, Pi * .5f};
    SUBCASE("straight approach") {}
    SUBCASE("turns before the final approach") { scenario.regiments[0].pose.yaw = 0.f; }
    scenario.units[0].pose = scenario.regiments[0].pose;
    auto world = CreateWorld(scenario, 42);
    REQUIRE(world);
    const Pose goal{{0.f, 2.f, 0.f}, Pi * .5f};
    const FlatNavigationService navigation;
    const auto &moving = world.value.regiments.front();
    REQUIRE(FindFlankRoute(navigation, world.value, moving, goal, {}).status == Status::Ok);
    world.value.magic_effects.push_back({.caster = {2}, .spell = SpellKind::BookFireWall});
    CHECK(FindFlankRoute(navigation, world.value, moving, goal, {}).status == Status::NoPath);
}

TEST_CASE("navigation.Patay a retreat with no room at the rounded goal cell avoids an exhaustive search") {
    // Patay's retreat can fit at the exact edge coordinate with the column facing north.
    // The nearest grid node is too close to the edge to hold the same formation at any heading.
    const GridNavigationService nav({}, 2.f, 401, 241, {-400.f, -240.f, 0.f});
    unsigned checks = 0;
    PathRequest request{
        .start = {{36.344f, -41.453f, 0.f}, Pi / 2},
        .goal = {3.071f, 237.05f, 0.f},
        .footprint = {19.840f, 7.840f},
        .preserve_facing = true,
        .segment_clear = [&](Pose, Pose) { ++checks; return true; }
    };
    REQUIRE(nav.CanTraverse({request.goal, Pi / 2}, {request.goal, Pi / 2}, request.footprint));
    REQUIRE_FALSE(nav.CanTraverse({{4.f, 238.f, 0.f}, Pi / 2}, {{4.f, 238.f, 0.f}, Pi / 2}, request.footprint));
    // Block only the direct segment to exercise the grid search. No callback should
    // be used speculatively to prove that the rounded destination is impossible.
    request.segment_clear = [&](Pose from, Pose to) {
        ++checks;
        return from != request.start || to.position != request.goal;
    };
    CHECK(nav.FindPath(request).status == Status::NoPath);
    CHECK(checks <= 5);

    checks = 0;
    request.segment_clear = [&](Pose, Pose) { ++checks; return true; };
    const auto direct = nav.FindPath(request);
    REQUIRE(direct.status == Status::Ok);
    REQUIRE_FALSE(direct.waypoints.empty());
    CHECK(direct.waypoints.back().position == request.goal);
    CHECK(checks == 2);
}

TEST_CASE("navigation.Patay a geometrically isolated column destination has a bounded callback search") {
    constexpr Vec3 goal{24.f, 50.f, 0.f};
    const GridNavigationService nav({
        {17.f, 36.f, 18.f, 64.f}, {30.f, 36.f, 31.f, 64.f},
        {18.f, 36.f, 30.f, 37.f}, {18.f, 63.f, 30.f, 64.f}
    }, 2.f, 401, 241, {-400.f, -240.f, 0.f});
    unsigned checks = 0;
    const PathRequest request{
        .start = {{-59.87f, 50.975f, 0.f}, 0.f},
        .goal = goal,
        .footprint = {19.840f, 7.840f},
        .preserve_facing = true,
        .segment_clear = [&](Pose, Pose) { ++checks; return true; }
    };
    REQUIRE(nav.CanTraverse({goal, 0.f}, {goal, 0.f}, request.footprint));
    CHECK(nav.FindPath(request).status == Status::NoPath);
    CHECK(checks < 5000);
}

TEST_CASE("navigation.spatial_updates_and_edges") {
    SpatialIndex index;
    std::vector<UnitPosition> p{{{9}, {10, 10, 0}}, {{2}, {13, 14, 0}}, {{7}, {-100, -100, 0}}};
    index.Rebuild(p);
    auto ids = index.QueryRadius({10, 10, 0}, 5.01f);
    REQUIRE(ids.size() == 2);
    CHECK(ids[0].value == 2);
    CHECK(ids[1].value == 9);
    CHECK(Distance(p[0].position, p[1].position) == 5);
    CHECK(index.QueryRadius({-100, -100, 0}, 1).size() == 1);
    p[0].position = {50, 50, 0};
    index.Rebuild(p);
    CHECK(index.QueryRadius({10, 10, 0}, 1).empty());
}
TEST_CASE("navigation.spatial_radius_preserves_rounded_tangents_and_cell_order") {
    const Vec3 center{-.25f, -.000001f, 0.f};
    SpatialIndex index;
    const std::vector<UnitPosition> positions{
        {{1}, {center.x, 80.f, 0.f}, 1, 21},
        {{2}, {-48.25f, 64.f, 0.f}, 1, 7},
        {{3}, {-48.5f, 64.f, 0.f}, 1, 8}, // Outside the circle, in the same cell.
        {{4}, {center.x, 80.f, 0.f}, 2, 14},
        {{5}, {center.x, -80.f, 0.f}, 1, 14},
        {{6}, {center.x, 80.f, 1.f}, 1, 20}, // Distance still includes Z.
        {{7}, {-79.f, -79.f, 0.f}, 2, 30},
    };
    index.Rebuild(positions);
    std::vector<size_t> payloads;
    index.QueryRadiusPayloadsUnorderedInto(center, 80.f, payloads);
    CHECK(payloads == std::vector<size_t>{7, 14, 21, 14});
    index.QueryRadiusPayloadsInto(center, 80.f, payloads);
    CHECK(payloads == std::vector<size_t>{7, 14, 21});
    index.QueryRadiusPayloadsInto(center, 80.f, payloads, 1);
    CHECK(payloads == std::vector<size_t>{14});
}
TEST_CASE("navigation.spatial_radius_keeps_clamped_cells_and_large_query_fallback") {
    const auto largest = std::numeric_limits<float>::max();
    SpatialIndex index;
    const std::vector<UnitPosition> positions{
        {{1}, {largest, largest, 0.f}, 0, 5},
        {{2}, {0.f, 0.f, 0.f}, 1, 3},
        {{3}, {-largest, -largest, 0.f}, 2, 7},
        {{4}, {-8.f, -8.f, 0.f}, 1, 2},
    };
    index.Rebuild(positions);
    std::vector<size_t> payloads;
    index.QueryRadiusPayloadsUnorderedInto({largest, largest, 0.f}, 80.f, payloads);
    CHECK(payloads == std::vector<size_t>{5});
    index.QueryRadiusPayloadsUnorderedInto({-largest, -largest, 0.f}, 80.f, payloads);
    CHECK(payloads == std::vector<size_t>{7});
    index.QueryRadiusPayloadsUnorderedInto({}, largest, payloads);
    CHECK(payloads == std::vector<size_t>{3, 2}); // Full scan follows insertion order.
}
TEST_CASE("navigation.spatial_enemy_radius_clips_both_edges_and_keeps_boundary_order") {
    SpatialIndex index(1.f);
    const std::vector<UnitPosition> positions{
        {{1}, {2.f, 2.f, 0.f}, 1, 21},
        {{2}, {2.f, -2.f, 0.f}, 1, 7},
        {{3}, {2.f, -8.f, 0.f}, 1, 8},
        {{4}, {2.f, 8.f, 0.f}, 1, 9},
        {{5}, {2.f, 0.f, 0.f}, 2, 14},
        {{6}, {-3.f, 0.f, 0.f}, 1, 15},
        {{7}, {-0.000001f, 0.f, 0.f}, 1, 16},
    };
    index.Rebuild(positions);
    const std::array normals{Vec3{1, 1, 0}, Vec3{1, -1, 0}};
    std::vector<size_t> payloads;
    index.QueryEnemyRadiusPayloadsUnorderedInto({}, 10.f, payloads, 2, normals, .00001f);
    CHECK(payloads == std::vector<size_t>{16, 7, 21});
    index.QueryEnemyRadiusPayloadsUnorderedInto({}, std::numeric_limits<float>::max(), payloads, 2, normals);
    CHECK(payloads == std::vector<size_t>{21, 7, 8, 9, 15, 16});
}
TEST_CASE("navigation.spatial_segment_returns_unique_payloads_inside_the_ground_capsule") {
    SpatialIndex index(1.f);
    const std::vector<UnitPosition> positions{
        {{1}, {2.f, 1.f, 20.f}, 0, 7},
        {{2}, {-1.f, 0.f, 0.f}, 0, 9},
        {{3}, {4.f, -.5f, -20.f}, 1, 7},
        {{4}, {7.f, 0.f, 0.f}, 1, 2},
        {{5}, {6.8f, .8f, 0.f}, 1, 3},
        {{6}, {3.f, 1.01f, 0.f}, 0, 4},
    };
    index.Rebuild(positions);
    std::vector<size_t> result{99};
    index.QuerySegmentPayloadsInto({0, 0, 35}, {6, 0, -35}, 1.f, result);
    CHECK(result == std::vector<size_t>{2, 7, 9});
    index.QuerySegmentPayloadsInto({6, 0, -35}, {0, 0, 35}, 1.f, result);
    CHECK(result == std::vector<size_t>{2, 7, 9});
}
TEST_CASE("navigation.spatial_segment_handles_degenerate_and_invalid_queries") {
    SpatialIndex index;
    const auto infinity = std::numeric_limits<float>::infinity();
    const std::vector<UnitPosition> positions{
        {{1}, {0, 0, 50}, 0, 3}, {{2}, {0, 1, 0}, 0, 2}, {{3}, {infinity, 0, 0}, 0, 1},
    };
    index.Rebuild(positions);
    std::vector<size_t> result;
    index.QuerySegmentPayloadsInto({0, 0, 1}, {0, 0, -1}, 0.f, result);
    CHECK(result == std::vector<size_t>{3});
    index.QuerySegmentPayloadsInto({}, {}, -1.f, result);
    CHECK(result.empty());
    result.push_back(99);
    index.QuerySegmentPayloadsInto({infinity, 0, 0}, {}, 1.f, result);
    CHECK(result.empty());
    result.push_back(99);
    index.QuerySegmentPayloadsInto({}, {}, infinity, result);
    CHECK(result.empty());
}
TEST_CASE("navigation.spatial_segment_filters_long_and_extreme_diagonals") {
    const std::vector<UnitPosition> positions{
        {{1}, {-301.f, 301.f, 0.f}, 0, 5},
        {{2}, {900.f, -899.75f, 0.f}, 0, 2},
        {{3}, {800.f, 800.f, 0.f}, 0, 1},
        {{4}, {0.f, .75f, 0.f}, 0, 6},
    };
    SpatialIndex index(1.f);
    index.Rebuild(positions);
    std::vector<size_t> result;
    index.QuerySegmentPayloadsInto({-1500.f, 1500.f, 0.f}, {1500.f, -1500.f, 0.f}, .25f, result);
    CHECK(result == std::vector<size_t>{2, 5});
    const auto largest = std::numeric_limits<float>::max();
    index.QuerySegmentPayloadsInto({largest, -largest, 0.f}, {-largest, largest, 0.f}, .25f, result);
    CHECK(result == std::vector<size_t>{2, 5});
}
TEST_CASE("navigation.cached_segment_point_matches_the_full_index_query") {
    const std::vector<UnitPosition> positions{
        {{1}, {0, 0, 35}, 0, 0},
        {{2}, {0, -1, 0}, 0, 1},
        {{3}, {1, 2, 0}, 0, 2},
        {{4}, {1.0001f, 2, 0}, 0, 3},
        {{5}, {-1.0e10f, 0, 0}, 1, 4},
        {{6}, {0, 0, std::numeric_limits<float>::infinity()}, 1, 5},
    };
    const auto verify = [&](std::span<const UnitPosition> indexed, Vec3 from, Vec3 to, float padding) {
        SpatialIndex index(1.f);
        index.Rebuild(indexed);
        std::vector<size_t> payloads;
        index.QuerySegmentPayloadsInto(from, to, padding, payloads);
        for (const auto &point : indexed)
            CHECK(index.IndexedPointInSegment(from, to, padding, point.position) ==
                  std::ranges::binary_search(payloads, point.payload_index));
    };
    const auto local = std::span{positions}.first(4);
    verify(local, {0, 0, 5}, {0, 6, 0}, 1.f);
    verify(local, {0, 6, 0}, {0, 0, 5}, 1.f);
    verify(local, {0, -1, 0}, {0, -1, 0}, 0.f);
    verify(local, {0, 0, 0}, {6, 0, 0}, -1.f);
    verify(positions, {0, 0, 0}, {0, 6, 0}, 1.f);
    verify(positions, {-1.0e10f, 0, 0}, {0, 0, 0}, 1.f);
}
TEST_CASE("navigation.footprint_corridor") {
    std::vector<Obstacle> wall{{-1, -100, 1, -1}, {-1, 1, 1, 100}};
    GridNavigationService nav(wall, 1, 40, 40, {-20, -20, 0});
    auto column = nav.FindPath({{{-8, 0, 0}, 0}, {8, 0, 0}, {.6f, 6}});
    CHECK(column.status == Status::Ok);
    CHECK(!column.waypoints.empty());
    auto line = nav.FindPath({{{-8, 0, 0}, 0}, {8, 0, 0}, {4, 1}});
    CHECK(line.status == Status::NoPath);
    CHECK(nav.FindPath({{{-100, 0, 0}, 0}, {8, 0, 0}, {.6f, 1}}).status == Status::NoPath);
    CHECK(nav.FindPath({{{-8, 0, 0}, 0}, {0, 3, 0}, {.6f, 1}}).status == Status::NoPath);
}
TEST_CASE("navigation.a_disconnected_search_does_not_hide_routes_on_this_or_a_changed_map") {
    GridNavigationService nav({{-.5f, -44.f, .5f, 44.f}}, 2.f, 41, 41, {-40, -40, 0});
    const PathRequest far{{{-28.f, 0, 0}, 0}, {23.8f, 0, 0}, {2.f, 2.f}};
    CHECK(nav.FindPath(far).status == Status::NoPath);

    auto nearby = far;
    nearby.goal = {-15.7f, .3f, 0};
    const auto local = nav.FindPath(nearby);
    REQUIRE(local.status == Status::Ok);
    REQUIRE_FALSE(local.waypoints.empty());
    CHECK(local.waypoints.back().position == nearby.goal);

    nav = GridNavigationService({{-.5f, 8.f, .5f, 44.f}}, 2.f, 41, 41, {-40, -40, 0});
    const auto across = nav.FindPath(far);
    REQUIRE(across.status == Status::Ok);
    REQUIRE_FALSE(across.waypoints.empty());
    CHECK(across.waypoints.back().position == far.goal);
}
TEST_CASE("navigation.static_obstacle_index_preserves_sweeps_and_route") {
    const Obstacle barrier{-.4f, -2.f, .4f, 2.f};
    const GridNavigationService reference({barrier}, 1, 41, 41, {-20, -20, 0});
    std::vector<Obstacle> terrain{barrier};
    for (int i = 0; i < 32; ++i) {
        const float y = i - 16.f;
        terrain.push_back({17, y, 18, y + .5f});
        terrain.push_back({-18, y, -17, y + .5f});
    }
    terrain.push_back({-9, -9, 9, 9, true, TerrainFeature::Bridge});
    const GridNavigationService indexed(terrain, 1, 41, 41, {-20, -20, 0});
    const PathRequest request{.start = {{9.1f, -.2f, 0}, .22f}, .goal = {-9.2f, .3f, 0},
                              .footprint = {2.f, 2.f}, .arrival_yaw = .4f, .face_travel = true};
    const auto expected = reference.FindPath(request);
    REQUIRE(expected.status == Status::Ok);
    const auto actual = indexed.FindPath(request);
    CHECK(actual.status == expected.status);
    CHECK(actual.waypoints == expected.waypoints);
    CHECK_FALSE(indexed.CanTraverse({{-8, 0, 0}, 0}, {{8, 0, 0}, 0}, {1, 1}));
    const Pose turning{{3, 0, 0}, 0};
    CHECK_FALSE(indexed.CanTraverse(turning, {turning.position, Pi / 2}, {1, 6}));
    CHECK(indexed.CanTraverse({{19.f, 0, 0}, 0}, {{20, 0, 0}, 0}, {1, 1}));
    CHECK_FALSE(indexed.CanTraverse({{19.f, 0, 0}, 0}, {{20.001f, 0, 0}, 0}, {1, 1}));

    const std::array<FormationBlock, 1> occupied{{{{{4, 5, 0}, 0}, {2, 2}}}};
    CHECK(indexed.CanTraverse({{-8, 5, 0}, 0}, {{8, 5, 0}, 0}, {1, 1}));
    CHECK_FALSE(indexed.CanTraverse({{-8, 5, 0}, 0}, {{8, 5, 0}, 0}, {1, 1}, occupied));
}

TEST_CASE("navigation.static_obstacle_index_keeps_unbounded_and_oversized_barriers") {
    const float infinity = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const std::array<Obstacle, 4> exceptions{{
        {-1, -10000, 1, 10000},
        {-1, -infinity, 1, infinity},
        {nan, -2, 1, 2},
        {.2f, -2, -.2f, 2},
    }};
    std::vector<Obstacle> terrain;
    for (int i = 0; i < 64; ++i)
        terrain.push_back({50.f + i, 50, 50.5f + i, 51});
    const Pose from{{-8, 0, 0}, 0};
    const Pose to{{8, 0, 0}, 0};
    for (auto obstacle : exceptions) {
        terrain.push_back(obstacle);
        const GridNavigationService reference({obstacle});
        const GridNavigationService indexed(terrain);
        CHECK(indexed.CanTraverse(from, to, {1, 1}) == reference.CanTraverse(from, to, {1, 1}));
        terrain.pop_back();
    }
    CHECK(GridNavigationService(terrain).CanTraverse(from, to, {1, 1}));
}
TEST_CASE("navigation.a_blocked_turn_short_circuits_before_inverted_bounds") {
    std::vector<Obstacle> terrain{{-1, -1, 1, 1}, {.2f, -2, -.2f, 2}};
    for (int i = 0; i < 16; ++i)
        terrain.push_back({50.f + i, 50, 50.5f + i, 51});
    const GridNavigationService navigation(terrain);
    CHECK_FALSE(navigation.CanTraverse({{}, 0}, {{}, Pi / 2}, {1, 1}));
}
TEST_CASE("navigation.motion_does_not_cross_wall") {
    auto s = test::Duel();
    s.regiments.resize(1);
    s.units.resize(1);
    s.regiments[0].pose.position.x = -3;
    s.regiments[0].speed = 100;
    s.units[0].pose = s.regiments[0].pose;
    s.units[0].speed = 100;
    s.obstacles = {{-.1f, -2, .1f, 2}};
    auto w = CreateWorld(s, 42).value;
    w.regiments[0].route = {{{3, 0, 0}, 0}};
    AdvanceFormations(w, .1f);
    CHECK(w.regiments[0].pose.position.x <= -.399f);
}
TEST_CASE("navigation.rotation_sweep") {
    GridNavigationService blocked({{1, 2, 2, 3}}, 1, 30, 30, {-15, -15, 0});
    CHECK_FALSE(blocked.CanTraverse({{}, 0}, {{}, Pi / 2}, {.6f, 10}));
    GridNavigationService open({}, 1, 30, 30, {-15, -15, 0});
    CHECK(open.CanTraverse({{}, 0}, {{}, Pi / 2}, {.6f, 10}));
}
TEST_CASE("navigation.fallback_has_a_swept_route_without_turning_its_back") {
    const GridNavigationService navigation({{-.4f, -2.f, .4f, 2.f}}, 1, 35, 30, {-17, -15, 0});
    const Pose start{{9, 0, 0}, .22f};
    const Vec3 goal{-9, 0, 0};
    const FormationFootprint footprint{2.f, 2.f};
    const auto route = navigation.FindPath({.start = start, .goal = goal, .footprint = footprint,
        .arrival_yaw = start.yaw, .prefer_direct = true, .preserve_facing = true, .smooth_fallback = true});
    REQUIRE(route.status == Status::Ok);
    REQUIRE(route.waypoints.size() > 1);
    auto from = start;
    bool diagonal = false;
    for (const auto &pose : route.waypoints) {
        CHECK(pose.yaw == start.yaw);
        CHECK(navigation.CanTraverse(from, pose, footprint));
        const auto step = pose.position - from.position;
        diagonal |= std::abs(step.x) > .01f && std::abs(step.y) > .01f;
        from = pose;
    }
    CHECK(route.waypoints.back().position == goal);
    CHECK(diagonal);
}
TEST_CASE("navigation.purposeful_route_turns_through_obstacles_and_at_arrival") {
    const GridNavigationService navigation({{-.4f, -2.f, .4f, 2.f}}, 1, 35, 30, {-17, -15, 0});
    const Pose start{{9.1f, -.2f, 0}, .22f};
    const Vec3 goal{-9.2f, .3f, 0};
    const FormationFootprint footprint{2.f, 2.f};
    const auto route = navigation.FindPath({.start = start, .goal = goal, .footprint = footprint,
        .arrival_yaw = .4f, .face_travel = true, .smooth_fallback = true});
    REQUIRE(route.status == Status::Ok);
    REQUIRE_FALSE(route.waypoints.empty());
    CHECK((route.waypoints.back() == Pose{goal, .4f}));
    auto from = start;
    bool turned = false;
    bool diagonal = false;
    for (const auto &pose : route.waypoints) {
        REQUIRE(navigation.CanTraverse(from, pose, footprint));
        const auto step = pose.position - from.position;
        diagonal |= std::abs(step.x) > 1.f && std::abs(step.y) > 1.f;
        if (Length(step) > .0001f)
            CHECK(Dot(step, Forward(pose.yaw)) == doctest::Approx(Length(step)).epsilon(.001));
        else if (pose.yaw != from.yaw)
            turned = true;
        from = pose;
    }
    CHECK(turned);
    CHECK(diagonal);
}
TEST_CASE("navigation.infantry_column_can_slide_past_a_tight_endpoint_with_its_ordered_front") {
    auto scenario = test::Duel(2);
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].pose = {{0.f, 0.f, 0.f}, 0.f};
    scenario.regiments[0].formation = {1, 2.f, .3f};
    scenario.units[0].pose = scenario.units[1].pose = scenario.regiments[0].pose;
    scenario.obstacles = {{5.8f, -11.4f, 6.2f, -10.8f, true}};
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    const auto &world = created.value;
    const auto &column = world.regiments[0];
    const FlatNavigationService navigation;
    const Pose goal{{6.f, -10.f, 0.f}, 0.f};
    const auto route = FindFormationRoute(navigation, world, column, goal);
    REQUIRE(route.status == Status::Ok);
    REQUIRE_FALSE(route.waypoints.empty());
    CHECK(route.waypoints.back() == goal);
    auto widened = column;
    widened.pose = goal;
    widened.formation.columns = 2;
    CHECK(FindFormationRoute(navigation, world, widened, goal).status == Status::NoPath);
}
TEST_CASE("navigation.bottleneck_complete_motion") {
    Scenario s;
    RegimentSpec r;
    r.id = {1};
    r.pose.position = {-10, 0, 0};
    r.formation = {1, 1, .3f};
    s.regiments.push_back(r);
    s.obstacles = {{-1, -100, 1, -1}, {-1, 1, 1, 100}};
    for (unsigned i = 0; i < 10; ++i) {
        UnitSpec u;
        u.id = {i + 1};
        u.regiment = {1};
        u.pose = r.pose;
        s.units.push_back(u);
    }
    auto w = CreateWorld(s, 42).value;
    GridNavigationService nav(s.obstacles, 1, 50, 50, {-25, -25, 0});
    auto path = nav.FindPath({r.pose, {10, 0, 0}, Footprint(w.regiments[0])});
    REQUIRE(path.status == Status::Ok);
    w.regiments[0].route = path.waypoints;
    const auto dir = std::filesystem::path(BATTLE_SOURCE_DIR) / "out/artifacts/navigation";
    std::filesystem::create_directories(dir);
    for (unsigned tick = 0; tick < 600; ++tick) {
        if (tick % 200 == 0) {
            std::ofstream f(dir / (std::to_string(tick) + ".json"));
            f << nlohmann::json(Capture(w)).dump(2);
        }
        AdvanceFormations(w, .05f);
        ++w.tick;
    }
    CHECK(w.regiments[0].pose.position.x == doctest::Approx(10));
}
namespace {
std::optional<UnitPosition> RadiusReference(const std::vector<UnitPosition> &points, Vec3 p,
                                            float radius, int team) {
    std::optional<UnitPosition> best;
    float distance = radius;
    for (const auto &point : points) {
        auto d = point.position - p;
        if (point.team == team ||
            double(d.x) * d.x + double(d.y) * d.y + double(d.z) * d.z > double(radius) * radius)
            continue;
        float candidate = Length(d);
        if (!best || candidate < distance || (candidate == distance && point.id < best->id)) {
            best = point;
            distance = candidate;
        }
    }
    return best;
}
} // namespace
TEST_CASE("navigation.nearest_enemy_matches_radius_reference") {
    std::vector<UnitPosition> points;
    uint64_t state = 123;
    auto sample = [&]() {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return float(int((state >> 32) % 40001) - 20000) / 100.f;
    };
    for (size_t i = 0; i < 2000; ++i)
        points.push_back(
            {{i * 17 + 5}, {sample(), sample(), sample() * .1f}, int(i % 3), i + 9000});
    for (bool reverse : {false, true}) {
        if (reverse)
            std::reverse(points.begin(), points.end());
        SpatialIndex index;
        index.Rebuild(points);
        for (int query = 0; query < 300; ++query) {
            Vec3 p{sample(), sample(), sample() * .1f};
            float radius = query % 7 ? 35.f : 100000.f;
            int team = query % 3;
            auto expected = RadiusReference(points, p, radius, team);
            auto actual = index.FindNearestEnemy(p, radius, team);
            REQUIRE(bool(actual) == bool(expected));
            if (expected) {
                CHECK(actual->id == expected->id);
                CHECK(actual->payload_index == expected->payload_index);
                CHECK(actual->distance == Distance(p, expected->position));
            }
        }
    }
    points = {{{99}, {4, 0, 0}, 1, 700},
              {{2}, {-4, .0001f, 0}, 1, 12345},
              {{1}, {0, 0, 0}, 0, 5},
              {{3}, {0, 0, 10}, 1, 6}};
    SpatialIndex index;
    index.Rebuild(points);
    auto tied = index.FindNearestEnemy({0, 0, 0}, 5, 0);
    REQUIRE(tied);
    CHECK(tied->id == UnitId{2});
    CHECK(tied->payload_index == 12345);
    CHECK_FALSE(index.FindNearestEnemy({0, 0, 0}, 3.9f, 0));
    CHECK_FALSE(index.FindNearestEnemy({0, 0, 0}, -1, 0));
    CHECK_FALSE(index.FindNearestEnemy({0, 0, 0}, std::numeric_limits<float>::infinity(), 0));
    CHECK_FALSE(index.FindNearestEnemy({NAN, 0, 0}, 10, 0));
    points = {{{91}, {1e30f, 1e30f, 0}, 1, 42}};
    index.Rebuild(points);
    auto saturated = index.FindNearestEnemy({1e30f, 1e30f, 0}, 1, 0);
    REQUIRE(saturated);
    CHECK(saturated->payload_index == 42);
    SpatialIndex bad(0);
    bad.Rebuild(points);
    CHECK_FALSE(bad.FindNearestEnemy({0, 0, 0}, 10, 0));
}
TEST_CASE("navigation.nearest_enemy_prunes") {
    std::vector<UnitPosition> points{{{1}, {1, 0, 0}, 1, 0}};
    for (size_t i = 1; i < 4001; ++i)
        points.push_back({{i + 1}, {60 + float(i % 50), 60 + float(i / 50), 0}, 1, i});
    SpatialIndex index;
    index.Rebuild(points);
    uint64_t checks = 0;
    auto nearest = index.FindNearestEnemy({0, 0, 0}, 200, 0, &checks);
    REQUIRE(nearest);
    CHECK(nearest->id == UnitId{1});
    CHECK(checks < 100);
}

TEST_CASE("navigation.speculative_search_budget_does_not_cache_an_unproven_failure") {
    const std::vector<Obstacle> terrain{{-1.f, -4.f, 1.f, 4.f}};
    const GridNavigationService navigation(terrain, 1.f, 41, 31, {-20.f, -15.f, 0.f});
    const std::array occupied{FormationBlock{{{0.f, 12.f, 0.f}, 0.f}, {2.f, 2.f}}};
    PathRequest approach{{{-10.f, 0.f, 0.f}, 0.f}, {10.f, 0.f, 0.f}, {2.f, 2.f}, 0.f, occupied};
    approach.search_expansion_limit = 1;
    CHECK(navigation.FindPath(approach).status == Status::NoPath);
    approach.search_expansion_limit = 0;
    const auto full = navigation.FindPath(approach);
    REQUIRE(full.status == Status::Ok);
    REQUIRE_FALSE(full.waypoints.empty());
    CHECK(full.waypoints.back().position == approach.goal);
}
