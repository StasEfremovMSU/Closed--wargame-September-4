#include "battle/Navigation.h"
#include "battle/DaykanGraph.h"
#include "CavalryTuning.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/Formation.h"
#include "battle/MarchMission.h"
#include "MagicRules.h"
#include "Routing.h"
#include <array>
#include <bit>
#include <iterator>
#include <limits>
#include <queue>
#include <tuple>
namespace battle {
namespace {
class OccupiedNoPath {
    struct Key {
        std::array<uint32_t, 14> coordinates;
        uint32_t width, height;
        bool arrival, direct, preserve, face_travel, rolling_wheel;

        bool operator==(const Key &) const = default;
    };

    struct Entry {
        Key key{};
        std::vector<Obstacle> terrain;
        std::vector<FormationBlock> occupied;
    };

    static uint32_t Bits(float value) { return std::bit_cast<uint32_t>(value); }

    static bool SameBlock(const FormationBlock &a, const FormationBlock &b) {
        const auto bits = [](const FormationBlock &block) {
            return std::array{Bits(block.pose.position.x), Bits(block.pose.position.y),
                              Bits(block.pose.position.z), Bits(block.pose.yaw),
                              Bits(block.footprint.width_m), Bits(block.footprint.depth_m)};
        };
        return bits(a) == bits(b);
    }

    static bool SameObstacle(const Obstacle &a, const Obstacle &b) {
        return Bits(a.min_x) == Bits(b.min_x) && Bits(a.min_y) == Bits(b.min_y) &&
               Bits(a.max_x) == Bits(b.max_x) && Bits(a.max_y) == Bits(b.max_y) &&
               a.feature == b.feature && a.blocks_projectiles == b.blocks_projectiles;
    }

  public:
    OccupiedNoPath(NavigationGridGeometry grid, const PathRequest &request,
                   std::span<const Obstacle> terrain)
        : terrain_(terrain), occupied_(request.occupied) {
        constexpr size_t MaxObstacles = 512;
        if (request.segment_clear || occupied_.empty() || occupied_.size() > MaxObstacles ||
            terrain_.size() > MaxObstacles)
            return;
        key_ = {{Bits(grid.cell_m), Bits(grid.origin.x), Bits(grid.origin.y), Bits(grid.origin.z),
                 Bits(request.start.position.x), Bits(request.start.position.y), Bits(request.start.position.z),
                 Bits(request.start.yaw), Bits(request.goal.x), Bits(request.goal.y), Bits(request.goal.z),
                 Bits(request.footprint.width_m), Bits(request.footprint.depth_m),
                 Bits(request.arrival_yaw.value_or(0.f))},
                grid.width, grid.height, request.arrival_yaw.has_value(), request.prefer_direct,
                request.preserve_facing, request.face_travel, request.rolling_wheel};
        // The hash chooses a slot only. Matching requires the entire request and obstacle snapshot.
        uint32_t hash = 2166136261u;
        for (const auto bits : key_.coordinates)
            hash = (hash ^ bits ^ (bits >> 16)) * 16777619u;
        static thread_local std::array<Entry, 32> entries;
        entry_ = &entries[(hash ^ (hash >> 11) ^ (hash >> 21)) % entries.size()];
    }

    bool Hit() const {
        return entry_ && entry_->key == key_ &&
               std::ranges::equal(occupied_, entry_->occupied, SameBlock) &&
               std::ranges::equal(terrain_, entry_->terrain, SameObstacle);
    }

    void Remember() {
        if (entry_) {
            entry_->key.width = 0;
            entry_->occupied.assign(occupied_.begin(), occupied_.end());
            entry_->terrain.assign(terrain_.begin(), terrain_.end());
            entry_->key = key_;
        }
    }

  private:
    Key key_{};
    std::span<const Obstacle> terrain_;
    std::span<const FormationBlock> occupied_;
    Entry *entry_{};
};

class StaticReachability {
    struct Entry {
        int start;
        FormationFootprint size;
        bool face_travel;
        std::vector<uint64_t> reached;
        uint64_t last_used;
    };

    NavigationGridGeometry grid_{};
    std::vector<Obstacle> obstacles_;
    std::vector<Entry> entries_;
    uint64_t clock_{};

    auto Find(int start, FormationFootprint size, bool face_travel) {
        return std::ranges::find_if(entries_, [&](const Entry &entry) {
            return entry.start == start && entry.size.width_m == size.width_m &&
                   entry.size.depth_m == size.depth_m && entry.face_travel == face_travel;
        });
    }

  public:
    void UseMap(NavigationGridGeometry grid, const std::vector<Obstacle> &obstacles) {
        const auto same_obstacle = [](const Obstacle &a, const Obstacle &b) {
            return std::tie(a.min_x, a.min_y, a.max_x, a.max_y, a.feature, a.blocks_projectiles) ==
                   std::tie(b.min_x, b.min_y, b.max_x, b.max_y, b.feature, b.blocks_projectiles);
        };
        if (grid.cell_m == grid_.cell_m && grid.width == grid_.width &&
            grid.height == grid_.height && grid.origin == grid_.origin &&
            std::ranges::equal(obstacles, obstacles_, same_obstacle))
            return;
        grid_ = grid;
        obstacles_ = obstacles;
        entries_.clear();
    }

    std::optional<uint64_t> ReachableHeadings(int start, FormationFootprint size, int goal,
                                              bool face_travel) {
        const auto entry = Find(start, size, face_travel);
        if (entry == entries_.end())
            return std::nullopt;
        entry->last_used = ++clock_;
        // Each cell owns four consecutive bits, so a cell doesn't cross a word.
        return (entry->reached[goal / 64] >> (goal % 64)) & 0xfull;
    }

    void Remember(int start, FormationFootprint size, bool face_travel, std::span<const int> cost) {
        constexpr size_t MaxEntries = 8;
        if (Find(start, size, face_travel) != entries_.end())
            return;
        Entry coverage{start, size, face_travel, std::vector<uint64_t>((cost.size() + 63) / 64), ++clock_};
        for (size_t i = 0; i < cost.size(); ++i)
            if (cost[i] != std::numeric_limits<int>::max())
                coverage.reached[i / 64] |= uint64_t{1} << (i % 64);
        if (entries_.size() < MaxEntries)
            entries_.push_back(std::move(coverage));
        else
            *std::ranges::min_element(entries_, {}, &Entry::last_used) = std::move(coverage);
    }
};

bool ClearFormationBlocks(Pose from, Pose to, FormationFootprint footprint,
                          std::span<const FormationBlock> occupied) {
    if (occupied.empty())
        return true;
    // A turn projects a circular mover onto its starting axes. The resulting
    // conservative sweep can extend past that circle in world space. Keep room
    // for sqrt(2) times the summed half-extents before rejecting a distant block.
    const float scale = from.yaw == to.yaw ? .51f : .75f;
    const float padding = (footprint.width_m + footprint.depth_m) * scale + .001f;
    const bool can_bound = Finite(from) && Finite(to) && std::isfinite(padding);
    const float left = std::min(from.position.x, to.position.x) - padding;
    const float right = std::max(from.position.x, to.position.x) + padding;
    const float bottom = std::min(from.position.y, to.position.y) - padding;
    const float top = std::max(from.position.y, to.position.y) + padding;
    return std::none_of(occupied.begin(), occupied.end(), [&](const auto &block) {
        const float extent = (block.footprint.width_m + block.footprint.depth_m) * scale;
        const auto position = block.pose.position;
        if (can_bound && Finite(block.pose) && std::isfinite(extent) &&
            (position.x < left - extent || position.x > right + extent ||
             position.y < bottom - extent || position.y > top + extent))
            return false;
        return SweepLimit(from, to, footprint, block.pose, block.footprint) < .99999f ||
               RectanglesOverlap(to, footprint, block.pose, block.footprint);
    });
}
bool ClearTerrain(Pose from, Pose to, FormationFootprint footprint, const World &world,
                  float flight_height = 0.f) {
    return std::none_of(world.scenario.obstacles.begin(), world.scenario.obstacles.end(),
                        [&](const auto &area) {
        if (!TerrainBlocksMovement(area) || FlightClearsTerrain(flight_height, area, world))
            return false;
        const Pose obstacle{{(area.min_x + area.max_x) * .5f,
                             (area.min_y + area.max_y) * .5f, from.position.z}, 0.f};
        const FormationFootprint size{area.max_y - area.min_y, area.max_x - area.min_x};
        return SweepLimit(from, to, footprint, obstacle, size) < .99999f ||
               RectanglesOverlap(to, footprint, obstacle, size);
    });
}

bool ContainsSpecialGroundBody(const World &world, const RegimentState &r) {
    return std::ranges::any_of(r.units, [&](UnitId id) {
        const auto *unit = FindUnit(world, id);
        return unit && (unit->platform != BattlePlatform::None || unit->dragon_body_wound_limit || unit->time_skiff);
    });
}

bool QueuesAtCrossing(const World &world, const RegimentState &r, FormationFootprint size) {
    if (!UsesAlliedGroundPassage(world, r))
        return false;
    // At a bridge approach the existing lane recovery lets the occupied crossing clear first.
    // Plot the route through that lane even while the entering regiment is waiting on the bank.
    const float approach = std::max(size.depth_m, size.width_m);
    return std::ranges::any_of(world.scenario.obstacles, [&](const auto &area) {
        return TerrainIsCrossing(area) && TerrainAreaOverlaps(
            area, r.pose, .5f * size.depth_m + approach, .5f * size.width_m + approach);
    }) && !ContainsSpecialGroundBody(world, r);
}

std::vector<FormationBlock> FormationBlocks(const World &world, const RegimentState &moving,
                                            RegimentId padded = {}, RegimentId excluded = {},
                                            bool ram_escort = false,
                                            const RegimentState *ground_march = nullptr,
                                            std::optional<Pose> march_goal = {}) {
    std::vector<FormationBlock> occupied;
    for (const auto &regiment : world.regiments)
        if (regiment.id != moving.id && regiment.id != excluded && !regiment.units.empty() &&
            !FlightSeparates(moving, regiment) && (!ram_escort || moving.team != regiment.team)) {
            if (march_goal && VacatesMarchLane(world, moving, *march_goal, regiment))
                continue;
            auto footprint = Footprint(regiment);
            if (ground_march && regiment.team == ground_march->team &&
                (CanPassAlliedFormation(world, *ground_march, regiment) ||
                 QueuesAtCrossing(world, regiment, footprint)))
                continue;
            if (regiment.id == padded) {
                footprint.width_m += 3.6f;
                footprint.depth_m += 3.6f;
            }
            occupied.push_back({regiment.pose, footprint});
        }
    return occupied;
}

bool HighFlight(const RegimentState &regiment) {
    return regiment.flight_capable && regiment.pose.position.z >= 5.f;
}

PathResult FindFlightRoute(const World &world, const RegimentState &moving, Vec3 goal,
                           std::optional<float> facing, bool preserve_facing = false) {
    const float height = moving.pose.position.z;
    const auto size = Footprint(moving);
    const auto occupied = FormationBlocks(world, moving);
    goal.z = height;
    const auto inside_field = [&](Pose pose) {
        if (!world.scenario.field_bounds)
            return true;
        const auto limit = TerrainFieldInset(*world.scenario.field_bounds, pose.yaw,
                                             size.depth_m * .5f, size.width_m * .5f);
        return std::abs(pose.position.x) <= limit.x && std::abs(pose.position.y) <= limit.y;
    };
    const auto clear = [&](Pose a, Pose b) {
        return inside_field(b) && ClearTerrain(a, b, size, world, height);
    };
    auto route = FlatNavigationService{}.FindPath({moving.pose, goal, size, facing, occupied, true,
                                                   preserve_facing, clear, !preserve_facing});
    if (route.status == Status::Ok)
        return route;
    std::vector<Obstacle> tall;
    std::ranges::copy_if(world.scenario.obstacles, std::back_inserter(tall), [&](const auto &box) {
        return TerrainBlocksMovement(box) && !FlightClearsTerrain(height, box, world);
    });
    const auto at = moving.pose.position;
    const float margin = 30.f + std::max(size.width_m, size.depth_m);
    const float west = std::min(at.x, goal.x) - margin, south = std::min(at.y, goal.y) - margin;
    const auto cells = [margin](float a, float b) {
        return uint32_t(std::clamp(std::ceil((std::abs(a - b) + 2.f * margin) / 2.f), 2.f, 1024.f));
    };
    GridNavigationService air(std::move(tall), 2.f, cells(at.x, goal.x), cells(at.y, goal.y),
                              {west, south, height});
    route = air.FindPath({moving.pose, goal, size, facing, occupied, true,
                          preserve_facing, clear, !preserve_facing});
    for (auto &point : route.waypoints)
        point.position.z = height;
    return route;
}

std::function<bool(Pose, Pose)> HillConstraint(const World &world, const RegimentState &moving) {
    if (!world.scenario.hill || moving.units.empty() || HighFlight(moving))
        return {};
    const auto *unit = FindUnit(world, moving.units.front());
    if (!unit || unit->troop != UnitTroop::Mounted)
        return {};
    return [hill = *world.scenario.hill](Pose a, Pose b) {
        return HillSegmentPassable(hill, a.position, b.position, UnitTroop::Mounted);
    };
}

std::array<Pose, 3> TravelLeg(Pose from, Vec3 to, std::optional<float> arrival_yaw) {
    const auto delta = to - from.position;
    const float yaw = std::hypot(delta.x, delta.y) > .00001f ? std::atan2(delta.y, delta.x) : from.yaw;
    return {Pose{from.position, yaw}, Pose{to, yaw}, Pose{to, arrival_yaw.value_or(yaw)}};
}

bool TravelLegClear(Pose from, const std::array<Pose, 3> &leg, const auto &traversable) {
    for (const auto &pose : leg) {
        if (from != pose && !traversable(from, pose))
            return false;
        from = pose;
    }
    return true;
}

void AppendTravelLeg(std::vector<Pose> &waypoints, Pose from, const std::array<Pose, 3> &leg) {
    for (const auto &pose : leg)
        if (pose != from) {
            waypoints.push_back(pose);
            from = pose;
        }
}

std::vector<Pose> SmoothGridRoute(Pose start, std::span<const Pose> route, bool face_travel,
                                 bool preserve_facing, const auto &traversable) {
    constexpr size_t Lookahead = 48;
    std::vector<Pose> result;
    Pose from = start;
    Pose grid_pose = start;
    for (size_t next = 0; next < route.size();) {
        bool shortened = false;
        for (size_t ahead = std::min(next + Lookahead, route.size() - 1); ahead > next; --ahead) {
            const auto to = route[ahead];
            if (from.position == to.position || (preserve_facing && from.yaw != to.yaw))
                continue;
            const auto leg = face_travel ? TravelLeg(from, to.position, to.yaw)
                : std::array{from, Pose{to.position, from.yaw}, to};
            if (!TravelLegClear(from, leg, traversable))
                continue;

            // The original heading is available if the next shortcut cannot
            // start here. Defer that turn until we know it is actually needed.
            AppendTravelLeg(result, from, {leg[0], leg[1], leg[1]});
            from = leg[1];
            grid_pose = to;
            next = ahead + 1;
            shortened = true;
            break;
        }
        if (!shortened) {
            if (from != grid_pose)
                result.push_back(grid_pose);
            grid_pose = route[next++];
            if (result.empty() || result.back() != grid_pose)
                result.push_back(grid_pose);
            from = grid_pose;
        }
    }
    if (result.empty() || result.back() != grid_pose)
        result.push_back(grid_pose);
    return result;
}

void RelaxFixedFacingRoute(Pose start, std::vector<Pose> &route, const auto &traversable) {
    // The local lookahead may leave two simplified runs where one straight
    // segment fits. Check visibility again on the reduced route.
    size_t kept = 0;
    for (const auto point : route) {
        while (kept > 0) {
            const auto before = kept > 1 ? route[kept - 2] : start;
            if (before.yaw != route[kept - 1].yaw || before.yaw != point.yaw || !traversable(before, point))
                break;
            --kept;
        }
        route[kept++] = point;
    }
    route.resize(kept);

    // A bend can be visible from both neighbors and still sit far from the
    // blocker. Move it inward while keeping both new segments passable.
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t i = 0; i + 1 < route.size(); ++i) {
            const auto before = i == 0 ? start : route[i - 1];
            auto &bend = route[i];
            const auto after = route[i + 1];
            if (before.yaw != bend.yaw || after.yaw != bend.yaw ||
                before.position.z != bend.position.z || after.position.z != bend.position.z)
                continue;
            const auto length = [&](Vec3 point) {
                return Distance(before.position, point) + Distance(point, after.position);
            };
            const auto midpoint = before.position + (after.position - before.position) * .5f;
            for (const auto target : {midpoint, before.position, after.position}) {
                const auto initial = bend.position;
                if (length(target) >= length(initial) - .01f)
                    continue;
                float clear = 0.f, blocked = 1.f;
                for (int probe = 0; probe < 8; ++probe) {
                    const float fraction = (clear + blocked) * .5f;
                    const Pose candidate{initial + (target - initial) * fraction, bend.yaw};
                    if (traversable(before, candidate) && traversable(candidate, after)) {
                        clear = fraction;
                        bend = candidate;
                    } else {
                        blocked = fraction;
                    }
                }
            }
        }
    }
}

