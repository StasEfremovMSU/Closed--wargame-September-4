#include "JsonBindings.h"
#include "ReplayIo.h"
#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario FireOrderScenario() {
    auto scenario = test::Duel(2);
    scenario.rules.regiment_tactics = true;
    scenario.rules.adaptive_battle = true;
    scenario.units[0].archer = true;
    scenario.units[0].weapon = {.8f, 60.f, 4, 1, 200.f};
    scenario.units[0].ammunition = 20;
    scenario.units[0].ranged_weapon = RangedWeapon::Musket;
    scenario.officers.push_back({{1}, {2}, 1});
    auto further = scenario.regiments[1];
    further.id = {3};
    further.pose.position = {30.f, 5.f, 0.f};
    scenario.regiments.push_back(further);
    auto enemy = scenario.units[2];
    enemy.id = {5};
    enemy.regiment = further.id;
    enemy.pose = further.pose;
    scenario.units.push_back(enemy);
    return scenario;
}

Scenario DeepAvalancheScenario() {
    auto scenario = test::Duel(15);
    scenario.rules.regiment_tactics = scenario.rules.local_melee = true;
    scenario.regiments[0].pose.position = {};
    scenario.regiments[0].formation = {3, 1.1f, .325f, FormationShape::Avalanche};
    scenario.regiments[1].pose.position = {7.f, -.45f, 0.f};
    scenario.regiments[1].formation.columns = 1;
    scenario.units.resize(16);
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        if (unit.regiment == RegimentId{1}) {
            unit.archer = true;
            unit.ranged_weapon = RangedWeapon::Bow;
            unit.weapon = {4.f, 30.f, 24, 4, 28.f};
            unit.ammunition = 10;
        }
    }
    auto reserve = scenario.regiments[0];
    reserve.id = {3};
    reserve.pose.position = {5.f, 20.f, 0.f};
    reserve.formation = {1, 1.1f, .325f};
    scenario.regiments.push_back(reserve);
    UnitSpec ally;
    ally.id = {17};
    ally.regiment = reserve.id;
    ally.pose = reserve.pose;
    scenario.units.push_back(ally);
    return scenario;
}

bool FiredFrom(const std::vector<BattleEvent> &events, UnitId source, UnitId target = {}) {
    return std::ranges::any_of(events, [&](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.projectile &&
               event.source == source && (!target || event.target == target);
    });
}

bool FiredByRegiment(const std::vector<BattleEvent> &events, RegimentId regiment) {
    return std::ranges::any_of(events, [&](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.projectile && event.regiment == regiment;
    });
}

void GiveFireOrder(World &world, RegimentFireDirective directive, uint64_t sequence) {
    Command packet;
    packet.kind = CommandKind::SetRegimentFireDirective;
    packet.unit = {2};
    packet.regiment = {1};
    packet.fire_directive = directive;
    const CommandEnvelope input{world.tick, sequence, packet};
    REQUIRE(Step(world, std::span{&input, 1}, {}, FlatNavigationService{}));
}

Scenario CompactMusketScenario(unsigned frontage) {
    auto scenario = test::Duel(12);
    scenario.rules.regiment_tactics = true;
    scenario.rules.linear_infantry = true;
    scenario.rules.adaptive_battle = true;
    scenario.regiments[0].formation = {frontage, 1.f, .25f};
    scenario.regiments[1].formation = {3, 1.f, .25f};
    scenario.officers.push_back({{1}, {2}, 1});
    for (auto &unit : scenario.units) {
        unit.health = 1000.f;
        if (unit.regiment != RegimentId{1} || unit.id == UnitId{2})
            continue;
        unit.archer = true;
        unit.ranged_weapon = RangedWeapon::Musket;
        unit.weapon = {1.f, 60.f, 20, 1, 200.f};
        unit.ammunition = 20;
    }
    return scenario;
}
}

