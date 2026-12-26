#include "TestSupport.h"
#include "../src/Fortress.h"
#include "JsonBindings.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/Magic.h"
#include "battle/Officers.h"
#include "battle/MarchMission.h"
#include "battle/Snapshot.h"
#include "doctest.h"

using namespace battle;

namespace {
MarchFortress InstallFortress(Scenario &scenario) {
    MarchFortress fort{{10.f, 0.f, 0.f}, 10.f, 12.f, .8f, 4.8f};
    scenario.fortress = fort;
    const auto walls = MarchFortressWalls(fort);
    scenario.obstacles.assign(walls.begin(), walls.end());
    return fort;
}

Scenario Siege() {
    auto scenario = test::Duel(4);
    auto &wall = scenario.regiments[0];
    wall.wall_detachment = true;
    wall.pose = {{0.f, 0.f, 4.8f}, Pi};
    scenario.regiments[1].pose = {{-13.f, 5.f, 0.f}, 0.f};
    scenario.regiments[1].speed = 0.f;
    InstallFortress(scenario);
    for (size_t i = 0; i < scenario.units.size(); ++i) {
        auto &unit = scenario.units[i];
        unit.pose = i < 4 ? Pose{{0.f, float(i) - 1.5f, 4.8f}, Pi} : scenario.regiments[1].pose;
        unit.health = 100.f;
        if (i < 3) {
            unit.archer = true;
            unit.ranged_weapon = RangedWeapon::Bow;
            unit.weapon.range = 12.f;
            unit.ammunition = 5;
        }
    }
    return scenario;
}
}

TEST_CASE("fortress.wall detachment shoots beyond ordinary bow range while keeping every post") {
    auto scenario = Siege();
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    auto result = CreateWorld(scenario, 123);
    REQUIRE(result);
    auto &world = result.value;
    FlatNavigationService nav;
    bool fired = false;
    for (int tick = 0; tick < 40; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events)
            fired |= event.kind == EventKind::AttackLaunched && event.projectile &&
                     event.source.value < 4 && event.target.value > 4;
    }
    CHECK(fired);
    for (size_t i = 0; i < 4; ++i)
        CHECK(world.units[i].pose == scenario.units[i].pose);
    CHECK(Restore(Capture(world)));
}

TEST_CASE("fortress.reinforcement transfers a compatible survivor and preserves the snapshot") {
    auto scenario = Siege();
    scenario.rules.regiment_tactics = true;
    scenario.rules.close_ranged_casualty_gaps = true;
    RegimentSpec reserve;
    reserve.id = {3};
    reserve.pose = {{6.f, 0.f, 0.f}, Pi};
    reserve.speed = 0.f;
    scenario.regiments.push_back(reserve);
    auto archer = scenario.units.front();
    archer.id = {9};
    archer.regiment = reserve.id;
    archer.pose = reserve.pose;
    scenario.units.push_back(archer);
    auto sword = scenario.units[3];
    sword.id = {10};
    sword.regiment = reserve.id;
    sword.pose = reserve.pose;
    scenario.units.push_back(sword);
    auto result = CreateWorld(scenario, 321);
    REQUIRE(result);
    auto &world = result.value;
    world.attacks.push_back({{world.next_event_id++}, {5}, {1}, world.tick, 200.f, true, 200.f, true});
    CommitCombatEvents(world, {});
    REQUIRE_FALSE(world.units[0].alive);
    auto &incoming = world.units[8];
    incoming.health = 60.f;
    incoming.ammunition_remaining = 2;
    incoming.ready_tick = 100;
    FlatNavigationService nav;
    CommandEnvelope reinforce{0, 1, {
        .kind = CommandKind::ReinforceWall,
        .regiment = reserve.id
    }};
    auto outside = world;
    outside.units[8].pose.position = {-1.5f, 0.f, 0.f};
    REQUIRE(Step(outside, std::span(&reinforce, 1), {}, nav));
    CHECK(outside.units[8].regiment == reserve.id);
    CHECK(outside.regiments[0].units.size() == 3);
    CHECK(std::ranges::any_of(outside.events, [](const auto &event) {
        return event.kind == EventKind::CommandRejected;
    }));

    auto exhausted = world;
    exhausted.units[8].ammunition_remaining = 0;
    REQUIRE(Step(exhausted, std::span(&reinforce, 1), {}, nav));
    REQUIRE(exhausted.units[8].regiment == RegimentId{1});
    bool supplied_shot = false;
    for (unsigned tick = 0; tick < 110; ++tick) {
        REQUIRE(Step(exhausted, {}, {}, nav));
        supplied_shot |= std::ranges::any_of(exhausted.events, [](const auto &event) {
            return event.kind == EventKind::AttackLaunched && event.projectile && event.source == UnitId{9};
        });
    }
    CHECK_FALSE(supplied_shot);
    CHECK(exhausted.units[8].ammunition_remaining == 0);

    REQUIRE(Step(world, std::span(&reinforce, 1), {}, nav));
    CHECK(incoming.regiment == RegimentId{1});
    CHECK(incoming.pose == scenario.units[0].pose);
    CHECK(incoming.health == 60.f);
    CHECK(incoming.ammunition_remaining == 2);
    CHECK(incoming.ready_tick == 100);
    CHECK(world.units[9].regiment == reserve.id);
    CHECK(world.regiments[0].units.size() == 4);
    CHECK(world.regiments[2].initial_count == 1);
    CHECK(GetStats(world).living_units == 9);
    CHECK(std::ranges::any_of(world.events, [&](const auto &event) {
        return event.kind == EventKind::OrderChanged && event.regiment == reserve.id && event.amount == 1.f;
    }));
    auto saved = nlohmann::json(Capture(world)).get<Snapshot>();
    const auto restored = Restore(saved);
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
    reinforce.tick = world.tick;
    reinforce.sequence = 2;
    REQUIRE(Step(world, std::span(&reinforce, 1), {}, nav));
    CHECK(world.regiments[2].initial_count == 1);
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::CommandRejected;
    }));
}

TEST_CASE("fortress.roof bowmen draw supplied arrows, while wall bows, ground bows and ballistas spend stock") {
    const auto fire = [](bool detached, float elevation, BattlePlatform platform, bool supplied) {
        auto scenario = test::Duel();
        const auto fort = InstallFortress(scenario);
        auto &regiment = scenario.regiments.front();
        regiment.wall_detachment = detached;
        const float y = elevation > fort.walk_height ? fort.half_height : 0.f;
        regiment.pose = {{detached ? 0.f : -4.f, y, elevation}, Pi};
        scenario.regiments[1].pose = {{-13.f, y, 0.f}, 0.f};
        auto &shooter = scenario.units.front();
        shooter.platform = platform;
        shooter.archer = true;
        shooter.ranged_weapon = platform == BattlePlatform::None ? RangedWeapon::Bow : RangedWeapon::None;
        shooter.ammunition = 2;
        shooter.weapon.range = 18.f;
        shooter.weapon.cooldown_ticks = 8;
        for (size_t i = 0; i < scenario.regiments.size(); ++i) {
            scenario.regiments[i].speed = 0.f;
            scenario.units[i].pose = scenario.regiments[i].pose;
            scenario.units[i].health = 100.f;
            scenario.units[i].speed = 0.f;
        }
        auto result = CreateWorld(scenario, 321);
        REQUIRE(result);
        auto &world = result.value;
        auto &fire_post = world.regiments.front();
        fire_post.manual_fire_control = true;
        fire_post.fire_directive = {RegimentFireMode::TargetRegiment, RegimentId{2}};
        FlatNavigationService nav;
        unsigned launches = 0;
        for (unsigned tick = 0; tick < 145; ++tick) {
            REQUIRE(Step(world, {}, {}, nav));
            launches += unsigned(std::ranges::count_if(world.events, [](const auto &event) {
                return event.kind == EventKind::AttackLaunched && event.projectile && event.source == UnitId{1};
            }));
        }
        if (supplied) {
            CHECK(launches > 2);
            CHECK(world.units.front().ammunition_remaining == 2);
            world.units.front().ammunition_remaining = 0;
            world.units.front().ready_tick = world.tick;
            CHECK(AssessRegimentFireDirective(world, RegimentId{1}) == RegimentFireStatus::Ready);
            CHECK_FALSE(SampleFireSector(world, fire_post).empty());
        } else {
            CHECK(launches == 2);
            CHECK(world.units.front().ammunition_remaining == 0);
            CHECK(AssessRegimentFireDirective(world, RegimentId{1}) == RegimentFireStatus::NoAmmunition);
        }
    };
    fire(true, 4.8f, BattlePlatform::None, false);
    fire(true, 7.58f, BattlePlatform::None, true);
    fire(false, 0.f, BattlePlatform::None, false);
    fire(true, 7.58f, BattlePlatform::Ballista, false);
}

TEST_CASE("fortress.attackers on both sides can target the deck but cannot shoot into the courtyard") {
    auto scenario = test::Duel(3);
    InstallFortress(scenario);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    auto &wall = scenario.regiments[0];
    wall.wall_detachment = true;
    wall.pose.position = {0.f, 3.f, 4.8f};
    scenario.regiments[1].pose = {{-10.f, 0.f, 0.f}, 0.f};
    scenario.regiments[1].speed = 0.f;
    auto east = scenario.regiments[1];
    east.id = {4};
    east.pose = {{30.f, 0.f, 0.f}, Pi};
    const RegimentId courtyard{3};
    auto grounded = wall;
    grounded.id = courtyard;
    grounded.wall_detachment = false;
    grounded.pose.position = {10.f, 0.f, 0.f};
    grounded.speed = 0.f;
    scenario.regiments.push_back(grounded);
    scenario.regiments.push_back(east);
    scenario.units[0].pose = {{0.f, 3.f, 4.8f}, Pi};
    scenario.units[1].pose = {{20.f, 3.f, 4.8f}, 0.f};
    scenario.units[2].regiment = courtyard;
    scenario.units[2].pose = grounded.pose;
    scenario.units[3].pose = {{-10.f, 0.f, 0.f}, 0.f};
    scenario.units[4].regiment = east.id;
    scenario.units[4].pose = east.pose;
    scenario.units.pop_back();
    for (auto &unit : scenario.units) {
        unit.health = 100.f;
        if (unit.regiment != RegimentId{2} && unit.regiment != east.id)
            continue;
        unit.archer = true;
        unit.ranged_weapon = RangedWeapon::Bow;
        unit.weapon.range = 40.f;
    }

    auto result = CreateWorld(scenario, 321);
    REQUIRE(result);
    auto &world = result.value;
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    for (const auto &event : world.events)
        if (event.kind == EventKind::AttackLaunched && event.projectile)
            CHECK(event.target != UnitId{3});
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.projectile &&
               event.source == UnitId{4} && event.target == UnitId{1};
    }));
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.projectile &&
               event.source == UnitId{5} && event.target == UnitId{2};
    }));
    CHECK_FALSE(FortressHasLineOfFire(*scenario.fortress, {-10.f, 0.f, 0.f}, {10.f, 0.f, 0.f}));
    CHECK_FALSE(FortressHasLineOfFire(*scenario.fortress, {30.f, 0.f, 0.f}, {10.f, 0.f, 0.f}));
}

TEST_CASE("fortress.five catapult stones open only the ordered wall segment") {
    auto scenario = Siege();
    const Obstacle section{-.8f, 4.f, .8f, 10.f, false};
    scenario.obstacles[2] = {-.8f, -11.2f, .8f, 4.f, false};
    scenario.obstacles.push_back(section);
    scenario.obstacles.push_back({-.8f, 10.f, .8f, 11.2f, false});
    scenario.siege_segments = {{section, SiegeSegmentKind::Wall}};
    scenario.units[0].pose.position.y = 6.f;
    auto &catapult = scenario.units[4];
    catapult.pose = {{-13.f, 7.f, 0.f}, 0.f};
    catapult.platform = BattlePlatform::Catapult;
    catapult.archer = true;
    catapult.weapon.range = 30.f;
    catapult.ammunition = 12;
    scenario.regiments[1].pose = catapult.pose;
    scenario.units.resize(5);
    auto marchers = scenario.regiments[1];
    marchers.id = {3};
    marchers.formation.columns = 1;
    marchers.formation.spacing_m = 1.f;
    marchers.pose.position = {-5.f, 7.f, 0.f};
    marchers.speed = 3.f;
    scenario.regiments.push_back(marchers);
    UnitSpec infantry;
    infantry.id = {6};
    infantry.regiment = marchers.id;
    infantry.pose = marchers.pose;
    infantry.speed = 3.f;
    infantry.health = 100.f;
    scenario.units.push_back(infantry);
    auto created = CreateWorld(scenario, 6);
    REQUIRE(created);
    auto &world = created.value;
    const auto navigation = [&] {
        return GridNavigationService(world.scenario.obstacles, .5f, 121, 81, {-25.f, -20.f, 0.f});
    };
    const Pose outside{{-5.f, 7.f, 0.f}, 0.f};
    const Pose inside{{5.f, 7.f, 0.f}, 0.f};
    CHECK_FALSE(navigation().CanTraverse(outside, inside, {1.f, 1.f}));
    CHECK_FALSE(FortressAllowsShot(world, outside.position, inside.position));
    const CommandEnvelope order{0, 1, {.kind = CommandKind::OrderSiegeAttack,
                                     .regiment = RegimentId{2}, .siege_segment = 1}};
    REQUIRE(Step(world, std::span(&order, 1), {}, navigation()));
    REQUIRE(std::ranges::any_of(world.attacks, [](const auto &attack) { return attack.siege_segment == 1; }));
    const auto midflight = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    REQUIRE(midflight);
    CHECK(StateHash(midflight.value) == StateHash(world));
    unsigned wall_hits = 0;
    unsigned wall_misses = 0;
    for (unsigned i = 0; i < 950 && SiegeSegmentIntact(world, 1); ++i) {
        REQUIRE(Step(world, {}, {}, navigation()));
        for (const auto &event : world.events) {
            wall_hits += event.kind == EventKind::SiegeDamaged && event.siege_segment == 1;
            wall_misses += event.kind == EventKind::Miss && event.siege_segment == 1;
        }
        if (wall_hits < 5)
            CHECK_FALSE(navigation().CanTraverse(outside, inside, {1.f, 1.f}));
    }
    CHECK(wall_hits == 5);
    CHECK(wall_misses > 0);
    CHECK_FALSE(FindUnit(world, {1})->alive);
    CHECK(FindUnit(world, {2})->alive);
    CHECK(navigation().CanTraverse(outside, inside, {1.f, 1.f}));
    CHECK(FortressAllowsShot(world, outside.position, inside.position));
    CHECK_FALSE(navigation().CanTraverse({{-5.f, 1.f, 0.f}, 0.f}, {{5.f, 1.f, 0.f}, 0.f},
                                         {1.f, 1.f}));
    CHECK(FindUnit(world, {5})->ammunition_remaining == 12 - (wall_hits + wall_misses));
    const auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));

    const auto open_nav = navigation();
    for (unsigned tick = 0; tick < 120; ++tick)
        REQUIRE(Step(world, {}, {}, open_nav));
    CHECK(FindUnit(world, infantry.id)->pose.position.x > 2.f);
}

