#include "battle/FortressSiege.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"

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
    for (auto &unit : world.units) {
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

void PlanFortressAssault(World &world) {
    if (!world.scenario.fortress || std::ranges::none_of(world.siege_segments, [](const auto &segment) {
            return segment.remaining_hits == 0;
        }))
        return;
    const auto *officer = FindUnit(world, world.controlled);
    if (officer && IsSiegeAttacker(world, UnitTeam(world, *officer)))
        return;
    const auto &fort = *world.scenario.fortress;
    constexpr int AssaultPriority = PlayerOrderPriority - 1;
    for (auto &regiment : world.regiments) {
        if (!IsSiegeAttacker(world, regiment.team) || regiment.units.empty() || regiment.panic ||
            regiment.wall_detachment || regiment.following_officer || IsDeploying(world, regiment) ||
            (regiment.order && (regiment.order->player_direct || regiment.order->priority >= PlayerOrderPriority ||
             (regiment.order->priority == AssaultPriority && regiment.order->status != OrderStatus::Failed))))
            continue;
        const auto relative = regiment.pose.position - fort.center;
        if (std::abs(relative.x) < fort.half_width && std::abs(relative.y) < fort.half_height)
            continue;
        if (!std::ranges::all_of(regiment.units, [&](UnitId id) {
                const auto *man = FindUnit(world, id);
                return man && man->troop != UnitTroop::Mounted && man->platform == BattlePlatform::None &&
                       !man->archer && !IsSiegeEquipmentCrew(world, id);
            }))
            continue;

        Vec3 goal{};
        unsigned columns = 0;
        float closest = std::numeric_limits<float>::max();
        for (size_t i = 0; i < world.siege_segments.size(); ++i) {
            if (world.siege_segments[i].remaining_hits)
                continue;
            const auto &bounds = world.scenario.siege_segments[i].bounds;
            const auto aim = SiegeSegmentAimPoint(world, uint32_t(i + 1));
            const auto local = aim - fort.center;
            const bool x_side = std::abs(local.x) / fort.half_width >= std::abs(local.y) / fort.half_height;
            const float width = x_side ? bounds.max_y - bounds.min_y : bounds.max_x - bounds.min_x;
            const float body_width = 2.f * regiment.formation.body_radius_m + .3f;
            const float distance = Dot(aim - regiment.pose.position, aim - regiment.pose.position);
            if (width <= body_width || distance >= closest)
                continue;
            closest = distance;
            columns = width >= body_width + regiment.formation.spacing_m ? 2 : 1;
            goal = {aim.x, aim.y, fort.center.z};
            if (x_side)
                goal.x = fort.center.x + std::copysign(std::max(0.f, fort.half_width - 5.f), local.x);
            else
                goal.y = fort.center.y + std::copysign(std::max(0.f, fort.half_height - 5.f), local.y);
        }
        if (!columns)
            continue;
        auto assault = regiment.formation;
        assault.columns = std::min(columns, uint32_t(regiment.units.size()));
        assault.shape = FormationShape::Rectangle;
        if (assault != regiment.formation &&
            (!CanReformRegimentHere(world, regiment, assault) || ReformRegiment(world, regiment.id, assault) != Status::Ok))
            continue;
        Order advance;
        advance.recipient = regiment.id;
        advance.type = OrderType::MoveTo;
        advance.point = goal;
        advance.priority = AssaultPriority;
        advance.move_columns = assault.columns;
        advance.created_tick = advance.delivery_tick = world.tick;
        SubmitOrder(world, advance);
    }
}
} // namespace battle
