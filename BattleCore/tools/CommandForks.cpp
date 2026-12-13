#include "CommandForks.h"

#include "BattleTrace.h"
#include "JsonBindings.h"
#include "RegimentCampaignMetrics.h"
#include "battle/Spatial.h"
#include "battle/command/CommandForkObserver.h"
#include "battle/command/GroupPolicy.h"
#include "battle/command/Services.h"
#include <array>
#include <map>
#include <set>
#include <sstream>

namespace battle::io {
namespace {
using Json = nlohmann::json;
using namespace command;
using Variant = CommandForkVariant;

Result<size_t> ForkError(std::string message) {
    return {Status::InvalidInput, 0, {{"command forks", 0, std::move(message)}}};
}

std::string_view LevelName(Level level) {
    constexpr std::array names{"army", "part", "group", "regiment"};
    return names.at(size_t(level));
}

std::string_view VariantName(Variant variant) {
    constexpr std::array names{"recorded", "conservative_profile", "flexible_profile", "next_group_candidate",
                               "shorter_reachable_approach", "support_instead_of_flank"};
    return names.at(size_t(variant));
}

std::string HashText(std::string_view input) {
    uint64_t hash = 14695981039346656037ull;
    for (const unsigned char byte : input)
        hash = (hash ^ byte) * 1099511628211ull;
    std::ostringstream stream;
    stream << std::hex << hash;
    return stream.str();
}

// Only the information available to this decision. The realized channel, actions, and
// outcomes are stored separately and must not enter the observation vector.
Json Observation(const BrainContext &context) {
    auto children = Json::array();
    for (const auto &child : context.children_status) {
        const auto node = std::ranges::find(context.subordinates, child.node, &CommandNode::id);
        if (node == context.subordinates.end())
            continue;
        children.push_back({{"node", child.node.value}, {"level", LevelName(node->level)},
            {"sector_role", node->sector_role}, {"pose", child.pose},
            {"living", child.living}, {"initial", child.initial}, {"width_m", child.width_m},
            {"panic", child.panic}, {"state", child.state}, {"task_status", child.task_status},
            {"melee_engaged", child.melee_engaged}, {"attack_target", child.attack_target.value},
            {"field_battery", child.field_battery}});
    }
    auto orders = Json::array();
    for (const auto &task : context.orders)
        if (task.status == TaskStatus::Active && task.created_tick <= context.tick &&
            (!task.received_tick || *task.received_tick <= context.tick))
            orders.push_back(task);
    return {{"situation", *context.situation}, {"children", std::move(children)},
        {"active_orders", std::move(orders)}, {"profile", *context.profile},
        {"fsm_state", context.memory->state}, {"state_entered_tick", context.memory->state_entered_tick},
        {"active_task", context.memory->active_task.value}, {"last_think_tick", context.memory->last_think_tick},
        {"previous_assignments", context.previous_subordinate_tasks}};
}

Json Plan(const DecisionProposal &proposal) {
    return {{"source_task", proposal.source_task.value}, {"tasks", proposal.subordinate_tasks},
            {"order", proposal.execution_order ? Json(*proposal.execution_order) : Json(nullptr)}};
}

// An idle Hold does not act on its point. Compare executable shapes before
// accepting a pair, so idle memory differences cannot create a training row.
Json ActionShape(const Json &candidate) {
    auto shape = candidate;
    auto &order = shape.at("order");
    if (!order.is_null() && IsHolding(order.at("type").get<OrderType>()))
        order.erase("point");
    return shape;
}

struct ForkChoice {
    Tick tick{};
    NodeId node{};
    int32_t team{};
    Level level{};
    Variant variant{};
    Json observation, recorded, alternate;
};

struct Discover {
    std::string_view level;
    const std::set<std::pair<Level, int32_t>> &emitted;
    size_t max_remaining{};
    std::vector<ForkChoice> matches;
    std::array<size_t, 4> considered{};

    static bool Interested(void *data, Tick, NodeId, Level role) {
        const auto &self = *static_cast<Discover *>(data);
        return self.matches.size() < self.max_remaining && (self.level.empty() || self.level == LevelName(role));
    }

