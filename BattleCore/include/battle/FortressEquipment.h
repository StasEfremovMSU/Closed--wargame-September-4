#pragma once

#include "World.h"

namespace battle {
inline constexpr Tick SiegeLadderRaiseTicks = 32;
inline constexpr Tick SiegeRamPeriodTicks = 40;
inline constexpr Tick SiegeRamImpactTicks = 14;

void InitializeFortressEquipment(World &);
bool ValidateFortressEquipment(const World &);
bool CanClaimFortressEquipment(const World &, const Command &);
bool CanOperateFortressEquipment(const World &, const Command &);
Status HandleFortressEquipmentCommand(World &, const Command &);
void AdvanceFortressEquipment(World &);
float SiegeEquipmentTravelLimit(const World &, RegimentId);
bool IsSiegeEquipmentCrew(const World &, UnitId);
bool IsFortressAssaultTrooper(const World &, const UnitState &);
std::optional<Vec3> ExternalFortressLadderDestination(const World &, Vec3 position, bool ascend);
} // namespace battle