#include "RegimentFigureRig.h"

#include "ReferenceSkeleton.h"
#include "RegimentAncientFigures.h"
#include "RegimentMusicians.h"
#include "RegimentFigureAppearance.h"
#include "RegimentFigureIdle.h"
#include "RegimentBattlePlayback.h"
#include "battle/Combat.h"

float RegimentInitialStridePhase(uint64 UnitId)
{
    const uint32 Variation = RegimentFigureHash(UnitId ^ 0x9e3779b97f4a7c15ull);
    return float(Variation >> 16) * (2.f * UE_PI / 65536.f);
}

ERegimentStrikeVariant RegimentStrikeVariant(uint64 AttackId)
{
    return ERegimentStrikeVariant(RegimentFigureHash(AttackId) % uint32(ERegimentStrikeVariant::Count));
}

FRegimentKneelingMusketPose RegimentKneelingMusketPose(double AgeSeconds, float Gait)
{
    constexpr double Windup = battle::KneelingFireWindupTicks * FRegimentBattlePlayback::StepSeconds;
    const double Settling = FMath::SmoothStep(-Windup, 0.0, AgeSeconds);
    const double Standing = FMath::SmoothStep(1.80, RegimentKneelingMusketDurationSeconds, AgeSeconds);
    const float Recoil = AgeSeconds < 0.0 ? 0.f : float(1.0 - FMath::SmoothStep(.05, .25, AgeSeconds));
    const float Kneel = float(Settling * (1.0 - Standing)) * (1.f - FMath::SmoothStep(.05f, .32f, Gait));
    return { Kneel, FMath::Max(Kneel, Recoil), Recoil };
}

FRotator RegimentStandardFlutter(double Seconds, float Phase, double DistanceSquared)
{
    const double Weight = 1.0 - FMath::SmoothStep(FMath::Square(2600.0), FMath::Square(5400.0), DistanceSquared);
    const double Wave = Seconds * 2.8 + Phase;
    return FRotator(2.1 * FMath::Sin(Wave * 1.21) * Weight,
        (5.4 * FMath::Sin(Wave) + 1.6 * FMath::Sin(Wave * 1.7)) * Weight, 0.0);
}

FTransform RegimentStandingFigurePose(FTransform GroundPose, double Breath, double Amplitude)
{
    // Scale from the ground contact so an instanced figure can breathe without lifting its feet.
    if (Breath != 0.0)
    {
        auto Scale = GroundPose.GetScale3D();
        Scale.Z *= RegimentIdle::HeightScale(Breath, Amplitude);
        GroundPose.SetScale3D(Scale);
    }
    return GroundPose;
}

FTransform RegimentHistoricalDressPose(const FTransform& FigureTransform, double MeshForwardYaw,
    double FeetOffset, double FigureHeight)
{
    // Dress is authored in a 165 cm, X-forward frame on the wearer's feet.
    const FQuat Rotation = FigureTransform.GetRotation() * FQuat(FVector::UpVector, MeshForwardYaw);
    const FVector Feet = FigureTransform.GetTranslation() - Rotation.RotateVector(FVector(0, 0, FeetOffset));
    return FTransform(Rotation, Feet, FVector(FigureHeight / RegimentFigureReferenceHeight));
}

FRegimentLimbPose SolveRegimentLimb(FVector Start, FVector Target, double Upper, double Lower, FVector BendDirection)
{
    const FVector Change = Target - Start;
    const FVector Axis = Change.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, -FVector::UpVector);
    const double Distance = FMath::Clamp(Change.Size(), FMath::Abs(Upper - Lower) + .001, Upper + Lower - .001);
    const double JointAlong = (Upper * Upper - Lower * Lower + Distance * Distance) / (2.0 * Distance);
    const double JointOut = FMath::Sqrt(FMath::Max(0.0, Upper * Upper - JointAlong * JointAlong));
    FVector Bend = FVector::VectorPlaneProject(BendDirection, Axis).GetSafeNormal();
    if (Bend.IsNearlyZero())
    {
        FVector Other;
        Axis.FindBestAxisVectors(Bend, Other);
    }
    return {Start + Axis * JointAlong + Bend * JointOut, Start + Axis * Distance};
}

FRegimentSarissaStance RegimentSarissaStance(ERegimentSarissaRank Rank)
{
    switch (Rank)
    {
    case ERegimentSarissaRank::Front: return {{22.0, 3.0, -23.0}, 3.0};
    case ERegimentSarissaRank::Second: return {{22.0, 3.0, 12.0}, 12.0};
    case ERegimentSarissaRank::Third: return {{22.0, 3.0, 28.0}, 16.0};
    default: return {{17.0, 3.0, -24.0}, 76.0};
    }
}

