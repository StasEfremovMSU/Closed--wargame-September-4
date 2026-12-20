#pragma once
#include "battle/Types.h"

namespace battle {
struct World;

bool CanCommandUnassignedDragon(const World &, UnitId, RegimentId);
} // namespace battle
