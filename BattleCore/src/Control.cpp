#include "Heroism.h"
#include "battle/Control.h"
#include "battle/DragonOrders.h"
#include "FieldCombat.h"
#include "Fortress.h"
#include "MagicRules.h"
#include "LocalMelee.h"
#include "OfficerPresence.h"
#include "OfficerOrderRules.h"
#include "RegimentStandardRules.h"
#include "PersonalCombatRules.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Formation.h"
#include "battle/Navigation.h"
#include "battle/MagicCircle.h"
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
    Vec3 point = unit.pose.position;
    if (unit.jump_started_tick)
        point.z = unit.jump_base_z;
    return FortressDeckMeleePath(w, point, point);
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
        const auto *unit = role == 3 ? FriendlyStandardCarrier(w, record.unit) : FindUnit(w, record.unit);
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
    u.personal_combat.perfect_parry_until = 0;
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

void StopFollowing(World &w, RegimentState &r, bool explicit_release = false) {
    r.command_rank_released = explicit_release && r.follow_position != RegimentFollowPosition::BehindOfficer;
    if (r.follow_replan_tick)
        ClearFollowRoute(r);
    if (r.follow_position != RegimentFollowPosition::BehindOfficer) {
        if (r.formation.shape == FormationShape::Rectangle && !r.wall_detachment && !r.fortress_transit)
            r.slots = BuildFormationSlots(r.formation, r.pose, uint32_t(r.slots.size()));
        if (auto *officer = FindUnit(w, r.following_officer)) {
            officer->rear_rank_march = false;
            officer->desired_velocity = {};
            if (officer->regiment == r.id && officer->slot_index < r.slots.size())
                officer->slot = r.slots[officer->slot_index];
        }
    }
    r.following_officer = {};
    r.follow_position = RegimentFollowPosition::BehindOfficer;
    r.follow_replan_tick = 0;
    ResetRegimentDecision(w, r);
}
} // namespace

OfficerPresence GetOfficerPresence(const World &w, RegimentId recipient, bool inspect_position) {
    if (!w.controlled)
        return {};
    const auto *officer = FindUnit(w, w.controlled);
    if (!officer || !officer->alive || officer->control != ControlMode::PlayerControlled ||
        !officer->regiment || (recipient && officer->regiment != recipient) ||
        EffectiveMonsterKind(*officer) != MonsterKind::None || officer->time_skiff)
        return {};
    const auto *record = CommandingOfficer(w, officer->id);
    const auto *regiment = FindRegiment(w, officer->regiment);
    // The active roster contains living members. A single surviving officer
    // has nobody to lead, even if the original formation was much larger.
    if (!record || !regiment || regiment->autonomous_single_figure || regiment->wall_detachment ||
        regiment->requires_undead_leadership || regiment->units.size() < 2 ||
        std::ranges::find(regiment->units, officer->id) == regiment->units.end() ||
        IsTimeSuspended(w, regiment->id, officer->id) ||
        (record->magic_circle && MagicCircleRegimentSchool(w, *regiment) != MagicSchool::None))
        return {};

    const auto size = Footprint(*regiment);
    const auto offset = officer->pose.position - regiment->pose.position;
    const float depth = Dot(offset, Forward(regiment->pose.yaw));
    const float lateral = std::abs(Dot(offset, Right(regiment->pose.yaw)));
    const float half_depth = .5f * size.depth_m, half_width = .5f * size.width_m;
    const float spacing = regiment->formation.spacing_m;
    const float beyond = Length({std::max(0.f, std::abs(depth) - half_depth),
                                 std::max(0.f, lateral - half_width),
                                 std::max(0.f, std::abs(offset.z) - spacing)});
    const float reach = record->lead_dist > 0.f ? record->lead_dist : DefaultSignalRangeM;
    if (beyond >= reach)
        return {};

    const float first_rank = std::max(0.f, half_depth - regiment->formation.body_radius_m);
    const float normalized_depth = depth / std::max(first_rank, .5f * spacing);
    const float rear = std::clamp(-normalized_depth, 0.f, 1.f);
    const float interior = 1.f - std::min(1.f, std::max(std::abs(normalized_depth), lateral / half_width));
    const float front = 1.f - std::min(1.f, std::abs(depth - first_rank) / spacing);
    const float ahead = std::clamp((depth - half_depth) / spacing, 0.f, 1.f) *
        (1.f - std::min(1.f, lateral / std::max(.5f * spacing, .5f * half_width)));
    using Position = OfficerPresencePosition;
    Position position{};
    if (inspect_position) {
        // Describe the post in formation space, independent of which modifiers apply there.
        if (std::abs(offset.z) > spacing || depth < -half_depth)
            position = Position::Outside;
        else if (lateral > half_width)
            position = Position::Flank;
        else if (depth > half_depth)
            position = Position::Ahead;
        else if (first_rank > 0.f && depth <= -first_rank + .5f * spacing && depth < 0.f)
            position = Position::Rear;
        else if (first_rank > 0.f && depth >= first_rank - .5f * spacing && depth > 0.f)
            position = Position::Front;
        else
            position = Position::Center;
    }
    return {regiment->id, record->id, 1.f - beyond / reach, reach, rear, interior, front, ahead, position};
}

OfficerPresenceDisplay InspectOfficerPresence(const World &w, RegimentId recipient, bool inspect_ranged) {
    const auto presence = recipient ? GetOfficerPresence(w, recipient, true) : OfficerPresence{};
    if (!presence.regiment || presence.strength <= 0.f)
        return {};
    const auto &regiment = *FindRegiment(w, recipient);
    OfficerPresenceDisplay display;
    display.position = presence.position;
    display.influence = presence.strength;
    display.order_response = presence.OrderResponse();
    if (AllowsPresenceMarch(regiment, regiment.ai_action)) {
        display.rank_refill = presence.RankRefill();
        if (!SynchronizedMarch(regiment))
            display.march_speed = presence.MarchSpeed();
    }
    if (w.scenario.rules.regiment_tactics) {
        display.morale_loss = -presence.MoraleSteadiness();
        display.death_morale_loss = -presence.DeathMoraleLoss();
        if (!regiment.panic) {
            display.panic_risk = -presence.PanicResistance();
            display.cohesion_recovery = presence.CohesionRecovery();
        }
        if (AllowsPresenceAssault(regiment))
            display.melee_pressure = presence.MeleePressure();
    }
    if (w.scenario.rules.local_melee && AllowsPresenceMeleeRecovery(w, regiment))
        display.melee_recovery = presence.strength * (float(PresenceExtraRecoveryTicks) / PresenceRecoveryPeriod);
    if (inspect_ranged && HasPresenceShooter(w, regiment))
        display.ranged_accuracy = presence.RangedAccuracy();
    return display;
}

