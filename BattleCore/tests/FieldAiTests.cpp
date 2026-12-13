#include "TestSupport.h"
#include "../src/FieldCombat.h"
#include "battle/Combat.h"
#include "battle/Officers.h"
#include "doctest.h"

using namespace battle;

namespace {
void AddOpponent(Scenario &scenario, Vec3 point) {
    auto regiment = scenario.regiments.back();
    regiment.id = {scenario.regiments.size() + 1};
    regiment.pose.position = point;
    regiment.formation.columns = 1;
    scenario.regiments.push_back(regiment);
    auto figure = scenario.units.back();
    figure.regiment = regiment.id;
    figure.id = {scenario.units.size() + 1};
    figure.pose = regiment.pose;
    scenario.units.push_back(figure);
}

std::optional<BattleEvent> FirstAttack(const World &world) {
    std::vector<BattleEvent> events;
    BuildCombatEvents(world, events);
    const auto attack = std::ranges::find(events, UnitId{1}, &BattleEvent::source);
    if (attack != events.end())
        return *attack;
    return {};
}
} // namespace

TEST_CASE("officers.field_ai_takes_a_favorable_local_engagement") {
    auto scenario = test::Duel(4);
    scenario.rules.regiment_tactics = true;
    scenario.officers = {{{1}, {1}, 1}};
    scenario.officers.front().tactic_mind = .4f;
    scenario.regiments[1].pose.position.x = -3.f;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    AddOpponent(scenario, {2.f, 4.f, 0.f});

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &own = world.regiments.front();
    RegimentId expected{3};
    SUBCASE("autonomous commander selects the smaller nearby force") {}
    SUBCASE("a rout does not distract the commander from the live force") {
        world.regiments.back().panic = true;
        expected = {2};
    }
    SUBCASE("player target takes precedence") {
        Order attack;
        attack.recipient = {1};
        attack.type = OrderType::Attack;
        attack.target_regiment = {2};
        attack.point = world.regiments[1].pose.position;
        attack.player_direct = true;
        REQUIRE(SubmitOrder(world, attack) == Status::Ok);
        expected = {2};
    }

    UpdateOfficers(world, FlatNavigationService{});
    CHECK(own.ai_action == OrderType::Attack);
    CHECK(own.ai_target == expected);
}

TEST_CASE("officers.field_ai_pursuit_cannot_redirect_a_player_attack") {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    AddOpponent(scenario, {0.f, 4.f, 0.f});

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &own = world.regiments.front();
    Order attack;
    attack.recipient = {1};
    attack.type = OrderType::Attack;
    attack.target_regiment = {2};
    attack.point = world.regiments[1].pose.position;
    attack.player_direct = true;
    REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    UpdateOfficers(world, FlatNavigationService{});
    REQUIRE(own.ai_target == RegimentId{2});
    own.melee_opponent = {3};
    world.regiments.back().panic = true;

    UpdateFieldPosture(world);
    CHECK_FALSE(own.pursuit_target);
    UpdateOfficers(world, FlatNavigationService{});
    CHECK(own.ai_target == RegimentId{2});
    CHECK(own.ai_action == OrderType::Attack);
}

TEST_CASE("officers.field_ai_replaces_stale_pursuit_with_the_ordered_enemy") {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    AddOpponent(scenario, {0.f, 4.f, 0.f});
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &own = world.regiments.front();
    world.regiments[1].panic = world.regiments[2].panic = true;
    own.pursuit_target = own.ai_target = {2};
    own.ai_action = OrderType::Pursue;
    Order pursuit;
    pursuit.recipient = own.id;
    pursuit.type = OrderType::Pursue;
    pursuit.target_regiment = {3};
    pursuit.point = world.regiments[2].pose.position;
    pursuit.player_direct = true;
    REQUIRE(SubmitOrder(world, pursuit) == Status::Ok);

    UpdateOfficers(world, FlatNavigationService{});
    REQUIRE(own.order);
    CHECK(own.ai_action == OrderType::Pursue);
    CHECK(own.ai_target == RegimentId{3});

    own.ai_target = own.pursuit_target = {2};
    REQUIRE(own.order->status == OrderStatus::Active);
    world.tick = own.decision_tick;
    UpdateOfficers(world, FlatNavigationService{});
    CHECK(own.ai_target == RegimentId{3});

    own.ai_target = own.pursuit_target = {2};
    UpdateFieldPosture(world);
    CHECK(own.pursuit_target == RegimentId{3});
}

TEST_CASE("officers.field_ai_keeps_a_viable_advance_when_a_contact_is_slightly_closer") {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    scenario.officers = {{{1}, {1}, 1}};
    scenario.officers.front().tactic_mind = .7f;
    scenario.regiments[1].pose.position.x = -3.f;
    scenario.units[1].pose = scenario.regiments[1].pose;
    AddOpponent(scenario, {-2.f, 1.f, 0.f});

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &own = world.regiments.front();
    own.ai_action = OrderType::Attack;
    own.ai_target = {3};

    UpdateOfficers(world, FlatNavigationService{});
    CHECK(own.ai_action == OrderType::Attack);
    CHECK(own.ai_target == RegimentId{3});
}

