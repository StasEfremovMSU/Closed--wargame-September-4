#include "CommandBrainCommon.h"
#include "battle/command/CommandForkObserver.h"
#include <limits>
#include <tuple>

namespace battle::command {
StubResult<DecisionProposal> ArmyBrain::Think(const BrainContext &c) const {
    return detail::ThinkArmy(c, c.can_stage);
}

StubResult<DecisionProposal> detail::ThinkArmy(const BrainContext &c,
                                              const DefenseStationCheck &fits_defense_station,
                                              const StationFootprint &footprint_of,
                                              const TerrainFieldBounds *siege_bounds) {
    using namespace detail;
    auto checked = Prepare(c, Level::Army);
    if (checked.status != StubStatus::Ready)
        return {checked.status, std::nullopt, checked.reason};

    auto p = std::move(*checked.value);
    const bool prefer_short_approach = command_fork_variant == CommandForkVariant::ShortApproach;
    auto status_of = [&](NodeId id) -> const ChildStatus & {
        return *std::find_if(c.children_status.begin(), c.children_status.end(),
                             [&](const auto &s) { return s.node == id; });
    };
    const auto group_footprint = [&](NodeId id) {
        const auto child = std::ranges::find(c.subordinates, id, &CommandNode::id);
        if (child == c.subordinates.end() || child->level != Level::Group)
            return FormationFootprint{};
        if (footprint_of)
            return footprint_of(id);
        const auto width = status_of(id).width_m;
        return FormationFootprint{width, width};
    };
    std::vector<const CommandNode *> children;
    for (const auto &child : c.subordinates)
        if (status_of(child.id).living)
            children.push_back(&child);
    std::sort(children.begin(), children.end(), [](auto a, auto b) {
        return std::tie(a->sector_role, a->id) < std::tie(b->sector_role, b->id);
    });
    const bool commands_groups = std::any_of(children.begin(), children.end(),
        [](auto child) { return child->level == Level::Group; });
    const auto previous_assignment = [&](NodeId child) {
        return LiveAssignment(c, p.memory.active_task, child);
    };

    TaskKind action = p.task ? p.task->action : TaskKind::HoldArea;
    TacticalOption option;
    option.action = action;
    option.destination =
        p.task ? p.task->intent.objective_position : c.situation->own.pose.position;
    bool attack =
        action == TaskKind::Attack || action == TaskKind::Exploit || action == TaskKind::Flank;
    const KnownContact *target = nullptr;
    if (p.task && attack && (p.task->intent.target_regiment || p.task->authority.may_change_target))
        target = commands_groups ? AttackContact(c, p) : Contact(c, p.task->intent.target_regiment);
    // An army with authority to clear a bounded objective keeps marching to it
    // while no opposition is known there.
    const bool bounded_advance = p.task && action == TaskKind::MoveToArea &&
        p.task->intent.objective_radius_m > 0.f && p.task->authority.may_change_target &&
        p.task->authority.may_pursue && p.task->authority.pursuit_limit_m;
    if (bounded_advance) {
        target = AttackContact(c, p, p.task->intent.objective_radius_m);
        if (target) {
            action = TaskKind::Attack;
            attack = true;
        }
    }
    if (!p.task) {
        if (const auto *visible = Contact(c); visible && AttackWorthwhile(c, *visible)) {
            target = visible;
            attack = true;
            action = TaskKind::Attack;
        } else {
            action = TaskKind::HoldArea;
        }
    }
    const bool area_attack = commands_groups && p.task && action == TaskKind::Attack &&
        !p.task->intent.target_regiment && p.task->authority.may_change_target &&
        p.task->authority.may_pursue;
    const CommandNode *replacement = nullptr;
    if (area_attack && fits_defense_station && IsAutomaticAreaAttack(*p.task) &&
        !p.task->supersede_player_orders_through && p.task->staff_directive == StaffDirective::None &&
        (p.task->authority.initiative == InitiativePolicy::WithinIntent ||
         p.task->authority.initiative == InitiativePolicy::Free) &&
        std::ranges::none_of(children, [](const auto *child) { return child->sector_role != SectorRole::Reserve; }) &&
        std::ranges::any_of(c.subordinates, [&](const auto &child) {
            return child.level == Level::Group && child.sector_role != SectorRole::Reserve &&
                status_of(child.id).initial != 0;
        })) {
        // With no line left to support, one reserve carries the original offensive mission.
        const auto ready = std::ranges::find_if(children, [&](const auto *child) {
            return child->level == Level::Group && child->commander && !status_of(child->id).panic;
        });
        if (ready != children.end()) {
            replacement = *ready;
            if (target && target->source == ObservationSource::Memory)
                target = nullptr;
        }
    }
    const bool search_for_contact = area_attack && !target;
    const auto bound_replacement_pursuit = [&](CommandTask &order) {
        if (order.authority.pursuit_limit_m) {
            const auto offset = Distance(order.intent.objective_position, p.task->intent.objective_position);
            order.authority.pursuit_limit_m = std::max(0.f, *order.authority.pursuit_limit_m - offset);
        }
    };

    const bool losses = c.situation->own.initial &&
        double(c.situation->own.living) <= double(c.situation->own.initial) * .75;
    struct SupportNeed {
        const CommandNode *sector;
        bool panic;
        std::optional<Tick> request;
    };
    std::vector<SupportNeed> support_needs;
    for (const auto *child : children) {
        if (child->sector_role == SectorRole::Reserve)
            continue;
        const bool panic = status_of(child->id).panic;
        const auto request = RecentSupportRequest(c, child->id, previous_assignment(child->id));
        const bool already_supported = c.tactical_command && std::ranges::any_of(c.previous_subordinate_tasks, [&](const auto &old) {
            return old.action == TaskKind::Support && old.intent.target_command == child->id &&
                LiveAssignment(c, p.memory.active_task, old.recipient);
        });
        if ((losses || panic || request || already_supported) &&
            (!c.tactical_command || already_supported || ObservedSectorPressure(c, status_of(child->id))))
            support_needs.push_back({child, panic, request});
    }
    std::sort(support_needs.begin(), support_needs.end(), [](const auto &a, const auto &b) {
        if (std::tie(a.panic, a.request) != std::tie(b.panic, b.request))
            return std::tie(a.panic, a.request) > std::tie(b.panic, b.request);
        return a.sector->id < b.sector->id;
    });
    const bool can_release = !support_needs.empty() && action != TaskKind::Reserve &&
        (!p.task || p.task->priority < PlayerOrderPriority ||
         p.task->authority.initiative != InitiativePolicy::AwaitOrders);

    FsmState state = FsmState::Holding;
    TaskStatus task_status = TaskStatus::Active;
    std::string reason = "Hold the battle line and protect the assigned sectors.";
    if (children.empty() || !c.node->commander) {
        state = FsmState::Failed;
        task_status = TaskStatus::Failed;
        action = TaskKind::HoldArea;
        attack = false;
        reason = "Army cannot execute without a commander and living parts.";
    } else if (p.expired) {
        state = FsmState::Complete;
        task_status = TaskStatus::Cancelled;
        action = TaskKind::HoldArea;
        attack = false;
        reason = "Army mission expired; parts return to a defensive posture.";
    } else if (c.situation->own.panic || action == TaskKind::Withdraw ||
               action == TaskKind::Rally) {
        state = FsmState::Withdrawing;
        task_status = TaskStatus::Active;
        action = TaskKind::Withdraw;
        attack = false;
        option.destination = c.situation->rally_point;
        reason = "Order an organized army withdrawal to the rally point.";
    } else if (search_for_contact) {
        state = FsmState::Advancing;
        action = TaskKind::MoveToArea;
        reason = "Advance through assigned sectors to establish enemy contact.";
    } else if (attack && !target && commands_groups && p.task && p.task->authority.may_pursue) {
        state = FsmState::Regrouping;
        action = TaskKind::HoldArea;
        option.destination = c.situation->own.pose.position;
        reason = "Regroup and watch for the assigned enemy.";
    } else if (attack && !target) {
        state = FsmState::Failed;
        task_status = TaskStatus::Failed;
        action = TaskKind::HoldArea;
        attack = false;
        reason = "Assigned attack target is no longer visible; hold assigned sectors.";
    } else if (attack) {
        state = FsmState::Advancing;
        option.target_regiment = target->regiment;
        if (area_attack || option.destination == Vec3{} || (commands_groups && !p.task))
            option.destination = target->estimated_pose.position;
        reason = "Advance the assigned parts toward the visible battle objective.";
    } else {
        switch (action) {
        case TaskKind::MoveToArea:
        case TaskKind::Screen:
            state = FsmState::Advancing;
            reason = "Move the assigned parts to their army sectors.";
            break;
        case TaskKind::Support:
            state = FsmState::Supporting;
            reason = "Coordinate support across the army sectors.";
            break;
        case TaskKind::Reserve:
            state = FsmState::Reserve;
            reason = "Keep reserve parts uncommitted behind the battle line.";
            break;
        case TaskKind::Reform:
            state = FsmState::Regrouping;
            reason = "Regroup the army before continuing the mission.";
            break;
        case TaskKind::Defend:
            state = FsmState::Holding;
            reason = "Occupy and defend the assigned objective.";
            break;
        default:
            state = FsmState::Holding;
            action = TaskKind::HoldArea;
            break;
        }
    }
    if (can_release && state != FsmState::Withdrawing && state != FsmState::Failed &&
        state != FsmState::Complete && state != FsmState::Regrouping) {
        state = FsmState::Supporting;
        reason = "Release the army reserve to support a threatened sector.";
    }

    option.action = action;
    const FsmState requested_state = state;
    auto out = Finish(c, p, state, task_status, option, reason);
    state = out.next_memory->state;
    if (state != requested_state) {
        switch (state) {
        case FsmState::Attacking:
            action = TaskKind::Attack;
            break;
        case FsmState::Advancing:
        case FsmState::Deploying:
        case FsmState::Supporting:
            action = TaskKind::MoveToArea;
            break;
        case FsmState::Withdrawing:
            action = TaskKind::Withdraw;
            break;
        case FsmState::Reserve:
            action = TaskKind::Reserve;
            break;
        case FsmState::Regrouping:
            action = TaskKind::Reform;
            break;
        default:
            action = TaskKind::HoldArea;
            break;
        }
    }
    option.destination = out.next_memory->goal;
    option.target_regiment = out.next_memory->target;

    const CommandNode *center = nullptr;
    const bool coordinate_groups = commands_groups && target && attack &&
        option.target_regiment == target->regiment &&
        (state == FsmState::Advancing || state == FsmState::Supporting);
    if (coordinate_groups) {
        center = replacement;
        const auto center_rank = [&](const CommandNode &child) {
            const auto *old = previous_assignment(child.id);
            const bool committed = old && old->action == TaskKind::Attack &&
                                   old->intent.target_regiment == target->regiment;
            return std::tuple(child.sector_role != SectorRole::Center, !committed,
                Distance(status_of(child.id).pose.position, target->estimated_pose.position), child.id);
        };
        for (const auto *child : children)
            if (child->level == Level::Group && child->commander &&
                child->sector_role != SectorRole::Reserve && !status_of(child->id).panic &&
                (!center || center_rank(*child) < center_rank(*center)))
                center = child;
    }

    float frontage = 0;
    for (const auto *child : children)
        if (child->sector_role != SectorRole::Reserve)
            frontage += status_of(child->id).width_m + 8;
    float offset = -frontage * .5f;
    Vec3 direction = option.destination - c.situation->own.pose.position;
    float yaw =
        Length(direction) > 0 ? std::atan2(direction.y, direction.x) : c.situation->own.pose.yaw;
    const bool release_reserve = state == FsmState::Supporting && can_release;
    const NodeId ready_reserve = c.tactical_command && release_reserve ?
        ReadyReserve(c, support_needs.front().sector->id, p.memory.active_task) : NodeId{};
    const bool searching = search_for_contact && action == TaskKind::MoveToArea;
    const bool meeting_probe = searching && c.meeting_engagement && IsAutomaticAreaAttack(*p.task);
    // Keep the search on the mission axis even when a local detour turns the formation.
    const auto search_axis = meeting_probe ? p.task->intent.objective_position - c.situation->rally_point : Vec3{};
    const float search_yaw = std::hypot(search_axis.x, search_axis.y) > 1.f
        ? std::atan2(search_axis.y, search_axis.x) : c.situation->own.pose.yaw;
    const auto search_forward = Forward(search_yaw);
    const auto search_right = Right(search_yaw);
    bool probe_issued = false;
    bool planned_flank = false, planned_support = false;
    bool sector_attacks = false, holding_outer_sector = false;
    std::vector<RegimentId> assigned_targets{option.target_regiment};
    const auto is_wing = [](const CommandNode &group) {
        return group.sector_role == SectorRole::LeftFlank || group.sector_role == SectorRole::RightFlank;
    };
    const Vec3 center_position = center ? status_of(center->id).pose.position : Vec3{};
    const Vec3 center_approach = target ? target->estimated_pose.position - center_position : Vec3{};
    const float front_yaw = Length(center_approach) > .01f
        ? std::atan2(center_approach.y, center_approach.x) : yaw;
    const auto across_front = Right(front_yaw);
    const auto wing_target = [&](const CommandNode &wing, const CommandTask *old)
        -> const KnownContact * {
        if (!p.task || !p.task->authority.may_change_target || !is_wing(wing))
            return nullptr;
        const auto wing_position = status_of(wing.id).pose.position;
        const auto lateral = across_front * (wing.sector_role == SectorRole::LeftFlank ? -1.f : 1.f);
        // Use actual lateral separation because regiments may occupy several ranks in depth.
        const float sector_edge = std::max(2.f, .5f * Dot(wing_position - center_position, lateral));
        const KnownContact *best = nullptr;
        float best_distance = std::numeric_limits<float>::infinity();
        for (const auto &contact : c.situation->contacts) {
            const auto position = contact.estimated_pose.position;
            if (!contact.regiment || contact.allegiance != Allegiance::Enemy ||
                (contact.team && *contact.team == c.node->team) ||
                contact.source == ObservationSource::Memory || contact.confidence <= 0 ||
                (contact.estimated_strength && *contact.estimated_strength <= 0) ||
                std::ranges::find(assigned_targets, contact.regiment) != assigned_targets.end() ||
                Dot(position - target->estimated_pose.position, lateral) < sector_edge ||
                (p.task->authority.pursuit_limit_m &&
                 Distance(position, p.task->intent.objective_position) > *p.task->authority.pursuit_limit_m))
                continue;
            if (old && old->action == TaskKind::Attack && old->intent.target_regiment == contact.regiment)
                return &contact;
            const float distance = Distance(position, wing_position);
            if (distance < best_distance || (distance == best_distance && best &&
                                             contact.regiment < best->regiment)) {
                best = &contact;
                best_distance = distance;
            }
        }
        return best;
    };
    const CommandNode *objective_anchor = nullptr;
    if (p.task && p.task->intent.objective_radius_m > 0.f &&
        (action == TaskKind::Defend || action == TaskKind::MoveToArea)) {
        for (const auto *child : children) {
            if (!child->commander || child->sector_role == SectorRole::Reserve ||
                status_of(child->id).panic)
                continue;
            const auto rank = [&](const CommandNode *candidate) {
                return std::tuple(candidate->sector_role != SectorRole::Center,
                                  Distance(status_of(candidate->id).pose.position, option.destination),
                                  candidate->id);
            };
            if (!objective_anchor || rank(child) < rank(objective_anchor))
                objective_anchor = child;
        }
    }
    for (const auto *child : children) {
        const auto &child_status = status_of(child->id);
        TaskKind child_action = action;
        Vec3 goal = option.destination;
        RegimentId target_id = option.target_regiment;
        NodeId support_command;
        if (task_status == TaskStatus::Failed || task_status == TaskStatus::Cancelled) {
            child_action = TaskKind::HoldArea;
            goal = child_status.pose.position;
            target_id = {};
        } else if (state == FsmState::Withdrawing) {
            child_action = TaskKind::Withdraw;
            goal = c.situation->rally_point;
            target_id = {};
        } else if (child->level == Level::Group && child_status.panic) {
            child_action = TaskKind::Rally;
            goal = c.situation->rally_point;
            target_id = {};
        } else if (child->sector_role == SectorRole::Reserve && child != replacement) {
            const auto *old = previous_assignment(child->id);
            child_action = TaskKind::Reserve;
            goal = old && old->action == child_action ? old->intent.objective_position
                                                       : child_status.pose.position;
            target_id = {};
            if (release_reserve && (!c.tactical_command || child->id == ready_reserve)) {
                const auto committed = old && old->action == TaskKind::Support ?
                    std::ranges::find_if(support_needs, [&](const auto &need) {
                        return need.sector->id == old->intent.target_command &&
                            (need.panic || !support_needs.front().panic);
                    }) : support_needs.end();
                if (committed != support_needs.end()) {
                    child_action = TaskKind::Support;
                    support_command = committed->sector->id;
                    goal = old->intent.objective_position;
                } else {
                    for (const auto &need : support_needs) {
                        const auto supported = need.sector->id;
                        const auto staging = target && c.choose_group_support && child->level == Level::Group &&
                            need.sector->level == Level::Group ?
                            c.choose_group_support(child->id, supported, *target) :
                            std::optional{status_of(supported).pose.position};
                        if (!staging)
                            continue;
                        child_action = TaskKind::Support;
                        support_command = supported;
                        goal = *staging;
                        break;
                    }
                }
            }
        } else if (searching && child->level == Level::Group) {
            const auto *old = previous_assignment(child->id);
            const auto formation = child_status.formation_center.value_or(child_status.pose.position);
            child_action = TaskKind::HoldArea;
            goal = old && old->action == TaskKind::HoldArea ? old->intent.objective_position : formation;
            target_id = {};
            const auto within_search_area = [&](Vec3 position) {
                return !p.task->authority.pursuit_limit_m ||
                    Distance(position, p.task->intent.objective_position) <=
                        *p.task->authority.pursuit_limit_m;
            };
            const bool has_probe = old && (old->action == TaskKind::Screen || old->action == TaskKind::MoveToArea) &&
                                   within_search_area(old->intent.objective_position);
            bool extend_probe = false, replace_stalled_probe = false;
            if (has_probe) {
                goal = old->intent.objective_position;
                child_action = TaskKind::Screen;
                if (meeting_probe || Dot(option.destination - goal, search_forward) > 1.f) {
                    const auto observed = c.observe_order ? c.observe_order(*old) : std::nullopt;
                    extend_probe = observed ? observed->progress >= 1.f :
                        Dot(goal - formation, search_forward) <= 2.f;
                    constexpr Tick ProbeDeliveryGrace = 80;
                    replace_stalled_probe = meeting_probe && observed && observed->delivered_tick &&
                        !observed->executing && !extend_probe && c.tick >= *observed->delivered_tick &&
                        c.tick - *observed->delivered_tick >= ProbeDeliveryGrace;
                }
            }
            if (!has_probe || extend_probe || replace_stalled_probe) {
                // Keep the group's lateral lane. If the checkpoint is blocked,
                // try a nearer point on the same lane, still ahead of the group.
                const auto lane = has_probe ? goal : formation;
                const auto checkpoint = option.destination + search_right *
                    Dot(lane - option.destination, search_right);
                const auto try_probe = [&](Vec3 candidate) {
                    if (Dot(candidate - formation, search_forward) <= 1.f ||
                        (has_probe && Dot(candidate - goal, search_forward) <= 1.f) ||
                        !within_search_area(candidate) ||
                        (c.can_stage && !c.can_stage(child->id, candidate)))
                        return false;
                    goal = candidate;
                    child_action = TaskKind::Screen;
                    return true;
                };
                bool staged = false;
                const float furthest_setback = meeting_probe ? 60.f : 24.f;
                if (!replace_stalled_probe && prefer_short_approach && c.can_stage &&
                    try_probe(checkpoint)) {
                    try_probe(checkpoint - search_forward * 12.f);
                    staged = true;
                }
                if (!replace_stalled_probe && !staged)
                    for (float setback = 0.f; setback <= furthest_setback; setback += 12.f)
                        if ((staged = try_probe(checkpoint - search_forward * setback)))
                            break;
                if (meeting_probe && !staged) {
                    // Every replacement progresses beyond the old goal. With no clear
                    // alternative, the same task can recover without a new dispatch.
                    const auto next = lane + search_forward * 6.f;
                    if (!try_probe(lane + search_forward * 12.f) && !try_probe(next))
                        for (const float side : {8.f, -8.f})
                            if (try_probe(next + search_right * side))
                                break;
                }
            }
            probe_issued |= child_action == TaskKind::Screen;
        } else if (center && child->level == Level::Group && child->commander) {
            auto task = ChildTask(c, p, *child, TaskKind::Attack, goal, target_id);
            // Keep the original objective while this group pursues the same regiment.
            const auto *old = previous_assignment(child->id);
            if (old && old->intent.target_regiment == task.intent.target_regiment)
                task.intent.objective_position = old->intent.objective_position;
            if (child == replacement)
                bound_replacement_pursuit(task);
            if (child != center) {
                if (const auto *enemy = wing_target(*child, old)) {
                    const auto position = enemy->estimated_pose.position;
                    task.intent.target_regiment = enemy->regiment;
                    if (old && old->action == TaskKind::Attack && old->intent.target_regiment == enemy->regiment &&
                        (!old->authority.pursuit_limit_m ||
                         Distance(position, old->intent.objective_position) <= *old->authority.pursuit_limit_m)) {
                        task.intent.objective_position = old->intent.objective_position;
                        task.authority.pursuit_limit_m = old->authority.pursuit_limit_m;
                    } else {
                        task.intent.objective_position = position;
                        if (task.authority.pursuit_limit_m) {
                            // Keep the delegated pursuit area inside the army's original order.
                            const float objective_offset = Distance(position, p.task->intent.objective_position);
                            task.authority.pursuit_limit_m =
                                std::max(0.f, *task.authority.pursuit_limit_m - objective_offset);
                        }
                    }
                    assigned_targets.push_back(enemy->regiment);
                    sector_attacks = true;
                    out.subordinate_tasks.push_back(std::move(task));
                    continue;
                }
                if (p.task && p.task->authority.may_change_target && p.task->authority.pursuit_limit_m &&
                    is_wing(*child) && std::abs(Dot(child_status.pose.position -
                        p.task->intent.objective_position, across_front)) > *p.task->authority.pursuit_limit_m) {
                    task.action = TaskKind::HoldArea;
                    task.intent.target_regiment = {};
                    task.intent.objective_position = old && old->action == TaskKind::HoldArea
                        ? old->intent.objective_position : child_status.pose.position;
                    holding_outer_sector = true;
                    out.subordinate_tasks.push_back(std::move(task));
                    continue;
                }
                if (c.choose_field_group && is_wing(*child)) {
                    const auto chosen = c.choose_field_group(child->id, center->id, *target, task);
                    task.action = chosen ? chosen->action : TaskKind::HoldArea;
                    if (task.action == TaskKind::Flank) {
                        task.intent.flank_waypoint = chosen->approach;
                        task.authority.may_change_target = false;
                        planned_flank = true;
                    } else {
                        task.intent.objective_position = chosen ? chosen->approach.position : child_status.pose.position;
                        if (task.action != TaskKind::Attack)
                            task.intent.target_regiment = {};
                        if (task.action == TaskKind::Support) {
                            task.intent.target_command = center->id;
                            planned_support = true;
                        } else if (task.action == TaskKind::HoldArea) {
                            holding_outer_sector = true;
                        }
                    }
                    out.subordinate_tasks.push_back(std::move(task));
                    continue;
                }
                if (c.choose_group_flank && is_wing(*child)) {
                    task.intent.flank_waypoint = c.choose_group_flank(child->id, *target, task);
                }
                if (task.intent.flank_waypoint) {
                    task.action = TaskKind::Flank;
                    task.authority.may_change_target = false;
                    planned_flank = true;
                } else {
                    std::optional<Vec3> staging;
                    if (old && old->action == TaskKind::Support && old->intent.target_command == center->id)
                        staging = old->intent.objective_position;
                    else if (c.choose_group_support)
                        staging = c.choose_group_support(child->id, center->id, *target);
                    task.intent.target_regiment = {};
                    if (staging) {
                        task.action = TaskKind::Support;
                        task.intent.target_command = center->id;
                        task.intent.objective_position = *staging;
                        planned_support = true;
                    } else {
                        task.action = TaskKind::Reserve;
                        task.intent.objective_position = old && old->action == TaskKind::Reserve
                            ? old->intent.objective_position : child_status.pose.position;
                    }
                }
            }
            out.subordinate_tasks.push_back(std::move(task));
            continue;
        } else if (child->level == Level::Group && state == FsmState::Regrouping && attack) {
            goal = child_status.pose.position;
        } else if (child != objective_anchor && child->sector_role != SectorRole::Reserve) {
            const float width = child_status.width_m;
            float sector_offset = offset + width * .5f + 4;
            offset += width + 8;
            if (child->sector_role == SectorRole::LeftFlank)
                sector_offset = -frontage * .5f - 4;
            else if (child->sector_role == SectorRole::RightFlank)
                sector_offset = frontage * .5f + 4;
            if (bounded_advance && action == TaskKind::MoveToArea) {
                const float lane_limit = .85f * *p.task->authority.pursuit_limit_m;
                sector_offset = std::clamp(sector_offset, -lane_limit, lane_limit);
            }
            goal = option.destination + Right(yaw) * sector_offset;
            if (child->level == Level::Group && child_action == TaskKind::Defend && p.task &&
                p.task->priority < PlayerOrderPriority && !p.task->supersede_player_orders_through &&
                fits_defense_station) {
                const auto footprint = group_footprint(child->id);
                if (footprint.width_m > 0.f && footprint.depth_m > 0.f && !fits_defense_station(child->id, goal)) {
                    // Keep the wing in its own sector when its generated frontage will not fit.
                    child_action = TaskKind::HoldArea;
                    goal = child_status.formation_center.value_or(child_status.pose.position);
                }
            }
            if (bounded_advance && action == TaskKind::MoveToArea && c.can_stage &&
                child->level == Level::Group) {
                // A defender or a farm can close the end of a lane before contact
                // reaches army command. Give the wing a reachable approach station.
                const auto *old = previous_assignment(child->id);
                if (old && old->action == TaskKind::MoveToArea) {
                    goal = old->intent.objective_position;
                } else {
                    const auto forward = Forward(yaw);
                    for (float setback : {0.f, 18.f, 36.f, 54.f, 72.f}) {
                        const auto station = goal - forward * setback;
                        if (c.can_stage(child->id, station)) {
                            goal = station;
                            const auto shorter = station - forward * 12.f;
                            if (prefer_short_approach &&
                                Distance(shorter, p.task->intent.objective_position) <=
                                    *p.task->authority.pursuit_limit_m &&
                                c.can_stage(child->id, shorter))
                                goal = shorter;
                            break;
                        }
                    }
                }
            }
        }
        if (c.meeting_engagement && state == FsmState::Holding && child_action == TaskKind::HoldArea)
            if (const auto *old = previous_assignment(child->id); old && old->action == child_action)
                goal = old->intent.objective_position;
        auto task = ChildTask(c, p, *child, child_action, goal, target_id);
        if (child == replacement && child_action == TaskKind::Screen)
            bound_replacement_pursuit(task);
        if (child_action == TaskKind::Support) {
            task.intent.target_command = support_command;
            if (!support_command && p.task && p.task->action == TaskKind::Support) {
                task.intent.target_command = p.task->intent.target_command;
                task.intent.target_regiment = p.task->intent.target_regiment;
            }
        }
        out.subordinate_tasks.push_back(std::move(task));
    }
    if (p.task && p.task->action == TaskKind::MoveToArea && action == TaskKind::MoveToArea &&
        p.task->priority < PlayerOrderPriority && !p.task->supersede_player_orders_through)
        FitAdvanceStations(out.subordinate_tasks, {option.destination, yaw}, c.children_status,
                           fits_defense_station, group_footprint, siege_bounds, Level::Army);
    if (center || (searching && !probe_issued)) {
        out.explanation = !center ? "Hold position because no clear route reaches the search area."
                          : sector_attacks ? "Attack the observed opposition in the assigned sectors."
                          : holding_outer_sector ? "Center attacks while the distant wings hold their sectors."
                          : planned_flank ? "Center attacks while the wings take open flanks."
                          : planned_support ? "Center attacks with wings in support."
                                            : "Center attacks while the wings wait in reserve.";
        auto &history = out.next_memory->recent_decisions;
        if (!history.empty() && history.back().tick == c.tick)
            history.back().explanation = out.explanation;
        else if (history.empty() || history.back().explanation != out.explanation) {
            history.push_back({c.tick, out.source_task, option, out.explanation});
            if (history.size() > 64)
                history.erase(history.begin());
        }
    }
    if (c.shape_front)
        c.shape_front(out);
    return {StubStatus::Ready, std::move(out), "Army FSM evaluated."};
}
} // namespace battle::command
