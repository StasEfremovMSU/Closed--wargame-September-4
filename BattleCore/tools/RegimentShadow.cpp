#include "battle/RegimentShadow.h"
#include "battle/command/Services.h"
#include "RegimentCampaignMetrics.h"
#include "json.hpp"

#include <chrono>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace battle::regiment_shadow {
namespace {
using namespace command;
using campaign::Mission;
using nlohmann::json;

constexpr Tick TicksPerSecond = 20;
constexpr size_t MaxModelBytes = 1024 * 1024;
constexpr size_t MaxHiddenUnits = 256;

void ReadNumbers(const json &value, std::span<double> destination) {
    if (!value.is_array() || value.size() != destination.size())
        throw std::invalid_argument("Campaign policy numeric array has the wrong length.");
    for (size_t i = 0; i < destination.size(); ++i) {
        if (!value[i].is_number())
            throw std::invalid_argument("Campaign policy needs finite numbers.");
        destination[i] = value[i].get<double>();
        if (!std::isfinite(destination[i]))
            throw std::invalid_argument("Campaign policy needs finite numbers.");
    }
}

std::optional<Mission> MissionOf(const CommandTask &task) {
    switch (task.action) {
    case TaskKind::Attack:
    case TaskKind::Flank:
    case TaskKind::Exploit:
        return Mission::Attack;
    case TaskKind::MoveToArea:
        return task.authority.may_pursue && task.authority.may_change_target
            ? std::optional{Mission::Attack} : std::nullopt;
    case TaskKind::HoldArea:
    case TaskKind::Defend:
    case TaskKind::Screen:
        return Mission::Defend;
    case TaskKind::Support:
        return Mission::Support;
    case TaskKind::Withdraw:
    case TaskKind::Rally:
        return Mission::Withdraw;
    case TaskKind::Reserve:
        return Mission::Reserve;
    default:
        return {};
    }
}

bool EligibleContact(const BrainContext &context, const KnownContact &contact, Allegiance side) {
    return contact.allegiance == side && contact.regiment && contact.confidence > 0 &&
           (!contact.estimated_strength || *contact.estimated_strength > 0) &&
           (!contact.team || (*contact.team == context.node->team) == (side == Allegiance::Friendly));
}

bool Nearer(Vec3 origin, const KnownContact &contact, const KnownContact *current) {
    if (!current)
        return true;
    const auto distance = Distance(origin, contact.estimated_pose.position);
    const auto previous = Distance(origin, current->estimated_pose.position);
    return distance < previous || (distance == previous && contact.regiment < current->regiment);
}

const CommandTask *ActiveAssignment(const RegimentDecisionView &view) {
    const auto &context = view.context;
    if (view.player_authority || !context.node || context.node->level != Level::Regiment ||
        !context.node->commander || !context.profile || !context.situation ||
        context.situation->own.panic || !context.situation->own.living || !view.baseline.source_task ||
        !view.baseline.next_memory || view.baseline.next_memory->task_status != TaskStatus::Active)
        return nullptr;
    const auto task = std::ranges::find(context.orders, view.baseline.source_task, &CommandTask::id);
    if (task == context.orders.end() || task->status != TaskStatus::Active ||
        task->created_tick > context.tick || (task->not_before_tick && *task->not_before_tick > context.tick) ||
        (task->expiry_tick && *task->expiry_tick <= context.tick) ||
        task->priority >= PlayerOrderPriority || task->staff_directive != StaffDirective::None ||
        task->supersede_player_orders_through || !MissionOf(*task))
        return nullptr;
    return &*task;
}

bool WithinPursuit(const CommandTask &task, Vec3 position) {
    return !task.authority.pursuit_limit_m ||
           Distance(task.intent.objective_position, position) <= *task.authority.pursuit_limit_m;
}

bool AllowsInitiative(const CommandTask &task, const OwnForceSummary &own, Tick tick) {
    const auto &authority = task.authority;
    const auto origin = task.duration_origin == DurationOrigin::Created ? task.created_tick :
        task.received_tick.value_or(task.created_tick);
    return task.status == TaskStatus::Active && task.priority < PlayerOrderPriority &&
        task.staff_directive == StaffDirective::None && !task.supersede_player_orders_through &&
        task.created_tick <= tick && (!task.not_before_tick || *task.not_before_tick <= tick) &&
        (!task.expiry_tick || *task.expiry_tick > tick) &&
        (!task.duration_ticks || (tick >= origin && tick - origin < *task.duration_ticks)) &&
        (authority.initiative == InitiativePolicy::WithinIntent || authority.initiative == InitiativePolicy::Free) &&
        (!authority.acceptable_loss_fraction || (own.initial &&
         1.f - float(own.living) / float(own.initial) <= *authority.acceptable_loss_fraction));
}

} // namespace