TEST_CASE("combat.a_manually_narrowed_musket_regiment_fires_on_its_officers_target") {
    auto scenario = CompactMusketScenario(6);
    SUBCASE("primary muskets") {}
    SUBCASE("secondary muskets") {
        for (auto &unit : scenario.units) {
            if (unit.ranged_weapon != RangedWeapon::Musket)
                continue;
            unit.archer = false;
            unit.ranged_attack = unit.weapon;
            unit.weapon = {3.f, 1.8f, 20, 4};
        }
    }
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {2}) == Status::Ok);
    auto &regiment = *FindRegiment(world, {1});
    REQUIRE(IsLinearFiringLine(regiment));
    const auto position = regiment.pose.position;
    FindUnit(world, {2})->pose.position = position - Vec3{8.f, 0.f, 0.f};

    Command reform;
    reform.kind = CommandKind::ReformRegiment;
    reform.unit = {2};
    reform.regiment = regiment.id;
    reform.formation = regiment.formation;
    reform.formation.columns = 3;
    Command target;
    target.kind = CommandKind::SetRegimentFireDirective;
    target.unit = {2};
    target.regiment = regiment.id;
    target.fire_directive = {RegimentFireMode::TargetRegiment, {2}};
    const CommandEnvelope orders[]{{world.tick, 1, reform}, {world.tick, 2, target}};
    REQUIRE(Step(world, orders, {}, FlatNavigationService{}));
    REQUIRE(regiment.manual_frontage);
    REQUIRE(regiment.manual_fire_control);
    REQUIRE(regiment.ai_action == OrderType::HoldLine);
    REQUIRE_FALSE(IsLinearFiringLine(regiment));
    REQUIRE(regiment.formation.columns == 3);

    unsigned shots = 0;
    bool ready = false;
    for (int tick = 0; tick < 160; ++tick) {
        if (tick != 0)
            REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
        ready = ready || AssessRegimentFireDirective(world, regiment.id) == RegimentFireStatus::Ready;
        for (const auto &event : world.events) {
            if (event.kind != EventKind::AttackLaunched || !event.projectile || event.regiment != regiment.id)
                continue;
            const auto *shooter = FindUnit(world, event.source);
            const auto *enemy = FindUnit(world, event.target);
            REQUIRE(shooter);
            REQUIRE(enemy);
            CHECK(shooter->slot_index < 3);
            CHECK(enemy->regiment == RegimentId{2});
            ++shots;
        }
    }
    CHECK(ready);
    CHECK(regiment.pose.position == position);
    CHECK(regiment.formation.columns == 3);
    CHECK(shots > 3); // More launches than front-rank files require a reload.
    unsigned spent = 0;
    for (const auto id : regiment.units) {
        const auto &unit = *FindUnit(world, id);
        if (unit.ranged_weapon != RangedWeapon::Musket)
            continue;
        spent += 20 - unit.ammunition_remaining;
        if (unit.slot_index >= 3)
            CHECK(unit.ammunition_remaining == 20);
    }
    CHECK(spent == shots);

    GiveFireOrder(world, {RegimentFireMode::Cease}, 3);
    CHECK(AssessRegimentFireDirective(world, regiment.id) == RegimentFireStatus::Ceased);
    for (int tick = 0; tick < 40; ++tick) {
        CHECK_FALSE(FiredByRegiment(world.events, regiment.id));
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    }
}

