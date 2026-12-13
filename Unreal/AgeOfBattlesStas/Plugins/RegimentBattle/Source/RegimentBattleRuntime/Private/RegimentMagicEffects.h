#pragma once

#include "CoreMinimal.h"
#include "RegimentBookMagicVisuals.h"
#include "Templates/Function.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Magic.h"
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
inline constexpr int32 FirstDetailBatch = 18;
inline constexpr int32 DetailPaletteCount = 10;
inline constexpr int32 FirstPersistentBatch = FirstDetailBatch + DetailPaletteCount;
inline constexpr int32 LightAuraBatch = FirstPersistentBatch;
inline constexpr int32 GrassBatch = LightAuraBatch + 1;
inline constexpr int32 PoisonBladeBatch = GrassBatch + 1;
inline constexpr int32 GraniteAuraBatch = PoisonBladeBatch + 1;
inline constexpr int32 NetBatch = GraniteAuraBatch + 1;
inline constexpr int32 WindBatch = NetBatch + 1;
inline constexpr int32 StoneWallBatch = WindBatch + 1;
inline constexpr int32 StoneChipBatch = StoneWallBatch + 1;
inline constexpr int32 BatchCount = StoneChipBatch + 1;
inline constexpr int32 MaxPersistentInstancesPerBatch = 144;
// Across all simultaneous casts: at most 192 detail instances per palette, 1920 per frame.
inline constexpr int32 MaxDetailInstancesPerPalette = 192;
inline constexpr double DemonContact = .8;
inline constexpr double FireRelease = .48;
inline constexpr double AnimationTimeScale = 1.5;
inline constexpr double WindupTailTicks = battle::MagicWindupTicks * (AnimationTimeScale - 1.);
inline constexpr double DemonDiveTicks = battle::WingedDemonContactDelayTicks - WindupTailTicks;
inline constexpr double DurationTicks = 13. * AnimationTimeScale;
inline constexpr double WallDispersalTicks = 28. * AnimationTimeScale;
inline constexpr double GraveHarvestTicks = 20. * AnimationTimeScale;
int32 BatchIndex(battle::SpellKind Spell);
int32 DetailBatchIndex(battle::SpellKind Spell);
int32 PersistentBatchIndex(battle::SpellKind Spell);
FLinearColor BatchColor(int32 Index);
const RegimentBookMagic::FSpellVisual* BookVisual(battle::SpellKind Spell);

double PulseDuration(battle::SpellKind Spell);
double WindupPhase(double TicksSinceDue);
void AppendWingedDemon(TArray<FTransform>& Bodies, TArray<FTransform>& Left, TArray<FTransform>& Right,
    TArray<FTransform>& Smoke, const FVector& Hand, const FVector& Victim, double Progress, bool bHitAtContact);
void AppendGraveHarvest(TArray<FTransform>& Out, const FVector& Body, const FVector& Mage, double Progress);
void AppendElementImpact(TArray<FTransform>& Out, battle::SpellKind Spell, const FVector& Center, double Progress);
void AppendWallDispersal(TArray<FTransform>& Out, const FVector& Center, const FVector& HalfExtent, double Progress);
void AppendPersistent(TArray<FTransform>& Out, battle::SpellKind Spell, const FTransform& Anchor, double Tick, uint64 Seed);
void AppendStoneWall(TArray<FTransform>& Out, const FVector& Center, battle::SpellCircle Circle, int32 Result,
    uint64 Seed, TFunctionRef<double(const FVector&)> GroundHeight);

FVector CastingHand(battle::SpellKind Spell, double Windup);
void AppendWindup(TArray<FTransform>& Out, battle::SpellKind Spell, const FVector& Source,
    const FVector& Target, double Windup);
void AppendPulse(TArray<FTransform>& Out, battle::SpellKind Spell, const FVector& Source,
    const FVector& Target, double Progress, bool bSucceeded = true);
void AppendDetailWindup(TArray<FTransform>& Out, battle::SpellKind Spell, const FVector& Hand,
    const FVector& Target, double Progress);
void AppendDetailPulse(TArray<FTransform>& Out, battle::SpellKind Spell, const FVector& Source,
    const FVector& Target, double Progress, bool bSucceeded);
}
