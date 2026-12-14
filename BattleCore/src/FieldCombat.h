#pragma once

#include "battle/World.h"

namespace battle {
inline constexpr float RegimentSightRange = 60.f;
inline constexpr std::string_view CavalryImpactAbsorbedBySquare = "cavalry impact absorbed by square";
void UpdateFieldPosture(World &);
bool IsTargetedPlayerHorseAttack(const World &, const RegimentState &);
bool UsesOrderedHorseFollowThrough(const World &, const RegimentState &);
void DropFallenSiegeTowerOccupant(World &, UnitState &, UnitId source = {}, EventId cause = {});
bool CavalryImpactGrounded(const World &, const UnitState &, const UnitState &);
bool ChargeReady(const World &, const RegimentState &, const UnitState &, const UnitState &);
bool IsFormedHeavyWedge(const RegimentState &, const UnitSpec &);
bool SquareResistsCavalry(const RegimentState &, const UnitState &rider, const UnitState &defender);
void RegisterCharge(World &, RegimentState &);
bool DisciplineTest(const World &, const RegimentState &, float probability, uint64_t salt);
bool SmokeObscures(const World &, Vec3 from, Vec3 to);
} // namespace battle