TEST_CASE("combat.muskets_at_a_constrained_post_fire_in_a_compact_rectangle") {
    auto scenario = CompactMusketScenario(3);
    scenario.officers.clear();
    scenario.obstacles.push_back({-15.f, 2.f, -5.f, 5.f, false});
    scenario.obstacles.push_back({-15.f, -5.f, -5.f, -2.f, false});
    bool hold_line = false;
    SUBCASE("ordinary Hold without an assigned order") {}
    SUBCASE("explicit HoldLine") { hold_line = true; }
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = *FindRegiment(world, {1});
    const auto position = regiment.pose.position;
    REQUIRE_FALSE(CanReformRegimentHere(world, regiment, LinearInfantryFormation(regiment, true)));
    if (hold_line)
        REQUIRE(SubmitOrder(world, {.recipient = regiment.id, .type = OrderType::HoldLine,
                                   .point = position}) == Status::Ok);
    bool fired = false;
    for (int tick = 0; tick < 40; ++tick) {
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
        for (const auto &event : world.events) {
            if (event.kind != EventKind::AttackLaunched || !event.projectile || event.regiment != regiment.id)
                continue;
            CHECK(FindUnit(world, event.source)->slot_index < 3);
            fired = true;
        }
    }
    CHECK(regiment.pose.position == position);
    CHECK(regiment.formation.columns == 3);
    CHECK_FALSE(regiment.manual_frontage);
    CHECK(regiment.ai_action == (hold_line ? OrderType::HoldLine : OrderType::Hold));
    CHECK(fired);
}

TEST_CASE("combat.a_compact_rectangle_cannot_fire_while_moving_or_executing_an_assault") {
    auto created = CreateWorld(CompactMusketScenario(3), 41);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = *FindRegiment(world, {1});
    REQUIRE_FALSE(IsLinearFiringLine(regiment));
    SUBCASE("a pending route before the decision changes") {
        regiment.route.push_back({{0.f, 0.f, 0.f}, 0.f});
    }
    SUBCASE("a direct march superseding the last hold decision") {
        regiment.order = Order{.recipient = regiment.id, .type = OrderType::MoveTo,
                               .point = {0.f, 0.f, 0.f}, .status = OrderStatus::Active,
                               .player_direct = true};
    }
    SUBCASE("an autonomous march superseding the last hold decision") {
        regiment.order = Order{.recipient = regiment.id, .type = OrderType::MoveTo,
                               .point = {0.f, 0.f, 0.f}, .status = OrderStatus::Active};
    }
    SUBCASE("a withdrawal superseding the last hold decision") {
        regiment.order = Order{.recipient = regiment.id, .type = OrderType::Withdraw,
                               .point = {-20.f, 0.f, 0.f}, .status = OrderStatus::Active};
    }
    SUBCASE("an attack superseding the last hold decision") {
        regiment.order = Order{.recipient = regiment.id, .type = OrderType::Attack,
                               .target_regiment = {2}, .status = OrderStatus::Active};
    }
    SUBCASE("a bayonet assault superseding the last hold decision") {
        regiment.order = Order{.recipient = regiment.id, .type = OrderType::MeleeAssault,
                               .target_regiment = {2}, .status = OrderStatus::Active};
    }
    std::vector<BattleEvent> launches;
    BuildCombatEvents(world, launches);
    CHECK_FALSE(FiredByRegiment(launches, regiment.id));
}

