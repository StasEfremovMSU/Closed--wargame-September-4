#include "OfficerOrderRules.h"
#include "CavalryTuning.h"
#include "RegimentStandardRules.h"
#include "BookTerrainNavigation.h"
#include "FieldCombat.h"
#include "Fortress.h"
#include "MagicRules.h"
#include "Routing.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/MagicCircle.h"
#include "battle/Navigation.h"
#include "battle/command/Services.h"
#include <limits>

namespace battle {
namespace {
using Action = OfficerOrderAction;
using Availability = OfficerOrderStatus;

struct Timing { Tick duration, cooldown; };
constexpr std::array<Timing, OfficerOrderCount> Timings{{
    {100, 220}, {100, 240}, {55, 200}, {80, 180}, {160, 360},
    {OfficerVolleyPreparationTicks + 1, 220}, {100, 320}
}};
constexpr float StandardReachM = 12.f;

constexpr size_t Index(Action action) { return size_t(action) - 1; }

const OfficerSpec *OfficerRecord(const World &w, OfficerId id) {
    const auto at = std::ranges::lower_bound(w.officers, id, {}, &OfficerSpec::id);
    return at != w.officers.end() && at->id == id ? &*at : nullptr;
}

bool IsOrdinaryFigure(const UnitState &unit) {
    return unit.platform == BattlePlatform::None && !unit.time_skiff &&
           EffectiveMonsterKind(unit) == MonsterKind::None;
}

bool IssuerAvailable(const World &w, UnitId issuer, const RegimentState &r) {
    const auto *officer = FindUnit(w, issuer);
    return issuer && w.controlled == issuer && officer && officer->alive &&
        officer->control == ControlMode::PlayerControlled && IsOrdinaryFigure(*officer) &&
        !IsAirbornePegasus(w, *officer) && !IsTimeSuspended(w, officer->regiment, issuer) &&
        !IsSiegeEquipmentCrew(w, issuer) &&
        (CanCommandRegiment(w, issuer, r.id) || CanTemporarilyCommandRegiment(w, issuer, r.id)) &&
        (!(MagicModifiers(w, r.id).flags & 512) || officer->regiment == r.id);
}

bool SuitableRegiment(const World &w, const RegimentState &r, UnitId issuer) {
    if (r.wall_detachment || r.autonomous_single_figure || r.flight_capable || r.requires_undead_leadership ||
        IsIntactMagicCircleRegiment(w, r))
        return false;
    bool has_formed_figures = false;
    for (const auto id : r.units) {
        const auto *unit = FindUnit(w, id);
        if (!unit || !unit->alive)
            continue;
        if (!IsOrdinaryFigure(*unit) || IsSiegeEquipmentCrew(w, id))
            return false;
        if (id != issuer && !unit->skirmisher && !unit->skirmisher_returning &&
            !IsTimeSuspended(w, r.id, id))
            has_formed_figures = true;
    }
    return has_formed_figures;
}

const UnitState *AvailableCarrier(const World &w, const RegimentState &r, const OfficerSpec &officer) {
    if (officer.role != 3)
        return nullptr;
    const auto *posted = FindUnit(w, officer.unit);
    if (!posted || posted->regiment != r.id)
        return nullptr;
    const auto *unit = FriendlyStandardCarrier(w, officer.unit);
    return unit && (unit->regiment != r.id || std::ranges::find(r.units, unit->id) != r.units.end()) &&
        !unit->skirmisher && !unit->skirmisher_returning && !IsTimeSuspended(w, unit->regiment, unit->id) &&
        !IsSiegeEquipmentCrew(w, unit->id) ? unit : nullptr;
}

bool StandardAvailable(const World &w, const RegimentState &r, UnitId id) {
    return std::ranges::any_of(w.officers, [&](const auto &officer) {
        const auto *carrier = AvailableCarrier(w, r, officer);
        return carrier && carrier->id == id;
    });
}

UnitId StandardFor(const World &w, const RegimentState &r) {
    UnitId standard;
    float best = StandardReachM;
    for (const auto &officer : w.officers) {
        const auto *carrier = AvailableCarrier(w, r, officer);
        if (!carrier)
            continue;
        const auto distance = Distance(r.pose.position, carrier->pose.position);
        if (distance < best || (distance == best && (!standard || carrier->id < standard))) {
            best = distance;
            standard = carrier->id;
        }
    }
    return standard;
}

class RetreatNavigation final : public NavigationService {
    const NavigationService &navigation;
    const RetreatThreats &threats;

public:
    RetreatNavigation(const NavigationService &base, const RetreatThreats &danger)
        : navigation(base), threats(danger) {}

