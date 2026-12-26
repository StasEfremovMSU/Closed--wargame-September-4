#include "BattleTrace.h"
#include "../src/MagicRules.h"
#include "JsonBindings.h"
#include "ReplayIo.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/Orders.h"
#include "battle/command/GroupPolicy.h"
#include <bit>
#include <map>
#include <memory>
#include <sstream>

namespace battle::io {
namespace {
using Json = nlohmann::json;
constexpr Tick SampleInterval = 20;

template<class T>
Result<T> TraceError(std::string message) {
    return {Status::InvalidInput, {}, {{"battle trace", 0, std::move(message)}}};
}

bool ValidGrid(const NavigationGridGeometry &grid) {
    return std::isfinite(grid.cell_m) && grid.cell_m >= .1f && grid.cell_m <= 100.f &&
           grid.width > 0 && grid.height > 0 && grid.width <= 2048 && grid.height <= 2048 &&
           Finite(grid.origin);
}

const Order *ActiveOrder(const RegimentState &regiment) {
    return regiment.order && regiment.order->status == OrderStatus::Active ? &*regiment.order : nullptr;
}

const command::MessageEnvelope *WaitingForCourier(const World &world, RegimentId regiment) {
    if (!world.command_state)
        return nullptr;
    const auto &state = *world.command_state;
    const auto node = std::ranges::find(state.hierarchy.nodes, regiment, &command::CommandNode::regiment);
    if (node == state.hierarchy.nodes.end())
        return nullptr;
    const auto message = std::ranges::find_if(state.communications.messages, [&](const auto &candidate) {
        return candidate.recipient == node->id && candidate.channel == command::DeliveryChannel::Courier &&
            (candidate.status == command::DeliveryStatus::Queued ||
             candidate.status == command::DeliveryStatus::InTransit) &&
            std::holds_alternative<command::CommandTask>(candidate.payload);
    });
    return message == state.communications.messages.end() ? nullptr : &*message;
}

const GateJam *MarkedGateJam(const World &world, RegimentId regiment) {
    const auto jam = std::ranges::find_if(world.gate_jams, [&](const GateJam &candidate) {
        return candidate.waiting == regiment && candidate.marked_tick && !candidate.cleared_tick;
    });
    return jam == world.gate_jams.end() ? nullptr : &*jam;
}

struct PassageStats {
    size_t queue{}, passed{};
    bool operator==(const PassageStats &) const = default;
};

PassageStats ObservePassage(const World &world, const RegimentState &regiment,
                            std::vector<UnitId> *passed_units = nullptr) {
    PassageStats result;
    if (!regiment.fortress_transit)
        return result;
    const auto &transit = *regiment.fortress_transit;
    const auto direction = transit.exit - transit.entry;
    if (Length(direction) < .001f)
        return result;
    for (const auto id : regiment.units) {
        const auto *unit = FindUnit(world, id);
        if (!unit || !unit->alive || unit->control == ControlMode::PlayerControlled ||
            IsFortressAssaultTrooper(world, *unit) || IsSiegeEquipmentCrew(world, id))
            continue;
        if (Dot(unit->pose.position - transit.exit, direction) >= 0.f) {
            ++result.passed;
            if (passed_units) {
                const auto at = std::ranges::lower_bound(*passed_units, id);
                if (at == passed_units->end() || *at != id)
                    passed_units->insert(at, id);
            }
        } else {
            ++result.queue;
        }
    }
    return result;
}

std::string_view IntentPhase(const World &world, const RegimentState &regiment) {
    if (regiment.units.empty())
        return "destroyed";
    if (!world.magic_effects.empty() && MagicMovementMultiplier(world, regiment.id) == 0.f)
        return "magic_immobilized";
    if (regiment.melee_engaged)
        return "active_combat";
    if (IsDeploying(world, regiment))
        return "deploying";
    if (regiment.fortress_transit)
        return MarkedGateJam(world, regiment.id) ? "blocked_passage" : "passage_queue";
    const auto *order = ActiveOrder(regiment);
    if (order && IsHolding(order->type))
        return "holding";
    if (regiment.panic || regiment.retreat_waypoint || regiment.waypoint < regiment.route.size())
        return "moving";
    if (order && IsAttacking(order->type))
        return "attack_without_route";
    if (order && (order->type == OrderType::MoveTo || IsWithdrawing(order->type)))
        return "march_without_route";
    return WaitingForCourier(world, regiment.id) ? "awaiting_courier" : "idle";
}

const char *StallReason(const World &world, const RegimentState &regiment, std::string_view phase) {
    if (phase == "blocked_passage")
        return "blocked_passage";
    if (regiment.panic || regiment.retreat_waypoint)
        return "retreat_stalled";
    if (regiment.waypoint >= regiment.route.size())
        return "active_order_without_route";
    Pose destination = regiment.route[regiment.waypoint];
    if (const auto &lane = regiment.march_lane; lane && lane->next < lane->detour.size())
        destination = {lane->detour[lane->next], regiment.pose.yaw};
    const bool clear = CanContinueFormationMarch(world, regiment, destination) &&
                       FormationRouteSegmentClear(world, regiment, destination);
    return clear ? "stationary_on_clear_route" : "blocked_route_segment";
}

const char *PhaseSource(command::ExecutionPhase phase) {
    using enum command::ExecutionPhase;
    switch (phase) {
    case OfficerOrders: return "officer_orders";
    case FlightMovement: return "flight_movement";
    case Command: return "command";
    case FortressPlan: return "fortress_plan";
    case FieldPosture: return "field_posture";
    case Officers: return "officers";
    case FormationMovement: return "formation_movement";
    case InfantryAttachment: return "infantry_attachment";
    case ControlledMovement: return "controlled_movement";
    case MagicSupport: return "magic_support";
    case SiegeEquipment: return "siege_equipment";
    case Shoves: return "shoves";
    case FireWallConstraint: return "fire_wall_constraint";
    case GateWatch: return "gate_watch";
    case MeleeRecovery: return "melee_recovery";
    case ArtillerySupply: return "artillery_supply";
    case Combat: return "combat";
    }
    return "unknown";
}

struct ExecutionState {
    Pose pose{};
    std::string_view phase;
    OrderId order{};
    OrderType action{};
    Vec3 goal{};
    RegimentId target{};
    UnitId target_unit{};
    command::TaskId task{};
    Tick retry{};
    size_t route_points{}, waypoint{};
    uint64_t route_revision{};
    float remaining_m{};
    PassageStats passage;
    uint32_t gate{};
    UnitId blocking_unit{};
    RegimentId yielding_to{};
    bool operator==(const ExecutionState &) const = default;
};

ExecutionState CaptureExecutionState(const World &world, const RegimentState &regiment) {
    ExecutionState state;
    state.pose = regiment.pose;
    state.phase = IntentPhase(world, regiment);
    state.order = regiment.order ? regiment.order->id : OrderId{};
    state.action = regiment.ai_action;
    state.target = regiment.ai_target;
    state.retry = regiment.decision_tick;
    state.route_points = regiment.route.size();
    state.waypoint = regiment.waypoint;
    state.goal = regiment.route.empty() ? regiment.pose.position : regiment.route.back().position;
    if (const auto *order = ActiveOrder(regiment)) {
        state.action = order->type;
        state.goal = order->point;
        state.target_unit = order->target_unit;
        if (order->target_regiment)
            state.target = order->target_regiment;
    }
    if (world.command_state) {
        const auto &command_state = *world.command_state;
        const auto command_node = std::ranges::find(command_state.hierarchy.nodes, regiment.id,
                                                     &command::CommandNode::regiment);
        if (command_node != command_state.hierarchy.nodes.end()) {
            const auto runtime = std::ranges::find(command_state.nodes, command_node->id, &command::NodeRuntime::node);
            if (runtime != command_state.nodes.end())
                state.task = runtime->memory.active_task;
        }
    }
    Vec3 from = regiment.pose.position;
    state.route_revision = 14695981039346656037ull;
    const auto mix = [&](Pose point) {
        for (const float value : {point.position.x, point.position.y, point.position.z, point.yaw})
            state.route_revision = (state.route_revision ^ std::bit_cast<uint32_t>(value)) * 1099511628211ull;
    };
    if (const auto &lane = regiment.march_lane) {
        state.yielding_to = lane->yield_to;
        for (size_t i = lane->next; i < lane->detour.size(); ++i) {
            mix({lane->detour[i], 0.f});
            state.remaining_m += Distance(from, lane->detour[i]);
            from = lane->detour[i];
        }
    }
    for (size_t i = regiment.waypoint; i < regiment.route.size(); ++i) {
        mix(regiment.route[i]);
        state.remaining_m += Distance(from, regiment.route[i].position);
        from = regiment.route[i].position;
    }
    if (regiment.fortress_transit) {
        state.gate = regiment.fortress_transit->segment;
        state.passage = ObservePassage(world, regiment);
    }
    if (const auto *jam = MarkedGateJam(world, regiment.id))
        state.blocking_unit = jam->unit;
    return state;
}

Json ExecutionJson(const ExecutionState &state) {
    return {{"position", state.pose.position}, {"yaw", state.pose.yaw}, {"phase", state.phase},
            {"revision", state.order.value}, {"task", state.task.value},
            {"action", state.action}, {"target", state.target.value}, {"target_unit", state.target_unit.value},
            {"goal", state.goal},
            {"decision_tick", state.retry}, {"waypoint", state.waypoint}, {"route_points", state.route_points},
            {"route_revision", state.route_revision}, {"remaining_route_m", state.remaining_m},
            {"segment", state.gate}, {"queue", state.passage.queue}, {"passed", state.passage.passed},
            {"available_step_m", nullptr}, {"blocking_regiment", nullptr},
            {"blocking_unit", state.blocking_unit ? Json(state.blocking_unit.value) : Json(nullptr)},
            {"yielding_to", state.yielding_to.value}, {"reachable_targets", nullptr}, {"launched_targets", nullptr}};
}

RegimentId EventRegiment(const World &world, const BattleEvent &event) {
    if (event.regiment)
        return event.regiment;
    const auto *source = FindUnit(world, event.source);
    return source ? source->regiment : RegimentId{};
}

void SortTargets(std::vector<uint64_t> &targets) {
    std::ranges::sort(targets);
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
}
} // namespace

class BattleTraceWriter::Detail final : public command::ExecutionObserver {
  public:
    Detail(std::vector<RegimentId> selection, Tick first_tick) : first_tick_(first_tick) {
        std::ranges::sort(selection);
        selection.erase(std::unique(selection.begin(), selection.end()), selection.end());
        for (const auto id : selection)
            regiments_.push_back({.id = id});
    }

