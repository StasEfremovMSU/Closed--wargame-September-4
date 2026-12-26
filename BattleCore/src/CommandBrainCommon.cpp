#include "CommandBrainCommon.h"
#include "FrontPlanInternal.h"
#include "OrderArbitration.h"
#include "battle/Formation.h"
#include "battle/World.h"
#include <array>
#include <map>
#include <set>
#include <tuple>
namespace battle::command::detail {
bool IsAutomaticAreaAttack(const CommandTask &task) {
    return task.action == TaskKind::Attack && !task.intent.target_regiment &&
           !task.intent.target_command && task.authority.may_change_target &&
           task.authority.may_pursue && !task.author && !task.issuer &&
           task.priority < PlayerOrderPriority;
}
Tick Later(Tick a, Tick b) { return b > UINT64_MAX - a ? UINT64_MAX : a + b; }
std::optional<Tick> TaskExpiry(const CommandTask &t, Tick received) {
    auto end = t.expiry_tick;
    if (t.duration_ticks) {
        auto finish =
            Later(t.duration_origin == DurationOrigin::Created ?
                      (t.player_revision ? t.player_revision->tick : t.created_tick)
                                                               : t.received_tick.value_or(received),
                  *t.duration_ticks);
        if (!end || finish < *end)
            end = finish;
    }
    return end;
}
bool NewerAssignment(const CommandTask &a, const CommandTask &b) {
    if (a.player_revision && b.player_revision) {
        if (*a.player_revision != *b.player_revision)
            return *a.player_revision > *b.player_revision;
        // A delivered front can advance to its next phase without new player input.
        return !a.front && !b.front && !a.front_assignments.empty() && !b.front_assignments.empty() &&
            std::tie(a.created_tick, a.id) > std::tie(b.created_tick, b.id);
    }
    return std::tuple(a.player_revision.value_or(IssueRevision{a.created_tick, 0}), a.id) >
           std::tuple(b.player_revision.value_or(IssueRevision{b.created_tick, 0}), b.id);
}
bool ValidTask(const CommandTask &t) {
    if (!t.id || t.id.value == UINT64_MAX || !t.recipient ||
        unsigned(t.action) > unsigned(TaskKind::Reform) ||
        unsigned(t.staff_directive) > unsigned(StaffDirective::RegimentFront) ||
        unsigned(t.status) > unsigned(TaskStatus::Cancelled) ||
        unsigned(t.authority.initiative) > unsigned(InitiativePolicy::Free) ||
        unsigned(t.duration_origin) > unsigned(DurationOrigin::Delivered) ||
        !Finite(t.intent.objective_position) || !std::isfinite(t.intent.objective_radius_m) ||
        t.intent.objective_radius_m < 0 || (t.duration_ticks && *t.duration_ticks > 1000000) ||
        (t.intent.flank_waypoint && (t.action != TaskKind::Flank || !t.intent.target_regiment ||
                                    !Finite(*t.intent.flank_waypoint))) ||
        (t.formation_columns && (*t.formation_columns == 0 || *t.formation_columns > 4096)) ||
        (t.formation_spacing_m &&
         (!std::isfinite(*t.formation_spacing_m) || *t.formation_spacing_m <= 0)))
        return false;
    if ((t.front && (!ValidFrontOrder(*t.front) || t.staff_directive != StaffDirective::DrawnFront)) ||
        (t.staff_directive == StaffDirective::DrawnFront && !t.front && t.front_assignments.empty()) ||
        (t.staff_directive == StaffDirective::RegimentFront && t.front_assignments.size() != 1) ||
        (t.staff_directive != StaffDirective::None && t.staff_directive != StaffDirective::DrawnFront &&
            t.staff_directive != StaffDirective::RegimentFront && !t.front_assignments.empty()) ||
        t.front_assignments.size() > 128)
        return false;
    std::set<RegimentId> slots;
    for (const auto &slot : t.front_assignments)
        if (!slot.regiment || !slots.insert(slot.regiment).second || slot.segment >= 15 ||
            !Finite(slot.post) || (slot.advance_goal && !Finite(*slot.advance_goal)) ||
            (slot.relieves && (slot.reserve || slot.relieves == slot.regiment || t.front)))
            return false;
    if (t.authority.pursuit_limit_m &&
        (!std::isfinite(*t.authority.pursuit_limit_m) || *t.authority.pursuit_limit_m < 0))
        return false;
    if (t.authority.acceptable_loss_fraction &&
        (!std::isfinite(*t.authority.acceptable_loss_fraction) ||
         *t.authority.acceptable_loss_fraction < 0 || *t.authority.acceptable_loss_fraction > 1))
        return false;
    return true;
}
bool ValidTaskTarget(const World &world, const CommandNode &recipient, const CommandTask &task) {
    if (!task.intent.target_regiment)
        return true;
    const auto *target = FindRegiment(world, task.intent.target_regiment);
    if (!target || target->id == recipient.regiment)
        return false;
    return (target->team == recipient.team) == (task.action == TaskKind::Support);
}
StubResult<Prepared> Prepare(const BrainContext &c, Level level) {
    auto invalid = [] {
        return StubResult<Prepared>{StubStatus::InvalidInput, std::nullopt,
                                    "Invalid brain context."};
    };
    if (!c.node || !c.node->id || c.node->level != level || !c.situation ||
        c.situation->observer != c.node->id || c.tick != c.situation->tick ||
        !Finite(c.situation->own.pose) || !Finite(c.situation->rally_point) ||
        (c.node->commander && (!c.profile || c.profile->officer != c.node->commander)))
        return invalid();
    if (c.profile)
        for (float x : {c.profile->tactical_skill, c.profile->initiative, c.profile->discipline,
                        c.profile->aggression, c.profile->caution, c.profile->charisma,
                        c.profile->leadership})
            if (!std::isfinite(x) || x < 0 || x > 1)
                return invalid();
    for (const auto &p : c.situation->contacts)
        if (!Finite(p.estimated_pose) || p.observed_tick > c.tick || !std::isfinite(p.confidence) ||
            p.confidence < 0 || p.confidence > 1 ||
            (p.estimated_strength &&
             (!std::isfinite(*p.estimated_strength) || *p.estimated_strength < 0)))
            return invalid();
    std::set<uint64_t> child_ids;
    for (const auto &n : c.subordinates) {
        if (!n.id || !child_ids.insert(n.id.value).second || n.parent != c.node->id ||
            n.team != c.node->team || !CanCommandLevel(level, n.level) ||
            std::count(c.node->children.begin(), c.node->children.end(), n.id) != 1)
            return invalid();
        auto found = std::find_if(c.children_status.begin(), c.children_status.end(),
                                  [&](const auto &s) { return s.node == n.id; });
        if (found == c.children_status.end() || !Finite(found->pose) ||
            !std::isfinite(found->width_m) || found->width_m <= 0 || found->living > found->initial)
            return invalid();
    }
    if (level != Level::Regiment && child_ids.size() != c.node->children.size())
        return invalid();
    Prepared p;
    if (c.memory)
        p.memory = *c.memory;
    const CommandTask *expired = nullptr;
    const CommandTask *incumbent = nullptr;
    for (const auto &t : c.orders) {
        if (!ValidTask(t) || t.recipient != c.node->id)
            return invalid();
        if (t.status == TaskStatus::Completed || t.status == TaskStatus::Failed ||
            t.status == TaskStatus::Cancelled)
            continue;
        auto end =
            TaskExpiry(t, t.id == p.memory.active_task ? p.memory.task_started_tick : c.tick);
        if (end && *end <= c.tick) {
            if (!expired || t.id == p.memory.active_task)
                expired = &t;
            continue;
        }
        if (t.not_before_tick && *t.not_before_tick > c.tick)
            continue;
        if (t.id == p.memory.active_task)
            incumbent = &t;
        if (!p.task || t.priority > p.task->priority ||
            (t.priority == p.task->priority && NewerAssignment(t, *p.task)))
            p.task = &t;
    }
    if (level == Level::Regiment && c.tactical_command) {
        p.task = ArbitrateRegimentAssignment(c, p, incumbent);
        if (!p.task && !expired)
            p.memory.active_task = {};
    }
    p.new_task = p.task && p.task->id != p.memory.active_task;
    if (p.new_task) {
        p.memory.active_task = p.task->id;
        p.memory.task_started_tick = c.tick;
        p.memory.task_status = TaskStatus::Active;
    }
    if (!p.task && expired) {
        p.expired = true;
        p.memory.active_task = expired->id;
        p.memory.task_status = TaskStatus::Cancelled;
    }
    return {StubStatus::Ready, std::move(p), "Prepared command task."};
}
const CommandTask *LiveAssignment(const BrainContext &c, TaskId parent, NodeId child) {
    const auto found = std::ranges::find_if(c.previous_subordinate_tasks, [&](const auto &task) {
        return task.recipient == child && task.parent_task == parent;
    });
    if (found == c.previous_subordinate_tasks.end() || found->created_tick > c.tick ||
        found->status == TaskStatus::Completed || found->status == TaskStatus::Failed ||
        found->status == TaskStatus::Cancelled)
        return nullptr;
    const auto expiry = TaskExpiry(*found, found->created_tick);
    return expiry && *expiry <= c.tick ? nullptr : &*found;
}

std::optional<Tick> RecentSupportRequest(const BrainContext &c, NodeId child,
                                         const CommandTask *assignment) {
    constexpr Tick SupportRequestLifetime = 100;
    std::optional<Tick> latest;
    for (const auto &report : c.reports)
        if (report.kind == ReportKind::NeedSupport && report.sender == child &&
            report.recipient == c.node->id && report.observed_tick <= c.tick &&
            c.tick - report.observed_tick <= SupportRequestLifetime &&
            (!assignment || !report.about_task || report.about_task == assignment->id) &&
            (!latest || report.observed_tick > *latest))
            latest = report.observed_tick;
    return latest;
}

bool ObservedSectorPressure(const BrainContext &c, const ChildStatus &sector) {
    return sector.melee_engaged || std::ranges::any_of(c.situation->contacts, [&](const auto &contact) {
        return KnownEnemy(c, contact) && contact.source != ObservationSource::Memory &&
            contact.confidence >= .35f && c.tick - contact.observed_tick <= 60 &&
            Distance(sector.formation_center.value_or(sector.pose.position), contact.estimated_pose.position) <= 18.f;
    });
}

NodeId ReadyReserve(const BrainContext &c, NodeId supported, TaskId parent,
                    std::span<const NodeId> unavailable) {
    const auto target = std::ranges::find(c.children_status, supported, &ChildStatus::node);
    if (target == c.children_status.end())
        return {};
    NodeId result;
    std::tuple<bool, float, NodeId> best{true, std::numeric_limits<float>::max(), {}};
    for (const auto &child : c.subordinates) {
        if (child.sector_role != SectorRole::Reserve ||
            std::ranges::find(unavailable, child.id) != unavailable.end())
            continue;
        const auto status = std::ranges::find(c.children_status, child.id, &ChildStatus::node);
        if (status == c.children_status.end() || !status->living || status->panic ||
            status->field_battery || status->melee_engaged)
            continue;
        const auto *old = LiveAssignment(c, parent, child.id);
        const bool committed = old && old->intent.target_command == supported &&
            (old->action == TaskKind::Support || old->action == TaskKind::Defend);
        const auto score = std::tuple(!committed,
            Distance(status->formation_center.value_or(status->pose.position),
                     target->formation_center.value_or(target->pose.position)), child.id);
        if (score < best) {
            best = score;
            result = child.id;
        }
    }
    return result;
}

bool KnownEnemy(const BrainContext &c, const KnownContact &contact) {
    return contact.regiment && contact.allegiance == Allegiance::Enemy &&
           (!contact.team || *contact.team != c.node->team) && contact.confidence > 0 &&
           (!contact.estimated_strength || *contact.estimated_strength > 0);
}

const KnownContact *Contact(const BrainContext &c, RegimentId id, bool enemy) {
    const KnownContact *best = nullptr;
    for (const auto &x : c.situation->contacts) {
        if ((id && x.regiment != id) ||
            x.allegiance != (enemy ? Allegiance::Enemy : Allegiance::Friendly) ||
            (x.team && ((*x.team == c.node->team) == enemy)) || x.confidence <= 0 ||
            (x.estimated_strength && *x.estimated_strength <= 0))
            continue;
        float distance = Distance(c.situation->own.pose.position, x.estimated_pose.position);
        if (!best ||
            distance < Distance(c.situation->own.pose.position, best->estimated_pose.position) ||
            (distance == Distance(c.situation->own.pose.position, best->estimated_pose.position) &&
             x.regiment < best->regiment))
            best = &x;
    }
    return best;
}
const KnownContact *AttackContact(const BrainContext &c, const Prepared &p) {
    return AttackContact(c, p, std::nullopt);
}

const KnownContact *AttackContact(const BrainContext &c, const Prepared &p,
                                  std::optional<float> maximum_distance) {
    if (!p.task)
        return Contact(c);
    const auto &intent = p.task->intent;
    const auto &authority = p.task->authority;
    const auto within_intent = [&](const KnownContact &contact) {
        if (!authority.pursuit_limit_m && !maximum_distance)
            return true;
        const float distance = Distance(intent.objective_position, contact.estimated_pose.position);
        return (!authority.pursuit_limit_m || distance <= *authority.pursuit_limit_m) &&
               (!maximum_distance || distance <= *maximum_distance);
    };
    const auto preferred = authority.may_change_target && !p.new_task && p.memory.target
                               ? p.memory.target : intent.target_regiment;
    if (const auto *assigned = Contact(c, preferred);
        assigned && within_intent(*assigned) &&
        (assigned->source != ObservationSource::Memory || authority.may_pursue))
        return assigned;
    if (!authority.may_change_target)
        return nullptr;
    const KnownContact *nearest = nullptr;
    float best = std::numeric_limits<float>::infinity();
    for (const auto &candidate : c.situation->contacts) {
        if (!candidate.regiment || candidate.allegiance != Allegiance::Enemy ||
            candidate.source != ObservationSource::Direct || !within_intent(candidate) ||
            (candidate.team && *candidate.team == c.node->team) || candidate.confidence <= 0 ||
            (candidate.estimated_strength && *candidate.estimated_strength <= 0))
            continue;
        const float distance = Distance(c.situation->own.pose.position, candidate.estimated_pose.position);
        if (distance < best || (distance == best && nearest && candidate.regiment < nearest->regiment)) {
            best = distance;
            nearest = &candidate;
        }
    }
    return nearest;
}

bool AttackWorthwhile(const BrainContext &c, const KnownContact &target) {
    if (!c.profile || c.profile->initiative <= 0)
        return false;
    std::array<TacticalOption, 2> options;
    options[0].action = TaskKind::HoldArea;
    options[1].action = TaskKind::Attack;
    std::array<float, 3> features{
        float(c.situation->own.living),
        target.estimated_strength.value_or(float(c.situation->own.living)),
        Distance(c.situation->own.pose.position, target.estimated_pose.position)};
    EvaluationRequest request{c.node->level, c.node->id, c.tick, 1, features, options};
    auto scores =
        c.evaluator ? c.evaluator->Evaluate(request) : RulesEvaluatorStub{}.Evaluate(request);
    if (scores.status != StubStatus::Ready || !scores.value || scores.value->size() != 2)
        scores = RulesEvaluatorStub{}.Evaluate(request);
    if (!scores.value || scores.value->size() != 2)
        return false;
    return (*scores.value)[1].utility * (.5f + c.profile->aggression) / (1 + c.profile->caution) >
           (*scores.value)[0].utility;
}
DecisionProposal Finish(const BrainContext &c, Prepared p, FsmState state, TaskStatus status,
                        TacticalOption option, std::string reason) {
    const auto before = c.memory ? *c.memory : BrainMemory{};
    const bool lost_attack_contact = c.node->level == Level::Regiment &&
        before.state == FsmState::Attacking && state != before.state &&
        std::ranges::none_of(c.situation->contacts, [&](const auto &contact) {
            return contact.regiment == before.target && KnownEnemy(c, contact) &&
                   contact.source != ObservationSource::Memory &&
                   (p.task || !c.tactical_command || !c.can_approach || c.can_approach(c.node->id, contact));
        });
    bool emergency = c.situation->own.panic || !c.node->commander || status == TaskStatus::Failed ||
                     status == TaskStatus::Cancelled || status == TaskStatus::Completed ||
                     lost_attack_contact;
    if (!emergency && !p.new_task && c.memory && state != before.state && c.profile &&
        c.tick < Later(before.state_entered_tick, c.profile->minimum_commitment_ticks)) {
        state = before.state;
        option.destination = before.goal;
        option.target_regiment = before.target;
        switch (state) {
        case FsmState::Attacking:
            option.action = TaskKind::Attack;
            break;
        case FsmState::Advancing:
        case FsmState::Deploying:
        case FsmState::Supporting:
            option.action = TaskKind::MoveToArea;
            break;
        default:
            option.action = TaskKind::HoldArea;
            break;
        }
        reason = "Maintain committed decision.";
    }
    bool changed = p.new_task || state != before.state || status != before.task_status ||
                   option.target_regiment != before.target;
    p.memory.state = state;
    p.memory.task_status = status;
    if (state != before.state || p.new_task)
        p.memory.state_entered_tick = c.tick;
    p.memory.target = option.target_regiment;
    p.memory.goal = option.destination;
    p.memory.last_think_tick = c.tick;
    std::map<uint64_t, KnownContact> contacts;
    for (auto x : p.memory.remembered_contacts)
        if (x.observed_tick <= c.tick && c.tick - x.observed_tick <= 100)
            contacts[x.regiment.value] = x;
    for (auto x : c.situation->contacts)
        contacts[x.regiment.value] = x;
    p.memory.remembered_contacts.clear();
    for (auto &[id, x] : contacts) {
        (void)id;
        p.memory.remembered_contacts.push_back(x);
    }
    if (p.memory.remembered_contacts.size() > 64)
        p.memory.remembered_contacts.resize(64);
    if (changed) {
        p.memory.recent_decisions.push_back({c.tick, p.memory.active_task, option, reason});
        if (p.memory.recent_decisions.size() > 64)
            p.memory.recent_decisions.erase(p.memory.recent_decisions.begin());
    }
    DecisionProposal out;
    out.node = c.node->id;
    out.level = c.node->level;
    out.source_task = p.memory.active_task;
    out.explanation = reason;
    if (c.node->level == Level::Regiment) {
        Order order;
        order.recipient = c.node->regiment;
        order.issuer = c.node->commander;
        order.priority = p.task ? p.task->priority : 0;
        order.point = option.destination;
        order.target_regiment = option.target_regiment;
        order.created_tick = c.tick;
        order.delivery_tick = c.tick;
        if (p.task)
            order.expiry_tick = TaskExpiry(*p.task, p.memory.task_started_tick).value_or(0);
        switch (option.action) {
        case TaskKind::Attack:
        case TaskKind::Exploit:
            order.type = OrderType::Attack;
            break;
        case TaskKind::MoveToArea:
        case TaskKind::Screen:
        case TaskKind::Support:
        case TaskKind::Flank:
            order.type = OrderType::MoveTo;
            break;
        case TaskKind::Withdraw:
            order.type = OrderType::Withdraw;
            break;
        case TaskKind::Rally:
            order.type = OrderType::Rally;
            break;
        default:
            order.type = std::ranges::any_of(c.situation->threats, [](const auto &threat) {
                return threat.cavalry_approaching && threat.sector == RelativeSector::Front;
            }) ? OrderType::Brace : OrderType::Hold;
            break;
        }
        out.execution_order = order;
    }
    if (changed && c.node->parent) {
        SituationReport report;
        report.sender = c.node->id;
        report.recipient = c.node->parent;
        report.about_task = p.memory.active_task;
        report.observed_tick = c.tick;
        report.created_tick = c.tick;
        report.situation = *c.situation;
        report.explanation = reason;
        report.kind = status == TaskStatus::Completed ? ReportKind::TaskCompleted
                      : status == TaskStatus::Failed || status == TaskStatus::Cancelled
                          ? ReportKind::CannotExecute
                      : p.new_task ? ReportKind::Acknowledged
                                   : ReportKind::Situation;
        out.reports.push_back(std::move(report));
    }
    out.next_memory = std::move(p.memory);
    return out;
}

bool StationInBounds(const TerrainFieldBounds &bounds, Pose station, FormationFootprint footprint) {
    const auto limit = TerrainFieldInset(bounds, station.yaw, footprint.depth_m * .5f, footprint.width_m * .5f);
    return limit.x > 0.f && limit.y > 0.f && std::abs(station.position.x) <= limit.x &&
        std::abs(station.position.y) <= limit.y;
}

void FitAdvanceStations(std::span<CommandTask> tasks, Pose center, std::span<const ChildStatus> statuses,
                        const DefenseStationCheck &field_check, const StationFootprint &footprint_of,
                        const TerrainFieldBounds *siege_bounds, Level parent) {
    if (!field_check && !siege_bounds)
        return;
    const bool siege_front = siege_bounds && parent == Level::Army;
    struct AdvanceStation {
        CommandTask *task;
        Pose ordered;
        Vec3 current;
        FormationFootprint footprint;
        float allowed;
        std::optional<Vec3> fitted;
    };
    std::vector<AdvanceStation> stations;
    for (auto &task : tasks) {
        if (task.action != TaskKind::MoveToArea)
            continue;
        const auto status = std::ranges::find(statuses, task.recipient, &ChildStatus::node);
        if (status == statuses.end())
            continue;
        const auto footprint = footprint_of ? footprint_of(task.recipient)
                                            : FormationFootprint{status->width_m, status->width_m};
        if (footprint.width_m <= 0.f || footprint.depth_m <= 0.f)
            continue;
        const float allowed = std::max(Distance(task.intent.objective_position, center.position),
                                       task.authority.pursuit_limit_m.value_or(0.f));
        // The wing spans the approach axis even when its officer turns. Individual
        // regiments still need room for their actual formation facing.
        const float yaw = siege_front ? center.yaw : status->pose.yaw;
        stations.push_back({&task, {task.intent.objective_position, yaw},
                            status->formation_center.value_or(status->pose.position), footprint, allowed, {}});
    }
    const auto fits = [&](const AdvanceStation &station, Vec3 point) {
        return siege_bounds ? StationInBounds(*siege_bounds, {point, station.ordered.yaw}, station.footprint)
                            : field_check(station.task->recipient, point);
    };
    if (std::ranges::all_of(stations, [&](const auto &station) {
            return fits(station, station.ordered.position);
        }))
        return;
    const auto in_envelope = [&](const AdvanceStation &station, Vec3 point) {
        return Distance(point, center.position) <= station.allowed + .01f;
    };
    const auto overlaps = [](const AdvanceStation &a, Vec3 point, const AdvanceStation &b, Vec3 other) {
        return RectanglesOverlap({point, a.ordered.yaw}, a.footprint, {other, b.ordered.yaw}, b.footprint) &&
            !RectanglesOverlap(a.ordered, a.footprint, b.ordered, b.footprint);
    };
    const auto scaled = [](Vec3 from, Vec3 to, float scale) { return from + (to - from) * scale; };

    // Wide siege wings can follow one another in depth on a narrow gate approach.
    constexpr float Step = 1.f / 16.f;
    const float minimum_frontage = siege_front ? Step : .25f;
    float setback_step = 4.f;
    if (siege_front)
        for (const auto &station : stations)
            setback_step = std::max(setback_step, station.footprint.depth_m * .5f);
    for (float scale = 1.f - Step; scale >= minimum_frontage; scale -= Step) {
        for (auto &station : stations)
            station.fitted.reset();
        for (auto &station : stations) {
            const auto nominal = scaled(center.position, station.ordered.position, scale);
            for (int rank = 0; rank <= 6; ++rank) {
                const auto point = nominal - Forward(center.yaw) * (setback_step * float(rank));
                if (!in_envelope(station, point) || !fits(station, point))
                    continue;
                if (std::ranges::any_of(stations, [&](const auto &other) {
                        return other.fitted && overlaps(station, point, other, *other.fitted);
                    }))
                    continue;
                station.fitted = point;
                break;
            }
            if (!station.fitted)
                break;
        }
        if (std::ranges::any_of(stations, [](const auto &station) { return !station.fitted; }))
            continue;
        for (const auto &station : stations)
            station.task->intent.objective_position = *station.fitted;
        return;
    }

    // Keep valid orders where the full frontage cannot fit. A revised order
    // still has to clear their endpoints and any neighboring fallback posts.
    for (auto &station : stations)
        station.fitted = fits(station, station.ordered.position)
            ? std::optional{station.ordered.position} : std::nullopt;
    for (auto &station : stations) {
        if (station.fitted)
            continue;
        for (float scale = 1.f - Step; scale >= Step; scale -= Step) {
            const auto point = scaled(station.current, station.ordered.position, scale);
            if (!in_envelope(station, point) || !fits(station, point) ||
                std::ranges::any_of(stations, [&](const auto &other) {
                    return &station != &other && overlaps(station, point, other, other.fitted.value_or(other.current));
                }))
                continue;
            station.fitted = point;
            break;
        }
    }
    if (siege_bounds) {
        // A failed approach reserves the current post. Each advance it blocks
        // becomes another hold, so check that post against the remaining moves.
        std::vector<const AdvanceStation *> holds;
        for (const auto &station : stations)
            if (!station.fitted)
                holds.push_back(&station);
        while (!holds.empty()) {
            const auto *held = holds.back();
            holds.pop_back();
            for (auto &station : stations) {
                if (!station.fitted || !RectanglesOverlap({*station.fitted, station.ordered.yaw}, station.footprint,
                                                          {held->current, held->ordered.yaw}, held->footprint))
                    continue;
                station.fitted.reset();
                holds.push_back(&station);
            }
        }
    }
    for (const auto &station : stations) {
        station.task->intent.objective_position = station.fitted.value_or(station.current);
        if (!station.fitted)
            station.task->action = TaskKind::HoldArea;
    }
}

CommandTask ChildTask(const BrainContext &c, const Prepared &p, const CommandNode &child,
                      TaskKind action, Vec3 point, RegimentId target) {
    CommandTask t;
    t.parent_task = p.memory.active_task;
    t.issuer = c.node->id;
    t.recipient = child.id;
    t.author = c.node->commander;
    t.action = action;
    t.created_tick = c.tick;
    t.intent.objective_position = point;
    t.intent.target_regiment = target;
    t.intent.objective_radius_m = p.task ? p.task->intent.objective_radius_m : 2;
    t.authority = p.task ? p.task->authority : AuthorityLimits{};
    if (!p.task)
        t.authority.initiative = InitiativePolicy::WithinIntent;
    t.priority = p.task ? p.task->priority : 0;
    if (p.task) {
        t.expiry_tick = TaskExpiry(*p.task, p.memory.task_started_tick);
        t.formation_columns = p.task->formation_columns;
        t.formation_spacing_m = p.task->formation_spacing_m;
        t.player_revision = p.task->player_revision;
        if (child.regiment && child.regiment == p.task->addressed_regiment)
            t.addressed_regiment = p.task->addressed_regiment;
    }
    return t;
}
} // namespace battle::command::detail