TEST_CASE("fortress.player catapult switches between masonry and enemy targets") {
    auto scenario = Siege();
    scenario.units.resize(5);
    scenario.siege_segments = {{{-.8f, 4.f, .8f, 10.f, false}, SiegeSegmentKind::Wall}};
    auto &catapult = scenario.units[4];
    catapult.platform = BattlePlatform::Catapult;
    catapult.archer = true;
    catapult.weapon.range = 30.f;
    catapult.ammunition = 12;
    scenario.regiments[0].pose = {{-13.f, -11.f, 0.f}, 0.f};
    scenario.regiments[0].wall_detachment = false;
    scenario.regiments[0].speed = 0.f;
    for (size_t i = 0; i < 4; ++i) {
        scenario.units[i].pose = scenario.regiments[0].pose;
        scenario.units[i].speed = 0.f;
    }
    UnitSpec officer;
    officer.id = {6};
    officer.regiment = {2};
    officer.pose = catapult.pose;
    scenario.units.push_back(officer);
    scenario.officers.push_back({{1}, officer.id, 2});
    scenario.rules.local_player_signals = true;
    auto created = CreateWorld(scenario, 6);
    for (const auto &diagnostic : created.diagnostics)
        MESSAGE(diagnostic.source, ": ", diagnostic.message);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, officer.id) == Status::Ok);
    FlatNavigationService nav;
    Command masonry;
    masonry.kind = CommandKind::OrderSiegeAttack;
    masonry.unit = officer.id;
    masonry.regiment = {2};
    masonry.siege_segment = 1;
    Command enemies = masonry;
    enemies.kind = CommandKind::SetRegimentFireDirective;
    enemies.fire_directive = {RegimentFireMode::TargetRegiment, {1}};
    CHECK(AssessRegimentSiegeTarget(world, {2}, 1) == RegimentFireStatus::Ready);
    const CommandEnvelope bombard{world.tick, 1, masonry};
    REQUIRE(Step(world, std::span(&bombard, 1), {}, nav));
    REQUIRE(FindRegiment(world, {2})->siege_target == 1);
    CHECK(AssessRegimentSiegeTarget(world, {2}, 1) == RegimentFireStatus::Waiting);
    const CommandEnvelope switch_to_enemy{world.tick, 2, enemies};
    REQUIRE(Step(world, std::span(&switch_to_enemy, 1), {}, nav));
    CHECK(FindRegiment(world, {2})->siege_target == 0);
    CHECK(FindRegiment(world, {2})->fire_directive.target == RegimentId{1});
    bool fired_at_enemy = false;
    const Tick reload_deadline = world.tick + 180;
    while (world.tick < reload_deadline && !fired_at_enemy) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events) {
            if (event.kind != EventKind::AttackLaunched || event.source != UnitId{5})
                continue;
            CHECK(event.siege_segment == 0);
            fired_at_enemy |= bool(event.target);
        }
    }
    CHECK(fired_at_enemy);
    const CommandEnvelope switch_to_wall{world.tick, 3, masonry};
    REQUIRE(Step(world, std::span(&switch_to_wall, 1), {}, nav));
    CHECK(FindRegiment(world, {2})->siege_target == 1);
    CHECK(FindRegiment(world, {2})->fire_directive.mode == RegimentFireMode::AtWill);
    Command clear = enemies;
    clear.fire_directive = {RegimentFireMode::ClearTarget};
    const CommandEnvelope clear_target{world.tick, 4, clear};
    REQUIRE(Step(world, std::span(&clear_target, 1), {}, nav));
    CHECK(FindRegiment(world, {2})->siege_target == 0);
}

TEST_CASE("fortress.legion infantry shields against a defended wall only under AI control") {
    auto scenario = Siege();
    scenario.siege_segments = {{{-.8f, -7.f, .8f, 10.f, false}, SiegeSegmentKind::Wall}};
    auto &foot = scenario.regiments[1];
    foot.siege_testudo = true;
    foot.formation.columns = 4;
    foot.pose.position = {-13.f, 3.f, 0.f};
    scenario.units.resize(4);
    for (unsigned i = 0; i < 8; ++i) {
        UnitSpec legionary;
        legionary.id = {5 + i};
        legionary.regiment = foot.id;
        legionary.pose = foot.pose;
        legionary.health = 100.f;
        scenario.units.push_back(legionary);
    }
    auto expected = FormationShape::Rectangle;
    bool player_commands = false;
    SUBCASE("legion under missile fire") { expected = FormationShape::Testudo; }
    SUBCASE("untrained infantry") { foot.siege_testudo = false; }
    SUBCASE("a distant wall") { foot.pose.position.x = -30.f; }
    SUBCASE("no missile defenders") {
        for (size_t i = 0; i < 4; ++i) {
            scenario.units[i].archer = false;
            scenario.units[i].ranged_weapon = RangedWeapon::None;
            scenario.units[i].ammunition = 0;
        }
    }
    SUBCASE("a human commands the regiment") {
        scenario.officers.push_back({{1}, {5}, 2});
        player_commands = true;
    }
    auto created = CreateWorld(scenario, 6);
    for (const auto &diagnostic : created.diagnostics)
        MESSAGE(diagnostic.source, ": ", diagnostic.message);
    REQUIRE(created);
    auto &world = created.value;
    if (player_commands)
        REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindRegiment(world, {2})->formation.shape == expected);
}

TEST_CASE("fortress.ground bows deploy staggered without changing the wall garrison") {
    auto scenario = Siege();
    scenario.rules.regiment_tactics = scenario.rules.controlled_arrow_aim = true;
    scenario.siege_segments = {{{-.8f, -7.f, .8f, 10.f, false}, SiegeSegmentKind::Wall}};
    auto &archers = scenario.regiments[1];
    archers.formation = {2, 1.f, .25f};
    archers.loose_skirmish = true;
    archers.pose.position = {-11.f, 2.f, 0.f};
    for (size_t i = 4; i < scenario.units.size(); ++i) {
        auto &unit = scenario.units[i];
        unit.pose = archers.pose;
        unit.archer = true;
        unit.ranged_weapon = RangedWeapon::Bow;
        unit.weapon.range = 24.f;
        unit.ammunition = 20;
    }
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    FlatNavigationService nav;
    bool first_rank_shot = false, rear_rank_shot = false;
    for (unsigned tick = 0; tick < 100; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events) {
            if (event.kind != EventKind::AttackLaunched || !event.projectile || event.source.value < 5 ||
                !event.target)
                continue;
            const auto *shooter = FindUnit(world, event.source);
            first_rank_shot |= shooter->slot_index < archers.formation.columns;
            rear_rank_shot |= shooter->slot_index >= archers.formation.columns;
        }
    }
    const auto *deployed = FindRegiment(world, archers.id);
    CHECK(deployed->formation.shape == FormationShape::OpenOrder);
    CHECK(first_rank_shot);
    CHECK(rear_rank_shot);
    CHECK(SiegeSegmentIntact(world, 1));
    for (size_t i = 0; i < 4; ++i)
        CHECK(world.units[i].pose == scenario.units[i].pose);
    CHECK(Restore(Capture(world)));
}

TEST_CASE("fortress.courtyard bow reserve opens its ranks behind an intact gate") {
    auto scenario = Siege();
    scenario.rules.regiment_tactics = true;
    scenario.siege_segments = {{{-.8f, -2.f, .8f, 2.f, false}, SiegeSegmentKind::Gate}};
    RegimentSpec reserve;
    reserve.id = {3};
    reserve.formation = {2, 1.f, .25f};
    reserve.pose = {{6.f, 0.f, 0.f}, Pi};
    reserve.loose_skirmish = true;
    scenario.regiments.push_back(reserve);
    for (unsigned i = 0; i < 4; ++i) {
        auto archer = scenario.units.front();
        archer.id = {9 + i};
        archer.regiment = reserve.id;
        archer.pose = reserve.pose;
        scenario.units.push_back(archer);
    }

    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    FlatNavigationService nav;
    for (unsigned tick = 0; tick < 40; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    const auto *deployed = FindRegiment(world, reserve.id);
    CHECK(deployed->formation.shape == FormationShape::OpenOrder);
    for (const auto id : deployed->units)
        CHECK(FindUnit(world, id)->pose.position.x > 0.f);
    CHECK(SiegeSegmentIntact(world, 1));
    for (size_t i = 0; i < 4; ++i)
        CHECK(world.units[i].pose == scenario.units[i].pose);
}

TEST_CASE("fortress.autonomous catapults leave a wall section assigned to a ladder intact") {
    bool explicit_target = false;
    SUBCASE("automatic targeting changes to an unassigned section") {}
    SUBCASE("a specific order still fires on the named section") { explicit_target = true; }
    auto scenario = Siege();
    const Obstacle near{-.8f, 4.f, .8f, 10.f, false};
    const Obstacle far{-.8f, -8.f, .8f, -2.f, false};
    scenario.siege_segments = {{near, SiegeSegmentKind::Wall}, {far, SiegeSegmentKind::Wall}};
    auto &catapult = scenario.units[4];
    catapult.pose = {{-13.f, 7.f, 0.f}, 0.f};
    catapult.platform = BattlePlatform::Catapult;
    catapult.archer = true;
    catapult.weapon.range = 30.f;
    catapult.ammunition = 12;
    scenario.regiments[1].pose = catapult.pose;
    scenario.units.resize(5);
    auto created = CreateWorld(scenario, 6);
    REQUIRE(created);
    auto &world = created.value;
    auto &ladder = world.siege_equipment.emplace_back();
    ladder.kind = SiegeEquipmentKind::Ladder;
    ladder.phase = SiegeEquipmentPhase::Raising;
    ladder.siege_segment = 1;
    if (explicit_target)
        FindRegiment(world, {2})->siege_target = 1;
    std::vector<BattleEvent> events;
    BuildCombatEvents(world, events);
    const auto shot = std::ranges::find_if(events, [](const BattleEvent &event) {
        return event.kind == EventKind::AttackLaunched && event.source == UnitId{5};
    });
    REQUIRE(shot != events.end());
    CHECK(shot->siege_segment == (explicit_target ? 1u : 2u));
}

TEST_CASE("fortress.a possessed officer climbs internal stairs and the next tower roof") {
    MarchField field;
    SUBCASE("default field") {}
    SUBCASE("full Daykan field") { field = {360, 260}; }
    auto scenario = test::Duel(1);
    const auto fort = MarchFortressLayout(field, MarchTerrain::EasternDaykan);
    scenario.fortress = fort;
    const auto walls = MarchFortressWalls(fort);
    scenario.obstacles.assign(walls.begin(), walls.end());
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.units.front().pose = {fort.ladder_feet[1], 0.f};
    scenario.regiments.front().pose = scenario.units.front().pose;
    const UnitId officer = scenario.units.front().id;
    auto created = CreateWorld(scenario, 18);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, officer) == Status::Ok);

    const auto traverse = [&](bool up, Vec3 landing) {
        const auto destination = FortressLadderDestination(world, officer, up);
        REQUIRE(destination);
        CHECK(*destination == landing);
        CHECK(ApplyControlCommand(world, {.kind = CommandKind::UseFortressLadder, .unit = officer,
                                          .pose = {*destination, 0.f}}) == Status::Ok);
        CHECK(FindUnit(world, officer)->pose.position == landing);
    };
    auto *controlled = FindUnit(world, officer);
    controlled->troop = UnitTroop::Mounted;
    CHECK_FALSE(FortressLadderDestination(world, officer, true));
    controlled->troop = scenario.units.front().troop;
    traverse(true, fort.ladder_tops[1]);
    const Vec3 at = controlled->pose.position;
    controlled->desired_velocity = {0.f, 1.f, 0.f};
    AdvanceControlled(world, .1f);
    CHECK(controlled->pose.position.y > at.y);
    CHECK(controlled->pose.position.z == at.z);
    CHECK_FALSE(FortressDeckMeleePath(world, at, at - Vec3{2.f * fort.half_width, 0.f, 0.f}));

    const auto [low, high] = FortressRoofLadders(fort)[7];
    for (int step = 0; step < 300 && controlled->pose.position.y < low.y - .1f; ++step) {
        controlled->desired_velocity = {0.f, 1.f, 0.f};
        AdvanceControlled(world, .1f);
    }
    REQUIRE(Distance(controlled->pose.position, low) < .15f);
    traverse(true, high);
    controlled->desired_velocity = {-.5f, 0.f, 0.f};
    AdvanceControlled(world, .1f);
    CHECK(controlled->pose.position.x < high.x);
    CHECK(controlled->pose.position.z == high.z);
    traverse(false, low);
}

