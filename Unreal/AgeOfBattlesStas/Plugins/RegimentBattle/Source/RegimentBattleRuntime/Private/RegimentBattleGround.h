#pragma once

#include "Math/Vector.h"
#include "Misc/Optional.h"
#include "RegimentMergon.h"
#include "RegimentPalaepaphosEarthworks.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Terrain.h"
THIRD_PARTY_INCLUDES_END

// The simulation stores planar positions. Picking uses the same surface as the rendered feet.
inline TOptional<FVector> RegimentGroundPoint(const FVector& RayOrigin, const FVector& Ray,
    const FVector& FieldOrigin, const std::optional<battle::TerrainHill>& Hill,
    std::span<const battle::Obstacle> Earthworks = {}, const FMergonFortress* Fortress = nullptr)
{
    if (FMath::IsNearlyZero(Ray.Z))
        return {};
    const double Base = (FieldOrigin.Z - RayOrigin.Z) / Ray.Z;
    if (!Fortress && !Hill && Earthworks.empty())
        return Base > 0.0 ? TOptional<FVector>(RayOrigin + Ray * Base) : TOptional<FVector>{};
    if (Ray.Z >= 0.0)
        return {};
    constexpr double Cm = 100.0;
    const bool bSignedRelief = Hill && Hill->relief >= battle::TerrainRelief::HistoricalFirst;
    const double HillLimit = Hill ? Cm * Hill->height_m : 0.0;
    const double LocalLimit = Earthworks.empty() ? 0.0 : RegimentPalaepaphosReliefLimitCm;
    constexpr double RavineLimit = 730.;
    const auto BaseHit = Base > 0.0 ? TOptional<FVector>(RayOrigin + Ray * Base) : TOptional<FVector>{};
    const auto GroundClearance = [&](double Distance)
    {
        const FVector Position = RayOrigin + Ray * Distance - FieldOrigin;
        if (Fortress)
            return Position.Z - Fortress->WalkingHeightCm({Position.X, Position.Y});
        const double Ground = Hill ? Cm * battle::HillHeight(*Hill,
            {float(Position.X / Cm), float(Position.Y / Cm), 0.f}) : 0.0;
        const double Earthwork = Earthworks.empty() ? 0.0
            : RegimentPalaepaphosReliefCm(Earthworks, FVector2D(Position.X, Position.Y));
        return Position.Z - Ground - Earthwork;
    };
    const double Maximum = Fortress ? FMergonFortress::UpperCourtCm * FMergonFortress::Scale : HillLimit + LocalLimit;
    const double Depth = Fortress ? RavineLimit : (bSignedRelief ? HillLimit : 0.0) + LocalLimit;
    double Start = FMath::Max(0.0, Base + Maximum / Ray.Z);
    double End = Base - Depth / Ray.Z;
    if (Start > End || End <= 0.0)
        return {};
    const auto ClipAxis = [&](double Position, double Direction, double Radius)
    {
        if (FMath::IsNearlyZero(Direction))
            return FMath::Abs(Position) <= Radius;
        const double A = (-Radius - Position) / Direction;
        const double B = (Radius - Position) / Direction;
        Start = FMath::Max(Start, FMath::Min(A, B));
        End = FMath::Min(End, FMath::Max(A, B));
        return Start <= End;
    };
    const FVector Relative = RayOrigin - FieldOrigin;
    if (!Fortress && Hill && Earthworks.empty() && (!ClipAxis(Relative.X, Ray.X, Hill->radius_x_m * Cm) ||
        !ClipAxis(Relative.Y, Ray.Y, Hill->radius_y_m * Cm)))
        return BaseHit;

    const auto SurfaceHit = [&](double Distance, double Clearance) -> TOptional<FVector>
    {
        // A retaining face can reverse the clearance without touching the walking surface.
        constexpr double FortressHitToleranceCm = .25;
        if (Fortress && !FMath::IsNearlyZero(Clearance, FortressHitToleranceCm))
            return {};
        return RayOrigin + Ray * Distance;
    };
    const double StartClearance = GroundClearance(Start);
    if (StartClearance <= 0.0)
        return SurfaceHit(Start, StartClearance);

    double Clear = Start;
    const int32 TerrainSamples = Fortress
        ? FMath::Clamp(FMath::CeilToInt(Ray.Size2D() * (End - Start) / 25.), 32, 4096)
        : Earthworks.empty() ? 32 : 64;
    for (int32 Index = 1; Index <= TerrainSamples; ++Index)
    {
        double Hit = FMath::Lerp(Start, End, double(Index) / TerrainSamples);
        if (GroundClearance(Hit) > 0.0)
        {
            Clear = Hit;
            continue;
        }
        for (int32 Refinement = 0; Refinement < 12; ++Refinement)
        {
            const double Mid = (Clear + Hit) * .5;
            if (GroundClearance(Mid) > 0.0)
                Clear = Mid;
            else
                Hit = Mid;
        }
        return SurfaceHit(Hit, Fortress ? GroundClearance(Hit) : 0.0);
    }
    return Fortress ? TOptional<FVector>{} : BaseHit;
}
