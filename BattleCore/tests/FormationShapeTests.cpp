#include "../src/LocalMelee.h"
#include "JsonBindings.h"
#include "ReplayIo.h"
#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/Formation.h"
#include "doctest.h"
#include <set>
using namespace battle;

TEST_CASE("formation.avalanche_forms_checkerboard_ranks_after_march_deployment") {
    constexpr auto avalanche = FormationShape::Avalanche;
    auto scenario = test::Duel(12);
    scenario.rules.regiment_tactics = true;
    auto &authored = scenario.regiments.front();
    authored.formation = {4, 1.2f, .4f, avalanche};
    authored.deployment_ticks = 2;
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    CHECK(regiment.formation == TravelColumnFormation(authored.formation));
    world.tick = authored.deployment_ticks;
    CompleteDeployments(world);
    CHECK(regiment.formation == authored.formation);
    REQUIRE(regiment.slots.size() == 12);
    const auto &slots = regiment.slots;
    CHECK(slots[4].position.y == doctest::Approx((slots[0].position.y + slots[1].position.y) / 2));
    CHECK(slots[8].position.y == doctest::Approx(slots[0].position.y));
    CHECK(std::abs(slots[0].position.x - slots[1].position.x) > .05f);
    CHECK(slots[0].position.x > slots[4].position.x);
    CHECK(slots[4].position.x > slots[8].position.x);
    CHECK(nlohmann::json(authored.formation).get<FormationSpec>() == authored.formation);

    auto forbidden = authored.formation;
    forbidden.shape = FormationShape::OpenOrder;
    CHECK_FALSE(CanReformRegimentHere(world, regiment, forbidden));
    CHECK(ReformRegiment(world, regiment.id, forbidden) == Status::InvalidInput);
    REQUIRE(ReformRegiment(world, regiment.id, TravelColumnFormation(authored.formation)) == Status::Ok);
    REQUIRE(CanReformRegimentHere(world, regiment, authored.formation));
    CHECK(ReformRegiment(world, regiment.id, authored.formation) == Status::Ok);
    CHECK(regiment.formation.shape == avalanche);
}

TEST_CASE("formation.testudo refusals enforce authored training for direct commands") {
    auto scenario = test::Duel(6);
    scenario.regiments[0].disallow_testudo = true;
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    auto &auxiliaries = world.regiments.front();
    auto formation = auxiliaries.formation;
    formation.shape = FormationShape::Testudo;
    CHECK_FALSE(CanReformRegimentHere(world, auxiliaries, formation));
    CHECK(ReformRegiment(world, auxiliaries.id, formation) == Status::InvalidInput);
    CHECK(auxiliaries.formation.shape == FormationShape::Rectangle);
    CHECK(nlohmann::json(scenario.regiments.front()).get<RegimentSpec>().disallow_testudo);
}

TEST_CASE("formation.open_order_spreads_staggered_ranks_and_preserves_a_round_trip") {
    constexpr auto open_order = FormationShape::OpenOrder;
    auto scenario = test::Duel(6);
    auto &authored = scenario.regiments.front().formation;
    authored = {3, 1.f, .3f, open_order};
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{1}) {
            unit.archer = true;
            unit.ranged_weapon = RangedWeapon::Musket;
        }
    const auto world = CreateWorld(scenario, 42);
    REQUIRE(world);
    const auto &regiment = world.value.regiments.front();
    const auto &slots = regiment.slots;
    REQUIRE(slots.size() == 6);
    CHECK(slots[1].position.y - slots[0].position.y > authored.spacing_m);
    CHECK(slots[0].position.x - slots[3].position.x > authored.spacing_m);
    CHECK(slots[3].position.y > slots[0].position.y);
    CHECK(slots[3].position.y < slots[1].position.y);
    const auto footprint = Footprint(regiment);
    for (const auto &slot : slots)
        CHECK(std::abs(slot.position.y - regiment.pose.position.y) + authored.body_radius_m <=
              footprint.width_m * .5f + .001f);
    CHECK(nlohmann::json(authored).get<FormationSpec>() == authored);
}

