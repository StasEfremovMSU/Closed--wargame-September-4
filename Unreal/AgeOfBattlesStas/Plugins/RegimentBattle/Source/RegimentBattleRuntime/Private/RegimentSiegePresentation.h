#pragma once

#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
THIRD_PARTY_INCLUDES_END

namespace RegimentSiegePresentation
{
inline constexpr const TCHAR* LadderAsset =
    TEXT("/BattleScenery/Meshes/AntiqueFortress/FortLadder.FortLadder");

struct FLadderEnds
{
    FVector Foot;
    FVector Tip;
    double RailRadius;
};

inline FLadderEnds BoundLadder(const FBox& Bounds)
{
    // At each end the cedar rails project past their centre line by their radius.
    const double RailRadius = FMath::Clamp(Bounds.GetExtent().X * .18, 5., 10.);
    const double CenterX = Bounds.GetCenter().X;
    return {
        {CenterX, Bounds.Max.Y - RailRadius, Bounds.Min.Z + RailRadius},
        {CenterX, Bounds.Min.Y + RailRadius, Bounds.Max.Z - RailRadius},
        RailRadius
    };
}

inline FTransform DeviceTransform(const battle::World& World, const battle::SiegeEquipmentState& Device,
    const FVector& Ground, double Alpha, const FBox& MeshBounds)
{
    using Phase = battle::SiegeEquipmentPhase;
    const auto& Fort = *World.scenario.fortress;
    const double Seconds = (double(World.tick - Device.phase_started) + Alpha) / 20.;
    const double Yaw = FMath::RadiansToDegrees(double(Device.pose.yaw));
    FVector At = Ground;
    const FVector Forward = FRotator(0., Yaw, 0.).Vector();
    const FQuat Facing(FRotator(0., Yaw + 90., 0.));
    if (Device.kind == battle::SiegeEquipmentKind::Ladder)
    {
        const double Raised = Device.phase == Phase::Emplaced ? 1. :
            Device.phase == Phase::Raising
                ? FMath::SmoothStep(0., double(battle::SiegeLadderRaiseTicks) / 20., Seconds) : 0.;
        const FLadderEnds Ends = BoundLadder(MeshBounds);
        const double Height = Fort.walk_height * 100.;
        const double Lean = (battle::SiegeExteriorLadderRunM - Fort.wall_half_thickness) * 100.;
        const auto Run = Ends.Tip - Ends.Foot;
        const FVector Scale(1., Lean / FMath::Max(1., -Run.Y), Height / FMath::Max(1., Run.Z));
        // Align the slanted centre line with the ground in the portable pose.
        const double Horizontal = FMath::Atan2(Height, Lean);
        const FQuat Lift(FVector::ForwardVector, Horizontal * (1. - Raised));
        const FQuat Rotation = Facing * Lift;
        const bool bCarrying = Device.phase == Phase::Carrying || Device.phase == Phase::Raising;
        const double Bob = Device.phase == Phase::Carrying ? 4. * FMath::Sin(Seconds * 11.) : 0.;
        const double PortableHeight = bCarrying ? 108. + Bob : Ends.RailRadius;
        At -= Forward * (.5 * FMath::Sqrt(Height * Height + Lean * Lean) * (1. - Raised));
        At.Z += FMath::Lerp(PortableHeight, Ends.RailRadius, Raised);
        At -= Rotation.RotateVector(Ends.Foot * Scale);
        return FTransform(Rotation, At, Scale);
    }

    if (Device.phase == Phase::Striking)
    {
        const double Impact = double(battle::SiegeRamImpactTicks) / 20.;
        const double Extend = FMath::SmoothStep(0., Impact, Seconds);
        const double Recoil = 1. - FMath::SmoothStep(Impact, Impact + .37, Seconds);
        At += Forward * (31. * Extend * Recoil - 12. * FMath::Sin(PI * (1. - Extend)));
    }
    At.Z -= MeshBounds.Min.Z;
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