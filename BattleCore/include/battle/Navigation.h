#pragma once
#include "Scenario.h"
#include "Types.h"
#include <functional>
namespace battle {
struct FormationFootprint {
    float width_m{}, depth_m{};
};
struct FormationBlock {
    Pose pose{};
    FormationFootprint footprint{};
};
struct PathRequest {
    Pose start{};
    Vec3 goal{};
    FormationFootprint footprint{};
    std::optional<float> arrival_yaw{};
    std::span<const FormationBlock> occupied{};
    bool prefer_direct{};
    bool preserve_facing{};
    std::function<bool(Pose, Pose)> segment_clear{};
    bool face_travel{};
    bool smooth_fallback{};
    bool rolling_wheel{};
    // Zero retains exhaustive routing. A limited preflight never caches an unproven failure.
    uint32_t search_expansion_limit{};
};
struct PathResult {
    Status status{Status::Ok};
    std::vector<Pose> waypoints;
    uint32_t corridor_columns{};
};
class NavigationService {
  public:
    virtual ~NavigationService() = default;
    virtual PathResult FindPath(const PathRequest &) const = 0;
    virtual bool MatchesTerrain(std::span<const Obstacle>) const { return false; }
};
class FlatNavigationService : public NavigationService {
  public:
    PathResult FindPath(const PathRequest &) const override;
};
struct NavigationGridGeometry {
    float cell_m{};
    uint32_t width{}, height{};
    Vec3 origin{};
};
class GridNavigationService : public NavigationService {
    struct ObstacleNode {
        float min_x, min_y, max_x, max_y;
        size_t first, count, after_subtree;
    };

    std::vector<Obstacle> obstacles_;
    std::vector<size_t> indexed_obstacles_;
    std::vector<size_t> exceptional_obstacles_;
    std::vector<ObstacleNode> obstacle_nodes_;
    float cell_m_;
    uint32_t width_, height_;
    Vec3 origin_;

    void BuildObstacleNode(size_t first, size_t count);

  public:
    explicit GridNavigationService(std::vector<Obstacle> obstacles = {}, float cell_m = 2,
                                   uint32_t width = 256, uint32_t height = 256,
                                   Vec3 origin = {-256, -256, 0});
    NavigationGridGeometry Geometry() const { return {cell_m_, width_, height_, origin_}; }
    bool MatchesTerrain(std::span<const Obstacle>) const override;
    bool CanTraverse(Pose from, Pose to, FormationFootprint,
                     std::span<const FormationBlock> occupied = {}) const;
    PathResult FindPath(const PathRequest &) const override;
};
struct World;
struct RegimentState;
const Obstacle *RedoubtInteriorAt(std::span<const Obstacle>, Vec3);
FormationFootprint RedoubtStationFootprint(const RegimentState &, std::optional<uint32_t> columns = {});
void AddRedoubtApproachBarriers(std::span<const Obstacle>, Vec3 start, Vec3 goal,
                               std::vector<FormationBlock> &blocks);
std::optional<Pose> FindRedoubtStation(const Obstacle &, Vec3 desired, FormationFootprint,
                                       std::span<const FormationBlock> occupied = {},
                                       std::span<const Obstacle> terrain = {});
std::vector<Pose> FreeRedoubtStations(const Obstacle &, Vec3 desired, FormationFootprint,
                                      std::span<const FormationBlock> occupied, std::span<const Obstacle> terrain);
PathResult FindRedoubtRoute(const NavigationService &, const World &, const RegimentState &, const Obstacle &,
                            Vec3 desired, std::span<const FormationBlock> reserved = {},
                            std::optional<uint32_t> arrival_columns = {});
PathResult FindFlankRoute(const NavigationService &, const World &, const RegimentState &, Pose goal,
                          RegimentId target);
// Planning uses only the formation blocks supplied by the observing command node.
PathResult FindObservedFlankRoute(const NavigationService &, const World &, const RegimentState &,
                                  Pose goal, std::span<const FormationBlock> occupied,
                                  std::span<const FormationBlock> padded);
bool UsesPegasusMelee(const World &, const RegimentState &);
std::optional<Pose> PegasusRearLanding(const World &, const RegimentState &, const RegimentState &enemy);
PathResult FindAttackRoute(const NavigationService &, const World &, const RegimentState &,
                           Pose observed_enemy, RegimentId enemy);
PathResult FindSupportRoute(const NavigationService &, const World &, const RegimentState &,
                            Vec3 goal, RegimentId excluded = {});
PathResult FindFormationRoute(const NavigationService &, const World &, const RegimentState &,
                              Pose goal, bool preserve_facing = false, bool ram_escort = false);
PathResult FindGroundMarchRoute(const NavigationService &, const World &, const RegimentState &,
                                Vec3 goal, std::optional<float> facing);
PathResult FindCorridorMarchRoute(const NavigationService &, const World &, const RegimentState &,
                                  Vec3 goal, std::optional<float> facing, bool allied_ground_passage);
// Eligibility for a new ungrouped MoveTo, before the order is active.
bool CanPlanAlliedGroundPassage(const World &, const RegimentState &, Vec3 goal);
bool UsesAlliedGroundPassage(const World &, const RegimentState &, bool rejoining = false);
bool CanPassAlliedFormation(const World &, const RegimentState &moving, const RegimentState &other);
bool FormationMarchArrivalClear(const World &, const RegimentState &, Pose);
bool FormationTerrainFits(const World &, Pose, FormationFootprint);
bool CanRefileMarchHere(const World &, const RegimentState &, FormationSpec next);
bool FormationRouteSegmentClear(const World &, const RegimentState &, Pose goal);
bool CanContinueFormationMarch(const World &, const RegimentState &, Pose waypoint,
                               std::optional<Pose> player_destination = std::nullopt);
} // namespace battle