TEST_CASE("fortress.a possessed attacker uses the nearest emplaced ladder") {
    auto scenario = test::Duel(1);
    auto fort = MarchFortressLayout({}, MarchTerrain::EasternDaykan);
    fort.defending_team = 1 - scenario.regiments.front().team;
    scenario.fortress = fort;
    const auto walls = MarchFortressWalls(fort);
    scenario.obstacles.assign(walls.begin(), walls.end());
    scenario.siege_segments = MarchFortressSegments(fort);
    const Vec3 exterior_top = fort.ladder_tops[1] + Vec3{0.f, 2.f, 0.f};
    const Vec3 foot{exterior_top.x + SiegeExteriorLadderRunM, exterior_top.y, fort.center.z};
    scenario.units.front().pose = {foot, Pi};
    scenario.regiments.front().pose = scenario.units.front().pose;
    const UnitId officer = scenario.units.front().id;
    auto created = CreateWorld(scenario, 18);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, officer) == Status::Ok);
    auto &ladder = world.siege_equipment.emplace_back();
    ladder.kind = SiegeEquipmentKind::Ladder;
    ladder.pose = {foot, Pi};
    ladder.siege_segment = SiegeSegmentAt(world, exterior_top);
    REQUIRE(ladder.siege_segment != 0);
    ladder.phase = SiegeEquipmentPhase::Raising;
    CHECK_FALSE(FortressLadderDestination(world, officer, true));

    ladder.phase = SiegeEquipmentPhase::Emplaced;
    const auto up = FortressLadderDestination(world, officer, true);
    REQUIRE(up);
    CHECK(Distance(*up, exterior_top) < .001f);
    REQUIRE(ApplyControlCommand(world, {.kind = CommandKind::UseFortressLadder, .unit = officer,
                                        .pose = {*up, Pi}}) == Status::Ok);
    ladder.phase = SiegeEquipmentPhase::Raising;
    REQUIRE(FortressLadderDestination(world, officer, false) == fort.ladder_feet[1]);
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    REQUIRE(FortressLadderDestination(world, officer, false) == foot);
    REQUIRE(ApplyControlCommand(world, {.kind = CommandKind::UseFortressLadder, .unit = officer,
                                        .pose = {foot, Pi}}) == Status::Ok);
    world.siege_segments[ladder.siege_segment - 1].remaining_hits = 0;
    CHECK_FALSE(FortressLadderDestination(world, officer, true));
}

TEST_CASE("fortress.a climbed officer can strike on an intact deck, but not from below it") {
    auto scenario = Siege();
    scenario.rules.local_melee = true;
    scenario.siege_segments.push_back({scenario.obstacles[2], SiegeSegmentKind::Wall});
    scenario.units.resize(1);
    auto &defender = scenario.units.front();
    defender.pose = {{0.f, 6.f, 4.8f}, Pi * .5f};
    defender.archer = false;
    defender.ranged_weapon = RangedWeapon::None;
    defender.ammunition = 0;
    defender.weapon.range = 1.5f;
    scenario.regiments[0].pose = defender.pose;
    UnitSpec officer;
    officer.id = {5};
    officer.regiment = {2};
    officer.pose = {{0.f, 6.8f, 4.8f}, -Pi * .5f};
    officer.health = 100.f;
    officer.weapon.range = 6.f;
    scenario.regiments[1].pose = officer.pose;
    scenario.regiments[1].formation.columns = 1;
    scenario.officers.push_back({{1}, officer.id, 2});
    scenario.units.push_back(officer);
    FlatNavigationService nav;
    const auto execute = [&](Scenario input) {
        auto result = CreateWorld(input, 321);
        REQUIRE(result);
        auto &world = result.value;
        REQUIRE(AcquireControl(world, officer.id) == Status::Ok);
        const CommandEnvelope strike{0, 1, {.kind = CommandKind::AttackControlledUnit,
                                            .unit = officer.id, .target = UnitId{1}}};
        REQUIRE(Step(world, std::span(&strike, 1), {}, nav));
        bool hit = false;
        for (unsigned i = 0; i < 12; ++i) {
            REQUIRE(Step(world, {}, {}, nav));
            hit |= std::ranges::any_of(world.events, [&](const auto &event) {
                return event.kind == EventKind::Hit && event.source == officer.id && event.target == UnitId{1};
            });
        }
        return hit;
    };
    CHECK(execute(scenario));
    scenario.units.back().pose.position.z = 0.f;
    scenario.regiments[1].pose.position.z = 0.f;
    CHECK_FALSE(execute(scenario));
}

TEST_CASE("fortress.autonomous attackers keep a firing battery back and send infantry through a gap in turn") {
    auto scenario = test::Duel();
    InstallFortress(scenario);
    const auto west = scenario.obstacles[2];
    const Obstacle gate{west.min_x, -2.5f, west.max_x, 2.5f, false};
    scenario.obstacles.erase(scenario.obstacles.begin() + 2);
    scenario.obstacles.push_back({west.min_x, west.min_y, west.max_x, gate.min_y, false});
    scenario.obstacles.push_back(gate);
    scenario.obstacles.push_back({west.min_x, gate.max_y, west.max_x, west.max_y, false});
    scenario.siege_segments.push_back({gate, SiegeSegmentKind::Gate});
    scenario.regiments[0].pose = {{14.f, 8.f, 0.f}, Pi};
    scenario.regiments[0].speed = 0.f;
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.units[0].speed = 0.f;
    scenario.units[0].health = 100.f;
    scenario.regiments[1].pose = {{-21.f, -5.f, 0.f}, 0.f};
    scenario.regiments[1].speed = 3.f;
    scenario.units[1].pose = scenario.regiments[1].pose;
    scenario.units[1].platform = BattlePlatform::Catapult;
    scenario.units[1].archer = true;
    scenario.units[1].weapon.range = 40.f;
    for (unsigned i = 0; i < 2; ++i) {
        RegimentSpec foot = scenario.regiments[1];
        foot.id = {3 + i};
        foot.pose.position = {-14.f, i ? 5.f : -1.f, 0.f};
        foot.formation.columns = 4;
        foot.formation.spacing_m = 1.3f;
        scenario.regiments.push_back(foot);
        for (unsigned soldier = 0; soldier < 6; ++soldier) {
            UnitSpec man;
            man.id = {3 + i * 6 + soldier};
            man.regiment = foot.id;
            man.pose = foot.pose;
            man.speed = 3.f;
            man.health = 100.f;
            scenario.units.push_back(man);
        }
    }
    UnitSpec officer;
    officer.id = {100};
    officer.pose.position = {-25.f, 13.f, 0.f};
    officer.independent_team = 1;
    scenario.units.push_back(officer);
    scenario.officers.push_back({{1}, officer.id, 1});

    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    REQUIRE(AcquireControl(world, officer.id) == Status::Ok);
    for (const auto id : {RegimentId{2}, RegimentId{3}, RegimentId{4}}) {
        Order advance;
        advance.recipient = id;
        advance.type = OrderType::MoveTo;
        advance.point = {-3.f, 0.f, 0.f};
        advance.priority = 60;
        REQUIRE(SubmitOrder(world, advance) == Status::Ok);
    }

    unsigned stone_launches = 0;
    unsigned breaches = 0;
    bool both_crossed = false;
    float battery_forward = -100.f;
    float infantry_forward = -100.f;
    for (unsigned tick = 0; tick < 950; ++tick) {
        const GridNavigationService nav(world.scenario.obstacles, .8f, 90, 60, {-40.f, -24.f, 0.f});
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events) {
            stone_launches += event.kind == EventKind::AttackLaunched && event.siege_segment == 1;
            breaches += event.kind == EventKind::SiegeBreached;
        }
        if (!breaches) {
            battery_forward = std::max(battery_forward, FindRegiment(world, {2})->pose.position.x);
            infantry_forward = std::max({infantry_forward, FindRegiment(world, {3})->pose.position.x,
                                        FindRegiment(world, {4})->pose.position.x});
        }
        both_crossed = FindRegiment(world, {3})->pose.position.x > 3.f &&
                       FindRegiment(world, {4})->pose.position.x > 3.f;
        if (both_crossed)
            break;
    }
    CHECK(battery_forward <= -15.f);
    CHECK(infantry_forward <= -8.f);
    CHECK(stone_launches >= 5);
    CHECK(breaches == 1);
    CHECK(both_crossed);
}

