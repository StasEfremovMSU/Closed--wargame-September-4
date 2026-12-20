#include "TestSupport.h"
#include "doctest.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/Officers.h"
#include "../src/FieldCombat.h"
#include "../src/RegimentDiscipline.h"
#include <array>

using namespace battle;

namespace {
Scenario MountedDuel(CavalryClass cavalry) {
    auto scenario = test::Duel();
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].speed = 5.f;
    scenario.units[0].troop = UnitTroop::Mounted;
    scenario.units[0].cavalry = cavalry;
    scenario.units[0].speed = 6.f;
    scenario.units[0].health = scenario.units[1].health = 100.f;
    scenario.units[0].weapon = {10.f, 1.5f, 24, 2};
    scenario.units[1].weapon.damage = 0.f;
    return scenario;
}

GridNavigationService CavalryNavigation() {
    return GridNavigationService({}, .5f, 120, 120, {-30.f, -30.f, 0.f});
}
} // namespace

TEST_CASE("combat.opposing_cavalry_closes_past_the_longer_weapon_and_trades_blows") {
    auto scenario = test::Duel(24);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.adaptive_battle = scenario.rules.sustained_melee = true;
    scenario.regiments.front().pose.position.x = -14.f;
    for (auto &regiment : scenario.regiments) {
        regiment.formation = {24, 1.8f, .32f};
        regiment.speed = 4.8f;
    }
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.troop = UnitTroop::Mounted;
        unit.cavalry = CavalryClass::Heavy;
        unit.speed = 6.05f;
        unit.health = 100.f;
        unit.weapon = {1.f, unit.regiment == RegimentId{1} ? 1.05f : 2.75f, 24, 4};
    }
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    for (const auto &regiment : world.regiments) {
        Order attack;
        attack.recipient = regiment.id;
        attack.target_regiment = {3 - regiment.id.value};
        attack.type = OrderType::MeleeAssault;
        attack.player_direct = true;
        REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    }

    std::array<unsigned, 2> hits{};
    const FlatNavigationService nav;
    for (int tick = 0; tick < 140; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events)
            if (event.kind == EventKind::Hit)
                ++hits[FindUnit(world, event.source)->regiment.value - 1];
    }
    CHECK(hits[0] > 0);
    CHECK(hits[1] > 0);
}

TEST_CASE("formation.light_cavalry_wheels_faster_than_heavy_cavalry_at_equal_speed") {
    const auto turn = [](CavalryClass cavalry) {
        auto created = CreateWorld(MountedDuel(cavalry), 7);
        REQUIRE(created);
        auto &world = created.value;
        const auto nav = CavalryNavigation();
        Order order;
        order.type = OrderType::MoveTo;
        order.recipient = {1};
        order.point = {-10.f, 8.f, 0.f};
        order.facing = Pi * .5f;
        REQUIRE(SubmitOrder(world, order) == Status::Ok);
        for (int i = 0; i < 10; ++i)
            REQUIRE(Step(world, {}, {}, nav));
        return world.regiments.front().pose.yaw;
    };

    const float heavy = turn(CavalryClass::Heavy);
    const float legacy = turn(CavalryClass::None);
    const float light = turn(CavalryClass::Light);
    CHECK(heavy < legacy);
    CHECK(legacy < light);
}

TEST_CASE("combat.heavy_cavalry_builds_speed_slower_but_hits_harder_than_light_cavalry") {
    const auto charge = [](CavalryClass cavalry) {
        auto created = CreateWorld(MountedDuel(cavalry), 7);
        REQUIRE(created);
        auto &world = created.value;
        const auto nav = CavalryNavigation();
        Order order;
        order.type = OrderType::Attack;
        order.recipient = {1};
        order.target_regiment = {2};
        REQUIRE(SubmitOrder(world, order) == Status::Ok);
        order.type = OrderType::HoldLine;
        order.recipient = {2};
        order.target_regiment = {};
        REQUIRE(SubmitOrder(world, order) == Status::Ok);
        for (int i = 0; i < 160; ++i) {
            REQUIRE(Step(world, {}, {}, nav));
            for (const auto &event : world.events) {
                if (event.kind == EventKind::CavalryImpact)
                    return std::pair{world.tick, event.amount};
            }
        }
        return std::pair{Tick{}, 0.f};
    };

    const auto [heavy_tick, heavy_damage] = charge(CavalryClass::Heavy);
    const auto [legacy_tick, legacy_damage] = charge(CavalryClass::None);
    const auto [light_tick, light_damage] = charge(CavalryClass::Light);
    REQUIRE(heavy_tick > 0);
    REQUIRE(legacy_tick > 0);
    REQUIRE(light_tick > 0);
    CHECK(light_tick < heavy_tick);
    CHECK(light_damage < legacy_damage);
    CHECK(heavy_damage > 1.35f * light_damage);
}

