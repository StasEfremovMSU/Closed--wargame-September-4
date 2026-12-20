#pragma once

#include "CoreMinimal.h"
#include "RegimentBattlePlayback.h"

namespace RegimentSiegePotential
{
enum class EMode : uint8 { Off, Motion, Ground, Walls };

inline constexpr int32 PatchSides = 8;
inline constexpr double FieldLiftCm = 25.0;

struct FPatch
{
    FVector Center;
    FVector Rim[PatchSides];
    FVector Direction = FVector::ZeroVector;
    FLinearColor Color;
};

struct FPoint
{
    FVector Location;
    FString Label;
    float Heat;
    bool bCourtyard;
};

struct FView
{
    EMode Mode = EMode::Off;
    TArray<FPoint> Points;
    TArray<FPatch> Patches;
    TArray<TArray<FVector>> Routes;
    TOptional<uint64> LastMotionTick;
    double NextSample = 0.0;
};

inline EMode NextMode(EMode Mode, bool bSiege)
{
    switch (Mode)
    {
    case EMode::Off: return EMode::Motion;
    case EMode::Motion: return bSiege ? EMode::Ground : EMode::Off;
    case EMode::Ground: return bSiege ? EMode::Walls : EMode::Off;
    default: return EMode::Off;
    }
}

inline EMode ParseMode(const FString& Value)
{
    if (Value.Equals(TEXT("motion"), ESearchCase::IgnoreCase))
        return EMode::Motion;
    if (Value.Equals(TEXT("ground"), ESearchCase::IgnoreCase))
        return EMode::Ground;
    if (Value.Equals(TEXT("walls"), ESearchCase::IgnoreCase))
        return EMode::Walls;
    return EMode::Off;
}

inline bool ShouldSampleMotion(uint64 Tick, uint64 LastTick)
{
    constexpr uint64 SampleTicks = 4;
    return Tick >= LastTick && Tick - LastTick >= SampleTicks;
}

inline FVector MotionVelocity(const FVector& Before, const FVector& After)
{
    return (After - Before) / FRegimentBattlePlayback::StepSeconds;
}

inline FLinearColor MotionColor(float MetersPerSecond)
{
    const FLinearColor Blue(FColor(53, 121, 255));
    const FLinearColor Teal(FColor(38, 246, 209));
    const FLinearColor Yellow(FColor(255, 224, 85));
    const FLinearColor Orange(FColor(255, 126, 48));
    if (MetersPerSecond < 1.5f)
        return FMath::Lerp(Blue, Teal, FMath::Clamp(MetersPerSecond / 1.5f, 0.f, 1.f));
    if (MetersPerSecond < 2.8f)
        return FMath::Lerp(Teal, Yellow, (MetersPerSecond - 1.5f) / 1.3f);
    return FMath::Lerp(Yellow, Orange, FMath::Clamp((MetersPerSecond - 2.8f) / 1.2f, 0.f, 1.f));
}

inline FLinearColor SiegeHeatColor(float Heat)
{
    const FLinearColor Cool(FColor(92, 190, 245));
    const FLinearColor Warm(FColor(255, 213, 122));
    const FLinearColor Hot(FColor(255, 105, 78));
    return Heat < .5f ? FMath::Lerp(Cool, Warm, Heat * 2.f) : FMath::Lerp(Warm, Hot, Heat * 2.f - 1.f);
}

inline float Heat(EMode Mode, float Value, float GroundMin, float GroundMax)
{
    if (Mode == EMode::Walls)
        return FMath::Clamp((6.f - Value) / 5.f, 0.f, 1.f);
    return GroundMax > GroundMin ? FMath::Clamp((Value - GroundMin) / (GroundMax - GroundMin), 0.f, 1.f) : 0.f;
}
}
