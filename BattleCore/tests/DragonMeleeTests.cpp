#include "TestSupport.h"
#include "battle/Combat.h"
#include "doctest.h"

using namespace battle;

namespace {
constexpr UnitId Dragon{1};
constexpr UnitId FirstFoot{5};
constexpr EventId FirstStrike{100};

World DragonMeleeContact(uint64_t seed, bool ice) {
    auto scenario = test::Duel(4);
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].pose = {};
    scenario.regiments[0].formation.columns = 1;
    scenario.regiments[0].flight_capable = scenario.regiments[0].autonomous_single_figure = true;
    scenario.regiments[1].pose = {{1.f, 0.f, 0.f}, Pi};
    scenario.units.erase(scenario.units.begin() + 1, scenario.units.begin() + 4);
    auto &dragon = scenario.units.front();
    dragon.pose = {};
    dragon.health = ice ? 48.f : 64.f;
    dragon.armour = ice ? .95f : 1.42f;
    dragon.d20.emplace(6, ice ? 14 : 16, 15);
    dragon.monster_kind = MonsterKind::Dragon;
    dragon.dragon_body_wound_limit = ice ? 3 : 4;
    dragon.weapon = {7.f, 5.f, 34, 6};
    for (auto &foot : std::span{scenario.units}.subspan(1)) {
        foot.pose = {{1.f, .2f * float(int(foot.id.value) - 6), 0.f}, Pi};
        foot.health = 22.f;
        foot.armour = .62f;
        foot.d20.emplace(4, 14, 10);
        foot.weapon = {3.8f, 1.58f, 18, 3};
    }
    auto created = CreateWorld(scenario, seed);
    REQUIRE(created);
    for (size_t index = 0; index < scenario.units.size(); ++index)
        created.value.units[index].pose = scenario.units[index].pose;
    return std::move(created.value);
}

void ResolveFootStrikes(World &world, unsigned count, bool projectile = false, unsigned first = 0) {
    // Feed the normal impact resolver landed attacks, independently of launch accuracy.
    for (unsigned index = first; index < first + count; ++index)
        world.attacks.push_back({.id = {FirstStrike.value + index}, .source = {FirstFoot.value + index},
            .target = Dragon, .due_tick = world.tick + 1, .damage = 3.f, .hit = true, .range_m = 1.58f,
            .projectile = projectile});
    CommitCombatEvents(world, {});
}
} // namespace

TEST_CASE("combat.dragon_grounded_grouped_foot_melee_still_hits_without_instantly_exhausting_wounds") {
    for (const bool ice : {false, true}) {
        CAPTURE(ice);
        auto world = DragonMeleeContact(1, ice);
        ResolveFootStrikes(world, 4);
        const auto &dragon = *FindUnit(world, Dragon);
        CHECK(dragon.alive);
        CHECK(dragon.dragon_wounds == DragonWounds{});
        unsigned hits = 0;
        float damage = 0.f;
        for (const auto &event : world.events) {
            if (event.kind != EventKind::Hit || event.target != Dragon)
                continue;
            ++hits;
            CHECK(event.amount > 0.f);
            damage += event.amount;
        }
        CHECK(hits == 4);
        CHECK(damage == doctest::Approx(ice ? 5.70f : 4.76f));
        CHECK(dragon.health == doctest::Approx((ice ? 48.f : 64.f) - damage));
    }
}

TEST_CASE("combat.dragon_grounded_foot_melee_can_record_wounds_and_kill_at_the_torso_limit") {
    for (const bool ice : {false, true}) {
        CAPTURE(ice);
        auto world = DragonMeleeContact(4, ice);
        ResolveFootStrikes(world, 4);
        const auto &dragon = *FindUnit(world, Dragon);
        CHECK(dragon.alive);
        CHECK(dragon.dragon_wounds == DragonWounds{.torso = 1, .forelegs = 1});

        auto wounded = DragonMeleeContact(4, ice);
        auto &victim = *FindUnit(wounded, Dragon);
        victim.dragon_wounds.torso = victim.dragon_body_wound_limit - 1;
        ResolveFootStrikes(wounded, 4);
        CHECK_FALSE(victim.alive);
        CHECK(victim.dragon_wounds.torso == victim.dragon_body_wound_limit);
        const auto death = std::ranges::find_if(wounded.events, [](const BattleEvent &event) {
            return event.kind == EventKind::Died && event.target == Dragon;
        });
        REQUIRE(death != wounded.events.end());
        CHECK(death->cause == EventId{103});
        CHECK(death->source == UnitId{8});
    }
}

TEST_CASE("combat.dragon_grounded_foot_melee_can_kill_through_a_head_wound_or_health_loss") {
    uint64_t seed = 174;
    DragonWounds expected{.head = 1};
    bool low_health = false;
    SUBCASE("penetrating blow to the head") {}
    SUBCASE("glancing blow on a nearly dead dragon") {
        seed = 1;
        expected = {};
        low_health = true;
    }
    auto world = DragonMeleeContact(seed, false);
    auto &dragon = *FindUnit(world, Dragon);
    if (low_health)
        dragon.health = 1.f;
    ResolveFootStrikes(world, 1);
    CHECK_FALSE(dragon.alive);
    CHECK(dragon.dragon_wounds == expected);
}

TEST_CASE("combat.dragon_grounded_scales_leave_other_attacks_and_targets_unchanged") {
    auto world = DragonMeleeContact(1, false);
    auto &dragon = *FindUnit(world, Dragon);
    auto &foot = *FindUnit(world, FirstFoot);
    bool projectile = false;
    float expected_health = 61.62f;
    SUBCASE("returned dragon") { dragon.time_returned = true; }
    SUBCASE("low flight dragon") { dragon.pose.position.z = FlightHeight(FlightAltitude::Low); }
    SUBCASE("mounted enemy") {
        foot.troop = UnitTroop::Mounted;
        // A rider in sustained melee hits at 60% strength before the dragon's armour.
        expected_health = dragon.health - (.60f * foot.weapon.damage - dragon.armour);
    }
    SUBCASE("monster enemy") { foot.monster_kind = MonsterKind::Troll; }
    SUBCASE("officer enemy") { world.officers.push_back({.id = {1}, .unit = FirstFoot}); }
    SUBCASE("poisoned blade") {
        dragon.d20->magic_resistance = 0;
        world.magic_effects.push_back({.caster = FirstFoot, .target = foot.regiment,
            .spell = SpellKind::BookGravePoisonWeapon, .expires_tick = 1, .unit = FirstFoot});
    }
    SUBCASE("ranged damage") {
        projectile = true;
        expected_health = 61.f;
    }
    ResolveFootStrikes(world, 1, projectile);
    CHECK(dragon.alive);
    CHECK(dragon.dragon_wounds == DragonWounds{.torso = 1});
    CHECK(dragon.health == doctest::Approx(expected_health));
}

TEST_CASE("combat.dragon_scales_do_not_change_non_dragon_health_damage") {
    auto world = DragonMeleeContact(1, false);
    auto &victim = *FindUnit(world, Dragon);
    victim.monster_kind = MonsterKind::None;
    victim.dragon_body_wound_limit = 0;
    ResolveFootStrikes(world, 4);
    CHECK(victim.dragon_wounds == DragonWounds{});
    CHECK(victim.health == doctest::Approx(54.48f));
}
