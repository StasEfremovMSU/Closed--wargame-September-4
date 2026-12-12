#include "battle/MarchMission.h"
#include "battle/Formation.h"
#include "battle/Navigation.h"
#include "HistoricalTerrainProfiles.h"
#include <limits>
#include <utility>

namespace battle {
namespace {
constexpr int32_t PlayerTeam = 0;
constexpr float StagingX = -17.f;
constexpr float SightingDistance = 28.f;
constexpr float EncounterDistance = 12.f;
constexpr double FrameSeconds = .05;
constexpr double FrameTolerance = 1e-8;

float DeploymentDuration(const MarchRegiment &regiment) {
    const float files = static_cast<float>(std::min(regiment.formation.columns, 12u));
    const float mounted = regiment.troop == UnitTroop::Mounted ? .45f : 0.f;
    return .65f + .15f * files + mounted;
}

float HalfFrontage(const MarchRegiment &regiment, bool regiment_tactics) {
    if (!regiment_tactics)
        return 0.f;
    const auto formation = regiment.fixed_frontage || regiment.posture == MarchPosture::BattleLine
                               ? regiment.formation
                               : TravelColumnFormation(regiment.formation);
    if (formation.shape == FormationShape::Avalanche)
        return .5f * Footprint(formation, std::max(1u, regiment.figure_count)).width_m;
    return static_cast<float>(formation.columns - 1) * formation.spacing_m * .5f +
           formation.body_radius_m;
}

struct CrossingStrip {
    float half_width;
    std::span<const MarchCrossing> crossings;
    bool blocks_projectiles{};
};

constexpr CrossingStrip River{MarchRiverHalfWidth, MarchCrossings};
constexpr std::array<MarchCrossing, 3> WallOpenings{{{-24, 5, false}, {0, 5, false}, {24, 5, false}}};
constexpr std::array<MarchCrossing, 1> StirlingOpening{{{0, 4, false}}};
constexpr CrossingStrip StoneWalls{.75f, WallOpenings, true};
constexpr CrossingStrip Stirling{MarchRiverHalfWidth, StirlingOpening};
constexpr std::array<MarchCrossing, 1> SinenaOpening{{{0.f, SinenaBridgeHalfWidth, false}}};
constexpr CrossingStrip Sinena{SinenaBridgeHalfLength, SinenaOpening};
constexpr std::array<MarchCrossing, 3> NagashinoOpenings{{{-65.f, 17.f, true},
                                                         {  0.f, 19.f, true},
                                                         { 65.f, 17.f, true}}};
constexpr CrossingStrip NagashinoStream{MarchRiverHalfWidth, NagashinoOpenings};
constexpr std::array<MarchCrossing, 3> BattlefieldFords{{{-70.f, 23.f, true},
                                                         {  0.f, 25.f, true},
                                                         { 70.f, 23.f, true}}};
constexpr CrossingStrip BattlefieldStream{MarchRiverHalfWidth, BattlefieldFords};

constexpr std::array<MarchCrossing, 3> GranicusFords{{{-78.f, 18.f, true},
                                                       {  0.f, 25.f, true},
                                                       { 78.f, 16.f, true}}};
constexpr CrossingStrip GranicusRiver{MarchRiverHalfWidth, GranicusFords};

const CrossingStrip *StripFor(MarchTerrain terrain) {
    if (terrain == MarchTerrain::Granicus)
        return &GranicusRiver;
    if (historical::ReliefFor(terrain))
        return nullptr;
    switch (terrain) {
    case MarchTerrain::OpenField:
    case MarchTerrain::Cannae:
    case MarchTerrain::Peipus:
    case MarchTerrain::Hill:
    case MarchTerrain::Waterloo:
    case MarchTerrain::Sekigahara:
    case MarchTerrain::Agincourt:
    case MarchTerrain::Pavia:
    case MarchTerrain::Poltava:
    case MarchTerrain::Gaugamela:
    case MarchTerrain::Zama:
    case MarchTerrain::Grunwald:
    case MarchTerrain::Crecy:
    case MarchTerrain::Breitenfeld:
    case MarchTerrain::Lutzen:
    case MarchTerrain::Narva:
    case MarchTerrain::Austerlitz:
    case MarchTerrain::Borodino:
    case MarchTerrain::AntiqueFortress:
    case MarchTerrain::Palaepaphos:
    case MarchTerrain::EasternDaykan:
    case MarchTerrain::ThirdOutpost:
        return nullptr;
    case MarchTerrain::StoneWalls:
        return &StoneWalls;
    case MarchTerrain::River:
        return &River;
    case MarchTerrain::StirlingBridge:
        return &Stirling;
    case MarchTerrain::SinenaBridge:
        return &Sinena;
    case MarchTerrain::Nagashino:
        return &NagashinoStream;
    case MarchTerrain::Kalka:
    case MarchTerrain::Dorylaeum:
    case MarchTerrain::Lesnaya:
    case MarchTerrain::Kawanakajima:
        return &BattlefieldStream;
    default:
        return &River;
    }
}

bool WithinCrossing(const MarchCrossing &crossing, float y, float half_frontage) {
    return std::abs(y - crossing.y) + half_frontage < crossing.half_width;
}

bool ValidField(MarchField field) {
    return field.width_m > 0 && field.height_m > 0;
}

bool Walkable(Vec3 p, const CrossingStrip *strip, MarchField field, float half_frontage = 0.f) {
    return ValidField(field) && Finite(p) &&
           std::abs(p.x) <= field.HalfWidth() && std::abs(p.y) <= field.HalfHeight() &&
           (!strip || std::abs(p.x) > strip->half_width ||
            std::ranges::any_of(strip->crossings, [&](const auto &crossing) {
                return WithinCrossing(crossing, p.y, half_frontage);
            }));
}

FormationFootprint MarchFootprint(const MarchRegiment &regiment, bool regiment_tactics) {
    if (!regiment_tactics)
        return {.02f, .02f};
    const auto f = regiment.ActiveFormation();
    const uint32_t columns = std::max(1u, f.columns);
    const uint32_t figures = std::max(1u, regiment.figure_count);
    if (f.shape == FormationShape::Avalanche)
        return Footprint(f, figures);
    const uint32_t rows = 1 + (figures - 1) / columns;
    const float padding = 2.f * f.body_radius_m;
    return {(std::min(columns, figures) - 1) * f.spacing_m + padding,
            (rows - 1) * f.spacing_m + padding};
}

bool ClearSegment(Vec3 a, Vec3 b, const CrossingStrip *strip, float half_frontage = 0.f) {
    if (!strip || std::min(a.x, b.x) > strip->half_width ||
        std::max(a.x, b.x) < -strip->half_width)
        return true;

    // Both endpoints of the line clipped to the obstacle strip must lie in one opening.
    if (a.x > b.x)
        std::swap(a, b);
    float entry_y = a.y, exit_y = b.y;
    if (a.x < -strip->half_width)
        entry_y = std::lerp(a.y, b.y, (-strip->half_width - a.x) / (b.x - a.x));
    if (b.x > strip->half_width)
        exit_y = std::lerp(a.y, b.y, (strip->half_width - a.x) / (b.x - a.x));
    return std::ranges::any_of(strip->crossings, [&](const auto &crossing) {
        return WithinCrossing(crossing, entry_y, half_frontage) &&
               WithinCrossing(crossing, exit_y, half_frontage);
    });
}

Pose Facing(Vec3 from, Vec3 to) {
    return {to, std::atan2(to.y - from.y, to.x - from.x)};
}

std::optional<std::vector<Pose>> PlanRoute(Vec3 start, Vec3 goal,
                                           const CrossingStrip *strip, MarchField field, float half_frontage) {
    if (!Walkable(start, strip, field, half_frontage) || !Walkable(goal, strip, field, half_frontage))
        return std::nullopt;
    if (start == goal)
        return std::vector<Pose>{};
    if (ClearSegment(start, goal, strip, half_frontage))
        return std::vector<Pose>{Facing(start, goal)};

    // Connect both sides of every opening. The same openings define tactical collision.
    constexpr std::size_t start_node = 0, goal_node = 1;
    constexpr std::size_t max_nodes = 2 + 2 * MarchCrossings.size();
    std::size_t node_count = 2;
    const float bank_x = std::min(strip->half_width + 2.f, field.HalfWidth());
    std::array<Vec3, max_nodes> positions{start, goal};
    for (const auto &crossing : strip->crossings) {
        const float y = std::clamp(crossing.y, -field.HalfHeight(), field.HalfHeight());
        if (!WithinCrossing(crossing, y, half_frontage))
            continue;
        positions[node_count++] = {-bank_x, y, 0};
        positions[node_count++] = {bank_x, y, 0};
    }

    std::array<float, max_nodes> costs;
    costs.fill(std::numeric_limits<float>::infinity());
    costs[start_node] = 0;
    std::array<std::size_t, max_nodes> predecessors{};
    std::array<bool, max_nodes> visited{};
    while (true) {
        std::size_t current = node_count;
        float best_cost = std::numeric_limits<float>::infinity();
        for (std::size_t i = 0; i < node_count; ++i) {
            if (!visited[i] && costs[i] < best_cost) {
                current = i;
                best_cost = costs[i];
            }
        }
        if (current == node_count)
            return std::nullopt;
        if (current == goal_node)
            break;

        visited[current] = true;
        for (std::size_t i = 0; i < node_count; ++i) {
            if (visited[i] || !ClearSegment(positions[current], positions[i], strip, half_frontage))
                continue;
            const float cost = best_cost + Distance(positions[current], positions[i]);
            if (cost < costs[i]) {
                costs[i] = cost;
                predecessors[i] = current;
            }
        }
    }

    std::vector<Pose> route;
    for (auto node = goal_node; node != start_node; node = predecessors[node]) {
        const auto &from = positions[predecessors[node]];
        if (from != positions[node])
            route.push_back(Facing(from, positions[node]));
    }
    std::ranges::reverse(route);
    return route;
}

std::optional<std::vector<Pose>> RouteFor(const MarchRegiment &regiment, Vec3 goal,
                                          MarchTerrain terrain, MarchField field,
                                          bool regiment_tactics, std::optional<float> facing = {},
                                          std::span<const FormationBlock> occupied = {}) {
    if (!Finite(goal))
        return std::nullopt;
    goal.z = 0;
    const auto hill = MarchHill(terrain, field);
    if (MarchUsesDetailedTerrain(terrain)) {
        if (!ValidField(field)) return std::nullopt;
        const auto size = MarchFootprint(regiment, regiment_tactics);
        const float cell = std::max(2.f, std::max(field.width_m, field.height_m) / 256.f);
        const GridNavigationService grid(MarchObstacles(terrain, field), cell,
            uint32_t(std::ceil(field.width_m / cell)) + 1,
            uint32_t(std::ceil(field.height_m / cell)) + 1, {-field.HalfWidth(), -field.HalfHeight(), 0});
        PathRequest request{regiment.pose, goal, size, facing, occupied};
        request.segment_clear = [&](Pose a, Pose b) {
            const auto bounds = TerrainFieldInset({field.HalfWidth(), field.HalfHeight()}, b.yaw,
                                                   .5f * size.depth_m, .5f * size.width_m);
            return std::abs(b.position.x) <= bounds.x && std::abs(b.position.y) <= bounds.y &&
                   (!hill || HillSegmentPassable(*hill, a.position, b.position, regiment.troop));
        };
        auto path = grid.FindPath(request);
        return path.status == Status::Ok ? std::optional{std::move(path.waypoints)} : std::nullopt;
    }
    if (hill && !HillSegmentPassable(*hill, regiment.pose.position, goal, regiment.troop)) {
        if (!HillSegmentPassable(*hill, goal, goal, regiment.troop))
            return std::nullopt;
        const float cell = std::max(1.f, std::max(field.width_m, field.height_m) / 400.f);
        const GridNavigationService grid({}, cell, uint32_t(std::ceil(field.width_m / cell)) + 1,
            uint32_t(std::ceil(field.height_m / cell)) + 1, {-field.HalfWidth(), -field.HalfHeight(), 0});
        const float diameter = std::max(.01f, 2.f * regiment.formation.body_radius_m);
        PathRequest request{regiment.pose, goal, {diameter, diameter}};
        request.preserve_facing = true;
        request.segment_clear = [&](Pose a, Pose b) {
            return Walkable(b.position, nullptr, field) && HillSegmentPassable(*hill, a.position, b.position, regiment.troop);
        };
        auto path = grid.FindPath(request);
        if (path.status != Status::Ok) return std::nullopt;
        auto previous = regiment.pose.position;
        for (auto &point : path.waypoints) {
            point = Facing(previous, point.position);
            previous = point.position;
        }
        return path.waypoints;
    }
    return PlanRoute(regiment.pose.position, goal, StripFor(terrain), field,
                     HalfFrontage(regiment, regiment_tactics));
}

bool AssignRoute(MarchRegiment &regiment, Vec3 goal, MarchTerrain terrain,
                 MarchField field, bool regiment_tactics) {
    auto route = RouteFor(regiment, goal, terrain, field, regiment_tactics);
    if (!route)
        return false;
    goal.z = 0;
    regiment.waypoint = goal;
    regiment.route = std::move(*route);
    regiment.next_waypoint = 0;
    return true;
}

Vec3 DefaultWaypoint(const MarchRegiment &regiment, const CrossingStrip *strip, MarchField field) {
    const float x = std::max(StagingX, -field.HalfWidth());
    const float y = regiment.pose.position.y;
    if (regiment.team == PlayerTeam || !strip)
        return {x, y, 0};
    const auto nearest = std::ranges::min_element(
        strip->crossings, {}, [&](const auto &crossing) { return std::abs(y - crossing.y); });
    return {x, std::clamp(nearest->y, -field.HalfHeight(), field.HalfHeight()), 0};
}

void Advance(MarchRegiment &regiment, bool regiment_tactics, const std::optional<TerrainHill> &hill,
             std::span<const Obstacle> terrain) {
    constexpr float seconds = static_cast<float>(FrameSeconds);
    if (regiment.deployment_seconds > 0.f) {
        const float remaining = regiment.deployment_seconds - seconds;
        regiment.deployment_seconds = remaining > 1e-6f ? remaining : 0.f;
        return;
    }
    const bool column = regiment.posture == MarchPosture::TravelColumn;
    const bool mounted = regiment.troop == UnitTroop::Mounted;
    float speed = regiment.team == PlayerTeam ? 7.f : 8.f;
    if (regiment_tactics) {
        speed = column ? 7.f : 5.f;
        if (mounted)
            speed += column ? 2.f : 1.f;
        speed *= 1.f - .25f * regiment.fatigue;
    }
    const float distance_budget = speed * seconds;
    float budget = distance_budget;
    float travelled = 0.f;
    while (budget > 0 && regiment.next_waypoint < regiment.route.size()) {
        const Pose target = regiment.route[regiment.next_waypoint];
        const Vec3 remaining = target.position - regiment.pose.position;
        const float distance = Length(remaining);
        const Vec3 estimated = distance > 0.f ? regiment.pose.position +
            remaining * (std::min(distance, budget) / distance) : target.position;
        const float terrain_speed = TerrainSpeedMultiplier(regiment.pose.position, estimated, terrain,
                                                            regiment.troop, speed);
        const float multiplier = hill ? terrain_speed *
            HillUphillSpeedMultiplier(*hill, regiment.pose.position, estimated, regiment.troop, speed) : terrain_speed;
        if (multiplier <= 0.f) break;
        const float advance = budget * multiplier;
        if (distance > advance) {
            regiment.pose = {regiment.pose.position + remaining * (advance / distance), target.yaw};
            travelled += advance;
            budget = 0.f;
            break;
        }
        regiment.pose = target;
        budget -= distance / multiplier;
        travelled += distance;
        ++regiment.next_waypoint;
    }
    if (regiment_tactics) {
        const float march_effort = column ? .008f : .0035f;
        regiment.fatigue = std::min(1.f, regiment.fatigue + travelled * march_effort);
    }
}

float MarchClearance(const MarchRegiment &regiment, bool regiment_tactics) {
    return regiment_tactics ? regiment.formation.body_radius_m : 0.f;
}

bool OccupiesCrossing(const MarchRegiment &regiment, const Obstacle &crossing, bool regiment_tactics) {
    const float radius = MarchClearance(regiment, regiment_tactics);
    return TerrainAreaOverlaps(crossing, {regiment.pose.position, 0.f}, radius, radius);
}

void SpaceApproachingRegiments(std::span<const MarchRegiment> previous, std::span<MarchRegiment> next,
                                const Obstacle &crossing) {
    // Distances refer to the march view's abstract regiment markers.
    constexpr float QueueGap = 3.f;
    for (const float side : {-1.f, 1.f}) {
        const float edge = side < 0.f ? crossing.min_x : crossing.max_x;
        const auto distance = [&](const MarchRegiment &regiment) {
            return side * (regiment.pose.position.x - edge);
        };
        std::vector<std::size_t> approach;
        for (std::size_t index = 0; index < previous.size(); ++index) {
            const auto &regiment = previous[index];
            if (regiment.crossing_order) continue; // Staff orders govern the order of approach.
            const float bank_distance = distance(regiment);
            const float y = regiment.pose.position.y;
            if (regiment.waypoint && side * (regiment.waypoint->x - edge) < 0.f &&
                bank_distance >= 0.f && y > crossing.min_y && y < crossing.max_y)
                approach.push_back(index);
        }
        std::ranges::sort(approach, [&](std::size_t a, std::size_t b) {
            const float first = distance(previous[a]), second = distance(previous[b]);
            return first != second ? first < second : previous[a].id < previous[b].id;
        });
        for (std::size_t index = 1; index < approach.size(); ++index) {
            const auto leader = approach[index - 1], follower = approach[index];
            if (distance(next[follower]) < distance(previous[follower]) &&
                distance(next[follower]) - distance(next[leader]) < QueueGap)
                next[follower] = previous[follower];
        }
    }
}

void AdmitCrossing(std::span<const MarchRegiment> previous, std::span<MarchRegiment> next,
                   const Obstacle &crossing, bool regiment_tactics) {
    // Reserve the span for the regiment already using it. Break simultaneous arrivals by
    // distance to the portal, then stable regiment ID, independent of input order.
    const auto bank_distance = [&](const MarchRegiment &regiment) {
        const float x = regiment.pose.position.x;
        return std::abs(x - std::clamp(x, crossing.min_x, crossing.max_x));
    };
    std::optional<std::size_t> admitted;
    for (std::size_t index = 0; index < previous.size(); ++index) {
        if (OccupiesCrossing(previous[index], crossing, regiment_tactics)) {
            admitted = index;
            break;
        }
        if (!OccupiesCrossing(next[index], crossing, regiment_tactics))
            continue;
        if (!admitted || bank_distance(previous[index]) < bank_distance(previous[*admitted]) ||
            (bank_distance(previous[index]) == bank_distance(previous[*admitted]) &&
             previous[index].id < previous[*admitted].id))
            admitted = index;
    }
    if (!admitted)
        return;
    for (std::size_t index = 0; index < previous.size(); ++index) {
        if (index != *admitted && !OccupiesCrossing(previous[index], crossing, regiment_tactics) &&
            OccupiesCrossing(next[index], crossing, regiment_tactics))
            next[index] = previous[index];
    }
}
} // namespace

FormationSpec TravelColumnFormation(FormationSpec battle_line) {
    battle_line.columns = std::max(1u, battle_line.columns / 2 + battle_line.columns % 2);
    battle_line.shape = FormationShape::Rectangle;
    battle_line.slot_stagger = 0.f;
    const float compact_spacing = std::max(2.f * battle_line.body_radius_m,
                                           .8f * battle_line.spacing_m);
    battle_line.spacing_m = std::min(battle_line.spacing_m, compact_spacing);
    return battle_line;
}

FormationSpec MarchRegiment::ActiveFormation() const {
    return !fixed_frontage && (posture == MarchPosture::TravelColumn || deployment_seconds > 0.f)
               ? TravelColumnFormation(formation)
               : formation;
}

float MarchRegiment::DeploymentSeconds() const {
    if (fixed_frontage)
        return 0.f;
    return posture == MarchPosture::TravelColumn ? DeploymentDuration(*this) : deployment_seconds;
}

bool MarchStartWalkable(const MarchRegiment &regiment, MarchTerrain terrain, bool regiment_tactics, MarchField field) {
    const auto hill = MarchHill(terrain, field);
    if (!Finite(regiment.pose) || !ValidField(field) ||
        (hill && !HillSegmentPassable(*hill, regiment.pose.position, regiment.pose.position, regiment.troop)))
        return false;
    if (!MarchUsesDetailedTerrain(terrain))
        return Walkable(regiment.pose.position, StripFor(terrain), field, HalfFrontage(regiment, regiment_tactics));

    const auto size = MarchFootprint(regiment, regiment_tactics);
    const auto bounds = TerrainFieldInset({field.HalfWidth(), field.HalfHeight()}, regiment.pose.yaw,
                                          .5f * size.depth_m, .5f * size.width_m);
    if (std::abs(regiment.pose.position.x) > bounds.x || std::abs(regiment.pose.position.y) > bounds.y)
        return false;
    return std::ranges::none_of(MarchObstacles(terrain, field), [&](const auto &area) {
        return TerrainAreaOverlaps(area, regiment.pose, .5f * size.depth_m, .5f * size.width_m);
    });
}

bool MarchUsesDetailedTerrain(MarchTerrain terrain) {
    if (historical::ReliefFor(terrain))
        return true;
    switch (terrain) {
    case MarchTerrain::Waterloo:
    case MarchTerrain::Sekigahara:
    case MarchTerrain::Agincourt:
    case MarchTerrain::Pavia:
    case MarchTerrain::Poltava:
    case MarchTerrain::Nagashino:
    case MarchTerrain::Gaugamela:
    case MarchTerrain::Zama:
    case MarchTerrain::Kalka:
    case MarchTerrain::Dorylaeum:
    case MarchTerrain::Grunwald:
    case MarchTerrain::Crecy:
    case MarchTerrain::Breitenfeld:
    case MarchTerrain::Lutzen:
    case MarchTerrain::Kawanakajima:
    case MarchTerrain::Narva:
    case MarchTerrain::Lesnaya:
    case MarchTerrain::Austerlitz:
    case MarchTerrain::Borodino:
    case MarchTerrain::AntiqueFortress:
    case MarchTerrain::Palaepaphos:
    case MarchTerrain::EasternDaykan:
    case MarchTerrain::ThirdOutpost:
    case MarchTerrain::SinenaBridge:
        return true;
    default:
        return false;
    }
}

bool MarchHasWaterCrossings(MarchTerrain terrain) {
    const auto *strip = StripFor(terrain);
    return strip && !strip->blocks_projectiles;
}

std::span<const MarchCrossing> MarchCrossingsFor(MarchTerrain terrain) {
    const auto *strip = StripFor(terrain);
    return strip ? strip->crossings : std::span<const MarchCrossing>{};
}

std::optional<TerrainHill> MarchHill(MarchTerrain terrain, MarchField field) {
    if (!ValidField(field)) return std::nullopt;
    if (const auto relief = historical::ReliefFor(terrain)) {
        const auto &profile = *historical::FindProfile(*relief);
        float height = 0.f;
        for (const auto &lobe : profile.heights)
            height = std::max(height, std::abs(lobe.height_m));
        return height > 0.f
            ? std::optional{TerrainHill{field.HalfWidth(), field.HalfHeight(), height, .35f, *relief}}
            : std::nullopt;
    }
    switch (terrain) {
    case MarchTerrain::Hill:
        return TerrainHill{};
    case MarchTerrain::Waterloo:
        return TerrainHill{field.HalfWidth(), field.HalfHeight(), 9.f, .35f, TerrainRelief::Waterloo};
    case MarchTerrain::Sekigahara:
        return TerrainHill{field.HalfWidth(), field.HalfHeight(), 23.f, .35f, TerrainRelief::Sekigahara};
    case MarchTerrain::Zama:
        return TerrainHill{.37f * field.HalfWidth(), .90f * field.HalfHeight(), 2.4f, .26f};
    case MarchTerrain::Grunwald:
        return TerrainHill{.67f * field.HalfWidth(), .81f * field.HalfHeight(), 4.2f, .40f};
    case MarchTerrain::Lutzen:
        return TerrainHill{.44f * field.HalfWidth(), .33f * field.HalfHeight(), 5.5f, .47f};
    case MarchTerrain::Borodino:
        return TerrainHill{.59f * field.HalfWidth(), .47f * field.HalfHeight(), 7.f, .43f};
    case MarchTerrain::EasternDaykan:
        return TerrainHill{field.HalfWidth(), field.HalfHeight(), 74.3f, .35f, TerrainRelief::CastleTown};
    default:
        return std::nullopt;
    }
}

namespace {
float MedievalFortressScale(MarchField field, MarchTerrain terrain) {
    const bool daykan = terrain == MarchTerrain::EasternDaykan;
    return std::clamp(std::min(field.width_m / (daykan ? 360.f : 215.f),
                               field.height_m / (daykan ? 260.f : 150.f)), 0.f, 1.f);
}
}

MarchFortress MarchFortressLayout(MarchField field, MarchTerrain terrain) {
    const bool marcello = terrain == MarchTerrain::Palaepaphos;
    const bool daykan = terrain == MarchTerrain::EasternDaykan;
    const bool medieval = daykan || terrain == MarchTerrain::ThirdOutpost;
    const float half_x = medieval ? (daykan ? 17.5f : 32.5f) * MedievalFortressScale(field, terrain)
        : std::clamp(.42f * field.HalfWidth(), 0.f, marcello ? 18.f : 25.f);
    const float half_y = medieval ? (daykan ? 22.5f : 27.5f) * MedievalFortressScale(field, terrain)
        : std::clamp(.56f * field.HalfHeight(), 0.f, marcello ? 26.f : 20.f);
    // Keep the outside bastions and the route around them on smaller boards.
    const float scale = medieval ? MedievalFortressScale(field, terrain)
        : std::clamp(std::min(field.HalfWidth() / 40.f, field.HalfHeight() / (marcello ? 25.f : 10.f)), 0.f, 1.f);
    const float center_x = medieval ? (daykan ? 12.5f : 37.5f) * scale : .44f * field.HalfWidth();
    const float center_y = daykan ? -22.5f * scale : 0.f;
    MarchFortress fort{{center_x, center_y, 0.f}, half_x, half_y, .8f * scale, (daykan ? 7.2f : 4.8f) * scale};
    fort.terraced_keep = terrain == MarchTerrain::ThirdOutpost;
    if (daykan) {
        fort.castle_town = true;
        fort.gate_y_offset = 2.5f * scale;
    }
    if (marcello) {
        fort.gate_y_offset = 7.f * scale;
        // Stage the second ladder on the northern infantry's approach, clear of the gate road.
        const float west = fort.center.x - fort.half_width;
        const float offset = std::min(43.f, .65f * field.HalfWidth());
        fort.additional_attack_ladder = {west - offset, fort.center.y + .92f * half_y, fort.center.z};
        fort.extra_attack_ladders = {
            {west - .91f * offset, fort.center.y - .77f * half_y, fort.center.z},
            {west + 4.f * scale, fort.center.y - std::min(16.f * scale, .55f * (field.HalfHeight() - half_y)) - half_y,
             fort.center.z},
        };
    }
    constexpr std::array<Vec3, 4> outward{{{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}}};
    for (std::size_t i = 0; i < outward.size(); ++i) {
        auto wall = fort.center + outward[i] * (i < 2 ? half_x : half_y);
        // The west ladder reaches the first intact wall module south of the gatehouse.
        if (i == 0)
            wall.y -= std::min(5.f * scale, .5f * half_y);
        fort.ladder_feet[i] = wall - outward[i] * (2.45f * scale);
        fort.ladder_tops[i] = wall + Vec3{0.f, 0.f, fort.walk_height};
    }
    return fort;
}

float MarchFortressTowerHalfWidth(const MarchFortress &fort) {
    return (fort.castle_town ? 3.f : 2.5f) * (fort.wall_half_thickness / .8f);
}

float MarchFortressTowerWalkHeight(const MarchFortress &fort) {
    if (fort.castle_town)
        return 10.84f * (fort.walk_height / 7.2f);
    return 7.58f * (fort.walk_height / 4.8f);
}
float MarchRoundTowerGalleryRadius(const MarchFortress &fort) {
    // Inside the stone piers, with room for a soldier's shoulders.
    return 2.03f * (fort.wall_half_thickness / .8f);
}
float MarchFortressGateWalkHeight(const MarchFortress &fort) {
    if (fort.castle_town)
        return 7.75f * (fort.walk_height / 7.2f);
    return (MarchPalaepaphosCourt(fort) ? 7.36f : 7.75f) * (fort.walk_height / 4.8f);
}

std::array<Vec3, 4> MarchFortressTowers(const MarchFortress &fort) {
    const float x = fort.half_width;
    const float y = fort.half_height;
    return {fort.center + Vec3{-x, -y, 0}, fort.center + Vec3{-x, y, 0},
            fort.center + Vec3{x, -y, 0}, fort.center + Vec3{x, y, 0}};
}

namespace {
// DaykanScenery's outer ring after the streamed level has been rotated onto the battle axes.
constexpr std::array<Vec3, 6> DaykanCurtain{{{-50, -65}, {-50, 65}, {-5, 65}, {-5, 15}, {55, 15}, {55, -65}}};
constexpr std::array<Vec3, 2> DaykanGates{{{-50, -20}, {-30, 65}}};
constexpr std::array<Vec3, 10> DaykanSquareTowers{{{-50, -45}, {-50, 5}, {-50, 40}, {-5, 40}, {20, 15},
                                                {55, -10}, {55, -40}, {30, -65}, {0, -65}, {-30, -65}}};
}

bool InDaykanOuterCurtain(const MarchFortress &fort, Vec3 point, float clearance) {
    const float scale = fort.wall_half_thickness / .8f;
    return fort.castle_town && point.x >= -50.f * scale + clearance && point.x <= 55.f * scale - clearance &&
        point.y >= -65.f * scale + clearance && point.y <= 65.f * scale - clearance &&
        (point.x <= -5.f * scale - clearance || point.y <= 15.f * scale - clearance);
}

std::vector<Vec3> MarchFortressRallyFlags(const MarchFortress &fort) {
    if (!fort.castle_town)
        return {fort.center};
    const float scale = fort.wall_half_thickness / .8f;
    // Daykan's keep occupies the geometric centre of the inner enclosure.
    // The flags stand on the open inner parade ground and the outer west road.
    return {fort.center + Vec3{8.5f * scale, 9.5f * scale, 0.f},
            {-29.f * scale, -20.f * scale, fort.center.z}};
}

std::span<const MarchFortressDeck> MarchAuxiliaryFortressDecks(const MarchFortress &fort) {
    using Kind = MarchFortressDeckKind;
    static constexpr MarchFortressDeck keep[] = {
        // The lower terrace surrounds an upper tower at (52, 14.5).
        {Kind::Keep, {58.3f, 17.f, 7.58f}, {5.7f, 4.5f}, Pi},
        {Kind::Keep, {51.f, 19.8f, 7.58f}, {1.f, 1.7f}, -.5f * Pi},
        {Kind::Keep, {52.f, 14.5f, 15.16f}, {2.15f, 2.15f}, Pi},
    };
    if (!fort.castle_town)
        return fort.terraced_keep ? std::span<const MarchFortressDeck>(keep) : std::span<const MarchFortressDeck>{};

    static const auto outer = [] {
        std::vector<MarchFortressDeck> decks;
        for (size_t i = 0; i < DaykanCurtain.size(); ++i) {
            const auto corner = DaykanCurtain[i];
            const auto next = DaykanCurtain[(i + 1) % DaykanCurtain.size()];
            const auto previous = DaykanCurtain[(i + DaykanCurtain.size() - 1) % DaykanCurtain.size()];
            const auto direction = (next - corner) * (1.f / Distance(corner, next));
            const auto prior = (previous - corner) * (1.f / Distance(corner, previous));
            const Vec3 out{-direction.y, direction.x, 0.f};
            const float yaw = std::atan2(out.y, out.x);
            const Vec3 corner_out{-direction.y + prior.y, direction.x - prior.x, 0.f};
            decks.push_back({Kind::RoundTower, corner + Vec3{0.f, 0.f, 8.44f}, {2.03f, 2.03f},
                             std::atan2(corner_out.y, corner_out.x)});
            const auto deck_run = [](Vec3 along, float length, float half_width) {
                return Vec3{along.x != 0.f ? length : half_width, along.y != 0.f ? length : half_width, 0.f};
            };
            for (const auto socket : {direction, prior})
                decks.push_back({Kind::Passage, corner + socket * 1.25f + Vec3{0.f, 0.f, 4.8f},
                                 deck_run(socket, 1.25f, .58f), yaw});

            const int bays = int(Distance(corner, next) / 5.f);
            for (int bay = 1; bay < bays; ++bay) {
                const auto point = corner + direction * float(5 * bay);
                if (std::ranges::find(DaykanGates, point) != DaykanGates.end()) {
                    decks.push_back({Kind::Gatehouse, point + Vec3{0.f, 0.f, 7.75f},
                                     deck_run(direction, 2.05f, 2.5f), yaw});
                } else if (std::ranges::find(DaykanSquareTowers, point) != DaykanSquareTowers.end()) {
                    decks.push_back({Kind::Passage, point + Vec3{0.f, 0.f, 4.8f},
                                     deck_run(direction, 2.5f, .52f), yaw});
                    decks.push_back({Kind::SquareTower, point + Vec3{0.f, 0.f, 7.58f}, {2.38f, 2.38f}, yaw});
                } else {
                    decks.push_back({Kind::Rampart, point + Vec3{0.f, 0.f, 4.8f},
                                     deck_run(direction, 2.5f, .58f), yaw});
                }
            }
        }
        return decks;
    }();
    return outer;
}

std::array<Obstacle, 4> MarchFortressWalls(const MarchFortress &fort) {
    const float x = fort.center.x;
    const float y = fort.center.y;
    const float w = fort.half_width;
    const float h = fort.half_height;
    const float t = fort.wall_half_thickness;
    using F = TerrainFeature;
    return {{
        {x - w - t, y - h - t, x + w + t, y - h + t, false, F::Barrier},
        {x - w - t, y + h - t, x + w + t, y + h + t, false, F::Barrier},
        {x - w - t, y - h + t, x - w + t, y + h - t, false, F::Barrier},
        {x + w - t, y - h + t, x + w + t, y + h - t, false, F::Barrier}}};
}

Obstacle MarchFortressGatehouse(const MarchFortress &fort) {
    if (const auto court = MarchPalaepaphosCourt(fort)) {
        const auto a = court->Point(-4.4f, -8.05f), b = court->Point(-.6f, -2.52f);
        return {a.x, a.y, b.x, b.y, false, TerrainFeature::Barrier};
    }
    const float scale = fort.wall_half_thickness / .8f;
    const float center = fort.center.x - fort.half_width;
    const float y = fort.center.y + fort.gate_y_offset;
    return {center - 2.93f * scale, y - 2.5f * scale,
            center + 2.93f * scale, y + 2.5f * scale, false, TerrainFeature::Barrier};
}

std::array<Obstacle, 2> MarchFortressGatePiers(const MarchFortress &fort) {
    const auto gatehouse = MarchFortressGatehouse(fort);
    const float opening_half_width = (MarchPalaepaphosCourt(fort) ? 1.19f : 1.46f) * (fort.wall_half_thickness / .8f);
    auto south = gatehouse;
    auto north = gatehouse;
    const float y = fort.center.y + fort.gate_y_offset;
    south.max_y = y - opening_half_width;
    north.min_y = y + opening_half_width;
    return {south, north};
}

std::vector<SiegeSegmentSpec> MarchFortressSegments(const MarchFortress &fort) {
    std::vector<SiegeSegmentSpec> segments;
    const float module = fort.castle_town ? 5.f * (fort.wall_half_thickness / .8f) : 5.f;
    const auto append_run = [&](const Obstacle &wall, bool along_x, float first, float last, float nominal_length = 0.f) {
        const int count = std::max(1, int(std::round((nominal_length > 0.f ? nominal_length : last - first) / module)));
        for (int i = 0; i < count; ++i) {
            const float near = std::lerp(first, last, float(i) / count);
            const float far = std::lerp(first, last, float(i + 1) / count);
            auto section = wall;
            if (along_x) {
                section.min_x = near;
                section.max_x = far;
            } else {
                section.min_y = near;
                section.max_y = far;
            }
            segments.push_back({section, SiegeSegmentKind::Wall});
        }
    };
    const auto walls = MarchFortressWalls(fort);
    // The town uses 5 m wall modules and 6 m towers, with half a metre of overlap.
    const float tower_half = fort.castle_town ? 2.5f * (fort.wall_half_thickness / .8f) : MarchFortressTowerHalfWidth(fort);
    const float half_x = fort.half_width - tower_half;
    const float half_y = fort.half_height - tower_half;
    const float x = fort.center.x, y = fort.center.y;
    append_run(walls[0], true, x - half_x, x + half_x);
    append_run(walls[1], true, x - half_x, x + half_x);
    const auto gatehouse = MarchFortressGatehouse(fort);
    const auto piers = MarchFortressGatePiers(fort);
    const auto court = MarchPalaepaphosCourt(fort);
    const float south = court ? court->Point(-7.5f, 0.f).y : gatehouse.min_y;
    const float north = court ? court->Point(7.5f, 0.f).y : gatehouse.max_y;
    // Keep distinct breachable bays and garrison posts on the adjoining curtains.
    const float old_half = tower_half;
    append_run(walls[2], false, y - half_y, south, half_y + fort.gate_y_offset - old_half);
    auto gate = gatehouse;
    gate.min_y = piers[0].max_y;
    gate.max_y = piers[1].min_y;
    const auto court_door = [&](float across, float along) {
        const auto min = court->Point(across - 1.25f, along - .20f);
        const auto max = court->Point(across + 1.25f, along + .20f);
        return Obstacle{min.x, min.y, max.x, max.y, false, TerrainFeature::Barrier};
    };
    if (court)
        gate = court_door(2.5f, 5.75f);
    segments.push_back({gate, SiegeSegmentKind::Gate});
    append_run(walls[2], false, north, y + half_y, half_y - fort.gate_y_offset - old_half);
    append_run(walls[3], false, y - half_y, y + half_y);
    if (court) {
        segments.push_back({court_door(-2.5f, -4.95f), SiegeSegmentKind::OuterGate});
    } else if (fort.castle_town) {
        // Match the openings between the jambs of the two authored gatehouses.
        const float scale = fort.wall_half_thickness / .8f;
        segments.push_back({{-50.35f * scale, -21.48f * scale, -49.65f * scale,
                             -18.52f * scale, false, TerrainFeature::Barrier}, SiegeSegmentKind::OuterGate});
        segments.push_back({{-31.48f * scale, 64.65f * scale, -28.52f * scale,
                             65.35f * scale, false, TerrainFeature::Barrier}, SiegeSegmentKind::OuterGate});
    }
    return segments;
}

std::optional<PalaepaphosCourt> MarchPalaepaphosCourt(const MarchFortress &fort) {
    if (fort.castle_town || fort.gate_y_offset <= 0.f)
        return {};
    const float scale = fort.wall_half_thickness / .8f;
    if (fort.gate_y_offset + 10.f * scale >= fort.half_height - MarchFortressTowerHalfWidth(fort))
        return {};
    return PalaepaphosCourt{{fort.center.x - fort.half_width,
        fort.center.y + fort.gate_y_offset + 2.5f * scale, fort.center.z}, scale};
}

std::optional<Vec3> PalaepaphosCourt::StairLanding(const Obstacle &wall) const {
    if (std::abs(.5f * (wall.min_x + wall.max_x) - center.x) > .01f ||
        (std::abs(wall.max_y - Point(-7.5f, 0.f).y) > .01f && std::abs(wall.min_y - Point(7.5f, 0.f).y) > .01f))
        return {};
    return Vec3{wall.max_x, .5f * (wall.min_y + wall.max_y), center.z};
}

std::optional<PalaepaphosCourt> ActivePalaepaphosCourt(const MarchFortress &fort, std::span<const Obstacle> areas) {
    const auto court = MarchPalaepaphosCourt(fort);
    if (!court)
        return {};
    // Older saved battles contain the offset gate but no courtyard masonry.
    const auto corner = court->Point(-7.5f, -7.5f);
    const auto far = court->Point(-3.75f, -2.5f);
    const auto present = std::ranges::any_of(areas, [&](const Obstacle &a) {
        return a.feature == TerrainFeature::Barrier && std::abs(a.min_x - corner.x) < .01f &&
               std::abs(a.min_y - corner.y) < .01f && std::abs(a.max_x - far.x) < .01f && std::abs(a.max_y - far.y) < .01f;
    });
    return present ? court : std::nullopt;
}

std::vector<Obstacle> MarchPalaepaphosHouses(MarchField field) {
    std::vector<Obstacle> houses;
    if (!ValidField(field))
        return houses;
    const auto fort = MarchFortressLayout(field, MarchTerrain::Palaepaphos);
    const float rear_wall = fort.center.x + fort.half_width;
    // Keep an open service lane behind the garrison and a road east from the middle
    // of the board. Omit whole houses on smaller fields instead of clipping them.
    struct Lot { float left, right, bottom, top; };
    constexpr Lot lots[] = {
        {14, 21, -42, -36}, {27, 35, -44, -37},
        {12, 21, -25, -19}, {28, 35, -24, -18},
        {13, 20,  18,  24}, {26, 34,  17,  24},
        {14, 22,  36,  42}, {29, 36,  38,  44}
    };
    for (const auto& lot : lots) {
        const float west = rear_wall + lot.left, east = rear_wall + lot.right;
        if (east <= field.HalfWidth() - 2.f && lot.bottom >= -field.HalfHeight() + 5.f &&
            lot.top <= field.HalfHeight() - 5.f)
            houses.push_back({west, lot.bottom, east, lot.top, true, TerrainFeature::Barrier});
    }
    return houses;
}

namespace {
// RoyalCastle/Town/layout.py and build_level.py. The streamed level transposes the
// authored horizontal axes, so an authored (east, north) point is (north, east).
std::vector<MarchFortressLot> CastleTownLots(float scale) {
    using Kind = MarchFortressLotKind;
    std::vector<MarchFortressLot> lots;
    const auto add = [&](Kind kind, float east0, float north0, float east1, float north1) {
        const bool road = kind == Kind::Road;
        // The shot solver uses the curtain and tower deck elevations separately.
        const bool blocks_shots = kind != Kind::Curtain && kind != Kind::RoundTower && !road;
        lots.push_back({kind, {north0 * scale, east0 * scale, north1 * scale, east1 * scale,
                              blocks_shots, road ? TerrainFeature::Road : TerrainFeature::Barrier}});
    };
    const auto structure = [&](Kind kind, float east, float north, float width, float depth, float yaw = 0.f) {
        const float cosine = std::abs(std::cos(yaw * Pi / 180.f));
        const float sine = std::abs(std::sin(yaw * Pi / 180.f));
        const float half_east = .5f * (width * cosine + depth * sine);
        const float half_north = .5f * (width * sine + depth * cosine);
        add(kind, east - half_east, north - half_north, east + half_east, north + half_north);
    };

    constexpr Vec3 curtain[] = {{-65, -50}, {65, -50}, {65, -5}, {15, -5}, {15, 55}, {-65, 55}};
    constexpr std::array<Vec3, 2> open_gates{{{-20, -50}, {65, -30}}};
    constexpr Vec3 square_towers[] = {{-45, -50}, {5, -50}, {40, -50}, {40, -5}, {15, 20},
                                     {-10, 55}, {-40, 55}, {-65, 30}, {-65, 0}, {-65, -30}};
    for (std::size_t i = 0; i < std::size(curtain); ++i) {
        const Vec3 from = curtain[i];
        const Vec3 to = curtain[(i + 1) % std::size(curtain)];
        const bool east_west = from.y == to.y;
        const float length = Distance(from, to);
        const Vec3 direction = (to - from) * (1.f / length);
        const auto add_wall = [&](float first, float last, float half_thickness) {
            const Vec3 a = from + direction * first, b = from + direction * last;
            add(Kind::Curtain, std::min(a.x, b.x) - (east_west ? 0.f : half_thickness),
                std::min(a.y, b.y) - (east_west ? half_thickness : 0.f),
                std::max(a.x, b.x) + (east_west ? 0.f : half_thickness),
                std::max(a.y, b.y) + (east_west ? half_thickness : 0.f));
        };
        structure(Kind::RoundTower, from.x, from.y, 6.f, 6.f);
        float start = 2.5f;
        for (const Vec3 gate : open_gates) {
            const float along = Dot(gate - from, direction);
            if (along <= 0.f || along >= length || from + direction * along != gate)
                continue;
            // Each authored jamb is 1 m wide and its centre is 1.98 m from the gate axis.
            add_wall(start, along - 2.5f, .8f);
            add_wall(along - 2.5f, along - 1.48f, 2.38f);
            add_wall(along + 1.48f, along + 2.5f, 2.38f);
            start = along + 2.5f;
        }
        add_wall(start, length - 2.5f, .8f);
    }
    for (const Vec3 tower : square_towers)
        structure(Kind::Curtain, tower.x, tower.y, 3.8f, 3.8f);

    struct Lot {
        float east, north, yaw, width = 6.31f, depth = 4.65f;
    };
    constexpr Lot buildings[] = {
        {-48, -39, 8}, {-36, -39, -9}, {-6, -41, 3, 8.11f, 4.9f},
        {8, -40, -8}, {21, -40, 8}, {47, -44, 0, 8.11f, 4.9f},
        {-48, -21, 5}, {-36, -19, 8, 7.8f, 3.6f}, {-8, -19, -6},
        {18, -23, 8}, {32, -23, -5}, {47, -23, 4},
        {-60, -3, 90}, {-59, 12, 83}, {-59, 29, 92, 8.11f, 4.9f},
        {-38, 47, 3}, {-24, 48, -5}, {-9, 48, 4},
        {7, 47, 0}, {4, 24, 90}, {4, 2, 85},
        {36, -35, -5}, {91, -54, 8, 3.5f, 3.5f}
    };
    for (const auto &lot : buildings)
        structure(Kind::TiledHouse, lot.east, lot.north, lot.width, lot.depth, lot.yaw);
    structure(Kind::Keep, -28.f, 15.f, 15.f, 10.f);
    constexpr Lot market[] = {{-12, -34, 3}, {-7, -34, -2}, {-2, -33, 6}, {-12, -25, 176}};
    for (const auto &stall : market)
        structure(Kind::SlateHouse, stall.east, stall.north, 3.4f, 2.f, stall.yaw);

    // Road surfaces use successive AABBs along the main approaches. Walls and
    // building footprints still take precedence over the underlying road surface.
    constexpr Vec3 west_road[] = {{-36, -128}, {-31, -102}, {-17, -76}, {-20, -59}, {-20, -43},
                                {-20, -32}, {-21, -22}, {-20, -12}, {-20, 4}, {-23, 11}};
    constexpr Vec3 market_road[] = {{-54, -30}, {-38, -31}, {-21, -30}, {-7, -28}, {8, -28},
                                  {25, -30}, {48, -30}, {75, -30}, {96, -28}, {121, -14}, {150, -8}};
    const auto add_road = [&](std::span<const Vec3> road) {
        for (std::size_t i = 1; i < road.size(); ++i) {
            const Vec3 a = road[i - 1], b = road[i];
            add(Kind::Road, std::min(a.x, b.x) - 2.4f, std::min(a.y, b.y) - 2.4f,
                std::max(a.x, b.x) + 2.4f, std::max(a.y, b.y) + 2.4f);
        }
    };
    add_road(west_road);
    add_road(market_road);
    return lots;
}
} // namespace

std::vector<MarchFortressLot> MarchFortressLots(MarchTerrain terrain, MarchField field) {
    if (!ValidField(field))
        return {};
    if (terrain == MarchTerrain::EasternDaykan)
        return CastleTownLots(MedievalFortressScale(field, terrain));
    if (terrain != MarchTerrain::ThirdOutpost)
        return {};
    using Kind = MarchFortressLotKind;
    std::vector<MarchFortressLot> lots;
    const float scale = MedievalFortressScale(field, terrain);
    const auto add = [&](Kind kind, float west, float south, float east, float north) {
        const bool road = kind == Kind::Road;
        lots.push_back({kind, {west * scale, south * scale, east * scale, north * scale,
                              kind != Kind::Keep && !road, road ? TerrainFeature::Road : TerrainFeature::Barrier}});
    };
    add(Kind::Road, -field.HalfWidth() / scale, -3.2f, 52.f, 3.2f);
    add(Kind::Keep, 49.5f, 12.f, 64.5f, 22.f);
    add(Kind::TiledHouse, 52.f, -21.f, 62.f, -14.f);
    return lots;
}

namespace {
std::vector<Obstacle> FortressAreas(MarchField field, MarchTerrain terrain) {
    const auto fort = MarchFortressLayout(field, terrain);
    std::vector<Obstacle> areas;
    for (const auto& segment : MarchFortressSegments(fort))
        areas.push_back(segment.bounds);
    using F = TerrainFeature;
    const auto piers = MarchFortressGatePiers(fort);
    if (!MarchPalaepaphosCourt(fort))
        areas.insert(areas.end(), piers.begin(), piers.end());
    const float tower_half = MarchFortressTowerHalfWidth(fort);
    for (const Vec3 p : MarchFortressTowers(fort))
        areas.push_back({p.x - tower_half, p.y - tower_half, p.x + tower_half, p.y + tower_half, false, F::Barrier});
    if (terrain == MarchTerrain::Palaepaphos) {
        const float west = fort.center.x - fort.half_width;
        const float gate = fort.center.y + fort.gate_y_offset;
        const float scale = fort.wall_half_thickness / .8f;
        const auto add = [&](float x0, float y0, float x1, float y1, F feature, bool cover = false) {
            const Obstacle area{std::max(-field.HalfWidth(), west + scale * x0),
                                std::max(-field.HalfHeight(), gate + scale * y0),
                                std::min(field.HalfWidth(), west + scale * x1),
                                std::min(field.HalfHeight(), gate + scale * y1), cover, feature};
            if (area.min_x < area.max_x && area.min_y < area.max_y)
                areas.push_back(area);
        };
        if (const auto court = MarchPalaepaphosCourt(fort)) {
            const auto solid = [&](float left, float near, float right, float far) {
                const auto a = court->Point(left, near), b = court->Point(right, far);
                areas.push_back({a.x, a.y, b.x, b.y, false, F::Barrier});
            };
            // Staggered doorways and open court match the FortGateBent mesh.
            solid(-7.5f, -7.5f, -3.75f, -2.5f);
            solid(-1.25f, -7.5f, 7.5f, -2.5f);
            solid(-7.5f, 2.5f, 1.25f, 7.5f);
            solid(3.75f, 2.5f, 7.5f, 7.5f);
            solid(-7.5f, -2.5f, -5.5f, 2.5f);
            solid(5.5f, -2.5f, 7.5f, 2.5f);
            for (const auto &part : MarchFortressSegments(fort)) {
                if (const auto foot = court->StairLanding(part.bounds)) {
                    const float along = (foot->y - court->center.y) / court->scale;
                    solid(along - .92f, .8f, along + .92f, 10.8f);
                }
            }
        }
        // The bent entrance lane follows two low limestone returns. Leave the ram axis
        // and a frontage strip beside the towers clear of permanent approach obstacles.
        add(-26.f, -8.5f, -10.f, -7.5f, F::StoneWall, true);
        add(-26.f, -15.f, -25.f, -8.5f, F::StoneWall, true);
        add(-17.f, 8.f, -4.f, 9.f, F::StoneWall, true);
        // A company carrying a ladder needs room to pass between the north return and bank.
        add(-17.f, 9.f, -16.f, 12.f, F::StoneWall, true);
        add(-30.f, -35.f, -5.f, -16.f, F::RedoubtRamp);
        add(-13.f, 20.f, -5.f, 32.f, F::RedoubtBank);
        add(-43.f, -2.7f, -20.f, 2.7f, F::Road);
        add(-23.f, 1.8f, -19.f, 4.6f, F::Road);
        add(-21.f, 2.5f, -11.f, 5.2f, F::Road);
        add(-13.f, -1.35f, -10.f, 5.2f, F::Road);
        add(-12.f, -1.35f, 4.f, 1.35f, F::Road);
        add(-60.f, -42.f, -36.f, -29.f, F::PloughedField);
        add(-49.f, 24.f, -23.f, 41.f, F::PloughedField);
        add(6.f, -20.f, 28.f, -12.f, F::PloughedField);
        const auto houses = MarchPalaepaphosHouses(field);
        areas.insert(areas.end(), houses.begin(), houses.end());
    }
    for (const auto& lot : MarchFortressLots(terrain, field))
        areas.push_back(lot.bounds);
    return areas;
}

void AppendHistoricalAreas(std::vector<Obstacle> &areas, MarchTerrain terrain, MarchField field) {
    const auto add = [&](float x1, float y1, float x2, float y2, TerrainFeature feature,
                         bool blocks_projectiles = false) {
        areas.push_back({x1 * field.HalfWidth(), y1 * field.HalfHeight(),
                         x2 * field.HalfWidth(), y2 * field.HalfHeight(), blocks_projectiles, feature});
    };
    if (const auto relief = historical::ReliefFor(terrain)) {
        for (const auto &area : historical::FindProfile(*relief)->areas)
            add(area.min_x, area.min_y, area.max_x, area.max_y, area.feature, area.blocks_projectiles);
        return;
    }
    using T = TerrainFeature;
    const auto redoubt = [&](float front, float back, float low, float high, float bank_width = 0.f) {
        const float ramp_depth = .25f * (back - front);
        if (bank_width <= 0.f)
            bank_width = .075f * (high - low);
        add(front - ramp_depth, low, front, high, T::RedoubtRamp);
        add(front, low, back, low + bank_width, T::RedoubtBank, true);
        add(front, high - bank_width, back, high, T::RedoubtBank, true);
        add(front, low + bank_width, back, high - bank_width, T::RedoubtInterior);
    };
    switch (terrain) {
    case MarchTerrain::Waterloo:
        add(-1.f, -.054f, 1.f, -.035f, T::Road); // chaussée de Bruxelles
        add(.27f, -.79f, .30f, .89f, T::Road); // track along Mont-Saint-Jean
        add(-.02f, -.70f, .065f, -.52f, T::Forest);
        add(.019f, -.65f, .060f, -.58f, T::Barrier, true); // Hougoumont
        add(.108f, -.104f, .164f, -.057f, T::Barrier, true); // La Haye Sainte
        add(.315f, .732f, .374f, .823f, T::Barrier, true); // Papelotte
        add(-.83f, .47f, -.05f, .66f, T::PloughedField);
        add(-.75f, -.39f, -.11f, -.18f, T::PloughedField);
        break;
    case MarchTerrain::Sekigahara:
        add(-1.f, -.038f, 1.f, -.014f, T::Road); // Nakasendo
        add(-.34f, -.69f, -.318f, .015f, T::Road); // Kitakoku road into the valley
        add(-.85f, -.99f, -.24f, -.70f, T::Forest);
        add(-.78f, .67f, -.23f, .99f, T::Forest);
        add(.53f, -.99f, .98f, -.69f, T::Forest);
        add(.67f, .73f, .96f, .96f, T::Forest);
        add(-.11f, .30f, .40f, .55f, T::PloughedField);
        add(-.68f, -.54f, -.11f, -.30f, T::PloughedField);
        break;
    case MarchTerrain::Agincourt:
        add(-.92f, -.99f, -.16f, -.68f, T::Forest);
        add(-.16f, -.99f, .46f, -.46f, T::Forest);
        add(.46f, -.99f, .92f, -.65f, T::Forest);
        add(-.87f, .67f, -.22f, .99f, T::Forest);
        add(-.22f, .47f, .45f, .99f, T::Forest);
        add(.45f, .65f, .90f, .99f, T::Forest);
        add(-.50f, -.45f, .53f, .46f, T::PloughedField);
        break;
    case MarchTerrain::Pavia:
        add(-.126f, -.78f, -.117f, -.50f, T::StoneWall, true);
        add(-.126f, .44f, -.117f, .81f, T::StoneWall, true);
        add(-.126f, -.80f, .68f, -.786f, T::StoneWall, true);
        add(.09f, .115f, .17f, .224f, T::Barrier, true); // Mirabello manor
        add(-.80f, -.94f, -.27f, -.59f, T::Forest);
        add(.22f, .61f, .62f, .76f, T::Forest);
        add(-.11f, -.035f, .82f, -.012f, T::Road);
        break;
    case MarchTerrain::Poltava: {
        const auto defended_work = [&](float front, float back, float center_y, float half_width) {
            const float low = center_y - half_width, high = center_y + half_width;
            // Keep a gap in the parapet for fire and a narrow assault, and leave the rear open.
            constexpr float wing = .025f;
            add(front - .012f, low, front + .003f, low + wing, T::RedoubtFrontBank, true);
            add(front - .012f, high - wing, front + .003f, high, T::RedoubtFrontBank, true);
            redoubt(front, back, low, high);
        };
        // Four works extend towards the Swedish approach from the six-work transverse line.
        // Leave the two forward works with only the ditch and sides of an unfinished parapet.
        for (const float x : {-.335f, -.175f})
            redoubt(x - .048f, x + .048f, -.073f, .073f);
        for (const float x : {-.015f, .145f})
            defended_work(x - .048f, x + .048f, 0.f, .073f);
        for (const float y : {-.525f, -.315f, -.105f, .105f, .315f, .525f})
            defended_work(.267f, .363f, y, .055f);
        add(-.86f, -.99f, -.15f, -.61f, T::Forest);
        add(.24f, -.99f, .86f, -.66f, T::Forest);
        add(-.80f, .68f, .04f, .99f, T::Forest);
        add(-.83f, -.09f, -.27f, -.064f, T::Road);
        break;
    }
    case MarchTerrain::Nagashino:
        for (const auto y : {std::pair{-.91f, -.51f}, std::pair{-.25f, -.14f},
                             std::pair{.14f, .25f}, std::pair{.51f, .91f}})
            add(-.204f, y.first, -.195f, y.second, T::Hedge, true);
        add(-.75f, -.98f, -.31f, -.64f, T::Forest);
        add(.34f, .64f, .82f, .98f, T::Forest);
        add(.24f, -.55f, .62f, -.30f, T::PloughedField);
        break;
    case MarchTerrain::Gaugamela:
        // Keep the central lane suitable for the Persian chariots.
        add(-1.f, -.95f, -.44f, -.72f, T::PloughedField);
        add(.49f, .73f, 1.f, .96f, T::PloughedField);
        break;
    case MarchTerrain::Zama:
        add(-.51f, .69f, .20f, .95f, T::PloughedField);
        add(.17f, -.96f, .83f, -.76f, T::PloughedField);
        break;
    case MarchTerrain::Kalka:
        add(-.79f, -.89f, -.31f, -.68f, T::Marsh);
        add(.06f, .59f, .41f, .95f, T::Marsh);
        break;
    case MarchTerrain::Dorylaeum:
        add(-.80f, -.98f, -.26f, -.74f, T::Forest);
        add(.03f, -.96f, .35f, -.68f, T::Marsh);
        add(.38f, .76f, .83f, .99f, T::Forest);
        break;
    case MarchTerrain::Grunwald:
        add(-.91f, -.99f, -.18f, -.70f, T::Forest);
        add(.04f, .69f, .81f, .99f, T::Forest);
        add(-.41f, .28f, .12f, .63f, T::PloughedField);
        break;
    case MarchTerrain::Breitenfeld:
        add(-1.f, .49f, 1.f, .51f, T::Road);
        add(-.24f, -.70f, .31f, -.43f, T::PloughedField);
        add(.58f, .66f, .64f, .74f, T::Barrier, true);
        add(.71f, .76f, .76f, .82f, T::Barrier, true);
        break;
    case MarchTerrain::Lutzen:
        add(-1.f, -.17f, 1.f, -.14f, T::Road);
        add(-.66f, -.27f, -.19f, -.17f, T::Marsh);
        add(.03f, -.27f, .54f, -.17f, T::Marsh);
        add(.03f, .40f, .43f, .67f, T::PloughedField);
        break;
    case MarchTerrain::Kawanakajima:
        add(-.33f, -.90f, -.05f, -.53f, T::Marsh);
        add(.20f, .09f, .58f, .34f, T::PloughedField);
        add(.41f, -.96f, .92f, -.72f, T::Forest);
        break;
    case MarchTerrain::Narva: {
        // The curtain and forward ditch stop at the two wing approaches.
        for (const auto &[low, high] : {std::pair{-1.f, -.47f}, std::pair{.47f, 1.f}}) {
            add(-.032f, low, .006f, high, T::RedoubtBank, true);
            add(-.058f, low, -.032f, high, T::RedoubtRamp);
        }
        // Traversable ramps face the assault between the projecting shoulders.
        // Each redoubt is open behind the line so defenders can enter and leave.
        for (const auto &[low, high] : {std::pair{-.295f, -.119f}, std::pair{.119f, .295f}}) {
            add(-.051f, low, -.029f, low + .044f, T::RedoubtFrontBank, true);
            add(-.051f, high - .044f, -.029f, high, T::RedoubtFrontBank, true);
            redoubt(-.041f, .052f, low, high, .025f);
        }

        // Continuous field-scale bend. Adjacent spans overlap across their seams
        // and the end spans meet the southern and eastern landscape sections.
        struct RiverSpan {
            float low, high, west, east;
        };
        constexpr RiverSpan river[] = {
            {-1.f, -.87f, .69f, .79f}, {-.87f, -.76f, .70f, .808f},
            {-.76f, -.675f, .72f, .831f}, {-.675f, -.605f, .752f, .87f},
            {-.605f, -.55f, .79f, .92f}, {-.55f, -.505f, .815f, .97f},
            {-.505f, -.382f, .852f, 1.f}
        };
        for (const auto &[low, high, west, east] : river)
            add(west, low, east, high, T::River);
        for (const auto &[low, high, west, east] : river) {
            add(west - .018f, low, west, high, T::Marsh);
            if (east < 1.f)
                add(east, low, std::min(east + .018f, 1.f), high, T::Marsh);
        }
        add(.852f, -.382f, 1.f, -.363f, T::Marsh);
        add(.58f, .36f, .71f, .54f, T::Barrier, true);
        break;
    }
    case MarchTerrain::Lesnaya:
        add(-.69f, -.98f, -.03f, -.62f, T::Forest);
        add(-.49f, .51f, -.05f, .99f, T::Forest);
        add(.074f, .52f, .54f, .87f, T::Forest);
        add(.45f, -.44f, .50f, -.36f, T::Barrier, true);
        add(.10f, .09f, .34f, .26f, T::Marsh);
        break;
    case MarchTerrain::Borodino:
        add(-1.f, -.99f, -.35f, -.74f, T::River);
        add(-.35f, -.99f, .27f, -.65f, T::River);
        add(.27f, -.99f, .82f, -.58f, T::River);
        // Heavy shoulders protect the battery while the broad centre keeps the
        // firing and approach lanes open. The east end remains a rear entrance.
        add(-.048f, -.15f, -.025f, -.066f, T::RedoubtFrontBank, true);
        add(-.048f, .066f, -.025f, .15f, T::RedoubtFrontBank, true);
        redoubt(-.035f, .120f, -.15f, .15f);
        // The detached works leave room for each French wing to advance
        // beside the main redoubt without squeezing through the gun lane.
        redoubt(-.125f, -.045f, -.49f, -.34f);
        redoubt(-.125f, -.045f, .34f, .49f);
        add(-.88f, .27f, .73f, .29f, T::Road);
        add(.52f, .65f, .98f, .99f, T::Forest);
        break;
    default:
        break;
    }
}

std::vector<Obstacle> StripObstacles(MarchTerrain terrain, MarchField field) {
    std::vector<Obstacle> obstacles;
    const auto *strip = StripFor(terrain);
    if (!strip || !ValidField(field))
        return obstacles;
    const float half_width = std::min(field.HalfWidth(), strip->half_width);
    const float half_height = field.HalfHeight();
    const auto add_band = [&](float start_y, float end_y) {
        if (start_y >= end_y)
            return;
        const auto feature = !strip->blocks_projectiles ? TerrainFeature::River :
            (start_y >= WallOpenings.back().y + WallOpenings.back().half_width
                ? TerrainFeature::Hedge : TerrainFeature::StoneWall);
        obstacles.push_back({-half_width, start_y, half_width, end_y, strip->blocks_projectiles,
                             feature});
    };
    float start_y = -half_height;
    for (const auto &crossing : strip->crossings) {
        const float lower = std::max(-half_height, crossing.y - crossing.half_width);
        const float upper = std::min(half_height, crossing.y + crossing.half_width);
        if (lower >= upper)
            continue;
        add_band(start_y, lower);
        start_y = upper;
    }
    add_band(start_y, half_height);
    return obstacles;
}

} // namespace

std::vector<Obstacle> MarchObstacles(MarchTerrain terrain, MarchField field) {
    auto areas = MarchTerrainAreas(terrain, field);
    std::erase_if(areas, [](const auto &area) { return !TerrainBlocksMovement(area); });
    return areas;
}

std::vector<Obstacle> MarchTerrainAreas(MarchTerrain terrain, MarchField field) {
    if (!ValidField(field)) return {};
    if (MarchHasFortress(terrain)) return FortressAreas(field, terrain);
    auto areas = StripObstacles(terrain, field);
    AppendHistoricalAreas(areas, terrain, field);
    if (terrain == MarchTerrain::SinenaBridge && field.HalfWidth() > 66.f) {
        // Two low rubble shoulders at each position leave an open lane for relief and withdrawal.
        for (const auto [x, opening_y] : {std::pair{58.f, 1.f}, std::pair{18.f, -1.f}}) {
            areas.push_back({x - .85f, -SinenaBridgeHalfWidth, x + .85f, opening_y - 8.f, true, TerrainFeature::StoneWall});
            areas.push_back({x - .85f, opening_y + 8.f, x + .85f, SinenaBridgeHalfWidth, true, TerrainFeature::StoneWall});
        }
        for (const auto &tower : SinenaWatchtowers) {
            // Inscribed square: a formation can pass the actual round tower's outer corners.
            const float edge = tower.radius_m * .70f;
            const auto [x, y, z] = tower.center;
            areas.push_back({x - edge, y - edge, x + edge, y + edge, false, TerrainFeature::Barrier});
        }
    }
    const auto *strip = StripFor(terrain);
    if (!strip || strip->blocks_projectiles || !ValidField(field))
        return areas;
    const float half_width = std::min(field.HalfWidth(), strip->half_width);
    for (const auto &opening : strip->crossings) {
        const float bottom = std::max(-field.HalfHeight(), opening.y - opening.half_width);
        const float top = std::min(field.HalfHeight(), opening.y + opening.half_width);
        if (bottom >= top)
            continue;
        areas.push_back({-half_width, bottom, half_width, top, false,
                         opening.ford ? TerrainFeature::Ford : TerrainFeature::Bridge});
        const float road_end = std::min(field.HalfWidth(), 14.2f);
        const float road_min_y = std::max(bottom, opening.y - 2.26f);
        const float road_max_y = std::min(top, opening.y + 2.26f);
        if (road_end > half_width && road_min_y < road_max_y) {
            areas.push_back({-road_end, road_min_y, -half_width, road_max_y, false, TerrainFeature::Road});
            areas.push_back({half_width, road_min_y, road_end, road_max_y, false, TerrainFeature::Road});
        }
    }
    return areas;
}

MarchMission::MarchMission(std::vector<MarchRegiment> regiments, MarchTerrain terrain,
                           bool regiment_tactics, MarchField field)
    : regiments_(std::move(regiments)), terrain_(terrain), field_(field),
      terrain_areas_(MarchTerrainAreas(terrain, field)), regiment_tactics_(regiment_tactics) {
    const auto *strip = StripFor(terrain_);
    for (auto &regiment : regiments_) {
        auto initial_waypoint = std::exchange(regiment.waypoint, std::nullopt);
        regiment.crossing_order.reset();
        regiment.route.clear();
        regiment.next_waypoint = 0;
        if (regiment_tactics_) {
            auto &formation = regiment.formation;
            if (!formation.columns || !std::isfinite(formation.spacing_m) ||
                formation.spacing_m <= 0.f || !std::isfinite(formation.body_radius_m) ||
                formation.body_radius_m <= 0.f)
                formation = {};
            regiment.fatigue = std::isfinite(regiment.fatigue)
                                  ? std::clamp(regiment.fatigue, 0.f, 1.f)
                                  : 0.f;
            const bool deploying = regiment.posture == MarchPosture::BattleLine &&
                                   std::isfinite(regiment.deployment_seconds);
            regiment.deployment_seconds = deploying
                ? std::clamp(regiment.deployment_seconds, 0.f, DeploymentDuration(regiment))
                : 0.f;
        } else {
            regiment.posture = MarchPosture::BattleLine;
            regiment.deployment_seconds = 0.f;
            regiment.fatigue = 0.f;
        }
        if (regiment.fixed_frontage) {
            regiment.posture = MarchPosture::BattleLine;
            regiment.deployment_seconds = 0.f;
        }
        if (!MarchStartWalkable(regiment, terrain_, regiment_tactics_, field_))
            continue;
        regiment.pose.position.z = 0;
        if (!initial_waypoint || !AssignRoute(regiment, *initial_waypoint, terrain_, field_, regiment_tactics_))
            AssignRoute(regiment, DefaultWaypoint(regiment, strip, field_), terrain_, field_, regiment_tactics_);
    }
    if (regiment_tactics_ && MarchHasWaterCrossings(terrain_))
        ScheduleEnemyCrossings();
}

const std::vector<MarchRegiment> &MarchMission::Regiments() const {
    return regiments_;
}

bool MarchMission::EnemyFound() const {
    return enemy_found_;
}

bool MarchMission::IsRedoubtAt(Vec3 point) const {
    return RedoubtInteriorAt(terrain_areas_, point) != nullptr;
}

const std::optional<MarchEncounter> &MarchMission::Encounter() const {
    return encounter_;
}

std::optional<std::vector<Pose>> MarchMission::PreviewWaypoint(RegimentId id, Vec3 goal) const {
    const auto regiment = std::ranges::find(regiments_, id, &MarchRegiment::id);
    if (encounter_ || regiment == regiments_.end() || regiment->team != PlayerTeam)
        return std::nullopt;
    const auto *destination = RedoubtInteriorAt(terrain_areas_, goal);
    if (!destination && !RedoubtInteriorAt(terrain_areas_, regiment->pose.position))
        return RouteFor(*regiment, goal, terrain_, field_, regiment_tactics_);
    std::vector<FormationBlock> occupied;
    for (const auto &other : regiments_)
        if (other.id != id)
            occupied.push_back({other.pose, MarchFootprint(other, regiment_tactics_)});
    auto reserved = occupied;
    AddRedoubtApproachBarriers(terrain_areas_, regiment->pose.position, goal, occupied);
    if (destination) {
        for (const auto &other : regiments_)
            if (other.id != id && other.waypoint && RedoubtInteriorAt(terrain_areas_, *other.waypoint) == destination)
                reserved.push_back({{*other.waypoint, other.route.empty() ? other.pose.yaw : other.route.back().yaw},
                                    MarchFootprint(other, regiment_tactics_)});
        for (const auto station : FreeRedoubtStations(*destination, goal, MarchFootprint(*regiment, regiment_tactics_),
                                                      reserved, terrain_areas_))
            if (auto route = RouteFor(*regiment, station.position, terrain_, field_, regiment_tactics_,
                                      station.yaw, occupied)) return route;
        return std::nullopt;
    }
    return RouteFor(*regiment, goal, terrain_, field_, regiment_tactics_, {}, occupied);
}

bool MarchMission::SetWaypoint(RegimentId id, Vec3 goal) {
    auto route = PreviewWaypoint(id, goal);
    if (!route) return false;
    const auto regiment = std::ranges::find(regiments_, id, &MarchRegiment::id);
    regiment->waypoint = route->empty() ? regiment->pose.position : route->back().position;
    regiment->route = std::move(*route);
    regiment->next_waypoint = 0;
    regiment->crossing_order.reset();
    awaiting_order_ = false;
    return true;
}

namespace {
Vec3 LineHalfSize(const MarchRegiment &regiment) {
    const auto &f = regiment.formation;
    const uint32_t rows = 1u + (std::max(1u, regiment.figure_count) - 1u) / f.columns;
    return {(rows - 1) * f.spacing_m * .5f + f.body_radius_m,
            (f.columns - 1) * f.spacing_m * .5f + f.body_radius_m, 0.f};
}

std::optional<std::size_t> CrossingOnRoute(Vec3 start, std::span<const Pose> route,
                                          std::span<const Obstacle> areas, float radius) {
    if (route.empty()) return std::nullopt;
    const auto goal = route.back().position;
    for (const auto &point : route) {
        const auto end = point.position;
        if ((start.x < 0.f) != (end.x < 0.f)) {
            const float y = std::lerp(start.y, end.y, -start.x / (end.x - start.x));
            for (std::size_t i = 0; i < areas.size(); ++i) {
                const auto &area = areas[i];
                if (TerrainIsCrossing(area) && y > area.min_y && y < area.max_y &&
                    (goal.x < area.min_x - radius || goal.x > area.max_x + radius))
                    return i;
            }
        }
        start = end;
    }
    return std::nullopt;
}
}

std::optional<std::vector<Pose>> MarchMission::PreviewCrossing(RegimentId id, Vec3 goal) const {
    const auto found = std::ranges::find(regiments_, id, &MarchRegiment::id);
    if (found == regiments_.end() || found->team != PlayerTeam) return std::nullopt;
    auto plan = PlanCrossing(*found, goal);
    return plan ? std::optional{std::move(plan->route)} : std::nullopt;
}

std::optional<MarchMission::CrossingPlan> MarchMission::PlanCrossing(const MarchRegiment &regiment, Vec3 goal) const {
    if (!regiment_tactics_ || encounter_ || !Finite(goal) ||
        !MarchHasWaterCrossings(terrain_))
        return std::nullopt;
    const auto extent = LineHalfSize(regiment);
    if (std::abs(regiment.pose.position.x) <= MarchCrossingBankX(terrain_) + regiment.formation.body_radius_m ||
        regiment.pose.position.x * goal.x >= 0.f || std::abs(goal.x) <= MarchCrossingBankX(terrain_) + extent.x + 1.f ||
        std::abs(goal.x) + extent.x > field_.HalfWidth() || std::abs(goal.y) + extent.y > field_.HalfHeight())
        return std::nullopt;
    for (const auto &other : regiments_) {
        if (other.id == regiment.id || other.team != regiment.team) continue;
        const auto size = LineHalfSize(other);
        const auto intersects = [&](Vec3 center) {
            return std::abs(center.x - goal.x) < extent.x + size.x + 1.f &&
                   std::abs(center.y - goal.y) < extent.y + size.y + 1.f;
        };
        if (intersects(other.pose.position) || (other.crossing_order && other.waypoint && intersects(*other.waypoint)))
            return std::nullopt;
    }
    auto column = regiment;
    column.posture = MarchPosture::TravelColumn;
    auto route = RouteFor(column, goal, terrain_, field_, true);
    if (!route) return std::nullopt;
    const auto area = CrossingOnRoute(column.pose.position, *route, terrain_areas_, extent.x);
    if (!area) return std::nullopt;
    return CrossingPlan{*area, std::move(*route)};
}

void MarchMission::AssignCrossing(MarchRegiment &r, CrossingPlan plan) {
    r.posture = MarchPosture::TravelColumn;
    r.deployment_seconds = 0.f;
    r.route = std::move(plan.route);
    r.waypoint = r.route.back().position;
    r.next_waypoint = 0;
    r.crossing_order = MarchRegiment::CrossingOrder{plan.area, ++crossing_sequence_, r.waypoint->x < 0.f ? -1.f : 1.f};
}

bool MarchMission::QueueCrossing(RegimentId id, Vec3 goal) {
    const auto found = std::ranges::find(regiments_, id, &MarchRegiment::id);
    if (found == regiments_.end() || found->team != PlayerTeam) return false;
    auto plan = PlanCrossing(*found, goal);
    if (!plan) return false;
    AssignCrossing(*found, std::move(*plan));
    awaiting_order_ = false;
    return true;
}

void MarchMission::ScheduleEnemyCrossings() {
    // Scenario roster order is the staff's dispatch order. Only allocate once:
    // clicks from the player and later posture changes retain their ownership.
    std::vector<MarchRegiment *> staff;
    for (auto &r : regiments_)
        if (r.team != PlayerTeam && r.waypoint && r.pose.position.x * r.waypoint->x <= 0.f)
            staff.push_back(&r);
    std::ranges::sort(staff, {}, [](const auto *r) { return r->id; });
    for (auto *r : staff) {
        const auto extent = LineHalfSize(*r);
        const float side = r->pose.position.x < 0.f ? 1.f : -1.f;
        Vec3 base = *r->waypoint;
        base.x = side * std::max(std::abs(base.x), MarchCrossingBankX(terrain_) + extent.x + 2.f);
        const float spacing = std::max(3.f, 2.f * extent.y + 1.f);
        bool assigned = false;
        for (std::size_t i = 0; i <= 2 * staff.size(); ++i) {
            auto goal = base;
            goal.y += float((i + 1) / 2) * (i % 2 ? spacing : -spacing);
            if (auto plan = PlanCrossing(*r, goal)) {
                AssignCrossing(*r, std::move(*plan));
                assigned = true;
                break;
            }
        }
        if (!assigned) {
            r->waypoint = r->pose.position;
            r->route.clear();
            r->next_waypoint = 0;
        }
    }
}

std::size_t MarchMission::CrossingQueuePosition(RegimentId id) const {
    const auto found = std::ranges::find(regiments_, id, &MarchRegiment::id);
    if (found == regiments_.end() || !found->crossing_order) return 0;
    const auto &order = *found->crossing_order;
    const auto cleared = [&](const MarchRegiment &r) {
        const auto &area = terrain_areas_[order.area];
        const float side = r.crossing_order->exit_side;
        const float edge = side > 0.f ? area.max_x : area.min_x;
        return side * (r.pose.position.x - edge) > r.formation.body_radius_m;
    };
    if (cleared(*found)) return 0;
    return 1 + std::ranges::count_if(regiments_, [&](const auto &r) {
        return r.team == found->team && r.crossing_order && r.crossing_order->area == order.area &&
            r.crossing_order->sequence < order.sequence && !cleared(r);
    });
}

bool MarchMission::SetPosture(RegimentId id, MarchPosture posture) {
    if (!regiment_tactics_ || encounter_ ||
        (posture != MarchPosture::TravelColumn && posture != MarchPosture::BattleLine))
        return false;
    const auto regiment = std::ranges::find(regiments_, id, &MarchRegiment::id);
    if (regiment == regiments_.end() || regiment->team != PlayerTeam)
        return false;
    if (regiment->fixed_frontage)
        return posture == MarchPosture::BattleLine;
    if (regiment->posture == posture)
        return true;

    const auto previous = std::exchange(regiment->posture, posture);
    if (!MarchStartWalkable(*regiment, terrain_, regiment_tactics_, field_)) {
        regiment->posture = previous;
        return false;
    }
    regiment->deployment_seconds = posture == MarchPosture::BattleLine
                                       ? DeploymentDuration(*regiment)
                                       : 0.f;
    regiment->crossing_order.reset();
    if (regiment->waypoint && !SetWaypoint(id, *regiment->waypoint)) {
        regiment->waypoint.reset();
        regiment->route.clear();
        regiment->next_waypoint = 0;
    }
    awaiting_order_ = false;
    return true;
}

void MarchMission::CheckForContact() {
    const auto *strip = StripFor(terrain_);
    const auto hill = MarchHill(terrain_, field_);
    for (const auto &first : regiments_) {
        if (first.team != PlayerTeam || !Walkable(first.pose.position, strip, field_))
            continue;
        for (const auto &second : regiments_) {
            if (second.team == PlayerTeam || !Walkable(second.pose.position, strip, field_))
                continue;
            const Vec3 a = first.pose.position, b = second.pose.position;
            const Vec3 difference = b - a;
            const float distance_squared = Dot(difference, difference);
            if (!enemy_found_ && distance_squared <= SightingDistance * SightingDistance &&
                !EvaluateTerrainShot(a, b, terrain_areas_).blocked &&
                (!hill || HillHasLineOfSight(*hill, a, b))) {
                enemy_found_ = awaiting_order_ = true;
                return;
            }
            if (enemy_found_ && distance_squared <= EncounterDistance * EncounterDistance &&
                ClearSegment(a, b, strip) &&
                (!MarchUsesDetailedTerrain(terrain_) ||
                 std::ranges::none_of(terrain_areas_, [&](const auto &area) {
                     if (!TerrainBlocksMovement(area)) return false;
                     auto barrier = area;
                     barrier.blocks_projectiles = true;
                     return EvaluateTerrainShot(a, b, std::span{&barrier, 1}).blocked;
                 }))) {
                encounter_ = MarchEncounter{first.id, second.id, (a + b) * .5f};
                return;
            }
        }
    }
}

void MarchMission::Step(float dt) {
    if (!std::isfinite(dt) || dt <= 0 || awaiting_order_ || encounter_)
        return;

    elapsed_ += dt;
    const auto hill = MarchHill(terrain_, field_);
    const bool queue_crossings = std::ranges::any_of(terrain_areas_, TerrainIsCrossing);
    std::vector<MarchRegiment> next;
    while (elapsed_ + FrameTolerance >= FrameSeconds) {
        elapsed_ = std::max(0.0, elapsed_ - FrameSeconds);
        if (queue_crossings)
            next = regiments_;
        for (auto &regiment : queue_crossings ? next : regiments_) {
            if (!regiment.crossing_order || CrossingQueuePosition(regiment.id) <= 1)
                Advance(regiment, regiment_tactics_, hill, terrain_areas_);
        }
        if (queue_crossings) {
            for (const auto &area : terrain_areas_)
                if (TerrainIsCrossing(area)) {
                    AdmitCrossing(regiments_, next, area, regiment_tactics_);
                    SpaceApproachingRegiments(regiments_, next, area);
                }
            regiments_.swap(next);
            for (auto &r : regiments_)
                if (r.crossing_order && r.next_waypoint == r.route.size()) {
                    r.pose.yaw = r.crossing_order->exit_side > 0.f ? 0.f : Pi;
                    r.posture = MarchPosture::BattleLine;
                    r.deployment_seconds = DeploymentDuration(r);
                    r.crossing_order.reset();
                }
        }
        CheckForContact();
        if (awaiting_order_ || encounter_ || std::ranges::none_of(regiments_, [](const auto &r) {
                return r.next_waypoint < r.route.size() || r.deployment_seconds > 0.f;
            })) {
            elapsed_ = 0;
            break;
        }
    }
}
} // namespace battle