TEST_CASE("combat.a_coherent_cavalry_wedge_adds_shock_to_a_ready_charge") {
    const auto impact_damage = [](FormationShape shape, float cohesion) {
        auto scenario = MountedDuel(CavalryClass::Heavy);
        scenario.regiments[0].pose.position.x = 8.9f;
        scenario.regiments[0].formation.shape = shape;
        scenario.units[0].pose = scenario.regiments[0].pose;
        auto created = CreateWorld(scenario, 7);
        REQUIRE(created);
        auto &world = created.value;
        auto &formation = world.regiments.front();
        formation.cavalry_phase = CavalryPhase::Approach;
        formation.cavalry_target = {2};
        formation.charge_runup_m = 8.f;
        formation.cohesion = cohesion;
        std::vector<BattleEvent> launches;
        BuildCombatEvents(world, launches);
        for (const auto &event : launches)
            if (event.source == UnitId{1} && event.reason.starts_with("cavalry impact"))
                return event.amount;
        return 0.f;
    };
    const float line = impact_damage(FormationShape::Rectangle, 1.f);
    const float wedge = impact_damage(FormationShape::Wedge, 1.f);
    REQUIRE(line > 0.f);
    CHECK(wedge > line);
    CHECK(wedge < 1.12f * line);
    const float loose_line = impact_damage(FormationShape::Rectangle, .65f);
    REQUIRE(loose_line > 0.f);
    CHECK(impact_damage(FormationShape::Wedge, .65f) == doctest::Approx(loose_line));
}

TEST_CASE("combat.stationary_cavalry_cannot_spend_an_old_runup_in_contact") {
    auto scenario = MountedDuel(CavalryClass::Heavy);
    scenario.regiments[0].pose.position.x = 8.9f;
    scenario.units[0].pose = scenario.regiments[0].pose;
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    auto &riders = world.regiments.front();
    riders.cavalry_phase = CavalryPhase::Approach;
    riders.cavalry_target = {2};
    riders.charge_runup_m = 8.f;
    AdvanceFormations(world, .05f);
    std::vector<BattleEvent> attacks;
    BuildCombatEvents(world, attacks);
    CHECK(std::ranges::any_of(attacks, [](const auto &event) { return event.source == UnitId{1}; }));
    CHECK(std::ranges::none_of(attacks, [](const auto &event) {
        return event.reason.starts_with("cavalry impact");
    }));
}

TEST_CASE("combat.mounted_impact_is_harder_on_loose_foot_than_on_formed_foot") {
    const auto impact = [](FormationShape shape, bool skirmish, bool disordered) {
        auto scenario = MountedDuel(CavalryClass::Heavy);
        scenario.regiments[0].pose.position.x = 8.9f;
        scenario.units[0].pose = scenario.regiments[0].pose;
        scenario.units[0].weapon.windup_ticks = 1;
        scenario.regiments[1].formation.shape = shape;
        scenario.regiments[1].loose_skirmish = skirmish;
        auto created = CreateWorld(scenario, 7);
        REQUIRE(created);
        auto &world = created.value;
        auto &riders = world.regiments.front();
        auto &defenders = world.regiments.back();
        riders.cavalry_phase = CavalryPhase::Approach;
        riders.cavalry_target = {2};
        riders.charge_runup_m = 8.f;
        defenders.disordered = disordered;
        std::vector<BattleEvent> attacks;
        BuildCombatEvents(world, attacks);
        CommitCombatEvents(world, attacks);
        REQUIRE(std::ranges::any_of(world.events, [](const auto &event) {
            return event.source == UnitId{1} && event.kind == EventKind::CavalryImpact;
        }));
        UpdateRegimentDiscipline(world);
        return std::pair{100.f - world.units.back().health, defenders.morale};
    };
    const auto [formed_damage, formed_morale] = impact(FormationShape::Rectangle, false, false);
    const auto [disordered_damage, disordered_morale] = impact(FormationShape::Rectangle, false, true);
    const auto [skirmish_damage, skirmish_morale] = impact(FormationShape::Rectangle, true, false);
    const auto [open_damage, open_morale] = impact(FormationShape::OpenOrder, false, false);
    CHECK(disordered_damage > formed_damage);
    CHECK(disordered_morale < formed_morale);
    CHECK(skirmish_damage > formed_damage);
    CHECK(skirmish_morale < formed_morale);
    CHECK(open_damage > formed_damage);
    CHECK(open_morale < formed_morale);
}

