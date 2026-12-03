#include "battle/FortressEquipment.h"

#include "Fortress.h"
#include "battle/Control.h"
#include "battle/FortressSiege.h"
#include "battle/Formation.h"
#include "battle/Navigation.h"
#include <limits>

namespace battle {
namespace {
constexpr float CommandRange = 8.f;
constexpr float CrewRange = 11.f;
constexpr float RamDistance = 2.9f;
constexpr float PlacementRadius = 3.2f;
constexpr float EquipmentSpeed = 1.5f;
constexpr float EquipmentStep = EquipmentSpeed * .05f;
constexpr float CarryOffset = 3.2f;
constexpr float StationTolerance = .6f;
constexpr Tick PickupTimeout = 2400;
constexpr Tick RamRetryTicks = 80;
constexpr float EquipmentRecruitRange = 35.f;
constexpr int EquipmentOrderPriority = PlayerOrderPriority - 1;
constexpr Tick RamWithdrawalTimeout = 240;
constexpr float RamWithdrawalTurnStep = .10f;
// FortRam's mesh origin is behind its bounding-box centre.
constexpr float RamFrontM = 2.98f;
constexpr float RamRearM = 2.16f;
constexpr FormationFootprint RamWithdrawalFootprint{2.28f, RamFrontM + RamRearM};
constexpr float RamWithdrawalStepM = .105f;
constexpr float RamParkingShoulder = 3.5f;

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

size_t CrewSize(SiegeEquipmentKind kind) {
    return kind == SiegeEquipmentKind::Ladder ? 2 : 4;
}

bool AvailableCrewMember(const World &w, const UnitState &soldier) {
    return soldier.alive && soldier.control == ControlMode::FormationControlled &&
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

float GroundSweep(const World &w, Pose from, Pose to, float width);

std::array<UnitId, 4> FindCrew(const World &w, const RegimentState &regiment, const SiegeEquipmentState &equipment) {
    std::array<UnitId, 4> result{};
    std::vector<std::pair<float, UnitId>> candidates;
    for (const auto id : regiment.units) {
        const auto *soldier = FindUnit(w, id);
        if (!soldier || !AvailableCrewMember(w, *soldier))
            continue;
        const float distance = Distance(soldier->pose.position, equipment.pose.position);
        if (distance <= CrewRange &&
            GroundSweep(w, soldier->pose, {equipment.pose.position, soldier->pose.yaw}, .45f) >= .999f)
            candidates.emplace_back(distance, id);
    }
    std::ranges::sort(candidates);
    const auto count = CrewSize(equipment.kind);
    if (candidates.size() >= count)
        for (size_t i = 0; i < count; ++i)
            result[i] = candidates[i].second;
    return result;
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
                                      const SiegeEquipmentState &equipment, const NavigationService &nav) {
    const auto offset = regiment.pose.position - equipment.pose.position;
    const float bearing = std::atan2(offset.y, offset.x);
    constexpr float angles[] = {0.f, .25f, -.25f, .5f, -.5f, .75f, -.75f, 1.f};
    const float speed = FormationTravelSpeed(w, regiment, OrderType::MoveTo, MovementPace::Walk);
    if (speed <= 0.f)
        return {};
    std::optional<Pose> best;
    float best_seconds = std::numeric_limits<float>::max();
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

    if (AvailableCrewCount(w, *regiment) < CrewSize(equipment.kind)) {
        fail(FortressPickupFailed);
        return;
    }
    if (Distance(regiment->pose.position, equipment.pose.position) > CrewRange)
        return;
    const auto crew = FindCrew(w, *regiment, equipment);
    if (!crew.front())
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
    AssignCrew(w, equipment, crew, officer == w.officers.end() ? UnitId{} : officer->unit);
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

Operation RamOperation(const World &w, uint32_t gate_id) {
    const auto &gate = w.scenario.siege_segments[gate_id - 1].bounds;
    return {gate_id, {{gate.min_x - RamDistance, .5f * (gate.min_y + gate.max_y), 0.f}, 0.f}};
}

Operation LadderOperation(const World &w, uint32_t id) {
    const auto &wall = w.scenario.siege_segments[id - 1].bounds;
    const auto outward = WallOutward(*w.scenario.fortress, wall);
    const Vec3 center{.5f * (wall.min_x + wall.max_x), .5f * (wall.min_y + wall.max_y), 0.f};
    return {id, {center + outward * SiegeExteriorLadderRunM, std::atan2(-outward.y, -outward.x)}};
}

std::optional<Operation> FindOperation(const World &w, const SiegeEquipmentState &equipment) {
    if (!w.scenario.fortress || equipment.phase != SiegeEquipmentPhase::Carrying)
        return {};
    const auto &fort = *w.scenario.fortress;
    const auto gate_id = FortressGateSegment(w);
    const auto &segments = w.scenario.siege_segments;
    if (equipment.kind == SiegeEquipmentKind::Ram) {
        if (!SiegeSegmentIntact(w, gate_id))
            return {};
        const auto operation = RamOperation(w, gate_id);
        return Distance(equipment.pose.position, operation.pose.position) <= PlacementRadius
            ? std::optional(operation) : std::nullopt;
    }
    std::optional<Operation> best;
    float nearest = PlacementRadius;
    for (uint32_t id = 1; id <= segments.size(); ++id) {
        const auto &segment = segments[id - 1];
        if (segment.kind != SiegeSegmentKind::Wall || !SiegeSegmentIntact(w, id))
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

Vec3 CrewStation(const SiegeEquipmentState &equipment, size_t i) {
    const auto forward = Forward(equipment.pose.yaw);
    const auto right = Right(equipment.pose.yaw);
    const bool ladder = equipment.kind == SiegeEquipmentKind::Ladder;
    const bool lifting = equipment.phase == SiegeEquipmentPhase::Raising;
    const float row = ladder ? (lifting ? -.45f : (i == 0 ? -1.35f : 1.35f)) : (i < 2 ? -.75f : .65f);
    const float side = i % 2 == 0 ? -1.f : 1.f;
    return equipment.pose.position + forward * row + right * side;
}

bool CrewAtStations(const World &w, const SiegeEquipmentState &equipment) {
    for (size_t i = 0; i < CrewSize(equipment.kind); ++i) {
        const auto *soldier = FindUnit(w, equipment.crew[i]);
        if (!soldier || !soldier->alive || Distance(soldier->pose.position, CrewStation(equipment, i)) > StationTolerance)
            return false;
    }
    return true;
}

bool CrewIntact(const World &w, const SiegeEquipmentState &equipment) {
    return std::ranges::all_of(std::span(equipment.crew).first(CrewSize(equipment.kind)), [&](UnitId member) {
        const auto *soldier = FindUnit(w, member);
        return soldier && soldier->alive && soldier->control == ControlMode::FormationControlled;
    });
}

void MoveCrew(World &w, const SiegeEquipmentState &equipment) {
    for (size_t i = 0; i < CrewSize(equipment.kind); ++i) {
        auto *member = FindUnit(w, equipment.crew[i]);
        if (!member || !member->alive || member->control != ControlMode::FormationControlled)
            continue;
        auto &soldier = *member;
        const auto offset = CrewStation(equipment, i) - soldier.pose.position;
        const float gap = Length(offset);
        if (gap > .01f) {
            const auto travel = offset * std::min(1.f, .05f * soldier.speed / gap);
            const Pose next{soldier.pose.position + travel, std::atan2(offset.y, offset.x)};
            soldier.pose.position = soldier.pose.position + travel * GroundSweep(w, soldier.pose, next, .45f);
            soldier.pose.yaw = gap > .25f ? next.yaw : equipment.pose.yaw;
        }
        soldier.attack_target = {};
        soldier.desired_velocity = {};
    }
}

Pose RamFootprintPose(Pose pose) {
    pose.position = pose.position + Forward(pose.yaw) * (.5f * (RamFrontM - RamRearM));
    return pose;
}

bool ClearRamWithdrawalGround(const World &world, Pose origin, Pose destination) {
    const auto from = RamFootprintPose(origin);
    const auto to = RamFootprintPose(destination);
    if (const auto &field = world.scenario.field_bounds) {
        const auto depth = RamWithdrawalFootprint.depth_m * .5f;
        const auto width = RamWithdrawalFootprint.width_m * .5f;
        const auto radius = std::hypot(depth, width);
        if (std::abs(to.position.x) + radius > field->half_width_m ||
            std::abs(to.position.y) + radius > field->half_height_m)
            return false;
    }
    return GroundSweep(world, from, to, RamWithdrawalFootprint) >= .999f;
}

bool ClearRamWithdrawalBodies(const World &world, const SiegeEquipmentState &ram, Pose origin, Pose destination) {
    const auto from = RamFootprintPose(origin);
    const auto to = RamFootprintPose(destination);
    for (const auto &unit : world.units) {
        if (!unit.alive || std::abs(unit.pose.position.z - from.position.z) > .8f ||
            std::ranges::find(ram.crew, unit.id) != ram.crew.end())
            continue;
        const float reach = unit.platform == BattlePlatform::None ? .55f : 2.f;
        if (Distance(unit.pose.position, from.position) > reach + 3.f + Distance(from.position, to.position))
            continue;
        const FormationFootprint body{reach, reach};
        if (SweepLimit(from, to, RamWithdrawalFootprint, unit.pose, body) >= .999f)
            continue;
        if (RectanglesOverlap(from, RamWithdrawalFootprint, unit.pose, body) &&
            Dot(destination.position - origin.position, from.position - unit.pose.position) >= 0.f)
            continue; // An officer already touching the device must be able to let it move away.
        return false;
    }
    return true;
}

Pose RamWithdrawalStep(Pose pose, Pose target) {
    const auto turn = std::remainder(target.yaw - pose.yaw, 2.f * Pi);
    if (std::abs(turn) > .001f)
        return {pose.position, pose.yaw + std::clamp(turn, -RamWithdrawalTurnStep, RamWithdrawalTurnStep)};
    const auto delta = target.position - pose.position;
    const auto gap = Length(delta);
    return gap <= RamWithdrawalStepM ? target : Pose{pose.position + delta * (RamWithdrawalStepM / gap), target.yaw};
}

std::optional<Pose> FindRamWithdrawal(const World &world, const SiegeEquipmentState &ram, bool wait_for_allies) {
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
            bool turn_bodies_clear = true;
            auto turn = ram.pose;
            while (turn != turned) {
                const auto next = RamWithdrawalStep(turn, turned);
                turn_ground_clear &= ClearRamWithdrawalGround(world, turn, next);
                if (!turn_ground_clear)
                    break;
                if (turn_bodies_clear)
                    turn_bodies_clear = ClearRamWithdrawalBodies(world, ram, turn, next);
                turn = next;
            }
            if (!turn_ground_clear || !ClearRamWithdrawalGround(world, turned, destination))
                continue;
            if (!fallback)
                fallback = destination;
            if (turn_bodies_clear && ClearRamWithdrawalBodies(world, ram, turned, destination) &&
                ClearRamWithdrawalBodies(world, ram, destination, destination))
                return destination;
        }
    return wait_for_allies ? fallback : std::nullopt;
}

void FinishRamWithdrawal(World &world, SiegeEquipmentState &ram) {
    CancelEquipmentOrder(world, ram);
    ram.approach_order = {};
    ReleaseCrew(world, ram);
    ram.phase = SiegeEquipmentPhase::Emplaced;
    ram.phase_started = world.tick;
    ram.withdrawal_target.reset();
}

bool WorkingRamCarrier(const World &world, UnitId id) {
    const auto *person = FindUnit(world, id);
    return person && person->alive && person->control == ControlMode::FormationControlled;
}

constexpr int MinRollingRamCrew = 2;

bool RefillRamCrew(const World &world, SiegeEquipmentState &ram, const RegimentState &regiment) {
    auto active = std::ranges::count_if(ram.crew, [&](UnitId id) { return WorkingRamCarrier(world, id); });
    if (active >= MinRollingRamCrew)
        return true;
    auto replacements = ram.crew;
    for (size_t i = 0; i < replacements.size(); ++i) {
        if (WorkingRamCarrier(world, replacements[i]))
            continue;
        UnitId replacement{};
        const auto station = CrewStation(ram, i);
        float nearest = 4.f;
        for (const auto id : regiment.units) {
            const auto *candidate = FindUnit(world, id);
            if (!candidate || !AvailableCrewMember(world, *candidate) ||
                std::ranges::find(replacements, id) != replacements.end())
                continue;
            const float distance = Distance(candidate->pose.position, station);
            if (distance < nearest &&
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

bool RollingCrewAtStations(const World &world, const SiegeEquipmentState &ram) {
    for (size_t i = 0; i < ram.crew.size(); ++i)
        if (WorkingRamCarrier(world, ram.crew[i]) &&
            Distance(FindUnit(world, ram.crew[i])->pose.position, CrewStation(ram, i)) > StationTolerance)
            return false;
    return true;
}

void AdvanceRamWithdrawal(World &world, SiegeEquipmentState &ram) {
    if (world.tick - ram.phase_started >= RamWithdrawalTimeout) {
        FinishRamWithdrawal(world, ram);
        return;
    }
    if (RollingCrewAtStations(world, ram)) {
        if (!ram.withdrawal_target && (world.tick - ram.phase_started == 1 || world.tick % 20 == 0))
            ram.withdrawal_target = FindRamWithdrawal(world, ram, true);
        if (ram.withdrawal_target) {
            const auto next = RamWithdrawalStep(ram.pose, *ram.withdrawal_target);
            if (ClearRamWithdrawalGround(world, ram.pose, next) &&
                ClearRamWithdrawalBodies(world, ram, ram.pose, next)) {
                if (next == ram.pose) {
                    FinishRamWithdrawal(world, ram);
                    return;
                }
                ram.pose = next;
            } else if (world.tick % 20 == 0) {
                if (const auto alternate = FindRamWithdrawal(world, ram, false))
                    ram.withdrawal_target = alternate;
            }
        }
    }
    MoveCrew(world, ram);
}

void AdvanceLadderAssault(World &w, SiegeEquipmentState &equipment) {
    if (!SiegeSegmentIntact(w, equipment.siege_segment)) {
        for (const auto id : equipment.crew)
            if (auto *soldier = FindUnit(w, id); soldier && soldier->alive &&
                soldier->pose.position.z > 0.f && !CanStandOnFortressDeck(w, soldier->pose.position))
                soldier->pose.position = equipment.pose.position;
        ReleaseCrew(w, equipment);
        equipment.phase = SiegeEquipmentPhase::Parked;
        equipment.siege_segment = 0;
        return;
    }
    const auto &fort = *w.scenario.fortress;
    const auto forward = Forward(equipment.pose.yaw);
    const auto face = Right(equipment.pose.yaw);
    const auto top = equipment.pose.position + forward * SiegeExteriorLadderRunM + Vec3{0.f, 0.f, fort.walk_height};
    for (size_t i = 0; i < CrewSize(equipment.kind); ++i) {
        auto &soldier = *FindUnit(w, equipment.crew[i]);
        if (!soldier.alive || soldier.control != ControlMode::FormationControlled)
            continue;
        const Tick age = w.tick - equipment.phase_started;
        const Tick delay = Tick(i) * 13;
        if (age <= delay + FortressAssaultClimbTicks) {
            const auto start = equipment.pose.position - forward * .45f + face * (i == 0 ? -1.f : 1.f);
            const auto rail = face * (i == 0 ? -.30f : .30f);
            const auto foot = equipment.pose.position + rail;
            const float crest_z = SiegeExteriorLadderWallRise(fort);
            const auto crest = foot + forward * (SiegeExteriorLadderRunM - fort.wall_half_thickness) +
                Vec3{0.f, 0.f, crest_z};
            const auto end = top + rail;
            const auto over_wall = end + Vec3{0.f, 0.f, crest_z - fort.walk_height};
            const float climb = age > delay ? float(age - delay) / FortressAssaultClimbTicks : 0.f;
            const float approach = std::clamp(climb / .15f, 0.f, 1.f);
            const float up_rails = std::clamp((climb - .15f) / .60f, 0.f, 1.f);
            const float cross_merlons = std::clamp((climb - .75f) / .15f, 0.f, 1.f);
            const float land = std::clamp((climb - .90f) / .10f, 0.f, 1.f);
            soldier.pose.position = start + (foot - start) * approach + (crest - foot) * up_rails +
                (over_wall - crest) * cross_merlons + (end - over_wall) * land;
            soldier.pose.yaw = equipment.pose.yaw;
            continue;
        }
        const UnitState *target = nullptr;
        float closest = 16.f;
        for (const auto &guard : w.units) {
            if (!guard.alive || UnitTeam(w, guard) != fort.defending_team ||
                std::abs(guard.pose.position.z - fort.walk_height) > .08f ||
                !CanStandOnFortressDeck(w, guard.pose.position))
                continue;
            const float distance = Distance(soldier.pose.position, guard.pose.position);
            if (distance < closest && FortressDeckMeleePath(w, soldier.pose.position, guard.pose.position)) {
                target = &guard;
                closest = distance;
            }
        }
        if (!target)
            continue;
        const auto offset = target->pose.position - soldier.pose.position;
        soldier.pose.yaw = std::atan2(offset.y, offset.x);
        if (closest > 1.0f) {
            const auto next = soldier.pose.position + offset * (.05f * soldier.speed / closest);
            if (CanStandOnFortressDeck(w, next))
                soldier.pose.position = next;
        }
    }
}

bool EquipmentPlayerOverride(const RegimentState &regiment, const std::set<RegimentId> &players) {
    return players.contains(regiment.id) || regiment.following_officer ||
        (regiment.order && (regiment.order->player_direct || regiment.order->priority >= PlayerOrderPriority));
}

bool CanRecruitEquipmentCrew(const World &w, const RegimentState &regiment, const SiegeEquipmentState &device,
                             const std::set<RegimentId> &players) {
    return !regiment.units.empty() && IsSiegeAttacker(w, regiment.team) && !regiment.panic &&
        !regiment.melee_engaged && !regiment.wall_detachment && !IsDeploying(w, regiment) &&
        !EquipmentPlayerOverride(regiment, players) &&
        !(regiment.order && regiment.order->status == OrderStatus::Active &&
          regiment.order->priority >= EquipmentOrderPriority) &&
        AvailableCrewCount(w, regiment) >= CrewSize(device.kind) &&
        std::ranges::none_of(w.siege_equipment, [&](const auto &equipment) {
            return equipment.crew_regiment == regiment.id;
        }) && std::ranges::none_of(regiment.units, [&](UnitId id) {
            const auto *soldier = FindUnit(w, id);
            return soldier && (soldier->troop == UnitTroop::Mounted || soldier->platform != BattlePlatform::None);
        });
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
}

std::optional<Pose> FindEquipmentEscortApproach(const World &w, const NavigationService &nav,
                                               const RegimentState &regiment, const Operation &operation) {
    const auto forward = Forward(operation.pose.yaw);
    const auto right = Right(operation.pose.yaw);
    for (float distance : {0.f, 1.2f, 2.4f})
        for (float side : {0.f, 1.5f, -1.5f}) {
            const auto tool = operation.pose.position - forward * distance + right * side;
            if (GroundSweep(w, {tool, operation.pose.yaw}, operation.pose, .70f) < .999f)
                continue;
            const Pose destination{tool - forward * CarryOffset, operation.pose.yaw};
            if (FindFormationRoute(nav, w, regiment, destination).status == Status::Ok)
                return destination;
        }
    return {};
}

std::vector<uint32_t> LadderTargets(const World &w, const SiegeEquipmentState &ladder) {
    std::vector<std::pair<float, uint32_t>> walls;
    for (uint32_t id = 1; id <= w.scenario.siege_segments.size(); ++id) {
        const auto &segment = w.scenario.siege_segments[id - 1];
        if (segment.kind != SiegeSegmentKind::Wall || !SiegeSegmentIntact(w, id))
            continue;
        const auto operation = LadderOperation(w, id);
        const auto relative = ladder.pose.position - operation.pose.position;
        if (Dot(relative, Forward(operation.pose.yaw)) < 0.f)
            walls.emplace_back(Length(relative), id);
    }
    std::ranges::sort(walls);
    std::vector<uint32_t> result;
    for (const auto &[distance, id] : walls)
        result.push_back(id);
    return result;
}
} // namespace

void PlanFortressRam(World &w, const NavigationService &nav, const std::set<RegimentId> &players) {
    const auto found = std::ranges::find(w.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    if (found == w.siege_equipment.end())
        return;
    auto &ram = *found;
    if (ram.phase == SiegeEquipmentPhase::Withdrawing) {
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
    const auto gate = FortressGateSegment(w);
    if (AutonomousRam(ram)) {
        const auto *regiment = FindRegiment(w, ram.crew_regiment);
        if (!regiment || regiment->panic || EquipmentPlayerOverride(*regiment, players)) {
            ParkAutonomousEquipment(w, ram);
            return;
        }
        if (ram.phase == SiegeEquipmentPhase::Striking)
            return;
        if (!SiegeSegmentIntact(w, gate)) {
            ParkAutonomousEquipment(w, ram);
            return;
        }
        if (ram.phase != SiegeEquipmentPhase::Carrying)
            return;
        if (ram.approach_order && (!regiment->order || regiment->order->id != ram.approach_order ||
            regiment->order->status == OrderStatus::Cancelled || regiment->order->status == OrderStatus::Failed ||
            w.tick - ram.phase_started > PickupTimeout)) {
            ParkAutonomousEquipment(w, ram);
            return;
        }
        const auto operation = FindOperation(w, ram);
        if (operation && CrewAtStations(w, ram) && GroundSweep(w, ram.pose, operation->pose, .70f) >= .999f &&
            ram.approach_order) {
            CancelEquipmentOrder(w, ram);
            StartEquipmentOperation(w, ram, *operation);
        } else if (!ram.approach_order) {
            const auto destination = FindEquipmentEscortApproach(w, nav, *regiment, RamOperation(w, gate));
            if (!destination || !OrderEquipmentMovement(w, ram, regiment->id, *destination))
                ParkAutonomousEquipment(w, ram);
        }
        return;
    }
    if (ram.phase != SiegeEquipmentPhase::Parked || !SiegeSegmentIntact(w, gate) ||
        (ram.phase_started && w.tick - ram.phase_started < RamRetryTicks) ||
        (w.tick > 1 && w.tick % RamRetryTicks != 0))
        return;

    const auto operation = RamOperation(w, gate);
    std::vector<std::pair<float, RegimentId>> candidates;
    for (const auto &regiment : w.regiments) {
        const auto distance = Distance(regiment.pose.position, ram.pose.position);
        if (distance <= EquipmentRecruitRange && regiment.pose.position.x < operation.pose.position.x &&
            CanRecruitEquipmentCrew(w, regiment, ram, players))
            candidates.emplace_back(distance, regiment.id);
    }
    std::ranges::sort(candidates);
    for (const auto &[distance, id] : candidates) {
        const auto &regiment = *FindRegiment(w, id);
        const auto crew = distance <= CrewRange ? FindCrew(w, regiment, ram) : std::array<UnitId, 4>{};
        if (crew.front()) {
            if (!FindEquipmentEscortApproach(w, nav, regiment, operation))
                continue;
            ram.crew_regiment = id;
            ram.siege_segment = gate;
            AssignCrew(w, ram, crew, {});
            return;
        }
        const auto approach = FindPickupApproach(w, regiment, ram, nav);
        if (!approach)
            continue;
        auto assembled = regiment;
        assembled.pose = *approach;
        if (FindEquipmentEscortApproach(w, nav, assembled, operation) && OrderEquipmentMovement(w, ram, id, *approach)) {
            ram.crew_regiment = id;
            ram.siege_segment = gate;
            ram.phase = SiegeEquipmentPhase::Approaching;
            PickupEvent(w, ram, {}, EventKind::OrderChanged, FortressPickupOrdered);
            return;
        }
    }
}

void PlanFortressLadder(World &w, const NavigationService &nav, const std::set<RegimentId> &players) {
    const auto found = std::ranges::find(w.siege_equipment, SiegeEquipmentKind::Ladder, &SiegeEquipmentState::kind);
    if (found == w.siege_equipment.end())
        return;
    auto &ladder = *found;
    if (AutonomousLadder(ladder)) {
        const auto *regiment = FindRegiment(w, ladder.crew_regiment);
        if (!regiment || regiment->panic || EquipmentPlayerOverride(*regiment, players) ||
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
        const auto approach = crew.front() ? std::optional<Pose>{regiment.pose} : FindPickupApproach(w, regiment, ladder, nav);
        if (!approach)
            continue;
        auto assembled = regiment;
        assembled.pose = *approach;
        for (const auto wall : walls) {
            const auto operation = LadderOperation(w, wall);
            if (!FindEquipmentEscortApproach(w, nav, assembled, operation))
                continue;
            if (crew.front()) {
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

Vec3 ClearFortressRamApproach(const World &world, const NavigationService &nav,
                              const RegimentState &regiment, Pose staging) {
    const auto ram = std::ranges::find(world.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    const auto gate_id = FortressGateSegment(world);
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
            (equipment.phase == SiegeEquipmentPhase::Striking || equipment.phase == SiegeEquipmentPhase::Withdrawing);
    });
    if (ram == world.siege_equipment.end())
        return station;
    const auto offset = unit.pose.position - ram->pose.position;
    const auto right = Right(ram->pose.yaw);
    const float sideways = Dot(offset, right);
    const auto radius = regiment.formation.body_radius_m;
    const float swing = std::hypot(.5f * RamWithdrawalFootprint.width_m, RamFrontM);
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

void InitializeFortressEquipment(World &w) {
    if (!w.scenario.fortress || !w.siege_equipment.empty())
        return;
    const uint32_t gate_id = FortressGateSegment(w);
    if (!gate_id)
        return;
    const auto &gate = w.scenario.siege_segments[gate_id - 1].bounds;
    const auto &fort = *w.scenario.fortress;
    const RegimentState *lead = nullptr;
    for (const auto &regiment : w.regiments)
        if (regiment.team != fort.defending_team && regiment.pose.position.x < gate.min_x &&
            AvailableCrewCount(w, regiment) >= CrewSize(SiegeEquipmentKind::Ram) &&
            (!lead || regiment.pose.position.x > lead->pose.position.x))
            lead = &regiment;
    if (!lead)
        return;
    const float x = std::min(gate.min_x - 8.f, lead->pose.position.x + 3.f);
    const float y = lead->pose.position.y;
    w.siege_equipment.resize(2);
    w.siege_equipment[0].kind = SiegeEquipmentKind::Ladder;
    w.siege_equipment[0].pose.position = {x, y - 4.5f, 0.f};
    w.siege_equipment[1].kind = SiegeEquipmentKind::Ram;
    w.siege_equipment[1].pose.position = {x, y + 2.5f, 0.f};
}

bool ValidateFortressEquipment(const World &w) {
    if (!w.siege_equipment.empty() && (!w.scenario.fortress || w.siege_equipment.size() != 2))
        return false;
    std::vector<UnitId> used;
    for (const auto &equipment : w.siege_equipment) {
        if (!Finite(equipment.pose) || equipment.kind > SiegeEquipmentKind::Ram ||
            equipment.phase > SiegeEquipmentPhase::Withdrawing ||
            equipment.siege_segment > w.scenario.siege_segments.size() ||
            equipment.phase_started > w.tick)
            return false;
        const bool active = equipment.phase == SiegeEquipmentPhase::Carrying ||
            equipment.phase == SiegeEquipmentPhase::Raising || equipment.phase == SiegeEquipmentPhase::Striking ||
            equipment.phase == SiegeEquipmentPhase::Withdrawing ||
            (equipment.phase == SiegeEquipmentPhase::Emplaced && equipment.kind == SiegeEquipmentKind::Ladder);
        const bool withdrawing = equipment.phase == SiegeEquipmentPhase::Withdrawing;
        if ((withdrawing && (equipment.kind != SiegeEquipmentKind::Ram || !equipment.siege_segment ||
                            SiegeSegmentIntact(w, equipment.siege_segment))) ||
            (equipment.withdrawal_target && (!withdrawing || !Finite(*equipment.withdrawal_target))))
            return false;
        const bool approaching = equipment.phase == SiegeEquipmentPhase::Approaching;
        const auto *regiment = FindRegiment(w, equipment.crew_regiment);
        if ((active || approaching) && (!regiment || !IsSiegeAttacker(w, regiment->team)))
            return false;
        const bool escort = withdrawing || (AutonomousLadder(equipment) &&
            (equipment.phase == SiegeEquipmentPhase::Carrying || equipment.phase == SiegeEquipmentPhase::Raising)) ||
            (AutonomousRam(equipment) && equipment.phase == SiegeEquipmentPhase::Carrying) ||
            (AutonomousRam(equipment) && equipment.phase == SiegeEquipmentPhase::Striking);
        if ((!active && !approaching && equipment.crew_regiment) ||
            (approaching && !equipment.approach_order) ||
            (equipment.approach_order && ((!approaching && !escort) ||
                equipment.approach_order.value >= w.next_order_id)))
            return false;
        for (size_t i = 0; i < equipment.crew.size(); ++i) {
            const auto id = equipment.crew[i];
            if (active && i < CrewSize(equipment.kind)) {
                const auto *member = FindUnit(w, id);
                if (!member || member->regiment != equipment.crew_regiment ||
                    std::ranges::find(used, id) != used.end())
                    return false;
                used.push_back(id);
            } else if (id)
                return false;
        }
    }
    return true;
}

FortressPickupStatus AssessFortressPickup(const World &w, const Command &command) {
    const auto *equipment = Device(w, command.siege_segment);
    if (!equipment || (equipment->phase != SiegeEquipmentPhase::Parked && !PlayerCanTakeEquipment(*equipment)))
        return FortressPickupStatus::Unavailable;
    const auto *regiment = FindRegiment(w, command.regiment);
    const bool retain_crew = equipment->phase == SiegeEquipmentPhase::Carrying &&
        equipment->crew_regiment == command.regiment && CrewIntact(w, *equipment);
    if (!regiment || (!retain_crew && AvailableCrewCount(w, *regiment) < CrewSize(equipment->kind)))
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
    return equipment && equipment->crew_regiment == command.regiment && Authorized(w, command) &&
        Distance(FindUnit(w, command.unit)->pose.position, equipment->pose.position) <= CommandRange &&
        CrewAtStations(w, *equipment) && FindOperation(w, *equipment).has_value();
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
            AssignCrew(w, equipment, equipment.crew, command.unit);
            return Status::Ok;
        }
        const auto crew = FindCrew(w, regiment, equipment);
        if (crew.front() && Distance(regiment.pose.position, equipment.pose.position) <= CrewRange) {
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
    for (auto &equipment : w.siege_equipment) {
        if (equipment.phase == SiegeEquipmentPhase::Parked)
            continue;
        if (equipment.phase == SiegeEquipmentPhase::Approaching) {
            AdvancePickup(w, equipment);
            continue;
        }
        if (equipment.phase == SiegeEquipmentPhase::Emplaced) {
            if (equipment.kind == SiegeEquipmentKind::Ladder)
                AdvanceLadderAssault(w, equipment);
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
        if (!regiment || regiment->panic || !CrewIntact(w, equipment)) {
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
            if (CrewAtStations(w, equipment))
                MoveWithRegiment(w, equipment, *regiment);
        } else if (equipment.phase == SiegeEquipmentPhase::Raising) {
            if (!SiegeSegmentIntact(w, equipment.siege_segment)) {
                ReleaseCrew(w, equipment);
                equipment.phase = SiegeEquipmentPhase::Parked;
                equipment.siege_segment = 0;
                equipment.approach_order = {};
                continue;
            }
            if (w.tick - equipment.phase_started >= SiegeLadderRaiseTicks && CrewAtStations(w, equipment)) {
                equipment.phase = SiegeEquipmentPhase::Emplaced;
                equipment.phase_started = w.tick;
                equipment.approach_order = {};
                continue;
            }
        } else {
            if (equipment.impact_tick && w.tick >= equipment.impact_tick) {
                if (CrewAtStations(w, equipment))
                    DamageSiegeSegment(w, equipment.siege_segment, equipment.crew.front(), 2);
                equipment.impact_tick = 0;
            }
            if (!SiegeSegmentIntact(w, equipment.siege_segment)) {
                CancelEquipmentOrder(w, equipment);
                equipment.phase = SiegeEquipmentPhase::Withdrawing;
                equipment.phase_started = w.tick;
                equipment.impact_tick = 0;
                equipment.approach_order = {};
                continue;
            }
            if (w.tick - equipment.phase_started >= SiegeRamPeriodTicks) {
                equipment.phase_started = w.tick;
                equipment.impact_tick = w.tick + SiegeRamImpactTicks;
            }
        }
        MoveCrew(w, equipment);
    }
}

float SiegeEquipmentTravelLimit(const World &w, RegimentId regiment) {
    float maximum = std::numeric_limits<float>::max();
    for (const auto &equipment : w.siege_equipment) {
        if (equipment.crew_regiment != regiment)
            continue;
        if (equipment.phase == SiegeEquipmentPhase::Raising || equipment.phase == SiegeEquipmentPhase::Striking)
            return 0.f;
        if (equipment.phase == SiegeEquipmentPhase::Carrying) {
            if (!CrewAtStations(w, equipment))
                return 0.f;
            maximum = std::min(maximum, EquipmentSpeed);
        }
    }
    return maximum;
}

bool IsSiegeEquipmentCrew(const World &w, UnitId id) {
    return id && std::ranges::any_of(w.siege_equipment, [id](const auto &equipment) {
        return std::ranges::find(equipment.crew, id) != equipment.crew.end();
    });
}

bool IsFortressAssaultTrooper(const World &w, const UnitState &unit) {
    return w.scenario.fortress && std::abs(unit.pose.position.z - w.scenario.fortress->walk_height) <= .05f &&
        CanStandOnFortressDeck(w, unit.pose.position) &&
        std::ranges::any_of(w.siege_equipment, [&](const auto &equipment) {
            return equipment.kind == SiegeEquipmentKind::Ladder && equipment.phase == SiegeEquipmentPhase::Emplaced &&
                std::ranges::find(equipment.crew, unit.id) != equipment.crew.end();
        });
}

std::optional<Vec3> ExternalFortressLadderDestination(const World &w, Vec3 position, bool ascend) {
    if (!w.scenario.fortress)
        return {};
    float nearest = 1.45f;
    std::optional<Vec3> destination;
    for (const auto &equipment : w.siege_equipment) {
        if (equipment.kind != SiegeEquipmentKind::Ladder || equipment.phase != SiegeEquipmentPhase::Emplaced ||
            !SiegeSegmentIntact(w, equipment.siege_segment))
            continue;
        const auto foot = equipment.pose.position;
        const auto top = foot + Forward(equipment.pose.yaw) * SiegeExteriorLadderRunM +
            Vec3{0.f, 0.f, w.scenario.fortress->walk_height};
        const float distance = Distance(ascend ? foot : top, position);
        if (distance < nearest) {
            nearest = distance;
            destination = ascend ? top : foot;
        }
    }
    return destination;
}
} // namespace battle