    static Variant Select(void *data, const CommandForkView &view) {
        auto &self = *static_cast<Discover *>(data);
        const auto &node = *view.context.node;
        if (self.emitted.contains({node.level, node.team}) ||
            std::ranges::any_of(self.matches, [&](const auto &match) {
                return node.level == match.level && node.team == match.team;
            }))
            return Variant::Default;
        ++self.considered[size_t(node.level)];
        const auto recorded = Plan(view.baseline);
        for (auto variant : {Variant::ShortApproach, Variant::GroupCandidate, Variant::SupportInsteadOfFlank,
                             Variant::Conservative, Variant::Flexible}) {
            if ((variant == Variant::ShortApproach && node.level != Level::Army) ||
                (variant == Variant::GroupCandidate && node.level != Level::Group) ||
                (variant == Variant::SupportInsteadOfFlank && node.level != Level::Army && node.level != Level::Group))
                continue;
            auto proposed = view.plan(variant);
            if (!proposed.value)
                continue;
            auto alternate = Plan(*proposed.value);
            if (ActionShape(recorded) == ActionShape(alternate))
                continue;
            self.matches.push_back({view.context.tick, node.id, node.team, node.level, variant,
                                    Observation(view.context), recorded, std::move(alternate)});
            break;
        }
        return Variant::Default;
    }
};

struct ApplyChoice {
    const ForkChoice &choice;
    bool verified{};

    static bool Interested(void *data, Tick tick, NodeId node, Level) {
        const auto &match = static_cast<ApplyChoice *>(data)->choice;
        return tick == match.tick && node == match.node;
    }

    static Variant Select(void *data, const CommandForkView &view) {
        auto &self = *static_cast<ApplyChoice *>(data);
        const auto alternate = view.plan(self.choice.variant);
        self.verified = Plan(view.baseline) == self.choice.recorded &&
            Observation(view.context) == self.choice.observation && alternate.value &&
            Plan(*alternate.value) == self.choice.alternate;
        return self.verified ? self.choice.variant : Variant::Default;
    }
};

const NodeRuntime *Runtime(const CommandState &state, NodeId node) {
    const auto it = std::ranges::find(state.nodes, node, &NodeRuntime::node);
    return it == state.nodes.end() ? nullptr : &*it;
}

void ObserveObjective(Json &record, Tick tick, const RegimentState &regiment, const Order &order,
                      const CommandTask *assignment, const auto &contested) {
    const bool withdrawing = assignment ? assignment->action == TaskKind::Withdraw ||
        assignment->action == TaskKind::Rally : IsWithdrawing(order.type);
    const bool holding = assignment ? assignment->action == TaskKind::HoldArea ||
        assignment->action == TaskKind::Defend || assignment->action == TaskKind::Screen ||
        assignment->action == TaskKind::Reserve || assignment->action == TaskKind::Reform : IsHolding(order.type);
    if ((!holding && !withdrawing) || !record.contains("activated_tick"))
        return;
    const auto point = assignment ? assignment->intent.objective_position : order.point;
    const auto radius = assignment ? std::max(1.f, assignment->intent.objective_radius_m) : 5.f;
    const bool running = order.status == OrderStatus::Active || order.status == OrderStatus::Completed;
    const bool present = running && !regiment.units.empty() && !regiment.panic &&
        Distance(regiment.pose.position, point) <= radius;
    if (withdrawing) {
        record["objective_execution"] = double(present && !regiment.melee_engaged);
    } else {
        const auto elapsed = tick > record.at("activated_tick").get<Tick>();
        const auto observations = record.value("objective_observed_ticks", 0u) + elapsed;
        const auto held = record.value("objective_held_ticks", 0u) +
            (elapsed && present && !contested(point, radius, regiment.team));
        record["objective_observed_ticks"] = observations;
        record["objective_held_ticks"] = held;
        record["objective_execution"] = observations ? double(held) / observations : 0.;
    }
}

struct Realized {
    std::map<TaskId, Json> tasks;
    std::map<OrderId, Json> orders;
    std::set<TaskId> roots;
    OrderId direct_order;
    Json committed = Json::array();