TEST_CASE("combat.open_order_rear_ranks_fire_through_gaps_and_stop_for_real_allies") {
    constexpr auto open_order = FormationShape::OpenOrder;
    auto scenario = test::Duel(6);
    scenario.rules.regiment_tactics = scenario.rules.linear_infantry = true;
    scenario.regiments[0].formation = {3, 1.f, .3f, open_order};
    scenario.regiments[1].pose.position.x = 35.f;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        if (unit.regiment == RegimentId{1}) {
            unit.archer = true;
            unit.ranged_weapon = RangedWeapon::Musket;
            unit.weapon = {1.f, 80.f, 20, 1, 200.f};
        }
    }
    const auto ally_regiment = scenario.regiments[0].id;
    auto reserve = scenario.regiments.front();
    reserve.id = {3};
    reserve.pose.position = {-25.f, 0.f, 0.f};
    reserve.formation = {1, 1.f, .75f};
    scenario.regiments.push_back(reserve);
    auto ally = scenario.units.back();
    ally.id = {13};
    ally.regiment = reserve.id;
    ally.pose = reserve.pose;
    scenario.units.push_back(ally);
    auto created = CreateWorld(scenario, 37);
    REQUIRE(created);
    auto &world = created.value;
    const auto &regiment = *FindRegiment(world, ally_regiment);
    const auto selected = *std::ranges::find_if(regiment.units, [&](UnitId id) {
        return FindUnit(world, id)->slot_index == 4;
    });
    const auto shoots = [&](UnitId shooter) {
        std::vector<BattleEvent> events;
        BuildCombatEvents(world, events);
        return std::ranges::any_of(events, [&](const BattleEvent &event) {
            return event.source == shooter && event.projectile;
        });
    };
    for (auto id : regiment.units)
        CHECK(shoots(id));
    auto &blocker = *FindUnit(world, ally.id);
    blocker.pose.position = FindUnit(world, selected)->pose.position + Vec3{.8f, 0.f, 0.f};
    CHECK_FALSE(shoots(selected));
}

TEST_CASE("formation.open_order_attack_uses_secondary_muskets_but_a_melee_assault_closes") {
    auto scenario = test::Duel(6);
    scenario.rules.regiment_tactics = scenario.rules.linear_infantry = true;
    scenario.regiments[0].formation = {3, 1.f, .3f, FormationShape::OpenOrder};
    scenario.regiments[1].pose.position.x = 32.f;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        if (unit.regiment == RegimentId{1}) {
            unit.ranged_weapon = RangedWeapon::Musket;
            unit.ranged_attack = WeaponSpec{1.f, 80.f, 20, 1, 200.f};
            unit.ammunition = 10;
        }
    }
    auto created = CreateWorld(scenario, 37);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    Order order;
    order.recipient = regiment.id;
    order.target_regiment = RegimentId{2};
    order.type = OrderType::Attack;
    order.player_direct = true;
    SUBCASE("ranged attack holds at musket range") {}
    SUBCASE("explicit melee assault advances") { order.type = OrderType::MeleeAssault; }
    const auto start = regiment.pose.position;
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    CHECK(regiment.formation.shape == FormationShape::OpenOrder);
    CHECK((regiment.pose.position.x > start.x) == (order.type == OrderType::MeleeAssault));
}

TEST_CASE("formation.opt_in_rectangle_stagger_is_stable_within_the_existing_footprint") {
    constexpr uint32_t count = 23;
    const FormationSpec tight{7, 1.2f, .32f};
    const Pose centre{{10.f, -4.f, 0.f}, .71f};
    auto json = nlohmann::json(tight);
    CHECK_FALSE(json.contains("slot_stagger"));
    json["slot_stagger"] = .8f;
    auto staggered = json.get<FormationSpec>();
    const auto slots = BuildFormationSlots(staggered, centre, count);
    const auto straight = BuildFormationSlots(tight, centre, count);
    REQUIRE(slots.size() == count);
    CHECK(slots != straight);
    CHECK(BuildFormationSlots(staggered, centre, count) == slots);
    const auto footprint = Footprint(staggered, count);
    CHECK(footprint.width_m == Footprint(tight, count).width_m);
    CHECK(footprint.depth_m == Footprint(tight, count).depth_m);
    bool front_offsets = false;
    for (uint32_t i = 0; i < count; ++i) {
        const auto offset = slots[i].position - centre.position;
        CHECK(slots[i].yaw == centre.yaw);
        CHECK(std::abs(Dot(offset, Forward(centre.yaw))) + tight.body_radius_m <= footprint.depth_m * .5f + .001f);
        CHECK(std::abs(Dot(offset, Right(centre.yaw))) + tight.body_radius_m <= footprint.width_m * .5f + .001f);
        if (i < tight.columns)
            front_offsets |= std::abs(Dot(slots[i].position - straight[i].position, Forward(centre.yaw))) > .05f;
        for (uint32_t j = i + 1; j < count; ++j)
            CHECK(Distance(slots[i].position, slots[j].position) > 2.f * tight.body_radius_m);
    }
    CHECK(front_offsets);
    CHECK(TravelColumnFormation(staggered) == TravelColumnFormation(tight));
    for (const auto shape : {FormationShape::Testudo, FormationShape::Wedge, FormationShape::Square, FormationShape::Circle}) {
        auto shaped_tight = tight;
        shaped_tight.shape = staggered.shape = shape;
        CHECK(BuildFormationSlots(staggered, centre, count) == BuildFormationSlots(shaped_tight, centre, count));
    }
}