PathResult DirectPath(const PathRequest &request, const auto &traversable) {
    if (request.rolling_wheel && !request.preserve_facing && !request.face_travel) {
        const auto delta = request.goal - request.start.position;
        const float distance = std::hypot(delta.x, delta.y);
        if (distance > .25f) {
            const float travel = std::atan2(delta.y, delta.x);
            const float radius = std::hypot(request.footprint.width_m, request.footprint.depth_m) * .5f;
            const float end_yaw = request.arrival_yaw.value_or(travel);
            const float entry_turn = std::abs(std::remainder(travel - request.start.yaw, 2 * Pi));
            const float exit_turn = std::abs(std::remainder(end_yaw - travel, 2 * Pi));
            const float entry = std::min(distance * .45f, radius * entry_turn);
            const float exit = std::min(distance * .45f, radius * exit_turn);
            // Keep the middle of a long march straight and test the full wheels at both ends.
            const std::array legs{
                Pose{request.start.position + delta * (entry / distance), travel},
                Pose{request.goal - delta * (exit / distance), travel},
                Pose{request.goal, end_yaw}};
            // Backing out of a lane can keep the existing frontage. Do not prescribe
            // a near-about-face that cannot be executed as a travelling wheel.
            if (entry_turn < Pi * .6f && exit_turn < Pi * .6f &&
                TravelLegClear(request.start, legs, traversable)) {
                PathResult route;
                AppendTravelLeg(route.waypoints, request.start, legs);
                return route;
            }
        }
    }
    if (request.face_travel && !request.preserve_facing) {
        const auto leg = TravelLeg(request.start, request.goal, request.arrival_yaw);
        if (!TravelLegClear(request.start, leg, traversable) ||
            (leg.back() == request.start && !traversable(request.start, request.start)))
            return {Status::NoPath, {}};
        PathResult path;
        AppendTravelLeg(path.waypoints, request.start, leg);
        if (path.waypoints.empty())
            path.waypoints.push_back(request.start);
        return path;
    }
    const Pose arrival{request.goal, request.arrival_yaw.value_or(request.start.yaw)};
    const Pose turn_first{request.start.position, arrival.yaw};
    if (turn_first != request.start && traversable(request.start, turn_first) &&
        traversable(turn_first, arrival))
        return {Status::Ok, {turn_first, arrival}};

    if (request.preserve_facing && turn_first != request.start)
        return {Status::NoPath, {}};

    const Pose approach{request.goal, request.start.yaw};
    if (!traversable(request.start, approach) || !traversable(approach, arrival))
        return {Status::NoPath, {}};
    if (approach == arrival)
        return {Status::Ok, {arrival}};
    return {Status::Ok, {approach, arrival}};
}

float FlankStagingDistance(FormationFootprint size) {
    const float turn_padding = (std::hypot(size.width_m, size.depth_m) - size.depth_m) * .5f;
    return 2.2f + turn_padding;
}

bool HasSinenaSpan(const Scenario &scenario) {
    const auto &field = scenario.field_bounds;
    if (!field || field->half_width_m <= SinenaBridgeHalfLength ||
        field->half_height_m <= SinenaBridgeHalfWidth || scenario.fortress)
        return false;
    bool south = false, north = false;
    for (const auto &box : scenario.obstacles) {
        if (box.feature != TerrainFeature::River || box.min_x != -SinenaBridgeHalfLength ||
            box.max_x != SinenaBridgeHalfLength)
            continue;
        south |= box.min_y <= -field->half_height_m && box.max_y == -SinenaBridgeHalfWidth;
        north |= box.max_y >= field->half_height_m && box.min_y == SinenaBridgeHalfWidth;
    }
    return south && north;
}

bool HasStockSinenaTopology(const Scenario &scenario) {
    // HasSinenaSpan already matched the two river banks against this field's bounds.
    const auto count = size_t(std::ranges::count_if(scenario.obstacles, TerrainBlocksMovement));
    if (count == 2)
        return true;
    static const auto stock = MarchObstacles(MarchTerrain::SinenaBridge, {300, 160});
    return count == stock.size() && std::ranges::all_of(stock, [&](const Obstacle &area) {
        return area.feature == TerrainFeature::River || std::ranges::find(scenario.obstacles, area) != scenario.obstacles.end();
    });
}

float SinenaApron(float radius) {
    // Leave room to change lanes outside the footprint of the end towers.
    return SinenaWatchtowers.front().center.x + SinenaWatchtowers.front().radius_m + radius;
}

bool UsesSinenaLanes(Vec3 start, Vec3 goal, float radius) {
    const bool same_bank = (start.x >= SinenaBridgeHalfLength && goal.x >= SinenaBridgeHalfLength) ||
                           (start.x <= -SinenaBridgeHalfLength && goal.x <= -SinenaBridgeHalfLength);
    if (!same_bank)
        return true;
    const float limit = SinenaBridgeHalfWidth + radius;
    return std::min(std::abs(start.x), std::abs(goal.x)) <= SinenaApron(radius) &&
           std::min(start.y, goal.y) <= limit && std::max(start.y, goal.y) >= -limit;
}

bool SinenaSweepClear(const World &world, Pose from, Pose to, FormationFootprint size, float radius) {
    const bool turns = std::abs(std::remainder(to.yaw - from.yaw, 2 * Pi)) > .00001f;
    const auto &bounds = *world.scenario.field_bounds;
    const auto inside = [&](Pose pose) {
        const auto limit = turns ? Vec3{bounds.half_width_m - radius, bounds.half_height_m - radius, 0.f} :
            TerrainFieldInset(bounds, pose.yaw, .5f * size.depth_m, .5f * size.width_m);
        return std::abs(pose.position.x) <= limit.x && std::abs(pose.position.y) <= limit.y;
    };
    if (!inside(from) || !inside(to))
        return false;
    if (turns && std::ranges::any_of(world.scenario.obstacles, [&](const Obstacle &box) {
            if (!TerrainBlocksMovement(box) || box.min_x > box.max_x || box.min_y > box.max_y)
                return false;
            const auto [x, y, z] = from.position;
            const float dx = x - std::clamp(x, box.min_x, box.max_x);
            const float dy = y - std::clamp(y, box.min_y, box.max_y);
            return dx * dx + dy * dy < radius * radius;
        }))
        return false;
    return ClearTerrain(from, to, size, world);
}

