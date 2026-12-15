#pragma once
#include "World.h"

namespace battle {
inline constexpr Tick PersonalChargeThresholdTicks = 7;

struct PersonalCombatStatus {
    bool eligible{}, charging{}, heavy_ready{};
    bool can_attack{}, can_parry{}, can_dodge{}, can_shove{}, can_cry{};
    UnitId counter_target{};
    // At world.tick == ready_tick a cooldown has elapsed. Active intervals exclude their end tick.
    Tick charge_started_tick{}, strike_ready_tick{}, heavy_recovery_until{};
    Tick parry_until{}, parry_ready_tick{}, perfect_parry_until{}, counter_until{};
    Tick dodge_until{}, dodge_ready_tick{}, shove_ready_tick{};
    Tick cry_until{}, cry_ready_tick{}, stagger_until{};
};

PersonalCombatStatus InspectPersonalCombat(const World &, UnitId);
bool ValidPersonalCombatCommand(const Command &);
} // namespace battle
