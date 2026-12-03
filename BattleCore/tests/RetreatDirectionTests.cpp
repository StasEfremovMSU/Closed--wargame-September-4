#include "TestSupport.h"
#include "../src/Routing.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario RetreatScenario() {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = scenario.rules.local_melee = scenario.rules.adaptive_battle = true;
    scenario.rules.individual_rout = true;
    scenario.field_bounds = TerrainFieldBounds{12.f, 12.f};
    scenario.regiments[0].pose = {};
    scenario.regiments[0].rally_point = {10.f, 0.f, 0.f};
    scenario.regiments[1].pose.position = {3.f, 0.f, 0.f};
    scenario.regiments[1].speed = 0.f;
    for (size_t i = 0; i < scenario.units.size(); ++i) {
        scenario.units[i].pose = scenario.regiments[i].pose;
        scenario.units[i].speed = scenario.regiments[i].speed;
        scenario.units[i].weapon.damage = 0.f;
    }
    return scenario;
}

void AddOpposingFlank(Scenario &scenario) {
    auto regiment = scenario.regiments[1];
    regiment.id = {3};
    regiment.pose.position.x = -3.f;
    scenario.regiments.push_back(regiment);
    auto unit = scenario.units[1];
    unit.id = {3};
    unit.regiment = regiment.id;
    unit.pose = regiment.pose;
    scenario.units.push_back(unit);
}
}

TEST_CASE("combat.orderly_withdrawal_clears_the_live_enemy_line") {
    auto scenario = RetreatScenario();
    auto type = OrderType::FallBack;
    bool player_direct = false;
    bool stale_route = false;
    SUBCASE("a player fallback points across an enemy line") { player_direct = true; }
    SUBCASE("an AI fallback has a cached path toward a newly occupied flank") {
        stale_route = true;
        AddOpposingFlank(scenario);
    }
    SUBCASE("a withdrawal uses a rally point beyond the enemy") { type = OrderType::Withdraw; }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    Order order;
    order.type = type;
    order.recipient = regiment.id;
    order.point = regiment.rally_point;
    order.player_direct = player_direct;
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    const GridNavigationService nav({}, 1.f, 25, 25, {-12, -12, 0});
    if (stale_route) {
        REQUIRE(Step(world, {}, {}, nav));
        regiment.route = {{{-10.f, 0.f, 0.f}, 0.f}};
        regiment.waypoint = 0;
        regiment.decision_tick = world.tick + 100;
    }
    float clearance = 3.f;
    for (unsigned tick = 0; tick < 180; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (size_t i = 1; i < scenario.regiments.size(); ++i)
            clearance = std::min(clearance, Distance(regiment.pose.position, scenario.regiments[i].pose.position));
    }
    CHECK(clearance >= 2.85f);
    CHECK_FALSE(regiment.panic);
    CHECK(Length(regiment.pose.position) > 2.f);
    REQUIRE(regiment.order);
    CHECK(regiment.order->status == OrderStatus::Completed);
}