PathResult FindSinenaLane(const PathRequest &request, float radius, const auto &clear) {
    const Pose goal{request.goal, *request.arrival_yaw};
    if (!clear(goal, goal))
        return {Status::NoPath, {}};
    auto direct = DirectPath(request, clear);
    if (direct.status == Status::Ok)
        return direct;

    // The full-length river shoulders leave one corridor. Check a small set of
    // longitudinal lanes with bank and contact legs, even when troops block the span.
    const auto start = request.start;
    const float apron = SinenaApron(radius);
    const auto bank = [&](float x) {
        return std::abs(x) > SinenaBridgeHalfLength ?
            std::copysign(apron, x) : x;
    };
    const float entry = bank(start.position.x), exit = bank(goal.position.x);
    for (const float yaw : {start.yaw, goal.yaw, exit >= entry ? 0.f : Pi}) {
        const float side = .5f * (std::abs(std::sin(yaw)) * request.footprint.depth_m +
                                  std::abs(std::cos(yaw)) * request.footprint.width_m);
        const float room = SinenaBridgeHalfWidth - side - .05f;
        const Pose aligned{start.position, yaw};
        if (room < 0.f || (start != aligned && !clear(start, aligned)))
            continue;
        const auto lane_point = [&](float x, float y) { return Pose{{x, y, start.position.z}, yaw}; };
        const auto try_legs = [&](std::initializer_list<Pose> legs) {
            auto from = aligned;
            for (const auto point : legs) {
                if (from != point && !clear(from, point))
                    return PathResult{Status::NoPath, {}};
                from = point;
            }
            PathResult route;
            if (start != aligned)
                route.waypoints.push_back(aligned);
            from = aligned;
            for (const auto point : legs) {
                if (from != point)
                    route.waypoints.push_back(point);
                from = point;
            }
            return route;
        };
        const Pose approach{goal.position, yaw};
        for (const float y : {0.f, std::clamp(start.position.y, -room, room),
                              std::clamp(goal.position.y, -room, room), room * .45f, -room * .45f}) {
            auto route = try_legs({lane_point(entry, y), lane_point(exit, y), approach, goal});
            if (route.status == Status::Ok)
                return route;
            const bool skirts_entry = std::abs(start.position.x) > apron + .5f;
            const bool skirts_exit = std::abs(goal.position.x) > apron + .5f;
            if (!skirts_entry && !skirts_exit)
                continue;
            // Make room for a formation queued directly in front of the bridge mouth.
            const float edge = 6.f + side;
            for (const float bank_y : {std::copysign(edge, start.position.y + goal.position.y),
                                       -std::copysign(edge, start.position.y + goal.position.y)}) {
                const float entry_y = skirts_entry ? bank_y : y;
                const float exit_y = skirts_exit ? bank_y : y;
                route = try_legs({skirts_entry ? lane_point(start.position.x, entry_y) : aligned,
                                   lane_point(entry, entry_y), lane_point(entry, y), lane_point(exit, y),
                                   lane_point(exit, exit_y), skirts_exit ? lane_point(goal.position.x, exit_y) : approach,
                                   approach, goal});
                if (route.status == Status::Ok)
                    return route;
            }
        }
    }
    return {Status::NoPath, {}};
}
} // namespace

bool UsesPegasusMelee(const World &world, const RegimentState &regiment) {
    if (!regiment.flight_capable || regiment.units.empty())
        return false;
    const auto &lead = *FindUnit(world, regiment.units.front());
    return lead.cavalry != CavalryClass::None && IsHorseCavalry(lead) && !IsMountedArchery(lead);
}

std::optional<Pose> PegasusRearLanding(const World &world, const RegimentState &moving,
                                     const RegimentState &enemy) {
    if (moving.manual_flight_control || !UsesPegasusMelee(world, moving) || enemy.panic ||
        enemy.units.empty() || enemy.pose.position.z > FlightHeight(FlightAltitude::Low))
        return {};
    const auto archers = std::ranges::count_if(enemy.units, [&](UnitId id) {
        const auto &unit = *FindUnit(world, id);
        return unit.archer && !IsSiegeEngine(unit.platform) && (!unit.ammunition || unit.ammunition_remaining);
    });
    if (size_t(archers) <= enemy.units.size() / 2)
        return {};
    const auto footprint = Footprint(moving);
    const auto front = Forward(enemy.pose.yaw);
    const float separation = .5f * (footprint.depth_m + Footprint(enemy).depth_m) + 7.f;
    Pose landing{enemy.pose.position - front * separation, enemy.pose.yaw};
    landing.position.z = 0.f;
    if (world.scenario.field_bounds) {
        const auto bounds = TerrainFieldInset(*world.scenario.field_bounds, landing.yaw,
                                              footprint.depth_m * .5f, footprint.width_m * .5f);
        if (std::abs(landing.position.x) > bounds.x || std::abs(landing.position.y) > bounds.y)
            return {};
    }
    if (!FormationTerrainFits(world, landing, footprint) || (world.scenario.hill &&
        !HillSegmentPassable(*world.scenario.hill, landing.position, landing.position, UnitTroop::Mounted)))
        return {};
    for (const auto &other : world.regiments)
        if (other.id != moving.id && !other.units.empty() && other.pose.position.z <= 2.5f &&
            RectanglesOverlap(landing, footprint, other.pose, Footprint(other)))
            return {};
    return landing;
}

namespace {
PathResult PlanFlankRoute(const NavigationService &navigation, const World &world,
                          const RegimentState &moving, Pose goal,
                          std::span<const FormationBlock> occupied,
                          std::span<const FormationBlock> padded, bool observed) {
    const auto size = Footprint(moving);
    const float radius = std::hypot(size.width_m, size.depth_m) * .5f;
    const bool sinena = !moving.wall_detachment && size.width_m > 0.f && size.depth_m > 0.f &&
        moving.pose.position.z == goal.position.z && HasSinenaSpan(world.scenario) &&
        UsesSinenaLanes(moving.pose.position, goal.position, radius) && HasStockSinenaTopology(world.scenario);
    const bool has_fire_wall = std::ranges::any_of(world.magic_effects, [](const MagicEffectState &effect) {
        return effect.spell == SpellKind::BookFireWall;
    });
    auto segment_clear = HillConstraint(world, moving);
    if (has_fire_wall)
        segment_clear = [&, slope = std::move(segment_clear)](Pose from, Pose to) {
            return (!slope || slope(from, to)) && FireWallMovementLimit(world, from, to, size) >= .99999f;
        };
    const auto terrain = [&](Pose from, Pose to) {
        return (!segment_clear || segment_clear(from, to)) &&
            (sinena ? SinenaSweepClear(world, from, to, size, radius) : ClearTerrain(from, to, size, world));
    };
    const auto clear = [&](Pose from, Pose to) {
        return ClearFormationBlocks(from, to, size, occupied) && terrain(from, to);
    };
    const auto forward = Forward(goal.yaw);
    const auto difference = goal.position - moving.pose.position;
    if (std::abs(std::remainder(moving.pose.yaw - goal.yaw, 2 * Pi)) < .001f &&
        Dot(difference, forward) >= -.05f && std::abs(Dot(difference, Right(goal.yaw))) < .05f &&
        clear(moving.pose, goal))
        return {Status::Ok, {goal}};

    // Finish the turn beyond the melee reach, then enter contact head-on from the side.
    const Pose staging{goal.position - forward * FlankStagingDistance(size), goal.yaw};
    if (!clear(staging, goal))
        return {Status::NoPath, {}};
    const auto padded_clear = [&](Pose from, Pose to) {
        return ClearFormationBlocks(from, to, size, padded) && terrain(from, to);
    };
    PathResult best{Status::NoPath, {}};
    float best_length = std::numeric_limits<float>::infinity();
    // The grid already sweeps those same terrain obstacles through its spatial
    // index. Keep the world sweep for custom services or a different terrain map.
    const bool grid_covers_terrain = observed && !sinena && navigation.MatchesTerrain(world.scenario.obstacles);
    const auto constraint = observed && !grid_covers_terrain
        ? std::function<bool(Pose, Pose)>(terrain) : segment_clear;
    constexpr uint32_t ObservedExpansionLimit = 384;
    const auto right = Right(goal.yaw);
    const float turn_clearance = .5f * (std::hypot(size.width_m, size.depth_m) - size.width_m) + 1.f;
    const float toward_mover = Dot(moving.pose.position - staging.position, right) >= 0.f ? 1.f : -1.f;
    for (const float shift : {0.f, turn_clearance * toward_mover, -turn_clearance * toward_mover}) {
        // A bank may leave enough room to pass in formation but too little room to turn.
        const Pose turn{staging.position + right * shift, staging.yaw};
        if (!clear(turn, staging))
            continue;
        PathRequest request{moving.pose, turn.position, size, turn.yaw, padded,
                            world.scenario.rules.adaptive_battle || observed, false, constraint};
        if (observed)
            request.search_expansion_limit = ObservedExpansionLimit;
        auto route = sinena ? FindSinenaLane(request, radius, padded_clear) : navigation.FindPath(request);
        if (sinena && has_fire_wall && route.status == Status::NoPath)
            route = navigation.FindPath(request);
        if (route.status != Status::Ok)
            continue;
        if (shift != 0.f)
            route.waypoints.push_back(staging);
        route.waypoints.push_back(goal);
        float length = 0.f;
        Vec3 position = moving.pose.position;
        for (const auto &waypoint : route.waypoints) {
            length += Distance(position, waypoint.position);
            position = waypoint.position;
        }
        if (length < best_length) {
            best = std::move(route);
            best_length = length;
        }
        if (best_length <= Distance(moving.pose.position, goal.position) + 4.f)
            break;
    }
    return best;
}

} // namespace

PathResult FindFlankRoute(const NavigationService &navigation, const World &world,
                          const RegimentState &moving, Pose goal, RegimentId target) {
    if (HighFlight(moving))
        return FindFlightRoute(world, moving, goal.position, goal.yaw);
    const auto occupied = FormationBlocks(world, moving);
    const auto padded = FormationBlocks(world, moving, target);
    return PlanFlankRoute(navigation, world, moving, goal, occupied, padded, false);
}

PathResult FindObservedFlankRoute(const NavigationService &navigation, const World &world,
                                 const RegimentState &moving, Pose goal,
                                 std::span<const FormationBlock> occupied,
                                 std::span<const FormationBlock> padded) {
    return PlanFlankRoute(navigation, world, moving, goal, occupied, padded, true);
}

