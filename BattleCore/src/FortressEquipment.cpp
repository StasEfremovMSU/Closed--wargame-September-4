#include "Heroism.h"
#include "battle/FortressEquipment.h"

#include "Fortress.h"
#include "FortressBodies.h"
#include "LocalMelee.h"
#include "PassageTraffic.h"
#include "battle/Control.h"
#include "battle/FortressSiege.h"
#include "battle/Formation.h"
#include "battle/MarchMission.h"
#include "battle/Navigation.h"
#include <limits>
#include <numeric>
#include <tuple>

namespace battle {
bool IsPalaepaphosLightRam(const World &world, const SiegeEquipmentState &equipment) {
    if (equipment.kind != SiegeEquipmentKind::Ram || !world.scenario.fortress ||
        world.scenario.fortress->castle_town || world.scenario.fortress->gate_y_offset <= 0.f)
        return false;
    const auto first = std::ranges::find(world.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    return first != world.siege_equipment.end() && &equipment != &*first &&
        MarchPalaepaphosCourt(*world.scenario.fortress).has_value();
}

namespace {
constexpr float CommandRange = 8.f;
constexpr float CrewRange = 11.f;
constexpr float DaykanReserveRamCrewRange = 22.f;
constexpr float DaykanReserveRamCompanyRange = 25.f;
constexpr float RamDistance = 3.f;
constexpr float PlacementRadius = 3.2f;
constexpr float EquipmentSpeed = 1.5f;
constexpr float EquipmentStep = EquipmentSpeed * .05f;
constexpr float CarryOffset = 3.2f;
constexpr float StationTolerance = .6f;
constexpr Tick PickupTimeout = 2400;
constexpr Tick RamRetryTicks = 80;
constexpr Tick CourtRamRecruitTicks = 40;
constexpr size_t DaykanRamPickupProbesPerRetry = 4;
constexpr float EquipmentRecruitRange = 35.f;
constexpr float LadderAssaultRange = 18.f;
constexpr int EquipmentOrderPriority = PlayerOrderPriority - 1;
constexpr Tick RamWithdrawalTimeout = 240;
constexpr float RamWithdrawalTurnStep = .10f;
// FortRam's mesh origin is behind its bounding-box centre.
constexpr float RamFrontM = 2.98f;
constexpr float RamRearM = 2.16f;
constexpr FormationFootprint RamFootprint{2.28f, RamFrontM + RamRearM};
constexpr float RamWithdrawalStepM = .105f;
constexpr float RamParkingShoulder = 3.5f;
constexpr float CrewCollisionWidth = .45f;
constexpr float CrewStationSide = 1.f;
constexpr float LadderCarryRow = 1.35f;
constexpr float LadderLaneOffset = .38f;
constexpr FormationFootprint ReserveLadderFootprint{
    2.f * CrewStationSide + CrewCollisionWidth, 2.f * LadderCarryRow + CrewCollisionWidth};

float RamScale(const World &world, const SiegeEquipmentState &ram) {
    return IsPalaepaphosLightRam(world, ram) ? PalaepaphosLightRamScale : 1.f;
}

FormationFootprint RamHull(float scale) {
    return {RamFootprint.width_m * scale, RamFootprint.depth_m * scale};
}

std::optional<PalaepaphosCourt> TwoGateCourt(const World &world) {
    if (!world.scenario.fortress || world.scenario.fortress->castle_town || !FortressOuterGateSegment(world))
        return {};
    return MarchPalaepaphosCourt(*world.scenario.fortress);
}

template<class WorldView> auto DaykanReserveBegin(WorldView &w) {
    if (!w.scenario.fortress || !w.scenario.fortress->castle_town)
        return w.siege_equipment.end();
    const auto first = std::ranges::find(w.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    if (first == w.siege_equipment.end())
        return first;
    return std::find_if(first + 1, w.siege_equipment.end(), [](const auto &device) {
        return device.kind == SiegeEquipmentKind::Ram;
    });
}

bool DaykanReserveEquipment(const World &w, const SiegeEquipmentState &device) {
    // The reserve ram starts a suffix appended after the original Daykan devices.
    // Its position in the persisted equipment list keeps the identity through pickup, loss and replay.
    const auto reserve = DaykanReserveBegin(w);
    return reserve != w.siege_equipment.end() && &device >= &*reserve &&
        &device < w.siege_equipment.data() + w.siege_equipment.size();
}

bool ReserveInsideCurtain(const World &w, const SiegeEquipmentState &device) {
    const auto &fort = *w.scenario.fortress;
    return InDaykanOuterCurtain(fort, device.pose.position, fort.wall_half_thickness);
}

const SiegeEquipmentState *Device(const World &w, uint32_t id) {
    return id > 0 && id <= w.siege_equipment.size() ? &w.siege_equipment[id - 1] : nullptr;
}

const OfficerSpec *PickupOfficer(const World &w, UnitId unit) {
    const auto officer = std::ranges::find(w.officers, unit, &OfficerSpec::unit);
    return officer == w.officers.end() ? nullptr : &*officer;
}

bool Authorized(const World &w, const Command &command) {
    const auto *officer = FindUnit(w, command.unit);
    const auto *regiment = FindRegiment(w, command.regiment);
    if (!w.scenario.fortress || !officer || !officer->alive || officer->id != w.controlled ||
        officer->control != ControlMode::PlayerControlled || !regiment || regiment->panic ||
        !IsSiegeAttacker(w, regiment->team) || UnitTeam(w, *officer) != regiment->team)
        return false;
    return w.scenario.rules.local_player_signals
        ? AssessLocalSignal(w, officer->id, regiment->id).status == LocalSignalStatus::Ready
        : CanCommandRegiment(w, officer->id, regiment->id);
}

constexpr size_t ClimbingLanes = 2;

size_t MinimumCrew(SiegeEquipmentKind kind) {
    return kind == SiegeEquipmentKind::Ladder ? 2 : 4;
}

bool AvailableCrewMember(const World &w, const UnitState &soldier) {
    return soldier.alive && soldier.speed > 0.f && soldier.control == ControlMode::FormationControlled &&
        soldier.troop != UnitTroop::Mounted && soldier.platform == BattlePlatform::None &&
        !soldier.archer && !soldier.skirmisher && !soldier.skirmisher_returning &&
        !IsSiegeEquipmentCrew(w, soldier.id) && !PickupOfficer(w, soldier.id);
}

size_t AvailableCrewCount(const World &w, const RegimentState &regiment) {
    return size_t(std::ranges::count_if(regiment.units, [&](UnitId id) {
        const auto *soldier = FindUnit(w, id);
        return soldier && AvailableCrewMember(w, *soldier);
    }));
}

bool FootEquipmentCompany(const World &w, const RegimentState &regiment) {
    return std::ranges::none_of(regiment.units, [&](UnitId id) {
        const auto *soldier = FindUnit(w, id);
        return soldier && (soldier->troop == UnitTroop::Mounted || soldier->platform != BattlePlatform::None);
    });
}

float GroundSweep(const World &w, Pose from, Pose to, float width);
float GroundSweep(const World &w, Pose from, Pose to, FormationFootprint footprint);

bool WorkingCarrier(const World &world, UnitId id) {
    const auto *person = FindUnit(world, id);
    return person && person->alive && person->control == ControlMode::FormationControlled;
}

std::array<UnitId, 4> FindLadderCrew(const World &w, const RegimentState &regiment,
                                  const SiegeEquipmentState &ladder, std::array<UnitId, 4> crew = {});

std::array<UnitId, 4> FindCrew(const World &w, const RegimentState &regiment, const SiegeEquipmentState &equipment,
                              float reach = CrewRange) {
    if (equipment.kind == SiegeEquipmentKind::Ladder)
        return FindLadderCrew(w, regiment, equipment);
    std::array<UnitId, 4> result{};
    std::vector<std::pair<float, UnitId>> candidates;
    for (const auto id : regiment.units) {
        const auto *soldier = FindUnit(w, id);
        if (!soldier || !AvailableCrewMember(w, *soldier) || soldier->pose.position.z != equipment.pose.position.z)
            continue;
        const float distance = Distance(soldier->pose.position, equipment.pose.position);
        const Pose station{equipment.pose.position, soldier->pose.yaw};
        if (distance > reach || GroundSweep(w, soldier->pose, station, CrewCollisionWidth) < .999f)
            continue;
        if (distance > CrewRange && std::ranges::any_of(w.regiments, [&](const RegimentState &enemy) {
            return enemy.team != regiment.team && !enemy.units.empty() &&
                std::abs(enemy.pose.position.z - station.position.z) < .18f &&
                SweepLimit(soldier->pose, station, {CrewCollisionWidth, CrewCollisionWidth}, enemy.pose,
                           Footprint(enemy)) < .999f;
        }))
            continue;
        candidates.emplace_back(distance, id);
    }
    std::ranges::sort(candidates);
    const auto count = MinimumCrew(equipment.kind);
    if (candidates.size() >= count)
        for (size_t i = 0; i < count; ++i)
            result[i] = candidates[i].second;
    return result;
}

size_t AssignedCount(const std::array<UnitId, 4> &crew) {
    return size_t(std::ranges::count_if(crew, [](UnitId id) { return bool(id); }));
}

void PickupEvent(World &w, const SiegeEquipmentState &equipment, UnitId source, EventKind kind,
                 std::string_view reason) {
    w.events.push_back({{w.next_event_id++}, w.tick, kind, source, {}, equipment.crew_regiment,
        0.f, std::string(reason)});
    w.events.back().siege_segment = uint32_t(&equipment - w.siege_equipment.data() + 1);
}

void AssignCrew(World &w, SiegeEquipmentState &equipment, std::array<UnitId, 4> crew, UnitId officer) {
    equipment.crew = crew;
    equipment.phase = SiegeEquipmentPhase::Carrying;
    equipment.phase_started = w.tick;
    equipment.approach_order = {};
    PickupEvent(w, equipment, officer, EventKind::OrderChanged, FortressPickupClaimed);
}

bool AutonomousRam(const SiegeEquipmentState &equipment) {
    // The automatic crew reserves the gate while approaching and carrying. When
    // striking, its escort order distinguishes it from manual operation.
    return equipment.kind == SiegeEquipmentKind::Ram && equipment.siege_segment &&
        (equipment.phase != SiegeEquipmentPhase::Striking || equipment.approach_order) &&
        equipment.crew_regiment;
}

bool AutonomousLadder(const SiegeEquipmentState &equipment) {
    return equipment.kind == SiegeEquipmentKind::Ladder && equipment.siege_segment && equipment.crew_regiment &&
        (equipment.phase == SiegeEquipmentPhase::Approaching || equipment.phase == SiegeEquipmentPhase::Carrying ||
            (equipment.phase == SiegeEquipmentPhase::Raising && equipment.approach_order));
}

bool PlayerCanTakeEquipment(const SiegeEquipmentState &equipment) {
    return (AutonomousLadder(equipment) || AutonomousRam(equipment)) &&
        (equipment.phase == SiegeEquipmentPhase::Approaching || equipment.phase == SiegeEquipmentPhase::Carrying);
}

void CancelEquipmentOrder(World &w, const SiegeEquipmentState &equipment) {
    if (!equipment.approach_order)
        return;
    std::erase_if(w.pending_orders, [&](const auto &order) { return order.id == equipment.approach_order; });
    auto *regiment = FindRegiment(w, equipment.crew_regiment);
    if (regiment && regiment->order && regiment->order->id == equipment.approach_order &&
        regiment->order->status == OrderStatus::Active) {
        regiment->order->status = OrderStatus::Cancelled;
        regiment->route.clear();
        regiment->waypoint = 0;
        regiment->decision_tick = 0;
    }
}

std::optional<Pose> FindPickupApproach(const World &w, const RegimentState &regiment,
                                      const SiegeEquipmentState &equipment, const NavigationService &nav,
                                      bool short_approach = false, bool allow_detour = true) {
    const auto offset = regiment.pose.position - equipment.pose.position;
    const float bearing = std::atan2(offset.y, offset.x);
    constexpr float angles[] = {0.f, .25f, -.25f, .5f, -.5f, .75f, -.75f, 1.f};
    const float speed = FormationTravelSpeed(w, regiment, OrderType::MoveTo, MovementPace::Walk);
    if (speed <= 0.f)
        return {};
    std::optional<Pose> best;
    float best_seconds = std::numeric_limits<float>::max();
    if (short_approach) {
        // The formation centre is not a carrier. Leave enough distance for even the rear files
        // to reach their stations after the formation stops.
        std::optional<Pose> detour;
        const auto size = Footprint(regiment);
        for (const float angle : {0.f, .25f, -.25f, .5f, -.5f, .75f, -.75f, 1.f}) {
            const auto goal = equipment.pose.position + Forward(bearing + angle * Pi) * 5.f;
            const Pose destination{goal, regiment.pose.yaw};
            if (!FormationTerrainFits(w, destination, size) ||
                !FormationMarchArrivalClear(w, regiment, destination) ||
                GroundSweep(w, destination, {equipment.pose.position, destination.yaw}, .45f) < .999f)
                continue;
            if (GroundSweep(w, regiment.pose, destination, size) >= .999f &&
                FormationRouteSegmentClear(w, regiment, destination))
                return destination;
            if (!detour)
                detour = destination;
        }
        return allow_detour && detour && FindFormationRoute(nav, w, regiment, *detour).status == Status::Ok
            ? detour : std::nullopt;
    }
    // A close point beyond another allied formation can take much longer to reach than a wider assembly point.
    for (float distance : {5.f, 7.f, 3.5f, 9.5f, CrewRange - .1f})
        for (const float angle : angles) {
            const auto goal = equipment.pose.position + Forward(bearing + angle * Pi) * distance;
            const auto yaw = regiment.pose.yaw;
            const Pose destination{goal, yaw};
            if (Distance(regiment.pose.position, goal) / speed >= best_seconds ||
                GroundSweep(w, destination, {equipment.pose.position, yaw}, .45f) < .999f)
                continue;
            const auto route = FindFormationRoute(nav, w, regiment, destination);
            if (route.status != Status::Ok)
                continue;
            float seconds = 0.f;
            auto at = regiment.pose;
            for (const auto &waypoint : route.waypoints) {
                seconds += Distance(at.position, waypoint.position) / speed;
                seconds += std::abs(std::remainder(waypoint.yaw - at.yaw, 2.f * Pi)) / regiment.turn_rate;
                at = waypoint;
            }
            if (seconds < best_seconds) {
                best = destination;
                best_seconds = seconds;
            }
        }
    return best;
}

void AdvancePickup(World &w, SiegeEquipmentState &equipment) {
    auto *regiment = FindRegiment(w, equipment.crew_regiment);
    const auto fail = [&](std::string_view reason) {
        const bool autonomous = AutonomousRam(equipment) || AutonomousLadder(equipment);
        CancelEquipmentOrder(w, equipment);
        PickupEvent(w, equipment, autonomous ? UnitId{} : w.controlled, EventKind::CommandRejected, reason);
        equipment.phase = SiegeEquipmentPhase::Parked;
        equipment.phase_started = w.tick;
        equipment.siege_segment = 0;
        equipment.crew_regiment = {};
        equipment.approach_order = {};
    };
    if (!regiment || regiment->panic || w.tick - equipment.phase_started > PickupTimeout) {
        fail(FortressPickupFailed);
        return;
    }
    auto &order = regiment->order;
    if (!order || order->id != equipment.approach_order || regiment->following_officer) {
        const bool queued = std::ranges::any_of(w.pending_orders, [&](const auto &candidate) {
            return candidate.id == equipment.approach_order;
        });
        if (!queued)
            fail(FortressPickupCancelled);
        return;
    }
    if (order->status == OrderStatus::Failed || order->status == OrderStatus::Cancelled) {
        fail(order->status == OrderStatus::Cancelled ? FortressPickupCancelled : FortressPickupFailed);
        return;
    }
    if (order->status != OrderStatus::Active && order->status != OrderStatus::Completed)
        return;

    if (AvailableCrewCount(w, *regiment) < MinimumCrew(equipment.kind)) {
        fail(FortressPickupFailed);
        return;
    }
    // Keep the court planner's detached pickup available while the rest of the company
    // marches. Probe on its recruitment cadence, using the same individual path checks.
    const auto distance = Distance(regiment->pose.position, equipment.pose.position);
    const bool detached = w.tick % CourtRamRecruitTicks == 0 && distance <= EquipmentRecruitRange &&
        AutonomousRam(equipment) && !order->player_direct && order->priority == EquipmentOrderPriority &&
        order->type == OrderType::MoveTo && TwoGateCourt(w);
    if (!detached && distance > CrewRange)
        return;
    const auto crew = FindCrew(w, *regiment, equipment, detached ? DaykanReserveRamCrewRange : CrewRange);
    if (!AssignedCount(crew))
        return;

    // The full formation can stop as soon as the real crew is within unobstructed walking distance.
    // Finish only this pickup's own order so a newer maneuver keeps authority.
    order->status = OrderStatus::Completed;
    order->point = regiment->pose.position;
    order->facing = regiment->pose.yaw;
    regiment->route.clear();
    regiment->waypoint = 0;
    regiment->decision_tick = 0;
    const auto officer = std::ranges::find(w.officers, order->issuer, &OfficerSpec::id);
    const auto escort_order = !order->player_direct && DaykanReserveEquipment(w, equipment) ? order->id : OrderId{};
    AssignCrew(w, equipment, crew, officer == w.officers.end() ? UnitId{} : officer->unit);
    equipment.approach_order = escort_order;
}

Vec3 WallOutward(const MarchFortress &fort, const Obstacle &wall) {
    const bool constant_x = wall.max_x - wall.min_x < wall.max_y - wall.min_y;
    return constant_x
        ? Vec3{.5f * (wall.min_x + wall.max_x) < fort.center.x ? -1.f : 1.f, 0.f, 0.f}
        : Vec3{0.f, .5f * (wall.min_y + wall.max_y) < fort.center.y ? -1.f : 1.f, 0.f};
}

struct Operation {
    uint32_t segment{};
    Pose pose{};
};

Operation RamOperation(const World &w, uint32_t gate_id, float scale = 1.f) {
    const auto &gate = w.scenario.siege_segments[gate_id - 1].bounds;
    return {gate_id, {{gate.min_x - RamDistance * scale, std::midpoint(gate.min_y, gate.max_y), 0.f}, 0.f}};
}

Operation LadderOperation(const World &w, uint32_t id) {
    const auto &wall = w.scenario.siege_segments[id - 1].bounds;
    const auto outward = WallOutward(*w.scenario.fortress, wall);
    const Vec3 center{.5f * (wall.min_x + wall.max_x), .5f * (wall.min_y + wall.max_y), 0.f};
    return {id, {center + outward * SiegeExteriorLadderRunM, std::atan2(-outward.y, -outward.x)}};
}

bool ReservedLadderWall(const World &w, const SiegeEquipmentState &ladder, uint32_t segment) {
    return std::ranges::any_of(w.siege_equipment, [&](const SiegeEquipmentState &other) {
        return &other != &ladder && other.kind == SiegeEquipmentKind::Ladder &&
            other.phase != SiegeEquipmentPhase::Parked && other.siege_segment == segment;
    });
}

std::optional<Operation> FindOperation(const World &w, const SiegeEquipmentState &equipment) {
    if (!w.scenario.fortress || equipment.phase != SiegeEquipmentPhase::Carrying || equipment.outer_landing)
        return {};
    const auto &fort = *w.scenario.fortress;
    const bool reserve = DaykanReserveEquipment(w, equipment);
    const bool paphos = TwoGateCourt(w).has_value();
    const bool light = paphos && IsPalaepaphosLightRam(w, equipment);
    if (light && !FortressOuterLineBreached(w))
        return {};
    const auto gate_id = paphos ? (light ? FortressGateSegment(w) : FortressOuterGateSegment(w)) :
        reserve ? FortressGateSegment(w) :
        FortressOuterGateSegment(w) && DaykanReserveBegin(w) != w.siege_equipment.end()
            ? FortressOuterGateSegment(w) : FortressAssaultGateSegment(w);
    if (reserve && !ReserveInsideCurtain(w, equipment) && !FortressOuterLineBreached(w))
        return {};
    const auto &segments = w.scenario.siege_segments;
    if (equipment.kind == SiegeEquipmentKind::Ram) {
        if (!SiegeSegmentIntact(w, gate_id))
            return {};
        const auto operation = RamOperation(w, gate_id, RamScale(w, equipment));
        return Distance(equipment.pose.position, operation.pose.position) <= PlacementRadius
            ? std::optional(operation) : std::nullopt;
    }
    std::optional<Operation> best;
    float nearest = PlacementRadius;
    for (uint32_t id = 1; id <= segments.size(); ++id) {
        const auto &segment = segments[id - 1];
        if (segment.kind != SiegeSegmentKind::Wall || !SiegeSegmentIntact(w, id) ||
            ReservedLadderWall(w, equipment, id))
            continue;
        const auto operation = LadderOperation(w, id);
        const auto outward = WallOutward(fort, segment.bounds);
        const auto relative = equipment.pose.position - operation.pose.position;
        if (Dot(relative, outward) <= fort.wall_half_thickness - SiegeExteriorLadderRunM)
            continue;
        const auto distance = Length(relative);
        if (distance < nearest) {
            nearest = distance;
            best = operation;
        }
    }
    return best;
}

void StartEquipmentOperation(World &w, SiegeEquipmentState &equipment, const Operation &operation) {
    equipment.pose = operation.pose;
    equipment.withdrawal_target.reset();
    equipment.siege_segment = operation.segment;
    equipment.phase = equipment.kind == SiegeEquipmentKind::Ladder
        ? SiegeEquipmentPhase::Raising : SiegeEquipmentPhase::Striking;
    equipment.phase_started = w.tick;
    equipment.impact_tick = equipment.kind == SiegeEquipmentKind::Ram ? w.tick + SiegeRamImpactTicks : 0;
}

void ReleaseCrew(World &w, SiegeEquipmentState &equipment) {
    for (const auto id : equipment.crew)
        if (auto *soldier = FindUnit(w, id); soldier && soldier->alive &&
            soldier->control == ControlMode::FormationControlled)
            soldier->control = ControlMode::Returning;
    equipment.crew = {};
    equipment.crew_regiment = {};
}

float GroundSweep(const World &w, Pose from, Pose to, FormationFootprint footprint) {
    float fraction = 1.f;
    for (const auto &box : w.scenario.obstacles) {
        if (!TerrainBlocksMovement(box))
            continue;
        const Pose obstacle{{.5f * (box.min_x + box.max_x), .5f * (box.min_y + box.max_y), 0.f}, 0.f};
        fraction = std::min(fraction, SweepLimit(from, to, footprint, obstacle,
            {box.max_y - box.min_y, box.max_x - box.min_x}));
    }
    return fraction;
}

float GroundSweep(const World &w, Pose from, Pose to, float width) {
    return GroundSweep(w, from, to, {width, width});
}

void MoveWithRegiment(World &w, SiegeEquipmentState &equipment, const RegimentState &regiment) {
    const auto ahead = Forward(regiment.pose.yaw);
    Vec3 goal = regiment.pose.position + ahead * CarryOffset;
    goal.z = 0.f;
    auto delta = goal - equipment.pose.position;
    const float distance = Length(delta);
    if (distance > EquipmentStep)
        delta = delta * (EquipmentStep / distance);
    Pose next{equipment.pose.position + delta, regiment.pose.yaw};
    if (distance > .5f)
        next.yaw = std::atan2(delta.y, delta.x);
    equipment.pose.position = equipment.pose.position + delta * GroundSweep(w, equipment.pose, next, .70f);
    equipment.pose.yaw = next.yaw;
}

Vec3 CrewStation(const World &world, const SiegeEquipmentState &equipment, size_t i) {
    const auto forward = Forward(equipment.pose.yaw);
    const auto right = Right(equipment.pose.yaw);
    const bool ladder = equipment.kind == SiegeEquipmentKind::Ladder;
    const bool lifting = equipment.phase == SiegeEquipmentPhase::Raising;
    // Keep the original diagonal pair in slots 0 and 1 for two-man crews and old saves.
    const bool rear = i == 0 || i == 3;
    // Keep room for the rear carrier to reach a climbing lane past the returning front carrier.
    const float ladder_row = lifting ? (rear ? -1.15f : -.05f) : (rear ? -LadderCarryRow : LadderCarryRow);
    const float row = ladder ? ladder_row : (i < 2 ? -.75f : .65f);
    const float spacing = ladder && lifting && !rear ? 1.35f : CrewStationSide;
    const float side = i % 2 == 0 ? -spacing : spacing;
    return equipment.pose.position + (forward * row + right * side) * (ladder ? 1.f : RamScale(world, equipment));
}

std::array<UnitId, 4> FindLadderCrew(const World &w, const RegimentState &regiment,
                                  const SiegeEquipmentState &ladder, std::array<UnitId, 4> crew) {
    for (auto &id : crew)
        if (!WorkingCarrier(w, id))
            id = {};

    // A wall or the pickup radius may leave only one station accessible to a soldier.
    // Prefer a free candidate, then try to reassign a new recruit. Never shift survivors.
    std::array<std::vector<std::pair<float, UnitId>>, 4> candidates;
    for (auto id : regiment.units) {
        const auto *soldier = FindUnit(w, id);
        if (!soldier || soldier->pose.position.z != ladder.pose.position.z || !AvailableCrewMember(w, *soldier))
            continue;
        for (size_t i = 0; i < crew.size(); ++i) {
            if (crew[i])
                continue;
            const auto station = CrewStation(w, ladder, i);
            const auto distance = Distance(soldier->pose.position, station);
            if (distance <= CrewRange &&
                GroundSweep(w, soldier->pose, {station, ladder.pose.yaw}, CrewCollisionWidth) >= .999f)
                candidates[i].emplace_back(distance, id);
        }
    }
    const auto fill = [&](auto &self, size_t i, unsigned visited) -> bool {
        visited |= 1u << i;
        for (const auto &[distance, id] : candidates[i])
            if (std::ranges::find(crew, id) == crew.end()) {
                crew[i] = id;
                return true;
            }
        for (const auto &[distance, id] : candidates[i]) {
            const size_t other = std::ranges::find(crew, id) - crew.begin();
            if (other < crew.size() && !(visited & (1u << other)) && self(self, other, visited)) {
                crew[i] = id;
                return true;
            }
        }
        return false;
    };
    for (size_t i = 0; i < crew.size(); ++i)
        if (!crew[i]) {
            std::ranges::sort(candidates[i]);
            fill(fill, i, 0);
        }
    if (AssignedCount(crew) < MinimumCrew(ladder.kind))
        return {};
    return crew;
}

bool AtStation(const World &w, const SiegeEquipmentState &equipment, size_t i) {
    const auto *soldier = FindUnit(w, equipment.crew[i]);
    return soldier && soldier->alive && soldier->control == ControlMode::FormationControlled &&
        Distance(soldier->pose.position, CrewStation(w, equipment, i)) <= StationTolerance;
}

bool CrewAtStations(const World &w, const SiegeEquipmentState &equipment) {
    size_t ready = 0;
    for (size_t i = 0; i < equipment.crew.size(); ++i)
        if (AtStation(w, equipment, i) && ++ready >= MinimumCrew(equipment.kind))
            return true;
    return false;
}

bool CrewIntact(const World &w, const SiegeEquipmentState &equipment) {
    return size_t(std::ranges::count_if(equipment.crew, [&](UnitId member) {
        return WorkingCarrier(w, member);
    })) >= MinimumCrew(equipment.kind);
}

void MoveCrew(World &w, const SiegeEquipmentState &equipment) {
    for (size_t i = 0; i < equipment.crew.size(); ++i) {
        auto *member = FindUnit(w, equipment.crew[i]);
        if (!member || !member->alive || member->control != ControlMode::FormationControlled)
            continue;
        auto &soldier = *member;
        const auto offset = CrewStation(w, equipment, i) - soldier.pose.position;
        const float gap = Length(offset);
        if (gap > .01f) {
            const auto travel = offset * std::min(1.f, .05f * soldier.speed / gap);
            const Pose next{soldier.pose.position + travel, std::atan2(offset.y, offset.x)};
            soldier.pose.position = soldier.pose.position + travel * GroundSweep(w, soldier.pose, next, CrewCollisionWidth);
            soldier.pose.yaw = gap > .25f ? next.yaw : equipment.pose.yaw;
        }
        soldier.attack_target = {};
        soldier.desired_velocity = {};
    }
}

Pose RamFootprintPose(Pose pose, float scale = 1.f) {
    pose.position = pose.position + Forward(pose.yaw) * (.5f * (RamFrontM - RamRearM) * scale);
    return pose;
}

bool ClearRamGround(const World &world, Pose origin, Pose destination, float scale = 1.f) {
    const auto from = RamFootprintPose(origin, scale);
    const auto to = RamFootprintPose(destination, scale);
    const auto hull = RamHull(scale);
    if (const auto &field = world.scenario.field_bounds) {
        const auto depth = hull.depth_m * .5f;
        const auto width = hull.width_m * .5f;
        const auto radius = std::hypot(depth, width);
        if (std::abs(to.position.x) + radius > field->half_width_m ||
            std::abs(to.position.y) + radius > field->half_height_m)
            return false;
    }
    return GroundSweep(world, from, to, hull) >= .999f;
}

FormationFootprint RamTrafficBody(const World &world, const UnitState &unit) {
    if (unit.platform != BattlePlatform::None)
        return {2.f, 2.f};
    if (unit.troop == UnitTroop::Mounted)
        return {1.f, 1.6f};
    const auto *regiment = FindRegiment(world, unit.regiment);
    const float width = regiment ? 2.f * regiment->formation.body_radius_m : .55f;
    return {width, width};
}

bool InRamTraffic(const SiegeEquipmentState &ram, const UnitState &unit) {
    return unit.alive && std::abs(unit.pose.position.z - ram.pose.position.z) <= .8f &&
        std::ranges::find(ram.crew, unit.id) == ram.crew.end();
}

bool RamTouchesUnit(Pose from, Pose to, FormationFootprint hull, const UnitState &unit, FormationFootprint body) {
    const float reach = 3.f + .5f * std::hypot(body.width_m, body.depth_m) + Distance(from.position, to.position);
    return Distance(unit.pose.position, from.position) <= reach &&
        SweepLimit(from, to, hull, unit.pose, body) < .999f;
}

bool ClearRamTraffic(const World &world, const SiegeEquipmentState &ram, Pose destination, bool enemies_only = false) {
    const auto scale = RamScale(world, ram);
    const auto hull = RamHull(scale);
    const auto from = RamFootprintPose(ram.pose, scale);
    const auto to = RamFootprintPose(destination, scale);
    const auto *crew_regiment = FindRegiment(world, ram.crew_regiment);
    for (const auto &unit : world.units) {
        if (!InRamTraffic(ram, unit) ||
            (enemies_only && crew_regiment && UnitTeam(world, unit) == crew_regiment->team))
            continue;
        const auto body = RamTrafficBody(world, unit);
        if (!RamTouchesUnit(from, to, hull, unit, body))
            continue;
        if (RectanglesOverlap(from, hull, unit.pose, body) &&
            !RectanglesOverlap(to, hull, unit.pose, body) &&
            std::abs(std::remainder(to.yaw - from.yaw, 2.f * Pi)) < .00001f)
            continue; // An existing overlap may be resolved by moving away.
        return false;
    }
    return true;
}

bool SidestepRamFile(World &world, const SiegeEquipmentState &ram, UnitId first, int32_t team, Vec3 step,
                     std::vector<UnitId> &yielded) {
    std::vector<UnitId> file{first};
    for (size_t i = 0; i < file.size(); ++i) {
        const auto &unit = *FindUnit(world, file[i]);
        const auto body = RamTrafficBody(world, unit);
        const Pose to{unit.pose.position + step, unit.pose.yaw};
        if (const auto &bounds = world.scenario.field_bounds) {
            const auto inset = TerrainFieldInset(*bounds, to.yaw, .5f * body.depth_m, .5f * body.width_m);
            if (std::abs(to.position.x) > inset.x || std::abs(to.position.y) > inset.y)
                return false;
        }
        if (GroundSweep(world, unit.pose, to, body) < .999f)
            return false;
        for (const auto &other : world.units) {
            if (!other.alive || other.id == unit.id || std::abs(other.pose.position.z - to.position.z) > .8f)
                continue;
            const auto offset = unit.pose.position - other.pose.position;
            const auto other_body = RamTrafficBody(world, other);
            if (Length(offset) > .5f * (std::hypot(body.width_m, body.depth_m) +
                                        std::hypot(other_body.width_m, other_body.depth_m)) + Length(step))
                continue;
            if (SweepLimit(unit.pose, to, body, other.pose, other_body) >= .999f ||
                (RectanglesOverlap(unit.pose, body, other.pose, other_body) && Dot(offset, step) >= 0.f) ||
                std::ranges::find(file, other.id) != file.end())
                continue;
            if (!InRamTraffic(ram, other) || UnitTeam(world, other) != team ||
                std::ranges::find(yielded, other.id) != yielded.end())
                return false;
            file.push_back(other.id);
        }
    }
    // Move the entire contacted file by the same increment so its bodies keep their spacing.
    for (const auto id : file) {
        auto &unit = *FindUnit(world, id);
        unit.pose.position = unit.pose.position + step;
    }
    yielded.insert(yielded.end(), file.begin(), file.end());
    return true;
}

void YieldForRam(World &world, const SiegeEquipmentState &ram, Pose destination) {
    const auto *crew_regiment = FindRegiment(world, ram.crew_regiment);
    if (!crew_regiment)
        return;
    const auto scale = RamScale(world, ram);
    const auto hull = RamHull(scale);
    const auto from = RamFootprintPose(ram.pose, scale);
    const auto to = RamFootprintPose(destination, scale);
    const auto forward = Forward(to.yaw);
    const auto right = Right(to.yaw);
    constexpr float SidestepM = .18f;
    std::vector<std::pair<float, UnitId>> yielding;
    for (const auto &unit : world.units) {
        if (!InRamTraffic(ram, unit) || UnitTeam(world, unit) != crew_regiment->team)
            continue;
        if (RamTouchesUnit(from, to, hull, unit, RamTrafficBody(world, unit)))
            yielding.emplace_back(-std::abs(Dot(unit.pose.position - to.position, right)), unit.id);
    }
    // Move the people nearest the outside first, leaving room for the rest of the file.
    std::ranges::sort(yielding);
    std::vector<UnitId> yielded;
    for (const auto &[distance, id] : yielding) {
        if (std::ranges::find(yielded, id) != yielded.end())
            continue;
        const auto &unit = *FindUnit(world, id);
        const auto offset = unit.pose.position - to.position;
        const auto side = right * (Dot(offset, right) < 0.f ? -1.f : 1.f);
        const auto end = forward * (Dot(offset, forward) < 0.f ? -1.f : 1.f);
        const auto corner = (side + end) * .707107f;
        // The turning frame sweeps both ways at its corners. Step away from the end as well as the side.
        const bool turning_out = ram.phase == SiegeEquipmentPhase::Withdrawing && ram.pose.yaw != destination.yaw;
        const auto directions = turning_out
            ? std::array{corner, side, end, (side - end) * .707107f}
            : std::array{side, corner, end, (side - end) * .707107f};
        for (const auto direction : directions)
            if (SidestepRamFile(world, ram, id, crew_regiment->team, direction * SidestepM, yielded))
                break;
    }
}

bool AdvanceRamPose(World &world, SiegeEquipmentState &ram, Pose next) {
    if (!ClearRamGround(world, ram.pose, next, RamScale(world, ram)) || !ClearRamTraffic(world, ram, next, true))
        return false;
    YieldForRam(world, ram, next);
    if (!ClearRamTraffic(world, ram, next))
        return false;
    ram.pose = next;
    return true;
}

bool CanRollRamDirectly(const World &world, const SiegeEquipmentState &ram, Pose destination) {
    const Pose aligned{ram.pose.position, destination.yaw};
    return ClearRamGround(world, ram.pose, aligned) && ClearRamGround(world, aligned, destination);
}

void CarryRam(World &world, SiegeEquipmentState &ram, const RegimentState &regiment) {
    auto goal = regiment.pose.position + Forward(regiment.pose.yaw) * CarryOffset;
    goal.z = 0.f;
    float heading = regiment.pose.yaw;
    bool align_first = false;
    if (AutonomousRam(ram) && (ram.approach_order || world.scenario.fortress->castle_town) &&
        SiegeSegmentIntact(world, ram.siege_segment)) {
        const auto operation = RamOperation(world, ram.siege_segment);
        // An open approach lets a relief crew push directly from the ram's current position.
        if (CanRollRamDirectly(world, ram, operation.pose)) {
            goal = operation.pose.position;
            heading = operation.pose.yaw;
            align_first = ram.pose.yaw != heading;
        }
    }
    const auto delta = goal - ram.pose.position;
    const float distance = Length(delta);
    const auto turn = std::remainder(heading - ram.pose.yaw, 2.f * Pi);
    const float yaw = std::abs(turn) <= RamWithdrawalTurnStep ? heading
        : ram.pose.yaw + std::copysign(RamWithdrawalTurnStep, turn);
    const auto step = distance > EquipmentStep ? delta * (EquipmentStep / distance) : delta;
    const Pose next{align_first ? ram.pose.position : distance <= EquipmentStep ? goal : ram.pose.position + step,
                    yaw};
    AdvanceRamPose(world, ram, next);
}

Pose RamWithdrawalStep(Pose pose, Pose target) {
    const auto turn = std::remainder(target.yaw - pose.yaw, 2.f * Pi);
    if (std::abs(turn) > .001f)
        return {pose.position, pose.yaw + std::clamp(turn, -RamWithdrawalTurnStep, RamWithdrawalTurnStep)};
    const auto delta = target.position - pose.position;
    const auto gap = Length(delta);
    return gap <= RamWithdrawalStepM ? target : Pose{pose.position + delta * (RamWithdrawalStepM / gap), target.yaw};
}

std::optional<Pose> FindRamWithdrawal(const World &world, const SiegeEquipmentState &ram, bool allow_enemy_blocked) {
    const auto &gate = world.scenario.siege_segments[ram.siege_segment - 1].bounds;
    const float center_y = .5f * (gate.min_y + gate.max_y);
    std::optional<Pose> fallback;
    for (float retreat : {.75f, 1.5f, 3.f})
        for (float side : {1.f, -1.f}) {
            const float edge = side > 0.f ? gate.max_y : gate.min_y;
            const Vec3 point{gate.min_x - RamDistance - retreat, edge + side * RamParkingShoulder, 0.f};
            const float yaw = std::atan2(center_y - point.y, retreat);
            const Pose destination{point, yaw};
            const Pose turned{ram.pose.position, yaw};
            bool turn_ground_clear = true;
            bool turn_enemies_clear = true;
            auto trial = ram;
            while (trial.pose != turned) {
                const auto next = RamWithdrawalStep(trial.pose, turned);
                turn_ground_clear &= ClearRamGround(world, trial.pose, next);
                if (!turn_ground_clear)
                    break;
                turn_enemies_clear &= ClearRamTraffic(world, trial, next, true);
                trial.pose = next;
            }
            if (!turn_ground_clear || !ClearRamGround(world, turned, destination))
                continue;
            if (!fallback)
                fallback = destination;
            if (turn_enemies_clear && ClearRamTraffic(world, trial, destination, true))
                return destination;
        }
    return allow_enemy_blocked ? fallback : std::nullopt;
}

void FinishRamWithdrawal(World &world, SiegeEquipmentState &ram) {
    CancelEquipmentOrder(world, ram);
    ram.approach_order = {};
    ReleaseCrew(world, ram);
    const bool outer = ram.siege_segment == FortressOuterGateSegment(world) && !TwoGateCourt(world);
    ram.phase = outer ? SiegeEquipmentPhase::Parked : SiegeEquipmentPhase::Emplaced;
    if (outer)
        ram.siege_segment = 0;
    ram.phase_started = world.tick;
    ram.withdrawal_target.reset();
}

constexpr int MinRollingRamCrew = 2;

bool RefillRamCrew(const World &world, SiegeEquipmentState &ram, const RegimentState &regiment,
                   bool fill_vacancies = false) {
    auto active = std::ranges::count_if(ram.crew, [&](UnitId id) { return WorkingCarrier(world, id); });
    if (active == std::ssize(ram.crew) || (active >= MinRollingRamCrew && !fill_vacancies))
        return true;
    auto replacements = ram.crew;
    for (size_t i = 0; i < replacements.size(); ++i) {
        if (WorkingCarrier(world, replacements[i]))
            continue;
        UnitId replacement{};
        const auto station = CrewStation(world, ram, i);
        float nearest = fill_vacancies ? CrewRange : 4.f;
        for (const auto id : regiment.units) {
            const auto *candidate = FindUnit(world, id);
            if (!candidate || !candidate->alive ||
                std::ranges::find(replacements, id) != replacements.end())
                continue;
            const float distance = Distance(candidate->pose.position, station);
            if (distance < nearest && AvailableCrewMember(world, *candidate) &&
                GroundSweep(world, candidate->pose, {station, candidate->pose.yaw}, .45f) >= .999f) {
                nearest = distance;
                replacement = id;
            }
        }
        if (replacement) {
            replacements[i] = replacement;
            ++active;
        }
    }
    if (active < MinRollingRamCrew)
        return false;
    ram.crew = replacements;
    return true;
}

UnitId StationedRamCarrier(const World &world, const SiegeEquipmentState &ram) {
    UnitId first{};
    int stationed = 0;
    for (size_t i = 0; i < ram.crew.size(); ++i) {
        const auto id = ram.crew[i];
        if (!WorkingCarrier(world, id) ||
            Distance(FindUnit(world, id)->pose.position, CrewStation(world, ram, i)) > StationTolerance)
            continue;
        if (!first)
            first = id;
        if (++stationed >= MinRollingRamCrew)
            return first;
    }
    return {};
}

bool RollingCrewAtStations(const World &world, const SiegeEquipmentState &ram) {
    for (size_t i = 0; i < ram.crew.size(); ++i)
        if (WorkingCarrier(world, ram.crew[i]) &&
            Distance(FindUnit(world, ram.crew[i])->pose.position, CrewStation(world, ram, i)) > StationTolerance)
            return false;
    return true;
}

void AdvanceRamWithdrawal(World &world, SiegeEquipmentState &ram) {
    if (world.tick - ram.phase_started >= RamWithdrawalTimeout) {
        FinishRamWithdrawal(world, ram);
        return;
    }
    if (const auto court = TwoGateCourt(world)) {
        const bool light = IsPalaepaphosLightRam(world, ram);
        const Pose parked{light ? court->Point(4.6f, 0.f) : court->Point(2.5f, -11.65f), 0.f};
        const Pose alternate{light ? court->Point(-4.6f, 0.f) : court->Point(-7.5f, -11.65f), 0.f};
        const Pose bend{light ? court->Point(2.5f, 0.f) : court->Point(-2.5f, -11.65f), 0.f};
        const auto scale = RamScale(world, ram);
        if (ram.pose == parked || ram.pose == alternate) {
            FinishRamWithdrawal(world, ram);
            return;
        }
        if (StationedRamCarrier(world, ram)) {
            const auto clear = [&](Pose pocket) {
                return ClearRamGround(world, ram.pose, pocket, scale) && ClearRamTraffic(world, ram, pocket, true);
            };
            const auto leg = clear(parked) ? parked : clear(alternate) ? alternate : bend;
            ram.withdrawal_target = leg;
            if (!AdvanceRamPose(world, ram, RamWithdrawalStep(ram.pose, leg)) &&
                leg == parked && clear(alternate)) {
                ram.withdrawal_target = alternate;
                AdvanceRamPose(world, ram, RamWithdrawalStep(ram.pose, alternate));
            }
        }
        MoveCrew(world, ram);
        return;
    }
    if (RollingCrewAtStations(world, ram)) {
        if (ram.siege_segment == FortressOuterGateSegment(world) && world.scenario.fortress->castle_town) {
            auto gate = SiegeSegmentAimPoint(world, ram.siege_segment);
            gate.z = 0.f;
            const float scale = world.scenario.fortress->wall_half_thickness / .8f;
            const Pose beyond{gate + Vec3{7.f * scale, 0.f, 0.f}, 0.f};
            const auto roof = FortressGatehouseRoof(world, ram.siege_segment);
            const float jamb_end = roof ? roof->bounds.max_x : gate.x + 2.5f * scale;
            // Once the rear clears the jamb, take either shoulder. The
            // middle of the road farther ahead can be blocked even then.
            if (!ram.withdrawal_target && ram.pose.position.x - RamRearM > jamb_end + .1f &&
                (world.tick - ram.phase_started == 1 || world.tick % 8 == 0)) {
                for (const float side : {4.f, -4.f, 5.f, -5.f}) {
                    const Pose shoulder{{ram.pose.position.x, gate.y + side * scale, gate.z}, 0.f};
                    if (ClearRamGround(world, ram.pose, shoulder) && ClearRamTraffic(world, ram, shoulder, true)) {
                        ram.withdrawal_target = shoulder;
                        break;
                    }
                }
            }
            const auto target = ram.withdrawal_target.value_or(beyond);
            if (ram.withdrawal_target && ram.pose == target) {
                FinishRamWithdrawal(world, ram);
                return;
            }
            const auto next = RamWithdrawalStep(ram.pose, target);
            if (next != ram.pose && !AdvanceRamPose(world, ram, next) && world.tick % 20 == 0)
                ram.withdrawal_target.reset();
            MoveCrew(world, ram);
            return;
        }
        if (!ram.withdrawal_target && (world.tick - ram.phase_started == 1 || world.tick % 20 == 0))
            ram.withdrawal_target = FindRamWithdrawal(world, ram, true);
        if (ram.withdrawal_target) {
            const auto next = RamWithdrawalStep(ram.pose, *ram.withdrawal_target);
            const bool arrived = next == ram.pose;
            if (AdvanceRamPose(world, ram, next)) {
                if (arrived) {
                    FinishRamWithdrawal(world, ram);
                    return;
                }
            } else if (world.tick % 20 == 0) {
                if (const auto alternate = FindRamWithdrawal(world, ram, false))
                    ram.withdrawal_target = alternate;
            }
        }
    }
    MoveCrew(world, ram);
}

bool MaintainLadderCrew(World &w, SiegeEquipmentState &ladder, const RegimentState &regiment) {
    const bool lost = std::ranges::any_of(ladder.crew, [&](UnitId id) {
        return id && !WorkingCarrier(w, id);
    });
    if (!lost && (w.tick % 20 != 0 || AssignedCount(ladder.crew) == ladder.crew.size()))
        return true;
    const auto crew = FindLadderCrew(w, regiment, ladder, ladder.crew);
    if (!AssignedCount(crew))
        return false;
    // Relief must reach a post before it can count. A loss above the minimum never restarts lifting.
    if (ladder.phase == SiegeEquipmentPhase::Raising && !CrewIntact(w, ladder))
        ladder.phase_started = w.tick;
    ladder.crew = crew;
    return true;
}

void StartClimbing(World &w, SiegeEquipmentState &ladder) {
    std::array<UnitId, 4> climbers{};
    for (size_t i = 0; i < ladder.crew.size(); ++i) {
        if (AtStation(w, ladder, i)) {
            // Reserve a waiting carrier at the foot. Only the first live
            // slot advances until that soldier has dismounted.
            if (!climbers[1]) {
                climbers[climbers[0] ? 1 : 0] = ladder.crew[i];
                continue;
            }
        }
        if (WorkingCarrier(w, ladder.crew[i]))
            FindUnit(w, ladder.crew[i])->control = ControlMode::Returning;
    }
    ladder.crew = climbers;
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.phase_started = w.tick;
    ladder.approach_order = {};
}

bool EmplacedLadder(const World &w, const SiegeEquipmentState &equipment) {
    return equipment.kind == SiegeEquipmentKind::Ladder && equipment.phase == SiegeEquipmentPhase::Emplaced &&
        (equipment.outer_landing || SiegeSegmentIntact(w, equipment.siege_segment));
}

Vec3 LadderTop(const World &w, const SiegeEquipmentState &ladder) {
    if (ladder.outer_landing)
        return *ladder.outer_landing;
    return ladder.pose.position + Forward(ladder.pose.yaw) * SiegeExteriorLadderRunM +
        Vec3{0.f, 0.f, w.scenario.fortress->walk_height};
}

Vec3 LadderLane(const SiegeEquipmentState &ladder, size_t slot) {
    return Right(ladder.pose.yaw) * (slot == 0 ? -LadderLaneOffset : LadderLaneOffset);
}

std::optional<Obstacle> EquipmentTrafficBounds(const World &w, bool include_towers) {
    std::optional<Obstacle> bounds;
    const auto include = [&](Vec3 point, float reach) {
        const Obstacle nearby{point.x - reach, point.y - reach, point.x + reach, point.y + reach};
        if (!bounds) {
            bounds = nearby;
        } else {
            bounds->min_x = std::min(bounds->min_x, nearby.min_x);
            bounds->min_y = std::min(bounds->min_y, nearby.min_y);
            bounds->max_x = std::max(bounds->max_x, nearby.max_x);
            bounds->max_y = std::max(bounds->max_y, nearby.max_y);
        }
    };
    for (const auto &ladder : w.siege_equipment)
        if (ladder.kind == SiegeEquipmentKind::Ladder && ladder.phase == SiegeEquipmentPhase::Emplaced) {
            include(ladder.pose.position, LadderAssaultRange + 2.f);
            include(LadderTop(w, ladder), 7.f);
        }
    if (include_towers)
        for (const auto &tower : w.siege_towers)
            if (tower.phase != SiegeTowerPhase::Destroyed) {
                const float reach = 20.f * (w.scenario.fortress->wall_half_thickness / .8f);
                include(tower.pose.position, reach);
                include(tower.landing, reach);
            }
    return bounds;
}

float TowerLane(size_t seat);

float FileBodyRadius(const World &w, const UnitState &unit) {
    const auto *regiment = FindRegiment(w, unit.regiment);
    return regiment ? regiment->formation.body_radius_m : .25f;
}

bool WallLandingHasRoom(const World &w, const FortressBodies &bodies,
                        std::span<const FortressWallBay> bays, Vec3 landing, float radius) {
    const auto index = FortressWallBayAt(bays, landing);
    if (!index)
        return CanStandOnFortressDeck(w, landing);
    const auto &bay = bays[*index];
    const auto &bounds = bay.bounds;
    // Footprints are measured on the usable deck. The outer wall is narrower than its stonework.
    const float pitch = 2.f * std::max(.25f, radius) + .05f;
    const float files = std::max(1.f, std::floor((bounds.max_x - bounds.min_x + .002f) / pitch));
    const float ranks = std::max(1.f, std::floor((bounds.max_y - bounds.min_y + .002f) / pitch));
    const auto capacity = size_t(files * ranks);
    size_t committed = bodies.Count(bounds, bay.height, .18f);
    if (committed >= capacity)
        return false;
    const auto reserve = [&](UnitId id, Vec3 destination) {
        const auto *unit = FindUnit(w, id);
        if (unit && unit->alive && !bay.Contains(unit->pose.position) &&
            FortressWallBayAt(bays, destination) == index)
            ++committed;
    };
    for (const auto &ladder : w.siege_equipment)
        if (EmplacedLadder(w, ladder))
            for (size_t lane = 0; lane < ClimbingLanes; ++lane)
                reserve(ladder.crew[lane], LadderTop(w, ladder) + LadderLane(ladder, lane));
    const float scale = w.scenario.fortress->wall_half_thickness / .8f;
    for (const auto &tower : w.siege_towers) {
        if (tower.phase != SiegeTowerPhase::Lowering && tower.phase != SiegeTowerPhase::Deployed)
            continue;
        const auto lateral = Right(tower.pose.yaw) * scale;
        for (size_t lane = 0; lane < tower.boarders.size(); ++lane) {
            reserve(tower.passengers[lane], tower.landing + lateral * TowerLane(lane));
            reserve(tower.passengers[lane + 2], tower.landing + lateral * TowerLane(lane + 2));
            reserve(tower.boarders[lane].unit, tower.landing + lateral * TowerLane(lane + 2));
        }
    }
    return committed < capacity;
}

bool LadderInfantry(const UnitState &unit) {
    return unit.alive && unit.control == ControlMode::FormationControlled &&
        unit.troop != UnitTroop::Mounted && unit.platform == BattlePlatform::None &&
        !unit.archer && !unit.skirmisher && !unit.skirmisher_returning;
}

constexpr float DismountClearanceM = .02f;

struct EquipmentLandingClaim {
    Vec3 point;
    float radius;
};

bool EquipmentLandingClear(const World &w, const FortressBodies &bodies, const UnitState &unit, Vec3 landing,
                           Vec3 point, std::span<const EquipmentLandingClaim> claims) {
    return !bodies.Occupied(unit, point, DismountClearanceM) &&
        std::ranges::none_of(claims, [&](const auto &claim) {
            return Distance(claim.point, point) < claim.radius + bodies.Radius(unit) + DismountClearanceM;
        }) && CanStandOnFortressDeck(w, point) && FortressDeckMeleePath(w, landing, point) &&
        (!w.scenario.rules.tactical_command ||
         (!DeckLandingReserved(w, unit, landing, point, bodies.Radius(unit)) &&
          !EquipmentLandingReserved(w, unit, landing, point, bodies.Radius(unit))));
}

Vec3 LadderClimbStep(Vec3 from, Vec3 toward, float step) {
    const auto offset = toward - from;
    const auto gap = Length(offset);
    return gap <= step ? toward : from + offset * (step / gap);
}

std::optional<Vec3> LadderFootWaypoint(const World &w, const SiegeEquipmentState &ladder,
                                     Vec3 from, Vec3 foot, float radius) {
    const auto clear = [&](Vec3 a, Vec3 b) { return UnitTerrainLimit(w, a, b, radius) >= .999f; };
    if (clear(from, foot))
        return foot;

    // At Daykan, leave files screened from the exterior ladder available
    // for the formation's open-gate route.
    if (ladder.outer_landing && w.scenario.fortress->castle_town && FortressOuterLineBreached(w))
        return {};
    const auto forward = Forward(ladder.pose.yaw);
    if (Dot(from - foot, forward) > 0.f)
        return {};
    const auto right = Right(ladder.pose.yaw);
    const float across = Dot(from - foot, right);
    std::optional<Vec3> waypoint;
    float shortest = std::numeric_limits<float>::max();
    // Both paths stay on the exterior, with a bounded dogleg around the
    // obstruction. Rechecking the straight leg lets the file merge early.
    for (float lateral : {1.25f, -1.25f, 2.5f, -2.5f, 4.f, -4.f}) {
        const auto first = from + right * (lateral - across);
        const auto last = foot + right * lateral;
        const float distance = Distance(from, first) + Distance(first, last) + Distance(last, foot);
        if (distance < shortest && clear(from, first) && clear(first, last) && clear(last, foot)) {
            shortest = distance;
            waypoint = Distance(from, first) <= .002f ? last : first;
        }
    }
    return waypoint;
}

constexpr float LadderMouthReach = 1.35f;

struct LadderMouth {
    Vec3 point;
    std::vector<const UnitState *> defenders;
    bool attacker_present{};
};

LadderMouth InspectLadderMouth(const World &w, const FortressBodies &bodies, const SiegeEquipmentState &ladder) {
    const auto point = LadderTop(w, ladder);
    LadderMouth mouth{point, bodies.Nearby(point, LadderMouthReach)};
    std::erase_if(mouth.defenders, [&](const UnitState *unit) {
        const auto position = unit->pose.position;
        if (Distance(point, position) > LadderMouthReach || !FortressDeckMeleePath(w, point, position))
            return true;
        if (!IsSiegeAttacker(w, UnitTeam(w, *unit)))
            return false;
        // A figure descending from the crest can already be within the deck
        // visibility tolerance, but only a dismounted figure holds the mouth.
        mouth.attacker_present |= position.z == point.z;
        return true;
    });
    return mouth;
}

bool EquipmentExitReserved(const World &w, const FortressBodies &bodies, const UnitState &unit, Vec3 lip, Vec3 forward) {
    if (!w.scenario.rules.tactical_command)
        return false;
    const auto radius = bodies.Radius(unit);
    const auto clear = lip + forward * PassageExitStep(radius);
    return DeckLandingReserved(w, unit, lip, clear, radius) ||
        EquipmentLandingReserved(w, unit, lip, clear, radius);
}

std::optional<Vec3> ClearLadderLanding(const World &w, const FortressBodies &bodies,
                                      const SiegeEquipmentState &ladder, size_t slot,
                                      const UnitState &soldier, const LadderMouth &mouth, std::optional<float> step,
                                      std::span<const EquipmentLandingClaim> claims = {}) {
    const auto &fort = *w.scenario.fortress;
    const auto position = soldier.pose.position;
    const auto top = mouth.point + LadderLane(ladder, slot);
    const auto forward = Forward(ladder.pose.yaw);
    if (EquipmentExitReserved(w, bodies, soldier, top, forward))
        return {};
    const auto outward = Right(ladder.pose.yaw) * (slot == 0 ? -1.f : 1.f);
    const float shoulder = std::max(.15f, fort.wall_half_thickness - .28f) - .025f;
    // Land beside a defender holding the rail. A distant shoulder past that
    // defender would let the climber cross the fight above the defender's head.
    const float spacing = std::max(.25f, bodies.Radius(soldier));
    const float reach = LadderMouthReach + 2.f * bodies.Radius(soldier);
    for (unsigned offset = 0; offset <= 2u * unsigned(std::ceil(reach / spacing)); ++offset) {
        const float lateral = float((offset + 1) / 2) * spacing * (offset % 2 ? 1.f : -1.f);
        for (float depth : {0.f, shoulder, -shoulder}) {
            const auto destination = top + outward * lateral + forward * depth;
            if (!mouth.defenders.empty() && (Distance(destination, mouth.point) > LadderMouthReach ||
                std::ranges::any_of(mouth.defenders, [&](const UnitState *other) {
                    return Dot(destination - other->pose.position, other->pose.position - mouth.point) > .001f;
                })))
                continue;
            if (!EquipmentLandingClear(w, bodies, soldier, top, destination, claims))
                continue;
            if (!step)
                return destination;
            const auto next = LadderClimbStep(position, destination, *step);
            if (bodies.MoveLimit(soldier, next, DismountClearanceM) >= .999f)
                return next;
        }
    }
    return {};
}

void AdvanceLadderAssault(World &w, SiegeEquipmentState &equipment, FortressBodies &bodies) {
    if (!EmplacedLadder(w, equipment)) {
        for (const auto id : equipment.crew)
            if (auto *soldier = FindUnit(w, id); soldier && soldier->alive &&
                soldier->pose.position.z > 0.f && !CanStandOnFortressDeck(w, soldier->pose.position))
                bodies.Move(*soldier, equipment.pose.position);
        ReleaseCrew(w, equipment);
        equipment.phase = SiegeEquipmentPhase::Parked;
        equipment.siege_segment = 0;
        return;
    }
    const auto &fort = *w.scenario.fortress;
    const auto forward = Forward(equipment.pose.yaw);
    std::optional<LadderMouth> mouth;
    for (size_t i = 0; i < ClimbingLanes; ++i) {
        auto &slot = equipment.crew[i];
        auto *soldier = FindUnit(w, slot);
        if (!soldier || !soldier->alive || soldier->control == ControlMode::PlayerControlled) {
            slot = {};
            continue;
        }
        const auto position = soldier->pose.position;
        if (position.z == SiegeLadderDeckHeight(fort, equipment) && CanStandOnFortressDeck(w, position) &&
            FortressDeckMeleePath(w, position, position)) {
            slot = {};
            continue;
        }
        const auto lane = LadderLane(equipment, i);
        const auto foot = equipment.pose.position + lane;
        const auto top = LadderTop(w, equipment) + lane;
        const auto *regiment = FindRegiment(w, soldier->regiment);
        if (position.z <= foot.z) {
            if (!regiment || !LadderInfantry(*soldier) || FortressAssaultOrdersOverride(w, *regiment) ||
                regiment->fortress_transit) {
                slot = {};
                continue;
            }
            const auto waypoint = LadderFootWaypoint(w, equipment, position, foot, regiment->formation.body_radius_m);
            if (!waypoint) {
                slot = {};
                continue;
            }
            const auto delta = *waypoint - position;
            const auto gap = Length(delta);
            const auto step = .05f * soldier->speed;
            if (gap > .0001f) {
                const auto next = LadderClimbStep(position, *waypoint, step);
                if (bodies.MoveLimit(*soldier, next, DismountClearanceM) >= .999f)
                    bodies.Move(*soldier, next);
                soldier->pose.yaw = std::atan2(delta.y, delta.x);
                break;
            }
        }
        if (w.scenario.rules.tactical_command && position.z <= foot.z) {
            mouth.emplace(InspectLadderMouth(w, bodies, equipment));
            if (!ClearLadderLanding(w, bodies, equipment, i, *soldier, *mouth, std::nullopt))
                break;
        }
        const float crest_rise = SiegeLadderWallRise(fort, equipment);
        const float crest_xy = SiegeExteriorLadderRunM - fort.wall_half_thickness;
        const auto crest = foot + forward * crest_xy + Vec3{0.f, 0.f, crest_rise};
        const auto over_wall = top + Vec3{0.f, 0.f, crest_rise - SiegeLadderDeckHeight(fort, equipment)};
        // The rail keeps the climber outside the stone until they can cross above the merlons.
        const auto along = Dot(position - foot, forward);
        const auto step = (Distance(foot, crest) + Distance(crest, over_wall) + Distance(over_wall, top)) /
            float(FortressAssaultClimbTicks);
        soldier->pose.yaw = equipment.pose.yaw;
        if (along < crest_xy - .001f || (position.z >= crest.z - .001f && along < SiegeExteriorLadderRunM - .001f)) {
            const auto next = LadderClimbStep(position, along < crest_xy - .001f ? crest : over_wall, step);
            if (bodies.MoveLimit(*soldier, next, DismountClearanceM) >= .999f)
                bodies.Move(*soldier, next);
        } else {
            if (!mouth)
                mouth.emplace(InspectLadderMouth(w, bodies, equipment));
            if (!mouth->defenders.empty() && mouth->attacker_present)
                break;
            if (const auto next = ClearLadderLanding(w, bodies, equipment, i, *soldier, *mouth, step)) {
                bodies.Move(*soldier, *next);
                if (next->z == top.z) {
                    RecordWallAscent(w, *soldier);
                    slot = {};
                }
            }
        }
        // The second carrier waits on the ground until the next tick
        // after dismount. This also drains old saves with two occupants.
        break;
    }
}

bool EquipmentPlayerOverride(const RegimentState &regiment, const std::set<RegimentId> &players) {
    return players.contains(regiment.id) || regiment.following_officer ||
        (regiment.order && (regiment.order->player_direct || regiment.order->priority >= PlayerOrderPriority));
}

bool CanRecruitEquipmentCrew(const World &w, const RegimentState &regiment, const SiegeEquipmentState &device,
                             const std::set<RegimentId> &players) {
    return !regiment.units.empty() && IsSiegeAttacker(w, regiment.team) && regiment.speed > 0.f &&
        !regiment.panic && !regiment.melee_engaged && !regiment.wall_detachment && !regiment.fortress_transit &&
        !EquipmentPlayerOverride(regiment, players) && !FortressAssaultOrdersOverride(w, regiment) &&
        !AssignedToSiegeTower(w, regiment) &&
        std::ranges::none_of(w.pending_orders, [&](const auto &order) {
            return order.recipient == regiment.id && (order.player_direct || order.priority >= EquipmentOrderPriority);
        }) &&
        !(regiment.order && regiment.order->status == OrderStatus::Active &&
          regiment.order->priority >= EquipmentOrderPriority) &&
        AvailableCrewCount(w, regiment) >= MinimumCrew(device.kind) &&
        std::ranges::none_of(w.siege_equipment, [&](const auto &equipment) {
            return equipment.crew_regiment == regiment.id && equipment.phase != SiegeEquipmentPhase::Emplaced;
        }) && FootEquipmentCompany(w, regiment);
}

bool OrderEquipmentMovement(World &w, SiegeEquipmentState &device, RegimentId crew_regiment, Pose destination) {
    Order order;
    order.id = {w.next_order_id};
    order.recipient = crew_regiment;
    order.type = OrderType::MoveTo;
    order.point = destination.position;
    order.facing = destination.yaw;
    order.priority = EquipmentOrderPriority;
    order.created_tick = order.delivery_tick = w.tick;
    if (SubmitOrder(w, order) != Status::Ok)
        return false;
    device.approach_order = order.id;
    device.phase_started = w.tick;
    return true;
}

void ParkAutonomousEquipment(World &w, SiegeEquipmentState &device) {
    CancelEquipmentOrder(w, device);
    ReleaseCrew(w, device);
    device.phase = SiegeEquipmentPhase::Parked;
    device.phase_started = w.tick;
    device.siege_segment = 0;
    device.approach_order = {};
    device.impact_tick = 0;
    device.withdrawal_target.reset();
}

std::optional<Pose> FindEquipmentEscortApproach(const World &w, const NavigationService &nav,
                                               const RegimentState &regiment, const Operation &operation,
                                               bool ram_escort = false) {
    const auto forward = Forward(operation.pose.yaw);
    const auto right = Right(operation.pose.yaw);
    for (float distance : {0.f, 1.2f, 2.4f})
        for (float side : {0.f, 1.5f, -1.5f}) {
            const auto tool = operation.pose.position - forward * distance + right * side;
            if (GroundSweep(w, {tool, operation.pose.yaw}, operation.pose, .70f) < .999f)
                continue;
            const Pose destination{tool - forward * CarryOffset, operation.pose.yaw};
            if (w.scenario.fortress->castle_town) {
                const auto size = Footprint(regiment);
                if (GroundSweep(w, regiment.pose, destination, size) >= .999f &&
                    std::ranges::none_of(w.regiments, [&](const auto &other) {
                        return other.id != regiment.id && (!ram_escort || other.team != regiment.team) &&
                            !other.units.empty() &&
                            SweepLimit(regiment.pose, destination, size, other.pose, Footprint(other)) < .999f;
                    }))
                    return destination;
                continue;
            }
            if (FindFormationRoute(nav, w, regiment, destination, false, ram_escort).status == Status::Ok)
                return destination;
        }
    return {};
}

std::optional<Pose> FindDaykanRamEscortPost(const World &world, const RegimentState &regiment,
                                           const Operation &operation) {
    const auto size = Footprint(regiment);
    const auto forward = Forward(operation.pose.yaw);
    Pose post{operation.pose.position - forward * (.5f * size.depth_m + 2.4f), operation.pose.yaw};
    const auto movement = post.position - regiment.pose.position;
    if (Dot(movement, forward) < 2.f)
        return {};
    float reach = GroundSweep(world, regiment.pose, post, size);
    for (const auto &other : world.regiments)
        if (other.team != regiment.team && !other.units.empty())
            reach = std::min(reach, SweepLimit(regiment.pose, post, size, other.pose, Footprint(other)));
    if (reach < .999f)
        post.position = regiment.pose.position + movement * std::max(0.f, reach - 1.f / Length(movement));
    if (Dot(post.position - regiment.pose.position, forward) < 2.f)
        return {};
    return post;
}

std::vector<uint32_t> LadderTargets(const World &w, const SiegeEquipmentState &ladder) {
    constexpr float clear_approach_m = 12.f;
    std::vector<std::pair<float, uint32_t>> walls;
    for (uint32_t id = 1; id <= w.scenario.siege_segments.size(); ++id) {
        const auto &segment = w.scenario.siege_segments[id - 1];
        if (segment.kind != SiegeSegmentKind::Wall || !SiegeSegmentIntact(w, id) || ReservedLadderWall(w, ladder, id))
            continue;
        const auto operation = LadderOperation(w, id);
        const auto relative = ladder.pose.position - operation.pose.position;
        if (Dot(relative, Forward(operation.pose.yaw)) >= 0.f)
            continue;
        // Different wall modules can still feed the same narrow approach. Spread the
        // crews when another wall is reachable, and keep close sites as fallbacks.
        float crowding = 0.f;
        for (const auto &other : w.siege_equipment) {
            if (&other == &ladder || other.kind != SiegeEquipmentKind::Ladder || other.outer_landing ||
                other.phase == SiegeEquipmentPhase::Parked || !SiegeSegmentIntact(w, other.siege_segment))
                continue;
            const auto occupied = LadderOperation(w, other.siege_segment).pose.position;
            crowding = std::max(crowding, clear_approach_m - Distance(operation.pose.position, occupied));
        }
        walls.emplace_back(Length(relative) + 2.f * crowding, id);
    }
    std::ranges::sort(walls);
    std::vector<uint32_t> result;
    result.reserve(walls.size());
    for (const auto &[cost, id] : walls)
        result.push_back(id);
    return result;
}

bool ClearReserveRamHull(const World &w, const SiegeEquipmentState &device, Pose from, Pose to) {
    const auto scale = RamScale(w, device);
    return FortressRamPassageLimit(w, RamFootprintPose(from, scale), RamFootprintPose(to, scale),
                                   RamHull(scale), &device) >= .999f;
}

bool ClearReserveRamLeg(const World &w, const SiegeEquipmentState &device, Pose from, Pose to) {
    const Pose turned{from.position, to.yaw};
    return ClearReserveRamHull(w, device, from, turned) && ClearReserveRamHull(w, device, turned, to);
}

bool ReserveLegClear(const World &w, const SiegeEquipmentState &device, Pose from, Pose to) {
    const Pose turned{from.position, to.yaw};
    if (device.kind == SiegeEquipmentKind::Ram)
        return ClearRamGround(w, from, turned) && ClearRamGround(w, turned, to) &&
            ClearReserveRamLeg(w, device, from, to);
    // Include the carriers alongside a ladder when checking its narrow passage.
    return GroundSweep(w, from, turned, ReserveLadderFootprint) >= .999f &&
           GroundSweep(w, turned, to, ReserveLadderFootprint) >= .999f;
}

std::optional<Pose> ReservePortal(const World &w, const SiegeEquipmentState &device) {
    for (uint32_t id = FortressOuterGateSegment(w); id && id <= w.siege_segments.size(); ++id) {
        const auto &segment = w.scenario.siege_segments[id - 1];
        if (segment.kind != SiegeSegmentKind::OuterGate || SiegeSegmentIntact(w, id) ||
            std::ranges::any_of(w.siege_equipment, [&](const auto &device) {
                return device.phase == SiegeEquipmentPhase::Withdrawing && device.siege_segment == id;
            }))
            continue;
        const auto &box = segment.bounds;
        Pose gate{{.5f * (box.min_x + box.max_x), .5f * (box.min_y + box.max_y), 0.f},
                  box.max_x - box.min_x < box.max_y - box.min_y ? 0.f : -.5f * Pi};
        const auto forward = Forward(gate.yaw);
        const Pose entry{gate.position - forward * 7.f, gate.yaw};
        const Pose exit{gate.position + forward * 7.f, gate.yaw};
        const bool ram = device.kind == SiegeEquipmentKind::Ram;
        if (ReserveLegClear(w, device, entry, exit) &&
            (ram || FortressRamPassageLimit(w, entry, exit, ReserveLadderFootprint, &device) >= .999f))
            return gate;
    }
    return {};
}

bool ReserveRamInWard(const World &world, const SiegeEquipmentState &ram) {
    if (ram.kind != SiegeEquipmentKind::Ram)
        return false;
    const auto &fort = *world.scenario.fortress;
    const float clearance = fort.wall_half_thickness + .5f * std::hypot(RamFootprint.width_m, RamFootprint.depth_m);
    return InDaykanOuterCurtain(fort, RamFootprintPose(ram.pose).position, clearance);
}

std::optional<Pose> ReserveCarryWaypoint(const World &w, const SiegeEquipmentState &device, Pose destination) {
    const auto &fort = *w.scenario.fortress;
    const float scale = fort.wall_half_thickness / .8f;
    const auto from = device.pose;
    const auto reachable = [&](Pose point) {
        // A rotating leg at an unchanged position is unnecessary unless it is the final pose.
        return Distance(from.position, point.position) > .05f && ReserveLegClear(w, device, from, point);
    };
    if (InDaykanOuterCurtain(fort, from.position, 6.f) || ReserveRamInWard(w, device) ||
        (ReserveInsideCurtain(w, device) && !FortressOuterLineBreached(w))) {
        if (ReserveLegClear(w, device, from, destination))
            return destination;
        // The west road joins the two gates, and the central lane runs south from the north gate.
        for (const Vec3 point : {Vec3{-26.f, destination.position.y / scale, 0.f}, Vec3{-26.f, -20.f, 0.f}}) {
            const Pose intermediate{point * scale, destination.yaw};
            if (reachable(intermediate) && ReserveLegClear(w, device, intermediate, destination))
                return intermediate;
        }
        return {};
    }
    const auto portal = ReservePortal(w, device);
    if (!portal)
        return {};
    const auto forward = Forward(portal->yaw);
    const Pose beyond{portal->position + forward * 7.f, portal->yaw};
    if (reachable(beyond))
        return beyond;
    const Pose entry{portal->position - forward * 7.f, portal->yaw};
    if (reachable(entry))
        return entry;
    if (portal->yaw != 0.f) {
        const Pose corner{{-58.f * scale, entry.position.y, 0.f}, portal->yaw};
        if (reachable(corner))
            return corner;
    }
    return {};
}

std::optional<Pose> ReserveRamRoadDetour(const World &world, const SiegeEquipmentState &ram) {
    const auto destination = RamOperation(world, ram.siege_segment).pose;
    const auto forward = Forward(destination.yaw);
    const float scale = world.scenario.fortress->wall_half_thickness / .8f;
    const float ahead = std::min(7.f * scale, .5f * Dot(destination.position - ram.pose.position, forward));
    if (ahead < 2.f * scale)
        return {};
    for (const float side : {4.f, -4.f, 5.5f, -5.5f}) {
        const Pose shoulder{ram.pose.position + Right(ram.pose.yaw) * (side * scale), ram.pose.yaw};
        const Pose beyond{shoulder.position + forward * ahead, shoulder.yaw};
        if (!ReserveLegClear(world, ram, ram.pose, shoulder) || !ReserveLegClear(world, ram, shoulder, beyond) ||
            !ReserveLegClear(world, ram, beyond, destination) || !ClearRamTraffic(world, ram, shoulder, true))
            continue;
        auto on_shoulder = ram;
        on_shoulder.pose = shoulder;
        if (ClearRamTraffic(world, on_shoulder, beyond, true))
            return shoulder;
    }
    return {};
}

void PlanDaykanReserve(World &w, const NavigationService &nav, const std::set<RegimentId> &players,
                       SiegeEquipmentState &device) {
    const auto index = uint32_t(&device - w.siege_equipment.data());
    const bool ram = device.kind == SiegeEquipmentKind::Ram;
    if (device.phase == SiegeEquipmentPhase::Carrying &&
        (ram ? AutonomousRam(device) : AutonomousLadder(device))) {
        const auto *company = FindRegiment(w, device.crew_regiment);
        if (!company || company->panic || EquipmentPlayerOverride(*company, players) ||
            !SiegeSegmentIntact(w, device.siege_segment) ||
            w.tick - device.phase_started > PickupTimeout) {
            ParkAutonomousEquipment(w, device);
            return;
        }
        if (device.withdrawal_target)
            return;
        const auto operation = ram ? RamOperation(w, device.siege_segment) : LadderOperation(w, device.siege_segment);
        if (device.pose == operation.pose &&
            (ram ? bool(StationedRamCarrier(w, device)) : CrewAtStations(w, device))) {
            CancelEquipmentOrder(w, device);
            StartEquipmentOperation(w, device, operation);
        } else if (w.tick % 12 == index % 12) {
            // Reuse the optional pose for a reserve waypoint while carrying. In the
            // Withdrawing phase it retains its original meaning and handling.
            device.withdrawal_target = ReserveCarryWaypoint(w, device, operation.pose);
        }
        return;
    }
    if (device.phase != SiegeEquipmentPhase::Parked || w.tick % 30 != index % 30)
        return;
    const auto &fort = *w.scenario.fortress;
    if (!ReserveInsideCurtain(w, device) && !ReservePortal(w, device))
        return;
    const auto gate = FortressGateSegment(w);
    uint32_t target = ram && SiegeSegmentIntact(w, gate) ? gate : 0;
    if (!ram) {
        for (const auto wall : LadderTargets(w, device)) {
            const auto operation = LadderOperation(w, wall);
            const auto top = operation.pose.position + Forward(operation.pose.yaw) * SiegeExteriorLadderRunM +
                Vec3{0.f, 0.f, fort.walk_height};
            const auto lane = Right(operation.pose.yaw) * LadderLaneOffset;
            if (CanStandOnFortressDeck(w, top - lane) && CanStandOnFortressDeck(w, top + lane) &&
                ReserveLegClear(w, device, operation.pose, operation.pose) &&
                ReserveCarryWaypoint(w, device, operation.pose)) {
                target = wall;
                break;
            }
        }
    }
    if (!target)
        return;
    std::vector<std::pair<float, RegimentId>> candidates;
    for (const auto &company : w.regiments) {
        const auto distance = Distance(company.pose.position, device.pose.position);
        if (distance <= EquipmentRecruitRange && CanRecruitEquipmentCrew(w, company, device, players))
            candidates.emplace_back(distance, company.id);
    }
    std::ranges::sort(candidates);
    for (const auto &[distance, id] : candidates) {
        const auto &company = *FindRegiment(w, id);
        const bool detached_pickup = ram && distance <= DaykanReserveRamCompanyRange;
        const auto crew = detached_pickup ? FindCrew(w, company, device, DaykanReserveRamCrewRange)
            : distance <= CrewRange ? FindCrew(w, company, device) : std::array<UnitId, 4>{};
        const auto approach = AssignedCount(crew) ? std::optional{company.pose}
            : FindPickupApproach(w, company, device, nav, true, false);
        if (!approach || !OrderEquipmentMovement(w, device, company.id, *approach))
            continue;
        device.crew_regiment = company.id;
        device.siege_segment = target;
        if (AssignedCount(crew)) {
            const auto order = device.approach_order;
            AssignCrew(w, device, crew, {});
            device.approach_order = order;
        } else {
            device.phase = SiegeEquipmentPhase::Approaching;
            PickupEvent(w, device, {}, EventKind::OrderChanged, FortressPickupOrdered);
        }
        return;
    }
}

void AdvanceReserveCarry(World &w, SiegeEquipmentState &device) {
    if (!device.withdrawal_target)
        return;
    const auto target = *device.withdrawal_target;
    const auto next = RamWithdrawalStep(device.pose, target);
    if (device.kind == SiegeEquipmentKind::Ram) {
        if (!ClearReserveRamLeg(w, device, device.pose, target) ||
            !ClearReserveRamHull(w, device, device.pose, next)) {
            device.withdrawal_target.reset();
            return;
        }
        if (!AdvanceRamPose(w, device, next)) {
            if (!ClearRamGround(w, device.pose, next, RamScale(w, device))) {
                device.withdrawal_target.reset();
            } else if (w.tick % 12 == 0 && device.siege_segment && ReserveRamInWard(w, device) &&
                       !ClearRamTraffic(w, device, next, true)) {
                // Once through the gate, an occupied straight leg can use a
                // shoulder with room for the whole frame and both maneuvers.
                if (const auto shoulder = ReserveRamRoadDetour(w, device))
                    device.withdrawal_target = shoulder;
            }
            return;
        }
    } else if (GroundSweep(w, device.pose, next, ReserveLadderFootprint) >= .999f) {
        device.pose = next;
    }
    if (device.pose == target)
        device.withdrawal_target.reset();
}

std::optional<Pose> PalaepaphosRamWaypoint(const World &world, const PalaepaphosCourt &court,
                                         const SiegeEquipmentState &ram, Pose strike) {
    const auto scale = RamScale(world, ram);
    const auto reachable = [&](Pose next) {
        const Pose turned{ram.pose.position, next.yaw};
        return next != ram.pose && ClearRamGround(world, ram.pose, turned, scale) &&
            ClearRamGround(world, turned, next, scale) && ClearReserveRamLeg(world, ram, ram.pose, next);
    };
    if (reachable(strike))
        return strike;
    const Pose outer{court.Point(-2.5f, -11.f), strike.yaw};
    for (const auto &step : {Pose{court.Point(2.5f, 0.f), strike.yaw},
                            Pose{court.Point(-2.5f, 0.f), strike.yaw}, outer})
        if (reachable(step))
            return step;
    return {};
}

bool BlocksPalaepaphosRamRoad(const PalaepaphosCourt &court, const SiegeEquipmentState &heavy) {
    const Pose outside{court.Point(-2.5f, -11.f), 0.f};
    const Pose inside{court.Point(-2.5f, 0.f), 0.f};
    const float scale = PalaepaphosLightRamScale;
    return SweepLimit(RamFootprintPose(outside, scale), RamFootprintPose(inside, scale), RamHull(scale),
                      RamFootprintPose(heavy.pose), RamFootprint) < .999f;
}

void PlanPalaepaphosRam(World &world, const NavigationService &nav, const std::set<RegimentId> &players,
                        const PalaepaphosCourt &court, SiegeEquipmentState &ram) {
    const bool light = IsPalaepaphosLightRam(world, ram);
    const auto outer = FortressOuterGateSegment(world);
    const auto inner = FortressGateSegment(world);
    const auto gate = light ? inner : outer;
    const bool clear_stranded_ram = !light && ram.phase == SiegeEquipmentPhase::Emplaced &&
        !SiegeSegmentIntact(world, outer) && SiegeSegmentIntact(world, inner) && BlocksPalaepaphosRamRoad(court, ram);
    if (ram.phase == SiegeEquipmentPhase::Withdrawing || ram.phase == SiegeEquipmentPhase::Striking ||
        (ram.phase == SiegeEquipmentPhase::Emplaced && !clear_stranded_ram))
        return;
    if (light && (SiegeSegmentIntact(world, outer) || std::ranges::any_of(world.siege_equipment, [&](const auto &other) {
            return &other != &ram && other.kind == SiegeEquipmentKind::Ram &&
                (other.phase == SiegeEquipmentPhase::Withdrawing || BlocksPalaepaphosRamRoad(court, other));
        })))
        return;
    if (!SiegeSegmentIntact(world, gate) && !clear_stranded_ram) {
        if (AutonomousRam(ram))
            ParkAutonomousEquipment(world, ram);
        return;
    }
    const auto strike = RamOperation(world, gate, RamScale(world, ram));
    if (AutonomousRam(ram)) {
        const auto *company = FindRegiment(world, ram.crew_regiment);
        if (!company || company->panic || EquipmentPlayerOverride(*company, players) ||
            world.tick - ram.phase_started > PickupTimeout) {
            ParkAutonomousEquipment(world, ram);
            return;
        }
        if (ram.phase != SiegeEquipmentPhase::Carrying)
            return;
        if (ram.pose == strike.pose && StationedRamCarrier(world, ram)) {
            StartEquipmentOperation(world, ram, strike);
        } else if (!ram.withdrawal_target && (world.tick - ram.phase_started <= 1 || world.tick % 12 == 0)) {
            ram.withdrawal_target = PalaepaphosRamWaypoint(world, court, ram, strike.pose);
        }
        return;
    }
    if ((ram.phase != SiegeEquipmentPhase::Parked && !clear_stranded_ram) ||
        (world.tick > 1 && world.tick % CourtRamRecruitTicks != 0))
        return;
    std::vector<std::pair<float, RegimentId>> candidates;
    for (const auto &company : world.regiments) {
        const auto distance = Distance(company.pose.position, ram.pose.position);
        if (distance <= EquipmentRecruitRange && CanRecruitEquipmentCrew(world, company, ram, players))
            candidates.emplace_back(distance, company.id);
    }
    std::ranges::sort(candidates);
    for (const auto &[distance, id] : candidates) {
        const auto &company = *FindRegiment(world, id);
        if (const auto crew = FindCrew(world, company, ram, DaykanReserveRamCrewRange); AssignedCount(crew)) {
            ram.crew_regiment = id;
            ram.siege_segment = gate;
            AssignCrew(world, ram, crew, {});
            if (clear_stranded_ram)
                ram.phase = SiegeEquipmentPhase::Withdrawing;
            else
                ram.withdrawal_target = PalaepaphosRamWaypoint(world, court, ram, strike.pose);
            return;
        }
        if (clear_stranded_ram)
            continue;
        if (const auto approach = FindPickupApproach(world, company, ram, nav, false, false);
            approach && OrderEquipmentMovement(world, ram, id, *approach)) {
            ram.crew_regiment = id;
            ram.siege_segment = gate;
            ram.phase = SiegeEquipmentPhase::Approaching;
            PickupEvent(world, ram, {}, EventKind::OrderChanged, FortressPickupOrdered);
            return;
        }
    }
}

void AdmitLadderAssault(World &w, const std::set<RegimentId> &players) {
    struct Candidate {
        float distance;
        UnitId soldier;
        size_t ladder;
        size_t lane;
    };
    std::vector<Candidate> candidates;
    if (std::ranges::none_of(w.siege_equipment, [&](const auto &device) { return EmplacedLadder(w, device); }))
        return;
    const FortressBodies bodies(w, nullptr, EquipmentTrafficBounds(w, false));
    std::vector<EquipmentLandingClaim> claims;
    std::vector<LadderMouth> mouths(w.siege_equipment.size());
    std::vector<bool> occupied(w.siege_equipment.size());
    for (size_t index = 0; index < w.siege_equipment.size(); ++index) {
        const auto &ladder = w.siege_equipment[index];
        if (!EmplacedLadder(w, ladder))
            continue;
        auto &mouth = mouths[index];
        mouth = InspectLadderMouth(w, bodies, ladder);
        occupied[index] =
            std::ranges::any_of(ladder.crew, [&](UnitId id) {
                const auto *unit = FindUnit(w, id);
                return unit && unit->alive;
            });
        for (size_t lane = 0; lane < ClimbingLanes; ++lane) {
            if (const auto *climber = FindUnit(w, ladder.crew[lane]); climber && climber->alive) {
                if (const auto point = ClearLadderLanding(w, bodies, ladder, lane, *climber,
                                                          mouth, std::nullopt, claims))
                    claims.push_back({*point, bodies.Radius(*climber)});
                continue;
            }
            if (occupied[index] || (!mouth.defenders.empty() && mouth.attacker_present))
                continue;
            const auto offset = LadderLane(ladder, lane);
            const auto foot = ladder.pose.position + offset;
            if (!CanStandOnFortressDeck(w, LadderTop(w, ladder) + offset))
                continue;
            for (const auto &regiment : w.regiments) {
                if (!IsSiegeAttacker(w, regiment.team) || regiment.wall_detachment || regiment.fortress_transit ||
                    (regiment.siege_assault_release && w.tick < *regiment.siege_assault_release) ||
                    players.contains(regiment.id) || FortressAssaultOrdersOverride(w, regiment) ||
                    AssignedToSiegeTower(w, regiment) ||
                    InFortressCourtyard(*w.scenario.fortress, regiment.pose.position) ||
                    std::ranges::any_of(w.siege_equipment, [&](const SiegeEquipmentState &device) {
                        return device.crew_regiment == regiment.id && device.phase != SiegeEquipmentPhase::Emplaced;
                    }))
                    continue;
                for (const auto id : regiment.units) {
                    const auto *soldier = FindUnit(w, id);
                    if (!soldier || !LadderInfantry(*soldier) || soldier->pose.position.z != foot.z ||
                        PickupOfficer(w, id) || IsSiegeEquipmentCrew(w, id))
                        continue;
                    const auto distance = Distance(soldier->pose.position, foot);
                    if (distance >= LadderAssaultRange)
                        continue;
                    const auto waypoint = LadderFootWaypoint(w, ladder, soldier->pose.position, foot,
                                                             regiment.formation.body_radius_m);
                    if (waypoint && bodies.MoveLimit(*soldier, LadderClimbStep(soldier->pose.position, *waypoint,
                                                                             .05f * soldier->speed),
                                                    DismountClearanceM) >= .999f)
                        candidates.push_back({distance, id, index, lane});
                }
            }
        }
    }
    std::ranges::sort(candidates, {}, [](const Candidate &candidate) {
        return std::tuple{candidate.distance, candidate.soldier, candidate.ladder, candidate.lane};
    });
    std::set<std::tuple<size_t, size_t, float>> full;
    for (const auto &candidate : candidates) {
        auto &ladder = w.siege_equipment[candidate.ladder];
        auto &slot = ladder.crew[candidate.lane];
        const auto &mouth = mouths[candidate.ladder];
        if (occupied[candidate.ladder] || IsSiegeEquipmentCrew(w, candidate.soldier))
            continue;
        auto &unit = *FindUnit(w, candidate.soldier);
        const auto radius = bodies.Radius(unit);
        const auto admission = std::tuple{candidate.ladder, candidate.lane, radius};
        if (full.contains(admission))
            continue;
        const auto place = ClearLadderLanding(w, bodies, ladder, candidate.lane, unit, mouth, std::nullopt, claims);
        if (!place) {
            full.insert(admission);
            continue;
        }
        slot = candidate.soldier;
        occupied[candidate.ladder] = true;
        claims.push_back({*place, bodies.Radius(unit)});
        unit.fortress_descending = false;
    }
}
} // namespace

void PlanFortressRam(World &w, const NavigationService &nav, const std::set<RegimentId> &players) {
    if (const auto court = TwoGateCourt(w)) {
        for (auto &ram : w.siege_equipment)
            if (ram.kind == SiegeEquipmentKind::Ram)
                PlanPalaepaphosRam(w, nav, players, *court, ram);
        return;
    }
    const auto reserve = DaykanReserveBegin(w);
    if (reserve != w.siege_equipment.end() && reserve->phase != SiegeEquipmentPhase::Withdrawing)
        PlanDaykanReserve(w, nav, players, *reserve);
    const auto found = std::ranges::find(w.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    if (found == w.siege_equipment.end())
        return;
    auto &ram = *found;
    if (ram.phase == SiegeEquipmentPhase::Withdrawing) {
        if (ram.siege_segment == FortressOuterGateSegment(w))
            return;
        const auto *company = FindRegiment(w, ram.crew_regiment);
        if (!company || EquipmentPlayerOverride(*company, players))
            return;
        if (ram.approach_order && company->order && company->order->id == ram.approach_order &&
            company->order->status != OrderStatus::Failed && company->order->status != OrderStatus::Cancelled)
            return;
        const auto elapsed = w.tick - ram.phase_started;
        if (elapsed < 20 || elapsed % 20 != 0 || !ram.withdrawal_target)
            return;
        for (const float side : {0.f, 2.f, -2.f}) {
            const Pose pocket{company->pose.position + Vec3{-5.f, side, 0.f}, company->pose.yaw};
            if (FindFormationRoute(nav, w, *company, pocket).status == Status::Ok) {
                const auto started = ram.phase_started;
                OrderEquipmentMovement(w, ram, company->id, pocket);
                ram.phase_started = started;
                break;
            }
        }
        return;
    }
    const auto gate = reserve != w.siege_equipment.end() ? FortressOuterGateSegment(w) : FortressAssaultGateSegment(w);
    const bool daykan = w.scenario.fortress->castle_town;
    if (AutonomousRam(ram)) {
        const auto *regiment = FindRegiment(w, ram.crew_regiment);
        if (!regiment || regiment->panic || EquipmentPlayerOverride(*regiment, players)) {
            ParkAutonomousEquipment(w, ram);
            return;
        }
        if (ram.phase == SiegeEquipmentPhase::Striking)
            return;
        if (ram.siege_segment != gate || !SiegeSegmentIntact(w, ram.siege_segment)) {
            ParkAutonomousEquipment(w, ram);
            return;
        }
        if (ram.phase != SiegeEquipmentPhase::Carrying)
            return;
        const auto operation = RamOperation(w, gate);
        const bool direct = daykan && CanRollRamDirectly(w, ram, operation.pose);
        const bool just_claimed = !ram.approach_order && w.tick - ram.phase_started == 1;
        if (ram.approach_order && (!regiment->order || regiment->order->id != ram.approach_order ||
            regiment->order->status == OrderStatus::Cancelled || regiment->order->status == OrderStatus::Failed ||
            w.tick - ram.phase_started > PickupTimeout)) {
            if (!direct) {
                ParkAutonomousEquipment(w, ram);
                return;
            }
            if (std::ranges::any_of(w.pending_orders, [&](const Order &order) {
                return order.id == ram.approach_order;
            }))
                return;
            CancelEquipmentOrder(w, ram);
            ram.approach_order = {};
        }
        if (ram.pose == operation.pose &&
            (daykan ? bool(StationedRamCarrier(w, ram)) : CrewAtStations(w, ram)) &&
            (ram.approach_order || daykan)) {
            CancelEquipmentOrder(w, ram);
            StartEquipmentOperation(w, ram, operation);
        } else if (!ram.approach_order) {
            if (direct) {
                // Bring replacements as far as the formation fits. The
                // carriers can take the road beyond that point themselves.
                if (just_claimed || w.tick % 32 == 0)
                    if (const auto post = FindDaykanRamEscortPost(w, *regiment, operation))
                        OrderEquipmentMovement(w, ram, regiment->id, *post);
                return;
            }
            const auto destination = FindEquipmentEscortApproach(w, nav, *regiment, operation, true);
            if (!destination || !OrderEquipmentMovement(w, ram, regiment->id, *destination))
                ParkAutonomousEquipment(w, ram);
        }
        return;
    }
    const bool recovering = ram.phase_started != 0;
    const bool just_dropped = recovering && w.tick - ram.phase_started == 1;
    if (ram.phase != SiegeEquipmentPhase::Parked || !SiegeSegmentIntact(w, gate) ||
        (!just_dropped && w.tick > 1 && w.tick % RamRetryTicks != 0))
        return;

    const auto operation = RamOperation(w, gate);
    const bool direct = daykan && CanRollRamDirectly(w, ram, operation.pose);
    std::vector<std::pair<float, RegimentId>> candidates;
    for (const auto &regiment : w.regiments) {
        const auto distance = Distance(regiment.pose.position, ram.pose.position);
        // Give the tower planner first use of its owning company as the bridge lowers.
        // Once the bridge has been ready for a planning cycle, a free company can take the ram.
        if (!recovering && std::ranges::any_of(w.siege_towers, [&](const SiegeTowerState &tower) {
                return tower.regiment == regiment.id && tower.phase != SiegeTowerPhase::Destroyed &&
                    (tower.phase != SiegeTowerPhase::Deployed || w.tick - tower.phase_started < RamRetryTicks);
            }))
            continue;
        const bool near_pickup = distance <= EquipmentRecruitRange && regiment.pose.position.x < operation.pose.position.x;
        const bool can_relieve = recovering && (!daykan || distance <= 2.f * EquipmentRecruitRange);
        if ((near_pickup || can_relieve) &&
            CanRecruitEquipmentCrew(w, regiment, ram, players))
            candidates.emplace_back(distance, regiment.id);
    }
    std::ranges::sort(candidates);
    size_t probes = candidates.size();
    if (daykan && candidates.size() > DaykanRamPickupProbesPerRetry) {
        const auto groups = (candidates.size() - 1) / DaykanRamPickupProbesPerRetry + 1;
        const auto offset = just_dropped ? 0 : (w.tick / RamRetryTicks % groups) * DaykanRamPickupProbesPerRetry;
        std::rotate(candidates.begin(), candidates.begin() + offset, candidates.end());
        probes = DaykanRamPickupProbesPerRetry;
    }
    for (const auto &[distance, id] : std::span(candidates).first(probes)) {
        const auto &regiment = *FindRegiment(w, id);
        const auto size = Footprint(regiment);
        const float reach = CrewRange + (direct ? .5f * std::hypot(size.width_m, size.depth_m) : 0.f);
        const auto crew = distance <= reach ? FindCrew(w, regiment, ram) : std::array<UnitId, 4>{};
        if (AssignedCount(crew)) {
            if (!direct && !FindEquipmentEscortApproach(w, nav, regiment, operation, true))
                continue;
            ram.crew_regiment = id;
            ram.siege_segment = gate;
            AssignCrew(w, ram, crew, {});
            return;
        }
        const auto approach = FindPickupApproach(w, regiment, ram, nav, daykan, !daykan);
        if (!approach)
            continue;
        auto assembled = regiment;
        assembled.pose = *approach;
        if ((direct || FindEquipmentEscortApproach(w, nav, assembled, operation, true)) &&
            OrderEquipmentMovement(w, ram, id, *approach)) {
            ram.crew_regiment = id;
            ram.siege_segment = gate;
            ram.phase = SiegeEquipmentPhase::Approaching;
            PickupEvent(w, ram, {}, EventKind::OrderChanged, FortressPickupOrdered);
            return;
        }
    }
}

static void PlanLadderPlacement(World &w, const NavigationService &nav, const std::set<RegimentId> &players,
                                SiegeEquipmentState &ladder) {
    if (AutonomousLadder(ladder)) {
        const auto *regiment = FindRegiment(w, ladder.crew_regiment);
        if (!regiment || regiment->panic || EquipmentPlayerOverride(*regiment, players) ||
            (ladder.phase == SiegeEquipmentPhase::Raising && FortressAssaultOrdersOverride(w, *regiment)) ||
            !SiegeSegmentIntact(w, ladder.siege_segment)) {
            ParkAutonomousEquipment(w, ladder);
            return;
        }
        if (ladder.phase == SiegeEquipmentPhase::Approaching || ladder.phase == SiegeEquipmentPhase::Raising)
            return;
        if (ladder.approach_order && (!regiment->order || regiment->order->id != ladder.approach_order ||
            regiment->order->status == OrderStatus::Cancelled || regiment->order->status == OrderStatus::Failed ||
            w.tick - ladder.phase_started > PickupTimeout)) {
            ParkAutonomousEquipment(w, ladder);
            return;
        }
        const auto operation = LadderOperation(w, ladder.siege_segment);
        if (ladder.approach_order && Distance(ladder.pose.position, operation.pose.position) < PlacementRadius &&
            CrewAtStations(w, ladder) && GroundSweep(w, ladder.pose, operation.pose, .70f) >= .999f) {
            CancelEquipmentOrder(w, ladder);
            StartEquipmentOperation(w, ladder, operation);
        } else if (!ladder.approach_order) {
            const auto escort = FindEquipmentEscortApproach(w, nav, *regiment, operation);
            if (!escort || !OrderEquipmentMovement(w, ladder, regiment->id, *escort))
                ParkAutonomousEquipment(w, ladder);
        }
        return;
    }
    if (ladder.phase != SiegeEquipmentPhase::Parked ||
        (ladder.phase_started && w.tick - ladder.phase_started < RamRetryTicks) ||
        (w.tick > 1 && w.tick % RamRetryTicks != 0))
        return;
    if (std::ranges::any_of(w.siege_equipment, [&](const auto &device) {
            return device.kind == SiegeEquipmentKind::Ram && !AutonomousRam(device) &&
                device.phase_started == w.tick && players.contains(device.crew_regiment);
        }))
        return;

    RegimentId ram_reserve;
    const auto ram = std::ranges::find(w.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    const auto gate = FortressGateSegment(w);
    if (w.tick <= 2 * RamRetryTicks && ram != w.siege_equipment.end() && ram->phase == SiegeEquipmentPhase::Parked &&
        SiegeSegmentIntact(w, gate)) {
        const auto gate_approach = RamOperation(w, gate).pose.position;
        float nearest = EquipmentRecruitRange;
        for (const auto &regiment : w.regiments) {
            const auto distance = Distance(regiment.pose.position, ram->pose.position);
            if (distance < nearest && regiment.pose.position.x < gate_approach.x &&
                CanRecruitEquipmentCrew(w, regiment, *ram, players)) {
                nearest = distance;
                ram_reserve = regiment.id;
            }
        }
    }
    if (!ram_reserve && TwoGateCourt(w) && FortressOuterLineBreached(w)) {
        // Keep the last available company on the gate road. The teams already
        // carrying a ram or ladder are excluded by CanRecruitEquipmentCrew.
        auto entrance = SiegeSegmentAimPoint(w, FortressOuterGateSegment(w));
        entrance.z = 0.f;
        for (const auto &company : w.regiments) {
            if (Distance(company.pose.position, entrance) > EquipmentRecruitRange ||
                !CanRecruitEquipmentCrew(w, company, ladder, players))
                continue;
            const auto authored = std::ranges::lower_bound(w.scenario.regiments, company.id, {}, &RegimentSpec::id);
            if (authored == w.scenario.regiments.end() || authored->id != company.id ||
                std::abs(authored->pose.position.y - entrance.y) > Footprint(company).width_m + 2.5f)
                continue;
            if (ram_reserve) {
                ram_reserve = {};
                break;
            }
            ram_reserve = company.id;
        }
    }

    std::vector<std::pair<float, RegimentId>> candidates;
    for (const auto &regiment : w.regiments) {
        const auto distance = Distance(regiment.pose.position, ladder.pose.position);
        if (regiment.id != ram_reserve && distance <= EquipmentRecruitRange &&
            CanRecruitEquipmentCrew(w, regiment, ladder, players))
            candidates.emplace_back(distance, regiment.id);
    }
    std::ranges::sort(candidates);
    const auto walls = LadderTargets(w, ladder);
    for (const auto &[distance, id] : candidates) {
        const auto &regiment = *FindRegiment(w, id);
        const auto crew = distance <= CrewRange ? FindCrew(w, regiment, ladder) : std::array<UnitId, 4>{};
        const bool daykan = w.scenario.fortress->castle_town;
        const auto approach = AssignedCount(crew) ? std::optional<Pose>{regiment.pose}
            : FindPickupApproach(w, regiment, ladder, nav, daykan, !daykan);
        if (!approach)
            continue;
        auto assembled = regiment;
        assembled.pose = *approach;
        for (const auto wall : walls) {
            const auto operation = LadderOperation(w, wall);
            if (!FindEquipmentEscortApproach(w, nav, assembled, operation))
                continue;
            if (AssignedCount(crew)) {
                ladder.crew_regiment = id;
                ladder.siege_segment = wall;
                AssignCrew(w, ladder, crew, {});
                return;
            }
            if (OrderEquipmentMovement(w, ladder, id, *approach)) {
                ladder.crew_regiment = id;
                ladder.siege_segment = wall;
                ladder.phase = SiegeEquipmentPhase::Approaching;
                PickupEvent(w, ladder, {}, EventKind::OrderChanged, FortressPickupOrdered);
                return;
            }
        }
    }
}

static void PlanOuterLadderRecovery(World &w, const NavigationService &nav, const std::set<RegimentId> &players,
                                    SiegeEquipmentState &ladder) {
    constexpr Tick RetryTicks = 20;
    if (ladder.phase != SiegeEquipmentPhase::Parked ||
        w.tick % RetryTicks != uint32_t(&ladder - w.siege_equipment.data()) % RetryTicks)
        return;

    std::vector<std::pair<float, RegimentId>> candidates;
    for (const auto &regiment : w.regiments) {
        const auto distance = Distance(regiment.pose.position, ladder.pose.position);
        if (distance <= EquipmentRecruitRange && CanRecruitEquipmentCrew(w, regiment, ladder, players))
            candidates.emplace_back(distance, regiment.id);
    }
    std::ranges::sort(candidates);
    if (candidates.empty())
        return;
    // Keep direct approaches ranked by distance. Stagger the one possible grid
    // detour so a disconnected near company cannot starve the other candidates.
    const auto probe = (w.tick - ladder.phase_started) / RetryTicks % candidates.size();
    const auto detour_company = candidates[probe].second;
    for (const auto &[distance, id] : candidates) {
        const auto &regiment = *FindRegiment(w, id);
        const auto crew = FindCrew(w, regiment, ladder);
        if (AssignedCount(crew)) {
            ladder.crew_regiment = id;
            AssignCrew(w, ladder, crew, {});
            return;
        }
        if (const auto approach = FindPickupApproach(w, regiment, ladder, nav, true, id == detour_company);
            approach && OrderEquipmentMovement(w, ladder, id, *approach)) {
            ladder.crew_regiment = id;
            ladder.phase = SiegeEquipmentPhase::Approaching;
            PickupEvent(w, ladder, {}, EventKind::OrderChanged, FortressPickupOrdered);
            return;
        }
    }
}

static void PlanOuterLadderSupport(World &w, const NavigationService &nav, const std::set<RegimentId> &players,
                                   SiegeEquipmentState &ladder) {
    if (ladder.phase != SiegeEquipmentPhase::Emplaced)
        return;
    const auto *company = FindRegiment(w, ladder.crew_regiment);
    const auto forward = Forward(ladder.pose.yaw);
    const bool available = company && !EquipmentPlayerOverride(*company, players) &&
        !FortressAssaultOrdersOverride(w, *company) && !AssignedToSiegeTower(w, *company) &&
        !company->melee_engaged && !company->fortress_transit &&
        Dot(company->pose.position - ladder.pose.position, forward) <= 0.f &&
        std::ranges::any_of(company->units, [&](UnitId id) {
            const auto *unit = FindUnit(w, id);
            return unit && unit->pose.position.z == ladder.pose.position.z && AvailableCrewMember(w, *unit);
        }) && std::ranges::none_of(w.siege_equipment, [&](const auto &other) {
            return &other != &ladder && other.crew_regiment == company->id &&
                (other.phase != SiegeEquipmentPhase::Emplaced || other.approach_order);
        });
    if (ladder.approach_order) {
        if (available && ((company->order && company->order->id == ladder.approach_order &&
                           company->order->status <= OrderStatus::Completed) ||
                          std::ranges::any_of(w.pending_orders, [&](const Order &order) {
                              return order.id == ladder.approach_order;
                          })))
            return;
        CancelEquipmentOrder(w, ladder);
        ladder.approach_order = {};
    }
    if (!available || (w.tick > 1 && w.tick % 20 != company->id.value % 20) ||
        !CanStandOnFortressDeck(w, *ladder.outer_landing))
        return;

    // Keep the entire front rank behind the foot, with room for the files already climbing.
    const auto size = Footprint(*company);
    const auto right = Right(ladder.pose.yaw);
    const auto overlaps = [&](const Order &order, Pose post) {
        const auto *other = FindRegiment(w, order.recipient);
        return other && other->id != company->id && order.status <= OrderStatus::Completed &&
            order.type == OrderType::MoveTo && order.priority >= EquipmentOrderPriority &&
            RectanglesOverlap(post, size, {order.point, order.facing.value_or(other->pose.yaw)}, Footprint(*other));
    };
    for (const float gap : {5.f, 8.f, 11.f})
        for (const float side : {0.f, -3.5f, 3.5f}) {
            Pose post{ladder.pose.position - forward * (gap + .5f * size.depth_m) + right * side, ladder.pose.yaw};
            post.position = ClearFortressRamApproach(w, nav, *company, post);
            if (std::ranges::any_of(w.pending_orders, [&](const Order &order) { return overlaps(order, post); }) ||
                std::ranges::any_of(w.regiments, [&](const auto &regiment) {
                    return regiment.order && overlaps(*regiment.order, post);
                }))
                continue;
            if (FindFormationRoute(nav, w, *company, post).status == Status::Ok &&
                OrderEquipmentMovement(w, ladder, company->id, post))
                return;
        }
}

void PlanFortressLadder(World &w, const NavigationService &nav, const std::set<RegimentId> &players) {
    for (auto &ladder : w.siege_equipment)
        if (ladder.outer_landing) {
            PlanOuterLadderRecovery(w, nav, players, ladder);
            PlanOuterLadderSupport(w, nav, players, ladder);
        }
    const bool outer_access = !w.scenario.fortress->castle_town || !FortressOuterGateSegment(w) || FortressOuterLineBreached(w);
    for (auto &ladder : w.siege_equipment) {
        if (ladder.kind != SiegeEquipmentKind::Ladder || ladder.outer_landing)
            continue;
        if (DaykanReserveEquipment(w, ladder)) {
            if (outer_access || ReserveInsideCurtain(w, ladder))
                PlanDaykanReserve(w, nav, players, ladder);
        } else if (outer_access) {
            PlanLadderPlacement(w, nav, players, ladder);
        }
    }
    AdmitLadderAssault(w, players);
}

Vec3 ClearFortressRamApproach(const World &world, const NavigationService &nav,
                              const RegimentState &regiment, Pose staging) {
    const auto ram = std::ranges::find(world.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    const auto gate_id = FortressAssaultGateSegment(world);
    if (ram == world.siege_equipment.end() || !gate_id ||
        (!SiegeSegmentIntact(world, gate_id) && ram->phase != SiegeEquipmentPhase::Withdrawing))
        return staging.position;

    const auto &gate = world.scenario.siege_segments[gate_id - 1].bounds;
    const auto size = Footprint(regiment);
    const float center_y = .5f * (gate.min_y + gate.max_y);
    const float offset = staging.position.y - center_y;
    const float shoulder = 3.f + .5f * size.width_m;
    if (std::abs(staging.yaw) > .01f || staging.position.x < gate.min_x - 20.f ||
        staging.position.x > gate.min_x || std::abs(offset) >= shoulder)
        return staging.position;

    const float preferred = offset < 0.f ? -1.f : 1.f;
    // Keep an already-issued yielding destination while the company marches there.
    if (regiment.order && regiment.order->priority == PlayerOrderPriority - 2 &&
        regiment.order->status != OrderStatus::Failed && regiment.order->status != OrderStatus::Cancelled &&
        regiment.order->point.x <= staging.position.x &&
        regiment.order->point.x >= staging.position.x - 4.f &&
        std::abs(std::abs(regiment.order->point.y - center_y) - shoulder) < .001f)
        return regiment.order->point;

    if (world.tick % 20 != regiment.id.value % 20)
        return staging.position;

    for (float retreat : {0.f, 2.f, 4.f})
        for (float side : {preferred, -preferred}) {
            const Pose pocket{{staging.position.x - retreat, center_y + side * shoulder, staging.position.z},
                              staging.yaw};
            if (FindFormationRoute(nav, world, regiment, pocket).status == Status::Ok)
                return pocket.position;
        }
    return staging.position;
}

Vec3 FortressRamClearanceGoal(const World &world, const RegimentState &regiment, const UnitState &unit,
                              Vec3 station) {
    if (regiment.panic || regiment.melee_engaged || regiment.wall_detachment || !unit.alive ||
        unit.control == ControlMode::PlayerControlled || unit.platform != BattlePlatform::None ||
        unit.troop == UnitTroop::Mounted || std::abs(unit.pose.position.z) > .25f ||
        !IsSiegeAttacker(world, regiment.team))
        return station;
    const auto ram = std::ranges::find_if(world.siege_equipment, [](const auto &equipment) {
        return equipment.kind == SiegeEquipmentKind::Ram &&
            (equipment.phase == SiegeEquipmentPhase::Carrying || equipment.phase == SiegeEquipmentPhase::Striking ||
             equipment.phase == SiegeEquipmentPhase::Withdrawing);
    });
    if (ram == world.siege_equipment.end())
        return station;
    const auto offset = unit.pose.position - ram->pose.position;
    const auto right = Right(ram->pose.yaw);
    const float sideways = Dot(offset, right);
    const auto radius = regiment.formation.body_radius_m;
    if (ram->phase == SiegeEquipmentPhase::Carrying) {
        const auto forward = Forward(ram->pose.yaw);
        const auto stationed = station - ram->pose.position;
        const float side_at_station = Dot(stationed, right);
        const float clearance = .5f * RamFootprint.width_m + radius + .8f;
        const float along = Dot(offset, forward);
        if (along < -RamRearM - 1.f || along > RamFrontM + 2.5f ||
            std::abs(sideways) > clearance + 2.f ||
            (std::abs(sideways) >= clearance && std::abs(side_at_station) >= clearance))
            return station;
        // Nearby ranks make room before the ram reaches them. Keep their posts and orders intact.
        const float near = std::abs(sideways) > .05f ? sideways : side_at_station;
        const float preferred = near < 0.f ? -1.f : 1.f;
        for (const float side : {preferred, -preferred}) {
            if (side * sideways >= clearance)
                return unit.pose.position;
            const auto pocket = unit.pose.position + right * (side * (clearance + std::abs(side_at_station)) - sideways);
            if (GroundSweep(world, unit.pose, {pocket, unit.pose.yaw}, 2.f * radius) >= .999f)
                return pocket;
        }
        return station;
    }
    const float swing = std::hypot(.5f * RamFootprint.width_m, RamFrontM);
    const float distance = std::hypot(offset.x, offset.y);
    if (distance < swing + radius + .08f) {
        const auto clearance = swing + radius + .28f;
        const auto bearing = distance > .02f ? std::atan2(offset.y, offset.x)
            : (sideways < 0.f ? ram->pose.yaw - Pi * .5f : ram->pose.yaw + Pi * .5f);
        for (const float turn : {0.f, .38f, -.38f}) {
            const auto pocket = ram->pose.position + Forward(bearing + turn) * clearance;
            if (GroundSweep(world, unit.pose, {pocket, unit.pose.yaw}, 2.f * radius) >= .999f)
                return pocket;
        }
    }
    if (regiment.following_officer ||
        (regiment.order && (regiment.order->player_direct || regiment.order->priority >= PlayerOrderPriority)))
        return station;
    const auto start = RamOperation(world, ram->siege_segment).pose.position;
    const auto &gate = world.scenario.siege_segments[ram->siege_segment - 1].bounds;
    const auto finish = ram->withdrawal_target ? ram->withdrawal_target->position
                                              : Vec3{start.x - .75f, gate.max_y + RamParkingShoulder, start.z};
    const float padding = 2.9f + radius;
    const float west = std::min(start.x, finish.x) - padding;
    const float east = std::max(start.x, finish.x) + padding;
    const float south = std::min(start.y, finish.y) - padding;
    const float north = std::max(start.y, finish.y) + padding;
    const auto in_lane = [&](Vec3 p) {
        return p.x > west + .05f && p.x < east && p.y > south + .05f && p.y < north - .05f;
    };
    if ((!in_lane(station) && !in_lane(unit.pose.position)) || Distance(unit.pose.position, station) > 5.f)
        return station;

    // Let the ordinary rank movement clear the planned swept area without relocating a soldier.
    constexpr float MaxSidestep = 3.6f;
    Vec3 goal = station;
    float best = MaxSidestep;
    for (Vec3 place : {Vec3{west, station.y, station.z}, Vec3{station.x, south, station.z},
                       Vec3{station.x, north, station.z}}) {
        const auto shift = Distance(station, place);
        const float width = 2.f * regiment.formation.body_radius_m;
        if (shift < best &&
            GroundSweep(world, unit.pose, {place, unit.pose.yaw}, width) >= .999f) {
            goal = place;
            best = shift;
        }
    }
    if (!in_lane(station) &&
        Dot(station - unit.pose.position, unit.pose.position - start) > 0.f)
        return station;
    return goal;
}

namespace {
constexpr float TowerSpeed = 1.05f;
constexpr size_t TowerArcherStart = 4;
constexpr float TowerBoardingRange = 7.f;
constexpr float TowerSupportRange = 70.f;
constexpr Tick TowerSupportRetryTicks = 20;
constexpr float TowerHalfWidth = 2.48f;
constexpr float TowerRear = 3.2f;
constexpr float TowerFront = 2.2f;

float DaykanScale(const World &w) {
    return w.scenario.fortress->wall_half_thickness / .8f;
}

bool IsEngineArcher(const World &w, const UnitState &unit) {
    return unit.alive && unit.control == ControlMode::FormationControlled && unit.archer &&
        unit.troop != UnitTroop::Mounted && unit.platform == BattlePlatform::None &&
        (unit.ranged_weapon == RangedWeapon::Bow || unit.ranged_weapon == RangedWeapon::Crossbow) &&
        !IsSiegeEquipmentCrew(w, unit.id) && !PickupOfficer(w, unit.id);
}

Vec3 MantletLead(const RegimentState &regiment) {
    return regiment.pose.position + Forward(regiment.pose.yaw) * (.5f * Footprint(regiment).depth_m + 2.2f);
}

Vec3 MantletStation(const SiegeMantletState &mantlet, size_t index) {
    return mantlet.pose.position - Forward(mantlet.pose.yaw) * .68f +
        Right(mantlet.pose.yaw) * (index ? .64f : -.64f);
}

float TowerLane(size_t seat) {
    constexpr float Lanes[] = {.48f, 1.22f, .63f};
    return (seat % 2 ? 1.f : -1.f) * Lanes[seat / 2];
}

Vec3 TowerStation(const World &w, const SiegeTowerState &tower, size_t seat, float scale) {
    constexpr float Decks[] = {.95f, SiegeTowerBridgeHeightM, SiegeTowerRoofM};
    constexpr float Rows[] = {-.65f, .20f, .70f};
    const auto floor = seat / 2;
    auto place = tower.pose.position + Forward(tower.pose.yaw) * (Rows[floor] * scale)
        + Right(tower.pose.yaw) * (TowerLane(seat) * scale);
    place.z = Decks[floor] * (SiegeTowerBridgeElevation(*w.scenario.fortress, tower) / SiegeTowerBridgeHeightM);
    return place;
}

Pose TowerDock(const SiegeTowerState &tower, float scale) {
    auto at = tower.landing - Forward(tower.pose.yaw) * (SiegeTowerBridgeReachM * scale);
    at.z = tower.pose.position.z;
    return {at, tower.pose.yaw};
}

Vec3 TowerEntry(const SiegeTowerState &tower, size_t lane, float scale) {
    // Board at the opening between the middle and rear wheels.
    const auto side = lane ? 1.f : -1.f;
    return tower.pose.position - Forward(tower.pose.yaw) * (1.32f * scale) +
        Right(tower.pose.yaw) * (side * (TowerHalfWidth + .40f) * scale);
}

bool IsTowerSupportOrder(const Order &order) {
    // The target is the allied tower's owning company. The order also persists when its
    // recipient reaches the rear of the tower, so restored battles keep the same feeder company.
    return order.type == OrderType::MoveTo && !order.player_direct &&
        order.priority == EquipmentOrderPriority && order.target_regiment;
}

const Order *TowerSupportOrder(const RegimentState &regiment) {
    return regiment.order && IsTowerSupportOrder(*regiment.order) &&
        regiment.order->status <= OrderStatus::Completed ? &*regiment.order : nullptr;
}

const SiegeTowerState *SupportedTower(const World &w, const Order &order) {
    const SiegeTowerState *nearest = nullptr;
    float best = std::numeric_limits<float>::max();
    for (const auto &tower : w.siege_towers) {
        if (tower.regiment != order.target_regiment || tower.phase == SiegeTowerPhase::Advancing)
            continue;
        const auto distance = Distance(tower.pose.position, order.point);
        if (distance < best) {
            nearest = &tower;
            best = distance;
        }
    }
    return nearest && nearest->phase != SiegeTowerPhase::Destroyed ? nearest : nullptr;
}

bool AvailableTowerCompany(const World &w, const RegimentState &regiment, const SiegeTowerState &tower) {
    if (!IsSiegeAttacker(w, regiment.team) || regiment.wall_detachment || regiment.fortress_transit ||
        regiment.melee_engaged || regiment.speed <= 0.f || FortressAssaultOrdersOverride(w, regiment) ||
        (regiment.order && (regiment.order->player_direct || regiment.order->priority >= PlayerOrderPriority)) ||
        std::abs(regiment.pose.position.z - tower.pose.position.z) > .18f ||
        Dot(regiment.pose.position - tower.landing, Forward(tower.pose.yaw)) >= 0.f)
        return false;
    if (std::ranges::any_of(w.siege_equipment, [&](const SiegeEquipmentState &equipment) {
        return equipment.crew_regiment == regiment.id && equipment.phase != SiegeEquipmentPhase::Emplaced &&
            (!equipment.outer_landing || equipment.phase == SiegeEquipmentPhase::Approaching);
    }))
        return false;
    return std::ranges::any_of(regiment.units, [&](UnitId id) {
        const auto *unit = FindUnit(w, id);
        return unit && unit->pose.position.z == tower.pose.position.z && unit->speed > 0.f &&
            (AvailableCrewMember(w, *unit) || (LadderInfantry(*unit) &&
                std::ranges::find(tower.boarders, id, &SiegeTowerBoarder::unit) != tower.boarders.end()));
    });
}

bool CompanyAtTower(const RegimentState &regiment, const Order &order, float scale) {
    return Distance(regiment.pose.position, order.point) <= std::max(1.5f, 2.f * scale);
}

std::optional<Pose> TowerSupportPost(const World &w, const NavigationService &nav, const RegimentState &regiment,
                                    const SiegeTowerState &tower, std::span<const FormationBlock> occupied, float scale) {
    const auto size = Footprint(regiment);
    const float depth = (TowerRear + 1.75f) * scale + .5f * size.depth_m;
    const auto forward = Forward(tower.pose.yaw);
    const auto right = Right(tower.pose.yaw);
    for (const float side : {0.f, -2.4f, 2.4f}) {
        const Pose post{tower.pose.position - forward * depth + right * (side * scale), tower.pose.yaw};
        if (std::ranges::any_of(occupied, [&](const auto &other) {
                return RectanglesOverlap(post, size, other.pose, other.footprint);
            }))
            continue;
        if (FindFormationRoute(nav, w, regiment, post).status == Status::Ok)
            return post;
    }
    return {};
}

std::optional<Vec3> TowerApproach(const World &w, const SiegeTowerState &tower, Vec3 from,
                                  Vec3 entry, float radius, float scale) {
    const auto forward = Forward(tower.pose.yaw);
    const Pose hull{tower.pose.position + forward * (.5f * (TowerFront - TowerRear) * scale), tower.pose.yaw};
    const FormationFootprint footprint{2.f * TowerHalfWidth * scale, (TowerFront + TowerRear) * scale};
    const FormationFootprint body{2.f * radius, 2.f * radius};
    const auto clear = [&](Vec3 start, Vec3 end) {
        return UnitTerrainLimit(w, start, end, radius) >= .999f &&
            SweepLimit({start, tower.pose.yaw}, {end, tower.pose.yaw}, body, hull, footprint) >= .999f;
    };
    if (clear(from, entry))
        return entry;
    const auto around_rear = entry - forward * ((TowerRear + .55f - 1.32f) * scale);
    if (clear(from, around_rear) && clear(around_rear, entry))
        return around_rear;
    return {};
}

std::optional<Vec3> TowerLandingStep(const World &w, const FortressBodies &bodies,
                                    const SiegeTowerState &tower, const UnitState &unit,
                                    Vec3 landing, std::optional<float> step, float scale) {
    const auto side = Right(tower.pose.yaw);
    const auto forward = Forward(tower.pose.yaw);
    if (EquipmentExitReserved(w, bodies, unit, landing, forward))
        return {};
    for (float depth : {0.f, .35f, -.35f, .5f, -.5f})
        for (float lateral : {0.f, -.25f, .25f, -.50f, .50f, -.75f, .75f}) {
            const auto place = landing + (side * lateral + forward * depth) * scale;
            if (!EquipmentLandingClear(w, bodies, unit, landing, place, {}))
                continue;
            if (!step)
                return place;
            const auto next = LadderClimbStep(unit.pose.position, place, *step);
            if (bodies.MoveLimit(unit, next, DismountClearanceM) >= .999f)
                return next;
        }
    return {};
}

UnitId RecruitTowerBoarder(const World &w, const FortressBodies &bodies, const SiegeTowerState &tower,
                         size_t lane, float scale) {
    const auto entry = TowerEntry(tower, lane, scale);
    std::pair<float, UnitId> best{TowerBoardingRange * scale, {}};
    for (const auto &regiment : w.regiments) {
        const auto *order = TowerSupportOrder(regiment);
        if (!order || SupportedTower(w, *order) != &tower || !CompanyAtTower(regiment, *order, scale) ||
            !AvailableTowerCompany(w, regiment, tower))
            continue;
        for (const auto id : regiment.units) {
            const auto *unit = FindUnit(w, id);
            if (!unit || unit->pose.position.z != entry.z || !AvailableCrewMember(w, *unit) ||
                unit->speed <= 0.f || !LadderInfantry(*unit))
                continue;
            const auto candidate = std::pair{Distance(unit->pose.position, entry), id};
            if (candidate >= best)
                continue;
            const auto goal = TowerApproach(w, tower, unit->pose.position, entry, regiment.formation.body_radius_m, scale);
            if (!goal || bodies.MoveLimit(*unit, LadderClimbStep(unit->pose.position, *goal, .05f * unit->speed),
                                          DismountClearanceM) < .999f)
                continue;
            best = candidate;
        }
    }
    return best.second;
}

void AdvanceTowerBoarder(World &w, FortressBodies &bodies, SiegeTowerState &tower, size_t lane, float scale) {
    using Phase = SiegeTowerBoardingPhase;
    auto &boarder = tower.boarders[lane];
    const auto side = Right(tower.pose.yaw);
    const auto landing = tower.landing + side * (TowerLane(lane + 2) * scale);
    if (!boarder.unit) {
        const auto bays = FortressWallBays(w);
        if (!WallLandingHasRoom(w, bodies, bays, landing, .25f))
            return;
        const auto id = RecruitTowerBoarder(w, bodies, tower, lane, scale);
        auto *candidate = FindUnit(w, id);
        if (!candidate || !WallLandingHasRoom(w, bodies, bays, landing, FileBodyRadius(w, *candidate)) ||
            !TowerLandingStep(w, bodies, tower, *candidate, landing, std::nullopt, scale))
            return;
        boarder.unit = id;
        candidate->fortress_descending = false;
    }
    auto *unit = FindUnit(w, boarder.unit);
    if (!unit || !unit->alive || unit->control == ControlMode::PlayerControlled) {
        boarder = {};
        return;
    }
    const auto position = unit->pose.position;
    const auto entry = TowerEntry(tower, lane, scale);
    const auto bridge_height = SiegeTowerBridgeElevation(*w.scenario.fortress, tower);
    const float climb_step = .05f * std::min(unit->speed, 1.75f);
    if (boarder.phase == Phase::Landing) {
        if (const auto next = TowerLandingStep(w, bodies, tower, *unit, landing, climb_step, scale)) {
            bodies.Move(*unit, *next);
            if (next->z == landing.z) {
                RecordWallAscent(w, *unit);
                boarder = {};
            }
        }
        return;
    }
    auto mount = entry - side * (Dot(entry - tower.pose.position, side) - Dot(landing - tower.landing, side));
    mount.z = tower.pose.position.z + .95f * bridge_height / SiegeTowerBridgeHeightM;
    auto goal = mount;
    float step = climb_step;
    if (boarder.phase == Phase::Approaching) {
        const auto *regiment = FindRegiment(w, unit->regiment);
        const auto *order = regiment ? TowerSupportOrder(*regiment) : nullptr;
        if (!order || SupportedTower(w, *order) != &tower || !LadderInfantry(*unit) ||
            !AvailableTowerCompany(w, *regiment, tower)) {
            boarder = {};
            return;
        }
        const auto approach = TowerApproach(w, tower, position, entry, regiment->formation.body_radius_m, scale);
        if (!approach) {
            boarder = {};
            return;
        }
        goal = *approach;
        step = .05f * unit->speed;
    } else if (boarder.phase == Phase::Climbing) {
        goal.z = bridge_height;
    } else if (boarder.phase == Phase::Crossing) {
        goal = landing;
        goal.z = bridge_height;
    }
    const auto next = LadderClimbStep(position, goal, step);
    if (w.scenario.rules.tactical_command && boarder.phase == Phase::Crossing && next == goal &&
        !TowerLandingStep(w, bodies, tower, *unit, landing, std::nullopt, scale))
        return;
    if (bodies.MoveLimit(*unit, next, DismountClearanceM) < .999f)
        return;
    const auto travel = next - position;
    if (travel.x != 0.f || travel.y != 0.f)
        unit->pose.yaw = std::atan2(travel.y, travel.x);
    bodies.Move(*unit, next);
    if (next == goal && (boarder.phase != Phase::Approaching || next == entry))
        boarder.phase = static_cast<Phase>(static_cast<unsigned>(boarder.phase) + 1);
}

std::vector<UnitId> IssueDaykanLadder(World &w, const RegimentState &company, Vec3 landing, float start,
                                      size_t tower_seats = 0) {
    SiegeEquipmentState ladder;
    ladder.kind = SiegeEquipmentKind::Ladder;
    ladder.phase = SiegeEquipmentPhase::Carrying;
    ladder.pose.position = {start, landing.y, 0.f};
    ladder.crew_regiment = company.id;
    ladder.outer_landing = landing;
    const Pose foot{{landing.x - SiegeExteriorLadderRunM, landing.y, 0.f}, ladder.pose.yaw};
    if (GroundSweep(w, ladder.pose, foot, .70f) < .999f ||
        !CanStandOnFortressDeck(w, landing + LadderLane(ladder, 0)) ||
        !CanStandOnFortressDeck(w, landing + LadderLane(ladder, 1)))
        return {};
    std::vector<std::pair<float, UnitId>> candidates;
    for (const auto id : company.units) {
        const auto &unit = *FindUnit(w, id);
        if (AvailableCrewMember(w, unit))
            candidates.emplace_back(Distance(unit.pose.position, ladder.pose.position), id);
    }
    if (candidates.size() < MinimumCrew(ladder.kind) + tower_seats)
        return {};
    const auto count = std::min(ladder.crew.size(), candidates.size() - tower_seats);
    std::ranges::sort(candidates);
    std::vector<UnitId> crew;
    crew.reserve(candidates.size());
    for (const auto &candidate : candidates)
        crew.push_back(candidate.second);
    for (size_t i = 0; i < count; ++i) {
        ladder.crew[i] = crew[i];
        FindUnit(w, crew[i])->pose = {CrewStation(w, ladder, i), ladder.pose.yaw};
    }
    w.siege_equipment.push_back(ladder);
    return crew;
}

void InitializeDaykanDevices(World &w) {
    const float scale = DaykanScale(w);
    std::vector<const RegimentState *> infantry;
    std::vector<const RegimentState *> bowmen;
    for (const auto &regiment : w.regiments) {
        if (!IsSiegeAttacker(w, regiment.team) || regiment.pose.position.x >= -60.f * scale || regiment.speed <= 0.f ||
            regiment.wall_detachment || std::abs(regiment.pose.position.z) > .18f)
            continue;
        if (AvailableCrewCount(w, regiment) >= MinimumCrew(SiegeEquipmentKind::Ladder) && FootEquipmentCompany(w, regiment))
            infantry.push_back(&regiment);
        if (std::ranges::count_if(regiment.units, [&](UnitId id) { return IsEngineArcher(w, *FindUnit(w, id)); }) >= 4)
            bowmen.push_back(&regiment);
    }
    const auto by_front = [](const RegimentState *left, const RegimentState *right) {
        if (left->pose.position.x != right->pose.position.x)
            return left->pose.position.x > right->pose.position.x;
        return left->id < right->id;
    };
    std::ranges::sort(bowmen, by_front);
    std::set<RegimentId> carriers;
    std::set<RegimentId> archers_used;
    const auto ram = std::ranges::find(w.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    if (infantry.size() > 2 && ram != w.siege_equipment.end()) {
        // Keep the nearest eligible company around the gate road free for the ram.
        const RegimentState *reserve = nullptr;
        float nearest = EquipmentRecruitRange;
        for (const auto *regiment : infantry) {
            const auto distance = Distance(regiment->pose.position, ram->pose.position);
            if (distance < nearest && AvailableCrewCount(w, *regiment) >= MinimumCrew(SiegeEquipmentKind::Ram)) {
                nearest = distance;
                reserve = regiment;
            }
        }
        if (reserve)
            carriers.insert(reserve->id);
    }
    const auto ladder_start = [scale](const RegimentState &company) {
        return std::min(-74.f * scale, company.pose.position.x + .5f * Footprint(company).depth_m + 3.f);
    };
    for (const float lane : {-35.f, -5.f}) {
        const Vec3 landing{-50.f * scale, lane * scale, SiegeTowerBridgeHeightM * scale};
        // Keep the tower and its ladder on parallel lanes. The ladder's higher climb
        // clears the stone crests while the bridge meets the wall's passage deck.
        const Vec3 ladder_landing = landing + Vec3{0.f, (lane < -20.f ? 5.f : -5.f) * scale, 0.f};
        const RegimentState *company = nullptr;
        std::pair best{true, std::numeric_limits<float>::max()};
        const auto full_crew = TowerArcherStart + MinimumCrew(SiegeEquipmentKind::Ladder);
        for (const auto *regiment : infantry) {
            if (carriers.contains(regiment->id))
                continue;
            const auto delta = regiment->pose.position - landing;
            const float distance = .5f * std::abs(delta.x) + std::abs(delta.y);
            const bool can_staff_tower = archers_used.size() < bowmen.size() && AvailableCrewCount(w, *regiment) >= full_crew;
            const std::pair candidate{!can_staff_tower, distance};
            if (candidate < best) {
                best = candidate;
                company = regiment;
            }
        }
        if (!company)
            continue;
        const float start = ladder_start(*company);
        const size_t tower_seats = best.first ? 0 : TowerArcherStart;
        const auto crew = IssueDaykanLadder(w, *company, ladder_landing, start, tower_seats);
        if (crew.empty())
            continue;
        carriers.insert(company->id);
        if (!tower_seats)
            continue;
        SiegeTowerState tower;
        tower.pose.position = {start, landing.y, 0.f};
        tower.landing = landing;
        tower.regiment = company->id;
        tower.remaining_hits = SiegeTowerMaxHits;
        const auto dock = TowerDock(tower, scale);
        if (GroundSweep(w, tower.pose, dock, {4.96f * scale, 6.4f * scale}) < .999f)
            continue;
        const RegimentState *bows = nullptr;
        float nearest = std::numeric_limits<float>::max();
        for (const auto *regiment : bowmen) {
            if (archers_used.contains(regiment->id))
                continue;
            const auto delta = regiment->pose.position - tower.pose.position;
            const float distance = .5f * std::abs(delta.x) + std::abs(delta.y);
            if (distance < nearest) {
                nearest = distance;
                bows = regiment;
            }
        }
        if (!bows)
            continue;
        archers_used.insert(bows->id);
        const auto carriers_assigned = AssignedCount(w.siege_equipment.back().crew);
        for (size_t i = 0; i < TowerArcherStart; ++i)
            tower.passengers[i] = crew[i + carriers_assigned];
        size_t seat = TowerArcherStart;
        for (const auto id : bows->units)
            if (seat < tower.passengers.size() && IsEngineArcher(w, *FindUnit(w, id)))
                tower.passengers[seat++] = id;
        for (size_t i = 0; i < tower.passengers.size(); ++i)
            FindUnit(w, tower.passengers[i])->pose = {TowerStation(w, tower, i, scale), tower.pose.yaw};
        w.siege_towers.push_back(tower);
    }

    // The remaining west curtain bays leave distinct lanes for foot companies on the flanks.
    for (const float lane : {-55.f, 17.f, 29.f, 52.f}) {
        const Vec3 landing{-50.f * scale, lane * scale, SiegeTowerBridgeHeightM * scale};
        std::vector<std::pair<float, RegimentId>> candidates;
        for (const auto *regiment : infantry) {
            const auto delta = regiment->pose.position - landing;
            if (!carriers.contains(regiment->id) && std::abs(delta.y) <= EquipmentRecruitRange * scale)
                candidates.emplace_back(.5f * std::abs(delta.x) + std::abs(delta.y), regiment->id);
        }
        std::ranges::sort(candidates);
        for (const auto &candidate : candidates) {
            const auto &company = *FindRegiment(w, candidate.second);
            if (!IssueDaykanLadder(w, company, landing, ladder_start(company)).empty()) {
                carriers.insert(company.id);
                break;
            }
        }
    }

    for (const auto *regiment : bowmen) {
        const SiegeMantletState mantlet{{MantletLead(*regiment), regiment->pose.yaw}};
        if (GroundSweep(w, mantlet.pose, mantlet.pose, 2.25f) < .999f)
            continue;
        w.siege_mantlets.push_back(mantlet);
        if (w.siege_mantlets.size() == 4)
            break;
    }
}

bool LegacyMantletCrew(const World &w, const SiegeMantletState &mantlet) {
    return std::ranges::any_of(mantlet.pushers, [&](UnitId id) {
        const auto *member = FindUnit(w, id);
        return member && member->archer;
    });
}

void AdvanceLegacyMantlet(World &w, SiegeMantletState &mantlet, const RegimentState &regiment) {
    for (auto &id : mantlet.pushers) {
        auto *archer = FindUnit(w, id);
        if (!archer || !archer->alive || archer->control != ControlMode::FormationControlled || regiment.panic)
            id = {};
    }
    if (!mantlet.pushers[0] && !mantlet.pushers[1]) {
        mantlet.regiment = {};
        return;
    }
    const auto goal = MantletLead(regiment);
    const auto unclipped = LadderClimbStep(mantlet.pose.position, goal, .05f * SiegeMantletSpeed);
    const Pose next{unclipped, regiment.pose.yaw};
    if (GroundSweep(w, mantlet.pose, next, {2.25f, .75f}) >= .999f)
        mantlet.pose = next;
    for (size_t i = 0; i < mantlet.pushers.size(); ++i)
        if (auto *archer = FindUnit(w, mantlet.pushers[i]))
            archer->pose = {MantletStation(mantlet, i), mantlet.pose.yaw};
}

void ReleaseMantletCrew(World &w, SiegeMantletState &mantlet) {
    for (const auto id : mantlet.pushers)
        if (auto *member = FindUnit(w, id); member && member->alive &&
            member->control == ControlMode::FormationControlled)
            member->control = ControlMode::Returning;
    mantlet.regiment = {};
    mantlet.pushers = {};
}

bool JoinMantletCrew(const World &w, const RegimentState &regiment, SiegeMantletState &mantlet) {
    if (!IsSiegeAttacker(w, regiment.team) || regiment.wall_detachment || regiment.fortress_transit ||
        FortressAssaultOrdersOverride(w, regiment))
        return false;
    auto pushers = mantlet.pushers;
    for (size_t i = 0; i < pushers.size(); ++i) {
        if (pushers[i])
            continue;
        const auto station = MantletStation(mantlet, i);
        std::pair<float, UnitId> nearest{CrewRange, {}};
        for (const auto id : regiment.units) {
            const auto &candidate = *FindUnit(w, id);
            const std::pair rank{Distance(candidate.pose.position, station), id};
            if (rank < nearest && id != pushers[1 - i] && candidate.pose.position.z == station.z &&
                AvailableCrewMember(w, candidate) &&
                UnitTerrainLimit(w, candidate.pose.position, station, CrewCollisionWidth * .5f) >= 1.f)
                nearest = rank;
        }
        if (!nearest.second)
            return false;
        pushers[i] = nearest.second;
    }
    mantlet.regiment = regiment.id;
    mantlet.pushers = pushers;
    return true;
}

void AdvanceDaykanMantlet(World &w, SiegeMantletState &mantlet) {
    const auto *regiment = FindRegiment(w, mantlet.regiment);
    if (regiment && LegacyMantletCrew(w, mantlet)) {
        AdvanceLegacyMantlet(w, mantlet, *regiment);
        return;
    }
    const bool recruit = w.tick % 10 == 0;
    if (!regiment && !recruit)
        return;
    for (auto &id : mantlet.pushers)
        if (!WorkingCarrier(w, id))
            id = {};
    if (regiment && (regiment->fortress_transit || FortressAssaultOrdersOverride(w, *regiment))) {
        ReleaseMantletCrew(w, mantlet);
        return;
    }
    const auto forward = Forward(mantlet.pose.yaw);
    const float stand_off = 8.f * DaykanScale(w);
    const float step = SiegeMantletSpeed * .05f;
    const float look_ahead = stand_off + step;
    const auto end = mantlet.pose.position + forward * look_ahead;
    const float clear = GroundSweep(w, mantlet.pose, {end, mantlet.pose.yaw}, {2.25f, .75f}) * look_ahead;
    const float travel = clear - stand_off;
    if (travel <= .001f || Dot(w.scenario.fortress->center - mantlet.pose.position, forward) <= stand_off) {
        ReleaseMantletCrew(w, mantlet);
        return;
    }
    if (!mantlet.pushers[0] || !mantlet.pushers[1]) {
        if (!recruit)
            return;
        if (regiment && !JoinMantletCrew(w, *regiment, mantlet))
            ReleaseMantletCrew(w, mantlet);
        if (!mantlet.regiment) {
            for (const auto &candidate : w.regiments)
                if (Distance(candidate.pose.position, mantlet.pose.position) < 2.f * CrewRange &&
                    JoinMantletCrew(w, candidate, mantlet))
                    break;
        }
        if (!mantlet.regiment)
            return;
    }
    bool at_stations = true;
    for (size_t i = 0; i < mantlet.pushers.size(); ++i) {
        auto &soldier = *FindUnit(w, mantlet.pushers[i]);
        const auto station = MantletStation(mantlet, i);
        const auto approach = LadderClimbStep(soldier.pose.position, station, .05f * soldier.speed);
        const float reach = UnitTerrainLimit(w, soldier.pose.position, approach, CrewCollisionWidth * .5f);
        soldier.pose.position = soldier.pose.position + (approach - soldier.pose.position) * reach;
        soldier.pose.yaw = mantlet.pose.yaw;
        soldier.attack_target = {};
        soldier.desired_velocity = {};
        at_stations &= Distance(soldier.pose.position, station) <= .01f;
    }
    if (at_stations) {
        mantlet.pose.position = mantlet.pose.position + forward * std::min(step, travel);
        for (size_t i = 0; i < mantlet.pushers.size(); ++i)
            FindUnit(w, mantlet.pushers[i])->pose.position = MantletStation(mantlet, i);
    }
}

void AdvanceDaykanTower(World &w, FortressBodies &bodies, SiegeTowerState &tower) {
    if (tower.phase == SiegeTowerPhase::Destroyed)
        return;
    const float scale = DaykanScale(w);
    if (tower.phase == SiegeTowerPhase::Advancing) {
        const auto *regiment = FindRegiment(w, tower.regiment);
        const auto dock = TowerDock(tower, scale);
        if (regiment && !regiment->panic)
            tower.pose.position = LadderClimbStep(tower.pose.position, dock.position, .05f * TowerSpeed);
        if (tower.pose.position == dock.position) {
            tower.phase = SiegeTowerPhase::Lowering;
            tower.phase_started = w.tick;
        }
    } else if (tower.phase == SiegeTowerPhase::Lowering && w.tick - tower.phase_started >= SiegeTowerLowerTicks) {
        tower.phase = SiegeTowerPhase::Deployed;
        tower.phase_started = w.tick;
    }

    for (size_t i = 0; i < tower.passengers.size(); ++i) {
        auto &id = tower.passengers[i];
        auto *unit = FindUnit(w, id);
        if (!unit || !unit->alive || unit->control == ControlMode::PlayerControlled) {
            id = {};
            continue;
        }
        if (i >= TowerArcherStart || tower.phase != SiegeTowerPhase::Deployed) {
            bodies.Move(*unit, TowerStation(w, tower, i, scale));
            if (i < TowerArcherStart)
                unit->pose.yaw = tower.pose.yaw;
            continue;
        }
        // The middle gallery clears first. Lower passengers climb inside the body
        // and then walk the same bridge across to the live stone deck.
        auto from = unit->pose.position;
        const auto landing = tower.landing + Right(tower.pose.yaw) * (TowerLane(i) * scale);
        auto destination = landing;
        if (i < 2 && tower.passengers[i + 2])
            continue;
        const auto step = .05f * std::min(unit->speed, 1.75f);
        if (Dot(landing - from, Forward(tower.pose.yaw)) > .001f) {
            destination.z = SiegeTowerBridgeElevation(*w.scenario.fortress, tower);
            if (from.z < destination.z) {
                destination.x = from.x;
                destination.y = from.y;
            }
        } else {
            if (const auto next = TowerLandingStep(w, bodies, tower, *unit, landing, step, scale)) {
                bodies.Move(*unit, *next);
                if (next->z == landing.z) {
                    RecordWallAscent(w, *unit);
                    id = {};
                }
            }
            continue;
        }
        const auto next = LadderClimbStep(from, destination, step);
        if (bodies.MoveLimit(*unit, next, DismountClearanceM) < .999f)
            continue;
        bodies.Move(*unit, next);
        unit->pose.yaw = tower.pose.yaw;
    }
    if (tower.phase == SiegeTowerPhase::Deployed)
        for (size_t lane = 0; lane < tower.boarders.size(); ++lane)
            if (!tower.passengers[lane] && !tower.passengers[lane + 2])
                AdvanceTowerBoarder(w, bodies, tower, lane, scale);
}
} // namespace

bool EquipmentLandingReserved(const World &world, const UnitState &unit, Vec3 from, Vec3 landing, float radius) {
    // A deck climber already holding a seat owns it until dismount. Other
    // routes consult this same saved ticket before acquiring their exits.
    if (std::ranges::any_of(world.fortress_climbs, [&](const FortressClimb &climb) {
            return climb.unit == unit.id && climb.landing.has_value();
        }))
        return false;

    using Priority = std::pair<unsigned, UnitId>;
    Priority own{2, unit.id};
    Priority earliest{2, UnitId{}};
    const auto eligible = [](const UnitState *traveller) {
        return traveller && traveller->alive && traveller->control != ControlMode::PlayerControlled;
    };
    const auto claim = [&](const UnitState &traveller, Vec3 lip, Vec3 heading, bool underway) {
        if (UnitTeam(world, traveller) != UnitTeam(world, unit))
            return;
        const Priority priority{underway ? 0u : 1u, traveller.id};
        if (traveller.id == unit.id) {
            own = priority;
            return;
        }
        const auto body = FileBodyRadius(world, traveller);
        if (priority < earliest &&
            PassagePathsOverlap(from, landing, radius, lip, lip + heading * PassageExitStep(body), body))
            earliest = priority;
    };
    for (const auto &device : world.siege_equipment) {
        if (!EmplacedLadder(world, device))
            continue;
        const auto top = LadderTop(world, device);
        for (size_t lane = 0; lane < ClimbingLanes; ++lane) {
            const auto *climber = FindUnit(world, device.crew[lane]);
            if (!eligible(climber) || (climber->pose.position.z == top.z &&
                FortressDeckMeleePath(world, top, climber->pose.position)))
                continue;
            const auto forward = Forward(device.pose.yaw);
            claim(*climber, top + LadderLane(device, lane), forward,
                  climber->pose.position.z > device.pose.position.z);
            break;
        }
    }

    const auto scale = world.scenario.fortress->wall_half_thickness / .8f;
    for (const auto &tower : world.siege_towers) {
        if (tower.phase != SiegeTowerPhase::Deployed)
            continue;
        const auto side = Right(tower.pose.yaw) * scale;
        const auto heading = Forward(tower.pose.yaw);
        for (size_t lane = 0; lane < tower.boarders.size(); ++lane) {
            const auto upper = FindUnit(world, tower.passengers[lane + 2]);
            const auto seat = eligible(upper) ? lane + 2 : lane;
            if (const auto *passenger = FindUnit(world, tower.passengers[seat]); eligible(passenger))
                claim(*passenger, tower.landing + side * TowerLane(seat), heading,
                      Distance(passenger->pose.position, tower.landing) <= 3.f * scale);
            const auto &boarder = tower.boarders[lane];
            if (const auto *traveller = FindUnit(world, boarder.unit); eligible(traveller))
                claim(*traveller, tower.landing + side * TowerLane(lane + 2), heading,
                      boarder.phase >= SiegeTowerBoardingPhase::Crossing);
        }
    }
    return earliest.first < 2 && earliest < own;
}

bool AssignedToSiegeTower(const World &w, const RegimentState &regiment) {
    if (w.siege_towers.empty())
        return false;
    if (const auto *order = TowerSupportOrder(regiment); order && SupportedTower(w, *order))
        return true;
    return std::ranges::any_of(w.pending_orders, [&](const Order &order) {
        return order.recipient == regiment.id && IsTowerSupportOrder(order) && SupportedTower(w, order);
    });
}

bool CanStageForSiegeEquipment(const World &w, const RegimentState &regiment, const SiegeEquipmentState &device,
                              const std::set<RegimentId> &players) {
    if (device.phase != SiegeEquipmentPhase::Parked || device.crew_regiment ||
        !CanRecruitEquipmentCrew(w, regiment, device, players))
        return false;
    const bool outer_open = FortressOuterLineBreached(w);
    if (const auto court = TwoGateCourt(w); court && device.kind == SiegeEquipmentKind::Ram) {
        const bool light = IsPalaepaphosLightRam(w, device);
        const auto gate = light ? FortressGateSegment(w) : FortressOuterGateSegment(w);
        return SiegeSegmentIntact(w, gate) && (!light || outer_open);
    }
    if (w.scenario.fortress->castle_town) {
        if (DaykanReserveEquipment(w, device) && !outer_open)
            return false;
        if (device.kind == SiegeEquipmentKind::Ladder && !device.outer_landing &&
            FortressOuterGateSegment(w) && !outer_open)
            return false;
    }
    if (device.kind == SiegeEquipmentKind::Ladder) {
        return device.outer_landing ? !outer_open : !LadderTargets(w, device).empty();
    }
    const auto gate = DaykanReserveEquipment(w, device) ? FortressGateSegment(w) :
        DaykanReserveBegin(w) != w.siege_equipment.end() ? FortressOuterGateSegment(w) : FortressAssaultGateSegment(w);
    return SiegeSegmentIntact(w, gate);
}

bool CanStageForSiegeTower(const World &w, const RegimentState &regiment, const SiegeTowerState &tower,
                          const std::set<RegimentId> &players) {
    if ((tower.phase != SiegeTowerPhase::Advancing && tower.phase != SiegeTowerPhase::Lowering) ||
        players.contains(regiment.id) || !FootEquipmentCompany(w, regiment) ||
        !AvailableTowerCompany(w, regiment, tower) || AssignedToSiegeTower(w, regiment) ||
        !CanStandOnFortressDeck(w, tower.landing))
        return false;
    const auto populated = [&](UnitId id) {
        const auto *unit = FindUnit(w, id);
        return unit && unit->alive;
    };
    if (std::ranges::any_of(tower.passengers, populated) ||
        std::ranges::any_of(tower.boarders, [&](const auto &boarder) { return populated(boarder.unit); }))
        return false;
    const auto supports_tower = [&](const Order &order) {
        return IsTowerSupportOrder(order) && SupportedTower(w, order) == &tower;
    };
    return std::ranges::none_of(w.pending_orders, supports_tower) &&
        std::ranges::none_of(w.regiments, [&](const RegimentState &company) {
            const auto *order = TowerSupportOrder(company);
            return order && supports_tower(*order);
        });
}

void PlanFortressTowerSupport(World &w, const NavigationService &nav, const std::set<RegimentId> &players) {
    if (w.siege_towers.empty())
        return;
    const float scale = DaykanScale(w);
    std::set<const SiegeTowerState *> staffed;
    std::vector<FormationBlock> occupied;
    const auto reserve = [&](const SiegeTowerState &tower, const RegimentState &regiment, const Order &order) {
        staffed.insert(&tower);
        occupied.push_back({{order.point, order.facing.value_or(tower.pose.yaw)}, Footprint(regiment)});
    };
    for (auto &regiment : w.regiments) {
        if (const auto *order = TowerSupportOrder(regiment)) {
            const auto *tower = SupportedTower(w, *order);
            if (tower && !players.contains(regiment.id) && AvailableTowerCompany(w, regiment, *tower) &&
                CanStandOnFortressDeck(w, tower->landing)) {
                reserve(*tower, regiment, *order);
                continue;
            }
            regiment.order->status = OrderStatus::Cancelled;
            regiment.route.clear();
            regiment.waypoint = 0;
            regiment.decision_tick = 0;
        }
    }
    if (w.tick > 1 && w.tick % TowerSupportRetryTicks != 0)
        return;
    for (const auto &order : w.pending_orders) {
        if (IsTowerSupportOrder(order))
            if (const auto *tower = SupportedTower(w, order))
                reserve(*tower, *FindRegiment(w, order.recipient), order);
    }
    for (const auto &tower : w.siege_towers) {
        if ((tower.phase != SiegeTowerPhase::Lowering && tower.phase != SiegeTowerPhase::Deployed) ||
            staffed.contains(&tower) || !CanStandOnFortressDeck(w, tower.landing))
            continue;
        std::vector<std::tuple<bool, float, RegimentId>> candidates;
        for (const auto &regiment : w.regiments) {
            const bool owner = regiment.id == tower.regiment;
            const auto distance = Distance(regiment.pose.position, tower.pose.position);
            if (distance > TowerSupportRange * scale || players.contains(regiment.id) ||
                AssignedToSiegeTower(w, regiment) || !FootEquipmentCompany(w, regiment) ||
                !AvailableTowerCompany(w, regiment, tower))
                continue;
            if (!owner && std::ranges::any_of(w.siege_towers, [&](const auto &other) {
                    return other.regiment == regiment.id && other.phase != SiegeTowerPhase::Destroyed;
                }))
                continue;
            candidates.emplace_back(!owner, distance, regiment.id);
        }
        std::ranges::sort(candidates);
        for (const auto &candidate : candidates) {
            const auto id = std::get<RegimentId>(candidate);
            const auto &regiment = *FindRegiment(w, id);
            const auto post = TowerSupportPost(w, nav, regiment, tower, occupied, scale);
            if (!post)
                continue;
            Order order;
            order.recipient = id;
            order.type = OrderType::MoveTo;
            order.point = post->position;
            order.facing = post->yaw;
            order.target_regiment = tower.regiment;
            order.priority = EquipmentOrderPriority;
            order.created_tick = order.delivery_tick = w.tick;
            if (SubmitOrder(w, order) == Status::Ok) {
                reserve(tower, regiment, order);
                break;
            }
        }
    }
}

void InitializeFortressEquipment(World &w) {
    if (!w.scenario.fortress || !w.siege_equipment.empty())
        return;
    const uint32_t gate_id = FortressAssaultGateSegment(w);
    if (!gate_id)
        return;
    const auto &gate = w.scenario.siege_segments[gate_id - 1].bounds;
    const auto &fort = *w.scenario.fortress;
    const RegimentState *lead = nullptr;
    for (const auto &regiment : w.regiments)
        if (regiment.team != fort.defending_team && regiment.pose.position.x < fort.center.x - fort.half_width - fort.wall_half_thickness &&
            (fort.extra_attack_ladders.empty() || std::abs(regiment.pose.position.y - .5f * (gate.min_y + gate.max_y)) <= 16.f) &&
            AvailableCrewCount(w, regiment) >= MinimumCrew(SiegeEquipmentKind::Ram) &&
            (!lead || regiment.pose.position.x > lead->pose.position.x))
            lead = &regiment;
    if (!lead) {
        if (fort.castle_town)
            InitializeDaykanDevices(w);
        return;
    }
    const float x = fort.castle_town ? std::min(gate.min_x - 18.f, lead->pose.position.x - 7.f)
                                    : std::min(gate.min_x - 8.f, lead->pose.position.x + 3.f);
    const bool outer = gate_id == FortressOuterGateSegment(w);
    const float y = outer ? .5f * (gate.min_y + gate.max_y) : lead->pose.position.y;
    w.siege_equipment.resize(2);
    w.siege_equipment[0].kind = SiegeEquipmentKind::Ladder;
    w.siege_equipment[0].pose.position = {x, y - 4.5f, 0.f};
    w.siege_equipment[1].kind = SiegeEquipmentKind::Ram;
    w.siege_equipment[1].pose.position = {x, y + (outer ? 0.f : 2.5f), 0.f};
    const auto court = TwoGateCourt(w);
    const auto stage_ladder = [&](Vec3 position) {
        const Pose staging{position, 0.f};
        if (GroundSweep(w, staging, staging, .70f) >= .999f) {
            SiegeEquipmentState ladder;
            ladder.kind = SiegeEquipmentKind::Ladder;
            ladder.pose = staging;
            w.siege_equipment.push_back(ladder);
        }
    };
    if (fort.additional_attack_ladder)
        stage_ladder(*fort.additional_attack_ladder);
    for (const Vec3 position : fort.extra_attack_ladders)
        stage_ladder(position);
    if (court) {
        SiegeEquipmentState light;
        light.kind = SiegeEquipmentKind::Ram;
        // The small frame waits off the road where the first crew can reach it again.
        // Keeping it west of the curtain preserves the need to roll it through both turns.
        light.pose = {court->Point(-6.f, -16.f), 0.f};
        w.siege_equipment.push_back(light);
    } else if (fort.castle_town) {
        InitializeDaykanDevices(w);
        const float scale = fort.wall_half_thickness / .8f;
        const float rear = std::min(x - 15.f, gate.min_x - 27.f * scale);
        SiegeEquipmentState reserve;
        reserve.kind = SiegeEquipmentKind::Ram;
        reserve.pose.position = {rear, y, 0.f};
        if (ClearRamGround(w, reserve.pose, reserve.pose)) {
            w.siege_equipment.push_back(reserve);
            for (const float side : {-9.f, -4.5f, 4.5f})
                stage_ladder({rear - 2.f, y + side, 0.f});
        }
    }
}

bool SiegeEquipmentOccupiesDoorway(const World &world, uint32_t gate) {
    const auto &door = world.scenario.siege_segments[gate - 1].bounds;
    return std::ranges::any_of(world.siege_equipment, [&](const SiegeEquipmentState &equipment) {
        if (equipment.kind == SiegeEquipmentKind::Ram) {
            const auto scale = RamScale(world, equipment);
            const auto hull = RamHull(scale);
            return (equipment.phase == SiegeEquipmentPhase::Withdrawing && equipment.siege_segment == gate) ||
                TerrainAreaOverlaps(door, RamFootprintPose(equipment.pose, scale),
                                    hull.depth_m * .5f, hull.width_m * .5f);
        }
        return equipment.phase == SiegeEquipmentPhase::Carrying &&
            TerrainAreaOverlaps(door, equipment.pose, ReserveLadderFootprint.depth_m * .5f,
                                ReserveLadderFootprint.width_m * .5f);
    });
}

float FortressRamPassageLimit(const World &world, Pose from, Pose to, FormationFootprint footprint,
                              const SiegeEquipmentState *moving) {
    float limit = 1.f;
    for (const auto &ram : world.siege_equipment) {
        if (&ram == moving || ram.kind != SiegeEquipmentKind::Ram)
            continue;
        const auto scale = RamScale(world, ram);
        const Pose hull = RamFootprintPose(ram.pose, scale);
        const auto size = RamHull(scale);
        const auto stop = SweepLimit(from, to, footprint, hull, size);
        if (stop >= limit)
            continue;
        if (!moving && (ram.phase == SiegeEquipmentPhase::Parked || ram.phase == SiegeEquipmentPhase::Emplaced)) {
            bool stranded_in_doorway = false;
            for (uint32_t id = 1; id <= world.siege_segments.size(); ++id) {
                const auto &segment = world.scenario.siege_segments[id - 1];
                const auto &door = segment.bounds;
                if (segment.kind == SiegeSegmentKind::Wall || SiegeSegmentIntact(world, id) ||
                    !TerrainAreaOverlaps(door, hull, .5f * size.depth_m, .5f * size.width_m))
                    continue;
                const Vec3 center{std::midpoint(door.min_x, door.max_x), std::midpoint(door.min_y, door.max_y),
                                  from.position.z};
                const FormationFootprint opening{door.max_y - door.min_y, door.max_x - door.min_x};
                if (SweepLimit(from, to, footprint, {center, 0.f}, opening) < 1.f) {
                    stranded_in_doorway = true;
                    break;
                }
            }
            // Infantry can file around the hull stranded in the open gateway they are crossing.
            if (stranded_in_doorway)
                continue;
        }
        limit = stop;
    }
    return limit;
}

bool ValidateFortressEquipment(const World &w) {
    if (!w.siege_equipment.empty() && !w.scenario.fortress)
        return false;
    const bool daykan = w.scenario.fortress && w.scenario.fortress->castle_town;
    if (((!w.siege_mantlets.empty() || !w.siege_towers.empty()) && !daykan) ||
        w.siege_mantlets.size() > 4 || w.siege_towers.size() > 2)
        return false;
    std::vector<UnitId> used;
    for (const auto &equipment : w.siege_equipment) {
        if (!Finite(equipment.pose) || equipment.kind > SiegeEquipmentKind::Ram ||
            equipment.phase > SiegeEquipmentPhase::Withdrawing ||
            equipment.siege_segment > w.scenario.siege_segments.size() ||
            equipment.phase_started > w.tick ||
            (equipment.outer_landing && (!daykan || equipment.kind != SiegeEquipmentKind::Ladder ||
                equipment.siege_segment || !Finite(*equipment.outer_landing))))
            return false;
        const bool climbing = equipment.phase == SiegeEquipmentPhase::Emplaced && equipment.kind == SiegeEquipmentKind::Ladder;
        const bool active = equipment.phase == SiegeEquipmentPhase::Carrying ||
            equipment.phase == SiegeEquipmentPhase::Raising || equipment.phase == SiegeEquipmentPhase::Striking ||
            equipment.phase == SiegeEquipmentPhase::Withdrawing;
        const bool withdrawing = equipment.phase == SiegeEquipmentPhase::Withdrawing;
        const bool persisted_carry_waypoint = equipment.phase == SiegeEquipmentPhase::Carrying &&
            (DaykanReserveEquipment(w, equipment) || (equipment.kind == SiegeEquipmentKind::Ram && TwoGateCourt(w)));
        if ((withdrawing && (equipment.kind != SiegeEquipmentKind::Ram || !equipment.siege_segment ||
                            SiegeSegmentIntact(w, equipment.siege_segment))) ||
            (equipment.withdrawal_target &&
                ((!withdrawing && !persisted_carry_waypoint) || !Finite(*equipment.withdrawal_target))))
            return false;
        const bool approaching = equipment.phase == SiegeEquipmentPhase::Approaching;
        const auto *regiment = FindRegiment(w, equipment.crew_regiment);
        if (((active || approaching) || (climbing && equipment.crew_regiment)) &&
            (!regiment || !IsSiegeAttacker(w, regiment->team)))
            return false;
        const bool escort = withdrawing || (climbing && equipment.outer_landing) || (AutonomousLadder(equipment) &&
            (equipment.phase == SiegeEquipmentPhase::Carrying || equipment.phase == SiegeEquipmentPhase::Raising)) ||
            (AutonomousRam(equipment) && equipment.phase == SiegeEquipmentPhase::Carrying) ||
            (AutonomousRam(equipment) && equipment.phase == SiegeEquipmentPhase::Striking);
        if ((!active && !approaching && !climbing && equipment.crew_regiment) ||
            (approaching && !equipment.approach_order) ||
            (equipment.approach_order && ((!approaching && !escort) ||
                equipment.approach_order.value >= w.next_order_id)))
            return false;
        if (active && AssignedCount(equipment.crew) < MinimumCrew(equipment.kind))
            return false;
        for (size_t i = 0; i < equipment.crew.size(); ++i) {
            const auto id = equipment.crew[i];
            if (id && (active || (climbing && i < ClimbingLanes))) {
                const auto *member = FindUnit(w, id);
                if (!member || (climbing ? !IsSiegeAttacker(w, UnitTeam(w, *member)) :
                    member->regiment != equipment.crew_regiment) ||
                    std::ranges::find(used, id) != used.end())
                    return false;
                used.push_back(id);
            } else if (id)
                return false;
        }
    }
    const auto member = [&](UnitId id, bool archer, RegimentId regiment) {
        if (!id)
            return true;
        const auto *unit = FindUnit(w, id);
        if (!unit || unit->archer != archer || (regiment && unit->regiment != regiment) ||
            !IsSiegeAttacker(w, UnitTeam(w, *unit)) || std::ranges::find(used, id) != used.end())
            return false;
        used.push_back(id);
        return true;
    };
    for (const auto &mantlet : w.siege_mantlets) {
        const auto *regiment = FindRegiment(w, mantlet.regiment);
        const bool legacy = LegacyMantletCrew(w, mantlet);
        if (!Finite(mantlet.pose) ||
            (mantlet.regiment && (!regiment || !IsSiegeAttacker(w, regiment->team))) ||
            !std::ranges::all_of(mantlet.pushers, [&](UnitId id) {
                return !id || (regiment && member(id, legacy, mantlet.regiment));
            }))
            return false;
    }
    // Older snapshots can contain towers that started with seven hits.
    constexpr unsigned LegacySiegeTowerMaxHits = 7;
    for (const auto &tower : w.siege_towers) {
        const auto *regiment = FindRegiment(w, tower.regiment);
        if (!regiment || !IsSiegeAttacker(w, regiment->team) || !Finite(tower.pose) || !Finite(tower.landing) ||
            tower.phase > SiegeTowerPhase::Destroyed || tower.phase_started > w.tick ||
            tower.remaining_hits > LegacySiegeTowerMaxHits ||
            (!tower.remaining_hits) != (tower.phase == SiegeTowerPhase::Destroyed))
            return false;
        for (size_t i = 0; i < tower.passengers.size(); ++i)
            if ((tower.phase == SiegeTowerPhase::Destroyed && tower.passengers[i]) ||
                !member(tower.passengers[i], i >= TowerArcherStart, i < TowerArcherStart ? tower.regiment : RegimentId{}))
                return false;
        for (size_t lane = 0; lane < tower.boarders.size(); ++lane) {
            const auto &boarder = tower.boarders[lane];
            if (boarder.phase > SiegeTowerBoardingPhase::Landing ||
                (!boarder.unit && boarder.phase != SiegeTowerBoardingPhase::Approaching) ||
                (boarder.unit && (tower.phase != SiegeTowerPhase::Deployed || tower.passengers[lane] ||
                                  tower.passengers[lane + 2] || !member(boarder.unit, false, {}))))
                return false;
        }
    }
    return true;
}

FortressPickupStatus AssessFortressPickup(const World &w, const Command &command) {
    const auto *equipment = Device(w, command.siege_segment);
    if (!equipment || (equipment->phase != SiegeEquipmentPhase::Parked && !PlayerCanTakeEquipment(*equipment)))
        return FortressPickupStatus::Unavailable;
    if (DaykanReserveEquipment(w, *equipment) && !ReserveInsideCurtain(w, *equipment) && !FortressOuterLineBreached(w))
        return FortressPickupStatus::Unavailable;
    const auto *regiment = FindRegiment(w, command.regiment);
    const bool retain_crew = equipment->phase == SiegeEquipmentPhase::Carrying &&
        equipment->crew_regiment == command.regiment && CrewIntact(w, *equipment);
    if (!regiment || (!retain_crew && AvailableCrewCount(w, *regiment) < MinimumCrew(equipment->kind)))
        return FortressPickupStatus::NeedInfantry;
    if (std::ranges::any_of(w.siege_equipment, [&](const auto &other) {
        return &other != equipment && other.crew_regiment == regiment->id &&
            other.phase == SiegeEquipmentPhase::Approaching;
    }) || regiment->panic || regiment->melee_engaged || IsDeploying(w, *regiment))
        return FortressPickupStatus::Unavailable;
    return Authorized(w, command) ? FortressPickupStatus::Ready : FortressPickupStatus::SignalBlocked;
}

bool CanClaimFortressEquipment(const World &w, const Command &command) {
    return AssessFortressPickup(w, command) == FortressPickupStatus::Ready;
}

bool CanOperateFortressEquipment(const World &w, const Command &command) {
    const auto *equipment = Device(w, command.siege_segment);
    if (!equipment || equipment->crew_regiment != command.regiment || !Authorized(w, command) ||
        Distance(FindUnit(w, command.unit)->pose.position, equipment->pose.position) > CommandRange ||
        !CrewAtStations(w, *equipment))
        return false;
    const auto operation = FindOperation(w, *equipment);
    return operation && (equipment->kind != SiegeEquipmentKind::Ram ||
        (ClearRamGround(w, equipment->pose, operation->pose, RamScale(w, *equipment)) &&
         ClearRamTraffic(w, *equipment, operation->pose)));
}

FortressEquipmentChoice ChooseFortressEquipment(const World &world, UnitId officer, RegimentId regiment_id,
                                                SiegeEquipmentKind kind) {
    FortressEquipmentChoice choice;
    const auto *regiment = FindRegiment(world, regiment_id);
    const auto *unit = FindUnit(world, officer);
    if (!regiment || !unit)
        return choice;

    std::pair pickup_rank{true, std::numeric_limits<float>::max()};
    float operation_distance = std::numeric_limits<float>::max();
    for (size_t i = 0; i < world.siege_equipment.size(); ++i) {
        const auto &device = world.siege_equipment[i];
        if (device.kind != kind)
            continue;
        Command command;
        command.unit = officer;
        command.regiment = regiment_id;
        command.siege_segment = uint32_t(i + 1);
        const auto status = AssessFortressPickup(world, command);
        const std::pair candidate_rank{status != FortressPickupStatus::Ready,
                                       Distance(regiment->pose.position, device.pose.position)};
        if (status != FortressPickupStatus::Unavailable && candidate_rank < pickup_rank) {
            choice.pickup = command.siege_segment;
            choice.pickup_status = status;
            pickup_rank = candidate_rank;
        }
        const float distance = Distance(unit->pose.position, device.pose.position);
        if (distance < operation_distance && CanOperateFortressEquipment(world, command)) {
            choice.operation = command.siege_segment;
            operation_distance = distance;
        }
    }
    return choice;
}

Status HandleFortressEquipmentCommand(World &w, const Command &command, const NavigationService *nav) {
    if (command.kind == CommandKind::ClaimSiegeEquipment && CanClaimFortressEquipment(w, command)) {
        auto &equipment = w.siege_equipment[command.siege_segment - 1];
        const auto &regiment = *FindRegiment(w, command.regiment);
        const bool autonomous = PlayerCanTakeEquipment(equipment);
        if (autonomous && equipment.phase == SiegeEquipmentPhase::Carrying &&
            equipment.crew_regiment == regiment.id && CrewIntact(w, equipment)) {
            CancelEquipmentOrder(w, equipment);
            equipment.siege_segment = 0;
            equipment.withdrawal_target.reset();
            AssignCrew(w, equipment, equipment.crew, command.unit);
            return Status::Ok;
        }
        const auto crew = FindCrew(w, regiment, equipment);
        if (AssignedCount(crew) && Distance(regiment.pose.position, equipment.pose.position) <= CrewRange) {
            if (autonomous)
                ParkAutonomousEquipment(w, equipment);
            equipment.crew_regiment = command.regiment;
            AssignCrew(w, equipment, crew, command.unit);
            return Status::Ok;
        }
        if (!nav)
            return Status::NoPath;
        const auto approach = FindPickupApproach(w, regiment, equipment, *nav);
        if (!approach)
            return Status::NoPath;
        Order order;
        order.id = {w.next_order_id};
        order.issuer = PickupOfficer(w, command.unit)->id;
        order.recipient = command.regiment;
        order.type = OrderType::MoveTo;
        order.priority = PlayerOrderPriority;
        order.player_direct = true;
        order.point = approach->position;
        order.facing = approach->yaw;
        order.created_tick = order.delivery_tick = w.tick;
        const auto status = SubmitOrder(w, order);
        if (status != Status::Ok)
            return status;
        if (autonomous)
            ParkAutonomousEquipment(w, equipment);
        ClearRegimentFollowing(w, command.unit);
        equipment.crew_regiment = command.regiment;
        equipment.phase = SiegeEquipmentPhase::Approaching;
        equipment.approach_order = order.id;
        equipment.phase_started = w.tick;
        PickupEvent(w, equipment, command.unit, EventKind::OrderChanged, FortressPickupOrdered);
        return Status::Ok;
    }
    if (command.kind == CommandKind::OperateSiegeEquipment && CanOperateFortressEquipment(w, command)) {
        auto &equipment = w.siege_equipment[command.siege_segment - 1];
        const auto operation = FindOperation(w, equipment);
        CancelEquipmentOrder(w, equipment);
        equipment.approach_order = {};
        StartEquipmentOperation(w, equipment, *operation);
        return Status::Ok;
    }
    return Status::Conflict;
}

void AdvanceFortressEquipment(World &w) {
    std::vector<SiegeEquipmentState *> emplaced_ladders;
    for (auto &equipment : w.siege_equipment) {
        if (equipment.phase == SiegeEquipmentPhase::Parked)
            continue;
        if (equipment.phase == SiegeEquipmentPhase::Approaching) {
            AdvancePickup(w, equipment);
            continue;
        }
        if (equipment.phase == SiegeEquipmentPhase::Emplaced) {
            if (equipment.kind == SiegeEquipmentKind::Ladder)
                emplaced_ladders.push_back(&equipment);
            continue;
        }
        const auto *regiment = FindRegiment(w, equipment.crew_regiment);
        const bool withdrawing = equipment.phase == SiegeEquipmentPhase::Withdrawing;
        if (withdrawing) {
            if (!regiment || regiment->panic ||
                (!CrewIntact(w, equipment) && !RefillRamCrew(w, equipment, *regiment)))
                FinishRamWithdrawal(w, equipment);
            else
                AdvanceRamWithdrawal(w, equipment);
            continue;
        }
        if (equipment.kind == SiegeEquipmentKind::Ladder &&
            (!regiment || regiment->panic || !MaintainLadderCrew(w, equipment, *regiment))) {
            ParkAutonomousEquipment(w, equipment);
            continue;
        }
        const bool court_ram = equipment.kind == SiegeEquipmentKind::Ram && TwoGateCourt(w).has_value();
        const bool relief_ram_crew = w.scenario.fortress && (w.scenario.fortress->castle_town || court_ram) &&
            equipment.kind == SiegeEquipmentKind::Ram &&
            (equipment.phase == SiegeEquipmentPhase::Striking || AutonomousRam(equipment));
        if (!regiment || regiment->panic || (!CrewIntact(w, equipment) &&
            !(relief_ram_crew && RefillRamCrew(w, equipment, *regiment, w.tick % 10 == 0)))) {
            if (AutonomousRam(equipment) || AutonomousLadder(equipment)) {
                ParkAutonomousEquipment(w, equipment);
                continue;
            }
            ReleaseCrew(w, equipment);
            equipment.phase = SiegeEquipmentPhase::Parked;
            equipment.impact_tick = 0;
            equipment.siege_segment = 0;
            continue;
        }
        if (equipment.phase == SiegeEquipmentPhase::Carrying) {
            if (relief_ram_crew ? bool(StationedRamCarrier(w, equipment)) : CrewAtStations(w, equipment)) {
                if (equipment.withdrawal_target && (DaykanReserveEquipment(w, equipment) || court_ram)) {
                    AdvanceReserveCarry(w, equipment);
                } else if ((DaykanReserveEquipment(w, equipment) || court_ram) &&
                           (AutonomousRam(equipment) || AutonomousLadder(equipment))) {
                    // Its next swept leg is selected by the reserve planner.
                } else if (equipment.outer_landing) {
                    auto foot = *equipment.outer_landing - Forward(equipment.pose.yaw) * SiegeExteriorLadderRunM;
                    foot.z = equipment.pose.position.z;
                    const Pose next{LadderClimbStep(equipment.pose.position, foot, EquipmentStep), equipment.pose.yaw};
                    if (GroundSweep(w, equipment.pose, next, .70f) >= .999f)
                        equipment.pose = next;
                    if (equipment.pose.position == foot)
                        StartEquipmentOperation(w, equipment, {0, equipment.pose});
                } else if (equipment.kind == SiegeEquipmentKind::Ram)
                    CarryRam(w, equipment, *regiment);
                else
                    MoveWithRegiment(w, equipment, *regiment);
            }
        } else if (equipment.phase == SiegeEquipmentPhase::Raising) {
            if (!equipment.outer_landing && !SiegeSegmentIntact(w, equipment.siege_segment)) {
                ReleaseCrew(w, equipment);
                equipment.phase = SiegeEquipmentPhase::Parked;
                equipment.siege_segment = 0;
                equipment.approach_order = {};
                continue;
            }
            if (w.tick - equipment.phase_started >= SiegeLadderRaiseTicks && CrewAtStations(w, equipment)) {
                StartClimbing(w, equipment);
                continue;
            }
        } else {
            if (equipment.impact_tick && w.tick >= equipment.impact_tick) {
                const auto carrier = relief_ram_crew ? StationedRamCarrier(w, equipment)
                    : CrewAtStations(w, equipment) ? equipment.crew.front() : UnitId{};
                if (carrier)
                    DamageSiegeSegment(w, equipment.siege_segment, carrier, IsPalaepaphosLightRam(w, equipment) ? 1 : 2);
                equipment.impact_tick = 0;
            }
            if (!SiegeSegmentIntact(w, equipment.siege_segment)) {
                CancelEquipmentOrder(w, equipment);
                equipment.phase = SiegeEquipmentPhase::Withdrawing;
                equipment.phase_started = w.tick;
                equipment.impact_tick = 0;
                equipment.approach_order = {};
                equipment.withdrawal_target.reset();
                continue;
            }
            if (w.tick - equipment.phase_started >= SiegeRamPeriodTicks) {
                equipment.phase_started = w.tick;
                equipment.impact_tick = w.tick + SiegeRamImpactTicks;
            }
        }
        MoveCrew(w, equipment);
    }
    for (auto &mantlet : w.siege_mantlets)
        AdvanceDaykanMantlet(w, mantlet);
    if (const auto vicinity = EquipmentTrafficBounds(w, true)) {
        FortressBodies bodies(w, nullptr, vicinity);
        for (auto *ladder : emplaced_ladders)
            AdvanceLadderAssault(w, *ladder, bodies);
        for (auto &tower : w.siege_towers)
            AdvanceDaykanTower(w, bodies, tower);
    }
}

namespace {
const SiegeEquipmentState * AutonomousSiegeAssignment(const World &world, const RegimentState &regiment) {
    if (regiment.panic)
        return nullptr;
    const auto equipment = std::ranges::find_if(world.siege_equipment, [&](const auto &device) {
        if (device.crew_regiment != regiment.id)
            return false;
        if (device.outer_landing) {
            if (device.phase == SiegeEquipmentPhase::Approaching)
                return true;
            if (device.phase == SiegeEquipmentPhase::Emplaced)
                return bool(device.approach_order);
            // Outer ladders have a fixed landing rather than a siege segment.
            return (device.phase == SiegeEquipmentPhase::Carrying || device.phase == SiegeEquipmentPhase::Raising) &&
                CrewIntact(world, device);
        }
        if (!AutonomousRam(device) && !AutonomousLadder(device))
            return false;
        if (device.phase == SiegeEquipmentPhase::Approaching)
            return true;
        return (device.phase == SiegeEquipmentPhase::Carrying || device.phase == SiegeEquipmentPhase::Striking ||
                device.phase == SiegeEquipmentPhase::Raising) && CrewIntact(world, device);
    });
    return equipment == world.siege_equipment.end() ? nullptr : &*equipment;
}
} // namespace

bool RoutineOrderBlockedBySiegeEquipment(const World &world, const RegimentState &regiment, const Order &order) {
    if (order.player_direct || order.priority >= PlayerOrderPriority)
        return false;
    const auto *equipment = AutonomousSiegeAssignment(world, regiment);
    if (equipment)
        return order.id != equipment->approach_order;
    return order.priority < EquipmentOrderPriority && AssignedToSiegeTower(world, regiment);
}

bool HoldAutonomousSiegeStation(const World &world, const RegimentState &regiment) {
    if (!regiment.order || (regiment.order->status != OrderStatus::Completed &&
                            regiment.order->status != OrderStatus::Cancelled))
        return false;
    if (const auto *order = TowerSupportOrder(regiment); order && SupportedTower(world, *order))
        return true;
    const auto *equipment = AutonomousSiegeAssignment(world, regiment);
    if (!equipment || equipment->approach_order != regiment.order->id)
        return false;
    // The formation can arrive before the equipment does. Raising and striking keep the same
    // assignment after cancelling the march that positioned it.
    return regiment.order->status == OrderStatus::Completed || equipment->phase == SiegeEquipmentPhase::Raising ||
        equipment->phase == SiegeEquipmentPhase::Striking;
}

bool RamHasTravelPriority(const World &world, RegimentId regiment) {
    return std::ranges::any_of(world.siege_equipment, [regiment](const auto &equipment) {
        return equipment.kind == SiegeEquipmentKind::Ram && equipment.crew_regiment == regiment &&
            equipment.phase == SiegeEquipmentPhase::Carrying;
    });
}

float SiegeEquipmentTravelLimit(const World &w, RegimentId regiment) {
    float maximum = std::numeric_limits<float>::max();
    for (const auto &mantlet : w.siege_mantlets)
        if (mantlet.regiment == regiment && LegacyMantletCrew(w, mantlet))
            maximum = SiegeMantletSpeed;
    for (const auto &equipment : w.siege_equipment) {
        if (equipment.crew_regiment != regiment)
            continue;
        if (equipment.phase == SiegeEquipmentPhase::Raising || equipment.phase == SiegeEquipmentPhase::Striking)
            return 0.f;
        if (equipment.phase == SiegeEquipmentPhase::Carrying) {
            const bool daykan_ram = w.scenario.fortress && w.scenario.fortress->castle_town && AutonomousRam(equipment);
            if (!(daykan_ram ? bool(StationedRamCarrier(w, equipment)) : CrewAtStations(w, equipment)))
                return 0.f;
            maximum = std::min(maximum, EquipmentSpeed);
        }
    }
    return maximum;
}

bool IsSiegeEquipmentCrew(const World &w, UnitId id) {
    if (!id)
        return false;
    return std::ranges::any_of(w.siege_equipment, [id](const auto &equipment) {
        return std::ranges::find(equipment.crew, id) != equipment.crew.end();
    }) || std::ranges::any_of(w.siege_mantlets, [id](const auto &mantlet) {
        return std::ranges::find(mantlet.pushers, id) != mantlet.pushers.end();
    }) || std::ranges::any_of(w.siege_towers, [id](const auto &tower) {
        return std::ranges::find(tower.passengers, id) != tower.passengers.end() ||
            std::ranges::find(tower.boarders, id, &SiegeTowerBoarder::unit) != tower.boarders.end();
    });
}

bool IsSiegeTowerArcher(const World &w, UnitId id) {
    return id && std::ranges::any_of(w.siege_towers, [id](const auto &tower) {
        return tower.phase != SiegeTowerPhase::Destroyed &&
            std::find(tower.passengers.begin() + TowerArcherStart, tower.passengers.end(), id) != tower.passengers.end();
    });
}

bool ReleaseSiegeTowerOccupant(World &w, UnitId id) {
    for (auto &tower : w.siege_towers) {
        if (auto slot = std::ranges::find(tower.passengers, id); slot != tower.passengers.end()) {
            *slot = {};
            return true;
        }
        if (auto slot = std::ranges::find(tower.boarders, id, &SiegeTowerBoarder::unit);
            slot != tower.boarders.end()) {
            *slot = {};
            return true;
        }
    }
    return false;
}

Vec3 SiegeTowerAimPoint(const SiegeTowerState &tower) {
    auto aim = tower.pose.position;
    aim.z = .78f * tower.landing.z;
    return aim;
}

bool MarkSiegeTowerDamage(World &w, uint32_t id, UnitId source, EventId cause,
                         std::vector<UnitId> &casualties) {
    if (!id || id > w.siege_towers.size() || !w.siege_towers[id - 1].remaining_hits)
        return false;
    auto &tower = w.siege_towers[id - 1];
    const bool destroyed = --tower.remaining_hits == 0;
    BattleEvent event{{w.next_event_id++}, w.tick + 1, EventKind::Hit, source, {}, tower.regiment,
        1.f, destroyed ? "siege tower destroyed" : "ballista bolt struck siege tower"};
    event.cause = cause;
    event.projectile = true;
    event.aim_point = SiegeTowerAimPoint(tower);
    event.siege_tower = id;
    w.events.push_back(std::move(event));
    if (destroyed) {
        const auto record_occupant = [&](UnitId occupant) {
            const auto *unit = FindUnit(w, occupant);
            if (!unit || !unit->alive || unit->pose.position.z <= tower.pose.position.z)
                return;
            // Landing links normally clear on arrival. A figure already standing on the stone
            // deck is safe even if that link has yet to clear.
            if (tower.phase == SiegeTowerPhase::Deployed && unit->pose.position.z == tower.landing.z &&
                CanStandOnFortressDeck(w, unit->pose.position))
                return;
            casualties.push_back(occupant);
        };
        for (const auto passenger : tower.passengers)
            record_occupant(passenger);
        for (const auto &boarder : tower.boarders)
            record_occupant(boarder.unit);
        tower.passengers = {};
        tower.boarders = {};
        tower.phase = SiegeTowerPhase::Destroyed;
        tower.phase_started = w.tick;
    }
    return true;
}

std::optional<Vec3> ExternalFortressLadderDestination(const World &w, Vec3 position, bool ascend, float reach) {
    if (!w.scenario.fortress)
        return {};
    float nearest = reach;
    std::optional<Vec3> destination;
    for (const auto &equipment : w.siege_equipment) {
        if (!EmplacedLadder(w, equipment))
            continue;
        const auto foot = equipment.pose.position;
        const auto top = LadderTop(w, equipment);
        const Vec3 entry = ascend ? foot : top;
        const float distance = Distance(entry, position);
        if (std::abs(position.z - entry.z) > .18f || distance >= nearest)
            continue;
        const bool reachable = ascend ? UnitTerrainLimit(w, position, entry, .002f) >= 1.f :
            FortressDeckMeleePath(w, position, entry);
        if (reachable && FortressDeckMeleePath(w, top, top)) {
            nearest = distance;
            destination = ascend ? top : foot;
        }
    }
    return destination;
}
} // namespace battle