    bool Tracks(RegimentId id) const noexcept override {
        return std::ranges::binary_search(regiments_, id, {}, &Entry::id);
    }

    void Phase(const World &world, command::ExecutionPhase source, bool after) noexcept override {
        if (failed)
            return;
        try {
            const auto tick = world.tick + 1;
            if (tick != observed_tick) {
                observed_tick = tick;
                rows = Json::array();
                decisions.clear();
            }
            if (!after)
                previous_events_ = world.events.size();
            const bool periodic = (tick - first_tick_) % SampleInterval == 0;
            for (auto &entry : regiments_) {
                const auto *regiment = FindRegiment(world, entry.id);
                if (!regiment)
                    continue;
                const auto state = CaptureExecutionState(world, *regiment);
                if (!after) {
                    entry.before = state;
                    entry.positions.clear();
                    for (const auto id : regiment->units)
                        if (const auto *unit = FindUnit(world, id); unit && unit->alive)
                            entry.positions.emplace_back(id, unit->pose.position);
                    entry.step.reset();
                    entry.blocker = {};
                    entry.unit_limits.clear();
                    entry.probed_melee = entry.probed_ranged = false;
                    entry.reachable.clear();
                    continue;
                }
                size_t figures_moved = 0;
                float max_figure_step = 0.f;
                for (const auto &[id, from] : entry.positions) {
                    if (const auto *unit = FindUnit(world, id); unit && unit->alive) {
                        const float step = Distance(from, unit->pose.position);
                        figures_moved += step > 0.f;
                        max_figure_step = std::max(max_figure_step, step);
                    }
                }
                const bool combat = source == command::ExecutionPhase::Combat;
                std::vector<uint64_t> launched;
                Json decision_events = Json::array();
                for (size_t i = previous_events_; i < world.events.size(); ++i) {
                    const auto &event = world.events[i];
                    if (combat && event.kind == EventKind::AttackLaunched && event.target &&
                        EventRegiment(world, event) == entry.id)
                        launched.push_back(event.target.value);
                    if (event.regiment == entry.id && (event.kind == EventKind::OrderChanged ||
                        event.kind == EventKind::CommandRejected || event.kind == EventKind::DecisionTrace))
                        decision_events.push_back(event.reason);
                }
                const auto decision = source == command::ExecutionPhase::Officers
                    ? decisions.find({entry.id, state.order}) : decisions.end();
                const bool probed_reach = entry.probed_melee || entry.probed_ranged;
                const bool step_blocked = entry.step && *entry.step == 0.f;
                if (!periodic && state == entry.before && !figures_moved && !entry.blocker && !step_blocked &&
                    entry.unit_limits.empty() && !probed_reach && launched.empty() &&
                    decision_events.empty() && decision == decisions.end())
                    continue;
                auto result = ExecutionJson(state);
                result["center_step_m"] = Distance(entry.before.pose.position, state.pose.position);
                result["figures_moved"] = figures_moved;
                result["max_figure_step_m"] = max_figure_step;
                if (entry.step)
                    result["available_step_m"] = *entry.step;
                if (entry.blocker)
                    result["blocking_regiment"] = entry.blocker.value;
                if (probed_reach) {
                    SortTargets(entry.reachable);
                    result["reachable_targets"] = entry.reachable;
                    Json probes = Json::array();
                    if (entry.probed_melee)
                        probes.push_back("autonomous_local_melee");
                    if (entry.probed_ranged)
                        probes.push_back("tactical_ranged");
                    result["reach_probes"] = std::move(probes);
                }
                if (combat) {
                    SortTargets(launched);
                    result["launched_targets"] = std::move(launched);
                }
                if (!entry.unit_limits.empty())
                    result["unit_limits"] = entry.unit_limits;
                Json row = {{"tick", tick}, {"regiment", entry.id.value}, {"source", PhaseSource(source)},
                            {"before", ExecutionJson(entry.before)}, {"after", std::move(result)},
                            {"decisions", std::move(decision_events)}};
                if (decision != decisions.end())
                    row["evaluated_decision"] = decision->second;
                rows.push_back(std::move(row));
            }
        } catch (...) {
            failed = true;
        }
    }

