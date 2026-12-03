#include "TestSupport.h"
#include "battle/Control.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/Formation.h"
#include "battle/Snapshot.h"
#include "JsonBindings.h"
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

bool RamClearsGate(Pose pose, const Obstacle &gate) {
    // Measure both ends of the asymmetric FortRam model at its parked heading.
    const auto length_axis = Forward(pose.yaw);
    const float half_crosswise = 1.14f * std::abs(Right(pose.yaw).y);
    const float tip_y = pose.position.y + 2.98f * length_axis.y;
    const float tail_y = pose.position.y - 2.16f * length_axis.y;
    return std::min(tip_y, tail_y) - half_crosswise > gate.max_y ||
        std::max(tip_y, tail_y) + half_crosswise < gate.min_y;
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
    attacker->pose = outside;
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
    for (Tick tick = 0; tick < SiegeRamPeriodTicks * SiegeGateHits && SiegeSegmentIntact(world, gate_id); ++tick) {
        ++world.tick;
        AdvanceFortressEquipment(world);
    }
    REQUIRE_FALSE(SiegeSegmentIntact(world, gate_id));
    REQUIRE(ram.phase == SiegeEquipmentPhase::Withdrawing);
    for (Tick tick = 0; tick < 260 && ram.phase == SiegeEquipmentPhase::Withdrawing; ++tick)
        AdvanceEquipment(world, 1);
    CHECK(ram.phase == SiegeEquipmentPhase::Emplaced);
    CHECK_FALSE(ram.crew_regiment);
    CHECK(RamClearsGate(ram.pose, gate));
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

TEST_CASE("fortress.stock approach sends infantry to the ram instead of trusting a battery attendant") {
    auto scenario = test::Duel(12);
    const MarchField field{200, 122};
    scenario.fortress = MarchFortressLayout(field);
    auto &fort = *scenario.fortress;
    fort.defending_team = 1;
    const auto west = fort.center.x - fort.half_width;
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.obstacles = MarchObstacles(MarchTerrain::AntiqueFortress, field);
    scenario.rules.local_player_signals = true;
    scenario.regiments[0].pose = {{west - 47.f, -15.f, 0.f}, 0.f};
    scenario.regiments[0].formation = {5, 1.1f, .25f};
    scenario.regiments[1].pose.position = fort.center;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    scenario.officers.push_back({{1}, {1}, 2, 0, 0, 0, 16.f});
    RegimentSpec battery;
    battery.id = {3};
    battery.pose = {{west - 30.f, -13.f, 0.f}, 0.f};
    scenario.regiments.push_back(battery);
    UnitSpec engine;
    engine.id = {25};
    engine.regiment = battery.id;
    engine.pose = battery.pose;
    engine.platform = BattlePlatform::Catapult;
    engine.archer = true;
    engine.weapon.range = 40.f;
    scenario.units.push_back(engine);
    auto attendant = engine;
    attendant.id = {26};
    attendant.platform = BattlePlatform::None;
    attendant.archer = false;
    scenario.units.push_back(attendant);
    scenario.officers.push_back({{2}, attendant.id, 2, 0, 0, 0, 16.f});
    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &world = made.value;
    REQUIRE(world.siege_equipment.size() == 2);
    auto &ram = world.siege_equipment[1];
    CHECK(ram.pose.position.x == west - 44.f);
    ram.pose.position = {west - 24.f, -7.f, 0.f};
    const auto parked = ram.pose.position;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    Command claim;
    claim.kind = CommandKind::ClaimSiegeEquipment;
    claim.regiment = {1};
    claim.unit = {1};
    claim.siege_segment = 2;
    CHECK(CanClaimFortressEquipment(world, claim));
    struct BlockedNavigation final : NavigationService {
        PathResult FindPath(const PathRequest &) const override { return {Status::NoPath, {}}; }
    } blocked;
    auto unreachable = world;
    const CommandEnvelope blocked_input{world.tick, world.tick + 1, claim};
    REQUIRE(Step(unreachable, std::span{&blocked_input, 1}, {}, blocked));
    CHECK(unreachable.siege_equipment[1].phase == SiegeEquipmentPhase::Parked);
    CHECK(std::ranges::any_of(unreachable.events, [](const auto &event) {
        return event.kind == EventKind::CommandRejected && event.reason == FortressPickupFailed &&
            event.siege_segment == 2;
    }));
    GridNavigationService terrain(scenario.obstacles, 1.f, 200, 122, {-100.f, -61.f, 0.f});
    const CommandEnvelope input{world.tick, world.tick + 1, claim};
    REQUIRE(Step(world, std::span{&input, 1}, {}, terrain));
    CHECK(world.siege_equipment.front().phase == SiegeEquipmentPhase::Parked);
    CHECK(ram.crew_regiment == RegimentId{1});
    CHECK_FALSE(ram.crew.front());
    CHECK(ram.pose.position == parked);
    CHECK(ram.phase == SiegeEquipmentPhase::Approaching);
    REQUIRE(ram.approach_order);
    const auto json = nlohmann::json(world);
    auto restored = Restore(Snapshot{Capture(world).schema_version, json.get<World>()});
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
    CHECK(restored.value.siege_equipment[1].approach_order == ram.approach_order);

    auto cancelled = restored.value;
    Command change;
    change.kind = CommandKind::IssueOrder;
    change.unit = claim.unit;
    change.order.issuer = {1};
    change.order.recipient = claim.regiment;
    change.order.priority = PlayerOrderPriority;
    change.order.type = OrderType::MoveTo;
    change.order.point = {west - 50.f, -8.f, 0.f};
    const CommandEnvelope redirect{cancelled.tick, cancelled.tick + 1, change};
    REQUIRE(Step(cancelled, std::span{&redirect, 1}, {}, terrain));
    CHECK(cancelled.siege_equipment[1].phase == SiegeEquipmentPhase::Parked);
    CHECK_FALSE(cancelled.siege_equipment[1].approach_order);
    CHECK(std::ranges::any_of(cancelled.events, [](const auto &event) {
        return event.kind == EventKind::CommandRejected && event.reason == FortressPickupCancelled;
    }));
    for (int step = 0; step < 420; ++step)
        REQUIRE(Step(world, {}, {}, terrain));
    CHECK(ram.phase == SiegeEquipmentPhase::Carrying);
    CHECK(std::ranges::count_if(ram.crew, [](UnitId id) { return bool(id); }) == 4);
}

namespace {
Scenario RamApproachScenario() {
    auto scenario = test::Duel(12);
    const MarchField field{160, 108};
    scenario.fortress = MarchFortressLayout(field);
    auto &fort = *scenario.fortress;
    fort.defending_team = 1;
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.obstacles = MarchObstacles(MarchTerrain::AntiqueFortress, field);
    const float west = fort.center.x - fort.half_width;
    scenario.regiments[0].pose = {{west - 41.f, -11.f, 0.f}, 0.f};
    scenario.regiments[0].formation = {4, 1.f, .25f};
    scenario.regiments[1].pose.position = {fort.center.x + 7.f, 11.f, 0.f};
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    scenario.officers.push_back({{1}, {1}, 2, 0, 0, 0, 16.f});
    return scenario;
}
}

TEST_CASE("fortress.a nearby infantry company claims the parked ram and strikes without player input") {
    auto scenario = RamApproachScenario();
    const auto &fort = *scenario.fortress;
    const float west = fort.center.x - fort.half_width;
    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &world = made.value;
    REQUIRE(world.siege_equipment.size() == 2);
    auto &ram = world.siege_equipment[1];
    const auto gate_id = FortressGateSegment(world);
    REQUIRE(gate_id);
    ram.pose.position = {west - 25.f, -3.f, 0.f};
    const auto parked = ram.pose.position;
    const GridNavigationService terrain(scenario.obstacles, 1.f, 161, 109, {-80.f, -54.f, 0.f});

    bool approached = false;
    bool carried = false;
    bool inspected_escort = false;
    bool restored_striking = false;
    auto protected_world = world;
    REQUIRE(AcquireControl(protected_world, {1}) == Status::Ok);
    for (int tick = 0; tick < 40; ++tick)
        REQUIRE(Step(protected_world, {}, {}, terrain));
    CHECK(protected_world.siege_equipment[1].phase == SiegeEquipmentPhase::Parked);

    for (int tick = 0; tick < 1400 && SiegeSegmentIntact(world, gate_id); ++tick) {
        REQUIRE(Step(world, {}, {}, terrain));
        approached |= ram.phase == SiegeEquipmentPhase::Approaching && ram.crew_regiment == RegimentId{1};
        carried |= ram.phase == SiegeEquipmentPhase::Carrying && ram.crew_regiment == RegimentId{1} &&
            std::ranges::count_if(ram.crew, [](UnitId id) { return bool(id); }) == 4;
        if (!inspected_escort && ram.phase == SiegeEquipmentPhase::Carrying && ram.approach_order) {
            inspected_escort = true;
            auto redirected = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
            REQUIRE(redirected);
            CHECK(StateHash(redirected.value) == StateHash(world));
            Order queued;
            queued.recipient = {1};
            queued.type = OrderType::MoveTo;
            queued.priority = PlayerOrderPriority;
            queued.point = {west - 41.f, -11.f, 0.f};
            queued.delivery_tick = world.tick + 60;
            REQUIRE(SubmitOrder(redirected.value, queued) == Status::Ok);
            REQUIRE(Step(redirected.value, {}, {}, terrain));
            CHECK(redirected.value.siege_equipment[1].phase == SiegeEquipmentPhase::Parked);
            CHECK(redirected.value.siege_equipment[1].pose.position == ram.pose.position);
            REQUIRE(redirected.value.pending_orders.size() == 1);
            CHECK(redirected.value.pending_orders.front().point == queued.point);
        }
        if (!restored_striking && ram.phase == SiegeEquipmentPhase::Striking) {
            const auto striking = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
            REQUIRE(striking);
            CHECK(StateHash(striking.value) == StateHash(world));
            restored_striking = true;
        }
    }
    CHECK(approached);
    CHECK(carried);
    CHECK(inspected_escort);
    CHECK(restored_striking);
    CHECK(ram.pose.position.x > parked.x + 10.f);
    CHECK_FALSE(SiegeSegmentIntact(world, gate_id));
    for (int tick = 0; tick < 240 && ram.crew_regiment; ++tick)
        REQUIRE(Step(world, {}, {}, terrain));
    CHECK(ram.phase == SiegeEquipmentPhase::Emplaced);
    CHECK_FALSE(ram.crew_regiment);
    CHECK(world.siege_equipment[0].phase == SiegeEquipmentPhase::Parked);
}

TEST_CASE("fortress.palaepaphos ram passes friendly infantry and rolls clear of the opened gate") {
    auto scenario = RamApproachScenario();
    const MarchField field{200, 122};
    scenario.fortress = MarchFortressLayout(field, MarchTerrain::Palaepaphos);
    auto &fort = *scenario.fortress;
    fort.defending_team = 1;
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.obstacles = MarchObstacles(MarchTerrain::Palaepaphos, field);
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;
    const auto gate_spec = std::ranges::find(scenario.siege_segments, SiegeSegmentKind::Gate,
                                             &SiegeSegmentSpec::kind);
    REQUIRE(gate_spec != scenario.siege_segments.end());
    const auto gate = gate_spec->bounds;
    const float gate_y = (gate.min_y + gate.max_y) * .5f;
    const float west = fort.center.x - fort.half_width;
    scenario.regiments[0].pose.position = {west - 30.f, gate_y, 0.f};
    scenario.regiments[1].pose.position = {fort.center.x + 7.f, gate_y + 15.f, 0.f};
    for (auto &soldier : scenario.units)
        soldier.pose = scenario.regiments[soldier.regiment.value - 1].pose;

    bool crowded = false;
    SUBCASE("a friendly company is holding the approach") {
        crowded = true;
        RegimentSpec blocker = scenario.regiments.front();
        blocker.id = {3};
        blocker.pose.position = {west - 10.f, gate_y, 0.f};
        scenario.regiments.push_back(blocker);
        for (uint32_t id = 25; id <= 44; ++id) {
            UnitSpec soldier;
            soldier.id = {id};
            soldier.regiment = blocker.id;
            soldier.pose = blocker.pose;
            soldier.archer = true;
            soldier.ammunition = 0;
            scenario.units.push_back(soldier);
        }
    }
    SUBCASE("the approach is clear") {}

    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &world = made.value;
    REQUIRE(world.siege_equipment.size() == 2);
    const auto &ram = world.siege_equipment[1];
    const auto gate_id = FortressGateSegment(world);
    REQUIRE(gate_id);
    const GridNavigationService terrain(scenario.obstacles, .5f, 401, 245, {-100.f, -61.f, 0.f});

    for (int tick = 0; tick < 1600 && SiegeSegmentIntact(world, gate_id); ++tick)
        REQUIRE(Step(world, {}, {}, terrain));
    if (crowded)
        CHECK(std::abs(FindRegiment(world, {3})->pose.position.y - gate_y) > 3.f);
    REQUIRE_FALSE(SiegeSegmentIntact(world, gate_id));
    const auto strike_position = ram.pose.position;
    CHECK(std::abs(strike_position.y - gate_y) < .1f);
    CHECK(ram.crew_regiment == RegimentId{1});
    bool restored_in_motion = false;
    for (int tick = 0; tick < 240 && ram.crew_regiment; ++tick) {
        const auto previous = ram.pose.position;
        REQUIRE(Step(world, {}, {}, terrain));
        CHECK(Distance(previous, ram.pose.position) < .11f);
        if (!restored_in_motion && Distance(strike_position, ram.pose.position) > .3f) {
            auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
            REQUIRE(restored);
            CHECK(StateHash(restored.value) == StateHash(world));
            restored_in_motion = true;
        }
    }
    CHECK(restored_in_motion);
    CHECK_FALSE(ram.crew_regiment);
    CHECK(RamClearsGate(ram.pose, gate));
    CHECK(ram.pose.position.x < gate.min_x);
}

TEST_CASE("fortress.a player can take over an autonomous ram pickup with another company") {
    auto scenario = RamApproachScenario();
    const auto &fort = *scenario.fortress;
    const float west = fort.center.x - fort.half_width;
    RegimentSpec relief = scenario.regiments.front();
    relief.id = {3};
    relief.pose.position = {west - 50.f, 15.f, 0.f};
    scenario.regiments.push_back(relief);
    for (uint32_t id = 25; id <= 32; ++id) {
        UnitSpec soldier;
        soldier.id = {id};
        soldier.regiment = relief.id;
        soldier.pose = relief.pose;
        scenario.units.push_back(soldier);
    }
    scenario.officers.push_back({{2}, {25}, 2, 0, 0, 0, 16.f});
    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &world = made.value;
    REQUIRE(world.siege_equipment.size() == 2);
    auto &ram = world.siege_equipment[1];
    ram.pose.position = {west - 25.f, -3.f, 0.f};
    const GridNavigationService terrain(scenario.obstacles, 1.f, 161, 109, {-80.f, -54.f, 0.f});
    REQUIRE(AcquireControl(world, {25}) == Status::Ok);
    for (int tick = 0; tick < 12; ++tick)
        REQUIRE(Step(world, {}, {}, terrain));
    SUBCASE("while the AI company approaches the ram") {
        REQUIRE(ram.phase == SiegeEquipmentPhase::Approaching);
    }
    SUBCASE("after the AI company starts escorting the ram") {
        for (int tick = 0; tick < 400 && ram.phase == SiegeEquipmentPhase::Approaching; ++tick)
            REQUIRE(Step(world, {}, {}, terrain));
        REQUIRE(ram.phase == SiegeEquipmentPhase::Carrying);
        REQUIRE(Step(world, {}, {}, terrain));
    }
    REQUIRE(ram.crew_regiment == RegimentId{1});
    const auto automatic_order = ram.approach_order;
    REQUIRE(automatic_order);
    const auto state_before_claim = StateHash(world);

    Command claim;
    claim.kind = CommandKind::ClaimSiegeEquipment;
    claim.unit = {25};
    claim.regiment = relief.id;
    claim.siege_segment = 2;
    CHECK(CanClaimFortressEquipment(world, claim));
    CHECK(HandleFortressEquipmentCommand(world, claim) == Status::NoPath);
    CHECK(StateHash(world) == state_before_claim);

    const CommandEnvelope input{world.tick, world.tick + 1, claim};
    REQUIRE(Step(world, std::span{&input, 1}, {}, terrain));
    CHECK(ram.phase == SiegeEquipmentPhase::Approaching);
    CHECK(ram.crew_regiment == relief.id);
    CHECK(ram.approach_order != automatic_order);
    const auto *selected = FindRegiment(world, relief.id);
    REQUIRE(selected->order);
    CHECK(selected->order->player_direct);
    const auto *old = FindRegiment(world, {1});
    CHECK_FALSE((old->order && old->order->id == automatic_order && old->order->status == OrderStatus::Active));
}

TEST_CASE("fortress.a company with climbers on the wall can send its remaining infantry through the gate") {
    auto scenario = RamApproachScenario();
    const auto &fort = *scenario.fortress;
    const float west = fort.center.x - fort.half_width;
    scenario.regiments.front().pose.position = {west - 10.f, fort.gate_y_offset, 0.f};
    for (auto &soldier : scenario.units)
        if (soldier.regiment == RegimentId{1})
            soldier.pose = scenario.regiments.front().pose;
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    const auto gate_id = FortressGateSegment(world);
    REQUIRE(gate_id);
    const auto &gate = scenario.siege_segments[gate_id - 1].bounds;
    REQUIRE(DamageSiegeSegment(world, gate_id, {1}, SiegeGateHits));

    auto &ladder = world.siege_equipment.front();
    const Vec3 landing{west, -8.f, fort.walk_height};
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.pose = {{west - SiegeExteriorLadderRunM, landing.y, 0.f}, 0.f};
    ladder.siege_segment = SiegeSegmentAt(world, landing);
    REQUIRE(SiegeSegmentIntact(world, ladder.siege_segment));
    ladder.crew_regiment = {1};
    ladder.crew = {UnitId{2}, UnitId{3}};
    FindUnit(world, {2})->pose.position = landing + Vec3{0.f, -.38f, 0.f};
    FindUnit(world, {3})->pose.position = landing + Vec3{0.f, .38f, 0.f};
    world.tick = 100;

    const GridNavigationService terrain(world.scenario.obstacles, 1.f, 161, 109, {-80.f, -54.f, 0.f});
    bool entered = false;
    for (int tick = 0; tick < 600 && !entered; ++tick) {
        REQUIRE(Step(world, {}, {}, terrain));
        entered = std::ranges::any_of(world.units, [&](const UnitState &unit) {
            return unit.alive && unit.regiment == RegimentId{1} && unit.pose.position.z == 0.f &&
                unit.pose.position.x > gate.max_x + 1.f;
        });
    }
    CHECK(entered);
    CHECK(FindUnit(world, {2})->pose.position.z == fort.walk_height);
    CHECK(FindUnit(world, {3})->pose.position.z == fort.walk_height);
}
