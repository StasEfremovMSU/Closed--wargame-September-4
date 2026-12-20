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
    bool pair = false;
    SUBCASE("a full crew releases the extra carriers at the wall") {}
    SUBCASE("only two available infantrymen can still carry and climb") { pair = true; }
    if (pair)
        for (auto id : FindRegiment(world, {1})->units)
            if (id.value > 3)
                FindUnit(world, id)->pose.position.x -= 45.f;
    REQUIRE(HandleFortressEquipmentCommand(world, claim) == Status::Ok);
    REQUIRE(std::ranges::count(ladder.crew, UnitId{}) == (pair ? 2 : 0));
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
    const auto carriers = ladder.crew;
    if (!pair) {
        for (auto id : carriers)
            for (auto other : carriers)
                if (id < other)
                    CHECK(Distance(FindUnit(world, id)->pose.position, FindUnit(world, other)->pose.position) > .8f);
    }

    const float west = fort.center.x - fort.half_width;
    StationForTest(world, ladder, {west - 2.45f, fort.center.y - 7.5f, 0.f});
    attacker->pose.position = ladder.pose.position;
    Command operate = claim;
    operate.kind = CommandKind::OperateSiegeEquipment;
    REQUIRE(HandleFortressEquipmentCommand(world, operate) == Status::Ok);
    CHECK(ladder.phase == SiegeEquipmentPhase::Raising);
    CHECK_FALSE(FortressLadderDestination(world, attacker->id, true));
    for (Tick tick = 0; tick < SiegeLadderRaiseTicks + 25 && ladder.phase == SiegeEquipmentPhase::Raising; ++tick)
        AdvanceEquipment(world, 1);
    REQUIRE(ladder.phase == SiegeEquipmentPhase::Emplaced);
    CHECK(std::ranges::count(ladder.crew, UnitId{}) == 2);
    for (auto id : carriers)
        if (id && !IsSiegeEquipmentCrew(world, id))
            CHECK(FindUnit(world, id)->control == ControlMode::Returning);
    CHECK(ValidateFortressEquipment(world));
    AdvanceEquipment(world, 25);
    attacker->pose.position = ladder.pose.position;
    const auto destination = FortressLadderDestination(world, attacker->id, true);
    REQUIRE(destination);
    CHECK(destination->z == fort.walk_height);
    // A defender holds one landing, but a climber must still be able to reach the deck and fight.
    const auto guarded_landing = *destination + Right(ladder.pose.yaw) * -.38f;
    FindUnit(world, guard.id)->pose.position = guarded_landing;
    const std::array climbers{ladder.crew[0], ladder.crew[1]};
    for (Tick tick = 0; tick < 65; ++tick) {
        AdvanceEquipment(world, 1);
        for (const auto id : climbers)
            CHECK(Distance(FindUnit(world, id)->pose.position, guarded_landing) >= .5f);
    }
    CHECK(std::ranges::all_of(climbers, [&](UnitId id) {
        return IsFortressAssaultTrooper(world, *FindUnit(world, id));
    }));
    const GridNavigationService navigation(world.scenario.obstacles, 1.f, 161, 109, {-80.f, -54.f, 0.f});
    for (Tick tick = 0; tick < 140; ++tick)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(FindUnit(world, guard.id)->health < guard.health);
}

