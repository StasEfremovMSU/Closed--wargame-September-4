#include "TestSupport.h"
#include "battle/Control.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/Formation.h"
#include "battle/MarchMission.h"
#include "doctest.h"

using namespace battle;

namespace {
void AdvanceEquipment(World &world, Tick ticks) {
    for (Tick tick = 0; tick < ticks; ++tick) {
        ++world.tick;
        AdvanceFortressEquipment(world);
    }
}

void StationForTest(World &world, SiegeEquipmentState &equipment, Vec3 point) {
    // The test examines the operation after the company has marched up to the tool's approach point.
    equipment.pose.position = point;
    auto *regiment = FindRegiment(world, equipment.crew_regiment);
    regiment->pose = {point - Vec3{3.2f, 0.f, 0.f}, 0.f};
    AdvanceEquipment(world, 240);
}
}

TEST_CASE("fortress.attacker claims a ladder with real soldiers and places it at an intact wall") {
    auto scenario = test::Duel(8);
    const MarchField field{160, 108};
    scenario.fortress = MarchFortressLayout(field);
    auto &fort = *scenario.fortress;
    fort.defending_team = 1;
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.obstacles = MarchObstacles(MarchTerrain::AntiqueFortress, field);
    scenario.regiments[0].pose = {{fort.center.x - fort.half_width - 18.f, 0.f, 0.f}, 0.f};
    scenario.regiments[1].pose.position = fort.center;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    scenario.officers.push_back({{1}, {1}, 2, 0, 0, 0, 16.f});
    scenario.officers.push_back({{2}, {9}, 2, 0, 0, 0, 16.f});
    scenario.rules.local_melee = true;
    RegimentSpec wall;
    wall.id = {3};
    wall.team = 1;
    wall.wall_detachment = true;
    wall.pose = {{fort.center.x - fort.half_width, -12.f, fort.walk_height}, Pi};
    scenario.regiments.push_back(wall);
    UnitSpec guard;
    guard.id = {17};
    guard.regiment = wall.id;
    guard.pose = wall.pose;
    guard.health = 60.f;
    guard.weapon.damage = .1f;
    scenario.units.push_back(guard);
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{1}) {
            unit.health = 24.f;
            unit.weapon.base_accuracy = 1.f;
        }
    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &world = made.value;
    REQUIRE(world.siege_equipment.size() == 2);
    auto &ladder = world.siege_equipment[0];
    CHECK(ladder.kind == SiegeEquipmentKind::Ladder);
    auto *attacker = FindUnit(world, {1});
    auto *defender = FindUnit(world, {9});
    Command claim;
    claim.kind = CommandKind::ClaimSiegeEquipment;
    claim.regiment = {2};
    claim.unit = {9};
    claim.siege_segment = 1;
    REQUIRE(AcquireControl(world, defender->id) == Status::Ok);
    defender->pose.position = ladder.pose.position;
    CHECK(HandleFortressEquipmentCommand(world, claim) != Status::Ok);
    REQUIRE(AcquireControl(world, attacker->id) == Status::Ok);
    claim.regiment = {1};
    claim.unit = attacker->id;
    attacker->pose.position = ladder.pose.position;
    REQUIRE(HandleFortressEquipmentCommand(world, claim) == Status::Ok);
    CHECK(ladder.phase == SiegeEquipmentPhase::Carrying);
    CHECK(ladder.crew[0] != attacker->id);
    CHECK(ladder.crew[0]);
    CHECK(ladder.crew[1]);
    CHECK(ladder.crew[0] != ladder.crew[1]);
    const auto original = ladder.pose.position;
    auto *walker = FindUnit(world, ladder.crew.front());
    const auto first_step = walker->pose.position;
    FindRegiment(world, {1})->pose.position.x += 3.f;
    AdvanceEquipment(world, 1);
    const auto moved = Distance(walker->pose.position, first_step);
    CHECK(moved > 0.f);
    CHECK(moved <= walker->speed * .05f + .001f);
    CHECK(ladder.pose.position == original);
    AdvanceEquipment(world, 135);
    CHECK(ladder.pose.position.x > original.x);

    const float west = fort.center.x - fort.half_width;
    StationForTest(world, ladder, {west - 2.45f, fort.center.y - 7.5f, 0.f});
    attacker->pose.position = ladder.pose.position;
    Command operate = claim;
    operate.kind = CommandKind::OperateSiegeEquipment;
    REQUIRE(HandleFortressEquipmentCommand(world, operate) == Status::Ok);
    CHECK(ladder.phase == SiegeEquipmentPhase::Raising);
    CHECK_FALSE(FortressLadderDestination(world, attacker->id, true));
    AdvanceEquipment(world, SiegeLadderRaiseTicks + 25);
    CHECK(ladder.phase == SiegeEquipmentPhase::Emplaced);
    attacker->pose.position = ladder.pose.position;
    const auto destination = FortressLadderDestination(world, attacker->id, true);
    REQUIRE(destination);
    CHECK(destination->z == fort.walk_height);
    AdvanceEquipment(world, 65);
    CHECK(std::ranges::all_of(std::span(ladder.crew).first(2), [&](UnitId id) {
        return IsFortressAssaultTrooper(world, *FindUnit(world, id));
    }));
    const GridNavigationService navigation(world.scenario.obstacles, 1.f, 161, 109, {-80.f, -54.f, 0.f});
    for (Tick tick = 0; tick < 140; ++tick)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(FindUnit(world, guard.id)->health < guard.health);
}