TEST_CASE("fortress.infantry files through a narrow gate in both directions") {
    bool player_egress = false;
    bool cancel = false;
    bool tactical = false;
    bool voice = false;
    bool follow = false;
    bool resume = false;
    SUBCASE("autonomous ingress") {}
    SUBCASE("ordered egress") { player_egress = true; }
    SUBCASE("replacement order stops the passage") { player_egress = cancel = true; }
    SUBCASE("first personal order waits for an autonomous crossing") { player_egress = tactical = true; }
    SUBCASE("replacement waits for a voice movement crossing") { player_egress = tactical = voice = true; }
    SUBCASE("follow waits for an autonomous crossing") { player_egress = tactical = follow = true; }
    SUBCASE("resume waits for an active voice movement crossing") { player_egress = tactical = voice = resume = true; }
    auto scenario = test::Duel(24);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.tactical_command = scenario.rules.local_player_signals = tactical;
    scenario.units.erase(scenario.units.begin(), scenario.units.begin() + 23);
    InstallFortress(scenario);
    const auto west = scenario.obstacles[2];
    const Obstacle gate{-2.93f, -1.46f, 2.93f, 1.46f, false};
    scenario.obstacles.erase(scenario.obstacles.begin() + 2);
    scenario.obstacles.push_back({gate.min_x, west.min_y, gate.max_x, gate.min_y, false});
    scenario.obstacles.push_back(gate);
    scenario.obstacles.push_back({gate.min_x, gate.max_y, gate.max_x, west.max_y, false});
    scenario.siege_segments.push_back({gate, SiegeSegmentKind::Gate});
    scenario.regiments[0].pose = {{0.f, 0.f, 4.8f}, Pi};
    scenario.regiments[0].wall_detachment = true;
    scenario.regiments[0].speed = 0.f;
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.units[0].speed = 0.f;
    for (unsigned index = 0; index < 2; ++index) {
        auto defender = scenario.units.front();
        defender.id = {101 + index};
        defender.pose.position.y = index ? .66f : -.66f;
        scenario.units.push_back(defender);
    }
    scenario.regiments[1].team = player_egress ? 0 : 1;
    scenario.regiments[1].pose = {{player_egress ? 10.f : -12.f, 4.f, 0.f}, player_egress ? Pi : 0.f};
    scenario.regiments[1].formation = {.columns = 6, .spacing_m = 1.7f, .body_radius_m = .45f};
    for (auto &unit : std::span(scenario.units).subspan(1, 24)) {
        unit.pose = scenario.regiments[1].pose;
        unit.speed = 3.f;
    }
    // Independent attacker opens the gate, so the marching regiment can be a defender.
    UnitSpec sapper;
    sapper.id = {100};
    sapper.independent_team = 1;
    sapper.pose.position = {-28.f, 15.f, 0.f};
    scenario.units.push_back(sapper);
    scenario.officers.push_back({{1}, sapper.id, 1});
    const UnitId crossing_officer{48};
    if (tactical)
        scenario.officers.push_back({{2}, crossing_officer, 2});
    auto created = CreateWorld(scenario, 460);
    REQUIRE(created);
    auto &world = created.value;
    const Pose opposite_side{{player_egress ? -14.f : 10.f, -3.f, 0.f}, player_egress ? Pi : 0.f};
    CHECK(FindFortressTransitRoute(world, *FindRegiment(world, {2}), opposite_side).status == Status::NoPath);
    REQUIRE(DamageSiegeSegment(world, 1, sapper.id, SiegeGateHits));
    CHECK(FindFortressTransitRoute(world, *FindRegiment(world, {2}), opposite_side).status == Status::Ok);
    if (player_egress) {
        Order advance;
        advance.recipient = {2};
        advance.type = OrderType::MoveTo;
        advance.point = {-14.f, -3.f, 0.f};
        advance.priority = PlayerOrderPriority;
        advance.player_direct = !tactical;
        REQUIRE(SubmitOrder(world, advance) == Status::Ok);
    }
    const GridNavigationService nav(world.scenario.obstacles, .8f, 120, 70, {-40.f, -28.f, 0.f});
    const auto all_crossed = [&] {
        return std::ranges::all_of(std::span(world.units).subspan(1, 24), [&](const UnitState &unit) {
            return (tactical && unit.id == crossing_officer) ||
                (unit.alive && (player_egress ? unit.pose.position.x < -4.f : unit.pose.position.x > 4.f));
        });
    };
    const auto assembled = [&] {
        const auto &regiment = *FindRegiment(world, {2});
        return !regiment.fortress_transit &&
            (player_egress ? regiment.pose.position.x < -4.f : regiment.pose.position.x > 4.f);
    };
    bool restored_midpassage = false;
    for (unsigned tick = 0; tick < 1600 && !assembled(); ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        if (!restored_midpassage && std::ranges::any_of(std::span(world.units).subspan(1, 24),
                [](const UnitState &unit) { return std::abs(unit.pose.position.x) < 1.f; })) {
            REQUIRE(FindRegiment(world, {2})->fortress_transit);
            const auto saved = nlohmann::json(Capture(world)).get<Snapshot>();
            auto restored = Restore(saved);
            REQUIRE(restored);
            CHECK(StateHash(restored.value) == StateHash(world));
            world = std::move(restored.value);
            restored_midpassage = true;
            if (tactical) {
                const CommandEnvelope acquire{world.tick, 1, {
                    .kind = CommandKind::AcquireControl, .unit = crossing_officer}};
                REQUIRE(Step(world, {&acquire, 1}, {}, nav));
                auto &regiment = *FindRegiment(world, {2});
                REQUIRE(regiment.fortress_transit);
                REQUIRE(regiment.order);
                const auto crossing = regiment.order->id;
                if (voice) {
                    const command::IssueRevision revision{acquire.tick, acquire.sequence};
                    regiment.order->issuer = {2};
                    regiment.order->player_direct = true;
                    regiment.order->player_revision = revision;
                    regiment.officer_order = {.action = OfficerOrderAction::Advance, .issuer = crossing_officer,
                        .movement_order = crossing, .started_tick = world.tick, .active_until = world.tick + 55};
                    regiment.officer_order.ready_ticks[size_t(OfficerOrderAction::Advance) - 1] = world.tick + 200;
                    regiment.order->expiry_tick = regiment.officer_order.active_until;
                    regiment.personal_order = PersonalOrder{revision, crossing_officer, crossing,
                        PersonalCompletion::Arrive, PersonalOrderEnd::None, regiment.order->point};
                }
                Command hold;
                hold.kind = follow ? CommandKind::SetRegimentFollowing :
                    resume ? CommandKind::ResumeRegimentInitiative : CommandKind::IssueOrder;
                hold.unit = crossing_officer;
                hold.regiment = regiment.id;
                hold.follow_enabled = follow;
                hold.order = {.issuer = {2}, .recipient = {2}, .type = OrderType::HoldLine,
                    .priority = PlayerOrderPriority, .point = opposite_side.position};
                const CommandEnvelope replacement{world.tick, 2, hold};
                REQUIRE(Step(world, {&replacement, 1}, {}, nav));
                REQUIRE(regiment.fortress_transit);
                CHECK(regiment.fortress_transit->order == crossing);
                REQUIRE(regiment.order);
                CHECK(regiment.order->id == crossing);
                if (follow || resume) {
                    CHECK_FALSE(regiment.following_officer);
                    CHECK(regiment.order->status == OrderStatus::Active);
                    if (resume)
                        CHECK(regiment.officer_order.action == OfficerOrderAction::Advance);
                    const auto saved_waiting = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
                    CHECK_MESSAGE(saved_waiting, (saved_waiting.diagnostics.empty()
                        ? "" : saved_waiting.diagnostics.front().message));
                } else {
                    CHECK(std::ranges::any_of(world.pending_orders, [&](const auto &order) {
                        return order.recipient == regiment.id && order.type == OrderType::HoldLine;
                    }));
                }
                for (unsigned wait = 0; wait < 1600 && regiment.fortress_transit; ++wait)
                    REQUIRE(Step(world, {}, {}, nav));
                CHECK_FALSE(regiment.fortress_transit);
                CHECK(all_crossed());
                if (follow || resume) {
                    REQUIRE(Step(world, {}, {}, nav));
                    if (follow)
                        CHECK(regiment.following_officer == crossing_officer);
                    else
                        CHECK_FALSE(HasPersonalOrder(regiment));
                    return;
                }
                for (unsigned wait = 0; wait < 20 && regiment.order->id == crossing; ++wait)
                    REQUIRE(Step(world, {}, {}, nav));
                CHECK(regiment.order->type == OrderType::HoldLine);
                CHECK(regiment.order->id != crossing);
                return;
            }
            if (cancel) {
                Order hold;
                hold.recipient = {2};
                hold.type = OrderType::HoldLine;
                hold.priority = PlayerOrderPriority;
                hold.player_direct = true;
                REQUIRE(SubmitOrder(world, hold) == Status::Ok);
                for (unsigned wait = 0; wait < 80; ++wait)
                    REQUIRE(Step(world, {}, {}, nav));
                const auto &regiment = *FindRegiment(world, {2});
                REQUIRE(regiment.order);
                CHECK(regiment.order->type == OrderType::HoldLine);
                CHECK_FALSE(regiment.fortress_transit);
                CHECK_FALSE(all_crossed());
                CHECK(Restore(nlohmann::json(Capture(world)).get<Snapshot>()));
                return;
            }
        }
    }
    CHECK(restored_midpassage);
    CAPTURE(player_egress);
    CAPTURE(std::ranges::count_if(std::span(world.units).subspan(1, 24), [&](const UnitState &unit) {
        return player_egress ? unit.pose.position.x < -4.f : unit.pose.position.x > 4.f;
    }));
    CHECK(all_crossed());
    CHECK(assembled());
    CHECK(FindRegiment(world, {2})->units.size() == 24);
}

TEST_CASE("fortress.autonomous companies can use separate breaches at the same time") {
    auto southern_breach = SiegeSegmentKind::Wall;
    SUBCASE("two collapsed walls") {}
    SUBCASE("a gate and a collapsed wall") { southern_breach = SiegeSegmentKind::Gate; }
    auto scenario = test::Duel(12);
    InstallFortress(scenario);
    const auto west = scenario.obstacles[2];
    scenario.obstacles.erase(scenario.obstacles.begin() + 2);
    const Obstacle south{west.min_x, -8.f, west.max_x, -5.f, false};
    const Obstacle north{west.min_x, 5.f, west.max_x, 8.f, false};
    scenario.siege_segments = {{south, southern_breach}, {north, SiegeSegmentKind::Wall}};
    scenario.obstacles.push_back({west.min_x, west.min_y, west.max_x, south.min_y, false});
    scenario.obstacles.push_back({west.min_x, south.max_y, west.max_x, north.min_y, false});
    scenario.obstacles.push_back({west.min_x, north.max_y, west.max_x, west.max_y, false});
    for (auto &regiment : scenario.regiments) {
        regiment.team = 1;
        regiment.formation.columns = 4;
        regiment.pose = {{-13.f, regiment.id.value == 1 ? -6.5f : 6.5f, 0.f}, 0.f};
    }
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    UnitSpec defender;
    defender.id = {100};
    defender.independent_team = 0;
    defender.pose.position = {30.f, 18.f, 0.f};
    defender.speed = 0.f;
    scenario.units.push_back(defender);
    scenario.officers.push_back({{1}, defender.id, 1});
    auto created = CreateWorld(scenario, 460);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    REQUIRE(DamageSiegeSegment(world, 1, {1}, southern_breach == SiegeSegmentKind::Gate ? SiegeGateHits : SiegeWallHits));
    REQUIRE(DamageSiegeSegment(world, 2, {1}, SiegeWallHits));
    const GridNavigationService nav(world.scenario.obstacles, .8f, 100, 70, {-40.f, -28.f, 0.f});
    bool simultaneous = false;
    for (unsigned tick = 0; tick < 180 && !simultaneous; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        simultaneous = std::ranges::any_of(std::span(world.units).first(12), [](const auto &unit) {
            return std::abs(unit.pose.position.x) < .8f && unit.pose.position.y < -5.f;
        }) && std::ranges::any_of(std::span(world.units).subspan(12, 12), [](const auto &unit) {
            return std::abs(unit.pose.position.x) < .8f && unit.pose.position.y > 5.f;
        });
    }
    CHECK(simultaneous);
}

TEST_CASE("fortress.a screened company lines up for an open gate despite another breach") {
    auto scenario = test::Duel(12);
    InstallFortress(scenario);
    const auto west = scenario.obstacles[2];
    const auto east = scenario.obstacles[3];
    const Obstacle gate{west.min_x, -1.5f, west.max_x, 1.5f, false};
    scenario.obstacles.erase(scenario.obstacles.begin() + 2);
    scenario.obstacles.push_back({west.min_x, west.min_y, west.max_x, gate.min_y, false});
    scenario.obstacles.push_back(gate);
    scenario.obstacles.push_back({west.min_x, gate.max_y, west.max_x, west.max_y, false});
    scenario.obstacles.push_back({-6.f, -3.4f, -4.f, -1.6f, false, TerrainFeature::Barrier});
    scenario.siege_segments = {{gate, SiegeSegmentKind::Gate}, {east, SiegeSegmentKind::Wall}};
    auto &attackers = scenario.regiments.front();
    attackers.team = 1;
    attackers.formation.columns = 4;
    attackers.pose = {{-13.f, -6.f, 0.f}, 0.f};
    auto &defenders = scenario.regiments.back();
    defenders.team = 0;
    defenders.pose.position = {30.f, 10.f, 0.f};
    defenders.speed = 0.f;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        if (unit.regiment == defenders.id)
            unit.speed = 0.f;
    }

    auto created = CreateWorld(scenario, 460);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    REQUIRE(DamageSiegeSegment(world, 1, {1}, SiegeGateHits));
    REQUIRE(DamageSiegeSegment(world, 2, {1}, SiegeWallHits));
    const GridNavigationService nav(world.scenario.obstacles, .8f, 100, 70, {-40.f, -28.f, 0.f});
    bool entered = false;
    for (unsigned tick = 0; tick < 650 && !entered; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        entered = std::ranges::any_of(FindRegiment(world, attackers.id)->units, [&](UnitId id) {
            const auto point = FindUnit(world, id)->pose.position;
            return point.x > gate.max_x + 2.f && point.x < 10.f && std::abs(point.y) < 3.f;
        });
    }
    const auto &company = *FindRegiment(world, attackers.id);
    CAPTURE(company.pose.position.x);
    CAPTURE(company.pose.position.y);
    REQUIRE(company.order);
    CAPTURE(company.order->point.x);
    CAPTURE(company.order->point.y);
    CAPTURE(int(company.order->status));
    CHECK(entered);
}

TEST_CASE("fortress.a distant wall assault cannot reserve an open gate ahead of a nearby company") {
    auto scenario = test::Duel();
    constexpr MarchField field{200, 122};
    constexpr auto terrain = MarchTerrain::Palaepaphos;
    scenario.fortress = MarchFortressLayout(field, terrain);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(terrain, field);
    const auto &fort = *scenario.fortress;
    const float west = fort.center.x - fort.half_width;
    for (auto &regiment : scenario.regiments) {
        regiment.team = 1;
        const float distance = regiment.id == RegimentId{1} ? 9.f : 30.f;
        regiment.pose = {{west - distance, fort.gate_y_offset, 0.f}, 0.f};
        scenario.units[regiment.id.value - 1].pose = regiment.pose;
    }
    UnitSpec defender;
    defender.id = {3};
    defender.pose.position = {90.f, -50.f, 0.f};
    defender.speed = 0.f;
    scenario.units.push_back(defender);
    scenario.officers.push_back({{1}, defender.id, 1});
    auto created = CreateWorld(scenario, 460);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.tick = 2;
    const auto gate = FortressGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), {1}, SiegeGateHits));
    REQUIRE(DamageSiegeSegment(world, gate, {1}, SiegeGateHits));
    REQUIRE(DamageSiegeSegment(world, 7, {1}, SiegeWallHits));
    const GridNavigationService nav(world.scenario.obstacles, 1.f, 201, 123, {-100.f, -61.f, 0.f});
    RegimentId first{};
    while (world.tick < 22 && !first) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &regiment : world.regiments)
            if (regiment.fortress_transit && regiment.fortress_transit->segment == gate)
                first = regiment.id;
    }
    CHECK(first == RegimentId{1});
}

TEST_CASE("fortress.a missile company finds a firing post when terrain blocks its staging lane") {
    auto scenario = Siege();
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.siege_segments.push_back({scenario.obstacles[2], SiegeSegmentKind::Gate});
    scenario.obstacles.push_back({-10.6f, -4.f, -9.4f, 4.f, false, TerrainFeature::River});
    auto &attackers = scenario.regiments[1];
    attackers.pose = {{-32.f, 0.f, 0.f}, 0.f};
    attackers.speed = 3.f;
    for (auto &unit : scenario.units) {
        if (unit.regiment == attackers.id) {
            unit.archer = true;
            unit.pose = attackers.pose;
            unit.ranged_weapon = RangedWeapon::Bow;
            unit.weapon.range = 21.f;
            unit.ammunition = 6;
        }
    }

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    const GridNavigationService nav(world.scenario.obstacles, .8f, 100, 70, {-40.f, -28.f, 0.f});
    bool fired = false;
    for (unsigned tick = 0; tick < 220 && !fired; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        fired = std::ranges::any_of(world.events, [&](const auto &event) {
            const auto *source = FindUnit(world, event.source);
            return event.kind == EventKind::AttackLaunched && event.projectile &&
                   source && source->regiment == attackers.id && event.target;
        });
    }
    CHECK(FindRegiment(world, attackers.id)->pose.position.x > -23.f);
    CHECK(fired);
}

