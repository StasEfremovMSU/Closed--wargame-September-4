#include "ReplayIo.h"
#include "TestSupport.h"
#include "../src/LocalMelee.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/Snapshot.h"
#include "doctest.h"
#include <array>
using namespace battle;

namespace {
Scenario BerserkerDuel(Vec3 position = {-11.f, 2.f, 0.f}) {
    auto scenario = test::Duel(2);
    scenario.rules.regiment_tactics = true;
    scenario.rules.local_melee = true;
    scenario.rules.local_player_signals = true;
    auto figure = scenario.regiments.front();
    figure.id = {3};
    figure.autonomous_single_figure = true;
    figure.disallow_temporary_command = true;
    figure.pose.position = position;
    scenario.regiments.push_back(figure);
    UnitSpec mercenary;
    mercenary.id = {5};
    mercenary.regiment = figure.id;
    mercenary.pose = figure.pose;
    mercenary.speed = 4.f;
    scenario.units.push_back(mercenary);
    return scenario;
}
}

TEST_CASE("control.berserker_joins_infantry_without_yielding_possession") {
    const auto scenario = BerserkerDuel();
    const auto mercenary = scenario.units.back();
    auto created = CreateWorld(scenario, 2);
    REQUIRE(created);
    auto &world = created.value;
    auto nav = FlatNavigationService{};
    const auto submit = [&](Command command) {
        command.unit = mercenary.id;
        const CommandEnvelope input{world.tick, world.tick + 1, command};
        REQUIRE(Step(world, {&input, 1}, {}, nav));
    };
    auto *unit = FindUnit(world, mercenary.id);
    submit({CommandKind::AcquireControl});
    Command join{CommandKind::SetRegimentFollowing};
    join.unit = mercenary.id;
    join.regiment = {2};
    join.follow_enabled = true;
    CHECK(ApplyControlCommand(world, join) == Status::Conflict);
    join.regiment = {1};
    REQUIRE(ApplyControlCommand(world, join) == Status::Ok);

    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(AttachedInfantry(*FindRegiment(world, mercenary.regiment)) == RegimentId{1});
    const test::TempDir temporary;
    const auto file = temporary.path / "attached-berserker.json";
    REQUIRE(io::SaveSnapshot(file, Capture(world)));
    const auto saved = io::LoadSnapshot(file);
    REQUIRE(saved);
    auto resumed = Restore(saved.value);
    REQUIRE(resumed);
    Order march;
    march.type = OrderType::MoveTo;
    march.recipient = {1};
    march.point = {-3.f, 0.f, 0.f};
    REQUIRE(SubmitOrder(world, march) == Status::Ok);
    REQUIRE(SubmitOrder(resumed.value, march) == Status::Ok);
    for (unsigned i = 0; i < 110; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(Step(resumed.value, {}, {}, nav));
    }
    CHECK(StateHash(world) == StateHash(resumed.value));
    CHECK(unit->pose.position.x > -6.f);
    CHECK(world.controlled == mercenary.id);
    CHECK(unit->regiment == mercenary.regiment);
    CHECK(world.officers.empty());
    CHECK(FindRegiment(world, {1})->units.size() == 2);

    Command leave{CommandKind::MoveControlledUnit};
    leave.velocity = {0.f, 3.f, 0.f};
    const float y = unit->pose.position.y;
    submit(leave);
    for (unsigned i = 0; i < 25; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(unit->pose.position.y > y + 3.f);
    CHECK(world.controlled == mercenary.id);
    CHECK_FALSE(AttachedInfantry(*FindRegiment(world, mercenary.regiment)));
}

TEST_CASE("control.berserker_delayed_attachment_requires_infantry_still_in_reach") {
    auto created = CreateWorld(BerserkerDuel(), 2);
    REQUIRE(created);
    auto &world = created.value;
    const FlatNavigationService nav;
    const UnitId mercenary{5};
    REQUIRE(AcquireControl(world, mercenary) == Status::Ok);

    Order join;
    join.recipient = {3};
    join.target_regiment = {1};
    join.type = OrderType::AttachToInfantry;
    join.delivery_tick = world.tick + 100;
    REQUIRE(SubmitOrder(world, join) == Status::Ok);

    Order march;
    march.recipient = {1};
    march.type = OrderType::MoveTo;
    march.point = {-3.f, 0.f, 0.f};
    REQUIRE(SubmitOrder(world, march) == Status::Ok);
    while (world.tick < join.delivery_tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE_FALSE(NearbyInfantryRegiment(world, *FindUnit(world, mercenary)));

    REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(AttachedInfantry(*FindRegiment(world, join.recipient)));
    CHECK(world.controlled == mercenary);
}

TEST_CASE("control.berserker_attached_controlled_unit_still_attacks_local_enemies") {
    auto scenario = BerserkerDuel();
    scenario.regiments[1].pose.position = {-9.7f, 3.f, 0.f};
    for (auto &enemy : std::span(scenario.units).subspan(2, 2)) {
        enemy.pose = scenario.regiments[1].pose;
        enemy.health = 90.f;
    }
    scenario.units.back().health = 90.f;
    auto created = CreateWorld(scenario, 3);
    REQUIRE(created);
    auto &world = created.value;
    const FlatNavigationService nav;
    const UnitId mercenary{5};
    REQUIRE(AcquireControl(world, mercenary) == Status::Ok);
    REQUIRE(ApplyControlCommand(world, {.kind = CommandKind::SetRegimentFollowing,
        .regiment = {1}, .unit = mercenary, .follow_enabled = true}) == Status::Ok);
    bool attacked = false;
    for (unsigned i = 0; i < 30 && !attacked; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        attacked = std::ranges::any_of(world.events, [&](const auto &event) {
            return event.kind == EventKind::AttackLaunched && event.source == mercenary &&
                UnitTeam(world, *FindUnit(world, event.target)) == 1;
        });
    }
    CHECK(attacked);
    CHECK(world.controlled == mercenary);
    CHECK(AttachedInfantry(*FindRegiment(world, {3})) == RegimentId{1});
}

TEST_CASE("control.berserker_detaches_on_death_or_an_independent_order") {
    auto created = CreateWorld(BerserkerDuel(), 3);
    REQUIRE(created);
    auto &world = created.value;
    auto &figure = *FindRegiment(world, {3});
    const UnitId mercenary{5};
    const FlatNavigationService nav;
    REQUIRE(AcquireControl(world, mercenary) == Status::Ok);
    REQUIRE(ApplyControlCommand(world, {.kind = CommandKind::SetRegimentFollowing,
        .regiment = {1}, .unit = mercenary, .follow_enabled = true}) == Status::Ok);
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(AttachedInfantry(figure) == RegimentId{1});

    SUBCASE("a lower priority ordinary order replaces attachment") {
        Order hold;
        hold.recipient = figure.id;
        hold.type = OrderType::Hold;
        REQUIRE(SubmitOrder(world, hold) == Status::Ok);
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(figure.order);
        CHECK(figure.order->type == OrderType::Hold);
    }
    SUBCASE("death of the friendly formation leaves the hero alive") {
        for (const UnitId target : {UnitId{1}, UnitId{2}})
            world.attacks.push_back({{world.next_event_id++}, {3}, target, world.tick, 200.f, true, 100.f, true});
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(FindRegiment(world, {1})->units.empty());
        CHECK(FindUnit(world, mercenary)->alive);
        CHECK(world.controlled == mercenary);
    }
    SUBCASE("death of the hero leaves the friendly formation intact") {
        world.attacks.push_back({{world.next_event_id++}, {3}, mercenary, world.tick, 200.f, true, 100.f, true});
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(figure.units.empty());
        CHECK(FindRegiment(world, {1})->units.size() == 2);
        CHECK_FALSE(world.controlled);
    }
    CHECK_FALSE(AttachedInfantry(figure));
    REQUIRE(Restore(Capture(world)));
}

TEST_CASE("control.berserker_ai_joins_only_as_it_enters_friendly_infantry") {
    auto scenario = BerserkerDuel({-14.f, 1.8f, 0.f});
    scenario.regiments[1].pose.position.y = 1.8f;
    for (auto &enemy : std::span(scenario.units).subspan(2, 2))
        enemy.pose = scenario.regiments[1].pose;
    auto created = CreateWorld(scenario, 5);
    REQUIRE(created);
    auto &world = created.value;
    const auto &figure = *FindRegiment(world, {3});
    const GridNavigationService nav({}, .4f, 100, 100, {-20.f, -20.f, 0.f});
    REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(AttachedInfantry(figure));
    for (unsigned i = 0; i < 90 && !AttachedInfantry(figure); ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CAPTURE(figure.pose.position.x);
    CAPTURE(figure.pose.position.y);
    CAPTURE(int(figure.ai_action));
    CAPTURE(figure.route.size());
    CHECK(AttachedInfantry(figure) == RegimentId{1});
    CHECK(FindRegiment(world, {1})->units.size() == 2);
    CHECK(FindUnit(world, {5})->regiment == figure.id);
}

TEST_CASE("control.dragon_without_officer_owns_its_movement_and_altitude") {
    auto scenario = test::Duel();
    scenario.units[0].dragon_body_wound_limit = 4;
    scenario.regiments[0].flight_capable = true;
    scenario.regiments[0].autonomous_single_figure = true;
    scenario.field_bounds = TerrainFieldBounds{30.f, 20.f};
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const UnitId dragon{1};
    auto *regiment = FindRegiment(world, {1});
    const auto *unit = FindUnit(world, dragon);
    const float start = unit->pose.position.x;
    FlatNavigationService nav;
    const auto submit = [&](Command command) {
        command.unit = dragon;
        const CommandEnvelope input{world.tick, world.tick + 1, command};
        REQUIRE(Step(world, {&input, 1}, {}, nav));
    };
    submit({CommandKind::AcquireControl});
    REQUIRE(world.controlled == dragon);
    CHECK(world.officers.empty());
    Command climb{CommandKind::SetFlightAltitude};
    climb.regiment = regiment->id;
    climb.flight_altitude = FlightAltitude::High;
    submit(climb);
    CHECK(regiment->flight_altitude == FlightAltitude::High);
    CHECK(unit->pose.position.z > 0.f);
    Command move{CommandKind::MoveControlledUnit};
    move.velocity = {1.f, 0.f, 0.f};
    submit(move);
    for (int tick = 0; tick < 40; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(unit->pose.position.x > start + 1.f);
    CHECK(unit->pose.position.z == FlightHeight(FlightAltitude::High));
    CHECK(regiment->pose == unit->pose);

    Command face{CommandKind::FaceControlledUnit};
    face.pose.yaw = .25f;
    submit(face);
    const auto before_strafe = unit->pose.position;
    move.velocity = {0.f, 1.f, 0.f};
    submit(move);
    CHECK(unit->pose.position.y > before_strafe.y);
    CHECK(unit->pose.yaw == doctest::Approx(.25f));

    const auto before_reverse = unit->pose.position;
    move.velocity = {-1.f, 0.f, 0.f};
    submit(move);
    CHECK(unit->pose.position.x < before_reverse.x);
    CHECK(unit->pose.yaw == doctest::Approx(.25f));
    CHECK(regiment->pose == unit->pose);
    submit({CommandKind::ReleaseControl});
    CHECK_FALSE(world.controlled);
}

TEST_CASE("control.airborne_dragon_keeps_moving_under_outward_steering_at_field_limits") {
    auto scenario = test::Duel();
    scenario.field_bounds = TerrainFieldBounds{20.f, 14.f};
    scenario.regiments[0].flight_capable = true;
    scenario.regiments[0].autonomous_single_figure = true;
    scenario.units[0].dragon_body_wound_limit = 4;
    scenario.units[0].speed = 8.f;
    Vec3 start{16.f, 0.f, 0.f};
    Vec3 outward{8.f, 0.f, 0.f};
    SUBCASE("head-on edge") {}
    SUBCASE("diagonal corner") {
        start = {-16.f, 10.f, 0.f};
        outward = {-5.6f, 5.6f, 0.f};
    }
    SUBCASE("southeast corner with a small inward residual") {
        start = {19.7f, -13.7f, 0.f};
        outward = {8.f, .02f, 0.f};
    }
    SUBCASE("northwest corner with a small inward residual") {
        start = {-19.7f, 13.7f, 0.f};
        outward = {-8.f, -.02f, 0.f};
    }
    SUBCASE("southeast corner with a small outward residual") {
        start = {19.7f, -13.7f, 0.f};
        outward = {8.f, -.02f, 0.f};
    }
    SUBCASE("northwest corner with a small outward residual") {
        start = {-19.7f, 13.7f, 0.f};
        outward = {-8.f, .02f, 0.f};
    }
    scenario.regiments[0].pose.position = scenario.units[0].pose.position = start;

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const UnitId dragon{1};
    const auto &unit = *FindUnit(world, dragon);
    const auto &regiment = *FindRegiment(world, {1});
    const FlatNavigationService nav;
    const auto submit = [&](Command command) {
        command.unit = dragon;
        const CommandEnvelope input{world.tick, world.tick + 1, command};
        REQUIRE(Step(world, {&input, 1}, {}, nav));
    };
    submit({CommandKind::AcquireControl});
    submit({.kind = CommandKind::SetFlightAltitude, .regiment = regiment.id,
            .flight_altitude = FlightAltitude::High});
    for (int tick = 0; tick < 70; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(unit.pose.position.z == FlightHeight(FlightAltitude::High));
    constexpr float aim = .25f;
    submit({.kind = CommandKind::FaceControlledUnit, .pose = {{}, aim}});

    const auto footprint = Footprint(regiment);
    const auto inset = TerrainFieldInset(*scenario.field_bounds, aim,
                                        footprint.depth_m * .5f, footprint.width_m * .5f);
    float shortest_window = 100.f;
    float longest_step = 0.f;
    bool stayed_in_field = true;
    for (int window = 0; window < 20; ++window) {
        const Vec3 from = unit.pose.position;
        for (int tick = 0; tick < 20; ++tick) {
            // The client resends held input each step.
            const Vec3 before = unit.pose.position;
            submit({.kind = CommandKind::MoveControlledUnit, .velocity = outward});
            longest_step = std::max(longest_step, Distance(before, unit.pose.position));
            stayed_in_field &= std::abs(unit.pose.position.x) <= inset.x + .00001f &&
                std::abs(unit.pose.position.y) <= inset.y + .00001f;
        }
        shortest_window = std::min(shortest_window, Distance(from, unit.pose.position));
    }
    CHECK(stayed_in_field);
    CHECK(longest_step <= .401f);
    CHECK(shortest_window > 1.f);
    CHECK(Distance(unit.desired_velocity, outward) < .001f);
    CHECK(unit.pose.yaw == doctest::Approx(aim));

    const Vec3 before = unit.pose.position;
    const Vec3 inward{-std::copysign(5.f, before.x), -std::copysign(5.f, before.y), 0.f};
    submit({.kind = CommandKind::MoveControlledUnit, .velocity = inward});
    CHECK(unit.pose.position.x == doctest::Approx(before.x + .05f * inward.x));
    CHECK(unit.pose.position.y == doctest::Approx(before.y + .05f * inward.y));
    CHECK(regiment.pose == unit.pose);
}

TEST_CASE("control.airborne_dragon_keeps_usable_input_components_at_field_limits") {
    auto scenario = test::Duel();
    scenario.field_bounds = TerrainFieldBounds{20.f, 14.f};
    auto &spec = scenario.regiments[0];
    spec.flight_capable = true;
    spec.autonomous_single_figure = true;
    scenario.units[0].dragon_body_wound_limit = 4;
    scenario.units[0].speed = 10.f;
    const auto footprint = Footprint(spec.formation, 1);
    const auto inset = TerrainFieldInset(*scenario.field_bounds, 0.f,
                                        footprint.depth_m * .5f, footprint.width_m * .5f);
    Vec3 start{inset.x, 0.f, 0.f};
    Vec3 input{8.f, 5.f, 0.f};
    Vec3 expected_velocity{0.f, 5.f, 0.f};
    SUBCASE("oblique steering toward positive Y") {}
    SUBCASE("oblique steering toward negative Y") {
        input.y = expected_velocity.y = -5.f;
    }
    SUBCASE("one inward component at the corner") {
        start.y = -inset.y;
        input = {-4.f, -8.f, 0.f};
        expected_velocity = {-4.f, 0.f, 0.f};
    }
    spec.pose.position = scenario.units[0].pose.position = start;

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const UnitId dragon{1};
    const auto &unit = *FindUnit(world, dragon);
    const FlatNavigationService nav;
    const auto submit = [&](Command command) {
        command.unit = dragon;
        const CommandEnvelope envelope{world.tick, world.tick + 1, command};
        REQUIRE(Step(world, {&envelope, 1}, {}, nav));
    };
    submit({CommandKind::AcquireControl});
    submit({.kind = CommandKind::SetFlightAltitude, .regiment = {1}, .flight_altitude = FlightAltitude::High});
    for (int tick = 0; tick < 70; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(unit.pose.position.z == FlightHeight(FlightAltitude::High));
    CHECK(unit.pose.position.x == doctest::Approx(start.x));
    CHECK(unit.pose.position.y == doctest::Approx(start.y));

    const Vec3 from = unit.pose.position;
    submit({.kind = CommandKind::MoveControlledUnit, .velocity = input});
    CHECK(unit.pose.position.x == doctest::Approx(from.x + .05f * expected_velocity.x));
    CHECK(unit.pose.position.y == doctest::Approx(from.y + .05f * expected_velocity.y));
}

TEST_CASE("control.near_head_on_airborne_dragon_has_consistent_bank_at_either_edge") {
    const auto displacement = [](float edge_sign, float lateral) {
        auto scenario = test::Duel();
        scenario.field_bounds = TerrainFieldBounds{20.f, 14.f};
        auto &spec = scenario.regiments[0];
        spec.flight_capable = true;
        spec.autonomous_single_figure = true;
        auto &unit = scenario.units[0];
        unit.dragon_body_wound_limit = 4;
        unit.speed = 10.f;
        const auto footprint = Footprint(spec.formation, 1);
        const auto inset = TerrainFieldInset(*scenario.field_bounds, 0.f,
                                            footprint.depth_m * .5f, footprint.width_m * .5f);
        spec.pose.position = unit.pose.position = {edge_sign * inset.x, 0.f, 0.f};

        auto created = CreateWorld(scenario, 42);
        REQUIRE(created);
        auto &world = created.value;
        const UnitId dragon{1};
        REQUIRE(AcquireControl(world, dragon) == Status::Ok);
        auto *controlled = FindUnit(world, dragon);
        controlled->pose.position.z = FlightHeight(FlightAltitude::High);
        const Vec3 from = controlled->pose.position;
        REQUIRE(ApplyControlCommand(world, {.kind = CommandKind::MoveControlledUnit, .unit = dragon,
            .velocity = {edge_sign * 8.f, edge_sign * lateral, 0.f}}) == Status::Ok);
        AdvanceControlled(world, .05f, nullptr);
        return controlled->pose.position - from;
    };

    for (const float edge_sign : {1.f, -1.f}) {
        const Vec3 almost_head_on = displacement(edge_sign, -.078f);
        const Vec3 opposite = displacement(edge_sign, .082f);
        const Vec3 slightly_more_lateral = displacement(edge_sign, -.082f);
        CHECK(Length(almost_head_on) > .3f);
        CHECK(Length(slightly_more_lateral) > .3f);
        CHECK(Distance(almost_head_on, slightly_more_lateral) < .1f);
        CHECK(Distance(opposite, slightly_more_lateral) < .1f);
    }
}

TEST_CASE("control.monster_melee_dragon_sweeps_close_enemies_before_using_breath") {
    auto scenario = test::Duel(2);
    auto &dragon = scenario.units[0];
    dragon.pose.position = {};
    dragon.dragon_body_wound_limit = 4;
    dragon.weapon = {.damage = 7.f, .range = 5.f, .cooldown_ticks = 34, .windup_ticks = 6};
    dragon.ranged_attack = WeaponSpec{.damage = 5.f, .range = 20.f, .cooldown_ticks = 52};
    dragon.ranged_weapon = RangedWeapon::Arcane;
    dragon.ammunition = 5;
    scenario.regiments[0].flight_capable = true;
    scenario.regiments[0].autonomous_single_figure = true;
    scenario.units[2].pose.position = {3.f, -1.5f, 0.f};
    scenario.units[3].pose.position = {3.f, 1.5f, 0.f};
    auto ranged_enemy = scenario.units[3];
    ranged_enemy.id = {5};
    ranged_enemy.pose.position = {10.f, 0.f, 0.f};
    scenario.units.push_back(ranged_enemy);
    auto rear_enemy = ranged_enemy;
    rear_enemy.id = {6};
    rear_enemy.pose.position = {-2.f, 0.f, 0.f};
    scenario.units.push_back(rear_enemy);
    scenario.units.erase(scenario.units.begin() + 1);
    auto created = CreateWorld(scenario, 2);
    INFO((created.diagnostics.empty() ? "" : created.diagnostics.front().message));
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    auto &source = *FindUnit(world, {1});
    CHECK(SelectControlledFigureTarget(world, source, 0.f) == UnitId{3});
    REQUIRE(ApplyControlCommand(world, {.kind = CommandKind::AttackControlledUnit,
        .unit = {1}, .target = {5}}) == Status::Ok);

    std::vector<BattleEvent> launches;
    BuildCombatEvents(world, launches);
    std::erase_if(launches, [](const auto &event) { return event.source != UnitId{1}; });
    REQUIRE(launches.size() == 2);
    CHECK_FALSE(launches[0].projectile);
    CHECK_FALSE(launches[1].projectile);
    CHECK(launches[0].target == UnitId{3});
    CHECK(launches[1].target == UnitId{4});
    CHECK(launches[1].reason.starts_with(ControlledDragonSweepReason));
    CHECK(launches[1].due_tick == launches[0].due_tick + 3);
    CommitCombatEvents(world, launches);
    CHECK(source.ammunition_remaining == 5);

    launches.clear();
    BuildCombatEvents(world, launches);
    CHECK(std::ranges::none_of(launches, [](const auto &event) { return event.source == UnitId{1}; }));

    world.tick += 30;
    launches.clear();
    BuildCombatEvents(world, launches);
    CHECK(std::ranges::any_of(launches, [](const auto &event) {
        return event.source == UnitId{1} && !event.projectile;
    }));

    FindUnit(world, {3})->pose.position.z = 8.f;
    FindUnit(world, {4})->pose.position.z = 8.f;
    FindUnit(world, {6})->pose.position.x = -8.f;
    CHECK(SelectControlledFigureTarget(world, source, 0.f) == UnitId{5});
    launches.clear();
    BuildCombatEvents(world, launches);
    CHECK(std::ranges::any_of(launches, [](const auto &event) {
        return event.source == UnitId{1} && event.projectile && event.target == UnitId{5};
    }));

    world.scenario.obstacles.push_back({1.f, -3.f, 1.3f, 3.f, true});
    CHECK_FALSE(SelectControlledFigureTarget(world, source, 0.f));
    launches.clear();
    BuildCombatEvents(world, launches);
    CHECK(std::ranges::none_of(launches, [](const auto &event) { return event.source == UnitId{1}; }));
}

TEST_CASE("control.monster_melee_dual_axes_land_in_two_separate_impacts") {
    auto scenario = test::Duel();
    scenario.regiments[0].autonomous_single_figure = true;
    scenario.regiments[0].pose.position = {};
    scenario.regiments[1].pose.position = {1.6f, 0.f, 0.f};
    scenario.units[0].equipment.push_back(PairedAxesEquipmentId);
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.units[0].weapon = {.damage = 6.f, .range = 2.f, .cooldown_ticks = 25, .windup_ticks = 4};
    scenario.units[1].pose = scenario.regiments[1].pose;
    scenario.units[1].health = 30.f;
    auto created = CreateWorld(scenario, 2);
    REQUIRE(created);
    auto &world = created.value;
    const FlatNavigationService nav;
    const CommandEnvelope input[] = {
        {0, 1, {.kind = CommandKind::AcquireControl, .unit = {1}}},
        {0, 2, {.kind = CommandKind::AttackControlledUnit, .unit = {1}, .target = {2}}}
    };
    REQUIRE(Step(world, input, {}, nav));

    auto launches = world.events;
    std::erase_if(launches, [](const auto &event) {
        return event.kind != EventKind::AttackLaunched || event.source != UnitId{1};
    });
    REQUIRE(launches.size() == 2);
    CHECK_FALSE(launches[0].projectile);
    CHECK_FALSE(launches[1].projectile);
    CHECK(launches[0].target == UnitId{2});
    CHECK(launches[1].target == UnitId{2});
    CHECK(launches[1].due_tick == launches[0].due_tick + 3);
    CHECK(launches[1].reason.starts_with(ControlledOffHandStrikeReason));
    CHECK(FindUnit(world, {1})->ready_tick == 25);
    while (world.tick < launches[0].due_tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindUnit(world, {2})->health < 30.f);
    const auto after_first = FindUnit(world, {2})->health;
    const test::TempDir temporary;
    const auto file = temporary.path / "dual-axes.json";
    REQUIRE(io::SaveSnapshot(file, Capture(world)));
    const auto saved = io::LoadSnapshot(file);
    REQUIRE(saved);
    auto resumed = Restore(saved.value);
    REQUIRE(resumed);
    while (world.tick < launches[1].due_tick) {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(Step(resumed.value, {}, {}, nav));
    }
    CHECK(FindUnit(world, {2})->health < after_first);
    CHECK(StateHash(world) == StateHash(resumed.value));
}

TEST_CASE("control.monster_targeting_replaces_an_unusable_ranged_target") {
    auto scenario = test::Duel(2);
    auto &source = scenario.units[0];
    auto &friendly = scenario.units[1];
    auto &preferred = scenario.units[2];
    auto &alternative = scenario.units[3];
    source.pose = {};
    scenario.regiments[0].pose = {};
    scenario.regiments[0].autonomous_single_figure = true;
    friendly.pose.position = {6.f, 0.f, 0.f};
    friendly.regiment = {3};
    scenario.regiments.push_back({.id = friendly.regiment, .pose = friendly.pose});
    scenario.rules.regiment_tactics = true;
    bool pegasus_takes_off = false;
    SUBCASE("a friendly figure obstructs the dragon's preferred breath target") {
        source.dragon_body_wound_limit = 4;
        source.weapon.range = 5.f;
        source.ranged_weapon = RangedWeapon::Arcane;
        source.ranged_attack = WeaponSpec{.range = 20.f};
        source.ammunition = 5;
        scenario.regiments[0].flight_capable = true;
        preferred.pose.position = {12.f, 0.f, 0.f};
        alternative.pose.position = {12.f, 6.f, 0.f};
    }
    SUBCASE("the lizard's preferred target is outside the actual firing sector") {
        source.archer = true;
        source.platform = BattlePlatform::Catapult;
        source.weapon.range = 55.f;
        preferred.pose.position = {15.f, 16.f, 0.f};
        alternative.pose.position = {32.f, -31.f, 0.f};
    }
    SUBCASE("terrain obstructs the lizard's preferred shot") {
        source.archer = true;
        source.platform = BattlePlatform::Catapult;
        source.weapon.range = 55.f;
        preferred.pose.position = {22.f, 0.f, 0.f};
        alternative.pose.position = {22.f, -12.f, 0.f};
        scenario.obstacles.push_back({9.f, -1.f, 10.f, 1.f, true});
    }
    SUBCASE("the lizard's preferred target takes off on a Pegasus") {
        source.archer = true;
        source.platform = BattlePlatform::Catapult;
        source.weapon.range = 55.f;
        preferred.troop = UnitTroop::Mounted;
        preferred.pose.position = {22.f, 0.f, 0.f};
        alternative.pose.position = {22.f, -12.f, 0.f};
        scenario.regiments[1].flight_capable = true;
        pegasus_takes_off = true;
    }
    auto created = CreateWorld(scenario, 2);
    REQUIRE(created);
    auto &world = created.value;
    for (const auto &unit : scenario.units)
        FindUnit(world, unit.id)->pose = unit.pose;
    REQUIRE(AcquireControl(world, source.id) == Status::Ok);
    REQUIRE(ApplyControlCommand(world, {.kind = CommandKind::AttackControlledUnit,
        .unit = source.id, .target = preferred.id}) == Status::Ok);
    if (pegasus_takes_off)
        FindUnit(world, preferred.id)->pose.position.z = FlightHeight(FlightAltitude::Low);
    std::vector<BattleEvent> launches;
    BuildCombatEvents(world, launches);
    CHECK(std::ranges::any_of(launches, [&](const auto &event) {
        return event.source == source.id && event.projectile && event.target == alternative.id;
    }));
    if (source.platform == BattlePlatform::Catapult)
        CHECK(SelectControlledFigureTarget(world, *FindUnit(world, source.id), 0.f) == alternative.id);
}

TEST_CASE("control.hill_slows_a_possessed_independent_officer_uphill") {
    auto scenario = test::Duel();
    UnitSpec officer;
    officer.id = {3};
    officer.pose.position = {-20, 0, 0};
    SUBCASE("foot officer") {}
    SUBCASE("mounted officer") {
        officer.troop = UnitTroop::Mounted;
        officer.cavalry = CavalryClass::Light;
    }
    scenario.units.push_back(officer);
    scenario.officers.push_back({{1}, officer.id, 1});
    auto flat = CreateWorld(scenario, 42);
    REQUIRE(flat);
    scenario.hill = TerrainHill{};
    auto hill = CreateWorld(scenario, 42);
    REQUIRE(hill);

    FlatNavigationService navigation;
    Command move;
    move.kind = CommandKind::MoveControlledUnit;
    move.unit = officer.id;
    move.velocity = {2, 0, 0};
    const CommandEnvelope input{0, 1, move};
    for (auto *world : {&flat.value, &hill.value}) {
        REQUIRE(AcquireControl(*world, officer.id) == Status::Ok);
        REQUIRE(Step(*world, std::span{&input, 1}, {}, navigation));
    }
    const auto flat_position = FindUnit(flat.value, officer.id)->pose.position;
    const auto hill_position = FindUnit(hill.value, officer.id)->pose.position;
    CHECK(hill_position.x > officer.pose.position.x);
    CHECK(hill_position.x < flat_position.x);
    CHECK(hill_position.z == officer.pose.position.z);
}

TEST_CASE("control.acquire_switch_preserves_state") {
    auto w = CreateWorld(test::Duel(2), 42).value;
    auto &u = w.units[0];
    u.health = .75f;
    u.ready_tick = 99;
    u.equipment = {1, 2};
    CHECK(AcquireControl(w, {1}) == Status::Ok);
    auto next = w.next_event_id;
    CHECK(AcquireControl(w, {1}) == Status::Ok);
    CHECK(w.next_event_id == next);
    CHECK(AcquireControl(w, {2}) == Status::Ok);
    CHECK(u.control == ControlMode::Returning);
    CHECK(u.health == .75f);
    CHECK(u.ready_tick == 99);
    CHECK(u.equipment.size() == 2);
    CHECK(GetStats(w).living_units == 4);
    CHECK(AcquireControl(w, {999}) == Status::NotFound);
    CHECK(w.controlled.value == 2);
}
TEST_CASE("control.single_movement_authority") {
    auto w = CreateWorld(test::Duel(), 42).value;
    FlatNavigationService nav;
    AcquireControl(w, {1});
    auto start = w.units[0].pose.position;
    w.regiments[0].route = {{{0, 0, 0}, 0}};
    Command c;
    c.kind = CommandKind::MoveControlledUnit;
    c.unit = {1};
    c.velocity = {0, 200, 0};
    CommandEnvelope e{0, 1, c};
    REQUIRE(Step(w, std::span{&e, 1}, {}, nav));
    CHECK(w.units[0].pose.position.x == start.x);
    CHECK(w.units[0].pose.position.y == doctest::Approx(.1f));
    REQUIRE(Step(w, {}, {}, nav));
    CHECK(w.units[0].pose.position.y == doctest::Approx(.2f));
    auto actual = w.units[0].pose.position;
    CHECK(ReleaseControl(w, {1}) == Status::Ok);
    CHECK(w.units[0].pose.position == actual);
    CHECK(w.units[0].control == ControlMode::Returning);
}
TEST_CASE("control.friendly_ranks_step_aside_and_refill_after_the_officer_passes") {
    auto scenario = test::Duel(9);
    scenario.rules.local_melee = true;
    scenario.rules.adaptive_battle = true;
    scenario.regiments.resize(1);
    scenario.regiments.front().formation = {3, 1.1f, .25f};
    scenario.units.resize(9);
    for (auto &unit : scenario.units)
        unit.speed = 4.f;
    auto officer_id = UnitId{8};
    float expected_sidestep = .5f;
    float required_separation = .499f;
    SUBCASE("regimental officer on foot") {}
    SUBCASE("independent officer on horseback") {
        auto officer = UnitSpec{};
        officer_id = officer.id = {10};
        officer.pose.position = {-12.5f, 0.f, 0.f};
        officer.speed = 6.4f;
        officer.troop = UnitTroop::Mounted;
        scenario.units.push_back(officer);
        expected_sidestep = .63f;
        required_separation = .624f;
    }
    scenario.officers.push_back({{1}, officer_id, officer_id == UnitId{8} ? 2u : 1u});
    auto result = CreateWorld(scenario, 42);
    REQUIRE(result);
    auto &world = result.value;
    const auto &regiment = world.regiments.front();
    const auto original_slots = regiment.slots;
    REQUIRE(AcquireControl(world, officer_id) == Status::Ok);
    const auto &officer = *FindUnit(world, officer_id);
    auto move = Command{};
    move.kind = CommandKind::MoveControlledUnit;
    move.unit = officer_id;
    move.velocity = {officer.speed, 0.f, 0.f};
    const CommandEnvelope walk{world.tick, 1, move};
    FlatNavigationService navigation;
    REQUIRE(Step(world, std::span{&walk, 1}, {}, navigation));

    float sidestep = 0.f;
    float min_separation = 10.f;
    for (int tick = 0; tick < 45 && officer.pose.position.x < -7.f; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        sidestep = std::max(sidestep, std::abs(FindUnit(world, {5})->pose.position.y));
        for (auto id : regiment.units)
            if (id != officer_id)
                min_separation = std::min(min_separation,
                    Distance(FindUnit(world, id)->pose.position, officer.pose.position));
    }
    CHECK(sidestep >= expected_sidestep);
    CHECK(officer.pose.position.x >= -7.f);
    CHECK(std::abs(officer.pose.position.y) < .001f);
    CHECK(min_separation >= required_separation);
    CHECK(regiment.slots == original_slots);
    const auto &passed_soldier = *FindUnit(world, {5});
    CHECK(passed_soldier.pose == original_slots[passed_soldier.slot_index]);

    move.velocity = {};
    const CommandEnvelope halt{world.tick, 2, move};
    REQUIRE(Step(world, std::span{&halt, 1}, {}, navigation));
    for (int tick = 0; tick < 30; ++tick)
        REQUIRE(Step(world, {}, {}, navigation));
    for (auto id : regiment.units) {
        const auto &unit = *FindUnit(world, id);
        if (id != officer_id)
            CHECK(unit.pose == original_slots[unit.slot_index]);
    }
}
TEST_CASE("control.enemy_rank_still_blocks_the_possessed_officer") {
    auto scenario = test::Duel();
    scenario.rules.local_melee = true;
    scenario.rules.adaptive_battle = true;
    scenario.regiments.erase(scenario.regiments.begin());
    scenario.units.erase(scenario.units.begin());
    scenario.units.front().weapon.damage = 0.f;
    auto officer = UnitSpec{};
    officer.id = {3};
    officer.pose.position = {8.f, 0.f, 0.f};
    scenario.units.push_back(officer);
    scenario.officers.push_back({{1}, officer.id, 1});
    auto result = CreateWorld(scenario, 42);
    REQUIRE(result);
    auto &world = result.value;
    REQUIRE(AcquireControl(world, officer.id) == Status::Ok);
    auto move = Command{};
    move.kind = CommandKind::MoveControlledUnit;
    move.unit = officer.id;
    move.velocity = {2.f, 0.f, 0.f};
    const CommandEnvelope walk{world.tick, 1, move};
    FlatNavigationService navigation;
    REQUIRE(Step(world, std::span{&walk, 1}, {}, navigation));
    for (int tick = 0; tick < 40; ++tick)
        REQUIRE(Step(world, {}, {}, navigation));
    const auto &enemy = *FindUnit(world, {2});
    CHECK(enemy.pose.position == Vec3{10.f, 0.f, 0.f});
    const auto x = FindUnit(world, officer.id)->pose.position.x;
    CHECK(x > 9.4f);
    CHECK(x <= 9.451f);
}
TEST_CASE("control.external_input_atomic_conflict_and_latest_sample") {
    auto w = CreateWorld(test::Duel(), 42).value;
    AcquireControl(w, {1});
    FlatNavigationService nav;
    Command pose;
    pose.kind = CommandKind::ExternalPoseSample;
    pose.unit = {1};
    pose.pose.position = {10, 20, 0};
    pose.sample_tick = 0;
    Command move;
    move.kind = CommandKind::MoveControlledUnit;
    move.unit = {1};
    move.velocity = {1, 0, 0};
    std::vector<CommandEnvelope> bad{{0, 1, pose}, {0, 2, move}};
    auto hash = StateHash(w);
    CHECK(Step(w, bad, {}, nav).status == Status::Conflict);
    CHECK(StateHash(w) == hash);
    auto second = pose;
    second.pose.position = {30, 40, 0};
    std::vector<CommandEnvelope> samples{{0, 1, pose}, {0, 2, second}};
    REQUIRE(Step(w, samples, {}, nav));
    CHECK(w.units[0].pose.position.x == 30);
    CHECK(w.units[0].pose.position.y == 40);
    CHECK(SetExternalPose(w, {1}, {}, 0) == Status::InvalidInput);
}
TEST_CASE("control.death_releases_once") {
    auto w = CreateWorld(test::Duel(), 42).value;
    AcquireControl(w, {1});
    w.events.clear();
    BattleEvent e;
    e.id = {100};
    e.kind = EventKind::AttackLaunched;
    e.source = {2};
    e.target = {1};
    e.amount = 100;
    e.hit = true;
    e.projectile = true;
    e.due_tick = 1;
    CommitCombatEvents(w, std::span{&e, 1});
    CHECK_FALSE(w.controlled);
    CHECK(w.units[0].control == ControlMode::Dead);
    CHECK(AcquireControl(w, {1}) == Status::NotFound);
    CHECK(std::count_if(w.events.begin(), w.events.end(),
                        [](auto &e) { return e.kind == EventKind::ControlChanged; }) == 1);
}
TEST_CASE("control.hundred_switches") {
    auto w = CreateWorld(test::Duel(2), 42).value;
    FlatNavigationService nav;
    for (uint64_t i = 0; i < 100; ++i) {
        Command c;
        c.kind = CommandKind::AcquireControl;
        c.unit = {i % 2 + 1};
        CommandEnvelope e{w.tick, i + 1, c};
        REQUIRE(Step(w, std::span{&e, 1}, {}, nav));
    }
    CHECK(GetStats(w).living_units == 4);
    CHECK(w.controlled.value == 2);
}
TEST_CASE("control.returning_and_reforming_respect_static_walls") {
    auto s = test::Duel();
    s.obstacles = {{-5, -3, -4, 3}};
    auto w = CreateWorld(s, 42).value;
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(w, {1}, {{0, 0, 0}, 0}, w.tick) == Status::Ok);
    REQUIRE(ReleaseControl(w, {1}) == Status::Ok);
    for (int t = 0; t < 120; ++t) {
        AdvanceFormations(w, .05f);
        CHECK(w.units[0].pose.position.x >= -3.7001f);
    }
    CHECK(w.units[0].control == ControlMode::Returning);
    CHECK(w.units[0].pose.position.x < 0);
    w.units[0].control = ControlMode::FormationControlled;
    w.units[0].pose.position = {0, 0, 0};
    for (int t = 0; t < 120; ++t) {
        AdvanceFormations(w, .05f);
        CHECK(w.units[0].pose.position.x >= -3.7001f);
    }
}

namespace {
Scenario OfficerDuel() {
    auto scenario = test::Duel(3);
    scenario.officers.push_back({{10}, {1}, 2});
    scenario.officers.push_back({{20}, {4}, 2});
    scenario.units[0].speed = 1.f;
    scenario.regiments[1].pose.position.x = 110.f;
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{2})
            unit.pose = scenario.regiments[1].pose;
    return scenario;
}
Command Face(UnitId unit, float yaw) {
    Command c;
    c.kind = CommandKind::FaceControlledUnit;
    c.unit = unit;
    c.pose = {{100, 100, 100}, yaw};
    return c;
}
Command Follow(UnitId unit, RegimentId regiment, bool enabled = true) {
    Command c;
    c.kind = CommandKind::SetRegimentFollowing;
    c.unit = unit;
    c.regiment = regiment;
    c.follow_enabled = enabled;
    return c;
}
}

TEST_CASE("control.stationary_facing_updates_yaw_without_external_translation") {
    auto created = CreateWorld(OfficerDuel(), 42);
    REQUIRE(created);
    auto &w = created.value;
    FlatNavigationService nav;
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    auto *officer = FindUnit(w, {1});
    const auto start = officer->pose.position;
    officer->desired_velocity = {1, 0, 0};
    const CommandEnvelope face{w.tick, 1, Face(officer->id, Pi / 2)};
    REQUIRE(Step(w, std::span{&face, 1}, {}, nav));
    CHECK(officer->pose.position == start);
    CHECK(officer->pose.yaw == doctest::Approx(Pi / 2));
    REQUIRE(Step(w, {}, {}, nav));
    CHECK(officer->pose.position == start);
    CHECK(officer->pose.yaw == doctest::Approx(Pi / 2));
}

TEST_CASE("control.regiment_tracks_officer_translation_and_stationary_turn_then_releases") {
    auto created = CreateWorld(OfficerDuel(), 42);
    REQUIRE(created);
    auto &w = created.value;
    GridNavigationService nav;
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    auto &officer = *FindUnit(w, {1});
    auto &regiment = *FindRegiment(w, {1});
    const auto formation = regiment.formation;
    REQUIRE(SetExternalPose(w, officer.id, {{0, 0, 0}, 0}, w.tick) == Status::Ok);
    const CommandEnvelope begin{w.tick, 1, Follow(officer.id, regiment.id)};
    REQUIRE(Step(w, std::span{&begin, 1}, {}, nav));
    CHECK(regiment.pose.position.x < -9.f);
    for (int i = 0; i < 140; ++i)
        REQUIRE(Step(w, {}, {}, nav));
    REQUIRE(regiment.pose.position.x > -6.f);
    CHECK(regiment.pose.position.x < -1.f);
    CHECK(std::abs(regiment.pose.position.y) < .1f);

    Command walk;
    walk.kind = CommandKind::MoveControlledUnit;
    walk.unit = officer.id;
    walk.velocity = {1, 0, 0};
    const CommandEnvelope move{w.tick, 2, walk};
    REQUIRE(Step(w, std::span{&move, 1}, {}, nav));
    for (int i = 0; i < 80; ++i)
        REQUIRE(Step(w, {}, {}, nav));
    CHECK(regiment.pose.position.x > -1.f);
    const auto turn_from = regiment.pose.position;
    const CommandEnvelope face{w.tick, 3, Face(officer.id, Pi / 2)};
    REQUIRE(Step(w, std::span{&face, 1}, {}, nav));
    for (int i = 0; i < 140; ++i)
        REQUIRE(Step(w, {}, {}, nav));
    CHECK(regiment.formation == formation);
    CHECK(regiment.pose.position.x > turn_from.x + 1.f);
    CHECK(regiment.pose.position.x == doctest::Approx(officer.pose.position.x).epsilon(.08));
    CHECK(regiment.pose.position.y < officer.pose.position.y - 1.f);
    CHECK(regiment.pose.yaw == doctest::Approx(Pi / 2).epsilon(.08));
    const auto stationary = regiment.pose;
    for (int i = 0; i < 30; ++i)
        REQUIRE(Step(w, {}, {}, nav));
    CHECK(regiment.pose == stationary);

    const CommandEnvelope stop{w.tick, 4, Follow(officer.id, regiment.id, false)};
    REQUIRE(Step(w, std::span{&stop, 1}, {}, nav));
    REQUIRE(SetExternalPose(w, officer.id, {{15, 0, 0}, 0}, w.tick) == Status::Ok);
    for (int i = 0; i < 40; ++i)
        REQUIRE(Step(w, {}, {}, nav));
    CHECK(regiment.pose == stationary);
}

TEST_CASE("control.only_assigned_officers_can_start_regiment_follow") {
    auto created = CreateWorld(OfficerDuel(), 42);
    REQUIRE(created);
    auto &w = created.value;
    FlatNavigationService nav;
    REQUIRE(AcquireControl(w, {2}) == Status::Ok);
    const CommandEnvelope soldier{w.tick, 1, Follow({2}, {1})};
    const auto denied = Step(w, std::span{&soldier, 1}, {}, nav);
    REQUIRE(denied);
    CHECK(std::ranges::any_of(denied.value.events,
        [](const auto &e) { return e.kind == EventKind::CommandRejected; }));
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    const CommandEnvelope outsider{w.tick, 2, Follow({1}, {2})};
    const auto outside = Step(w, std::span{&outsider, 1}, {}, nav);
    REQUIRE(outside);
    CHECK(std::ranges::any_of(outside.value.events,
        [](const auto &e) { return e.kind == EventKind::CommandRejected; }));
    const CommandEnvelope officer{w.tick, 3, Follow({1}, {1})};
    const auto accepted = Step(w, std::span{&officer, 1}, {}, nav);
    REQUIRE(accepted);
    CHECK(std::ranges::none_of(accepted.value.events,
        [](const auto &e) { return e.kind == EventKind::CommandRejected; }));
}

TEST_CASE("control.rear_rank_command_moves_the_ranks_ahead_and_halts_on_release") {
    auto created = CreateWorld(OfficerDuel(), 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = *FindRegiment(world, {1});
    const FlatNavigationService nav;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(world, {1}, {{-14, 0, 0}, 0}, world.tick) == Status::Ok);
    auto follow = Follow({1}, {1});
    follow.follow_position = RegimentFollowPosition::RearRank;
    REQUIRE(ApplyControlCommand(world, follow) == Status::Ok);
    for (int i = 0; i < 180; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    const auto &officer = *FindUnit(world, {1});
    REQUIRE(regiment.pose.position.x == doctest::Approx(officer.pose.position.x).epsilon(.005));
    CHECK(std::abs(regiment.pose.position.y - officer.pose.position.y) < .25f);

    Command move;
    move.kind = CommandKind::MoveControlledUnit;
    move.unit = {1};
    move.velocity = {4, 0, 0};
    move.rear_rank_march = true;
    const auto start = regiment.pose.position;
    REQUIRE(ApplyControlCommand(world, move) == Status::Ok);
    for (int i = 0; i < 60; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(regiment.pose.position.x > start.x + 2.f);
    CHECK(regiment.pose.position.x == doctest::Approx(officer.pose.position.x).epsilon(.005));
    CHECK(IsRearRankMarching(world, regiment));
    const test::TempDir dir;
    const auto snapshot_path = dir.path / "rear-rank.json";
    REQUIRE(io::SaveSnapshot(snapshot_path, Capture(world)));
    auto saved = io::LoadSnapshot(snapshot_path);
    REQUIRE(saved);
    auto resumed = Restore(saved.value);
    REQUIRE(resumed);
    CHECK(StateHash(resumed.value) == StateHash(world));
    auto invalid = saved.value;
    FindRegiment(invalid.state, {1})->follow_position = RegimentFollowPosition::BehindOfficer;
    CHECK_FALSE(Restore(invalid));
    invalid = saved.value;
    FindUnit(invalid.state, {2})->rear_rank_march = true;
    CHECK_FALSE(Restore(invalid));
    for (int i = 0; i < 10; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(Step(resumed.value, {}, {}, nav));
    }
    CHECK(StateHash(resumed.value) == StateHash(world));
    move.velocity = {};
    move.rear_rank_march = false;
    const auto halt = regiment.pose;
    REQUIRE(ApplyControlCommand(world, move) == Status::Ok);
    for (int i = 0; i < 20; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(regiment.pose == halt);

    // With a single rank both command posts coincide. Step forward to request distance-follow.
    REQUIRE(SetExternalPose(world, {1}, {officer.pose.position + Vec3{3.f, 0, 0}, 0}, world.tick) == Status::Ok);
    REQUIRE(ApplyControlCommand(world, Follow({1}, {1})) == Status::Ok);
    for (int i = 0; i < 220; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(regiment.pose.position.x < officer.pose.position.x - 1.f);
}

namespace {
Scenario OfficerAndStaff(unsigned count, unsigned columns) {
    auto scenario = test::Duel(count);
    scenario.rules.local_player_signals = scenario.rules.local_melee = true;
    scenario.regiments[0].formation = {columns, 1.1f, .25f};
    scenario.regiments[1].pose.position.x = 70.f;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    scenario.officers = {{{10}, {1}, 2}, {{11}, {2}, 3}, {{12}, {3}, 4}};
    auto &hierarchy = scenario.command_setup.emplace().hierarchy;
    command::CommandNode group;
    group.id = {1};
    group.level = command::Level::Group;
    group.children = {{2}};
    command::CommandNode leaf;
    leaf.id = {2};
    leaf.parent = group.id;
    leaf.level = command::Level::Regiment;
    leaf.regiment = {1};
    leaf.commander = {10};
    hierarchy.nodes = {group, leaf};
    command::OfficerProfile profile;
    profile.officer = {10};
    hierarchy.officers.push_back(profile);
    hierarchy.support = {{{11}, {2}, command::SupportDuty::StandardBearer},
                         {{12}, {2}, command::SupportDuty::Musician}};
    return scenario;
}
} // namespace

TEST_CASE("control.command_group_occupies_real_front_and_rear_files_while_turning_and_walking") {
    bool last = false;
    unsigned count = 15;
    SUBCASE("first rank") {}
    SUBCASE("last rank") { last = true; }
    SUBCASE("short final row") { last = true; count = 12; }
    SUBCASE("one row") { count = 5; }
    auto created = CreateWorld(OfficerAndStaff(count, 5), 42);
    REQUIRE(created);
    auto &world = created.value;
    const auto &r = *FindRegiment(world, {1});
    auto &officer = *FindUnit(world, {1});
    REQUIRE(AcquireControl(world, officer.id) == Status::Ok);
    const float depth = count == 5 ? 0.f : last ? -1.1f : 1.1f;
    REQUIRE(SetExternalPose(world, officer.id, {r.pose.position + Vec3{depth * 1.3f, 0, 0}, 0}, world.tick) == Status::Ok);
    auto follow = Follow(officer.id, r.id);
    if (last)
        follow.follow_position = RegimentFollowPosition::RearRank;
    REQUIRE(ApplyControlCommand(world, follow) == Status::Ok);
    const FlatNavigationService nav;
    const auto advance = [&](int steps) {
        for (int i = 0; i < steps; ++i)
            REQUIRE(Step(world, {}, {}, nav));
    };
    const auto check_rank = [&] {
        const auto forward = Forward(r.pose.yaw), right = Right(r.pose.yaw);
        for (const auto [id, file] : {std::pair{1u, 0.f}, {2u, 1.1f}, {3u, -1.1f}}) {
            const auto offset = FindUnit(world, {id})->pose.position - r.pose.position;
            CHECK(Dot(offset, forward) == doctest::Approx(depth).epsilon(.15));
            CHECK(Dot(offset, right) == doctest::Approx(file).epsilon(.15));
        }
        for (const auto id : r.units) {
            const auto &unit = *FindUnit(world, id);
            const float slot_depth = Dot(unit.slot.position - r.pose.position, forward);
            CHECK(IsFormationFrontRank(r, unit) == (slot_depth >= std::abs(depth) - .2f));
        }
        for (float file : {-2.2f, 2.2f}) {
            const auto post = r.pose.position + forward * depth + right * file;
            CHECK(std::ranges::any_of(r.units, [&](UnitId id) {
                return id.value > 3 && Distance(FindUnit(world, id)->pose.position, post) < .25f;
            }));
        }
        for (const auto id : r.units)
            if (id.value > 3)
                for (uint32_t staff = 1; staff <= 3; ++staff)
                    CHECK(Distance(FindUnit(world, id)->slot.position,
                                   FindUnit(world, {staff})->pose.position) > .65f);
    };
    advance(180);
    check_rank();
    REQUIRE(ApplyControlCommand(world, Face(officer.id, Pi * .5f)) == Status::Ok);
    advance(100);
    CHECK(r.pose.yaw == doctest::Approx(Pi * .5f));
    check_rank();
    const auto start = r.pose.position;
    Command march{.kind = CommandKind::MoveControlledUnit};
    march.unit = officer.id;
    march.velocity = {0, 1, 0};
    march.rear_rank_march = true;
    REQUIRE(ApplyControlCommand(world, march) == Status::Ok);
    advance(60);
    CHECK(r.pose.position.y > start.y + 1.f);
    check_rank();
    const test::TempDir dir;
    const auto path = dir.path / "command-rank.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    const auto saved = io::LoadSnapshot(path);
    REQUIRE_MESSAGE(saved, (saved.diagnostics.empty() ? "" : saved.diagnostics.front().message));
    const auto resumed = Restore(saved.value);
    REQUIRE(resumed);
    CHECK(StateHash(resumed.value) == StateHash(world));
    REQUIRE(ApplyControlCommand(world, Follow(officer.id, r.id, false)) == Status::Ok);
    advance(2);
    CHECK(r.slots == BuildFormationSlots(r.formation, r.pose, count));
}

TEST_CASE("control.muskets_fire_from_their_actual_posts_after_the_officer_exchanges_ranks") {
    bool linear = false;
    bool rear = true;
    SUBCASE("ordinary musketeer moves forward") {}
    SUBCASE("linear musketeer moves forward") { linear = true; }
    SUBCASE("ordinary musketeer moves back") { rear = false; }
    SUBCASE("linear musketeer moves back") { linear = true; rear = false; }
    auto scenario = OfficerAndStaff(10, 5);
    scenario.rules.regiment_tactics = true;
    scenario.rules.linear_infantry = linear;
    scenario.command_setup->hierarchy.support.clear();
    scenario.officers.resize(1);
    const UnitId officer{rear ? 1u : 8u};
    scenario.officers.front().unit = officer;
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{1}) {
            unit.archer = true;
            unit.ranged_weapon = RangedWeapon::Musket;
            unit.weapon = {4.f, 100.f, 20, 4, 400.f};
            unit.ammunition = 3;
        }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const auto &line = *FindRegiment(world, {1});
    for (auto id : line.units)
        FindUnit(world, id)->ready_tick = 300;
    REQUIRE(AcquireControl(world, officer) == Status::Ok);
    auto follow = Follow(officer, line.id);
    if (rear)
        follow.follow_position = RegimentFollowPosition::RearRank;
    REQUIRE(SetExternalPose(world, officer, line.slots[rear ? 7 : 2], world.tick) == Status::Ok);
    REQUIRE(ApplyControlCommand(world, follow) == Status::Ok);
    const FlatNavigationService nav;
    for (int step = 0; step < 120; ++step)
        REQUIRE(Step(world, {}, {}, nav));
    const auto &soldier = *FindUnit(world, {rear ? 8u : 3u});
    REQUIRE(soldier.slot_index == (rear ? 7u : 2u));
    REQUIRE(IsFormationFrontRank(line, soldier) == rear);
    REQUIRE(IsAtFormationPost(line, soldier));
    // Leave the rear shooter's lane clear to isolate the linear infantry restriction.
    if (!rear)
        FindUnit(world, officer)->pose.position.y += 10.f;
    world.tick = 300;
    std::vector<BattleEvent> events;
    StepProfile profile;
    BuildCombatEvents(world, events, nullptr, nullptr, {}, nullptr, &profile);
    CHECK(std::ranges::any_of(events, [&](const auto &event) {
        return event.projectile && event.source == soldier.id;
    }) == (rear || !linear));
    CHECK(profile.front_rank_aim_requests == 4);
    CHECK(profile.front_rank_aim_searches == 1);
    if (!rear) {
        // A blocked rear file cannot observe for the front.
        FindUnit(world, officer)->pose.position.y -= 10.f;
        events.clear();
        BuildCombatEvents(world, events);
        CHECK(std::ranges::any_of(events, [](const auto &event) {
            return event.projectile && event.source == UnitId{5};
        }));
    }
}

TEST_CASE("control.approaching_either_rank_opens_files_without_follow_or_anchor_motion") {
    bool rear = false;
    SUBCASE("approach front") {}
    SUBCASE("approach rear") { rear = true; }
    auto created = CreateWorld(OfficerAndStaff(15, 5), 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &r = *FindRegiment(world, {1});
    auto &officer = *FindUnit(world, {1});
    const auto anchor = r.pose;
    const auto normal = r.slots;
    const auto advance = [&](int steps) {
        for (int i = 0; i < steps; ++i)
            REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    };
    REQUIRE(AcquireControl(world, officer.id) == Status::Ok);
    const float depth = rear ? -1.1f : 1.1f;
    const auto approach = [&](float distance) {
        REQUIRE(SetExternalPose(world, officer.id, {anchor.position + Vec3{depth + (rear ? -distance : distance), 0, 0}, 0}, world.tick) == Status::Ok);
    };
    approach(.7f);
    const auto entered = officer.pose;
    advance(160);
    for (const auto id : r.units)
        if (id.value > 3)
            for (float lateral : {-1.1f, 0.f, 1.1f}) {
                const auto reserved = anchor.position + Vec3{depth, lateral, 0};
                CHECK(Distance(FindUnit(world, id)->slot.position, reserved) > .7f);
                CHECK(Distance(FindUnit(world, id)->pose.position, reserved) > .6f);
            }
    CHECK_FALSE(r.following_officer);
    CHECK(r.pose == anchor);
    CHECK(officer.pose == entered);
    approach(5.f);
    advance(120);
    CHECK(r.slots == normal);
    CHECK(r.pose == anchor);
    CHECK_FALSE(r.following_officer);

    approach(.7f);
    advance(10);
    auto follow = Follow(officer.id, r.id);
    if (rear)
        follow.follow_position = RegimentFollowPosition::RearRank;
    REQUIRE(ApplyControlCommand(world, follow) == Status::Ok);
    advance(100);
    REQUIRE(ReadyCommandRankRegiment(world) == &r);
    follow.follow_enabled = false;
    REQUIRE(ApplyControlCommand(world, follow) == Status::Ok);
    advance(20);
    CHECK_FALSE(r.following_officer);
    CHECK(r.slots == BuildFormationSlots(r.formation, r.pose, 15));
}

TEST_CASE("control.flank_arrivals_open_either_command_row_and_release_persists_until_departure") {
    bool rear = false;
    SUBCASE("front flank") {}
    SUBCASE("rear flank") { rear = true; }
    auto created = CreateWorld(OfficerAndStaff(15, 5), 42);
    REQUIRE(created);
    auto &world = created.value;
    const auto &r = *FindRegiment(world, {1});
    auto &officer = *FindUnit(world, {1});
    const auto anchor = r.pose;
    const float depth = rear ? -1.1f : 1.1f;
    const auto arrive = [&] {
        REQUIRE(SetExternalPose(world, officer.id, {r.pose.position + Vec3{depth, -4.f, 0}, 0}, world.tick) == Status::Ok);
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
        Command walk{.kind = CommandKind::MoveControlledUnit};
        walk.unit = officer.id;
        walk.velocity = {0, 1, 0};
        REQUIRE(ApplyControlCommand(world, walk) == Status::Ok);
        for (int i = 0; i < 32; ++i)
            REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
        CHECK_FALSE(r.following_officer);
        CAPTURE(world.tick);
        const auto center_file = r.pose.position + Vec3{depth, 0, 0};
        for (const auto id : r.units)
            if (id.value > 3)
                for (float dy : {-1.1f, 0.f, 1.1f})
                    CHECK(Distance(FindUnit(world, id)->slot.position, center_file + Vec3{0, dy, 0}) > .7f);
    };
    REQUIRE(AcquireControl(world, officer.id) == Status::Ok);
    arrive();
    CHECK(r.pose == anchor);
    // Place the officer at the open middle file, engage, and release without leaving the row.
    REQUIRE(SetExternalPose(world, officer.id, {anchor.position + Vec3{depth, 0, 0}, 0}, world.tick) == Status::Ok);
    auto follow = Follow(officer.id, r.id);
    if (rear)
        follow.follow_position = RegimentFollowPosition::RearRank;
    REQUIRE(ApplyControlCommand(world, follow) == Status::Ok);
    REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    follow.follow_enabled = false;
    REQUIRE(ApplyControlCommand(world, follow) == Status::Ok);
    const test::TempDir dir;
    const auto path = dir.path / "released-rank.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    const auto saved = io::LoadSnapshot(path);
    REQUIRE(saved);
    auto resumed = Restore(saved.value);
    REQUIRE(resumed);
    const auto normal = BuildFormationSlots(r.formation, r.pose, 15);
    for (int i = 0; i < 8; ++i) {
        REQUIRE(Step(resumed.value, {}, {}, FlatNavigationService{}));
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    }
    CHECK(r.slots == normal);
    CHECK(FindRegiment(resumed.value, r.id)->slots == normal);
    CHECK_FALSE(r.following_officer);
    arrive();
}

TEST_CASE("control.ordinary_refiling_without_tactics_keeps_the_direct_collision_limit") {
    auto scenario = test::Duel(2);
    scenario.rules.local_melee = true;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &first = *FindUnit(world, {1});
    auto &second = *FindUnit(world, {2});
    first.pose.position = {-10, 0, 0};
    second.pose.position = {-9.35f, 0, 0};
    first.slot = second.pose;
    second.slot = first.pose;
    LocalMelee melee(world, .05f);
    const auto step = melee.ConstrainToPost(first, {-9.8f, 0, 0}, 4.f, .05f, {});
    CHECK(step.y == first.pose.position.y);
    CHECK(step.x < -9.9f);
}

TEST_CASE("control.F_at_the_front_soldier_of_a_single_file_column_enters_the_rank") {
    auto created = CreateWorld(OfficerAndStaff(9, 1), 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &r = *FindRegiment(world, {1});
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    const auto front = r.pose.position + Vec3{4.4f, 0, 0};
    REQUIRE(SetExternalPose(world, {1}, {front, 0}, world.tick) == Status::Ok);
    REQUIRE(ApplyControlCommand(world, Follow({1}, r.id)) == Status::Ok);
    CHECK(r.follow_position == RegimentFollowPosition::FrontRank);
}

TEST_CASE("control.changing_from_front_files_to_a_square_releases_command_march") {
    auto created = CreateWorld(OfficerAndStaff(9, 3), 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &r = *FindRegiment(world, {1});
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(world, {1}, {r.pose.position + Vec3{1.1f, 0, 0}, 0}, world.tick) == Status::Ok);
    REQUIRE(ApplyControlCommand(world, Follow({1}, r.id)) == Status::Ok);
    REQUIRE(ReadyCommandRankRegiment(world) == &r);
    auto square = r.formation;
    square.shape = FormationShape::Square;
    REQUIRE(ReformRegiment(world, r.id, square) == Status::Ok);
    CHECK_FALSE(r.following_officer);
    CHECK_FALSE(ReadyCommandRankRegiment(world));
    REQUIRE(ApplyControlCommand(world, Follow({1}, r.id)) == Status::Ok);
    CHECK(r.follow_position == RegimentFollowPosition::BehindOfficer);
}

TEST_CASE("control.rear_rank_command_wheels_without_forward_motion_and_staff_keep_the_command_row") {
    auto scenario = OfficerAndStaff(9, 3);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const auto &regiment = *FindRegiment(world, {1});
    const FlatNavigationService nav;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(world, {1}, {{-15, 0, 0}, 0}, world.tick) == Status::Ok);
    auto follow = Follow({1}, {1});
    follow.follow_position = RegimentFollowPosition::RearRank;
    REQUIRE(ApplyControlCommand(world, follow) == Status::Ok);
    for (int i = 0; i < 190; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(ReadyRearRankRegiment(world) == &regiment);
    const auto center = regiment.pose.position;
    REQUIRE(ApplyControlCommand(world, Face({1}, Pi * .5f)) == Status::Ok);
    for (int i = 0; i < 170; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(regiment.pose.position == center);
    CHECK(regiment.pose.yaw == doctest::Approx(Pi * .5f));
    CHECK_FALSE(IsRearRankMarching(world, regiment));
    REQUIRE(ReadyRearRankRegiment(world) == &regiment);
    const auto *officer = FindUnit(world, {1});
    const auto side = Right(regiment.pose.yaw);
    const auto forward = Forward(regiment.pose.yaw);
    for (const auto id : {UnitId{2}, UnitId{3}}) {
        const auto offset = FindUnit(world, id)->pose.position - officer->pose.position;
        CHECK(std::abs(Dot(offset, forward)) < .35f);
        CHECK(Dot(offset, side) * (id == UnitId{2} ? 1.f : -1.f) > .65f);
    }
}

TEST_CASE("control.rear_rank_can_approach_a_wall_without_entering_it") {
    auto scenario = OfficerDuel();
    scenario.obstacles = {{-8.65f, -12.f, -8.f, 12.f, true}};
    const GridNavigationService nav(scenario.obstacles, 1.f, 81, 25, {-40, -12, 0});
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const auto &regiment = *FindRegiment(world, {1});
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(world, {1}, RearRankCommandPost(regiment), world.tick) == Status::Ok);
    auto follow = Follow({1}, {1});
    follow.follow_position = RegimentFollowPosition::RearRank;
    REQUIRE(ApplyControlCommand(world, follow) == Status::Ok);
    Command move;
    move.kind = CommandKind::MoveControlledUnit;
    move.unit = {1};
    move.velocity = {1, 0, 0};
    move.rear_rank_march = true;
    REQUIRE(ApplyControlCommand(world, move) == Status::Ok);
    const auto start = regiment.pose.position;
    auto repeated = world;
    for (int i = 0; i < 90; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(Step(repeated, {}, {}, nav));
    }
    CHECK(regiment.pose.position.x > start.x + .85f);
    CHECK(regiment.pose.position.x + Footprint(regiment).depth_m * .5f <= -8.65f);
    CHECK(regiment.pose.position.y == start.y);
    CHECK(StateHash(world) == StateHash(repeated));
}

TEST_CASE("control.local_signal_rejects_orders_to_own_regiment_out_of_reach") {
    auto scenario = OfficerDuel();
    scenario.rules.local_player_signals = true;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(world, {1}, {{-50, 0, 0}, 0}, world.tick) == Status::Ok);

    Command order;
    order.kind = CommandKind::IssueOrder;
    order.unit = {1};
    order.order = {.issuer = {10}, .recipient = {1}, .type = OrderType::Hold,
                   .priority = PlayerOrderPriority, .delivery_tick = 10};
    const std::array input{CommandEnvelope{world.tick, 1, order},
                           CommandEnvelope{world.tick, 2, Follow({1}, {1})}};
    REQUIRE(Step(world, input, {}, FlatNavigationService{}));
    CHECK(world.pending_orders.empty());
    CHECK_FALSE(FindRegiment(world, {1})->following_officer);
    CHECK(std::ranges::count_if(world.events, [](const BattleEvent &event) {
        return event.kind == EventKind::CommandRejected && event.source == UnitId{1} &&
            event.regiment == RegimentId{1} &&
            event.reason == LocalSignalRejectionReason(LocalSignalStatus::OutOfRange);
    }) == 2);
}

TEST_CASE("control.local_signal_staff_extend_reach_only_while_alive_and_near_the_sender") {
    auto scenario = OfficerDuel();
    scenario.rules.local_player_signals = true;
    scenario.officers.front().lead_dist = 12.f;
    scenario.officers.push_back({{11}, {2}, 3});
    scenario.officers.push_back({{12}, {3}, 4});
    auto target = scenario.regiments.front();
    target.id = {3};
    target.pose.position.x = -43.f;
    scenario.regiments.push_back(target);
    UnitSpec receiver;
    receiver.id = {9};
    receiver.regiment = target.id;
    receiver.pose = target.pose;
    scenario.units.push_back(receiver);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(world, {1}, {{-10, 0, 0}, 0}, world.tick) == Status::Ok);
    FindUnit(world, {9})->pose.position = {-26, 0, 0};
    FindUnit(world, {2})->pose.position = {-10, 1, 0};
    FindUnit(world, {3})->pose.position = {-10, 4, 0};
    const auto strong = AssessLocalSignal(world, {1}, target.id);
    CHECK(strong.status == LocalSignalStatus::Ready);
    CHECK(strong.temporary_command);
    CHECK(strong.receiver == UnitId{9});
    CHECK(strong.sampled_units == 1);
    CHECK(strong.distance_m == doctest::Approx(16.f));
    CHECK(strong.base_range_m == doctest::Approx(12.f));
    CHECK(strong.range_m == doctest::Approx(21.f));
    CHECK(strong.standard_bearer == UnitId{2});
    CHECK(strong.musician == UnitId{3});

    FindUnit(world, {3})->pose.position.y = 4.01f;
    const auto visible_only = AssessLocalSignal(world, {1}, target.id);
    CHECK(visible_only.status == LocalSignalStatus::OutOfRange);
    CHECK_FALSE(visible_only.musician);
    CHECK(visible_only.range_m == doctest::Approx(15.f));
    FindUnit(world, {2})->alive = false;
    const auto unassisted = AssessLocalSignal(world, {1}, target.id);
    CHECK(unassisted.status == LocalSignalStatus::OutOfRange);
    CHECK_FALSE(unassisted.standard_bearer);
    CHECK(unassisted.range_m == doctest::Approx(12.f));
}

TEST_CASE("control.local_signal_cannot_take_over_another_officer_or_the_enemy") {
    auto scenario = OfficerDuel();
    scenario.rules.local_player_signals = true;
    auto other = scenario.regiments.front();
    other.id = {3};
    other.pose.position.x = -16.f;
    scenario.regiments.push_back(other);
    UnitSpec captain;
    captain.id = {9};
    captain.regiment = other.id;
    captain.pose = other.pose;
    scenario.units.push_back(captain);
    scenario.officers.push_back({{30}, captain.id, 2});
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    CHECK_FALSE(CanTemporarilyCommandRegiment(world, {1}, other.id));
    CHECK(AssessLocalSignal(world, {1}, other.id).status == LocalSignalStatus::OutsideCommand);
    CHECK(AssessLocalSignal(world, {1}, {2}).status == LocalSignalStatus::EnemyRegiment);

    Command reform;
    reform.kind = CommandKind::ReformRegiment;
    reform.unit = {1};
    reform.regiment = other.id;
    reform.formation = {1, 2.f, .25f};
    Command spoofed;
    spoofed.kind = CommandKind::IssueOrder;
    spoofed.order = {.issuer = {30}, .recipient = other.id, .type = OrderType::Hold,
                     .priority = PlayerOrderPriority, .delivery_tick = 10};
    const std::array input{CommandEnvelope{world.tick, 1, reform},
                           CommandEnvelope{world.tick, 2, spoofed}};
    REQUIRE(Step(world, input, {}, FlatNavigationService{}));
    CHECK(FindRegiment(world, other.id)->formation == other.formation);
    CHECK(world.pending_orders.empty());
    CHECK(std::ranges::count(world.events, EventKind::CommandRejected, &BattleEvent::kind) == 2);
}

TEST_CASE("control.local_signal_escorts_do_not_make_their_own_regiment_reachable") {
    auto scenario = test::Duel(4);
    scenario.rules.local_player_signals = true;
    scenario.officers = {{{10}, {1}, 2, 0.f, 0.f, 0.f, 12.f},
                         {{11}, {2}, 3}, {{12}, {3}, 4}};
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(world, {1}, {{-38, 0, 0}, 0}, world.tick) == Status::Ok);
    FindUnit(world, {2})->pose.position = {-38, 1, 0};
    FindUnit(world, {3})->pose.position = {-38, -1, 0};
    const auto signal = AssessLocalSignal(world, {1}, {1});
    CHECK(signal.status == LocalSignalStatus::OutOfRange);
    CHECK(signal.receiver == UnitId{4});
    CHECK(signal.sampled_units == 1);
    CHECK(signal.distance_m > 25.f);
    CHECK(signal.range_m == doctest::Approx(21.f));
}

TEST_CASE("control.player_reforms_cannot_overlap_after_another_queued_reform") {
    auto scenario = test::Duel(6);
    scenario.rules.local_player_signals = true;
    scenario.officers.push_back({{10}, {1}, 2});
    scenario.regiments.front().formation.columns = 2;
    auto neighbor = scenario.regiments.front();
    neighbor.id = {3};
    neighbor.pose.position.y = 6.f;
    scenario.regiments.push_back(neighbor);
    for (uint64_t id = 20; id < 26; ++id) {
        auto soldier = scenario.units.front();
        soldier.id = {id};
        soldier.regiment = neighbor.id;
        soldier.pose = neighbor.pose;
        scenario.units.push_back(soldier);
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);

    Command widen_first;
    widen_first.kind = CommandKind::ReformRegiment;
    widen_first.unit = {1};
    widen_first.regiment = {1};
    widen_first.formation = {4, 2.f, .3f};
    auto widen_neighbor = widen_first;
    widen_neighbor.regiment = neighbor.id;
    CHECK(CanReformRegimentHere(world, *FindRegiment(world, {1}), widen_first.formation));
    CHECK(CanReformRegimentHere(world, *FindRegiment(world, neighbor.id), widen_neighbor.formation));
    const std::array input{CommandEnvelope{world.tick, 1, widen_first},
                           CommandEnvelope{world.tick, 2, widen_neighbor}};
    REQUIRE(Step(world, input, {}, FlatNavigationService{}));
    CHECK(FindRegiment(world, {1})->formation.columns == 4);
    CHECK(FindRegiment(world, neighbor.id)->formation.columns == 2);
    CHECK(std::ranges::any_of(world.events, [&](const BattleEvent &event) {
        return event.kind == EventKind::CommandRejected && event.source == UnitId{1} &&
            event.regiment == neighbor.id && event.reason == PlayerReformBlockedReason;
    }));
}

TEST_CASE("control.player_reforms_respect_field_edges_and_regiment_phase") {
    auto scenario = test::Duel(6);
    scenario.rules.local_player_signals = scenario.rules.regiment_tactics = true;
    scenario.officers.push_back({{10}, {1}, 2});
    scenario.regiments.front().formation.columns = 2;
    bool melee = false;
    bool panic = false;
    SUBCASE("projected column would extend across a field edge") {
        scenario.field_bounds = TerrainFieldBounds{12.5f, 12.f};
    }
    SUBCASE("deployment is still in progress") {
        scenario.regiments.front().deployment_ticks = 10;
    }
    SUBCASE("the regiment is in melee") { melee = true; }
    SUBCASE("the regiment is panicking") { panic = true; }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    auto &regiment = *FindRegiment(world, {1});
    regiment.melee_engaged = melee;
    regiment.panic = panic;
    const auto before = regiment.formation;
    Command narrow;
    narrow.kind = CommandKind::ReformRegiment;
    narrow.unit = {1};
    narrow.regiment = {1};
    narrow.formation = {1, 2.f, .3f};
    const CommandEnvelope input{world.tick, 1, narrow};
    REQUIRE(Step(world, std::span{&input, 1}, {}, FlatNavigationService{}));
    CHECK(regiment.formation == before);
    CHECK(std::ranges::any_of(world.events, [](const BattleEvent &event) {
        return event.kind == EventKind::CommandRejected && event.source == UnitId{1} &&
            event.regiment == RegimentId{1} && event.reason == PlayerReformBlockedReason;
    }));
}

TEST_CASE("control.local_signal_keeps_follow_on_rejection_and_releases_it_on_acceptance") {
    auto scenario = OfficerDuel();
    scenario.rules.local_player_signals = true;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    REQUIRE(ApplyControlCommand(world, Follow({1}, {1})) == Status::Ok);
    REQUIRE(SetExternalPose(world, {1}, {{-50, 0, 0}, 0}, world.tick) == Status::Ok);
    Command order;
    order.kind = CommandKind::IssueOrder;
    order.unit = {1};
    order.order = {.issuer = {10}, .recipient = {1}, .type = OrderType::Hold,
                   .priority = PlayerOrderPriority, .delivery_tick = 10};
    const CommandEnvelope denied{world.tick, 1, order};
    REQUIRE(Step(world, std::span{&denied, 1}, {}, FlatNavigationService{}));
    REQUIRE(FindRegiment(world, {1})->following_officer == UnitId{1});
    REQUIRE(SetExternalPose(world, {1}, {{-10, 0, 0}, 0}, world.tick) == Status::Ok);
    const CommandEnvelope accepted{world.tick, 2, order};
    REQUIRE(Step(world, std::span{&accepted, 1}, {}, FlatNavigationService{}));
    CHECK_FALSE(FindRegiment(world, {1})->following_officer);
    REQUIRE(world.pending_orders.size() == 1);
    CHECK(world.pending_orders.front().player_direct);
    const auto accepted_id = world.pending_orders.front().id;
    REQUIRE(ReleaseControl(world, {1}) == Status::Ok);
    while (world.tick <= order.order.delivery_tick)
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    const auto &delivered = FindRegiment(world, {1})->order;
    REQUIRE(delivered);
    CHECK(delivered->id == accepted_id);
    CHECK(delivered->player_direct);
}

TEST_CASE("control.nearby_officer_can_lead_an_orphan_regiment") {
    auto scenario = OfficerDuel();
    scenario.rules.local_player_signals = true;
    auto orphan = scenario.regiments.front();
    orphan.id = {3};
    orphan.pose.position.x = -16.f;
    scenario.regiments.push_back(orphan);
    auto soldier = scenario.units[1];
    soldier.id = {9};
    soldier.regiment = orphan.id;
    soldier.pose = orphan.pose;
    scenario.units.push_back(soldier);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    CHECK_FALSE(CanCommandRegiment(world, {1}, orphan.id));
    REQUIRE(ApplyControlCommand(world, Follow({1}, orphan.id)) == Status::Ok);
    REQUIRE(SetExternalPose(world, {1}, {{-45, 0, 0}, 0}, world.tick) == Status::Ok);
    REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    REQUIRE(FindRegiment(world, orphan.id)->following_officer == UnitId{1});
    const test::TempDir dir;
    const auto path = dir.path / "local-signal.snapshot.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    auto snapshot = io::LoadSnapshot(path);
    REQUIRE(snapshot);
    auto resumed = Restore(snapshot.value);
    REQUIRE(resumed);
    CHECK(resumed.value.scenario.rules.local_player_signals);
    REQUIRE(ApplyControlCommand(resumed.value, Follow({1}, orphan.id, false)) == Status::Ok);
    CHECK_FALSE(FindRegiment(resumed.value, orphan.id)->following_officer);
}

TEST_CASE("control.regiment_follow_does_not_pull_out_of_melee") {
    auto scenario = test::Duel(2);
    scenario.officers.push_back({{10}, {1}, 2});
    scenario.rules.local_melee = true;
    scenario.regiments[1].pose.position = {-8.5f, 0, 0};
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.weapon.damage = 0;
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &w = created.value;
    FlatNavigationService nav;
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(w, {1}, {{-20, 1, 0}, Pi}, w.tick) == Status::Ok);
    const auto start = w.regiments[0].pose;
    const CommandEnvelope begin{w.tick, 1, Follow({1}, {1})};
    REQUIRE(Step(w, std::span{&begin, 1}, {}, nav));
    REQUIRE(w.regiments[0].melee_engaged);
    for (int i = 0; i < 30; ++i) {
        REQUIRE(Step(w, {}, {}, nav));
        CHECK(w.regiments[0].pose == start);
    }
}


TEST_CASE("control.higher_officer_can_follow_one_regiment_in_its_subtree") {
    auto scenario = OfficerDuel();
    auto other = scenario.regiments[0];
    other.id = {3};
    other.pose.position.x = -100.f;
    scenario.regiments.push_back(other);
    auto outsider = other;
    outsider.id = {4};
    outsider.pose.position = {-50, 20, 0};
    scenario.regiments.push_back(outsider);
    for (auto r : {other, outsider}) {
        auto unit = scenario.units[1];
        unit.id = {7 + r.id.value};
        unit.regiment = r.id;
        unit.pose = r.pose;
        scenario.units.push_back(unit);
    }

    UnitSpec general, captain;
    general.id = {16};
    general.pose.position = {-15, 0, 0};
    captain.id = {17};
    captain.pose.position = {-18, 0, 0};
    scenario.units.push_back(general);
    scenario.units.push_back(captain);
    scenario.officers.push_back({{16}, general.id, 1});
    scenario.officers.push_back({{17}, captain.id, 1});

    command::CommandSetup setup;
    command::CommandNode army, group, first, second;
    army.id = {1};
    army.level = command::Level::Army;
    army.commander = {16};
    army.children = {{2}};
    group.id = {2};
    group.parent = army.id;
    group.level = command::Level::Group;
    group.commander = {17};
    group.children = {{3}, {4}};
    first.id = {3};
    first.parent = group.id;
    first.level = command::Level::Regiment;
    first.regiment = {1};
    first.commander = {10};
    second = first;
    second.id = {4};
    second.regiment = other.id;
    second.commander = {};
    setup.hierarchy.nodes = {army, group, first, second};
    for (auto id : {army.commander, group.commander, first.commander}) {
        command::OfficerProfile profile;
        profile.officer = id;
        setup.hierarchy.officers.push_back(profile);
    }
    scenario.command_setup = setup;
    const auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto w = created.value;
    REQUIRE(AcquireControl(w, general.id) == Status::Ok);
    CHECK_FALSE(CanCommandRegiment(w, general.id, {4}));
    CHECK(CanCommandRegiment(w, general.id, {1}));
    CHECK(CanCommandRegiment(w, captain.id, {3}));
    CHECK(ApplyControlCommand(w, Follow(general.id, {4})) == Status::Conflict);
    CHECK(ApplyControlCommand(w, Follow(general.id, {1})) == Status::Ok);
    CHECK(ApplyControlCommand(w, Follow(general.id, {3})) == Status::Ok);
    FlatNavigationService nav;
    REQUIRE(Step(w, {}, {}, nav));
    CHECK_FALSE(w.regiments[0].following_officer);
    CHECK(w.regiments[2].following_officer == general.id);
    CHECK(w.regiments[0].pose.position.x == -10.f);
    CHECK(w.regiments[2].pose.position.x > -100.f);
    REQUIRE(AcquireControl(w, captain.id) == Status::Ok);
    const auto stationary = w.regiments[2].pose;
    REQUIRE(Step(w, {}, {}, nav));
    CHECK(w.regiments[2].pose == stationary);
    CHECK(ApplyControlCommand(w, Follow(captain.id, {1})) == Status::Ok);
}

TEST_CASE("control.release_and_death_immediately_detach_follow") {
    auto created = CreateWorld(OfficerDuel(), 42);
    REQUIRE(created);
    auto &w = created.value;
    FlatNavigationService nav;
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(w, {1}, {{0, 0, 0}, 0}, w.tick) == Status::Ok);
    REQUIRE(ApplyControlCommand(w, Follow({1}, {1})) == Status::Ok);
    REQUIRE(Step(w, {}, {}, nav));
    CHECK_FALSE(w.regiments[0].route.empty());
    REQUIRE(ReleaseControl(w, {1}) == Status::Ok);
    CHECK_FALSE(w.regiments[0].following_officer);
    CHECK(w.regiments[0].route.empty());

    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    REQUIRE(ApplyControlCommand(w, Follow({1}, {1})) == Status::Ok);
    REQUIRE(Step(w, {}, {}, nav));
    REQUIRE_FALSE(w.regiments[0].route.empty());
    BattleEvent attack;
    attack.id = {w.next_event_id++};
    attack.kind = EventKind::AttackLaunched;
    attack.source = {4};
    attack.target = {1};
    attack.amount = 100;
    attack.hit = true;
    attack.projectile = true;
    attack.due_tick = w.tick + 1;
    CommitCombatEvents(w, std::span{&attack, 1});
    CHECK_FALSE(w.controlled);
    CHECK_FALSE(w.regiments[0].following_officer);
    CHECK(w.regiments[0].route.empty());
}


TEST_CASE("control.follow_routes_the_formation_around_static_terrain") {
    auto scenario = OfficerDuel();
    scenario.obstacles = {{-6, -2, -4, 2}};
    const GridNavigationService nav(scenario.obstacles, 1.f, 61, 37, {-30, -18, 0});
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &w = created.value;
    auto &r = w.regiments[0];
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(w, {1}, {{5, 0, 0}, 0}, w.tick) == Status::Ok);
    REQUIRE(ApplyControlCommand(w, Follow({1}, r.id)) == Status::Ok);
    for (int tick = 0; tick < 420; ++tick) {
        REQUIRE(Step(w, {}, {}, nav));
        CHECK_FALSE(RectanglesOverlap(r.pose, Footprint(r), {{-5, 0, 0}, 0}, {4, 2}));
    }
    CHECK(r.pose.position.x > 1.f);
    CHECK(r.pose.position.x < 4.f);
    CHECK(std::abs(r.pose.position.y) < .35f);
}

TEST_CASE("control.follow_yields_to_deployment_and_panic") {
    auto scenario = OfficerDuel();
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].deployment_ticks = 20;
    scenario.regiments[0].rally_point = {-30, 0, 0};
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &w = created.value;
    auto &r = w.regiments[0];
    FlatNavigationService nav;
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(w, {1}, {{10, 0, 0}, 0}, w.tick) == Status::Ok);
    REQUIRE(ApplyControlCommand(w, Follow({1}, r.id)) == Status::Ok);
    const auto deployed = r.pose;
    for (int tick = 0; tick < 20; ++tick) {
        REQUIRE(Step(w, {}, {}, nav));
        CHECK(r.pose == deployed);
    }
    for (int tick = 0; tick < 20; ++tick)
        REQUIRE(Step(w, {}, {}, nav));
    CHECK(r.pose.position.x > deployed.position.x + 1.f);

    r.panic = true;
    r.morale = 0.f;
    const float before_panic = r.pose.position.x;
    for (int tick = 0; tick < 30; ++tick)
        REQUIRE(Step(w, {}, {}, nav));
    CHECK(r.ai_action == OrderType::Withdraw);
    CHECK(r.following_officer == UnitId{1});
    CHECK(r.pose.position.x < before_panic - 1.f);
}

TEST_CASE("control.releasing_follow_resumes_a_delivered_move_order") {
    auto created = CreateWorld(OfficerDuel(), 42);
    REQUIRE(created);
    auto &w = created.value;
    auto &r = w.regiments[0];
    FlatNavigationService nav;
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(w, {1}, {{5, 0, 0}, 0}, w.tick) == Status::Ok);
    REQUIRE(ApplyControlCommand(w, Follow({1}, r.id)) == Status::Ok);
    Order move;
    move.recipient = r.id;
    move.type = OrderType::MoveTo;
    move.point = {-25, 0, 0};
    REQUIRE(SubmitOrder(w, move) == Status::Ok);
    for (int tick = 0; tick < 20; ++tick)
        REQUIRE(Step(w, {}, {}, nav));
    REQUIRE(r.order);
    CHECK(r.order->status == OrderStatus::Active);
    CHECK(r.pose.position.x > -9.f);
    const float halfway = r.pose.position.x;
    REQUIRE(ReleaseControl(w, {1}) == Status::Ok);
    for (int tick = 0; tick < 20; ++tick)
        REQUIRE(Step(w, {}, {}, nav));
    CHECK(r.pose.position.x < halfway - 1.f);
}