std::optional<Policy> Policy::Parse(std::string_view contents) noexcept {
    if (contents.empty() || contents.size() > MaxModelBytes)
        return {};
    try {
        const auto model = json::parse(contents);
        if (model.at("schema_version") != 1 || model.at("feature_names") != json(FeatureNames))
            return {};
        const auto &layers = model.at("layers");
        if (!layers.is_array() || layers.size() != 2 || layers.at(0).at("activation") != "relu" ||
            layers.at(1).at("activation") != "linear")
            return {};
        const auto &first = layers.at(0);
        const auto &second = layers.at(1);
        const auto &weights = first.at("weight");
        const auto &output = second.at("weight");
        if (!weights.is_array() || weights.empty() || weights.size() > MaxHiddenUnits ||
            !output.is_array() || output.size() != 1)
            return {};
        Policy policy;
        const auto &normalization = model.at("normalization");
        ReadNumbers(normalization.at("mean"), policy.means_);
        ReadNumbers(normalization.at("scale"), policy.scales_);
        if (std::ranges::any_of(policy.scales_, [](double scale) { return scale <= 0; }))
            return {};
        std::vector<double> biases(weights.size()), output_weights(weights.size());
        ReadNumbers(first.at("bias"), biases);
        ReadNumbers(output.at(0), output_weights);
        ReadNumbers(second.at("bias"), std::span{&policy.output_bias_, 1});
        policy.hidden_.resize(weights.size());
        for (size_t i = 0; i < policy.hidden_.size(); ++i) {
            auto &unit = policy.hidden_[i];
            ReadNumbers(weights[i], unit.weights);
            unit.bias = biases[i];
            unit.output_weight = output_weights[i];
        }
        return policy;
    } catch (...) {
        return {};
    }
}

std::optional<Policy> Policy::Load(const std::filesystem::path &path) noexcept {
    try {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        if (!input)
            return {};
        const auto length = input.tellg();
        if (length <= 0 || length > std::streamoff(MaxModelBytes))
            return {};
        std::string contents(size_t(length), '\0');
        input.seekg(0);
        if (!input.read(contents.data(), std::streamsize(contents.size())))
            return {};
        return Parse(contents);
    } catch (...) {
        return {};
    }
}

std::optional<double> Policy::Score(FeatureVector features) const noexcept {
    for (size_t i = 0; i < features.size(); ++i) {
        features[i] = (features[i] - means_[i]) / scales_[i];
        if (!std::isfinite(features[i]))
            return {};
    }
    double score = output_bias_;
    for (const auto &unit : hidden_) {
        double activation = unit.bias;
        for (size_t i = 0; i < features.size(); ++i)
            activation += features[i] * unit.weights[i];
        if (!std::isfinite(activation))
            return {};
        score += std::max(0., activation) * unit.output_weight;
    }
    return std::isfinite(score) ? std::optional{score} : std::nullopt;
}