TEST_CASE("fortress.emplaced ladders carry successive waves from nearby allied companies") {
    auto scenario = test::Duel(6);
    const MarchField field{200, 122};
    scenario.fortress = MarchFortressLayout(field, MarchTerrain::Palaepaphos);
    scenario.fortress->extra_attack_ladders.clear();
    const auto &fort = *scenario.fortress;
    scenario.fortress->defending_team = 1;
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.obstacles = MarchObstacles(MarchTerrain::Palaepaphos, field);
    const float west = fort.center.x - fort.half_width;
    const auto &walls = scenario.siege_segments;
    const auto west_wall = [&](const SiegeSegmentSpec &segment) {
        return segment.kind == SiegeSegmentKind::Wall && segment.bounds.min_x == west - fort.wall_half_thickness;
    };
    const auto first = std::ranges::find_if(walls, west_wall);
    const auto last = std::find_if(walls.rbegin(), walls.rend(), west_wall);
    REQUIRE(first != walls.end());
    REQUIRE(last != walls.rend());
    const Vec3 north{west - SiegeExteriorLadderRunM, .5f * (first->bounds.min_y + first->bounds.max_y), 0.f};
    const Vec3 south{west - SiegeExteriorLadderRunM, .5f * (last->bounds.min_y + last->bounds.max_y), 0.f};

    scenario.regiments[0].pose = {north - Vec3{4.f, 0.f, 0.f}, 0.f};
    scenario.regiments[0].formation = {2, 1.f, .25f};
    scenario.regiments[1].pose.position = fort.center;
    auto relief = scenario.regiments[0];
    relief.id = {3};
    relief.pose.position = north + Vec3{-4.f, 4.f, 0.f};
    relief.rally_point = north + Vec3{-18.f, 4.f, 0.f};
    scenario.regiments.push_back(relief);
    relief.id = {4};
    relief.pose.position = south - Vec3{4.f, 0.f, 0.f};
    scenario.regiments.push_back(relief);
    relief.id = {5};
    relief.pose.position = south + Vec3{-4.f, -4.f, 0.f};
    scenario.regiments.push_back(relief);
    for (unsigned i = 13; i <= 30; ++i) {
        auto soldier = scenario.units.front();
        soldier.id = {i};
        soldier.regiment = {3 + (i - 13) / 6};
        scenario.units.push_back(soldier);
    }
    for (auto &soldier : scenario.units)
        soldier.pose = scenario.regiments[soldier.regiment.value - 1].pose;

    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    const auto emplace = [&](SiegeEquipmentState &ladder, Vec3 foot, uint32_t segment,
                             RegimentId company, UnitId left, UnitId right) {
        ladder.kind = SiegeEquipmentKind::Ladder;
        ladder.phase = SiegeEquipmentPhase::Emplaced;
        ladder.pose = {foot, 0.f};
        ladder.siege_segment = segment;
        ladder.crew_regiment = company;
        ladder.crew = {left, right};
        FindUnit(world, left)->pose.position = foot + Vec3{-.45f, -1.f, 0.f};
        FindUnit(world, right)->pose.position = foot + Vec3{-.45f, 1.f, 0.f};
    };
    std::erase_if(world.siege_equipment, [](const auto &equipment) { return equipment.kind == SiegeEquipmentKind::Ram; });
    REQUIRE(world.siege_equipment.size() == 2);
    emplace(world.siege_equipment[0], north, uint32_t(first - walls.begin()) + 1, {1}, {1}, {2});
    emplace(world.siege_equipment[1], south, uint32_t(last.base() - walls.begin()), {4}, {19}, {20});
    REQUIRE(ValidateFortressEquipment(world));

    std::optional<OrderType> intervention;
    SUBCASE("both ladders carry later waves") {}
    SUBCASE("a player hold cancels a grounded approach") { intervention = OrderType::HoldLine; }
    SUBCASE("a withdrawal cancels a grounded approach") { intervention = OrderType::Withdraw; }
    const GridNavigationService terrain(scenario.obstacles, 1.f, 201, 123, {-100.f, -61.f, 0.f});
    std::array<std::set<UnitId>, 2> climbed;
    std::array<std::set<UnitId>, 2> arrived;
    std::array<std::array<unsigned, 5>, 2> landed{};
    bool restored_relief_wave = false;
    bool order_issued = false;
    for (int tick = 0; tick < 400; ++tick) {
        REQUIRE(Step(world, {}, {}, terrain));
        for (size_t index = 0; index < climbed.size(); ++index) {
            const auto &ladder = world.siege_equipment[index];
            unsigned climbing = 0;
            for (const auto id : ladder.crew) {
                const auto *soldier = FindUnit(world, id);
                if (soldier && soldier->pose.position.z > 0.f) {
                    climbed[index].insert(id);
                    ++climbing;
                }
            }
            CHECK(climbing <= 2);
            const auto top = ladder.pose.position + Vec3{SiegeExteriorLadderRunM, 0.f, fort.walk_height};
            for (const auto id : climbed[index]) {
                const auto &soldier = *FindUnit(world, id);
                if (Distance(soldier.pose.position, top) < 1.5f && soldier.pose.position.z == fort.walk_height &&
                    !IsSiegeEquipmentCrew(world, id) && CanStandOnFortressDeck(world, soldier.pose.position))
                    arrived[index].insert(id);
            }
        }
        const auto relief_assigned = [&](bool airborne) {
            return std::ranges::any_of(world.siege_equipment[0].crew, [&](UnitId id) {
                const auto *soldier = FindUnit(world, id);
                return soldier && soldier->regiment == RegimentId{3} && (soldier->pose.position.z > 0.f) == airborne;
            });
        };
        if (intervention && !order_issued && relief_assigned(false)) {
            Order order;
            order.type = *intervention;
            order.recipient = {3};
            order.point = FindRegiment(world, {3})->rally_point;
            order.priority = PlayerOrderPriority;
            order.player_direct = order.type == OrderType::HoldLine;
            order.created_tick = order.delivery_tick = world.tick;
            REQUIRE(SubmitOrder(world, order) == Status::Ok);
            order_issued = true;
        }
        if (!intervention && !restored_relief_wave && relief_assigned(true)) {
            const auto json = nlohmann::json(world);
            auto restored = Restore(Snapshot{Capture(world).schema_version, json.get<World>()});
            REQUIRE(restored);
            CHECK(StateHash(restored.value) == StateHash(world));
            world = std::move(restored.value);
            restored_relief_wave = true;
        }
    }
    for (size_t ladder = 0; ladder < climbed.size(); ++ladder) {
        for (const auto id : arrived[ladder])
            ++landed[ladder][FindUnit(world, id)->regiment.value - 1];
        CHECK(landed[ladder][1] == 0);
    }
    CHECK(landed[0][0] > 2);
    CHECK(landed[1][3] > 2);
    CHECK(landed[1][4] >= 2);
    CHECK(landed[0][4] == 0);
    CHECK(landed[1][2] == 0);
    if (intervention) {
        CHECK(order_issued);
        CHECK(landed[0][2] == 0);
    } else {
        CHECK(landed[0][2] >= 2);
        CHECK(restored_relief_wave);
    }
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

    StationForTest(world, ram, {gate.min_x - 3.f, 0.f, 0.f});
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
    // Keep the passage clear to isolate the ram and two-file transit.
    Order hold;
    hold.recipient = {2};
    hold.type = OrderType::HoldLine;
    hold.point = FindRegiment(world, {2})->pose.position;
    hold.priority = PlayerOrderPriority;
    hold.player_direct = true;
    hold.created_tick = hold.delivery_tick = world.tick;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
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

TEST_CASE("fortress.a carried ladder needs two infantry at their posts even with a replacement on the way") {
    auto created = CreateWorld(RamApproachScenario(), 7);
    REQUIRE(created);
    auto &world = created.value;
    auto &company = *FindRegiment(world, {1});
    auto &ladder = world.siege_equipment.front();
    ladder.pose = company.pose;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    Command claim;
    claim.kind = CommandKind::ClaimSiegeEquipment;
    claim.unit = {1};
    claim.regiment = company.id;
    claim.siege_segment = 1;
    REQUIRE(HandleFortressEquipmentCommand(world, claim) == Status::Ok);
    const auto team = ladder.crew;
    REQUIRE(std::ranges::count(team, UnitId{}) == 0);
    AdvanceEquipment(world, 100);
    UnitId relief;
    for (auto id : company.units)
        if (id != claim.unit && !IsSiegeEquipmentCrew(world, id)) {
            relief = id;
            FindUnit(world, id)->pose.position.x -= 45.f;
        }
    REQUIRE(relief);
    company.pose.position.x += 8.f;
    for (size_t loss = 0; loss < 3; ++loss) {
        auto &fallen = *FindUnit(world, team[loss]);
        fallen.alive = false;
        fallen.health = 0.f;
        fallen.control = ControlMode::Dead;
        std::erase(company.units, fallen.id);
        const auto start = ladder.pose;
        if (loss == 2)
            FindUnit(world, relief)->pose.position = start.position - Vec3{5.f, 0.f, 0.f};
        AdvanceEquipment(world, 1);
        CHECK(ValidateFortressEquipment(world));
        if (loss < 2) {
            CHECK(ladder.pose.position.x > start.position.x);
            CHECK(SiegeEquipmentTravelLimit(world, company.id) > 0.f);
        } else {
            REQUIRE(IsSiegeEquipmentCrew(world, relief));
            CHECK(ladder.pose == start);
            CHECK(SiegeEquipmentTravelLimit(world, company.id) == 0.f);
            AdvanceEquipment(world, 100);
            CHECK(ladder.pose.position.x > start.position.x);
        }
    }
}

TEST_CASE("fortress.a living reserve replaces a fallen ladder carrier during raising") {
    auto scenario = RamApproachScenario();
    const auto &fort = *scenario.fortress;
    const float west = fort.center.x - fort.half_width;
    const auto wall = std::ranges::find_if(scenario.siege_segments, [&](const SiegeSegmentSpec &segment) {
        return segment.kind == SiegeSegmentKind::Wall && segment.bounds.min_x == west - fort.wall_half_thickness;
    });
    REQUIRE(wall != scenario.siege_segments.end());
    const Vec3 foot{west - SiegeExteriorLadderRunM, .5f * (wall->bounds.min_y + wall->bounds.max_y), 0.f};
    scenario.regiments.front().pose.position = foot + Vec3{-8.f, 0.f, 0.f};
    for (auto &soldier : scenario.units)
        if (soldier.regiment == RegimentId{1})
            soldier.pose = scenario.regiments.front().pose;
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    world.tick = 100;
    auto &ladder = world.siege_equipment.front();
    ladder.phase = SiegeEquipmentPhase::Raising;
    ladder.siege_segment = uint32_t(wall - scenario.siege_segments.begin()) + 1;
    ladder.phase_started = world.tick - SiegeLadderRaiseTicks + 1;
    ladder.pose = {foot, 0.f};
    ladder.crew_regiment = {1};
    ladder.crew = {UnitId{2}, UnitId{3}};
    ladder.approach_order = {world.next_order_id++};
    auto &regiment = *FindRegiment(world, {1});
    regiment.order = Order{.id = ladder.approach_order, .recipient = regiment.id,
        .type = OrderType::MoveTo, .priority = PlayerOrderPriority - 1, .status = OrderStatus::Cancelled};
    FindUnit(world, {2})->pose.position = foot + Vec3{-.45f, -1.f, 0.f};
    auto &fallen = *FindUnit(world, {3});
    fallen.alive = false;
    fallen.health = 0.f;
    fallen.control = ControlMode::Dead;
    std::erase(regiment.units, fallen.id);
    auto &reserve = *FindUnit(world, {4});
    const auto reserve_start = foot + Vec3{-4.f, 1.f, 0.f};
    reserve.pose.position = reserve_start;

    std::optional<OrderType> intervention;
    SUBCASE("a reserve finishes raising") {}
    SUBCASE("a newer player hold cancels raising") { intervention = OrderType::HoldLine; }
    SUBCASE("a retreat cancels raising") { intervention = OrderType::Withdraw; }
    if (intervention) {
        Order order;
        order.recipient = regiment.id;
        order.type = *intervention;
        order.point = foot - Vec3{14.f, 0.f, 0.f};
        order.created_tick = order.delivery_tick = world.tick;
        order.player_direct = order.type == OrderType::HoldLine;
        order.priority = order.player_direct ? PlayerOrderPriority : PlayerOrderPriority - 1;
        REQUIRE(SubmitOrder(world, order) == Status::Ok);
    }

    const GridNavigationService terrain(scenario.obstacles, 1.f, 161, 109, {-80.f, -54.f, 0.f});
    REQUIRE(Step(world, {}, {}, terrain));
    if (intervention) {
        CHECK(ladder.phase == SiegeEquipmentPhase::Parked);
        CHECK_FALSE(IsSiegeEquipmentCrew(world, reserve.id));
        return;
    }
    REQUIRE(ladder.phase == SiegeEquipmentPhase::Raising);
    CHECK(ladder.crew[0] == UnitId{2});
    CHECK(ladder.crew[1] == reserve.id);
    CHECK(Distance(reserve.pose.position, reserve_start) <= reserve.speed * .05f + .001f);
    for (int tick = 0; tick < 160 && ladder.phase == SiegeEquipmentPhase::Raising; ++tick)
        REQUIRE(Step(world, {}, {}, terrain));
    CHECK(ladder.phase == SiegeEquipmentPhase::Emplaced);
    CHECK(ladder.pose.position == foot);
    CHECK(Distance(reserve.pose.position, foot + Vec3{-.45f, 1.f, 0.f}) <= .61f);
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

TEST_CASE("fortress.a second autonomous ladder opens a separate approach") {
    auto scenario = RamApproachScenario();
    const auto &fort = *scenario.fortress;
    const auto west = fort.center.x - fort.half_width;
    const Vec3 landing{west, -8.f, fort.walk_height};
    scenario.regiments.front().pose.position = {west - 17.f, -8.f, 0.f};
    for (auto &soldier : scenario.units)
        soldier.pose = scenario.regiments[soldier.regiment.value - 1].pose;
    auto built = CreateWorld(scenario, 7);
    REQUIRE(built);
    auto &world = built.value;
    world.siege_equipment.resize(2);
    world.siege_equipment[1] = world.siege_equipment[0];
    auto &first = world.siege_equipment[0];
    first.pose = {{west - SiegeExteriorLadderRunM, landing.y, 0.f}, 0.f};
    first.siege_segment = SiegeSegmentAt(world, landing);
    REQUIRE(SiegeSegmentIntact(world, first.siege_segment));
    first.phase = SiegeEquipmentPhase::Emplaced;

    auto &second = world.siege_equipment[1];
    second.pose = {{west - 15.f, landing.y, 0.f}, 0.f};
    const GridNavigationService nav(world.scenario.obstacles, 1.f, 161, 109, {-80.f, -54.f, 0.f});
    PlanFortressLadder(world, nav, {});
    REQUIRE(second.crew_regiment == RegimentId{1});
    REQUIRE(SiegeSegmentIntact(world, second.siege_segment));
    CHECK(Distance(SiegeSegmentAimPoint(world, first.siege_segment),
                   SiegeSegmentAimPoint(world, second.siege_segment)) >= 8.f);
}

TEST_CASE("fortress.palaepaphos rams open the staggered doors in order") {
    auto scenario = RamApproachScenario();
    const MarchField field{200, 122};
    scenario.fortress = MarchFortressLayout(field, MarchTerrain::Palaepaphos);
    auto &fort = *scenario.fortress;
    fort.defending_team = 1;
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.obstacles = MarchObstacles(MarchTerrain::Palaepaphos, field);
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;
    const auto gate_spec = std::ranges::find(scenario.siege_segments, SiegeSegmentKind::OuterGate,
                                             &SiegeSegmentSpec::kind);
    REQUIRE(gate_spec != scenario.siege_segments.end());
    const auto gate = gate_spec->bounds;
    const float gate_y = (gate.min_y + gate.max_y) * .5f;
    const float west = fort.center.x - fort.half_width;
    scenario.regiments[0].pose.position = {west - 30.f, gate_y, 0.f};
    scenario.regiments[1].pose.position = {fort.center.x + 7.f, gate_y + 15.f, 0.f};
    for (auto &soldier : scenario.units)
        soldier.pose = scenario.regiments[soldier.regiment.value - 1].pose;

    SUBCASE("a friendly company is holding the approach") {
        RegimentSpec blocker = scenario.regiments.front();
        blocker.id = {3};
        blocker.pose.position = {gate.min_x - 7.f, gate_y, 0.f};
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
    bool stranded = false;
    SUBCASE("the approach is clear") {}
    SUBCASE("the heavy ram lost its crew halfway through withdrawal") { stranded = true; }

    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &world = made.value;
    const auto ram_entry = std::ranges::find(world.siege_equipment, SiegeEquipmentKind::Ram,
                                             &SiegeEquipmentState::kind);
    REQUIRE(ram_entry != world.siege_equipment.end());
    auto &ram = *ram_entry;
    const auto gate_id = FortressOuterGateSegment(world);
    const auto inner_gate = FortressGateSegment(world);
    REQUIRE(gate_id);
    REQUIRE(inner_gate);
    REQUIRE(inner_gate != gate_id);
    auto light = std::ranges::find(ram_entry + 1, world.siege_equipment.end(),
                                  SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    REQUIRE(light != world.siege_equipment.end());
    const auto inner_start = world.siege_segments[inner_gate - 1].remaining_hits;
    GridNavigationService terrain(scenario.obstacles, .5f, 401, 245, {-100.f, -61.f, 0.f});
    bool large_struck = false;
    bool light_struck = false;
    bool restored_in_motion = false;
    bool lost_heavy_crew = false;
    for (int tick = 0; tick < 2800 && SiegeSegmentIntact(world, inner_gate); ++tick) {
        const auto before = world.scenario.obstacles.size();
        const auto large_pose = ram.pose;
        const auto light_pose = light->pose;
        const bool outer_intact = SiegeSegmentIntact(world, gate_id);
        REQUIRE(Step(world, {}, {}, terrain));
        if (world.scenario.obstacles.size() != before)
            terrain = GridNavigationService(world.scenario.obstacles, .5f, 401, 245, {-100.f, -61.f, 0.f});
        CAPTURE(world.tick);
        CHECK(Distance(large_pose.position, ram.pose.position) < .11f);
        CHECK(Distance(light_pose.position, light->pose.position) < .11f);
        if (outer_intact) {
            CHECK(light->pose == light_pose);
            CHECK(world.siege_segments[inner_gate - 1].remaining_hits == inner_start);
        }
        large_struck |= ram.phase == SiegeEquipmentPhase::Striking && ram.siege_segment == gate_id;
        light_struck |= light->phase == SiegeEquipmentPhase::Striking && light->siege_segment == inner_gate;
        if (stranded && !lost_heavy_crew && ram.phase == SiegeEquipmentPhase::Withdrawing) {
            // The authored full garrison battle stranded the frame with its nose against the masonry.
            ram.pose.position.x = gate.min_x - 5.31f;
            ram.phase = SiegeEquipmentPhase::Emplaced;
            ram.crew_regiment = {};
            ram.crew = {};
            ram.withdrawal_target.reset();
            lost_heavy_crew = true;
        }
        if (!restored_in_motion && light->phase == SiegeEquipmentPhase::Carrying && light_pose != light->pose) {
            auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
            REQUIRE(restored);
            CHECK(StateHash(restored.value) == StateHash(world));
            restored_in_motion = true;
        }
    }
    CAPTURE(ram.pose.position.x);
    CAPTURE(ram.pose.position.y);
    CAPTURE(int(ram.phase));
    CAPTURE(ram.siege_segment);
    CAPTURE(ram.crew_regiment.value);
    CAPTURE(light->pose.position.x);
    CAPTURE(light->pose.position.y);
    CAPTURE(int(light->phase));
    CAPTURE(FindRegiment(world, {1})->pose.position.x);
    CAPTURE(FindRegiment(world, {1})->pose.position.y);
    CHECK(large_struck);
    CHECK(light_struck);
    CHECK(restored_in_motion);
    REQUIRE_FALSE(SiegeSegmentIntact(world, gate_id));
    REQUIRE_FALSE(SiegeSegmentIntact(world, inner_gate));
    CHECK(std::ranges::find(world.scenario.obstacles, gate) == world.scenario.obstacles.end());
    CHECK_FALSE(ram.crew_regiment);
    CHECK(ram.phase == SiegeEquipmentPhase::Emplaced);
    for (int tick = 0; tick < 240 && light->crew_regiment; ++tick)
        REQUIRE(Step(world, {}, {}, terrain));
    REQUIRE(light->phase == SiegeEquipmentPhase::Emplaced);

    auto entrant = *FindRegiment(world, {1});
    auto defender = *FindRegiment(world, {2});
    defender.formation.columns = 4;
    entrant.pose = {{west - 17.f, gate_y, 0.f}, 0.f};
    defender.pose = {{west + 13.f, gate_y + 5.f, 0.f}, Pi};
    CHECK(FindFortressTransitRoute(world, entrant, {defender.pose.position, 0.f}).status == Status::Ok);
    CHECK(FindFortressTransitRoute(world, defender, {entrant.pose.position, Pi}).status == Status::Ok);
}

TEST_CASE("fortress.ram has priority through a player-ordered company holding its route") {
    auto scenario = RamApproachScenario();
    const auto &fort = *scenario.fortress;
    const float west = fort.center.x - fort.half_width;
    scenario.regiments[0].pose = {{west - 30.f, 0.f, 0.f}, 0.f};
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;
    for (auto &soldier : scenario.units)
        soldier.pose = scenario.regiments[soldier.regiment.value - 1].pose;
    RegimentSpec blocker = scenario.regiments.front();
    blocker.id = {3};
    blocker.pose.position = {west - 10.f, 0.f, 0.f};
    blocker.formation.columns = 8;
    scenario.regiments.push_back(blocker);
    for (uint32_t id = 25; id <= 48; ++id) {
        UnitSpec soldier;
        soldier.id = {id};
        soldier.regiment = blocker.id;
        soldier.pose = blocker.pose;
        soldier.archer = true;
        soldier.ammunition = 0;
        scenario.units.push_back(soldier);
    }

    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &world = made.value;
    const auto gate_id = FortressGateSegment(world);
    REQUIRE(gate_id);
    const auto gate = scenario.siege_segments[gate_id - 1].bounds;
    auto &ram = world.siege_equipment[1];
    ram.pose.position = {west - 24.f, 0.f, 0.f};
    const GridNavigationService terrain(scenario.obstacles, .5f, 321, 217, {-80.f, -54.f, 0.f});
    Order hold;
    hold.recipient = blocker.id;
    hold.type = OrderType::Hold;
    hold.priority = PlayerOrderPriority;
    hold.player_direct = true;
    hold.point = blocker.pose.position;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);

    SUBCASE("a full rank holds the gate approach") {
        for (int tick = 0; tick < 1400 && SiegeSegmentIntact(world, gate_id); ++tick)
            REQUIRE(Step(world, {}, {}, terrain));
        CAPTURE(ram.pose.position.x);
        CAPTURE(world.tick);
        CHECK(world.tick < 900);
        CHECK(ram.pose.position.x > gate.min_x - 4.f);
        CHECK_FALSE(SiegeSegmentIntact(world, gate_id));
        const auto *held = FindRegiment(world, blocker.id);
        REQUIRE(held->order);
        CHECK(held->order->type == OrderType::Hold);
        CHECK(held->order->player_direct);
        CHECK(held->pose == blocker.pose);
    }

    SUBCASE("a player-ordered company is still marching across the ram's route") {
        auto *crossing = FindRegiment(world, blocker.id);
        crossing->pose = {{blocker.pose.position.x, -6.f, 0.f}, Pi * .5f};
        REQUIRE(ReformRegiment(world, crossing->id, crossing->formation) == Status::Ok);
        for (const auto id : crossing->units)
            FindUnit(world, id)->pose = FindUnit(world, id)->slot;
        const float departure = blocker.pose.position.x - 8.f;
        while (world.tick < 700 && ram.pose.position.x < departure)
            REQUIRE(Step(world, {}, {}, terrain));
        REQUIRE(ram.pose.position.x >= departure);
        Order march = hold;
        march.type = OrderType::MoveTo;
        march.point = {blocker.pose.position.x, 6.f, 0.f};
        march.facing = Pi * .5f;
        REQUIRE(SubmitOrder(world, march) == Status::Ok);

        for (int tick = 0; tick < 900 && SiegeSegmentIntact(world, gate_id); ++tick)
            REQUIRE(Step(world, {}, {}, terrain));
        CAPTURE(world.tick);
        CHECK_FALSE(SiegeSegmentIntact(world, gate_id));
        for (int tick = 0; tick < 160 && crossing->pose.position.y <= 4.f; ++tick)
            REQUIRE(Step(world, {}, {}, terrain));
        REQUIRE(crossing->order);
        CHECK(crossing->order->type == OrderType::MoveTo);
        CHECK(crossing->order->player_direct);
        CHECK(crossing->order->point == march.point);
        CHECK(crossing->pose.position.y > 4.f);
    }

    SUBCASE("a directly controlled officer stands in the withdrawal path") {
        REQUIRE(DamageSiegeSegment(world, gate_id, {1}, SiegeGateHits));
        REQUIRE_FALSE(SiegeSegmentIntact(world, gate_id));
        ram.pose = {{gate.min_x - 2.9f, 0.f, 0.f}, 0.f};
        ram.phase = SiegeEquipmentPhase::Withdrawing;
        ram.siege_segment = gate_id;
        ram.crew_regiment = {1};
        ram.crew = {{{2}, {3}, {4}, {5}}};
        ram.withdrawal_target = Pose{{gate.min_x - 3.65f, gate.max_y + 3.5f, 0.f}, -1.45f};
        for (int i = 0; i < 4; ++i)
            FindUnit(world, ram.crew[i])->pose.position = ram.pose.position +
                Vec3{i < 2 ? -.75f : .65f, i % 2 == 0 ? -1.f : 1.f, 0.f};
        REQUIRE(AcquireControl(world, {1}) == Status::Ok);
        auto *officer = FindUnit(world, {1});
        officer->pose.position = {gate.min_x - 3.65f, gate.max_y + 2.5f, 0.f};
        const auto original = officer->pose.position;
        float quickest_step = 0.f;
        for (int tick = 0; tick < 240 && ram.crew_regiment; ++tick) {
            const auto before = officer->pose.position;
            REQUIRE(Step(world, {}, {}, terrain));
            quickest_step = std::max(quickest_step, Distance(before, officer->pose.position));
        }
        CAPTURE(quickest_step);
        CAPTURE(world.tick);
        CHECK(world.tick < 160);
        CHECK(RamClearsGate(ram.pose, gate));
        CHECK(Distance(ram.pose.position, {gate.min_x - 3.65f, gate.max_y + 3.5f, 0.f}) < .1f);
        CHECK(Distance(officer->pose.position, original) > .3f);
        CHECK(quickest_step < .3f);
        CHECK(officer->control == ControlMode::PlayerControlled);
    }
}

TEST_CASE("fortress.nearby infantry claim ram when a friendly regiment holds all gate stations") {
    auto scenario = RamApproachScenario();
    const float west = scenario.fortress->center.x - scenario.fortress->half_width;
    scenario.regiments.front().pose.position = {west - 26.f, 0.f, 0.f};
    for (auto &soldier : scenario.units)
        soldier.pose = scenario.regiments[soldier.regiment.value - 1].pose;
    auto blocker = scenario.regiments.front();
    blocker.id = {3};
    blocker.pose.position = {west - 8.f, scenario.fortress->center.y, 0.f};
    blocker.formation.columns = 8;
    scenario.regiments.push_back(blocker);
    for (uint32_t id = 25; id <= 88; ++id) {
        UnitSpec soldier;
        soldier.id = {id};
        soldier.regiment = blocker.id;
        soldier.pose = blocker.pose;
        scenario.units.push_back(soldier);
    }
    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &world = made.value;
    auto &ram = world.siege_equipment[1];
    ram.pose.position = {west - 24.f, 0.f, 0.f};
    const GridNavigationService terrain(scenario.obstacles, .5f, 321, 217, {-80.f, -54.f, 0.f});
    ++world.tick;
    PlanFortressRam(world, terrain, {{3}});
    CHECK(ram.phase == SiegeEquipmentPhase::Carrying);
    CHECK(ram.crew_regiment == RegimentId{1});
}

TEST_CASE("fortress.routine orders cannot take over an autonomous siege escort after it reaches its station") {
    auto scenario = RamApproachScenario();
    const float west = scenario.fortress->center.x - scenario.fortress->half_width;
    scenario.regiments[0].pose.position = {west - 7.f, 0.f, 0.f};
    scenario.regiments[1].pose.position = {west + 6.f, 0.f, 0.f};
    scenario.officers.front().tactic_mind = 1.f;
    for (auto &soldier : scenario.units)
        soldier.pose = scenario.regiments[soldier.regiment.value - 1].pose;
    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &world = made.value;
    size_t index = 1;
    auto phase = SiegeEquipmentPhase::Carrying;
    SUBCASE("ram is still moving up") {}
    SUBCASE("ram is striking") {
        phase = SiegeEquipmentPhase::Striking;
    }
    SUBCASE("ladder is still moving up") {
        index = 0;
    }
    SUBCASE("ladder is rising") {
        index = 0;
        phase = SiegeEquipmentPhase::Raising;
    }
    auto &equipment = world.siege_equipment[index];
    auto *company = FindRegiment(world, {1});
    equipment.phase = phase;
    equipment.crew_regiment = company->id;
    equipment.crew = index == 0 ? std::array<UnitId, 4>{{{2}, {3}, {}, {}}}
                               : std::array<UnitId, 4>{{{2}, {3}, {4}, {5}}};
    equipment.siege_segment = index == 0 ? 1u : FortressGateSegment(world);
    REQUIRE(equipment.siege_segment);
    Order escort;
    escort.id = {world.next_order_id++};
    escort.recipient = company->id;
    escort.type = OrderType::MoveTo;
    escort.priority = PlayerOrderPriority - 1;
    escort.point = company->pose.position;
    escort.status = OrderStatus::Completed;
    company->order = escort;
    equipment.approach_order = escort.id;
    const GridNavigationService terrain(scenario.obstacles, .5f, 321, 217, {-80.f, -54.f, 0.f});
    Order routine;
    routine.recipient = company->id;
    routine.type = OrderType::Hold;
    routine.point = company->pose.position;
    REQUIRE(SubmitOrder(world, routine) == Status::Ok);
    REQUIRE(Step(world, {}, {}, terrain));
    CHECK(equipment.phase == phase);
    CHECK(equipment.approach_order == escort.id);
    REQUIRE(company->order);
    CHECK(company->order->id == escort.id);
    CHECK(company->order->status == OrderStatus::Completed);
    CHECK(IsHolding(company->ai_action));
    REQUIRE(Step(world, {}, {}, terrain));
    CHECK(equipment.phase == phase);
    CHECK(company->pose.position == escort.point);

    auto player = routine;
    player.player_direct = true;
    player.priority = PlayerOrderPriority;
    REQUIRE(SubmitOrder(world, player) == Status::Ok);
    REQUIRE(Step(world, {}, {}, terrain));
    CHECK(equipment.phase == SiegeEquipmentPhase::Parked);
    REQUIRE(company->order);
    CHECK(company->order->player_direct);
}

TEST_CASE("fortress.officer interaction selects an available ladder or an owned operable one") {
    const auto scenario = RamApproachScenario();
    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &world = made.value;
    REQUIRE(world.siege_equipment.size() == 2);
    world.siege_equipment.push_back(world.siege_equipment.front());
    auto &first = world.siege_equipment[0];
    auto &second = world.siege_equipment[2];
    second.pose = FindRegiment(world, {1})->pose;
    first.pose.position = second.pose.position + Vec3{1.f, 0.f, 0.f};
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    auto *officer = FindUnit(world, {1});
    officer->pose = second.pose;
    const auto choose_ladder = [&] {
        return ChooseFortressEquipment(world, officer->id, {1}, SiegeEquipmentKind::Ladder);
    };
    CHECK(choose_ladder().pickup == 3);
    SUBCASE("the original ladder is emplaced") {
        first.phase = SiegeEquipmentPhase::Emplaced;
    }
    SUBCASE("the original ladder is already held") {
        first.phase = SiegeEquipmentPhase::Carrying;
        first.crew_regiment = {2};
    }
    auto choice = choose_ladder();
    CHECK(choice.pickup_status == FortressPickupStatus::Ready);
    CHECK(choice.operation == 0);
    REQUIRE(choice.pickup == 3);
    Command command;
    command.kind = CommandKind::ClaimSiegeEquipment;
    command.unit = officer->id;
    command.regiment = {1};
    command.siege_segment = choice.pickup;
    REQUIRE(HandleFortressEquipmentCommand(world, command) == Status::Ok);
    const auto west = scenario.fortress->center.x - scenario.fortress->half_width;
    second.pose = {{west - 2.45f, scenario.fortress->center.y - 7.5f, 0.f}, 0.f};
    officer->pose = second.pose;
    for (size_t i = 0; i < 2; ++i)
        FindUnit(world, second.crew[i])->pose.position = second.pose.position +
            Vec3{i == 0 ? -1.35f : 1.35f, i == 0 ? -1.f : 1.f, 0.f};
    choice = choose_ladder();
    REQUIRE(choice.operation == 3);
    command.kind = CommandKind::OperateSiegeEquipment;
    command.siege_segment = choice.operation;
    REQUIRE(HandleFortressEquipmentCommand(world, command) == Status::Ok);
    CHECK(second.phase == SiegeEquipmentPhase::Raising);

    const auto ram = ChooseFortressEquipment(world, officer->id, {1}, SiegeEquipmentKind::Ram);
    CHECK(ram.pickup_status == FortressPickupStatus::Ready);
    CHECK(ram.pickup == 2);
    CHECK(ram.operation == 0);
}

TEST_CASE("fortress.ram right of way still stops for terrain and defenders at the edge of its width") {
    const auto scenario = RamApproachScenario();
    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &world = made.value;
    auto &ram = world.siege_equipment[1];
    ram.phase = SiegeEquipmentPhase::Carrying;
    ram.crew_regiment = {1};
    ram.crew = {{{2}, {3}, {4}, {5}}};
    const auto start = ram.pose.position;
    auto *escort = FindRegiment(world, ram.crew_regiment);
    escort->pose.position = start + Vec3{8.f, 0.f, 0.f};
    for (int i = 0; i < 4; ++i)
        FindUnit(world, ram.crew[i])->pose.position = start +
            Vec3{i < 2 ? -.75f : .65f, i % 2 == 0 ? -1.f : 1.f, 0.f};

    SUBCASE("a barrier intersects the flank, leaving the centerline clear") {
        world.scenario.obstacles.push_back({start.x + 3.3f, start.y + .85f, start.x + 4.f, start.y + 2.5f});
    }
    SUBCASE("a defender is standing at the flank") {
        FindUnit(world, {13})->pose.position = start + Vec3{3.55f, .9f, 0.f};
    }
    const auto defender = FindUnit(world, {13})->pose.position;
    AdvanceEquipment(world, 80);
    CHECK(ram.pose.position.x > start.x + .05f);
    CHECK(ram.pose.position.x < start.x + .4f);
    CHECK(FindUnit(world, {13})->pose.position == defender);
}

namespace {
Scenario ReliefCompanyScenario() {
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
    return scenario;
}
}

TEST_CASE("fortress.a nearby player company taking the ladder supplies its own carriers") {
    auto made = CreateWorld(ReliefCompanyScenario(), 7);
    REQUIRE(made);
    auto &world = made.value;
    const auto &relief = *FindRegiment(world, {3});
    REQUIRE(AcquireControl(world, {25}) == Status::Ok);
    auto &ladder = world.siege_equipment.front();
    ladder.phase = SiegeEquipmentPhase::Carrying;
    ladder.crew_regiment = {1};
    ladder.crew = {{{2}, {3}, {4}, {5}}};
    ladder.siege_segment = 1;
    ladder.pose = relief.pose;
    const auto previous = ladder.crew;
    for (auto id : previous)
        FindUnit(world, id)->pose = ladder.pose;
    REQUIRE(ValidateFortressEquipment(world));
    Command claim;
    claim.kind = CommandKind::ClaimSiegeEquipment;
    claim.unit = {25};
    claim.regiment = relief.id;
    claim.siege_segment = 1;
    REQUIRE(HandleFortressEquipmentCommand(world, claim) == Status::Ok);
    CHECK(ValidateFortressEquipment(world));
    for (auto id : previous)
        CHECK(FindUnit(world, id)->control == ControlMode::Returning);
    for (auto id : ladder.crew) {
        REQUIRE(id);
        CHECK(FindUnit(world, id)->regiment == relief.id);
        CHECK(FindUnit(world, id)->control == ControlMode::FormationControlled);
    }
}

TEST_CASE("fortress.a player can take over an autonomous ram pickup with another company") {
    auto scenario = ReliefCompanyScenario();
    const auto &relief = scenario.regiments.back();
    const auto west = scenario.fortress->center.x - scenario.fortress->half_width;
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
    bool entered = false, first_landed = false, second_landed = false;
    for (int tick = 0; tick < 600 && (!entered || !first_landed || !second_landed); ++tick) {
        REQUIRE(Step(world, {}, {}, terrain));
        first_landed |= FindUnit(world, {2})->pose.position.z == fort.walk_height;
        second_landed |= FindUnit(world, {3})->pose.position.z == fort.walk_height;
        entered |= std::ranges::any_of(world.units, [&](const UnitState &unit) {
            return unit.alive && unit.regiment == RegimentId{1} && unit.pose.position.z == 0.f &&
                unit.id != UnitId{2} && unit.id != UnitId{3} && unit.pose.position.x > gate.max_x + 1.f;
        });
    }
    CHECK(entered);
    CHECK(first_landed);
    CHECK(second_landed);
}

TEST_CASE("fortress.exterior ladder infantry reach and strike a tower defender after landing") {
    auto scenario = test::Duel();
    const MarchField field{200, 122};
    scenario.fortress = MarchFortressLayout(field, MarchTerrain::Palaepaphos);
    auto &fort = *scenario.fortress;
    fort.defending_team = 1;
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.obstacles = MarchObstacles(MarchTerrain::Palaepaphos, field);
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;

    bool gatehouse = false;
    bool broken_walk = false;
    bool player_hold = false;
    bool ordered_attack = false;
    bool target_company = false;
    bool occupied_roof_landing = false;
    SUBCASE("the adjacent tower is reachable") {}
    SUBCASE("the gatehouse roof is reachable") { gatehouse = true; }
    SUBCASE("a roof defender occupies the ladder head") { occupied_roof_landing = true; }
    SUBCASE("a breach cuts off the tower") { broken_walk = true; }
    SUBCASE("a player hold stops the advance from the landing") { player_hold = true; }
    SUBCASE("a player melee order names the roof archer") { ordered_attack = true; }
    SUBCASE("a player melee order names the roof garrison") { ordered_attack = target_company = true; }

    const Vec3 tower = MarchFortressTowers(fort)[1];
    const Vec3 foot{tower.x - SiegeExteriorLadderRunM, tower.y - 6.f, fort.center.z};
    const Vec3 landing{tower.x, foot.y, fort.center.z + fort.walk_height};
    scenario.regiments[0].pose = {foot - Vec3{1.f, 0.f, 0.f}, 0.f};
    scenario.regiments[1].wall_detachment = true;
    const Vec3 defender_post = occupied_roof_landing ? FortressRoofLadders(fort)[3].second : gatehouse
        ? MarchPalaepaphosCourt(fort)->Point(1.25f, -5.f) + Vec3{0.f, 0.f, MarchFortressGateWalkHeight(fort)}
        : tower + Vec3{.5f, .5f, MarchFortressTowerWalkHeight(fort)};
    scenario.regiments[1].pose = {defender_post, Pi};

    auto &climber = scenario.units[0];
    climber.pose = scenario.regiments[0].pose;
    climber.health = 100.f;
    climber.weapon.base_accuracy = 1.f;
    auto &archer = scenario.units[1];
    archer.pose = scenario.regiments[1].pose;
    archer.archer = true;
    archer.ranged_weapon = RangedWeapon::Bow;
    archer.weapon.damage = .1f;
    archer.health = 100.f;


    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    if (broken_walk) {
        const auto breach = SiegeSegmentAt(world, {tower.x, tower.y - 4.f, landing.z});
        REQUIRE(breach);
        REQUIRE(DamageSiegeSegment(world, breach, climber.id, SiegeWallHits));
    }
    auto &ladder = world.siege_equipment.emplace_back();
    ladder.kind = SiegeEquipmentKind::Ladder;
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.pose = {foot, 0.f};
    ladder.siege_segment = SiegeSegmentAt(world, landing);
    REQUIRE(SiegeSegmentIntact(world, ladder.siege_segment));
    ladder.crew_regiment = {1};
    ladder.crew = {climber.id, {}};
    REQUIRE(ValidateFortressEquipment(world));

    const GridNavigationService terrain(world.scenario.obstacles, 1.f, 201, 123, {-100.f, -61.f, 0.f});
    bool climbed = false;
    bool landed = false;
    const auto roof_ladders = FortressRoofLadders(fort);
    bool used_roof_ladder = false;
    bool reached_roof = false;
    bool hit_archer = false;
    std::optional<Vec3> held_position;
    bool order_issued = false;
    for (int tick = 0; tick < 400 && !hit_archer; ++tick) {
        REQUIRE(Step(world, {}, {}, terrain));
        const auto position = FindUnit(world, climber.id)->pose.position;
        climbed |= position.z > fort.center.z && position.z < landing.z;
        landed |= climbed && position.z == landing.z && CanStandOnFortressDeck(world, position);
        if (landed && (player_hold || ordered_attack) && !order_issued) {
            Order order;
            order.recipient = {1};
            order.type = player_hold ? OrderType::HoldLine : OrderType::MeleeAssault;
            order.point = player_hold ? position : archer.pose.position;
            if (ordered_attack && target_company)
                order.target_regiment = archer.regiment;
            else if (ordered_attack)
                order.target_unit = archer.id;
            order.priority = PlayerOrderPriority;
            order.player_direct = true;
            order.created_tick = order.delivery_tick = world.tick;
            REQUIRE(SubmitOrder(world, order) == Status::Ok);
            order_issued = true;
            if (player_hold)
                held_position = position;
        }
        if (held_position)
            CHECK(position == *held_position);
        used_roof_ladder |= landed && std::ranges::any_of(roof_ladders, [&](const auto &link) {
            const auto &[lower, upper] = link;
            if (position.z <= lower.z || position.z >= upper.z)
                return false;
            const auto fraction = (position.z - lower.z) / (upper.z - lower.z);
            return Distance(position, lower + (upper - lower) * fraction) < .002f;
        });
        reached_roof |= landed && position.z == archer.pose.position.z &&
            FortressDeckMeleePath(world, position, archer.pose.position);
        hit_archer = std::ranges::any_of(world.events, [&](const BattleEvent &event) {
            return event.kind == EventKind::Hit && event.source == climber.id &&
                event.target == archer.id && !event.projectile && event.amount > 0.f;
        });
    }
    REQUIRE(climbed);
    REQUIRE(landed);
    const bool should_reach = !broken_walk && !player_hold;
    if (should_reach)
        CHECK(used_roof_ladder);
    CHECK(reached_roof == should_reach);
    CHECK(hit_archer == should_reach);
    CHECK((FindUnit(world, archer.id)->health < archer.health) == should_reach);
}


TEST_CASE("fortress.deck files remain separate from ground formation movement") {
    auto scenario = test::Duel(2);
    const MarchField field{200, 122};
    scenario.fortress = MarchFortressLayout(field, MarchTerrain::Palaepaphos);
    auto &fort = *scenario.fortress;
    fort.defending_team = 1;
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.obstacles = MarchObstacles(MarchTerrain::Palaepaphos, field);
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;
    scenario.rules.individual_rout = true;
    const Vec3 corner = MarchFortressTowers(fort)[1];
    const Vec3 deck{corner.x, corner.y - 6.f, fort.walk_height};
    const Vec3 ground{deck.x - 4.f, deck.y, fort.center.z};
    scenario.regiments[0].pose = {ground, Pi};
    scenario.regiments[0].formation.columns = 1;
    scenario.regiments[1].pose = {ground - Vec3{.65f, 0.f, 0.f}, 0.f};
    scenario.regiments[1].formation.columns = 1;
    scenario.units[0].pose = {ground, Pi};
    scenario.units[1].pose = {deck, 0.f};
    scenario.units[2].pose = scenario.regiments[1].pose;
    auto defender = scenario.regiments[1];
    defender.id = {3};
    defender.wall_detachment = true;
    defender.pose = {deck + Vec3{0.f, .9f, 0.f}, -Pi / 2.f};
    scenario.regiments.push_back(defender);
    scenario.units[3].regiment = defender.id;
    scenario.units[3].pose = defender.pose;

    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    auto &company = *FindRegiment(world, {1});
    auto &detached = *FindUnit(world, {2});

    SUBCASE("ground melee leaves a holding deck file in place") {
        company.order = Order{.recipient = company.id, .type = OrderType::HoldLine,
            .priority = PlayerOrderPriority, .status = OrderStatus::Active, .player_direct = true};
        company.ai_action = OrderType::HoldLine;
        const auto initial = detached.pose;
        AdvanceFormations(world, .05f);
        REQUIRE(company.melee_engaged);
        CHECK(detached.pose == initial);
    }

    SUBCASE("ground routing excludes the deck file from the formation's center") {
        company.panic = true;
        company.individual_routing = true;
        company.rout_to_rally = true;
        company.route = {{ground, Pi}, {ground - Vec3{5.f, 0.f, 0.f}, Pi}};
        const auto ground_before = FindUnit(world, {1})->pose.position;
        AdvanceFormations(world, .05f);
        CHECK(FindUnit(world, {1})->pose.position.x < ground_before.x);
        CHECK(company.pose.position.z == fort.center.z);
        CHECK(detached.pose.position.z == deck.z);
    }
}
