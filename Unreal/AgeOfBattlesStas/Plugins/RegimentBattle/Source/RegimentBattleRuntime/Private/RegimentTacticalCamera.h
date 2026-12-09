#pragma once

#include "RegimentMissionRoster.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "Misc/Optional.h"

THIRD_PARTY_INCLUDES_START
#include "battle/MarchMission.h"
THIRD_PARTY_INCLUDES_END

inline constexpr float RegimentOrderOverviewFov = 90.f;

struct FRegimentView
{
    FVector Location;
    FRotator Rotation;
    float FieldOfView = RegimentOrderOverviewFov;
};

inline FRegimentView RegimentOrderOverviewView(const FVector& Origin, const battle::TerrainFieldBounds& Field,
    const std::optional<battle::TerrainHill>& Hill, double AspectRatio)
{
    // The camera maintains horizontal FOV. Convert height into the same units to fit both axes.
    constexpr double UsableScreenFraction = .8;
    const double HalfSpan = 100.0 * FMath::Max(double(Field.half_width_m), Field.half_height_m * AspectRatio);
    const double HalfFovTangent = FMath::Tan(FMath::DegreesToRadians(double(RegimentOrderOverviewFov) * .5));
    const double Clearance = Hill ? double(Hill->height_m) * 150.0 : 0.0;
    const double Altitude = HalfSpan / (UsableScreenFraction * HalfFovTangent) + Clearance;
    return {Origin + FVector(0, 0, Altitude), FRotator(-90, -90, 0)};
}

class FRegimentSpellTargetCamera
{
public:
    FRegimentView View(const FRegimentView& Overview) const
    {
        if (TransitionStart)
        {
            const auto& Start = TransitionStart.GetValue();
            if (TransitionSeconds <= 0.)
                return Start;
            const double Blend = FMath::SmoothStep(0., PullbackSeconds, TransitionSeconds);
            return {FMath::Lerp(Start.Location, Overview.Location, Blend),
                FQuat::Slerp(Start.Rotation.Quaternion(), Overview.Rotation.Quaternion(), Blend).Rotator(),
                FMath::Lerp(Start.FieldOfView, Overview.FieldOfView, float(Blend))};
        }
        return {Location.Get(Overview.Location), Overview.Rotation, Overview.FieldOfView};
    }

    void BeginTransition(const FRegimentView& Start)
    {
        Reset();
        TransitionStart = Start;
    }

    bool IsTransitioning() const { return TransitionStart.IsSet(); }
    bool IsAtPersonalView() const { return IsTransitioning() && TransitionSeconds <= 0.; }

    void AdvanceTransition(double DeltaSeconds)
    {
        if (TransitionStart)
        {
            TransitionSeconds += DeltaSeconds;
            if (TransitionSeconds >= PullbackSeconds)
                TransitionStart.Reset();
        }
    }

    void Pan(const FRegimentView& Overview, const FVector& Origin, const battle::TerrainFieldBounds& Field,
        FVector2D ScreenDirection, double DeltaSeconds)
    {
        if (IsTransitioning() || ScreenDirection.IsNearlyZero())
            return;

        const FRotator Heading(0., Overview.Rotation.Yaw, 0.);
        const FVector ScreenOffset = Heading.RotateVector(
            FVector(ScreenDirection.Y, ScreenDirection.X, 0.).GetClampedToMaxSize(1.));
        const FVector Current = View(Overview).Location;
        const double Speed = (Current.Z - Origin.Z) * .8;
        const FVector Next = Current + ScreenOffset * Speed * FMath::Clamp(DeltaSeconds, 0., .1);
        const double HalfWidth = Field.half_width_m * 100.;
        const double HalfHeight = Field.half_height_m * 100.;
        Location = FVector(FMath::Clamp(Next.X, Origin.X - HalfWidth, Origin.X + HalfWidth),
            FMath::Clamp(Next.Y, Origin.Y - HalfHeight, Origin.Y + HalfHeight), Current.Z);
    }

    void Zoom(const FRegimentView& Overview, const FVector& Anchor, double HighestGroundZ, double Wheel)
    {
        const auto Current = View(Overview).Location;
        const double Scale = FMath::Pow(.78, FMath::Clamp(Wheel, -10., 10.));
        const double DesiredZ = Anchor.Z + (Current.Z - Anchor.Z) * Scale;
        if (DesiredZ >= Overview.Location.Z - UE_KINDA_SMALL_NUMBER)
        {
            Reset();
            return;
        }
        constexpr double GroundClearance = 400.;
        const double MinZ = FMath::Min(Overview.Location.Z, FMath::Max(HighestGroundZ, Anchor.Z) + GroundClearance);
        const double RayScale = (FMath::Max(DesiredZ, MinZ) - Anchor.Z) / (Current.Z - Anchor.Z);
        Location = Anchor + (Current - Anchor) * RayScale;
    }

