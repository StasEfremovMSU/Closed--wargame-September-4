#pragma once

#include "CoreMinimal.h"

namespace RegimentSiegePotential
{
enum class EMode : uint8 { Off, Ground, Walls };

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
    double NextSample = 0.0;
};

inline EMode NextMode(EMode Mode)
{
    switch (Mode)
    {
    case EMode::Off: return EMode::Ground;
    case EMode::Ground: return EMode::Walls;
    default: return EMode::Off;
    }
}

inline EMode ParseMode(const FString& Value)
{
    if (Value.Equals(TEXT("ground"), ESearchCase::IgnoreCase))
        return EMode::Ground;
    if (Value.Equals(TEXT("walls"), ESearchCase::IgnoreCase))
        return EMode::Walls;
    return EMode::Off;
}

inline float Heat(EMode Mode, float Value, float GroundMin, float GroundMax)
{
    if (Mode == EMode::Walls)
        return FMath::Clamp((6.f - Value) / 5.f, 0.f, 1.f);
    return GroundMax > GroundMin ? FMath::Clamp((Value - GroundMin) / (GroundMax - GroundMin), 0.f, 1.f) : 0.f;
}
}
