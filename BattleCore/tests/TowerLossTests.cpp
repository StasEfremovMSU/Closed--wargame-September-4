#include "TestSupport.h"
#include "JsonBindings.h"
#include "../src/RegimentDiscipline.h"
#include "battle/Combat.h"
#include "battle/FortressEquipment.h"
#include "battle/Magic.h"
#include "battle/MarchMission.h"
#include "battle/Snapshot.h"
#include "doctest.h"
#include <algorithm>

using namespace battle;

namespace {
constexpr UnitId Gun{200}, Gallery{5}, Bridge{6}, Boarder{7}, Disembarked{8};
constexpr EventId LastBolt{108};

World DockedTower(SiegeTowerBoardingPhase phase = SiegeTowerBoardingPhase::Climbing) {
    auto scenario = test::Duel(4);
    constexpr MarchField field{360, 260};
    const auto fort = MarchFortressLayout(field, MarchTerrain::EasternDaykan);
    scenario.fortress = fort;
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.obstacles = MarchObstacles(MarchTerrain::EasternDaykan, field);
    scenario.regiments[0].pose.position = {-32.f, -35.f, 0.f};
    scenario.regiments[1].pose.position = {-57.f, -35.f, 0.f};
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto post = scenario.regiments[0];
    post.id = {3};
    post.pose = {{-50.f, -45.f, 7.58f}, Pi};
    post.formation.columns = 1;
    post.wall_detachment = true;
    post.speed = 0.f;
    scenario.regiments.push_back(post);
    UnitSpec gun;
    gun.id = Gun;
    gun.regiment = post.id;
    gun.pose = post.pose;
    gun.platform = BattlePlatform::Ballista;
    gun.archer = true;
    gun.ammunition = 100;
    gun.weapon = {.damage = 10.f, .range = 90.f, .cooldown_ticks = 40,
                  .projectile_speed_mps = 35.f, .base_accuracy = 1.f};
    scenario.units.push_back(gun);
    auto created = CreateWorld(scenario, 20261210);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(world.siege_towers.empty());
    auto &tower = world.siege_towers.emplace_back();
    tower.pose = {{-55.39f, -35.f, 0.f}, 0.f};
    tower.landing = {-50.f, -35.f, 4.8f};
    tower.regiment = {2};
    tower.phase = SiegeTowerPhase::Deployed;
    tower.remaining_hits = 1;
    tower.passengers[0] = Gallery;
    tower.passengers[2] = Bridge;
    tower.boarders[1] = {Boarder, phase};
    FindUnit(world, Gallery)->pose.position = {-56.04f, -35.48f, .95f};
    FindUnit(world, Bridge)->pose.position = {-52.8f, -36.22f, 4.9f};
    FindUnit(world, Boarder)->pose.position = {-56.7f, -33.78f,
        phase == SiegeTowerBoardingPhase::Approaching ? 0.f : 2.f};
    FindUnit(world, Disembarked)->pose.position = {-49.65f, -35.f, 4.8f};
    world.tick = 315;
    world.next_event_id = LastBolt.value + 1;
    return std::move(world);
}

std::size_t Deaths(const World &world, UnitId victim) {
    return std::ranges::count_if(world.events, [victim](const auto &event) {
        return event.kind == EventKind::Died && event.target == victim;
    });
}
}

TEST_CASE("fortress.Daykan TowerLoss ordinary deaths drop occupied tower bodies") {
    auto world = DockedTower();
    auto &bridge = *FindUnit(world, Bridge);
    const auto position = bridge.pose.position;
    PendingAttack hit;
    hit.id = {107};
    hit.source = {1};
    hit.target = Bridge;
    hit.due_tick = world.tick + 1;
    hit.hit = true;
    hit.projectile = true;
    hit.damage = 100.f;
    hit.range_m = 100.f;
    world.attacks.push_back(hit);
    CommitCombatEvents(world, {});

    CHECK_FALSE(bridge.alive);
    CHECK(bridge.pose.position == Vec3{position.x, position.y, 0.f});
    CHECK(Deaths(world, Bridge) == 1);
    CHECK(std::ranges::count_if(world.events, [&](const auto &event) {
        return event.kind == EventKind::CorpseDropped && event.target == Bridge &&
            event.cause == hit.id && event.amount == doctest::Approx(position.z);
    }) == 1);
    CHECK(world.siege_towers.front().phase == SiegeTowerPhase::Deployed);
}

