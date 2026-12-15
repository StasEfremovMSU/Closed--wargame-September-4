#include "Routing.h"
#include "FieldCombat.h"
#include "LocalMelee.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/Navigation.h"
#include "battle/command/Services.h"
#include <array>
#include <limits>

namespace battle {
namespace {
Vec3 FootprintGap(Pose own, FormationFootprint own_size, Pose enemy, FormationFootprint enemy_size) {
    own.position.z = enemy.position.z = 0.f;
    if (RectanglesOverlap(own, own_size, enemy, enemy_size))
        return {};
    const auto closest = [](Vec3 corner, Pose pose, FormationFootprint size) {
        const auto forward = Forward(pose.yaw), right = Right(pose.yaw);
        const auto delta = corner - pose.position;
        return pose.position +
            forward * std::clamp(Dot(delta, forward), -.5f * size.depth_m, .5f * size.depth_m) +
            right * std::clamp(Dot(delta, right), -.5f * size.width_m, .5f * size.width_m);
    };
    auto best = own.position - enemy.position;
    const auto test_corners = [&](Pose a, FormationFootprint a_size, Pose b, FormationFootprint b_size, float sign) {
        for (const float front : {-.5f, .5f})
            for (const float side : {-.5f, .5f}) {
                const auto point = a.position + Forward(a.yaw) * (front * a_size.depth_m) +
                                                Right(a.yaw) * (side * a_size.width_m);
                const auto direction = (point - closest(point, b, b_size)) * sign;
                if (Dot(direction, direction) < Dot(best, best))
                    best = direction;
            }
    };
    test_corners(own, own_size, enemy, enemy_size, 1.f);
    test_corners(enemy, enemy_size, own, own_size, -1.f);
    return best;
}
}

RetreatThreats::RetreatThreats(const World &world, const RegimentState &regiment, bool notice_distant)
    : origin(regiment.pose.position) {
    constexpr float CloseGap = 6.f;
    const float body = 2.f * regiment.formation.body_radius_m;
    // The center of a broken regiment steers loose files, which narrow independently at gates.
    const auto friendly = regiment.individual_routing ? FormationFootprint{body, body} : Footprint(regiment);
    const float friendly_radius = .5f * std::hypot(friendly.depth_m, friendly.width_m);
    float nearest_distance = RegimentSightRange;
    for (const auto &enemy : world.regiments) {
        if (enemy.team == regiment.team || enemy.units.empty() || enemy.panic)
            continue;
        auto delta = origin - enemy.pose.position;
        delta.z = 0.f;
        const float distance = Length(delta);
        const auto size = Footprint(enemy);
        if (distance <= CloseGap + friendly_radius + .5f * std::hypot(size.depth_m, size.width_m)) {
            const auto separation = FootprintGap(regiment.pose, friendly, enemy.pose, size);
            const float gap = Length(separation);
            if (gap <= CloseGap) {
                // Track the near files, so an attacker off the end of a long line pushes it
                // away from the contact rather than away from the attacker's center bearing.
                const auto away_from = gap > .001f ? separation : delta;
                const float clearance = Length(away_from);
                threats.push_back({origin - away_from, clearance, std::max(0.f, clearance - .015f), true});
                continue;
            }
        }
        if (!notice_distant || distance > RegimentSightRange ||
            (world.scenario.hill && !HillHasLineOfSight(*world.scenario.hill, origin, enemy.pose.position)) ||
            !command::HasLineOfSight(origin, enemy.pose.position, world.scenario.obstacles) ||
            SmokeObscures(world, origin, enemy.pose.position))
            continue;
        // A visible regiment only blocks routes passing close to it. Only the nearest
        // influences the preferred heading, so distant opponents cannot pin it in place.
        threats.push_back({enemy.pose.position, distance, CloseGap, false});
        if (!nearest_visible || distance < nearest_distance) {
            nearest_visible = enemy.pose.position;
            nearest_distance = distance;
        }
    }
}

bool RetreatThreats::Clears(Vec3 from, Vec3 to) const {
    auto travel = to - from;
    travel.z = 0.f;
    const float squared = Dot(travel, travel);
    if (squared <= .000001f)
        return true;
    return std::ranges::all_of(threats, [&](const auto &threat) {
        auto toward = threat.position - from;
        toward.z = 0.f;
        const float fraction = std::clamp(Dot(toward, travel) / squared, 0.f, 1.f);
        const auto gap = toward - travel * fraction;
        return Dot(gap, gap) >= threat.clearance * threat.clearance;
    });
}

bool RetreatThreats::Clears(Vec3 from, std::span<const Pose> route) const {
    if (Empty())
        return true;
    for (const auto &knot : route) {
        if (!Clears(from, knot.position))
            return false;
        from = knot.position;
    }
    return true;
}

Vec3 RetreatThreats::Away() const {
    Vec3 away{};
    bool immediate = false;
    for (const auto &threat : threats) {
        if (!threat.immediate)
            continue;
        immediate = true;
        auto delta = origin - threat.position;
        delta.z = 0.f;
        const float distance = std::max(1.f, threat.distance);
        away = away + delta * (1.f / (distance * distance));
    }
    if (!immediate && nearest_visible)
        away = origin - *nearest_visible;
    return away;
}

std::array<Vec3, 8> RetreatDirections(Vec3 preferred) {
    preferred.z = 0.f;
    const float length = Length(preferred);
    const auto front = length > .001f ? preferred * (1.f / length) : Vec3{1.f, 0.f, 0.f};
    const Vec3 side{-front.y, front.x, 0.f};
    constexpr float Diagonal = .70710678f;
    return {front, (front + side) * Diagonal, (front - side) * Diagonal, side, side * -1.f,
            (side - front) * Diagonal, (side + front) * -Diagonal, front * -1.f};
}

PathRequest IndividualRoutRequest(const World &world, const RegimentState &regiment, Vec3 destination,
                                  bool rallying, const RetreatThreats &threats) {
    const auto *lead = FindUnit(world, regiment.units.front());
    const float radius = regiment.formation.body_radius_m;
    Vec3 start = regiment.pose.position;
    if (UnitTerrainLimit(world, start, start, radius) < 1.f) {
        float nearest = std::numeric_limits<float>::infinity();
        for (const auto id : regiment.units) {
            const auto &unit = *FindUnit(world, id);
            if (unit.control == ControlMode::PlayerControlled)
                continue;
            const auto at = unit.pose.position;
            const float distance = Distance(at, regiment.pose.position);
            if (distance < nearest && UnitTerrainLimit(world, at, at, radius) >= 1.f) {
                start = at;
                nearest = distance;
            }
        }
    }
    const auto *hill = world.scenario.hill ? &*world.scenario.hill : nullptr;
    PathRequest request{.start = {start, 0.f}, .goal = destination,
                        .footprint = {2.f * radius, 2.f * radius}, .preserve_facing = true};
    request.segment_clear = [&world, hill, radius, troop = lead->troop, rallying, &threats](Pose from, Pose to) {
        return UnitTerrainLimit(world, from.position, to.position, radius) >= 1.f &&
            (!hill || HillSegmentPassable(*hill, from.position, to.position, troop)) &&
            (!rallying || threats.Clears(from.position, to.position));
    };
    return request;
}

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
    const auto detached = [&](const UnitState &unit) {
        return IsFortressAssaultTrooper(world, unit) || IsSiegeEquipmentCrew(world, unit.id);
    };
    bool detached_fortress_files = false;
    for (const auto id : regiment.units) {
        auto *unit = FindUnit(world, id);
        if (unit->control == ControlMode::PlayerControlled)
            continue;
        if (detached(*unit)) {
            detached_fortress_files = true;
            continue;
        }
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
        if (unit.control == ControlMode::PlayerControlled || detached(unit) ||
            (!regiment.rout_to_rally && unit.rout_waypoint == count))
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
    } else if (!detached_fortress_files) {
        regiment.pose = regiment.route.back();
    }
}
} // namespace battle