    void Sweep(RegimentId regiment, float step_m, float fraction, RegimentId blocker) noexcept override {
        if (auto *entry = Track(regiment)) {
            entry->step = step_m * fraction;
            entry->blocker = blocker;
        }
    }

    void UnitLimit(RegimentId regiment, UnitId unit, float step_m, UnitId blocker) noexcept override {
        if (auto *entry = Track(regiment)) {
            try {
                entry->unit_limits.push_back({{"unit", unit.value}, {"available_step_m", step_m},
                    {"blocking_unit", blocker ? Json(blocker.value) : Json(nullptr)}});
            } catch (...) {
                failed = true;
            }
        }
    }

    void Decision(RegimentId regiment, OrderId order, std::string_view reason) noexcept override {
        try {
            decisions.insert_or_assign({regiment, order}, reason);
        } catch (...) {
            failed = true;
        }
    }

    void CombatReach(RegimentId regiment, UnitId target, bool ranged) noexcept override {
        if (auto *entry = Track(regiment)) {
            (ranged ? entry->probed_ranged : entry->probed_melee) = true;
            if (target) {
                try {
                    entry->reachable.push_back(target.value);
                } catch (...) {
                    failed = true;
                }
            }
        }
    }

    Json rows = Json::array();
    std::map<std::pair<RegimentId, OrderId>, std::string> decisions;
    Tick observed_tick{};
    bool failed{};