PathResult FindAttackRoute(const NavigationService &navigation, const World &world,
                           const RegimentState &moving, Pose observed_enemy, RegimentId enemy_id) {
    const auto *enemy = FindRegiment(world, enemy_id);
    if (!enemy || enemy->units.empty() || enemy->team == moving.team || !Finite(observed_enemy))
        return {Status::NoPath, {}};
    const auto enemy_size = Footprint(*enemy);
    const auto moving_size = Footprint(moving);
    const auto offset = moving.pose.position - observed_enemy.position;
    if (HighFlight(moving) && FlightSeparates(moving, *enemy))
        return FindFlightRoute(world, moving, observed_enemy.position, observed_enemy.yaw);
    if (!moving.flight_capable && !moving.wall_detachment && enemy->wall_detachment && enemy->speed == 0.f &&
        std::abs(moving.pose.position.z - enemy->pose.position.z) > 5.f && HasSinenaSpan(world.scenario))
        return {Status::NoPath, {}};
    if (world.scenario.rules.regiment_tactics && !moving.units.empty() &&
        FindUnit(world, moving.units.front())->platform == BattlePlatform::ScythedChariot) {
        const auto forward = Forward(observed_enemy.yaw);
        const auto right = Right(observed_enemy.yaw);
        const auto occupied = FormationBlocks(world, moving);
        const auto slope = HillConstraint(world, moving);
        const auto sweep = [&](Vec3 normal, Vec3 axis, float span, float length) -> PathResult {
            const float side = Dot(offset, normal) < 0.f ? -1.f : 1.f;
            const auto travel = axis * (Dot(offset, axis) >= 0.f ? -1.f : 1.f);
            const float edge = .5f * (length + moving_size.depth_m);
            const float yaw = std::atan2(travel.y, travel.x);
            for (const float bank : {side, -side}) {
                const auto lane = observed_enemy.position + normal * bank *
                    (.5f * (span + moving_size.width_m) + .16f);
                const Pose entry{lane - travel * (edge + 6.5f), yaw};
                const Pose exit{lane + travel * (edge + 4.f), yaw};
                if ((slope && !slope(entry, exit)) ||
                    !ClearTerrain(entry, exit, moving_size, world) ||
                    !ClearFormationBlocks(entry, exit, moving_size, occupied) ||
                    TerrainForbidsCharge(entry.position, exit.position, world.scenario.obstacles, true))
                    continue;
                auto route = navigation.FindPath({moving.pose, entry.position, moving_size, yaw,
                                                   occupied, true, false, slope, true});
                if (route.status == Status::Ok) {
                    route.waypoints.push_back(exit);
                    return route;
                }
            }
            return {Status::NoPath, {}};
        };
        auto flank = sweep(right, forward, enemy_size.width_m, enemy_size.depth_m);
        if (flank.status == Status::Ok)
            return flank;
        // A chariot can also rake the leading or trailing files across their frontage.
        return sweep(forward, right, enemy_size.depth_m, enemy_size.width_m);
    }
    // Sweep the actual front through the observed ranks. Projecting the enemy's
    // entire depth onto our heading would stop short of an oblique line.
    const auto heading = Forward(moving.pose.yaw);
    const float ahead = -Dot(offset, heading);
    if (ahead > 0.f && !moving.wall_detachment && !moving.flight_capable &&
        !moving.fortress_transit && moving.pose.position.z == observed_enemy.position.z &&
        !ContainsSpecialGroundBody(world, moving)) {
        const float reach = ahead + std::hypot(enemy_size.width_m, enemy_size.depth_m);
        const Pose beyond{moving.pose.position + heading * reach, moving.pose.yaw};
        const float hit = SweepLimit(moving.pose, beyond, moving_size, observed_enemy, enemy_size);
        if (hit < 1.f) {
            const float distance = std::max(0.f, hit * reach - .4f);
            const Pose contact{moving.pose.position + heading * distance, moving.pose.yaw};
            if (ClearTerrain(moving.pose, contact, moving_size, world) &&
                FormationRouteSegmentClear(world, moving, contact)) {
                auto direct = FindFormationRoute(navigation, world, moving, contact, true);
                if (direct.status == Status::Ok && direct.waypoints.size() == 1 &&
                    direct.waypoints.front() == contact)
                    return direct;
            }
        }
    }
    if (world.scenario.rules.tactical_command && !world.scenario.fortress && !moving.wall_detachment &&
        !moving.flight_capable && !moving.fortress_transit && !ContainsSpecialGroundBody(world, moving) &&
        observed_enemy.position.z == moving.pose.position.z) {
        struct Approach {
            Pose end;
            float cost;
        };
        std::vector<Approach> approaches;
        const auto forward = Forward(observed_enemy.yaw);
        const auto right = Right(observed_enemy.yaw);
        const auto append = [&](Vec3 normal, Vec3 tangent, float depth, float frontage) {
            const float edge = .5f * (depth + moving_size.depth_m);
            const float distance = Dot(offset, normal);
            if (distance + .02f < edge)
                return;
            // Keep the lane that reaches the near files. Either wing can be the
            // first to strike a longer line, even with its centre well off axis.
            const float overlap = std::min({moving_size.width_m, frontage, moving.formation.spacing_m});
            const float limit = .5f * (frontage + moving_size.width_m) - overlap;
            const float lateral = std::clamp(Dot(offset, tangent), -limit, limit);
            const Pose contact{observed_enemy.position + normal * std::min(distance, edge + .12f) +
                                   tangent * lateral,
                               std::atan2(-normal.y, -normal.x)};
            const float rotation = std::abs(std::remainder(contact.yaw - moving.pose.yaw, 2 * Pi));
            const float cost = Distance(moving.pose.position, contact.position) +
                .25f * rotation * std::hypot(moving_size.width_m, moving_size.depth_m);
            approaches.push_back({contact, cost});
        };
        append(forward, right, enemy_size.depth_m, enemy_size.width_m);
        append(forward * -1.f, right, enemy_size.depth_m, enemy_size.width_m);
        append(right, forward, enemy_size.width_m, enemy_size.depth_m);
        append(right * -1.f, forward, enemy_size.width_m, enemy_size.depth_m);
        std::stable_sort(approaches.begin(), approaches.end(),
            [](const Approach &a, const Approach &b) { return a.cost < b.cost; });
        const auto slope = HillConstraint(world, moving);
        const auto occupied = FormationBlocks(world, moving);
        const auto clear = [&](Pose from, Pose to) {
            if (world.scenario.field_bounds) {
                const auto inset = TerrainFieldInset(*world.scenario.field_bounds, to.yaw,
                    moving_size.depth_m * .5f, moving_size.width_m * .5f);
                if (std::abs(to.position.x) > inset.x || std::abs(to.position.y) > inset.y)
                    return false;
            }
            return (!slope || slope(from, to)) && ClearTerrain(from, to, moving_size, world) &&
                ClearFormationBlocks(from, to, moving_size, occupied) &&
                (world.magic_effects.empty() || FireWallMovementLimit(world, from, to, moving_size) >= .99999f);
        };
        for (const auto &approach : approaches) {
            auto route = DirectPath({.start = moving.pose, .goal = approach.end.position,
                .footprint = moving_size, .arrival_yaw = approach.end.yaw, .prefer_direct = true,
                .rolling_wheel = true}, clear);
            if (route.status == Status::Ok)
                return route;
        }
    }
    std::array<float, 4> sides{0.f, Pi / 2, Pi, -Pi / 2};
    std::stable_sort(sides.begin(), sides.end(), [&](float a, float b) {
        return Dot(offset, Forward(a)) > Dot(offset, Forward(b));
    });
    for (const float away : sides) {
        const auto normal = Forward(away);
        const auto enemy_extent = [&](Vec3 axis) {
            return .5f * (std::abs(Dot(axis, Forward(observed_enemy.yaw))) * enemy_size.depth_m +
                          std::abs(Dot(axis, Right(observed_enemy.yaw))) * enemy_size.width_m);
        };
        const float separation = enemy_extent(normal) + .5f * moving_size.depth_m + .4f;
        const Pose approach{observed_enemy.position + normal * separation, away + Pi};
        if (away == sides.front()) {
            const Pose straight{approach.position, moving.pose.yaw};
            const bool ally_yielding = std::any_of(world.regiments.begin(), world.regiments.end(),
                [&](const auto &ally) {
                    return ally.id != moving.id && ally.team == moving.team && !ally.units.empty() &&
                           (ally.ai_action == OrderType::Withdraw || ally.ai_action == OrderType::Rally) &&
                           SweepLimit(moving.pose, straight, moving_size, ally.pose, Footprint(ally)) <
                               .99999f;
                });
            // The relief unit can take the short lane as soon as its ally yields it.
            if (ally_yielding)
                return {Status::NoPath, {}};

            const float distance = Dot(offset, normal);
            if (distance <= separation + FlankStagingDistance(moving_size) &&
                UsesLinearInfantry(world, moving) && !IsLinearFiringLine(moving)) {
                // A column already inside the staging distance can dress along the front it reached.
                // Keep its lane when it fits opposite the target and advance only as far as contact.
                const auto lateral = Right(away);
                const float lane_limit = std::max(0.f, enemy_extent(lateral) - .5f * moving_size.width_m);
                const float lane = std::clamp(Dot(offset, lateral), -lane_limit, lane_limit);
                const Pose contact{observed_enemy.position + normal * std::min(distance, separation) +
                                       lateral * lane,
                                   std::remainder(approach.yaw, 2 * Pi)};
                auto direct = FindFormationRoute(navigation, world, moving, contact, true);
                if (direct.status == Status::Ok &&
                    std::ranges::all_of(direct.waypoints, [&](Pose point) {
                        return point.position == moving.pose.position || point.position == contact.position;
                    }))
                    return direct;
            }
        }
        auto route = FindFlankRoute(navigation, world, moving, approach, enemy_id);
        if (route.status == Status::Ok)
            return route;
    }
    return {Status::NoPath, {}};
}

namespace {
PathResult FindGroundSupportRoute(const NavigationService &navigation, const World &world,
                                  const RegimentState &moving, Vec3 goal,
                                  std::span<const FormationBlock> occupied) {
    const auto slope = HillConstraint(world, moving);
    const auto footprint = Footprint(moving);
    PathRequest request{moving.pose, goal, footprint, std::nullopt, occupied,
                        world.scenario.rules.adaptive_battle, false, slope};
    auto route = navigation.FindPath(request);
    const auto &lane = moving.march_lane;
    if (route.status == Status::NoPath && world.scenario.rules.meeting_engagement && lane &&
        lane->detour.empty() && lane->recovery_attempts == MarchLane::MaxAttempts) {
        // The occupied grid cell may lie just across the obstruction from the swept pose.
        // Make a short physical move before re-entering the grid.
        const auto back = Forward(moving.pose.yaw) * -1.f;
        const auto right = Right(moving.pose.yaw);
        for (const float reach : {1.f, 2.f}) {
            for (const float side : {0.f, .5f, -.5f}) {
                const Pose nearby{moving.pose.position + (back + right * side) * reach, moving.pose.yaw};
                if ((slope && !slope(moving.pose, nearby)) ||
                    !ClearTerrain(moving.pose, nearby, footprint, world) ||
                    !ClearFormationBlocks(moving.pose, nearby, footprint, occupied))
                    continue;
                request.start = nearby;
                route = navigation.FindPath(request);
                if (route.status == Status::Ok) {
                    route.waypoints.insert(route.waypoints.begin(), nearby);
                    break;
                }
            }
            if (route.status == Status::Ok)
                break;
        }
    }
    if (route.status != Status::Ok)
        return route;
    auto from = moving.pose;
    for (const auto waypoint : route.waypoints) {
        if ((slope && !slope(from, waypoint)) || !ClearTerrain(from, waypoint, footprint, world))
            return {Status::NoPath, {}};
        from = waypoint;
    }
    return route;
}
} // namespace

PathResult FindSupportRoute(const NavigationService &navigation, const World &world,
                            const RegimentState &moving, Vec3 goal, RegimentId excluded) {
    if (HighFlight(moving))
        return FindFlightRoute(world, moving, goal, std::nullopt);
    return FindGroundSupportRoute(navigation, world, moving, goal, FormationBlocks(world, moving, {}, excluded));
}

bool SupportTerrainUnreachable(const NavigationService &navigation, const World &world,
                               const RegimentState &moving, Vec3 goal) {
    if (HighFlight(moving) || FortressDeckMeleePath(world, goal, goal))
        return false;
    // Opening a different segment can change the route to a point, but it
    // cannot make a point inside unrelated, fixed terrain usable.
    if (!SiegeSegmentAt(world, goal) &&
        std::ranges::any_of(world.scenario.obstacles, [&](const auto &obstacle) {
            return TerrainBlocksMovement(obstacle) && TerrainAreaOverlaps(obstacle, {goal, 0.f}, 0.f, 0.f);
        }))
        return true;
    // A terrain-matching grid excludes temporary navigation overlays. An intact
    // siege segment may still open and create a route to the objective.
    if (!navigation.MatchesTerrain(world.scenario.obstacles) ||
        std::ranges::any_of(world.siege_segments, [](const auto &segment) { return segment.remaining_hits; }))
        return false;
    return FindGroundSupportRoute(navigation, world, moving, goal, {}).status == Status::NoPath;
}