FeatureVector Features(const BrainContext &context, const CommandTask &assignment,
                       std::span<const RegimentId> group_children, Action previous, const Candidate &candidate) {
    const auto &situation = *context.situation;
    const auto &own = situation.own;
    const auto position = own.pose.position;
    const auto forward = Forward(own.pose.yaw);
    const auto right = Right(own.pose.yaw);
    const auto objective = assignment.intent.objective_position - position;
    const auto rally = situation.rally_point - position;
    const auto goal = context.memory && !context.memory->recent_decisions.empty()
        ? context.memory->goal - position : Vec3{};
    const auto destination = candidate.destination ? *candidate.destination - position : Vec3{};
    const auto mission = MissionOf(assignment);
    const bool ordered = assignment.status == TaskStatus::Active && assignment.created_tick <= context.tick;
    const auto order_offset = ordered ? objective : Vec3{};
    const KnownContact *enemy = nullptr, *partner = nullptr;
    double enemy_count = 0, enemy_living = 0, army_living = own.living, brigade_living = own.living;
    for (const auto &contact : situation.contacts) {
        if (EligibleContact(context, contact, Allegiance::Enemy)) {
            ++enemy_count;
            enemy_living += contact.estimated_strength.value_or(0);
            if (Nearer(position, contact, enemy))
                enemy = &contact;
        } else if (EligibleContact(context, contact, Allegiance::Friendly)) {
            army_living += contact.estimated_strength.value_or(0);
            if (std::ranges::find(group_children, contact.regiment) != group_children.end()) {
                brigade_living += contact.estimated_strength.value_or(0);
                if (contact.regiment == assignment.intent.target_regiment ||
                    ((!partner || partner->regiment != assignment.intent.target_regiment) &&
                     Nearer(position, contact, partner)))
                    partner = &contact;
            }
        }
    }
    const auto enemy_offset = enemy ? enemy->estimated_pose.position - position : Vec3{};
    const auto enemy_facing = enemy ? Forward(enemy->estimated_pose.yaw) : Vec3{};
    const auto partner_offset = partner ? partner->estimated_pose.position - position : Vec3{};
    const auto state = context.memory ? context.memory->state : FsmState::Idle;
    return {
        double(context.tick) / TicksPerSecond, double(own.living), double(own.initial), own.morale.value_or(0),
        own.fatigue.value_or(0), own.cohesion.value_or(0), double(own.panic), own.ammunition_fraction.value_or(0),
        double(own.under_ranged_fire), enemy_count, enemy_living, enemy ? enemy->estimated_strength.value_or(0) : 0,
        Dot(enemy_offset, forward), Dot(enemy_offset, right), Dot(enemy_facing, forward), Dot(enemy_facing, right),
        brigade_living, army_living, double(partner != nullptr), Dot(partner_offset, forward), Dot(partner_offset, right),
        context.profile->aggression, context.profile->caution, Dot(objective, forward), Dot(objective, right),
        Dot(rally, forward), Dot(rally, right), double(mission == Mission::Attack),
        double(mission == Mission::Defend), double(mission == Mission::Support),
        double(mission == Mission::Withdraw), double(mission == Mission::Reserve),
        double(previous == Action::Fsm), double(previous == Action::Hold), double(previous == Action::Attack),
        double(previous == Action::Flank), double(previous == Action::Withdraw), double(ordered),
        ordered ? double(context.tick - assignment.created_tick) / TicksPerSecond : 0,
        Dot(order_offset, forward), Dot(order_offset, right), Dot(goal, forward), Dot(goal, right),
        double(state == FsmState::Attacking), double(state == FsmState::Withdrawing),
        double(candidate.action == Action::Fsm), double(candidate.action == Action::Hold),
        double(candidate.action == Action::Attack), double(candidate.action == Action::Flank),
        double(candidate.action == Action::Withdraw), Dot(destination, forward), Dot(destination, right),
        double(candidate.action == previous),
    };
}

