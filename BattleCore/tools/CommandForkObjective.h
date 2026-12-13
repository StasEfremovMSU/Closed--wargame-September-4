#pragma once

#include "JsonBindings.h"
#include "RegimentCampaignField.h"

namespace battle::io::command_fork {
using namespace command;

inline const CommandTask *ActiveAssignment(const NodeRuntime &runtime, Tick tick) {
    const auto *assignment = campaign::field::ActiveTask(&runtime, tick);
    return assignment && assignment->recipient == runtime.node ? assignment : nullptr;
}

inline bool ObserveObjective(nlohmann::json &record, Tick tick, const RegimentState &regiment, const Order &order,
                             const NodeRuntime &runtime, const auto &contested) {
    const auto *assignment = ActiveAssignment(runtime, tick);
    if (record.at("parent_task") != (assignment ? assignment->id : TaskId{}).value)
        return false;
    const bool arriving = assignment && assignment->action == TaskKind::MoveToArea;
    const bool capturing = assignment && assignment->action == TaskKind::Attack &&
        assignment->intent.objective_radius_m > 0.f;
    const bool withdrawing = assignment ? assignment->action == TaskKind::Withdraw ||
        assignment->action == TaskKind::Rally : IsWithdrawing(order.type);
    const bool holding = assignment ? assignment->action == TaskKind::HoldArea ||
        assignment->action == TaskKind::Defend || assignment->action == TaskKind::Screen ||
        assignment->action == TaskKind::Reserve || assignment->action == TaskKind::Reform : IsHolding(order.type);
    if ((!holding && !withdrawing && !arriving && !capturing) || !record.contains("activated_tick"))
        return true;
    const auto point = assignment ? assignment->intent.objective_position : order.point;
    const auto radius = assignment ? std::max(1.f, assignment->intent.objective_radius_m) : 5.f;
    const bool running = order.status == OrderStatus::Active || order.status == OrderStatus::Completed;
    const bool present = running && !regiment.units.empty() && !regiment.panic &&
        Distance(regiment.pose.position, point) <= radius;
    if (withdrawing) {
        record["objective_execution"] = double(present && !regiment.melee_engaged);
    } else if (arriving || capturing) {
        record["objective_execution"] = double(present && (!capturing || !contested(point, radius, regiment.team)));
    } else {
        const auto elapsed = tick > record.at("activated_tick").get<Tick>();
        const auto observations = record.value("objective_observed_ticks", 0u) + elapsed;
        const auto held = record.value("objective_held_ticks", 0u) +
            (elapsed && present && !contested(point, radius, regiment.team));
        record["objective_observed_ticks"] = observations;
        record["objective_held_ticks"] = held;
        record["objective_execution"] = observations ? double(held) / observations : 0.;
    }
    return true;
}

} // namespace battle::io::command_fork