TEST_CASE("fortress.Palaepaphos stages four assault ladders across distinct approaches") {
    auto terrain = MarchTerrain::Palaepaphos;
    MarchField field{200, 122};
    SUBCASE("stock Palaepaphos") {}
    SUBCASE("narrower Palaepaphos") { field = {100, 76}; }
    SUBCASE("antique fortress keeps one ladder") { terrain = MarchTerrain::AntiqueFortress; }
    auto scenario = test::Duel(6);
    scenario.fortress = MarchFortressLayout(field, terrain);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(terrain, field);
    scenario.field_bounds = TerrainFieldBounds{field.HalfWidth(), field.HalfHeight()};
    const auto &fort = *scenario.fortress;
    const float west = fort.center.x - fort.half_width;
    scenario.regiments[0].pose.position = fort.center;
    scenario.regiments[1].pose.position = {west - .36f * field.HalfWidth(), 4.5f, 0.f};
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    const auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    const auto &world = created.value;
    REQUIRE(world.siege_equipment.size() == (terrain == MarchTerrain::Palaepaphos ? 6 : 2));
    CHECK(world.siege_equipment[0].kind == SiegeEquipmentKind::Ladder);
    CHECK(world.siege_equipment[1].kind == SiegeEquipmentKind::Ram);
    if (terrain == MarchTerrain::Palaepaphos) {
        const auto &ladder = world.siege_equipment[2];
        CHECK(ladder.kind == SiegeEquipmentKind::Ladder);
        CHECK(ladder.phase == SiegeEquipmentPhase::Parked);
        CHECK(ladder.pose.position.x < west - fort.wall_half_thickness);
        CHECK(ladder.pose.position.y > fort.gate_y_offset + 8.f);
        CHECK(std::abs(ladder.pose.position.x) < field.HalfWidth());
        CHECK(std::abs(ladder.pose.position.y) < field.HalfHeight());
        CHECK(world.siege_equipment[3].kind == SiegeEquipmentKind::Ladder);
        CHECK(world.siege_equipment[3].pose.position.y < fort.center.y - .5f * fort.half_height);
        CHECK(world.siege_equipment[4].kind == SiegeEquipmentKind::Ladder);
        CHECK(world.siege_equipment[4].pose.position.y < fort.center.y - fort.half_height);
        CHECK(IsPalaepaphosLightRam(world, world.siege_equipment[5]));
    }
    const auto reloaded = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    REQUIRE(reloaded);
    CHECK(StateHash(reloaded.value) == StateHash(world));
}

TEST_CASE("fortress.sustained allied blockage is cleared from a destroyed gate") {
    bool active_transit = false;
    bool ordinary_gate = false;
    bool own_file = false;
    bool magically_stopped = false;
    bool protected_blocker = false;
    bool nearby_enemy = false;
    SUBCASE("a company cannot start its passage") {}
    SUBCASE("a company stops during its passage") { active_transit = true; }
    SUBCASE("a stalled company lead has a file waiting behind it") { active_transit = own_file = true; }
    SUBCASE("a time-suspended file is marked without moving its lead") {
        active_transit = own_file = magically_stopped = true;
    }
    SUBCASE("an ordinary gate is also watched during transit") { active_transit = ordinary_gate = true; }
    SUBCASE("a player-controlled blocker keeps their position") {
        active_transit = protected_blocker = true;
    }
    SUBCASE("a blocker next to an enemy keeps their position") {
        active_transit = nearby_enemy = true;
    }
    constexpr MarchField field{360, 260};
    constexpr auto terrain = MarchTerrain::EasternDaykan;
    auto scenario = test::Duel();
    scenario.fortress = MarchFortressLayout(field, terrain);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(terrain, field);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    if (ordinary_gate) {
        InstallFortress(scenario);
        const auto west = scenario.obstacles[2];
        const Obstacle gate{west.min_x, -1.48f, west.max_x, 1.48f, false};
        scenario.obstacles[2].max_y = gate.min_y;
        scenario.obstacles.push_back({west.min_x, gate.max_y, west.max_x, west.max_y, false});
        scenario.obstacles.push_back(gate);
        scenario.siege_segments = {{gate, SiegeSegmentKind::Gate}};
    }
    const Vec3 door = ordinary_gate ? Vec3{} : Vec3{-50.f, -20.f, 0.f};
    auto &defenders = scenario.regiments.front();
    defenders.pose.position = nearby_enemy ? Vec3{-48.8f, -20.f, 0.f} : Vec3{90.f, -50.f, 0.f};
    defenders.speed = 0.f;
    auto &attackers = scenario.regiments.back();
    attackers.pose = {door - Vec3{7.f, 0.f, 0.f}, 0.f};
    attackers.formation.body_radius_m = .72f;
    scenario.units[0].pose = defenders.pose;
    scenario.units[0].speed = 0.f;
    scenario.units[0].weapon.damage = 0.f;
    scenario.units[1].pose = attackers.pose;
    RegimentSpec halted;
    halted.id = {3};
    halted.team = 1;
    halted.pose.position = {-80.f, -34.f, 0.f};
    halted.speed = 0.f;
    if (!own_file)
        scenario.regiments.push_back(halted);
    UnitSpec blocker;
    blocker.id = {3};
    blocker.regiment = own_file ? RegimentId{2} : halted.id;
    blocker.pose.position = own_file ? door + Vec3{-3.75f, .9f, 0.f} : door;
    blocker.speed = 0.f;
    blocker.weapon.damage = 0.f;
    scenario.units.push_back(blocker);
    if (magically_stopped) {
        OfficerSpec caster{{1}, {1}, 1};
        caster.magic_school = MagicSchool::Time;
        caster.time_mana_crystals = 30;
        scenario.officers.push_back(caster);
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    const auto gate = ordinary_gate ? FortressGateSegment(world) : FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, gate, {2}, SiegeGateHits));
    auto &company = *FindRegiment(world, {2});
    if (active_transit) {
        const auto destination = door + Vec3{8.f, 0.f, 0.f};
        company.order = Order{.id = {world.next_order_id++}, .recipient = company.id,
                              .type = OrderType::MoveTo, .priority = SiegeAssaultPriority,
                              .point = destination, .status = OrderStatus::Active};
        company.fortress_transit = FortressTransit{.segment = gate, .order = company.order->id,
            .entry = door - Vec3{4.f, 0.f, 0.f}, .exit = door + Vec3{4.f, 0.f, 0.f},
            .destination = {destination, 0.f}, .best_remaining_m = 100.f};
    }
    if (protected_blocker)
        REQUIRE(AcquireControl(world, blocker.id) == Status::Ok);
    if (magically_stopped)
        world.magic_effects.push_back({.caster = {1}, .spell = SpellKind::BookTimeStasis, .expires_tick = 500,
                                      .location = door, .time_length_m = 20.f, .time_width_m = 8.f});
    const auto waiting_pose = FindUnit(world, {2})->pose;
    const GridNavigationService nav(world.scenario.obstacles, .8f, 151, 151, {-100.f, -60.f, 0.f});
    for (unsigned tick = 0; tick < 25; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindUnit(world, blocker.id)->pose == blocker.pose);
    if (magically_stopped)
        REQUIRE(IsTimeSuspended(world, company.id));
    if (!active_transit)
        CHECK_FALSE(company.fortress_transit);
    std::optional<World> replay;
    if (active_transit && !protected_blocker && !nearby_enemy && !own_file) {
        REQUIRE(std::ranges::any_of(world.gate_jams, [&](const GateJam &jam) {
            return jam.segment == gate && jam.unit == blocker.id && !jam.marked_tick;
        }));
        auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
        INFO((restored.diagnostics.empty() ? "" : restored.diagnostics.front().message));
        REQUIRE(restored);
        CHECK(StateHash(restored.value) == StateHash(world));
        replay = std::move(restored.value);
    }
    bool marked = false;
    bool cleared = false;
    for (unsigned tick = 25; tick < 260 && FindUnit(world, {2})->pose.position.x < door.x + 2.f; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        if (replay)
            REQUIRE(Step(*replay, {}, {}, nav));
        for (const auto &jam : world.gate_jams) {
            if (jam.segment == gate && jam.unit == blocker.id) {
                marked |= jam.marked_tick != 0;
                cleared |= jam.cleared_tick != 0;
            }
        }
    }
    if (replay)
        CHECK(StateHash(*replay) == StateHash(world));
    CAPTURE(FindUnit(world, {2})->pose.position.x);
    CAPTURE(FindUnit(world, blocker.id)->pose.position.x);
    CAPTURE(FindUnit(world, blocker.id)->pose.position.y);
    if (protected_blocker || nearby_enemy || magically_stopped) {
        CHECK(FindUnit(world, blocker.id)->pose.position == blocker.pose.position);
        CHECK(FindUnit(world, {2})->pose.position.x < door.x);
        CHECK(marked == (nearby_enemy || magically_stopped));
        CHECK_FALSE(cleared);
        if (magically_stopped) {
            CHECK(FindUnit(world, {2})->pose == waiting_pose);
            CHECK(IsTimeSuspended(world, company.id));
            CHECK(std::ranges::any_of(world.gate_jams, [&](const GateJam &jam) {
                return jam.unit == blocker.id && jam.marked_tick && IsGateJamImmobilized(world, jam);
            }));
        }
    } else {
        CHECK(marked);
        CHECK(cleared);
        CHECK(Distance(FindUnit(world, blocker.id)->pose.position, blocker.pose.position) > .5f);
        CHECK(FindUnit(world, {2})->pose.position.x >= door.x + 2.f);
    }
}

TEST_CASE("fortress.two infantry companies clear the Palaepaphos gate in turn") {
    auto scenario = test::Duel(12);
    constexpr MarchField field{200, 122};
    constexpr auto terrain = MarchTerrain::Palaepaphos;
    scenario.fortress = MarchFortressLayout(field, terrain);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(terrain, field);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.regiments[0].pose.position = {14.f, -11.f, 0.f};
    scenario.regiments[1].pose.position = {-12.f, 21.f, 0.f};
    for (auto &regiment : scenario.regiments) {
        regiment.team = 1;
        regiment.formation = {.columns = 6, .spacing_m = 1.1f, .body_radius_m = .25f};
    }
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.speed = 4.f;
    }
    // Keep an opposing army present without fire or melee deciding when a
    // company has enough survivors to test traffic through the gate.
    UnitSpec defender;
    defender.id = {100};
    defender.pose.position = {90.f, -50.f, 0.f};
    defender.independent_team = 0;
    defender.speed = 0.f;
    scenario.units.push_back(defender);
    scenario.officers.push_back({{1}, defender.id, 1});
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const auto gate_id = FortressGateSegment(world);
    REQUIRE(gate_id);
    const auto gate = scenario.siege_segments[gate_id - 1].bounds;
    world.siege_equipment.clear();
    REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), {1}, SiegeGateHits));
    REQUIRE(DamageSiegeSegment(world, gate_id, {1}, SiegeGateHits));
    const GridNavigationService navigation(world.scenario.obstacles, 1.f, 201, 123, {-100.f, -61.f, 0.f});
    std::array<unsigned, 2> deepest_ranks{};
    for (unsigned tick = 0; tick < 1600 && std::ranges::min(deepest_ranks) < 6; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        for (size_t group = 0; group < deepest_ranks.size(); ++group) {
            const auto &regiment = world.regiments[group];
            const auto deep = std::ranges::count_if(regiment.units, [&](UnitId id) {
                const auto &unit = *FindUnit(world, id);
                return unit.pose.position.x > gate.max_x + 10.f && unit.pose.position.x < 60.f &&
                    std::abs(unit.pose.position.y) < 24.f && unit.pose.position.z == 0.f;
            });
            deepest_ranks[group] = std::max(deepest_ranks[group], unsigned(deep));
        }
    }
    CHECK(deepest_ranks[0] >= 6);
    CHECK(deepest_ranks[1] >= 6);
}

TEST_CASE("fortress.AI replenishes a gate roof with a compatible courtyard reserve after the doors breach") {
    auto scenario = Siege();
    scenario.siege_segments.push_back({scenario.obstacles[2], SiegeSegmentKind::Gate});
    const float roof_height = MarchFortressGateWalkHeight(*scenario.fortress);
    scenario.regiments[0].pose.position.z = roof_height;
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{1})
            unit.pose.position.z = roof_height;
    RegimentSpec donor;
    donor.id = {3};
    donor.pose = {{6.f, 0.f, 0.f}, Pi};
    donor.speed = 0.f;
    donor.formation.columns = 1;
    scenario.regiments.push_back(donor);
    for (unsigned i = 0; i < 4; ++i) {
        auto man = scenario.units[i ? 3 : 0];
        man.id = {9 + i};
        man.regiment = donor.id;
        man.pose = donor.pose;
        scenario.units.push_back(man);
    }
    auto personal = donor;
    personal.id = {4};
    personal.pose.position.y = 5.f;
    scenario.regiments.push_back(personal);
    for (unsigned i = 0; i < 4; ++i) {
        auto man = scenario.units.front();
        man.id = {13 + i};
        man.regiment = personal.id;
        man.pose = personal.pose;
        scenario.units.push_back(man);
    }
    scenario.officers.push_back({{1}, UnitId{13}, 2});
    auto created = CreateWorld(scenario, 123);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {13}) == Status::Ok);
    REQUIRE(DamageSiegeSegment(world, 1, UnitId{5}, SiegeGateHits));
    REQUIRE(FindUnit(world, {2})->alive);
    auto &casualty = world.units[0];
    casualty.alive = false;
    casualty.health = 0.f;
    casualty.control = ControlMode::Dead;
    std::erase(world.regiments[0].units, casualty.id);
    FlatNavigationService nav;
    for (unsigned i = 0; i < 70; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindUnit(world, {9})->regiment == RegimentId{1});
    for (unsigned id = 10; id <= 12; ++id)
        CHECK(FindUnit(world, {id})->regiment == donor.id);
    CHECK(FindRegiment(world, donor.id)->initial_count == 3);
    CHECK(FindRegiment(world, personal.id)->initial_count == 4);
    CHECK(world.controlled == UnitId{13});
    CHECK(Restore(Capture(world)));
}