TEST_CASE("formation.special_layouts_use_real_slots_and_fit_their_footprint") {
    constexpr uint32_t count = 31;
    const Pose centre{{10.f, -4.f, 0.f}, .73f};
    const auto forward = Forward(centre.yaw);
    const auto right = Right(centre.yaw);
    for (auto shape : {FormationShape::Wedge, FormationShape::Square, FormationShape::Testudo,
                       FormationShape::Circle}) {
        const FormationSpec spec{8, 2.f, .3f, shape};
        const auto slots = BuildFormationSlots(spec, centre, count);
        const auto size = Footprint(spec, count);
        REQUIRE(slots.size() == count);
        std::set<std::pair<float, float>> positions;
        for (const auto &slot : slots) {
            positions.emplace(slot.position.x, slot.position.y);
            const Vec3 offset = slot.position - centre.position;
            CHECK(std::abs(Dot(offset, forward)) + spec.body_radius_m <= size.depth_m * .5f + .001f);
            CHECK(std::abs(Dot(offset, right)) + spec.body_radius_m <= size.width_m * .5f + .001f);
            if (shape == FormationShape::Circle || shape == FormationShape::Square) {
                CHECK(Dot(Forward(slot.yaw), offset) > 0.f);
                CHECK(Length(offset) >= spec.spacing_m);
            }
        }
        CHECK(positions.size() == count);
        if (shape == FormationShape::Wedge) {
            CHECK(std::abs(Dot(slots.front().position - centre.position, right)) < .001f);
            CHECK(Dot(slots.front().position - slots[1].position, forward) > 0.f);
            CHECK(Dot(slots[2].position - slots[1].position, right) > 0.f);
        } else if (shape == FormationShape::Testudo) {
            const auto ordinary = Footprint({spec.columns, spec.spacing_m, spec.body_radius_m}, count);
            CHECK(size.width_m < ordinary.width_m);
            CHECK(size.depth_m < ordinary.depth_m);
        }
    }
}

TEST_CASE("formation.reform_command_moves_survivors_into_shape_and_back") {
    auto scenario = test::Duel(20);
    scenario.regiments[0].formation.columns = 5;
    scenario.regiments[1].pose.position.x = 100.f;
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{2})
            unit.pose = scenario.regiments[1].pose;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments[0];
    const auto rectangle = regiment.formation;
    auto square = rectangle;
    square.shape = FormationShape::Square;
    const float ordinary_speed = FormationTravelSpeed(world, regiment);
    CommandEnvelope envelope;
    envelope.sequence = 1;
    envelope.command.kind = CommandKind::ReformRegiment;
    envelope.command.regiment = regiment.id;
    envelope.command.formation = square;
    FlatNavigationService navigation;
    REQUIRE(Step(world, std::span{&envelope, 1u}, {}, navigation));
    CHECK(regiment.formation.shape == FormationShape::Square);
    CHECK(FormationTravelSpeed(world, regiment) < ordinary_speed);
    CHECK(regiment.slots == BuildFormationSlots(square, regiment.pose, 20));

    auto &fallen = *FindUnit(world, regiment.units.front());
    fallen.alive = false;
    fallen.health = 0.f;
    fallen.control = ControlMode::Dead;
    REQUIRE(ReformRegiment(world, regiment.id, square) == Status::Ok);
    REQUIRE(regiment.slots.size() == 19);
    std::set<uint32_t> claimed;
    for (const auto id : regiment.units) {
        const auto &unit = *FindUnit(world, id);
        REQUIRE(unit.slot_index < regiment.slots.size());
        CHECK(unit.slot == regiment.slots[unit.slot_index]);
        CHECK(claimed.insert(unit.slot_index).second);
    }
    REQUIRE(ReformRegiment(world, regiment.id, rectangle) == Status::Ok);
    CHECK(regiment.slots == BuildFormationSlots(rectangle, regiment.pose, 19));
    auto invalid = rectangle;
    invalid.shape = static_cast<FormationShape>(255);
    CHECK(ReformRegiment(world, regiment.id, invalid) == Status::InvalidInput);
    invalid.shape = FormationShape::Wedge;
    CHECK(ReformRegiment(world, regiment.id, invalid) != Status::Ok);
}