TEST_CASE("combat.an_occupied_square_protects_against_oblique_cavalry_impact") {
    auto scenario = test::Duel(12);
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].formation = {4, 1.1f, .3f, FormationShape::Square};
    for (auto &unit : scenario.units) {
        unit.health = 100.f;
        unit.weapon.damage = 10.f;
        if (unit.regiment == RegimentId{2})
            unit.troop = UnitTroop::Mounted;
    }
    bool charge = true;
    bool lethal = false;
    SUBCASE("first impact") {}
    SUBCASE("ordinary melee strike") { charge = false; }
    SUBCASE("fatal hits still absorb part of the charge shock") {
        lethal = true;
        scenario.units[12].weapon.damage = 200.f;
    }
    const auto impact = [&](bool at_post) {
        auto created = CreateWorld(scenario, 7);
        REQUIRE(created);
        auto &world = created.value;
        auto &square = world.regiments.front();
        square.braced = true;
        auto &target = world.units.front();
        if (!at_post)
            target.pose.position.x -= 2.f;
        auto &rider = world.units[12];
        rider.pose.position = target.pose.position + Forward(target.slot.yaw + Pi / 3.f) * 1.1f;
        if (at_post)
            REQUIRE(ClassifyAttackAspect(world, rider, target) == AttackAspect::Flank);
        world.attacks.push_back({{world.next_event_id++}, rider.id, target.id, world.tick + 1,
                                 10.f, true, 1.5f, false, charge});
        CommitCombatEvents(world, {});
        UpdateRegimentDiscipline(world);
        return std::pair{100.f - target.health, square.morale};
    };
    const auto [protected_damage, protected_morale] = impact(true);
    const auto [exposed_damage, exposed_morale] = impact(false);
    if (lethal) {
        CHECK(protected_damage == 100.f);
        CHECK(exposed_damage == 100.f);
    } else {
        CHECK(protected_damage < exposed_damage);
    }
    CHECK(protected_morale > exposed_morale);
}

TEST_CASE("combat.light_riders_throw_finite_javelins_and_keep_their_melee_weapon") {
    auto scenario = MountedDuel(CavalryClass::Light);
    scenario.regiments[0].pose.position.x = 4.f;
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.units[0].ranged_weapon = RangedWeapon::Javelin;
    scenario.units[0].ammunition = 2;
    scenario.units[0].ranged_attack = WeaponSpec{2.f, 9.f, 8, 1, 30.f, 1.f};
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    const auto nav = CavalryNavigation();
    Order order;
    order.type = OrderType::HoldLine;
    order.recipient = {1};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    order.recipient = {2};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    unsigned thrown = 0;
    for (int i = 0; i < 35; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events)
            thrown += event.kind == EventKind::AttackLaunched && event.source == UnitId{1} && event.projectile;
    }
    CHECK(thrown == 2u);
    CHECK(world.units[0].ammunition_remaining == 0u);

    order.type = OrderType::Attack;
    order.recipient = {1};
    order.target_regiment = {2};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    bool struck = false;
    for (int i = 0; i < 70; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events)
            struck |= event.kind == EventKind::Hit && event.source == UnitId{1} && !event.projectile;
    }
    CHECK(struck);
}

