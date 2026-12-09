#pragma once

#include "CoreMinimal.h"
#include "RegimentBookMagicVisuals.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Types.h"
THIRD_PARTY_INCLUDES_END

namespace RegimentMagicEffects
{
inline constexpr int32 EmberBatch = 3;
inline constexpr int32 FireGlowBatch = 10;
inline constexpr int32 TornadoDustBatch = 11;
inline constexpr int32 GraveHarvestBatch = 12;
inline constexpr int32 BatchCount = 13;
inline constexpr double FireRelease = .48;
inline constexpr double AnimationTimeScale = 1.5;
inline constexpr double DurationTicks = 13. * AnimationTimeScale;
inline constexpr double WallDispersalTicks = 28. * AnimationTimeScale;
inline constexpr double GraveHarvestTicks = 20. * AnimationTimeScale;
int32 BatchIndex(battle::SpellKind Spell);
FLinearColor BatchColor(int32 Index);
const RegimentBookMagic::FSpellVisual* BookVisual(battle::SpellKind Spell);

double PulseDuration(battle::SpellKind Spell);
double WindupPhase(double TicksSinceDue);
void AppendGraveHarvest(TArray<FTransform>& Out, const FVector& Body, const FVector& Mage, double Progress);
void AppendElementImpact(TArray<FTransform>& Out, battle::SpellKind Spell, const FVector& Center, double Progress);
void AppendWallDispersal(TArray<FTransform>& Out, const FVector& Center, const FVector& HalfExtent, double Progress);

FVector CastingHand(battle::SpellKind Spell, double Windup);
void AppendWindup(TArray<FTransform>& Out, battle::SpellKind Spell, const FVector& Source,
    const FVector& Target, double Windup);
void AppendPulse(TArray<FTransform>& Out, battle::SpellKind Spell, const FVector& Source,
    const FVector& Target, double Progress, bool bSucceeded = true);
}
