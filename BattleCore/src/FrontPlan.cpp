#include "FrontPlanInternal.h"
#include "CommandBrainCommon.h"
#include "battle/Formation.h"
#include "battle/command/Services.h"
#include <array>
#include "battle/World.h"
#include <tuple>

namespace battle::command::detail {
namespace {
constexpr size_t MaxVertices = 16;
constexpr size_t MaxFrontRegiments = 128;
constexpr float MinSegmentM = 2.f;
constexpr float MaxFrontLengthM = 1024.f;
constexpr float FrontClearanceM = 1.f;

float Cross(Vec3 a, Vec3 b) { return a.x * b.y - a.y * b.x; }
float HorizontalLength(Vec3 v) { return std::hypot(v.x, v.y); }

bool SegmentsMeet(Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
    const auto side = [](Vec3 u, Vec3 v, Vec3 p) { return Cross(v - u, p - u); };
    const auto straddles = [](float p, float q) {
        return (p <= 0.f && q >= 0.f) || (p >= 0.f && q <= 0.f);
    };
    return std::max(std::min(a.x, b.x), std::min(c.x, d.x)) <=
               std::min(std::max(a.x, b.x), std::max(c.x, d.x)) &&
           std::max(std::min(a.y, b.y), std::min(c.y, d.y)) <=
               std::min(std::max(a.y, b.y), std::max(c.y, d.y)) &&
           straddles(side(a, b, c), side(a, b, d)) && straddles(side(c, d, a), side(c, d, b));
}

bool Under(const CommandHierarchy &h, const CommandNode &leaf, NodeId scope, bool &reserve) {
    for (auto *node = &leaf; node; node = FindNode(h, node->parent)) {
        if (node->id == scope)
            return true;
        reserve |= node->sector_role == SectorRole::Reserve;
    }
    return false;
}

struct Segment {
    Vec3 begin, end;
    float start_m{}, length_m{}, yaw{};
    Vec3 At(float metres) const { return begin + (end - begin) * (metres / length_m); }
};

struct Member {
    const RegimentState *regiment;
    FormationFootprint footprint;
    float projection{};
    bool reserve{};
    const FrontPlacement *placement{};
};

struct Run {
    uint32_t segment{};
    float begin{}, end{};
    const char *reason{};
};

bool StaticFit(const World &world, Pose pose, FormationFootprint footprint) {
    return (!world.scenario.field_bounds || StationInBounds(*world.scenario.field_bounds, pose, footprint)) &&
        FormationTerrainFits(world, pose, footprint);
}

std::pair<float, float> Project(const Segment &segment, Vec3 point) {
    const Vec3 offset = point - segment.begin;
    const Vec3 delta = segment.end - segment.begin;
    const float fraction = std::clamp((offset.x * delta.x + offset.y * delta.y) /
        (segment.length_m * segment.length_m), 0.f, 1.f);
    const float local = fraction * segment.length_m;
    return {HorizontalLength(segment.At(local) - point), segment.start_m + local};
}

const CommandTask *PreviousFront(const CommandState &state, NodeId scope) {
    const CommandTask *previous = nullptr;
    const auto runtime = std::ranges::find(state.nodes, scope, &NodeRuntime::node);
    if (runtime != state.nodes.end())
        for (const auto &task : runtime->orders)
            if (task.front && !task.front_assignments.empty() &&
                (!previous || NewerAssignment(task, *previous)))
                previous = &task;
    for (const auto &message : state.communications.messages) {
        const auto *task = std::get_if<CommandTask>(&message.payload);
        if (!task || !task->front || task->recipient != scope || task->front_assignments.empty() ||
            (message.status != DeliveryStatus::Queued && message.status != DeliveryStatus::InTransit &&
             message.status != DeliveryStatus::Delivered))
            continue;
        if (!previous || NewerAssignment(*task, *previous))
            previous = task;
    }
    return previous;
}
} // namespace

bool ValidFrontOrder(const FrontOrder &order) {
    const auto &points = order.vertices;
    if (points.empty() || points.size() > MaxVertices || order.gaps.size() > MaxVertices ||
        order.arrows.size() >= MaxVertices || unsigned(order.enemy_side) > unsigned(FrontSide::Right) ||
        !std::isfinite(order.tolerance_m) || order.tolerance_m < 0.f || order.tolerance_m > 12.f)
        return false;
    const auto point_ok = [](Vec3 point) {
        return Finite(point) && std::abs(point.x) <= 100000.f && std::abs(point.y) <= 100000.f &&
            std::abs(point.z) <= 10000.f;
    };
    if (!std::ranges::all_of(points, point_ok) ||
        (order.reserve_area && !point_ok(*order.reserve_area)) || order.reserve_regiments.size() > MaxFrontRegiments)
        return false;
    auto reserve = order.reserve_regiments;
    std::ranges::sort(reserve);
    if ((!reserve.empty() && !reserve.front()) || std::ranges::adjacent_find(reserve) != reserve.end())
        return false;
    const auto segments = std::max<size_t>(1, points.size() - 1);
    if ((order.withdraw && !order.arrows.empty()) || order.placements.size() > MaxFrontRegiments)
        return false;
    std::vector<RegimentId> placements;
    for (const auto &placement : order.placements) {
        if (!placement.regiment || placement.segment >= segments || !std::isfinite(placement.fraction) ||
            placement.fraction < 0.f || placement.fraction > 1.f ||
            std::ranges::binary_search(reserve, placement.regiment))
            return false;
        placements.push_back(placement.regiment);
    }
    std::ranges::sort(placements);
    if (std::ranges::adjacent_find(placements) != placements.end())
        return false;
    std::array<bool, MaxVertices> arrows{};
    for (const auto &arrow : order.arrows) {
        if (arrow.segment >= segments || !point_ok(arrow.target) || arrows[arrow.segment])
            return false;
        arrows[arrow.segment] = true;
    }
    for (const auto &gap : order.gaps)
        if (gap.segment >= segments || !std::isfinite(gap.begin) || !std::isfinite(gap.end) ||
            gap.begin < 0.f || gap.end > 1.f || gap.begin >= gap.end)
            return false;
    float length = 0.f;
    for (size_t i = 1; i < points.size(); ++i) {
        const auto next = points[i] - points[i - 1];
        const float span = HorizontalLength(next);
        if (span < MinSegmentM)
            return false;
        length += span;
        if (i > 1) {
            const auto prior = points[i - 1] - points[i - 2];
            if (Cross(prior, next) == 0.f && Dot(prior, next) < 0.f)
                return false;
        }
        for (size_t j = 1; j + 1 < i; ++j)
            if (SegmentsMeet(points[i - 1], points[i], points[j - 1], points[j]))
                return false;
    }
    return length <= MaxFrontLengthM;
}

FrontPlan BuildFrontPlan(const World &world, const CommandNode &scope, const FrontOrder &order) {
    FrontPlan result;
    if (!ValidFrontOrder(order)) {
        result.reason = "Front geometry has an invalid point, interval, crossing or length.";
        return result;
    }
    const auto &state = *world.command_state;
    const auto &hierarchy = state.hierarchy;
    std::vector<Member> members;
    float breadth = 0.f;
    for (const auto id : order.reserve_regiments) {
        const auto node = std::ranges::find(hierarchy.nodes, id, &CommandNode::regiment);
        bool reserve = false;
        if (node == hierarchy.nodes.end() || !Under(hierarchy, *node, scope.id, reserve)) {
            result.reason = "A designated reserve is outside this command.";
            return result;
        }
    }
    for (const auto &node : hierarchy.nodes) {
        if (node.level != Level::Regiment || !node.commander)
            continue;
        bool reserve = false;
        if (!Under(hierarchy, node, scope.id, reserve))
            continue;
        reserve |= std::ranges::find(order.reserve_regiments, node.regiment) != order.reserve_regiments.end();
        const auto placed = std::ranges::find(order.placements, node.regiment, &FrontPlacement::regiment);
        const auto *placement = placed != order.placements.end() ? &*placed : nullptr;
        const auto *regiment = FindRegiment(world, node.regiment);
        if (!regiment || regiment->units.empty() || regiment->panic ||
            (!placement && (HasPersonalOrder(*regiment) || regiment->following_officer)))
            continue;
        if (placement)
            reserve = false;
        auto footprint = Footprint(*regiment);
        if (members.size() == MaxFrontRegiments || footprint.width_m <= 0.f || footprint.depth_m <= 0.f) {
            result.reason = "Front exceeds the supported command capacity or formation dimensions.";
            return result;
        }
        if (!reserve)
            breadth += footprint.width_m + FrontClearanceM;
        members.push_back({regiment, footprint, 0.f, reserve, placement});
    }
    const auto explicit_count = std::ranges::count_if(members, [](const auto &member) { return member.placement; });
    if (members.empty() || size_t(explicit_count) != order.placements.size()) {
        result.reason = "A designated regiment is unavailable or outside this command.";
        return result;
    }

    auto points = order.vertices;
    const float normal_sign = order.enemy_side == FrontSide::Left ? 1.f : -1.f;
    if (points.size() == 1) {
        const auto officer = std::ranges::find(world.officers, scope.commander, &OfficerSpec::id);
        const auto *unit = officer == world.officers.end() ? nullptr : FindUnit(world, officer->unit);
        const float yaw = unit ? unit->pose.yaw : members.front().regiment->pose.yaw;
        const auto half = Right(yaw) * (-normal_sign * .5f * std::clamp(breadth, 4.f, MaxFrontLengthM));
        const auto center = points.front();
        points = {center - half, center + half};
    }

    std::vector<Segment> segments;
    float length = 0.f;
    for (size_t i = 1; i < points.size(); ++i) {
        const auto delta = points[i] - points[i - 1];
        const float span = HorizontalLength(delta);
        const float yaw = std::atan2(normal_sign * delta.x, -normal_sign * delta.y);
        segments.push_back({points[i - 1], points[i], length, span, yaw});
        length += span;
    }

    std::vector<Run> runs;
    for (uint32_t i = 0; i < segments.size(); ++i) {
        const auto &segment = segments[i];
        std::vector<float> marks{0.f, segment.length_m};
        for (float mark = 1.f; mark < segment.length_m; mark += 1.f)
            marks.push_back(mark);
        for (const auto &gap : order.gaps)
            if (gap.segment == i) {
                marks.push_back(gap.begin * segment.length_m);
                marks.push_back(gap.end * segment.length_m);
            }
        std::ranges::sort(marks);
        marks.erase(std::unique(marks.begin(), marks.end()), marks.end());
        for (size_t j = 1; j < marks.size(); ++j) {
            const float center = .5f * (marks[j - 1] + marks[j]);
            const float fraction = center / segment.length_m;
            const bool corridor = std::ranges::any_of(order.gaps, [&](const auto &gap) {
                return gap.segment == i && gap.begin < fraction && fraction < gap.end;
            });
            const char *reason = corridor ? "Reserved passage" :
                StaticFit(world, {segment.At(center), segment.yaw}, {marks[j] - marks[j - 1], .75f}) ?
                    nullptr : "Blocked by terrain or field limits";
            if (!runs.empty() && runs.back().segment == i && runs.back().reason == reason)
                runs.back().end = marks[j];
            else
                runs.push_back({i, marks[j - 1], marks[j], reason});
        }
    }

    for (const auto &run : runs) {
        const auto &segment = segments[run.segment];
        result.intervals.push_back({run.segment, segment.At(run.begin), segment.At(run.end),
                                    !run.reason, run.reason ? run.reason : ""});
        if (!run.reason)
            result.uncovered_m += run.end - run.begin;
    }
    if (result.uncovered_m == 0.f) {
        result.reason = "No passable frontage.";
        return result;
    }

    for (auto &member : members) {
        if (member.placement) {
            const auto &segment = segments[member.placement->segment];
            member.projection = segment.start_m + segment.length_m * member.placement->fraction;
            continue;
        }
        std::pair<float, float> projection{std::numeric_limits<float>::max(), 0.f};
        for (const auto &segment : segments)
            projection = std::min(projection, Project(segment, member.regiment->pose.position));
        member.projection = projection.second;
    }
    std::ranges::sort(members, {}, [](const Member &member) {
        return std::tuple(member.reserve, member.projection, member.regiment->id);
    });

    std::vector<FormationBlock> occupied;
    const auto fits = [&](const Member &member, Pose post) {
        return StaticFit(world, post, member.footprint) &&
            std::ranges::none_of(occupied, [&](const auto &block) {
                return RectanglesOverlap(post, member.footprint, block.pose, block.footprint);
            });
    };
    const auto *previous = PreviousFront(state, scope.id);
    float cursor = 0.f;
    std::vector<const Member *> second_line;
    for (auto position = members.begin(); position != members.end(); ++position) {
        const auto &member = *position;
        if (member.reserve) {
            second_line.push_back(&member);
            continue;
        }
        const float half = member.footprint.width_m * .5f;
        const float spare = std::max(0.f, length - breadth);
        const auto next_placement = std::find_if(position + 1, members.end(),
            [](const auto &next) { return next.placement != nullptr; });
        const float end_before = next_placement == members.end() ? length :
            next_placement->projection - next_placement->footprint.width_m * .5f - FrontClearanceM;
        const float preferred = member.placement ? member.projection :
            std::min(member.projection, cursor + half + spare);
        float best_cost = std::numeric_limits<float>::max(), best_end = 0.f;
        std::optional<FrontAssignment> assignment;
        for (const auto &run : runs) {
            if (run.reason || (member.placement && member.placement->segment != run.segment))
                continue;
            const auto &segment = segments[run.segment];
            const float lo = std::max(run.begin, cursor - segment.start_m) + half;
            const float hi = std::min(run.end, end_before - segment.start_m) - half;
            if (lo > hi)
                continue;
            auto at = std::clamp(preferred - segment.start_m, lo, hi);
            const FrontAssignment *retain = nullptr;
            if (!member.placement && previous && size_t(run.segment) + 1 < order.vertices.size() &&
                size_t(run.segment) + 1 < previous->front->vertices.size() &&
                order.enemy_side == previous->front->enemy_side &&
                order.vertices[run.segment] == previous->front->vertices[run.segment] &&
                order.vertices[run.segment + 1] == previous->front->vertices[run.segment + 1]) {
                const auto old = std::ranges::find(previous->front_assignments, member.regiment->id,
                                                  &FrontAssignment::regiment);
                if (old != previous->front_assignments.end() && !old->reserve && old->segment == run.segment) {
                    const auto prior = Project(segment, old->post.position).second - segment.start_m;
                    if (prior >= lo && prior <= hi &&
                        Distance(old->post.position, segment.At(prior)) <= order.tolerance_m &&
                        fits(member, old->post)) {
                        at = prior;
                        retain = &*old;
                    }
                }
            }
            const auto try_post = [&](float distance, float offset) {
                const auto post = retain ? retain->post :
                    Pose{segment.At(distance) - Forward(segment.yaw) * offset, segment.yaw};
                if (!fits(member, post))
                    return;
                const float along = segment.start_m + distance;
                if (member.placement && std::abs(along - preferred) > order.tolerance_m)
                    return;
                const float cost = retain ? -1.f : std::abs(along - preferred) + offset;
                if (cost >= best_cost)
                    return;
                assignment = FrontAssignment{member.regiment->id, run.segment, post, false, {}, {},
                                             member.placement != nullptr};
                if (const auto arrow = std::ranges::find(order.arrows, run.segment, &FrontArrow::segment);
                    !order.defend && arrow != order.arrows.end()) {
                    const auto goal = arrow->target + (segment.At(distance) -
                        segment.At(segment.length_m * .5f));
                    if (Dot(goal - post.position, Forward(post.yaw)) > 1.f &&
                        StaticFit(world, {goal, post.yaw}, member.footprint))
                        assignment->advance_goal = goal;
                }
                best_cost = cost;
                best_end = along + half + FrontClearanceM;
            };
            for (float candidate : {at, lo, hi})
                for (float offset : {0.f, order.tolerance_m * .5f, order.tolerance_m})
                    try_post(candidate, offset);
        }
        if (!assignment) {
            if (member.placement) {
                result.reason = "The designated regiment cannot fit on its requested interval.";
                return result;
            }
            second_line.push_back(&member);
            continue;
        }
        cursor = best_end;
        occupied.push_back({assignment->post, member.footprint});
        result.uncovered_m = std::max(0.f, result.uncovered_m - member.footprint.width_m);
        result.assignments.push_back(*assignment);
    }

    for (const auto *member : second_line) {
        const auto segment = std::ranges::find_if(segments, [&](const auto &part) {
            return member->projection <= part.start_m + part.length_m;
        });
        if (segment == segments.end())
            continue;
        const auto point = segment->At(std::clamp(member->projection - segment->start_m, 0.f, segment->length_m));
        const float spacing = std::max(3.f, member->footprint.depth_m) + 3.f;
        Pose post = member->regiment->pose;
        for (float echelon : {0.f, 1.f, 2.f, 3.f}) {
            const float depth = order.reserve_area ? echelon : echelon + 1.f;
            const auto center = order.reserve_area.value_or(point);
            const Pose rear{center - Forward(segment->yaw) * (depth * spacing), segment->yaw};
            if (fits(*member, rear)) {
                post = rear;
                break;
            }
        }
        occupied.push_back({post, member->footprint});
        result.assignments.push_back({member->regiment->id, uint32_t(segment - segments.begin()), post, true, {}});
    }
    result.accepted = !result.assignments.empty();
    return result;
}

void ShapeAutonomousFront(const World &world, const BrainContext &context, DecisionProposal &proposal) {
    const auto kind = [](const CommandTask &task) {
        return !task.player_revision && task.priority < PlayerOrderPriority &&
            (task.action == TaskKind::Defend || task.action == TaskKind::Reserve ||
             task.action == TaskKind::HoldArea || task.action == TaskKind::Withdraw);
    };
    if (proposal.next_memory->task_status != TaskStatus::Active ||
        proposal.subordinate_tasks.empty() || !std::ranges::all_of(proposal.subordinate_tasks, kind))
        return;

    const auto retained = [&](const CommandTask &task) -> const CommandTask * {
        const auto *old = LiveAssignment(context, proposal.source_task, task.recipient);
        return old && old->action == task.action && !old->front_assignments.empty() &&
            Distance(old->intent.objective_position, task.intent.objective_position) <= 3.f &&
            std::ranges::all_of(old->front_assignments, [&](const auto &slot) {
                const auto *regiment = FindRegiment(world, slot.regiment);
                return regiment && StaticFit(world, slot.post, Footprint(*regiment));
            }) ? old : nullptr;
    };
    if (std::ranges::all_of(proposal.subordinate_tasks, [&](const auto &task) { return retained(task); })) {
        for (auto &task : proposal.subordinate_tasks) {
            const auto *old = retained(task);
            task.front_assignments = old->front_assignments;
            task.intent.objective_position = old->intent.objective_position;
        }
        return;
    }

    const Vec3 center = proposal.next_memory->goal;
    const auto contact = Contact(context);
    const Vec3 toward = contact ? contact->estimated_pose.position - center : Vec3{};
    const float yaw = HorizontalLength(toward) > 2.f ? std::atan2(toward.y, toward.x) :
        context.situation->own.pose.yaw;
    float width = 0.f;
    for (const auto &child : context.children_status)
        width += child.width_m + 4.f;
    const auto half = Right(yaw) * (.5f * std::clamp(width, 8.f, MaxFrontLengthM));
    FrontPlan choice;
    size_t frontage = 0;
    for (float depth : {0.f, 6.f}) {
        const auto reference = center - Forward(yaw) * depth;
        FrontOrder order;
        order.vertices = {reference - half, reference + half};
        order.enemy_side = FrontSide::Right;
        order.defend = true;
        auto candidate = BuildFrontPlan(world, *context.node, order);
        const auto covered = size_t(std::ranges::count_if(candidate.assignments,
            [](const auto &slot) { return !slot.reserve; }));
        if (candidate.accepted && (!choice.accepted || covered > frontage)) {
            choice = std::move(candidate);
            frontage = covered;
        }
    }
    const auto &hierarchy = world.command_state->hierarchy;
    for (auto &task : proposal.subordinate_tasks) {
        if (const auto *old = retained(task)) {
            task.front_assignments = old->front_assignments;
            task.intent.objective_position = old->intent.objective_position;
            continue;
        }
        for (const auto &slot : choice.assignments) {
            const auto leaf = std::ranges::find(hierarchy.nodes, slot.regiment, &CommandNode::regiment);
            bool reserve = false;
            if (leaf != hierarchy.nodes.end() && Under(hierarchy, *leaf, task.recipient, reserve))
                task.front_assignments.push_back(slot);
        }
    }
}

std::optional<DecisionProposal> ThinkFront(const World &world, const NavigationService &navigation,
                                           const BrainContext &context) {
    if (!world.scenario.rules.tactical_command || context.node->level == Level::Regiment ||
        std::ranges::none_of(context.orders, [](const auto &task) { return !task.front_assignments.empty(); }))
        return {};
    const auto prepared = Prepare(context, context.node->level);
    if (!prepared.value || !prepared.value->task || prepared.value->task->front_assignments.empty() ||
        !context.node->commander || context.situation->own.panic)
        return {};
    const auto &p = *prepared.value;
    const auto &task = *p.task;
    const auto &hierarchy = world.command_state->hierarchy;
    TacticalOption option;
    option.action = task.action;
    option.destination = task.intent.objective_position;
    const auto relief = ReinforceFront(world, navigation, context, task);
    const auto &slots = relief.assignments;
    const auto at_post = [&](const FrontAssignment &slot) {
        const auto *regiment = FindRegiment(world, slot.regiment);
        return regiment && !regiment->panic &&
            Distance(regiment->pose.position, slot.post.position) <= task.intent.objective_radius_m;
    };
    const bool formed = std::ranges::all_of(slots, [&](const auto &slot) {
        return slot.reserve || at_post(slot);
    });
    const bool supporting = std::ranges::any_of(slots, [&](const auto &slot) {
        return slot.relieves && !at_post(slot);
    });
    auto result = Finish(context, p, supporting ? FsmState::Supporting :
                         formed ? FsmState::Holding : FsmState::Deploying,
                         TaskStatus::Active, option,
                         supporting ? "Reserve dispatched to cover observed pressure on the line." :
                         formed ? "Regiments hold their assigned frontage." :
                                  "Regiments deploy to their assigned frontage.");
    if (relief.unfilled && context.node->parent) {
        SituationReport report;
        report.kind = ReportKind::NeedSupport;
        report.sender = context.node->id;
        report.recipient = context.node->parent;
        report.about_task = task.id;
        report.observed_tick = report.created_tick = context.tick;
        report.situation = *context.situation;
        report.explanation = "Observed pressure needs a reserve with a clear approach.";
        result.reports.push_back(std::move(report));
    }
    for (const auto &child : context.subordinates) {
        std::vector<FrontAssignment> assigned;
        for (const auto &slot : slots) {
            const auto leaf = std::ranges::find(hierarchy.nodes, slot.regiment, &CommandNode::regiment);
            bool reserve = false;
            if (leaf != hierarchy.nodes.end() && Under(hierarchy, *leaf, child.id, reserve))
                assigned.push_back(slot);
        }
        if (assigned.empty() || !child.commander)
            continue;
        const auto &first = assigned.front();
        const bool leaf = child.level == Level::Regiment;
        const auto action = task.action == TaskKind::Withdraw ? TaskKind::Withdraw :
            first.reserve ? TaskKind::Reserve : TaskKind::Defend;
        auto next = ChildTask(context, p, child, action, first.post.position);
        next.priority = task.priority;
        next.authority = {};
        next.intent.objective_radius_m = task.intent.objective_radius_m;
        if (first.relieves)
            next.intent.purpose = "Reserve reinforces the committed seam.";
        if (task.player_revision) {
            next.staff_directive = leaf ? StaffDirective::RegimentFront : StaffDirective::DrawnFront;
            if (leaf && first.explicit_address)
                next.addressed_regiment = first.regiment;
        }
        if (leaf && first.advance_goal) {
            const auto old = LiveAssignment(context, task.id, child.id);
            const bool underway = old && old->intent.objective_position == *first.advance_goal;
            const bool adjacent_ready = at_post(first) && std::ranges::all_of(slots, [&](const auto &slot) {
                return slot.segment != first.segment || slot.reserve || at_post(slot);
            });
            if (underway || adjacent_ready) {
                next.intent.objective_position = *first.advance_goal;
                next.intent.purpose = "Main effort advances from its assigned frontage.";
            }
        }
        next.front_assignments = std::move(assigned);
        result.subordinate_tasks.push_back(std::move(next));
    }
    return result;
}
} // namespace battle::command::detail