    PathResult FindPath(const PathRequest &request) const override {
        auto constrained = request;
        constrained.segment_clear = [&](Pose from, Pose to) {
            return threats.Clears(from.position, to.position) &&
                (!request.segment_clear || request.segment_clear(from, to));
        };
        return navigation.FindPath(constrained);
    }
};

UnitId JuniorFor(const World &w, const RegimentState &r, const UnitState &sender, float range) {
    const auto eligible = [&](const OfficerSpec *spec, bool detached_allowed = false) -> UnitId {
        if (!spec || (spec->role != 1 && spec->role != 2) || spec->unit == sender.id)
            return {};
        const auto *junior = FindUnit(w, spec->unit);
        if (!junior || !junior->alive ||
            (junior->regiment != r.id && (!detached_allowed || junior->regiment)) ||
            UnitTeam(w, *junior) != r.team || !IsOrdinaryFigure(*junior) ||
            junior->skirmisher || junior->skirmisher_returning || IsTimeSuspended(w, junior->regiment, junior->id) ||
            IsSiegeEquipmentCrew(w, junior->id) || Distance(sender.pose.position, junior->pose.position) > range)
            return {};
        return junior->id;
    };

    const command::CommandHierarchy *hierarchy = w.command_state ? &w.command_state->hierarchy : nullptr;
    if (hierarchy) {
        const auto leaf = std::ranges::find(hierarchy->nodes, r.id, &command::CommandNode::regiment);
        if (leaf != hierarchy->nodes.end()) {
            if (const auto junior = eligible(OfficerRecord(w, leaf->commander)))
                return junior;
            const auto commands_elsewhere = [&](OfficerId id, command::NodeId post) {
                return std::ranges::any_of(hierarchy->nodes, [&](const auto &node) {
                    return node.id != post && node.commander == id;
                });
            };
            const auto deputy_at = [&](const command::CommandNode &post) -> UnitId {
                const bool detached = post.level != command::Level::Regiment;
                for (const auto id : post.succession)
                    if (!commands_elsewhere(id, post.id))
                        if (const auto junior = eligible(OfficerRecord(w, id), detached))
                            return junior;
                for (const auto &staff : hierarchy->support)
                    if (staff.command == post.id && staff.duty == command::SupportDuty::Deputy &&
                        !commands_elsewhere(staff.officer, post.id))
                        if (const auto junior = eligible(OfficerRecord(w, staff.officer), detached))
                            return junior;
                return {};
            };
            if (const auto junior = deputy_at(*leaf))
                return junior;
            auto parent = leaf->parent;
            for (size_t i = 0; parent && i < hierarchy->nodes.size(); ++i) {
                const auto *post = command::FindNode(*hierarchy, parent);
                if (!post)
                    break;
                const auto *commander = OfficerRecord(w, post->commander);
                if (commander && commander->unit == sender.id)
                    if (const auto junior = deputy_at(*post))
                        return junior;
                parent = post->parent;
            }
        }
    }
    for (const auto &officer : w.officers) {
        if (hierarchy && std::ranges::any_of(hierarchy->nodes, [&](const auto &node) {
                return node.commander == officer.id;
            }))
            continue;
        if (const auto junior = eligible(&officer))
            return junior;
    }
    return {};
}

Availability SignalStatus(LocalSignalStatus status) {
    switch (status) {
    case LocalSignalStatus::Ready: return Availability::Ready;
    case LocalSignalStatus::NoOfficer: return Availability::NoOfficer;
    case LocalSignalStatus::NoRegiment: return Availability::NoRegiment;
    case LocalSignalStatus::EnemyRegiment: return Availability::EnemyRegiment;
    case LocalSignalStatus::OutsideCommand: return Availability::OutsideCommand;
    case LocalSignalStatus::OutOfRange: return Availability::OutOfRange;
    }
    return Availability::NoOfficer;
}

Availability SharedAvailability(const World &w, const RegimentState *r, UnitId issuer,
                                LocalSignalStatus signal) {
    if (!w.scenario.rules.local_player_signals)
        return Availability::Disabled;
    if (signal != LocalSignalStatus::Ready)
        return SignalStatus(signal);
    if (!IssuerAvailable(w, issuer, *r))
        return Availability::NoOfficer;
    if (!SuitableRegiment(w, *r, issuer))
        return Availability::UnsuitableTroops;
    if (IsDeploying(w, *r) || r->fortress_transit || UsesCourtyardAssault(w, *r) ||
        UsesFortressGateDefense(w, *r) || CourtyardAttackTarget(w, *r))
        return Availability::Busy;
    return Availability::Ready;
}

bool IsMovement(Action action) {
    return action == Action::Advance || action == Action::RallyToStandard;
}

std::optional<Pose> AdvanceGoal(const World &w, const RegimentState &r) {
    const auto forward = Forward(r.pose.yaw);
    const bool mounted = std::ranges::count_if(r.units, [&](UnitId id) {
        return IsHorseCavalry(*FindUnit(w, id));
    }) > std::ptrdiff_t(r.units.size() / 2);
    // Keep the short steps in confined ground. This remains a timed run,
    // without the target or impact phase of a melee assault.
    for (const float distance : {15.f, 10.f, 7.5f, 5.f, 2.5f, 1.25f}) {
        if (!mounted && distance > 5.f)
            continue;
        const Pose goal{r.pose.position + forward * distance, r.pose.yaw};
        if (const auto &bounds = w.scenario.field_bounds) {
            const auto body = Footprint(r);
            const auto limit = TerrainFieldInset(*bounds, goal.yaw, .5f * body.depth_m, .5f * body.width_m);
            if (std::abs(goal.position.x) > limit.x || std::abs(goal.position.y) > limit.y)
                continue;
        }
        if (CanContinueFormationMarch(w, r, goal) && FormationRouteSegmentClear(w, r, goal))
            return goal;
    }
    return {};
}

Availability CheckAction(const World &w, const RegimentState &r, UnitId issuer, Action action,
                         const NavigationService &navigation) {
    const auto &state = r.officer_order;
    if (state.ready_ticks[Index(action)] > w.tick)
        return Availability::Cooldown;
    if (state.active_until > w.tick || w.tick > std::numeric_limits<Tick>::max() - Timings[Index(action)].cooldown)
        return Availability::Busy;
    if (std::ranges::any_of(w.pending_orders, [&](const Order &order) {
            return order.recipient == r.id && order.delivery_tick <= w.tick &&
                (!order.expiry_tick || order.expiry_tick > w.tick) &&
                (order.player_direct || order.priority >= PlayerOrderPriority);
        }))
        return Availability::Busy;
    if (r.panic && (action != Action::RallyToStandard || r.cannot_rally))
        return Availability::Routed;
    if ((action == Action::HoldFormation || action == Action::StandFast) && !w.scenario.rules.regiment_tactics)
        return Availability::UnsuitableTroops;
    const auto *order = r.order && r.order->status == OrderStatus::Active ? &*r.order : nullptr;
    const bool withdrawing = order && IsWithdrawing(order->type);
    if ((IsMovement(action) || action == Action::FollowMe) &&
        (r.melee_engaged || (order && (order->maneuver_group || order->priority > PlayerOrderPriority)) ||
         (r.following_officer && action != Action::FollowMe)))
        return Availability::Busy;
    if (action == Action::FollowMe && r.following_officer &&
        (r.following_officer != issuer || r.follow_position != RegimentFollowPosition::BehindOfficer))
        return Availability::Busy;
    if ((action == Action::CloseRanks || action == Action::Volley) &&
        (r.melee_engaged || withdrawing))
        return Availability::Busy;
    if (action == Action::Advance && !AdvanceGoal(w, r))
        return Availability::NoPath;
    if (action == Action::RallyToStandard) {
        const auto standard = StandardFor(w, r);
        if (!standard)
            return Availability::NoStandard;
        if (FindOfficerRallyRoute(navigation, w, r, FindUnit(w, standard)->pose.position).status != Status::Ok)
            return Availability::NoPath;
    }
    if (action == Action::Volley)
        return AssessOfficerVolley(w, r, w.tick + OfficerVolleyPreparationTicks);
    return Availability::Ready;
}

void EmitOrder(World &w, const Command &command, Availability result, UnitId junior = {}) {
    const auto kind = result == Availability::Ready ? EventKind::OfficerOrder : EventKind::CommandRejected;
    w.events.push_back({{w.next_event_id++}, w.tick, kind, command.unit, junior, command.regiment, 0.f,
                        std::string(OfficerOrderRejectionReason(result))});
    w.events.back().officer_order = command.officer_order;
}

void ClearActiveState(OfficerOrderState &state) {
    const auto cooldowns = state.ready_ticks;
    state = {};
    state.ready_ticks = cooldowns;
}
} // namespace

PathResult FindOfficerRallyRoute(const NavigationService &navigation, const World &w, const RegimentState &r,
                                Vec3 destination) {
    const auto threats = r.panic && w.scenario.rules.regiment_tactics ? RetreatThreats(w, r, false) : RetreatThreats{};
    if (r.panic && r.individual_routing)
        return navigation.FindPath(IndividualRoutRequest(w, r, destination, true, threats));
    const RetreatNavigation safe_route(navigation, threats);
    const NavigationService &route = threats.Empty() ? navigation : safe_route;
    return FindFormationRoute(route, w, r, {destination, r.pose.yaw});
}

namespace {
constexpr auto AllOfficerActions = [] {
    std::array<Action, OfficerOrderCount> actions{};
    for (size_t i = 0; i < actions.size(); ++i)
        actions[i] = Action(i + 1);
    return actions;
}();

OfficerOrdersStatus InspectOrders(const World &w, UnitId issuer, RegimentId recipient,
                                 std::span<const Action> actions, const NavigationService *base_navigation) {
    OfficerOrdersStatus result;
    result.actions.fill({Availability::Disabled, 0});
    result.signal = AssessLocalSignal(w, issuer, recipient);
    const auto *r = FindRegiment(w, recipient);
    const auto shared = SharedAvailability(w, r, issuer, result.signal.status);
    for (const auto action : actions)
        result.actions[Index(action)].status = shared;
    // Timing of another team's abilities is not available to the player.
    if (!r || result.signal.status == LocalSignalStatus::NoOfficer ||
        result.signal.status == LocalSignalStatus::EnemyRegiment)
        return result;
    const auto &state = r->officer_order;
    if (state.active_until > w.tick) {
        result.active = state.action;
        result.active_until = state.active_until;
        if (state.action == Action::Volley)
            result.volley_tick = state.started_tick + OfficerVolleyPreparationTicks;
    }
    const FlatNavigationService flat;
    const NavigationService *navigation = base_navigation ? base_navigation : &flat;
    std::optional<BookTerrainNavigation> book;
    if (base_navigation && shared == Availability::Ready) {
        book.emplace(w, *base_navigation);
        if (book->Active())
            navigation = &*book;
    }
    for (const auto action : actions) {
        const auto i = Index(action);
        if (state.ready_ticks[i] > w.tick)
            result.actions[i].ready_tick = state.ready_ticks[i];
        if (shared == Availability::Ready)
            result.actions[i].status = CheckAction(w, *r, issuer, action, *navigation);
    }
    return result;
}
} // namespace

OfficerOrdersStatus InspectOfficerOrders(const World &w, UnitId issuer, RegimentId recipient) {
    return InspectOfficerOrders(w, issuer, recipient, FlatNavigationService{});
}

OfficerOrdersStatus InspectOfficerOrders(const World &w, UnitId issuer, RegimentId recipient,
                                         const NavigationService &base_navigation) {
    return InspectOrders(w, issuer, recipient, AllOfficerActions, &base_navigation);
}

OfficerOrdersStatus InspectFieldOfficerOrders(const World &w, UnitId issuer, RegimentId recipient) {
    // These three actions use the same signal, timing and troop checks but do not consult navigation.
    return InspectOrders(w, issuer, recipient, FieldOfficerActions, nullptr);
}

std::string_view OfficerOrderRejectionReason(OfficerOrderStatus status) {
    switch (status) {
    case Availability::Ready: return "officer order accepted";
    case Availability::Disabled: return "officer orders disabled";
    case Availability::NoOfficer: return "officer unavailable";
    case Availability::NoRegiment: return "no receiving soldiers";
    case Availability::EnemyRegiment: return "enemy regiment";
    case Availability::OutsideCommand: return "outside officer's command";
    case Availability::OutOfRange: return "out of voice range";
    case Availability::UnsuitableTroops: return "unsuitable troops";
    case Availability::Routed: return "regiment routed";
    case Availability::Busy: return "regiment occupied";
    case Availability::Cooldown: return "order on cooldown";
    case Availability::NoStandard: return "no living standard bearer in reach";
    case Availability::FireCeased: return "fire has been ceased";
    case Availability::NoShooters: return "no eligible ready shooters";
    case Availability::NoTarget: return "no clear target in range";
    case Availability::NoPath: return "no accessible formation route";
    }
    return {};
}

void ApplyOfficerOrder(World &w, const Command &packet, const NavigationService &navigation,
                       std::optional<command::IssueRevision> revision) {
    const auto signal = AssessLocalSignal(w, packet.unit, packet.regiment);
    auto *r = FindRegiment(w, packet.regiment);
    const auto action = packet.officer_order;
    auto status = SharedAvailability(w, r, packet.unit, signal.status);
    if (status == Availability::Ready)
        status = CheckAction(w, *r, packet.unit, action, navigation);
    if (status != Availability::Ready) {
        EmitOrder(w, packet, status);
        return;
    }

    const auto timing = Timings[Index(action)];
    OfficerOrderState state = r->officer_order;
    state.action = action;
    state.issuer = packet.unit;
    state.started_tick = w.tick;
    state.active_until = w.tick + timing.duration;
    if (action == Action::FollowMe && !r->following_officer) {
        Command follow{.kind = CommandKind::SetRegimentFollowing, .regiment = r->id, .unit = packet.unit,
                       .follow_enabled = true};
        if (ApplyControlCommand(w, follow) != Status::Ok) {
            EmitOrder(w, packet, Availability::Busy);
            return;
        }
        r->follow_position = RegimentFollowPosition::BehindOfficer;
        state.started_follow = true;
        if (revision)
            StartPersonalFollow(w, *r, packet.unit, *revision);
    }
    if (IsMovement(action)) {
        const auto record = std::ranges::find(w.officers, packet.unit, &OfficerSpec::unit);
        Order order;
        order.issuer = record->id;
        order.recipient = r->id;
        order.type = OrderType::MoveTo;
        order.priority = PlayerOrderPriority;
        order.created_tick = order.delivery_tick = w.tick;
        order.expiry_tick = state.active_until;
        order.player_direct = true;
        order.player_revision = revision;
        order.facing = r->pose.yaw;
        if (action == Action::Advance) {
            order.point = AdvanceGoal(w, *r)->position;
            order.pace = MovementPace::Run;
        } else {
            state.standard = StandardFor(w, *r);
            order.point = FindUnit(w, state.standard)->pose.position;
            if (r->panic)
                order.type = OrderType::Rally;
        }
        if (SubmitOrder(w, order) != Status::Ok) {
            EmitOrder(w, packet, Availability::Busy);
            return;
        }
        state.movement_order = w.pending_orders.back().id;
        if (action == Action::RallyToStandard && r->panic) {
            r->calm_counter = 0;
            r->rout_to_rally = false;
            r->retreat_waypoint.reset();
        }
    }
    state.ready_ticks[Index(action)] = w.tick + timing.cooldown;
    r->officer_order = state;
    if (action == Action::Volley)
        PrepareOfficerVolley(w, *r);
    EmitOrder(w, packet, Availability::Ready, JuniorFor(w, *r, *FindUnit(w, packet.unit), signal.range_m));
}

void CancelOfficerOrder(World &w, RegimentState &r) {
    auto &state = r.officer_order;
    if (state.action == Action::None)
        return;
    if (state.started_follow && r.following_officer == state.issuer)
        ClearRegimentFollowing(w, state.issuer);
    if (state.action == Action::Volley) {
        CancelOfficerVolleyWindup(w, r);
        ResetRegimentDecision(w, r);
    }
    if (state.movement_order) {
        if (w.scenario.rules.tactical_command && r.order && r.order->id == state.movement_order &&
            InUnsafeOrderTransition(w, r)) {
            ClearActiveState(state);
            return;
        }
        std::erase_if(w.pending_orders, [&](const Order &order) { return order.id == state.movement_order; });
        if (r.order && r.order->id == state.movement_order && r.order->status != OrderStatus::Completed) {
            r.order.reset();
            r.route.clear();
            r.waypoint = 0;
            r.march_lane.reset();
            r.retreat_waypoint.reset();
            r.fortress_transit.reset();
            r.rout_to_rally = false;
            if (r.individual_routing)
                for (const auto id : r.units)
                    FindUnit(w, id)->rout_waypoint = 0;
            ResetRegimentDecision(w, r);
        } else if (r.order && r.order->id == state.movement_order) {
            r.order.reset();
        }
    }
    ClearActiveState(state);
}

void UpdateOfficerOrders(World &w) {
    if (!w.scenario.rules.local_player_signals)
        return;
    for (auto &r : w.regiments) {
        auto &state = r.officer_order;
        for (auto &ready : state.ready_ticks)
            if (ready && ready <= w.tick)
                ready = 0;
        if (state.action == Action::None)
            continue;
        const bool rallied = state.action == Action::RallyToStandard;
        const auto *owned = state.movement_order && r.order && r.order->id == state.movement_order ? &*r.order : nullptr;
        const bool movement_replaced = state.movement_order && (!r.order || r.order->id != state.movement_order) &&
            std::ranges::none_of(w.pending_orders, [&](const Order &order) { return order.id == state.movement_order; });
        const bool movement_failed = owned && (owned->status == OrderStatus::Failed ||
            owned->status == OrderStatus::Cancelled || (rallied && r.panic && owned->type != OrderType::Rally));
        if (w.scenario.rules.tactical_command && state.movement_order &&
            !IssuerAvailable(w, state.issuer, r) &&
            ((owned && owned->player_revision) || std::ranges::any_of(w.pending_orders, [&](const Order &order) {
                return order.id == state.movement_order && order.player_revision.has_value();
            }))) {
            ClearActiveState(state);
            continue;
        }
        if (state.active_until <= w.tick || (r.panic && (!rallied || r.cannot_rally)) ||
            !IssuerAvailable(w, state.issuer, r) || !SuitableRegiment(w, r, state.issuer) ||
            (rallied && !StandardAvailable(w, r, state.standard)) || movement_replaced || movement_failed ||
            (state.action == Action::FollowMe && r.following_officer != state.issuer))
            CancelOfficerOrder(w, r);
    }
}

bool ValidateOfficerOrderState(const World &w, const RegimentState &r) {
    const auto &state = r.officer_order;
    if (state == OfficerOrderState{})
        return true;
    if (!w.scenario.rules.local_player_signals)
        return false;
    for (size_t i = 0; i < state.ready_ticks.size(); ++i) {
        const Tick ready = state.ready_ticks[i];
        if (ready && (ready <= w.tick || ready - w.tick > Timings[i].cooldown))
            return false;
    }
    if (state.action == Action::None)
        return !state.issuer && !state.standard && !state.movement_order && !state.started_tick &&
               !state.active_until && !state.started_follow;
    if (!IsOfficerOrderAction(state.action) || state.started_tick > w.tick || state.active_until <= w.tick ||
        !IssuerAvailable(w, state.issuer, r) || !SuitableRegiment(w, r, state.issuer))
        return false;
    const auto timing = Timings[Index(state.action)];
    if (state.active_until - state.started_tick != timing.duration ||
        state.ready_ticks[Index(state.action)] - state.started_tick != timing.cooldown ||
        (r.panic && (state.action != Action::RallyToStandard || r.cannot_rally)))
        return false;
    if (state.started_follow && state.action != Action::FollowMe)
        return false;
    if (state.action == Action::FollowMe && (r.following_officer != state.issuer ||
        r.follow_position != RegimentFollowPosition::BehindOfficer))
        return false;
    if (state.action == Action::RallyToStandard) {
        if (!StandardAvailable(w, r, state.standard))
            return false;
    } else if (state.standard) {
        return false;
    }
    if (IsMovement(state.action)) {
        const auto issuer = std::ranges::find(w.officers, state.issuer, &OfficerSpec::unit);
        const auto matches = [&](const Order &order) {
            return order.id == state.movement_order && order.recipient == r.id && order.issuer == issuer->id &&
                order.player_direct && order.expiry_tick == state.active_until &&
                (order.type == OrderType::MoveTo ||
                 (state.action == Action::RallyToStandard && order.type == OrderType::Rally));
        };
        return state.movement_order && ((r.order && matches(*r.order)) ||
                                        std::ranges::any_of(w.pending_orders, matches));
    }
    return !state.movement_order;
}
} // namespace battle