TEST_CASE("combat.avalanche_foot_bows_loft_over_their_own_ranks_at_close_range") {
    auto scenario = DeepAvalancheScenario();
    auto &front = scenario.units[1];
    auto &rear = scenario.units[13];
    SUBCASE("bows throughout the checkerboard shoot automatically") {}
    SUBCASE("a rear bow can clear its own non-archer on a designated shot") {
        front.archer = false;
        front.ranged_weapon = RangedWeapon::None;
        front.weapon = {};
        front.ammunition = 0;
    }
    SUBCASE("legacy foot archers use the same lane") {
        rear.ranged_weapon = RangedWeapon::None;
    }
    SUBCASE("a longer shot retains its existing loft behavior") {
        scenario.regiments[1].pose.position.x = 16.f;
        scenario.units[15].pose = scenario.regiments[1].pose;
    }
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = *FindRegiment(world, {1});
    const auto &shooter = *FindUnit(world, rear.id);
    REQUIRE(shooter.slot_index / regiment.formation.columns == 4);
    REQUIRE(shooter.pose.position == shooter.slot.position);

    std::vector<BattleEvent> launches;
    BuildCombatEvents(world, launches);
    for (auto id : regiment.units) {
        const auto &unit = *FindUnit(world, id);
        CAPTURE(unit.slot_index);
        if (unit.archer)
            CHECK(FiredFrom(launches, id, {16}));
    }

    for (auto id : regiment.units)
        if (id != rear.id)
            FindUnit(world, id)->ready_tick = world.tick + 1;
    regiment.manual_fire_control = true;
    regiment.fire_directive = {RegimentFireMode::TargetRegiment, {2}};
    CHECK(AssessRegimentFireDirective(world, {1}) == RegimentFireStatus::Ready);
    launches.clear();
    BuildCombatEvents(world, launches);
    const auto shot = std::ranges::find_if(launches, [&](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.projectile && event.source == rear.id;
    });
    REQUIRE(shot != launches.end());
    CHECK(shot->target == UnitId{16});
    CHECK(shot->high_arc);
    const float expected_damage = rear.weapon.damage * (rear.ranged_weapon == RangedWeapon::Bow ? 1.50f : 1.f);
    CHECK(shot->amount == doctest::Approx(expected_damage));
    CommitCombatEvents(world, launches);
    CHECK(shooter.ammunition_remaining == 9);
    CHECK(std::ranges::any_of(world.attacks, [&](const auto &attack) {
        return attack.source == rear.id && attack.target == UnitId{16} && attack.projectile;
    }));
}

TEST_CASE("combat.avalanche_bow_loft_preserves_shot_obstructions") {
    auto scenario = DeepAvalancheScenario();
    auto expected = RegimentFireStatus::FriendlyObstruction;
    SUBCASE("friendly troops of another regiment block the lane") {
        scenario.regiments[2].pose.position = {2.5f, -.45f, 0.f};
        scenario.units.back().pose = scenario.regiments[2].pose;
    }
    SUBCASE("an enemy in contact with an allied regiment is unsafe") {
        scenario.regiments[2].pose.position = {6.f, -.45f, 0.f};
        scenario.units.back().pose = scenario.regiments[2].pose;
        expected = RegimentFireStatus::MeleeObstruction;
    }
    SUBCASE("bows cannot fire out of the regiment's melee") {
        scenario.regiments[1].pose.position.x = 4.f;
        scenario.units[15].pose = scenario.regiments[1].pose;
        expected = RegimentFireStatus::MeleeObstruction;
    }
    SUBCASE("solid terrain blocks the lane") {
        scenario.obstacles.push_back({4.8f, -2.f, 5.2f, 2.f, true});
        expected = RegimentFireStatus::TerrainObstruction;
    }
    SUBCASE("a rectangle has no close-range exception") {
        scenario.regiments[0].formation.shape = FormationShape::Rectangle;
        scenario.regiments[1].pose.position = {5.2f, 0.f, 0.f};
        scenario.units[15].pose = scenario.regiments[1].pose;
    }
    SUBCASE("a crossbow has no close-range exception") {
        scenario.units[13].ranged_weapon = RangedWeapon::Crossbow;
    }
    SUBCASE("the exception does not extend range") {
        scenario.regiments[1].pose.position.x = 55.f;
        scenario.units[15].pose = scenario.regiments[1].pose;
        expected = RegimentFireStatus::OutOfRange;
    }
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = *FindRegiment(world, {1});
    const auto &shooter = *FindUnit(world, {14});
    for (auto id : regiment.units)
        if (id != shooter.id)
            FindUnit(world, id)->ready_tick = world.tick + 1;
    std::vector<BattleEvent> launches;
    BuildCombatEvents(world, launches);
    CHECK_FALSE(FiredFrom(launches, shooter.id));
    regiment.manual_fire_control = true;
    regiment.fire_directive = {RegimentFireMode::TargetRegiment, {2}};
    CHECK(AssessRegimentFireDirective(world, {1}) == expected);
    launches.clear();
    BuildCombatEvents(world, launches);
    CHECK_FALSE(FiredFrom(launches, shooter.id));
}