TEST_CASE("control.jump_changes_simulation_height_while_preserving_wall_collision") {
    auto scenario = test::Duel();
    scenario.rules.local_melee = true;
    scenario.obstacles.push_back({-9.35f, -2.f, -9.2f, 2.f, true});
    auto result = CreateWorld(scenario, 42);
    REQUIRE(result);
    auto &world = result.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);

    const FlatNavigationService nav;
    Command jump;
    jump.kind = CommandKind::JumpControlledUnit;
    jump.unit = {1};
    auto move = jump;
    move.kind = CommandKind::MoveControlledUnit;
    move.velocity = {2.f, 0.f, 0.f};
    const std::array opening{CommandEnvelope{0, 1, jump}, CommandEnvelope{0, 2, move}};
    REQUIRE(Step(world, opening, {}, nav));
    CHECK(world.units.front().pose.position.z > .1f);
    for (int i = 1; i < 6; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(world.units.front().pose.position.z > .7f);
    const CommandEnvelope repeated{world.tick, 3, jump};
    REQUIRE(Step(world, std::span{&repeated, 1}, {}, nav));
    const test::TempDir temp;
    const auto path = temp.path / "mid-jump.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    auto restored = io::LoadSnapshot(path);
    REQUIRE(restored);
    for (int i = 7; i < 13; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(Step(restored.value.state, {}, {}, nav));
    }
    CHECK(StateHash(world) == StateHash(restored.value.state));
    CHECK(world.units.front().pose.position.z == 0.f);
    CHECK(world.units.front().pose.position.x > -10.f);
    CHECK(world.units.front().pose.position.x < -9.5f);
}