  private:
    struct Entry {
        RegimentId id{};
        ExecutionState before{};
        std::vector<std::pair<UnitId, Vec3>> positions;
        std::optional<float> step;
        RegimentId blocker{};
        Json unit_limits = Json::array();
        bool probed_melee{}, probed_ranged{};
        std::vector<uint64_t> reachable;
    };
    Entry *Track(RegimentId id) noexcept {
        const auto entry = std::ranges::lower_bound(regiments_, id, {}, &Entry::id);
        return entry != regiments_.end() && entry->id == id ? &*entry : nullptr;
    }
    std::vector<Entry> regiments_;
    Tick first_tick_;
    size_t previous_events_{};
};

std::shared_ptr<command::ExecutionObserver> BattleTraceWriter::Observer() const {
    return detail_;
}

Result<bool> BattleTraceWriter::Begin(const std::filesystem::path &directory, const World &initial,
                                     const BattleTraceConfig &config) {
    if (ticks_.is_open())
        return TraceError<bool>("a recording is already open");
    if (config.grid && !ValidGrid(*config.grid))
        return TraceError<bool>("invalid navigation grid");
    try {
        const auto saved = SaveSnapshot(directory / "start.json", Capture(initial));
        if (!saved)
            return saved;
        Json header = {{"version", 1}, {"start_tick", initial.tick}, {"seed", initial.seed},
                       {"group_policy", config.group_policy},
                       {"group_order_commitment", config.group_order_commitment}};
        if (initial.paced_playback)
            header["paced_playback"] = true;
        if (config.grid) {
            const auto &grid = *config.grid;
            header["grid"] = {{"cell_m", grid.cell_m}, {"width", grid.width},
                              {"height", grid.height}, {"origin", grid.origin}};
        }
        detail_ = std::make_shared<Detail>(config.detailed_regiments, initial.tick);
        if (!config.detailed_regiments.empty()) {
            header["detailed_regiments"] = config.detailed_regiments;
        }
        ticks_.open(directory / "ticks.jsonl", std::ios::binary | std::ios::trunc);
        ticks_ << header.dump() << '\n' << std::flush;
        if (!ticks_)
            return TraceError<bool>("could not write the recording header");
        tick_ = sample_tick_ = initial.tick;
        samples_.clear();
        samples_.reserve(initial.regiments.size());
        for (const auto &regiment : initial.regiments)
            samples_.push_back({.id = regiment.id, .pose = regiment.pose, .waypoint = regiment.waypoint});
        std::ranges::sort(samples_, {}, &Sample::id);
        return {Status::Ok, true, {}};
    } catch (const std::exception &error) {
        return TraceError<bool>(error.what());
    }
}

Result<bool> BattleTraceWriter::Record(std::span<const CommandEnvelope> commands, const World &after,
                                      std::span<const Order> host_orders,
                                      std::optional<BattleTraceOutcome> mission_result) {
    if (!ticks_.is_open() || after.tick != tick_ + 1)
        return TraceError<bool>("recording expected the next committed tick");
    try {
        Json line = {{"tick", after.tick}, {"commands", commands}};
        if (detail_ && detail_->failed)
            return TraceError<bool>("could not capture execution diagnostics");
        if (detail_ && detail_->observed_tick == after.tick && !detail_->rows.empty())
            line["execution"] = std::move(detail_->rows);
        if (!host_orders.empty())
            line["host_orders"] = host_orders;
        if (mission_result)
            line["mission_result"] = {{"outcome", uint8_t(mission_result->outcome)},
                                      {"winner", mission_result->winner}};
        const bool sample = after.tick - sample_tick_ >= SampleInterval;
        Json stalls = Json::array(), summary = Json::array(), recoveries = Json::array();
        for (const auto &event : after.events) {
            if (event.kind != EventKind::DecisionTrace && event.kind != EventKind::AttackLaunched &&
                event.kind != EventKind::OrderChanged)
                continue;
            const auto regiment = EventRegiment(after, event);
            const auto entry = std::ranges::lower_bound(samples_, regiment, {}, &Sample::id);
            if (entry == samples_.end() || entry->id != regiment)
                continue;
            if (event.kind == EventKind::DecisionTrace) {
                entry->legacy_decision = event.reason;
                entry->legacy_decision_tick = after.tick;
            } else if (event.kind == EventKind::OrderChanged)
                entry->order_change_tick = after.tick;
            else
                entry->last_attack_tick = after.tick;
        }
        for (auto &entry : samples_) {
            const auto *regiment = FindRegiment(after, entry.id);
            if (!regiment)
                continue;
            auto phase = IntentPhase(after, *regiment);
            if (entry.last_attack_tick > sample_tick_ && phase != "destroyed" &&
                phase != "magic_immobilized" && phase != "passage_queue" && phase != "blocked_passage")
                phase = "active_combat";
            const uint64_t revision = regiment->order ? regiment->order->id.value : 0;
            if (revision != entry.revision)
                entry.decision.clear();
            if (revision == entry.revision && entry.legacy_decision_tick == after.tick &&
                entry.order_change_tick != after.tick)
                entry.decision = entry.legacy_decision;
            if (detail_ && detail_->observed_tick == after.tick) {
                const auto decision = detail_->decisions.find({entry.id, OrderId{revision}});
                if (decision != detail_->decisions.end())
                    entry.decision = decision->second;
            }
            const bool moving = Distance(entry.pose.position, regiment->pose.position) >= .15f ||
                std::abs(std::remainder(regiment->pose.yaw - entry.pose.yaw, 2.f * Pi)) >= .08f ||
                entry.waypoint != regiment->waypoint;
            PassageStats passage;
            if (const auto &transit = regiment->fortress_transit) {
                const bool new_passage = entry.segment != transit->segment || entry.revision != revision;
                if (new_passage) {
                    entry.passed_units.clear();
                    entry.passed_in_window = 0;
                    entry.passage_progress_tick = 0;
                }
                const auto previously_passed = entry.passed_units.size();
                passage = ObservePassage(after, *regiment, &entry.passed_units);
                const auto entered = entry.passed_units.size() - previously_passed;
                if (!new_passage && (entered || transit->best_remaining_m < entry.passage_remaining))
                    entry.passage_progress_tick = after.tick;
                if (!new_passage)
                    entry.passed_in_window += entered;
                entry.segment = transit->segment;
                entry.passage_remaining = transit->best_remaining_m;
                if ((phase == "passage_queue" || phase == "blocked_passage") &&
                    entry.passage_progress_tick > sample_tick_)
                    phase = "passage_progress";
            } else {
                entry.segment = 0;
                entry.passage_progress_tick = 0;
            }
            const bool stall_candidate = phase == "moving" || phase == "attack_without_route" ||
                phase == "march_without_route" || phase == "blocked_passage";
            const bool changed = phase != entry.phase || revision != entry.revision;
            if (moving || changed || !stall_candidate) {
                if (entry.reported_since) {
                    const auto resolution = moving ? "moved" :
                        phase == "moving" && entry.phase.ends_with("_without_route") ? "route_available" :
                        revision != entry.revision ? "order_changed" : "phase_changed";
                    recoveries.push_back({{"regiment", regiment->id.value}, {"tick", after.tick},
                                          {"first_tick", entry.reported_since}, {"phase", phase},
                                          {"resolution", resolution}});
                    entry.reported_since = 0;
                }
                entry.still_since = 0;
                entry.pose = regiment->pose;
                entry.waypoint = regiment->waypoint;
            }
            entry.phase = phase;
            entry.revision = revision;
            if (stall_candidate && !moving && !entry.still_since)
                entry.still_since = after.tick;
            if (!sample)
                continue;
            Json row = {{"regiment", regiment->id.value}, {"team", regiment->team},
                        {"phase", phase}, {"position", regiment->pose.position}, {"revision", revision},
                        {"waypoint", regiment->waypoint}, {"route_points", regiment->route.size()},
                        {"queue", passage.queue}, {"passed", passage.passed},
                        {"passed_in_window", entry.passed_in_window}};
            entry.passed_in_window = 0;
            if (phase == "awaiting_courier") {
                const auto *message = WaitingForCourier(after, entry.id);
                row["message"] = message->id.value;
                if (message->delivery_tick > after.tick)
                    row["next_opportunity_tick"] = message->delivery_tick;
            }
            summary.push_back(row);
            if (!entry.still_since || after.tick - entry.still_since + 1 < 2 * SampleInterval)
                continue;
            const auto seconds = (after.tick - entry.still_since + 1) / SampleInterval;
            row["seconds"] = seconds;
            row["first_tick"] = entry.reported_since = entry.still_since;
            row["reason"] = StallReason(after, *regiment, phase);
            row["ai_action"] = regiment->ai_action;
            if (!entry.decision.empty())
                row["last_decision"] = entry.decision;
            if (regiment->decision_tick >= after.tick)
                row["next_opportunity_tick"] = regiment->decision_tick;
            if (const auto *jam = MarkedGateJam(after, regiment->id))
                row["blocking_unit"] = jam->unit.value;
            if (regiment->order)
                row["order"] = *regiment->order;
            stalls.push_back(std::move(row));
        }
        if (!recoveries.empty())
            line["stall_recoveries"] = std::move(recoveries);
        if (sample) {
            if (!stalls.empty())
                line["stalls"] = std::move(stalls);
            line["intent_summary"] = std::move(summary);
            line["hash"] = StateHash(after);
            sample_tick_ = after.tick;
        }
        ticks_ << line.dump() << '\n';
        if (sample)
            ticks_.flush();
        if (!ticks_)
            return TraceError<bool>("could not write the recorded tick");
        tick_ = after.tick;
        return {Status::Ok, true, {}};
    } catch (const std::exception &error) {
        return TraceError<bool>(error.what());
    }
}

Result<bool> BattleTraceWriter::Finish(const World &world, std::span<const Order> host_orders) {
    if (!ticks_.is_open() || world.tick != tick_)
        return TraceError<bool>("recording end does not match the last committed tick");
    try {
        Json final = {{"end", world.tick}, {"hash", StateHash(world)}};
        if (!host_orders.empty())
            final["host_orders"] = host_orders;
        ticks_ << final.dump() << '\n';
        ticks_.close();
        return ticks_ ? Result<bool>{Status::Ok, true, {}}
                      : TraceError<bool>("could not finish the battle recording");
    } catch (const std::exception &error) {
        return TraceError<bool>(error.what());
    }
}

Result<bool> AdvanceBattleTraceFrame(World &world, const BattleTraceFrame &frame,
                                     const SimulationOptions &options, const NavigationService &nav,
                                     bool verify_hash) {
    if (frame.tick != (frame.end ? world.tick : world.tick + 1))
        return TraceError<bool>("missing or out-of-order recorded tick");
    for (const auto &order : frame.host_orders)
        if (SubmitOrder(world, order) != Status::Ok)
            return TraceError<bool>("a recorded host order was rejected");
    if (!frame.end) {
        const auto advanced = Step(world, frame.commands, options, nav);
        if (!advanced)
            return {advanced.status, {}, advanced.diagnostics};
        if (frame.mission_result) {
            world.outcome = frame.mission_result->outcome;
            world.winner_team = frame.mission_result->winner;
            ExpireTimeReturns(world);
        }
    }
    if (verify_hash && frame.hash && *frame.hash != StateHash(world))
        return TraceError<bool>(std::string(frame.end ? "final state mismatch at tick " : "state mismatch at tick ") +
                                std::to_string(world.tick));
    return {Status::Ok, true, {}};
}

namespace {
BattleTraceFrame ReadTraceFrame(const Json &line) {
    BattleTraceFrame frame;
    frame.end = line.contains("end");
    frame.tick = ReadJsonUnsigned(line.at(frame.end ? "end" : "tick"), UINT64_MAX, "invalid tick");
    if (line.contains("host_orders"))
        frame.host_orders = line.at("host_orders").get<std::vector<Order>>();
    if (frame.end || line.contains("hash"))
        frame.hash = ReadJsonUnsigned(line.at("hash"), UINT64_MAX, "invalid hash");
    if (!frame.end) {
        frame.commands = line.at("commands").get<std::vector<CommandEnvelope>>();
        if (line.contains("mission_result")) {
            const auto &result = line.at("mission_result");
            frame.mission_result = BattleTraceOutcome{BattleOutcome(ReadJsonUnsigned(result.at("outcome"),
                uint8_t(BattleOutcome::Draw), "invalid mission outcome")), result.at("winner").get<int32_t>()};
        }
        if (line.contains("stalls"))
            frame.stalls = line.at("stalls").size();
    }
    return frame;
}

Result<BattleTracePrefix> ReadTrace(const std::filesystem::path &directory,
                                   std::optional<Tick> at_tick, Tick through) {
    const auto loaded = LoadSnapshot(directory / "start.json");
    if (!loaded)
        return {loaded.status, {}, loaded.diagnostics};
    auto restored = Restore(loaded.value);
    if (!restored)
        return {restored.status, {}, restored.diagnostics};
    BattleTracePrefix prefix;
    prefix.world = std::move(restored.value);
    auto &world = prefix.world;
    prefix.start_tick = prefix.verified_tick = world.tick;
    try {
        if (at_tick) {
            // Restore rejects command state and command setup in schema v2.
            if (!world.command_state ||
                world.scenario.fortress || !world.scenario.siege_segments.empty() ||
                !world.magic_casts.empty() || !world.magic_effects.empty() ||
                std::ranges::any_of(world.scenario.officers, [](const auto &officer) {
                    return officer.magic_school != MagicSchool::None;
                }))
                return TraceError<BattleTracePrefix>("command forks require a v3 field command snapshot without siege or magic");
            if (*at_tick < world.tick || through < *at_tick)
                return TraceError<BattleTracePrefix>("fork tick is outside the recording");
        }
        std::ifstream stream(directory / "ticks.jsonl", std::ios::binary);
        std::string text;
        if (!std::getline(stream, text))
            return TraceError<BattleTracePrefix>("missing recording header");
        const auto header = Json::parse(text);
        if (header.at("version") != 1 || header.at("start_tick") != world.tick ||
            header.at("seed") != world.seed)
            return TraceError<BattleTracePrefix>("recording does not match the starting snapshot");

        world.paced_playback = header.value("paced_playback", false);
        FlatNavigationService flat;
        std::optional<GridNavigationService> grid;
        if (header.contains("grid")) {
            const auto &value = header.at("grid");
            const NavigationGridGeometry geometry{value.at("cell_m").get<float>(),
                uint32_t(ReadJsonUnsigned(value.at("width"), 2048, "invalid grid width")),
                uint32_t(ReadJsonUnsigned(value.at("height"), 2048, "invalid grid height")),
                value.at("origin").get<Vec3>()};
            if (!ValidGrid(geometry))
                return TraceError<BattleTracePrefix>("invalid navigation grid");
            prefix.config.grid = geometry;
            grid.emplace(world.scenario.obstacles, geometry.cell_m, geometry.width, geometry.height,
                         geometry.origin);
        } else if (at_tick) {
            return TraceError<BattleTracePrefix>("command forks require the recorded navigation grid");
        }
        const auto &nav = grid ? static_cast<const NavigationService &>(*grid)
                               : static_cast<const NavigationService &>(flat);
        prefix.config.group_policy = header.at("group_policy").get<std::string>();
        prefix.config.group_order_commitment = header.at("group_order_commitment").get<bool>();
        if (header.contains("detailed_regiments"))
            prefix.config.detailed_regiments = header.at("detailed_regiments").get<std::vector<RegimentId>>();
        std::optional<command::GroupPolicy> policy;
        if (!prefix.config.group_policy.empty()) {
            std::istringstream weights(prefix.config.group_policy);
            policy = command::LoadGroupPolicy(weights);
            if (!policy)
                return TraceError<BattleTracePrefix>("invalid recorded group policy");
        }
        const SimulationOptions options{50, 1, policy ? &*policy : nullptr,
                                        prefix.config.group_order_commitment};
        Tick read_tick = world.tick;
        bool ended = false;
        while (std::getline(stream, text)) {
            // A process interruption can leave an unterminated partial final row.
            if (stream.eof())
                break;
            if (ended)
                return TraceError<BattleTracePrefix>("unexpected input after the final tick");
            auto frame = ReadTraceFrame(Json::parse(text));
            if (frame.tick != (frame.end ? read_tick : read_tick + 1))
                return TraceError<BattleTracePrefix>("missing or out-of-order recorded tick");
            read_tick = frame.tick;
            ended = frame.end;
            if (at_tick && frame.tick > through)
                break;
            if (at_tick && (frame.tick > *at_tick || (frame.end && frame.tick == *at_tick))) {
                prefix.continuation.push_back(std::move(frame));
                continue;
            }
            const auto advanced = AdvanceBattleTraceFrame(world, frame, options, nav, true);
            if (!advanced)
                return {advanced.status, {}, advanced.diagnostics};
            if (frame.hash)
                prefix.verified_tick = world.tick;
            prefix.summary.complete = frame.end;
            prefix.summary.stall_samples += frame.stalls;
        }
        if (stream.bad())
            return TraceError<BattleTracePrefix>("could not read recorded ticks");
        if (at_tick && world.tick != *at_tick)
            return TraceError<BattleTracePrefix>("fork tick is outside the recording");
        prefix.summary.tick = world.tick;
        prefix.summary.hash = StateHash(world);
        return {Status::Ok, std::move(prefix), {}};
    } catch (const std::exception &error) {
        return TraceError<BattleTracePrefix>(error.what());
    }
}
} // namespace

Result<BattleTracePrefix> LoadBattleTracePrefix(const std::filesystem::path &directory, Tick at_tick, Tick through) {
    return ReadTrace(directory, at_tick, through);
}

Result<BattleTraceSummary> ReplayBattleTrace(const std::filesystem::path &directory) {
    const auto replay = ReadTrace(directory, std::nullopt, 0);
    return {replay.status, replay.value.summary, replay.diagnostics};
}
} // namespace battle::io