bool CanCommandUnassignedDragon(const World &w, UnitId unit, RegimentId regiment) {
    const auto *r = FindRegiment(w, regiment);
    if (!r || !r->autonomous_single_figure || !r->flight_capable || r->units.size() != 1 || !w.command_state)
        return false;
    const auto *dragon = FindUnit(w, r->units.front());
    const auto *sender = FindUnit(w, unit);
    if (!dragon || !dragon->alive || dragon->control == ControlMode::PlayerControlled ||
        EffectiveMonsterKind(*dragon) != MonsterKind::Dragon ||
        !sender || !sender->alive || UnitTeam(w, *sender) != r->team)
        return false;
    const auto *officer = CommandingOfficer(w, unit);
    if (!officer)
        return false;
    const auto &nodes = w.command_state->hierarchy.nodes;
    const auto army_on_team = [&](const auto &node) {
        return node.level == command::Level::Army && node.team == r->team;
    };
    const auto army = std::ranges::find_if(nodes, army_on_team);
    return army != nodes.end() && army->commander == officer->id &&
           std::ranges::find_if(std::next(army), nodes.end(), army_on_team) == nodes.end() &&
           std::ranges::find(nodes, regiment, &command::CommandNode::regiment) == nodes.end();
}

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
    if (leaf == nodes.end())
        return CanCommandUnassignedDragon(w, unit, regiment);
    auto *node = &*leaf;
    for (size_t i = 0; node && i < nodes.size(); ++i) {
        if (node->commander == officer->id)
            return true;
        node = node->parent ? command::FindNode(w.command_state->hierarchy, node->parent) : nullptr;
    }
    return false;
}

bool IsIndependentMeleeFigure(const World &w, const UnitState &unit) {
    const auto *figure = FindRegiment(w, unit.regiment);
    return figure && figure->autonomous_single_figure && !figure->flight_capable &&
           figure->units.size() == 1 && figure->units.front() == unit.id &&
           unit.alive && !unit.archer && !unit.ranged_attack && !unit.raiseable_skeleton &&
           unit.troop != UnitTroop::Mounted && unit.platform == BattlePlatform::None &&
           std::ranges::none_of(w.officers, [&](const auto &officer) { return officer.unit == unit.id; });
}

namespace {
bool IsInfantryCompanion(const World &w, const RegimentState &figure, const RegimentState &infantry,
                         const UnitState &member) {
    if (infantry.autonomous_single_figure || infantry.wall_detachment || infantry.flight_capable ||
        infantry.panic || infantry.units.empty() || infantry.team != figure.team ||
        infantry.requires_undead_leadership || infantry.fortress_transit ||
        IsDeploying(w, infantry) || std::abs(member.pose.position.z - infantry.pose.position.z) >= .25f)
        return false;
    const auto *lead = FindUnit(w, infantry.units.front());
    return lead && lead->troop != UnitTroop::Mounted && lead->platform == BattlePlatform::None;
}

constexpr float InfantryJoinReachM = 2.2f;
constexpr float InfantryApproachReachM = 1.5f;

float InfantryContactGap(const World &w, const RegimentState &infantry, Vec3 point, float reach) {
    const auto foot = Footprint(infantry);
    const auto offset = point - infantry.pose.position;
    if (std::abs(Dot(offset, Forward(infantry.pose.yaw))) > .5f * foot.depth_m + reach ||
        std::abs(Dot(offset, Right(infantry.pose.yaw))) > .5f * foot.width_m + reach)
        return std::numeric_limits<float>::infinity();
    float best = std::numeric_limits<float>::infinity();
    for (const auto id : infantry.units) {
        const auto *unit = FindUnit(w, id);
        if (!unit || !unit->alive || unit->skirmisher || unit->troop == UnitTroop::Mounted ||
            unit->platform != BattlePlatform::None)
            continue;
        const float gap = Distance(unit->pose.position, point);
        if (gap <= reach && gap < best && UnitTerrainLimit(w, point, unit->pose.position, .02f) >= 1.f)
            best = gap;
    }
    return best;
}

Status QueueInfantryAttachment(World &w, RegimentState &figure, UnitState &member, RegimentId target, bool player) {
    Order order;
    order.type = OrderType::AttachToInfantry;
    order.recipient = figure.id;
    order.target_regiment = target;
    order.point = member.pose.position;
    order.created_tick = order.delivery_tick = w.tick;
    order.priority = player ? PlayerOrderPriority : 0;
    const auto status = SubmitOrder(w, order);
    if (status == Status::Ok) {
        member.desired_velocity = {};
        member.attack_target = {};
    }
    return status;
}
} // namespace

bool CanAttachToInfantry(const World &w, const RegimentState &figure, const RegimentState &infantry) {
    if (!figure.autonomous_single_figure || figure.panic || figure.units.size() != 1 || IsDeploying(w, figure))
        return false;
    const auto *member = FindUnit(w, figure.units.front());
    return member && !member->jump_started_tick && IsIndependentMeleeFigure(w, *member) &&
           IsInfantryCompanion(w, figure, infantry, *member);
}

RegimentId NearbyInfantryRegiment(const World &w, const UnitState &member) {
    const auto *figure = FindRegiment(w, member.regiment);
    if (!figure || member.jump_started_tick || figure->panic || IsDeploying(w, *figure) ||
        !IsIndependentMeleeFigure(w, member))
        return {};
    float best = std::numeric_limits<float>::infinity();
    RegimentId target;
    for (const auto &infantry : w.regiments) {
        if (!IsInfantryCompanion(w, *figure, infantry, member))
            continue;
        const float gap = InfantryContactGap(w, infantry, member.pose.position, InfantryJoinReachM);
        if (gap < best) {
            best = gap;
            target = infantry.id;
        }
    }
    return target;
}

void DetachFromInfantry(RegimentState &figure) {
    if (!AttachedInfantry(figure))
        return;
    figure.order->status = OrderStatus::Cancelled;
    figure.route.clear();
    figure.waypoint = 0;
    figure.march_lane.reset();
    figure.ai_action = OrderType::Hold;
    figure.decision_tick = figure.decision_until = 0;
}

void UpdateInfantryAttachment(World &w, RegimentState &figure, UnitState &member, Vec3 previous) {
    if (member.control == ControlMode::PlayerControlled || previous == member.pose.position)
        return;
    const auto *infantry = FindRegiment(w, NearbyInfantryRegiment(w, member));
    if (!infantry || !std::isfinite(InfantryContactGap(w, *infantry, member.pose.position, InfantryApproachReachM)) ||
        std::isfinite(InfantryContactGap(w, *infantry, previous, InfantryApproachReachM)))
        return;
    QueueInfantryAttachment(w, figure, member, infantry->id, false);
}