static void CheckMountedArchersEvade(RangedWeapon weapon) {
    auto scenario = test::Duel(4);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = scenario.rules.adaptive_battle = true;
    scenario.regiments[0].pose.position.x = -6.f;
    scenario.regiments[0].formation.shape = FormationShape::OpenOrder;
    scenario.regiments[0].speed = 5.f;
    scenario.regiments[1].pose.position.x = 2.f;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.health = 100.f;
        if (unit.regiment != RegimentId{1})
            continue;
        unit.troop = UnitTroop::Mounted;
        unit.cavalry = CavalryClass::Light;
        unit.speed = 6.f;
        unit.ranged_weapon = weapon;
        unit.ranged_attack = WeaponSpec{2.f, 24.f, 14, 0, 40.f, 1.f};
        unit.ammunition = 20;
    }
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    Order pursue;
    pursue.recipient = {2};
    pursue.type = OrderType::MeleeAssault;
    pursue.target_regiment = {1};
    REQUIRE(SubmitOrder(world, pursue) == Status::Ok);
    const auto nav = CavalryNavigation();
    bool moving_shot = false;
    bool contact = false;
    for (int tick = 0; tick < 80; ++tick) {
        const float before = world.regiments.front().pose.position.x;
        REQUIRE(Step(world, {}, {}, nav));
        contact |= world.regiments.front().melee_engaged;
        if (world.regiments.front().pose.position.x < before - .02f) {
            moving_shot |= std::ranges::any_of(world.events, [](const auto &event) {
                return event.kind == EventKind::AttackLaunched && event.projectile &&
                       event.regiment == RegimentId{1};
            });
        }
    }
    CHECK(moving_shot);
    CHECK_FALSE(contact);
}

TEST_CASE("combat.mounted_bowmen_loose_arrows_while_evading_pursuing_foot") {
    CheckMountedArchersEvade(RangedWeapon::Bow);
}

TEST_CASE("combat.mounted_crossbowmen_shoot_while_evading_pursuing_foot") {
    CheckMountedArchersEvade(RangedWeapon::Crossbow);
}

TEST_CASE("combat.a_heavy_wedge_keeps_its_approach_until_its_lances_reach") {
    auto scenario = test::Duel(15);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = scenario.rules.sustained_melee = true;
    auto &charge = scenario.regiments.front();
    charge.pose.position.x = -20.f;
    charge.formation = {5, 1.2f, .32f, FormationShape::Wedge};
    charge.speed = 5.2f;
    scenario.regiments.back().formation = {15, 1.1f, .25f};
    for (auto &unit : scenario.units) {
        const bool rider = unit.regiment == RegimentId{1};
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.troop = rider ? UnitTroop::Mounted : UnitTroop::Spearman;
        unit.cavalry = rider ? CavalryClass::Heavy : CavalryClass::None;
        unit.weapon = {rider ? 2.f : 0.f, rider ? 2.15f : 2.65f, 20, 2};
        unit.health = 100.f;
        unit.speed = rider ? 6.4f : 4.f;
    }
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    Order order;
    order.recipient = {1};
    order.type = OrderType::MeleeAssault;
    order.target_regiment = {2};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    order.recipient = {2};
    order.type = OrderType::HoldLine;
    order.target_regiment = {};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    FlatNavigationService nav;
    bool advanced_in_contact_margin = false;
    bool charged = false;
    for (int tick = 0; tick < 140; ++tick) {
        const auto &wedge = world.regiments.front();
        const auto &tip = *FindUnit(world, {1});
        const float gap = scenario.regiments.back().pose.position.x - tip.pose.position.x;
        const bool outer_contact = wedge.melee_engaged && gap > tip.weapon.range + .08f;
        const float before = wedge.pose.position.x;
        REQUIRE(Step(world, {}, {}, nav));
        if (outer_contact && wedge.pose.position.x > before + .05f)
            advanced_in_contact_margin = true;
        charged |= std::ranges::any_of(world.events, [](const auto &event) {
            return event.kind == EventKind::CavalryImpact && event.source.value <= 15;
        });
    }
    CHECK(advanced_in_contact_margin);
    CHECK(charged);
}