TEST_CASE("fortress.Daykan TowerLoss leaderless skeletons drop from tower but stay on stone deck") {
    auto world = DockedTower();
    auto &regiment = *FindRegiment(world, {2});
    regiment.requires_undead_leadership = true;
    auto &boarder = *FindUnit(world, Boarder);
    auto &landed = *FindUnit(world, Disembarked);
    boarder.raiseable_skeleton = landed.raiseable_skeleton = true;
    const auto position = boarder.pose.position;
    const auto deck = landed.pose.position;
    UpdateRegimentDiscipline(world, nullptr);

    CHECK_FALSE(boarder.alive);
    CHECK_FALSE(landed.alive);
    CHECK(boarder.pose.position == Vec3{position.x, position.y, 0.f});
    CHECK(landed.pose.position == deck);
    CHECK(Deaths(world, Boarder) == 1);
    CHECK(std::ranges::count_if(world.events, [&](const auto &event) {
        return event.kind == EventKind::CorpseDropped && event.target == Boarder &&
            event.amount == doctest::Approx(position.z);
    }) == 1);
}

TEST_CASE("fortress.Daykan TowerLoss records and credits elevated occupants as casualties") {
    auto world = DockedTower();
    auto &tower = world.siege_towers.front();
    const auto &landed = *FindUnit(world, Disembarked);
    const auto landed_position = landed.pose.position;
    REQUIRE(DamageSiegeTower(world, 1, Gun, LastBolt));
    CHECK_FALSE(DamageSiegeTower(world, 1, Gun, LastBolt));
    CHECK(tower.phase == SiegeTowerPhase::Destroyed);
    for (const auto victim : {Gallery, Bridge, Boarder}) {
        const auto &unit = *FindUnit(world, victim);
        CAPTURE(victim.value);
        CHECK_FALSE(unit.alive);
        CHECK(unit.health == 0.f);
        CHECK(unit.control == ControlMode::Dead);
        CHECK_FALSE(IsSiegeEquipmentCrew(world, victim));
        CHECK(Deaths(world, victim) == 1);
        CHECK(std::ranges::any_of(world.events, [victim](const auto &event) {
            return event.kind == EventKind::Died && event.target == victim && event.source == Gun &&
                event.cause == LastBolt && event.siege_tower == 0;
        }));
        CHECK(unit.pose.position.z == 0.f);
        CHECK(std::ranges::count_if(world.events, [victim](const auto &event) {
            return event.kind == EventKind::CorpseDropped && event.target == victim &&
                event.source == Gun && event.cause == LastBolt && event.amount > 0.f;
        }) == 1);
    }
    const auto &attackers = *FindRegiment(world, {2});
    REQUIRE(attackers.units.size() == 1);
    CHECK(attackers.units.front() == Disembarked);
    CHECK(attackers.last_damage_tick == world.tick + 1);
    CHECK(landed.alive);
    CHECK(landed.pose.position == landed_position);
    CHECK(std::ranges::count_if(world.events, [](const auto &event) {
        return event.kind == EventKind::Hit && event.siege_tower == 1 && event.amount > 0.f;
    }) == 1);
    ++world.tick;
    auto after = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    INFO((after.diagnostics.empty() ? "" : after.diagnostics.front().message));
    REQUIRE(after);
    CHECK_FALSE(FindUnit(after.value, Bridge)->alive);
    CHECK(FindUnit(after.value, Disembarked)->alive);
}

TEST_CASE("fortress.Daykan TowerLoss spares a queued ground boarder and clears its reservation") {
    auto world = DockedTower(SiegeTowerBoardingPhase::Approaching);
    const auto pose = FindUnit(world, Boarder)->pose;
    REQUIRE(IsSiegeEquipmentCrew(world, Boarder));
    REQUIRE(DamageSiegeTower(world, 1, Gun, LastBolt));
    CHECK(FindUnit(world, Boarder)->alive);
    CHECK(FindUnit(world, Boarder)->pose.position == pose.position);
    CHECK_FALSE(IsSiegeEquipmentCrew(world, Boarder));
    CHECK(Deaths(world, Boarder) == 0);
}