namespace
{
struct FStrikeFrame
{
    FVector Hand;
    FVector Axis;
};

struct FStrikeClip
{
    FStrikeFrame Draw;
    FStrikeFrame Contact;
    FStrikeFrame FollowThrough;
};

// Each frame specifies the hand relative to the shoulder in centimeters, followed by the weapon axis.
// Both are expressed in the figure's forward, right and up directions.
const FStrikeClip StrikeClips[][int32(ERegimentStrikeVariant::Count)] = {
    { // Sword and sabre: side cut, descending cut, rising backhand.
        {{{4, 33, 6}, {-.34, .82, .58}}, {{43, 13, -4}, {.85, -.64, .18}}, {{29, -28, -15}, {.19, -.94, -.20}}},
        {{{-3, 10, 34}, {-.49, .10, .88}}, {{38, -4, 18}, {.89, -.03, -.44}}, {{35, -8, -24}, {.42, -.14, -.90}}},
        {{{19, -25, -25}, {-.33, -.79, -.58}}, {{44, -15, -12}, {.91, .26, .41}}, {{28, 27, 21}, {.36, .86, .37}}},
    },
    { // Dagger: forward jab, short descending stab, upward stroke across the body.
        {{{0, 3, -28}, {.83, .12, .43}}, {{39, -4, -12}, {1, -.08, .02}}, {{29, 0, -16}, {.92, -.08, .29}}},
        {{{4, 15, 20}, {-.14, .25, .97}}, {{27, 10, 10}, {.72, -.04, -.69}}, {{25, 4, -22}, {.49, -.11, -.86}}},
        {{{8, -15, -37}, {.49, -.58, -.65}}, {{36, -19, -27}, {.78, -.40, .49}}, {{29, 6, 8}, {.68, .30, .67}}},
    },
    { // Spear and lance: straight, high and low thrusts.
        {{{2, 8, -25}, {.82, .03, .57}}, {{48, 1, -8}, {1, 0, .04}}, {{39, 3, -10}, {.99, 0, .14}}},
        {{{-4, 16, 15}, {.55, .08, .83}}, {{39, 10, 22}, {.95, -.09, .30}}, {{33, 7, 17}, {.96, -.01, .28}}},
        {{{0, 21, -37}, {.91, .17, -.31}}, {{44, 13, -28}, {.93, -.13, -.34}}, {{35, 18, -30}, {.89, .04, -.45}}},
    },
    { // Pike: axial push, raised push and lowered push with little lateral travel.
        {{{-2, 4, -21}, {.97, 0, .23}}, {{46, 2, -15}, {1, 0, .06}}, {{35, 3, -18}, {.98, 0, .17}}},
        {{{6, 4, 1}, {.90, 0, .44}}, {{39, 3, 14}, {.95, 0, .32}}, {{34, 3, 10}, {.93, 0, .37}}},
        {{{2, 6, -33}, {.99, 0, .10}}, {{43, 5, -33}, {.98, 0, -.19}}, {{33, 5, -32}, {.99, 0, -.09}}},
    },
    { // Musket: straight lunge, high extension and diagonal upward lunge.
        {{{-2, 1, -19}, {1, 0, .03}}, {{44, -3, -11}, {1, 0, .04}}, {{33, -5, -12}, {1, 0, .08}}},
        {{{4, 13, 1}, {.90, -.09, .42}}, {{37, 2, 17}, {.95, -.06, .30}}, {{28, -8, 14}, {.99, -.09, .10}}},
        {{{5, 15, -34}, {.95, .19, -.25}}, {{37, -17, -25}, {.96, -.20, .20}}, {{31, -15, -2}, {.93, -.19, .32}}},
    },
    { // A heavy club rises above the shoulder, then comes down through the target.
        {{{-9, 36, 44}, {-.28, .34, .94}}, {{42, -4, 5}, {.60, -.33, -.79}}, {{29, -36, -34}, {.18, -.56, -.91}}},
        {{{-19, 6, 48}, {-.43, .04, .91}}, {{44, 5, 10}, {.62, .02, -.80}}, {{32, 7, -39}, {.30, .02, -.95}}},
        {{{-5, -25, 45}, {-.26, -.37, .95}}, {{37, 14, 8}, {.58, .34, -.81}}, {{25, 40, -36}, {.24, .57, -.88}}},
    },
};
static_assert(UE_ARRAY_COUNT(StrikeClips) == int32(ERegimentStrikeWeapon::Count) - 1);

FStrikeFrame BlendStrike(const FStrikeFrame& A, const FStrikeFrame& B, double Weight)
{
    return {FMath::Lerp(A.Hand, B.Hand, Weight), FMath::Lerp(A.Axis, B.Axis, Weight)};
}

FStrikeFrame SampleStrike(const FStrikeClip& Clip, const FStrikeFrame& Rest, double Phase, double Windup)
{
    if (Windup > 0.0)
        return BlendStrike(Rest, Clip.Draw, Windup);
    if (Phase < .22)
        return BlendStrike(Rest, Clip.Draw, FMath::SmoothStep(0.0, .22, Phase));
    if (Phase < .5)
        return BlendStrike(Clip.Draw, Clip.Contact, FMath::SmoothStep(.22, .5, Phase));
    if (Phase < .74)
        return BlendStrike(Clip.Contact, Clip.FollowThrough, FMath::SmoothStep(.5, .74, Phase));
    return BlendStrike(Clip.FollowThrough, Rest, FMath::SmoothStep(.74, 1.0, Phase));
}

FStrikeClip SarissaStrike(const FRegimentSarissaStance& Stance, ERegimentStrikeVariant Variant)
{
    // Keep every shaft in its file. Adjacent raised ranks differ by four degrees.
    constexpr double PitchVariation = 1.5;
    const auto Frame = [&Stance](double Reach, double Height, double Tilt, double GripOffset)
    {
        return FStrikeFrame{Stance.HandOffset + FVector(Reach, GripOffset, Height),
            FRotator(Stance.Pitch + Tilt, 0.0, 0.0).Vector()};
    };
    switch (Variant)
    {
    case ERegimentStrikeVariant::Second:
        // The higher grip moves outside the shoulder. Increasing reach alone
        // converges on the straight grip when the arm reaches full extension.
        return {Frame(-8, 5, PitchVariation, 4), Frame(29, 6, PitchVariation, 9),
            Frame(12, 4, PitchVariation * .5, 5)};
    case ERegimentStrikeVariant::Third:
        return {Frame(-9, -4, -PitchVariation, -3), Frame(23, -6, -PitchVariation, -4),
            Frame(9, -4, -PitchVariation * .5, -2)};
    default:
        const FVector Axis = FRotator(Stance.Pitch, 0.0, 0.0).Vector();
        return {{Stance.HandOffset - Axis * 8.0, Axis}, {Stance.HandOffset + Axis * 26.0, Axis},
            {Stance.HandOffset + Axis * 11.0, Axis}};
    }
}
}

FTransform RegimentDualAxePose(double Phase, bool bOffhand)
{
    // The main-hand impact is at .50 and the second impact is at .70.
    const double Contact = bOffhand ? .70 : .50;
    const double Start = bOffhand ? .31 : 0.;
    const double End = bOffhand ? 1. : .90;
    const double Local = Phase < Contact
        ? .5 * FMath::Clamp((Phase - Start) / (Contact - Start), 0., 1.)
        : .5 + .5 * FMath::Clamp((Phase - Contact) / (End - Contact), 0., 1.);
    const double Side = bOffhand ? -1. : 1.;
    const FStrikeClip Clip = {
        {{-8, Side * 20, 33}, {-.36, Side * .18, .92}},
        {{46, Side * 3, 5}, {.45, Side * .34, -.83}},
        {{23, -Side * 17, -34}, {.18, -Side * .55, -.82}},
    };
    const auto Frame = SampleStrike(Clip, {{20, Side * 7, -39}, {.58, 0, 1}}, Local, 0.);
    return FTransform(FRotationMatrix::MakeFromZY(Frame.Axis, FVector::ForwardVector).ToQuat(), Frame.Hand);
}

FRegimentFigureRig::FRegimentFigureRig(const FReferenceSkeleton& Skeleton)
    : BindPose(Skeleton.GetRefBonePose())
{
    const int32 NumBones = BindPose.Num();
    Parents.Reserve(NumBones);
    JointByBone.Init(INDEX_NONE, NumBones);
    RestSpace.Reserve(NumBones);
    for (int32 Bone = 0; Bone < NumBones; ++Bone)
    {
        const int32 Parent = Parents.Add_GetRef(Bone == 0 ? INDEX_NONE : Skeleton.GetParentIndex(Bone));
        RestSpace.Add(Parent == INDEX_NONE ? BindPose[Bone] : BindPose[Bone] * RestSpace[Parent]);
    }

    // The LOWPO rig names the hips at the base of the spine chain "spine".
    PelvisBone = Skeleton.FindBoneIndex(TEXT("spine"));
    UpperBodyBone = Skeleton.FindBoneIndex(TEXT("spine_001"));
    LeftFoot = Skeleton.FindBoneIndex(TEXT("foot_L"));
    RightFoot = Skeleton.FindBoneIndex(TEXT("foot_R"));
    const int32 Toe = Skeleton.FindBoneIndex(TEXT("toe_L"));
    LeftHand = Skeleton.FindBoneIndex(TEXT("hand_L"));
    RightHand = Skeleton.FindBoneIndex(TEXT("hand_R"));
    if (LeftFoot == INDEX_NONE || RightFoot == INDEX_NONE || Toe == INDEX_NONE ||
        LeftHand == INDEX_NONE || RightHand == INDEX_NONE)
        return;

    const FVector FootForward = (RestSpace[Toe].GetLocation() - RestSpace[LeftFoot].GetLocation()).GetSafeNormal2D();
    if (FootForward.IsNearlyZero())
        return;
    Forward = FootForward;
    Right = FVector::CrossProduct(FVector::UpVector, Forward);

    static const FName Bones[JointCount] = {
        TEXT("upper_arm_L"), TEXT("forearm_L"), TEXT("upper_arm_R"), TEXT("forearm_R"),
        TEXT("thigh_L"), TEXT("shin_L"), TEXT("thigh_R"), TEXT("shin_R")
    };
    static const FName Children[JointCount] = {
        TEXT("forearm_L"), TEXT("hand_L"), TEXT("forearm_R"), TEXT("hand_R"),
        TEXT("shin_L"), TEXT("foot_L"), TEXT("shin_R"), TEXT("foot_R")
    };
    for (int32 Joint = 0; Joint < JointCount; ++Joint)
    {
        const int32 Bone = Skeleton.FindBoneIndex(Bones[Joint]);
        const int32 Child = Skeleton.FindBoneIndex(Children[Joint]);
        if (Bone == INDEX_NONE || Child == INDEX_NONE || Parents[Child] != Bone)
            return;
        BoneDirection[Joint] = BindPose[Child].GetLocation().GetSafeNormal();
        // Stirrup targets and hips are in component centimeters. The imported rigs
        // store joint offsets below a scaled root, so local lengths are not usable here.
        BoneLength[Joint] = FVector::Distance(RestSpace[Bone].GetLocation(), RestSpace[Child].GetLocation());
        if (BoneDirection[Joint].IsNearlyZero())
            return;
        JointByBone[Bone] = static_cast<int8>(Joint);
    }
    const FName AttachmentBones[] = { NAME_None, TEXT("spine_006"), TEXT("upper_arm_L"), TEXT("upper_arm_R"), TEXT("forearm_L"),
        TEXT("thigh_L"), TEXT("thigh_R"), TEXT("forearm_R"), TEXT("shin_L"), TEXT("shin_R"),
        TEXT("hand_L"), TEXT("hand_R"), TEXT("foot_L"), TEXT("foot_R") };
    static_assert(UE_ARRAY_COUNT(AttachmentBones) == int32(ERegimentFigureAnchor::Count));
    for (int32 Index = 1; Index < UE_ARRAY_COUNT(AttachmentBones); ++Index)
        AnchorBones[Index] = Skeleton.FindBoneIndex(AttachmentBones[Index]);
    bValid = true;
    FRegimentFigureAnchors Neutral;
    TArray<FTransform> Idle;
    Evaluate({}, Idle, &Neutral);
    NeutralLeftForearm = Neutral.At(ERegimentFigureAnchor::LeftForearm);
}

