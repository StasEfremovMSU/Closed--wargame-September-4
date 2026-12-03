#pragma once
#include "World.h"

namespace battle {
inline constexpr unsigned SiegeWallHits = 5;
inline constexpr unsigned SiegeGateHits = 5;

uint32_t FortressGateSegment(const World &);
uint32_t SiegeSegmentAt(const World &, Vec3);
bool SiegeSegmentIntact(const World &, uint32_t);
bool SiegeWallSectionCollapsed(const World &, uint32_t);
Vec3 SiegeSegmentAimPoint(const World &, uint32_t);
bool DamageSiegeSegment(World &, uint32_t segment, UnitId source, unsigned hits = 1, EventId cause = {});
bool FortressAllowsShot(const World &, Vec3 from, Vec3 to);
bool FortressDeckMeleePath(const World &, Vec3 from, Vec3 to);
class NavigationService;
void PlanFortressAssault(World &, const NavigationService &);
bool IsSiegeAttacker(const World &, int32_t team);
} // namespace battle
