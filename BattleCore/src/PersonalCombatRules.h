#pragma once
#include "battle/PersonalCombat.h"

namespace battle {
inline constexpr Tick PersonalLightWindup = 2, PersonalHeavyWindup = 5, PersonalCounterWindup = 1;
inline constexpr Tick PersonalLightRecovery = 12, PersonalHeavyRecovery = 23, PersonalCounterRecovery = 13;
inline constexpr Tick PersonalHeavyStaggerTicks = 5, PersonalShoveStaggerTicks = 7;
inline constexpr Tick PersonalCounterTicks = 10;
inline constexpr float PersonalShoveRangeM = 1.15f;
inline constexpr float PersonalHeavyPower = 1.6f, PersonalCryPower = 1.2f;

bool IsPersonalCombatMotion(const Command &);
bool IsOrdinaryFootCombatant(const World &, const UnitState &);
bool EligibleForPersonalCombat(const World &, const UnitState &);
void InterruptPersonalCombat(World &, UnitState &);
void StaggerPersonalCombat(World &, UnitState &target, UnitId source, Tick result_tick, Tick duration, EventId cause);
Status ApplyPersonalCombatCommand(World &, UnitState &, const Command &);
UnitId SelectPersonalCombatShoveTarget(const World &, const UnitState &, UnitId preferred, float yaw);
bool AdvancePersonalDodge(World &, UnitState &);
} // namespace battle
