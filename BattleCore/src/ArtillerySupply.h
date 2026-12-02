#pragma once
#include "battle/World.h"

namespace battle {
inline constexpr float ArtillerySupplyRadius = .85f;
void AdvanceArtillerySupply(World &, const NavigationService &);
void CompleteArtillerySupply(World &);
void DestroyArtillerySupply(World &, RegimentId, EventId cause = {});
} // namespace battle