TEST_CASE("fortress.ram opens the gate for a foot officer and two-file infantry") {
    auto scenario = test::Duel(8);
    const MarchField field{160, 108};
    scenario.fortress = MarchFortressLayout(field);
    auto &fort = *scenario.fortress;
    fort.defending_team = 1;
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.obstacles = MarchObstacles(MarchTerrain::AntiqueFortress, field);
    const float west = fort.center.x - fort.half_width;
    scenario.regiments[0].pose = {{west - 17.f, 0.f, 0.f}, 0.f};
    scenario.regiments[0].formation = {2, 1.f, .25f};
    scenario.regiments[1].pose.position = {fort.center.x + 7.f, 11.f, 0.f};
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    scenario.officers.push_back({{1}, {1}, 2, 0, 0, 0, 16.f});
    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &world = made.value;
    REQUIRE(world.siege_equipment.size() == 2);
    auto &ram = world.siege_equipment[1];
    const auto gate_id = FortressGateSegment(world);
    REQUIRE(gate_id);
    const auto &gate = scenario.siege_segments[gate_id - 1].bounds;
    auto *attacker = FindUnit(world, {1});
    REQUIRE(AcquireControl(world, attacker->id) == Status::Ok);
    Command claim;
    claim.kind = CommandKind::ClaimSiegeEquipment;
    claim.regiment = {1};
    claim.unit = attacker->id;
    claim.siege_segment = 2;
    attacker->pose.position = ram.pose.position;
    REQUIRE(HandleFortressEquipmentCommand(world, claim) == Status::Ok);
    CHECK(std::ranges::count_if(ram.crew, [](UnitId id) { return bool(id); }) == 4);
    Command operate = claim;
    operate.kind = CommandKind::OperateSiegeEquipment;
    CHECK(HandleFortressEquipmentCommand(world, operate) != Status::Ok);

    const GridNavigationService closed(world.scenario.obstacles, 1.f, 161, 109, {-80.f, -54.f, 0.f});
    const Pose outside{{gate.min_x - 8.f, 0.f, 0.f}, 0.f};
    const Pose courtyard{{fort.center.x - 12.f, 0.f, 0.f}, 0.f};
    const FormationFootprint column = Footprint(*FindRegiment(world, {1}));
    CHECK_FALSE(closed.CanTraverse(outside, courtyard, column));
    const auto ram_start = ram.pose.position;
    Order bring_ram;
    bring_ram.recipient = {1};
    bring_ram.type = OrderType::MoveTo;
    bring_ram.point = outside.position;
    bring_ram.pace = MovementPace::Run;
    REQUIRE(SubmitOrder(world, bring_ram) == Status::Ok);
    for (int i = 0; i < 140; ++i)
        REQUIRE(Step(world, {}, {}, closed));
    const auto *formation = FindRegiment(world, {1});
    CHECK(FormationTravelSpeed(world, *formation, OrderType::MoveTo, MovementPace::Run) <= 1.5f);
    CHECK(ram.pose.position.x > ram_start.x + 1.f);
    CHECK(Distance(ram.pose.position, formation->pose.position) < 4.6f);
    attacker->pose = outside;
    attacker->desired_velocity = {attacker->speed, 0.f, 0.f};
    for (int i = 0; i < 160; ++i)
        AdvanceControlled(world, .05f);
    CHECK(attacker->pose.position.x < gate.min_x);

    StationForTest(world, ram, {gate.min_x - 2.9f, 0.f, 0.f});
    attacker->pose.position = ram.pose.position;
    REQUIRE(HandleFortressEquipmentCommand(world, operate) == Status::Ok);
    CHECK(ram.phase == SiegeEquipmentPhase::Striking);
    CHECK(ram.pose.yaw == 0.f);
    for (Tick tick = 0; tick < SiegeRamImpactTicks - 1; ++tick) {
        ++world.tick;
        AdvanceFortressEquipment(world);
    }
    CHECK(world.siege_segments[gate_id - 1].remaining_hits == SiegeGateHits);
    ++world.tick;
    AdvanceFortressEquipment(world);
    CHECK(world.siege_segments[gate_id - 1].remaining_hits < SiegeGateHits);
    for (Tick tick = 0; tick < SiegeRamPeriodTicks * SiegeGateHits; ++tick) {
        ++world.tick;
        AdvanceFortressEquipment(world);
    }
    CHECK_FALSE(SiegeSegmentIntact(world, gate_id));
    CHECK(ram.phase == SiegeEquipmentPhase::Emplaced);
    CHECK_FALSE(ram.crew_regiment);
    const GridNavigationService open(world.scenario.obstacles, 1.f, 161, 109, {-80.f, -54.f, 0.f});
    CHECK(open.CanTraverse(outside, courtyard, column));

    attacker->pose = outside;
    for (int i = 0; i < 340; ++i)
        AdvanceControlled(world, .05f);
    CHECK(attacker->pose.position.x > gate.max_x);
    Order march;
    march.recipient = {1};
    march.type = OrderType::MoveTo;
    march.point = courtyard.position;
    CHECK(SubmitOrder(world, march) == Status::Ok);
    for (int i = 0; i < 260; ++i)
        REQUIRE(Step(world, {}, {}, open));
    CHECK(FindRegiment(world, {1})->pose.position.x > gate.max_x);
    CHECK(std::ranges::any_of(FindRegiment(world, {1})->units, [&](UnitId id) {
        const auto *soldier = FindUnit(world, id);
        return id != attacker->id && soldier->alive && soldier->pose.position.x > gate.max_x;
    }));
}