    void Observe(const World &world, const ForkChoice &choice) {
        const auto &state = *world.command_state;
        std::optional<SpatialIndex> objective_index;
        const auto contested = [&](Vec3 point, float radius, int32_t team) {
            if (!objective_index) {
                std::vector<UnitPosition> formations;
                formations.reserve(world.regiments.size());
                for (const auto &regiment : world.regiments)
                    if (!regiment.panic && !regiment.units.empty())
                        formations.push_back({{regiment.id.value}, regiment.pose.position, regiment.team});
                objective_index.emplace(16.f);
                objective_index->Rebuild(formations);
            }
            return objective_index->FindNearestEnemy(point, radius, team).has_value();
        };
        if (world.tick == choice.tick + 1) {
            if (const auto *actor = Runtime(state, choice.node)) {
                if (choice.level == Level::Regiment)
                    direct_order = actor->last_order_id;
                for (const auto &task : actor->sent_tasks) {
                    roots.insert(task.id);
                    tasks.emplace(task.id, Json{{"task", task}, {"root", true}});
                    committed.push_back({{"recipient", task.recipient.value}, {"action", task.action},
                        {"point", task.intent.objective_position}, {"target", task.intent.target_regiment.value},
                        {"support", task.intent.target_command.value},
                        {"flank", task.intent.flank_waypoint ? Json(*task.intent.flank_waypoint) : Json(nullptr)}});
                }
            }
        }
        for (const auto &message : state.communications.messages) {
            const auto *task = std::get_if<CommandTask>(&message.payload);
            if (!task || (!roots.contains(task->id) && !tasks.contains(task->parent_task)))
                continue;
            auto &record = tasks[task->id];
            record["task"] = *task;
            record["root"] = roots.contains(task->id);
            record["message_id"] = message.id.value;
            record["channel"] = message.channel;
            record["delivery_status"] = message.status;
            record["scheduled_delivery_tick"] = message.delivery_tick;
        }
        for (const auto &runtime : state.nodes) {
            const CommandTask *assignment = nullptr;
            for (const auto &task : runtime.orders) {
                if (task.id == runtime.memory.active_task)
                    assignment = &task;
                if (const auto it = tasks.find(task.id); it != tasks.end()) {
                    it->second["recipient_status"] = task.status;
                    if (task.received_tick)
                        it->second["received_tick"] = *task.received_tick;
                }
            }
            const auto *node = FindNode(state.hierarchy, runtime.node);
            if (!node || node->level != Level::Regiment)
                continue;
            const auto *regiment = FindRegiment(world, node->regiment);
            if (!regiment || !runtime.last_order_id)
                continue;
            const auto *order = regiment->order && regiment->order->id == runtime.last_order_id ? &*regiment->order : nullptr;
            if (!order) {
                const auto pending = std::ranges::find(world.pending_orders, runtime.last_order_id, &Order::id);
                if (pending != world.pending_orders.end())
                    order = &*pending;
            }
            if (!order || order->player_direct)
                continue;
            const auto tracked = tasks.find(runtime.memory.active_task);
            const bool linked = tracked != tasks.end() && tracked->second.contains("received_tick") &&
                order->created_tick >= tracked->second.at("received_tick").get<Tick>();
            if (!linked && order->id != direct_order && !orders.contains(order->id))
                continue;
            auto &result = orders[order->id];
            if (result.is_null())
                result = {{"parent_task", runtime.memory.active_task.value}, {"node", node->id.value},
                          {"first_observed_tick", world.tick}, {"initial_pose", regiment->pose}};
            result["order"] = *order;
            result["direct"] = order->id == direct_order;
            if (order->id == direct_order && world.tick == choice.tick + 1)
                committed.push_back(ActionShape(Json{{"order", *order}}));
            if (!result.contains("activated_tick") &&
                (order->status == OrderStatus::Active || order->status == OrderStatus::Completed))
                result["activated_tick"] = order->delivery_tick;
            result["last_observed_tick"] = world.tick;
            result["last_observed_pose"] = regiment->pose;
            const auto initial = result.at("initial_pose").get<Pose>();
            result["displacement_m"] = Distance(initial.position, regiment->pose.position);
            result["has_route"] = regiment->waypoint < regiment->route.size();
            result["active_without_route"] = order->status == OrderStatus::Active &&
                (order->type == OrderType::MoveTo || IsWithdrawing(order->type)) &&
                !result["has_route"].get<bool>() && !regiment->retreat_waypoint;
            if ((linked && result.at("parent_task") == runtime.memory.active_task.value) || order->id == direct_order)
                ObserveObjective(result, world.tick, *regiment, *order, assignment, contested);
        }
    }
};

Json Outcomes(const World &start, const World &end) {
    struct Totals {
        size_t initial{}, living{}, routing_regiments{}, routing_living{}, engaged_regiments{};
        double movement_m{}, approach_m{}, nominal{}, start_ready{}, end_ready{};
    };
    std::map<int32_t, Totals> counts;
    for (const auto &unit : start.units)
        counts[UnitTeam(start, unit)].initial += unit.alive;
    for (const auto &unit : end.units)
        counts[UnitTeam(end, unit)].living += unit.alive;
    auto ranged = campaign::RangedRoster(start);
    for (const auto &regiment : start.regiments) {
        auto &row = counts[regiment.team];
        const double nominal = double(std::max<uint64_t>(regiment.initial_count, regiment.units.size()));
        row.nominal += nominal;
        row.start_ready += nominal * campaign::Strength(start, regiment, nominal, ranged[regiment.id]).capability;
        if (const auto *after = FindRegiment(end, regiment.id)) {
            const auto strength = campaign::Strength(end, *after, nominal, ranged[regiment.id]);
            row.end_ready += nominal * strength.capability;
            row.routing_living += after->panic ? size_t(strength.living) : 0;
        }
    }
    for (const auto &regiment : end.regiments) {
        auto &row = counts[regiment.team];
        row.routing_regiments += regiment.panic && !regiment.units.empty();
        row.engaged_regiments += regiment.melee_engaged;
        if (const auto *before = FindRegiment(start, regiment.id)) {
            row.movement_m += Distance(before->pose.position, regiment.pose.position);
            if (end.scenario.objective) {
                const auto goal = end.scenario.objective->center;
                row.approach_m += Distance(before->pose.position, goal) - Distance(regiment.pose.position, goal);
            }
        }
    }
    auto teams = Json::array();
    for (const auto &[team, row] : counts) {
        Json outcome{{"team", team}, {"start_living", row.initial}, {"end_living", row.living},
            {"routing_regiments", row.routing_regiments}, {"engaged_regiments", row.engaged_regiments},
            {"regiment_displacement_m", row.movement_m},
            {"routing_living", row.routing_living},
            {"objective_approach_m", end.scenario.objective ? Json(row.approach_m) : Json(nullptr)}};
        if (row.nominal > 0) {
            outcome["start_readiness"] = std::clamp(row.start_ready / row.nominal, 0., 1.);
            outcome["end_readiness"] = std::clamp(row.end_ready / row.nominal, 0., 1.);
        }
        teams.push_back(std::move(outcome));
    }
    return teams;
}

Json Values(const auto &ordered_map) {
    auto array = Json::array();
    for (const auto &entry : ordered_map)
        array.push_back(entry.second);
    return array;
}
// Use recorded exogenous inputs wherever present. A recorded mission verdict cannot
// be a counterfactual outcome, so callers exclude windows that cross one.
Result<bool> Advance(World &world, const BattleTracePrefix &trace, const SimulationOptions &options,
                     const NavigationService &nav, bool verify_hash) {
    const auto frame = std::ranges::lower_bound(trace.continuation, world.tick + 1, {}, &BattleTraceFrame::tick);
    BattleTraceFrame empty;
    empty.tick = world.tick + 1;
    const bool recorded = frame != trace.continuation.end() && frame->tick == empty.tick && !frame->end;
    auto result = AdvanceBattleTraceFrame(world, recorded ? *frame : empty, options, nav, verify_hash);
    if (result && verify_hash && recorded && std::next(frame) != trace.continuation.end()) {
        const auto &last = *std::next(frame);
        if (last.end && last.tick == world.tick && last.host_orders.empty())
            return AdvanceBattleTraceFrame(world, last, options, nav, true);
    }
    return result;
}

Result<Json> Rollout(const World &start, const BattleTracePrefix &trace, const SimulationOptions &options,
                     const NavigationService &nav, const ForkChoice &choice, Tick horizon, bool alternative,
                     uint64_t expected_baseline_tick_hash) {
    World world = start;
    ApplyChoice apply{choice};
    const CommandForkObserver observer{&apply, ApplyChoice::Interested, ApplyChoice::Select};
    Realized realized;
    while (world.tick < choice.tick + horizon && world.outcome == BattleOutcome::Running) {
        Result<bool> advanced;
        if (alternative && world.tick == choice.tick) {
            const ScopedCommandForkObserver scope(observer);
            advanced = Advance(world, trace, options, nav, false);
        } else {
            advanced = Advance(world, trace, options, nav, !alternative);
        }
        if (!advanced)
            return {advanced.status, {}, advanced.diagnostics};
        if (!alternative && world.tick == choice.tick + 1 && StateHash(world) != expected_baseline_tick_hash)
            return {Status::InvalidInput, {}, {{"command forks", 0, "baseline changed while discovering alternatives"}}};
        realized.Observe(world, choice);
    }
    if (alternative && !apply.verified)
        return {Status::InvalidInput, {}, {{"command forks", 0, "fork decision did not reproduce"}}};
    return {Status::Ok, {{"candidate", alternative ? choice.alternate : choice.recorded},
        {"variant", VariantName(alternative ? choice.variant : Variant::Default)},
        {"committed", std::move(realized.committed)},
        {"deliveries", Values(realized.tasks)}, {"follow_through", Values(realized.orders)},
        {"outcomes", Outcomes(start, world)}, {"state_hash", StateHash(world)}, {"end_tick", world.tick},
        {"battle_outcome", world.outcome}, {"winner_team", world.winner_team}}, {}};
}

bool BeyondHostBoundary(const BattleTracePrefix &trace, Tick until) {
    return std::ranges::any_of(trace.continuation, [&](const auto &frame) {
        return frame.tick <= until && (frame.mission_result || (frame.end && !frame.host_orders.empty()));
    });
}

void WriteText(const std::filesystem::path &path, const std::string &text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
    file.close();
    if (!file)
        throw std::runtime_error("could not write " + path.string());
}
} // namespace

Result<size_t> CollectCommandForks(const std::filesystem::path &trace_dir,
                                   const std::filesystem::path &output,
                                   const CommandForkOptions &request) {
    if (request.horizon == 0 || request.horizon > 4096 || request.scan_width == 0 ||
        request.scan_width > 2048 || request.max_pairs == 0 || request.max_pairs > 64 ||
        request.at_tick > UINT64_MAX - request.horizon - request.scan_width)
        return ForkError("invalid scan width, horizon, or pair limit");
    if (!request.level.empty() && request.level != "army" && request.level != "part" &&
        request.level != "group" && request.level != "regiment")
        return ForkError("level must be army, part, group, or regiment");
    try {
        if (std::filesystem::exists(output / "command-forks.jsonl") ||
            std::filesystem::exists(output / "command-forks-summary.json"))
            return ForkError("command fork output already exists");
        const auto loaded = LoadBattleTracePrefix(trace_dir, request.at_tick,
                                                  request.at_tick + request.scan_width + request.horizon);
        if (!loaded)
            return {loaded.status, 0, loaded.diagnostics};
        const auto &trace = loaded.value;
        auto world = trace.world;
        if (!world.command_state)
            return ForkError("command forks require a recorded command state");
        if (!trace.config.grid)
            return ForkError("command forks require a recorded navigation grid");
        const auto grid = *trace.config.grid;
        const GridNavigationService nav(world.scenario.obstacles, grid.cell_m, grid.width, grid.height, grid.origin);
        std::istringstream weights(trace.config.group_policy);
        const auto policy = LoadGroupPolicy(weights);
        const SimulationOptions options{50, 1, policy ? &*policy : nullptr, trace.config.group_order_commitment};
        const auto recorded_policy_id = HashText(trace.config.group_policy +
            (trace.config.group_order_commitment ? ":commitment" : ":legacy"));
        const auto identity = HashText(Json(world.scenario).dump());
        const auto battle_id = HashText(identity + ":" + std::to_string(world.seed));
        const auto scenario = request.scenario_label.empty() ? identity : request.scenario_label;
        const auto split_id = identity;
        const auto trace_id = trace_dir.lexically_normal().filename().string();
        Json roles = Json::object();
        for (const auto &node : world.command_state->hierarchy.nodes) {
            const auto key = LevelName(node.level);
            auto &role = roles[key];
            role = role.is_null() ? 1u : role.get<size_t>() + 1;
        }
        std::set<std::pair<Level, int32_t>> emitted;
        std::array<size_t, 4> considered{};
        std::string rows;
        size_t count = 0;
        for (Tick i = 0; i < request.scan_width && count < request.max_pairs &&
                         world.outcome == BattleOutcome::Running; ++i) {
            if (BeyondHostBoundary(trace, world.tick + request.horizon))
                break;
            const auto before = world;
            Discover discover{request.level, emitted, request.max_pairs - count, {}, {}};
            {
                const ScopedCommandForkObserver observe({&discover, Discover::Interested, Discover::Select});
                const auto advanced = Advance(world, trace, options, nav, true);
                if (!advanced)
                    return {advanced.status, 0, advanced.diagnostics};
            }
            for (size_t role = 0; role < considered.size(); ++role)
                considered[role] += discover.considered[role];
            const auto first_hash = discover.matches.empty() ? 0 : StateHash(world);
            for (const auto &choice : discover.matches) {
                const auto baseline = Rollout(before, trace, options, nav, choice, request.horizon, false, first_hash);
                const auto alternative = Rollout(before, trace, options, nav, choice, request.horizon, true, first_hash);
                if (!baseline)
                    return {baseline.status, 0, baseline.diagnostics};
                if (!alternative)
                    return {alternative.status, 0, alternative.diagnostics};
                if (baseline.value.at("state_hash") == alternative.value.at("state_hash") ||
                    baseline.value.at("committed") == alternative.value.at("committed"))
                    continue;
                const auto fork_hash = StateHash(before);
                const auto pair_id = HashText(battle_id + ":" + recorded_policy_id + ":" + std::to_string(fork_hash) + ":" +
                    std::to_string(choice.node.value) + ":" + std::to_string(request.horizon) + ":" +
                    std::string(VariantName(choice.variant)));
                const Json row{{"schema_version", 1}, {"battle_id", battle_id}, {"split_id", split_id},
                    {"pair_id", pair_id}, {"trace_id", trace_id}, {"scenario", scenario}, {"seed", before.seed},
                    {"fork_tick", before.tick}, {"fork_state_hash", fork_hash}, {"decision_tick", choice.tick},
                    {"horizon_tick", choice.tick + request.horizon}, {"team", choice.team},
                    {"node", choice.node.value}, {"level", LevelName(choice.level)},
                    {"observation", choice.observation}, {"baseline", baseline.value}, {"alternative", alternative.value}};
                rows += row.dump() + '\n';
                emitted.emplace(choice.level, choice.team);
                ++count;
            }
        }
        Json decisions = Json::object();
        for (size_t role = 0; role < considered.size(); ++role)
            decisions[LevelName(Level(role))] = considered[role];
        const Json summary{{"schema_version", 1}, {"battle_id", battle_id}, {"split_id", split_id},
            {"trace_id", trace_id}, {"scenario", scenario}, {"at_tick", request.at_tick}, {"scan_end_tick", world.tick},
            {"prefix_hash", trace.summary.hash}, {"verified_recorded_tick", trace.verified_tick},
            {"recording_last_input_tick", trace.continuation.empty() ? request.at_tick : trace.continuation.back().tick},
            {"horizon", request.horizon}, {"pairs_per_level_team_limit", 1},
            {"nodes_present", std::move(roles)}, {"decisions_considered", decisions},
            {"group_policy_id", recorded_policy_id}, {"group_policy_schema", policy ? policy->FeatureSchema() : 0},
            {"group_order_commitment", trace.config.group_order_commitment},
            {"recorded_grid", {{"cell_m", grid.cell_m}, {"width", grid.width}, {"height", grid.height}, {"origin", grid.origin}}},
            {"pairs", count}};
        if (std::filesystem::exists(output / "command-forks.jsonl") ||
            std::filesystem::exists(output / "command-forks-summary.json"))
            return ForkError("command fork output already exists");
        std::filesystem::create_directories(output);
        WriteText(output / "command-forks.jsonl", rows);
        WriteText(output / "command-forks-summary.json", summary.dump(2) + '\n');
        return {Status::Ok, count, {}};
    } catch (const std::exception &error) {
        return ForkError(error.what());
    }
}
} // namespace battle::io
