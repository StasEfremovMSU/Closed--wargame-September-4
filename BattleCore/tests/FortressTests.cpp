#include "TestSupport.h"
#include "JsonBindings.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/FortressSiege.h"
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
    world.units[0].alive = false;
    world.units[0].health = 0.f;
    world.units[0].control = ControlMode::Dead;
    std::erase(world.regiments[0].units, UnitId{1});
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
    CHECK(supplied_shot);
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

TEST_CASE("fortress.wall and roof bowmen draw supplied arrows, while ground bows and ballistas spend stock") {
    const auto fire = [](bool detached, float elevation, BattlePlatform platform) {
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
        if (detached && platform == BattlePlatform::None) {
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
    fire(true, 4.8f, BattlePlatform::None);
    fire(true, 7.58f, BattlePlatform::None);
    fire(false, 0.f, BattlePlatform::None);
    fire(true, 7.58f, BattlePlatform::Ballista);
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
