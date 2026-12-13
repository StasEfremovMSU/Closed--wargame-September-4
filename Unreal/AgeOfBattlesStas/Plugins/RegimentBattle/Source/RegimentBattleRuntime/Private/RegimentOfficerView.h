#pragma once

#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"

namespace RegimentOfficerView
{
inline FVector Eyes(const FVector& Footing, bool bMounted)
{
    return Footing + FVector(0, 0, bMounted ? 219.0 : 159.0);
}

inline FVector DragonEyes(const FVector& Footing, double Yaw)
{
    return Footing + FRotator(0., Yaw, 0.).Vector() * 310. + FVector(0., 0., 485.);
}

inline double Pitch(double Angle, bool bFirstPerson)
{
    return bFirstPerson ? FMath::Clamp(Angle, -74.0, 74.0) : FMath::Clamp(Angle, -63.0, 24.0);
}

inline FRotator MouseLook(double Yaw, double CurrentPitch, double X, double Y, double Sensitivity, bool bFirstPerson)
{
    return FRotator(Pitch(CurrentPitch + Y * .28 * Sensitivity, bFirstPerson),
        FMath::UnwindDegrees(Yaw + X * .33 * Sensitivity), 0.0);
}

inline double ZoomDistance(double Distance, double WheelSteps)
{
    return FMath::Clamp(Distance * FMath::Pow(.78, FMath::Clamp(WheelSteps, -10.0, 10.0)), 230.0, 3200.0);
}

inline float FieldOfView(bool bFirstPerson)
{
    return bFirstPerson ? 90.f : 76.f;
}

inline double BladeReach(double Age, double Windup)
{
    const double Draw = .45 * Windup;
    if (Age < Draw)
        return -.26 * FMath::SmoothStep(0.0, Draw, Age);
    if (Age < Windup)
        return FMath::Lerp(-.26, 1.0, FMath::SmoothStep(Draw, Windup, Age));
    return 1.0 - FMath::SmoothStep(Windup, Windup + .24, Age);
}
}