namespace {
Scenario CourtyardAssault(Vec3 defender_position, bool detachment) {
    auto scenario = test::Duel();
    constexpr MarchField field{120, 76};
    scenario.fortress = MarchFortressLayout(field);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(MarchTerrain::AntiqueFortress, field);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.regiments[0].pose = {defender_position, 0.f};
    scenario.regiments[0].speed = 0.f;
    scenario.regiments[0].wall_detachment = detachment;
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.units[0].speed = 0.f;
    scenario.units[0].health = 100.f;
    scenario.units[0].weapon.damage = 0.f;
    scenario.units[0].archer = detachment;
    scenario.units[0].ranged_weapon = detachment ? RangedWeapon::Bow : RangedWeapon::None;
    scenario.regiments[1].pose.position = {14.f, -5.f, 0.f};
    scenario.units[1].pose = scenario.regiments[1].pose;
    scenario.units[1].health = 100.f;
    scenario.units[1].speed = 4.f;
    scenario.units[1].weapon = {.damage = 4.f, .range = 1.5f, .base_accuracy = 1.f};
    return scenario;
}
}

TEST_CASE("fortress.courtyard infantry reaches and hits the independent army general") {
    bool player_order = false;
    SUBCASE("assault initiative") {}
    SUBCASE("direct order against the general") { player_order = true; }
    auto scenario = CourtyardAssault({23.f, -5.f, 0.f}, false);
    scenario.units[0].regiment = {};
    scenario.units[0].health = 5.f;
    scenario.officers.push_back({{1}, {1}, 1});
    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    FlatNavigationService nav;
    if (player_order) {
        Order attack;
        attack.recipient = {2};
        attack.type = OrderType::MeleeAssault;
        attack.target_unit = {1};
        attack.point = scenario.units.front().pose.position;
        attack.priority = PlayerOrderPriority;
        attack.player_direct = true;
        REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    }
    bool struck = false;
    for (unsigned tick = 0; tick < 160 && !struck; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        struck = std::ranges::any_of(world.events, [](const BattleEvent &event) {
            return event.kind == EventKind::Hit && !event.projectile &&
                event.source == UnitId{2} && event.target == UnitId{1} && event.amount > 0.f;
        });
    }
    CHECK(struck);
    CHECK(world.outcome == BattleOutcome::Running); // The only remaining defender is still alive.
    for (unsigned tick = 0; tick < 160 && world.outcome == BattleOutcome::Running; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(FindUnit(world, {1})->alive);
    CHECK(world.outcome == BattleOutcome::Victory);
    CHECK(world.winner_team == 1);
}

TEST_CASE("fortress.courtyard infantry reaches the tower before engaging a nearer ground defender") {
    auto scenario = CourtyardAssault({1.f, -20.5f, 7.58f}, true);
    auto &attacker = scenario.units[1];
    attacker.pose.position = {6.f, -5.f, 0.f};
    scenario.regiments[1].pose = attacker.pose;
    auto guard = scenario.units.front();
    guard.id = {3};
    guard.regiment = {3};
    guard.pose.position = {9.f, -5.f, 0.f};
    guard.archer = false;
    guard.ranged_weapon = RangedWeapon::None;
    scenario.units.push_back(guard);
    auto reserve = scenario.regiments.front();
    reserve.id = guard.regiment;
    reserve.wall_detachment = false;
    reserve.pose = guard.pose;
    scenario.regiments.push_back(reserve);
    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    FlatNavigationService nav;
    UnitId first_target{};
    for (unsigned tick = 0; tick < 480 && !first_target; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events)
            if (event.kind == EventKind::Hit && event.source == UnitId{2} && !event.projectile)
                first_target = event.target;
    }
    CHECK(first_target == UnitId{1});
}

TEST_CASE("fortress.courtyard infantry advances to a distant ladder when only the deck is defended") {
    auto scenario = CourtyardAssault({1.f, -20.5f, 7.58f}, true);
    auto &fort = *scenario.fortress;
    for (size_t i = 1; i < fort.ladder_feet.size(); ++i)
        fort.ladder_tops[i] = fort.ladder_feet[i];
    auto &attacker = scenario.units[1];
    attacker.pose.position = {35.f, -5.f, 0.f};
    scenario.regiments[1].pose = attacker.pose;
    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    FlatNavigationService nav;
    bool struck = false;
    for (unsigned tick = 0; tick < 580 && !struck; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        struck = std::ranges::any_of(world.events, [](const BattleEvent &event) {
            return event.kind == EventKind::Hit && event.source == UnitId{2} &&
                event.target == UnitId{1} && !event.projectile;
        });
    }
    CHECK(struck);
}

