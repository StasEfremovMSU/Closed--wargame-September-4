#include "../src/MagicRules.h"
#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/Magic.h"
#include "doctest.h"

using namespace battle;

TEST_CASE("combat.cursed_legion_skeleton_takes_a_direct_hit_for_its_officer") {
    auto scenario = test::Duel(2);
    scenario.regiments[0].requires_undead_leadership = true;
    scenario.officers.push_back({{1}, {1}, 2, .8f, .7f, .6f, 4.f});
    scenario.units[1].raiseable_skeleton = true;
    for (auto &unit : scenario.units)
        unit.health = 10.f;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto &officer = *FindUnit(world, {1});
    auto &skeleton = *FindUnit(world, {2});
    auto &attacker = *FindUnit(world, {3});
    officer.pose.position = {0.f, 0.f, 0.f};
    skeleton.pose.position = {0.f, 1.f, 0.f};
    attacker.pose.position = {1.f, 0.f, 0.f};

    bool projectile = true;
    bool protected_hit = true;
    bool skeleton_survives = true;
    SUBCASE("projectile") {}
    SUBCASE("melee") { projectile = false; }
    SUBCASE("distant skeleton") {
        skeleton.pose.position.y = 6.f;
        protected_hit = false;
    }
    SUBCASE("ordinary troop from a different regiment") {
        skeleton.regiment = {2};
        protected_hit = false;
    }
    SUBCASE("unqualified troop") {
        skeleton.raiseable_skeleton = false;
        protected_hit = false;
    }
    SUBCASE("falling skeleton cannot shield a subsequent hit in the same tick") {
        world.attacks.push_back({{world.next_event_id++}, attacker.id, skeleton.id, 1, 10.f, true, 1.5f, true});
        skeleton_survives = false;
        protected_hit = false;
    }
    const EventId attack{world.next_event_id++};
    world.attacks.push_back({attack, attacker.id, officer.id, 1, 3.f, true, 1.5f, projectile});
    CommitCombatEvents(world, {});
    CHECK(officer.health == (protected_hit ? 10.f : 7.f));
    CHECK(skeleton.alive == skeleton_survives);
    if (skeleton_survives)
        CHECK(skeleton.health == (protected_hit ? 7.f : 10.f));
    unsigned hits = 0;
    for (const auto &event : world.events) {
        if (event.kind == EventKind::Hit && event.cause == attack) {
            ++hits;
            CHECK(event.source == attacker.id);
            CHECK(event.target == (protected_hit ? skeleton.id : officer.id));
        }
    }
    CHECK(hits == 1);
}

TEST_CASE("combat.ranged_enchantments_require_ammunition") {
    auto scenario = test::Duel(3);
    SpellKind spell{};
    MagicSchool school{};
    SUBCASE("Accuracy") {
        spell = SpellKind::BookWaterAccuracy;
        school = MagicSchool::Water;
    }
    SUBCASE("Flaming Arrows") {
        spell = SpellKind::BookTigerFlamingArrows;
        school = MagicSchool::Tiger;
    }
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.back().magic_school = school;
    auto &spec = scenario.units[1];
    spec.archer = true;
    spec.ranged_weapon = RangedWeapon::Bow;
    spec.weapon = WeaponSpec{.range = 30.f, .projectile_speed_mps = 35.f};
    spec.ammunition = 4;
    auto &backup = scenario.units[2];
    backup.archer = true;
    backup.ranged_weapon = RangedWeapon::Crossbow;
    backup.weapon = spec.weapon;
    backup.ammunition = 1;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto &archer = *FindUnit(world, {2});
    CHECK(CanTargetSpell(world, {1}, {1}, spell));
    archer.ammunition_remaining = 0;
    CHECK(CanTargetSpell(world, {1}, {1}, spell));
    world.magic_effects.push_back({{1}, {1}, spell});
    CHECK(MagicModifiers(world, {1}, {2}).ranged_accuracy == 0);
    CHECK(MagicModifiers(world, {1}, {3}).ranged_accuracy != 0);
    FindUnit(world, {3})->ammunition_remaining = 0;
    CHECK_FALSE(CanTargetSpell(world, {1}, {1}, spell));
    archer.ammunition = 0;
    CHECK(CanTargetSpell(world, {1}, {1}, spell));
}
