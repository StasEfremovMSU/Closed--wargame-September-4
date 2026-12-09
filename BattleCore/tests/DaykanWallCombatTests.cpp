#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Snapshot.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario DaykanWall(Vec3 defender) {
    auto scenario = test::Duel();
    const MarchField field{360, 260};
    scenario.fortress = MarchFortressLayout(field, MarchTerrain::EasternDaykan);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(MarchTerrain::EasternDaykan, field);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.regiments[0].pose = {defender, Pi};
    scenario.regiments[0].wall_detachment = defender.z > 0.f;
    scenario.regiments[1].pose = {{-70.f, -35.f, 0.f}, 0.f};
    for (size_t i = 0; i < scenario.units.size(); ++i) {
        scenario.regiments[i].speed = 0.f;
        auto &unit = scenario.units[i];
        unit.pose = scenario.regiments[i].pose;
        unit.health = 100.f;
        unit.speed = 4.f;
        unit.weapon = {.damage = 1.f, .range = 1.1f, .base_accuracy = 1.f};
    }
    return scenario;
}

bool Launched(const World &world, UnitId source, UnitId target, bool projectile) {
    return std::ranges::any_of(world.events, [&](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == source &&
            event.target == target && event.projectile == projectile;
    });
}
}

TEST_CASE("fortress.Daykan assault infantry finds a reachable wall defender after disembarking") {
    auto scenario = DaykanWall({-50.f, -40.f, 4.8f});
    scenario.units.front().speed = 0.f;
    auto unreachable = scenario.units.front();
    unreachable.id = {3};
    unreachable.regiment = {3};
    unreachable.pose.position = {-50.f, -45.f, 7.58f};
    scenario.units.push_back(unreachable);
    auto tower = scenario.regiments.front();
    tower.id = unreachable.regiment;
    tower.pose = unreachable.pose;
    scenario.regiments.push_back(tower);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = {-50.f, -35.f, 4.8f};
    REQUIRE(CanStandOnFortressDeck(world, attacker.pose.position));
    FlatNavigationService nav;
    bool attacks = false;
    for (unsigned tick = 0; tick < 100 && !attacks; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        attacks = Launched(world, {2}, {1}, false);
    }
    CHECK(attacks);
}

TEST_CASE("fortress.Daykan landing infantry descends toward defenders inside the outer curtain") {
    auto scenario = DaykanWall({-37.f, -40.f, 0.f});
    scenario.units.front().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = {-50.f, -35.f, 4.8f};
    REQUIRE(CanStandOnFortressDeck(world, attacker.pose.position));
    FlatNavigationService nav;
    bool attacks = false;
    for (unsigned tick = 0; tick < 160 && !attacks; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        attacks = Launched(world, {2}, {1}, false);
    }
    CHECK(attacker.pose.position.z == doctest::Approx(0.f));
    CHECK(attacker.pose.position.x > -39.f);
    CHECK(attacks);
}

TEST_CASE("fortress.Daykan landing infantry descends when the nearest wall enemy is seven sections away") {
    auto scenario = DaykanWall({-50.f, -25.f, 4.8f});
    scenario.units.front().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = {-50.f, -60.f, 4.8f};
    REQUIRE(FortressDeckMeleePath(world, attacker.pose.position, scenario.units.front().pose.position));
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(attacker.fortress_descending);
    auto resumed = Restore(Capture(world));
    REQUIRE(resumed);
    CHECK(StateHash(resumed.value) == StateHash(world));
    for (unsigned tick = 0; tick < 240 && attacker.pose.position.z > 0.f; ++tick)
    {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(Step(resumed.value, {}, {}, nav));
    }
    CHECK(StateHash(resumed.value) == StateHash(world));
    CHECK(attacker.pose.position.z == doctest::Approx(0.f));
    CHECK_FALSE(attacker.fortress_descending);
    CHECK(attacker.pose.position.x > -45.f);
    CHECK(attacker.pose.position.y == doctest::Approx(-40.f).epsilon(.02));
}