FVector FRegimentFigureRig::SeatMountedRider(const FTransform& HorseTransform,
    const FTransform& FigureTransform, double SaddleHeight) const
{
    return SeatMountedRider(HorseTransform, FigureTransform, FVector(0, 0, SaddleHeight));
}

FVector FRegimentFigureRig::SeatMountedRider(const FTransform& HorseTransform,
    const FTransform& FigureTransform, FVector Saddle) const
{
    if (!RestSpace.IsValidIndex(PelvisBone))
        return FigureTransform.GetTranslation();
    return HorseTransform.TransformPosition(Saddle) - FigureTransform.TransformVector(RestSpace[PelvisBone].GetTranslation());
}

FRegimentMountedBoots FRegimentFigureRig::MountedBoots(const FTransform& Horse,
    const FTransform& Figure, FVector RightAnkle) const
{
    FVector LeftAnkle = RightAnkle;
    LeftAnkle.Y = -LeftAnkle.Y;
    return {Figure.InverseTransformPosition(Horse.TransformPosition(LeftAnkle)),
        Figure.InverseTransformPosition(Horse.TransformPosition(RightAnkle)),
        (Figure.GetRotation().Inverse() * Horse.GetRotation() * FQuat(FVector::UpVector, -GetMeshForwardYaw())).GetNormalized()};
}

FTransform FRegimentFigureRig::LeftShieldDelta(const FRegimentFigureAnchors& Anchors) const
{
    return NeutralLeftForearm.Inverse() * Anchors.At(ERegimentFigureAnchor::LeftForearm);
}

FTransform FRegimentFigureRig::LeftAxeGrip(const FRegimentFigureAnchors& Anchors) const
{
    const auto& Hand = Anchors.At(ERegimentFigureAnchor::LeftHand);
    const FVector Up = FVector::UpVector;
    const auto RestGrip = FRotationMatrix::MakeFromZY((Up + .45 * Forward - .12 * Right).GetSafeNormal(),
        Forward).ToQuat();
    return FTransform(Hand.GetRotation() * RestGrip, Hand.TransformPosition(RestSpace[LeftHand].GetLocation()));
}

FTransform FRegimentFigureRig::OfficerShieldPose(const FRegimentFigureAnchors& Anchors, double Scale) const
{
    const FVector Hand = Anchors.At(ERegimentFigureAnchor::LeftHand).TransformPosition(RestSpace[LeftHand].GetLocation());
    const FQuat Facing = LeftShieldDelta(Anchors).GetRotation() * FQuat(FVector::UpVector, GetMeshForwardYaw());
    return FTransform(Facing, Hand - Facing.RotateVector(RegimentOfficerShieldGrip * Scale), FVector(Scale));
}

FTransform FRegimentFigureRig::LeftAxeGrip(const FRegimentFigureAnchors& Anchors, const FRegimentFigureMotion& Motion) const
{
    if (!Motion.bDualAxes)
        return LeftAxeGrip(Anchors);
    const auto& Hand = Anchors.At(ERegimentFigureAnchor::LeftHand);
    const auto Turn = RegimentDualAxePose(Motion.bParrying ? 0. : Motion.AttackPhase, true).GetRotation();
    return FTransform(FQuat(FVector::UpVector, GetMeshForwardYaw()) * Turn,
        Hand.TransformPosition(RestSpace[LeftHand].GetLocation()));
}

