#include "TestSupport.h"
#include "../src/RegimentDiscipline.h"
#include "../src/Routing.h"
#include "battle/Formation.h"
#include "battle/Snapshot.h"
#include "doctest.h"
#include <array>
#include <limits>

using namespace battle;

TEST_CASE("combat.a_regiment_forced_to_rout_under_front_and_rear_melee_is_removed") {
    auto scenario = test::Duel(2);
    scenario.rules.regiment_tactics = true;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments[0];
    const auto strike = [&](AttackAspect aspect, UnitId source) {
        BattleEvent hit;
        hit.kind = EventKind::Hit;
        hit.source = source;
        hit.target = {1};
        hit.regiment = regiment.id;
        hit.amount = .01f;
        hit.aspect = aspect;
        world.events = {hit};
        UpdateRegimentDiscipline(world);
        ++world.tick;
    };
    strike(AttackAspect::Front, {3});
    CHECK(regiment.units.size() == 2);
    regiment.morale = .20f;
    strike(AttackAspect::Rear, {4});
    CHECK(regiment.units.empty());
    CHECK_FALSE(FindUnit(world, {1})->alive);
    CHECK(world.outcome == BattleOutcome::Victory);
    CHECK(world.winner_team == 1);
    CHECK(Restore(Capture(world)));
}

TEST_CASE("combat.an_unrallyable_regiment_flees_to_its_field_edge_and_leaves_the_battle") {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    scenario.field_bounds = TerrainFieldBounds{16.f, 10.f};
    scenario.regiments[0].rally_point = scenario.regiments[0].pose.position;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments[0];
    regiment.panic = true;
    regiment.cannot_rally = true;
    const GridNavigationService nav({}, 1.f, 33, 21, {-16, -10, 0});
    bool turned_in_place = false;
    float travel = 0.f;
    float rearward = 0.f;
    for (unsigned frame = 0; frame < 200 && !regiment.units.empty(); ++frame) {
        const auto before = regiment.pose;
        REQUIRE(Step(world, {}, {}, nav));
        const auto delta = regiment.pose.position - before.position;
        turned_in_place |= Length(delta) < .001f && std::abs(regiment.pose.yaw - before.yaw) > .001f;
        travel += Length(delta);
        rearward += std::max(0.f, -Dot(delta, Forward(regiment.pose.yaw)));
    }
    CHECK(turned_in_place);
    CHECK(travel > 5.f);
    CHECK(rearward < .05f);
    CHECK(regiment.pose.position.x < -15.f);
    CHECK(regiment.units.empty());
    CHECK(world.outcome == BattleOutcome::Victory);
    CHECK(world.winner_team == 1);
    CHECK(Restore(Capture(world)));
}

