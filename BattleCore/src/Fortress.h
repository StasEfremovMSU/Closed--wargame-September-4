#pragma once
#include "battle/World.h"
#include <set>

namespace battle {
inline constexpr float WallBowRangeMultiplier = 1.30f;
inline constexpr float WallReinforcementRadiusM = 30.f;

bool WallPostProfileMatches(const UnitSpec &replacement, const UnitSpec &original);
unsigned ReinforceWall(World &, RegimentId reserve, unsigned limit = std::numeric_limits<unsigned>::max());
void ReplenishFortressDefenders(World &, const std::set<RegimentId> &player_regiments);
} // namespace battle
