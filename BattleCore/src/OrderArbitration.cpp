#include "OrderArbitration.h"
#include <tuple>

namespace battle::command::detail {
namespace {
bool SameCommandAuthority(const CommandTask &a, const CommandTask &b) {
    return a.parent_task && a.parent_task == b.parent_task && a.issuer == b.issuer &&
        a.author == b.author && a.priority == b.priority && a.priority < PlayerOrderPriority &&
        a.staff_directive == StaffDirective::None && b.staff_directive == StaffDirective::None &&
        a.player_revision == b.player_revision && a.not_before_tick == b.not_before_tick &&
        a.expiry_tick == b.expiry_tick && a.duration_ticks == b.duration_ticks &&
        a.duration_origin == b.duration_origin && a.authority == b.authority &&
        a.supersede_player_orders_through == b.supersede_player_orders_through &&
        a.addressed_regiment == b.addressed_regiment;
}

bool SameDelegation(const CommandTask &a, const CommandTask &b) {
    const auto same_front_role = [](FrontAssignment first, const FrontAssignment &second) {
        // A generated post stores its station in both the front slot and the task objective.
        first.post.position = second.post.position;
        return first == second;
    };
    return SameCommandAuthority(a, b) && a.action == b.action &&
        a.intent.target_command == b.intent.target_command &&
        a.intent.target_regiment == b.intent.target_regiment &&
        a.intent.objective_radius_m == b.intent.objective_radius_m &&
        a.intent.flank_waypoint == b.intent.flank_waypoint &&
        a.formation_columns == b.formation_columns && a.formation_spacing_m == b.formation_spacing_m &&
        a.front == b.front && std::ranges::equal(a.front_assignments, b.front_assignments, same_front_role);
}

bool EquivalentObjective(const CommandTask &a, const CommandTask &b) {
    return SameDelegation(a, b) && Distance(a.intent.objective_position, b.intent.objective_position) <= 1.f;
}

bool StartsPlannedAdvance(const CommandTask &active, const CommandTask &proposed) {
    if (proposed.action != TaskKind::Defend || active.front_assignments.size() != 1 ||
        proposed.front_assignments.size() != 1)
        return false;
    const auto &slot = proposed.front_assignments.front();
    return !slot.reserve && active.intent.objective_position == active.front_assignments.front().post.position &&
        slot.advance_goal &&
        proposed.intent.objective_position == *slot.advance_goal;
}

bool ImprovesStationApproach(Vec3 position, const CommandTask &active, const CommandTask &proposed) {
    const auto current = active.intent.objective_position - position;
    const auto next = proposed.intent.objective_position - position;
    const auto turn = std::abs(std::remainder(std::atan2(next.y, next.x) - std::atan2(current.y, current.x), 2 * Pi));
    // Measure the cost of abandoning a useful approach in metres of remaining march.
    const float switch_cost = 1.f + 2.f * (turn / Pi);
    return Length(next) + switch_cost < Length(current);
}

float Opportunity(const OwnForceSummary &own, const KnownContact &enemy) {
    const float distance = Distance(own.pose.position, enemy.estimated_pose.position);
    const float strength = enemy.estimated_strength.value_or(float(own.living));
    return enemy.confidence / (std::max(1.f, strength) * (1.f + distance / 25.f));
}

float AttackSwitchCost(Pose own, Vec3 goal) {
    const auto direction = goal - own.position;
    const float turn = std::abs(std::remainder(std::atan2(direction.y, direction.x) - own.yaw, 2 * Pi));
    // Demand a larger advantage for an attack that needs a near reversal of the line.
    return .15f + .2f * (turn / Pi);
}
} // namespace

const CommandTask *ArbitrateRegimentAssignment(const BrainContext &c, Prepared &p,
                                               const CommandTask *incumbent) {
    const auto *candidate = p.task;
    const auto pending = p.memory.pending_assignment;
    p.memory.pending_assignment = {};
    // Authority, formation, front role and authored stages are directives from the issuer.
    if (!candidate || !incumbent || candidate == incumbent || !c.node->commander || c.situation->own.panic ||
        !SameDelegation(*incumbent, *candidate) || StartsPlannedAdvance(*incumbent, *candidate))
        return candidate;
    if (!ImprovesStationApproach(c.situation->own.pose.position, *incumbent, *candidate))
        return incumbent;
    const auto previous = std::ranges::find(c.orders, pending, &CommandTask::id);
    const bool repeated = pending && (pending == candidate->id ||
        (previous != c.orders.end() && EquivalentObjective(*previous, *candidate)));
    if (repeated && c.tick > p.memory.last_think_tick &&
        (!c.profile || c.tick >= Later(p.memory.state_entered_tick, c.profile->minimum_commitment_ticks)))
        return candidate;
    p.memory.pending_assignment = candidate->id;
    return incumbent;
}

const KnownContact *ArbitrateLocalAttack(const BrainContext &c, Prepared &p, const char *&reason) {
    const auto prior = p.memory.state == FsmState::Attacking ? p.memory.target : RegimentId{};
    const auto pending = p.memory.pending_attack_target;
    p.memory.pending_attack_target = {};
    const KnownContact *incumbent = nullptr, *candidate = nullptr;
    float incumbent_score = 0.f, candidate_score = 0.f;
    bool awaiting_contact = false;
    for (const auto &contact : c.situation->contacts) {
        if (contact.source != ObservationSource::Direct || !KnownEnemy(c, contact))
            continue;
        if (c.can_approach && !c.can_approach(c.node->id, contact)) {
            awaiting_contact = true;
            continue;
        }
        const auto score = Opportunity(c.situation->own, contact);
        if (contact.regiment == prior) {
            if (AttackWorthwhile(c, contact)) {
                incumbent = &contact;
                incumbent_score = score;
            }
        } else if ((!candidate || score > candidate_score ||
                    (score == candidate_score && contact.regiment < candidate->regiment)) &&
                   AttackWorthwhile(c, contact)) {
            candidate = &contact;
            candidate_score = score;
        }
    }
    if (!incumbent) {
        reason = prior ? (candidate ? "Current attack no longer viable. Attack a viable observed enemy."
                                   : "Current attack no longer viable. Hold pending orders.")
                       : (candidate ? "Attack a viable observed enemy." : "Hold pending orders.");
        if (!candidate && awaiting_contact)
            reason = "Hold until the reported enemy is in local contact.";
        return candidate;
    }
    reason = "Maintain the current local attack.";
    if (!candidate || (c.in_melee_with && c.in_melee_with(prior)) ||
        candidate_score <= incumbent_score * (1.f + AttackSwitchCost(c.situation->own.pose,
                                                                     candidate->estimated_pose.position)))
        return incumbent;
    if (pending == candidate->regiment && c.tick > p.memory.last_think_tick &&
        c.tick >= Later(p.memory.state_entered_tick, c.profile->minimum_commitment_ticks)) {
        reason = "Switch to a better observed attack after repeated assessment.";
        return candidate;
    }
    p.memory.pending_attack_target = candidate->regiment;
    reason = "Keep the current attack while reassessing a better opportunity.";
    return incumbent;
}

bool PreferredDelivery(const Order &a, const Order &b) {
    return std::tuple(a.player_revision, a.priority, a.player_direct, a.created_tick, a.delivery_tick, a.id) >
           std::tuple(b.player_revision, b.priority, b.player_direct, b.created_tick, b.delivery_tick, b.id);
}

bool EquivalentRoutineOrder(const Order &active, const Order &proposed) {
    return active.status == OrderStatus::Active && !active.player_direct && !proposed.player_direct &&
        !active.player_revision && !proposed.player_revision && active.issuer == proposed.issuer &&
        active.type == proposed.type && active.target_unit == proposed.target_unit &&
        active.target_regiment == proposed.target_regiment && active.expiry_tick == proposed.expiry_tick &&
        active.pace == proposed.pace && active.facing == proposed.facing &&
        active.move_columns == proposed.move_columns && active.maneuver_group == proposed.maneuver_group &&
        Distance(active.point, proposed.point) <= 1.f;
}

bool WaitsForSafeRegimentTransition(const Command &packet) {
    return packet.kind == CommandKind::SetRegimentFollowing ||
        packet.kind == CommandKind::ResumeRegimentInitiative;
}
} // namespace battle::command::detail