std::vector<Candidate> Candidates(const RegimentDecisionView &view) {
    const auto *task = ActiveAssignment(view);
    if (!task)
        return {};
    const auto &context = view.context;
    const auto &own = context.situation->own;
    const auto mission = MissionOf(*task);
    const auto &intent = task->intent;
    std::vector<Candidate> candidates{{Action::Fsm}};
    const auto allowed_by_chain = [&](const auto &allowed) {
        return allowed(*task) && std::ranges::all_of(view.ancestors, [&](const auto *ancestor) {
            return ancestor && allowed(*ancestor);
        });
    };
    if (view.melee_engaged || !allowed_by_chain([&](const auto &order) {
        return AllowsInitiative(order, own, context.tick);
    }))
        return candidates;

    const auto in_bounds = [&](Vec3 point) {
        return allowed_by_chain([&](const auto &order) { return WithinPursuit(order, point); });
    };
    if (mission != Mission::Attack) {
        const bool withdrawing = mission == Mission::Withdraw;
        const float offset = withdrawing ? -.55f : .55f;
        const auto station = intent.objective_position + Forward(own.pose.yaw) * (intent.objective_radius_m * offset);
        const auto supports_ally = [&] {
            return std::ranges::any_of(context.situation->contacts, [&](const auto &contact) {
                return (intent.target_regiment ? contact.regiment == intent.target_regiment :
                    intent.target_command && contact.command == intent.target_command) &&
                    EligibleContact(context, contact, Allegiance::Friendly) &&
                    Distance(station, contact.estimated_pose.position) <= 18.f;
            });
        };
        if (intent.objective_radius_m >= 5.f && Distance(station, own.pose.position) > 2.f &&
            (mission != Mission::Support || supports_ally()) && in_bounds(station) &&
            (!view.can_move || view.can_move(station)))
            candidates.push_back({withdrawing ? Action::Withdraw : Action::Hold, station});
        return candidates;
    }

    const KnownContact *assigned = nullptr, *alternate = nullptr;
    for (const auto &contact : context.situation->contacts) {
        if (contact.source != ObservationSource::Direct || !EligibleContact(context, contact, Allegiance::Enemy) ||
            !in_bounds(contact.estimated_pose.position) || !allowed_by_chain([&](const auto &order) {
                return order.intent.target_regiment == contact.regiment || order.authority.may_change_target;
            }))
            continue;
        if (contact.regiment == intent.target_regiment)
            assigned = &contact;
        else if (Nearer(own.pose.position, contact, alternate))
            alternate = &contact;
    }
    const auto *baseline = view.baseline.execution_order ? &*view.baseline.execution_order : nullptr;
    const auto *attack = alternate ? alternate : assigned;
    if (attack && task->action != TaskKind::Flank && allowed_by_chain([](const auto &order) {
        return order.authority.may_pursue && !order.intent.flank_waypoint;
    }) && (!baseline || !IsAttacking(baseline->type) || baseline->target_regiment != attack->regiment) &&
        (!view.can_attack || view.can_attack(*attack)))
        candidates.push_back({Action::Attack, attack->estimated_pose.position, attack->regiment});

    const auto *enemy = assigned ? assigned : alternate;
    if (enemy && task->action != TaskKind::Flank && allowed_by_chain([](const auto &order) {
        return order.authority.may_pursue && order.authority.may_break_formation && !order.intent.flank_waypoint;
    })) {
        const auto observed = enemy->estimated_pose;
        const auto displacement = Right(observed.yaw) * (12.f + .5f * view.formation_width_m);
        for (const float side : {-1.f, 1.f}) {
            const auto position = observed.position + displacement * side - Forward(observed.yaw) * 5.f;
            const auto toward = observed.position - position;
            const Pose waypoint{position, std::atan2(toward.y, toward.x)};
            if (in_bounds(position) && (!view.can_flank || view.can_flank(waypoint, enemy->regiment))) {
                candidates.push_back({Action::Flank, position, enemy->regiment, waypoint.yaw});
                break;
            }
        }
    }
    return candidates;
}

std::optional<Order> ExecutionOrder(const CommandTask &assignment, const Candidate &candidate,
                                    const CommandNode &node, FormationSpec formation, Tick tick) {
    if (candidate.action == Action::Fsm || !candidate.destination)
        return std::nullopt;
    auto alternative = assignment;
    alternative.intent.objective_position = *candidate.destination;
    alternative.intent.target_regiment = candidate.target;
    switch (candidate.action) {
    case Action::Fsm: return std::nullopt;
    case Action::Hold: alternative.action = TaskKind::MoveToArea; break;
    case Action::Attack: alternative.action = TaskKind::Attack; break;
    case Action::Flank: alternative.action = TaskKind::Flank; break;
    case Action::Withdraw: alternative.action = TaskKind::Withdraw; break;
    }
    const auto translated = TranslateRegimentTask(alternative, node.regiment, formation, tick);
    if (!translated.value)
        return std::nullopt;
    auto order = translated.value->order;
    order.issuer = node.commander;
    order.facing = candidate.facing;
    return order;
}

