#include "FrontPlanInternal.h"
#include "CommandBrainCommon.h"
#include "battle/FieldPotential.h"
#include "battle/Formation.h"
#include "battle/World.h"
#include "battle/command/Services.h"
#include <tuple>

namespace battle::command::detail {
namespace {
constexpr float ThreatRangeM = 18.f;
constexpr float FatigueReliefThreshold = .82f;

bool Available(const RegimentState *regiment) {
    return regiment && !regiment->units.empty() && !regiment->panic &&
        !HasPersonalOrder(*regiment) && !regiment->following_officer && !regiment->fortress_transit;
}

bool ReliefOrder(const World &world, const CommandTask &task, RegimentId threatened) {
    if (task.status == TaskStatus::Failed || task.status == TaskStatus::Cancelled)
        return false;
    return std::ranges::any_of(task.front_assignments, [&](const auto &slot) {
        return slot.relieves == threatened && Available(FindRegiment(world, slot.regiment));
    });
}

bool AlreadyCovered(const World &world, const BrainContext &context, RegimentId threatened) {
    const auto &state = *world.command_state;
    for (const auto &runtime : state.nodes) {
        if (runtime.node == context.node->id)
            continue;
        const auto *node = FindNode(state.hierarchy, runtime.node);
        if (node && node->team == context.node->team &&
            std::ranges::any_of(runtime.sent_tasks, [&](const auto &task) {
                return ReliefOrder(world, task, threatened);
            }))
            return true;
    }
    return std::ranges::any_of(state.communications.messages, [&](const auto &message) {
        if (message.status != DeliveryStatus::Queued && message.status != DeliveryStatus::InTransit)
            return false;
        const auto *node = FindNode(state.hierarchy, message.sender);
        const auto *task = std::get_if<CommandTask>(&message.payload);
        return node && node->team == context.node->team && task && ReliefOrder(world, *task, threatened);
    });
}

bool ObservedThreat(const BrainContext &context, Vec3 point) {
    return std::ranges::any_of(context.situation->contacts, [&](const auto &contact) {
        return contact.allegiance == Allegiance::Enemy && contact.source != ObservationSource::Memory &&
            contact.confidence >= .35f && contact.observed_tick <= context.tick &&
            context.tick - contact.observed_tick <= 60 &&
            Distance(contact.estimated_pose.position, point) <= ThreatRangeM;
    });
}
} // namespace

FrontReinforcement ReinforceFront(const World &world, const NavigationService &navigation,
                                   const BrainContext &context, const CommandTask &task) {
    FrontReinforcement result{task.front_assignments, false};
    if (task.action == TaskKind::Withdraw || task.action == TaskKind::Rally ||
        (task.player_revision && task.parent_task))
        return result;

    const auto originally = [&](RegimentId regiment) {
        return std::ranges::find(task.front_assignments, regiment, &FrontAssignment::regiment);
    };
    for (const auto &old : context.previous_subordinate_tasks) {
        if (old.parent_task != task.id || old.status == TaskStatus::Failed || old.status == TaskStatus::Cancelled)
            continue;
        for (const auto &assigned : old.front_assignments) {
            if (!assigned.relieves || !Available(FindRegiment(world, assigned.regiment)))
                continue;
            const auto planned = std::ranges::find(result.assignments, assigned.regiment, &FrontAssignment::regiment);
            if (planned == result.assignments.end() || !planned->reserve)
                continue;
            const auto need = originally(assigned.relieves);
            const auto *relief = FindRegiment(world, assigned.regiment);
            const auto *previous = FindRegiment(world, assigned.relieves);
            const auto spare_post = planned->post;
            *planned = assigned;
            if (need == task.front_assignments.end() || !Available(previous))
                continue;
            const float near = std::max(3.f, task.intent.objective_radius_m);
            const bool relief_has_arrived = Distance(relief->pose.position, assigned.post.position) <= near;
            const bool predecessor_left = Distance(previous->pose.position, need->post.position) > near + 1.f;
            if (relief_has_arrived && predecessor_left)
                planned->post = need->post;
            if (relief_has_arrived || assigned.post == need->post) {
                const auto tired = std::ranges::find(result.assignments, need->regiment, &FrontAssignment::regiment);
                if (tired != result.assignments.end()) {
                    tired->post = spare_post;
                    tired->reserve = true;
                    tired->advance_goal.reset();
                }
            }
        }
    }

    struct Need {
        size_t index{};
        bool gap{};
        float fatigue{};
    };
    std::vector<Need> needs;
    for (size_t i = 0; i < result.assignments.size(); ++i) {
        const auto &line = result.assignments[i];
        if (line.reserve || line.relieves || !ObservedThreat(context, line.post.position))
            continue;
        const auto *owner = FindRegiment(world, line.regiment);
        const bool gap = !owner || owner->units.empty() || owner->panic ||
            (HasPersonalOrder(*owner) && Distance(owner->pose.position, line.post.position) > 5.f);
        const float fatigue = owner ? owner->fatigue : 0.f;
        if (!gap && (fatigue < FatigueReliefThreshold || owner->melee_engaged || HasPersonalOrder(*owner)))
            continue;
        if (std::ranges::any_of(result.assignments, [&](const auto &slot) { return slot.relieves == line.regiment; }) ||
            AlreadyCovered(world, context, line.regiment))
            continue;
        needs.push_back({i, gap, fatigue});
    }
    std::ranges::sort(needs, [&](const Need &a, const Need &b) {
        return std::tuple(!a.gap, -a.fatigue, result.assignments[a.index].regiment) <
               std::tuple(!b.gap, -b.fatigue, result.assignments[b.index].regiment);
    });

    for (const auto &need : needs) {
        const auto &line = result.assignments[need.index];
        struct Relief {
            size_t index{};
            float seconds{};
            Pose post{};
        };
        std::vector<Relief> choices;
        const auto *relieved = FindRegiment(world, line.regiment);
        for (size_t i = 0; i < result.assignments.size(); ++i) {
            const auto &reserve = result.assignments[i];
            const auto *regiment = FindRegiment(world, reserve.regiment);
            if (!reserve.reserve || reserve.relieves || !Available(regiment) || regiment->melee_engaged ||
                regiment->fatigue >= .55f || regiment->speed <= .1f)
                continue;
            Pose post = line.post;
            if (!need.gap && relieved)
                post.position = post.position - Forward(post.yaw) *
                    (2.f + .5f * (Footprint(*relieved).depth_m + Footprint(*regiment).depth_m));
            const float estimate = Distance(regiment->pose.position, post.position) / regiment->speed;
            if (estimate <= 22.f)
                choices.push_back({i, estimate + 5.f * regiment->fatigue, post});
        }
        std::ranges::sort(choices, [&](const Relief &a, const Relief &b) {
            return std::pair(a.seconds, result.assignments[a.index].regiment) <
                   std::pair(b.seconds, result.assignments[b.index].regiment);
        });
        const auto candidates = std::span{choices}.first(std::min<size_t>(3, choices.size()));
        const auto best = std::ranges::find_if(candidates, [&](const auto &candidate) {
            const auto regiment = result.assignments[candidate.index].regiment;
            return CanStageObservedFieldSupport(world, navigation, regiment, candidate.post.position,
                                                context.situation->contacts);
        });
        if (best == candidates.end()) {
            result.unfilled = true;
            continue;
        }
        auto &reserve = result.assignments[best->index];
        reserve.relieves = line.regiment;
        reserve.segment = line.segment;
        reserve.reserve = false;
        reserve.post = best->post;
        reserve.advance_goal.reset();
        break;
    }
    return result;
}
} // namespace battle::command::detail
