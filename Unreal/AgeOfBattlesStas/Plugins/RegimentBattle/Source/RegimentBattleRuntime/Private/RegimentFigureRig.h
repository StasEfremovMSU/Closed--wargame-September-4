#pragma once

#include "CoreMinimal.h"

struct FReferenceSkeleton;
struct FRegimentInstrumentHold;

// Local +X forward, +Y toward the staff hand. The baked proxy uses the resting sample.
inline FVector RegimentHourglassCarryAxis(double Step = 0., double IdleSway = 0.)
{
    return FVector(.12 + .07 * Step, .14 + .04 * IdleSway, 1.).GetSafeNormal();
}

float RegimentInitialStridePhase(uint64 UnitId);
FRotator RegimentStandardFlutter(double Seconds, float Phase, double DistanceSquared);
FTransform RegimentStandingFigurePose(FTransform GroundPose, double Breath, double Amplitude);

inline constexpr double RegimentFigureReferenceHeight = 165.0;
FTransform RegimentHistoricalDressPose(const FTransform& FigureTransform, double MeshForwardYaw,
    double FeetOffset, double FigureHeight);

enum class ERegimentFigureAnchor : uint8
{
    Torso, Head, LeftShoulder, RightShoulder, LeftForearm, LeftThigh, RightThigh, RightForearm, LeftShin, RightShin,
    LeftHand, RightHand, LeftFoot, RightFoot, Count
};

inline FVector RegimentElvenProxyGrip(bool bLeftHand)
{
    return FVector(19, bLeftHand ? -29 : 29, 93);
}

struct FRegimentFigureAnchors
{
    FTransform Deltas[int32(ERegimentFigureAnchor::Count)];
    const FTransform& At(ERegimentFigureAnchor Anchor) const { return Deltas[int32(Anchor)]; }
};

struct FRegimentRiderTack
{
    FVector Seat{-5.0, 0.0, 121.0};
    FVector RightAnkle{11.0, 32.0, 62.0};
};

struct FRegimentLimbPose
{
    FVector Joint;
    FVector End;
};

FRegimentLimbPose SolveRegimentLimb(FVector Start, FVector Target, double Upper, double Lower, FVector BendDirection);

struct FRegimentMountedBoots
{
    FVector Left;
    FVector Right;
    FQuat FootTurn;
};

enum class ERegimentSarissaRank : uint8 { None, Front, Second, Third, Carry };
enum class ERegimentStrikeWeapon : uint8 { None, Blade, Dagger, Spear, Pike, Bayonet, Club, Count };
enum class ERegimentStrikeVariant : uint8 { First, Second, Third, Count };

ERegimentStrikeVariant RegimentStrikeVariant(uint64 AttackId);

struct FRegimentSarissaStance
{
    FVector HandOffset;
    double Pitch;
};

inline const FVector RegimentSarissaProxyShoulder(4.0, 25.0, 121.0);
FRegimentSarissaStance RegimentSarissaStance(ERegimentSarissaRank Rank);

struct FRegimentKneelingMusketPose
{
    float Kneel;
    float Aim;
    float Recoil;
};

inline constexpr double RegimentKneelingMusketDurationSeconds = 2.7;
FRegimentKneelingMusketPose RegimentKneelingMusketPose(double AgeSeconds, float Gait);

enum class ERegimentLooseThrow : uint8 { None, Javelin, Sling };

inline constexpr double RegimentAncientBowScale = .83 * 1.7;

