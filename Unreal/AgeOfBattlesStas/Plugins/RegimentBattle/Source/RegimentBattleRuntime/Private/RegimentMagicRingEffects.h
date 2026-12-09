#pragma once

#include "CoreMinimal.h"
#include "RegimentMagicEffects.h"
#include "Templates/Function.h"
#include "battle/Magic.h"

struct FRegimentMagicRingCue
{
    battle::UnitId Caster{};
    uint64 DueTick = 0;
    FVector Center = FVector::ZeroVector;
    TStaticArray<FVector, 5> Anchors{};
    TStaticArray<int32, 5> SchoolBatches{0, 1, 2, 3, 4};
    bool bActive = false;
    bool bGrave = false;
    bool bAutomatic = false;
    bool bReleased = false;
    float Phase = 0.f; // Normalized growth before resolution, then seconds relative to the visual release.
};

namespace RegimentMagicRing
{
inline constexpr int32 StrandCount = 5;
inline constexpr int32 DarkBatch = 5;
inline constexpr int32 EdgeBatch = 6;
inline constexpr int32 AccentBatch = 7;
inline constexpr int32 AshBatch = 8;
inline constexpr int32 BatchCount = 9;
inline constexpr int32 InstanceBudget = 260;
inline constexpr double ReleaseSeconds = 0.7 * RegimentMagicEffects::AnimationTimeScale;

TStaticArray<int32, StrandCount> HumanColorBatches(const TStaticArray<battle::MagicSchool, StrandCount>& Schools);
TArray<FRegimentMagicRingCue> CollectWindups(const battle::World& World,
    TFunctionRef<FVector(const battle::Vec3&)> GroundAt);
void UpdateCues(TArray<FRegimentMagicRingCue>& Cues, TArray<FRegimentMagicRingCue> Windups,
    std::span<const battle::BattleEvent> Events = {});
void SamplePhases(TArray<FRegimentMagicRingCue>& Cues, uint64 Tick, double Fraction);
FRegimentMagicRingCue SelectFeedbackCue(TConstArrayView<FRegimentMagicRingCue> Cues, const FRegimentMagicRingCue& Previous);
FLinearColor BatchColor(int32 Batch);
float EffectPhase(const FRegimentMagicRingCue& Cue, uint64 Tick, double Fraction);
double GrowthPhase(const FRegimentMagicRingCue& Cue);
void Append(TArray<FTransform>* Batches, const FRegimentMagicRingCue& Cue);
}