TEST_CASE("combat.panic_discards_a_route_or_local_step_toward_close_enemies") {
    auto scenario = RetreatScenario();
    AddOpposingFlank(scenario);
    // Both flanks are occupied. The terrain closes the southern escape.
    scenario.obstacles = {{-12.f, -5.f, 12.f, -2.5f}};
    bool individual = false;
    bool local_step = false;
    bool established_route = false;
    SUBCASE("panic has no attacker vector and the home exit is beyond an enemy") {}
    SUBCASE("an existing formed edge route points into an enemy") { established_route = true; }
    SUBCASE("a local disengagement step points into an enemy") { local_step = true; }
    SUBCASE("an existing individual exit route points into an enemy") {
        established_route = true;
        individual = true;
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    regiment.panic = regiment.cannot_rally = true;
    regiment.ai_action = OrderType::Withdraw;
    regiment.individual_routing = individual;
    const std::array exit{Pose{{11.75f, 0.f, 0.f}, 0.f}};
    if (established_route) {
        regiment.route = individual ? RoutWaypoints({}, exit) : std::vector<Pose>{exit.front()};
        regiment.decision_tick = 100;
    }
    if (local_step)
        regiment.retreat_waypoint = Vec3{2.f, 0.f, 0.f};
    const GridNavigationService nav(scenario.obstacles, 1.f, 25, 25, {-12, -12, 0});
    float clearance = 3.f;
    float southernmost = 0.f;
    for (unsigned tick = 0; tick < 220 && !regiment.units.empty(); ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        southernmost = std::min(southernmost, regiment.pose.position.y);
        for (size_t i = 1; i < scenario.regiments.size(); ++i)
            clearance = std::min(clearance, Distance(regiment.pose.position, scenario.regiments[i].pose.position));
    }
    CHECK(southernmost >= -.15f);
    CHECK(clearance >= 2.85f);
    CHECK(regiment.pose.position.y > 11.5f);
    CHECK(regiment.units.empty());
}

TEST_CASE("combat.a_close_enemy_can_drive_a_panic_rout_off_the_near_edge") {
    auto scenario = RetreatScenario();
    scenario.regiments[0].pose.position.x = 11.2f;
    scenario.regiments[0].rally_point.x = -10.f;
    scenario.regiments[1].pose.position.x = 8.2f;
    for (size_t i = 0; i < scenario.units.size(); ++i)
        scenario.units[i].pose = scenario.regiments[i].pose;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    regiment.panic = regiment.cannot_rally = true;
    const GridNavigationService nav({}, 1.f, 25, 25, {-12, -12, 0});
    for (unsigned tick = 0; tick < 40 && !regiment.units.empty(); ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(regiment.units.empty());
    CHECK(regiment.pose.position.x > 11.5f);
}

TEST_CASE("combat.panic_without_field_bounds_keeps_its_safer_destination") {
    auto scenario = RetreatScenario();
    scenario.field_bounds.reset();
    bool individual = false;
    SUBCASE("formed rout") {}
    SUBCASE("individual rout") { individual = true; }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    regiment.panic = regiment.cannot_rally = true;
    regiment.individual_routing = individual;
    const GridNavigationService nav({}, 1.f, 25, 25, {-12, -12, 0});
    float furthest_east = 0.f;
    for (unsigned tick = 0; tick < 180; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        furthest_east = std::max(furthest_east, world.units.front().pose.position.x);
    }
    CHECK(furthest_east <= .05f);
    CHECK(world.units.front().pose.position.x < -5.5f);
}

TEST_CASE("combat.a_rally_order_waits_for_a_safe_route_and_then_recovers") {
    auto scenario = RetreatScenario();
    scenario.regiments[0].rally_point.x = 2.8f;
    scenario.rules.calm_ticks = 2;
    scenario.rules.rally_safe_radius_m = 2.f;
    scenario.rules.rally_tolerance_m = .1f;
    bool individual = false;
    SUBCASE("formed rally") {}
    SUBCASE("individual rally") { individual = true; }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    regiment.panic = true;
    regiment.individual_routing = individual;
    Order rally;
    rally.recipient = regiment.id;
    rally.type = OrderType::Rally;
    rally.point = regiment.rally_point;
    REQUIRE(SubmitOrder(world, rally) == Status::Ok);
    const GridNavigationService nav({}, 1.f, 25, 25, {-12, -12, 0});
    for (unsigned tick = 0; tick < 60; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(world.units.front().pose.position.x <= .05f);
    CHECK(regiment.panic);
    REQUIRE(regiment.order);
    CHECK(regiment.order->status == OrderStatus::Active);

    world.regiments[1].pose.position = {3.f, 10.f, 0.f};
    world.units[1].pose = world.regiments[1].pose;
    for (unsigned tick = 0; tick < 140 && regiment.panic; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(regiment.panic);
    CHECK(regiment.order->status == OrderStatus::Completed);
    CHECK(Distance(regiment.pose.position, rally.point) <= scenario.rules.rally_tolerance_m);
}

TEST_CASE("combat.withdrawal_accounts_for_an_observed_enemy_beyond_melee_range") {
    auto scenario = RetreatScenario();
    scenario.field_bounds = TerrainFieldBounds{36.f, 18.f};
    scenario.regiments[0].rally_point.x = 28.f;
    scenario.regiments[1].pose.position.x = 19.f;
    scenario.units[1].pose = scenario.regiments[1].pose;
    bool panic = false;
    bool fallen = false;
    SUBCASE("a player fallback meets a visible enemy 19 metres away") {}
    SUBCASE("a formed rout rechecks its preselected exit beyond distant opposition") { panic = true; }
    SUBCASE("a defeated regiment no longer obstructs the withdrawal") {
        fallen = true;
        // Keep the battle running with a live opponent outside of sight.
        AddOpposingFlank(scenario);
        scenario.regiments[2].pose.position = {30.f, 17.f, 0.f};
        scenario.units[2].pose = scenario.regiments[2].pose;
        scenario.obstacles = {{-36.f, 14.f, 36.f, 15.f}};
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    if (fallen) {
        world.regiments[1].units.clear();
        world.regiments[1].slots.clear();
        world.units[1].health = 0.f;
        world.units[1].alive = false;
        world.units[1].control = ControlMode::Dead;
    }
    if (panic) {
        regiment.panic = regiment.cannot_rally = true;
        regiment.ai_action = OrderType::Withdraw;
        regiment.rout_direction = {1.f, 0.f, 0.f};
        regiment.route = {{{35.75f, 0.f, 0.f}, 0.f}};
        regiment.decision_tick = 100;
    } else {
        Order order;
        order.type = OrderType::FallBack;
        order.recipient = regiment.id;
        order.point = regiment.rally_point;
        order.player_direct = true;
        REQUIRE(SubmitOrder(world, order) == Status::Ok);
    }
    const GridNavigationService nav(scenario.obstacles, 1.f, 73, 37, {-36, -18, 0});
    for (unsigned tick = 0; tick < 110; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        if (!fallen)
            CHECK(regiment.pose.position.x <= .05f);
    }
    CHECK((fallen ? regiment.pose.position.x : -regiment.pose.position.x) > 3.f);
}

TEST_CASE("combat.withdrawal_clears_an_opponent_at_the_tip_of_a_wide_line") {
    auto scenario = test::Duel(33);
    scenario.rules.regiment_tactics = true;
    scenario.rules.local_melee = true;
    scenario.field_bounds = TerrainFieldBounds{42.f, 38.f};
    scenario.regiments[0].pose = {};
    scenario.regiments[0].rally_point = {20.f, 0.f, 0.f};
    scenario.regiments[0].formation.spacing_m = 1.f;
    scenario.regiments[1].pose = {{3.f, 18.5f, 0.f}, Pi};
    scenario.regiments[1].formation.columns = 1;
    scenario.regiments[1].speed = 0.f;
    scenario.units.resize(34);
    for (auto &unit : scenario.units) {
        const auto &formation = scenario.regiments[unit.regiment.value - 1];
        unit.pose = formation.pose;
        unit.speed = formation.speed;
        unit.weapon.damage = 0.f;
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    Order order;
    order.type = OrderType::FallBack;
    order.recipient = regiment.id;
    order.point = regiment.rally_point;
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    const GridNavigationService nav({}, 1.f, 85, 77, {-42, -38, 0});
    for (unsigned tick = 0; tick < 140; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(regiment.pose.position.x <= .05f);
    }
    CHECK(regiment.pose.position.x < -2.4f);
    CHECK(std::abs(regiment.pose.yaw) < .01f);
}

TEST_CASE("combat.a_rout_keeps_a_safe_heading_when_the_nearest_visible_enemy_changes") {
    auto scenario = RetreatScenario();
    scenario.field_bounds = TerrainFieldBounds{36.f, 18.f};
    scenario.regiments[0].rally_point.x = 28.f;
    scenario.regiments[1].pose.position.x = 19.f;
    scenario.units[1].pose = scenario.regiments[1].pose;
    AddOpposingFlank(scenario);
    scenario.regiments[2].pose.position.x = -24.f;
    scenario.units[2].pose = scenario.regiments[2].pose;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    regiment.panic = regiment.cannot_rally = true;
    const GridNavigationService nav({}, 1.f, 73, 37, {-36, -18, 0});
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE_FALSE(regiment.route.empty());
    const auto exit = regiment.route.back();
    CHECK(exit.position.x < -10.f);
    CHECK(std::abs(exit.position.y) > 17.f);
    bool nearest_changed = false;
    for (unsigned tick = 0; tick < 320 && !regiment.units.empty(); ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        if (!regiment.units.empty()) {
            REQUIRE_FALSE(regiment.route.empty());
            CHECK(regiment.route.back() == exit);
        }
        nearest_changed |= Distance(regiment.pose.position, world.regiments[2].pose.position) <
                           Distance(regiment.pose.position, world.regiments[1].pose.position);
    }
    CHECK(nearest_changed);
    CHECK(regiment.units.empty());
}

TEST_CASE("combat.withdrawal_replans_when_a_screened_enemy_comes_into_view") {
    auto scenario = RetreatScenario();
    scenario.field_bounds = TerrainFieldBounds{36.f, 18.f};
    scenario.obstacles = {{7.5f, -2.f, 8.5f, 2.f}};
    scenario.regiments[0].rally_point.x = 28.f;
    scenario.regiments[1].pose.position.x = 19.f;
    scenario.units[1].pose = scenario.regiments[1].pose;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    Order order;
    order.type = OrderType::FallBack;
    order.recipient = regiment.id;
    order.point = regiment.rally_point;
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    const GridNavigationService screened(scenario.obstacles, 1.f, 73, 37, {-36, -18, 0});
    REQUIRE(Step(world, {}, {}, screened));
    REQUIRE(regiment.order);
    CHECK(regiment.order->point == order.point);
    REQUIRE_FALSE(regiment.route.empty());
    CHECK(regiment.route.back().position == order.point);

    world.scenario.obstacles.clear();
    const GridNavigationService visible({}, 1.f, 73, 37, {-36, -18, 0});
    for (unsigned tick = 0; tick < 100; ++tick)
        REQUIRE(Step(world, {}, {}, visible));
    CHECK(regiment.pose.position.x < -3.f);
}