namespace {
PathResult FindTurnPocket(const NavigationService &navigation, const World &world,
                          const RegimentState &moving, PathRequest request) {
    const auto &lane = moving.march_lane;
    if (!world.scenario.rules.regiment_tactics || moving.panic || !moving.order ||
        moving.order->type != OrderType::MoveTo || moving.order->status != OrderStatus::Active ||
        !lane || lane->order != moving.order->id || !lane->detour.empty() ||
        moving.waypoint >= moving.route.size() || moving.route[moving.waypoint] != lane->waypoint ||
        lane->recovery_attempts != MarchLane::MaxAttempts ||
        lane->stalled_seconds < MarchLane::StallSeconds)
        return {Status::NoPath, {}};

    const auto start = moving.pose;
    const float turn = std::remainder(lane->waypoint.yaw - start.yaw, 2.f * Pi);
    if (Distance(start.position, lane->waypoint.position) > .01f || std::abs(turn) < .01f)
        return {Status::NoPath, {}};
    const Pose next_turn{start.position, start.yaw + std::clamp(turn, -.02f, .02f)};
    const auto ally = std::ranges::find_if(world.regiments, [&](const auto &other) {
        return other.id != moving.id && other.team == moving.team && !other.units.empty() &&
               SweepLimit(start, next_turn, request.footprint, other.pose, Footprint(other)) < .99999f;
    });
    if (ally == world.regiments.end() || !ClearTerrain(start, next_turn, request.footprint, world))
        return {Status::NoPath, {}};

    const auto clear = [&](Pose from, Pose to) {
        if (const auto &bounds = world.scenario.field_bounds) {
            const auto inset = TerrainFieldInset(*bounds, to.yaw, request.footprint.depth_m * .5f,
                                                 request.footprint.width_m * .5f);
            if (std::abs(to.position.x) > inset.x || std::abs(to.position.y) > inset.y)
                return false;
        }
        return (!request.segment_clear || request.segment_clear(from, to)) &&
               ClearTerrain(from, to, request.footprint, world) &&
               ClearFormationBlocks(from, to, request.footprint, request.occupied);
    };
    const Pose arrival{request.goal, request.arrival_yaw.value_or(start.yaw)};
    if (!clear(arrival, arrival))
        return {Status::NoPath, {}};

    const auto gap = start.position - ally->pose.position;
    auto normal = Forward(ally->pose.yaw);
    auto tangent = Right(ally->pose.yaw);
    normal = normal * (Dot(normal, gap) < 0.f ? -1.f : 1.f);
    tangent = tangent * (Dot(tangent, gap) < 0.f ? -1.f : 1.f);
    int searches = 0;
    for (float reach : {2.f, 4.f, 8.f, 16.f})
        for (const auto direction : {normal, tangent}) {
            const Pose pocket{start.position + direction * reach, start.yaw};
            if (!clear(start, pocket))
                continue;
            if (searches++ == 4)
                return {Status::NoPath, {}};
            request.start = pocket;
            auto route = navigation.FindPath(request);
            if (route.status != Status::Ok || route.waypoints.empty() ||
                route.waypoints.back() != arrival)
                continue;
            auto from = pocket;
            bool valid = true;
            for (const auto waypoint : route.waypoints) {
                if (!clear(from, waypoint)) {
                    valid = false;
                    break;
                }
                from = waypoint;
            }
            if (!valid)
                continue;
            if (route.waypoints.front() != pocket)
                route.waypoints.insert(route.waypoints.begin(), pocket);
            return route;
        }
    return {Status::NoPath, {}};
}
} // namespace

const Obstacle *RedoubtInteriorAt(std::span<const Obstacle> terrain, Vec3 point) {
    for (const auto &area : terrain)
        if (area.feature == TerrainFeature::RedoubtInterior &&
            point.x >= area.min_x && point.x <= area.max_x &&
            point.y >= area.min_y && point.y <= area.max_y)
            return &area;
    return nullptr;
}

std::vector<Pose> FreeRedoubtStations(const Obstacle &area, Vec3 desired, FormationFootprint size,
                                      std::span<const FormationBlock> occupied, std::span<const Obstacle> terrain) {
    if (area.feature != TerrainFeature::RedoubtInterior || !Finite(desired) ||
        !std::isfinite(size.width_m) || !std::isfinite(size.depth_m) ||
        size.width_m <= 0.f || size.depth_m <= 0.f)
        return {};
    // At most three lines of three posts. Each cell has room for the formation and a clearance margin.
    const float depth = area.max_x - area.min_x, width = area.max_y - area.min_y;
    constexpr float clearance = .5f;
    if (!std::isfinite(depth) || !std::isfinite(width) ||
        !(depth >= size.depth_m + clearance && width >= size.width_m + clearance))
        return {};
    const int rows = int(std::min(3.f, depth / (size.depth_m + clearance)));
    const int files = int(std::min(3.f, width / (size.width_m + clearance)));
    std::vector<Pose> stations;
    stations.reserve(rows * files);
    for (int row = 0; row < rows; ++row)
        for (int file = 0; file < files; ++file) {
            const Pose pose{{area.min_x + depth * ((row + .5f) / rows),
                             area.min_y + width * ((file + .5f) / files), desired.z}, Pi};
            if (std::ranges::any_of(terrain, [&](const auto &obstacle) {
                    return TerrainBlocksMovement(obstacle) &&
                        TerrainAreaOverlaps(obstacle, pose, size.depth_m * .5f, size.width_m * .5f);
                })) continue;
            if (std::ranges::any_of(occupied, [&](const auto &other) {
                    return RectanglesOverlap(pose, {size.width_m + clearance, size.depth_m + clearance},
                                             other.pose, other.footprint);
                })) continue;
            stations.push_back(pose);
        }
    std::stable_sort(stations.begin(), stations.end(), [&](Pose a, Pose b) {
        return Distance(a.position, desired) < Distance(b.position, desired);
    });
    return stations;
}

std::optional<Pose> FindRedoubtStation(const Obstacle &area, Vec3 desired, FormationFootprint size,
                                       std::span<const FormationBlock> occupied, std::span<const Obstacle> terrain) {
    const auto stations = FreeRedoubtStations(area, desired, size, occupied, terrain);
    return stations.empty() ? std::nullopt : std::optional{stations.front()};
}

FormationFootprint RedoubtStationFootprint(const RegimentState &regiment, std::optional<uint32_t> columns) {
    const auto travelling = Footprint(regiment);
    if (!columns || regiment.units.empty()) return travelling;
    auto formation = regiment.formation;
    formation.shape = FormationShape::Rectangle;
    formation.columns = std::min(*columns, uint32_t(regiment.units.size()));
    const auto deployed = Footprint(formation, uint32_t(regiment.units.size()));
    return {std::max(travelling.width_m, deployed.width_m), std::max(travelling.depth_m, deployed.depth_m)};
}

namespace {
// U-shaped works have a continuous approach ramp across the front and an open rear.
// Other authored enclosures use the gaps in their actual collision geometry.
std::optional<FormationBlock> RedoubtFront(const Obstacle *interior, std::span<const Obstacle> terrain) {
    if (!interior) return std::nullopt;
    for (const auto &ramp : terrain) {
        if (ramp.feature != TerrainFeature::RedoubtRamp || ramp.min_y > interior->min_y ||
            ramp.max_y < interior->max_y) continue;
        const bool low = std::abs(ramp.max_x - interior->min_x) < .001f;
        const bool high = std::abs(ramp.min_x - interior->max_x) < .001f;
        if (low || high)
            return FormationBlock{{{low ? interior->min_x : interior->max_x,
                                    .5f * (interior->min_y + interior->max_y), 0.f}, 0.f},
                                  {interior->max_y - interior->min_y, .01f}};
    }
    return std::nullopt;
}
} // namespace

void AddRedoubtApproachBarriers(std::span<const Obstacle> terrain, Vec3 start, Vec3 goal,
                               std::vector<FormationBlock> &blocks) {
    const auto *source = RedoubtInteriorAt(terrain, start);
    const auto *destination = RedoubtInteriorAt(terrain, goal);
    if (source == destination) return;
    for (const auto *area : {source, destination})
        if (const auto front = RedoubtFront(area, terrain))
            blocks.push_back(*front);
}

namespace {
PathResult FirstReachableStation(const NavigationService &navigation, const World &world,
                                 const RegimentState &moving, const Obstacle &area, Vec3 desired,
                                 std::span<const FormationBlock> occupied, std::optional<uint32_t> arrival_columns) {
    const auto stations = FreeRedoubtStations(area, desired, RedoubtStationFootprint(moving, arrival_columns),
                                              occupied, world.scenario.obstacles);
    for (const auto station : stations) {
        auto path = FindFormationRoute(navigation, world, moving, station);
        if (path.status != Status::Ok || path.waypoints.empty() ||
            Distance(path.waypoints.back().position, station.position) > .001f ||
            std::abs(std::remainder(path.waypoints.back().yaw - station.yaw, 2.f * Pi)) > .001f) continue;
        if (arrival_columns) {
            RegimentState deployed;
            deployed.id = moving.id;
            deployed.pose = station;
            deployed.formation = moving.formation;
            deployed.formation.shape = FormationShape::Rectangle;
            deployed.formation.columns = std::min(*arrival_columns, uint32_t(moving.units.size()));
            deployed.units = moving.units;
            if (FindFormationRoute(navigation, world, deployed, station).status != Status::Ok ||
                !FormationRouteSegmentClear(world, deployed, station)) continue;
        }
        return path;
    }
    return {Status::NoPath, {}};
}
} // namespace

PathResult FindRedoubtRoute(const NavigationService &navigation, const World &world, const RegimentState &moving,
                            const Obstacle &area, Vec3 desired, std::span<const FormationBlock> reserved,
                            std::optional<uint32_t> arrival_columns) {
    std::vector<std::optional<Order>> assignments;
    assignments.reserve(world.regiments.size());
    for (const auto &regiment : world.regiments)
        assignments.push_back(regiment.order && regiment.order->status == OrderStatus::Active ? regiment.order
                                                                                               : std::nullopt);
    const auto occupied_for = [&](const RegimentState &regiment) {
        auto occupied = FormationBlocks(world, regiment);
        for (size_t i = 0; i < assignments.size(); ++i) {
            const auto &other = world.regiments[i];
            const auto &order = assignments[i];
            if (other.id != regiment.id && !other.units.empty() && order && order->type == OrderType::MoveTo &&
                RedoubtInteriorAt(std::span{&area, 1}, order->point))
                occupied.push_back({{order->point, order->facing.value_or(Pi)}, RedoubtStationFootprint(other, order->move_columns)});
        }
        return occupied;
    };
    // Project the courier queue in delivery order so a second preview sees the post the first order can reach.
    auto pending = world.pending_orders;
    std::ranges::sort(pending, [](const Order &a, const Order &b) {
        return std::tie(a.delivery_tick, a.id) < std::tie(b.delivery_tick, b.id);
    });
    for (auto &order : pending) {
        const auto *recipient = FindRegiment(world, order.recipient);
        const auto delivery = std::max(world.tick, order.delivery_tick);
        if (!recipient || recipient->units.empty() || (order.expiry_tick && order.expiry_tick <= delivery)) continue;
        auto &assignment = assignments[recipient - world.regiments.data()];
        if (assignment && assignment->priority > order.priority &&
            (!assignment->expiry_tick || assignment->expiry_tick > delivery)) continue;
        if (order.player_direct && order.type == OrderType::MoveTo && RedoubtInteriorAt(std::span{&area, 1}, order.point)) {
            auto path = FirstReachableStation(navigation, world, *recipient, area, order.point,
                                              occupied_for(*recipient), order.move_columns);
            if (path.status != Status::Ok) continue;
            order.point = path.waypoints.back().position;
            order.facing = path.waypoints.back().yaw;
        }
        assignment = order;
    }
    auto occupied = occupied_for(moving);
    occupied.insert(occupied.end(), reserved.begin(), reserved.end());
    return FirstReachableStation(navigation, world, moving, area, desired, occupied, arrival_columns);
}

bool UsesAlliedGroundPassage(const World &world, const RegimentState &r, bool rejoining) {
    return r.order && r.order->type == OrderType::MoveTo && !r.order->maneuver_group &&
           (r.order->status == OrderStatus::Active || (rejoining && r.order->status == OrderStatus::Completed)) &&
           CanPlanAlliedGroundPassage(world, r, r.order->point);
}

bool CanPlanAlliedGroundPassage(const World &world, const RegimentState &r, Vec3 goal) {
    if (!world.scenario.rules.regiment_tactics || !world.scenario.rules.local_melee || r.units.empty() ||
        r.following_officer || r.panic || r.melee_engaged || r.wall_detachment || r.fortress_transit ||
        r.siege_assault_release || r.flight_capable || r.pose.position.z != 0.f || goal.z != 0.f ||
        RamHasTravelPriority(world, r.id))
        return false;
    const auto *lead = FindUnit(world, r.units.front());
    return lead && lead->platform == BattlePlatform::None && !lead->dragon_body_wound_limit && !lead->time_skiff;
}