bool CanTemporarilyCommandRegiment(const World &w, UnitId unit, RegimentId regiment) {
    const auto *sender = FindUnit(w, unit);
    const auto *target = FindRegiment(w, regiment);
    if (!sender || !sender->alive || !target || target->units.empty() || target->disallow_temporary_command ||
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
    for (auto &r : w.regiments) {
        if (officer == w.controlled)
            r.command_rank_released = false;
        if (r.following_officer == officer) {
            const auto *leader = FindUnit(w, officer);
            if (!r.panic && !r.units.empty() && (!leader || !leader->alive ||
                    leader->control != ControlMode::PlayerControlled))
                FinishPersonalFollow(w, r);
            StopFollowing(w, r);
        }
    }
}

Pose RearRankCommandPost(const RegimentState &r) {
    return RankCommandPost(r, RegimentFollowPosition::RearRank);
}

bool CanEnterFrontRank(const World &w, const RegimentState &r, const UnitState &officer) {
    if (r.formation.shape != FormationShape::Rectangle || r.flight_capable || r.loose_skirmish ||
        r.wall_detachment || r.fortress_transit || r.autonomous_single_figure || r.panic || r.melee_engaged || IsDeploying(w, r) ||
        r.units.empty() || officer.platform != BattlePlatform::None)
        return false;
    const auto &lead = *FindUnit(w, r.units.front());
    if (lead.platform != BattlePlatform::None || lead.troop == UnitTroop::Mounted)
        return false;
    const auto size = Footprint(r.formation, uint32_t(r.slots.size()));
    const auto front = r.pose.position + Forward(r.pose.yaw) * (size.depth_m * .5f - r.formation.body_radius_m);
    const auto delta = officer.pose.position - front;
    const float reach = std::max(.55f, .8f * r.formation.spacing_m);
    return std::abs(Dot(delta, Forward(r.pose.yaw))) <= reach &&
           std::abs(Dot(delta, Right(r.pose.yaw))) <= .5f * Footprint(r).width_m + reach &&
           std::abs(delta.z) < 1.f;
}

namespace {
bool CommandRankReady(const World &w, const RegimentState &r) {
    if (!r.following_officer || r.follow_position == RegimentFollowPosition::BehindOfficer ||
        r.following_officer != w.controlled || r.panic || r.melee_engaged || IsDeploying(w, r))
        return false;
    const auto *officer = FindUnit(w, r.following_officer);
    return officer && officer->alive &&
        GroundDistanceSquared(officer->pose.position, RankCommandPost(r, r.follow_position).position) < .36f * .36f;
}

void UpdateCommandRankRoute(World &w, RegimentState &r, const UnitState &officer,
                         const NavigationService &nav) {
    constexpr Tick Interval = 5;
    const bool ready = CommandRankReady(w, r);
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
    const auto post = RankCommandPost(r, r.follow_position);
    const auto point = ready ? r.pose.position + forward * (advancing ? 3.f : 0.f)
                             : officer.pose.position - forward * Dot(post.position - r.pose.position, Forward(r.pose.yaw))
                                   - Right(facing) * Dot(post.position - r.pose.position, Right(r.pose.yaw));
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
    return r.follow_position == RegimentFollowPosition::RearRank && officer && officer->rear_rank_march &&
           Length(officer->desired_velocity) > .01f && CommandRankReady(w, r);
}

const RegimentState *ReadyCommandRankRegiment(const World &w) {
    const auto regiment = std::ranges::find_if(w.regiments, [&](const auto &r) { return CommandRankReady(w, r); });
    return regiment != w.regiments.end() ? &*regiment : nullptr;
}

const RegimentState *ReadyRearRankRegiment(const World &w) {
    const auto *r = ReadyCommandRankRegiment(w);
    return r && r->follow_position == RegimentFollowPosition::RearRank ? r : nullptr;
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
            ResetRegimentDecision(w, r);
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
    if (r.follow_position != RegimentFollowPosition::BehindOfficer) {
        UpdateCommandRankRoute(w, r, *leader, nav);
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
    u.personal_combat = {};
}

RegimentId ControlledMagicCircleRegiment(const World &w) {
    const auto *leader = FindUnit(w, w.controlled);
    if (!leader || !leader->alive || leader->control != ControlMode::PlayerControlled)
        return {};
    const auto *r = FindRegiment(w, leader->regiment);
    return r && IsIntactMagicCircleRegiment(w, *r) ? r->id : RegimentId{};
}

Status ReleaseControl(World &w, UnitId id) {
    auto *u = FindUnit(w, id);
    if (!u || !u->alive)
        return Status::NotFound;
    if (w.controlled != id)
        return Status::Conflict;
    InterruptPersonalCombat(w, *u);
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
    if (w.scenario.rules.hero_era != HeroEra::None)
        for (auto &r : w.regiments) {
            if (r.hero.holder == id || r.officer_order.issuer == id)
                InterruptHeroHold(r);
            if (r.hero.volley_leader == id) {
                r.hero.volley_leader = {};
                r.hero.volley_until = 0;
            }
        }
    UpdateOfficerOrders(w);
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
    if (!u->regiment) {
        for (const auto member : MagicCircleRoster(w, id)) {
            auto *mage = FindUnit(w, member);
            mage->slot = mage->pose;
        }
    }
    Changed(w, id, "player acquired control");
    return Status::Ok;
}

namespace {
void TakeOverInfantryFollower(World &w, const UnitState &unit) {
    auto *figure = FindRegiment(w, unit.regiment);
    if (!figure || !figure->autonomous_single_figure || figure->flight_capable)
        return;
    DetachFromInfantry(*figure);
    std::erase_if(w.pending_orders, [&](const Order &order) {
        return order.recipient == figure->id && order.type == OrderType::AttachToInfantry;
    });
}
} // namespace

Status SetExternalPose(World &w, UnitId id, Pose pose, Tick tick) {
    if (tick != w.tick || !Finite(pose))
        return Status::InvalidInput;
    auto *u = FindUnit(w, id);
    if (!u || !u->alive)
        return Status::NotFound;
    if (w.controlled != id || u->control != ControlMode::PlayerControlled)
        return Status::Conflict;
    if ((u->platform == BattlePlatform::Ballista || u->time_skiff) && pose.position != u->pose.position)
        return Status::Conflict;
    if (ControlledMagicCircleRegiment(w)) {
        if (pose.position != u->pose.position)
            return Status::Conflict;
        pose.yaw = u->pose.yaw;
    }
    InterruptPersonalCombat(w, *u);
    ClearJump(*u);
    EndParry(*u);
    if (pose.position != u->pose.position)
        TakeOverInfantryFollower(w, *u);
    u->pose = pose;
    u->desired_velocity = {};
    u->rear_rank_march = false;
    return Status::Ok;
}
bool CanStandOnFortressDeck(const World &w, Vec3 point) {
    const auto &fort = w.scenario.fortress;
    if (!fort)
        return false;
    if (point.z > fort->center.z &&
        std::abs(point.z - (fort->center.z + fort->walk_height)) > .18f)
        return FortressDeckMeleePath(w, point, point);
    return FortressDeckContains(w, point);
}

std::optional<Vec3> FortressLadderDestination(const World &w, UnitId id, bool ascend) {
    const auto *officer = FindUnit(w, id);
    if (!w.scenario.fortress || !officer || !officer->alive || w.controlled != id ||
        officer->control != ControlMode::PlayerControlled || officer->troop == UnitTroop::Mounted ||
        officer->platform != BattlePlatform::None || officer->time_skiff || officer->jump_started_tick)
        return {};
    const auto &fortress = *w.scenario.fortress;
    const Vec3 position = officer->pose.position;
    const bool on_deck = OnFortressDeck(w, *officer);
    float nearest = FortressLadderUseReachM;
    std::optional<Vec3> destination;
    const auto consider = [&](Vec3 lower, Vec3 upper, bool ground_ladder) {
        if (!FortressDeckMeleePath(w, upper, upper) ||
            (!ground_ladder && !FortressDeckMeleePath(w, lower, lower)))
            return;
        const Vec3 entry = ascend ? lower : upper;
        const bool entering_from_ground = ascend && ground_ladder;
        if (entering_from_ground == on_deck || std::abs(position.z - entry.z) > .18f)
            return;
        const float gap = Distance(position, entry);
        if (gap >= nearest)
            return;
        const bool reachable = on_deck ? FortressDeckMeleePath(w, position, entry) :
            UnitTerrainLimit(w, position, entry, .002f) >= 1.f;
        if (!reachable || (!ground_ladder && !FortressClimbIsClear(w, *officer, lower, upper, ascend)))
            return;
        nearest = gap;
        destination = ascend ? upper : lower;
    };
    const bool attacker = IsSiegeAttacker(w, UnitTeam(w, *officer));
    if (!attacker || !ActivePalaepaphosCourt(fortress, w.scenario.obstacles))
        for (size_t i = 0; i < fortress.ladder_feet.size(); ++i)
            if (fortress.ladder_tops[i].z > fortress.ladder_feet[i].z)
                consider(fortress.ladder_feet[i], fortress.ladder_tops[i], true);
    for (const auto &[lower, upper] : FortressGroundStairs(fortress))
        consider(lower, upper, true);
    for (const auto &ladder : FortressRoofLadderPaths(fortress))
        consider(ladder.lower, ladder.upper, ladder.lower.z == fortress.center.z);
    if (attacker && ascend != on_deck)
        if (const auto exterior = ExternalFortressLadderDestination(w, position, ascend, nearest))
            return exterior;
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
    if (c.kind == CommandKind::PersonalCombat && c.personal_action == PersonalCombatAction::CancelStrike)
        return ApplyPersonalCombatCommand(w, *u, c);
    if (IsTimeSuspended(w, u->regiment, u->id))
        return Status::Conflict;
    if (c.kind == CommandKind::PersonalCombat)
        return ApplyPersonalCombatCommand(w, *u, c);
    if (c.kind == CommandKind::UseFortressLadder) {
        if (ControlledMagicCircleRegiment(w))
            return Status::Conflict;
        const bool ascend = c.pose.position.z > u->pose.position.z;
        const auto destination = FortressLadderDestination(w, u->id, ascend);
        if (!destination || *destination != c.pose.position)
            return Status::Conflict;
        InterruptPersonalCombat(w, *u);
        TakeOverInfantryFollower(w, *u);
        ClearRegimentFollowing(w, u->id);
        u->desired_velocity = {};
        u->attack_target = {};
        u->rear_rank_march = false;
        u->pose.position = *destination;
        if (ascend)
            RecordWallAscent(w, *u);
        w.events.push_back({{w.next_event_id++}, w.tick, EventKind::OrderChanged,
            u->id, {}, {}, 0.f, std::string(ascend ? FortressLadderAscended : FortressLadderDescended)});
        return Status::Ok;
    }
    if (c.kind == CommandKind::FaceControlledUnit) {
        if (!std::isfinite(c.pose.yaw))
            return Status::InvalidInput;
        if (!ControlledMagicCircleRegiment(w))
            u->pose.yaw = std::remainder(c.pose.yaw, 2 * Pi);
        u->desired_velocity = {};
        u->rear_rank_march = false;
        return Status::Ok;
    }
    if (c.kind == CommandKind::SetRegimentFollowing) {
        if (u->time_skiff || u->dragon_body_wound_limit)
            return Status::Conflict;
        if (c.follow_position > RegimentFollowPosition::RearRank)
            return Status::InvalidInput;
        if (IsIndependentMeleeFigure(w, *u)) {
            if (!c.follow_enabled) {
                TakeOverInfantryFollower(w, *u);
                return Status::Ok;
            }
            auto &figure = *FindRegiment(w, u->regiment);
            return QueueInfantryAttachment(w, figure, *u, c.regiment, true);
        }
        auto *r = FindRegiment(w, c.regiment);
        if (!r || r->units.empty())
            return Status::NotFound;
        if (r->wall_detachment)
            return Status::Conflict;
        if (w.scenario.rules.tactical_command && InUnsafeOrderTransition(w, *r))
            return Status::Conflict;
        const bool same_mode = r->follow_position == c.follow_position ||
            (r->follow_position == RegimentFollowPosition::FrontRank &&
             c.follow_position == RegimentFollowPosition::BehindOfficer);
        if (r->following_officer == c.unit && w.scenario.rules.local_player_signals &&
            (!c.follow_enabled || same_mode)) {
            if (!c.follow_enabled)
                StopFollowing(w, *r, true);
            return Status::Ok;
        }
        const bool authorized = w.scenario.rules.local_player_signals && c.follow_enabled
            ? AssessLocalSignal(w, c.unit, r->id).status == LocalSignalStatus::Ready
            : CanCommandRegiment(w, c.unit, r->id);
        if (!authorized)
            return Status::Conflict;
        if (c.follow_enabled && (r->following_officer != c.unit || !same_mode)) {
            ClearRegimentFollowing(w, c.unit);
            r->following_officer = c.unit;
            r->follow_position = c.follow_position == RegimentFollowPosition::BehindOfficer && CanEnterFrontRank(w, *r, *u)
                ? RegimentFollowPosition::FrontRank : c.follow_position;
            if (r->follow_position != RegimentFollowPosition::BehindOfficer) {
                u->rear_rank_march = false;
                u->desired_velocity = {};
            }
        } else if (!c.follow_enabled && r->following_officer == c.unit)
            StopFollowing(w, *r, true);
        return Status::Ok;
    }
    if (c.kind == CommandKind::JumpControlledUnit) {
        if (u->platform != BattlePlatform::None || u->time_skiff || u->dragon_body_wound_limit || u->jump_started_tick ||
            w.tick + 1 < u->parry_until || ControlledMagicCircleRegiment(w) ||
            w.tick < u->personal_combat.dodge_until || w.tick < u->personal_combat.stagger_until ||
            w.tick < u->personal_combat.heavy_recovery_until ||
            u->personal_combat.queued_strike.result != PersonalCombatResult::None)
            return Status::Conflict;
        TakeOverInfantryFollower(w, *u);
        u->personal_combat.charge_start = 0;
        u->jump_started_tick = w.tick + 1;
        u->jump_base_z = u->pose.position.z;
        return Status::Ok;
    }
    if (c.kind == CommandKind::ParryControlledUnit) {
        if (!std::isfinite(c.pose.yaw))
            return Status::InvalidInput;
        if (u->platform != BattlePlatform::None || u->dragon_body_wound_limit || u->jump_started_tick ||
            w.tick < u->parry_ready_tick || w.tick < u->personal_combat.dodge_until ||
            w.tick < u->personal_combat.stagger_until)
            return Status::Conflict;
        TakeOverInfantryFollower(w, *u);
        // Impacts carry the result tick. Store the first result tick outside the window.
        u->parry_until = w.tick + 1 + ParryWindowTicks;
        u->parry_ready_tick = w.tick + ParryCooldownTicks;
        u->parry_yaw = std::remainder(c.pose.yaw, 2 * Pi);
        u->personal_combat.perfect_parry_until = 0;
        return Status::Ok;
    }
    if (c.kind == CommandKind::MoveControlledUnit) {
        auto velocity = c.velocity;
        if (w.scenario.fortress || u->time_skiff || u->dragon_body_wound_limit)
            velocity.z = 0.f;
        const float speed = Length(velocity);
        if (speed > .01f)
            TakeOverInfantryFollower(w, *u);
        u->desired_velocity = speed > u->speed ? velocity * (u->speed / speed) : velocity;
        u->rear_rank_march = c.rear_rank_march && Length(u->desired_velocity) > .01f &&
            std::ranges::any_of(w.regiments, [&](const auto &r) {
            return r.following_officer == u->id && r.follow_position != RegimentFollowPosition::BehindOfficer;
        });
        return Status::Ok;
    }
    if (c.kind == CommandKind::AttackControlledUnit) {
        if (!c.target) {
            u->attack_target = {};
            return Status::Ok;
        }
        if (u->personal_combat.charge_start || IsPersonalStrike(u->personal_combat.queued_strike.result) ||
            w.tick < u->personal_combat.strike_ready_tick || w.tick < u->personal_combat.dodge_until ||
            w.tick < u->personal_combat.stagger_until || u->personal_combat.perfect_parry_until ||
            w.tick < u->personal_combat.counter_until)
            return Status::Conflict;
        auto *t = FindUnit(w, c.target);
        if (!t || !t->alive || !ArtilleryCanTarget(w, *u, *t) ||
            UnitTeam(w, *t) == UnitTeam(w, *u))
            return Status::NotFound;
        TakeOverInfantryFollower(w, *u);
        u->attack_target = c.target;
        return Status::Ok;
    }
    return Status::InvalidInput;
}
namespace {
constexpr float IndependentBodyWidthM = .6f;
constexpr FormationFootprint IndependentFootprint{IndependentBodyWidthM, IndependentBodyWidthM};

float PersonalObstacleLimit(const World &w, Pose from, Pose to, FormationFootprint footprint,
                           const UnitState *flyer = nullptr) {
    float fraction = 1.f;
    for (const auto &box : w.scenario.obstacles) {
        if (!TerrainBlocksMovement(box) || (flyer && FlightClearsTerrain(from.position.z, box, w, flyer->time_skiff)))
            continue;
        const Pose center{{(box.min_x + box.max_x) * .5f, (box.min_y + box.max_y) * .5f, from.position.z}, 0};
        fraction = std::min(fraction, SweepLimit(from, to, footprint, center,
                                                 {box.max_y - box.min_y, box.max_x - box.min_x}));
    }
    return fraction;
}

Vec3 GlideAlongFieldEdge(Vec3 from, Vec3 requested, Vec3 inset) {
    const Vec3 step = requested - from;
    const float distance = Length(step);
    if (distance <= .00001f)
        return requested;

    // Choose the face from the dominant input axis. Steering away from it
    // immediately selects the opposite face, where the assistance is inactive.
    const Vec3 outward = std::abs(step.x) >= std::abs(step.y)
        ? Vec3{std::copysign(1.f, step.x), 0.f, 0.f}
        : Vec3{0.f, std::copysign(1.f, step.y), 0.f};
    const Vec3 along{-outward.y, outward.x, 0.f};
    const float edge = std::abs(Dot(inset, outward));
    const float half_length = std::abs(Dot(inset, along));
    const float half_width = std::min({std::max(1.6f, 4.f * distance), .5f * edge, .5f * half_length});
    const float gap = edge - Dot(from, outward);
    const float blend_width = .4f * half_width;
    if (half_width <= .00001f || gap >= 2.f * half_width + blend_width)
        return requested;

    // Let the field clamp handle ordinary diagonal movement along a face.
    // At a corner only the components aimed out of the field need assistance.
    constexpr float deliberate_lateral_ratio = .15f;
    const float lateral = Dot(step, along) / distance;
    const float lateral_input = std::clamp((std::abs(lateral) - deliberate_lateral_ratio) /
                                          deliberate_lateral_ratio, 0.f, 1.f);
    const float station = Dot(from, along);
    const float lateral_gap = half_length - std::copysign(1.f, lateral) * station;
    if (lateral_input > 0.f && station * lateral < 0.f && half_length - std::abs(station) <= .15f * half_width)
        return requested;
    const float open_side = std::clamp((lateral_gap - 3.f * half_width) / blend_width, 0.f, 1.f);
    const float edge_blend = std::clamp((2.f * half_width + blend_width - gap) / blend_width, 0.f, 1.f);
    const float blend = edge_blend * (1.f - lateral_input * open_side);
    if (blend <= 0.f)
        return requested;

    // Follow two parallel passes joined by rounded inward turns. The nearest
    // point of the center segment gives a tangent that continues through corners.
    const float end = half_length - half_width;
    const Vec3 center = outward * (edge - half_width) + along * std::clamp(station, -end, end);
    const Vec3 radial{from.x - center.x, from.y - center.y, 0.f};
    const float radius = Length(radial);
    const Vec3 normal = radius > .00001f ? radial * (1.f / radius) : outward;
    const Vec3 tangent{-normal.y, normal.x, 0.f};
    const float correction = std::clamp(1.f - radius / (.75f * half_width), -.75f, .75f);
    // Bank toward the inside of the turn as lateral intent reverses the tangent.
    // Small lateral inputs use the same bank as a head-on approach.
    const float turn = lateral < 0.f ? Pi * lateral_input : 0.f;
    const Vec3 guide = tangent * std::cos(turn) + normal * (correction - std::sin(turn));
    const Vec3 direction = step * ((1.f - blend) / distance) + guide * blend;
    const float length = Length(direction);
    return length > .00001f ? from + direction * (distance / length) : requested;
}

void MovePersonalPose(const World &w, UnitState &unit, Pose next, float speed) {
    const Pose previous = unit.pose;
    const auto *regiment = FindRegiment(w, unit.regiment);
    if (unit.time_skiff || (unit.dragon_body_wound_limit && regiment)) {
        const auto footprint = unit.time_skiff ? FormationFootprint{1.f, 1.f} : Footprint(*regiment);
        next.position.z = previous.position.z;
        std::optional<Vec3> inset;
        if (w.scenario.field_bounds) {
            inset = TerrainFieldInset(*w.scenario.field_bounds, next.yaw,
                                      footprint.depth_m * .5f, footprint.width_m * .5f);
            if (!unit.time_skiff && regiment->flight_capable && unit.control == ControlMode::PlayerControlled &&
                previous.position.z > 0.f)
                next.position = GlideAlongFieldEdge(previous.position, next.position, *inset);
        }
        if (!unit.time_skiff && previous.position.z < 5.f) {
            const float terrain_speed = w.scenario.hill
                ? HillUphillSpeedMultiplier(*w.scenario.hill, previous.position, next.position, unit.troop, speed)
                : TerrainSpeedMultiplier(previous.position, next.position, w.scenario.obstacles, unit.troop, speed);
            next.position = previous.position + (next.position - previous.position) * terrain_speed;
        }
        if (inset) {
            next.position.x = std::clamp(next.position.x, -inset->x, inset->x);
            next.position.y = std::clamp(next.position.y, -inset->y, inset->y);
        }
        const float fraction = PersonalObstacleLimit(w, previous, next, footprint, &unit);
        unit.pose.position = previous.position + (next.position - previous.position) * fraction;
        unit.pose.yaw = next.yaw;
        return;
    }
    const float terrain_speed = w.scenario.hill
        ? HillUphillSpeedMultiplier(*w.scenario.hill, previous.position, next.position, unit.troop, speed)
        : TerrainSpeedMultiplier(previous.position, next.position, w.scenario.obstacles, unit.troop, speed);
    next.position = previous.position + (next.position - previous.position) * terrain_speed;
    const float width = regiment ? regiment->formation.body_radius_m * 2.f : IndependentBodyWidthM;
    float fraction = 1.f;
    if (OnFortressDeck(w, unit)) {
        auto from = previous.position;
        if (unit.jump_started_tick)
            from.z = unit.jump_base_z;
        const auto supported = [&](Vec3 point) {
            point.z = from.z;
            return FortressDeckMeleePath(w, from, point);
        };
        if (!supported(next.position)) {
            const Vec3 x_only{next.position.x, previous.position.y, next.position.z};
            const Vec3 y_only{previous.position.x, next.position.y, next.position.z};
            next.position = supported(x_only) ? x_only : supported(y_only) ? y_only : previous.position;
        }
    } else
        fraction = PersonalObstacleLimit(w, previous, next, {width, width});
    unit.pose.position = previous.position + (next.position - previous.position) * fraction;
    unit.pose.yaw = next.yaw;
}

void AdvanceControlledMagicCircle(World &w, RegimentState &r, Vec3 velocity, float dt,
                                 const LocalMelee *contact) {
    velocity.z = 0.f;
    const float speed = Length(velocity);
    if (speed <= .00001f || dt <= 0.f)
        return;
    // Every mage must be able to take the same step. Bound the group by the
    // slowest member and sweep each actual body from its current station.
    float step_speed = std::min(speed, r.speed * MagicMovementMultiplier(w, r.id));
    for (const auto id : r.units)
        step_speed = std::min(step_speed, FindUnit(w, id)->speed);
    if (step_speed <= .00001f)
        return;
    const Vec3 delta = velocity * (step_speed * dt / speed);
    const float distance_squared = Dot(delta, delta);
    float fraction = 1.f;
    for (const auto id : r.units) {
        const auto &member = *FindUnit(w, id);
        const auto from = member.pose.position;
        const auto goal = from + delta;
        const float radius = contact ? contact->BodyRadius(member) : r.formation.body_radius_m;
        const float terrain_speed = w.scenario.hill
            ? HillUphillSpeedMultiplier(*w.scenario.hill, from, goal, member.troop, step_speed)
            : TerrainSpeedMultiplier(from, goal, w.scenario.obstacles, member.troop, step_speed);
        fraction = std::min(fraction, terrain_speed);
        if (const auto &field = w.scenario.field_bounds) {
            const auto inset = TerrainFieldInset(*field, 0.f, radius, radius);
            if (delta.x != 0.f)
                fraction = std::min(fraction, (std::copysign(inset.x, delta.x) - from.x) / delta.x);
            if (delta.y != 0.f)
                fraction = std::min(fraction, (std::copysign(inset.y, delta.y) - from.y) / delta.y);
        }
        if (fraction <= 0.f)
            return;
        const auto destination = from + delta * fraction;
        if (OnFortressDeck(w, member)) {
            if (!FortressDeckMeleePath(w, from, destination))
                return;
        } else {
            fraction *= UnitTerrainLimit(w, from, destination, radius);
            if (contact) {
                const auto constrained = contact->ConstrainSharedTranslation(member, from + delta * fraction);
                fraction = std::min(fraction, Dot(constrained - from, delta) / distance_squared);
            }
        }
    }
    if (fraction <= 0.f)
        return;
    const Vec3 step = delta * fraction;
    r.pose.position = r.pose.position + step;
    for (auto &slot : r.slots)
        slot.position = slot.position + step;
    for (const auto id : r.units) {
        auto &member = *FindUnit(w, id);
        member.pose.position = member.pose.position + step;
        member.slot.position = member.slot.position + step;
        if (r.formation.shape != FormationShape::Circle && id != w.controlled)
            member.pose.yaw = std::atan2(delta.y, delta.x);
    }
    // Any autonomous route starts at a station the player has now left.
    r.route.clear();
    r.waypoint = 0;
    r.march_lane.reset();
    ResetRegimentDecision(w, r);
}

void AdvanceMagicCircle(World &w, const UnitState &leader, float dt, const NavigationService *navigation) {
    const auto roster = MagicCircleRoster(w, leader.id);
    if (roster.size() < 2 || MagicCircleHasCasualties(w, roster))
        return;
    const auto origin = [&](UnitId id) {
        // The circle retains its authored spacing when control passes to another member.
        return std::ranges::lower_bound(w.scenario.units, id, {}, &UnitSpec::id)->pose.position;
    };
    const Vec3 center = origin(leader.id);
    const FormationBlock leader_body{leader.pose, IndependentFootprint};
    constexpr float reached_m = .00001f;
    for (const auto id : roster) {
        auto *member = FindUnit(w, id);
        if (id == leader.id || !member->alive || member->control != ControlMode::FormationControlled ||
            member->platform == BattlePlatform::Ballista)
            continue;

        Vec3 goal = leader.pose.position + (origin(id) - center);
        goal.z = member->pose.position.z;
        const auto clear = [&](Pose destination) {
            return SweepLimit(member->pose, destination, IndependentFootprint, leader_body.pose,
                              leader_body.footprint) >= .99999f &&
                   (OnFortressDeck(w, *member) ||
                    PersonalObstacleLimit(w, member->pose, destination, IndependentFootprint) >= .99999f);
        };
        const auto move_toward = [&](Pose destination) {
            const auto offset = destination.position - member->pose.position;
            const float gap = Length(offset);
            if (gap <= reached_m)
                return;
            const float speed = std::min(gap / dt, member->speed);
            const Pose next{member->pose.position + offset * (speed * dt / gap), destination.yaw};
            MovePersonalPose(w, *member, next, speed);
        };

        const Vec3 offset = goal - member->pose.position;
        const Pose station{goal, std::atan2(offset.y, offset.x)};
        if (Length(offset) <= reached_m || clear(station)) {
            move_toward(station);
            member->slot = member->pose;
            continue;
        }
        // Independent mages use their existing slot state for one detour waypoint.
        if (Distance(member->slot.position, member->pose.position) > reached_m && clear(member->slot)) {
            move_toward(member->slot);
            continue;
        }
        member->slot = member->pose;
        constexpr Tick retry_ticks = 8;
        if (!navigation || (w.tick % retry_ticks + id.value % retry_ticks) % retry_ticks != 0)
            continue;
        const PathRequest request{.start = member->pose, .goal = goal, .footprint = IndependentFootprint,
                                  .occupied = {&leader_body, 1}, .prefer_direct = true, .preserve_facing = true};
        const auto path = navigation->FindPath(request);
        if (path.status != Status::Ok)
            continue;
        const auto waypoint = std::ranges::find_if(path.waypoints, [&](const Pose &pose) {
            return Distance(pose.position, member->pose.position) > reached_m;
        });
        if (waypoint != path.waypoints.end() && clear(*waypoint)) {
            member->slot = *waypoint;
            move_toward(*waypoint);
        }
    }
}
} // namespace

void AdvanceControlled(World &w, float dt, const RegimentState *rear_rank) {
    AdvanceControlled(w, dt, rear_rank, nullptr);
}

void AdvanceControlled(World &w, float dt, const RegimentState *rear_rank, const NavigationService *navigation) {
    AdvanceControlled(w, dt, rear_rank, navigation, nullptr);
}

void AdvanceControlled(World &w, float dt, const RegimentState *rear_rank, const NavigationService *navigation,
                       const LocalMelee *contact) {
    auto *u = FindUnit(w, w.controlled);
    if (!u || !u->alive || u->platform == BattlePlatform::Ballista)
        return;
    if (IsTimeSuspended(w, u->regiment, u->id))
        return;
    if (w.tick < u->personal_combat.dodge_until) {
        if (u->parry_until && w.tick + 1 >= u->parry_until)
            EndParry(*u);
        if (u->parry_ready_tick && w.tick + 1 >= u->parry_ready_tick)
            u->parry_ready_tick = 0;
        if (AdvancePersonalDodge(w, *u))
            return;
    }
    if (const auto *figure = FindRegiment(w, u->regiment); figure && AttachedInfantry(*figure)) {
        if (u->parry_until && w.tick + 1 >= u->parry_until)
            EndParry(*u);
        if (u->parry_ready_tick && w.tick + 1 >= u->parry_ready_tick)
            u->parry_ready_tick = 0;
        return;
    }
    auto *circle = FindRegiment(w, ControlledMagicCircleRegiment(w));
    Pose next = u->pose;
    Vec3 velocity = u->desired_velocity;
    if (u->time_skiff && w.tick < u->time_skiff_climb_until) {
        const float requested = Length(velocity);
        if (requested > 8.f)
            velocity = velocity * (8.f / requested);
    }
    if (!circle && rear_rank) {
        auto offset = RankCommandPost(*rear_rank, rear_rank->follow_position).position - u->pose.position;
        offset.z = 0.f;
        const float gap = Length(offset);
        velocity = gap > .00001f && dt > 0.f ? offset * (std::min(gap / dt, u->speed) / gap) : Vec3{};
    } else if (!circle && u->rear_rank_march)
        velocity = {};
    velocity = velocity * MagicMovementMultiplier(w, u->regiment, u->id);
    if (w.tick < u->personal_combat.heavy_recovery_until)
        velocity = velocity * .55f;
    if (w.tick < u->personal_combat.stagger_until)
        velocity = {};
    if (u->dragon_body_wound_limit)
        velocity = velocity * (u->pose.position.z > 0.f ? DragonFlightSpeedScale(*u) : DragonGroundSpeedScale(*u));
    next.position = next.position + velocity * dt;
    const float speed = Length(velocity);
    const bool aiming_hero = u->attack_target && IsIndependentMeleeFigure(w, *u);
    if (!u->dragon_body_wound_limit && !aiming_hero &&
        (!circle && rear_rank ? u->rear_rank_march && Length(u->desired_velocity) > .01f : speed > 0.00001f))
        next.yaw = std::atan2(u->desired_velocity.y, u->desired_velocity.x);
    if (u->parry_until && w.tick + 1 >= u->parry_until)
        EndParry(*u);
    if (u->parry_until)
        next.yaw = u->parry_yaw;
    if (u->parry_ready_tick && w.tick + 1 >= u->parry_ready_tick)
        u->parry_ready_tick = 0;

    if (circle) {
        AdvanceControlledMagicCircle(w, *circle, velocity, dt, contact);
        return;
    }
    MovePersonalPose(w, *u, next, speed);
    if (dt > 0.f && !u->regiment && u->control == ControlMode::PlayerControlled)
        AdvanceMagicCircle(w, *u, dt, navigation);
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

void AdvanceInfantryAttachment(World &w, RegimentState &figure, float dt, const NavigationService &navigation,
                               const LocalMelee *contact) {
    const auto *infantry = FindRegiment(w, AttachedInfantry(figure));
    if (!infantry || !CanAttachToInfantry(w, figure, *infantry)) {
        DetachFromInfantry(figure);
        return;
    }
    auto &member = *FindUnit(w, figure.units.front());
    if (IsTimeSuspended(w, figure.id, member.id) || (contact && contact->HoldForWindup(member)))
        return;
    const auto foot = Footprint(*infantry);
    const auto offset = member.pose.position - infantry->pose.position;
    if (Length(offset) > .5f * std::hypot(foot.depth_m, foot.width_m) + 10.f) {
        DetachFromInfantry(figure);
        return;
    }
    Pose station = infantry->pose;
    const auto right = Right(station.yaw);
    const auto forward = Forward(station.yaw);
    const float side = Dot(offset, right);
    const float flank = .5f * foot.width_m + figure.formation.body_radius_m + .24f;
    station.position = station.position + right * std::copysign(flank, side);
    if (infantry->melee_engaged)
        station.position = station.position + forward * (.5f * foot.depth_m);
    if (const auto *target = contact ? contact->StrikeTarget(member, figure.team) : nullptr) {
        const auto facing = target->pose.position - member.pose.position;
        station = {member.pose.position, std::atan2(facing.y, facing.x)};
    }
    if (const auto &field = w.scenario.field_bounds) {
        const float radius = figure.formation.body_radius_m;
        const auto inset = TerrainFieldInset(*field, station.yaw, radius, radius);
        station.position.x = std::clamp(station.position.x, -inset.x, inset.x);
        station.position.y = std::clamp(station.position.y, -inset.y, inset.y);
    }
    const float radius = figure.formation.body_radius_m;
    if (UnitTerrainLimit(w, member.pose.position, station.position, radius) < 1.f) {
        if (w.tick >= figure.decision_tick) {
            const auto path = FindSupportRoute(navigation, w, figure, station.position, infantry->id);
            figure.route = path.waypoints;
            figure.waypoint = 0;
            figure.decision_tick = w.tick + 10;
        }
        while (figure.waypoint < figure.route.size() &&
               Distance(member.pose.position, figure.route[figure.waypoint].position) < .05f)
            ++figure.waypoint;
        if (figure.waypoint >= figure.route.size())
            return;
        station = figure.route[figure.waypoint];
    } else {
        figure.route.clear();
        figure.waypoint = 0;
    }
    const float speed = member.speed * MagicMovementMultiplier(w, figure.id, member.id);
    if (contact)
        contact->AdvanceEscort(member, station, speed, dt);
    else {
        const auto to = station.position - member.pose.position;
        const float gap = Length(to);
        const auto next = gap > speed * dt && gap > 0.f
            ? Pose{member.pose.position + to * (speed * dt / gap), std::atan2(to.y, to.x)} : station;
        MovePersonalPose(w, member, next, speed);
    }
    figure.pose = member.slot = member.pose;
    figure.slots[member.slot_index] = member.slot;
    if (member.control == ControlMode::Returning)
        member.control = ControlMode::FormationControlled;
}

void AdvanceAutomaticMagicSupport(World &w, float dt, const NavigationService &navigation) {
    if (!w.scenario.rules.automatic_magic || w.outcome != BattleOutcome::Running || dt <= 0.f)
        return;
    constexpr float reached_m = .3f;
    constexpr Tick retry_ticks = 8;
    for (const auto &officer : w.officers) {
        if (officer.magic_school == MagicSchool::None)
            continue;
        auto *mage = FindUnit(w, officer.unit);
        if (!mage || !mage->alive || mage->regiment || mage->control != ControlMode::FormationControlled ||
            CanDirectSpellCaster(w, mage->id) || (MagicModifiers(w, {}, mage->id).flags & 4))
            continue;
        const auto cast = std::ranges::lower_bound(w.magic_casts, mage->id, {}, &MagicCastState::caster);
        if (cast != w.magic_casts.end() && cast->caster == mage->id && cast->due_tick > w.tick) {
            const auto offset = cast->location - mage->pose.position;
            if (Length(offset) > reached_m)
                mage->pose.yaw = std::atan2(offset.y, offset.x);
            mage->slot = mage->pose;
            continue;
        }

        const auto detached = DetachedMagicCircleOrigin(w, *mage);
        if (!detached && officer.magic_school == MagicSchool::Grave && GraveMagicActionInRange(w, *mage)) {
            mage->slot = mage->pose;
            continue;
        }

        const auto initial_position = [&](UnitId id) {
            return std::ranges::lower_bound(w.scenario.units, id, {}, &UnitSpec::id)->pose.position;
        };
        const Vec3 origin = initial_position(mage->id);
        const auto roster = MagicCircleRoster(w, mage->id);
        Vec3 center = origin;
        if (detached) {
            center = std::ranges::find(w.scenario.regiments, detached, &RegimentSpec::id)->pose.position;
        } else if (!roster.empty()) {
            center = {};
            for (const auto member : roster)
                center = center + initial_position(member);
            center = center * (1.f / float(roster.size()));
        }
        const int team = UnitTeam(w, *mage);
        const RegimentState *support = nullptr;
        float distance = std::numeric_limits<float>::max();
        for (const auto &regiment : w.regiments) {
            if (regiment.team != team || regiment.units.empty() || regiment.panic || regiment.wall_detachment)
                continue;
            const float gap = Distance(regiment.pose.position, center);
            if (gap < distance) {
                support = &regiment;
                distance = gap;
            }
        }
        const auto *former_circle = detached ? FindRegiment(w, detached) : nullptr;
        if (!support && !former_circle)
            continue;

        const auto &reference = support ? *support : *former_circle;
        const Vec3 forward = Forward(reference.pose.yaw);
        const float spacing = support ? std::max(6.f, Footprint(*support).depth_m * .5f + 3.f) : 0.f;
        Vec3 station = reference.pose.position - forward * spacing + (origin - center) * (detached ? 2.5f : 1.f);
        station.z = mage->pose.position.z;
        const auto clear = [&](Pose goal) {
            return PersonalObstacleLimit(w, mage->pose, goal, IndependentFootprint) >= .99999f &&
                (w.magic_effects.empty() || FireWallMovementLimit(w, mage->pose, goal, IndependentFootprint) >= .99999f);
        };
        const auto move = [&](Pose goal) {
            const auto offset = goal.position - mage->pose.position;
            const float gap = Length(offset);
            if (gap <= reached_m) {
                mage->pose.yaw = reference.pose.yaw;
                return;
            }
            const float speed = std::min(gap / dt, mage->speed);
            const Pose next{mage->pose.position + offset * (speed * dt / gap), std::atan2(offset.y, offset.x)};
            MovePersonalPose(w, *mage, next, speed);
        };
        const Pose goal{station, reference.pose.yaw};
        if (clear(goal)) {
            move(goal);
            mage->slot = mage->pose;
        } else if (Distance(mage->slot.position, mage->pose.position) > reached_m && clear(mage->slot)) {
            move(mage->slot);
        } else if ((w.tick + mage->id.value) % retry_ticks == 0) {
            const PathRequest request{.start = mage->pose, .goal = station, .footprint = IndependentFootprint,
                                      .prefer_direct = true};
            const auto path = navigation.FindPath(request);
            if (path.status != Status::Ok)
                continue;
            const auto waypoint = std::ranges::find_if(path.waypoints,
                [&](const Pose &pose) { return Distance(mage->pose.position, pose.position) > reached_m; });
            if (waypoint != path.waypoints.end() && clear(*waypoint)) {
                mage->slot = *waypoint;
                move(*waypoint);
            }
        }
    }
}
} // namespace battle