TEST_CASE("replay.formation_shapes_roundtrip_with_legacy_rectangle_defaults") {
    auto scenario = test::Duel(12);
    auto shape = scenario.regiments[0].formation;
    shape.shape = FormationShape::Circle;
    SUBCASE("circular perimeter") {}
    SUBCASE("open order") {
        shape.shape = FormationShape::OpenOrder;
        shape.columns = 6;
    }
    CommandEnvelope envelope;
    envelope.sequence = 1;
    envelope.command.kind = CommandKind::ReformRegiment;
    envelope.command.regiment = {1};
    envelope.command.formation = shape;
    const auto legacy = nlohmann::json{{"columns", 5}, {"spacing_m", 2.f}, {"body_radius_m", .3f}};
    CHECK(legacy.get<FormationSpec>().shape == FormationShape::Rectangle);
    auto malformed = legacy;
    malformed["shape"] = 256;
    CHECK_THROWS(malformed.get<FormationSpec>());
    test::TempDir temp;
    const auto replay = temp.path / "formations-replay.json";
    REQUIRE(io::WriteReplay(replay, scenario, 18, std::span{&envelope, 1u}));
    const auto loaded = io::LoadReplay(replay);
    REQUIRE(loaded);
    CHECK(loaded.value.commands[0].command.formation == shape);
    auto original = CreateWorld(scenario, 18);
    REQUIRE(original);
    FlatNavigationService navigation;
    REQUIRE(Step(original.value, loaded.value.commands, {}, navigation));
    CHECK(original.value.regiments[0].formation == shape);
    const auto snapshot = temp.path / "formations-snapshot.json";
    REQUIRE(io::SaveSnapshot(snapshot, Capture(original.value)));
    const auto restored = io::LoadSnapshot(snapshot);
    REQUIRE(restored);
    CHECK(restored.value.state.regiments[0].formation == shape);
    CHECK(StateHash(restored.value.state) == StateHash(original.value));
}

TEST_CASE("replay.formation_stagger_survives_snapshots_and_rejects_invalid_values") {
    auto scenario = test::Duel(12);
    scenario.regiments[0].formation.slot_stagger = .37f;
    auto original = CreateWorld(scenario, 18);
    REQUIRE(original);
    const test::TempDir temp;
    const auto snapshot = temp.path / "stagger-snapshot.json";
    REQUIRE(io::SaveSnapshot(snapshot, Capture(original.value)));
    auto restored = io::LoadSnapshot(snapshot);
    REQUIRE(restored);
    CHECK(restored.value.state.regiments.front().formation.slot_stagger == .37f);
    CHECK(restored.value.state.scenario.regiments.front().formation.slot_stagger == .37f);
    FlatNavigationService navigation;
    REQUIRE(Step(original.value, {}, {}, navigation));
    REQUIRE(Step(restored.value.state, {}, {}, navigation));
    CHECK(StateHash(restored.value.state) == StateHash(original.value));
    scenario.regiments[0].formation.slot_stagger = 1.01f;
    CHECK(CreateWorld(scenario, 18).status == Status::InvalidInput);
}

TEST_CASE("formation.testudo_shields_only_formed_troops_from_front_and_side_missiles") {
    auto scenario = test::Duel(12);
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].formation = {4, 1.5f, .3f, FormationShape::Testudo};
    auto &shooter = scenario.units[12];
    shooter.archer = true;
    shooter.ranged_weapon = RangedWeapon::Bow;
    float shot_bearing = 0.f;
    float expected_damage = .1f;
    bool away_from_slot = false;
    SUBCASE("shields cover the front") {}
    SUBCASE("shields cover the sides") { shot_bearing = Pi / 2; }
    SUBCASE("the rear is exposed") { shot_bearing = Pi; expected_damage = .25f; }
    SUBCASE("soldiers still forming have no cover") { away_from_slot = true; expected_damage = .25f; }
    SUBCASE("musket rounds are not stopped by shields") {
        shooter.ranged_weapon = RangedWeapon::Musket;
        expected_damage = .25f;
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &defender = world.units.front();
    if (away_from_slot)
        defender.pose.position.y += 2.f;
    world.units[12].pose.position = defender.pose.position + Forward(shot_bearing) * 4.f;
    world.attacks.push_back({{1}, world.units[12].id, defender.id, 1, .25f, true, 12.f, true});
    CommitCombatEvents(world, {});
    CHECK(defender.health == doctest::Approx(1.f - expected_damage));
}

