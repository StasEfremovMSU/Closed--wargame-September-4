#pragma once

#include "CoreMinimal.h"
#include "RegimentBattlePlayback.h"
#include <vector>

namespace battle { struct FieldPotential; struct SiegeGateRoofManning; struct SiegePotentialPoint; struct Vec3; struct World; }

namespace RegimentSiegePotential
{
enum class EMode : uint8 { Off, Motion, Walls, Attack, Defense, Field };

const TCHAR* DeviceSourceLabel(EMode Mode, const battle::World& World, const battle::SiegePotentialPoint& Point);
FString GateRoofSourceLabel(EMode Mode, const std::vector<battle::SiegeGateRoofManning>& Gates,
    const battle::SiegePotentialPoint& Point);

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
    bool bCourt;
};

struct FSurfaceVertex
{
    FVector Location;
    FColor Color;
    uint8 Enclosure;
};

struct FClimbJam
{
    int32 Count = 0;
    uint64 LongestStallTicks = 0;
    bool bGoingUp = false;

    FString Label() const;
};

struct FJamMarker
{
    FVector Location = FVector::ZeroVector;
    int32 Blocked = 0;
    int32 Immobilized = 0;
    int32 Cleared = 0;
    TOptional<FClimbJam> Climb;
};

struct FFieldMarker
{
    FVector Location;
    FText Sector;
    FText Reason;
    FLinearColor Color;
    bool bPreferred;
    bool bRejected;
};

struct FView
{
    EMode Mode = EMode::Off;
    TArray<FPoint> Points;
    TArray<FJamMarker> JamMarkers;
    TArray<FPatch> Patches;
    TArray<FSurfaceVertex> SurfaceVertices;
    TArray<FIntVector> SurfaceTriangles;
    TArray<TArray<FVector>> Routes;
    TOptional<uint64> LastMotionTick;
    TOptional<uint64> LastPotentialTick;
    uint64 LastFieldRegiment = 0;
    FText FieldStatus;
    TArray<FFieldMarker> FieldMarkers;
    double NextSample = 0.0;
};

void UpdateJamMarkers(FView& View, const battle::World& World,
    TFunctionRef<FVector(const battle::Vec3&)> WorldLocation);

inline void AddTerrainTriangle(FView& View, int32 A, int32 B, int32 C)
{
    const FSurfaceVertex Corners[] = {View.SurfaceVertices[A], View.SurfaceVertices[B], View.SurfaceVertices[C]};
    if (Corners[0].Enclosure == Corners[1].Enclosure && Corners[0].Enclosure == Corners[2].Enclosure)
    {
        View.SurfaceTriangles.Add(FIntVector(A, B, C));
        return;
    }

    // Give each corner its share of a boundary cell. Coincident edges have their
    // own colors on either side, leaving no gap and no blended band across a wall.
    const int32 Indices[] = {A, B, C};
    const FVector Center = (Corners[0].Location + Corners[1].Location + Corners[2].Location) / 3.;
    for (int32 Index = 0; Index < 3; ++Index)
    {
        const auto& Corner = Corners[Index];
        const auto& Next = Corners[(Index + 1) % 3];
        const auto& Previous = Corners[(Index + 2) % 3];
        const auto Color = FLinearColor(Corner.Color);
        const auto Edge = [&](const FSurfaceVertex& Other)
        {
            const FColor EdgeColor = Corner.Enclosure == Other.Enclosure
                ? FMath::Lerp(Color, FLinearColor(Other.Color), .5f).ToFColor(true) : Corner.Color;
            return View.SurfaceVertices.Add({(Corner.Location + Other.Location) * .5, EdgeColor, Corner.Enclosure});
        };
        const int32 NextEdge = Edge(Next);
        const int32 PreviousEdge = Edge(Previous);
        FColor CenterColor = Corner.Color;
        if (Corner.Enclosure == Next.Enclosure)
            CenterColor = FMath::Lerp(Color, FLinearColor(Next.Color), .5f).ToFColor(true);
        else if (Corner.Enclosure == Previous.Enclosure)
            CenterColor = FMath::Lerp(Color, FLinearColor(Previous.Color), .5f).ToFColor(true);
        const int32 Middle = View.SurfaceVertices.Add({Center, CenterColor, Corner.Enclosure});
        View.SurfaceTriangles.Add(FIntVector(Indices[Index], NextEdge, Middle));
        View.SurfaceTriangles.Add(FIntVector(Indices[Index], Middle, PreviousEdge));
    }
}

inline bool IsMapMode(EMode Mode)
{
    return Mode == EMode::Walls || Mode == EMode::Attack || Mode == EMode::Defense;
}

