#pragma once

#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
THIRD_PARTY_INCLUDES_END

namespace RegimentSiegePresentation
{
inline FTransform DeviceTransform(const battle::World& World, const battle::SiegeEquipmentState& Device,
    const FVector& Origin, double Alpha)
{
    using Phase = battle::SiegeEquipmentPhase;
    const auto& Fort = *World.scenario.fortress;
    const double Seconds = (double(World.tick - Device.phase_started) + Alpha) / 20.;
    const double Yaw = FMath::RadiansToDegrees(double(Device.pose.yaw));
    FVector At = Origin + FVector(Device.pose.position.x, Device.pose.position.y, Device.pose.position.z) * 100.;
    const FVector Forward = FRotator(0., Yaw, 0.).Vector();
    const FQuat Facing(FRotator(0., Yaw + 90., 0.));
    if (Device.kind == battle::SiegeEquipmentKind::Ladder)
    {
        const double Raised = Device.phase == Phase::Emplaced ? 1. :
            Device.phase == Phase::Raising
                ? FMath::SmoothStep(0., double(battle::SiegeLadderRaiseTicks) / 20., Seconds) : 0.;
        const FQuat Lift(FVector::ForwardVector, HALF_PI * (1. - Raised));
        const double Height = Fort.walk_height * 100.;
        // The carried ladder is balanced around its midpoint. Raising plants the base on the ground.
        const bool bCarrying = Device.phase == Phase::Carrying;
        const double CarryHeight = Device.phase == Phase::Parked ? 28. : 108.;
        const double Bob = bCarrying ? 4. * FMath::Sin(Seconds * 11.) : 0.;
        At -= Forward * (.48 * Height * (1. - Raised));
        At.Z += (CarryHeight + Bob) * (1. - Raised);
        return FTransform(Facing * Lift, At, FVector(1., (245. - 80.) / 164., Height / 612.));
    }

    if (Device.phase == Phase::Striking)
    {
        const double Impact = double(battle::SiegeRamImpactTicks) / 20.;
        const double Extend = FMath::SmoothStep(0., Impact, Seconds);
        const double Recoil = 1. - FMath::SmoothStep(Impact, Impact + .37, Seconds);
        At += Forward * (31. * Extend * Recoil - 12. * FMath::Sin(PI * (1. - Extend)));
    }
    return FTransform(Facing, At);
}

inline uint32 PointedSegment(const battle::World& World, const FVector& Origin, const FVector& EyeCm,
    const FVector& Ray)
{
    if (!World.scenario.fortress)
        return 0;
    const auto& Fort = *World.scenario.fortress;
    float BestTime = 1.f;
    uint32 Result = 0;
    for (uint32 Id = 1; Id <= World.scenario.siege_segments.size(); ++Id)
    {
        if (!battle::SiegeSegmentIntact(World, Id))
            continue;
        const auto& Segment = World.scenario.siege_segments[Id - 1];
        const auto& Bounds = Segment.bounds;
        const double Height = (Segment.kind == battle::SiegeSegmentKind::Gate ? 1.23 : 1.10) * Fort.walk_height;
        const FBox Box(Origin + 100. * FVector(Bounds.min_x, Bounds.min_y, 0.),
            Origin + 100. * FVector(Bounds.max_x, Bounds.max_y, Height));
        FVector Hit, Normal;
        float Time = 0.f;
        if (FMath::LineExtentBoxIntersection(Box, EyeCm, EyeCm + Ray * 100000., FVector::ZeroVector,
            Hit, Normal, Time) && Time < BestTime)
        {
            BestTime = Time;
            Result = Id;
        }
    }
    return Result;
}
}