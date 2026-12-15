#include "TestSupport.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/MarchMission.h"
#include "doctest.h"
#include <set>

using namespace battle;

TEST_CASE("fortress.Daykan a deployed tower carries infantry from the ground after its first passengers") {
    constexpr MarchField field{360, 260};
    constexpr auto terrain = MarchTerrain::EasternDaykan;
    Scenario scenario;
    scenario.fortress = MarchFortressLayout(field, terrain);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(terrain, field);
    scenario.field_bounds = TerrainFieldBounds{180, 130};
    scenario.rules.hero_era = HeroEra::LateMedieval;
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;
    const auto company = [&](RegimentId id, int team, Vec3 start, unsigned count, unsigned files, bool bowmen) {
        RegimentSpec regiment;
        regiment.id = id;
        regiment.team = team;
        regiment.pose = {start, team ? 0.f : Pi};
        regiment.formation = {files, 1.f, .23f};
        scenario.regiments.push_back(regiment);
        auto index = id.value * 100;
        for (auto pose : BuildFormationSlots(regiment.formation, regiment.pose, count)) {
            UnitSpec unit;
            unit.id = {++index};
            unit.regiment = regiment.id;
            unit.pose = pose;
            unit.health = 24.f;
            unit.speed = 3.2f;
            unit.archer = bowmen;
            if (bowmen) {
                unit.ranged_weapon = RangedWeapon::Bow;
                unit.ammunition = 100;
            }
            scenario.units.push_back(unit);
        }
    };
    company({1}, 0, {-20.f, -35.f, 0.f}, 8, 4, false);
    company({2}, 1, {-78.f, -35.f, 0.f}, 20, 5, false);
    company({3}, 1, {-83.f, -45.f, 0.f}, 8, 4, true);

    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(world.siege_towers.size() == 1);
    const auto &tower = world.siege_towers.front();
    const auto first_passengers = tower.passengers;
    const auto navigation = [&] {
        return GridNavigationService(world.scenario.obstacles, 1.f, 361, 261, {-180.f, -130.f, 0.f});
    };
    auto nav = navigation();
    std::set<UnitId> approached, climbed, arrived;
    for (Tick tick = 0; tick < 1600 && arrived.size() < 3; ++tick) {
        const auto terrain_count = world.scenario.obstacles.size();
        REQUIRE(Step(world, {}, {}, nav));
        if (terrain_count != world.scenario.obstacles.size())
            nav = navigation();
        if (tower.phase != SiegeTowerPhase::Deployed)
            continue;
        for (const auto &unit : world.units) {
            if (unit.regiment != RegimentId{2} || !unit.alive ||
                std::ranges::find(first_passengers, unit.id) != first_passengers.end())
                continue;
            const auto point = unit.pose.position;
            if (std::abs(point.y - tower.pose.position.y) > 3.2f)
                continue;
            const bool using_equipment = IsSiegeEquipmentCrew(world, unit.id);
            if (point.x < tower.pose.position.x - .9f && point.z == 0.f && using_equipment)
                approached.insert(unit.id);
            if (point.x > tower.pose.position.x - 2.8f && point.x < tower.pose.position.x + 1.f &&
                point.z > 1.f && point.z < 4.5f && approached.contains(unit.id))
                climbed.insert(unit.id);
            if (point.x > tower.landing.x - .5f && CanStandOnFortressDeck(world, point) && !using_equipment &&
                climbed.contains(unit.id))
                arrived.insert(unit.id);
        }
    }
    CHECK(arrived.size() >= 3);
    CHECK_FALSE(world.claimed_wall_bays.empty());
    CHECK(std::ranges::count(world.events, EventKind::HeroicDeed, &BattleEvent::kind) == 0);
}