TEST_CASE("combat.avalanche_crossbows_keep_their_ghost_arrow_rank_limit") {
    auto scenario = DeepAvalancheScenario();
    scenario.units[7].ranged_weapon = RangedWeapon::Crossbow;
    scenario.units[13].ranged_weapon = RangedWeapon::Crossbow;
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    world.magic_effects.push_back({.target = {1}, .spell = SpellKind::BookTimeGhostArrows, .expires_tick = 20});
    std::vector<BattleEvent> launches;
    BuildCombatEvents(world, launches);
    CHECK(FiredFrom(launches, {8}, {16}));
    CHECK_FALSE(FiredFrom(launches, {14}));
}

TEST_CASE("combat.fire_designation_holds_position_and_waits_for_a_clear_line_to_the_selected_regiment") {
    auto created = CreateWorld(FireOrderScenario(), 41);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {2}) == Status::Ok);
    auto &friendly = *FindRegiment(world, {1});
    const auto position = friendly.pose.position;
    world.scenario.obstacles.push_back({15.f, 1.f, 16.f, 6.f, true});
    GiveFireOrder(world, {RegimentFireMode::TargetRegiment, {3}}, 1);
    CHECK_FALSE(FiredFrom(world.events, {1}));
    for (int tick = 0; tick < 25; ++tick) {
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
        CHECK_FALSE(FiredFrom(world.events, {1}));
    }
    CHECK(friendly.pose.position == position);
    world.scenario.obstacles.clear();
    REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    CHECK(FiredFrom(world.events, {1}, {5}));
    CHECK(friendly.pose.position == position);
}

TEST_CASE("combat.fire_status_reports_melee_when_only_the_in_range_files_have_a_contested_target") {
    auto scenario = FireOrderScenario();
    scenario.rules.local_melee = true;
    scenario.units[1].archer = true;
    scenario.units[1].weapon = scenario.units[0].weapon;
    scenario.units[1].ammunition = scenario.units[0].ammunition;
    auto contact = scenario.regiments[0];
    contact.id = {4};
    contact.pose.position = {30.f, 6.f, 0.f};
    scenario.regiments.push_back(contact);
    UnitSpec ally;
    ally.id = {6};
    ally.regiment = contact.id;
    ally.pose = contact.pose;
    scenario.units.push_back(ally);

    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    FindUnit(world, {1})->pose.position = {15.f, 5.f, 0.f};
    FindUnit(world, {2})->pose.position = {-60.f, 5.f, 0.f};
    auto &recipient = *FindRegiment(world, {1});
    recipient.manual_fire_control = true;
    recipient.fire_directive = {RegimentFireMode::TargetRegiment, {3}};

    CHECK(AssessRegimentFireDirective(world, {1}) == RegimentFireStatus::MeleeObstruction);
    FindUnit(world, {6})->pose.position.y += 15.f;
    CHECK(AssessRegimentFireDirective(world, {1}) == RegimentFireStatus::Ready);
}