TEST_CASE("formation.closed_formations_defend_their_outward_facing_from_any_side") {
    auto scenario = test::Duel(16);
    scenario.rules.regiment_tactics = true;
    auto &attacker = scenario.units[16];
    attacker.weapon.damage = .4f;
    attacker.troop = UnitTroop::Mounted;
    auto shape = FormationShape::Square;
    SUBCASE("infantry square braces against charges") {}
    SUBCASE("circle resists infantry attacks") {
        shape = FormationShape::Circle;
        attacker.troop = UnitTroop::Infantry;
    }
    scenario.regiments[0].formation = {4, 1.5f, .3f, shape};
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    auto &enemy = world.units[16];
    for (unsigned tick = 0; tick < 15; ++tick) {
        FlatNavigationService navigation;
        REQUIRE(Step(world, {}, {}, navigation));
    }
    CHECK(regiment.braced == (shape == FormationShape::Square));
    for (unsigned side = 0; side < 4; ++side) {
        const auto bearing = Forward(Pi * .5f * float(side));
        auto *defender = &*std::max_element(world.units.begin(), world.units.begin() + 16,
            [&](const auto &a, const auto &b) {
                return Dot(Forward(a.slot.yaw), bearing) < Dot(Forward(b.slot.yaw), bearing);
            });
        const auto outgoing = Forward(defender->slot.yaw);
        enemy.pose.position = defender->pose.position + outgoing * 1.f;
        CHECK(ClassifyAttackAspect(world, enemy, *defender) == AttackAspect::Front);
        const float health = defender->health;
        world.attacks.push_back({{world.next_event_id++}, enemy.id, defender->id, world.tick + 1,
                                 .4f, true, 1.5f, false, shape == FormationShape::Square});
        CommitCombatEvents(world, {});
        const float expected = shape == FormationShape::Square ? .4f * .65f : .4f * .87f;
        CHECK(defender->health == doctest::Approx(health - expected));
        enemy.pose.position = defender->pose.position - outgoing * 1.f;
        CHECK(ClassifyAttackAspect(world, enemy, *defender) == AttackAspect::Rear);
    }
}

TEST_CASE("formation.testudo_holds_javelins_but_can_fight_in_melee") {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].formation.shape = FormationShape::Testudo;
    scenario.units[0].ranged_weapon = RangedWeapon::Javelin;
    scenario.units[0].ranged_attack = WeaponSpec{.5f, 12.f};
    scenario.units[0].ammunition = 3;
    auto created = CreateWorld(scenario, 5);
    REQUIRE(created);
    auto &world = created.value;
    world.units[1].pose.position = world.units[0].pose.position + Vec3{1.f, 0.f, 0.f};
    std::vector<BattleEvent> attacks;
    BuildCombatEvents(world, attacks);
    const auto launched = std::ranges::find(attacks, world.units[0].id, &BattleEvent::source);
    REQUIRE(launched != attacks.end());
    CHECK_FALSE(launched->projectile);
    CHECK(world.units[0].ammunition_remaining == 3);
}

TEST_CASE("formation.dense_testudo_still_checks_bodies_during_a_march") {
    auto scenario = test::Duel(2);
    scenario.rules.adaptive_battle = true;
    scenario.regiments[0].formation = {2, 1.f, .29f, FormationShape::Testudo};
    auto created = CreateWorld(scenario, 5);
    REQUIRE(created);
    const auto &world = created.value;
    const auto &leader = world.units[0];
    const auto &neighbor = world.units[1];
    const auto toward_neighbor = neighbor.pose.position - leader.pose.position;
    const auto step = leader.pose.position + toward_neighbor * (.1f / Length(toward_neighbor));
    const LocalMelee contact(world, .05f);
    const auto safe = contact.Constrain(leader, step);
    CHECK(safe != step);
    CHECK(Distance(safe, neighbor.pose.position) >= contact.BodyRadius(leader) + contact.BodyRadius(neighbor));
}
