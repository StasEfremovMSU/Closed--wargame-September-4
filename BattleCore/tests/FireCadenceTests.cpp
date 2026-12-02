#include "TestSupport.h"
#include "battle/Combat.h"
#include "doctest.h"
#include <map>
#include <set>

using namespace battle;

TEST_CASE("combat.a_battery_spreads_discharge_even_when_all_guns_are_ready_together") {
    auto scenario = test::Duel(6);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.adaptive_battle = true;
    scenario.rules.ranged_cohorts = 4;
    scenario.regiments[0].formation.spacing_m = 3.f;
    scenario.regiments[1].formation.spacing_m = 3.f;
    scenario.regiments[1].pose.position.x = 70.f;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        if (unit.regiment == RegimentId{1}) {
            unit.archer = true;
            unit.platform = BattlePlatform::FieldGun;
            unit.weapon = {1.f, 100.f, 40, 1, 84.f, 0.f};
            unit.ammunition = 3;
        }
    }
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    SUBCASE("at battle start") {}
    SUBCASE("on a simultaneous reload") {
        world.tick = 40;
        for (auto &unit : world.units)
            if (unit.platform == BattlePlatform::FieldGun)
                unit.ready_tick = world.tick;
    }
    std::map<UnitId, Tick> fired;
    std::set<Tick> times;
    const Tick end = world.tick + 26;
    for (; world.tick < end; ++world.tick) {
        std::vector<BattleEvent> launches;
        BuildCombatEvents(world, launches);
        for (const auto &event : launches)
            if (event.projectile) {
                CHECK(fired.emplace(event.source, event.tick).second);
                times.insert(event.tick);
            }
        CommitCombatEvents(world, launches);
    }
    CHECK(fired.size() == 6);
    CHECK(times.size() >= 4);
    REQUIRE_FALSE(times.empty());
    CHECK(*times.rbegin() - *times.begin() >= 6);
    for (const auto &[id, tick] : fired)
        CHECK(FindUnit(world, id)->ammunition_remaining == 2);
}

TEST_CASE("combat.infantry_begin_their_first_windups_across_multiple_ticks") {
    auto scenario = test::Duel(8);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.sustained_melee = true;
    for (auto &regiment : scenario.regiments) {
        regiment.pose.position.x = regiment.team ? .6f : -.6f;
        regiment.formation = {8, 1.1f, .25f};
    }
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.weapon = {0.f, 1.6f, 20, 4};
    }
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    std::map<UnitId, Tick> started;
    std::set<Tick> start_ticks, impact_ticks;
    for (; world.tick < 10; ++world.tick) {
        std::vector<BattleEvent> launches;
        BuildCombatEvents(world, launches);
        for (const auto &event : launches) {
            CHECK_FALSE(event.projectile);
            CHECK(started.emplace(event.source, event.tick).second);
            CHECK(event.due_tick > event.tick);
            start_ticks.insert(event.tick);
            impact_ticks.insert(event.due_tick);
        }
        CommitCombatEvents(world, launches);
    }
    CHECK(started.size() == 16);
    CHECK(start_ticks.size() >= 3);
    CHECK(impact_ticks.size() >= 3);
}

TEST_CASE("combat.muskets_hold_fire_when_a_friendly_regiment_spans_the_lane") {
    auto scenario = test::Duel();
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.linear_infantry = true;
    auto ally = scenario.regiments[0];
    ally.id = {3};
    ally.formation = {2, 1.2f, .25f};
    ally.pose.position = {};
    scenario.regiments.push_back(ally);
    auto &shooter = scenario.units[0];
    const auto shooter_id = shooter.id;
    shooter.ranged_weapon = RangedWeapon::Musket;
    shooter.ammunition = 12;
    const WeaponSpec musket{4.f, 80.f, 20, 4, 400.f};
    bool manual = false;
    bool moving_line = false;
    SUBCASE("primary musket") {
        shooter.archer = true;
        shooter.weapon = musket;
    }
    SUBCASE("secondary musket") {
        shooter.ranged_attack = musket;
    }
    SUBCASE("player aimed musket") {
        shooter.archer = true;
        shooter.weapon = musket;
        manual = true;
    }
    SUBCASE("without tactical targeting") {
        scenario.rules.local_melee = scenario.rules.regiment_tactics = false;
        shooter.archer = true;
        shooter.weapon = musket;
    }
    SUBCASE("across the side of a friendly column") {
        scenario.regiments.back().formation.columns = 1;
        scenario.regiments.back().pose.yaw = Pi / 2;
        shooter.archer = true;
        shooter.weapon = musket;
    }
    SUBCASE("while a friendly line is trailing its posts") {
        shooter.archer = true;
        shooter.weapon = musket;
        moving_line = true;
    }
    auto blocker = scenario.units[1];
    blocker.regiment = ally.id;
    blocker.pose = scenario.regiments.back().pose;
    blocker.id = {3};
    scenario.units.push_back(blocker);
    blocker.id = {4};
    scenario.units.push_back(blocker);
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    if (manual) {
        auto &controlled = *FindUnit(world, shooter_id);
        controlled.control = ControlMode::PlayerControlled;
        controlled.attack_target = {2};
    }
    if (moving_line)
        for (const auto id : {UnitId{3}, UnitId{4}})
            FindUnit(world, id)->pose.position.x -= 1.f;
    const auto shot = [&] {
        std::vector<BattleEvent> launches;
        BuildCombatEvents(world, launches);
        return std::ranges::any_of(launches, [&](const auto &event) {
            return event.source == shooter_id && event.projectile;
        });
    };
    REQUIRE(FindUnit(world, {3})->pose.position.y * FindUnit(world, {4})->pose.position.y < 0.f);
    CHECK_FALSE(shot());
    FindUnit(world, {4})->alive = false;
    CHECK(shot());
    auto &lone_ally = *FindUnit(world, {3});
    lone_ally.pose.position.y = 0.f;
    lone_ally.control = ControlMode::Returning;
    CHECK_FALSE(shot());
}
