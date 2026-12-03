#include "battle/FortressSiege.h"
#include "Fortress.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/command/Services.h"
#include <set>

namespace battle {
namespace {
bool ContainsPoint(const Obstacle &area, Vec3 point) {
    return point.x >= area.min_x && point.x <= area.max_x &&
           point.y >= area.min_y && point.y <= area.max_y;
}
} // namespace

uint32_t FortressGateSegment(const World &world) {
    const auto &segments = world.scenario.siege_segments;
    const auto gate = std::ranges::find(segments, SiegeSegmentKind::Gate, &SiegeSegmentSpec::kind);
    return gate == segments.end() ? 0u : uint32_t(gate - segments.begin() + 1);
}

uint32_t SiegeSegmentAt(const World &world, Vec3 point) {
    const auto &segments = world.scenario.siege_segments;
    const auto segment = std::ranges::find_if(segments, [&](const SiegeSegmentSpec &spec) {
        return ContainsPoint(spec.bounds, point);
    });
    return segment == segments.end() ? 0u : uint32_t(segment - segments.begin() + 1);
}

bool SiegeSegmentIntact(const World &world, uint32_t id) {
    return id && id <= world.siege_segments.size() && world.siege_segments[id - 1].remaining_hits;
}
bool SiegeWallSectionCollapsed(const World &world, uint32_t id) {
    return id && id <= world.siege_segments.size() &&
           world.scenario.siege_segments[id - 1].kind == SiegeSegmentKind::Wall && !SiegeSegmentIntact(world, id);
}

Vec3 SiegeSegmentAimPoint(const World &world, uint32_t id) {
    if (!world.scenario.fortress || !id || id > world.scenario.siege_segments.size())
        return {};
    const auto &section = world.scenario.siege_segments[id - 1].bounds;
    const auto &fort = *world.scenario.fortress;
    return {(section.min_x + section.max_x) * .5f, (section.min_y + section.max_y) * .5f,
            fort.center.z + fort.walk_height * .5f};
}

bool IsSiegeAttacker(const World &world, int32_t team) {
    return world.scenario.fortress && !world.siege_segments.empty() &&
        team == 1 - world.scenario.fortress->defending_team;
}

bool FortressAllowsShot(const World &world, Vec3 from, Vec3 to) {
    const auto &fort = world.scenario.fortress;
    if (!fort)
        return true;
    if (world.siege_segments.empty())
        return FortressHasLineOfFire(*fort, from, to);
    return FortressHasLineOfFire(*fort, from, to, world.scenario.obstacles);
}

bool DamageSiegeSegment(World &world, uint32_t id, UnitId source, unsigned hits, EventId cause) {
    if (!hits || !SiegeSegmentIntact(world, id))
        return false;
    const auto *actor = FindUnit(world, source);
    if (!actor || !IsSiegeAttacker(world, UnitTeam(world, *actor)))
        return false;
    const auto &spec = world.scenario.siege_segments[id - 1];
    auto &remaining = world.siege_segments[id - 1].remaining_hits;
    const auto lost = std::min(hits, remaining);
    remaining -= lost;
    const auto notify = [&](EventKind kind, float amount, std::string reason) {
        BattleEvent event{{world.next_event_id++}, world.tick + 1, kind, source, {}, actor->regiment,
                          amount, std::move(reason)};
        event.cause = cause;
        event.projectile = bool(cause);
        event.aim_point = SiegeSegmentAimPoint(world, id);
        event.siege_segment = id;
        world.events.push_back(std::move(event));
    };
    notify(EventKind::SiegeDamaged, float(lost),
           cause ? "catapult stone struck fortress" : "ram struck fortress gate");
    if (remaining)
        return true;

    std::erase(world.scenario.obstacles, spec.bounds);
    notify(EventKind::SiegeBreached, 0.f, "fortress breach opened");
    const auto &fort = *world.scenario.fortress;
    const bool section_fell = spec.kind == SiegeSegmentKind::Wall;
    for (auto &unit : world.units) {
        if (!section_fell)
            break;
        const auto *regiment = FindRegiment(world, unit.regiment);
        if (unit.alive && (!regiment || !regiment->wall_detachment) &&
            unit.pose.position.z >= fort.center.z + fort.walk_height - .05f &&
            SiegeSegmentAt(world, unit.pose.position) == id) {
            ClearPersonalActions(unit);
            unit.pose.position.z = fort.center.z;
            unit.desired_velocity = unit.contact_travel = {};
        }
    }
    for (auto &regiment : world.regiments) {
        if (!regiment.wall_detachment) {
            regiment.decision_tick = 0;
            continue;
        }
        if (!section_fell)
            continue;
        std::erase_if(regiment.units, [&](UnitId member) {
            auto &unit = *FindUnit(world, member);
            if (SiegeSegmentAt(world, unit.slot.position) != id)
                return false;
            unit.health = 0.f;
            unit.alive = false;
            unit.control = ControlMode::Dead;
            unit.dagger_drawn = unit.skirmisher = unit.skirmisher_returning = unit.bypassing = false;
            unit.contact_travel = {};
            regiment.last_damage_tick = world.tick + 1;
            world.events.push_back({{world.next_event_id++}, world.tick + 1, EventKind::Died, source,
                                    member, regiment.id, 0.f, "wall collapsed under defender", 0, false,
                                    bool(cause), cause});
            return true;
        });
        if (regiment.units.empty())
            regiment.ranged_gap_since = 0;
    }
    return true;
}

namespace {
constexpr int SiegeStagePriority = PlayerOrderPriority - 2;
constexpr int SiegeAssaultPriority = PlayerOrderPriority - 1;

struct Approach {
    Vec3 inward, lateral;
    float half_depth, half_width, yaw;
    Vec3 Position(const MarchFortress &fort, float depth, float lane) const {
        return fort.center + inward * (depth - half_depth) + lateral * lane;
    }
};

Approach ForSide(const MarchFortress &fort, Vec3 point) {
    const auto local = point - fort.center;
    if (std::abs(local.x) / fort.half_width >= std::abs(local.y) / fort.half_height) {
        const float toward = local.x < 0.f ? 1.f : -1.f;
        return {{toward, 0.f, 0.f}, {0.f, toward, 0.f}, fort.half_width, fort.half_height,
                toward > 0.f ? 0.f : Pi};
    }
    const float toward = local.y < 0.f ? 1.f : -1.f;
    return {{0.f, toward, 0.f}, {-toward, 0.f, 0.f}, fort.half_height, fort.half_width, toward * Pi * .5f};
}

bool InCourtyard(const MarchFortress &fort, Vec3 point) {
    const auto local = point - fort.center;
    return std::abs(local.x) < fort.half_width - .2f && std::abs(local.y) < fort.half_height - .2f;
}

bool LiveOrder(const RegimentState &regiment, int priority) {
    return regiment.order && regiment.order->priority == priority &&
           (regiment.order->status == OrderStatus::Active || regiment.order->status == OrderStatus::Pending);
}

bool ImmuneToSiegeAI(const World &world, const RegimentState &regiment) {
    return regiment.units.empty() || regiment.panic || regiment.wall_detachment ||
           regiment.following_officer || IsDeploying(world, regiment) ||
           (regiment.order && (regiment.order->player_direct || regiment.order->priority >= PlayerOrderPriority)) ||
           std::ranges::any_of(regiment.units, [&](UnitId id) { return IsSiegeEquipmentCrew(world, id); });
}

std::set<RegimentId> PlayerSiegeRegiments(const World &world) {
    std::set<RegimentId> recipients;
    if (const auto *officer = FindUnit(world, world.controlled); officer && officer->regiment)
        recipients.insert(officer->regiment);
    const auto add_order = [&](const Order &order) {
        if ((order.player_direct || order.priority >= PlayerOrderPriority) &&
            (!order.expiry_tick || order.expiry_tick > world.tick))
            recipients.insert(order.recipient);
    };
    const auto add_task = [&](const command::CommandTask &task) {
        if (!world.command_state || !task.author || task.priority < PlayerOrderPriority ||
            task.status >= command::TaskStatus::Completed ||
            (task.expiry_tick && *task.expiry_tick <= world.tick))
            return;
        const auto assigned = command::OwnedRegiments(world.command_state->hierarchy, task.recipient);
        recipients.insert(assigned.begin(), assigned.end());
    };
    for (const auto &order : world.pending_orders)
        add_order(order);
    for (const auto &queued : world.commands) {
        if (queued.command.kind == CommandKind::IssueOrder)
            add_order(queued.command.order);
        else if (queued.command.kind == CommandKind::IssueCommandTask)
            add_task(queued.command.command_task);
    }
    if (world.command_state) {
        for (const auto &node : world.command_state->nodes)
            for (const auto &task : node.orders)
                add_task(task);
        for (const auto &message : world.command_state->communications.messages)
            if (message.status == command::DeliveryStatus::Queued ||
                message.status == command::DeliveryStatus::InTransit)
                if (const auto *task = std::get_if<command::CommandTask>(&message.payload))
                    add_task(*task);
    }
    return recipients;
}

void StageRegiment(World &world, const RegimentState &regiment, Vec3 target, float yaw) {
    if (LiveOrder(regiment, SiegeStagePriority) && regiment.order->point == target)
        return;
    if (regiment.order && regiment.order->priority == SiegeStagePriority &&
        regiment.order->status == OrderStatus::Failed && world.tick % 20 != regiment.id.value % 20)
        return;
    Order order;
    order.recipient = regiment.id;
    order.type = Distance(regiment.pose.position, target) < .75f ? OrderType::HoldLine : OrderType::MoveTo;
    order.point = target;
    order.facing = yaw;
    order.priority = SiegeStagePriority;
    order.created_tick = order.delivery_tick = world.tick;
    SubmitOrder(world, order);
}

bool InBatteryRange(const World &world, const UnitState &gun) {
    for (uint32_t id = 1; id <= world.siege_segments.size(); ++id) {
        if (!SiegeSegmentIntact(world, id))
            continue;
        auto delta = SiegeSegmentAimPoint(world, id) - gun.pose.position;
        delta.z = 0.f;
        const float range = Length(delta);
        if (range >= 15.f && range <= std::min(39.f, gun.weapon.range))
            return true;
    }
    return false;
}

void EngageCourtyard(World &world, const RegimentState &regiment) {
    if (LiveOrder(regiment, SiegeAssaultPriority) &&
        (IsAttacking(regiment.order->type) || IsHolding(regiment.order->type)))
        return;
    const auto &fort = *world.scenario.fortress;
    const RegimentState *target = nullptr;
    float closest = std::numeric_limits<float>::max();
    for (const auto &enemy : world.regiments) {
        if (enemy.team == regiment.team || enemy.units.empty() || enemy.wall_detachment ||
            !InCourtyard(fort, enemy.pose.position))
            continue;
        const auto distance = Distance(regiment.pose.position, enemy.pose.position);
        if (distance < closest) {
            closest = distance;
            target = &enemy;
        }
    }
    Order order;
    order.recipient = regiment.id;
    order.type = target ? OrderType::Attack : OrderType::HoldLine;
    order.point = target ? target->pose.position : regiment.pose.position;
    order.target_regiment = target ? target->id : RegimentId{};
    order.priority = SiegeAssaultPriority;
    order.created_tick = order.delivery_tick = world.tick;
    SubmitOrder(world, order);
}

bool BeginIngress(World &world, const NavigationService &nav, RegimentState &regiment) {
    const auto &fort = *world.scenario.fortress;
    std::vector<std::pair<float, uint32_t>> breaches;
    for (uint32_t id = 1; id <= world.siege_segments.size(); ++id)
        if (!SiegeSegmentIntact(world, id))
            breaches.emplace_back(Distance(SiegeSegmentAimPoint(world, id), regiment.pose.position), id);
    std::ranges::sort(breaches);
    for (const auto &[distance, id] : breaches) {
        const auto aim = SiegeSegmentAimPoint(world, id);
        const auto side = ForSide(fort, aim);
        const auto &bounds = world.scenario.siege_segments[id - 1].bounds;
        const float opening = side.inward.x != 0.f ? bounds.max_y - bounds.min_y : bounds.max_x - bounds.min_x;
        for (const unsigned columns : {2u, 1u}) {
            auto candidate = regiment;
            candidate.formation.shape = FormationShape::Rectangle;
            candidate.formation.columns = std::min(columns, uint32_t(regiment.units.size()));
            candidate.slots.clear();
            const auto size = Footprint(candidate.formation, uint32_t(regiment.units.size()));
            if (size.width_m + .3f > opening ||
                (candidate.formation != regiment.formation &&
                 !CanReformRegimentHere(world, regiment, candidate.formation)))
                continue;
            const auto half = size.depth_m * .5f;
            const auto limit = 2.f * side.half_depth - half - 2.f;
            if (limit < half + 2.f)
                continue;
            const auto depth = std::min(limit, std::max(7.f, half + 6.f));
            const auto lane = Dot(aim - fort.center, side.lateral);
            for (const float shift : {0.f, -5.f, 5.f, -10.f, 10.f}) {
                if (std::abs(lane + shift) + size.width_m * .5f >= side.half_width - 1.f)
                    continue;
                const Pose goal{side.Position(fort, depth, lane + shift), side.yaw};
                const auto path = FindFormationRoute(nav, world, candidate, goal);
                if (path.status != Status::Ok || path.waypoints.empty())
                    continue;
                if (candidate.formation != regiment.formation &&
                    ReformRegiment(world, regiment.id, candidate.formation) != Status::Ok)
                    continue;
                Order order;
                order.recipient = regiment.id;
                order.type = OrderType::MoveTo;
                order.point = goal.position;
                order.facing = goal.yaw;
                order.priority = SiegeAssaultPriority;
                order.pace = MovementPace::Run;
                order.move_columns = regiment.formation.columns;
                order.created_tick = order.delivery_tick = world.tick;
                return SubmitOrder(world, order) == Status::Ok;
            }
        }
    }
    return false;
}
} // namespace

void PlanFortressAssault(World &world, const NavigationService &nav) {
    if (!world.scenario.fortress || world.siege_segments.empty())
        return;

    const auto &fort = *world.scenario.fortress;
    const auto player_regiments = PlayerSiegeRegiments(world);
    ReplenishFortressDefenders(world, player_regiments);
    const bool breached = std::ranges::any_of(world.siege_segments, [](const auto &part) {
        return part.remaining_hits == 0;
    });
    bool crossing = std::ranges::any_of(world.regiments, [](const RegimentState &regiment) {
        return LiveOrder(regiment, SiegeAssaultPriority) && regiment.order->type == OrderType::MoveTo;
    });
    for (auto &regiment : world.regiments) {
        if (!IsSiegeAttacker(world, regiment.team) || player_regiments.contains(regiment.id) ||
            ImmuneToSiegeAI(world, regiment))
            continue;
        const auto authored = std::ranges::lower_bound(world.scenario.regiments, regiment.id, {}, &RegimentSpec::id);
        if (authored == world.scenario.regiments.end() || authored->id != regiment.id)
            continue;
        const auto side = ForSide(fort, authored->pose.position);
        const float lane = Dot(authored->pose.position - fort.center, side.lateral);
        const auto battery = std::ranges::find_if(regiment.units, [&](UnitId id) {
            return FindUnit(world, id)->platform == BattlePlatform::Catapult;
        });
        if (battery != regiment.units.end()) {
            if (regiment.siege_target)
                continue;
            const auto &gun = *FindUnit(world, *battery);
            if (InBatteryRange(world, gun) && !InCourtyard(fort, regiment.pose.position)) {
                StageRegiment(world, regiment, regiment.pose.position, side.yaw);
            } else if (gun.ammunition_remaining &&
                       std::ranges::any_of(world.siege_segments, [](const auto &part) { return part.remaining_hits; })) {
                const auto depth = std::clamp(.65f * gun.weapon.range, 12.f, 28.f);
                StageRegiment(world, regiment, side.Position(fort, -depth, lane), side.yaw);
            }
            continue;
        }
        if (!std::ranges::all_of(regiment.units, [&](UnitId id) {
                const auto *man = FindUnit(world, id);
                return man->troop != UnitTroop::Mounted && man->platform == BattlePlatform::None;
            }))
            continue;
        if (LiveOrder(regiment, SiegeAssaultPriority) && regiment.order->type == OrderType::MoveTo)
            continue;
        if (InCourtyard(fort, regiment.pose.position)) {
            EngageCourtyard(world, regiment);
            continue;
        }
        const bool assault_infantry = std::ranges::any_of(regiment.units, [&](UnitId id) {
            return !FindUnit(world, id)->archer;
        });
        if (breached && !crossing && assault_infantry && !regiment.melee_engaged &&
            (world.tick % 10 == regiment.id.value % 10) && BeginIngress(world, nav, regiment)) {
            crossing = true;
            continue;
        }
        const auto depth = std::max(10.f, .5f * Footprint(regiment).depth_m + 6.f);
        const auto target = side.Position(fort, -depth, lane);
        StageRegiment(world, regiment, target, side.yaw);
    }
}
} // namespace battle
