#include "TestSupport.h"
#include "../src/Fortress.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Terrain.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario CollapseScenario(unsigned files) {
    auto scenario = test::Duel(files);
    auto &fort = scenario.fortress.emplace(MarchFortress{{10.f, 0.f, 0.f}, 10.f, 12.f, .8f, 4.8f});
    scenario.siege_segments = MarchFortressSegments(fort);
    for (const auto &section : scenario.siege_segments)
        scenario.obstacles.push_back(section.bounds);
    return scenario;
}

Vec3 Midpoint(const SiegeSegmentSpec &section, float height) {
    return {.5f * (section.bounds.min_x + section.bounds.max_x),
            .5f * (section.bounds.min_y + section.bounds.max_y), height};
}
}

TEST_CASE("fortress.wall_collapse kills both sides on the lost walk and spares other supports") {
    auto scenario = CollapseScenario(4);
    const auto &fort = *scenario.fortress;
    const auto wall = std::ranges::find(scenario.siege_segments, SiegeSegmentKind::Wall, &SiegeSegmentSpec::kind);
    REQUIRE(wall != scenario.siege_segments.end());
    const auto adjacent = std::find_if(wall + 1, scenario.siege_segments.end(), [](const auto &section) {
        return section.kind == SiegeSegmentKind::Wall;
    });
    REQUIRE(adjacent != scenario.siege_segments.end());
    const auto broken_point = Midpoint(*wall, fort.walk_height);
    const auto supported_point = Midpoint(*adjacent, fort.walk_height);
    const auto section_id = uint32_t(wall - scenario.siege_segments.begin() + 1);
    scenario.regiments[0].pose.position = broken_point;
    scenario.regiments[0].wall_detachment = true;
    for (size_t i = 0; i < 4; ++i)
        scenario.units[i].pose.position = broken_point;
    scenario.units[1].pose.position = supported_point;
    auto squadron = scenario.regiments[1];
    squadron.id = {3};
    scenario.regiments.push_back(squadron);
    auto rider = scenario.units.back();
    rider.id = {9};
    rider.regiment = squadron.id;
    scenario.units.push_back(rider);

    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(FortressDeckMeleePath(world, broken_point, broken_point));
    REQUIRE(FortressDeckMeleePath(world, supported_point, supported_point));
    world.siege_equipment.clear();
    world.siege_towers.clear();
    constexpr UnitId Source{5}, Defender{1}, Attacker{6}, Corpse{7}, Grounded{8}, Flyer{9};
    const auto unit = [&](UnitId id) -> UnitState & { return *FindUnit(world, id); };
    unit(Attacker).pose.position = broken_point;
    unit(Corpse).pose.position = broken_point;
    unit(Corpse).alive = false;
    unit(Corpse).health = 0.f;
    unit(Corpse).control = ControlMode::Dead;
    std::erase(FindRegiment(world, {2})->units, Corpse);
    unit(Grounded).pose.position = {broken_point.x, broken_point.y, 0.f};
    unit(Flyer).pose.position = broken_point;
    auto &flying = *FindRegiment(world, {3});
    flying.flight_capable = true;
    flying.flight_altitude = FlightAltitude::Low;

    SiegeEquipmentState ladder;
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.crew_regiment = {1};
    ladder.crew[0] = {3};
    ladder.outer_landing = broken_point;
    world.siege_equipment.push_back(ladder);
    SiegeTowerState tower;
    tower.phase = SiegeTowerPhase::Deployed;
    tower.regiment = {1};
    tower.passengers[0] = {4};
    world.siege_towers.push_back(tower);

    const auto count_events = [&](EventKind kind, UnitId target) {
        return std::ranges::count_if(world.events, [&](const auto &event) {
            return event.kind == kind && event.target == target;
        });
    };
    constexpr EventId Cause{123};
    REQUIRE(DamageSiegeSegment(world, section_id, Source, SiegeWallHits, Cause));
    REQUIRE_FALSE(SiegeSegmentIntact(world, section_id));
    for (const auto id : {Defender, Attacker}) {
        CHECK_FALSE(unit(id).alive);
        CHECK(unit(id).health == 0.f);
        CHECK(unit(id).control == ControlMode::Dead);
        CHECK(std::ranges::none_of(FindRegiment(world, unit(id).regiment)->units,
                                  [=](UnitId member) { return member == id; }));
        CHECK(count_events(EventKind::Died, id) == 1);
        CHECK(std::ranges::any_of(world.events, [&](const auto &event) {
            return event.kind == EventKind::Died && event.source == Source && event.cause == Cause &&
                event.target == id;
        }));
    }
    for (const auto id : {Defender, Attacker, Corpse}) {
        CHECK(unit(id).pose.position.z == 0.f);
        CHECK(count_events(EventKind::CorpseDropped, id) == 1);
    }
    for (const auto id : {UnitId{2}, UnitId{3}, UnitId{4}, Grounded, Flyer}) {
        CHECK(unit(id).alive);
        CHECK(count_events(EventKind::CorpseDropped, id) == 0);
    }
    CHECK(unit(Flyer).pose.position == broken_point);
    CHECK(count_events(EventKind::Died, Corpse) == 0);
    CHECK(world.outcome == BattleOutcome::Running);

    CHECK_FALSE(DamageSiegeSegment(world, section_id, Source, 1, Cause));
    CHECK(count_events(EventKind::Died, Attacker) == 1);
    CHECK(count_events(EventKind::CorpseDropped, Attacker) == 1);
}

TEST_CASE("fortress.wall_collapse leaves active battle outcome handling to the tick") {
    auto scenario = CollapseScenario(1);
    auto kind = SiegeSegmentKind::Wall;
    SUBCASE("a wall section collapses under the final defender") {}
    SUBCASE("a gate opens below the living roof defender") { kind = SiegeSegmentKind::Gate; }
    const auto section = std::ranges::find(scenario.siege_segments, kind, &SiegeSegmentSpec::kind);
    REQUIRE(section != scenario.siege_segments.end());
    const auto number = uint32_t(section - scenario.siege_segments.begin() + 1);
    const auto &fort = *scenario.fortress;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &defender = *FindUnit(world, {1});
    if (kind == SiegeSegmentKind::Wall) {
        defender.pose.position = Midpoint(*section, fort.walk_height);
    } else {
        const auto roof = FortressGatehouseRoof(world, number);
        REQUIRE(roof);
        defender.pose.position = roof->center;
    }
    REQUIRE(FortressDeckMeleePath(world, defender.pose.position, defender.pose.position));
    const auto defending_position = defender.pose.position;
    REQUIRE(DamageSiegeSegment(world, number, {2}, world.siege_segments[number - 1].remaining_hits));
    REQUIRE_FALSE(SiegeSegmentIntact(world, number));
    CHECK(world.outcome == BattleOutcome::Running);
    if (kind == SiegeSegmentKind::Wall) {
        CHECK_FALSE(defender.alive);
        CHECK(defender.pose.position.z == 0.f);
    } else {
        CHECK(defender.alive);
        CHECK(defender.pose.position == defending_position);
    }
}
