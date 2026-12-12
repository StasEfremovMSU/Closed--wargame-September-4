#pragma once
#include "battle/Scenario.h"

namespace battle {
inline constexpr double CastleTownLevelExtentX = 64.;
inline constexpr double CastleTownLevelExtentY = 78.;

inline double CastleTownReliefScale(const TerrainHill &hill) {
    return std::min({1., hill.radius_x_m / 180., hill.radius_y_m / 130.});
}

inline bool InCastleTownLevelBounds(const TerrainHill &hill, float min_x, float min_y,
                                    float max_x, float max_y) {
    if (hill.relief != TerrainRelief::CastleTown)
        return false;
    // The steepness test samples .3 m outside each end. Leave an
    // additional margin for world-to-hill coordinate conversions.
    constexpr double Margin = .5;
    const double scale = CastleTownReliefScale(hill);
    const double x = CastleTownLevelExtentX * scale - Margin;
    const double y = CastleTownLevelExtentY * scale - Margin;
    return min_x >= -x && max_x <= x && min_y >= -y && max_y <= y;
}

inline constexpr bool TerrainAffectsMovementSpeed(const Obstacle &area) {
    switch (area.feature) {
    case TerrainFeature::Bridge:
    case TerrainFeature::Ford:
    case TerrainFeature::PloughedField:
    case TerrainFeature::Road:
    case TerrainFeature::RedoubtRamp:
        return true;
    default:
        return false;
    }
}
} // namespace battle
