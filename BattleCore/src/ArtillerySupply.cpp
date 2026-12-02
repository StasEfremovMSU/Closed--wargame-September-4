#include "ArtillerySupply.h"
#include "LocalMelee.h"
#include "battle/Formation.h"
#include "battle/Navigation.h"
#include <array>

namespace battle {
namespace {
constexpr float WagonSpeed = 2.45f;
constexpr float DeliveryDistance = 1.3f;

Vec3 ClampToField(const World &w, Vec3 point) {
    if (w.scenario.field_bounds) {
        const auto &bounds = *w.scenario.field_bounds;
        const float x = std::max(0.f, bounds.half_width_m - ArtillerySupplyRadius);
        const float y = std::max(0.f, bounds.half_height_m - ArtillerySupplyRadius);
        point.x = std::clamp(point.x, -x, x);
        point.y = std::clamp(point.y, -y, y);
    }
    return point;
}

bool WagonLaneClear(const World &w, Vec3 from, Vec3 to) {
    return UnitTerrainLimit(w, from, to, ArtillerySupplyRadius) >= 1.f &&
        (!w.scenario.hill || HillSegmentPassable(*w.scenario.hill, from, to, UnitTroop::Mounted));
}

bool HostileContact(const World &w, int32_t team, Vec3 point) {
    constexpr float Reach = 1.9f;
    for (const auto &unit : w.units) {
        const auto offset = point - unit.pose.position;
        if (Dot(offset, offset) > Reach * Reach || !unit.alive || unit.platform != BattlePlatform::None)
            continue;
        const auto *regiment = FindRegiment(w, unit.regiment);
        const auto unit_team = regiment ? regiment->team : unit.independent_team;
        if (unit_team != team && (!regiment || !regiment->panic) &&
            UnitTerrainLimit(w, unit.pose.position, point, .002f) >= 1.f)
            return true;
    }
    return false;
}

std::array<Vec3, 3> UnloadPoints(const World &w, const RegimentState &battery) {
    const auto footprint = Footprint(battery);
    const auto forward = Forward(battery.pose.yaw);
    const auto flank = Right(battery.pose.yaw) * (.5f * footprint.width_m + 2.6f);
    const auto rear = battery.pose.position - forward * (.5f * footprint.depth_m);
    return {ClampToField(w, rear - forward * 2.8f),
            ClampToField(w, rear + flank), ClampToField(w, rear - flank)};
}

bool HasGuns(const World &w, const RegimentState &battery, bool needs_supply = false) {
    return std::ranges::any_of(battery.units, [&](UnitId id) {
        const auto *gun = FindUnit(w, id);
        return gun && gun->alive && gun->platform == BattlePlatform::FieldGun &&
            gun->ammunition && (!needs_supply || gun->ammunition_remaining == 0);
    });
}

bool RouteSupply(const World &w, ArtillerySupply &cart, Vec3 destination, const NavigationService &nav) {
    cart.route.clear();
    cart.waypoint = 0;
    cart.destination = destination;
    if (WagonLaneClear(w, cart.pose.position, destination)) {
        cart.route.push_back(destination);
        return true;
    }
    const auto clear = [&](Pose from, Pose to) { return WagonLaneClear(w, from.position, to.position); };
    const auto route = nav.FindPath({.start = cart.pose, .goal = destination,
        .footprint = {2 * ArtillerySupplyRadius, 2 * ArtillerySupplyRadius}, .segment_clear = clear});
    if (route.status != Status::Ok)
        return false;
    auto from = cart.pose.position;
    for (const auto &waypoint : route.waypoints) {
        if (from != waypoint.position)
            cart.route.push_back(waypoint.position);
        from = waypoint.position;
    }
    return !cart.route.empty();
}

bool RouteToBattery(const World &w, ArtillerySupply &cart, const RegimentState &battery,
                    const NavigationService &nav, float min_distance = 0.f) {
    cart.replan_tick = w.tick + 20;
    for (const auto point : UnloadPoints(w, battery))
        if (Distance(cart.pose.position, point) >= min_distance && WagonLaneClear(w, point, point) &&
            RouteSupply(w, cart, point, nav))
            return true;
    cart.route.clear();
    cart.waypoint = 0;
    return false;
}

void Notice(World &w, const RegimentState &battery, std::string_view reason, EventId cause = {}) {
    auto &event = w.events.emplace_back(BattleEvent{{w.next_event_id++}, w.tick + 1, EventKind::DecisionTrace,
        {}, {}, battery.id, 0.f, std::string(reason)});
    event.cause = cause;
}

void Dispatch(World &w, RegimentState &battery, const NavigationService &nav) {
    const auto authored = std::ranges::lower_bound(w.scenario.regiments, battery.id, {}, &RegimentSpec::id);
    const auto starting = authored != w.scenario.regiments.end() && authored->id == battery.id
        ? authored->pose : battery.pose;
    const auto forward = Forward(starting.yaw);
    const auto sideways = Right(starting.yaw);
    for (const float side : {0.f, 7.f, -7.f, 14.f, -14.f}) {
        const auto start = ClampToField(w, starting.position - forward * 27.f + sideways * side);
        if (!WagonLaneClear(w, start, start) || HostileContact(w, battery.team, start))
            continue;
        ArtillerySupply cart;
        cart.pose = {start, starting.yaw};
        if (!RouteToBattery(w, cart, battery, nav, 6.f))
            continue;
        battery.artillery_supply = std::move(cart);
        Notice(w, battery, ArtillerySupplyDispatched);
        return;
    }
}
} // namespace

void AdvanceArtillerySupply(World &w, const NavigationService &nav) {
    for (auto &battery : w.regiments) {
        auto &supply = battery.artillery_supply;
        if (!supply || supply->status != ArtillerySupplyStatus::EnRoute) {
            if ((!supply || supply->status != ArtillerySupplyStatus::Destroyed) &&
                w.tick % 20 == battery.id.value % 20 && !battery.panic && HasGuns(w, battery, true))
                Dispatch(w, battery, nav);
            continue;
        }
        if (!HasGuns(w, battery)) {
            supply.reset();
            continue;
        }
        auto &cart = *supply;
        if (w.tick >= cart.replan_tick) {
            const auto points = UnloadPoints(w, battery);
            if (cart.waypoint >= cart.route.size() || std::ranges::none_of(points, [&](Vec3 point) {
                    return Distance(point, cart.destination) <= 1.2f && WagonLaneClear(w, point, point);
                }))
                RouteToBattery(w, cart, battery, nav);
            else
                cart.replan_tick = w.tick + 20;
        }
        if (cart.waypoint >= cart.route.size())
            continue;
        const auto from = cart.pose.position;
        const auto delta = cart.route[cart.waypoint] - from;
        const float distance = Length(delta);
        if (distance <= .04f) {
            ++cart.waypoint;
            continue;
        }
        constexpr float Dt = .05f;
        const float facing = std::atan2(delta.y, delta.x);
        const float turn = std::remainder(facing - cart.pose.yaw, 2.f * Pi);
        cart.pose.yaw += std::clamp(turn, -.16f, .16f);
        if (std::abs(turn) > .80f)
            continue;
        const auto endpoint = from + delta * (std::min(WagonSpeed * Dt, distance) / distance);
        const float terrain = TerrainSpeedMultiplier(from, endpoint, w.scenario.obstacles, UnitTroop::Mounted, WagonSpeed);
        const float hill = w.scenario.hill
            ? HillUphillSpeedMultiplier(*w.scenario.hill, from, endpoint, UnitTroop::Mounted, WagonSpeed) : 1.f;
        const auto next = from + (endpoint - from) * std::min(1.f, terrain * hill);
        if (WagonLaneClear(w, from, next))
            cart.pose.position = next;
        else
            cart.route.resize(cart.waypoint);
    }
}

void DestroyArtillerySupply(World &w, RegimentId id, EventId cause) {
    auto *battery = FindRegiment(w, id);
    if (!battery || !battery->artillery_supply || battery->artillery_supply->status != ArtillerySupplyStatus::EnRoute)
        return;
    auto &cart = *battery->artillery_supply;
    cart.status = ArtillerySupplyStatus::Destroyed;
    cart.route.clear();
    cart.waypoint = 0;
    w.smoke.push_back({cart.pose.position, 2.8f, w.tick + 55});
    Notice(w, *battery, ArtillerySupplyDestroyed, cause);
}

void CompleteArtillerySupply(World &w) {
    for (auto &battery : w.regiments) {
        if (!battery.artillery_supply || battery.artillery_supply->status != ArtillerySupplyStatus::EnRoute)
            continue;
        auto &cart = *battery.artillery_supply;
        if (HostileContact(w, battery.team, cart.pose.position)) {
            DestroyArtillerySupply(w, battery.id);
            continue;
        }
        if (battery.panic || !HasGuns(w, battery))
            continue;
        const auto points = UnloadPoints(w, battery);
        if (std::ranges::none_of(points, [&](Vec3 point) {
                return Distance(cart.pose.position, point) <= DeliveryDistance &&
                    WagonLaneClear(w, cart.pose.position, point);
            }))
            continue;
        for (const auto id : battery.units)
            if (auto *gun = FindUnit(w, id); gun && gun->alive && gun->platform == BattlePlatform::FieldGun)
                gun->ammunition_remaining = gun->ammunition;
        cart.status = ArtillerySupplyStatus::Delivered;
        cart.route.clear();
        cart.waypoint = 0;
        Notice(w, battery, ArtillerySupplyDelivered);
    }
}
} // namespace battle
