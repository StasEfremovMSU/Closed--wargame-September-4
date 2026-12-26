#include "battle/Officers.h"
#include "battle/Combat.h"
#include "battle/DaykanGraph.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/OfficerPresence.h"
#include "CavalryTuning.h"
#include "Fortress.h"
#include "battle/Control.h"
#include "battle/command/CommandAudit.h"
#include "battle/command/Services.h"
#include "FieldCombat.h"
#include "LocalMelee.h"
#include "MagicRules.h"
#include "OfficerPresence.h"
#include "OfficerOrderRules.h"
#include "OrderArbitration.h"
#include "RegimentStandardRules.h"
#include "Routing.h"
#include <array>
#include <limits>
namespace battle {
namespace {
PathResult FindRoutExit(const NavigationService &navigation, const World &world,
                        const RegimentState &regiment, PathRequest request, Vec3 limit,
                        const RetreatThreats &threats) {
    const auto current = request.start.position;
    const float x = std::clamp(current.x, -limit.x, limit.x);
    const float y = std::clamp(current.y, -limit.y, limit.y);
    // Fleeing soldiers can pass through allied formations. The navigation terrain
    // and the formation's movement sweep still govern the route around obstacles.
    const auto path_to = [&](Vec3 goal) {
        request.goal = goal;
        auto route = navigation.FindPath(request);
        if (route.status == Status::Ok && !threats.Clears(current, route.waypoints))
            return PathResult{Status::NoPath, {}};
        return route;
    };
    const auto along_ray = [&](Vec3 ray) {
        const auto reach = [&](float component, float from, float edge) {
            return std::abs(component) > .0001f
                ? (std::copysign(edge, component) - from) / component
                : std::numeric_limits<float>::infinity();
        };
        const float distance = std::min(reach(ray.x, x, limit.x), reach(ray.y, y, limit.y));
        const Vec3 goal{std::clamp(x + distance * ray.x, -limit.x, limit.x),
                        std::clamp(y + distance * ray.y, -limit.y, limit.y), current.z};
        if (!threats.Clears(current, goal))
            return PathResult{Status::NoPath, {}};
        return path_to(goal);
    };
    if (Length(regiment.rout_direction) > .01f) {
        auto route = along_ray(regiment.rout_direction);
        if (route.status == Status::Ok)
            return route;
    }
    if (!threats.Empty()) {
        auto away = threats.Away();
        if (Length(away) <= .01f)
            away = regiment.rally_point - current;
        for (const auto direction : RetreatDirections(away)) {
            auto route = along_ray(direction);
            if (route.status == Status::Ok)
                return route;
        }
    }

    struct Exit {
        Vec3 point;
        bool vertical;
    };
    std::array<Exit, 4> goals{{{{-limit.x, y, current.z}, true}, {{limit.x, y, current.z}, true},
                              {{x, -limit.y, current.z}, false}, {{x, limit.y, current.z}, false}}};
    // With no viable attack vector, prefer the edge nearest the regiment's home
    // rally point, then the nearest remaining reachable edge.
    const std::array<float, 4> home_distances{
        std::abs(regiment.rally_point.x + limit.x), std::abs(regiment.rally_point.x - limit.x),
        std::abs(regiment.rally_point.y + limit.y), std::abs(regiment.rally_point.y - limit.y)};
    const auto first = std::ranges::min_element(home_distances) - home_distances.begin();
    std::swap(goals.front(), goals[first]);
    std::stable_sort(goals.begin() + 1, goals.end(), [&](const Exit &a, const Exit &b) {
        return Distance(current, a.point) < Distance(current, b.point);
    });
    for (const auto &goal : goals) {
        auto route = path_to(goal.point);
        if (route.status == Status::Ok)
            return route;
    }
    if (request.preserve_facing) {
        // The four projections can all hit walls although there is an open exit.
        const float radius = request.footprint.width_m * .5f;
        for (const auto &[edge, vertical] : goals) {
            const float along = vertical ? edge.y : edge.x;
            const float across = vertical ? edge.x : edge.y;
            const float extent = vertical ? limit.y : limit.x;
            std::vector<std::pair<float, float>> blocked;
            for (const auto &obstacle : world.scenario.obstacles) {
                if (!TerrainBlocksMovement(obstacle))
                    continue;
                const float near = vertical ? obstacle.min_x : obstacle.min_y;
                const float far = vertical ? obstacle.max_x : obstacle.max_y;
                if (across < near - radius || across > far + radius)
                    continue;
                const float begin = vertical ? obstacle.min_y : obstacle.min_x;
                const float end = vertical ? obstacle.max_y : obstacle.max_x;
                blocked.emplace_back(begin - radius, end + radius);
            }
            std::ranges::sort(blocked);
            std::vector<float> candidates;
            float clear_from = -extent;
            const auto consider_gap = [&](float clear_to) {
                if (clear_to - clear_from > .01f) {
                    const float margin = std::min(.2f, (clear_to - clear_from) * .5f);
                    candidates.push_back(std::clamp(along, clear_from + margin, clear_to - margin));
                }
            };
            for (const auto &[begin, end] : blocked) {
                consider_gap(std::min(begin, extent));
                clear_from = std::max(clear_from, end);
                if (clear_from >= extent)
                    break;
            }
            consider_gap(extent);
            std::stable_sort(candidates.begin(), candidates.end(),
                [along](float a, float b) { return std::abs(a - along) < std::abs(b - along); });
            for (const float candidate : candidates) {
                if (candidate == along)
                    continue;
                auto route = path_to(vertical ? Vec3{across, candidate, current.z}
                                              : Vec3{candidate, across, current.z});
                if (route.status == Status::Ok)
                    return route;
            }
        }
    }
    return {Status::NoPath, {}};
}

PathResult FindRoutExit(const NavigationService &navigation, const World &world,
                        const RegimentState &regiment, Vec3 limit, const RetreatThreats &threats) {
    PathRequest request{.start = regiment.pose, .footprint = Footprint(regiment), .face_travel = true};
    const auto *lead = FindUnit(world, regiment.units.front());
    if (world.scenario.hill && lead && lead->troop == UnitTroop::Mounted)
        request.segment_clear = [hill = *world.scenario.hill](Pose from, Pose to) {
            return HillSegmentPassable(hill, from.position, to.position, UnitTroop::Mounted);
        };
    return FindRoutExit(navigation, world, regiment, request, limit, threats);
}

// Choose a nearby point to disengage when the desired destination lies across a live enemy line.
// The caller commits to that point for the rest of the order unless the situation changes again.
PathResult FindSaferWithdrawal(const World &world, const RegimentState &regiment,
                              const RetreatThreats &threats, Vec3 preferred, const auto &path_to,
                              bool short_fallback = false) {
    const auto at = regiment.pose.position;
    const auto away = threats.Away();
    const auto size = Footprint(regiment);
    // At close quarters the line can step away while facing the threat. A long
    // diversion would make a wide line wheel in place before it can disengage.
    const float reach = short_fallback ? 3.9f : std::clamp(std::hypot(size.depth_m, size.width_m), 6.f, 18.f);
    for (const float distance : {reach, reach * .5f}) {
        for (const auto direction : RetreatDirections(Length(away) > .01f ? away : preferred - at)) {
            auto goal = at + direction * distance;
            if (world.scenario.field_bounds) {
                const auto limit = TerrainFieldInset(*world.scenario.field_bounds, regiment.pose.yaw,
                                                     .5f * size.depth_m, .5f * size.width_m);
                goal.x = std::clamp(goal.x, -limit.x, limit.x);
                goal.y = std::clamp(goal.y, -limit.y, limit.y);
            }
            if (Distance(at, goal) < .25f || !threats.Clears(at, goal))
                continue;
            auto path = path_to(goal);
            if (path.status == Status::Ok && !path.waypoints.empty() && threats.Clears(at, path.waypoints))
                return path;
        }
    }
    return {Status::NoPath, {}};
}

void PlanIndividualRout(World &world, const NavigationService &navigation, RegimentState &regiment,
                        bool rallying, const RetreatThreats &threats) {
    const bool changed_goal = regiment.rout_to_rally != rallying;
    if (!changed_goal && !regiment.route.empty() && world.tick < regiment.rout_progress_tick + 30)
        return;
    if (!changed_goal && world.tick < regiment.decision_tick)
        return;

    const float radius = regiment.formation.body_radius_m;
    auto request = IndividualRoutRequest(world, regiment, RegimentRallyPoint(world, regiment), rallying, threats);
    const auto start = request.start.position;
    // The static graph is shared by all fugitives. Include live enemy formations only after
    // a previously valid escape stalled, so a regiment can still break from an existing contact.
    std::vector<FormationBlock> enemies;
    if (!changed_goal && !regiment.route.empty()) {
        for (const auto &other : world.regiments)
            if (other.team != regiment.team && !other.units.empty() && !other.panic &&
                Distance(other.pose.position, regiment.pose.position) <= 12.f)
                enemies.push_back({other.pose, Footprint(other)});
        if (enemies.empty()) {
            regiment.decision_tick = world.tick + 30;
            return;
        }
        request.occupied = enemies;
    }
    const auto path = [&] {
        if (rallying)
            return navigation.FindPath(request);
        if (!world.scenario.field_bounds) {
            auto path = navigation.FindPath(request);
            if (threats.Empty() || (path.status == Status::Ok && threats.Clears(start, path.waypoints)))
                return path;
            return FindSaferWithdrawal(world, regiment, threats, request.goal, [&](Vec3 goal) {
                request.goal = goal;
                return navigation.FindPath(request);
            });
        }
        const auto limit = TerrainFieldInset(*world.scenario.field_bounds, 0.f, radius, radius);
        return FindRoutExit(navigation, world, regiment, request, limit, threats);
    }();
    regiment.decision_tick = world.tick + 30;
    if (path.status != Status::Ok && !changed_goal && !regiment.route.empty())
        return;
    regiment.ai_action = OrderType::Withdraw;
    regiment.ai_target = {};
    regiment.retreat_waypoint.reset();
    regiment.waypoint = 0;
    regiment.rout_to_rally = rallying;
    regiment.route = path.status == Status::Ok ? RoutWaypoints(start, path.waypoints) : std::vector<Pose>{};
    regiment.rout_progress_tick = world.tick;
    for (const auto id : regiment.units)
        FindUnit(world, id)->rout_waypoint = 0;
}

} // namespace

Perception ObserveRegiment(const World &w, const RegimentState &r) {
    Perception p;
    p.regiment = r.id;
    p.pose = r.pose;
    p.tick = w.tick;
    p.strength = float(r.units.size());
    p.panic = r.panic;
    unsigned archers = 0;
    float range = 0;
    float siege_range = 0;
    float sight_range = RegimentSightRange;
    for (auto id : r.units) {
        const auto *unit = FindUnit(w, id);
        if (!unit || !unit->alive)
            continue;
        const bool ranged_role = unit->archer || IsMountedArchery(*unit) ||
            (r.autonomous_single_figure && unit->ranged_attack.has_value());
        const bool firearm = unit->ranged_attack && unit->ranged_weapon == RangedWeapon::Musket;
        if ((!ranged_role && !firearm) || !HasProjectileAmmunition(w, *unit))
            continue;
        const float reach = MaxProjectileRange(w, *unit);
        if (ranged_role) {
            ++archers;
            const bool long_bow = r.long_range_skirmish && unit->ranged_weapon == RangedWeapon::Bow;
            range = std::max(range, reach * (long_bow ? .9f : .6f));
            if (IsSiegeEngine(unit->platform))
                siege_range = std::max(siege_range, reach *
                    (r.autonomous_single_figure && unit->platform == BattlePlatform::Catapult ? .9f : .6f));
        }
        if (r.fire_discipline != FireDiscipline::Cease)
            sight_range = std::max(sight_range, r.fire_discipline == FireDiscipline::Conserve
                ? MaxProjectileRange(w, *unit, r.fire_discipline) : reach);
    }
    if (siege_range > 0.f)
        p.preferred_range = siege_range;
    else if (archers > r.units.size() / 2)
        p.preferred_range = range;
    for (const auto &e : w.regiments)
        if (e.team != r.team && !e.units.empty()) {
            const float distance = Distance(r.pose.position, e.pose.position);
            const bool within_projectile_reach = sight_range > RegimentSightRange &&
                ProjectileDistance(r.pose.position, e.pose.position) <= sight_range;
            if ((distance <= RegimentSightRange || within_projectile_reach) &&
                (!w.scenario.hill || HillHasLineOfSight(*w.scenario.hill, r.pose.position, e.pose.position)))
                p.enemies.push_back({e.id, e.pose.position, float(e.units.size()), distance});
        }
    std::sort(p.enemies.begin(), p.enemies.end(), [](auto &a, auto &b) {
        return a.distance != b.distance ? a.distance < b.distance : a.id < b.id;
    });
    return p;
}

namespace {
Vec3 AttackPosition(Vec3 from, Vec3 target, float range) {
    const auto delta = target - from;
    const float distance = Length(delta);
    return distance > range ? target - delta * (range / distance) : from;
}

Decision EvaluateFieldEngagement(const World &world, const RegimentState &regiment,
                                 const Perception &perception, const OfficerTraits &traits) {
    Decision decision;
    decision.regiment = regiment.id;
    decision.point = perception.pose.position;
    decision.reason = "hold: no favorable local engagement";
    constexpr float HoldScore = 5.f;
    const float confidence = .5f + std::clamp(traits.tactic_mind, 0.f, 1.f);
    const float readiness = (1.f - .3f * regiment.fatigue) * (.75f + .25f * regiment.morale) *
        (regiment.disordered ? .75f : 1.f);
    const float strength = perception.strength * readiness;
    const auto committed = regiment.melee_engaged ? regiment.melee_opponent : RegimentId{};
    const auto current = IsAttacking(regiment.ai_action) ? regiment.ai_target : RegimentId{};
    float best = regiment.autonomous_single_figure ? 0.f : HoldScore;
    for (const auto &contact : perception.enemies) {
        if (FindRegiment(world, contact.id)->panic)
            continue;
        const float approach = std::max(0.f, contact.distance - perception.preferred_range);
        const float advantage = std::min(2.f, strength / std::max(1.f, contact.strength));
        const float score = 10.f * confidence * advantage / (1.f + approach / 35.f);
        // Changing direction costs time. Keep a viable advance until a markedly
        // better engagement opens, and finish a live melee before choosing another.
        const float preference = contact.id == current ? score * 1.2f : score;
        if (contact.id != committed && (preference < best ||
            (preference == best && (!decision.target || contact.id > decision.target))))
            continue;
        best = preference;
        decision.action = OrderType::Attack;
        decision.target = contact.id;
        decision.point = AttackPosition(perception.pose.position, contact.position, perception.preferred_range);
        decision.score = score;
        decision.reason = contact.id == committed ? "continue the local engagement" :
                                                    "attack: favorable strength and approach";
        if (contact.id == committed)
            break;
    }
    return decision;
}

void UpdateMixedRanks(World &world, RegimentState &regiment, const Perception &perception) {
    if (regiment.panic || regiment.disordered || regiment.melee_engaged ||
        !SupportsRankPriority(world, regiment))
        return;
    RankPriority automatic = RankPriority::RangedFront;
    if (regiment.rank_priority == RankPriority::Automatic) {
        if (UsesLinearInfantry(world, regiment)) {
            // Linear doctrine already distinguishes firing lines from assault columns.
            UpdateRegimentRankLayout(world, regiment, RankPriority::Automatic);
            return;
        }
        const auto own = Footprint(regiment);
        for (const auto &contact : perception.enemies) {
            const auto &enemy = *FindRegiment(world, contact.id);
            if (enemy.panic)
                continue;
            const auto delta = enemy.pose.position - regiment.pose.position;
            const float distance = std::hypot(delta.x, delta.y);
            const auto axis = distance > .001f ? Vec3{delta.x / distance, delta.y / distance, 0.f}
                                                : Forward(regiment.pose.yaw);
            const auto edge = [&](Pose pose, FormationFootprint size) {
                return .5f * (std::abs(Dot(axis, Forward(pose.yaw))) * size.depth_m +
                              std::abs(Dot(axis, Right(pose.yaw))) * size.width_m);
            };
            const float gap = distance - edge(regiment.pose, own) - edge(enemy.pose, Footprint(enemy));
            // Allow time to cross into rank. Keep the screen up until the enemy is clearly away.
            const float approach = std::max(8.f, 2.5f * FormationTravelSpeed(world, enemy));
            const float buffer = regiment.rank_layout == RankPriority::MeleeFront ? 5.f : 0.f;
            if (gap <= approach + buffer) {
                automatic = RankPriority::MeleeFront;
                break;
            }
        }
    }
    UpdateRegimentRankLayout(world, regiment, automatic);
}

void UpdateManeuverRanks(World &world, RegimentState &regiment, bool automatic_due) {
    if (regiment.rank_priority != RankPriority::Automatic) {
        UpdateRegimentRankLayout(world, regiment, regiment.rank_layout);
    } else if (automatic_due && !regiment.melee_engaged && !regiment.panic &&
               !regiment.disordered && SupportsRankPriority(world, regiment)) {
        UpdateMixedRanks(world, regiment, ObserveRegiment(world, regiment));
    }
}

std::optional<Pose> HoldingThreatFacing(const World &world, const RegimentState &regiment,
                                        const Perception &perception) {
    const auto size = Footprint(regiment);
    const float threat_range = std::max(30.f, 12.f + .5f * std::max(size.width_m, size.depth_m));
    const auto origin = regiment.pose.position;
    const bool enhanced = world.scenario.rules.stationary_threat_facing.value_or(false);
    const float facing = enhanced && regiment.waypoint < regiment.route.size()
        ? regiment.route.back().yaw : regiment.pose.yaw;
    constexpr float SwitchMargin = 4.f;
    std::optional<Pose> closest, aligned;
    float closest_distance = 0.f, aligned_distance = 0.f;
    for (const auto &contact : perception.enemies) {
        if (contact.distance > threat_range + (enhanced ? SwitchMargin : 0.f))
            break;
        const auto delta = contact.position - origin;
        if (std::hypot(delta.x, delta.y) <= .01f ||
            (enhanced && FindRegiment(world, contact.id)->panic) ||
            !command::HasLineOfSight(origin, contact.position, world.scenario.obstacles) ||
            SmokeObscures(world, origin, contact.position))
            continue;
        const Pose aim{origin, std::atan2(delta.y, delta.x)};
        if (!enhanced)
            return aim;
        if (!closest && contact.distance <= threat_range) {
            closest = aim;
            closest_distance = contact.distance;
        }
        if (!aligned && std::abs(std::remainder(aim.yaw - facing, 2.f * Pi)) <= .35f) {
            aligned = aim;
            aligned_distance = contact.distance;
        }
        if (closest && aligned)
            break;
    }
    return aligned && (!closest || aligned_distance <= closest_distance + SwitchMargin) ? aligned : closest;
}

PathResult FindHoldPivot(const NavigationService &nav, const World &world,
                         const RegimentState &regiment, Pose facing) {
    if (!FormationRouteSegmentClear(world, regiment, facing))
        return {};
    auto pivot = FindFormationRoute(nav, world, regiment, facing, true);
    if (pivot.status != Status::Ok || std::ranges::any_of(pivot.waypoints,
            [&](const auto &point) { return point.position != facing.position; }))
        return {};
    return pivot;
}

const command::CommandTask *ActiveTaskForOrder(const World &world,
                                               const RegimentState &regiment) {
    if (!world.command_state || !regiment.order)
        return nullptr;
    const auto &state = *world.command_state;
    const auto runtime = std::find_if(state.nodes.begin(), state.nodes.end(), [&](const auto &node) {
        return node.last_order_id == regiment.order->id;
    });
    if (runtime == state.nodes.end())
        return nullptr;
    const auto task = std::find_if(runtime->orders.begin(), runtime->orders.end(), [&](const auto &t) {
        return t.id == runtime->memory.active_task && t.status == command::TaskStatus::Active;
    });
    return task == runtime->orders.end() ? nullptr : &*task;
}

bool ApplyLinearInfantryTactics(World &w, RegimentState &r, const NavigationService &navigation,
                               Perception &perception, Decision &decision, bool active_order,
                               bool free_to_halt) {
    const bool open_order = r.formation.shape == FormationShape::OpenOrder;
    if (r.march_corridor || (!open_order && r.formation.shape != FormationShape::Rectangle) ||
        (open_order && decision.action == OrderType::MeleeAssault) || !UsesLinearInfantry(w, r) || r.panic ||
        (!IsHolding(decision.action) && !IsAttacking(decision.action) && !free_to_halt))
        return false;

    size_t primary_muskets = 0;
    float range = 0.f;
    for (auto id : r.units) {
        const auto &unit = *FindUnit(w, id);
        if (!unit.alive || unit.ranged_weapon != RangedWeapon::Musket || (!unit.archer && !unit.ranged_attack) ||
            unit.skirmisher || unit.skirmisher_returning || !HasProjectileAmmunition(w, unit))
            continue;
        primary_muskets += unit.archer;
        range = std::max(range, MaxProjectileRange(w, unit) * .6f);
    }
    if (free_to_halt) {
        if ((!open_order && !IsLinearFiringLine(r)) || r.disordered || r.melee_engaged)
            return false;
        const auto march = decision.point - r.pose.position;
        const auto forward = Forward(r.pose.yaw);
        const auto target = std::ranges::find_if(perception.enemies, [&](const Contact &contact) {
            const auto delta = contact.position - r.pose.position;
            const auto &enemy = *FindRegiment(w, contact.id);
            return contact.distance <= range && Dot(march, delta) > 0.f &&
                   Dot(forward, delta) >= .70710678f * contact.distance &&
                   !enemy.panic && (!enemy.melee_engaged || w.scenario.rules.risky_volley) &&
                   !EvaluateTerrainShot(r.pose.position, contact.position, w.scenario.obstacles).blocked;
        });
        if (target == perception.enemies.end())
            return false;
        // Keep the march order so it can resume once the threat clears.
        decision.action = OrderType::HoldLine;
        decision.target = target->id;
        decision.point = r.pose.position;
        decision.reason = open_order ? "halt the advancing open order to fire" :
                                       "halt the advancing line to fire";
        return true;
    }
    const bool attacking = decision.action == OrderType::Attack;
    const bool direct = active_order && r.order->player_direct;
    if (!open_order && !r.manual_frontage && !r.melee_engaged && !r.disordered &&
        (IsHolding(decision.action) || (attacking && !direct))) {
        const bool hold_existing_line = IsHolding(decision.action) && IsLinearFiringLine(r);
        const bool ordered_line = decision.action == OrderType::HoldLine && range > 0.f;
        const bool line = hold_existing_line || ordered_line || primary_muskets > r.units.size() / 2;
        const auto formation = LinearInfantryFormation(r, line);
        if (r.formation != formation && !(line && IsLinearFiringLine(r))) {
            auto candidate = r;
            candidate.formation = formation;
            if (FindFormationRoute(navigation, w, candidate, r.pose).status == Status::Ok) {
                ReformRegiment(w, r.id, formation);
                r.route.clear();
                r.waypoint = 0;
                r.decision_tick = 0;
            }
        }
    }
    if (!attacking)
        return false;
    const auto target = std::ranges::find(perception.enemies, decision.target, &Contact::id);
    if (target == perception.enemies.end())
        return false;
    const bool firing_line = (open_order || IsLinearFiringLine(r)) && range > 0.f;
    perception.preferred_range = firing_line ? range : Perception{}.preferred_range;
    decision.point = AttackPosition(r.pose.position, target->position, perception.preferred_range);
    decision.reason = firing_line ? (open_order ? "fire from open order at range" :
                                                   "deploy in line and fire from range")
                                  : "close with the enemy in a bayonet assault";
    return firing_line;
}

void Emit(World &w, EventKind kind, RegimentId id, std::string reason) {
    w.events.push_back({{w.next_event_id++}, w.tick, kind, {}, {}, id, 0, std::move(reason)});
}
} // namespace
static Tick PersonalOrderDelivery(const World &w, const Order &order) {
    constexpr Tick BaseResponseTicks = 20;
    if (!order.player_direct || order.priority != PlayerOrderPriority || !order.issuer || !order.recipient ||
        order.maneuver_group || order.created_tick > w.tick || order.delivery_tick <= w.tick ||
        order.delivery_tick - order.created_tick != BaseResponseTicks ||
        (order.expiry_tick && order.expiry_tick <= order.delivery_tick))
        return order.delivery_tick;
    const auto presence = GetOfficerPresence(w, order.recipient);
    if (presence.officer != order.issuer)
        return order.delivery_tick;
    const float rate = 1.f + presence.OrderResponse();
    const auto delay = Tick(std::lround(float(BaseResponseTicks) / rate));
    return std::max(w.tick, order.created_tick + delay);
}

void ApplyPersonalOrderResponse(const World &w, Order &order) {
    order.delivery_tick = PersonalOrderDelivery(w, order);
}

Tick PreviewPersonalOrderDelivery(const World &w, const Command &command) {
    auto order = command.order;
    if (command.kind != CommandKind::IssueOrder)
        return order.delivery_tick;
    order.player_direct = true;
    const Tick earliest = PersonalOrderDelivery(w, order);
    if (earliest == order.delivery_tick || !w.scenario.rules.local_player_signals)
        return earliest;
    return (!command.unit || command.unit == w.controlled) &&
        AssessLocalSignal(w, w.controlled, order.recipient).status == LocalSignalStatus::Ready
        ? earliest : order.delivery_tick;
}

OfficerId Commander(const World &w, RegimentId reg) {
    if (w.scenario.rules.regiment_tactics && w.command_state && reg) {
        const auto &nodes = w.command_state->hierarchy.nodes;
        const auto node = std::ranges::find(nodes, reg, &command::CommandNode::regiment);
        if (node != nodes.end()) {
            const auto entry = std::ranges::find(w.officers, node->commander, &OfficerSpec::id);
            if (entry != w.officers.end()) {
                const auto *unit = FindUnit(w, entry->unit);
                if (unit && unit->alive)
                    return entry->id;
            }
            return {};
        }
    }
    const OfficerSpec *best = nullptr;
    for (const auto &o : w.officers) {
        auto *u = FindUnit(w, o.unit);
        if (!u || !u->alive || u->regiment != reg || (o.role != 1 && o.role != 2))
            continue;
        if (!best || o.role > best->role || (o.role == best->role && o.id < best->id))
            best = &o;
    }
    return best ? best->id : OfficerId{};
}
RegimentStaffEffects GetStaffEffects(const World &w, const RegimentState &regiment) {
    RegimentStaffEffects effects{w.scenario.rules.panic_fraction, w.scenario.rules.calm_ticks};
    if (w.scenario.rules.regiment_tactics || regiment.requires_undead_leadership) {
        for (const auto &officer : w.officers) {
            const auto *unit = officer.role == 3 && !w.command_state
                ? FriendlyStandardCarrier(w, officer.unit) : FindUnit(w, officer.unit);
            if (!unit || !unit->alive || UnitTeam(w, *unit) != regiment.team)
                continue;
            const auto *posted = officer.role == 3 ? FindUnit(w, officer.unit) : unit;
            const bool embedded = posted && posted->regiment == regiment.id;
            constexpr float CrossRegimentSkeletonReachScale = .5f;
            const float reach = embedded && !regiment.requires_undead_leadership
                ? std::max(regiment.formation.spacing_m, officer.lead_dist)
                : !embedded && regiment.requires_undead_leadership && unit->raiseable_skeleton
                    ? CrossRegimentSkeletonReachScale * officer.lead_dist : officer.lead_dist;
            if (reach <= 0.f)
                continue;
            const bool commands = officer.role == 1 || officer.role == 2;
            if (Distance(unit->pose.position, regiment.pose.position) > reach) {
                // In deep formations the captain can command the front ranks from his
                // station even when the centre of the formation is out of reach.
                if (!commands || !embedded || !regiment.requires_undead_leadership ||
                    !std::ranges::any_of(regiment.units, [&](UnitId id) {
                        const auto *member = FindUnit(w, id);
                        return member && member != unit && member->alive && member->control != ControlMode::Dead &&
                            Distance(unit->pose.position, member->pose.position) <= reach;
                    }))
                    continue;
            }
            if (commands) {
                effects.has_leadership = true;
                effects.leadership = std::max(effects.leadership,
                    std::clamp(.35f + .65f * officer.charisma, 0.f, 1.f));
            } else if (embedded && !w.command_state && officer.role == 3)
                effects.standard = std::max(effects.standard, std::clamp(officer.charisma, 0.f, 1.f));
            else if (embedded && !w.command_state && officer.role == 4)
                effects.music = std::max(effects.music, std::clamp(officer.lead_skill, 0.f, 1.f));
        }
        effects.leadership = std::min(1.f, effects.leadership + .05f * effects.standard);
    }
    if (!w.command_state || w.command_state->hierarchy.support.empty())
        return effects;
    const auto &hierarchy = w.command_state->hierarchy;
    const auto node = std::find_if(hierarchy.nodes.begin(), hierarchy.nodes.end(),
                                  [&](const auto &entry) { return entry.regiment == regiment.id; });
    if (node == hierarchy.nodes.end())
        return effects;
    const auto in_position = [&](OfficerId id, uint32_t role) -> const OfficerSpec * {
        const auto officer = std::lower_bound(w.officers.begin(), w.officers.end(), id,
            [](const auto &record, OfficerId target) { return record.id < target; });
        if (officer == w.officers.end() || officer->id != id || officer->role != role)
            return nullptr;
        const auto *posted = FindUnit(w, officer->unit);
        const auto *unit = role == 3 ? FriendlyStandardCarrier(w, officer->unit) : posted;
        if (!posted || !unit || !unit->alive || posted->regiment != regiment.id)
            return nullptr;
        const float radius = std::max(0.f, officer->lead_dist);
        return radius > 0 && Distance(unit->pose.position, regiment.pose.position) <= radius
                   ? &*officer : nullptr;
    };
    const auto *commander = in_position(node->commander, 2);
    float standard = 0;
    float music = 0;
    for (const auto &assignment : hierarchy.support) {
        if (assignment.command != node->id)
            continue;
        if (assignment.duty == command::SupportDuty::StandardBearer) {
            if (const auto *officer = in_position(assignment.officer, 3))
                standard = std::max(standard, std::clamp(officer->charisma, 0.f, 1.f));
        } else if (assignment.duty == command::SupportDuty::Musician) {
            if (const auto *officer = in_position(assignment.officer, 4))
                music = std::max(music, std::clamp(officer->lead_skill, 0.f, 1.f));
        }
    }
    const float lead = commander ? std::clamp(commander->charisma, 0.f, 1.f) : 0.f;
    effects.leadership = std::max(effects.leadership, lead);
    effects.standard = std::max(effects.standard, standard);
    effects.music = std::max(effects.music, music);
    effects.panic_fraction = std::max(0.f, effects.panic_fraction - .06f * lead - .08f * standard);
    effects.calm_ticks -= static_cast<Tick>(double(effects.calm_ticks) * .3 * music);
    return effects;
}
Perception Observe(const World &w, OfficerId id, const SpatialIndex &index) {
    (void)index;
    for (const auto &o : w.officers)
        if (o.id == id) {
            auto *u = FindUnit(w, o.unit);
            if (u && u->alive)
                if (auto *r = FindRegiment(w, u->regiment))
                    return ObserveRegiment(w, *r);
        }
    return {};
}
Decision Evaluate(const Perception &p, const OfficerTraits &traits, const Order *order) {
    Decision d;
    d.regiment = p.regiment;
    d.point = p.pose.position;
    d.reason = "hold: no reachable observed enemy";
    if (order) {
        d.action = order->type;
        d.point = order->point;
        d.target = order->target_regiment;
        d.score = 1000;
        d.reason = "execute delivered order";
    } else if (!p.enemies.empty()) {
        float attack = 10 * (p.strength / std::max(1.f, p.enemies[0].strength)) *
                       (.5f + std::clamp(traits.tactic_mind, 0.f, 1.f));
        d.scores = {{OrderType::Hold, 5}, {OrderType::Attack, attack}};
        if (attack > 5) {
            d.action = OrderType::Attack;
            d.target = p.enemies[0].id;
            d.score = attack;
            d.reason = "attack: strength and tactical confidence";
        }
    }
    if (IsAttacking(d.action)) {
        auto target = std::find_if(p.enemies.begin(), p.enemies.end(),
                                   [&](auto &c) { return !d.target || c.id == d.target; });
        if (target == p.enemies.end()) {
            d.action = OrderType::Hold;
            d.reason = "hold: target unavailable";
        } else {
            d.target = target->id;
            d.point = AttackPosition(p.pose.position, target->position, p.preferred_range);
            if (d.action == OrderType::MeleeAssault)
                d.reason = "close with the enemy in an ordered melee assault";
        }
    }
    return d;
}
void ApplyDecision(World &w, OfficerId officer, const Decision &d) {
    auto *r = FindRegiment(w, d.regiment);
    if (!r || (officer && Commander(w, r->id) != officer))
        return;
    if (!d.keep_route && d.path.corridor_columns) {
        const auto deploy_columns = r->formation.columns;
        auto compact = r->formation;
        compact.columns = d.path.corridor_columns;
        if (ReformRegiment(w, r->id, compact) != Status::Ok)
            return;
        r->march_corridor = MarchCorridor{deploy_columns, true};
        Emit(w, EventKind::FormationReformed, r->id, "forming column for a narrow march corridor");
    }
    if (auto *observer = command::CurrentExecutionObserver())
        observer->Decision(r->id, r->order ? r->order->id : OrderId{}, d.reason);
    const bool changed = r->ai_action != d.action || r->ai_target != d.target ||
        (!d.keep_route && r->route != d.path.waypoints);
    r->ai_action = d.action;
    r->ai_target = d.target;
    // Active ordered horse attacks use this otherwise autonomous decision lock
    // for their follow-through deadline.
    if (!w.scenario.rules.regiment_tactics || !IsTargetedPlayerHorseAttack(w, *r))
        r->decision_until = w.tick + 20;
    if (IsHolding(d.action)) {
        if (d.keep_route)
            return;
        r->route = d.path.waypoints;
        r->waypoint = 0;
    } else if (!d.keep_route) {
        if (d.path.status != Status::Ok) {
            r->route.clear();
            r->waypoint = 0;
            const bool backing_out = w.scenario.rules.local_melee && r->melee_engaged &&
                IsWithdrawing(d.action);
            if (r->order && !backing_out)
                r->order->status = OrderStatus::Failed;
        } else {
            r->route = d.path.waypoints;
            r->waypoint = 0;
        }
    }
    if (!w.scenario.rules.regiment_tactics || changed || !r->decision_tick)
        Emit(w, EventKind::DecisionTrace, r->id, d.reason);
}
void UpdateOfficers(World &w, const NavigationService &nav) {
    const auto controlled_circle = ControlledMagicCircleRegiment(w);
    const bool adaptive = w.scenario.rules.adaptive_battle;
    const bool tactical = w.scenario.rules.tactical_command;
    std::sort(w.pending_orders.begin(), w.pending_orders.end(), [&](const Order &a, const Order &b) {
        if (tactical && (a.delivery_tick <= w.tick) != (b.delivery_tick <= w.tick))
            return a.delivery_tick <= w.tick;
        if (tactical && a.delivery_tick <= w.tick) {
            if (a.recipient != b.recipient)
                return a.recipient < b.recipient;
            return command::detail::PreferredDelivery(a, b);
        }
        return a.delivery_tick != b.delivery_tick ? a.delivery_tick < b.delivery_tick : a.id < b.id;
    });
    std::vector<Order> deliveries;
    deliveries.swap(w.pending_orders);
    std::vector<bool> committed(tactical ? w.regiments.size() : 0);
    for (auto o : deliveries) {
        if (o.delivery_tick > w.tick) {
            w.pending_orders.push_back(o);
            continue;
        }
        auto *r = FindRegiment(w, o.recipient);
        if (!r)
            continue;
        if (o.expiry_tick && o.expiry_tick <= w.tick) {
            Emit(w, EventKind::CommandRejected, r->id, "order expired before delivery");
            continue;
        }
        if (tactical) {
            if (committed[r - w.regiments.data()])
                continue;
            const auto &personal = r->personal_order;
            if (o.player_revision && personal &&
                (*o.player_revision < personal->revision ||
                 (*o.player_revision == personal->revision &&
                  (personal->completion != PersonalCompletion::Follow || personal->order != o.id ||
                   personal->end != PersonalOrderEnd::None))))
                continue;
            if (!o.player_revision && HasPersonalOrder(*r))
                continue;
            if (InUnsafeOrderTransition(w, *r)) {
                o.delivery_tick = w.tick + 1;
                w.pending_orders.push_back(o);
                continue;
            }
        }
        if (RoutineOrderBlockedBySiegeEquipment(w, *r, o)) {
            Emit(w, EventKind::CommandRejected, r->id, "regiment assigned to siege equipment");
            continue;
        }
        const bool standing_fire_order = r->order && r->order->player_direct &&
            r->order->status == OrderStatus::Completed && IsFireDesignation(r->fire_directive.mode);
        const auto &voice = r->officer_order;
        const bool voice_movement_has_priority = voice.movement_order && voice.movement_order != o.id &&
            w.tick < voice.active_until && o.priority < PlayerOrderPriority && !o.player_direct;
        if (voice_movement_has_priority ||
            (r->order && !AttachedInfantry(*r) && (r->order->status == OrderStatus::Active || standing_fire_order) &&
             r->order->priority > o.priority && !(o.player_revision && r->order->player_direct))) {
            Emit(w, EventKind::CommandRejected, r->id, "lower priority order rejected");
            continue;
        }
        if (tactical && r->order && voice.movement_order != o.id &&
            command::detail::EquivalentRoutineOrder(*r->order, o) &&
            std::ranges::none_of(w.siege_equipment, [&](const auto &equipment) {
                return equipment.approach_order == o.id;
            })) {
            r->order->priority = o.priority;
            if (w.command_state) {
                for (auto &runtime : w.command_state->nodes)
                    if (runtime.last_order_id == o.id)
                        runtime.last_order_id = r->order->id;
            }
            committed[r - w.regiments.data()] = true;
            continue;
        }
        if (o.player_direct && o.type == OrderType::MoveTo) {
            if (const auto *area = RedoubtInteriorAt(w.scenario.obstacles, o.point)) {
                auto route = FindRedoubtRoute(nav, w, *r, *area, o.point, {}, o.move_columns);
                if (route.status != Status::Ok) {
                    if (!r->order || r->order->status != OrderStatus::Active) {
                        o.status = OrderStatus::Failed;
                        r->order = o;
                    }
                    Emit(w, EventKind::CommandRejected, r->id, "no reachable redoubt station fits the regiment");
                    continue;
                }
                o.point = route.waypoints.back().position;
                o.facing = route.waypoints.back().yaw;
                o.maneuver_group = 0;
                if (!r->panic && !r->melee_engaged && !r->following_officer && !IsDeploying(w, *r)) {
                    r->route = std::move(route.waypoints);
                    r->waypoint = 0;
                }
            } else if (RedoubtInteriorAt(w.scenario.obstacles, r->pose.position)) {
                o.maneuver_group = 0;
                if (!o.facing) {
                    const auto delta = o.point - r->pose.position;
                    o.facing = std::atan2(delta.y, delta.x);
                }
            }
        }
        if (o.type == OrderType::AttachToInfantry) {
            const auto *member = r->units.size() == 1 ? FindUnit(w, r->units.front()) : nullptr;
            if (!member || NearbyInfantryRegiment(w, *member) != o.target_regiment) {
                Emit(w, EventKind::CommandRejected, r->id, "infantry attachment no longer in reach");
                continue;
            }
            r->route.clear();
            r->waypoint = 0;
            r->march_lane.reset();
            r->retreat_waypoint.reset();
            r->ai_action = OrderType::Hold;
            r->ai_target = {};
        }
        if (r->officer_order.action != OfficerOrderAction::None &&
            r->officer_order.movement_order != o.id &&
            (o.player_direct || o.priority >= PlayerOrderPriority || r->officer_order.movement_order))
            CancelOfficerOrder(w, *r);
        DetachFromInfantry(*r);
        o.status = OrderStatus::Active;
        if (w.scenario.rules.regiment_tactics && o.type == OrderType::Withdraw)
            o.point = r->rally_point;
        if (o.player_revision && w.scenario.rules.tactical_command &&
            (!r->personal_order || r->personal_order->revision != *o.player_revision)) {
            const auto issuer = std::ranges::find(w.officers, o.issuer, &OfficerSpec::id);
            if (issuer != w.officers.end()) {
                const auto completion = IsHolding(o.type) ? PersonalCompletion::Hold :
                    IsAttacking(o.type) ? PersonalCompletion::Attack : PersonalCompletion::Arrive;
                r->personal_order = PersonalOrder{*o.player_revision, issuer->unit, o.id, completion,
                                                  PersonalOrderEnd::None, o.point};
                if (r->following_officer)
                    ClearRegimentFollowing(w, r->following_officer);
            }
        }
        if (tactical && o.move_columns) {
            if (r->march_corridor && r->march_corridor->forming && *o.move_columns == r->formation.columns)
                r->march_corridor->deploy_columns = r->formation.columns;
            else
                r->march_corridor.reset();
        }
        r->order = o;
        if (UpdateFortressTransit(w, *r, &nav))
            r->order->maneuver_group = 0;
        if (o.type == OrderType::FallBack && !r->order->facing && PreserveFallbackFacing(w, *r, o.point))
            r->order->facing = r->pose.yaw;
        r->pursuit_target = {};
        r->pursuit_check_tick = 0;
        r->decision_tick = 0;
        r->decision_until = 0;
        if (tactical)
            committed[r - w.regiments.data()] = true;
        Emit(w, EventKind::OrderChanged, r->id, "order delivered");
    }
    std::vector<bool> shared_maneuver(w.regiments.size());
    for (const auto &plan : ActiveFormationTranslations(w)) {
        if (std::ranges::find(plan.members, controlled_circle) != plan.members.end())
            continue;
        const bool new_plan = std::ranges::any_of(plan.members, [&](RegimentId id) {
            const auto &r = *FindRegiment(w, id);
            return !r.decision_tick || r.ai_action != OrderType::MoveTo ||
                   (r.route.empty() && w.tick >= r.decision_tick);
        });
        if (new_plan) {
            const auto route = FindFormationGroupRoute(nav, w, plan.members, plan.delta);
            const auto origin = FindRegiment(w, plan.members.front())->pose.position;
            for (const auto id : plan.members) {
                auto &r = *FindRegiment(w, id);
                r.route.clear();
                r.waypoint = 0;
                for (const auto &point : route.waypoints)
                    r.route.push_back({point.position + (r.pose.position - origin), r.pose.yaw});
                r.decision_tick = w.tick + 5;
                Emit(w, EventKind::DecisionTrace, r.id, r.route.empty()
                     ? "wait for shared passage" : "advance together on the shared route");
            }
        }
        for (const auto id : plan.members)
            shared_maneuver[FindRegiment(w, id) - w.regiments.data()] = true;
    }
    for (auto &r : w.regiments) {
        if (r.id == controlled_circle)
            continue;
        if (const auto id = AttachedInfantry(r)) {
            const auto *infantry = FindRegiment(w, id);
            if (infantry && CanAttachToInfantry(w, r, *infantry) &&
                (!r.order->expiry_tick || w.tick < r.order->expiry_tick))
                continue;
            DetachFromInfantry(r);
        }
        const bool expired = r.order && r.order->expiry_tick && r.order->expiry_tick <= w.tick &&
            !(w.scenario.rules.tactical_command && InUnsafeOrderTransition(w, r));
        if (expired)
            r.fortress_transit.reset();
        else if (UpdateFortressTransit(w, r))
            continue;
        const bool courtyard_assault = UsesCourtyardAssault(w, r);
        const bool gate_defense = UsesFortressGateDefense(w, r);
        if (courtyard_assault || gate_defense || CourtyardAttackTarget(w, r)) {
            if (courtyard_assault && !HasStaggeredRanks(r.formation.shape)) {
                auto loose = r.formation;
                loose.shape = FormationShape::OpenOrder;
                OpenSkirmishSpacing(loose);
                ReformRegiment(w, r.id, loose);
            }
            r.ai_action = courtyard_assault || gate_defense ? OrderType::HoldLine : r.order->type;
            r.ai_target = {};
            r.route.clear();
            r.waypoint = 0;
            r.march_lane.reset();
            continue;
        }
        if (r.wall_detachment) {
            if (r.order && r.order->status == OrderStatus::Active)
                r.order->status = OrderStatus::Completed;
            continue;
        }
        const bool follow_replan_due = w.tick >= r.follow_replan_tick;
        if (r.following_officer && UpdateRegimentFollowing(w, r, nav)) {
            UpdateManeuverRanks(w, r, follow_replan_due);
            if (r.order && r.order->expiry_tick && r.order->expiry_tick <= w.tick)
                r.order->status = OrderStatus::Cancelled;
            continue;
        }
        if (r.units.empty() || (IsDeploying(w, r) && !r.panic))
            continue;
        if (HasOfficerOrder(w, r, OfficerOrderAction::Volley) && !r.panic && !r.melee_engaged &&
            r.waypoint >= r.route.size() && !shared_maneuver[&r - w.regiments.data()]) {
            // Hold a stationary firing post through the preparation window. A
            // new player order cancels the volley before this decision stage.
            r.ai_action = OrderType::Hold;
            r.ai_target = {};
            continue;
        }
        if (shared_maneuver[&r - w.regiments.data()]) {
            r.ai_action = OrderType::MoveTo;
            r.ai_target = {};
            // Long shared routes keep their route plan. Stagger the independent rank decisions.
            constexpr Tick RankDecisionInterval = 10;
            const bool rank_decision_due = w.tick % RankDecisionInterval == r.id.value % RankDecisionInterval ||
                                           (r.separate_since && r.separate_since == w.tick);
            UpdateManeuverRanks(w, r, rank_decision_due);
            continue;
        }
        bool emergency = false;
        const bool personal_attack = w.scenario.rules.tactical_command && r.order &&
            r.order->status == OrderStatus::Active && r.order->player_revision &&
            IsAttacking(r.order->type) && HasPersonalOrder(r);
        if (r.ai_target && !personal_attack) {
            auto *t = FindRegiment(w, r.ai_target);
            if (!t || t->units.empty()) {
                r.ai_target = {};
                r.route.clear();
                r.waypoint = 0;
                r.ai_action = OrderType::Hold;
                emergency = true;
                if (r.order && IsAttacking(r.order->type))
                    r.order->status = OrderStatus::Failed;
            }
        }
        if (expired) {
            if (w.scenario.rules.regiment_tactics && IsTargetedPlayerHorseAttack(w, r))
                r.decision_until = 0;
            r.order->status = OrderStatus::Cancelled;
            r.route.clear();
            r.waypoint = 0;
            emergency = true;
        }
        const bool active_order = r.order && r.order->status == OrderStatus::Active;
        const bool rallying = active_order && r.order->type == OrderType::Rally && !r.cannot_rally;
        const bool directed_rout = active_order && (r.order->type == OrderType::Rally ||
            r.order->player_direct || r.order->priority >= PlayerOrderPriority);
        if (!directed_rout && r.panic && w.scenario.rules.regiment_tactics && w.scenario.fortress) {
            const auto &fort = *w.scenario.fortress;
            if (r.team == fort.defending_team && std::abs(r.pose.position.z - fort.center.z) < .25f) {
                const bool courtyard = InFortressCourtyard(fort, r.pose.position);
                if (courtyard || InDaykanOuterCurtain(fort, r.pose.position, fort.wall_half_thickness)) {
                    const auto flags = MarchFortressRallyFlags(fort);
                    const auto point = flags[courtyard ? 0 : 1];
                    if (r.rally_point != point) {
                        r.rally_point = point;
                        r.rout_to_rally = false;
                        r.decision_tick = 0;
                    }
                    r.individual_routing = true;
                    PlanIndividualRout(w, nav, r, true, RetreatThreats(w, r, false));
                    continue;
                }
            }
        }
        const bool withdrawing = active_order ? r.order->type == OrderType::Withdraw ||
                                                r.order->type == OrderType::FallBack
                                              : IsWithdrawing(r.ai_action);
        const auto threats = w.scenario.rules.regiment_tactics && (r.panic || withdrawing || rallying)
            ? RetreatThreats(w, r, !rallying) : RetreatThreats{};
        if (!threats.Empty()) {
            if (r.retreat_waypoint && !threats.Clears(r.pose.position, *r.retreat_waypoint)) {
                r.retreat_waypoint.reset();
                emergency = true;
            }
            auto next = r.waypoint;
            if (r.panic && r.individual_routing && !r.route.empty()) {
                // Individual files advance independently. Test the route forward from the live center
                // so a trailing file's already-traversed knots do not invalidate the escape.
                const auto closest = std::ranges::min_element(r.route, {}, [&](const auto &knot) {
                    return Distance(r.pose.position, knot.position);
                });
                next = uint32_t(closest - r.route.begin());
                if (next + 1 < r.route.size() && Dot(r.pose.position - closest->position,
                        r.route[next + 1].position - closest->position) >= 0.f)
                    ++next;
            }
            if (next < r.route.size() &&
                !threats.Clears(r.pose.position, std::span(r.route).subspan(next))) {
                r.route.clear();
                r.waypoint = 0;
                for (const auto id : r.units)
                    FindUnit(w, id)->rout_waypoint = 0;
                emergency = true;
            }
            if (emergency)
                r.decision_tick = 0;
        }
        if (adaptive && active_order && !personal_attack && IsAttacking(r.order->type) &&
            (r.order->target_unit || r.order->player_direct)) {
            const auto *target = r.order->target_unit ? FindUnit(w, r.order->target_unit) : nullptr;
            const auto *enemy = r.order->player_direct ?
                FindRegiment(w, target ? target->regiment : r.order->target_regiment) : nullptr;
            if ((r.order->target_unit && (!target || !target->alive)) ||
                (r.order->player_direct && (!enemy || enemy->units.empty()))) {
                r.order->status = OrderStatus::Failed;
                emergency = true;
            }
        }
        auto ordered_point = active_order ? r.order->point : Vec3{};
        if (r.flight_capable)
            ordered_point.z = r.pose.position.z;
        const bool completing_move = active_order &&
            (r.order->type == OrderType::MoveTo || r.order->type == OrderType::Withdraw ||
             r.order->type == OrderType::FallBack) &&
            Distance(r.pose.position, ordered_point) < .01f &&
            (!r.order->facing || std::abs(std::remainder(r.pose.yaw - *r.order->facing, 2 * Pi)) < .01f);
        const bool corridor_pending = r.march_corridor &&
            (r.march_corridor->forming || (r.order && !r.order->move_columns));
        const bool at_attack_point = personal_attack && r.waypoint >= r.route.size() &&
            Distance(r.pose.position, ordered_point) < .25f;
        if (adaptive && !emergency && !completing_move && !at_attack_point && w.tick < r.decision_tick)
            continue;
        OfficerId commander = Commander(w, r.id);
        const auto *task = ActiveTaskForOrder(w, r);
        const auto flank = task && task->intent.target_regiment == r.order->target_regiment
                               ? task->intent.flank_waypoint : std::nullopt;
        const bool positional_support = task && task->action == command::TaskKind::Support &&
                                         task->intent.target_command;
        const bool allied_ground_passage = UsesAlliedGroundPassage(w, r);
        if (completing_move && !flank &&
            (corridor_pending || (tactical && r.ai_action == OrderType::MoveTo &&
             r.waypoint < r.route.size() && r.route.back().position == ordered_point)))
            continue;
        if (!flank && completing_move && r.order->status == OrderStatus::Active &&
            (!allied_ground_passage || FormationMarchArrivalClear(w, r, r.pose))) {
            bool fits = true;
            if (r.order->move_columns) {
                auto widened = r;
                widened.formation.columns = std::min(*r.order->move_columns, uint32_t(r.units.size()));
                if (widened.formation.shape != FormationShape::Avalanche)
                    widened.formation.shape = FormationShape::Rectangle;
                const auto plan = FindFormationRoute(nav, w, widened, r.pose);
                fits = plan.status == Status::Ok &&
                       FormationRouteSegmentClear(w, widened, r.pose) &&
                       ReformRegiment(w, r.id, widened.formation) == Status::Ok;
                if (fits && UsesLinearInfantry(w, r))
                    r.manual_frontage = true;
            }
            r.order->status = fits ? OrderStatus::Completed : OrderStatus::Failed;
            r.route.clear();
            r.waypoint = 0;
            if (!fits)
                Emit(w, EventKind::CommandRejected, r.id, "requested frontage would not fit at destination");
        }
        if (HoldAutonomousSiegeStation(w, r)) {
            r.ai_action = OrderType::HoldLine;
            r.ai_target = {};
            r.route.clear();
            r.waypoint = 0;
            continue;
        }
        bool active = r.order && r.order->status == OrderStatus::Active;
        if (!emergency && !active && w.tick < r.decision_tick)
            continue;
        auto p = ObserveRegiment(w, r);
        UpdateMixedRanks(w, r, p);
        OfficerTraits traits;
        for (auto &o : w.officers)
            if (o.id == commander)
                traits = {o.charisma, o.tactic_mind, o.lead_skill, o.lead_dist};
        Order resolved;
        bool searching_personal_attack = false;
        if (active) {
            resolved = *r.order;
            if (r.flight_capable && !IsAttacking(resolved.type))
                resolved.point.z = r.pose.position.z;
            if (personal_attack) {
                constexpr float PursuitLimitM = 60.f;
                bool observed_defeat = false;
                std::optional<Vec3> observed_position;
                if (resolved.target_unit) {
                    // A singled-out figure can be beyond sight while its regiment is visible.
                    const auto *figure = FindUnit(w, resolved.target_unit);
                    if (figure && Distance(r.pose.position, figure->pose.position) <= RegimentSightRange &&
                        (!w.scenario.hill || HillHasLineOfSight(*w.scenario.hill, r.pose.position, figure->pose.position))) {
                        observed_defeat = !figure->alive;
                        if (figure->alive) {
                            resolved.target_regiment = figure->regiment;
                            observed_position = figure->pose.position;
                        }
                    }
                } else {
                    const auto contact = std::ranges::find(p.enemies, resolved.target_regiment, &Contact::id);
                    if (contact != p.enemies.end()) {
                        observed_position = contact->position;
                        observed_defeat = FindRegiment(w, contact->id)->panic;
                    }
                }
                const bool outside_authority = observed_position &&
                    Distance(*observed_position, r.personal_order->objective) > PursuitLimitM;
                searching_personal_attack = !observed_position || outside_authority;
                if (w.controlled != r.personal_order->officer &&
                    (observed_defeat || outside_authority || (searching_personal_attack && at_attack_point))) {
                    r.order->status = OrderStatus::Completed;
                    r.route.clear();
                    r.waypoint = 0;
                    r.ai_action = OrderType::HoldLine;
                    r.ai_target = {};
                    continue;
                }
                if (!searching_personal_attack)
                    resolved.point = r.order->point = *observed_position;
                if (r.flight_capable && searching_personal_attack)
                    resolved.point.z = ordered_point.z;
            } else if (resolved.target_unit) {
                if (auto *u = FindUnit(w, resolved.target_unit); u && u->alive)
                    resolved.target_regiment = u->regiment;
                else {
                    r.order->status = OrderStatus::Failed;
                    active = false;
                    emergency = true;
                }
            }
            if (active && !personal_attack && IsAttacking(resolved.type) && resolved.player_direct) {
                const auto *target = FindRegiment(w, resolved.target_regiment);
                if (!target || target->units.empty()) {
                    r.order->status = OrderStatus::Failed;
                    active = false;
                    emergency = true;
                }
            }
        }
        if (active && resolved.type == OrderType::MeleeAssault)
            p.preferred_range = Perception{}.preferred_range;
        Decision d;
        const bool standing_position = !active && r.order && r.order->player_direct &&
            r.order->status == OrderStatus::Completed &&
            (r.order->type == OrderType::MoveTo || r.order->type == OrderType::FallBack);
        const bool player_order = active && (resolved.player_direct || resolved.priority >= PlayerOrderPriority);
        if (!r.panic && !r.melee_engaged && !standing_position && !player_order &&
            !(active && IsWithdrawing(resolved.type))) {
            if (const auto destination = DeathRingDestination(w, r)) {
                d.regiment = r.id;
                d.point = *destination;
                d.action = d.point == r.pose.position ? OrderType::HoldLine : OrderType::MoveTo;
                d.reason = "hold the Death Ring for a spell";
                if (d.action == OrderType::MoveTo) {
                    if (r.ai_action == OrderType::MoveTo && r.waypoint < r.route.size() &&
                        Distance(r.route.back().position, d.point) < 2.f &&
                        FormationRouteSegmentClear(w, r, r.route[r.waypoint]))
                        d.keep_route = true;
                    else
                        d.path = FindSupportRoute(nav, w, r, d.point);
                    if (d.keep_route || d.path.status == Status::Ok) {
                        d.reason = "reposition the Death Ring";
                    } else {
                        d.action = OrderType::HoldLine;
                        d.reason = "wait for a clear Death Ring route";
                    }
                }
                ApplyDecision(w, commander, d);
                r.decision_tick = w.tick + 10;
                continue;
            }
        }
        const bool chariot = w.scenario.rules.regiment_tactics &&
            FindUnit(w, r.units.front())->platform == BattlePlatform::ScythedChariot;
        if (standing_position || (!commander && !active && !r.autonomous_single_figure && !chariot)) {
            d.regiment = r.id;
            d.point = r.pose.position;
            d.action = standing_position ? OrderType::HoldLine : OrderType::Hold;
            d.reason = standing_position ? "hold the assigned position" :
                                           "hold: no commander, awaiting explicit order";
        } else if (!active && w.scenario.rules.regiment_tactics) {
            d = EvaluateFieldEngagement(w, r, p, traits);
        } else if (!active && r.autonomous_single_figure) {
            Order attack;
            attack.type = OrderType::Attack;
            d = Evaluate(p, traits, &attack);
        } else if (searching_personal_attack) {
            d.regiment = r.id;
            d.action = OrderType::Hold;
            d.point = resolved.point;
        } else
            d = Evaluate(p, traits, active ? &resolved : nullptr);
        // A Bansrot company can break a much larger line. Do not price it out
        // of a fight using head counts, or chase a routed remnant past fresh troops.
        const bool demon_advance = !w.scenario.fortress && !standing_position && !player_order &&
            !r.panic && !flank && !positional_support && (!active ||
                (resolved.priority == 0 && (IsHolding(resolved.type) || resolved.type == OrderType::MoveTo) &&
                 (!task || (task->staff_directive == command::StaffDirective::None &&
                            !task->supersede_player_orders_through)))) && IsBansrotRegiment(w, r);
        if (demon_advance) {
            const auto target = std::ranges::find_if(p.enemies, [&](const Contact &contact) {
                const auto *enemy = FindRegiment(w, contact.id);
                return enemy && !enemy->panic && !enemy->units.empty();
            });
            if (target != p.enemies.end()) {
                d.regiment = r.id;
                d.action = OrderType::Attack;
                d.target = target->id;
                d.point = AttackPosition(r.pose.position, target->position, p.preferred_range);
                d.reason = "Bansrot: advance against the nearest standing formation";
            }
        }
        const bool released_to_sweep = !active || (
            resolved.type == OrderType::MoveTo && task && task->parent_task && task->authority.may_pursue &&
            task->authority.may_change_target &&
            (task->authority.initiative == command::InitiativePolicy::WithinIntent ||
             task->authority.initiative == command::InitiativePolicy::Free));
        if (chariot && released_to_sweep && !standing_position &&
            !player_order && !r.panic && !r.disordered && !flank && !positional_support) {
            // A scythed squadron attacks a footprint it can rake, even when it
            // has far fewer figures than the infantry it has sighted.
            const auto target = [&](const Contact &contact) {
                const auto *enemy = FindRegiment(w, contact.id);
                return !enemy->panic && !enemy->units.empty() &&
                    FindUnit(w, enemy->units.front())->platform == BattlePlatform::None &&
                    (!active || !task->authority.pursuit_limit_m ||
                     Distance(task->intent.objective_position, contact.position) <= *task->authority.pursuit_limit_m);
            };
            auto contact = std::ranges::find(p.enemies, r.ai_target, &Contact::id);
            if (!IsAttacking(r.ai_action) || contact == p.enemies.end() || !target(*contact))
                contact = std::ranges::find_if(p.enemies, target);
            if (contact != p.enemies.end()) {
                d.action = OrderType::Attack;
                d.target = contact->id;
                d.point = contact->position;
                d.reason = "chariot: charge an observed formation";
            }
        }
        if (!active && !r.panic && HasOutwardRanks(r.formation.shape) && !IsWithdrawing(d.action)) {
            d.action = OrderType::HoldLine;
            d.target = {};
            d.point = r.pose.position;
            d.reason = "hold the closed formation";
        }
        if (!r.panic && r.pursuit_target && !standing_position && !player_order && !(demon_advance && d.target) &&
            (!active || resolved.type != OrderType::Pursue)) {
            if (const auto *enemy = FindRegiment(w, r.pursuit_target); enemy && enemy->panic) {
                d.action = OrderType::Pursue;
                d.target = enemy->id;
                d.point = enemy->pose.position;
                d.reason = "pursue the fleeing regiment";
            }
        }
        const auto *ordered_enemy = w.scenario.rules.regiment_tactics && d.target && !r.pursuit_target &&
            (d.action == OrderType::Attack || d.action == OrderType::MeleeAssault) ? FindRegiment(w, d.target) : nullptr;
        const bool bounded_attack = w.scenario.rules.regiment_tactics && !r.panic &&
                                    UsesOrderedHorseFollowThrough(w, r);
        if (ordered_enemy && ordered_enemy->panic) {
            constexpr Tick MountedFollowThroughTicks = 80; // Four seconds of observed flight.
            const bool observed_target = bounded_attack && resolved.target_regiment == d.target &&
                std::ranges::find(p.enemies, d.target, &Contact::id) != p.enemies.end();
            // Contact can open or close without renewing the deadline. The
            // separate discipline cooldown remains with FieldCombat.
            if (observed_target && !r.decision_until)
                r.decision_until = std::min(w.tick, UINT64_MAX - MountedFollowThroughTicks) +
                                   MountedFollowThroughTicks;
            const bool recent_contact = r.melee_engaged || (r.contact_end_tick &&
                w.tick - std::min(w.tick, r.contact_end_tick) <= MountedFollowThroughTicks);
            const bool follow_through = observed_target && w.tick < r.decision_until &&
                r.melee_opponent == d.target && recent_contact && !r.disordered &&
                std::ranges::none_of(ordered_enemy->units, [&](UnitId id) {
                    return IsElephant(FindUnit(w, id)->platform);
                });
            if (!follow_through) {
                d.action = OrderType::HoldLine;
                if (observed_target)
                    d.target = {};
                d.reason = "hold the line as the enemy breaks";
            }
        }
        if (bounded_attack && r.decision_until && d.action == OrderType::Hold) {
            d.action = OrderType::HoldLine;
            d.target = {};
            d.reason = "hold the line after losing sight of the fleeing enemy";
        }
        const bool autonomous_assignment = task
            ? !task->player_revision && task->staff_directive == command::StaffDirective::None
            : w.command_state && resolved.priority == 0;
        if (tactical && w.scenario.fortress && active && autonomous_assignment && !player_order &&
            !resolved.player_revision && !HasPersonalOrder(r) &&
            !r.panic && !r.melee_engaged && !r.flight_capable && !flank &&
            resolved.type == OrderType::Attack && resolved.target_regiment && d.action == OrderType::Hold &&
            r.waypoint >= r.route.size() && resolved.point.z - r.pose.position.z >= 3.f &&
            std::ranges::find(p.enemies, resolved.target_regiment, &Contact::id) == p.enemies.end()) {
            // The reported elevated position supplies no firing solution or route.
            // End this execution so command can report it and reconsider the assignment.
            r.order->status = OrderStatus::Cancelled;
            d.target = {};
            d.point = r.pose.position;
            d.reason = "hold: lost contact with the reported elevated target";
            ApplyDecision(w, commander, d);
            continue;
        }
        const bool approach_report = active && IsAttacking(resolved.type) &&
                                     resolved.player_direct && !r.panic &&
                                     d.action == OrderType::Hold;
        if (approach_report) {
            d.target = {};
            d.point = resolved.point;
            if (Distance(r.pose.position, resolved.point) >= .25f) {
                d.action = OrderType::MoveTo;
                d.reason = "approach the reported enemy position";
            } else {
                d.reason = "await enemy contact at the reported position";
            }
        }
        if (r.panic) {
            d.regiment = r.id;
            d.action = OrderType::Withdraw;
            d.target = {};
            d.point = RegimentRallyPoint(w, r);
            d.reason = "panic: withdraw";
            emergency = true;
            if (w.scenario.rules.individual_rout && r.individual_routing) {
                PlanIndividualRout(w, nav, r, rallying, threats);
                continue;
            }
            if (w.scenario.rules.regiment_tactics && !w.scenario.field_bounds && !rallying &&
                r.ai_action == OrderType::Withdraw && !r.route.empty() &&
                (r.waypoint < r.route.size() || threats.Empty()))
                continue;
            if (w.scenario.rules.regiment_tactics && w.scenario.field_bounds && !rallying) {
                if (r.retreat_waypoint)
                    continue;
                const auto shape = Footprint(r);
                const auto limit = TerrainFieldInset(*w.scenario.field_bounds, r.pose.yaw,
                                                     .5f * shape.depth_m, .5f * shape.width_m);
                if (r.ai_action == OrderType::Withdraw && r.waypoint < r.route.size()) {
                    const auto end = r.route.back().position;
                    if (std::abs(end.x) >= limit.x - .01f || std::abs(end.y) >= limit.y - .01f)
                        continue;
                }
                if (r.ai_action == OrderType::Withdraw && w.tick < r.decision_tick)
                    continue;
                d.path = FindRoutExit(nav, w, r, limit, threats);
                if (w.scenario.rules.individual_rout && d.path.status != Status::Ok) {
                    r.individual_routing = true;
                    r.decision_tick = 0;
                    PlanIndividualRout(w, nav, r, false, threats);
                    continue;
                }
                d.reason = "panic: flee to the battlefield edge";
                if (d.path.status != Status::Ok)
                    d.path = {Status::Ok, {}};
                ApplyDecision(w, commander, d);
                r.decision_tick = w.tick + 10;
                continue;
            }
        }
        if (IsWithdrawing(d.action)) {
            if (r.retreat_waypoint)
                continue;
            if (d.action != OrderType::FallBack &&
                !(w.scenario.rules.regiment_tactics && active && !r.panic && d.action == OrderType::Withdraw))
                d.point = RegimentRallyPoint(w, r);
        }
        if (!emergency && !active && w.tick < r.decision_until && d.action != r.ai_action) {
            r.decision_tick = w.tick + 10;
            continue;
        }
        // Reach the starting line and the advance objective of an explicit player arrow.
        const bool directed_advance = task && task->staff_directive == command::StaffDirective::RegimentFront &&
            task->player_revision && !task->front_assignments.empty() && task->front_assignments.front().advance_goal;
        const bool free_to_halt = active && d.action == OrderType::MoveTo && !resolved.player_direct &&
                                  !resolved.move_columns && !flank && !positional_support && !directed_advance;
        const bool line_fire = ApplyLinearInfantryTactics(w, r, nav, p, d, active, free_to_halt);
        const bool halted_for_fire = line_fire && d.action == OrderType::HoldLine;
        const bool fixed_battery = std::ranges::any_of(r.units, [&](UnitId id) {
            return FindUnit(w, id)->platform == BattlePlatform::Ballista;
        });
        const bool autonomous_standoff = w.scenario.rules.regiment_tactics && !active &&
            !r.autonomous_single_figure && p.preferred_range > Perception{}.preferred_range;
        const bool fire_position = IsAttacking(d.action) && d.target &&
            (fixed_battery || (Distance(r.pose.position, d.point) < .01f &&
                (line_fire || (d.action == OrderType::Attack &&
                    (autonomous_standoff || r.long_range_skirmish || UsesMountedBowSkirmish(w, r))) ||
                 std::ranges::any_of(r.units, [&](UnitId id) {
                    const auto &unit = *FindUnit(w, id);
                    return IsSiegeEngine(unit.platform) && unit.ammunition_remaining;
                }))));
        if (fire_position) {
            d.point = r.pose.position;
            const auto *target = resolved.target_unit ? FindUnit(w, resolved.target_unit) : nullptr;
            const auto point = target ? target->pose.position : FindRegiment(w, d.target)->pose.position;
            const auto delta = point - r.pose.position;
            const Pose aim{r.pose.position, std::atan2(delta.y, delta.x)};
            if (std::abs(std::remainder(aim.yaw - r.pose.yaw, 2 * Pi)) >= .01f) {
                d.keep_route = r.waypoint < r.route.size() && r.route.back() == aim;
                if (!d.keep_route)
                    d.path = autonomous_standoff && !fixed_battery ? FindHoldPivot(nav, w, r, aim) :
                                                                     FindFormationRoute(nav, w, r, aim);
            }
        } else if (fixed_battery && !IsHolding(d.action) && Distance(r.pose.position, d.point) >= .01f) {
            d.path.status = Status::NoPath;
        } else if (IsHolding(d.action) && !r.melee_engaged && !halted_for_fire) {
            const auto prescribed = active ? resolved.facing : standing_position ? r.order->facing
                                                                                : std::nullopt;
            const bool assigned_guard = task && (task->action == command::TaskKind::HoldArea ||
                                                 task->action == command::TaskKind::Defend);
            const bool holding_post = standing_position ||
                (active && (resolved.player_direct || assigned_guard || !w.command_state));
            const bool stationary = r.waypoint >= r.route.size() ||
                (r.route[r.waypoint].position == r.pose.position && r.route.back().position == r.pose.position);
            const auto auto_facing = w.scenario.rules.stationary_threat_facing;
            const bool watch_threat = auto_facing ? *auto_facing && stationary && !r.disordered &&
                !IsRecoveringFromMelee(w, r) && d.action != OrderType::Brace &&
                !HasOutwardRanks(r.formation.shape) && r.formation.shape != FormationShape::Testudo &&
                (!active || IsHolding(resolved.type)) && (!task || assigned_guard)
                : holding_post;
            if (prescribed) {
                const Pose facing{r.pose.position, *prescribed};
                if (std::abs(std::remainder(r.pose.yaw - facing.yaw, 2 * Pi)) >= .01f) {
                    d.keep_route = r.waypoint < r.route.size() && r.route.back() == facing &&
                                   r.route[r.waypoint].position == facing.position;
                    if (!d.keep_route)
                        d.path = FindHoldPivot(nav, w, r, facing);
                }
            } else if (w.scenario.rules.regiment_tactics && d.action != OrderType::Brace &&
                       watch_threat && !approach_report) {
                // A hold may turn its front toward local pressure, but it does not leave its post.
                constexpr float FacingTolerance = .08f;
                const auto aim = HoldingThreatFacing(w, r, p);
                if (aim) {
                    d.keep_route = IsHolding(r.ai_action) && r.waypoint < r.route.size() &&
                        r.route[r.waypoint].position == aim->position &&
                        r.route.back().position == aim->position &&
                        std::abs(std::remainder(r.route.back().yaw - aim->yaw, 2 * Pi)) < FacingTolerance;
                    if (!d.keep_route &&
                        std::abs(std::remainder(r.pose.yaw - aim->yaw, 2 * Pi)) >= FacingTolerance)
                        d.path = FindHoldPivot(nav, w, r, *aim);
                }
            }
        } else if (!IsHolding(d.action)) {
            const float destination_tolerance = allied_ground_passage && d.action == OrderType::MoveTo ? .01f : .25f;
            bool existing_route = !r.route.empty() && Distance(r.route.back().position, d.point) < destination_tolerance;
            const bool at_flank = flank && Distance(r.pose.position, flank->position) <= .35f &&
                std::abs(std::remainder(r.pose.yaw - flank->yaw, 2 * Pi)) < .2f;
            const auto *enemy = d.target ? FindRegiment(w, d.target) : nullptr;
            const auto rear = enemy && IsAttacking(d.action) && r.pose.position.z > 0.f
                ? PegasusRearLanding(w, r, *enemy) : std::nullopt;
            if (active && r.order->id == r.officer_order.movement_order &&
                HasOfficerOrder(w, r, OfficerOrderAction::RallyToStandard)) {
                if (!existing_route) {
                    d.path = FindOfficerRallyRoute(nav, w, r, RegimentRallyPoint(w, r));
                    if (d.path.status != Status::Ok) {
                        d.path = {Status::Ok, {}};
                        d.reason = "wait for a clear route to the standard";
                    }
                }
            } else if (rear && r.flight_altitude == FlightAltitude::Ground) {
                d.point = r.pose.position;
                existing_route = false;
                d.reason = "pegasus: land facing the enemy rear";
            } else if (rear && r.pose.position.z >= 5.f && r.flight_altitude == FlightAltitude::High) {
                d.point = rear->position;
                d.point.z = r.pose.position.z;
                existing_route = r.waypoint < r.route.size() && Distance(r.route.back().position, d.point) < .5f;
                if (!existing_route)
                    d.path = FindFlankRoute(nav, w, r, *rear, d.target);
                d.reason = "pegasus: fly to a rear landing";
            } else if (enemy && IsAttacking(d.action) && chariot) {
                const bool same_target = IsAttacking(r.ai_action) && r.ai_target == d.target;
                if (same_target && w.tick < r.decision_tick)
                    continue;
                if (same_target && r.waypoint < r.route.size()) {
                    auto next = r.route[r.waypoint];
                    if (r.waypoint + 1 == r.route.size()) {
                        // Stay on the run while there is space ahead. A moving
                        // opponent may cross the distant end of the sweep.
                        const auto travel = next.position - r.pose.position;
                        const float distance = Length(travel);
                        if (distance > .4f)
                            next.position = r.pose.position + travel * (.4f / distance);
                    }
                    existing_route = FormationRouteSegmentClear(w, r, next);
                }
                if (!existing_route) {
                    d.path = FindAttackRoute(nav, w, r, enemy->pose, d.target);
                    if (d.path.status == Status::Ok)
                        d.reason = "chariot: make a scythed pass";
                    else {
                        d.path = {Status::Ok, {}};
                        d.reason = "chariot: wait for a clear flank";
                    }
                }
            } else if (flank && d.action == OrderType::MoveTo) {
                // The regiment brain owns the transition from this maneuver to Attack.
                // Do not complete or replan a route already at the flank between brain ticks.
                if (at_flank)
                    continue;
                existing_route = existing_route && r.waypoint < r.route.size() &&
                    CanContinueFormationMarch(w, r, r.route[r.waypoint]);
                if (!existing_route && !emergency && w.tick < r.decision_tick && !r.route.empty())
                    continue;
                if (!existing_route)
                    d.path = FindFlankRoute(nav, w, r, *flank, d.target);
            } else if (flank && d.action == OrderType::Attack && active &&
                       (r.melee_engaged || (at_flank && w.tick - r.order->delivery_tick < 15))) {
                // Let soldiers close the final gap from the assigned position. The target's
                // center may be across impassable terrain or inside the opposing formation.
                existing_route = false;
            } else if (!flank && (active || r.pursuit_target || r.autonomous_single_figure || demon_advance ||
                       UsesPegasusMelee(w, r)) && w.scenario.rules.local_melee &&
                       IsAttacking(d.action) && enemy &&
                       p.preferred_range <= Perception{}.preferred_range) {
                const bool same_attack = r.ai_action == d.action && r.ai_target == d.target;
                if (same_attack && !emergency && w.tick < r.decision_tick)
                    continue;
                const auto a = Footprint(r), b = Footprint(*enemy);
                const float contact_radius = .5f *
                    (std::hypot(a.width_m, a.depth_m) + std::hypot(b.width_m, b.depth_m));
                const bool new_assault = active && d.action == OrderType::MeleeAssault &&
                    r.order->delivery_tick == w.tick;
                // A turning line can leave the end of a straight charge several
                // metres short. Refresh its contact point before the riders brake.
                const bool closing_straight = d.action == OrderType::MeleeAssault &&
                    r.waypoint + 1 == r.route.size() && r.route.back().yaw == r.pose.yaw &&
                    std::abs(Dot(r.route.back().position - r.pose.position, Right(r.pose.yaw))) < .01f;
                bool contact_lane = !closing_straight;
                if (tactical && r.waypoint < r.route.size()) {
                    const auto end = r.route.back();
                    const Pose reach{end.position + Forward(end.yaw) *
                        std::max(2.f, r.formation.spacing_m), end.yaw};
                    contact_lane = SweepLimit(end, reach, a, enemy->pose, b) < .99999f;
                }
                existing_route = same_attack && (r.melee_engaged ||
                    (!new_assault && contact_lane && r.waypoint < r.route.size() &&
                     Distance(r.route.back().position, enemy->pose.position) <= contact_radius + 1 &&
                     FormationRouteSegmentClear(w, r, r.route[r.waypoint])));
                if (!existing_route)
                    d.path = FindAttackRoute(nav, w, r, enemy->pose, d.target);
                if (!existing_route && d.path.status != Status::Ok) {
                    // Occupied lanes can reopen as other formations advance or withdraw.
                    d.path = {Status::Ok, {}};
                    d.reason = "wait for a clear approach to the enemy line";
                }
            } else if (line_fire || ((positional_support || approach_report) && d.action == OrderType::MoveTo)) {
                if (!emergency && w.tick < r.decision_tick)
                    continue;
                existing_route = existing_route && r.waypoint < r.route.size() &&
                    FormationRouteSegmentClear(w, r, r.route[r.waypoint]);
                if (!existing_route)
                    d.path = FindSupportRoute(nav, w, r, d.point,
                        approach_report && !searching_personal_attack ? resolved.target_regiment : RegimentId{});
                if (!existing_route && d.path.status != Status::Ok) {
                    const bool abandoned_search = searching_personal_attack &&
                        w.controlled != r.personal_order->officer;
                    if (abandoned_search && SupportTerrainUnreachable(nav, w, r, d.point)) {
                        d.reason = "the personal attack position is unreachable";
                    } else {
                        d.path = {Status::Ok, {}};
                        d.reason = line_fire ? "wait for a clear route to a firing position"
                                   : approach_report ? "wait for a clear route to the reported position"
                                                   : "wait for a clear route to the supporting position";
                    }
                }
            } else if (rallying && !threats.Empty()) {
                if (!existing_route) {
                    d.path = nav.FindPath({.start = r.pose, .goal = RegimentRallyPoint(w, r), .footprint = Footprint(r),
                        .segment_clear = [&threats](Pose from, Pose to) {
                            return threats.Clears(from.position, to.position);
                        }, .face_travel = r.panic});
                    if (d.path.status != Status::Ok) {
                        d.path = {Status::Ok, {}};
                        d.reason = "wait for a clear route to the rally point";
                    }
                }
            } else if (!threats.Empty() && (d.action == OrderType::Withdraw || d.action == OrderType::FallBack)) {
                existing_route = r.ai_action == d.action && r.waypoint < r.route.size() &&
                    (r.panic || existing_route) &&
                    (r.panic || FormationRouteSegmentClear(w, r, r.route[r.waypoint]));
                if (!existing_route) {
                    const auto path_to = [&](Vec3 point) {
                        const auto delta = point - r.pose.position;
                        const float yaw = Length(delta) > .01f ? std::atan2(delta.y, delta.x) : r.pose.yaw;
                        const bool back_step = d.action == OrderType::FallBack && PreserveFallbackFacing(w, r, point);
                        return FindFormationRoute(nav, w, r,
                            {point, resolved.facing.value_or(back_step ? r.pose.yaw : yaw)}, back_step);
                    };
                    const auto desired = d.point;
                    if (Distance(r.pose.position, desired) >= .25f && threats.Clears(r.pose.position, desired))
                        d.path = path_to(desired);
                    if (d.path.status != Status::Ok || d.path.waypoints.empty() ||
                        !threats.Clears(r.pose.position, d.path.waypoints)) {
                        const bool short_fallback = d.action == OrderType::FallBack &&
                            PreserveFallbackFacing(w, r, r.pose.position);
                        d.path = FindSaferWithdrawal(w, r, threats, desired, path_to, short_fallback);
                        if (d.path.status == Status::Ok) {
                            d.point = d.path.waypoints.back().position;
                            if (active && !r.panic)
                                r.order->point = d.point;
                            d.reason = "withdraw away from nearby enemies";
                        }
                    }
                    // A regiment in physical contact may need a short swept step before it can plot a route.
                    if (d.path.status != Status::Ok && r.melee_engaged)
                        d.path = {Status::Ok, {}};
                }
            } else if (active && d.action == OrderType::FallBack) {
                const bool back_step = PreserveFallbackFacing(w, r, d.point);
                const auto delta = d.point - r.pose.position;
                const float travel_yaw = Length(delta) > .01f ? std::atan2(delta.y, delta.x) : r.pose.yaw;
                const Pose end{d.point, resolved.facing.value_or(back_step ? r.pose.yaw : travel_yaw)};
                existing_route = existing_route && r.waypoint < r.route.size() &&
                                 FormationRouteSegmentClear(w, r, r.route[r.waypoint]);
                if (!existing_route) {
                    d.path = FindFormationRoute(nav, w, r, end, back_step);
                    if (r.melee_engaged && d.path.status == Status::NoPath)
                        d.path = {Status::Ok, {}};
                }
            } else if (active && d.action == OrderType::MoveTo && !positional_support &&
                       (resolved.facing || resolved.move_columns ||
                        (tactical && !w.scenario.fortress && !resolved.maneuver_group))) {
                const auto delta = d.point - r.pose.position;
                const float yaw = resolved.facing.value_or(Length(delta) > .01f
                                      ? std::atan2(delta.y, delta.x) : r.pose.yaw);
                const Pose end{d.point, yaw};
                const auto player_destination = resolved.player_direct ? std::optional<Pose>{end} : std::nullopt;
                const bool detouring = tactical && r.march_lane && r.march_lane->order == resolved.id &&
                    !r.march_lane->detour.empty();
                existing_route = existing_route && (!resolved.facing || r.route.back() == end) &&
                                 (detouring || r.waypoint == r.route.size() ||
                                  CanContinueFormationMarch(w, r, r.route[r.waypoint], player_destination));
                if (!existing_route) {
                    if (tactical && !resolved.move_columns && !resolved.maneuver_group) {
                        d.path = FindCorridorMarchRoute(nav, w, r, end.position, resolved.facing, allied_ground_passage);
                        if (d.path.corridor_columns)
                            d.reason = "march through a narrow corridor in column";
                    } else
                        d.path = allied_ground_passage ? FindGroundMarchRoute(nav, w, r, end.position, end.yaw)
                                                       : FindFormationRoute(nav, w, r, end);
                }
            } else if (const auto &lane = r.march_lane;
                       existing_route && active && d.action == OrderType::MoveTo && !resolved.player_direct &&
                       w.scenario.field_bounds && w.tick >= r.decision_tick && lane && lane->order == resolved.id &&
                       lane->detour.empty() && lane->recovery_attempts == MarchLane::MaxAttempts &&
                       lane->stalled_seconds >= MarchLane::StallSeconds) {
                // The original marching route used the terrain grid. Once a regiment has waited
                // and tried local detours, route around live formations or report the failed move.
                existing_route = false;
                d.path = FindFormationRoute(nav, w, r, {d.point, r.route.back().yaw});
                if (d.path.status == Status::NoPath &&
                    Distance(r.pose.position, lane->waypoint.position) <= .01f) {
                    const float turn = std::remainder(lane->waypoint.yaw - r.pose.yaw, 2.f * Pi);
                    const Pose probe{r.pose.position, r.pose.yaw + std::clamp(.5f * turn, -.02f, .02f)};
                    if (std::abs(turn) >= .01f && CanContinueFormationMarch(w, r, probe) &&
                        !FormationRouteSegmentClear(w, r, probe)) {
                        // The ally can leave before the next replan. Keep the route available
                        // for the movement sweep to resume as soon as the wheel is clear.
                        constexpr Tick RetryWheelTicks = 60;
                        r.decision_tick = std::min(w.tick, UINT64_MAX - RetryWheelTicks) + RetryWheelTicks;
                        continue;
                    }
                }
                d.reason = d.path.status == Status::Ok ? "reroute around occupied formations"
                                                       : "assigned movement route blocked by formations";
            } else if (!existing_route && r.autonomous_single_figure && r.flight_capable) {
                d.point.z = r.pose.position.z;
                d.path = FindFormationRoute(nav, w, r, {d.point, r.pose.yaw});
            } else if (!existing_route) {
                const auto *lead = FindUnit(w, r.units.front());
                const bool face_travel = w.scenario.rules.regiment_tactics &&
                    (r.panic || (lead && lead->troop == UnitTroop::Mounted)) &&
                    (d.action == OrderType::MoveTo || IsWithdrawing(d.action));
                const auto footprint = Footprint(r);
                if (active && d.action == OrderType::MoveTo && allied_ground_passage)
                    d.path = FindGroundMarchRoute(nav, w, r, d.point, {});
                else if (active && d.action == OrderType::MoveTo && !r.flight_capable && !r.wall_detachment &&
                    footprint.width_m > 0.f && footprint.depth_m > 0.f &&
                    DaykanGroundDisconnected(w, r.pose.position, d.point))
                    d.path = {Status::NoPath, {}};
                else
                    d.path = nav.FindPath({.start = r.pose, .goal = d.point, .footprint = footprint,
                                           .face_travel = face_travel});
                if (d.path.status == Status::NoPath && w.scenario.rules.meeting_engagement &&
                    active && d.action == OrderType::MoveTo && !resolved.player_direct &&
                    r.march_lane && r.march_lane->recovery_attempts == MarchLane::MaxAttempts)
                    d.path = FindSupportRoute(nav, w, r, d.point);
            }
            d.keep_route = existing_route;
        }
        if (w.scenario.rules.regiment_tactics && w.scenario.rules.individual_rout && r.panic && IsWithdrawing(d.action) &&
            !d.keep_route && d.path.status != Status::Ok) {
            r.individual_routing = true;
            r.decision_tick = 0;
            PlanIndividualRout(w, nav, r, rallying, threats);
            continue;
        }
        if (emergency || !active || w.tick >= r.decision_tick || r.route.empty()) {
            ApplyDecision(w, commander, d);
            if (adaptive) {
                constexpr Tick interval = 20;
                const Tick phase = (r.id.value % interval * 17) % interval;
                const Tick delay = 1 + (phase + interval - 1 - w.tick % interval) % interval;
                r.decision_tick = delay > UINT64_MAX - w.tick ? UINT64_MAX : w.tick + delay;
            } else {
                r.decision_tick = w.tick + 10;
            }
            if (bounded_attack && w.tick < r.decision_until)
                r.decision_tick = std::min(r.decision_tick, r.decision_until);
        }
    }
}
} // namespace battle