TEST_CASE("combat.a_formed_heavy_wedge_disrupts_unbraced_spear_files_on_impact") {
    auto scenario = test::Duel(120);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = scenario.rules.sustained_melee = true;
    scenario.regiments.front().pose.position.x = -28.f;
    scenario.regiments.front().formation = {12, 1.2f, .32f, FormationShape::Wedge, .88f};
    scenario.regiments.front().speed = 5.9f;
    scenario.regiments.back().formation = {15, 1.1f, .25f, FormationShape::Rectangle, .37f};
    for (auto &unit : scenario.units) {
        const bool rider = unit.regiment == RegimentId{1};
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.troop = rider ? UnitTroop::Mounted : UnitTroop::Spearman;
        unit.cavalry = rider ? CavalryClass::Heavy : CavalryClass::None;
        unit.weapon = {rider ? 4.4f : 2.8f, rider ? 2.85f : 3.25f, 25, 5};
        unit.health = rider ? 30.f : 20.f;
        unit.speed = rider ? 5.9f : 3.5f;
        unit.armour = rider ? 1.25f : .35f;
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    Order assault;
    assault.recipient = {1};
    assault.type = OrderType::MeleeAssault;
    assault.target_regiment = {2};
    REQUIRE(SubmitOrder(world, assault) == Status::Ok);
    Order hold;
    hold.recipient = {2};
    hold.type = OrderType::HoldLine;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    const FlatNavigationService nav;
    std::optional<Tick> first_impact;
    float peak_damage = 0.f;
    for (int tick = 0; tick < 180; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events) {
            if (event.kind != EventKind::CavalryImpact || event.regiment != RegimentId{2})
                continue;
            if (!first_impact)
                first_impact = world.tick;
            peak_damage = std::max(peak_damage, event.amount);
        }
        if (first_impact && world.tick >= *first_impact + 12)
            break;
    }
    REQUIRE(first_impact);
    CHECK(peak_damage >= 16.f);
    CHECK(world.regiments.back().disordered);
}

TEST_CASE("combat.halted_horsemen_do_less_damage_against_grounded_melee_infantry") {
    auto scenario = MountedDuel(CavalryClass::Heavy);
    scenario.units[1].weapon.damage = 4.f;
    const auto damage = [&](bool mounted, bool charge) {
        auto created = CreateWorld(scenario, 7);
        REQUIRE(created);
        auto &world = created.value;
        auto &rider = world.units[0];
        auto &target = world.units[1];
        rider.troop = mounted ? UnitTroop::Mounted : UnitTroop::Infantry;
        rider.pose.position = target.pose.position + Vec3{-1.f, 0.f, 0.f};
        world.attacks.push_back({{world.next_event_id++}, rider.id, target.id, world.tick + 1,
                                 10.f, true, 1.5f, false, charge});
        CommitCombatEvents(world, {});
        return 100.f - target.health;
    };
    const float foot = damage(false, false);
    const float sustained = damage(true, false);
    CHECK(sustained > 0.f);
    CHECK(sustained < foot);
    CHECK(damage(true, true) > foot * 1.5f);
}

TEST_CASE("combat.a_direct_mounted_attack_catches_its_routing_target") {
    auto scenario = MountedDuel(CavalryClass::Heavy);
    scenario.units[1].health = 13.f;
    scenario.regiments[0].pose.position.x = 7.f;
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.regiments[1].rally_point = {25.f, 0.f, 0.f};
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    auto &riders = world.regiments[0];
    auto &foot = world.regiments[1];
    Order order;
    order.type = OrderType::Attack;
    order.recipient = riders.id;
    order.target_regiment = foot.id;
    order.point = foot.pose.position;
    order.player_direct = true;
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    const auto nav = CavalryNavigation();
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(riders.ai_target == foot.id);
    riders.melee_opponent = foot.id;
    riders.contact_end_tick = world.tick;
    foot.panic = true;
    bool holding = false;
    SUBCASE("the attack order remains active") {}
    SUBCASE("a new hold order arrests the attack") {
        holding = true;
        order.type = OrderType::HoldLine;
        order.point = riders.pose.position;
        order.target_regiment = {};
        REQUIRE(SubmitOrder(world, order) == Status::Ok);
    }
    bool hit = false;
    for (unsigned i = 0; i < 50 && world.units[1].alive; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        CHECK_FALSE(riders.pursuit_target);
        hit |= std::ranges::any_of(world.events, [&](const BattleEvent &event) {
            return event.kind == EventKind::Hit && event.source == world.units[0].id &&
                   event.target == world.units[1].id;
        });
    }
    if (holding) {
        CHECK(riders.pose.position == order.point);
        CHECK(world.units[1].alive);
    } else {
        CHECK(hit);
        CHECK_FALSE(world.units[1].alive);
    }
}