TEST_CASE("control.parry_cancels_one_frontal_melee_hit_and_allows_a_counter") {
    auto scenario = test::Duel();
    scenario.regiments[0].pose.position = {};
    scenario.regiments[1].pose.position = {1.1f, 0, 0};
    for (size_t i = 0; i < scenario.units.size(); ++i) {
        scenario.units[i].pose = scenario.regiments[i].pose;
        scenario.units[i].health = 20.f;
    }
    bool rear = false, projectile = false, late = false, archer = false;
    SUBCASE("frontal melee at the end of the window") {}
    SUBCASE("rear attack") { rear = true; }
    SUBCASE("ranged attack") { projectile = true; }
    SUBCASE("strike after parry ends") { late = true; }
    SUBCASE("bow reload survives parry") { archer = true; }
    scenario.units.front().archer = archer;
    auto result = CreateWorld(scenario, 42);
    REQUIRE(result);
    auto &world = result.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    world.units.front().ready_tick = 99;
    world.units.front().dagger_ready_tick = 99;
    if (rear)
        world.units.back().pose.position.x = -1.1f;

    BattleEvent attack;
    attack.id = {world.next_event_id};
    attack.kind = EventKind::AttackLaunched;
    attack.source = {2};
    attack.target = {1};
    attack.regiment = {2};
    attack.amount = 4.f;
    attack.hit = true;
    attack.projectile = projectile;
    attack.due_tick = late ? 7 : 6;
    auto second = attack;
    ++second.id.value;
    std::array attacks{attack, second};
    CommitCombatEvents(world, std::span(attacks).first(rear || projectile || late ? 1 : 2));
    world.units.back().ready_tick = 100;

    Command parry;
    parry.kind = CommandKind::ParryControlledUnit;
    parry.unit = {1};
    parry.pose.yaw = 0.f;
    const CommandEnvelope input{0, 1, parry};
    const FlatNavigationService nav;
    REQUIRE(Step(world, std::span{&input, 1}, {}, nav));
    while (world.tick < attack.due_tick)
        REQUIRE(Step(world, {}, {}, nav));
    const auto event = std::ranges::find(world.events, EventKind::Parried, &BattleEvent::kind);
    if (rear || projectile || late) {
        CHECK(event == world.events.end());
        CHECK(world.units.front().ready_tick == 99);
    } else {
        REQUIRE(event != world.events.end());
        CHECK(event->source == UnitId{1});
        CHECK(event->target == UnitId{2});
        CHECK(event->cause == attack.id);
        if (archer) {
            CHECK(world.units.front().ready_tick == 99);
            CHECK(world.units.front().dagger_ready_tick <= world.tick);
        } else {
            CHECK(world.units.front().ready_tick <= world.tick);
        }
        CHECK(std::ranges::count(world.events, EventKind::Parried, &BattleEvent::kind) == 1);
    }
    CHECK(world.units.front().health == doctest::Approx(16.f));
    if (!rear && !projectile && !late && !archer) {
        Command counter;
        counter.kind = CommandKind::AttackControlledUnit;
        counter.unit = {1};
        counter.target = {2};
        const CommandEnvelope input{world.tick, 2, counter};
        REQUIRE(Step(world, std::span{&input, 1}, {}, nav));
        CHECK(std::ranges::any_of(world.events, [](const auto &event) {
            return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} &&
                   event.target == UnitId{2};
        }));
    }
}