TEST_CASE("fortress.Daykan TowerLoss commits concurrent fatal impacts once and is replayable") {
    auto world = DockedTower();
    const auto &tower = world.siege_towers.front();
    BattleEvent bolt{LastBolt, world.tick, EventKind::AttackLaunched, Gun, {}, {3}};
    bolt.projectile = bolt.hit = true;
    bolt.due_tick = world.tick + 1;
    bolt.siege_tower = 1;
    bolt.aim_point = SiegeTowerAimPoint(tower);
    PendingAttack hit;
    hit.id = {107};
    hit.source = {1};
    hit.target = Bridge;
    hit.due_tick = world.tick + 1;
    hit.hit = true;
    hit.projectile = true;
    hit.damage = 100.f;
    hit.range_m = 100.f;
    world.attacks.push_back(hit);
    world.last_launch_id = hit.id.value;
    auto replay = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    INFO((replay.diagnostics.empty() ? "" : replay.diagnostics.front().message));
    REQUIRE(replay);
    for (auto *run : {&world, &replay.value}) {
        CommitCombatEvents(*run, std::span(&bolt, 1));
        CHECK(run->siege_towers.front().phase == SiegeTowerPhase::Destroyed);
        CHECK_FALSE(FindUnit(*run, Bridge)->alive);
        CHECK(Deaths(*run, Bridge) == 1);
        CHECK(Deaths(*run, Gallery) == 1);
        CHECK(Deaths(*run, Boarder) == 1);
        CHECK(FindUnit(*run, Disembarked)->alive);
        const auto death = std::ranges::find_if(run->events, [](const auto &event) {
            return event.kind == EventKind::Died && event.target == Bridge;
        });
        REQUIRE(death != run->events.end());
        CHECK(death->cause == hit.id);
        CHECK(std::ranges::count_if(run->events, [](const auto &event) {
            return event.kind == EventKind::CorpseDropped && event.target == Bridge && event.cause == LastBolt;
        }) == 1);
    }
    CHECK(nlohmann::json(Capture(world)) == nlohmann::json(Capture(replay.value)));
}

TEST_CASE("fortress.Daykan TowerLoss rejects malformed tower shots") {
    auto world = DockedTower();
    const auto &tower = world.siege_towers.front();
    BattleEvent bolt{LastBolt, world.tick, EventKind::AttackLaunched, Gun, {}, {3}};
    bolt.projectile = bolt.hit = true;
    bolt.due_tick = world.tick + 1;
    bolt.siege_tower = 1;
    bolt.aim_point = SiegeTowerAimPoint(tower);
    SUBCASE("ordinary unit cannot use a tower shot against a unit") {
        bolt.source = {1};
        bolt.regiment = {1};
        bolt.target = Bridge;
    }
    SUBCASE("fortress ballista cannot attach a unit target to a tower shot") {
        bolt.target = Bridge;
    }
    SUBCASE("fortress ballista cannot target a nonexistent tower") {
        bolt.siege_tower = 2;
    }
    CommitCombatEvents(world, std::span(&bolt, 1));
    CHECK(world.last_launch_id == 0);
    CHECK(world.attacks.empty());
    CHECK(world.events.empty());
    CHECK(tower.remaining_hits == 1);
    CHECK(FindUnit(world, Bridge)->alive);
}

TEST_CASE("fortress.Daykan TowerLoss is fatal even under time stasis") {
    auto world = DockedTower();
    const auto &tower = world.siege_towers.front();
    const auto impact_tick = world.tick + 1;
    world.tick -= 5;
    BattleEvent bolt{LastBolt, world.tick, EventKind::AttackLaunched, Gun, {}, {3}};
    bolt.projectile = bolt.hit = true;
    bolt.due_tick = impact_tick;
    bolt.siege_tower = 1;
    bolt.aim_point = SiegeTowerAimPoint(tower);
    CommitCombatEvents(world, std::span(&bolt, 1));
    REQUIRE(world.attacks.size() == 1);
    world.tick = impact_tick - 1;
    MagicEffectState stasis;
    stasis.caster = {1};
    stasis.spell = SpellKind::BookTimeStasis;
    stasis.expires_tick = world.tick + 20;
    stasis.location = FindUnit(world, Gallery)->pose.position;
    stasis.time_length_m = 2.f;
    stasis.time_width_m = 2.f;
    world.magic_effects.push_back(stasis);
    REQUIRE(IsTimeSuspended(world, {2}, Gallery));
    CommitCombatEvents(world, {});
    CHECK(tower.phase == SiegeTowerPhase::Destroyed);
    CHECK_FALSE(FindUnit(world, Gallery)->alive);
    CHECK(Deaths(world, Gallery) == 1);
}