TEST_CASE("combat.cease_fire_and_at_will_keep_the_designated_target_until_resuming_initiative") {
    auto created = CreateWorld(FireOrderScenario(), 41);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {2}) == Status::Ok);
    GiveFireOrder(world, {RegimentFireMode::TargetRegiment, {3}}, 1);
    REQUIRE(FiredFrom(world.events, {1}, {5}));
    auto &shooter = *FindUnit(world, {1});
    const auto ammunition = shooter.ammunition_remaining;
    GiveFireOrder(world, {RegimentFireMode::Cease}, 2);
    for (int tick = 0; tick < 8; ++tick)
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    CHECK(shooter.ammunition_remaining == ammunition);
    GiveFireOrder(world, {RegimentFireMode::AtWill}, 3);
    CHECK(FiredFrom(world.events, {1}, {5}));

    Command resume;
    resume.kind = CommandKind::ResumeRegimentInitiative;
    resume.unit = {2};
    resume.regiment = {1};
    const CommandEnvelope input{world.tick, 4, resume};
    REQUIRE(Step(world, std::span{&input, 1}, {}, FlatNavigationService{}));
    const auto &friendly = *FindRegiment(world, {1});
    CHECK_FALSE(friendly.manual_fire_control);
    CHECK(friendly.fire_directive.mode == RegimentFireMode::AtWill);
    CHECK((!friendly.order || friendly.order->status != OrderStatus::Active));
}

TEST_CASE("replay.targeted_fire_roundtrips_with_a_separate_discipline") {
    auto created = CreateWorld(FireOrderScenario(), 41);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {2}) == Status::Ok);
    GiveFireOrder(world, {RegimentFireMode::TargetRegiment, {3}}, 1);
    GiveFireOrder(world, {RegimentFireMode::Conserve}, 2);
    const auto &friendly = *FindRegiment(world, {1});
    const nlohmann::json saved = friendly;
    const auto loaded = saved.get<RegimentState>();
    CHECK(loaded.fire_directive.mode == RegimentFireMode::TargetRegiment);
    CHECK(loaded.fire_directive.target == RegimentId{3});
    CHECK(loaded.fire_discipline == FireDiscipline::Conserve);
    CHECK(loaded.manual_fire_control);
}

TEST_CASE("combat.area_fire_accepts_an_empty_lane_and_carries_aim_through_snapshot") {
    auto scenario = FireOrderScenario();
    scenario.rules.adaptive_battle = false;
    auto &gun = scenario.units[0];
    gun.platform = BattlePlatform::FieldGun;
    gun.ranged_weapon = RangedWeapon::None;
    gun.weapon = {1.f, 100.f, 40, 1, 84.f, 0.f};
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {2}) == Status::Ok);
    const auto loaded_ammunition = FindUnit(world, {1})->ammunition_remaining;
    const Vec3 point{36.f, -8.f, 0.f};
    SUBCASE("a terrain obstacle suspends an area order") {
        world.scenario.obstacles.push_back({5.f, -9.f, 6.f, 0.f, true});
        GiveFireOrder(world, {RegimentFireMode::TargetArea, {}, point}, 1);
        CHECK_FALSE(FiredFrom(world.events, {1}));
        CHECK(AssessRegimentFireDirective(world, {1}) == RegimentFireStatus::TerrainObstruction);
    }
    SUBCASE("a friendly figure at the aimed point blocks the shot") {
        FindUnit(world, {2})->pose.position = point;
        GiveFireOrder(world, {RegimentFireMode::TargetArea, {}, point}, 1);
        for (int tick = 0; tick < 16; ++tick) {
            CHECK_FALSE(FiredFrom(world.events, {1}));
            REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
        }
        CHECK(AssessRegimentFireDirective(world, {1}) == RegimentFireStatus::FriendlyObstruction);
        CHECK(FindUnit(world, {1})->ammunition_remaining == loaded_ammunition);
    }
    SUBCASE("a point behind the battery waits until the pieces are turned") {
        GiveFireOrder(world, {RegimentFireMode::TargetArea, {}, {-45.f, 2.f, 0.f}}, 1);
        for (int tick = 0; tick < 16; ++tick) {
            CHECK_FALSE(FiredFrom(world.events, {1}));
            REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
        }
        CHECK(AssessRegimentFireDirective(world, {1}) == RegimentFireStatus::OutsideArc);
        CHECK(FindUnit(world, {1})->ammunition_remaining == loaded_ammunition);
    }
    SUBCASE("the shot keeps its point in flight with no target ID") {
        GiveFireOrder(world, {RegimentFireMode::TargetArea, {}, point}, 1);
        for (int tick = 0; tick < 16 && !FiredFrom(world.events, {1}); ++tick)
            REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
        REQUIRE(FiredFrom(world.events, {1}));
        REQUIRE(world.attacks.size() == 1);
        CHECK_FALSE(bool(world.attacks.front().target));
        REQUIRE(world.attacks.front().round_shot);
        CHECK(world.attacks.front().round_shot->aim == point);
        test::TempDir temp;
        const auto save = temp.path / "area.json";
        REQUIRE(io::SaveSnapshot(save, Capture(world)));
        const auto restored = io::LoadSnapshot(save);
        REQUIRE(restored);
        CHECK(StateHash(restored.value.state) == StateHash(world));
        CHECK(FindUnit(world, {1})->ammunition_remaining + 1 == loaded_ammunition);
    }
}