bool CanPassAlliedFormation(const World &world, const RegimentState &moving, const RegimentState &other) {
    if (moving.team != other.team || other.units.empty() || other.wall_detachment || other.fortress_transit ||
        other.siege_assault_release || other.melee_engaged || other.pose.position.z != 0.f ||
        RamHasTravelPriority(world, other.id))
        return false;
    const auto *lead = FindUnit(world, other.units.front());
    if (!lead || lead->platform != BattlePlatform::None || lead->dragon_body_wound_limit || lead->time_skiff)
        return false;

    // Leave room for the incoming ranks and their individual sidesteps around the stationary ranks.
    const auto mover = Footprint(moving), occupant = Footprint(other);
    const float shoulder = .5f * std::hypot(mover.width_m, mover.depth_m) + moving.formation.spacing_m;
    const float depth = .5f * occupant.depth_m + shoulder;
    const float width = .5f * occupant.width_m + shoulder;
    const float extent = depth + width;
    const auto near_ranks = [&](const Obstacle &area) {
        return area.min_x < other.pose.position.x + extent && area.max_x > other.pose.position.x - extent &&
               area.min_y < other.pose.position.y + extent && area.max_y > other.pose.position.y - extent &&
               TerrainAreaOverlaps(area, other.pose, depth, width);
    };
    if (const auto &bounds = world.scenario.field_bounds) {
        const auto limit = TerrainFieldInset(*bounds, other.pose.yaw, depth, width);
        if (std::abs(other.pose.position.x) > limit.x || std::abs(other.pose.position.y) > limit.y)
            return false;
    }
    if (std::ranges::any_of(world.scenario.obstacles, [&](const auto &area) {
            return (TerrainBlocksMovement(area) || TerrainIsCrossing(area) ||
                    area.feature == TerrainFeature::RedoubtRamp || area.feature == TerrainFeature::RedoubtInterior) &&
                   near_ranks(area);
        }))
        return false;
    // Destroyed gate doors and breached wall spans disappear from movement obstacles.
    const bool clear_of_siege_works = std::ranges::none_of(world.scenario.siege_segments, [&](const auto &segment) {
        return near_ranks(segment.bounds);
    });
    return clear_of_siege_works && !ContainsSpecialGroundBody(world, moving) && !ContainsSpecialGroundBody(world, other);
}

bool VacatesMarchLane(const World &world, const RegimentState &moving, Pose goal, const RegimentState &other) {
    // Routed troops have no coherent frontage. Keep individual body collisions,
    // including enemy contact, without reserving the abandoned ranks.
    if (!other.panic && (!IsWithdrawing(other.ai_action) || other.melee_engaged ||
        other.waypoint >= other.route.size() || !world.scenario.rules.local_melee))
        return false;
    if (world.scenario.fortress || !world.scenario.siege_segments.empty())
        return false;
    if (other.wall_detachment || other.fortress_transit || other.flight_capable || other.siege_assault_release ||
        other.pose.position.z != 0.f || moving.pose.position.z != 0.f || moving.wall_detachment ||
        moving.fortress_transit || moving.flight_capable || ContainsSpecialGroundBody(world, other) ||
        ContainsSpecialGroundBody(world, moving))
        return false;
    if (other.panic)
        return true;
    // An orderly withdrawal still holds its ground until its current leg
    // leads out of this lane. Do not waive a unit coming towards the march.
    const Pose exit = other.route[other.waypoint];
    const auto step = exit.position - other.pose.position;
    const auto size = Footprint(moving), body = Footprint(other);
    return Length(step) > .01f && Dot(step, other.pose.position - moving.pose.position) >= 0.f &&
        SweepLimit(moving.pose, goal, size, exit, body) >= .99999f &&
        !RectanglesOverlap(goal, size, exit, body);
}

bool FormationMarchArrivalClear(const World &world, const RegimentState &moving, Pose goal) {
    const auto size = Footprint(moving);
    return std::ranges::none_of(world.regiments, [&](const auto &other) {
        return other.id != moving.id && !other.units.empty() && !FlightSeparates(moving, other) &&
               RectanglesOverlap(goal, size, other.pose, Footprint(other)) &&
               !VacatesMarchLane(world, moving, goal, other);
    });
}

namespace {
bool AlliedMarchClearsBoth(const World &world, const RegimentState &moving, Pose arrival, const RegimentState &other) {
    if (!other.order || other.order->status != OrderStatus::Active || other.order->type != OrderType::MoveTo ||
        other.panic || other.following_officer || other.waypoint >= other.route.size() ||
        !CanPassAlliedFormation(world, moving, other))
        return false;
    const auto size = Footprint(moving), other_size = Footprint(other);
    const auto exit = other.route.back();
    return exit.position == other.order->point && !RectanglesOverlap(arrival, size, exit, other_size) &&
           !RectanglesOverlap(moving.pose, size, exit, other_size);
}
} // namespace

bool CrossingAllyLeavesStation(const World &world, const RegimentState &moving, Pose arrival, const RegimentState &other) {
    // When two moving formations already share a lane, allow them to separate.
    // Recheck the outgoing leg during the wheel and march, including after a halt or reversal.
    if (!world.scenario.field_bounds || world.scenario.fortress || !world.scenario.siege_segments.empty() ||
        other.ai_action != OrderType::MoveTo ||
        !RectanglesOverlap(moving.pose, Footprint(moving), other.pose, Footprint(other)) ||
        !AlliedMarchClearsBoth(world, moving, arrival, other))
        return false;
    const auto step = other.route[other.waypoint].position - other.pose.position;
    return Length(step) > .01f && Dot(step, arrival.position - moving.pose.position) <= 0.f;
}

namespace {
bool AlliedMarchesClearArrival(const World &world, const RegimentState &moving, Pose arrival, bool plotted) {
    if (!world.scenario.field_bounds || world.scenario.fortress || !world.scenario.siege_segments.empty() ||
        (!plotted && (!moving.order || moving.order->player_direct || moving.order->priority >= PlayerOrderPriority ||
                      moving.order->facing || moving.order->move_columns)))
        return false;
    const auto size = Footprint(moving);
    return std::ranges::all_of(world.regiments, [&](const RegimentState &other) {
        if (other.id == moving.id || other.units.empty() || FlightSeparates(moving, other) ||
            VacatesMarchLane(world, moving, arrival, other) ||
            !RectanglesOverlap(arrival, size, other.pose, Footprint(other)))
            return true;
        return plotted ? CrossingAllyLeavesStation(world, moving, arrival, other)
                       : AlliedMarchClearsBoth(world, moving, arrival, other);
    });
}

PathResult FindFormationPath(const NavigationService &navigation, const World &world,
                             const RegimentState &moving, Vec3 point, std::optional<float> facing,
                             bool preserve_facing, bool ram_escort, bool ground_march) {
    if (HighFlight(moving))
        return FindFlightRoute(world, moving, point, facing, preserve_facing);
    const auto footprint = Footprint(moving);
    if (!moving.wall_detachment && footprint.width_m > 0.f && footprint.depth_m > 0.f &&
        DaykanGroundDisconnected(world, moving.pose.position, point))
        return {Status::NoPath, {}};
    auto occupied = FormationBlocks(world, moving, {}, {}, ram_escort || RamHasTravelPriority(world, moving.id),
                                    ground_march ? &moving : nullptr, Pose{point, facing.value_or(moving.pose.yaw)});
    AddRedoubtApproachBarriers(world.scenario.obstacles, moving.pose.position, point, occupied);
    const auto slope = HillConstraint(world, moving);
    const auto *lead = moving.units.empty() ? nullptr : FindUnit(world, moving.units.front());
    const bool face_travel = world.scenario.rules.regiment_tactics && !preserve_facing &&
        (moving.panic || (lead && lead->troop == UnitTroop::Mounted));
    // Infantry can keep the swept orientation of a narrow column while its figures turn to walk.
    // Keep the grid staging poses used by fortress gate traffic.
    const bool rolling = world.scenario.rules.tactical_command && world.scenario.rules.regiment_tactics &&
        !world.scenario.fortress && !moving.wall_detachment && !moving.flight_capable &&
        moving.formation.shape == FormationShape::Rectangle && !ContainsSpecialGroundBody(world, moving);
    const PathRequest request{moving.pose, point, footprint, facing, occupied,
                              true, preserve_facing, slope, face_travel, !world.scenario.fortress, rolling};
    auto route = navigation.FindPath(request);
    if (route.status == Status::NoPath && !preserve_facing && !face_travel)
        route = FindTurnPocket(navigation, world, moving, request);
    if (route.status != Status::Ok)
        return route;
    if (ground_march && (route.waypoints.empty() || !FormationMarchArrivalClear(world, moving, route.waypoints.back()))) {
        auto clear_now = FindFormationPath(navigation, world, moving, point, facing, preserve_facing, ram_escort, false);
        if (clear_now.status != Status::NoPath || route.waypoints.empty() ||
            !AlliedMarchesClearArrival(world, moving, route.waypoints.back(), facing.has_value()))
            return clear_now;
        // Keep the exact destination when an allied march already leads away from it.
        // The movement sweep still treats the occupied destination as blocked until the ally clears it.
    }
    if (ground_march && world.scenario.rules.sustained_melee) {
        const auto crosses_deep_ranks = [&](const RegimentState &ally) {
            if (ally.id == moving.id || !IsHolding(ally.ai_action) || ally.following_officer ||
                ally.formation.shape != FormationShape::Rectangle || ally.units.size() <= 4ull * ally.formation.columns ||
                !CanPassAlliedFormation(world, moving, ally))
                return false;
            const auto body = Footprint(ally);
            auto start = moving.pose;
            for (const auto end : route.waypoints) {
                if (SweepLimit(start, end, footprint, ally.pose, body) < .99999f)
                    return true;
                start = end;
            }
            return false;
        };
        if (std::ranges::any_of(world.regiments, crosses_deep_ranks)) {
            // A wide march can leave files queued behind deep ranks long after
            // its anchor passes. Take an available route around the stationary line.
            const bool keep_facing = preserve_facing || facing.value_or(moving.pose.yaw) == moving.pose.yaw;
            auto outside = FindFormationPath(navigation, world, moving, point, facing, keep_facing, ram_escort, false);
            if (outside.status == Status::Ok)
                return outside;
        }
    }
    auto from = moving.pose;
    for (const auto waypoint : route.waypoints) {
        if (!Finite(waypoint) || (slope && !slope(from, waypoint)) || !ClearTerrain(from, waypoint, footprint, world) ||
            !ClearFormationBlocks(from, waypoint, footprint, occupied))
            return {Status::NoPath, {}};
        from = waypoint;
    }
    return route;
}
} // namespace

PathResult FindFormationRoute(const NavigationService &navigation, const World &world,
                              const RegimentState &moving, Pose goal, bool preserve_facing, bool ram_escort) {
    return FindFormationPath(navigation, world, moving, goal.position, goal.yaw, preserve_facing, ram_escort, false);
}

PathResult FindGroundMarchRoute(const NavigationService &navigation, const World &world,
                                const RegimentState &moving, Vec3 goal, std::optional<float> facing) {
    return FindFormationPath(navigation, world, moving, goal, facing, false, false,
                             !ContainsSpecialGroundBody(world, moving));
}

PathResult FindCorridorMarchRoute(const NavigationService &navigation, const World &world,
                                  const RegimentState &moving, Vec3 goal, std::optional<float> facing,
                                  bool allied_ground_passage) {
    auto route = FindFormationPath(navigation, world, moving, goal, facing, false, false, allied_ground_passage);
    if (route.status != Status::NoPath || !world.scenario.rules.tactical_command ||
        !world.scenario.rules.local_melee || !world.scenario.rules.regiment_tactics ||
        world.scenario.fortress || world.scenario.obstacles.empty() || moving.fortress_transit ||
        moving.panic || moving.melee_engaged || moving.disordered || moving.flight_capable ||
        moving.wall_detachment || moving.loose_skirmish || moving.formation.shape != FormationShape::Rectangle ||
        moving.march_corridor || moving.following_officer || IsDeploying(world, moving) ||
        moving.units.size() < 3 || ContainsSpecialGroundBody(world, moving))
        return route;

    auto compact = moving;
    auto deployment = moving;
    const auto full_size = Footprint(moving);
    const auto *lead = FindUnit(world, moving.units.front());
    if (!lead || lead->troop == UnitTroop::Mounted)
        return route;
    const auto clear = [&](Pose from, Pose to) {
        return ClearTerrain(from, to, full_size, world);
    };
    // A missing full-width route caused solely by temporarily occupied ground does not justify refiling.
    const auto wide_terrain = navigation.FindPath({moving.pose, goal, full_size, facing, {},
                                                   true, false, clear, false, true, true});
    if (wide_terrain.status == Status::Ok)
        return route;

    for (uint32_t columns = std::min(moving.formation.columns, uint32_t(moving.units.size())) / 2;
         columns; columns /= 2) {
        compact.formation.columns = columns;
        if (!CanRefileMarchHere(world, moving, compact.formation))
            continue;
        auto candidate = FindFormationPath(navigation, world, compact, goal, facing, false, false, false);
        if (candidate.status != Status::Ok || candidate.waypoints.empty())
            continue;
        deployment.pose = candidate.waypoints.back();
        deployment.formation = compact.formation;
        if (!CanRefileMarchHere(world, deployment, moving.formation))
            continue;
        candidate.corridor_columns = columns;
        return candidate;
    }
    return route;
}

