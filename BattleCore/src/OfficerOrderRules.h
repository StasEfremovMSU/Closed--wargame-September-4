#pragma once
#include "battle/OfficerOrders.h"

namespace battle {
constexpr Tick OfficerVolleyPreparationTicks = 12;

inline bool ValidOfficerOrderCommand(const Command &command) {
    return command.kind == CommandKind::OfficerOrder
        ? command.unit && command.regiment && IsOfficerOrderAction(command.officer_order)
        : command.officer_order == OfficerOrderAction::None;
}

inline bool HasOfficerOrder(const World &w, const RegimentState &r, OfficerOrderAction action) {
    return r.officer_order.action == action && w.tick < r.officer_order.active_until;
}

inline Vec3 RegimentRallyPoint(const World &w, const RegimentState &r) {
    if (HasOfficerOrder(w, r, OfficerOrderAction::RallyToStandard) &&
        r.order && r.order->id == r.officer_order.movement_order && r.order->status == OrderStatus::Active)
        return r.order->point;
    return r.rally_point;
}

struct PathResult;
PathResult FindOfficerRallyRoute(const NavigationService &, const World &, const RegimentState &, Vec3 destination);
void ApplyOfficerOrder(World &, const Command &, const NavigationService &,
                       std::optional<command::IssueRevision> = {});
void CancelOfficerOrder(World &, RegimentState &);
void UpdateOfficerOrders(World &);
bool ValidateOfficerOrderState(const World &, const RegimentState &);
OfficerOrderStatus AssessOfficerVolley(const World &, const RegimentState &, Tick release_tick);
void PrepareOfficerVolley(World &, RegimentState &);
void CancelOfficerVolleyWindup(World &, RegimentState &);
}
