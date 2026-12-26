#pragma once

#include "battle/World.h"

namespace battle {

float PassageExitStep(float radius);
bool PassagePathsOverlap(Vec3 from, Vec3 to, float radius, Vec3 other_from, Vec3 other_to, float other_radius);
bool UsesTacticalBreachLane(const World &, const FortressTransit &);
bool BreachLanesOverlap(const FortressTransit &, float radius, const FortressTransit &, float other_radius);
const RegimentState *BreachLaneOwner(const World &, const RegimentState &, const FortressTransit &);
bool BreachLaneReserved(const World &, const RegimentState &, const FortressTransit &);
bool BreachTransitUnderway(const World &, const RegimentState &, const FortressTransit &);
bool BreachTransitStalled(const World &, const FortressTransit &);
bool DeckLandingReserved(const World &, const UnitState &, Vec3 from, Vec3 landing, float radius);

} // namespace battle
