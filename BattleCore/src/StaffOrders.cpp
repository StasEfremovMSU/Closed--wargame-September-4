#include "StaffOrders.h"
#include "FrontPlanInternal.h"
#include "CommandBrainCommon.h"
#include "battle/Control.h"
#include "battle/Navigation.h"
#include "battle/command/Services.h"
#include <tuple>

namespace battle::command {
namespace {
using enum StaffDirective;

const CommandNode *RegimentNode(const CommandHierarchy &hierarchy, RegimentId id) {
    if (!id)
        return nullptr;
    const auto found = std::ranges::find(hierarchy.nodes, id, &CommandNode::regiment);
    return found == hierarchy.nodes.end() ? nullptr : &*found;
}

bool UnderCommand(const CommandHierarchy &hierarchy, const CommandNode &node, NodeId command) {
    for (auto *parent = &node; parent; parent = FindNode(hierarchy, parent->parent))
        if (parent->id == command)
            return true;
    return false;
}

const CommandNode *PlayerStaff(const World &world, UnitId officer) {
    if (!world.command_state || !officer || world.controlled != officer ||
        world.outcome != BattleOutcome::Running)
        return nullptr;
    const auto *unit = FindUnit(world, officer);
    const auto record = std::ranges::find(world.officers, officer, &OfficerSpec::unit);
    if (!unit || !unit->alive || unit->control != ControlMode::PlayerControlled ||
        record == world.officers.end())
        return nullptr;
    if (record->role != 1 && record->role != 2)
        return nullptr;
    const CommandNode *scope = nullptr;
    for (const auto &node : world.command_state->hierarchy.nodes)
        if (node.commander == record->id && node.team == UnitTeam(world, *unit) &&
            node.level != Level::Regiment &&
            (!scope || std::pair(node.level, node.id) < std::pair(scope->level, scope->id)))
            scope = &node;
    return scope;
}

bool NeedsEnemy(StaffDirective directive) {
    return directive == GroupFocusFire || directive == GroupAssault ||
           directive == GroupAssaultAdvance || directive == GroupAssaultWait ||
           directive == GroupFlankLeft || directive == GroupFlankRight ||
           directive == GeneralMainAttack;
}

bool NeedsPoint(StaffDirective directive) {
    return directive == GroupLine || directive == GroupWithdraw ||
           directive == GeneralAdvanceLine || directive == GeneralAllAdvance ||
           directive == GeneralDefend || directive == GeneralWithdraw || directive == GeneralReinforce;
}

bool Live(const RegimentState *regiment) {
    return regiment && !regiment->units.empty();
}

bool HasRanged(const World &world, const RegimentState &regiment) {
    return std::ranges::any_of(regiment.units, [&](UnitId id) {
        const auto *unit = FindUnit(world, id);
        return unit && unit->alive && (unit->archer || unit->ranged_attack);
    });
}

const NodeRuntime *Runtime(const CommandState &state, NodeId id) {
    const auto found = std::ranges::find(state.nodes, id, &NodeRuntime::node);
    return found == state.nodes.end() ? nullptr : &*found;
}

const CommandTask *ActiveReserve(const CommandState &state, NodeId regiment) {
    const auto *runtime = Runtime(state, regiment);
    const CommandTask *reserve = nullptr;
    if (runtime)
        for (const auto &task : runtime->orders)
            if (task.staff_directive == RegimentReserve && task.status == TaskStatus::Active &&
                (!reserve || task.id > reserve->id))
                reserve = &task;
    return reserve;
}

NodeId ReserveForSector(const World &world, const CommandNode &group, Vec3 point) {
    const auto &state = *world.command_state;
    const auto designated = StaffReserveRegiment(state, group.id);
    if (designated || group.sector_role != SectorRole::Reserve)
        return designated;
    const CommandNode *best = nullptr;
    float distance = 0.f;
    for (const auto id : group.children) {
        const auto *node = FindNode(state.hierarchy, id);
        const auto *regiment = node ? FindRegiment(world, node->regiment) : nullptr;
        if (!Live(regiment) || regiment->panic)
            continue;
        const float candidate = Distance(point, regiment->pose.position);
        if (!best || std::pair(candidate, id) < std::pair(distance, best->id)) {
            distance = candidate;
            best = node;
        }
    }
    return best ? best->id : NodeId{};
}

NodeId ArmyBranch(const CommandHierarchy &hierarchy, const CommandNode &node, NodeId army) {
    for (auto *branch = &node; branch; branch = FindNode(hierarchy, branch->parent))
        if (branch->parent == army)
            return branch->id;
    return {};
}

const CommandTask *LatestDispatch(const CommandState &state, NodeId sender, NodeId recipient,
                                  bool retry_only) {
    const CommandTask *latest = nullptr;
    for (const auto &message : state.communications.messages) {
        if (message.sender != sender || (recipient && message.recipient != recipient))
            continue;
        const auto *task = std::get_if<CommandTask>(&message.payload);
        if (!task || task->parent_task || !detail::StaffGroupDirective(task->staff_directive) ||
            (latest && task->id < latest->id))
            continue;
        latest = task;
    }
    if (!retry_only || !latest)
        return latest;
    for (const auto &message : state.communications.messages) {
        const auto *task = std::get_if<CommandTask>(&message.payload);
        if (!task)
            continue;
        const bool newer_child_failed = task->parent_task == latest->id &&
            (message.status == DeliveryStatus::Lost || message.status == DeliveryStatus::Expired ||
             message.status == DeliveryStatus::RecipientUnavailable);
        const bool root_failed = task->id == latest->id &&
            (message.status == DeliveryStatus::Lost || message.status == DeliveryStatus::Expired ||
             message.status == DeliveryStatus::RecipientUnavailable);
        if (newer_child_failed || root_failed)
            return latest;
    }
    const auto *runtime = Runtime(state, latest->recipient);
    if (runtime) {
        const auto received = std::ranges::find(runtime->orders, latest->id, &CommandTask::id);
        if (received != runtime->orders.end() && received->status == TaskStatus::Failed)
            return latest;
    }
    return nullptr;
}
} // namespace

namespace detail {
bool StaffGroupDirective(StaffDirective directive) {
    return (directive >= GroupLine && directive <= Release) || directive == DrawnFront;
}
bool StaffLeafDirective(StaffDirective directive) {
    return (directive >= RegimentAssignment && directive <= RegimentRelease) || directive == RegimentFront;
}
} // namespace detail

NodeId StaffReserveRegiment(const CommandState &state, NodeId group) {
    const CommandTask *reserve = nullptr;
    const auto *node = FindNode(state.hierarchy, group);
    if (node)
        for (const auto child : node->children)
            if (const auto *task = ActiveReserve(state, child); task && (!reserve || task->id > reserve->id))
                reserve = task;
    return reserve ? reserve->recipient : NodeId{};
}

bool StaffTaskAddress(const CommandHierarchy &hierarchy, const CommandTask &task) {
    const auto *sender = FindNode(hierarchy, task.issuer);
    const auto *recipient = FindNode(hierarchy, task.recipient);
    if (!sender || !recipient || sender->team != recipient->team || !task.author ||
        task.priority != PlayerOrderPriority)
        return false;
    const auto directive = task.staff_directive;
    if (directive == DrawnFront || directive == RegimentFront) {
        if (task.supersede_player_orders_through)
            return false;
        if (task.addressed_regiment &&
            (directive != RegimentFront || task.addressed_regiment != recipient->regiment ||
             task.front_assignments.size() != 1 || !task.front_assignments.front().explicit_address))
            return false;
        const auto slots_owned = [&] {
            return std::ranges::all_of(task.front_assignments, [&](const auto &slot) {
                const auto *leaf = RegimentNode(hierarchy, slot.regiment);
                return leaf && UnderCommand(hierarchy, *leaf, recipient->id);
            });
        };
        if (task.front)
            return directive == DrawnFront && sender == recipient &&
                recipient->level != Level::Regiment && !task.parent_task && slots_owned();
        return task.parent_task && recipient->parent == sender->id && !task.front_assignments.empty() &&
            ((directive == RegimentFront) == (recipient->level == Level::Regiment)) && slots_owned();
    }
    if (task.addressed_regiment) {
        const auto *address = RegimentNode(hierarchy, task.addressed_regiment);
        if (!address || !UnderCommand(hierarchy, *address, recipient->id))
            return false;
    }
    if (detail::StaffLeafDirective(directive))
        return sender->level == Level::Group && recipient->level == Level::Regiment &&
               recipient->parent == sender->id && task.parent_task &&
               (directive != RegimentFocus || task.intent.target_regiment);
    if (task.parent_task || recipient->level != Level::Group ||
        !detail::StaffGroupDirective(directive) ||
        (NeedsEnemy(directive) && !task.intent.target_regiment))
        return false;
    if (task.intent.target_command) {
        const auto *preferred = FindNode(hierarchy, task.intent.target_command);
        if (!preferred || preferred->level != Level::Regiment || preferred->parent != recipient->id)
            return false;
    }
    const bool local = directive < GeneralAdvanceLine || directive == Release ||
                       directive == HoldScope || directive == AttackScope;
    if (sender->level == Level::Group)
        return sender == recipient && local;
    if (sender->level == Level::Part)
        return recipient->parent == sender->id && local;
    return sender->level == Level::Army && directive >= GeneralAdvanceLine &&
           UnderCommand(hierarchy, *recipient, sender->id);
}

FrontPlan PreviewFrontOrder(const World &world, UnitId officer, const FrontOrder &order) {
    const auto *scope = PlayerStaff(world, officer);
    if (!world.scenario.rules.tactical_command || !scope)
        return {.reason = "No authority to draw a front for this command."};
    return detail::BuildFrontPlan(world, *scope, order);
}

std::optional<Command> MakeFrontOrder(const World &world, UnitId officer, const FrontOrder &order) {
    const auto *scope = PlayerStaff(world, officer);
    if (!scope || !world.scenario.rules.tactical_command ||
        !detail::BuildFrontPlan(world, *scope, order).accepted)
        return {};
    Command input;
    input.kind = CommandKind::IssueCommandTask;
    input.unit = officer;
    auto &task = input.command_task;
    task.issuer = task.recipient = scope->id;
    task.author = scope->commander;
    task.action = order.withdraw ? TaskKind::Withdraw : TaskKind::Defend;
    task.priority = PlayerOrderPriority;
    task.staff_directive = StaffDirective::DrawnFront;
    task.intent.objective_position = order.vertices.front();
    task.intent.objective_radius_m = std::clamp(order.tolerance_m, 1.f, 3.f);
    task.front = order;
    return input;
}

std::vector<Command> PlanStaffOrders(const World &world, UnitId officer, StaffDirective directive,
                                     RegimentId selected, std::optional<Vec3> point, RegimentId enemy,
                                     std::span<const NodeId> unavailable_groups) {
    const auto *sender = PlayerStaff(world, officer);
    if (!sender || (NeedsPoint(directive) && (!point || !Finite(*point))))
        return {};
    const auto &state = *world.command_state;
    const auto &hierarchy = state.hierarchy;
    const auto *leaf = RegimentNode(hierarchy, selected);
    const auto *chosen = leaf ? FindNode(hierarchy, leaf->parent) : nullptr;
    if (sender->level == Level::Group)
        chosen = sender;
    if (chosen && !UnderCommand(hierarchy, *chosen, sender->id))
        return {};
    if (directive == Retry) {
        const auto *last = LatestDispatch(state, sender->id, chosen ? chosen->id : NodeId{}, true);
        if (!last && sender->level == Level::Army &&
            (!chosen || !LatestDispatch(state, sender->id, chosen->id, false)))
            last = LatestDispatch(state, sender->id, {}, true);
        if (!last)
            return {};
        const auto *last_leaf = FindNode(hierarchy, last->intent.target_command);
        const auto members = OwnedRegiments(hierarchy, last->recipient);
        const auto selection = last_leaf ? last_leaf->regiment : members.empty() ? RegimentId{} : members.front();
        if (world.scenario.rules.tactical_command ||
            last->staff_directive == GeneralAllAdvance || last->staff_directive == GeneralReinforce ||
            last->staff_directive == GroupCommitReserve || last->staff_directive == HoldScope ||
            last->staff_directive == HoldWing || last->staff_directive == AttackScope) {
            Command retry;
            retry.kind = CommandKind::IssueCommandTask;
            retry.unit = officer;
            retry.command_task = *last;
            retry.command_task.id = {};
            retry.command_task.created_tick = 0;
            retry.command_task.received_tick.reset();
            return {retry};
        }
        return PlanStaffOrders(world, officer, last->staff_directive, selection,
                               last->intent.objective_position, last->intent.target_regiment);
    }
    if (NeedsEnemy(directive)) {
        const auto *target = FindRegiment(world, enemy);
        if (!Live(target) || target->team == sender->team || target->panic)
            return {};
        const auto sight = BuildSituation(world, hierarchy, sender->id, world.tick);
        if (!sight.value)
            return {};
        const auto contact = std::ranges::find(sight.value->contacts, enemy, &KnownContact::regiment);
        if (contact == sight.value->contacts.end() || contact->allegiance != Allegiance::Enemy)
            return {};
        point = contact->estimated_pose.position;
    } else {
        enemy = {};
    }

    std::vector<const CommandNode *> recipients;
    NodeId reinforcement{};
    const bool scope_order = directive == HoldScope || directive == HoldWing || directive == AttackScope;
    if (directive == GeneralAllAdvance || directive == GeneralReinforce || scope_order) {
        if (!scope_order && sender->level != Level::Army)
            return {};
        if (directive == HoldWing && (sender->level != Level::Army || !chosen))
            return {};
        const auto wing = directive == HoldWing ? ArmyBranch(hierarchy, *chosen, sender->id) : NodeId{};
        for (const auto &node : hierarchy.nodes)
            if (node.level == Level::Group && UnderCommand(hierarchy, node, sender->id) &&
                (!wing || wing == ArmyBranch(hierarchy, node, sender->id)) &&
                std::ranges::find(unavailable_groups, node.id) == unavailable_groups.end() &&
                !OwnedRegiments(hierarchy, node.id).empty())
                recipients.push_back(&node);
        std::ranges::sort(recipients, {}, &CommandNode::id);
        if (directive == GeneralReinforce) {
            const CommandNode *best_group = nullptr;
            float best_distance = 0.f;
            for (const auto *group : recipients) {
                const auto leaf_id = ReserveForSector(world, *group, *point);
                const auto *reserve_leaf = FindNode(hierarchy, leaf_id);
                const auto *regiment = reserve_leaf ? FindRegiment(world, reserve_leaf->regiment) : nullptr;
                if (!Live(regiment) || regiment->panic)
                    continue;
                const float distance = Distance(regiment->pose.position, *point);
                if (!best_group || std::pair(distance, group->id) < std::pair(best_distance, best_group->id)) {
                    best_group = group;
                    best_distance = distance;
                    reinforcement = leaf_id;
                }
            }
            if (!best_group)
                return {};
            recipients = {best_group};
        }
    } else if (chosen) {
        recipients.push_back(chosen);
    }
    const auto *unit = FindUnit(world, officer);
    const auto lateral = Right(unit->pose.yaw);
    std::ranges::sort(recipients, [&](const auto *a, const auto *b) {
        auto wing = [&](const CommandNode &node) {
            const auto situation = BuildSituation(world, hierarchy, node.id, world.tick);
            return situation.value ? Dot(situation.value->own.pose.position, lateral) : 0.f;
        };
        return std::pair(wing(*a), a->id) < std::pair(wing(*b), b->id);
    });

    std::vector<float> wing_widths;
    float total_width = 0.f;
    for (const auto *recipient : recipients) {
        float width = 8.f;
        if (directive == GeneralAllAdvance)
            for (const auto id : OwnedRegiments(hierarchy, recipient->id))
                if (const auto *regiment = FindRegiment(world, id); Live(regiment) && !regiment->panic &&
                    !ActiveReserve(state, RegimentNode(hierarchy, id)->id))
                    width += std::max(3.f, regiment->formation.columns * regiment->formation.spacing_m) + 3.f;
        wing_widths.push_back(width);
        total_width += width;
    }

    std::vector<Command> result;
    float offset = -total_width / 2.f;
    for (std::size_t i = 0; i < recipients.size(); ++i) {
        const auto *recipient = recipients[i];
        Command packet;
        packet.kind = CommandKind::IssueCommandTask;
        packet.unit = officer;
        auto &task = packet.command_task;
        task.issuer = sender->id;
        task.recipient = recipient->id;
        task.author = sender->commander;
        task.staff_directive = directive;
        task.priority = PlayerOrderPriority;
        task.intent.target_regiment = enemy;
        task.intent.objective_position = point.value_or(unit->pose.position);
        if (directive == GeneralAllAdvance)
            task.intent.objective_position = task.intent.objective_position +
                                             lateral * (offset + wing_widths[i] / 2.f);
        offset += wing_widths[i];
        if (directive == GroupReserve || directive == GroupAssault ||
            directive == GroupAssaultAdvance || directive == GroupAssaultWait ||
            directive == GroupFlankLeft || directive == GroupFlankRight) {
            if (!leaf || leaf->parent != recipient->id || !Live(FindRegiment(world, selected)))
                return {};
            task.intent.target_command = leaf->id;
        }
        if (directive == GroupCommitReserve) {
            task.intent.target_command = StaffReserveRegiment(state, recipient->id);
            if (!task.intent.target_command)
                return {};
        }
        if (directive == GeneralReinforce)
            task.intent.target_command = reinforcement;
        if (world.scenario.rules.tactical_command) {
            if (const auto *address = FindNode(hierarchy, task.intent.target_command))
                task.addressed_regiment = address->regiment;
            else if (directive == Release && leaf && leaf->parent == recipient->id)
                task.addressed_regiment = leaf->regiment;
        }
        if (StaffTaskAddress(hierarchy, task))
            result.push_back(std::move(packet));
    }
    return result;
}

namespace detail {
std::optional<DecisionProposal> ThinkStaffGroup(const World &world, const NavigationService &nav,
                                                 const BrainContext &context) {
    auto prepared = Prepare(context, Level::Group);
    if (!prepared.value || !prepared.value->task ||
        !StaffGroupDirective(prepared.value->task->staff_directive))
        return {};
    const auto &p = *prepared.value;
    const auto &task = *p.task;
    const auto directive = task.staff_directive;
    const auto &state = *world.command_state;
    const bool single = directive == GroupReserve || directive == GroupCommitReserve ||
                        directive == GeneralReinforce;
    const bool protect_reserve = !single && directive != Release;
    struct Member {
        const CommandNode *node;
        const ChildStatus *status;
        const RegimentState *regiment;
    };
    std::vector<Member> members;
    for (const auto &child : context.subordinates) {
        const bool addressed = task.player_revision && task.addressed_regiment == child.regiment;
        if ((single && child.id != task.intent.target_command) ||
            (protect_reserve && !addressed && ActiveReserve(state, child.id)))
            continue;
        const auto status = std::ranges::find(context.children_status, child.id, &ChildStatus::node);
        const auto *regiment = FindRegiment(world, child.regiment);
        if (status != context.children_status.end() && Live(regiment) &&
            (!regiment->panic || directive == Release))
            members.push_back({&child, &*status, regiment});
    }

    const Vec3 center = context.situation->own.pose.position;
    const Vec3 goal = task.intent.objective_position;
    const float yaw = Distance(goal, center) > 2.f ? std::atan2(goal.y - center.y, goal.x - center.x) :
                                                   context.situation->own.pose.yaw;
    const auto lateral = Right(yaw);
    const bool line = directive == GroupLine || directive == GeneralAdvanceLine ||
                      directive == GeneralAllAdvance || directive == GeneralDefend ||
                      directive == GeneralReinforce;
    const bool withdraw = directive == GroupWithdraw || directive == GeneralWithdraw;
    const bool focus = directive == GroupFocusFire;
    const bool assault = directive == GroupAssault || directive == GeneralMainAttack ||
                         directive == GroupAssaultAdvance || directive == GroupAssaultWait ||
                         directive == GroupFlankLeft || directive == GroupFlankRight;
    const bool flank = directive == GroupFlankLeft || directive == GroupFlankRight;
    const NodeId preferred = task.intent.target_command;
    std::ranges::sort(members, [&](const Member &a, const Member &b) {
        const auto key = [&](const Member &m) {
            const float side = Dot(m.status->pose.position - center, lateral);
            return std::tuple(m.node->id != preferred, line || withdraw || flank ? side :
                              Distance(m.status->pose.position, goal), m.node->id);
        };
        return key(a) < key(b);
    });

    const auto finish = [&](TaskStatus status, const char *why) {
        TacticalOption option;
        option.destination = goal;
        option.target_regiment = task.intent.target_regiment;
        option.action = withdraw ? TaskKind::Withdraw : assault ? TaskKind::Attack :
            line ? TaskKind::MoveToArea : TaskKind::HoldArea;
        const auto state = status == TaskStatus::Failed ? FsmState::Failed :
            status == TaskStatus::Completed ? FsmState::Complete : withdraw ? FsmState::Withdrawing :
            assault ? FsmState::Attacking : line ? FsmState::Deploying : FsmState::Holding;
        return Finish(context, p, state, status, option, why);
    };
    if (!p.new_task && !context.previous_subordinate_tasks.empty()) {
        bool ended = true, failed = false;
        const auto *assigned_enemy = FindRegiment(world, task.intent.target_regiment);
        const bool objective_cleared = task.intent.target_regiment &&
            (!Live(assigned_enemy) || assigned_enemy->panic);
        for (const auto &child : context.previous_subordinate_tasks) {
            std::optional<DeliveryStatus> delivery;
            for (const auto &message : state.communications.messages) {
                const auto *envelope = std::get_if<CommandTask>(&message.payload);
                if (envelope && envelope->id == child.id) {
                    delivery = message.status;
                    break;
                }
            }
            if (delivery == DeliveryStatus::Queued || delivery == DeliveryStatus::InTransit) {
                ended = false;
                continue;
            }
            if (delivery && delivery != DeliveryStatus::Delivered) {
                failed = true;
                continue;
            }
            const auto *recipient = Runtime(state, child.recipient);
            const auto *leaf = FindNode(state.hierarchy, child.recipient);
            const auto *regiment = leaf ? FindRegiment(world, leaf->regiment) : nullptr;
            if (!Live(regiment) || !recipient) {
                failed = true;
                continue;
            }
            const auto received = std::ranges::find(recipient->orders, child.id, &CommandTask::id);
            const auto *target = FindRegiment(world, child.intent.target_regiment);
            if (directive == Release || objective_cleared ||
                (child.intent.target_regiment && (!Live(target) || target->panic)) ||
                (assault && child.action == TaskKind::Reserve))
                continue;
            if (received == recipient->orders.end() || received->status == TaskStatus::Failed ||
                received->status == TaskStatus::Cancelled) {
                failed = true;
                continue;
            }
            if (received->status == TaskStatus::Completed)
                continue;
            const bool at_post = recipient->memory.active_task == child.id &&
                Distance(regiment->pose.position, child.intent.objective_position) <=
                    child.intent.objective_radius_m;
            if ((line || child.action == TaskKind::Support) && at_post)
                continue;
            ended = false;
        }
        const bool standing = directive == GeneralDefend || directive == HoldScope ||
                              directive == HoldWing || directive == GroupReserve || focus;
        if (ended && (failed || !standing || objective_cleared))
            return finish(failed ? TaskStatus::Failed : TaskStatus::Completed,
                          failed ? "Some regiments could not execute the staff directive." :
                                   "Staff directive completed.");
        auto result = finish(TaskStatus::Active, "Regiments are executing the staff directive.");
        result.subordinate_tasks.assign(context.previous_subordinate_tasks.begin(),
                                        context.previous_subordinate_tasks.end());
        for (auto &child : result.subordinate_tasks) {
            child.id = {};
            child.received_tick.reset();
        }
        return result;
    }
    if (members.empty())
        return finish(TaskStatus::Failed, single ? "The dispatched reserve is no longer available." :
                                                  "No available regiments.");
    if (p.new_task && task.intent.target_command && !single &&
        (assault || flank) && members.front().node->id != preferred)
        return finish(TaskStatus::Failed, "The assigned assault regiment is not available.");

    auto result = finish(TaskStatus::Active, "Staff directive forwarded to the assigned regiments.");
    const auto assigned = task.intent.target_regiment;
    const auto *enemy = FindRegiment(world, assigned);
    if (assigned && (!Live(enemy) || enemy->panic))
        return finish(TaskStatus::Failed, "The assigned enemy is no longer available.");
    float breadth = 0.f;
    for (const auto &member : members)
        breadth += member.status->width_m + 3.f;
    float offset = -breadth / 2.f;

    for (std::size_t i = 0; i < members.size(); ++i) {
        const auto &member = members[i];
        const auto post = member.status->pose.position;
        const auto lane = goal + lateral * (offset + (member.status->width_m + 3.f) / 2.f);
        offset += member.status->width_m + 3.f;
        auto child = ChildTask(context, p, *member.node, TaskKind::HoldArea, post);
        child.priority = PlayerOrderPriority;
        child.staff_directive = RegimentAssignment;
        child.intent.objective_radius_m = 2.f;
        if (directive == Release) {
            child.staff_directive = RegimentRelease;
        } else if (directive == HoldScope || directive == HoldWing) {
            child.staff_directive = RegimentHoldPost;
            child.intent.purpose = "Hold the current post";
        } else if (line) {
            child.action = TaskKind::Defend;
            if (directive == GroupLine || directive == GeneralAdvanceLine || directive == GeneralAllAdvance)
                child.staff_directive = RegimentAdvanceLine;
            child.intent.objective_position = lane;
            child.intent.purpose = directive == GeneralReinforce ? "Reinforce assigned sector from reserve" :
                                                                  "Assigned line sector";
        } else if (withdraw) {
            child.action = TaskKind::Withdraw;
            child.intent.objective_position = lane;
        } else if (directive == GroupReserve) {
            child.action = TaskKind::Reserve;
            child.staff_directive = RegimentReserve;
            child.intent.purpose = "Reserve at current post";
        } else if (focus || (assault && i == 1 && directive != GroupAssaultAdvance &&
                             directive != GroupAssaultWait && HasRanged(world, *member.regiment))) {
            if (!HasRanged(world, *member.regiment))
                continue;
            child.intent.target_regiment = assigned;
            child.staff_directive = RegimentFocus;
            child.intent.purpose = assault ? "Second regiment: covering fire" : "Fire at the assigned enemy";
        } else if ((assault && i == 0) || directive == GroupAttackNearest || directive == AttackScope ||
                   directive == GroupCommitReserve) {
            const KnownContact *nearest = nullptr;
            if (!assigned) {
                for (const auto &contact : context.situation->contacts) {
                    const auto *candidate = FindRegiment(world, contact.regiment);
                    if (contact.allegiance != Allegiance::Enemy || contact.confidence <= 0 ||
                        !Live(candidate) || candidate->panic ||
                        (nearest && std::pair(Distance(post, nearest->estimated_pose.position), nearest->regiment) <=
                                    std::pair(Distance(post, contact.estimated_pose.position), contact.regiment)))
                        continue;
                    if (FindAttackRoute(nav, world, *member.regiment, contact.estimated_pose,
                                        contact.regiment).status == Status::Ok)
                        nearest = &contact;
                }
                if (!nearest)
                    continue;
            }
            child.action = flank ? TaskKind::Flank : TaskKind::Attack;
            if (assault)
                child.staff_directive = RegimentAssault;
            child.intent.purpose = flank ? "Lead regiment: flank" : "Assault regiment";
            child.intent.target_regiment = nearest ? nearest->regiment : assigned;
            child.intent.objective_position = nearest ? nearest->estimated_pose.position : goal;
            child.authority.may_pursue = true;
            if (flank) {
                const auto flank_side = Right(enemy->pose.yaw) *
                    (directive == GroupFlankLeft ? -1.f : 1.f);
                const auto side_goal = goal + flank_side * (8.f + .5f * member.status->width_m);
                child.intent.flank_waypoint = Pose{side_goal, std::atan2(goal.y - side_goal.y,
                                                                        goal.x - side_goal.x)};
            }
        } else if (assault && i == 1 && directive != GroupAssaultWait) {
            child.action = TaskKind::Support;
            child.intent.target_command = members.front().node->id;
            child.intent.objective_position = goal - Forward(yaw) * (directive == GroupAssaultAdvance ? 3.f : 10.f) +
                                              lateral * (member.status->width_m + 3.f);
            child.intent.purpose = directive == GroupAssaultAdvance ? "Second regiment: advance beside the assault" :
                                                                     "Second regiment: positional support";
        } else {
            child.action = TaskKind::Reserve;
            child.staff_directive = RegimentReserve;
            child.intent.purpose = "Hold in reserve";
        }
        result.subordinate_tasks.push_back(std::move(child));
    }
    if (result.subordinate_tasks.empty())
        return finish(TaskStatus::Failed, "No eligible regiment can execute the directive.");
    return result;
}
} // namespace detail
} // namespace battle::command
