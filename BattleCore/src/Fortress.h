#pragma once
#include "battle/World.h"

namespace battle {
inline constexpr float WallBowRangeMultiplier = 1.30f;
inline constexpr float WallReinforcementRadiusM = 30.f;

bool WallPostProfileMatches(const UnitSpec &replacement, const UnitSpec &original);
unsigned ReinforceWall(World &, RegimentId reserve);
} // namespace battle
