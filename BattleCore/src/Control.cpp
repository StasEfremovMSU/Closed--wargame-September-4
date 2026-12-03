#include "battle/Control.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Formation.h"
#include "battle/Navigation.h"
#include "battle/command/Services.h"
#include <limits>
namespace battle {
namespace {
constexpr Tick JumpDurationTicks = 12;
constexpr float JumpHeightM = .78f;
constexpr Tick ParryWindowTicks = 6;
constexpr Tick ParryCooldownTicks = 13;
constexpr float DefaultSignalRangeM = 18.f;
constexpr float SignalStaffDistanceM = 4.f;

const OfficerSpec *CommandingOfficer(const World &w, UnitId unit) {
    const auto record = std::ranges::find(w.officers, unit, &OfficerSpec::unit);
    return record != w.officers.end() && (record->role == 1 || record->role == 2) ? &*record : nullptr;
}

float GroundDistanceSquared(Vec3 a, Vec3 b) {
    const auto delta = a - b;
    return delta.x * delta.x + delta.y * delta.y;
}

bool OnFortressDeck(const World &w, const UnitState &unit) {
    if (!w.scenario.fortress)
        return false;
    const auto &fortress = *w.scenario.fortress;
    const float z = unit.jump_started_tick ? unit.jump_base_z : unit.pose.position.z;
    return std::abs(z - fortress.ladder_tops.front().z) <= .05f;
}

bool FortressDeckContains(const World &w, Vec3 point) {
    const auto &fortress = *w.scenario.fortress;
    if (!w.siege_segments.empty()) {
        const auto gatehouse = MarchFortressGatehouse(fortress);
        if (point.x >= gatehouse.min_x && point.x <= gatehouse.max_x &&
            point.y >= gatehouse.min_y && point.y <= gatehouse.max_y)
            return false;
    }
    const auto segment = SiegeSegmentAt(w, point);
    if (segment && w.scenario.siege_segments[segment - 1].kind == SiegeSegmentKind::Wall &&
        !SiegeSegmentIntact(w, segment))
        return false;
    const auto local = point - fortress.center;
    const float x = std::abs(local.x) - fortress.half_width;
    const float y = std::abs(local.y) - fortress.half_height;
    const float walk_half_width = std::max(.15f, fortress.wall_half_thickness - .28f);
    return x <= walk_half_width && y <= walk_half_width &&
        (x >= -walk_half_width || y >= -walk_half_width);
}

void FindLocalSignalStaff(const World &w, const UnitState &sender, LocalSignalAssessment &signal) {
    float nearest_standard = SignalStaffDistanceM * SignalStaffDistanceM;
    float nearest_music = nearest_standard;
    const auto team = UnitTeam(w, sender);
    const auto consider = [&](const OfficerSpec &record, uint32_t role) {
        if (record.role != role)
            return;
        const auto *unit = FindUnit(w, record.unit);
        if (!unit || !unit->alive || UnitTeam(w, *unit) != team)
            return;
        const auto offset = sender.pose.position - unit->pose.position;
        const auto distance = w.scenario.fortress ? Dot(offset, offset) :
            GroundDistanceSquared(sender.pose.position, unit->pose.position);
        auto &nearest = role == 3 ? nearest_standard : nearest_music;
        auto &staff = role == 3 ? signal.standard_bearer : signal.musician;
        if (distance < nearest || (distance == nearest && (!staff || unit->id < staff))) {
            nearest = distance;
            staff = unit->id;
        }
    };
    if (!w.command_state) {
        for (const auto &record : w.officers)
            if (record.role == 3 || record.role == 4)
                consider(record, record.role);
        return;
    }
    for (const auto &staff : w.command_state->hierarchy.support) {
        const bool standard = staff.duty == command::SupportDuty::StandardBearer;
        if (!standard && staff.duty != command::SupportDuty::Musician)
            continue;
        const auto record = std::ranges::lower_bound(w.officers, staff.officer, {}, &OfficerSpec::id);
        if (record != w.officers.end() && record->id == staff.officer)
            consider(*record, standard ? 3 : 4);
    }
}

void ClearJump(UnitState &u) {
    if (u.jump_started_tick)
        u.pose.position.z = u.jump_base_z;
    u.jump_started_tick = 0;
    u.jump_base_z = 0.f;
}

void EndParry(UnitState &u) {
    u.parry_until = 0;
    u.parry_yaw = 0.f;
}

void Changed(World &w, UnitId id, std::string reason) {
    auto *u = FindUnit(w, id);
    w.events.push_back({{w.next_event_id++},
                        w.tick,
                        EventKind::ControlChanged,
                        {},
                        id,
                        u ? u->regiment : RegimentId{},
                        0,
                        std::move(reason)});
}
void ClearFollowRoute(RegimentState &r) {
    r.route.clear();
    r.waypoint = 0;
    r.retreat_waypoint.reset();
}

void StopFollowing(World &w, RegimentState &r) {
    if (r.follow_replan_tick)
        ClearFollowRoute(r);
    if (r.follow_position == RegimentFollowPosition::RearRank) {
        if (auto *officer = FindUnit(w, r.following_officer)) {
            officer->rear_rank_march = false;
            officer->desired_velocity = {};
        }
    }
    r.following_officer = {};
    r.follow_position = RegimentFollowPosition::BehindOfficer;
    r.follow_replan_tick = 0;
    r.decision_tick = 0;
    r.decision_until = 0;
}
} // namespace

bool CanCommandRegiment(const World &w, UnitId unit, RegimentId regiment) {
    const auto *u = FindUnit(w, unit);
    const auto *r = FindRegiment(w, regiment);
    if (!u || !u->alive || !r || UnitTeam(w, *u) != r->team)
        return false;
    const auto *officer = CommandingOfficer(w, unit);
    if (!officer)
        return false;
    if (u->regiment == regiment)
        return true;
    if (!w.command_state)
        return false;

    const auto &nodes = w.command_state->hierarchy.nodes;
    const auto leaf = std::ranges::find(nodes, regiment, &command::CommandNode::regiment);
    auto *node = leaf != nodes.end() ? &*leaf : nullptr;
    for (size_t i = 0; node && i < nodes.size(); ++i) {
        if (node->commander == officer->id)
            return true;
        node = node->parent ? command::FindNode(w.command_state->hierarchy, node->parent) : nullptr;
    }
    return false;
}

bool CanTemporarilyCommandRegiment(const World &w, UnitId unit, RegimentId regiment) {
    const auto *sender = FindUnit(w, unit);
    const auto *target = FindRegiment(w, regiment);
    if (!sender || !sender->alive || !target || target->units.empty() ||
        UnitTeam(w, *sender) != target->team || !CommandingOfficer(w, unit) ||
        CanCommandRegiment(w, unit, regiment))
        return false;
    // Treat a living regimental successor as present even before the hierarchy
    // installs them at the next command update.
    return std::ranges::none_of(w.officers, [&](const OfficerSpec &record) {
        if (record.role != 1 && record.role != 2)
            return false;
        const auto *resident = FindUnit(w, record.unit);
        return resident && resident->alive && resident->regiment == regiment;
    });
}

LocalSignalAssessment AssessLocalSignal(const World &w, UnitId unit, RegimentId regiment) {
    LocalSignalAssessment signal;
    const auto *sender = FindUnit(w, unit);
    const auto *officer = CommandingOfficer(w, unit);
    if (!sender || !sender->alive || w.controlled != unit ||
        sender->control != ControlMode::PlayerControlled || !officer)
        return signal;
    const auto *target = FindRegiment(w, regiment);
    if (!target || target->units.empty()) {
        signal.status = LocalSignalStatus::NoRegiment;
        return signal;
    }
    if (UnitTeam(w, *sender) != target->team) {
        signal.status = LocalSignalStatus::EnemyRegiment;
        return signal;
    }

    const bool assigned = CanCommandRegiment(w, unit, regiment);
    signal.temporary_command = !assigned && CanTemporarilyCommandRegiment(w, unit, regiment);
    if (!assigned && !signal.temporary_command) {
        signal.status = LocalSignalStatus::OutsideCommand;
        return signal;
    }
    signal.base_range_m = officer->lead_dist > 0.f ? officer->lead_dist : DefaultSignalRangeM;
    FindLocalSignalStaff(w, *sender, signal);
    signal.range_m = signal.base_range_m *
        (1.f + (signal.standard_bearer ? .25f : 0.f) + (signal.musician ? .50f : 0.f));

    // The officer's signal crew can travel beside them while the regiment
    // stays behind. They extend the signal toward the ranks as transmitters.
    std::vector<UnitId> signal_staff;
    for (const auto &record : w.officers) {
        if (record.role != 3 && record.role != 4)
            continue;
        const auto *staff = FindUnit(w, record.unit);
        if (staff && staff->regiment == regiment)
            signal_staff.push_back(staff->id);
    }
    float nearest = std::numeric_limits<float>::infinity();
    for (const auto id : target->units) {
        if (id == unit || std::ranges::find(signal_staff, id) != signal_staff.end())
            continue;
        const auto *receiver = FindUnit(w, id);
        if (!receiver || !receiver->alive)
            continue;
        ++signal.sampled_units;
        const auto offset = sender->pose.position - receiver->pose.position;
        const float distance = target->wall_detachment ? Dot(offset, offset) :
            GroundDistanceSquared(sender->pose.position, receiver->pose.position);
        if (distance < nearest || (distance == nearest && (!signal.receiver || id < signal.receiver))) {
            nearest = distance;
            signal.receiver = id;
        }
    }
    if (!signal.receiver) {
        signal.status = LocalSignalStatus::NoRegiment;
        return signal;
    }
    signal.distance_m = std::sqrt(nearest);
    signal.status = signal.distance_m <= signal.range_m ? LocalSignalStatus::Ready : LocalSignalStatus::OutOfRange;
    return signal;
}

std::string_view LocalSignalRejectionReason(LocalSignalStatus status) {
    switch (status) {
    case LocalSignalStatus::NoOfficer: return "local signal: no controlled officer";
    case LocalSignalStatus::NoRegiment: return "local signal: no receiving soldiers";
    case LocalSignalStatus::EnemyRegiment: return "local signal: enemy regiment";
    case LocalSignalStatus::OutsideCommand: return "local signal: outside officer's command";
    case LocalSignalStatus::OutOfRange: return "local signal: out of range";
    case LocalSignalStatus::Ready: return {};
    }
    return {};
}

bool CanContinueRegimentFollow(const World &w, UnitId officer, RegimentId regiment) {
    return CanCommandRegiment(w, officer, regiment) ||
        (w.scenario.rules.local_player_signals && CanTemporarilyCommandRegiment(w, officer, regiment));
}

void ClearRegimentFollowing(World &w, UnitId officer) {
    if (!officer)
        return;
    for (auto &r : w.regiments)
        if (r.following_officer == officer)
            StopFollowing(w, r);
}

Pose RearRankCommandPost(const RegimentState &r) {
    const float inset = std::max(.25f, r.formation.body_radius_m) + .30f;
    return {r.pose.position - Forward(r.pose.yaw) * (Footprint(r).depth_m * .5f + inset), r.pose.yaw};
}

namespace {
bool RearRankReady(const World &w, const RegimentState &r) {
    if (!r.following_officer || r.follow_position != RegimentFollowPosition::RearRank ||
        r.following_officer != w.controlled || r.panic || r.melee_engaged || IsDeploying(w, r))
        return false;
    const auto *officer = FindUnit(w, r.following_officer);
    return officer && officer->alive &&
        GroundDistanceSquared(officer->pose.position, RearRankCommandPost(r).position) < .36f * .36f;
}

void UpdateRearRankRoute(World &w, RegimentState &r, const UnitState &officer,
                         const NavigationService &nav) {
    constexpr Tick Interval = 5;
    const bool ready = RearRankReady(w, r);
    const bool advancing = ready && officer.rear_rank_march && Length(officer.desired_velocity) > .01f;
    const float facing = advancing ? std::atan2(officer.desired_velocity.y, officer.desired_velocity.x)
                                   : officer.pose.yaw;
    if (ready && !advancing &&
        std::abs(std::remainder(facing - r.pose.yaw, 2 * Pi)) < .002f) {
        ClearFollowRoute(r);
        r.follow_replan_tick = w.tick ? w.tick : 1;
        return;
    }
    const auto forward = Forward(facing);
    const auto post = RearRankCommandPost(r);
    const auto point = ready ? r.pose.position + forward * (advancing ? 3.f : 0.f)
                             : officer.pose.position + forward * Length(r.pose.position - post.position);
    const Pose goal{{point.x, point.y, r.pose.position.z}, facing};
    const bool route_remaining = r.waypoint < r.route.size();
    // A released key takes precedence over a previously planned forward route.
    const bool route_advancing = route_remaining &&
        GroundDistanceSquared(r.route.back().position, r.pose.position) > .01f;
    const bool braking = ready && !advancing && route_advancing;
    if (!braking && w.tick < r.follow_replan_tick)
        return;
    r.follow_replan_tick = std::min(w.tick, std::numeric_limits<Tick>::max() - Interval) + Interval;
    auto route = FindFormationRoute(nav, w, r, goal, true);
    if (advancing) {
        // Grid navigation rejects an obstructed endpoint even when part of the
        // straight advance is still clear. Try shorter goals along that bearing.
        for (float reach = 1.5f; route.status != Status::Ok && reach >= .1875f; reach *= .5f)
            route = FindFormationRoute(nav, w, r, {r.pose.position + forward * reach, facing}, true);
    }
    r.route = route.status == Status::Ok ? std::move(route.waypoints) : std::vector<Pose>{};
    r.waypoint = 0;
}
} // namespace

bool IsRearRankMarching(const World &w, const RegimentState &r) {
    const auto *officer = FindUnit(w, r.following_officer);
    return officer && officer->rear_rank_march && Length(officer->desired_velocity) > .01f &&
           RearRankReady(w, r);
}

const RegimentState *ReadyRearRankRegiment(const World &w) {
    const auto regiment = std::ranges::find_if(w.regiments, [&](const auto &r) { return RearRankReady(w, r); });
    return regiment != w.regiments.end() ? &*regiment : nullptr;
}

bool UpdateRegimentFollowing(World &w, RegimentState &r, const NavigationService &nav) {
    if (!r.following_officer)
        return false;
    const auto *leader = FindUnit(w, r.following_officer);
    if (r.units.empty() || w.controlled != r.following_officer || !leader ||
        leader->control != ControlMode::PlayerControlled ||
        !CanContinueRegimentFollow(w, r.following_officer, r.id)) {
        StopFollowing(w, r);
        return false;
    }

    if (r.panic || IsDeploying(w, r)) {
        if (r.follow_replan_tick) {
            ClearFollowRoute(r);
            r.follow_replan_tick = 0;
            r.decision_tick = 0;
            r.decision_until = 0;
        }
        return false;
    }

    if (!r.follow_replan_tick || r.melee_engaged)
        ClearFollowRoute(r);
    r.ai_action = OrderType::Hold;
    r.ai_target = {};
    if (r.melee_engaged) {
        r.follow_replan_tick = 0;
        return true;
    }
    if (r.follow_position == RegimentFollowPosition::RearRank) {
        UpdateRearRankRoute(w, r, *leader, nav);
        return true;
    }
    if (w.tick < r.follow_replan_tick)
        return true;

    const float distance = std::max(2.f, Footprint(r).depth_m * .5f + r.formation.spacing_m);
    Pose goal{leader->pose.position - Forward(leader->pose.yaw) * distance, leader->pose.yaw};
    goal.position.z = r.pose.position.z;
    const auto yaw_error = [](Pose a, Pose b) {
        return std::abs(std::remainder(a.yaw - b.yaw, 2 * Pi));
    };
    constexpr Tick ReplanInterval = 10;
    r.follow_replan_tick = std::min(w.tick, std::numeric_limits<Tick>::max() - ReplanInterval) +
                           ReplanInterval;
    const bool in_transit = r.waypoint < r.route.size();
    if (!in_transit && Distance(r.pose.position, goal.position) < .35f &&
        yaw_error(r.pose, goal) < .08f)
        return true;
    if (in_transit && Distance(r.route.back().position, goal.position) < .75f &&
        yaw_error(r.route.back(), goal) < .12f &&
        FormationRouteSegmentClear(w, r, r.route[r.waypoint]))
        return true;

    auto next = FindFormationRoute(nav, w, r, goal);
    r.route = next.status == Status::Ok ? std::move(next.waypoints) : std::vector<Pose>{};
    r.waypoint = 0;
    return true;
}

void ClearPersonalActions(UnitState &u) {
    ClearJump(u);
    EndParry(u);
    u.parry_ready_tick = 0;
}

Status ReleaseControl(World &w, UnitId id) {
    auto *u = FindUnit(w, id);
    if (!u || !u->alive)
        return Status::NotFound;
    if (w.controlled != id)
        return Status::Conflict;
    ClearJump(*u);
    EndParry(*u);
    u->control = u->regiment ? ControlMode::Returning : ControlMode::FormationControlled;
    if (!u->regiment)
        u->slot = u->pose;
    u->desired_velocity = {};
    u->rear_rank_march = false;
    u->attack_target = {};
    ClearRegimentFollowing(w, id);
    w.controlled = {};
    Changed(w, id, u->regiment ? "returning to formation" : "returned to group command");
    return Status::Ok;
}
Status AcquireControl(World &w, UnitId id) {
    auto *u = FindUnit(w, id);
    if (!u || !u->alive)
        return Status::NotFound;
    if (const auto *regiment = FindRegiment(w, u->regiment); regiment && regiment->wall_detachment)
        return Status::Conflict;
    if (w.controlled == id)
        return Status::Ok;
    if (w.controlled)
        ReleaseControl(w, w.controlled);
    u->control = ControlMode::PlayerControlled;
    u->desired_velocity = {};
    u->rear_rank_march = false;
    u->attack_target = {};
    w.controlled = id;
    Changed(w, id, "player acquired control");
    return Status::Ok;
}
Status SetExternalPose(World &w, UnitId id, Pose pose, Tick tick) {
    if (tick != w.tick || !Finite(pose))
        return Status::InvalidInput;
    auto *u = FindUnit(w, id);
    if (!u || !u->alive)
        return Status::NotFound;
    if (w.controlled != id || u->control != ControlMode::PlayerControlled)
        return Status::Conflict;
    if (u->platform == BattlePlatform::Ballista && pose.position != u->pose.position)
        return Status::Conflict;
    ClearJump(*u);
    EndParry(*u);
    u->pose = pose;
    u->desired_velocity = {};
    u->rear_rank_march = false;
    return Status::Ok;
}
bool CanStandOnFortressDeck(const World &w, Vec3 point) {
    return w.scenario.fortress && FortressDeckContains(w, point);
}

std::optional<Vec3> FortressLadderDestination(const World &w, UnitId id, bool ascend) {
    const auto *officer = FindUnit(w, id);
    if (!w.scenario.fortress || !officer || !officer->alive || w.controlled != id ||
        officer->control != ControlMode::PlayerControlled || officer->troop == UnitTroop::Mounted ||
        officer->platform != BattlePlatform::None ||
        officer->jump_started_tick || !CommandingOfficer(w, id) ||
        OnFortressDeck(w, *officer) == ascend)
        return {};
    const auto &fortress = *w.scenario.fortress;
    if (UnitTeam(w, *officer) != fortress.defending_team)
        return IsSiegeAttacker(w, UnitTeam(w, *officer))
            ? ExternalFortressLadderDestination(w, officer->pose.position, ascend) : std::nullopt;
    const auto &entries = ascend ? fortress.ladder_feet : fortress.ladder_tops;
    const auto &exits = ascend ? fortress.ladder_tops : fortress.ladder_feet;
    float nearest = 1.45f * 1.45f;
    std::optional<Vec3> destination;
    for (size_t i = 0; i < entries.size(); ++i) {
        if (!FortressDeckContains(w, fortress.ladder_tops[i]))
            continue;
        const auto offset = officer->pose.position - entries[i];
        const auto distance = Dot(offset, offset);
        if (distance < nearest) {
            nearest = distance;
            destination = exits[i];
        }
    }
    return destination;
}

Status ApplyControlCommand(World &w, const Command &c) {
    if (c.kind == CommandKind::AcquireControl)
        return AcquireControl(w, c.unit);
    if (c.kind == CommandKind::ReleaseControl)
        return ReleaseControl(w, c.unit);
    if (c.kind == CommandKind::ExternalPoseSample)
        return SetExternalPose(w, c.unit, c.pose, c.sample_tick);
    auto *u = FindUnit(w, c.unit);
    if (!u || !u->alive)
        return Status::NotFound;
    if (w.controlled != c.unit || u->control != ControlMode::PlayerControlled)
        return Status::Conflict;
    if (c.kind == CommandKind::UseFortressLadder) {
        const bool ascend = !OnFortressDeck(w, *u);
        const auto destination = FortressLadderDestination(w, u->id, ascend);
        if (!destination || *destination != c.pose.position)
            return Status::Conflict;
        ClearRegimentFollowing(w, u->id);
        u->desired_velocity = {};
        u->attack_target = {};
        u->rear_rank_march = false;
        u->pose.position = *destination;
        w.events.push_back({{w.next_event_id++}, w.tick, EventKind::OrderChanged,
            u->id, {}, {}, 0.f, std::string(ascend ? FortressLadderAscended : FortressLadderDescended)});
        return Status::Ok;
    }
    if (c.kind == CommandKind::FaceControlledUnit) {
        if (!std::isfinite(c.pose.yaw))
            return Status::InvalidInput;
        u->pose.yaw = std::remainder(c.pose.yaw, 2 * Pi);
        u->desired_velocity = {};
        u->rear_rank_march = false;
        return Status::Ok;
    }
    if (c.kind == CommandKind::SetRegimentFollowing) {
        if (c.follow_position > RegimentFollowPosition::RearRank)
            return Status::InvalidInput;
        auto *r = FindRegiment(w, c.regiment);
        if (!r || r->units.empty())
            return Status::NotFound;
        if (r->wall_detachment)
            return Status::Conflict;
        if (r->following_officer == c.unit && w.scenario.rules.local_player_signals &&
            (!c.follow_enabled || r->follow_position == c.follow_position)) {
            if (!c.follow_enabled)
                StopFollowing(w, *r);
            return Status::Ok;
        }
        const bool authorized = w.scenario.rules.local_player_signals && c.follow_enabled
            ? AssessLocalSignal(w, c.unit, r->id).status == LocalSignalStatus::Ready
            : CanCommandRegiment(w, c.unit, r->id);
        if (!authorized)
            return Status::Conflict;
        if (c.follow_enabled && (r->following_officer != c.unit || r->follow_position != c.follow_position)) {
            ClearRegimentFollowing(w, c.unit);
            r->following_officer = c.unit;
            r->follow_position = c.follow_position;
            if (r->follow_position == RegimentFollowPosition::RearRank) {
                u->rear_rank_march = false;
                u->desired_velocity = {};
            }
        } else if (!c.follow_enabled && r->following_officer == c.unit)
            StopFollowing(w, *r);
        return Status::Ok;
    }
    if (c.kind == CommandKind::JumpControlledUnit) {
        if (u->platform != BattlePlatform::None || u->jump_started_tick ||
            w.tick + 1 < u->parry_until)
            return Status::Conflict;
        u->jump_started_tick = w.tick + 1;
        u->jump_base_z = u->pose.position.z;
        return Status::Ok;
    }
    if (c.kind == CommandKind::ParryControlledUnit) {
        if (!std::isfinite(c.pose.yaw))
            return Status::InvalidInput;
        if (u->platform != BattlePlatform::None || u->jump_started_tick ||
            w.tick < u->parry_ready_tick)
            return Status::Conflict;
        // Impacts carry the result tick. Store the first result tick outside the window.
        u->parry_until = w.tick + 1 + ParryWindowTicks;
        u->parry_ready_tick = w.tick + ParryCooldownTicks;
        u->parry_yaw = std::remainder(c.pose.yaw, 2 * Pi);
        return Status::Ok;
    }
    if (c.kind == CommandKind::MoveControlledUnit) {
        auto velocity = c.velocity;
        if (w.scenario.fortress)
            velocity.z = 0.f;
        const float speed = Length(velocity);
        u->desired_velocity = speed > u->speed ? velocity * (u->speed / speed) : velocity;
        u->rear_rank_march = c.rear_rank_march && Length(u->desired_velocity) > .01f &&
            std::ranges::any_of(w.regiments, [&](const auto &r) {
            return r.following_officer == u->id && r.follow_position == RegimentFollowPosition::RearRank;
        });
        return Status::Ok;
    }
    if (c.kind == CommandKind::AttackControlledUnit) {
        if (!c.target) {
            u->attack_target = {};
            return Status::Ok;
        }
        auto *t = FindUnit(w, c.target);
        if (!t || !t->alive ||
            UnitTeam(w, *t) == UnitTeam(w, *u))
            return Status::NotFound;
        u->attack_target = c.target;
        return Status::Ok;
    }
    return Status::InvalidInput;
}
void AdvanceControlled(World &w, float dt, const RegimentState *rear_rank) {
    auto *u = FindUnit(w, w.controlled);
    if (!u || !u->alive || u->platform == BattlePlatform::Ballista)
        return;
    Pose next = u->pose;
    Vec3 velocity = u->desired_velocity;
    if (rear_rank) {
        auto offset = RearRankCommandPost(*rear_rank).position - u->pose.position;
        offset.z = 0.f;
        const float gap = Length(offset);
        velocity = gap > .00001f && dt > 0.f ? offset * (std::min(gap / dt, u->speed) / gap) : Vec3{};
    } else if (u->rear_rank_march)
        velocity = {};
    next.position = next.position + velocity * dt;
    const float speed = Length(velocity);
    const float terrain_speed = w.scenario.hill
        ? HillUphillSpeedMultiplier(*w.scenario.hill, u->pose.position, next.position, u->troop, speed)
        : TerrainSpeedMultiplier(u->pose.position, next.position, w.scenario.obstacles, u->troop, speed);
    next.position = u->pose.position + (next.position - u->pose.position) * terrain_speed;
    if (rear_rank ? IsRearRankMarching(w, *rear_rank) : speed > 0.00001f)
        next.yaw = std::atan2(u->desired_velocity.y, u->desired_velocity.x);
    if (u->parry_until && w.tick + 1 >= u->parry_until)
        EndParry(*u);
    if (u->parry_until)
        next.yaw = u->parry_yaw;
    if (u->parry_ready_tick && w.tick + 1 >= u->parry_ready_tick)
        u->parry_ready_tick = 0;

    const auto *regiment = FindRegiment(w, u->regiment);
    float radius = regiment ? regiment->formation.body_radius_m : .3f;
    float fraction = 1;
    if (OnFortressDeck(w, *u)) {
        if (!FortressDeckContains(w, next.position)) {
            const Vec3 x_only{next.position.x, u->pose.position.y, next.position.z};
            const Vec3 y_only{u->pose.position.x, next.position.y, next.position.z};
            next.position = FortressDeckContains(w, x_only) ? x_only :
                FortressDeckContains(w, y_only) ? y_only : u->pose.position;
        }
    } else {
        for (const auto &box : w.scenario.obstacles) {
            if (!TerrainBlocksMovement(box))
                continue;
            const Pose p{{(box.min_x + box.max_x) * .5f, (box.min_y + box.max_y) * .5f, u->pose.position.z},
                         0};
            fraction = std::min(fraction, SweepLimit(u->pose, next, {radius * 2, radius * 2}, p,
                                                     {box.max_y - box.min_y, box.max_x - box.min_x}));
        }
    }
    u->pose.position = u->pose.position + (next.position - u->pose.position) * fraction;
    u->pose.yaw = next.yaw;
    if (u->jump_started_tick) {
        const Tick elapsed = w.tick + 2 - u->jump_started_tick;
        if (elapsed >= JumpDurationTicks)
            ClearJump(*u);
        else {
            const float phase = float(elapsed) / float(JumpDurationTicks);
            u->pose.position.z = u->jump_base_z + 4.f * JumpHeightM * phase * (1.f - phase);
        }
    }
}
} // namespace battle