FTransform FRegimentFigureRig::Evaluate(const FRegimentFigureMotion& Motion, TArray<FTransform>& LocalPose,
    FRegimentFigureAnchors* Anchors) const
{
    LocalPose = BindPose;
    if (!bValid)
        return FTransform::Identity;

    const FVector Up = FVector::UpVector;
    const float Step = Motion.bElfTimeSorceress ? 0.f : FMath::Sin(Motion.StridePhase) * Motion.GaitWeight;
    const bool bOrcGait = Motion.bOrcGait && PelvisBone != INDEX_NONE && !Motion.bMounted && !Motion.bAirborne &&
        Motion.KneelingMusket <= 0.f && Motion.KneelingMusketAim <= 0.f;
    const bool bTroll = bOrcGait && Motion.StrikeWeapon == ERegimentStrikeWeapon::Club;
    const double ClubDraw = bTroll ? FMath::SmoothStep(.02, .22, double(Motion.AttackPhase)) *
        (1. - FMath::SmoothStep(.29, .5, double(Motion.AttackPhase))) : 0.;
    const double ClubFollow = bTroll ? FMath::SmoothStep(.31, .50, double(Motion.AttackPhase)) *
        (1. - FMath::SmoothStep(.61, 1., double(Motion.AttackPhase))) : 0.;
    const FVector ClubCarry(.47, .12, 1.);
    // The ranged event arrives at release. The archer starts with the bow up and lowers it during recovery.
    const float Attack = Motion.bArcher && Motion.AttackPhase > 0.f
        ? 1.f - FMath::SmoothStep(0.24f, 1.f, Motion.AttackPhase)
        : FMath::Sin(PI * Motion.AttackPhase);
    FVector Directions[JointCount];
    Directions[LeftThigh] = -Up + Forward * (0.50 * Step) - Right * 0.05;
    Directions[RightThigh] = -Up - Forward * (0.50 * Step) + Right * 0.05;
    Directions[LeftShin] = -Up + Forward * (0.32 * Step - 0.55 * FMath::Max(Step, 0.f));
    Directions[RightShin] = -Up + Forward * (-0.32 * Step - 0.55 * FMath::Max(-Step, 0.f));
    if (Motion.bMounted)
    {
        Directions[LeftThigh] = -Up * .40 + Forward * .72 - Right * .56;
        Directions[RightThigh] = -Up * .40 + Forward * .72 + Right * .56;
        Directions[LeftShin] = -Up - Forward * .40;
        Directions[RightShin] = -Up - Forward * .40;
        if (Motion.MountedBoots)
        {
            const auto Fit = [&](EJoint Thigh, EJoint Shin, ERegimentFigureAnchor Anchor, FVector Ankle)
            {
                const FVector Hip = RestSpace[AnchorBones[int32(Anchor)]].GetLocation();
                const auto Leg = SolveRegimentLimb(Hip, Ankle, BoneLength[Thigh], BoneLength[Shin],
                    Motion.MountedBoots->FootTurn.RotateVector(Forward));
                Directions[Thigh] = Leg.Joint - Hip;
                Directions[Shin] = Leg.End - Leg.Joint;
            };
            Fit(LeftThigh, LeftShin, ERegimentFigureAnchor::LeftThigh, Motion.MountedBoots->Left);
            Fit(RightThigh, RightShin, ERegimentFigureAnchor::RightThigh, Motion.MountedBoots->Right);
        }
    }
    else if (Motion.bAirborne)
    {
        Directions[LeftThigh] = -Up * .72 + Forward * .65 - Right * .08;
        Directions[RightThigh] = -Up * .88 + Forward * .42 + Right * .08;
        Directions[LeftShin] = -Up * .42 - Forward * .85;
        Directions[RightShin] = -Up * .65 - Forward * .60;
    }

    const double ArmStep = bOrcGait ? FMath::Cos(Motion.StridePhase) * Motion.GaitWeight * .80 : Step;
    const double ArmSplay = bTroll ? .49 : bOrcGait ? .32 : .22;
    const double ForearmDrop = bTroll ? .94 : bOrcGait ? .78 : .65;
    const double ForearmReach = bTroll ? .28 : bOrcGait ? .42 : .60;
    Directions[LeftArm] = -Up - Right * ArmSplay + Forward * (0.10 - 0.40 * ArmStep);
    const FVector RightArmCarry = -Up + Right * ArmSplay + Forward * (0.10 + 0.40 * ArmStep);
    Directions[RightArm] = RightArmCarry;
    Directions[LeftForearm] = -Up * ForearmDrop + Forward * (ForearmReach - 0.27 * ArmStep);
    const FVector RightForearmCarry = -Up * ForearmDrop + Forward * (ForearmReach + 0.27 * ArmStep);
    Directions[RightForearm] = RightForearmCarry;
    const bool bSling = Motion.LooseWeapon == ERegimentLooseThrow::Sling;
    const double Release = Motion.bLooseRelease && !Motion.bParrying
        ? 1.0 - FMath::SmoothStep(.08, .9, double(Motion.AttackPhase)) : 0.0;

    if (Release > 0.0)
    {
        const FVector Upper = bSling ? Forward * .65 + Right * .82 + Up * .29 : Forward + Right * .27 + Up * .46;
        const FVector Forearm = bSling ? Forward + Right * .47 + Up * .20 : Forward + Up * .23;
        Directions[RightArm] = FMath::Lerp(Directions[RightArm], Upper, Release);
        Directions[RightForearm] = FMath::Lerp(Directions[RightForearm], Forearm, Release);
        Directions[LeftArm] = FMath::Lerp(Directions[LeftArm], -Right - Forward * .24 - Up * .36, Release);
    }
    else if (Motion.bArcher)
    {
        Directions[LeftArm] = FMath::Lerp(Directions[LeftArm], Forward - Right * 0.12 - Up * 0.16, Attack);
        Directions[LeftForearm] = FMath::Lerp(Directions[LeftForearm], Forward + Up * 0.03, Attack);
        Directions[RightArm] = FMath::Lerp(Directions[RightArm], Right - Forward * 0.30 - Up * 0.12, Attack);
        Directions[RightForearm] = FMath::Lerp(Directions[RightForearm], Forward * 0.55 - Right + Up * 0.30, Attack);
    }
    else if (Motion.bPolearm)
    {
        Directions[RightArm] = FMath::Lerp(-Up - Right * .18 + Forward * .35, Forward + Up * .16, Attack);
        Directions[RightForearm] = FMath::Lerp(Forward + Up * .24, Forward + Up * .08, Attack);
    }
    else
    {
        const float Sweep = FMath::Lerp(0.80f, -0.80f, Motion.AttackPhase);
        Directions[RightArm] = FMath::Lerp(Directions[RightArm], Forward + Right * Sweep + Up * 0.16, Attack);
        Directions[RightForearm] = FMath::Lerp(Directions[RightForearm], Forward + Right * Sweep + Up * 0.32, Attack);
    }

    if (Motion.bMounted && Motion.bCourier)
    {
        Directions[LeftArm] = -Up * .64 + Forward * .51 - Right * .16;
        Directions[LeftForearm] = Forward * .93 + Up * .22 + Right * .20;
        Directions[RightArm] = FMath::Lerp(-Up * .78 + Forward * .36 + Right * .23, Directions[RightArm], Attack);
        Directions[RightForearm] = FMath::Lerp(Forward * .79 + Up * .28 - Right * .24, Directions[RightForearm], Attack);
    }
    if (Motion.Windup > 0.f)
    {
        const bool bThrust = Motion.bPolearm;
        Directions[RightArm] = FMath::Lerp(Directions[RightArm],
            bThrust ? -Forward * .48 + Right * .43 - Up * .65 : -Forward * .47 + Right * .81 + Up * .50,
            Motion.Windup);
        Directions[RightForearm] = FMath::Lerp(Directions[RightForearm],
            bThrust ? Forward * .58 + Up * .54 : -Forward * .24 + Up * .96, Motion.Windup);
    }
    if (Motion.bParrying)
    {
        Directions[LeftArm] = Forward - Right * .40 - Up * .35;
        Directions[LeftForearm] = Forward * .28 + Up * .85;
        Directions[RightArm] = Forward + Right * .53 - Up * .38;
        Directions[RightForearm] = Forward * .23 - Right * .43 + Up * .79;
    }

    const bool bSarissa = Motion.bPolearm && !Motion.bParrying && Motion.SarissaRank != ERegimentSarissaRank::None;
    const bool bMeleeStrike = !Motion.bArcher && !Motion.bParrying && Motion.StrikeWeapon != ERegimentStrikeWeapon::None &&
        (Motion.AttackPhase > 0.f || Motion.Windup > 0.f);
    const auto MeshDirection = [&](const FVector& Local)
    {
        return Forward * Local.X + Right * Local.Y + Up * Local.Z;
    };
    FVector WeaponAxis = FVector::ZeroVector;
    if (Motion.bDualAxes && !Motion.bParrying)
    {
        const auto Stroke = [&](ERegimentFigureAnchor Anchor, EJoint Upper, EJoint Lower, bool bOffhand)
        {
            const auto Frame = RegimentDualAxePose(Motion.AttackPhase, bOffhand);
            const FVector Shoulder = RestSpace[AnchorBones[int32(Anchor)]].GetLocation();
            const FVector Bend = -Up + (bOffhand ? -.75 : .75) * Right;
            const auto Arm = SolveRegimentLimb(Shoulder, Shoulder + MeshDirection(Frame.GetLocation()),
                BoneLength[Upper], BoneLength[Lower], Bend);
            Directions[Upper] = Arm.Joint - Shoulder;
            Directions[Lower] = Arm.End - Arm.Joint;
        };
        Stroke(ERegimentFigureAnchor::RightShoulder, RightArm, RightForearm, false);
        Stroke(ERegimentFigureAnchor::LeftShoulder, LeftArm, LeftForearm, true);
    }
    else if (bSarissa)
    {
        const auto Stance = RegimentSarissaStance(Motion.SarissaRank);
        const FVector Axis = FRotator(Stance.Pitch, 0.0, 0.0).Vector();
        const FStrikeFrame Frame = bMeleeStrike
            ? SampleStrike(SarissaStrike(Stance, Motion.StrikeVariant), {Stance.HandOffset, Axis},
                Motion.AttackPhase, Motion.Windup)
            : FStrikeFrame{Stance.HandOffset + Axis * (13.0 * Attack - 6.0 * Motion.Windup), Axis};
        WeaponAxis = MeshDirection(Frame.Axis).GetSafeNormal();
        const auto Shoulder = RestSpace[AnchorBones[int32(ERegimentFigureAnchor::RightShoulder)]].GetLocation();
        const FVector Hand = Shoulder + MeshDirection(Frame.Hand);
        const auto Arm = SolveRegimentLimb(Shoulder, Hand, BoneLength[RightArm], BoneLength[RightForearm], -Up);
        Directions[RightArm] = Arm.Joint - Shoulder;
        Directions[RightForearm] = Arm.End - Arm.Joint;
    }
    else if (bMeleeStrike)
    {
        const auto& Clip = StrikeClips[int32(Motion.StrikeWeapon) - 1][int32(Motion.StrikeVariant)];
        FVector IdleArm = Motion.bPolearm ? -Up - Right * .18 + Forward * .35 : RightArmCarry;
        FVector IdleForearm = Motion.bPolearm ? Forward + Up * .24 : RightForearmCarry;
        if (Motion.bMounted && Motion.bCourier)
        {
            IdleArm = -Up * .78 + Forward * .36 + Right * .23;
            IdleForearm = Forward * .79 + Up * .28 - Right * .24;
        }
        const FVector RestHand = IdleArm.GetSafeNormal() * BoneLength[RightArm] +
            IdleForearm.GetSafeNormal() * BoneLength[RightForearm];
        const FVector RestAxis = Motion.StrikeWeapon == ERegimentStrikeWeapon::Bayonet ? FVector(1, 0, 0)
            : bTroll ? ClubCarry : FVector(Motion.bPolearm ? .27 : .58, 0, 1);
        const FStrikeFrame Sample = SampleStrike(Clip,
            {{RestHand | Forward, RestHand | Right, RestHand.Z}, RestAxis}, Motion.AttackPhase, Motion.Windup);
        WeaponAxis = MeshDirection(Sample.Axis).GetSafeNormal();
        if (Motion.StrikeWeapon == ERegimentStrikeWeapon::Club)
        {
            // The empty hand counterbalances the club without changing the planted legs.
            const double Brace = FMath::Max(double(Attack), double(Motion.Windup));
            Directions[LeftArm] = FMath::Lerp(Directions[LeftArm], -Right - Forward * .25 - Up * .52, Brace);
            Directions[LeftForearm] = FMath::Lerp(Directions[LeftForearm], Forward * .32 - Right * .87 - Up * .20, Brace);
        }
        const auto Shoulder = RestSpace[AnchorBones[int32(ERegimentFigureAnchor::RightShoulder)]].GetLocation();
        const auto Arm = SolveRegimentLimb(Shoulder, Shoulder + MeshDirection(Sample.Hand),
            BoneLength[RightArm], BoneLength[RightForearm], IdleArm);
        Directions[RightArm] = Arm.Joint - Shoulder;
        Directions[RightForearm] = Arm.End - Arm.Joint;
    }

    const bool bMountedShot = Motion.bMounted && Motion.MountedFirearmAim > 0.f && !Motion.bParrying;
    if (bMountedShot)
    {
        const auto BoneAt = [&](ERegimentFigureAnchor Anchor) { return RestSpace[AnchorBones[int32(Anchor)]].GetLocation(); };
        const auto AimArm = [&](ERegimentFigureAnchor Anchor, EJoint Arm, EJoint Forearm, FVector Target, FVector Bend)
        {
            const FVector Shoulder = BoneAt(Anchor);
            const FVector Carry = Shoulder + Directions[Arm].GetSafeNormal() * BoneLength[Arm] +
                Directions[Forearm].GetSafeNormal() * BoneLength[Forearm];
            const auto Pose = SolveRegimentLimb(Shoulder, FMath::Lerp(Carry, Target, Motion.MountedFirearmAim),
                BoneLength[Arm], BoneLength[Forearm], Bend);
            Directions[Arm] = Pose.Joint - Shoulder;
            Directions[Forearm] = Pose.End - Pose.Joint;
            return Pose.End;
        };
        const double Reach = Motion.bMountedPistol ? 1.65 : 1.08;
        const double Scale = BoneLength[RightForearm];
        const FVector Trigger = BoneAt(ERegimentFigureAnchor::RightShoulder) +
            (Forward * (Reach - .15 * Motion.MusketRecoil) + Right * (Motion.bMountedPistol ? .07 : -.18) - Up * .16) * Scale;
        const auto Grip = AimArm(ERegimentFigureAnchor::RightShoulder, RightArm, RightForearm, Trigger, Right - Up);
        WeaponAxis = (Forward + Up * (.12 * Motion.MusketRecoil - .18 * (1.0 - Motion.MountedFirearmAim))).GetSafeNormal();
        if (!Motion.bMountedPistol)
            AimArm(ERegimentFigureAnchor::LeftShoulder, LeftArm, LeftForearm, Grip + (WeaponAxis * .90 - Up * .13) * Scale, -Up);
    }

    const bool bCanKneel = PelvisBone != INDEX_NONE && !Motion.bMounted && !Motion.bAirborne && !Motion.bParrying;
    const double Kneel = bCanKneel ? FMath::Max(double(Motion.KneelingMusket), Motion.RisingKneel) : 0.0;
    const double MusketAim = bCanKneel ? FMath::Max(Motion.KneelingMusket, Motion.KneelingMusketAim) : 0.0;
    const auto BoneAt = [&](ERegimentFigureAnchor Anchor) { return RestSpace[AnchorBones[int32(Anchor)]].GetLocation(); };
    double PelvisDrop = 0.0;
    FVector PelvisShift = FVector::ZeroVector;
    double OrcBootPitch[2] = {};
    if (bOrcGait)
    {
        const double Gait = FMath::Clamp(double(Motion.GaitWeight), 0.0, 1.0);
        const double Cycle = Motion.StridePhase / (2.0 * UE_DOUBLE_PI);
        const double LeftPhase = Cycle - FMath::FloorToDouble(Cycle);
        const double RightPhase = LeftPhase < .5 ? LeftPhase + .5 : LeftPhase - .5;
        const double LegLength = BoneLength[LeftThigh] + BoneLength[LeftShin];
        PelvisDrop = LegLength * (.13 + .045 * Gait * FMath::Square(FMath::Cos(Motion.StridePhase)));
        if (bTroll)
        {
            PelvisDrop += LegLength * (.015 * Gait + .035 * ClubFollow);
            PelvisShift = (Right * (.040 * Step + .027 * ClubDraw - .031 * ClubFollow) +
                Forward * (.029 * ClubFollow - .021 * ClubDraw)) * LegLength;
        }

        const auto Plant = [&](EJoint Thigh, EJoint Shin, ERegimentFigureAnchor Anchor, int32 Foot, double Phase, double Side)
        {
            // A flat support foot travels back at a steady rate. Its opposite rises
            // early in the return step, then drops onto the ground for the next stride.
            const double Swing = FMath::Clamp(2.0 * Phase - 1.0, 0.0, 1.0);
            const double Travel = Phase < .5 ? 1.0 - 4.0 * Phase : 2.0 * FMath::SmoothStep(0.0, 1.0, Swing) - 1.0;
            const double Lift = FMath::Sin(UE_DOUBLE_PI * Swing) * Gait;
            const FVector Hip = BoneAt(Anchor) + PelvisShift - Up * PelvisDrop;
            const FVector Ankle = RestSpace[Foot].GetLocation() + Right * (LegLength * (bTroll ? .20 : .12) * Side) +
                Forward * (LegLength * (bTroll ? .20 : .22) * Gait * Travel) +
                Up * (LegLength * (bTroll ? .17 : .14) * Lift * (1.45 - Swing));
            const auto Leg = SolveRegimentLimb(Hip, Ankle, BoneLength[Thigh], BoneLength[Shin], Forward + Right * (.15 * Side));
            Directions[Thigh] = Leg.Joint - Hip;
            Directions[Shin] = Leg.End - Leg.Joint;
            return -.40 * Lift * (1.0 - 2.0 * Swing);
        };
        OrcBootPitch[0] = Plant(LeftThigh, LeftShin, ERegimentFigureAnchor::LeftThigh, LeftFoot, LeftPhase, -1.0);
        OrcBootPitch[1] = Plant(RightThigh, RightShin, ERegimentFigureAnchor::RightThigh, RightFoot, RightPhase, 1.0);
    }
    else if (Kneel > 0.0)
    {
        const FVector RearThigh = (-Up - Forward * .13 + Right * .07).GetSafeNormal();
        const double KneeZ = RestSpace[RightFoot].GetLocation().Z;
        PelvisDrop = (BoneAt(ERegimentFigureAnchor::RightThigh).Z + RearThigh.Z * BoneLength[RightThigh] - KneeZ) * Kneel;
        Directions[RightThigh] = FMath::Lerp(Directions[RightThigh].GetSafeNormal(), RearThigh, Kneel);
        Directions[RightShin] = FMath::Lerp(Directions[RightShin].GetSafeNormal(), (-Forward + Up * .12).GetSafeNormal(), Kneel);

        const FVector Hip = BoneAt(ERegimentFigureAnchor::LeftThigh);
        const FVector Ankle = Hip + Directions[LeftThigh].GetSafeNormal() * BoneLength[LeftThigh] +
            Directions[LeftShin].GetSafeNormal() * BoneLength[LeftShin];
        const FVector Planted = RestSpace[LeftFoot].GetLocation() + Forward * (BoneLength[LeftThigh] * .92);
        const FVector LoweredHip = Hip - Up * PelvisDrop;
        const auto Leg = SolveRegimentLimb(LoweredHip, FMath::Lerp(Ankle, Planted, Kneel),
            BoneLength[LeftThigh], BoneLength[LeftShin], Forward);
        Directions[LeftThigh] = Leg.Joint - LoweredHip;
        Directions[LeftShin] = Leg.End - Leg.Joint;
    }

    if (Motion.bArcher && Motion.bOrcBow && !Motion.bParrying)
    {
        const auto Aim = [&](ERegimentFigureAnchor Anchor, EJoint Arm, EJoint Forearm,
                             FVector FromShoulder, FVector Bend)
        {
            const FVector Shoulder = RestSpace[AnchorBones[int32(Anchor)]].GetLocation() - Up * PelvisDrop;
            const double Scale = (BoneLength[Arm] + BoneLength[Forearm]) / 52.;
            const auto Reach = SolveRegimentLimb(Shoulder, Shoulder + FromShoulder * Scale,
                BoneLength[Arm], BoneLength[Forearm], Bend);
            Directions[Arm] = Reach.Joint - Shoulder;
            Directions[Forearm] = Reach.End - Reach.Joint;
        };
        if (AnchorBones[int32(ERegimentFigureAnchor::LeftShoulder)] != INDEX_NONE &&
            AnchorBones[int32(ERegimentFigureAnchor::RightShoulder)] != INDEX_NONE)
        {
            Aim(ERegimentFigureAnchor::LeftShoulder, LeftArm, LeftForearm,
                Forward * FMath::Lerp(30., 49., double(Attack)) -
                Right * FMath::Lerp(14., 7., double(Attack)) +
                Up * FMath::Lerp(-9., 7., double(Attack)), -Right - Up);
            Aim(ERegimentFigureAnchor::RightShoulder, RightArm, RightForearm,
                Forward * FMath::Lerp(19., 11., double(Attack)) -
                Right * FMath::Lerp(9., 21., double(Attack)) +
                Up * FMath::Lerp(-23., 20., double(Attack)), Right - Up * .35);
        }
    }

    Directions[LeftArm] += Forward * (.10 * Motion.IdleBreath) - Right * (.07 * Motion.IdleSway);
    Directions[LeftForearm] += Up * (.17 * Motion.IdleBreath);
    Directions[RightForearm] += Up * (.12 * Motion.IdleBreath) + Right * (.14 * Motion.IdleSway);

    const bool bCarryHourglass = Motion.bElfTimeSorceress && !Motion.bParrying && !bMeleeStrike &&
        Motion.AttackPhase <= 0.f && Motion.Windup <= 0.f;
    if (bCarryHourglass)
    {
        // The guiding palm floats forward while the other elbow steadies the tall staff.
        Directions[LeftArm] += Forward * (.23 - .12 * Step);
        Directions[LeftForearm] += Up * (.52 + .18 * Motion.IdleBreath) - Right * (.22 + .11 * Motion.IdleSway);
        Directions[RightArm] = -Up + Right * .25 + Forward * (.28 + .07 * Step);
        Directions[RightForearm] = Forward * .77 + Up * (.18 + .09 * Motion.IdleBreath) + Right * .12;
        WeaponAxis = MeshDirection(RegimentHourglassCarryAxis(Step, Motion.IdleSway));
    }

    if (Motion.CastWeight > 0. && AnchorBones[int32(ERegimentFigureAnchor::LeftShoulder)] != INDEX_NONE)
    {
        const FVector Shoulder = BoneAt(ERegimentFigureAnchor::LeftShoulder);
        const FVector Offset = Motion.CastingHand - FVector(0, -22, 135);
        const double Scale = (BoneLength[LeftArm] + BoneLength[LeftForearm]) / 63.;
        const FVector Target = Shoulder + (Forward * Offset.X + Right * Offset.Y + Up * Offset.Z) * Scale;
        const auto Arm = SolveRegimentLimb(Shoulder, Target, BoneLength[LeftArm], BoneLength[LeftForearm], -Right - Up * .4);
        Directions[LeftArm] = FMath::Lerp(Directions[LeftArm].GetSafeNormal(), (Arm.Joint - Shoulder).GetSafeNormal(), Motion.CastWeight);
        Directions[LeftForearm] = FMath::Lerp(Directions[LeftForearm].GetSafeNormal(), (Arm.End - Arm.Joint).GetSafeNormal(), Motion.CastWeight);
    }

    const bool bCastingWithStaff = Motion.bCastingWithStaff && Motion.CastWeight > 0. &&
        AnchorBones[int32(ERegimentFigureAnchor::RightShoulder)] != INDEX_NONE;
    if (bCastingWithStaff)
    {
        const FVector Shoulder = BoneAt(ERegimentFigureAnchor::RightShoulder);
        const double Scale = (BoneLength[RightArm] + BoneLength[RightForearm]) / 63.;
        const double Reach = FMath::Clamp(Motion.CastingHand.X, -16., 45.);
        const FVector Target = Shoulder + (Forward * (19. + Reach * .46) + Right * 18. +
            Up * (Motion.CastingHand.Z - 134.)) * Scale;
        const auto Arm = SolveRegimentLimb(Shoulder, Target, BoneLength[RightArm], BoneLength[RightForearm],
            Right - Up * .40);
        Directions[RightArm] = FMath::Lerp(Directions[RightArm].GetSafeNormal(), (Arm.Joint - Shoulder).GetSafeNormal(), Motion.CastWeight);
        Directions[RightForearm] = FMath::Lerp(Directions[RightForearm].GetSafeNormal(), (Arm.End - Arm.Joint).GetSafeNormal(), Motion.CastWeight);
        if (bCarryHourglass)
        {
            const FVector CastAxis = (Up + Forward * (Reach / 26.)).GetSafeNormal();
            WeaponAxis = FMath::Lerp(WeaponAxis, CastAxis, Motion.CastWeight).GetSafeNormal();
        }
        else
            WeaponAxis = (Up + Forward * FMath::Lerp(.58, Reach / 26., Motion.CastWeight)).GetSafeNormal();
    }

    if (MusketAim > 0.0)
    {
        const double ArmScale = BoneLength[RightForearm];
        const FVector RightShoulder = BoneAt(ERegimentFigureAnchor::RightShoulder);
        const auto CarryHand = [&](FVector Shoulder, EJoint Arm, EJoint Forearm)
        {
            return Shoulder + Directions[Arm].GetSafeNormal() * BoneLength[Arm] +
                Directions[Forearm].GetSafeNormal() * BoneLength[Forearm];
        };
        const FVector Trigger = RightShoulder + (Forward * (.77 - .19 * Motion.MusketRecoil) - Right * .19 - Up * .24) * ArmScale;
        const auto ShootingArm = SolveRegimentLimb(RightShoulder,
            FMath::Lerp(CarryHand(RightShoulder, RightArm, RightForearm), Trigger, MusketAim),
            BoneLength[RightArm], BoneLength[RightForearm], FMath::Lerp(Directions[RightArm], Right - Up * .57, MusketAim));
        WeaponAxis = (Forward + Up * (.07 * Motion.MusketRecoil * MusketAim)).GetSafeNormal();
        const FVector SupportGrip = ShootingArm.End + (WeaponAxis * .96 - Up * .10) * ArmScale;
        const FVector LeftShoulder = BoneAt(ERegimentFigureAnchor::LeftShoulder);
        const auto SupportingArm = SolveRegimentLimb(LeftShoulder,
            FMath::Lerp(CarryHand(LeftShoulder, LeftArm, LeftForearm), SupportGrip, FMath::SmoothStep(0.0, .7, MusketAim)),
            BoneLength[LeftArm], BoneLength[LeftForearm], FMath::Lerp(Directions[LeftArm], -Up, MusketAim));
        Directions[RightArm] = ShootingArm.Joint - RightShoulder;
        Directions[RightForearm] = ShootingArm.End - ShootingArm.Joint;
        Directions[LeftArm] = SupportingArm.Joint - LeftShoulder;
        Directions[LeftForearm] = SupportingArm.End - SupportingArm.Joint;
    }

    if (Motion.bGreatsword && AnchorBones[int32(ERegimentFigureAnchor::LeftShoulder)] != INDEX_NONE &&
        AnchorBones[int32(ERegimentFigureAnchor::RightShoulder)] != INDEX_NONE)
    {
        if (!bMeleeStrike)
            WeaponAxis = (Up + Forward * .65 - Right * .28).GetSafeNormal();
        const FVector LeftShoulder = BoneAt(ERegimentFigureAnchor::LeftShoulder);
        const FVector RightShoulder = BoneAt(ERegimentFigureAnchor::RightShoulder);
        const double Scale = (BoneLength[RightArm] + BoneLength[RightForearm]) / 63.;
        const FVector RightGrip = RightShoulder + Directions[RightArm].GetSafeNormal() * BoneLength[RightArm] +
            Directions[RightForearm].GetSafeNormal() * BoneLength[RightForearm];
        const auto Support = SolveRegimentLimb(LeftShoulder, RightGrip - WeaponAxis * (15. * Scale),
            BoneLength[LeftArm], BoneLength[LeftForearm], -Up - Right * .4);
        Directions[LeftArm] = Support.Joint - LeftShoulder;
        Directions[LeftForearm] = Support.End - Support.Joint;
    }

    if (!Motion.GuardRecoil.IsNearlyZero())
    {
        const FVector GuardRecoil = MeshDirection(Motion.GuardRecoil);
        const double Blend = FMath::Min(1., Motion.GuardRecoil.Size() * 1.65);
        Directions[LeftArm] = FMath::Lerp(Directions[LeftArm],
            Forward - Right * .40 - Up * .35 + GuardRecoil * .72, Blend);
        Directions[LeftForearm] = FMath::Lerp(Directions[LeftForearm],
            Forward * .28 + Up * .85 + GuardRecoil * 1.15, Blend);
        Directions[RightArm] = FMath::Lerp(Directions[RightArm],
            Forward + Right * .53 - Up * .38 + GuardRecoil * .48, Blend);
        Directions[RightForearm] = FMath::Lerp(Directions[RightForearm],
            Forward * .23 - Right * .43 + Up * .79 + GuardRecoil * .67, Blend);
    }

    const bool bStagger = !Motion.StaggerRecoil.IsNearlyZero() && !Motion.bMounted && !Motion.bAirborne;
    if (bStagger)
    {
        // The chest and arms yield over the planted feet, without moving the figure root.
        const double Stagger = Motion.StaggerRecoil.Size();
        const FVector StaggerDirection = MeshDirection(Motion.StaggerRecoil);
        Directions[LeftArm] = FMath::Lerp(Directions[LeftArm],
            -Right - Up * .25 + StaggerDirection * .55, Stagger);
        Directions[RightArm] = FMath::Lerp(Directions[RightArm],
            Right - Up * .35 + StaggerDirection * .55, Stagger);
        Directions[LeftForearm] = FMath::Lerp(Directions[LeftForearm], Up * .45 - Right * .73, Stagger);
        Directions[RightForearm] = FMath::Lerp(Directions[RightForearm], Up * .70 + Right * .54, Stagger);
    }

    const int32 HeadBone = AnchorBones[int32(ERegimentFigureAnchor::Head)];
    const double AxeRight = Motion.bDualAxes && !Motion.bParrying ?
        FMath::SmoothStep(.25, .50, double(Motion.AttackPhase)) * (1. - FMath::SmoothStep(.51, .69, double(Motion.AttackPhase))) : 0.;
    const double AxeLeft = Motion.bDualAxes && !Motion.bParrying ?
        FMath::SmoothStep(.52, .70, double(Motion.AttackPhase)) * (1. - FMath::SmoothStep(.73, 1., double(Motion.AttackPhase))) : 0.;
    const double StaggerX = bStagger ? Motion.StaggerRecoil.X : 0.;
    const double StaggerY = bStagger ? Motion.StaggerRecoil.Y : 0.;
    const bool bStandingMotion = bStagger || bTroll || AxeRight > 0. || AxeLeft > 0. ||
        Motion.IdleSway != 0. || Motion.IdleBreath != 0.;
    const FQuat BodyLean = bStandingMotion
        ? FQuat(Forward, -.43 * StaggerY + .039 * Motion.IdleSway +
            (bTroll ? .10 * Step + .09 * ClubDraw - .10 * ClubFollow : 0.)) *
            FQuat(Up, .29 * StaggerY - .15 * ClubDraw + .23 * ClubFollow + .30 * (AxeLeft - AxeRight)) *
            FQuat(Right, .42 * StaggerX + .027 * Motion.IdleBreath + .17 * (AxeRight + AxeLeft) +
                (bTroll ? .12 - .16 * ClubDraw + .24 * ClubFollow : 0.))
        : FQuat::Identity;
    const FQuat HeadTurn = bStandingMotion
        ? FQuat(Up, .105 * Motion.IdleSway + .10 * ClubDraw - .13 * ClubFollow) *
            FQuat(Right, .055 * Motion.IdleBreath - .07 * ClubFollow) : FQuat::Identity;
    TArray<FTransform, TInlineAllocator<48>> MeshPose;
    FTransform WindPose;
    if (Motion.InstrumentHold)
    {
        const FVector Center = (BoneAt(ERegimentFigureAnchor::LeftShoulder) + BoneAt(ERegimentFigureAnchor::RightShoulder)) * .5;
        const FTransform Shoulders(FQuat(Up, GetMeshForwardYaw()), Center, FVector(Motion.InstrumentScale));
        WindPose = Motion.InstrumentHold->FromShoulders * Shoulders;
    }
    MeshPose.SetNumUninitialized(BindPose.Num());
    for (int32 Bone = 0; Bone < BindPose.Num(); ++Bone)
    {
        const int32 Parent = Parents[Bone];
        const FTransform& ParentPose = Parent == INDEX_NONE ? FTransform::Identity : MeshPose[Parent];
        if (PelvisDrop != 0.0 && Bone == PelvisBone)
            LocalPose[Bone].AddToTranslation(ParentPose.InverseTransformVector(PelvisShift - Up * PelvisDrop));
        MeshPose[Bone] = LocalPose[Bone] * ParentPose;
        const int32 Joint = JointByBone[Bone];
        const bool bRidingBoot = Motion.bMounted && Motion.MountedBoots && (Bone == LeftFoot || Bone == RightFoot);
        const bool bKneelingBoot = Kneel > 0.0 && (Bone == LeftFoot || Bone == RightFoot);
        const bool bOrcBoot = bOrcGait && (Bone == LeftFoot || Bone == RightFoot);
        if (bStandingMotion && (Bone == UpperBodyBone || Bone == HeadBone))
        {
            const FQuat Turned = ((Bone == UpperBodyBone ? BodyLean : HeadTurn) * MeshPose[Bone].GetRotation()).GetNormalized();
            LocalPose[Bone].SetRotation((ParentPose.GetRotation().Inverse() * Turned).GetNormalized());
            MeshPose[Bone].SetRotation(Turned);
        }
        if (Motion.InstrumentHold)
        {
            if (Bone == UpperBodyBone)
                WindPose *= RestSpace[Bone].Inverse() * MeshPose[Bone];
            if (Joint == LeftArm || Joint == RightArm)
            {
                const bool bLeft = Joint == LeftArm;
                const auto Forearm = bLeft ? LeftForearm : RightForearm;
                const auto Target = WindPose.TransformPosition(bLeft ? Motion.InstrumentHold->LeftGrip : Motion.InstrumentHold->RightGrip);
                const FVector Shoulder = MeshPose[Bone].GetLocation();
                const auto Arm = SolveRegimentLimb(Shoulder, Target, BoneLength[Joint], BoneLength[Forearm],
                    (bLeft ? -Right : Right) - Up);
                Directions[Joint] = Arm.Joint - Shoulder;
                Directions[Forearm] = Arm.End - Arm.Joint;
            }
        }
        if (Joint == INDEX_NONE && !bRidingBoot && !bKneelingBoot && !bOrcBoot)
            continue;

        const FQuat Rest = MeshPose[Bone].GetRotation();
        const FQuat Posed = bRidingBoot
            ? (Motion.MountedBoots->FootTurn * RestSpace[Bone].GetRotation()).GetNormalized()
            : bKneelingBoot ? FQuat::Slerp(Rest, FQuat(Right, Bone == RightFoot ? 1.10 : 0.0) * RestSpace[Bone].GetRotation(), Kneel)
            : bOrcBoot ? (FQuat(Right, OrcBootPitch[Bone == LeftFoot ? 0 : 1]) * RestSpace[Bone].GetRotation()).GetNormalized()
            : (FQuat::FindBetweenNormals(Rest.RotateVector(BoneDirection[Joint]),
                Directions[Joint].GetSafeNormal()) * Rest).GetNormalized();
        LocalPose[Bone].SetRotation((ParentPose.GetRotation().Inverse() * Posed).GetNormalized());
        MeshPose[Bone].SetRotation(Posed);
    }
    if (Anchors)
    {
        Anchors->Deltas[int32(ERegimentFigureAnchor::Torso)] = UpperBodyBone != INDEX_NONE
            ? RestSpace[UpperBodyBone].Inverse() * MeshPose[UpperBodyBone] : FTransform(-Up * PelvisDrop);
        for (int32 Index = 1; Index < int32(ERegimentFigureAnchor::Count); ++Index)
        {
            const int32 Bone = AnchorBones[Index];
            Anchors->Deltas[Index] = Bone == INDEX_NONE ? FTransform::Identity : RestSpace[Bone].Inverse() * MeshPose[Bone];
        }
    }
    if (Motion.bHideStockHead && HasStockHead())
        // Preserve the sampled pose for the exposed face and headwear before collapsing the stock hood/helmet.
        LocalPose[AnchorBones[int32(ERegimentFigureAnchor::Head)]].SetScale3D(FVector::ZeroVector);

    if (Motion.InstrumentHold)
        return WindPose;
    if (Motion.bDualAxes)
    {
        const auto Turn = RegimentDualAxePose(Motion.bParrying ? 0. : Motion.AttackPhase, false).GetRotation();
        return FTransform(FQuat(Up, GetMeshForwardYaw()) * Turn, MeshPose[RightHand].GetLocation());
    }
    if (MusketAim > 0.0 || bMountedShot || bCastingWithStaff || bCarryHourglass ||
        (Motion.bGreatsword && !WeaponAxis.IsNearlyZero()))
        return FTransform(FQuat::FindBetweenNormals(Up, WeaponAxis), MeshPose[RightHand].GetLocation());
    if (Motion.bArcher)
    {
        const FVector BowUp = Motion.bOrcBow ? Up : (Up - Right * (0.44 * (1.0 - Attack))).GetSafeNormal();
        FQuat BowFacing = Motion.bAncientBow ? FRotationMatrix::MakeFromXZ(Forward, BowUp).ToQuat()
                                                   : FRotationMatrix::MakeFromYZ(-Forward, BowUp).ToQuat();
        if (Motion.bOrcBow)
            BowFacing *= FQuat(FVector::ForwardVector,
                FMath::DegreesToRadians(RegimentOrcBowCantDegrees * FMath::Lerp(1.0, .8, double(Attack))));
        return FTransform(BowFacing, MeshPose[LeftHand].GetLocation(),
            FVector(Motion.bAncientBow ? RegimentAncientBowScale : .83));
    }

    if (bSarissa || bMeleeStrike)
    {
        const FVector Scale = Motion.bPolearm ? FVector::OneVector : FVector(.78);
        return FTransform(FQuat::FindBetweenNormals(Up, WeaponAxis), MeshPose[RightHand].GetLocation(), Scale);
    }
    if ((Release > 0.0 || bSling) && !Motion.bParrying)
    {
        const FVector Carry = bSling ? -Up + Forward * .30 : Up + Forward * .27;
        const FVector Extension = bSling ? Forward + Right * .41 + Up * .17 : Forward;
        const FVector Axis = FMath::Lerp(Carry, Extension, Release).GetSafeNormal();
        return FTransform(FQuat::FindBetweenNormals(Up, Axis), MeshPose[RightHand].GetLocation());
    }
    if (Motion.bPolearm)
    {
        const FVector Shaft = FMath::Lerp(Up + Forward * .27, Forward + Up * .08, Attack).GetSafeNormal();
        return FTransform(FQuat::FindBetweenNormals(Up, Shaft), MeshPose[RightHand].GetLocation());
    }

    if (bTroll && !Motion.bParrying)
    {
        const FVector Axis = Forward * ClubCarry.X + Right * ClubCarry.Y + Up * ClubCarry.Z;
        return FTransform(FQuat::FindBetweenNormals(Up, Axis.GetSafeNormal()), MeshPose[RightHand].GetLocation());
    }

    const FVector SwingBlade = (Motion.bParrying ? Up * .62 - Right * .75 + Forward * .13
        : Up * (1.0 - 0.88 * Attack) + Forward * (0.58 + 0.90 * Attack) +
            Right * (Attack * FMath::Lerp(1.2, -1.2, Motion.AttackPhase)));
    const FVector Blade = FMath::Lerp(SwingBlade, Up * .82 - Forward * .52 + Right * .40,
        Motion.bParrying ? 0.0 : double(Motion.Windup)).GetSafeNormal();
    return FTransform(FQuat::FindBetweenNormals(Up, Blade), MeshPose[RightHand].GetLocation(), FVector(0.78));
}
