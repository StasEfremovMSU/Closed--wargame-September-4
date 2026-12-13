#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/Formation.h"
#include "doctest.h"

using namespace battle;

TEST_CASE("combat.bayonet_infantry_can_fire_its_musket_or_strike_with_its_melee_weapon") {
    auto scenario = test::Duel();
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;
    scenario.rules.linear_infantry = true;
    auto &source = scenario.units[0];
    source.weapon = {3.f, 1.8f, 20, 4};
    source.ranged_weapon = RangedWeapon::Musket;
    source.ranged_attack = WeaponSpec{12.f, 80.f, 300, 10, 400.f};
    source.ammunition = 5;

    bool at_contact = false;
    SUBCASE("in a firing line") {}
    SUBCASE("at bayonet range") {
        at_contact = true;
        scenario.regiments[1].pose.position.x = -9.f;
        scenario.units[1].pose = scenario.regiments[1].pose;
    }
    auto world = CreateWorld(scenario, 31);
    REQUIRE(world);
    std::vector<BattleEvent> attacks;
    BuildCombatEvents(world.value, attacks);
    const auto attack = std::ranges::find(attacks, source.id, &BattleEvent::source);
    REQUIRE(attack != attacks.end());
    CHECK(attack->projectile == !at_contact);
    if (at_contact) {
        CHECK(attack->amount == doctest::Approx(3.f));
    } else {
        // The same seed, shooter and tick give both shots the same damage roll.
        // Change only secondary damage against the unarmoured target.
        auto half_damage = scenario;
        half_damage.units[0].ranged_attack->damage *= .5f;
        const auto comparison = CreateWorld(half_damage, 31);
        REQUIRE(comparison);
        std::vector<BattleEvent> comparison_attacks;
        BuildCombatEvents(comparison.value, comparison_attacks);
        const auto comparison_attack = std::ranges::find(comparison_attacks, source.id, &BattleEvent::source);
        REQUIRE(comparison_attack != comparison_attacks.end());
        CHECK(comparison_attack->projectile);
        CHECK(comparison_attack->target == attack->target);
        CHECK(comparison_attack->due_tick == attack->due_tick);
        CHECK(comparison_attack->amount > 0.f);
        CHECK(attack->amount == doctest::Approx(2.f * comparison_attack->amount));
    }
    CommitCombatEvents(world.value, attacks);
    const auto &unit = *FindUnit(world.value, source.id);
    CHECK(unit.ammunition_remaining == (at_contact ? 5u : 4u));
    CHECK(unit.ready_tick == (at_contact ? 20u : 0u));
    CHECK(unit.ranged_ready_tick == (at_contact ? 0u : 300u));
}

TEST_CASE("combat.bayonet_infantry_can_form_line_on_order_and_assault_in_column") {
    auto scenario = test::Duel(4);
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;
    scenario.rules.linear_infantry = true;
    scenario.regiments[0].formation.columns = 1;
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{1}) {
            unit.ranged_weapon = RangedWeapon::Musket;
            unit.ranged_attack = WeaponSpec{12.f, 80.f, 300, 10, 400.f};
            unit.ammunition = 5;
        }
    auto world = CreateWorld(scenario, 31);
    REQUIRE(world);
    bool hold_line = false;
    SUBCASE("holding in line") { hold_line = true; }
    SUBCASE("attacking in column") {}
    const FlatNavigationService navigation;
    Order order;
    order.recipient = {1};
    order.type = hold_line ? OrderType::HoldLine : OrderType::Attack;
    if (!hold_line)
        order.target_regiment = {2};
    REQUIRE(SubmitOrder(world.value, order) == Status::Ok);
    REQUIRE(Step(world.value, {}, {}, navigation));
    CHECK(IsLinearFiringLine(*FindRegiment(world.value, {1})) == hold_line);
}