TEST_CASE("officers.field_ai_turns_a_bow_line_in_place_at_standoff_range") {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    scenario.officers = {{{1}, {1}, 1}};
    scenario.officers.front().tactic_mind = .7f;
    scenario.regiments[0].pose.yaw = Pi;
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.units[0].archer = true;
    scenario.units[0].ranged_weapon = RangedWeapon::Bow;
    scenario.units[0].weapon.range = 30.f;

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const auto &own = world.regiments.front();
    const auto starting_point = own.pose.position;
    const FlatNavigationService navigation;
    bool fired = false;
    for (int tick = 0; tick < 65 && !fired; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        CHECK(own.pose.position == starting_point);
        fired = std::ranges::any_of(world.events, [](const auto &event) {
            return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} && event.projectile;
        });
    }
    CHECK(fired);
}

TEST_CASE("combat.field_ai_melee_answers_the_enemy_that_can_strike") {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    scenario.rules.local_melee = true;
    scenario.regiments[0].pose.position = {};
    scenario.regiments[1].pose.position = {1.f, 0.f, 0.f};
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.units[1].pose = scenario.regiments[1].pose;
    scenario.units[0].weapon.range = 1.65f;
    scenario.units[1].weapon.range = .75f;
    AddOpponent(scenario, {0.f, 1.4f, 0.f});
    scenario.units.back().troop = UnitTroop::Spearman;
    scenario.units.back().weapon.range = 1.8f;

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    UnitId expected{3};
    SUBCASE("autonomous fighter chooses the immediate threat") {}
    SUBCASE("possessed fighter keeps the designated target") {
        world.controlled = {1};
        world.units.front().control = ControlMode::PlayerControlled;
        world.units.front().attack_target = {2};
        expected = {2};
    }
    SUBCASE("fighter honors the regiment's explicit target when it can strike it") {
        Order attack;
        attack.recipient = {1};
        attack.type = OrderType::MeleeAssault;
        attack.target_regiment = {2};
        attack.status = OrderStatus::Active;
        attack.player_direct = true;
        world.regiments.front().order = attack;
        expected = {2};
    }

    const auto attack = FirstAttack(world);
    REQUIRE(attack);
    CHECK_FALSE(attack->projectile);
    CHECK(attack->target == expected);
}

TEST_CASE("combat.field_ai_ranged_prefers_a_clear_shot_to_a_nearer_smoke_screen") {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].pose.position = {};
    scenario.regiments[1].pose.position = {10.f, 0.f, 0.f};
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.units[1].pose = scenario.regiments[1].pose;
    scenario.units[0].archer = true;
    scenario.units[0].ranged_weapon = RangedWeapon::Bow;
    scenario.units[0].weapon = {1.f, 24.f, 20, 2, 1000.f, 1.f};
    AddOpponent(scenario, {12.f, 4.f, 0.f});

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    world.smoke.push_back({{5.f, 0.f, 0.f}, 1.f, 10});
    UnitId expected{3};
    SUBCASE("autonomous archer avoids obscured aim") {}
    SUBCASE("possessed archer keeps the designated target") {
        world.controlled = {1};
        world.units.front().control = ControlMode::PlayerControlled;
        world.units.front().attack_target = {2};
        expected = {2};
    }

    const auto shot = FirstAttack(world);
    REQUIRE(shot);
    CHECK(shot->projectile);
    CHECK(shot->target == expected);
}

TEST_CASE("officers.field_ai_halts_a_mounted_attack_on_a_routing_mixed_elephant_regiment") {
    auto scenario = test::Duel(2);
    scenario.rules.regiment_tactics = true;
    scenario.units[0].troop = scenario.units[1].troop = UnitTroop::Mounted;
    scenario.units.back().troop = UnitTroop::Mounted;
    scenario.units.back().platform = BattlePlatform::IndianElephant;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &riders = world.regiments.front();
    auto &enemy = world.regiments.back();
    REQUIRE(FindUnit(world, enemy.units.front())->platform == BattlePlatform::None);
    enemy.panic = true;
    Order attack;
    attack.recipient = riders.id;
    attack.target_regiment = enemy.id;
    attack.type = OrderType::Attack;
    attack.player_direct = true;
    attack.point = enemy.pose.position;
    REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    riders.melee_engaged = true;
    riders.melee_opponent = enemy.id;

    UpdateOfficers(world, FlatNavigationService{});
    CHECK(riders.ai_action == OrderType::HoldLine);
    CHECK_FALSE(riders.pursuit_target);
}
