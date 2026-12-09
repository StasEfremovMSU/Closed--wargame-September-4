#pragma once

#include "CoreMinimal.h"

namespace RegimentBookMagic
{
enum class EGesture : uint8 { Point, Sweep, Raise, Press, Gather, Hurl, Ward, Lower, TraceDial, UnwindDial };
enum class EShape : uint8
{
    Burst, Arc, Ring, Wall, Spiral, Ground, Column, Veil,
    Shards, Thread, Glyph, Crest, Halo, Disperse, Shockwave, Echo
};

struct FSpellVisual
{
    EGesture Gesture;
    EShape Shape;
    float RadiusCm;
    float HeightCm;
    uint8 Count;
};

bool DescribeEffect(FStringView SpellId, FSpellVisual& Out);
FVector CastingHand(EGesture Gesture, double Progress);
FVector FlightCenter(const FSpellVisual& Visual, const FVector& Source, const FVector& Target, double Progress);
void AppendWindup(TArray<FTransform>& Out, const FSpellVisual& Visual, const FVector& Source,
    const FVector& Target, double Progress);
void AppendPulse(TArray<FTransform>& Out, const FSpellVisual& Visual, const FVector& Source,
    const FVector& Target, double Progress, bool bSucceeded);
}