TEST_CASE("combat.battery_limber_requires_redeploy_before_firing") {
    auto scenario = FireOrderScenario();
    scenario.rules.adaptive_battle = false;
    auto &gun = scenario.units[0];
    gun.platform = BattlePlatform::FieldGun;
    gun.field_gun_class = FieldGunClass::Light;
    gun.ranged_weapon = RangedWeapon::None;
    gun.weapon = {1.f, 100.f, 40, 1, 84.f, 0.f};
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {2}) == Status::Ok);
    Command bundle;
    bundle.kind = CommandKind::SetRegimentBatteryDeployed;
    bundle.unit = {2};
    bundle.regiment = {1};
    bundle.battery_deployed = false;
    const CommandEnvelope limber{world.tick, 1, bundle};
    REQUIRE(Step(world, std::span{&limber, 1}, {}, FlatNavigationService{}));
    CHECK(FindRegiment(world, {1})->battery_limbered);
    GiveFireOrder(world, {RegimentFireMode::TargetArea, {}, {36.f, -8.f, 0.f}}, 2);
    CHECK_FALSE(FiredFrom(world.events, {1}));
    const auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    REQUIRE(restored);
    CHECK(FindRegiment(restored.value, {1})->battery_limbered);
    bundle.battery_deployed = true;
    const CommandEnvelope deploy{world.tick, 3, bundle};
    REQUIRE(Step(world, std::span{&deploy, 1}, {}, FlatNavigationService{}));
    CHECK_FALSE(FindRegiment(world, {1})->battery_limbered);
    CHECK_FALSE(FiredFrom(world.events, {1}));
    auto &piece = *FindUnit(world, {1});
    REQUIRE(piece.field_gun_deploy_until > world.tick);
    while (world.tick < piece.field_gun_deploy_until) {
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
        CHECK_FALSE(FiredFrom(world.events, {1}));
    }
    for (int tick = 0; tick < 16 && !FiredFrom(world.events, {1}); ++tick)
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    CHECK(FiredFrom(world.events, {1}));
}

TEST_CASE("combat.fire_at_the_detached_screen_ignores_the_nearer_formed_target") {
    auto created = CreateWorld(FireOrderScenario(), 41);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {2}) == Status::Ok);
    auto &screen = *FindUnit(world, {4});
    screen.skirmisher = true;
    GiveFireOrder(world, {RegimentFireMode::TargetScreen, {2}}, 1);
    CHECK(FiredFrom(world.events, {1}, screen.id));
    screen.skirmisher = false;
    for (int tick = 0; tick < 8; ++tick) {
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
        CHECK_FALSE(FiredFrom(world.events, {1}));
    }
    CHECK(AssessRegimentFireDirective(world, {1}) == RegimentFireStatus::NoTarget);
}