    void Reset()
    {
        Location.Reset();
        TransitionStart.Reset();
        TransitionSeconds = 0.;
    }

private:
    static constexpr double PullbackSeconds = .6;
    TOptional<FVector> Location;
    TOptional<FRegimentView> TransitionStart;
    double TransitionSeconds = 0.;
};

inline double RegimentMetersPerHorizontalPixel(double Depth, float FieldOfView, int32 ViewWidth)
{
    constexpr double CentimetersPerMeter = 100.0;
    const double HalfFovTangent = FMath::Tan(FMath::DegreesToRadians(double(FieldOfView) * .5));
    return ViewWidth > 0 ? 2. * FMath::Max(0., Depth) * HalfFovTangent / (CentimetersPerMeter * ViewWidth) : 0.;
}

inline TOptional<FVector> RegimentFieldCursor(const FVector& Hit, const FVector& Origin,
    const battle::TerrainFieldBounds& Field, double PixelMargin)
{
    constexpr double CentimetersPerMeter = 100.0;
    const FVector Point = (Hit - Origin) / CentimetersPerMeter;
    const double HalfWidth = Field.half_width_m;
    const double HalfHeight = Field.half_height_m;
    if (FMath::Abs(Point.X) > HalfWidth + PixelMargin || FMath::Abs(Point.Y) > HalfHeight + PixelMargin)
        return {};
    return FVector(FMath::Clamp(Point.X, -HalfWidth, HalfWidth), FMath::Clamp(Point.Y, -HalfHeight, HalfHeight), Point.Z);
}

inline TOptional<FVector> RegimentOrderOverviewCursor(const FVector& Hit, const FVector& Origin,
    const battle::TerrainFieldBounds& Field, double CameraZ, int32 ViewWidth)
{
    // Deprojection rounds to whole pixels, which can put a click on the visible edge just outside the field.
    const double Margin = ViewWidth > 0
        ? RegimentMetersPerHorizontalPixel(CameraZ - Hit.Z, RegimentOrderOverviewFov, ViewWidth) + .01 : 0.;
    return RegimentFieldCursor(Hit, Origin, Field, Margin);
}

inline double RegimentSpellTargetMetersPerPixel(const FVector& Hit, const FRegimentView& View, int32 ViewWidth)
{
    return RegimentMetersPerHorizontalPixel(FVector::DotProduct(Hit - View.Location, View.Rotation.Vector()),
        View.FieldOfView, ViewWidth);
}

inline TOptional<FVector> RegimentSpellTargetCursor(const FVector& Hit, const FVector& Origin,
    const battle::TerrainFieldBounds& Field, const FRegimentView& View, int32 ViewWidth)
{
    const double Margin = ViewWidth > 0 ? RegimentSpellTargetMetersPerPixel(Hit, View, ViewWidth) + .01 : 0.;
    return RegimentFieldCursor(Hit, Origin, Field, Margin);
}

class FRegimentMapFlight
{
public:
    static constexpr double IntroSeconds = 1.6;
    static constexpr double OrbitSeconds = 18.0;

    void Start(const FVector& Location, const FRotator& Rotation, const FVector& FieldOrigin, battle::MarchField Field)
    {
        Initial = {Location, Rotation};
        Origin = FieldOrigin;
        Radius = FVector2D(Field.HalfWidth() * 120.0, Field.HalfHeight() * 120.0);
        Altitude = Radius.Size() * .78;
        const FVector Offset = Location - Origin;
        StartAngle = Offset.IsNearlyZero(1.0) ? -UE_DOUBLE_PI * .5 :
            FMath::Atan2(Offset.Y / Radius.Y, Offset.X / Radius.X);
        Elapsed = 0.0;
        bActive = true;
    }

    bool IsActive() const { return bActive; }
    void Stop() { bActive = false; }

