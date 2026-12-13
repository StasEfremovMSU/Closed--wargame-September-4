#pragma once

#include "battle/Combat.h"
#include "battle/Formation.h"
#include "battle/command/Services.h"
#include <algorithm>
#include <map>
#include <span>

namespace campaign {

struct AttackRecovery {
    struct Pursuit {
        battle::OrderId order{};
        battle::RegimentId target{};
    };
    std::map<battle::RegimentId, Pursuit> pursuits;
};

// Count resumed attacks and newly started pursuits.
inline unsigned RecoverAttack(battle::World &world, AttackRecovery &recovery) {
    using namespace battle;
    constexpr float NearbyM = 30.f;
    constexpr float SightM = 60.f;
    constexpr Tick PursuitGraceTicks = 20;

    if (!world.scenario.rules.regiment_tactics || world.outcome != BattleOutcome::Running)
        return 0;

    const auto *controlled = FindUnit(world, world.controlled);
    unsigned changes = 0;
    for (auto &regiment : world.regiments) {
        auto prior = recovery.pursuits.find(regiment.id);
        auto *order = regiment.order ? &*regiment.order : nullptr;
        const auto release = [&] {
            if (prior == recovery.pursuits.end())
                return;
            const auto pursuit = prior->second;
            recovery.pursuits.erase(prior);
            prior = recovery.pursuits.end();
            // Order delivery resets pursuit. After replacement the new order owns the state.
            if ((order && order->id != pursuit.order) ||
                (regiment.pursuit_target && regiment.pursuit_target != pursuit.target))
                return;
            regiment.pursuit_target = {};
            if (regiment.ai_action == OrderType::Pursue && regiment.ai_target == pursuit.target) {
                regiment.ai_action = OrderType::HoldLine;
                regiment.route.clear();
                regiment.waypoint = 0;
                regiment.decision_tick = 0;
            }
        };
        const bool current_attack =
            order && order->status == OrderStatus::Active &&
            (order->type == OrderType::Attack || order->type == OrderType::MeleeAssault) &&
            !order->player_direct && order->priority < PlayerOrderPriority && !order->target_unit &&
            (!order->expiry_tick || world.tick < order->expiry_tick);
        const auto pending = [&](const Order &candidate) {
            return candidate.recipient == regiment.id && candidate.status == OrderStatus::Pending &&
                   (candidate.delivery_tick <= world.tick || candidate.player_direct ||
                    candidate.priority >= PlayerOrderPriority);
        };
        if (!current_attack || regiment.units.empty() || regiment.panic || regiment.disordered ||
            regiment.following_officer || regiment.wall_detachment || IsDeploying(world, regiment) ||
            IsFireDesignation(regiment.fire_directive.mode) ||
            (controlled && controlled->regiment == regiment.id) ||
            std::ranges::any_of(world.pending_orders, pending)) {
            release();
            continue;
        }

        const auto target = order->target_regiment;
        if (prior != recovery.pursuits.end() &&
            (prior->second.order != order->id || prior->second.target != target)) {
            release();
            continue;
        }
        if ((regiment.melee_engaged && regiment.melee_opponent != target) ||
            (regiment.ai_target && regiment.ai_target != target)) {
            release();
            continue;
        }
        const bool already_pursuing = prior != recovery.pursuits.end();
        if ((!already_pursuing && regiment.pursuit_target) ||
            (!already_pursuing && (regiment.ai_action != OrderType::HoldLine || regiment.ai_target != target)))
            continue;

        command::NodeRuntime *runtime = nullptr;
        const command::CommandTask *task = nullptr;
        std::optional<command::LocalSituation> situation;
        if (world.command_state) {
            auto &state = *world.command_state;
            const auto node = std::ranges::find(state.hierarchy.nodes, regiment.id, &command::CommandNode::regiment);
            if (node != state.hierarchy.nodes.end()) {
                const auto leaf = std::ranges::find(state.nodes, node->id, &command::NodeRuntime::node);
                if (leaf == state.nodes.end() || leaf->last_order_id != order->id) {
                    release();
                    continue;
                }
                runtime = &*leaf;
                if (runtime->memory.active_task) {
                    const auto assignment = std::ranges::find(runtime->orders, runtime->memory.active_task,
                                                              &command::CommandTask::id);
                    if (assignment == runtime->orders.end() || assignment->status != command::TaskStatus::Active ||
                        (assignment->action != command::TaskKind::Attack &&
                         assignment->action != command::TaskKind::Exploit &&
                         assignment->action != command::TaskKind::Flank)) {
                        release();
                        continue;
                    }
                    task = &*assignment;
                }
                const auto observed = command::BuildSituation(world, state.hierarchy, node->id, world.tick);
                if (!observed.value) {
                    release();
                    continue;
                }
                situation = *observed.value;
            }
        }

        const auto origin = regiment.pose.position;
        const auto visible = [&](const RegimentState &enemy) {
            if (enemy.team == regiment.team || enemy.units.empty())
                return false;
            const auto point = enemy.pose.position;
            if (task && task->authority.pursuit_limit_m &&
                Distance(task->intent.objective_position, point) > *task->authority.pursuit_limit_m)
                return false;
            if (situation) {
                return std::ranges::any_of(situation->contacts, [&](const command::KnownContact &contact) {
                    return contact.regiment == enemy.id && contact.source == command::ObservationSource::Direct;
                });
            }
            return Distance(origin, point) <= SightM &&
                   command::HasLineOfSight(origin, point, world.scenario.obstacles) &&
                   !SmokeObscures(world, origin, point) &&
                   (!world.scenario.hill || HillHasLineOfSight(*world.scenario.hill, origin, point));
        };
        const auto *routed = FindRegiment(world, target);
        if (!routed || !visible(*routed) || !routed->panic) {
            release();
            continue;
        }

        const RegimentState *alternate = nullptr;
        float nearest = NearbyM;
        if (!regiment.melee_engaged && (!task || task->authority.may_change_target))
            for (const auto &candidate : world.regiments) {
                const float distance = Distance(origin, candidate.pose.position);
                if (distance <= nearest && (!alternate || distance < nearest || candidate.id < alternate->id) &&
                    visible(candidate) && !candidate.panic) {
                    alternate = &candidate;
                    nearest = distance;
                }
            }
        if (alternate) {
            release();
            order->target_regiment = alternate->id;
            order->point = alternate->pose.position;
            // Keep the leaf brain's incumbent in sync with its amended execution order.
            if (runtime && runtime->memory.state == command::FsmState::Attacking &&
                runtime->memory.target == target) {
                runtime->memory.target = alternate->id;
                runtime->memory.goal = order->point;
            }
            regiment.decision_tick = 0;
            ++changes;
        } else if (task && !task->authority.may_pursue) {
            release();
        } else if (!already_pursuing) {
            recovery.pursuits.emplace(regiment.id, AttackRecovery::Pursuit{order->id, target});
            regiment.pursuit_target = target;
            // Let the first maneuver begin before returning control to discipline checks.
            regiment.pursuit_check_tick = std::max(regiment.pursuit_check_tick, world.tick + PursuitGraceTicks);
            regiment.decision_tick = 0;
            ++changes;
        }
    }
    return changes;
}

} // namespace campaign