TEST_CASE("combat.a_directed_formed_file_cannot_fire_through_a_blocker_missed_by_the_section_center") {
    auto scenario = test::Duel(5);
    scenario.rules.regiment_tactics = scenario.rules.linear_infantry = true;
    for (auto &unit : scenario.units) {
        if (unit.regiment != RegimentId{1})
            continue;
        unit.archer = true;
        unit.ranged_weapon = RangedWeapon::Musket;
        unit.weapon = {1.f, 80.f, 20, 1, 200.f};
        unit.ammunition = 5;
    }
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    auto &friendly = *FindRegiment(world, {1});
    friendly.manual_fire_control = true;
    friendly.fire_directive = {RegimentFireMode::TargetRegiment, {2}};
    const auto &outer = *FindUnit(world, {1});
    const auto &center = *FindUnit(world, {3});
    REQUIRE(std::abs(outer.pose.position.y - center.pose.position.y) > 1.f);
    const auto position = outer.pose.position;
    world.scenario.obstacles.push_back({position.x + .1f, position.y - .2f,
                                        position.x + .2f, position.y + .2f, true});
    std::vector<BattleEvent> launches;
    BuildCombatEvents(world, launches);
    CHECK(FiredFrom(launches, center.id));
    CHECK_FALSE(FiredFrom(launches, outer.id));
}

TEST_CASE("combat.fire_designation_turns_on_the_assigned_post_without_approaching_the_target") {
    auto scenario = FireOrderScenario();
    scenario.regiments[2].pose.position = {-9.f, 37.f, 0.f};
    scenario.units.back().pose = scenario.regiments[2].pose;
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {2}) == Status::Ok);
    auto &friendly = *FindRegiment(world, {1});
    const auto position = friendly.pose.position;
    GiveFireOrder(world, {RegimentFireMode::TargetRegiment, {3}}, 1);
    bool fired = FiredFrom(world.events, {1}, {5});
    for (int tick = 0; tick < 100 && !fired; ++tick) {
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
        fired = FiredFrom(world.events, {1}, {5});
        REQUIRE(friendly.pose.position == position);
    }
    CHECK(fired);
    CHECK(friendly.pose.yaw > .55f);
}

TEST_CASE("combat.fire_instructions_require_a_local_signal_to_the_receiving_regiment") {
    auto scenario = FireOrderScenario();
    scenario.rules.local_player_signals = true;
    scenario.officers[0].lead_dist = 2.f;
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {2}) == Status::Ok);
    FindUnit(world, {2})->pose.position = {-40.f, 0.f, 0.f};
    GiveFireOrder(world, {RegimentFireMode::Cease}, 1);
    CHECK_FALSE(FindRegiment(world, {1})->manual_fire_control);
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::CommandRejected && event.regiment == RegimentId{1} &&
               event.reason == LocalSignalRejectionReason(LocalSignalStatus::OutOfRange);
    }));
}

TEST_CASE("combat.fire_status_distinguishes_range_from_friendly_obstruction") {
    auto created = CreateWorld(FireOrderScenario(), 41);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {2}) == Status::Ok);
    auto &shooter = *FindUnit(world, {1});
    auto &officer = *FindUnit(world, {2});
    const auto &enemy = *FindUnit(world, {5});
    officer.pose.position = (shooter.pose.position + enemy.pose.position) * .5f;

    SUBCASE("the assigned enemy is too far even though another regiment is in range") {
        shooter.weapon.range = 22.f;
        GiveFireOrder(world, {RegimentFireMode::TargetRegiment, {3}}, 1);
        CHECK(AssessRegimentFireDirective(world, {1}) == RegimentFireStatus::OutOfRange);
    }
    SUBCASE("a friendly officer crosses the lane to the assigned enemy") {
        GiveFireOrder(world, {RegimentFireMode::TargetRegiment, {3}}, 1);
        CHECK(AssessRegimentFireDirective(world, {1}) == RegimentFireStatus::FriendlyObstruction);
    }
    CHECK_FALSE(FiredFrom(world.events, {1}));
}
