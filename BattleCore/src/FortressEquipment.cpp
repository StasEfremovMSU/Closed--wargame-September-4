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
constexpr float LadderDistance = 2.45f;
constexpr float RamDistance = 2.9f;
constexpr float PlacementRadius = 3.2f;
constexpr float EquipmentSpeed = 1.5f;
constexpr float EquipmentStep = EquipmentSpeed * .05f;
constexpr Tick AssaultClimbTicks = 30;
constexpr float StationTolerance = .6f;

const SiegeEquipmentState *Device(const World &w, uint32_t id) {
    return id > 0 && id <= w.siege_equipment.size() ? &w.siege_equipment[id - 1] : nullptr;
}

bool Authorized(const World &w, const Command &command, const SiegeEquipmentState &equipment) {
    const auto *officer = FindUnit(w, command.unit);
    const auto *regiment = FindRegiment(w, command.regiment);
    if (!w.scenario.fortress || !officer || !officer->alive || officer->id != w.controlled ||
        officer->control != ControlMode::PlayerControlled || !regiment || regiment->panic ||
        regiment->team == w.scenario.fortress->defending_team || regiment->wall_detachment ||
        Distance(officer->pose.position, equipment.pose.position) > CommandRange)
        return false;
    return w.scenario.rules.local_player_signals
        ? AssessLocalSignal(w, officer->id, regiment->id).status == LocalSignalStatus::Ready
        : CanCommandRegiment(w, officer->id, regiment->id);
}

size_t CrewSize(SiegeEquipmentKind kind) {
    return kind == SiegeEquipmentKind::Ladder ? 2 : 4;
}

std::array<UnitId, 4> FindCrew(const World &w, const RegimentState &regiment, const SiegeEquipmentState &equipment) {
    std::array<UnitId, 4> result{};
    std::vector<std::pair<float, UnitId>> candidates;
    for (const auto id : regiment.units) {
        const auto *soldier = FindUnit(w, id);
        if (!soldier || !soldier->alive || soldier->control != ControlMode::FormationControlled ||
            soldier->troop == UnitTroop::Mounted || soldier->platform != BattlePlatform::None ||
            soldier->archer || soldier->skirmisher || soldier->skirmisher_returning || IsSiegeEquipmentCrew(w, id) ||
            std::ranges::any_of(w.officers, [id](const OfficerSpec &officer) { return officer.unit == id; }))
            continue;
        const float distance = Distance(soldier->pose.position, equipment.pose.position);
        if (distance <= CrewRange)
            candidates.emplace_back(distance, id);
    }
    std::ranges::sort(candidates);
    const auto count = CrewSize(equipment.kind);
    if (candidates.size() >= count)
        for (size_t i = 0; i < count; ++i)
            result[i] = candidates[i].second;
    return result;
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

std::optional<Operation> FindOperation(const World &w, const SiegeEquipmentState &equipment) {
    if (!w.scenario.fortress || equipment.phase != SiegeEquipmentPhase::Carrying)
        return {};
    const auto &fort = *w.scenario.fortress;
    const auto gate_id = FortressGateSegment(w);
    const auto &segments = w.scenario.siege_segments;
    if (equipment.kind == SiegeEquipmentKind::Ram) {
        if (!SiegeSegmentIntact(w, gate_id))
            return {};
        const auto &gate = segments[gate_id - 1].bounds;
        const Pose position{{gate.min_x - RamDistance, .5f * (gate.min_y + gate.max_y), 0.f}, 0.f};
        return Distance(equipment.pose.position, position.position) <= PlacementRadius
            ? std::optional(Operation{gate_id, position}) : std::nullopt;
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
        const auto foot = center + outward * LadderDistance;
        const auto distance = Distance(equipment.pose.position, foot);
        if (distance < nearest) {
            nearest = distance;
            best = Operation{id, {foot, std::atan2(-outward.y, -outward.x)}};
        }
    }
    return best;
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
    Vec3 goal = regiment.pose.position + ahead * 3.2f;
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
    const auto top = equipment.pose.position + forward * LadderDistance + Vec3{0.f, 0.f, fort.walk_height};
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
} // namespace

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
            std::ranges::any_of(regiment.units, [&](UnitId id) {
                const auto *unit = FindUnit(w, id);
                return unit && unit->platform == BattlePlatform::None && unit->troop != UnitTroop::Mounted;
            }) && (!lead || regiment.pose.position.x > lead->pose.position.x))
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
            equipment.phase > SiegeEquipmentPhase::Striking ||
            equipment.siege_segment > w.scenario.siege_segments.size() ||
            equipment.phase_started > w.tick)
            return false;
        const bool active = equipment.phase == SiegeEquipmentPhase::Carrying ||
            equipment.phase == SiegeEquipmentPhase::Raising || equipment.phase == SiegeEquipmentPhase::Striking ||
            (equipment.phase == SiegeEquipmentPhase::Emplaced && equipment.kind == SiegeEquipmentKind::Ladder);
        const auto *regiment = FindRegiment(w, equipment.crew_regiment);
        if (active && (!regiment || regiment->team == w.scenario.fortress->defending_team))
            return false;
        if (!active && equipment.crew_regiment)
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

