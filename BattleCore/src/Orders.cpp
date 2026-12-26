#include "battle/Orders.h"
#include "battle/Control.h"
#include "battle/Magic.h"
#include "battle/Officers.h"
#include "battle/World.h"
#include "CommandBrainCommon.h"
#include "FieldCombat.h"
namespace battle {
bool ValidFireDirective(const RegimentFireDirective &directive) {
    if (directive.mode > RegimentFireMode::ClearTarget || !Finite(directive.point))
        return false;
    if (directive.mode == RegimentFireMode::TargetArea)
        return !directive.target;
    const bool target_needed = directive.mode == RegimentFireMode::TargetRegiment ||
                               directive.mode == RegimentFireMode::TargetScreen;
    return bool(directive.target) == target_needed && directive.point == Vec3{};
}

bool ValidOrderShape(const Order &order) {
    return Finite(order.point) && uint8_t(order.type) <= uint8_t(OrderType::AttachToInfantry) &&
           (order.type != OrderType::AttachToInfantry ||
            (order.target_regiment && !order.target_unit && !order.issuer && !order.maneuver_group)) &&
           uint8_t(order.pace) <= uint8_t(MovementPace::Run) &&
           (!order.facing || std::isfinite(*order.facing)) &&
           (!order.maneuver_group || order.type == OrderType::MoveTo) &&
           (!order.move_columns || (order.type == OrderType::MoveTo && *order.move_columns > 0));
}
Status SubmitOrder(World &w, const Order &input) {
    auto *r = FindRegiment(w, input.recipient);
    if (!r)
        return Status::NotFound;
    if (r->wall_detachment && !IsHolding(input.type))
        return Status::Conflict;
    if (!ValidOrderShape(input) || input.id.value == UINT64_MAX ||
        (!input.id && w.next_order_id == UINT64_MAX))
        return Status::InvalidInput;
    if (input.type == OrderType::AttachToInfantry) {
        const auto *infantry = FindRegiment(w, input.target_regiment);
        const auto *member = r->units.size() == 1 ? FindUnit(w, r->units.front()) : nullptr;
        if (!infantry || !member || !CanAttachToInfantry(w, *r, *infantry) ||
            NearbyInfantryRegiment(w, *member) != infantry->id)
            return Status::Conflict;
    }
    Order o = input;
    if (!o.id)
        o.id = {w.next_order_id++};
    else
        w.next_order_id = std::max(w.next_order_id, o.id.value + 1);
    if (IsAttacking(o.type)) {
        bool target = true;
        if (o.target_unit) {
            auto *u = FindUnit(w, o.target_unit);
            target = u && u->alive && UnitTeam(w, *u) != r->team;
        } else if (o.target_regiment) {
            auto *t = FindRegiment(w, o.target_regiment);
            target = t && !t->units.empty() && t->team != r->team;
        }
        if (!target) {
            o.status = OrderStatus::Failed;
            if (!r->order || r->order->status != OrderStatus::Active)
                r->order = o;
            return Status::NotFound;
        }
    }
    o.status = OrderStatus::Pending;
    w.pending_orders.push_back(o);
    return Status::Ok;
}

bool HasPersonalOrder(const RegimentState &r) {
    return r.personal_order && r.personal_order->end == PersonalOrderEnd::None;
}

bool InUnsafeOrderTransition(const World &w, const RegimentState &r) {
    if (!w.scenario.fortress)
        return false;
    if (r.fortress_transit)
        return true;
    const auto member = [&](UnitId id) {
        if (!id)
            return false;
        const auto *unit = FindUnit(w, id);
        return unit && unit->alive && unit->regiment == r.id;
    };
    return std::ranges::any_of(w.fortress_climbs, [&](const auto &climb) {
        return climb.underway && member(climb.unit);
    }) || std::ranges::any_of(w.siege_towers, [&](const auto &tower) {
        return std::ranges::any_of(tower.boarders, [&](const auto &boarder) {
            return boarder.phase >= SiegeTowerBoardingPhase::Mounting && member(boarder.unit);
        });
    }) || std::ranges::any_of(r.units, [&](UnitId id) {
        return FindUnit(w, id)->fortress_descending;
    });
}

void EndPersonalOrder(World &w, RegimentState &r, PersonalOrderEnd end) {
    if (!HasPersonalOrder(r))
        return;
    auto &personal = *r.personal_order;
    personal.end = end;
    if (r.following_officer == personal.officer)
        ClearRegimentFollowing(w, personal.officer);
    if (r.order && r.order->id == personal.order) {
        if (r.order->status == OrderStatus::Active)
            r.order->status = OrderStatus::Cancelled;
        r.order->player_direct = false;
        r.order->player_revision.reset();
    }
    std::erase_if(w.pending_orders, [&](const Order &order) {
        return order.recipient == r.id && order.id == personal.order;
    });
    r.route.clear();
    r.waypoint = 0;
    r.march_lane.reset();
    r.retreat_waypoint.reset();
    r.staff_fire_target = {};
    ResetRegimentDecision(w, r);
    command::detail::ReportPersonalHandoff(w, r.id, end == PersonalOrderEnd::Unreachable);
    const char *reason = "personal order returned to group";
    if (end == PersonalOrderEnd::Unreachable)
        reason = "personal order could not be completed";
    else if (end == PersonalOrderEnd::Replaced)
        reason = "personal order replaced by player";
    else if (end == PersonalOrderEnd::Expired)
        reason = "personal order expired";
    else if (end == PersonalOrderEnd::Dispersed)
        reason = "personal order interrupted by rout or loss of regiment";
    w.events.push_back({{w.next_event_id++}, w.tick, EventKind::OrderChanged,
                        personal.officer, {}, r.id, 0.f, reason});
}

void StartPersonalFollow(World &w, RegimentState &r, UnitId officer, command::IssueRevision revision) {
    if (r.order && r.order->player_direct) {
        r.order->player_direct = false;
        r.order->player_revision.reset();
        r.order->status = OrderStatus::Cancelled;
    }
    std::erase_if(w.pending_orders, [&](const Order &order) {
        return order.recipient == r.id && order.player_revision && *order.player_revision < revision;
    });
    r.personal_order = PersonalOrder{revision, officer, {}, PersonalCompletion::Follow,
                                     PersonalOrderEnd::None, r.pose.position};
}

void FinishPersonalFollow(World &w, RegimentState &r) {
    if (!w.scenario.rules.tactical_command || !HasPersonalOrder(r) ||
        r.personal_order->completion != PersonalCompletion::Follow || r.personal_order->order)
        return;
    auto &personal = *r.personal_order;
    const auto goal = r.waypoint < r.route.size() ? r.route.back() : r.pose;
    const auto issuer = std::ranges::find(w.officers, personal.officer, &OfficerSpec::unit);
    if (issuer == w.officers.end())
        return;
    Order order;
    order.issuer = issuer->id;
    order.recipient = r.id;
    order.type = OrderType::MoveTo;
    order.priority = PlayerOrderPriority;
    order.point = goal.position;
    order.facing = goal.yaw;
    order.created_tick = order.delivery_tick = w.tick;
    order.player_direct = true;
    order.player_revision = personal.revision;
    if (SubmitOrder(w, order) == Status::Ok) {
        personal.objective = goal.position;
        personal.order = w.pending_orders.back().id;
    }
}

void UpdatePersonalOrders(World &w) {
    if (!w.scenario.rules.tactical_command)
        return;
    for (auto &r : w.regiments) {
        if (!HasPersonalOrder(r) || InUnsafeOrderTransition(w, r) || IsTimeSuspended(w, r.id))
            continue;
        auto &personal = *r.personal_order;
        if (r.units.empty() || (r.panic && (!r.order || r.order->type != OrderType::Rally))) {
            EndPersonalOrder(w, r, PersonalOrderEnd::Dispersed);
            continue;
        }
        const auto *officer = FindUnit(w, personal.officer);
        const bool left = w.controlled != personal.officer || !officer || !officer->alive;
        if (personal.completion == PersonalCompletion::Follow && !personal.order) {
            if (left)
                FinishPersonalFollow(w, r);
            else if (r.following_officer != personal.officer)
                EndPersonalOrder(w, r, PersonalOrderEnd::Completed);
            continue;
        }
        if (!r.order || r.order->id != personal.order) {
            if (std::ranges::none_of(w.pending_orders, [&](const Order &order) {
                    return order.recipient == r.id && order.id == personal.order;
                }))
                EndPersonalOrder(w, r, PersonalOrderEnd::Unreachable);
            continue;
        }
        auto &order = *r.order;
        if (order.expiry_tick && order.expiry_tick <= w.tick) {
            EndPersonalOrder(w, r, PersonalOrderEnd::Expired);
            continue;
        }
        if (!left)
            continue;
        if (personal.completion == PersonalCompletion::Attack) {
            const auto *target = order.target_unit ? FindUnit(w, order.target_unit) : nullptr;
            const auto enemy_id = target ? target->regiment : order.target_regiment;
            const auto *enemy = FindRegiment(w, enemy_id);
            if ((order.target_unit && (!target || !target->alive)) ||
                (enemy_id && (!enemy || enemy->units.empty()))) {
                order.status = OrderStatus::Completed;
            } else if (order.status == OrderStatus::Active) {
                constexpr float PursuitLimitM = 60.f;
                const auto sight = ObserveRegiment(w, r);
                const auto seen = std::ranges::find(sight.enemies, enemy_id, &Contact::id);
                if (seen != sight.enemies.end()) {
                    if (enemy->panic || Distance(seen->position, personal.objective) > PursuitLimitM)
                        order.status = OrderStatus::Completed;
                    else
                        order.point = seen->position;
                } else if (r.waypoint >= r.route.size() && Distance(r.pose.position, order.point) < .25f) {
                    order.status = OrderStatus::Completed;
                }
            }
        }
        if (order.status == OrderStatus::Failed || order.status == OrderStatus::Cancelled) {
            EndPersonalOrder(w, r, PersonalOrderEnd::Unreachable);
            continue;
        }
        if (personal.completion == PersonalCompletion::Hold || order.status != OrderStatus::Completed)
            continue;
        const bool formed = personal.completion == PersonalCompletion::Attack ||
            std::ranges::all_of(r.units, [&](UnitId id) {
                const auto *unit = FindUnit(w, id);
                return id == w.controlled || !unit || !unit->alive ||
                    Distance(unit->pose.position, unit->slot.position) <= std::max(1.5f, r.formation.spacing_m * 2.f);
            });
        if (formed)
            EndPersonalOrder(w, r, PersonalOrderEnd::Completed);
    }
}
} // namespace battle
