#include "PassageTraffic.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include "battle/Control.h"

namespace battle {
namespace {
float CrossXY(Vec3 first, Vec3 second) {
    return first.x * second.y - first.y * second.x;
}

float SegmentDistance(Vec3 point, Vec3 from, Vec3 to) {
    const auto along = to - from;
    const auto length_squared = Dot(along, along);
    if (length_squared == 0.f)
        return Distance(point, from);
    const auto fraction = std::clamp(Dot(point - from, along) / length_squared, 0.f, 1.f);
    return Distance(point, from + along * fraction);
}

Vec3 FirstStepBeyond(const FortressTransit &path, float radius) {
    const auto channel = path.exit - path.entry;
    return path.exit + channel * (PassageExitStep(radius) / Length(channel));
}
}

float PassageExitStep(float radius) {
    return 2.f * radius + .35f;
}

bool PassagePathsOverlap(Vec3 from, Vec3 to, float radius, Vec3 other_from, Vec3 other_to, float other_radius) {
    if (std::abs(from.z - other_from.z) > .25f)
        return false;
    const auto along = to - from;
    const auto other_along = other_to - other_from;
    const auto between = other_from - from;
    const auto determinant = CrossXY(along, other_along);
    if (std::abs(determinant) > .00001f) {
        const auto first = CrossXY(between, other_along) / determinant;
        const auto second = CrossXY(between, along) / determinant;
        if (first >= 0.f && first <= 1.f && second >= 0.f && second <= 1.f)
            return true;
    }
    const auto distance = std::min({SegmentDistance(from, other_from, other_to),
        SegmentDistance(to, other_from, other_to), SegmentDistance(other_from, from, to),
        SegmentDistance(other_to, from, to)});
    return distance < radius + other_radius + .02f;
}

bool UsesTacticalBreachLane(const World &world, const FortressTransit &path) {
    return world.scenario.rules.tactical_command && path.segment &&
        path.segment <= world.scenario.siege_segments.size() &&
        world.scenario.siege_segments[path.segment - 1].kind == SiegeSegmentKind::Wall;
}

bool BreachLanesOverlap(const FortressTransit &path, float radius, const FortressTransit &other, float other_radius) {
    return PassagePathsOverlap(path.entry, FirstStepBeyond(path, radius), radius,
                               other.entry, FirstStepBeyond(other, other_radius), other_radius);
}

const RegimentState *BreachLaneOwner(const World &world, const RegimentState &company, const FortressTransit &path) {
    const RegimentState *head = nullptr;
    for (const auto &other : world.regiments) {
        const auto &reserved = other.fortress_transit;
        if (other.id == company.id || other.team != company.team || other.units.empty() || !reserved ||
            (path.order && std::pair{reserved->order, other.id} >= std::pair{path.order, company.id}) ||
            !BreachLanesOverlap(path, company.formation.body_radius_m, *reserved, other.formation.body_radius_m))
            continue;
        if (!head || std::pair{reserved->order, other.id} < std::pair{head->fortress_transit->order, head->id})
            head = &other;
    }
    return head;
}

bool BreachLaneReserved(const World &world, const RegimentState &company, const FortressTransit &path) {
    return BreachLaneOwner(world, company, path) != nullptr;
}

bool BreachTransitUnderway(const World &world, const RegimentState &company, const FortressTransit &path) {
    const auto channel = path.exit - path.entry;
    const auto length = Length(channel);
    if (length <= 0.f)
        return false;
    const auto axis = channel * (1.f / length);
    const auto radius = company.formation.body_radius_m;
    const auto lateral = Vec3{-axis.y, axis.x, 0.f};
    return std::ranges::any_of(company.units, [&](UnitId id) {
        const auto *unit = FindUnit(world, id);
        if (!unit || !unit->alive || unit->control == ControlMode::PlayerControlled)
            return false;
        const auto from = unit->pose.position - path.entry;
        const auto along = Dot(from, axis);
        return std::abs(from.z) < .25f && along > -radius && along < length + PassageExitStep(radius) &&
            std::abs(Dot(from, lateral)) < 2.f * radius;
    });
}

bool BreachTransitStalled(const World &world, const FortressTransit &path) {
    return world.tick - std::min(world.tick, path.progress_tick) >= 200;
}

bool DeckLandingReserved(const World &world, const UnitState &unit, Vec3 from, Vec3 landing, float radius) {
    return std::ranges::any_of(world.fortress_climbs, [&](const FortressClimb &claim) {
        const auto *traveller = FindUnit(world, claim.unit);
        if (!claim.landing || !traveller || !traveller->alive || traveller->id == unit.id ||
            UnitTeam(world, *traveller) != UnitTeam(world, unit))
            return false;
        const auto *owner = FindRegiment(world, traveller->regiment);
        const auto body = owner ? owner->formation.body_radius_m : .25f;
        const auto approach = Vec3{traveller->pose.position.x, traveller->pose.position.y, claim.landing->z};
        const auto offset = approach - *claim.landing;
        const auto gap = Length(offset);
        const auto begin = gap > PassageExitStep(body)
            ? *claim.landing + offset * (PassageExitStep(body) / gap) : approach;
        return PassagePathsOverlap(from, landing, radius, begin, *claim.landing, body);
    });
}

} // namespace battle