bool CanRefileMarchHere(const World &world, const RegimentState &r, FormationSpec next) {
    // At a full body diameter per post, soldiers can lock each other out of the new files.
    if (next.spacing_m <= 2.f * next.body_radius_m || !CanReformRegimentHere(world, r, next))
        return false;
    auto candidate = r;
    candidate.formation = next;
    const auto old_size = Footprint(r);
    const auto new_size = Footprint(candidate);
    const FormationFootprint bay{std::max(old_size.width_m, new_size.width_m),
                                 std::max(old_size.depth_m, new_size.depth_m)};
    if (world.scenario.field_bounds) {
        const auto limits = TerrainFieldInset(*world.scenario.field_bounds, r.pose.yaw,
                                               bay.depth_m * .5f, bay.width_m * .5f);
        if (std::abs(r.pose.position.x) > limits.x || std::abs(r.pose.position.y) > limits.y)
            return false;
    }
    // The rank change can travel anywhere inside the combined bay, including
    // corners between the current long column and the future wide line.
    return ClearTerrain(r.pose, r.pose, bay, world) &&
           ClearFormationBlocks(r.pose, r.pose, bay, FormationBlocks(world, r));
}

bool FormationTerrainFits(const World &world, Pose pose, FormationFootprint size) {
    return ClearTerrain(pose, pose, size, world);
}

bool FormationRouteSegmentClear(const World &world, const RegimentState &moving, Pose goal) {
    const auto occupied = FormationBlocks(world, moving, {}, {}, RamHasTravelPriority(world, moving.id),
                                           nullptr, goal);
    const auto slope = HillConstraint(world, moving);
    const auto footprint = Footprint(moving);
    return (!slope || slope(moving.pose, goal)) &&
        (world.magic_effects.empty() || FireWallMovementLimit(world, moving.pose, goal, footprint) >= .99999f) &&
        ClearFormationBlocks(moving.pose, goal, footprint, occupied);
}

bool CanContinueFormationMarch(const World &world, const RegimentState &moving, Pose waypoint,
                               std::optional<Pose> player_destination) {
    const auto footprint = Footprint(moving);
    const auto slope = HillConstraint(world, moving);
    if ((slope && !slope(moving.pose, waypoint)) ||
        (!world.magic_effects.empty() && FireWallMovementLimit(world, moving.pose, waypoint, footprint) < .99999f) ||
        !ClearTerrain(moving.pose, waypoint, footprint, world,
                      moving.flight_capable ? moving.pose.position.z : 0.f))
        return false;
    // An enemy that occupies the destination can still be approached along the
    // plotted route. The movement sweep stops the march at physical contact.
    if (player_destination && std::ranges::any_of(world.regiments, [&](const auto &other) {
            return other.team != moving.team && !other.units.empty() && !FlightSeparates(moving, other) &&
                   RectanglesOverlap(*player_destination, footprint, other.pose, Footprint(other)) &&
                   !VacatesMarchLane(world, moving, waypoint, other);
        }))
        return true;
    if (const auto &lane = moving.march_lane; lane && lane->waypoint == waypoint &&
        lane->detour.empty() && lane->recovery_attempts == MarchLane::MaxAttempts &&
        lane->stalled_seconds >= MarchLane::StallSeconds)
        return FormationRouteSegmentClear(world, moving, waypoint);
    // The movement sweep handles allied traffic on this lane. Keeping the existing route
    // allows allies to pass and gives a genuinely stalled march time to recover.
    return std::ranges::none_of(world.regiments, [&](const auto &other) {
        if (other.team == moving.team || other.units.empty() || FlightSeparates(moving, other) ||
            VacatesMarchLane(world, moving, waypoint, other))
            return false;
        const auto other_size = Footprint(other);
        return SweepLimit(moving.pose, waypoint, footprint, other.pose, other_size) < .99999f ||
               RectanglesOverlap(waypoint, footprint, other.pose, other_size);
    });
}

PathResult FlatNavigationService::FindPath(const PathRequest &request) const {
    const auto traversable = [&](Pose from, Pose to) {
        return ClearFormationBlocks(from, to, request.footprint, request.occupied) &&
               (!request.segment_clear || request.segment_clear(from, to));
    };
    if (request.prefer_direct || request.preserve_facing || request.face_travel)
        return DirectPath(request, traversable);
    const Pose approach{request.goal, request.start.yaw};
    const Pose arrival{request.goal, request.arrival_yaw.value_or(approach.yaw)};
    if (!traversable(request.start, approach) || !traversable(approach, arrival))
        return {Status::NoPath, {}};
    if (approach == arrival)
        return {Status::Ok, {arrival}};
    return {Status::Ok, {approach, arrival}};
}

GridNavigationService::GridNavigationService(std::vector<Obstacle> obstacles, float cell_m,
                                             uint32_t width, uint32_t height, Vec3 origin)
    : obstacles_(std::move(obstacles)), cell_m_(cell_m), width_(width), height_(height), origin_(origin) {
    constexpr size_t LinearScanLimit = 8;
    if (obstacles_.size() <= LinearScanLimit)
        return;
    for (size_t i = 0; i < obstacles_.size(); ++i) {
        const auto &box = obstacles_[i];
        if (!TerrainBlocksMovement(box))
            continue;
        if (std::isfinite(box.min_x) && std::isfinite(box.min_y) &&
            std::isfinite(box.max_x) && std::isfinite(box.max_y) &&
            box.min_x <= box.max_x && box.min_y <= box.max_y)
            indexed_obstacles_.push_back(i);
        else
            exceptional_obstacles_.push_back(i);
    }
    // Exceptional bounds need the original short-circuit order, including for turns.
    if (exceptional_obstacles_.empty() && !indexed_obstacles_.empty())
        BuildObstacleNode(0, indexed_obstacles_.size());
}

void GridNavigationService::BuildObstacleNode(size_t first, size_t count) {
    const auto &box = obstacles_[indexed_obstacles_[first]];
    ObstacleNode node{box.min_x, box.min_y, box.max_x, box.max_y, first, count, 0};
    const auto begin = indexed_obstacles_.begin() + first;
    const auto end = begin + count;
    for (auto index : std::span{indexed_obstacles_}.subspan(first + 1, count - 1)) {
        const auto &other = obstacles_[index];
        node.min_x = std::min(node.min_x, other.min_x);
        node.min_y = std::min(node.min_y, other.min_y);
        node.max_x = std::max(node.max_x, other.max_x);
        node.max_y = std::max(node.max_y, other.max_y);
    }

    // Preorder layout allows a query to skip an entire disjoint subtree in one step.
    const size_t node_index = obstacle_nodes_.size();
    obstacle_nodes_.push_back(node);
    constexpr size_t LeafSize = 4;
    if (count > LeafSize) {
        const bool split_x = double(node.max_x) - node.min_x >= double(node.max_y) - node.min_y;
        const auto center = [&](size_t index) {
            const auto &area = obstacles_[index];
            return split_x ? double(area.min_x) + area.max_x : double(area.min_y) + area.max_y;
        };
        const size_t left_count = count / 2;
        std::nth_element(begin, begin + left_count, end,
                         [&](size_t a, size_t b) { return center(a) < center(b); });
        obstacle_nodes_[node_index].count = 0;
        BuildObstacleNode(first, left_count);
        BuildObstacleNode(first + left_count, count - left_count);
    }
    obstacle_nodes_[node_index].after_subtree = obstacle_nodes_.size();
}

bool GridNavigationService::MatchesTerrain(std::span<const Obstacle> obstacles) const {
    return std::ranges::equal(obstacles_, obstacles);
}