inline bool PlaceCourtLabel(FVector2D Anchor, FVector2D LabelSize, const FBox2D& Area,
    TConstArrayView<FBox2D> Used, FBox2D& Bounds)
{
    const FVector2D Max = Area.Max - LabelSize;
    if (Max.X < Area.Min.X || Max.Y < Area.Min.Y)
        return false;

    constexpr double Gap = 4.;
    constexpr double Leader = 12.;
    TArray<double, TInlineAllocator<12>> XPositions{Anchor.X - LabelSize.X * .5};
    TArray<double, TInlineAllocator<12>> YPositions{Anchor.Y - LabelSize.Y - Leader, Anchor.Y + Leader};
    for (const FBox2D& UsedBox : Used)
    {
        XPositions.Add(UsedBox.Min.X - LabelSize.X - Gap);
        XPositions.Add(UsedBox.Max.X + Gap);
        YPositions.Add(UsedBox.Min.Y - LabelSize.Y - Gap);
        YPositions.Add(UsedBox.Max.Y + Gap);
    }

    bool bPlaced = false;
    double Best = TNumericLimits<double>::Max();
    for (double RawX : XPositions)
        for (double RawY : YPositions)
        {
            const FVector2D At(FMath::Clamp(RawX, Area.Min.X, Max.X), FMath::Clamp(RawY, Area.Min.Y, Max.Y));
            const FBox2D Candidate(At, At + LabelSize);
            const double Distance = (Candidate.GetCenter() - Anchor).SizeSquared();
            if (Distance >= Best || Used.ContainsByPredicate([&](const FBox2D& Other) { return Other.Intersect(Candidate); }))
                continue;
            Bounds = Candidate;
            Best = Distance;
            bPlaced = true;
        }
    return bPlaced;
}

inline bool ShouldSampleField(const FView& View, uint64 Tick, uint64 Regiment)
{
    return View.Mode == EMode::Field &&
        (!View.LastPotentialTick.IsSet() || View.LastPotentialTick.GetValue() != Tick || View.LastFieldRegiment != Regiment);
}

inline bool IsModeAvailable(EMode Mode, bool bSiege)
{
    return Mode == EMode::Off || Mode == EMode::Motion || (bSiege ? IsMapMode(Mode) : Mode == EMode::Field);
}

bool UseTacticalCommand(const TCHAR* CommandLine);

void BuildFieldView(FView& View, const battle::FieldPotential& Potential, const battle::Vec3& MoverAt,
    bool bFieldEnabled, TFunctionRef<FVector(const battle::Vec3&)> WorldLocation);

inline FLinearColor FieldHeatColor(float Heat)
{
    const FLinearColor Green(FColor(78, 201, 127));
    const FLinearColor Orange(FColor(255, 164, 47));
    const FLinearColor Red(FColor(255, 65, 46));
    return Heat < .65f ? FMath::Lerp(Green, Orange, Heat / .65f)
        : FMath::Lerp(Orange, Red, (Heat - .65f) / .35f);
}

inline FLinearColor FieldRejectedColor()
{
    return FLinearColor(FColor(174, 174, 174));
}

inline EMode NextMode(EMode Mode, bool bSiege)
{
    if (!bSiege)
        return Mode == EMode::Off ? EMode::Field : Mode == EMode::Field ? EMode::Motion : EMode::Off;
    switch (Mode)
    {
    case EMode::Walls: return EMode::Attack;
    case EMode::Attack: return EMode::Defense;
    case EMode::Defense: return EMode::Off;
    default: return EMode::Walls;
    }
}

inline EMode ParseMode(const FString& Value)
{
    if (Value.Equals(TEXT("field"), ESearchCase::IgnoreCase))
        return EMode::Field;
    if (Value.Equals(TEXT("motion"), ESearchCase::IgnoreCase))
        return EMode::Motion;
    if (Value.Equals(TEXT("attack"), ESearchCase::IgnoreCase) || Value.Equals(TEXT("ground"), ESearchCase::IgnoreCase))
        return EMode::Attack;
    if (Value.Equals(TEXT("defense"), ESearchCase::IgnoreCase))
        return EMode::Defense;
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
    const FLinearColor Blue(FColor(42, 84, 236));
    const FLinearColor Cyan(FColor(45, 217, 240));
    const FLinearColor Yellow(FColor(255, 215, 54));
    const FLinearColor Red(FColor(255, 58, 39));
    if (Heat < 1.f / 3.f)
        return FMath::Lerp(Blue, Cyan, Heat * 3.f);
    if (Heat < 2.f / 3.f)
        return FMath::Lerp(Cyan, Yellow, Heat * 3.f - 1.f);
    return FMath::Lerp(Yellow, Red, Heat * 3.f - 2.f);
}

inline float Heat(EMode Mode, float Value)
{
    return Mode == EMode::Walls ? FMath::Clamp((6.f - Value) / 5.f, 0.f, 1.f)
        : FMath::Clamp(Value / 100.f, 0.f, 1.f);
}
}
