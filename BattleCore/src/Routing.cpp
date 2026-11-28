#include "Routing.h"
#include "LocalMelee.h"
#include "battle/Formation.h"

namespace battle {
namespace {
constexpr float WaypointTolerance = .07f;
constexpr uint32_t RoutLookahead = 4;

Vec3 Along(Vec3 from, Vec3 to, float distance) {
    const auto difference = to - from;
    const float length = Length(difference);
    return length <= distance ? to : from + difference * (distance / length);
}

bool RoutSegmentClear(const World &world, const UnitState &unit, Vec3 to, float radius) {
    const auto from = unit.pose.position;
    return UnitTerrainLimit(world, from, to, radius) >= 1.f &&
        (!world.scenario.hill || HillSegmentPassable(*world.scenario.hill, from, to, unit.troop));
}

struct RouteLanes {
    uint32_t files{};
    float first{};
};

RouteLanes MeasureRouteLanes(const World &world, Vec3 prior, Pose knot, uint32_t files, float spacing,
                            float radius, const TerrainHill *mounted_hill) {
    const float wanted = float(files - 1) * spacing * .5f;
    if (wanted <= 0.f)
        return {1, 0.f};
    const auto side = Right(knot.yaw);
    const auto reach = [&](Vec3 axis) {
        float width = wanted;
        if (const auto &field = world.scenario.field_bounds) {
            const auto edge = [&](float start, float direction, float extent) {
                if (std::abs(direction) > .0001f)
                    width = std::min(width, std::max(0.f,
                        (std::copysign(std::max(0.f, extent - radius), direction) - start) / direction));
            };
            for (const auto point : {prior, knot.position}) {
                edge(point.x, axis.x, field->half_width_m);
                edge(point.y, axis.y, field->half_height_m);
            }
        }
        width *= UnitTerrainLimit(world, knot.position, knot.position + axis * width, radius);
        if (width <= 0.f || (!mounted_hill && (prior == knot.position || world.scenario.obstacles.empty())))
            return width;

        width *= UnitTerrainLimit(world, prior, prior + axis * width, radius);
        const auto clear_along = [&](float offset) {
            const auto lane = axis * offset;
            return UnitTerrainLimit(world, prior + lane, knot.position + lane, radius) >= 1.f &&
                (!mounted_hill ||
                 (HillSegmentPassable(*mounted_hill, prior, prior + lane, UnitTroop::Mounted) &&
                  HillSegmentPassable(*mounted_hill, knot.position, knot.position + lane, UnitTroop::Mounted) &&
                  HillSegmentPassable(*mounted_hill, prior + lane, knot.position + lane, UnitTroop::Mounted)));
        };
        if (clear_along(width))
            return width;
        // Sweep between knots as well. A thin wall and its gap can sit entirely
        // between the two endpoints of a route segment.
        float clear = 0.f;
        for (int i = 0; i < 8; ++i) {
            const float middle = (clear + width) * .5f;
            if (clear_along(middle))
                clear = middle;
            else
                width = middle;
        }
        return clear;
    };
    const float left = reach(side * -1.f);
    const float right = reach(side);
    const auto fit = std::min(files, 1u + uint32_t((left + right + .0001f) / spacing));
    const float half = float(fit - 1) * spacing * .5f;
    // Preserve the route's center when there is room, otherwise move the files
    // onto the available shoulder without widening the terrain sweep.
    const float offset = half - left <= right - half
        ? std::clamp(0.f, half - left, right - half) : (right - left) * .5f;
    return {fit, offset - half};
}

std::optional<Vec3> RoutGoal(const World &world, const UnitState &unit, Pose knot, const RouteLanes &lanes,
                            uint32_t source_file, uint32_t source_files, float spacing, float radius) {
    const auto side = Right(knot.yaw);
    const auto preferred = uint32_t(uint64_t(source_file) * lanes.files / source_files);
    const auto at = [&](uint32_t file) { return knot.position + side * (lanes.first + float(file) * spacing); };
    const auto assigned = at(preferred);
    if (RoutSegmentClear(world, unit, assigned, radius))
        return assigned;

    if (lanes.files > 1) {
        const float lateral = Dot(unit.pose.position - knot.position, side);
        const auto closest = uint32_t(std::round(std::clamp((lateral - lanes.first) / spacing,
                                                          0.f, float(lanes.files - 1))));
        const auto alternate = at(closest);
        if (closest != preferred && RoutSegmentClear(world, unit, alternate, radius))
            return alternate;
    }
    if (RoutSegmentClear(world, unit, knot.position, radius))
        return knot.position;
    return std::nullopt;
}

Vec3 TakeRoutStep(const World &world, const UnitState &unit, Vec3 wanted, float speed, float seconds,
                  float radius, const LocalMelee *contact, bool yield_rout = false) {
    const auto from = unit.pose.position;
    auto to = Along(from, wanted, speed * seconds);
    if (world.scenario.hill)
        to = from + (to - from) * HillUphillSpeedMultiplier(*world.scenario.hill, from, to, unit.troop, speed);
    to = from + (to - from) * TerrainSpeedMultiplier(from, to, world.scenario.obstacles, unit.troop, speed);
    to = from + (to - from) * UnitTerrainLimit(world, from, to, radius);
    return contact ? contact->Constrain(unit, to, 0.f, 0.f, yield_rout) : to;
}

struct Runner {
    UnitState *unit;
    Vec3 goal;
    float radius;
    float distance;
    uint32_t waypoint;
    bool yield_if_blocked;
};
} // namespace

std::vector<Pose> RoutWaypoints(Vec3 start, std::span<const Pose> path) {
    std::vector<Pose> route{{start, 0.f}};
    for (const auto &point : path) {
        const auto from = route.back().position;
        const auto delta = point.position - from;
        const float distance = Length(delta);
        if (distance < .001f)
            continue;
        // Keep regularly spaced entries even on direct segments, so outer files
        // can approach a gate before they can see the exit on the other side.
        const float yaw = std::atan2(delta.y, delta.x);
        const auto parts = uint32_t(std::ceil(distance / 2.f));
        for (uint32_t i = 1; i <= parts; ++i)
            route.push_back({from + delta * (float(i) / float(parts)), yaw});
    }
    if (route.size() > 1)
        route.front().yaw = route[1].yaw;
    return route;
}

void AdvanceIndividualRout(World &world, RegimentState &regiment, float seconds, const LocalMelee *contact) {
    if (regiment.route.empty() || regiment.units.empty())
        return;
    const auto count = uint32_t(regiment.route.size());
    const auto source_files = regiment.formation.columns;
    const auto files = std::min(source_files, uint32_t(regiment.units.size()));
    const auto start_side = Right(regiment.route.front().yaw);
    const auto &end = regiment.route.back();
    const auto end_forward = Forward(end.yaw);
    const float rally_approach = Footprint(regiment).depth_m * .5f + 2.f * regiment.formation.spacing_m;
    const float body_radius = regiment.formation.body_radius_m;
    const float spacing = std::max(2.f * body_radius + .08f, .8f * regiment.formation.spacing_m);
    const auto *mounted_hill = world.scenario.hill && std::ranges::any_of(regiment.units, [&](UnitId id) {
        return FindUnit(world, id)->troop == UnitTroop::Mounted;
    }) ? &*world.scenario.hill : nullptr;
    std::vector<RouteLanes> clear_lanes(count), lanes(count);
    const auto clearance_at = [&](uint32_t index) -> const RouteLanes & {
        auto &found = clear_lanes[index];
        if (!found.files) {
            const auto prior = regiment.route[index ? index - 1 : index].position;
            found = MeasureRouteLanes(world, prior, regiment.route[index], files, spacing, body_radius, mounted_hill);
        }
        return found;
    };
    const auto lanes_at = [&](uint32_t index) -> const RouteLanes & {
        auto &found = lanes[index];
        if (!found.files) {
            found = clearance_at(index);
            auto approaching = found.files;
            const auto &position = regiment.route[index].position;
            const float alignment = index + 1 < count
                ? Distance(position, regiment.route[index + 1].position) : 0.f;
            // Begin narrowing on the approach. Otherwise a wide file reaches the
            // lip of a wall with no straight segment left into the opening.
            for (auto ahead = index + 1; ahead < count && ahead <= index + 2; ++ahead) {
                const float distance = Distance(position, regiment.route[ahead].position);
                const auto fan = uint32_t(2.f * std::max(0.f, distance - alignment) / (1.25f * spacing));
                approaching = std::min(approaching, clearance_at(ahead).files + fan);
            }
            found.first += float(found.files - approaching) * spacing * .5f;
            found.files = approaching;
        }
        return found;
    };
    const auto rally_slots = regiment.rout_to_rally
        ? BuildFormationSlots(regiment.formation, end, uint32_t(regiment.slots.size()))
        : std::vector<Pose>{};
    std::vector<Runner> runners;
    runners.reserve(regiment.units.size());
    for (const auto id : regiment.units) {
        auto *unit = FindUnit(world, id);
        if (unit->control == ControlMode::PlayerControlled)
            continue;
        const auto from = unit->pose.position;
        const float radius = contact ? contact->BodyRadius(*unit) : regiment.formation.body_radius_m;
        auto &next = unit->rout_waypoint;
        const auto *rally = unit->slot_index < rally_slots.size() ? &rally_slots[unit->slot_index] : nullptr;
        if (rally && (next == count ||
            (Dot(end.position - from, end_forward) <= rally_approach &&
             RoutSegmentClear(world, *unit, rally->position, radius)))) {
            next = count;
            unit->slot = *rally;
            runners.push_back({unit, rally->position, radius, Distance(from, rally->position), count, true});
            continue;
        }
        if (next == count)
            continue;
        const auto until = std::min(next + RoutLookahead, count - 1);
        const auto first = next > RoutLookahead ? next - RoutLookahead : 0;
        const auto file = unit->slot_index % source_files;
        const auto source_file = Dot(Right(unit->slot.yaw), start_side) < 0.f
            ? source_files - 1 - file : file;
        std::optional<Vec3> goal;
        uint32_t destination_index = next;
        for (auto candidate = until + 1; candidate-- > first;)
            if (auto at = RoutGoal(world, *unit, regiment.route[candidate], lanes_at(candidate),
                                  source_file, source_files, spacing, radius)) {
                goal = at;
                destination_index = candidate;
                break;
            }
        if (!goal)
            continue;
        const auto &knot = regiment.route[destination_index];
        const auto offset = from - *goal;
        // A file can already be abreast of a waypoint while shoulder-to-shoulder
        // traffic blocks its exact lane point. Its lookahead must still advance.
        const bool abreast = destination_index >= next && destination_index + 1 < count &&
            Dot(offset, Forward(knot.yaw)) >= -WaypointTolerance &&
            std::abs(Dot(offset, Right(knot.yaw))) <= spacing;
        if (Distance(from, *goal) <= WaypointTolerance || abreast) {
            next = destination_index + 1;
            continue;
        }
        bool constrained = false;
        for (auto index = std::min(next, destination_index); index <= std::max(next, destination_index); ++index)
            constrained |= lanes_at(index).files < files;
        runners.push_back({unit, *goal, radius, Distance(from, *goal), destination_index, constrained});
    }
    // Advance those at the front first so behind them bodies can follow into
    // the space they have just cleared in the same simulation step.
    std::ranges::sort(runners, [](const auto &a, const auto &b) {
        if (a.waypoint != b.waypoint)
            return a.waypoint > b.waypoint;
        if (a.distance != b.distance)
            return a.distance < b.distance;
        return a.unit->id < b.unit->id;
    });
    for (const auto &runner : runners) {
        auto &unit = *runner.unit;
        const auto from = unit.pose.position;
        const float speed = std::min(unit.speed, regiment.speed) * (1.f - .35f * regiment.fatigue);
        if (unit.platform == BattlePlatform::Ballista || runner.distance < .001f || speed <= 0.f)
            continue;
        auto destination = TakeRoutStep(world, unit, runner.goal, speed, seconds, runner.radius, contact);
        if (Distance(from, destination) < .015f &&
            runner.distance > WaypointTolerance && unit.rout_waypoint < count) {
            const auto yaw = std::atan2(runner.goal.y - from.y, runner.goal.x - from.x);
            const auto forward = Forward(yaw);
            const float reach = std::min(runner.distance, speed * seconds);
            for (const float offset : {.85f, -.85f}) {
                const auto to = from + Forward(yaw + offset) * reach;
                const auto candidate = TakeRoutStep(world, unit, to, speed, seconds, runner.radius, contact);
                if (Dot(candidate - destination, forward) > .002f)
                    destination = candidate;
            }
        }
        // Yield a short step in a constriction or while taking a rally slot
        // after ordinary movement fails. Terrain, opponents, platforms and the
        // possessed officer still block the step.
        if (contact && runner.yield_if_blocked && Distance(from, destination) < .015f)
            destination = TakeRoutStep(world, unit, runner.goal, speed, seconds, runner.radius, contact, true);
        unit.pose.position = destination;
        const auto delta = destination - from;
        if (Length(delta) > .002f) {
            unit.pose.yaw = std::atan2(delta.y, delta.x);
            if (Distance(destination, runner.goal) + .002f < runner.distance)
                regiment.rout_progress_tick = world.tick + 1;
        }
        if (runner.waypoint < count && Distance(destination, runner.goal) <= WaypointTolerance)
            unit.rout_waypoint = runner.waypoint + 1;
    }
    Vec3 center{};
    uint32_t living = 0;
    for (const auto id : regiment.units) {
        const auto &unit = *FindUnit(world, id);
        if (unit.control == ControlMode::PlayerControlled || (!regiment.rout_to_rally && unit.rout_waypoint == count))
            continue;
        center = center + unit.pose.position;
        ++living;
    }
    if (living) {
        const auto next = center * (1.f / float(living));
        const auto delta = next - regiment.pose.position;
        regiment.pose.position = next;
        if (Length(delta) > .002f)
            regiment.pose.yaw = std::atan2(delta.y, delta.x);
    } else {
        regiment.pose = regiment.route.back();
    }
}
} // namespace battle
