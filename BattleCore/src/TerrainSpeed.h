#pragma once
#include "battle/Scenario.h"

namespace battle {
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