struct FRegimentFigureMotion
{
    float StridePhase = 0.f;
    float GaitWeight = 0.f;
    float AttackPhase = 0.f;
    bool bArcher = false;
    bool bMounted = false;
    bool bPolearm = false;
    bool bAirborne = false;
    bool bParrying = false;
    float Windup = 0.f;
    TOptional<FRegimentMountedBoots> MountedBoots;
    bool bCourier = false;
    bool bHideStockHead = false;
    ERegimentSarissaRank SarissaRank = ERegimentSarissaRank::None;
    ERegimentStrikeWeapon StrikeWeapon = ERegimentStrikeWeapon::None;
    ERegimentStrikeVariant StrikeVariant = ERegimentStrikeVariant::First;
    float KneelingMusket = 0.f;
    float KneelingMusketAim = 0.f;
    float MusketRecoil = 0.f;
    float MountedFirearmAim = 0.f;
    bool bMountedPistol = false;
    ERegimentLooseThrow LooseWeapon = ERegimentLooseThrow::None;
    bool bLooseRelease = false;
    bool bAncientBow = false;
    bool bOrcBow = false;
    bool bOrcGait = false;
    FVector CastingHand = FVector::ZeroVector; // Left hand, in the 165 cm costume's +X forward frame.
    double CastWeight = 0.;
    bool bCastingWithStaff = false;
    double RisingKneel = 0.;
    double IdleSway = 0.;
    double IdleBreath = 0.;
    bool bElfTimeSorceress = false;
    bool bGreatsword = false;
    bool bDualAxes = false;
    FVector GuardRecoil = FVector::ZeroVector; // Unit's +X forward frame.
    FVector StaggerRecoil = FVector::ZeroVector;
    const FRegimentInstrumentHold* InstrumentHold = nullptr;
    double InstrumentScale = 1.;
};

FTransform RegimentDualAxePose(double Phase, bool bOffhand);

class FRegimentFigureRig
{
public:
    explicit FRegimentFigureRig(const FReferenceSkeleton& Skeleton);

    bool IsValid() const { return bValid; }
    bool HasStockHead() const { return AnchorBones[int32(ERegimentFigureAnchor::Head)] != INDEX_NONE && bValid; }
    FVector GetMeshForward() const { return Forward; }
    double GetMeshForwardYaw() const { return FMath::Atan2(Forward.Y, Forward.X); }
    FVector SeatMountedRider(const FTransform& HorseTransform, const FTransform& FigureTransform, double SaddleHeight) const;
    FVector SeatMountedRider(const FTransform& HorseTransform, const FTransform& FigureTransform, FVector Saddle) const;
    FRegimentMountedBoots MountedBoots(const FTransform& Horse, const FTransform& Figure, FVector RightAnkle) const;
    FTransform Evaluate(const FRegimentFigureMotion& Motion, TArray<FTransform>& LocalPose,
        FRegimentFigureAnchors* Anchors = nullptr) const;
    FTransform LeftShieldDelta(const FRegimentFigureAnchors& Anchors) const;
    FTransform OfficerShieldPose(const FRegimentFigureAnchors& Anchors, double Scale) const;
    FTransform LeftAxeGrip(const FRegimentFigureAnchors& Anchors) const;
    FTransform LeftAxeGrip(const FRegimentFigureAnchors& Anchors, const FRegimentFigureMotion& Motion) const;

private:
    enum EJoint : uint8
    {
        LeftArm, LeftForearm, RightArm, RightForearm, LeftThigh, LeftShin, RightThigh, RightShin, JointCount
    };

    TArray<FTransform> BindPose;
    TArray<FTransform, TInlineAllocator<48>> RestSpace;
    TArray<int32> Parents;
    TArray<int8> JointByBone;
    FVector BoneDirection[JointCount] = {};
    double BoneLength[JointCount] = {};
    int32 AnchorBones[int32(ERegimentFigureAnchor::Count)] = {};
    FVector Forward = FVector::ForwardVector;
    FVector Right = FVector::RightVector;
    int32 PelvisBone = INDEX_NONE;
    int32 UpperBodyBone = INDEX_NONE;
    int32 LeftHand = INDEX_NONE;
    int32 RightHand = INDEX_NONE;
    int32 LeftFoot = INDEX_NONE;
    int32 RightFoot = INDEX_NONE;
    FTransform NeutralLeftForearm = FTransform::Identity;
    bool bValid = false;
};