TEST_CASE("fortress.a courtyard infantry reserve secures the open gate") {
    auto scenario = CourtyardAssault({12.f, 0.f, 0.f}, false);
    scenario.regiments[0].speed = scenario.units[0].speed = 4.f;
    scenario.regiments[1].pose.position = {-20.f, 0.f, 0.f};
    scenario.units[1].pose = scenario.regiments[1].pose;
    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    const auto gate = FortressGateSegment(world);
    REQUIRE(gate);
    const auto mouth = scenario.siege_segments[gate - 1].bounds;
    REQUIRE(DamageSiegeSegment(world, gate, {2}, SiegeGateHits));
    REQUIRE(SubmitOrder(world, {.recipient = {2}, .type = OrderType::HoldLine,
        .priority = PlayerOrderPriority, .point = scenario.regiments[1].pose.position,
        .player_direct = true}) == Status::Ok);
    FlatNavigationService nav;
    for (unsigned tick = 0; tick < 180; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    const auto post = FindUnit(world, {1})->pose;
    CHECK(post.position.x >= mouth.min_x - 2.f);
    CHECK(post.position.x <= mouth.max_x);
    CHECK(post.position.y > mouth.min_y);
    CHECK(post.position.y < mouth.max_y);
    CHECK(Forward(post.yaw).x < -.99f);
}

TEST_CASE("fortress.direct courtyard assault routes around masonry toward the selected general") {
    auto scenario = CourtyardAssault({23.f, -5.f, 0.f}, false);
    scenario.units[0].regiment = {};
    scenario.officers.push_back({{1}, {1}, 1});
    auto nearer_defender = scenario.units[0];
    nearer_defender.id = {3};
    nearer_defender.regiment = {1};
    nearer_defender.pose.position = {14.f, 0.f, 0.f};
    scenario.regiments[0].pose = nearer_defender.pose;
    scenario.units.push_back(nearer_defender);
    scenario.obstacles.push_back({17.f, -8.f, 20.f, -2.f, false, TerrainFeature::Barrier});
    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    Order attack;
    attack.recipient = {2};
    attack.type = OrderType::MeleeAssault;
    attack.target_unit = {1};
    attack.point = scenario.units[0].pose.position;
    attack.priority = PlayerOrderPriority;
    attack.player_direct = true;
    REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    FlatNavigationService nav;
    bool struck = false;
    for (unsigned tick = 0; tick < 240 && !struck; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        struck = std::ranges::any_of(world.events, [](const BattleEvent &event) {
            return event.kind == EventKind::Hit && !event.projectile && event.amount > 0.f &&
                event.source == UnitId{2} && event.target == UnitId{1};
        });
    }
    CHECK(struck);
    CHECK(FindUnit(world, {3})->health == doctest::Approx(100.f));
    CHECK(FindRegiment(world, {2})->order->target_unit == UnitId{1});
}

TEST_CASE("fortress.courtyard infantry rounds a barrier and pursues the next living defender") {
    auto scenario = CourtyardAssault({23.f, -5.f, 0.f}, false);
    scenario.units[0].health = 1.f;
    auto reserve = scenario.units[0];
    reserve.id = {3};
    reserve.pose.position = {35.f, -5.f, 0.f};
    reserve.speed = 2.f;
    reserve.health = 100.f;
    auto company = scenario.regiments[0];
    company.id = reserve.regiment = {3};
    company.pose = reserve.pose;
    company.speed = 2.f;
    scenario.regiments.push_back(company);
    scenario.units.push_back(reserve);
    const Obstacle barrier{17.f, -8.f, 20.f, -2.f, false, TerrainFeature::Barrier};
    scenario.obstacles.push_back(barrier);
    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    FlatNavigationService nav;
    bool first_killed = false, reserve_struck = false;
    for (unsigned tick = 0; tick < 420 && !reserve_struck; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        const auto point = FindUnit(world, {2})->pose.position;
        const bool inside_barrier = point.x > barrier.min_x && point.x < barrier.max_x &&
            point.y > barrier.min_y && point.y < barrier.max_y;
        CHECK_FALSE(inside_barrier);
        if (!first_killed && !FindUnit(world, {1})->alive) {
            first_killed = true;
            Order move;
            move.recipient = {3};
            move.type = OrderType::MoveTo;
            move.point = {35.f, 4.f, 0.f};
            move.priority = PlayerOrderPriority;
            move.player_direct = true;
            move.created_tick = move.delivery_tick = world.tick;
            REQUIRE(SubmitOrder(world, move) == Status::Ok);
        }
        for (const auto &event : world.events) {
            if (event.kind == EventKind::Hit && !event.projectile && event.amount > 0.f &&
                event.source == UnitId{2} && event.target == UnitId{3}) {
                CHECK(first_killed);
                reserve_struck = true;
            }
        }
    }
    CHECK(first_killed);
    CHECK(reserve_struck);
    CHECK(FindUnit(world, {3})->pose.position.y > -3.f);
}

TEST_CASE("fortress.courtyard bowmen find a fight when their initial post offers no shot") {
    bool screened = false, depleted = false;
    SUBCASE("clear firing lane") {}
    SUBCASE("enemy screened by courtyard masonry") { screened = true; }
    SUBCASE("quiver emptied") { depleted = true; }
    auto scenario = CourtyardAssault({23.f, -5.f, 0.f}, false);
    auto &bowman = scenario.units[1];
    bowman.archer = true;
    bowman.ranged_weapon = RangedWeapon::Bow;
    bowman.ammunition = 10;
    bowman.weapon.range = 12.f;
    if (screened)
        scenario.obstacles.push_back({17.f, -8.f, 20.f, -2.f, true, TerrainFeature::Barrier});
    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    if (depleted)
        FindUnit(world, {2})->ammunition_remaining = 0;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    bool attacked = false;
    FlatNavigationService nav;
    for (unsigned tick = 0; tick < 280 && !attacked; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        attacked = std::ranges::any_of(world.events, [&](const BattleEvent &event) {
            return event.kind == EventKind::AttackLaunched && event.projectile != depleted &&
                event.source == UnitId{2} && event.target == UnitId{1};
        });
    }
    CHECK(attacked);
    const auto moved = Distance(FindUnit(world, {2})->pose.position, bowman.pose.position);
    if (screened || depleted)
        CHECK(moved > 3.f);
    else
        CHECK(moved < .5f);
}

TEST_CASE("fortress.courtyard infantry climbs continuously and fights the garrison on its deck") {
    Vec3 post{1.4f, -8.f, 4.8f};
    SUBCASE("wall walk") {}
    SUBCASE("wall walk with authored height rounded slightly differently") { post.z += .01f; }
    SUBCASE("corner tower") { post = {1.f, -20.5f, 7.58f}; }
    SUBCASE("gatehouse roof") { post = {1.f, 0.f, 7.75f}; }
    auto scenario = CourtyardAssault(post, true);
    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    FlatNavigationService nav;
    bool climbed = false, struck = false;
    std::optional<World> reloaded;
    for (unsigned tick = 0; tick < 480 && !struck; ++tick) {
        const float before = FindUnit(world, {2})->pose.position.z;
        REQUIRE(Step(world, {}, {}, nav));
        const float after = FindUnit(world, {2})->pose.position.z;
        CHECK(std::abs(after - before) < .3f);
        if (!reloaded && after > 1.f && after < 4.f) {
            const auto saved = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
            REQUIRE(saved);
            reloaded = saved.value;
            climbed = true;
        } else if (reloaded) {
            REQUIRE(Step(*reloaded, {}, {}, nav));
            CHECK(StateHash(*reloaded) == StateHash(world));
        }
        struck = std::ranges::any_of(world.events, [&](const BattleEvent &event) {
            return event.kind == EventKind::Hit && !event.projectile &&
                event.source == UnitId{2} && event.target == UnitId{1} && event.amount > 0.f;
        });
        if (struck)
            CHECK(std::abs(after - post.z) < .02f);
    }
    CHECK(climbed);
    CHECK(struck);
}

TEST_CASE("fortress.courtyard infantry descends from the gatehouse to fight on the wall walk") {
    auto scenario = CourtyardAssault({1.4f, -8.f, 4.8f}, true);
    scenario.units[1].pose.position = {1.4f, -1.7f, 7.75f};
    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    FlatNavigationService nav;
    bool struck = false;
    for (unsigned tick = 0; tick < 240 && !struck; ++tick) {
        const auto before = FindUnit(world, {2})->pose.position.z;
        REQUIRE(Step(world, {}, {}, nav));
        const auto after = FindUnit(world, {2})->pose.position.z;
        CHECK(after <= before + .001f);
        CHECK(std::abs(after - before) < .3f);
        struck = std::ranges::any_of(world.events, [](const BattleEvent &event) {
            return event.kind == EventKind::Hit && !event.projectile && event.amount > 0.f &&
                event.source == UnitId{2} && event.target == UnitId{1};
        });
    }
    CHECK(struck);
    CHECK(FindUnit(world, {2})->pose.position.z == doctest::Approx(4.8f));
}

TEST_CASE("fortress.player movement order recalls infantry from a courtyard ladder") {
    auto scenario = CourtyardAssault({1.4f, -9.f, 4.8f}, true);
    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    FlatNavigationService nav;
    auto &soldier = *FindUnit(world, {2});
    for (unsigned tick = 0; tick < 160 && soldier.pose.position.z < 1.f; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(soldier.pose.position.z > 0.f);
    REQUIRE(soldier.pose.position.z < 4.8f);

    Order recall;
    recall.recipient = {2};
    recall.type = OrderType::MoveTo;
    recall.point = {10.f, 3.f, 0.f};
    recall.priority = PlayerOrderPriority;
    recall.player_direct = true;
    REQUIRE(SubmitOrder(world, recall) == Status::Ok);
    for (unsigned tick = 0; tick < 220 && Distance(soldier.pose.position, recall.point) > .05f; ++tick) {
        const auto before = soldier.pose.position.z;
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(std::abs(soldier.pose.position.z - before) < .3f);
    }
    CHECK(Distance(soldier.pose.position, recall.point) <= .05f);
    CHECK(FindRegiment(world, {2})->order->priority == PlayerOrderPriority);
    CHECK(FindUnit(world, {1})->health == doctest::Approx(100.f));
}

TEST_CASE("fortress.a queued ground file clears the ladder for a recall") {
    auto scenario = CourtyardAssault({1.4f, -9.f, 4.8f}, true);
    auto &foot_regiment = scenario.regiments[1];
    foot_regiment.formation.columns = 1;
    const auto foot = scenario.fortress->ladder_feet.front();
    const auto top = scenario.fortress->ladder_tops.front();
    scenario.units[1].pose.position = foot;
    for (unsigned i = 1; i < 3; ++i) {
        auto climber = scenario.units[1];
        climber.id = {2 + i};
        climber.pose.position = foot + (top - foot) * (.16f * i);
        scenario.units.push_back(climber);
    }
    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    Order recall;
    recall.recipient = {2};
    recall.type = OrderType::MoveTo;
    recall.point = {10.f, 3.f, 0.f};
    recall.priority = PlayerOrderPriority;
    recall.player_direct = true;
    REQUIRE(SubmitOrder(world, recall) == Status::Ok);
    FlatNavigationService nav;
    for (unsigned tick = 0; tick < 240; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(Distance(FindRegiment(world, {2})->pose.position, recall.point) <= .05f);
    for (const auto id : {UnitId{2}, UnitId{3}, UnitId{4}}) {
        const auto &unit = *FindUnit(world, id);
        CHECK(unit.pose.position.z == 0.f);
        CHECK(Distance(unit.pose.position, unit.slot.position) <= .05f);
    }
}

TEST_CASE("fortress.inward files fight before their regiment finishes clearing the breach") {
    bool on_wall = false, directed = false;
    SUBCASE("courtyard command") {}
    SUBCASE("wall ladder") { on_wall = true; }
    SUBCASE("player attack order from a split regiment") { directed = true; }
    auto scenario = CourtyardAssault(on_wall ? Vec3{1.4f, -8.f, 4.8f} : Vec3{9.f, -5.f, 0.f}, on_wall);
    if (!on_wall) {
        scenario.units[0].regiment = {};
        scenario.officers.push_back({{1}, {1}, 1});
    }
    auto &foot = scenario.regiments[1];
    foot.pose.position = {-9.f, 0.f, 0.f};
    scenario.units[1].pose.position = {7.f, 0.f, 0.f};
    auto waiting = scenario.units[1];
    waiting.id = {3};
    waiting.pose = foot.pose;
    waiting.speed = 0.f;
    scenario.units.push_back(waiting);
    auto created = CreateWorld(scenario, 321);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    Order ingress;
    ingress.recipient = {2};
    ingress.type = OrderType::MoveTo;
    ingress.point = {14.f, 0.f, 0.f};
    ingress.priority = PlayerOrderPriority - 1;
    REQUIRE(SubmitOrder(world, ingress) == Status::Ok);
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    auto &regiment = *FindRegiment(world, {2});
    REQUIRE(regiment.fortress_transit);
    if (directed) {
        Order attack;
        attack.recipient = {2};
        attack.type = OrderType::MeleeAssault;
        attack.target_unit = {1};
        attack.point = scenario.units.front().pose.position;
        attack.priority = PlayerOrderPriority;
        attack.player_direct = true;
        attack.created_tick = attack.delivery_tick = world.tick;
        REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    }
    bool struck = false;
    for (unsigned tick = 0; tick < 180 && (regiment.fortress_transit || directed) && !struck; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        struck = std::ranges::any_of(world.events, [](const BattleEvent &event) {
            return event.kind == EventKind::Hit && !event.projectile && event.amount > 0.f &&
                event.source == UnitId{2} && event.target == UnitId{1};
        });
    }
    CHECK(struck);
    CHECK(bool(regiment.fortress_transit) == !directed);
    CHECK(FindUnit(world, {3})->pose.position.x < 0.f);
    if (struck && on_wall)
        CHECK(FindUnit(world, {2})->pose.position.z == doctest::Approx(4.8f));
}

namespace {
Scenario PalaepaphosFiringLane(RangedWeapon weapon, float gap) {
    auto scenario = Siege();
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    const auto fort = MarchFortressLayout({120, 100}, MarchTerrain::Palaepaphos);
    const float west = fort.center.x - fort.half_width;
    scenario.fortress = fort;
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.obstacles = MarchObstacles(MarchTerrain::Palaepaphos, {120, 100});
    scenario.units = {scenario.units[0], scenario.units[4]};
    auto &defender = scenario.units[0];
    defender.pose = {{west, -8.f, fort.walk_height}, Pi};
    defender.archer = true;
    auto &shooter = scenario.units[1];
    shooter.pose = {{west - gap, -8.f, 0.f}, 0.f};
    shooter.archer = true;
    shooter.ranged_weapon = weapon;
    shooter.weapon = weapon == RangedWeapon::Bow ? WeaponSpec{2.35f, 18.f, 23, 4, 25.f, .77f} :
                                                   WeaponSpec{3.05f, 9.f, 22, 3, 15.f, .79f};
    scenario.regiments[0].pose = defender.pose;
    scenario.regiments[1].pose = shooter.pose;
    return scenario;
}
} // namespace

TEST_CASE("fortress.Palaepaphos parapets reduce incoming arrows without stopping the volley") {
    const auto hits = [](bool on_wall_post) {
        auto scenario = PalaepaphosFiringLane(RangedWeapon::Bow, 14.f);
        scenario.regiments[0].wall_detachment = on_wall_post;
        auto result = CreateWorld(scenario, 123);
        REQUIRE(result);
        auto &world = result.value;
        world.units[0].ready_tick = 1000;
        int hits = 0;
        for (Tick tick = 0; tick < 1000; ++tick) {
            world.tick = tick;
            std::vector<BattleEvent> attacks;
            BuildCombatEvents(world, attacks);
            REQUIRE(attacks.size() == 1);
            CHECK(attacks.front().target == world.units[0].id);
            hits += attacks.front().hit;
        }
        return hits;
    };
    const int exposed_hits = hits(false);
    const int protected_hits = hits(true);
    CAPTURE(exposed_hits);
    CAPTURE(protected_hits);
    CHECK(protected_hits > 0);
    CHECK(protected_hits < exposed_hits);
}

TEST_CASE("fortress.Palaepaphos throwers within nine metres can aim at the exposed deck") {
    const auto scenario = PalaepaphosFiringLane(RangedWeapon::Javelin, 8.5f);
    auto result = CreateWorld(scenario, 123);
    REQUIRE(result);
    auto &world = result.value;
    world.units[0].ready_tick = 1000;
    std::vector<BattleEvent> attacks;
    BuildCombatEvents(world, attacks);
    REQUIRE(attacks.size() == 1);
    CHECK(attacks.front().source == world.units[1].id);
    CHECK(attacks.front().target == world.units[0].id);
}

TEST_CASE("fortress.wall deck melee has no directional attack aspect") {
    auto scenario = Siege();
    auto created = CreateWorld(scenario, 123);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {5});
    auto &defender = *FindUnit(world, {2});
    defender.pose = {{0.f, 4.f, 4.8f}, Pi};
    defender.control = ControlMode::PlayerControlled;
    attacker.pose.position = {0.f, 5.f, 4.8f};
    REQUIRE(FortressDeckMeleePath(world, attacker.pose.position, defender.pose.position));
    CHECK(ClassifyAttackAspect(world, attacker, defender) == AttackAspect::Front);
}

TEST_CASE("heroism.first_attacking_ascent_is_once_per_bay") {
    auto scenario = test::Duel(1);
    auto fort = MarchFortressLayout({}, MarchTerrain::EasternDaykan);
    fort.defending_team = 1;
    scenario.fortress = fort;
    scenario.rules.hero_era = HeroEra::LateMedieval;
    const auto walls = MarchFortressWalls(fort);
    scenario.obstacles.assign(walls.begin(), walls.end());
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.units.front().pose = {fort.ladder_feet[1], 0.f};
    scenario.regiments.front().pose = scenario.units.front().pose;
    SUBCASE("regimental officer") {}
    SUBCASE("independent commander inspires the nearest infantry") {
        auto infantry = scenario.units.front();
        infantry.id = {3};
        scenario.units.push_back(infantry);
        scenario.units.front().regiment = {};
        scenario.officers.push_back({{1}, {1}, 1});
    }
    auto created = CreateWorld(scenario, 18);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    for (bool up : {true, false, true}) {
        auto dest = FortressLadderDestination(world, {1}, up);
        REQUIRE(dest);
        REQUIRE(ApplyControlCommand(world, {.kind = CommandKind::UseFortressLadder, .unit = {1},
                                            .pose = {*dest, 0.f}}) == Status::Ok);
    }
    REQUIRE(std::ranges::count(world.events, HeroicDeed::FirstOnWall, &BattleEvent::deed) == 1);
    CHECK(world.regiments.front().hero.push_until > 80);
    const auto &deed = *std::ranges::find(world.events, HeroicDeed::FirstOnWall, &BattleEvent::deed);
    CHECK(deed.regiment == RegimentId{1});
    CHECK(deed.due_tick == world.regiments.front().hero.push_until);
}

TEST_CASE("fortress.two_lane_breach keeps concurrent formations in distinct paths through the exit") {
    bool narrow_exit = false;
    SUBCASE("two clear paths") {}
    SUBCASE("one path blocked past the masonry") { narrow_exit = true; }
    auto scenario = test::Duel();
    scenario.rules.tactical_command = true;
    scenario.rules.regiment_tactics = true;
    InstallFortress(scenario);
    const Obstacle opening{-.8f, -3.f, .8f, 3.f, false};
    const auto west = scenario.obstacles[2];
    scenario.obstacles.erase(scenario.obstacles.begin() + 2);
    scenario.obstacles.push_back({opening.min_x, west.min_y, opening.max_x, opening.min_y, false});
    scenario.obstacles.push_back(opening);
    scenario.obstacles.push_back({opening.min_x, opening.max_y, opening.max_x, west.max_y, false});
    if (narrow_exit)
        scenario.obstacles.push_back({1.18f, -3.f, 4.f, -.5f, false});
    scenario.siege_segments = {{opening, SiegeSegmentKind::Wall}};
    auto &defender = scenario.regiments.front();
    defender.pose.position = {14.f, 8.f, 0.f};
    defender.speed = 0.f;
    scenario.units.front().pose = defender.pose;
    scenario.units.front().speed = 0.f;
    auto &left = scenario.regiments.back();
    left.pose.position = {-3.f, narrow_exit ? 1.5f : -1.5f, 0.f};
    left.formation = {1, .7f, .23f};
    left.speed = 3.f;
    scenario.units.back().pose = left.pose;
    scenario.units.back().speed = 3.f;
    auto right = left;
    right.id = {3};
    right.pose.position = {-3.f, narrow_exit ? .25f : 1.5f, 0.f};
    auto follower = scenario.units.back();
    follower.id = {3};
    follower.regiment = right.id;
    follower.pose = right.pose;
    scenario.regiments.push_back(right);
    scenario.units.push_back(follower);
    auto made = CreateWorld(scenario, 8513);
    REQUIRE(made);
    auto &world = made.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    REQUIRE(DamageSiegeSegment(world, 1, {2}, SiegeWallHits));
    FlatNavigationService nav;
    for (const auto id : {RegimentId{2}, RegimentId{3}}) {
        auto &company = *FindRegiment(world, id);
        company.order = Order{.id = {world.next_order_id++}, .recipient = id, .type = OrderType::MoveTo,
            .priority = SiegeAssaultPriority, .point = {7.f, id.value == 2 && !narrow_exit ? -1.5f : 1.5f, 0.f},
            .status = OrderStatus::Active, .facing = 0.f};
        REQUIRE(UpdateFortressTransit(world, company, &nav));
    }

    bool concurrent = false;
    bool both_crossed = false;
    for (; world.tick < 230 && !both_crossed; ++world.tick) {
        AdvanceFormations(world, .05f);
        const auto first = FindUnit(world, {2})->pose.position;
        const auto second = FindUnit(world, {3})->pose.position;
        CAPTURE(world.tick);
        if (std::abs(first.x) < 1.f && std::abs(second.x) < 1.f) {
            concurrent = true;
            REQUIRE(Distance(first, second) >= .46f);
        }
        both_crossed = first.x > 3.f && second.x > 3.f;
    }
    CHECK(concurrent == !narrow_exit);
    CHECK(both_crossed);
}

TEST_CASE("fortress.assault_allocation allocates physical breach lanes before queueing relief") {
    bool narrow_exit = false;
    SUBCASE("independent paths") {}
    SUBCASE("one safe exit") { narrow_exit = true; }
    auto scenario = test::Duel();
    scenario.rules.tactical_command = true;
    scenario.rules.regiment_tactics = true;
    InstallFortress(scenario);
    const Obstacle breach{-.8f, -3.f, .8f, 3.f, false};
    const Obstacle gate{-.8f, 7.f, .8f, 8.5f, false};
    const auto west = scenario.obstacles[2];
    scenario.obstacles.erase(scenario.obstacles.begin() + 2);
    scenario.obstacles.push_back({breach.min_x, west.min_y, breach.max_x, breach.min_y, false});
    scenario.obstacles.push_back(breach);
    scenario.obstacles.push_back({breach.min_x, breach.max_y, breach.max_x, gate.min_y, false});
    scenario.obstacles.push_back(gate);
    scenario.obstacles.push_back({gate.min_x, gate.max_y, gate.max_x, west.max_y, false});
    if (narrow_exit)
        scenario.obstacles.push_back({1.18f, -3.f, 4.f, -.5f, false});
    scenario.siege_segments = {{breach, SiegeSegmentKind::Wall}, {gate, SiegeSegmentKind::Gate}};
    auto &defender = scenario.regiments.front();
    defender.pose.position = {14.f, 8.f, 0.f};
    defender.speed = 0.f;
    scenario.units.front().pose = defender.pose;
    scenario.units.front().speed = 0.f;
    auto &lead = scenario.regiments.back();
    lead.pose.position = {-3.f, narrow_exit ? 1.5f : -1.5f, 0.f};
    lead.formation = {1, .7f, .23f};
    lead.speed = 3.f;
    scenario.units.back().pose = lead.pose;
    scenario.units.back().speed = 3.f;
    const auto company = lead;
    const auto figure = scenario.units.back();
    for (unsigned id = 3; id <= 13; ++id) {
        auto reserve = company;
        reserve.id = {id};
        reserve.pose.position = id == 3 ? Vec3{-3.f, narrow_exit ? .25f : 1.5f, 0.f} :
            Vec3{-13.f - float(id), float(id - 4) - 5.f, 0.f};
        auto soldier = figure;
        soldier.id = {id};
        soldier.regiment = reserve.id;
        soldier.pose = reserve.pose;
        scenario.regiments.push_back(reserve);
        scenario.units.push_back(soldier);
    }
    auto made = CreateWorld(scenario, 8513);
    REQUIRE(made);
    auto &world = made.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    world.tick = 30;
    for (auto &regiment : world.regiments)
        if (regiment.team == 1)
            regiment.siege_assault_release = world.tick;
    auto &player = *FindRegiment(world, {4});
    player.order = Order{.id = {world.next_order_id++}, .recipient = player.id, .type = OrderType::MoveTo,
        .priority = PlayerOrderPriority, .point = {-22.f, -4.f, 0.f}, .status = OrderStatus::Active,
        .player_direct = true};
    REQUIRE(DamageSiegeSegment(world, 1, {2}, SiegeWallHits));
    FlatNavigationService nav;
    const auto assigned = [](const Order &order) {
        return order.type == OrderType::MoveTo && order.point.x > 0.f && order.priority == SiegeAssaultPriority;
    };
    const auto sources = SiegePotentialDebug(world, false);
    CHECK(std::ranges::count(sources, SiegePotentialKind::Breach, &SiegePotentialPoint::kind) ==
          (narrow_exit ? 1 : 2));
    PlanFortressAssault(world, nav);
    REQUIRE(std::ranges::count_if(world.pending_orders, assigned) == (narrow_exit ? 1 : 2));
    const auto planned = SiegePassageAssignmentsDebug(world);
    REQUIRE(planned.size() == (narrow_exit ? 1 : 2));
    CHECK(std::ranges::all_of(planned, [](const auto &lane) { return lane.pending && lane.segment == 1; }));
    if (!narrow_exit)
        CHECK(std::abs(planned[0].exit.y - planned[1].exit.y) >= .46f);
    CHECK(std::ranges::any_of(world.pending_orders, [&](const Order &order) {
        return order.recipient == RegimentId{2} && assigned(order);
    }));
    if (!narrow_exit)
        CHECK(std::ranges::any_of(world.pending_orders, [&](const Order &order) {
            return order.recipient == RegimentId{3} && assigned(order);
        }));
    CHECK(std::ranges::none_of(world.pending_orders, [&](const Order &order) {
        return order.recipient == player.id;
    }));
    PlanFortressAssault(world, nav);
    CHECK(std::ranges::count_if(world.pending_orders, assigned) == (narrow_exit ? 1 : 2));

    REQUIRE(Step(world, {}, {}, nav));
    for (const auto &lane : planned) {
        const auto *owner = FindRegiment(world, lane.regiment);
        REQUIRE(owner->fortress_transit);
        CHECK(owner->fortress_transit->entry == lane.entry);
        CHECK(owner->fortress_transit->exit == lane.exit);
    }
}

TEST_CASE("fortress.breach_queue a blocked exit leaves new orders available to files outside the breach") {
    auto scenario = test::Duel();
    scenario.rules.tactical_command = true;
    scenario.rules.regiment_tactics = true;
    InstallFortress(scenario);
    const Obstacle opening{-.8f, -.8f, .8f, .8f, false};
    const auto west = scenario.obstacles[2];
    scenario.obstacles.erase(scenario.obstacles.begin() + 2);
    scenario.obstacles.push_back({opening.min_x, west.min_y, opening.max_x, opening.min_y, false});
    scenario.obstacles.push_back(opening);
    scenario.obstacles.push_back({opening.min_x, opening.max_y, opening.max_x, west.max_y, false});
    scenario.siege_segments = {{opening, SiegeSegmentKind::Wall}};
    auto &blocker = scenario.regiments.front();
    blocker.team = 1;
    blocker.pose.position = {1.7f, 0.f, 0.f};
    blocker.speed = 0.f;
    scenario.units.front().pose = blocker.pose;
    scenario.units.front().speed = 0.f;
    auto &lead = scenario.regiments.back();
    lead.pose.position = {-2.4f, 0.f, 0.f};
    lead.formation = {1, .7f, .23f};
    lead.speed = 3.f;
    scenario.units.back().pose = lead.pose;
    scenario.units.back().speed = 3.f;
    auto follower = lead;
    follower.id = {3};
    follower.pose.position.x = -5.f;
    auto soldier = scenario.units.back();
    soldier.id = {3};
    soldier.regiment = follower.id;
    soldier.pose = follower.pose;
    scenario.regiments.push_back(follower);
    scenario.units.push_back(soldier);
    auto defender = scenario.regiments.front();
    defender.id = {4};
    defender.team = 0;
    defender.pose.position = {15.f, 8.f, 0.f};
    auto guard = scenario.units.front();
    guard.id = {4};
    guard.regiment = defender.id;
    guard.pose = defender.pose;
    scenario.regiments.push_back(defender);
    scenario.units.push_back(guard);
    auto made = CreateWorld(scenario, 8513);
    REQUIRE(made);
    auto &world = made.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    REQUIRE(DamageSiegeSegment(world, 1, {2}, SiegeWallHits));
    FlatNavigationService nav;
    for (const auto id : {RegimentId{2}, RegimentId{3}}) {
        auto &company = *FindRegiment(world, id);
        company.order = Order{.id = {world.next_order_id++}, .recipient = id, .type = OrderType::MoveTo,
            .priority = SiegeAssaultPriority, .point = {7.f, 0.f, 0.f}, .status = OrderStatus::Active, .facing = 0.f};
        REQUIRE(UpdateFortressTransit(world, company, &nav));
    }
    for (; world.tick < 65; ++world.tick)
        AdvanceFormations(world, .05f);
    const auto &head = *FindRegiment(world, {2});
    const auto &waiting = *FindRegiment(world, {3});
    REQUIRE(head.fortress_transit);
    REQUIRE(waiting.fortress_transit);
    REQUIRE(FindUnit(world, {2})->pose.position.x > 0.f);
    REQUIRE(FindUnit(world, {3})->pose.position.x < -2.f);
    REQUIRE(InUnsafeOrderTransition(world, head));

    bool leave = false;
    SUBCASE("a new personal order takes effect before entry") { leave = true; }
    SUBCASE("a stalled head releases the queued order") {}
    if (leave) {
        Order divert;
        divert.type = OrderType::MoveTo;
        divert.recipient = waiting.id;
        divert.point = {-5.f, -5.f, 0.f};
        divert.priority = PlayerOrderPriority;
        divert.player_direct = true;
        REQUIRE(SubmitOrder(world, divert) == Status::Ok);
        UpdateOfficers(world, nav);
        REQUIRE(waiting.order);
        CHECK(waiting.order->point == divert.point);
    } else {
        for (; world.tick < 350; ++world.tick)
            AdvanceFormations(world, .05f);
        REQUIRE(waiting.order);
        CHECK(waiting.order->status == OrderStatus::Failed);
        REQUIRE(head.fortress_transit);
        CHECK(world.tick - head.fortress_transit->progress_tick >= 200);
    }
    CHECK_FALSE(waiting.fortress_transit);
    CHECK(FindUnit(world, {1})->pose.position == Vec3{1.7f, 0.f, 0.f});

    FindUnit(world, {1})->pose.position.y = 3.f;
    FindRegiment(world, {1})->pose.position.y = 3.f;
    for (unsigned tick = 0; tick < 100 && head.fortress_transit; ++tick, ++world.tick)
        AdvanceFormations(world, .05f);
    CHECK_FALSE(head.fortress_transit);
}

TEST_CASE("fortress.assault_allocation keeps the selected breach when an open gate is closer") {
    auto scenario = test::Duel();
    scenario.rules.tactical_command = true;
    scenario.rules.regiment_tactics = true;
    InstallFortress(scenario);
    const Obstacle breach{-.8f, -3.f, .8f, 3.f, false};
    const Obstacle gate{-.8f, 3.5f, .8f, 5.f, false};
    const auto west = scenario.obstacles[2];
    scenario.obstacles.erase(scenario.obstacles.begin() + 2);
    scenario.obstacles.push_back({breach.min_x, west.min_y, breach.max_x, breach.min_y, false});
    scenario.obstacles.push_back(breach);
    scenario.obstacles.push_back({breach.min_x, breach.max_y, breach.max_x, gate.min_y, false});
    scenario.obstacles.push_back(gate);
    scenario.obstacles.push_back({gate.min_x, gate.max_y, gate.max_x, west.max_y, false});
    scenario.siege_segments = {{breach, SiegeSegmentKind::Wall}, {gate, SiegeSegmentKind::Gate}};
    scenario.regiments.front().pose.position = {14.f, 8.f, 0.f};
    scenario.regiments.front().speed = 0.f;
    scenario.units.front().pose = scenario.regiments.front().pose;
    scenario.units.front().speed = 0.f;
    auto &assault = scenario.regiments.back();
    assault.pose.position = {-1.24f, 4.25f, 0.f};
    assault.formation = {1, .7f, .23f};
    assault.speed = 3.f;
    scenario.units.back().pose = assault.pose;
    auto gate_company = assault;
    gate_company.id = {3};
    gate_company.pose.position.x = -12.f;
    auto gate_soldier = scenario.units.back();
    gate_soldier.id = {3};
    gate_soldier.regiment = gate_company.id;
    gate_soldier.pose = gate_company.pose;
    scenario.regiments.push_back(gate_company);
    scenario.units.push_back(gate_soldier);

    auto made = CreateWorld(scenario, 8513);
    REQUIRE(made);
    auto &world = made.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    world.tick = 20;
    auto &reserve = *FindRegiment(world, {2});
    reserve.siege_assault_release = world.tick;
    auto &occupant = *FindRegiment(world, {3});
    REQUIRE(DamageSiegeSegment(world, 1, {2}, SiegeWallHits));
    REQUIRE(DamageSiegeSegment(world, 2, {2}, SiegeGateHits));
    const auto order_id = OrderId{world.next_order_id++};
    const Pose gate_destination{{7.f, 4.25f, 0.f}, 0.f};
    occupant.order = Order{.id = order_id, .recipient = occupant.id, .type = OrderType::MoveTo,
        .priority = SiegeAssaultPriority, .point = gate_destination.position, .status = OrderStatus::Active,
        .facing = gate_destination.yaw};
    occupant.fortress_transit = FortressTransit{.segment = 2, .order = order_id, .entry = {-1.18f, 4.25f, 0.f},
        .exit = {1.18f, 4.25f, 0.f}, .destination = gate_destination, .best_remaining_m = 100.f};

    FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    const auto pending = std::ranges::find_if(world.pending_orders, [&](const Order &order) {
        return order.recipient == reserve.id && order.type == OrderType::MoveTo && order.point.x > 0.f;
    });
    REQUIRE(pending != world.pending_orders.end());
    const auto unrestricted = FindFortressTransitRoute(world, reserve, {pending->point, *pending->facing});
    REQUIRE(unrestricted.status == Status::Ok);
    REQUIRE(unrestricted.waypoints.front().position.y == doctest::Approx(4.25f));
    const auto assignment = SiegePassageAssignmentsDebug(world);
    const auto chosen = std::ranges::find(assignment, reserve.id, &SiegePassageAssignment::regiment);
    REQUIRE(chosen != assignment.end());
    CHECK(chosen->segment == 1);
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(reserve.fortress_transit);
    CHECK(reserve.fortress_transit->segment == 1);
    CHECK(reserve.fortress_transit->entry == chosen->entry);
}