command::RegimentDecisionObserver Capture::Observer() noexcept {
    return {this, [](void *user, const RegimentDecisionView &view) noexcept {
        auto &capture = *static_cast<Capture *>(user);
        try {
            capture.Observe(view);
        } catch (...) {
            ++capture.invalid_scores;
        }
    }};
}

void Capture::Observe(const RegimentDecisionView &view) {
    constexpr size_t MaxTrackedNodes = 4096;
    constexpr size_t MaxRetainedSamples = 256;
    constexpr unsigned MaxSamplesPerTick = 8;
    constexpr Tick SampleInterval = 15 * TicksPerSecond;

    ++observed;
    if (view.player_authority) {
        ++authority_blocked;
        return;
    }
    const auto *task = ActiveAssignment(view);
    if (!task) {
        ++ineligible;
        return;
    }
    const auto &context = view.context;
    if (context.tick != sampled_tick_) {
        sampled_tick_ = context.tick;
        samples_this_tick_ = 0;
    }
    const auto last = last_sample_.find(context.node->id);
    if (samples_this_tick_ >= MaxSamplesPerTick ||
        (last != last_sample_.end() && context.tick >= last->second &&
         context.tick - last->second < SampleInterval) ||
        (last == last_sample_.end() && last_sample_.size() == MaxTrackedNodes)) {
        ++throttled;
        return;
    }
    last_sample_.insert_or_assign(context.node->id, context.tick);
    ++samples_this_tick_;

    const auto start = std::chrono::steady_clock::now();
    const auto candidates = Candidates(view);
    ++sampled;
    if (candidates.size() < 2)
        ++no_alternative;
    DecisionSample sample{
        .tick = context.tick, .node = context.node->id, .parent = context.node->parent,
        .issuer = task->issuer, .regiment = context.node->regiment, .commander = context.node->commander,
        .team = context.node->team, .task = task->id, .parent_task = task->parent_task,
        .assignment = task->action, .authority = task->authority, .objective = task->intent.objective_position,
        .assigned_target = task->intent.target_regiment, .baseline = view.baseline.execution_order,
    };
    double best = -std::numeric_limits<double>::infinity();
    for (const auto &candidate : candidates) {
        // This capture never issues a learned order: the previous policy action is always the FSM.
        auto features = Features(context, *task, view.group_children, Action::Fsm, candidate);
        const auto score = policy_.Score(features);
        if (!score) {
            ++invalid_scores;
            if (auto *audit = CurrentCommandAudit())
                ++audit->For(Level::Regiment).shadow_rejected_evaluations;
            return;
        }
        sample.scores.push_back({candidate, features, *score});
        if (*score > best) {
            sample.preferred = candidate.action;
            best = *score;
        }
    }
    const bool different = sample.preferred != Action::Fsm;
    disagreements += different;
    ++preferred[size_t(sample.preferred)];
    if (auto *audit = CurrentCommandAudit()) {
        auto &regiment = audit->For(Level::Regiment);
        ++regiment.shadow_evaluations;
        regiment.shadow_alternatives += candidates.size() - 1;
        regiment.shadow_overrides += different;
        regiment.shadow_evaluation_ns += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start).count());
    }
    if (samples.size() == MaxRetainedSamples)
        samples.pop_front();
    samples.push_back(std::move(sample));
}