    FRegimentView Sample(double Seconds) const
    {
        const double Travel = FMath::SmoothStep(0.0, 1.0, (Seconds - IntroSeconds) / OrbitSeconds);
        const double Angle = StartAngle + 2.0 * UE_DOUBLE_PI * Travel;
        const FVector Position = Origin + FVector(Radius.X * FMath::Cos(Angle), Radius.Y * FMath::Sin(Angle), Altitude);
        const FRotator LookAt = (Origin - Position).Rotation();
        if (Seconds >= IntroSeconds)
            return {Position, LookAt};

        const double Blend = FMath::SmoothStep(0.0, IntroSeconds, Seconds);
        return {FMath::Lerp(Initial.Location, Position, Blend),
            FQuat::Slerp(Initial.Rotation.Quaternion(), LookAt.Quaternion(), Blend).Rotator()};
    }

    FRegimentView Advance(double DeltaSeconds)
    {
        Elapsed = FMath::Min(Elapsed + DeltaSeconds, IntroSeconds + OrbitSeconds);
        bActive = Elapsed < IntroSeconds + OrbitSeconds;
        return Sample(Elapsed);
    }

private:
    FRegimentView Initial = {FVector::ZeroVector, FRotator::ZeroRotator};
    FVector Origin = FVector::ZeroVector;
    FVector2D Radius = FVector2D::ZeroVector;
    double Altitude = 0.0;
    double StartAngle = 0.0;
    double Elapsed = 0.0;
    bool bActive = false;
};

inline FVector RegimentFlightCameraLocation(FVector Position, const FVector& Origin,
    battle::MarchField Field, const std::optional<battle::TerrainHill>& Hill)
{
    const FVector Meters = (Position - Origin) / 100.0;
    const double Ground = Hill ? 100.0 * battle::HillHeight(*Hill, {float(Meters.X), float(Meters.Y), 0.0f}) : 0.0;
    const double HeightLimit = 13000.0 * FMath::Max(1.0, MissionCameraScale(Field));
    Position.Z = Origin.Z + FMath::Clamp(Position.Z - Origin.Z, Ground + 150.0, HeightLimit);
    return Position;
}

class FRegimentFollowCamera
{
public:
    void Frame(double ViewYaw, int32 Strength)
    {
        Orbit = FRotator(-43.0, ViewYaw, 0.0);
        Distance = FMath::Clamp(1800.0 + 210.0 * FMath::Sqrt(double(FMath::Max(1, Strength))), 2600.0, 9400.0);
    }

    void Zoom(double Steps)
    {
        Distance = FMath::Clamp(Distance * FMath::Pow(.80, FMath::Clamp(Steps, -5., 5.)), 1300.0, 12000.0);
    }

    FRegimentView Advance(const FRegimentView& Current, FVector Target, float DeltaSeconds,
        FVector Origin, battle::MarchField Field, const std::optional<battle::TerrainHill>& Hill) const
    {
        const float Step = FMath::Clamp(DeltaSeconds, 0.f, .1f);
        const FVector Desired = RegimentFlightCameraLocation(Target - Orbit.Vector() * Distance, Origin, Field, Hill);
        const FVector Location = RegimentFlightCameraLocation(
            FMath::VInterpTo(Current.Location, Desired, Step, 5.5f), Origin, Field, Hill);
        const auto Aim = (Target - Location).Rotation();
        return {Location, FMath::RInterpTo(Current.Rotation, Aim, Step, 7.5f)};
    }

private:
    FRotator Orbit = FRotator(-43.0, 0.0, 0.0);
    double Distance = 3400.0;
};

inline FVector RegimentCameraZoomTarget(const FVector& Camera, const FVector& Anchor, double Steps,
    const FVector& Origin, battle::MarchField Field, const std::optional<battle::TerrainHill>& Hill)
{
    constexpr double ScalePerStep = .78;
    const FVector Desired = Anchor + (Camera - Anchor) * FMath::Pow(ScalePerStep, FMath::Clamp(Steps, -10., 10.));
    const auto Fits = [&](const FVector& Position)
    {
        return RegimentFlightCameraLocation(Position, Origin, Field, Hill).Equals(Position, .001);
    };
    if (Fits(Desired))
        return Desired;

    // Stop along the viewing ray so the cursor does not slide at either height limit.
    double Clear = 0.0;
    double BeyondLimit = 1.0;
    for (int32 Probe = 0; Probe < 16; ++Probe)
    {
        const double Fraction = (Clear + BeyondLimit) * .5;
        if (Fits(FMath::Lerp(Camera, Desired, Fraction)))
            Clear = Fraction;
        else
            BeyondLimit = Fraction;
    }
    return FMath::Lerp(Camera, Desired, Clear);
}