bool GridNavigationService::CanTraverse(Pose a, Pose b, FormationFootprint fp,
                                        std::span<const FormationBlock> occupied) const {
    if (!Finite(a) || !Finite(b) || !std::isfinite(fp.width_m) || !std::isfinite(fp.depth_m) ||
        fp.width_m <= 0 || fp.depth_m <= 0 || cell_m_ <= 0 || !width_ || !height_)
        return false;
    const bool same_yaw = a.yaw == b.yaw;
    const bool turn = !same_yaw && std::abs(std::remainder(b.yaw - a.yaw, 2 * Pi)) > .00001f;
    const float radius = std::hypot(fp.width_m, fp.depth_m) * .5f;
    const auto outside = [&](Vec3 center, float ex, float ey) {
        return center.x - ex < origin_.x - cell_m_ * .5f ||
               center.x + ex > origin_.x + (float(width_) - .5f) * cell_m_ ||
               center.y - ey < origin_.y - cell_m_ * .5f ||
               center.y + ey > origin_.y + (float(height_) - .5f) * cell_m_;
    };
    if (turn) {
        if (outside(a.position, radius, radius) || outside(b.position, radius, radius))
            return false;
    } else {
        const auto extents = [fp](float yaw) {
            const float cosine = std::abs(std::cos(yaw));
            const float sine = std::abs(std::sin(yaw));
            return std::pair{(cosine * fp.depth_m + sine * fp.width_m) * .5f,
                             (sine * fp.depth_m + cosine * fp.width_m) * .5f};
        };
        const auto [start_x, start_y] = extents(a.yaw);
        if (outside(a.position, start_x, start_y))
            return false;
        // A near-equal angle can pass the turn tolerance and still have different extents.
        const auto [end_x, end_y] = same_yaw ? std::pair{start_x, start_y} : extents(b.yaw);
        if (outside(b.position, end_x, end_y))
            return false;
    }
    // Enclose the whole swept formation, including the circle used during a turn.
    // Distant obstacles cannot affect the exact sweep or overlap tests below.
    const float padding = radius + .001f;
    const float left = std::min(a.position.x, b.position.x) - padding;
    const float right = std::max(a.position.x, b.position.x) + padding;
    const float bottom = std::min(a.position.y, b.position.y) - padding;
    const float top = std::max(a.position.y, b.position.y) + padding;
    const auto disjoint = [&](const auto &box) {
        return box.max_x < left || box.min_x > right || box.max_y < bottom || box.min_y > top;
    };
    const auto clear = [&](const Obstacle &o) {
        if (disjoint(o))
            return true;
        Pose box{{(o.min_x + o.max_x) * .5f, (o.min_y + o.max_y) * .5f, a.position.z}, 0};
        FormationFootprint size{o.max_y - o.min_y, o.max_x - o.min_x};
        if (turn) {
            float x = std::clamp(a.position.x, o.min_x, o.max_x),
                  y = std::clamp(a.position.y, o.min_y, o.max_y);
            if (std::hypot(a.position.x - x, a.position.y - y) < radius)
                return false;
        }
        return !(SweepLimit(a, b, fp, box, size) < .99999f || RectanglesOverlap(b, fp, box, size));
    };
    if (obstacle_nodes_.empty()) {
        for (const auto &obstacle : obstacles_)
            if (TerrainBlocksMovement(obstacle) && !clear(obstacle))
                return false;
    } else {
        for (size_t i = 0; i < obstacle_nodes_.size();) {
            const auto &node = obstacle_nodes_[i];
            if (disjoint(node)) {
                i = node.after_subtree;
                continue;
            }
            for (auto index : std::span{indexed_obstacles_}.subspan(node.first, node.count))
                if (!clear(obstacles_[index]))
                    return false;
            ++i;
        }
    }
    return ClearFormationBlocks(a, b, fp, occupied);
}
PathResult GridNavigationService::FindPath(const PathRequest &r) const {
    auto fail = []() { return PathResult{Status::NoPath, {}}; };
    const bool face_travel = r.face_travel && !r.preserve_facing;
    if (!Finite(r.start) || !Finite(r.goal) || !std::isfinite(cell_m_) || cell_m_ <= 0 || !width_ ||
        !height_ || uint64_t(width_) * height_ > 1000000 ||
        (r.arrival_yaw && !std::isfinite(*r.arrival_yaw)))
        return fail();
    OccupiedNoPath negative(Geometry(), r, obstacles_);
    if (negative.Hit())
        return fail();
    const auto geometry_clear = [&](Pose from, Pose to) {
        return CanTraverse(from, to, r.footprint, r.occupied);
    };
    const auto traversable = [&](Pose from, Pose to) {
        return geometry_clear(from, to) && (!r.segment_clear || r.segment_clear(from, to));
    };
    if (r.arrival_yaw) {
        const Pose goal{r.goal, *r.arrival_yaw};
        if (!traversable(goal, goal))
            return fail();
    }
    auto point = [&](int x, int y, int h) {
        return Pose{{origin_.x + x * cell_m_, origin_.y + y * cell_m_, r.start.position.z},
                    r.preserve_facing ? r.arrival_yaw.value_or(r.start.yaw) : h * Pi / 2};
    };
    auto cell = [&](Vec3 p) {
        return std::pair{int(std::round((p.x - origin_.x) / cell_m_)),
                         int(std::round((p.y - origin_.y) / cell_m_))};
    };
    // Reject bounds before converting untrusted coordinates to int.
    if (r.start.position.x < origin_.x || r.start.position.y < origin_.y ||
        r.start.position.x > origin_.x + (width_ - 1) * cell_m_ ||
        r.start.position.y > origin_.y + (height_ - 1) * cell_m_ || r.goal.x < origin_.x ||
        r.goal.y < origin_.y || r.goal.x > origin_.x + (width_ - 1) * cell_m_ ||
        r.goal.y > origin_.y + (height_ - 1) * cell_m_)
        return fail();
    if (r.prefer_direct || r.preserve_facing || face_travel) {
        auto direct = DirectPath(r, traversable);
        if (direct.status == Status::Ok)
            return direct;
    }
    if (!r.arrival_yaw && !r.preserve_facing) {
        const Pose along_x{r.goal, 0.f};
        const Pose along_y{r.goal, Pi / 2};
        if (!CanTraverse(along_x, along_x, r.footprint, r.occupied) &&
            !CanTraverse(along_y, along_y, r.footprint, r.occupied))
            return fail();
    }
    auto [sx, sy] = cell(r.start.position);
    auto [gx, gy] = cell(r.goal);
    int sh = r.preserve_facing ? 0 : int(std::round(std::remainder(r.start.yaw, 2 * Pi) / (Pi / 2)));
    sh = (sh % 4 + 4) % 4;
    auto start = point(sx, sy, sh);
    Pose initial_turn{r.start.position, start.yaw};
    auto grid_approach = r.start;
    std::array<Pose, 3> initial_leg{};
    if (face_travel) {
        const auto enter_grid = [&](Pose approach) {
            const auto [x, y] = cell(approach.position);
            if (x < 0 || y < 0 || x >= int(width_) || y >= int(height_))
                return false;
            const auto entry = point(x, y, sh);
            const auto leg = TravelLeg(approach, entry.position, entry.yaw);
            if (!TravelLegClear(approach, leg, traversable) || !traversable(entry, entry))
                return false;
            sx = x;
            sy = y;
            start = entry;
            grid_approach = approach;
            initial_leg = leg;
            return true;
        };
        if (!enter_grid(r.start)) {
            // A tight deployment can allow forward motion but block the wheel to the nearest cell.
            // Use the existing heading to clear its neighbor before asking for another turn.
            const auto forward = Forward(r.start.yaw);
            bool entered = false;
            for (const float cells : {1.f, 2.f, 4.f, 8.f}) {
                const Pose staging{r.start.position + forward * (cells * cell_m_), r.start.yaw};
                if (!traversable(r.start, staging))
                    break;
                auto from_staging = r;
                from_staging.start = staging;
                auto direct = DirectPath(from_staging, traversable);
                if (direct.status == Status::Ok) {
                    direct.waypoints.insert(direct.waypoints.begin(), staging);
                    return direct;
                }
                if (enter_grid(staging)) {
                    entered = true;
                    break;
                }
            }
            if (!entered)
                return fail();
        }
    } else if (!traversable(r.start, initial_turn) || !traversable(initial_turn, start)) {
        return fail();
    }
    auto node = [&](int x, int y, int h) { return (y * int(width_) + x) * 4 + h; };
    int begin = node(sx, sy, sh);
    size_t total = size_t(width_) * height_ * 4;
    const auto finish_clear = [&](Pose pose, const auto &clear) {
        if (face_travel)
            return TravelLegClear(pose, TravelLeg(pose, r.goal, r.arrival_yaw), clear);
        const Pose approach{r.goal, pose.yaw};
        return clear(pose, approach) && (!r.arrival_yaw || clear(approach, {r.goal, *r.arrival_yaw}));
    };
    const auto can_finish = [&](Pose pose) { return finish_clear(pose, traversable); };
    // The exact destination may fit while the only grid cell that can finish lies
    // too close to an edge or obstacle. Direct and staged entry routes have already run.
    constexpr int HeadingCount = 4;
    const int goal_headings = r.preserve_facing ? 1 : HeadingCount;
    std::array<bool, HeadingCount> terminal{};
    bool has_terminal = false;
    for (int h = 0; h < goal_headings; ++h) {
        const auto pose = point(gx, gy, h);
        terminal[h] = geometry_clear(pose, pose) && finish_clear(pose, geometry_clear);
        has_terminal |= terminal[h];
    }
    if (!has_terminal) {
        negative.Remember();
        return fail();
    }
    StaticReachability *coverage = nullptr;
    // Cache only proofs from an exhausted static search. The direct path and
    // exact entry to the start node have already been tested above.
    if (!r.preserve_facing && !r.segment_clear && r.occupied.empty() &&
        !obstacles_.empty() && obstacles_.size() <= 128 && total <= 1048576 &&
        gx >= 0 && gy >= 0 && gx < int(width_) && gy < int(height_)) {
        static thread_local StaticReachability memo;
        memo.UseMap(Geometry(), obstacles_);
        coverage = &memo;
        if (const auto reached = memo.ReachableHeadings(begin, r.footprint, node(gx, gy, 0), face_travel)) {
            const std::array headings{0, 1, 2, 3};
            if (std::ranges::none_of(headings, [&](int h) {
                    return (*reached & (uint64_t{1} << h)) && can_finish(point(gx, gy, h));
                }))
                return fail();
        }
    }
    std::vector<int> cost(total, std::numeric_limits<int>::max()), parent(total, -1);
    // With equal estimated path costs, finish the route closest to the goal first.
    // The node index breaks remaining ties deterministically.
    using Entry = std::tuple<int, int, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    cost[begin] = 0;
    open.push({std::abs(gx - sx) + std::abs(gy - sy), 0, begin});
    int found = -1;
    constexpr int dx[]{1, 0, -1, 0}, dy[]{0, 1, 0, -1};
    const auto goal_is_unreachable = [&] {
        // A tight destination can have a much smaller incoming component than the start.
        // Exhaust it with a fixed budget, checking each edge in its original direction.
        constexpr size_t MaxReverseNodes = 512;
        std::array<int, MaxReverseNodes> pending;
        size_t count = 0;
        for (int h = 0; h < goal_headings; ++h)
            if (terminal[h])
                pending[count++] = node(gx, gy, h);
        for (size_t read = 0; read < count; ++read) {
            const int n = pending[read];
            if (cost[n] != std::numeric_limits<int>::max())
                return false;
            const int h = n % 4, x = (n / 4) % int(width_), y = (n / 4) / int(width_);
            const auto pose = point(x, y, h);
            for (int action = 0; action < 4; ++action) {
                if (face_travel && action == 1)
                    continue;
                int xx = x, yy = y, hh = h;
                if (r.preserve_facing) {
                    xx -= dx[action];
                    yy -= dy[action];
                } else if (action < 2) {
                    const int direction = action == 0 ? -1 : 1;
                    xx += dx[h] * direction;
                    yy += dy[h] * direction;
                } else
                    hh = (h + (action == 2 ? 3 : 1)) % 4;
                if (xx < 0 || yy < 0 || xx >= int(width_) || yy >= int(height_))
                    continue;
                const int predecessor = node(xx, yy, hh);
                const auto end = pending.begin() + count;
                if (std::find(pending.begin(), end, predecessor) != end ||
                    !geometry_clear(point(xx, yy, hh), pose))
                    continue;
                if (count == pending.size())
                    return false;
                pending[count++] = predecessor;
            }
        }
        return true;
    };
    // Let cheap routes finish before trying the reverse proof. Only geometry is
    // queried in reverse, so any real route still observes the original callback order.
    int before_reverse_check = 1024;
    uint32_t expanded = 0;
    while (!open.empty()) {
        const auto [estimate, negative_cost, n] = open.top();
        open.pop();
        if (-negative_cost != cost[n])
            continue;
        int h = n % 4, x = (n / 4) % int(width_), y = (n / 4) / int(width_);
        auto pose = point(x, y, h);
        if (x == gx && y == gy && can_finish(pose)) {
            found = n;
            break;
        }
        if (r.search_expansion_limit && expanded++ == r.search_expansion_limit)
            return fail();
        if (before_reverse_check > 0 && --before_reverse_check == 0 && goal_is_unreachable()) {
            negative.Remember();
            return fail();
        }
        for (int action = 0; action < 4; ++action) {
            if (face_travel && action == 1)
                continue;
            int xx = x, yy = y, hh = h;
            if (r.preserve_facing) {
                xx += dx[action];
                yy += dy[action];
            } else if (action < 2) {
                int direction = action == 0 ? 1 : -1;
                xx += dx[h] * direction;
                yy += dy[h] * direction;
            } else
                hh = (h + (action == 2 ? 1 : 3)) % 4;
            if (xx < 0 || yy < 0 || xx >= int(width_) || yy >= int(height_))
                continue;
            int next = node(xx, yy, hh);
            if (cost[n] + 1 >= cost[next])
                continue;
            auto target = point(xx, yy, hh);
            if (!traversable(pose, target))
                continue;
            cost[next] = cost[n] + 1;
            parent[next] = n;
            open.push({cost[next] + std::abs(gx - xx) + std::abs(gy - yy), -cost[next], next});
        }
    }
    if (found < 0) {
        negative.Remember();
        if (coverage)
            coverage->Remember(begin, r.footprint, face_travel, cost);
        return fail();
    }
    std::vector<Pose> reverse;
    for (int n = found; n != -1; n = parent[n])
        reverse.push_back(point((n / 4) % int(width_), (n / 4) / int(width_), n % 4));
    std::reverse(reverse.begin(), reverse.end());
    if (face_travel) {
        std::vector<Pose> route;
        if (grid_approach != r.start)
            route.push_back(grid_approach);
        AppendTravelLeg(route, grid_approach, initial_leg);
        route.insert(route.end(), reverse.begin() + 1, reverse.end());
        AppendTravelLeg(route, reverse.back(), TravelLeg(reverse.back(), r.goal, r.arrival_yaw));
        if (route.empty())
            route.push_back(r.start);
        if (r.smooth_fallback)
            route = SmoothGridRoute(r.start, route, true, false, traversable);
        return {Status::Ok, std::move(route)};
    }
    std::vector<Pose> route{initial_turn};
    route.insert(route.end(), reverse.begin(), reverse.end());
    route.push_back({r.goal, route.back().yaw});
    if (r.arrival_yaw && std::abs(std::remainder(route.back().yaw - *r.arrival_yaw, 2 * Pi)) > .00001f)
        route.push_back({r.goal, *r.arrival_yaw});
    if (r.smooth_fallback) {
        route = SmoothGridRoute(r.start, route, false, r.preserve_facing, traversable);
        if (r.preserve_facing)
            RelaxFixedFacingRoute(r.start, route, traversable);
    }
    return {Status::Ok, std::move(route)};
}
} // namespace battle