bool CanClaimFortressEquipment(const World &w, const Command &command) {
    const auto *equipment = Device(w, command.siege_segment);
    if (!equipment || equipment->phase != SiegeEquipmentPhase::Parked || !Authorized(w, command, *equipment))
        return false;
    return bool(FindCrew(w, *FindRegiment(w, command.regiment), *equipment).front());
}

bool CanOperateFortressEquipment(const World &w, const Command &command) {
    const auto *equipment = Device(w, command.siege_segment);
    return equipment && equipment->crew_regiment == command.regiment && Authorized(w, command, *equipment) &&
        CrewAtStations(w, *equipment) && FindOperation(w, *equipment).has_value();
}

Status HandleFortressEquipmentCommand(World &w, const Command &command) {
    if (command.kind == CommandKind::ClaimSiegeEquipment && CanClaimFortressEquipment(w, command)) {
        auto &equipment = w.siege_equipment[command.siege_segment - 1];
        equipment.crew_regiment = command.regiment;
        equipment.crew = FindCrew(w, *FindRegiment(w, command.regiment), equipment);
        equipment.phase = SiegeEquipmentPhase::Carrying;
        equipment.phase_started = w.tick;
        return Status::Ok;
    }
    if (command.kind == CommandKind::OperateSiegeEquipment && CanOperateFortressEquipment(w, command)) {
        auto &equipment = w.siege_equipment[command.siege_segment - 1];
        const auto operation = FindOperation(w, equipment);
        equipment.pose = operation->pose;
        equipment.siege_segment = operation->segment;
        equipment.phase = equipment.kind == SiegeEquipmentKind::Ladder
            ? SiegeEquipmentPhase::Raising : SiegeEquipmentPhase::Striking;
        equipment.phase_started = w.tick;
        equipment.impact_tick = equipment.kind == SiegeEquipmentKind::Ram ? w.tick + SiegeRamImpactTicks : 0;
        return Status::Ok;
    }
    return Status::Conflict;
}

void AdvanceFortressEquipment(World &w) {
    for (auto &equipment : w.siege_equipment) {
        if (equipment.phase == SiegeEquipmentPhase::Parked)
            continue;
        if (equipment.phase == SiegeEquipmentPhase::Emplaced) {
            if (equipment.kind == SiegeEquipmentKind::Ladder)
                AdvanceLadderAssault(w, equipment);
            continue;
        }
        const auto *regiment = FindRegiment(w, equipment.crew_regiment);
        const bool crew_lost = std::ranges::any_of(std::span(equipment.crew).first(CrewSize(equipment.kind)),
            [&](UnitId member) {
                const auto *soldier = FindUnit(w, member);
                return !soldier || !soldier->alive || soldier->control != ControlMode::FormationControlled;
            });
        if (!regiment || regiment->panic || crew_lost) {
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
        const auto top = foot + Forward(equipment.pose.yaw) * LadderDistance +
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