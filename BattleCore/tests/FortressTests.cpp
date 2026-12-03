#include "TestSupport.h"
#include "JsonBindings.h"
#include "battle/MarchMission.h"
#include "battle/Snapshot.h"
#include "doctest.h"

using namespace battle;

namespace {
MarchFortress InstallFortress(Scenario &scenario) {
    MarchFortress fort{{10.f, 0.f, 0.f}, 10.f, 12.f, .8f, 4.8f};
    scenario.fortress = fort;
    const auto walls = MarchFortressWalls(fort);
    scenario.obstacles.assign(walls.begin(), walls.end());
    return fort;
}

Scenario Siege() {
    auto scenario = test::Duel(4);
    auto &wall = scenario.regiments[0];
    wall.wall_detachment = true;
    wall.pose = {{0.f, 0.f, 4.8f}, Pi};
    scenario.regiments[1].pose = {{-13.f, 5.f, 0.f}, 0.f};
    scenario.regiments[1].speed = 0.f;
    InstallFortress(scenario);
    for (size_t i = 0; i < scenario.units.size(); ++i) {
        auto &unit = scenario.units[i];
        unit.pose = i < 4 ? Pose{{0.f, float(i) - 1.5f, 4.8f}, Pi} : scenario.regiments[1].pose;
        unit.health = 100.f;
        if (i < 3) {
            unit.archer = true;
            unit.ranged_weapon = RangedWeapon::Bow;
            unit.weapon.range = 12.f;
            unit.ammunition = 5;
        }
    }
    return scenario;
}
}

TEST_CASE("fortress.wall detachment shoots beyond ordinary bow range while keeping every post") {
    auto scenario = Siege();
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    auto result = CreateWorld(scenario, 123);
    REQUIRE(result);
    auto &world = result.value;
    FlatNavigationService nav;
    bool fired = false;
    for (int tick = 0; tick < 40; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events)
            fired |= event.kind == EventKind::AttackLaunched && event.projectile &&
                     event.source.value < 4 && event.target.value > 4;
    }
    CHECK(fired);
    for (size_t i = 0; i < 4; ++i)
        CHECK(world.units[i].pose == scenario.units[i].pose);
    CHECK(Restore(Capture(world)));
}

TEST_CASE("fortress.reinforcement transfers a compatible survivor and preserves the snapshot") {
    auto scenario = Siege();
    RegimentSpec reserve;
    reserve.id = {3};
    reserve.pose = {{6.f, 0.f, 0.f}, Pi};
    reserve.speed = 0.f;
    scenario.regiments.push_back(reserve);
    auto archer = scenario.units.front();
    archer.id = {9};
    archer.regiment = reserve.id;
    archer.pose = reserve.pose;
    scenario.units.push_back(archer);
    auto sword = scenario.units[3];
    sword.id = {10};
    sword.regiment = reserve.id;
    sword.pose = reserve.pose;
    scenario.units.push_back(sword);
    auto result = CreateWorld(scenario, 321);
    REQUIRE(result);
    auto &world = result.value;
    world.units[0].alive = false;
    world.units[0].health = 0.f;
    world.units[0].control = ControlMode::Dead;
    std::erase(world.regiments[0].units, UnitId{1});
    auto &incoming = world.units[8];
    incoming.health = 60.f;
    incoming.ammunition_remaining = 2;
    incoming.ready_tick = 100;
    FlatNavigationService nav;
    CommandEnvelope reinforce{0, 1, {
        .kind = CommandKind::ReinforceWall,
        .regiment = reserve.id
    }};
    auto outside = world;
    outside.units[8].pose.position = {-1.5f, 0.f, 0.f};
    REQUIRE(Step(outside, std::span(&reinforce, 1), {}, nav));
    CHECK(outside.units[8].regiment == reserve.id);
    CHECK(outside.regiments[0].units.size() == 3);
    CHECK(std::ranges::any_of(outside.events, [](const auto &event) {
        return event.kind == EventKind::CommandRejected;
    }));

    REQUIRE(Step(world, std::span(&reinforce, 1), {}, nav));
    CHECK(incoming.regiment == RegimentId{1});
    CHECK(incoming.pose == scenario.units[0].pose);
    CHECK(incoming.health == 60.f);
    CHECK(incoming.ammunition_remaining == 2);
    CHECK(incoming.ready_tick == 100);
    CHECK(world.units[9].regiment == reserve.id);
    CHECK(world.regiments[0].units.size() == 4);
    CHECK(world.regiments[2].initial_count == 1);
    CHECK(GetStats(world).living_units == 9);
    CHECK(std::ranges::any_of(world.events, [&](const auto &event) {
        return event.kind == EventKind::OrderChanged && event.regiment == reserve.id && event.amount == 1.f;
    }));
    auto saved = nlohmann::json(Capture(world)).get<Snapshot>();
    const auto restored = Restore(saved);
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
    reinforce.tick = world.tick;
    reinforce.sequence = 2;
    REQUIRE(Step(world, std::span(&reinforce, 1), {}, nav));
    CHECK(world.regiments[2].initial_count == 1);
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::CommandRejected;
    }));
}

TEST_CASE("fortress.attackers on both sides can target the deck but cannot shoot into the courtyard") {
    auto scenario = test::Duel(3);
    InstallFortress(scenario);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    auto &wall = scenario.regiments[0];
    wall.wall_detachment = true;
    wall.pose.position = {0.f, 3.f, 4.8f};
    scenario.regiments[1].pose = {{-10.f, 0.f, 0.f}, 0.f};
    scenario.regiments[1].speed = 0.f;
    auto east = scenario.regiments[1];
    east.id = {4};
    east.pose = {{30.f, 0.f, 0.f}, Pi};
    const RegimentId courtyard{3};
    auto grounded = wall;
    grounded.id = courtyard;
    grounded.wall_detachment = false;
    grounded.pose.position = {10.f, 0.f, 0.f};
    grounded.speed = 0.f;
    scenario.regiments.push_back(grounded);
    scenario.regiments.push_back(east);
    scenario.units[0].pose = {{0.f, 3.f, 4.8f}, Pi};
    scenario.units[1].pose = {{20.f, 3.f, 4.8f}, 0.f};
    scenario.units[2].regiment = courtyard;
    scenario.units[2].pose = grounded.pose;
    scenario.units[3].pose = {{-10.f, 0.f, 0.f}, 0.f};
    scenario.units[4].regiment = east.id;
    scenario.units[4].pose = east.pose;
    scenario.units.pop_back();
    for (auto &unit : scenario.units) {
        unit.health = 100.f;
        if (unit.regiment != RegimentId{2} && unit.regiment != east.id)
            continue;
        unit.archer = true;
        unit.ranged_weapon = RangedWeapon::Bow;
        unit.weapon.range = 40.f;
    }

    auto result = CreateWorld(scenario, 321);
    REQUIRE(result);
    auto &world = result.value;
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    for (const auto &event : world.events)
        if (event.kind == EventKind::AttackLaunched && event.projectile)
            CHECK(event.target != UnitId{3});
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.projectile &&
               event.source == UnitId{4} && event.target == UnitId{1};
    }));
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.projectile &&
               event.source == UnitId{5} && event.target == UnitId{2};
    }));
    CHECK_FALSE(FortressHasLineOfFire(*scenario.fortress, {-10.f, 0.f, 0.f}, {10.f, 0.f, 0.f}));
    CHECK_FALSE(FortressHasLineOfFire(*scenario.fortress, {30.f, 0.f, 0.f}, {10.f, 0.f, 0.f}));
}
