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
inline constexpr int32 TimeBatch = 13;
inline constexpr int32 DemonBodyBatch = 14;
inline constexpr int32 DemonLeftWingBatch = 15;
inline constexpr int32 DemonRightWingBatch = 16;
inline constexpr int32 ForestBatch = 17;
inline constexpr int32 BatchCount = 18;
inline constexpr double DemonContact = .8;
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
bool HasWingedDemon(battle::SpellKind Spell, bool bSucceeded);
void AppendWingedDemon(TArray<FTransform>& Bodies, TArray<FTransform>& Left, TArray<FTransform>& Right,
    TArray<FTransform>& Smoke, const FVector& Hand, const FVector& Victim, double Progress);
void AppendGraveHarvest(TArray<FTransform>& Out, const FVector& Body, const FVector& Mage, double Progress);
void AppendElementImpact(TArray<FTransform>& Out, battle::SpellKind Spell, const FVector& Center, double Progress);
void AppendWallDispersal(TArray<FTransform>& Out, const FVector& Center, const FVector& HalfExtent, double Progress);

FVector CastingHand(battle::SpellKind Spell, double Windup);
void AppendWindup(TArray<FTransform>& Out, battle::SpellKind Spell, const FVector& Source,
    const FVector& Target, double Windup);
void AppendPulse(TArray<FTransform>& Out, battle::SpellKind Spell, const FVector& Source,
    const FVector& Target, double Progress, bool bSucceeded = true);
}
