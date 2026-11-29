#pragma once

#include "Containers/UnrealString.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"

namespace battle { enum class BattlePlatform : uint8; }
struct FRegimentAncientFigure;

namespace RegimentFieldGun
{
enum class ETrainVehicle : uint8 { Limber, Caisson, Count };
enum class EWreckPart : uint8 { Carriage, LeftWheel, RightWheel, Barrel, Count };
inline constexpr double TrainHorseCenterCm = 145.0;
inline constexpr double WreckSettleTicks = 26.0;
bool HasTrain(battle::BattlePlatform Platform, FStringView Era);
FRegimentAncientFigure BuildTrainVehicle(ETrainVehicle Vehicle);
FRegimentAncientFigure BuildLightGun(bool bLimbered);
FRegimentAncientFigure BuildLightGunCarriage();
FRegimentAncientFigure BuildLightGunCrew();
FRegimentAncientFigure BuildWreckPart(EWreckPart Part);
FTransform TrainPose(ETrainVehicle Vehicle, const FVector& GunGround, const FQuat& Facing);
bool StagesTrainBehindSlot(uint32 Slot, uint32 Columns, uint32 SlotCount);

inline double AdvanceCoupling(double Progress, bool bTraveling, double ElapsedTicks)
{
    const double Delta = FMath::Max(ElapsedTicks, 0.0) / (bTraveling ? 14.0 : 33.0);
    return FMath::Clamp(Progress + (bTraveling ? Delta : -Delta), 0.0, 1.0);
}

inline FTransform CarriagePose(double Coupling)
{
    const double Turn = FMath::SmoothStep(0.0, .80, Coupling);
    const double Draw = FMath::SmoothStep(.11, 1.0, Coupling);
    const double Lift = FMath::SmoothStep(.65, 1.0, Coupling);
    return FTransform(FRotator(-12 * Lift, 180 * Turn, 0),
        FVector(-251 * Draw, 72 * FMath::Sin(UE_DOUBLE_PI * Turn), 4 * Lift));
}

inline FTransform LimberPose(double Coupling)
{
    if (Coupling >= 1.0)
        return FTransform::Identity;
    const double Approach = FMath::SmoothStep(.20, 1.0, Coupling);
    const double Arc = FMath::Sin(UE_DOUBLE_PI * .5 * Approach);
    return FTransform(FRotator(0, 16 * FMath::Sin(UE_DOUBLE_PI * Approach), 0),
        FVector(FMath::Lerp(-775.0, 0.0, Approach), -205 * Arc, 0));
}

inline FTransform CrewPose(double Coupling)
{
    const double Walk = FMath::SmoothStep(0.0, 1.0, Coupling);
    return FTransform(FRotator(0, 27 * FMath::Sin(UE_DOUBLE_PI * Walk), 0), FVector(-230 * Walk, 36 * Walk, 0));
}

inline FTransform WreckPose(EWreckPart Part, double Age, double Scatter)
{
    const double Fall = FMath::SmoothStep(0.0, WreckSettleTicks, Age);
    if (Part == EWreckPart::Carriage)
        return FTransform(FRotator(11 * Fall, -13 * Fall * Scatter, 17 * Fall * Scatter),
            FVector(-44 * Fall, 11 * Fall * Scatter, 0));
    if (Part == EWreckPart::Barrel)
        return FTransform(FRotator(-6 * Fall, 76 * Fall * Scatter, -27 * Fall),
            FVector(104 * Fall, 92 * Fall * Scatter, 67 * (1 - Fall)));
    const double Side = Part == EWreckPart::LeftWheel ? -1.0 : 1.0;
    // Stagger the wheels so the two rims do not land together.
    const double Roll = FMath::SmoothStep(Side > 0.0 ? 3.0 : 0.0, WreckSettleTicks, Age);
    return FTransform(FRotator(-104 * Roll * Side, 26 * Roll * Side, 78 * Roll * Side),
        FVector(12 + Side * 102 * Roll, Side * (64 + 97 * Roll), 18 * FMath::Sin(UE_DOUBLE_PI * .5 * Roll)));
}

inline constexpr double MuzzleForwardCm = 148.0;
inline constexpr double MuzzleHeightCm = 99.0;
inline constexpr double MaxRecoilCm = 17.0;

inline FVector MuzzleOffset()
{
    return {MuzzleForwardCm, 0.0, MuzzleHeightCm};
}

inline FVector MuzzleAt(const FVector& Base, double YawRadians)
{
    return Base + FVector(FMath::Cos(YawRadians) * MuzzleForwardCm,
        FMath::Sin(YawRadians) * MuzzleForwardCm, MuzzleHeightCm);
}

inline double RecoilAt(double AgeTicks)
{
    constexpr double RecoveryTicks = 9.0;
    return AgeTicks >= 0.0 && AgeTicks < RecoveryTicks
        ? MaxRecoilCm * FMath::Square(1.0 - AgeTicks / RecoveryTicks) : 0.0;
}
}
