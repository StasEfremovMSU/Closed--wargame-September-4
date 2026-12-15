#pragma once

#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "battle/Orders.h"

namespace RegimentOfficerView
{
struct FParryContact
{
    bool Observe(const battle::BattleEvent& Event, battle::UnitId Officer, const FVector& Away, double Now)
    {
        using Result = battle::PersonalCombatResult;
        if (!Officer || Event.source != Officer || Event.kind != battle::EventKind::Parried ||
            (Event.personal_result != Result::Parry && Event.personal_result != Result::PerfectParry) ||
            Event.id.value <= LastEvent)
            return false;
        Defender = Officer;
        LastEvent = Event.id.value;
        Started = Now;
        Direction = Away.GetSafeNormal2D() * (Event.personal_result == Result::PerfectParry ? .78 : 1.);
        return true;
    }

    FVector Deflection(battle::UnitId Officer, double Now) const
    {
        const double Age = Now - Started;
        if (!Defender || Defender != Officer || Age < 0. || Age >= .20)
            return FVector::ZeroVector;
        return Direction * (FMath::Lerp(.65, 1., FMath::SmoothStep(0., .035, Age)) *
            (1. - FMath::SmoothStep(.035, .20, Age)));
    }

    void Clear() { Defender = {}; }

private:
    battle::UnitId Defender{};
    uint64 LastEvent = 0;
    double Started = 0.;
    FVector Direction = FVector::ZeroVector;
};

inline double HitKick(const battle::BattleEvent& Event, bool bOwnAttack, bool bIncoming)
{
    using Result = battle::PersonalCombatResult;
    if (Event.kind != battle::EventKind::Hit || Event.amount <= 0.f)
        return 0.;
    if (bIncoming)
        return battle::IsPersonalStrike(Event.personal_result) ? 1. : .68;
    if (bOwnAttack && battle::IsPersonalStrike(Event.personal_result))
        return Event.personal_result == Result::HeavyStrike ? .88 : .43;
    return 0.;
}

inline FTransform ShieldPose(double Raise, const FVector& Deflection, const FVector& MeshOrigin, double Height)
{
    const FVector Center = FMath::Lerp(FVector(60, -43, -46), FVector(58, -28, -21), Raise) + Deflection * 13.;
    const double Scale = 58. / FMath::Max(1., Height);
    const FQuat Rotation = FRotator(3. - Raise * 12. + Deflection.X * 22.,
        -14. + Raise * 10. + Deflection.Y * 35., Deflection.Y * 22.).Quaternion();
    return FTransform(Rotation, Center - Rotation.RotateVector(MeshOrigin * Scale), FVector(Scale));
}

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