TEST_CASE("control.a_panicking_rear_rank_formation_flees_at_its_own_pace") {
    auto scenario = OfficerDuel();
    scenario.rules.regiment_tactics = true;
    scenario.field_bounds = TerrainFieldBounds{24.f, 18.f};
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    REQUIRE(SetExternalPose(world, {1}, RearRankCommandPost(regiment), world.tick) == Status::Ok);
    auto follow = Follow({1}, regiment.id);
    follow.follow_position = RegimentFollowPosition::RearRank;
    REQUIRE(ApplyControlCommand(world, follow) == Status::Ok);
    Command creep;
    creep.kind = CommandKind::MoveControlledUnit;
    creep.unit = {1};
    creep.velocity = {.08f, 0.f, 0.f};
    creep.rear_rank_march = true;
    REQUIRE(ApplyControlCommand(world, creep) == Status::Ok);
    REQUIRE(FindUnit(world, {1})->rear_rank_march);

    regiment.panic = regiment.cannot_rally = true;
    regiment.rout_direction = {-1.f, 0.f, 0.f};
    const auto start = regiment.pose.position;
    const GridNavigationService navigation({}, 1.f, 49, 37, {-24, -18, 0});
    for (int tick = 0; tick < 60; ++tick)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(regiment.pose.position.x < start.x - 2.f);
}
