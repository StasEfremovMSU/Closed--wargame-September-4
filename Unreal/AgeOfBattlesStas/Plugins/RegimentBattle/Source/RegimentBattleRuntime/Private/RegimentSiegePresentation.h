#pragma once

#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
THIRD_PARTY_INCLUDES_END

namespace RegimentSiegePresentation
{
inline constexpr const TCHAR* LadderAsset =
    TEXT("/BattleScenery/Meshes/AntiqueFortress/FortLadder.FortLadder");
inline constexpr const TCHAR* TowerBodyAsset =
    TEXT("/BattleScenery/Meshes/SiegeTower8513/FortSiegeTower8513Body.FortSiegeTower8513Body");
inline constexpr const TCHAR* TowerBridgeAsset =
    TEXT("/BattleScenery/Meshes/SiegeTower8513/FortSiegeTower8513Bridge.FortSiegeTower8513Bridge");
inline constexpr const TCHAR* OpenRoundTowerAsset =
    TEXT("/BattleScenery/Meshes/RoyalCastle/TowerRoundHighOpen.TowerRoundHighOpen");

inline FTransform TowerBridgePose(const FTransform& Tower, battle::SiegeTowerPhase Phase, double SincePhase)
{
    using E = battle::SiegeTowerPhase;
    const double Progress = Phase == E::Deployed ? 1. : Phase == E::Lowering
        ? FMath::SmoothStep(0., 1., SincePhase / double(battle::SiegeTowerLowerTicks)) : 0.;
    const FQuat Lift(FVector::ForwardVector, (1. - Progress) * UE_DOUBLE_HALF_PI);
    return FTransform(Tower.GetRotation() * Lift,
        Tower.TransformPosition({0., battle::SiegeTowerBridgeHingeM, battle::SiegeTowerBridgeHeightM}),
        Tower.GetScale3D());
}

inline FTransform TowerRopePose(const FTransform& Body, const FTransform& Bridge, double Side)
{
    // The split FBXs are in metres, with the bridge's hinge as its origin.
    const auto Fairlead = Body.TransformPosition({Side * 1.41, 2.115, 9.30});
    const auto Eye = Bridge.TransformPosition({Side * 1.41, 3.14, .02});
    const FVector Delta = Eye - Fairlead;
    const double Width = .0004 * Body.GetScale3D().X;
    return FTransform(FQuat::FindBetweenNormals(FVector::UpVector, Delta.GetSafeNormal()),
        (Fairlead + Eye) * .5, FVector(Width, Width, Delta.Length() / 100.));
}

inline int32 SelectedMageTower(const battle::World* World, battle::UnitId OverviewMage = {})
{
    if (!World || !World->scenario.fortress || !World->scenario.fortress->castle_town ||
        World->outcome != battle::BattleOutcome::Running)
        return INDEX_NONE;
    const auto* Mage = battle::FindUnit(*World, World->controlled ? World->controlled : OverviewMage);
    if (!Mage || !Mage->alive)
        return INDEX_NONE;
    const auto Officer = std::ranges::find(World->officers, Mage->id, &battle::OfficerSpec::unit);
    if (Officer == World->officers.end() || Officer->magic_school == battle::MagicSchool::None)
        return INDEX_NONE;
    const auto& Fort = *World->scenario.fortress;
    const float Radius = battle::MarchRoundTowerGalleryRadius(Fort);
    const float Gallery = battle::MarchFortressTowerWalkHeight(Fort);
    const auto Towers = battle::MarchFortressTowers(Fort);
    for (int32 Corner = 0; Corner < int32(Towers.size()); ++Corner)
    {
        auto Center = Towers[Corner];
        Center.z += Gallery;
        if (FMath::Abs(Mage->pose.position.z - Center.z) <= .25f && battle::Distance(Mage->pose.position, Center) <= Radius)
            return Corner;
    }
    return INDEX_NONE;
}


// Centre line of the authored FortLadder rails in imported Unreal coordinates.
inline const FVector LadderRailFoot(0., 0., 1.2);
inline const FVector LadderRailTip(0., -164., 612.);
inline constexpr double LadderRailWidth = 38.;
inline constexpr double LadderRailEnvelope = 8.2;

struct FLightRamPart
{
    FTransform Pose;
    bool bWheel = false;
    bool bIron = false;
};

// Open wheeled carriage in the same local axes and proportions as FortRam.
inline const FLightRamPart LightRamParts[] = {
    {FTransform(FRotator::ZeroRotator, {0., 0., 52.}, {1.56, 3.40, .20})},
    {FTransform(FRotator::ZeroRotator, {0., -145., 88.}, {1.55, .18, .52})},
    {FTransform(FRotator::ZeroRotator, {0., 136., 88.}, {1.55, .18, .52})},
    {FTransform(FRotator::ZeroRotator, {0., -16., 123.}, {.34, 4.00, .34})},
    {FTransform(FRotator::ZeroRotator, {0., -254., 123.}, {.49, .88, .43}), false, true},
    {FTransform(FRotator(90., 0., 0.), {-94., -136., 37.}, {.74, .74, .22}), true},
    {FTransform(FRotator(90., 0., 0.), {94., -136., 37.}, {.74, .74, .22}), true},
    {FTransform(FRotator(90., 0., 0.), {-94., 136., 37.}, {.74, .74, .22}), true},
    {FTransform(FRotator(90., 0., 0.), {94., 136., 37.}, {.74, .74, .22}), true},
};

inline FTransform DeviceTransform(const battle::World& World, const battle::SiegeEquipmentState& Device,
    const FVector& Origin, const FVector& Ground, double Alpha, const FBox& MeshBounds,
    TFunctionRef<double(const FVector&)> GroundZ)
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
        const bool bRaising = Device.phase == Phase::Raising;
        const bool bEmplaced = Device.phase == Phase::Emplaced;
        const bool bCarrying = Device.phase == Phase::Carrying;
        const double Progress = FMath::Clamp(Seconds / (double(battle::SiegeLadderRaiseTicks) / 20.), 0., 1.);
        const double WallRun = (battle::SiegeExteriorLadderRunM - Fort.wall_half_thickness) * 100.;
        const double Lean = WallRun + 6.;
        const double WallZ = Origin.Z + 100. * battle::SiegeLadderWallRise(Fort, Device);
        const double FootHeight = LadderRailEnvelope;
        const double GradeOrigin = bRaising || bEmplaced || bCarrying ? Ground.Z : Origin.Z;
        const double Height = FMath::Max(1., WallZ - GradeOrigin - FootHeight) * Lean / WallRun;
        const auto Run = LadderRailTip - LadderRailFoot;
        const FVector Scale(1., Lean / -Run.Y, Height / Run.Z);
        const double Length = FMath::Sqrt(Height * Height + Lean * Lean);
        const double HalfLength = .5 * Length;
        const double WallPitch = FMath::Atan2(Height, Lean);
        const double RailThickness = LadderRailEnvelope * Scale.GetMax();
        double Pitch = WallPitch;
        if (bRaising && Progress < 1.)
        {
            // The crew plants the foot first. Sample the backward footprint
            // to start above the ditch and lift through vertical onto the wall.
            const FVector Side = Facing.GetAxisX() * LadderRailWidth;
            double BackElevation = 0.;
            constexpr int32 Samples = 24;
            for (int32 Part = 1; Part <= Samples; ++Part)
            {
                const double Reach = Length * double(Part) / Samples;
                const FVector Point = Ground - Forward * Reach;
                const double Soil = FMath::Max(GroundZ(Point - Side), GroundZ(Point + Side));
                BackElevation = FMath::Max(BackElevation, FMath::Atan2(
                    Soil - Ground.Z + RailThickness - FootHeight, Reach));
            }
            constexpr double VerticalAt = .52;
            constexpr double Vertical = UE_DOUBLE_HALF_PI;
            Pitch = Progress < VerticalAt
                ? FMath::Lerp(UE_DOUBLE_PI - BackElevation, Vertical, FMath::SmoothStep(0., VerticalAt, Progress))
                : FMath::Lerp(Vertical, WallPitch, FMath::SmoothStep(VerticalAt, 1., Progress));
        }
        else if (!bRaising && !bEmplaced)
        {
            Pitch = FMath::Atan2(GroundZ(Ground + Forward * HalfLength) - GroundZ(Ground - Forward * HalfLength), Length);
            if (bCarrying)
                Pitch += UE_DOUBLE_PI;
        }
        const FQuat Lift(FVector::ForwardVector, WallPitch - Pitch);
        const FQuat Rotation = Facing * Lift;
        const FVector Axis = Rotation.RotateVector(Run * Scale);
        double Clearance = FootHeight;
        if (!bRaising && !bEmplaced)
        {
            At -= Axis * .5;
            const FVector Side = Rotation.GetAxisX() * LadderRailWidth;
            // A whole laid-down ladder can bridge a ditch. Check the soil under
            // both rails along its length so the ends stay above rising ground.
            constexpr int32 Samples = 12;
            for (int32 Part = 0; Part <= Samples; ++Part)
            {
                const FVector Point = At + Axis * (double(Part) / Samples);
                const double Soil = FMath::Max(GroundZ(Point - Side), GroundZ(Point + Side));
                Clearance = FMath::Max(Clearance, Soil - Point.Z + RailThickness + 6.);
            }
        }
        const double HandHeight = 108. + 4. * FMath::Sin(Seconds * 11.);
        At.Z += bCarrying ? FMath::Max(Clearance, HandHeight) : Clearance;
        At -= Rotation.RotateVector(LadderRailFoot * Scale);
        return FTransform(Rotation, At, Scale);
    }

    const bool bLightRam = battle::IsPalaepaphosLightRam(World, Device);
    const double RamScale = bLightRam ? battle::PalaepaphosLightRamScale : 1.;
    if (Device.phase == Phase::Striking)
    {
        const double Impact = double(battle::SiegeRamImpactTicks) / 20.;
        const double Extend = FMath::SmoothStep(0., Impact, Seconds);
        const double Recoil = 1. - FMath::SmoothStep(Impact, Impact + .37, Seconds);
        At += Forward * (RamScale * (31. * Extend * Recoil - 12. * FMath::Sin(PI * (1. - Extend))));
    }
    if (!bLightRam)
        At.Z -= MeshBounds.Min.Z;
    return FTransform(Facing, At, FVector(RamScale));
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
