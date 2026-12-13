#pragma once

#include "battle/Formation.h"
#include "battle/World.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace campaign {

inline battle::TerrainFieldBounds CampaignFieldBounds(const battle::World &world) {
    constexpr float DefaultHalfExtent = 80.f;
    constexpr float EdgeTolerance = .01f;
    constexpr float ExtraClearance = 1.f;
    constexpr battle::TerrainFieldBounds default_bounds{DefaultHalfExtent, DefaultHalfExtent};
    float occupied_extent{};
    for (const auto &unit : world.units)
        if (unit.alive)
            occupied_extent = std::max({occupied_extent, std::abs(unit.pose.position.x),
                                       std::abs(unit.pose.position.y)});
    for (const auto &regiment : world.regiments) {
        if (regiment.units.empty())
            continue;
        const auto shape = battle::Footprint(regiment);
        const float half_depth = .5f * shape.depth_m, half_width = .5f * shape.width_m;
        const auto inset = battle::TerrainFieldInset(default_bounds, regiment.pose.yaw, half_depth, half_width);
        const auto position = regiment.pose.position;
        const auto rally = regiment.rally_point;
        const float rally_radius = std::hypot(half_depth, half_width);
        occupied_extent = std::max({occupied_extent, std::abs(position.x) + DefaultHalfExtent - inset.x,
                                   std::abs(position.y) + DefaultHalfExtent - inset.y,
                                   std::abs(rally.x) + rally_radius, std::abs(rally.y) + rally_radius});
    }
    // The unbounded opening can rarely put a regiment at or past the normal perimeter.
    if (occupied_extent >= DefaultHalfExtent - EdgeTolerance) {
        const float extent = occupied_extent + ExtraClearance;
        return {extent, extent};
    }
    return default_bounds;
}

enum class RoutResolution { None, Rout, DoubleRout };

class RoutVictory {
  public:
    RoutResolution Update(battle::World &world, battle::Tick ticks_per_second) {
        using battle::BattleOutcome;
        if (world.outcome != BattleOutcome::Running)
            return RoutResolution::None;

        std::array<bool, 2> living{}, steady{}, sustained{};
        for (const auto &regiment : world.regiments) {
            if (regiment.units.empty())
                continue;
            living[regiment.team] = true;
            steady[regiment.team] |= !regiment.panic;
        }
        for (size_t side = 0; side < since_.size(); ++side) {
            auto &since = since_[side];
            if (!living[side] || steady[side]) {
                since.reset();
                continue;
            }
            if (!since)
                since = world.tick;
            sustained[side] = world.tick - *since >= 15 * ticks_per_second;
        }

        if (sustained[0] && sustained[1]) {
            world.outcome = BattleOutcome::Draw;
            return RoutResolution::DoubleRout;
        }
        for (int32_t winner : {0, 1}) {
            if (steady[winner] && sustained[1 - winner]) {
                world.outcome = BattleOutcome::Victory;
                world.winner_team = winner;
                return RoutResolution::Rout;
            }
        }
        return RoutResolution::None;
    }

  private:
    std::array<std::optional<battle::Tick>, 2> since_{};
};

} // namespace campaign
