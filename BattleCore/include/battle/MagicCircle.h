#pragma once
#include "Types.h"

namespace battle {
struct RegimentState;
struct UnitState;
struct World;

bool IsIntactMagicCircleRegiment(const World &, const RegimentState &);
RegimentId DetachedMagicCircleOrigin(const World &, const UnitState &);
void DissolveBrokenMagicCircle(World &, RegimentState &, Tick);
void UpdateMagicCircleFacing(World &);
} // namespace battle
