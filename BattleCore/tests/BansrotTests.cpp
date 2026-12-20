#include "ReplayIo.h"
#include "TestSupport.h"
#include "battle/Combat.h"
#include "../src/RegimentDiscipline.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario BansrotDuel(BansrotProfile profile = BansrotProfile::Sword) {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].pose = {{0.f, 0.f, 0.f}, 0.f};
    scenario.regiments[1].pose = {{1.1f, 0.f, 0.f}, Pi};
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.units[1].pose = scenario.regiments[1].pose;
    scenario.units[0].health = 22.f;
    scenario.units[0].weapon = {5.2f, 2.45f, 23, 4};
    scenario.regiments[1].autonomous_single_figure = profile == BansrotProfile::Marshal;
    ApplyBansrotTraits(scenario.units[1], profile);
    return scenario;
}

void ResolveStrike(World &world, bool projectile = false, bool charge = false, float damage = 0.f) {
    world.attacks.push_back({.id = {100}, .source = {1}, .target = {2}, .due_tick = 1,
        .damage = damage, .hit = true, .range_m = 2.45f, .projectile = projectile, .charge = charge});
    CommitCombatEvents(world, {});
}
} // namespace

TEST_CASE("combat.bansrot_armour_stops_ordinary_melee_and_arrows") {
    enum class Attack { Rear, Bow, StationaryKnight, SlowKnight };
    for (const auto profile : {BansrotProfile::Sword, BansrotProfile::Chain, BansrotProfile::Flail, BansrotProfile::Marshal}) {
        for (const auto attack : {Attack::Rear, Attack::Bow, Attack::StationaryKnight, Attack::SlowKnight}) {
            CAPTURE(int(profile), int(attack));
            auto scenario = BansrotDuel(profile);
            auto &attacker = scenario.units.front();
            const bool projectile = attack == Attack::Bow;
            if (attack == Attack::Rear) {
                scenario.regiments[1].pose.yaw = scenario.units[1].pose.yaw = 0.f;
            } else if (projectile) {
                attacker.archer = true;
                attacker.ranged_weapon = RangedWeapon::Bow;
                attacker.weapon.damage = 2.8f;
            } else {
                attacker.troop = UnitTroop::Mounted;
                attacker.cavalry = CavalryClass::Heavy;
                attacker.royal_heavy_knight = true;
            }
            auto created = CreateWorld(scenario, 7);
            REQUIRE(created);
            auto &world = created.value;
            world.regiments[1].disordered = true;
            const auto initial_health = world.units[1].health;
            CHECK(initial_health >= 10.f * attacker.health);
            const bool slow_charge = attack == Attack::SlowKnight;
            if (slow_charge)
                world.last_launch_id = 100;
            ResolveStrike(world, projectile, slow_charge, projectile ? attacker.weapon.damage : 0.f);
            CHECK(world.units[1].health == initial_health);
        }
    }
}

TEST_CASE("combat.bansrot_armour_yields_to_royal_charge_and_dragon_strikes") {
    auto scenario = BansrotDuel();
    auto &attacker = scenario.units.front();
    bool projectile = false, charge = false;
    SUBCASE("royal heavy cavalry impact") {
        attacker.troop = UnitTroop::Mounted;
        attacker.cavalry = CavalryClass::Heavy;
        attacker.royal_heavy_knight = true;
        charge = true;
    }
    SUBCASE("dragon claw") {
        scenario.regiments[0].flight_capable = scenario.regiments[0].autonomous_single_figure = true;
        attacker.monster_kind = MonsterKind::Dragon;
        attacker.dragon_body_wound_limit = 4;
        attacker.weapon.damage = 7.f;
    }
    SUBCASE("dragon breath") {
        scenario.regiments[0].flight_capable = scenario.regiments[0].autonomous_single_figure = true;
        attacker.monster_kind = MonsterKind::Dragon;
        attacker.dragon_body_wound_limit = 4;
        attacker.ranged_weapon = RangedWeapon::Arcane;
        attacker.ranged_attack = WeaponSpec{9.f, 20.f, 26, 4};
        attacker.ammunition = 5;
        projectile = true;
    }
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    ResolveStrike(world, projectile, charge, projectile ? attacker.ranged_attack->damage : 0.f);
    CHECK(world.units[1].health <= scenario.units[1].health - 25.f);
    CHECK(world.units[1].alive);
}

TEST_CASE("combat.bansrot_causes_dread_and_resists_ordinary_rout") {
    const auto scenario = BansrotDuel();
    unsigned routs = 0;
    for (uint64_t seed = 1; seed <= 16; ++seed) {
        auto created = CreateWorld(scenario, seed);
        REQUIRE(created);
        auto &world = created.value;
        auto &human = world.regiments.front();
        auto &demons = world.regiments.back();
        human.melee_engaged = true;
        human.melee_opponent = demons.id;
        demons.morale = .12f;
        UpdateRegimentDiscipline(world);
        CHECK_FALSE(demons.panic);
        if (human.panic)
            ++routs;
    }
    CHECK(routs > 0);
    CHECK(routs < 16);
}

TEST_CASE("replay.bansrot_combat_profiles_survive_a_snapshot") {
    auto scenario = BansrotDuel(BansrotProfile::Marshal);
    auto &attacker = scenario.units.front();
    attacker.troop = UnitTroop::Mounted;
    attacker.cavalry = CavalryClass::Heavy;
    attacker.royal_heavy_knight = true;
    const auto created = CreateWorld(scenario, 17);
    REQUIRE(created);
    test::TempDir temp;
    const auto file = temp.path / "bansrot.json";
    REQUIRE(io::SaveSnapshot(file, Capture(created.value)));
    const auto restored = io::LoadSnapshot(file);
    REQUIRE(restored);
    CHECK(restored.value.state.units.front().royal_heavy_knight);
    CHECK(restored.value.state.units.back().bansrot == BansrotProfile::Marshal);
    CHECK(EffectiveMonsterKind(restored.value.state.units.back()) == MonsterKind::Troll);
    CHECK(StateHash(restored.value.state) == StateHash(created.value));
}

TEST_CASE("combat.bansrot_armour_blocks_high_damage_ordinary_physical_attacks") {
    for (const bool projectile : {false, true}) {
        CAPTURE(projectile);
        auto scenario = BansrotDuel();
        auto &attacker = scenario.units.front();
        attacker.weapon.damage = 50.f;
        if (projectile) {
            attacker.archer = true;
            attacker.ranged_weapon = RangedWeapon::Bow;
        }
        auto created = CreateWorld(scenario, 7);
        REQUIRE(created);
        auto &world = created.value;
        const float initial_health = world.units[1].health;
        ResolveStrike(world, projectile, false, 50.f);
        CHECK(world.units[1].health == initial_health);
    }
}