TEST_CASE("fortress.Daykan landing infantry takes a clear stair when a nearer foot is occupied") {
    auto scenario = DaykanWall({-39.4f, -40.f, 0.f});
    scenario.units.front().speed = 0.f;
    scenario.fortress->ladder_tops.front() = {-50.f, -42.f, 4.8f};
    scenario.fortress->ladder_feet.front() = {-39.4f, -42.f, 0.f};
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = {-49.7f, -40.f, 4.8f};
    const FlatNavigationService nav;
    for (unsigned tick = 0; tick < 160 && attacker.pose.position.z > 0.f; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(attacker.pose.position.z == doctest::Approx(0.f));
    CHECK(attacker.pose.position.y == doctest::Approx(-42.f));
}

TEST_CASE("fortress.Daykan posted infantry intercepts a same-deck attacker and returns to its post") {
    auto scenario = DaykanWall({-50.f, -40.f, 4.8f});
    scenario.units.back().speed = 0.f;
    scenario.units.back().weapon.range = .5f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &defender = *FindUnit(world, {1});
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = {-50.f, -37.5f, 4.8f};
    FlatNavigationService nav;
    bool attacks = false;
    for (unsigned tick = 0; tick < 40 && !attacks; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        attacks = Launched(world, {1}, {2}, false);
    }
    CHECK(attacks);
    CHECK(defender.pose.position.y > -39.5f);
    CHECK(Restore(Capture(world)));
    attacker.pose.position = {-70.f, -35.f, 0.f};
    for (unsigned tick = 0; tick < 40; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(defender.pose == scenario.units.front().pose);
}

TEST_CASE("fortress.Daykan posted archers aim along their own deck without abandoning the post") {
    auto scenario = DaykanWall({-50.f, -40.f, 4.8f});
    auto &bowman = scenario.units.front();
    bowman.archer = true;
    bowman.ranged_weapon = RangedWeapon::Bow;
    bowman.ammunition = 5;
    bowman.weapon.range = 24.f;
    scenario.units.back().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    FindUnit(world, {2})->pose.position = {-50.f, -35.f, 4.8f};
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(Launched(world, {1}, {2}, true));
    const auto &defender = *FindUnit(world, {1});
    CHECK(defender.pose.position == bowman.pose.position);
    CHECK(defender.pose.yaw == doctest::Approx(Pi * .5f));
    CHECK(Restore(Capture(world)));
}

TEST_CASE("fortress.Daykan curtain, tower and ground use the same archer's appropriate arrow supply") {
    Vec3 post{-50.f, -40.f, 4.8f};
    bool tower = false;
    SUBCASE("curtain") {}
    SUBCASE("square tower") { post = {-50.f, -45.f, 7.58f}; tower = true; }
    SUBCASE("round tower") { post = {-50.f, -65.f, 8.44f}; tower = true; }
    SUBCASE("ground") { post = {-55.f, -40.f, 0.f}; }
    auto scenario = DaykanWall(post);
    scenario.regiments[1].pose.position = {-64.f, post.y, 0.f};
    scenario.units[1].pose = scenario.regiments[1].pose;
    auto &bowman = scenario.units.front();
    bowman.archer = true;
    bowman.ranged_weapon = RangedWeapon::Bow;
    bowman.ammunition = 2;
    bowman.weapon.range = 24.f;
    bowman.weapon.cooldown_ticks = 8;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &archer = *FindUnit(world, {1});
    FlatNavigationService nav;
    unsigned launched = 0;
    for (unsigned tick = 0; tick < 40; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        launched += Launched(world, {1}, {2}, true);
    }
    if (tower) {
        CHECK(launched > 2);
        CHECK(archer.ammunition_remaining == 2);
        archer.ammunition_remaining = 0;
        REQUIRE(HasProjectileAmmunition(world, archer));
        archer.pose.position = {-50.f, -40.f, 4.8f};
        CHECK_FALSE(HasProjectileAmmunition(world, archer));
        archer.pose.position = {-55.f, -40.f, 0.f};
        CHECK_FALSE(HasProjectileAmmunition(world, archer));
        archer.pose.position = post;
    } else {
        CHECK(launched == 2);
        CHECK(archer.ammunition_remaining == 0);
    }
    CHECK(Restore(Capture(world)));
}

TEST_CASE("fortress.Daykan a legacy wall bow starts with a finite quiver in new worlds and restored battles") {
    auto scenario = DaykanWall({-50.f, -40.f, 4.8f});
    scenario.regiments[1].pose.position = {-64.f, -40.f, 0.f};
    scenario.units[1].pose = scenario.regiments[1].pose;
    auto &bowman = scenario.units.front();
    bowman.archer = true;
    bowman.ranged_weapon = RangedWeapon::Bow;
    bowman.weapon.range = 24.f;
    bowman.weapon.cooldown_ticks = 8;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto legacy = Capture(created.value);
    legacy.state.scenario.units.front().ammunition = 0;
    legacy.state.units.front().ammunition = 0;
    legacy.state.units.front().ammunition_remaining = 0;
    auto restored = Restore(legacy);
    REQUIRE(restored);
    for (auto *world : {&created.value, &restored.value}) {
        FlatNavigationService nav;
        unsigned launched = 0;
        for (unsigned tick = 0; tick < 120; ++tick) {
            REQUIRE(Step(*world, {}, {}, nav));
            launched += Launched(*world, {1}, {2}, true);
        }
        CHECK(launched == 10);
        CHECK_FALSE(HasProjectileAmmunition(*world, *FindUnit(*world, {1})));
        CHECK(Restore(Capture(*world)));
    }
}
