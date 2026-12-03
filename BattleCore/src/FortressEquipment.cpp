#include "battle/FortressEquipment.h"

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
constexpr Tick AssaultClimbTicks = 30;
constexpr float StationTolerance = .6f;
constexpr Tick PickupTimeout = 2400;
constexpr Tick RamRetryTicks = 80;
constexpr float RamRecruitRange = 35.f;
constexpr int RamOrderPriority = PlayerOrderPriority - 1;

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

bool PlayerCanTakeRam(const SiegeEquipmentState &equipment) {
    return AutonomousRam(equipment) && (equipment.phase == SiegeEquipmentPhase::Approaching ||
        equipment.phase == SiegeEquipmentPhase::Carrying);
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
        const bool autonomous = AutonomousRam(equipment);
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
        const auto &box = segment.bounds;
        const auto outward = WallOutward(fort, box);
        const Vec3 center{.5f * (box.min_x + box.max_x), .5f * (box.min_y + box.max_y), 0.f};
        const auto relative = equipment.pose.position - center;
        if (Dot(relative, outward) <= fort.wall_half_thickness)
            continue;
        const auto foot = center + outward * SiegeExteriorLadderRunM;
        const auto distance = Distance(equipment.pose.position, foot);
        if (distance < nearest) {
            nearest = distance;
            best = Operation{id, {foot, std::atan2(-outward.y, -outward.x)}};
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

float GroundSweep(const World &w, Pose from, Pose to, float width) {
    float fraction = 1.f;
    for (const auto &box : w.scenario.obstacles) {
        if (!TerrainBlocksMovement(box))
            continue;
        const Pose obstacle{{.5f * (box.min_x + box.max_x), .5f * (box.min_y + box.max_y), 0.f}, 0.f};
        fraction = std::min(fraction, SweepLimit(from, to, {width, width}, obstacle,
            {box.max_y - box.min_y, box.max_x - box.min_x}));
    }
    return fraction;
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
        auto &soldier = *FindUnit(w, equipment.crew[i]);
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
        if (age <= delay + AssaultClimbTicks) {
            const auto start = equipment.pose.position - forward * .45f + face * (i == 0 ? -1.f : 1.f);
            const auto end = top + face * (i == 0 ? -.38f : .38f);
            const float climb = age > delay ? float(age - delay) / AssaultClimbTicks : 0.f;
            const float approach = std::min(1.f, climb * 4.f);
            soldier.pose.position = start + (equipment.pose.position - start) * approach +
                (end - equipment.pose.position) * climb;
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

bool RamPlayerOverride(const RegimentState &regiment, const std::set<RegimentId> &players) {
    return players.contains(regiment.id) || regiment.following_officer ||
        (regiment.order && (regiment.order->player_direct || regiment.order->priority >= PlayerOrderPriority));
}

bool CanRecruitRamCrew(const World &w, const RegimentState &regiment, const SiegeEquipmentState &ram,
                       const Operation &operation, const std::set<RegimentId> &players) {
    return !regiment.units.empty() && IsSiegeAttacker(w, regiment.team) && !regiment.panic &&
        !regiment.melee_engaged && !regiment.wall_detachment && !IsDeploying(w, regiment) &&
        regiment.pose.position.x < operation.pose.position.x &&
        !RamPlayerOverride(regiment, players) &&
        !(regiment.order && regiment.order->status == OrderStatus::Active &&
          regiment.order->priority >= RamOrderPriority) &&
        AvailableCrewCount(w, regiment) >= CrewSize(ram.kind) &&
        std::ranges::none_of(w.siege_equipment, [&](const auto &equipment) {
            return equipment.crew_regiment == regiment.id;
        }) && std::ranges::none_of(regiment.units, [&](UnitId id) {
            const auto *soldier = FindUnit(w, id);
            return soldier && (soldier->troop == UnitTroop::Mounted || soldier->platform != BattlePlatform::None);
        });
}

bool OrderRamMovement(World &w, SiegeEquipmentState &ram, RegimentId crew_regiment, Pose destination) {
    Order order;
    order.id = {w.next_order_id};
    order.recipient = crew_regiment;
    order.type = OrderType::MoveTo;
    order.point = destination.position;
    order.facing = destination.yaw;
    order.priority = RamOrderPriority;
    order.created_tick = order.delivery_tick = w.tick;
    if (SubmitOrder(w, order) != Status::Ok)
        return false;
    ram.approach_order = order.id;
    ram.phase_started = w.tick;
    return true;
}

void ParkAutonomousRam(World &w, SiegeEquipmentState &ram) {
    CancelEquipmentOrder(w, ram);
    ReleaseCrew(w, ram);
    ram.phase = SiegeEquipmentPhase::Parked;
    ram.phase_started = w.tick;
    ram.siege_segment = 0;
    ram.approach_order = {};
    ram.impact_tick = 0;
}

std::optional<Pose> FindRamEscortApproach(const World &w, const NavigationService &nav,
                                         const RegimentState &regiment, const Operation &operation) {
    for (float distance : {0.f, 1.2f, 2.4f})
        for (float side : {0.f, 1.5f, -1.5f}) {
            const auto tool = operation.pose.position + Vec3{-distance, side, 0.f};
            if (GroundSweep(w, {tool, 0.f}, operation.pose, .70f) < .999f)
                continue;
            const Pose destination{tool - Vec3{CarryOffset, 0.f, 0.f}, operation.pose.yaw};
            if (FindFormationRoute(nav, w, regiment, destination).status == Status::Ok)
                return destination;
        }
    return {};
}
} // namespace

void PlanFortressRam(World &w, const NavigationService &nav, const std::set<RegimentId> &players) {
    const auto found = std::ranges::find(w.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    if (found == w.siege_equipment.end())
        return;
    auto &ram = *found;
    const auto gate = FortressGateSegment(w);
    if (AutonomousRam(ram)) {
        const auto *regiment = FindRegiment(w, ram.crew_regiment);
        if (!regiment || regiment->panic || RamPlayerOverride(*regiment, players)) {
            ParkAutonomousRam(w, ram);
            return;
        }
        if (ram.phase == SiegeEquipmentPhase::Striking)
            return;
        if (!SiegeSegmentIntact(w, gate)) {
            ParkAutonomousRam(w, ram);
            return;
        }
        if (ram.phase != SiegeEquipmentPhase::Carrying)
            return;
        if (ram.approach_order && (!regiment->order || regiment->order->id != ram.approach_order ||
            regiment->order->status == OrderStatus::Cancelled || regiment->order->status == OrderStatus::Failed ||
            w.tick - ram.phase_started > PickupTimeout)) {
            ParkAutonomousRam(w, ram);
            return;
        }
        const auto operation = FindOperation(w, ram);
        if (operation && CrewAtStations(w, ram) && GroundSweep(w, ram.pose, operation->pose, .70f) >= .999f &&
            ram.approach_order) {
            CancelEquipmentOrder(w, ram);
            StartEquipmentOperation(w, ram, *operation);
        } else if (!ram.approach_order) {
            const auto destination = FindRamEscortApproach(w, nav, *regiment, RamOperation(w, gate));
            if (!destination || !OrderRamMovement(w, ram, regiment->id, *destination))
                ParkAutonomousRam(w, ram);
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
        if (distance <= RamRecruitRange && CanRecruitRamCrew(w, regiment, ram, operation, players))
            candidates.emplace_back(distance, regiment.id);
    }
    std::ranges::sort(candidates);
    for (const auto &[distance, id] : candidates) {
        const auto &regiment = *FindRegiment(w, id);
        const auto crew = distance <= CrewRange ? FindCrew(w, regiment, ram) : std::array<UnitId, 4>{};
        if (crew.front()) {
            if (!FindRamEscortApproach(w, nav, regiment, operation))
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
        if (FindRamEscortApproach(w, nav, assembled, operation) && OrderRamMovement(w, ram, id, *approach)) {
            ram.crew_regiment = id;
            ram.siege_segment = gate;
            ram.phase = SiegeEquipmentPhase::Approaching;
            PickupEvent(w, ram, {}, EventKind::OrderChanged, FortressPickupOrdered);
            return;
        }
    }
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
            equipment.phase > SiegeEquipmentPhase::Approaching ||
            equipment.siege_segment > w.scenario.siege_segments.size() ||
            equipment.phase_started > w.tick)
            return false;
        const bool active = equipment.phase == SiegeEquipmentPhase::Carrying ||
            equipment.phase == SiegeEquipmentPhase::Raising || equipment.phase == SiegeEquipmentPhase::Striking ||
            (equipment.phase == SiegeEquipmentPhase::Emplaced && equipment.kind == SiegeEquipmentKind::Ladder);
        const bool approaching = equipment.phase == SiegeEquipmentPhase::Approaching;
        const auto *regiment = FindRegiment(w, equipment.crew_regiment);
        if ((active || approaching) && (!regiment || !IsSiegeAttacker(w, regiment->team)))
            return false;
        const bool ram_escort = AutonomousRam(equipment) &&
            (equipment.phase == SiegeEquipmentPhase::Carrying || equipment.phase == SiegeEquipmentPhase::Striking);
        if ((!active && !approaching && equipment.crew_regiment) ||
            (approaching && !equipment.approach_order) ||
            (equipment.approach_order && ((!approaching && !ram_escort) ||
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
    if (!equipment || (equipment->phase != SiegeEquipmentPhase::Parked && !PlayerCanTakeRam(*equipment)))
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
        const bool autonomous = PlayerCanTakeRam(equipment);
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
                ParkAutonomousRam(w, equipment);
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
            ParkAutonomousRam(w, equipment);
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
        if (!regiment || regiment->panic || !CrewIntact(w, equipment)) {
            if (AutonomousRam(equipment)) {
                ParkAutonomousRam(w, equipment);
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
                continue;
            }
            if (w.tick - equipment.phase_started >= SiegeLadderRaiseTicks && CrewAtStations(w, equipment)) {
                equipment.phase = SiegeEquipmentPhase::Emplaced;
                equipment.phase_started = w.tick;
                continue;
            }
        } else {
            if (equipment.impact_tick && w.tick >= equipment.impact_tick) {
                if (CrewAtStations(w, equipment))
                    DamageSiegeSegment(w, equipment.siege_segment, equipment.crew.front(), 2);
                equipment.impact_tick = 0;
            }
            if (!SiegeSegmentIntact(w, equipment.siege_segment)) {
                ReleaseCrew(w, equipment);
                equipment.phase = SiegeEquipmentPhase::Emplaced;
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
    return w.scenario.fortress && unit.pose.position.z >= w.scenario.fortress->walk_height - .05f &&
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