TEST_CASE("combat.mounted_rout_routes_around_an_impassable_hill") {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    scenario.field_bounds = TerrainFieldBounds{23.f, 17.f};
    scenario.hill = TerrainHill{7.f, 5.f, 11.f, .30f};
    scenario.regiments[1].pose.position = {-18.f, 4.f, 0.f};
    scenario.units[1].pose = scenario.regiments[1].pose;
    scenario.units[0].troop = UnitTroop::Mounted;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    regiment.panic = true;
    regiment.cannot_rally = true;
    regiment.rout_direction = {1.f, 0.f, 0.f};
    const GridNavigationService nav({}, 1.f, 47, 35, {-23.f, -17.f, 0.f});
    CHECK_FALSE(HillSegmentPassable(*scenario.hill, regiment.pose.position, {20.f, 0.f, 0.f},
                                   UnitTroop::Mounted));
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(regiment.route.size() > 1);
    auto prior = scenario.regiments[0].pose.position;
    for (const auto &waypoint : regiment.route) {
        CHECK(HillSegmentPassable(*scenario.hill, prior, waypoint.position, UnitTroop::Mounted));
        prior = waypoint.position;
    }
    for (int tick = 0; tick < 750 && !regiment.units.empty(); ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(regiment.units.empty());
    CHECK(regiment.pose.position.x > 20.f);
}

TEST_CASE("combat.large_rout_flows_through_a_gate_and_allied_ranks") {
    constexpr unsigned RunnerCount = 480;
    Scenario scenario;
    scenario.rules.regiment_tactics = scenario.rules.local_melee = scenario.rules.individual_rout = true;
    scenario.rules.calm_ticks = 1;
    scenario.rules.rally_safe_radius_m = 8.f;
    scenario.field_bounds = TerrainFieldBounds{20.f, 30.f};
    bool rally = false;
    float wall_back = -2.f;
    float wall_front = 1.f;
    SUBCASE("flee the battlefield through a deep passage") {}
    SUBCASE("rally beyond a deep passage") { rally = true; }
    SUBCASE("flee through a thin gate between route samples") { wall_back = -.8f; wall_front = -.7f; }
    SUBCASE("rally beyond a thin gate between route samples") { rally = true; wall_back = -.8f; wall_front = -.7f; }
    // Only the northern boundary can be reached from this courtyard. Its gate
    // is wider than one fighter and narrower than even the smallest side of the regiment.
    scenario.obstacles = {{-20.f, wall_back, -.9f, wall_front}, {.9f, wall_back, 20.f, wall_front},
                          {-20.f, -30.f, -13.f, -1.f}, {13.f, -30.f, 20.f, -1.f},
                          {-20.f, -30.f, 20.f, -22.f}};
    const auto add_regiment = [&](uint64_t id, int team, unsigned count, unsigned files, Vec3 at, float speed) {
        RegimentSpec company;
        company.id = {id};
        company.team = team;
        company.formation = {files, .8f, .25f};
        company.pose = {at, Pi / 2};
        company.rally_point = {0, 20, 0};
        company.speed = speed;
        scenario.regiments.push_back(company);
        for (unsigned i = 0; i < count; ++i) {
            UnitSpec unit;
            unit.id = {id * 1000 + i + 1};
            unit.regiment = company.id;
            unit.pose = company.pose;
            unit.speed = speed;
            unit.weapon.damage = 0.f;
            scenario.units.push_back(unit);
        }
    };
    add_regiment(1, 0, RunnerCount, 24, {0, -12, 0}, 5.f);
    add_regiment(2, 0, 12, 4, {0, 3, 0}, 0.f);
    add_regiment(3, 1, 1, 1, {15, 20, 0}, 0.f);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &runners = world.regiments.front();
    runners.panic = true;
    runners.cannot_rally = !rally;
    runners.rout_direction = {0, 1, 0};
    const GridNavigationService navigation(scenario.obstacles, 1.f, 41, 61, {-20, -30, 0});
    if (rally) {
        Order order;
        order.recipient = runners.id;
        order.type = OrderType::Rally;
        order.point = runners.rally_point;
        REQUIRE(SubmitOrder(world, order) == Status::Ok);
    }
    unsigned passed = 0;
    float max_step = 0.f;
    bool checked_snapshot = false;
    std::optional<uint64_t> restored_next_hash;
    bool exited_in_sequence = false;
    bool entered_wall = false;
    bool widened_after_gate = false;
    std::optional<Pose> rally_center;
    std::array<Vec3, RunnerCount> previous{};
    for (unsigned i = 0; i < RunnerCount; ++i)
        previous[i] = world.units[i].pose.position;
    for (unsigned tick = 0; tick < 2200 && !runners.units.empty() && runners.panic; ++tick) {
        if (rally && runners.rout_to_rally && !runners.route.empty())
            rally_center = runners.route.back();
        REQUIRE(Step(world, {}, {}, navigation));
        if (restored_next_hash) {
            CHECK(StateHash(world) == *restored_next_hash);
            restored_next_hash.reset();
        }
        passed = 0;
        float left = 0.f, right = 0.f;
        unsigned in_open_field = 0;
        for (unsigned i = 0; i < RunnerCount; ++i) {
            const auto now = world.units[i].pose.position;
            passed += now.y > 4.f;
            if (now.y > 5.f && now.y < 12.f) {
                ++in_open_field;
                left = std::min(left, now.x);
                right = std::max(right, now.x);
            }
            entered_wall |= now.y > wall_back - .249f && now.y < wall_front + .249f && std::abs(now.x) > .651f;
            max_step = std::max(max_step, Distance(now, previous[i]));
            previous[i] = now;
        }
        widened_after_gate |= in_open_field >= 30 && right - left >= 5.f;
        exited_in_sequence |= passed < RunnerCount && runners.units.size() < RunnerCount;
        const bool underway = rally ? passed >= RunnerCount / 4 : runners.units.size() < RunnerCount;
        if (!checked_snapshot && underway && passed < RunnerCount) {
            auto restored = Restore(Capture(world));
            REQUIRE(restored);
            CHECK(StateHash(world) == StateHash(restored.value));
            REQUIRE(Step(restored.value, {}, {}, navigation));
            restored_next_hash = StateHash(restored.value);
            checked_snapshot = true;
        }
    }
    CHECK(checked_snapshot);
    CHECK(passed == RunnerCount);
    CHECK(widened_after_gate);
    if (rally) {
        CHECK_FALSE(runners.panic);
        CHECK(runners.units.size() == RunnerCount);
        REQUIRE(runners.order);
        CHECK(runners.order->status == OrderStatus::Completed);
        REQUIRE(rally_center);
        const auto slots = BuildFormationSlots(runners.formation, *rally_center, RunnerCount);
        float most_distant = 0.f;
        for (const auto id : runners.units) {
            const auto &unit = *FindUnit(world, id);
            most_distant = std::max(most_distant, Distance(unit.pose.position, slots[unit.slot_index].position));
        }
        CHECK(most_distant <= .10f);
    } else {
        CHECK(exited_in_sequence);
        CHECK(runners.units.empty());
    }
    CHECK(max_step <= .251f);
    CHECK_FALSE(entered_wall);
    CHECK_FALSE(world.regiments[1].panic);
    CHECK(world.regiments[1].units.size() == 12);
    CHECK(Restore(Capture(world)));
}

TEST_CASE("combat.a_disordered_rout_uses_the_open_ground_across_its_frontage") {
    constexpr unsigned RunnerCount = 320;
    auto scenario = test::Duel(RunnerCount);
    scenario.rules.regiment_tactics = scenario.rules.local_melee = scenario.rules.individual_rout = true;
    scenario.field_bounds = TerrainFieldBounds{35.f, 80.f};
    scenario.regiments[0].formation = {20, .85f, .25f};
    scenario.regiments[0].pose = {{0, -24, 0}, Pi / 2};
    scenario.regiments[0].speed = 4.f;
    scenario.regiments[1].formation.columns = 1;
    scenario.regiments[1].pose.position = {28, -55, 0};
    scenario.regiments[1].speed = 0.f;
    bool adjacent_routs = false;
    SUBCASE("one wide regiment") {}
    SUBCASE("two fleeing formations converge across the same open field") {
        adjacent_routs = true;
        scenario.regiments[0].formation.columns = 16;
        scenario.regiments[0].pose.position.x = -8.f;
        auto wing = scenario.regiments[0];
        wing.id = {3};
        wing.pose.position.x = 8.f;
        scenario.regiments.push_back(wing);
    }
    scenario.units.resize(RunnerCount + 1);
    for (unsigned i = 0; i < scenario.units.size(); ++i) {
        auto &unit = scenario.units[i];
        if (adjacent_routs && i >= RunnerCount / 2 && i < RunnerCount)
            unit.regiment = {3};
        const auto &formation = scenario.regiments[unit.regiment.value - 1];
        unit.pose = formation.pose;
        unit.speed = formation.speed;
        unit.weapon.damage = 0.f;
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const std::array path{Pose{{0, 79.75f, 0}, Pi / 2}};
    for (auto &regiment : world.regiments)
        if (regiment.team == 0) {
            regiment.panic = regiment.cannot_rally = regiment.individual_routing = true;
            regiment.rout_direction = {0, 1, 0};
            regiment.route = RoutWaypoints(regiment.pose.position, path);
        }
    const GridNavigationService navigation({}, 1.f, 71, 161, {-35, -80, 0});
    for (unsigned tick = 0; tick < (adjacent_routs ? 180u : 120u); ++tick)
        REQUIRE(Step(world, {}, {}, navigation));

    std::array<float, RunnerCount> lateral{};
    float nearest_squared = std::numeric_limits<float>::infinity();
    for (unsigned i = 0; i < RunnerCount; ++i) {
        const auto &position = world.units[i].pose.position;
        lateral[i] = position.x;
        for (unsigned j = i + 1; j < RunnerCount; ++j) {
            const auto separation = world.units[j].pose.position - position;
            nearest_squared = std::min(nearest_squared, Dot(separation, separation));
        }
    }
    std::ranges::sort(lateral);
    CHECK(world.regiments.front().pose.position.y > -12.f);
    if (adjacent_routs)
        CHECK(world.regiments.back().pose.position.y > -12.f);
    CHECK(lateral[9 * RunnerCount / 10] - lateral[RunnerCount / 10] > 8.f);
    CHECK(nearest_squared >= .47f * .47f);
}

TEST_CASE("combat.mounted_rout_respects_steep_shoulders_without_stalling") {
    constexpr unsigned Riders = 120;
    auto scenario = test::Duel(Riders);
    scenario.rules.regiment_tactics = scenario.rules.local_melee = scenario.rules.individual_rout = true;
    scenario.field_bounds = TerrainFieldBounds{24.f, 40.f};
    scenario.hill = TerrainHill{10.f, 8.f, 12.f, .30f};
    scenario.regiments[0].formation = {15, .9f, .28f};
    scenario.regiments[0].pose = {{-10.5f, -18.f, 0}, Pi / 2};
    scenario.regiments[0].speed = 5.f;
    scenario.regiments[1].formation.columns = 1;
    scenario.regiments[1].pose.position = {19.f, -34.f, 0};
    scenario.regiments[1].speed = 0.f;
    scenario.units.resize(Riders + 1);
    for (auto &unit : scenario.units) {
        const auto &regiment = scenario.regiments[unit.regiment.value - 1];
        unit.pose = regiment.pose;
        unit.speed = regiment.speed;
        unit.weapon.damage = 0.f;
        if (regiment.team == 0)
            unit.troop = UnitTroop::Mounted;
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &rout = world.regiments.front();
    rout.panic = rout.cannot_rally = rout.individual_routing = true;
    rout.rout_direction = {0, 1, 0};
    const std::array path{Pose{{-10.5f, 39.72f, 0}, Pi / 2}};
    rout.route = RoutWaypoints(rout.pose.position, path);
    CHECK(HillSegmentPassable(*scenario.hill, {-10.5f, -8, 0}, {-10.5f, 8, 0}, UnitTroop::Mounted));
    CHECK_FALSE(HillSegmentPassable(*scenario.hill, {-10.5f, 0, 0}, {-7.5f, 0, 0}, UnitTroop::Mounted));
    const GridNavigationService navigation({}, 1.f, 49, 81, {-24, -40, 0});
    for (unsigned tick = 0; tick < 340 && !rout.units.empty(); ++tick)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(rout.units.empty());
    const auto escaped = std::ranges::count_if(std::span(world.units).first(Riders),
        [](const auto &rider) { return rider.pose.position.y > 39.5f; });
    CHECK(escaped == Riders);
}

TEST_CASE("combat.a_rout_uses_an_open_section_between_blocked_boundary_targets") {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = scenario.rules.local_melee = scenario.rules.individual_rout = true;
    scenario.field_bounds = TerrainFieldBounds{16.f, 12.f};
    scenario.regiments[0].pose.position = {};
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.regiments[1].pose.position = {8.f, -8.f, 0.f};
    scenario.units[1].pose = scenario.regiments[1].pose;
    scenario.regiments[1].speed = scenario.units[1].speed = 0.f;
    scenario.obstacles = {{-3.f, 10.f, 3.f, 12.f}, {-3.f, -12.f, 3.f, -10.f},
                          {-16.f, -3.f, -14.f, 3.f}, {14.f, -3.f, 16.f, 3.f}};
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    regiment.panic = regiment.cannot_rally = true;
    regiment.individual_routing = true;
    regiment.rout_direction = {0.f, 1.f, 0.f};
    const GridNavigationService navigation(scenario.obstacles, 1.f, 33, 25, {-16, -12, 0});
    for (unsigned tick = 0; tick < 300 && !regiment.units.empty(); ++tick)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(regiment.units.empty());
    const auto position = world.units.front().pose.position;
    CHECK((std::abs(position.x) > 15.5f || std::abs(position.y) > 11.5f));
    CHECK(world.outcome == BattleOutcome::Victory);
    CHECK(world.winner_team == 1);
}

TEST_CASE("combat.an_individual_rout_rallies_with_losses_on_one_flank") {
    auto scenario = test::Duel(12);
    scenario.rules.regiment_tactics = scenario.rules.local_melee = scenario.rules.individual_rout = true;
    scenario.rules.calm_ticks = 1;
    scenario.field_bounds = TerrainFieldBounds{35.f, 30.f};
    scenario.regiments[0].rally_point = {-20.f, 0.f, 0.f};
    scenario.regiments[1].speed = 0.f;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    for (const auto id : std::span(regiment.units).first(10)) {
        auto &unit = *FindUnit(world, id);
        unit.health = 0.f;
        unit.alive = false;
        unit.control = ControlMode::Dead;
    }
    regiment.units.erase(regiment.units.begin(), regiment.units.begin() + 10);
    regiment.panic = regiment.individual_routing = true;
    Order rally;
    rally.recipient = regiment.id;
    rally.type = OrderType::Rally;
    rally.point = regiment.rally_point;
    REQUIRE(SubmitOrder(world, rally) == Status::Ok);
    const GridNavigationService navigation({}, 1.f, 71, 61, {-35, -30, 0});
    for (int tick = 0; tick < 480 && regiment.panic; ++tick)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK_FALSE(regiment.panic);
    CHECK(regiment.units.size() == 2);
    CHECK(Distance(regiment.pose.position, regiment.rally_point) <= .1f);
    REQUIRE(regiment.order);
    CHECK(regiment.order->status == OrderStatus::Completed);
}