namespace {

json Position(Vec3 position) {
    return {position.x, position.y, position.z};
}

json Serialize(const CommandLevelAudit &level) {
    return {
        {"issued", level.issued}, {"received", level.received}, {"blocked", level.blocked},
        {"blocked_delivery", level.blocked_delivery}, {"blocked_external", level.blocked_external},
        {"blocked_submit", level.blocked_submit}, {"brain_decisions", level.brain_decisions},
        {"evaluations", level.evaluations}, {"alternatives", level.alternatives}, {"overrides", level.overrides},
        {"rejected_evaluations", level.rejected_evaluations}, {"evaluation_ns", level.evaluation_ns},
        {"shadow_evaluations", level.shadow_evaluations}, {"shadow_alternatives", level.shadow_alternatives},
        {"shadow_overrides", level.shadow_overrides}, {"shadow_rejected_evaluations", level.shadow_rejected_evaluations},
        {"shadow_evaluation_ns", level.shadow_evaluation_ns}, {"wings_eligible", level.wings_eligible},
        {"wings_no_alternative", level.wings_no_alternative}, {"wings_committed", level.wings_committed},
        {"wings_player_protected", level.wings_player_protected},
        {"shadow_wings_eligible", level.shadow_wings_eligible},
        {"shadow_wings_no_alternative", level.shadow_wings_no_alternative},
        {"shadow_wings_committed", level.shadow_wings_committed},
        {"shadow_wings_player_protected", level.shadow_wings_player_protected}
    };
}

json Serialize(const DecisionSample &sample) {
    auto scores = json::array();
    for (const auto &scored : sample.scores) {
        const auto &candidate = scored.candidate;
        scores.push_back({
            {"action", ActionNames[size_t(candidate.action)]}, {"target", candidate.target.value},
            {"destination", candidate.destination ? Position(*candidate.destination) : json(nullptr)},
            {"features", scored.features}, {"score", scored.score}
        });
    }
    return {
        {"tick", sample.tick}, {"node", sample.node.value}, {"parent", sample.parent.value},
        {"issuer", sample.issuer.value}, {"regiment", sample.regiment.value},
        {"commander", sample.commander.value}, {"team", sample.team},
        {"task", sample.task.value}, {"parent_task", sample.parent_task.value},
        {"assignment", unsigned(sample.assignment)}, {"assigned_target", sample.assigned_target.value},
        {"objective", Position(sample.objective)}, {"initiative", unsigned(sample.authority.initiative)},
        {"may_pursue", sample.authority.may_pursue}, {"may_change_target", sample.authority.may_change_target},
        {"may_break_formation", sample.authority.may_break_formation},
        {"pursuit_limit_m", sample.authority.pursuit_limit_m ? json(*sample.authority.pursuit_limit_m) : json(nullptr)},
        {"baseline", sample.baseline ? json{{"order_type", unsigned(sample.baseline->type)},
                                            {"target", sample.baseline->target_regiment.value},
                                            {"destination", Position(sample.baseline->point)}} : json(nullptr)},
        {"preferred", ActionNames[size_t(sample.preferred)]}, {"candidates", std::move(scores)}
    };
}

} // namespace

bool SaveReport(const std::filesystem::path &path, Tick tick, const CommandAudit &audit,
                GroupWingMode wing_mode, const Capture *capture, bool group_apply_suppressed) noexcept {
    try {
        constexpr std::array<std::string_view, 3> Modes{"disabled", "shadow", "apply"};
        json report{
            {"schema_version", 1}, {"tick", tick}, {"group_wing_mode", Modes[size_t(wing_mode)]},
            {"group_apply_suppressed", group_apply_suppressed},
            {"command", {{"army", Serialize(audit.For(Level::Army))}, {"division", Serialize(audit.For(Level::Part))},
                         {"group", Serialize(audit.For(Level::Group))}, {"regiment", Serialize(audit.For(Level::Regiment))}}}
        };
        if (capture) {
            auto samples = json::array();
            for (const auto &sample : capture->samples)
                samples.push_back(Serialize(sample));
            report["regiment_shadow"] = {
                {"feature_names", FeatureNames}, {"action_names", ActionNames}, {"observed", capture->observed},
                {"authority_blocked", capture->authority_blocked}, {"ineligible", capture->ineligible},
                {"sampled", capture->sampled}, {"no_alternative", capture->no_alternative},
                {"disagreements", capture->disagreements}, {"invalid_scores", capture->invalid_scores},
                {"throttled", capture->throttled}, {"preferred_counts", capture->preferred},
                {"samples", std::move(samples)}
            };
        }
        if (!path.parent_path().empty())
            std::filesystem::create_directories(path.parent_path());
        std::ofstream output(path, std::ios::binary);
        output << report.dump() << '\n';
        output.close();
        return bool(output);
    } catch (...) {
        return false;
    }
}

} // namespace battle::regiment_shadow