TEST_CASE("combat.a_mounted_attack_limits_follow_through_from_observed_flight") {
    auto scenario = MountedDuel(CavalryClass::Heavy);
    scenario.rules.adaptive_battle = scenario.rules.sustained_melee = true;
    scenario.regiments[0].pose.position.x = 7.f;
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.regiments[1].speed = 2.f;
    scenario.regiments[1].rally_point = {40.f, 0.f, 0.f};
    scenario.units[1].health = 10000.f;
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    auto &riders = world.regiments.front();
    auto &foot = world.regiments.back();
    const FlatNavigationService nav;
    Order attack;
    attack.recipient = riders.id;
    attack.type = OrderType::Attack;
    attack.target_regiment = foot.id;
    attack.point = foot.pose.position;
    attack.player_direct = true;
    bool routing = true;
    bool deliberate_pursuit = false;
    bool replacement_hold = false;
    SUBCASE("a direct attack expires during pursuit") {}
    SUBCASE("a priority-only attack also expires during pursuit") {
        attack.player_direct = false;
        attack.priority = PlayerOrderPriority;
    }
    SUBCASE("a dispatched melee assault has the same short follow-through") {
        attack.type = OrderType::MeleeAssault;
    }
    SUBCASE("a new pursue order authorizes continued pursuit") { deliberate_pursuit = true; }
    SUBCASE("a new hold order immediately arrests pursuit") { replacement_hold = true; }
    SUBCASE("an active enemy can still be attacked after the same time") { routing = false; }

    REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    Order stand;
    stand.recipient = foot.id;
    stand.type = OrderType::HoldLine;
    REQUIRE(SubmitOrder(world, stand) == Status::Ok);
    for (int i = 0; i < 80 && !riders.melee_engaged; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(riders.melee_engaged);
    REQUIRE_FALSE(foot.panic);
    foot.panic = routing;
    foot.cannot_rally = routing;
    if (routing) {
        foot.pose.yaw = 0.f;
        world.units.back().pose.yaw = 0.f;
    }

    const float contact_x = riders.pose.position.x;
    bool early_hit = false;
    for (int i = 0; i < 45; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        early_hit |= std::ranges::any_of(world.events, [](const BattleEvent &event) {
            return event.kind == EventKind::Hit && event.source == UnitId{1} && event.target == UnitId{2};
        });
    }
    CHECK(early_hit);
    if (routing)
        CHECK(riders.pose.position.x > contact_x);

    if (deliberate_pursuit) {
        attack.type = OrderType::Pursue;
        REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    }
    if (replacement_hold) {
        stand.recipient = riders.id;
        stand.point = riders.pose.position;
        stand.player_direct = true;
        REQUIRE(SubmitOrder(world, stand) == Status::Ok);
    }
    const float replacement_x = riders.pose.position.x;
    bool pursuit_hit = false;
    for (int i = 0; i < 65; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        if (deliberate_pursuit)
            pursuit_hit |= std::ranges::any_of(world.events, [](const BattleEvent &event) {
                return event.kind == EventKind::Hit && event.source == UnitId{1} &&
                       event.target == UnitId{2} && event.reason.starts_with("pursuit");
            });
    }
    if (replacement_hold) {
        CHECK(riders.ai_action == OrderType::HoldLine);
        CHECK(riders.pose.position.x == doctest::Approx(replacement_x));
        return;
    }
    if (deliberate_pursuit) {
        CHECK(pursuit_hit);
        CHECK(riders.pose.position.x > replacement_x + 1.f);
        return;
    }
    if (!routing) {
        CHECK(riders.ai_action == OrderType::Attack);
        CHECK(riders.melee_engaged);
        return;
    }
    REQUIRE(foot.panic);
    CHECK(riders.ai_action == OrderType::HoldLine);
    const float halted_x = riders.pose.position.x;
    for (int i = 0; i < 25; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(riders.melee_engaged);
    CHECK(riders.pose.position.x == doctest::Approx(halted_x));

    // Put the fleeing file within melee reach again without issuing a new attack.
    foot.pose.position = world.units.front().pose.position + Vec3{.9f, 0.f, 0.f};
    world.units.back().pose.position = foot.pose.position;
    world.units.back().slot.position = foot.pose.position;
    foot.route.clear();
    foot.waypoint = 0;
    bool recontact = false;
    bool resumed_attack = false;
    for (int i = 0; i < 25; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        recontact |= riders.melee_engaged;
        resumed_attack |= IsAttacking(riders.ai_action);
    }
    CHECK(recontact);
    CHECK_FALSE(resumed_attack);
    CHECK(riders.pose.position.x == doctest::Approx(halted_x));
}

TEST_CASE("combat.priority_only_cavalry_attacks_without_follow_through_keep_pursuit_checks") {
    auto scenario = MountedDuel(CavalryClass::Light);
    auto &rider = scenario.units.front();
    Order attack;
    attack.recipient = {1};
    attack.type = OrderType::Attack;
    attack.priority = PlayerOrderPriority;
    attack.point = scenario.regiments.back().pose.position;
    bool runs_out = false;
    SUBCASE("a mounted bow skirmisher attacking a named enemy") {
        attack.target_regiment = {2};
        rider.ranged_weapon = RangedWeapon::Bow;
        rider.ranged_attack = WeaponSpec{2.f, 24.f, 14, 0, 40.f, 1.f};
        rider.ammunition = 20;
        SUBCASE("with arrows remaining") {}
        SUBCASE("after spending the last arrow during the pursuit cooldown") {
            runs_out = true;
        }
    }
    SUBCASE("a melee rider attacking without a named enemy") {}

    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    auto &riders = world.regiments.front();
    auto &foot = world.regiments.back();
    REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    UpdateOfficers(world, FlatNavigationService{});
    REQUIRE(riders.ai_action == OrderType::Attack);
    riders.melee_engaged = true;
    riders.melee_opponent = foot.id;
    foot.panic = true;

    UpdateFieldPosture(world);
    REQUIRE(riders.pursuit_target == foot.id);
    if (runs_out) {
        REQUIRE(world.tick + 1 < riders.pursuit_check_tick);
        ++world.tick;
        world.units.front().ammunition_remaining = 0;
        UpdateFieldPosture(world);
        CHECK(riders.pursuit_target == foot.id);
        foot.panic = false;
        UpdateFieldPosture(world);
        REQUIRE_FALSE(riders.pursuit_target);
        foot.panic = true;
        UpdateFieldPosture(world);
        REQUIRE_FALSE(riders.pursuit_target);
        UpdateOfficers(world, FlatNavigationService{});
        CHECK(riders.ai_action == OrderType::HoldLine);
    }
}

TEST_CASE("combat.a_fresh_mounted_bow_attack_without_arrows_can_follow_through_in_melee") {
    auto scenario = MountedDuel(CavalryClass::Light);
    auto &rider = scenario.units.front();
    rider.ranged_weapon = RangedWeapon::Bow;
    rider.ranged_attack = WeaponSpec{2.f, 24.f, 14, 0, 40.f, 1.f};
    rider.ammunition = 20;
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    auto &riders = world.regiments.front();
    auto &foot = world.regiments.back();
    world.units.front().ammunition_remaining = 0;
    world.tick = 100;
    Order attack;
    attack.recipient = riders.id;
    attack.target_regiment = foot.id;
    attack.type = OrderType::Attack;
    attack.point = foot.pose.position;
    SUBCASE("priority-only order") { attack.priority = PlayerOrderPriority; }
    SUBCASE("direct order") { attack.player_direct = true; }
    REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    const FlatNavigationService nav;
    UpdateOfficers(world, nav);
    REQUIRE(riders.ai_action == OrderType::Attack);
    riders.melee_engaged = true;
    riders.melee_opponent = foot.id;
    foot.panic = true;
    world.tick += 10;

    UpdateFieldPosture(world);
    UpdateOfficers(world, nav);
    CHECK_FALSE(riders.pursuit_target);
    CHECK(riders.ai_action == OrderType::Attack);
    world.tick += 80; // The same contact does not renew the four-second window.
    UpdateFieldPosture(world);
    UpdateOfficers(world, nav);
    CHECK_FALSE(riders.pursuit_target);
    CHECK(riders.ai_action == OrderType::HoldLine);
}

TEST_CASE("combat.resetting_decisions_does_not_renew_a_priority_attack_on_a_routing_target") {
    auto scenario = MountedDuel(CavalryClass::Heavy);
    scenario.officers.push_back({{1}, {1}, 1});
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    auto &riders = world.regiments.front();
    auto &foot = world.regiments.back();
    world.tick = 100;
    Order attack;
    attack.recipient = riders.id;
    attack.target_regiment = foot.id;
    attack.type = OrderType::Attack;
    attack.point = foot.pose.position;
    attack.priority = PlayerOrderPriority;
    REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    const FlatNavigationService nav;
    UpdateOfficers(world, nav);
    riders.melee_engaged = true;
    riders.melee_opponent = foot.id;
    foot.panic = foot.cannot_rally = true;
    world.tick += 10;
    UpdateFieldPosture(world);
    UpdateOfficers(world, nav);
    REQUIRE(riders.ai_action == OrderType::Attack);
    world.tick += 80;
    UpdateFieldPosture(world);
    UpdateOfficers(world, nav);
    REQUIRE(riders.ai_action == OrderType::HoldLine);
    const auto deadline = riders.decision_until;
    REQUIRE(deadline > 0);
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    SUBCASE("resume initiative") {
        riders.manual_fire_control = true;
        Command resume;
        resume.kind = CommandKind::ResumeRegimentInitiative;
        resume.unit = world.controlled;
        resume.regiment = riders.id;
        const CommandEnvelope input{world.tick, 1, resume};
        REQUIRE(Step(world, std::span{&input, 1}, {}, nav));
        REQUIRE_FALSE(riders.manual_fire_control);
    }
    SUBCASE("change mounted flight altitude") {
        riders.flight_capable = true;
        Command climb;
        climb.kind = CommandKind::SetFlightAltitude;
        climb.unit = world.controlled;
        climb.regiment = riders.id;
        climb.flight_altitude = FlightAltitude::Low;
        const CommandEnvelope input{world.tick, 1, climb};
        REQUIRE(Step(world, std::span{&input, 1}, {}, nav));
        REQUIRE(riders.flight_altitude == FlightAltitude::Low);
    }
    SUBCASE("stop following the officer") {
        riders.following_officer = world.controlled;
        ClearRegimentFollowing(world, world.controlled);
        REQUIRE_FALSE(riders.following_officer);
        UpdateOfficers(world, nav);
    }
    REQUIRE((riders.order && riders.order->status == OrderStatus::Active));
    CHECK(riders.decision_until == deadline);
    CHECK(riders.ai_action == OrderType::HoldLine);
}

TEST_CASE("combat.casualties_changing_the_mounted_bow_majority_do_not_renew_follow_through") {
    auto scenario = test::Duel(4);
    scenario.rules.regiment_tactics = true;
    for (auto &unit : scenario.units) {
        if (unit.regiment != scenario.regiments.front().id)
            continue;
        unit.troop = UnitTroop::Mounted;
        unit.cavalry = CavalryClass::Light;
        if (unit.id == UnitId{1} || unit.id == UnitId{2}) {
            unit.ranged_weapon = RangedWeapon::Bow;
            unit.ranged_attack = WeaponSpec{2.f, 24.f, 14, 0, 40.f, 1.f};
            unit.ammunition = 20;
        }
    }
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    auto &riders = world.regiments.front();
    auto &foot = world.regiments.back();
    const FlatNavigationService nav;
    world.tick = 100;
    Order attack;
    attack.recipient = riders.id;
    attack.target_regiment = foot.id;
    attack.type = OrderType::Attack;
    attack.point = foot.pose.position;
    attack.player_direct = true;
    REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    UpdateOfficers(world, nav);
    REQUIRE_FALSE(UsesMountedBowSkirmish(world, riders));
    riders.melee_engaged = true;
    riders.melee_opponent = foot.id;
    foot.panic = true;
    world.tick += 10;
    UpdateFieldPosture(world);
    UpdateOfficers(world, nav);
    REQUIRE(riders.ai_action == OrderType::Attack);
    const auto deadline = riders.decision_until;
    REQUIRE(deadline == world.tick + 80);

    const auto lose_rider = [&](UnitId id) {
        auto &victim = *FindUnit(world, id);
        auto &source = *FindUnit(world, foot.units.front());
        source.pose.position = victim.pose.position + Vec3{1.f, 0.f, 0.f};
        world.attacks.push_back({{world.next_event_id++}, source.id, id, world.tick + 1,
                                 victim.health, true, 1.5f, false, false});
        CommitCombatEvents(world, {});
        REQUIRE_FALSE(victim.alive);
        UpdateFieldPosture(world);
        UpdateOfficers(world, nav);
    };
    world.tick += 20;
    lose_rider({4}); // Two archers among three survivors.
    REQUIRE(UsesMountedBowSkirmish(world, riders));
    CHECK(riders.decision_until == deadline);
    world.tick = deadline + 1;
    lose_rider({2}); // One archer among two survivors.
    REQUIRE_FALSE(UsesMountedBowSkirmish(world, riders));
    REQUIRE((riders.order && riders.order->status == OrderStatus::Active));
    CHECK(riders.decision_until == deadline);
    CHECK(riders.ai_action == OrderType::HoldLine);
}
