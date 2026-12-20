#include "RegimentAncientFigures.h"
#include "RegimentMusicians.h"
#include "RegimentFallenPresentation.h"
#include "RegimentFallenArchive.h"
#include "RegimentEraCatalog.h"
#include "RegimentFigureAppearance.h"
#include "RegimentFieldGunFigure.h"
#include "RegimentFantasyMounts.h"

#include "Algo/Count.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshResources.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Simulation.h"
THIRD_PARTY_INCLUDES_END

namespace
{
using P = ERegimentAncientPrimitive;
using M = ERegimentAncientMaterial;
using F = ERegimentAncientFeature;

void Part(FRegimentAncientFigure& Model, P Shape, M Surface, FVector Position, FVector Size,
    FRotator Rotation = FRotator::ZeroRotator, F Feature = F::None)
{
    const FTransform Transform(Rotation, Position, Size);
    Model.Parts.Add({Shape, Surface, Transform, Feature});
    Model.Bounds += FBox(FVector(-.5), FVector(.5)).TransformBy(Transform);
}

// The face frame is centered on the skull, with +X forward. Gun crews share
// these features with animated infantry and use their existing uniform palette.
void AddSquareFace(FRegimentAncientFigure& Model, const FTransform& Frame, M Skin, M EyeWhite, F Role = F::None, double CrownTrim = 0.)
{
    const auto Detail = [&](P Shape, M Surface, FVector At, FVector Size,
        FRotator Rotation = FRotator::ZeroRotator, F Feature = F::None)
    {
        Part(Model, Shape, Surface, Frame.TransformPositionNoScale(At), Size,
            (Frame.GetRotation() * Rotation.Quaternion()).Rotator(), Feature);
    };
    Detail(P::BeveledBlock, Skin, {0, 0, -.5 * CrownTrim}, {30, 27, 30. - CrownTrim}, FRotator::ZeroRotator, Role);
    Detail(P::BeveledBlock, Skin, {15, 0, 0}, {8, 6, 9}, FRotator(-11, 0, 0));
    for (double Side : {-1., 1.})
    {
        Detail(P::Block, EyeWhite, {15, Side * 6.2, 4.5}, {2, 6.8, 2.8});
        Detail(P::Block, M::Dark, {16.15, Side * 5.6, 4.45}, {1.1, 2.6, 2.75});
    }
}

void AddClosedHelmetCoif(FRegimentAncientFigure& Model, FVector RiderOffset = FVector::ZeroVector)
{
    // The mail coif starts inside the breastplate and ends inside the lower shell.
    // Use the same dimensions on the animated head and the baked figure.
    Part(Model, P::BeveledBlock, M::GreyWool, RiderOffset + FVector(0, 0, 127), {30, 30, 44});
}

void Bar(FRegimentAncientFigure& Model, M Surface, FVector From, FVector To, double Thickness,
    P Shape = P::Block, F Feature = F::None)
{
    Part(Model, Shape, Surface, (From + To) * .5, {Thickness, Thickness, FVector::Distance(From, To)},
        FRotationMatrix::MakeFromZ(To - From).Rotator(), Feature);
}

void MarkLivingParts(FRegimentAncientFigure& Model, int32 FirstPart)
{
    for (int32 Index = FirstPart; Index < Model.Parts.Num(); ++Index)
        Model.Parts[Index].bLiving = true;
}

// The neutral face is 150 cm above the feet in the 165 cm, X-forward outfit frame.
// Lift a crown as a unit so its badge, brim and crest stay joined. Rear guards
// and narrow nasal guards may extend below the eye line outside the eye openings.
void FitHeadgear(FRegimentAncientFigure& Model, int32 FirstPart, double EyeHeight = 150.0, bool bCovered = false)
{
    const FBox PrimitiveBounds(FVector(-.5), FVector(.5));
    double Lift = 0.0;
    for (int32 Index = FirstPart; Index < Model.Parts.Num(); ++Index)
    {
        auto& Piece = Model.Parts[Index];
        Piece.Anchor = ERegimentFigureAnchor::Head;
        if (bCovered)
            continue;
        const FBox Bounds = PrimitiveBounds.TransformBy(Piece.Transform);
        const bool bInFront = Bounds.Max.X >= 15.0 && Bounds.Min.X <= 46.0;
        const bool bInEyeCorridor = (Bounds.Min.Y <= 17.0 && Bounds.Max.Y >= 6.0) ||
            (Bounds.Min.Y <= -6.0 && Bounds.Max.Y >= -17.0);
        if (bInFront && bInEyeCorridor && Bounds.Max.Z >= EyeHeight - 3.0)
            Lift = FMath::Max(Lift, EyeHeight + 7.5 - Bounds.Min.Z);
    }
    if (Lift <= UE_DOUBLE_SMALL_NUMBER)
        return;

    for (int32 Index = FirstPart; Index < Model.Parts.Num(); ++Index)
        Model.Parts[Index].Transform.AddToTranslation(FVector(0, 0, Lift));
    Model.Bounds = FBox(ForceInit);
    for (const auto& Piece : Model.Parts)
        Model.Bounds += PrimitiveBounds.TransformBy(Piece.Transform);
}

enum class EAncientCrewDress { Indian, Punic, Persian, Hellenistic };
enum class EAncientCrewTask { Guide, Driver, Archer, Spearman, Operator, Loader };

void Soldier(FRegimentAncientFigure& Model, FVector At, double Yaw, F Role,
    EAncientCrewDress Dress, EAncientCrewTask Task)
{
    const int32 FirstPart = Model.Parts.Num();
    using D = EAncientCrewDress;
    using T = EAncientCrewTask;
    const FTransform Pose(FRotator(0, Yaw, 0), At);
    const bool bMounted = Task == T::Guide;
    const bool bPersian = Dress == D::Persian;
    const bool bIndian = Dress == D::Indian;
    const bool bBow = Task == T::Archer;
    const bool bSpear = Task == T::Spearman;
    const bool bArmoured = bBow || bSpear || Task == T::Operator;
    const double Seat = bMounted ? 0.0 : 62.0;
    const auto Body = [&](P Shape, M Surface, FVector Position, FVector Size,
        FRotator Turn = FRotator::ZeroRotator, F Feature = F::None)
    {
        Part(Model, Shape, Surface, Pose.TransformPositionNoScale(Position),
            Size, (Pose.GetRotation() * Turn.Quaternion()).Rotator(), Feature);
    };
    const auto Segment = [&](M Surface, FVector From, FVector To, double Width,
        P Shape = P::BeveledBlock, F Feature = F::None)
    {
        Bar(Model, Surface, Pose.TransformPositionNoScale(From), Pose.TransformPositionNoScale(To), Width, Shape, Feature);
    };
    const double Lean = Task == T::Loader ? 12 : Task == T::Driver ? 6 : 0;
    const M Leg = bIndian && !bArmoured ? M::Skin : bPersian ? M::Linen : M::Leather;
    for (double Side : {-1.0, 1.0})
    {
        const FVector Hip(-5, Side * 13, Seat + 2);
        const FVector Knee(bMounted ? 22 : (Side < 0 ? 13 : -7), Side * (bMounted ? 28 : 16), Seat - 26);
        const FVector Foot(bMounted ? 10 : (Side < 0 ? 19 : -14), Side * (bMounted ? 35 : 18), Seat - 56);
        Segment(Leg, Hip, Knee, 17);
        Segment(Leg, Knee, Foot, 12);
        Body(P::BeveledBlock, M::Leather, Foot + FVector(4, 0, -1), {24, 13, 10});

        const FVector Shoulder(Lean, Side * 24, Seat + 59);
        const FVector Elbow(Lean + (Side < 0 && bBow ? 40 : 13), Side * 33, Seat + 36);
        const FVector Hand(bBow && Side < 0 ? 59 : bSpear && Side > 0 ? 35 : Task == T::Driver ? 45 : Lean + 28,
            Side * (Task == T::Driver ? 14 : 31), Seat + (bBow && Side < 0 ? 53 : bSpear && Side > 0 ? 64 : 43));
        Segment(M::Paint, Shoulder, Elbow, 15);
        Segment(bPersian ? M::Linen : M::Skin, Elbow, Hand, 11);
        Body(P::BeveledBlock, M::Skin, Hand, {12, 12, 13});
    }
    const double BodyPitch = -Lean;
    const M Tunic = bIndian ? M::Linen : M::Paint;
    Body(P::Frustum, Tunic, {0, 0, Seat - 7}, {39, 46, 33}, FRotator(180, 0, 0));
    Body(P::BeveledBlock, Tunic, {Lean * .55, 0, Seat + 34}, {33, 45, 64}, FRotator(BodyPitch, 0, 0));
    if (bArmoured)
    {
        Body(P::BeveledBlock, bIndian || bPersian ? M::Leather : M::Bronze,
            {Lean + 11, 0, Seat + 39}, {22, 45, 45}, FRotator(BodyPitch, 0, 0));
        for (double Z : {24.0, 36.0, 48.0})
            Body(P::BeveledBlock, bIndian ? M::Paint : M::Bronze,
                {22 + Lean, 0, Seat + Z}, {7, 41, 4}, FRotator(BodyPitch, 0, 0));
    }
    Body(P::BeveledBlock, M::Leather, {0, 0, Seat + 11}, {39, 47, 9});
    Body(P::Disc, M::Bronze, {20, 0, Seat + 12}, {9, 9, 3}, FRotator(90, 0, 0));
    Body(P::BeveledBlock, M::Skin, {Lean, 0, Seat + 67}, {21, 23, 24});
    if (Task == T::Operator || Task == T::Loader)
        AddSquareFace(Model, FTransform(Pose.GetRotation(), Pose.TransformPositionNoScale({6 + Lean, 0, Seat + 81})),
            M::Skin, M::Linen, Role);
    else
    {
        Body(P::Ellipsoid, M::Skin, {6 + Lean, 0, Seat + 81}, {29, 25, 33}, FRotator::ZeroRotator, Role);
        Body(P::BeveledBlock, M::Skin, {21 + Lean, 0, Seat + 83}, {9, 8, 11});
    }
    if (bPersian || bIndian)
    {
        Body(P::Ellipsoid, bPersian ? M::Paint : M::Linen, {2 + Lean, 0, Seat + 96}, {34, 35, 25},
            FRotator(-12, 0, 0));
        Body(P::Disc, bPersian ? M::Ochre : M::Paint, {4 + Lean, 0, Seat + 92}, {36, 36, 7},
            FRotator(-10, 0, 0));
        Body(P::BeveledBlock, M::Dark, {15 + Lean, 0, Seat + 69}, {18, 19, bPersian ? 15.0 : 7.0});
        if (bPersian)
            Body(P::BeveledBlock, M::Paint, {-8 + Lean, 0, Seat + 83}, {15, 32, 36}, FRotator(-12, 0, 0));
    }
    else
    {
        Body(P::Ellipsoid, M::Bronze, {2 + Lean, 0, Seat + 94}, {33, 34, 26});
        Body(P::Disc, M::Bronze, {5 + Lean, 0, Seat + 90}, {38, 36, 5});
        for (double Side : {-1., 1.})
            Body(P::BeveledBlock, M::Bronze, {1 + Lean, Side * 13, Seat + 79}, {21, 6, 19}, FRotator(-13, 0, 0));
        if (bSpear || Task == T::Operator)
            Body(P::Ellipsoid, M::Scarlet, {-2 + Lean, 0, Seat + 109}, {40, 9, 18}, FRotator(-16, 0, 0));
    }
    if (bBow)
    {
        const FVector Grip(59, -31, Seat + 53);
        const FVector Limbs[] = {Grip + FVector(-11, 0, -41), Grip + FVector(1, 0, -28), Grip,
            Grip + FVector(1, 0, 28), Grip + FVector(-11, 0, 41)};
        for (int32 Index = 1; Index < UE_ARRAY_COUNT(Limbs); ++Index)
            Segment(M::Wood, Limbs[Index - 1], Limbs[Index], Index == 1 || Index == 4 ? 3 : 5, P::Disc);
        Segment(M::Hemp, Limbs[0], Limbs[4], 1.2, P::Disc);
        Segment(M::Leather, {-20, 3, Seat + 15}, {-28, 23, Seat + 76}, 17, P::Disc, F::Quiver);
        for (double Y : {19., 24., 29.})
            Segment(M::Linen, {-28, Y, Seat + 68}, {-31, Y + 2, Seat + 88}, 3, P::Disc);
    }
    if (bSpear)
    {
        Segment(M::Wood, {7, 31, Seat + 7}, {55, 31, Seat + 102}, 5, P::Disc);
        Segment(M::Iron, {55, 31, Seat + 102}, {65, 31, Seat + 121}, 10, P::Taper, F::CrewSpear);
    }
    MarkLivingParts(Model, FirstPart);
}

FRegimentAncientFigure Elephant(bool bAfrican)
{
    FRegimentAncientFigure Model;
    const double Size = bAfrican ? 1.19 : 1.0;
    const auto Add = [&](P Shape, M Surface, FVector Position, FVector Dimensions,
        FRotator Rotation = FRotator::ZeroRotator, F Feature = F::None)
    {
        Part(Model, Shape, Surface, Position * Size, Dimensions * Size, Rotation, Feature);
    };
    Add(P::Ellipsoid, M::Hide, {-30, 0, 167}, {236, 132, 181});
    Add(P::Ellipsoid, M::Hide, {50, 0, 169}, {121, 131, 190});
    Add(P::Ellipsoid, M::Hide, {100, 0, 182}, {102, 94, 106}, FRotator(-8, 0, 0));
    Add(P::Ellipsoid, M::Hide, {90, 0, 221}, {bAfrican ? 74.0 : 91.0, 77, bAfrican ? 46.0 : 55.0});
    for (double Side : {-1.0, 1.0})
    {
        for (double X : {-102.0, 53.0})
        {
            Add(P::BeveledBlock, M::Hide, {X, Side * 39, 96}, {52, 48, 130},
                FRotator(X < 0 ? -13 : 7, 0, 0));
            Add(P::BeveledBlock, M::Hide, {X + 6, Side * 40, 37}, {45, 41, 72},
                FRotator(X < 0 ? 8 : -3, 0, 0));
            Add(P::BeveledBlock, M::Dark, {X + 7, Side * 40, 9}, {51, 46, 18});
        }
        const double EarY = bAfrican ? 67 : 53;
        Add(P::Ellipsoid, M::Hide, {73, Side * EarY, 178},
            {bAfrican ? 103.0 : 65.0, 22, bAfrican ? 137.0 : 73.0},
            FRotator(-11, Side * 27, Side * -13), F::Ear);
        Add(P::Ellipsoid, M::Leather, {76, Side * (EarY + 7), 179},
            {bAfrican ? 69.0 : 40.0, 9, bAfrican ? 102.0 : 52.0},
            FRotator(-11, Side * 27, Side * -13));
        Add(P::Ellipsoid, M::Dark, {126, Side * 35, 196}, {12, 12, 11});
        const FVector Root(119, Side * 29, 151);
        const FVector Bend(bAfrican ? 148.0 : 145.0, Side * 42, 131);
        const FVector Tip(bAfrican ? 180.0 : 164.0, Side * 46, bAfrican ? 149.0 : 139.0);
        Bar(Model, M::Ivory, Root * Size, Bend * Size, 18 * Size, P::Disc);
        Bar(Model, M::Ivory, Bend * Size, Tip * Size, 18 * Size, P::Taper, F::Tusk);
        Add(P::BeveledBlock, M::Paint, {-24, Side * 65, 210}, {130, 12, 78},
            FRotator(0, 0, Side * 9));
        Add(P::Block, M::Bronze, {-24, Side * 71, 174}, {132, 9, 8});
        Add(P::Block, M::Leather, {-32, Side * 66, 217}, {14, 9, 100});
    }
    const FVector Trunk[] = {{137, 0, 166}, {144, 0, 128}, {144, 0, 87}, {156, 0, 63}, {173, 0, 69}};
    for (int32 Index = 1; Index < UE_ARRAY_COUNT(Trunk); ++Index)
    {
        Add(P::Ellipsoid, M::Hide, Trunk[Index - 1], {47 - 7.0 * Index, 47 - 7.0 * Index, 43 - 5.0 * Index});
        Bar(Model, M::Hide, Trunk[Index - 1] * Size, Trunk[Index] * Size,
            (43 - 6.0 * Index) * Size, P::Disc);
    }
    Bar(Model, M::Hide, FVector(-141, 0, 163) * Size, FVector(-162, 0, 99) * Size, 12 * Size, P::Disc);
    Add(P::Ellipsoid, M::Dark, {-164, 0, 93}, {14, 15, 24});
    Add(P::BeveledBlock, M::Bronze, {137, 0, 213}, {20, 62, 56}, FRotator(-17, 0, 0));
    Add(P::Ellipsoid, M::Paint, {148, 0, 220}, {11, 32, 33}, FRotator(-17, 0, 0));

    const double Deck = 256 * Size;
    Part(Model, P::BeveledBlock, M::Wood, {-34 * Size, 0, Deck + 4}, {141, 113, 16});
    for (double Side : {-1.0, 1.0})
    {
        Part(Model, P::Block, M::Paint, {-34 * Size, Side * 54, Deck + 30}, {141, 10, 47});
        Part(Model, P::Block, M::Bronze, {-34 * Size, Side * 55, Deck + 56}, {144, 12, 8});
        for (double X : {-101.0, -61.0, -20.0, 33.0})
            Part(Model, P::BeveledBlock, M::Wood, {X - 34 * (Size - 1), Side * 56, Deck + 36}, {8, 11, 64});
        Part(Model, P::Block, M::Paint, {-34 * Size + Side * 67, 0, Deck + 30}, {10, 113, 47});
        Part(Model, P::Block, M::Bronze, {-34 * Size + Side * 67, 0, Deck + 56}, {12, 116, 8});
    }
    const auto CrewDress = bAfrican ? EAncientCrewDress::Punic : EAncientCrewDress::Indian;
    Soldier(Model, {74 * Size, 0, 246 * Size}, 0, F::Driver, CrewDress, EAncientCrewTask::Guide);
    Soldier(Model, {-63 * Size, -23, Deck + 10}, -23, F::TowerCrew, CrewDress, EAncientCrewTask::Archer);
    Soldier(Model, {-11 * Size, 22, Deck + 10}, 15, F::TowerCrew, CrewDress, EAncientCrewTask::Spearman);
    return Model;
}

void Horse(FRegimentAncientFigure& Model, FVector Location, M Coat, double Stride, bool bDraftHorse = true)
{
    const auto Add = [&](P Shape, M Surface, FVector Position, FVector Size, double Pitch = 0, F Feature = F::None)
    {
        Part(Model, Shape, Surface, Location + Position, Size, FRotator(Pitch, 0, 0), Feature);
    };
    Add(P::Ellipsoid, Coat, {-10, 0, 103}, {133, 50, 61}, 0, F::Horse);
    Add(P::Ellipsoid, Coat, {36, 0, 103}, {59, 53, 61});
    if (bDraftHorse)
    {
        const FVector Shoulder(36, 0, 107);
        const FVector Poll(64, 0, 160);
        const FVector NeckAxis = Shoulder - Poll;
        // The broad end sits inside the shoulder and the tapered end enters the head.
        Part(Model, P::Frustum, Coat, Location + (Shoulder + Poll) * .5, {43, 38, NeckAxis.Size()},
            FRotationMatrix::MakeFromZY(NeckAxis, FVector::RightVector).Rotator(), F::HorseNeck);
        const FVector ManeAxis(25, 0, 46);
        Part(Model, P::Ellipsoid, M::Dark, Location + FVector(42, 0, 145), {12, 14, ManeAxis.Size()},
            FRotationMatrix::MakeFromZY(ManeAxis, FVector::RightVector).Rotator());
        Add(P::Ellipsoid, Coat, {76, 0, 157}, {42, 29, 34}, -25, F::HorseHead);
        Add(P::Ellipsoid, M::Dark, {89, 0, 147}, {22, 24, 18}, -22);
        Add(P::BeveledBlock, M::Bronze, {52, 0, 117}, {34, 52, 10}, 19);
    }
    else
    {
        Add(P::BeveledBlock, Coat, {53, 0, 131}, {40, 36, 72}, 31);
        Add(P::BeveledBlock, M::Dark, {42, 0, 146}, {14, 26, 64}, 28);
        Add(P::BeveledBlock, Coat, {75, 0, 164}, {49, 30, 36}, -21);
        Add(P::BeveledBlock, M::Leather, {89, 0, 154}, {23, 31, 18}, -19);
    }
    for (double Side : {-1.0, 1.0})
    {
        if (bDraftHorse)
        {
            Add(P::Taper, Coat, {66, Side * 8, 174}, {10, 10, 19}, -12);
            Add(P::Ellipsoid, M::Dark, {75, Side * 13.5, 162}, {5, 5, 5});
        }
        else
        {
            Add(P::Taper, Coat, {63, Side * 10, 185}, {14, 13, 26}, 13);
            Add(P::Ellipsoid, M::Dark, {78, Side * 15, 170}, {8, 6, 7});
        }
        for (double X : {-54.0, 33.0})
        {
            const double Step = (X < 0 ? -1 : 1) * Side * Stride;
            const FVector Hock(X + Step * .5, Side * 17, 47);
            const FVector Foot(X + Step, Side * 17, 9);
            Bar(Model, Coat, Location + FVector(X, Side * 18, 92), Location + Hock, 18, P::BeveledBlock);
            Bar(Model, Coat, Location + Hock, Location + Foot, 13, P::BeveledBlock);
            Add(P::BeveledBlock, M::Dark, Foot, {23, 17, 16});
        }
    }
    Bar(Model, M::Dark, Location + FVector(-66, 0, 111), Location + FVector(-88, 0, 72), 16, P::BeveledBlock);
}

FRegimentAncientFigure Chariot()
{
    FRegimentAncientFigure Model;
    const double HorseY[] = {-99, -33, 33, 99};
    const M Coats[] = {M::Chestnut, M::Bay, M::Dapple, M::Bay};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(HorseY); ++Index)
    {
        const int32 FirstPart = Model.Parts.Num();
        const double X = Index == 0 || Index == 3 ? 176 : 189;
        const double Y = HorseY[Index];
        const FVector HorseAt(X, Y, 0);
        const M Coat = Coats[Index];
        Horse(Model, HorseAt, Coat, Index % 2 ? 17 : -19, false);
        Part(Model, P::Ellipsoid, Coat, HorseAt + FVector(-50, 0, 98), {60, 50, 57});
        Part(Model, P::Ellipsoid, Coat, HorseAt + FVector(38, 0, 92), {54, 52, 63}, FRotator(-10, 0, 0));
        Part(Model, P::BeveledBlock, Coat, HorseAt + FVector(64, 0, 145), {26, 32, 39}, FRotator(-27, 0, 0));
        Part(Model, P::Ellipsoid, M::Dark, HorseAt + FVector(98, 0, 152), {24, 27, 16}, FRotator(-14, 0, 0));
        Part(Model, P::BeveledBlock, M::Leather, HorseAt + FVector(50, 0, 110), {10, 54, 36},
            FRotator(14, 0, 0), F::BreastStrap);
        Part(Model, P::BeveledBlock, M::Ochre, HorseAt + FVector(56, 0, 111), {5, 56, 9}, FRotator(14, 0, 0));
        Part(Model, P::BeveledBlock, M::Leather, HorseAt + FVector(88, 0, 155), {10, 33, 25},
            FRotator(-22, 0, 0));
        const FVector Grip(-33, Index < 2 ? -1.0 : 27.0, 180);
        for (double Side : {-1., 1.})
        {
            const FVector Bit = HorseAt + FVector(91, Side * 17, 150);
            const FVector Bridle = HorseAt + FVector(67, Side * 14, 176);
            Bar(Model, M::Leather, Bit, Bridle, 3, P::Disc);
            Bar(Model, M::Leather, Bridle, HorseAt + FVector(57, Side * 15, 160), 4, P::Disc);
            Part(Model, P::Disc, M::Bronze, Bit, {8, 8, 4}, FRotator(0, 0, 90));
            Bar(Model, M::Leather, Grip + FVector(0, Side * 3, 0), Bit, 2.6, P::Disc, F::Reins);
            Bar(Model, M::Leather, HorseAt + FVector(48, Side * 25, 110),
                {-53, Y * .42 + Side * 8, 86}, 3.3, P::Disc);
        }
        MarkLivingParts(Model, FirstPart);
    }
    Bar(Model, M::Wood, {-140, 0, 69}, {219, 0, 101}, 15, P::BeveledBlock);
    Bar(Model, M::Wood, {202, -116, 99}, {202, 116, 99}, 12, P::BeveledBlock);
    Part(Model, P::BeveledBlock, M::Wood, {-110, 0, 65}, {123, 117, 22});
    Part(Model, P::BeveledBlock, M::Paint, {-54, 0, 105}, {14, 107, 64});
    Part(Model, P::BeveledBlock, M::Bronze, {-54, 0, 136}, {19, 111, 7});
    for (double Y : {-32., 0., 32.})
    {
        Part(Model, P::Disc, M::Bronze, {-44, Y, 106}, {22, 22, 4}, FRotator(90, 0, 0));
        Part(Model, P::Disc, M::Dark, {-41, Y, 106}, {11, 11, 3}, FRotator(90, 0, 0));
    }
    for (double Side : {-1.0, 1.0})
    {
        Part(Model, P::Block, M::Paint, {-112, Side * 53, 82}, {118, 11, 22});
        Part(Model, P::Block, M::Bronze, {-112, Side * 53, 128}, {118, 11, 10});
        // The open spaces between these rails and posts are the cart's apertures.
        for (double X : {-166.0, -131.0, -92.0, -56.0})
            Part(Model, P::BeveledBlock, M::Paint, {X, Side * 53, 105}, {9, 11, 54});

        const FVector Hub(-114, Side * 68, 57);
        Part(Model, P::Ring, M::Wood, Hub, {105, 105, 13}, FRotator(0, 0, 90), F::WheelRim);
        Part(Model, P::Ring, M::Bronze, Hub + FVector(0, Side * 7, 0), {108, 108, 4}, FRotator(0, 0, 90));
        constexpr int32 Spokes = 6;
        for (int32 Index = 0; Index < Spokes; ++Index)
        {
            const double Angle = Index * (2 * PI / Spokes);
            Bar(Model, M::Wood, Hub, Hub + FVector(FMath::Cos(Angle) * 49, 0, FMath::Sin(Angle) * 49),
                8, P::BeveledBlock, F::WheelSpoke);
        }
        Bar(Model, M::Iron, Hub - FVector(0, Side * 8, 0), Hub + FVector(0, Side * 26, 0), 24, P::Disc);
        const FVector Bend = Hub + FVector(14, Side * 47, 5);
        Bar(Model, M::Iron, Hub + FVector(0, Side * 19, 0), Bend, 16, P::BeveledBlock);
        Bar(Model, M::Iron, Bend, Hub + FVector(42, Side * 78, 9), 17, P::Taper, F::Scythe);
    }
    Soldier(Model, {-78, 13, 75}, 0, F::Driver, EAncientCrewDress::Persian, EAncientCrewTask::Driver);
    Soldier(Model, {-138, -15, 75}, -43, F::EngineCrew, EAncientCrewDress::Persian, EAncientCrewTask::Archer);
    return Model;
}

FRegimentAncientFigure Engine(bool bBallista)
{
    FRegimentAncientFigure Model;
    const auto Platform = bBallista ? battle::BattlePlatform::Ballista : battle::BattlePlatform::Catapult;
    const FVector Socket = RegimentAncientLaunchSocket(Platform);
    const double DeckHeight = bBallista ? 79. : 45.;
    const double Width = bBallista ? 48. : 54.;
    for (double Side : {-1.0, 1.0})
    {
        const double Y = Side * Width;
        Part(Model, P::BeveledBlock, M::Wood, {0, Y, 12}, {237, 23, 23});
        Part(Model, P::BeveledBlock, M::Wood, {-11, Y, DeckHeight}, {202, 19, 19});
        Bar(Model, M::Wood, {-81, Y, 22}, {-36, Y, DeckHeight + 3}, 16, P::BeveledBlock);
        Bar(Model, M::Wood, {80, Y, 22}, {36, Y, DeckHeight + 3}, 17, P::BeveledBlock);
        for (double X : {-82., 75.})
        {
            Part(Model, P::BeveledBlock, M::Iron, {X, Y, 23}, {13, 26, 9});
            Part(Model, P::Disc, M::Bronze, {X, Y + Side * 14, 13}, {7, 7, 4}, FRotator(0, 0, 90));
        }
    }
    for (double X : {-85., 58., 97.})
        Part(Model, P::BeveledBlock, M::Wood, {X, 0, 26}, {24, Width * 2 + 27, 20});
    const FVector Drum(bBallista ? -84. : -93., 0, DeckHeight + 10);
    Bar(Model, M::Iron, Drum - FVector(0, Width + 12, 0), Drum + FVector(0, Width + 12, 0), 8, P::Disc);
    Bar(Model, M::Wood, Drum - FVector(0, 29, 0), Drum + FVector(0, 29, 0), 31, P::Disc, F::Winch);
    Bar(Model, M::Hemp, Drum - FVector(0, 12, 0), Drum + FVector(0, 12, 0), 34, P::Disc);
    for (double Side : {-1., 1.})
    {
        const auto Handle = Drum + FVector(-13, Side * (Width + 14), 16);
        Bar(Model, M::Iron, Drum + FVector(0, Side * (Width + 12), 0), Handle, 6, P::Disc);
        Bar(Model, M::Wood, Handle, Handle + FVector(0, Side * 16, 0), 8, P::Disc);
    }
    if (bBallista)
    {
        const FVector Nock(-71, 0, 96);
        for (double Side : {-1., 1.})
            Bar(Model, M::Wood, Nock + FVector(-21, Side * 10, -10), Socket + FVector(-11, Side * 10, -6),
                13, P::BeveledBlock);
        Part(Model, P::BeveledBlock, M::Wood, {42, 0, 76}, {36, 153, 17});
        Part(Model, P::BeveledBlock, M::Wood, {42, 0, 123}, {37, 156, 15});
        for (double Side : {-1.0, 1.0})
        {
            const FVector Joint(41, Side * 49, 98);
            const FVector Elbow(28, Side * 101, 102);
            const FVector Tip(-28, Side * 134, 99);
            Part(Model, P::BeveledBlock, M::Wood, {42, Side * 75, 101}, {34, 13, 59});
            Bar(Model, M::Hemp, Joint - FVector(0, 0, 24), Joint + FVector(0, 0, 34), 26, P::Disc, F::TorsionBundle);
            for (double Z : {76., 125.})
                Part(Model, P::Disc, M::Bronze, {42, Side * 49, Z}, {38, 38, 7});
            Bar(Model, M::Wood, Joint, Elbow, 16, P::BeveledBlock, F::BowArm);
            Bar(Model, M::Wood, Elbow, Tip, 12, P::BeveledBlock);
            Bar(Model, M::Hemp, Tip, Nock, 3.2, P::Disc);
        }
        Bar(Model, M::Wood, Nock, Socket - FVector(4, 0, 0), 5, P::Disc);
        Part(Model, P::Taper, M::Iron, Socket, {12, 11, 20}, FRotator(-90, 0, 0), F::LaunchPoint);
        for (double Side : {-1., 1.})
            Bar(Model, M::Scarlet, Nock + FVector(3, 0, 2), Nock + FVector(21, Side * 8, 3), 3, P::BeveledBlock);
    }
    else
    {
        for (double Side : {-1., 1.})
        {
            const FVector Upright(32, Side * Width, 149);
            Bar(Model, M::Wood, {68, Side * Width, 22}, Upright, 22, P::BeveledBlock);
            Bar(Model, M::Wood, {-69, Side * Width, 22}, Upright, 19, P::BeveledBlock);
            Part(Model, P::BeveledBlock, M::Iron, Upright, {26, 26, 18});
            const FVector Plate(-13, Side * (Width + 8), 54);
            Part(Model, P::Disc, M::Iron, Plate, {38, 38, 7}, FRotator(0, 0, 90));
            Part(Model, P::Disc, M::Bronze, Plate + FVector(0, Side * 5, 0), {22, 22, 6}, FRotator(0, 0, 90));
        }
        Bar(Model, M::Hemp, {-13, -Width, 54}, {-13, Width, 54}, 32, P::Disc, F::TorsionBundle);
        for (double Y : {-36., -25., 25., 36.})
            Part(Model, P::Disc, M::Leather, {-13, Y, 54}, {33, 33, 3}, FRotator(0, 0, 90));
        Part(Model, P::BeveledBlock, M::Wood, {30, 0, 150}, {26, Width * 2 + 34, 23});
        Part(Model, P::BeveledBlock, M::Leather, {17, 0, 151}, {16, 39, 24});
        const FVector Cup = Socket - FVector(0, 0, 16);
        Bar(Model, M::Wood, {-27, 0, 32}, Cup, 20, P::BeveledBlock, F::ThrowingArm);
        Bar(Model, M::Iron, {-3, 0, 92}, {55, 0, 211}, 9, P::BeveledBlock);
        Part(Model, P::Ellipsoid, M::Iron, Cup, {43, 37, 15}, FRotator(12, 0, 0));
        Part(Model, P::Ellipsoid, M::Hide, Socket, {30, 29, 27}, FRotator(5, 21, 0), F::LaunchPoint);
        Bar(Model, M::Hemp, Drum + FVector(0, 0, 15), {-26, 0, 43}, 5, P::Disc);
        for (double Y : {-108., -82.})
            Part(Model, P::Ellipsoid, M::Hide, {56, Y, 13}, {26, 25, 26});
    }
    Soldier(Model, {-127, -79, 0}, 38, F::EngineCrew, EAncientCrewDress::Hellenistic, EAncientCrewTask::Operator);
    Soldier(Model, {57, 95, 0}, -96, F::EngineCrew, EAncientCrewDress::Hellenistic, EAncientCrewTask::Loader);
    return Model;
}

void FieldGunCrew(FRegimentAncientFigure& Model, FVector Feet, double Yaw, bool bLoader)
{
    const int32 FirstPart = Model.Parts.Num();
    const FTransform Pose(FRotator(0, Yaw, 0), Feet);
    const auto Piece = [&](P Shape, M Surface, FVector Position, FVector Size, double Pitch = 0.0,
        F Feature = F::None)
    {
        Part(Model, Shape, Surface, Pose.TransformPositionNoScale(Position), Size,
            FRotator(Pitch, Yaw, 0.0), Feature);
    };
    const auto Limb = [&](M Surface, FVector From, FVector To, double Thickness, P Shape = P::BeveledBlock)
    {
        Bar(Model, Surface, Pose.TransformPositionNoScale(From), Pose.TransformPositionNoScale(To),
            Thickness, Shape);
    };

    // The loader leans into the swab while the gunner watches over the breech.
    const double Stance = bLoader ? 22.0 : 14.0;
    const double Shoulders = bLoader ? 119.0 : 128.0;
    for (const double Side : {-1.0, 1.0})
    {
        Piece(P::Block, M::Dark, {Side * Stance + 5.0, Side * 11.0, 6.0}, {28, 17, 12});
        Limb(M::Linen, {Side * Stance, Side * 11.0, 12}, {0, Side * 10.0, 80}, 18);
        const FVector Grip(bLoader ? 36.0 : 31.0, Side * 23.0, bLoader ? 103.0 + Side * 13.0 : 98.0);
        Limb(M::Paint, {4, Side * 18.0, Shoulders}, Grip, 16);
        Piece(P::Ellipsoid, M::Skin, Grip, {14, 12, 13});
    }
    Piece(P::BeveledBlock, M::Paint, {2, 0, Shoulders - 23.0}, {33, 44, 60}, bLoader ? -14.0 : -7.0);
    Piece(P::BeveledBlock, M::Paint, {-11, 0, 75}, {23, 37, 28});
    Limb(M::Linen, {20, -16, Shoulders}, {17, 15, Shoulders - 37.0}, 5, P::Block);
    Piece(P::Block, M::Dark, {16, 0, Shoulders - 39.0}, {15, 41, 6});
    const FTransform Head(FRotator(bLoader ? -10.0 : 0.0, Yaw, 0.),
        Pose.TransformPositionNoScale({bLoader ? 11.0 : 5.0, 0, Shoulders + 14.0}));
    AddSquareFace(Model, Head, M::Skin, M::Linen, F::EngineCrew);
    Piece(P::Frustum, M::Dark, {bLoader ? 9.0 : 3.0, 0, Shoulders + 35.0}, {31, 29, 26});
    Piece(P::BeveledBlock, M::Dark, {19, 0, Shoulders + 22.0}, {22, 29, 5});
    Piece(P::Block, M::Bronze, {24, 0, Shoulders + 35.0}, {4, 9, 10});

    if (bLoader)
    {
        Limb(M::Wood, {19, -37, 79}, {53, 47, 134}, 6, P::Disc);
        Limb(M::Linen, {53, 47, 134}, {58, 61, 144}, 14, P::Disc);
    }
    else
    {
        Limb(M::Wood, {8, -29, 70}, {52, 7, 123}, 5, P::Disc);
    }
    MarkLivingParts(Model, FirstPart);
}

void FieldGunWheel(FRegimentAncientFigure& Model, const FVector& Wheel, double Side, double Radius)
{
    const double Scale = Radius / 65.0;
    Bar(Model, M::Iron, Wheel - FVector(0, 5, 0), Wheel + FVector(0, 5, 0), 2 * Radius, P::Ring, F::WheelRim);
    Bar(Model, M::Wood, Wheel - FVector(0, 7, 0), Wheel + FVector(0, 7, 0), 122 * Scale, P::Ring);
    Bar(Model, M::Wood, Wheel - FVector(0, 12, 0), Wheel + FVector(0, 12, 0), 30, P::Disc);
    Bar(Model, M::Bronze, Wheel + FVector(0, Side * 12, 0), Wheel + FVector(0, Side * 19, 0), 17, P::Disc);
    for (int32 Spoke = 0; Spoke < 12; ++Spoke)
    {
        const double Angle = (Spoke + .5) * (2.0 * UE_DOUBLE_PI / 12.0);
        const FVector Radial(FMath::Cos(Angle), 0.0, FMath::Sin(Angle));
        Bar(Model, M::Wood, Wheel + Radial * 11, Wheel + Radial * (57 * Scale), 6, P::Block, F::WheelSpoke);
    }
}

void FieldGunBarrel(FRegimentAncientFigure& Model, bool bLight, double HeightOffset)
{
    const FVector Breech(bLight ? -47 : -67, 0, 89 + HeightOffset);
    const FVector Muzzle = RegimentFieldGun::MuzzleOffset() + FVector(0, 0, HeightOffset);
    const FVector Axis = (Muzzle - Breech).GetSafeNormal();
    const auto AlongBarrel = [&](double FromMuzzle) { return Muzzle - Axis * FromMuzzle; };
    const double Caliber = bLight ? .77 : 1.;
    Bar(Model, M::Bronze, AlongBarrel(18), Breech, 37 * Caliber, P::Frustum);
    Bar(Model, M::Bronze, Breech - Axis * 13, Breech + Axis * 20, 43 * Caliber, P::Disc);
    Part(Model, P::Ellipsoid, M::Bronze, Breech - Axis * 19, FVector(19, 21, 21) * Caliber);
    Bar(Model, M::Iron, AlongBarrel(127), AlongBarrel(117), 40 * Caliber, P::Disc);
    Bar(Model, M::Bronze, AlongBarrel(62), AlongBarrel(54), 34 * Caliber, P::Disc);
    Bar(Model, M::Iron, AlongBarrel(20), AlongBarrel(7), 37 * Caliber, P::Ring);
    Bar(Model, M::Bronze, AlongBarrel(8), Muzzle, 42 * Caliber, P::Ring, F::MuzzleLip);
    Bar(Model, M::Dark, AlongBarrel(18), AlongBarrel(16), 31 * Caliber, P::Disc);

}

void FieldGunStationCrew(FRegimentAncientFigure& Model)
{
    FieldGunCrew(Model, {44, -100, 0}, 78, true);
    FieldGunCrew(Model, {-62, 102, 0}, -75, false);
}

FRegimentAncientFigure FieldGun(bool bLight = false, bool bLimbered = false)
{
    FRegimentAncientFigure Model;
    constexpr double WheelX = 12.0;
    const double AxleHeight = bLight ? 56.0 : 65.0;
    const double HalfTrack = bLight ? 58.0 : 64.0;
    for (const double Side : {-1.0, 1.0})
    {
        FieldGunWheel(Model, {WheelX, Side * HalfTrack, AxleHeight}, Side, AxleHeight);
        Bar(Model, M::Wood, {-165, Side * 10, 13}, {53, Side * 34, 77}, 19, P::BeveledBlock);
        Part(Model, P::BeveledBlock, M::Wood, {18, Side * 32, 71}, {93, 22, 39}, FRotator(6, 0, 0));
        Part(Model, P::Block, M::Iron, {23, Side * 39, 75}, {34, 6, 21});
    }
    Bar(Model, M::Iron, {WheelX, -HalfTrack - 7, AxleHeight}, {WheelX, HalfTrack + 7, AxleHeight}, 17, P::Disc);
    Part(Model, P::BeveledBlock, M::Iron, {-164, 0, 8}, {30, 42, 15});
    Part(Model, P::BeveledBlock, M::Wood, {-55, 0, 45}, {48, 57, 25}, FRotator(12, 0, 0));
    FieldGunBarrel(Model, bLight, 0.);
    if (bLimbered)
        return Model;
    FieldGunStationCrew(Model);
    Part(Model, P::BeveledBlock, M::Wood, {-123, -96, 14}, {40, 44, 28});
    Part(Model, P::Block, M::Iron, {-123, -96, 28.5}, {41, 45, 4});
    Part(Model, P::Block, M::Bronze, {-102, -96, 19}, {3, 10, 9});
    for (const FVector Shot : {FVector(-110, 80, 6), FVector(-123, 83, 6), FVector(-117, 94, 6)})
        Part(Model, P::Ellipsoid, M::Dark, Shot, {12, 12, 12});
    return Model;
}

// Primitives share normalized geometry. Faces carry flat normals and receive surface UVs at bake time.
struct FAncientPrimitiveMesh
{
    TArray<FVector> Points;
    TArray<FIntVector> Faces;
    bool bAuthoredWinding = false;
    int32 UVRingSides = 0;

    void Fan(int32 First, int32 Sides)
    {
        for (int32 Index = 1; Index + 1 < Sides; ++Index)
            Faces.Emplace(First, First + Index, First + Index + 1);
    }

    void JoinRings(int32 First, int32 Second, int32 Sides)
    {
        for (int32 Index = 0; Index < Sides; ++Index)
        {
            const int32 Next = (Index + 1) % Sides;
            Faces.Emplace(First + Index, First + Next, Second + Next);
            Faces.Emplace(First + Index, Second + Next, Second + Index);
        }
    }
};

double ElfLeafHalfWidth(double Height)
{
    constexpr double Shoulder = .60;
    const double Curve = Height < Shoulder
        ? FMath::Sin((Height / Shoulder) * HALF_PI)
        : FMath::Sin(((1.0 - Height) / (1.0 - Shoulder)) * HALF_PI);
    return .5 * FMath::Pow(Curve, Height < Shoulder ? 1.18 : .74);
}

FVector ElfLeafFace(double Height, double Span, bool bFront)
{
    const double Bulge = (1.0 - Span * Span) * FMath::Sin(Height * PI);
    const double Depth = bFront ? .08 + .42 * Bulge : -.08 - .24 * Bulge;
    return FVector(Depth, Span * ElfLeafHalfWidth(Height), Height - .5);
}

FAncientPrimitiveMesh ElfLeafShieldPrimitive(bool bSimplified)
{
    static constexpr double NearRows[] = {.06, .13, .22, .32, .43, .52, .60, .70, .80, .89, .95};
    static constexpr double FarRows[] = {.18, .38, .60, .79, .92};
    const TArrayView<const double> Rows = bSimplified ? MakeArrayView(FarRows) : MakeArrayView(NearRows);
    const int32 SpanSteps = bSimplified ? 2 : 8;
    const int32 PerRow = SpanSteps + 1;
    FAncientPrimitiveMesh Mesh;
    const auto AddFace = [&](bool bFront)
    {
        const int32 Bottom = Mesh.Points.Add(ElfLeafFace(0.0, 0.0, bFront));
        for (const double Height : Rows)
            for (int32 Column = 0; Column <= SpanSteps; ++Column)
                Mesh.Points.Add(ElfLeafFace(Height, 2.0 * Column / SpanSteps - 1.0, bFront));
        const int32 Top = Mesh.Points.Add(ElfLeafFace(1.0, 0.0, bFront));
        const int32 LastRow = Top - PerRow;
        for (int32 Column = 0; Column < SpanSteps; ++Column)
        {
            Mesh.Faces.Emplace(Bottom, Bottom + 1 + Column, Bottom + 2 + Column);
            Mesh.Faces.Emplace(Top, LastRow + Column, LastRow + Column + 1);
        }
        for (int32 Row = 0; Row + 1 < Rows.Num(); ++Row)
            for (int32 Column = 0; Column < SpanSteps; ++Column)
            {
                const int32 Vertex = Bottom + 1 + PerRow * Row + Column;
                Mesh.Faces.Emplace(Vertex, Vertex + 1, Vertex + PerRow);
                Mesh.Faces.Emplace(Vertex + 1, Vertex + PerRow + 1, Vertex + PerRow);
            }
    };
    AddFace(true);
    const int32 Back = Mesh.Points.Num();
    AddFace(false);
    for (const int32 Column : {0, SpanSteps})
    {
        int32 Last = 0;
        for (int32 Row = 0; Row <= Rows.Num(); ++Row)
        {
            const int32 Edge = Row == Rows.Num() ? Back - 1 : 1 + PerRow * Row + Column;
            Mesh.Faces.Emplace(Last, Edge, Last + Back);
            Mesh.Faces.Emplace(Edge, Edge + Back, Last + Back);
            Last = Edge;
        }
    }
    return Mesh;
}

FAncientPrimitiveMesh ElfBladePrimitive(bool bSimplified)
{
    FAncientPrimitiveMesh Mesh;
    const auto Ring = [&](double Z, double Width, double Ridge)
    {
        const int32 Start = Mesh.Points.Num();
        Mesh.Points.Emplace(Ridge, 0, Z);
        Mesh.Points.Emplace(0, Width, Z);
        Mesh.Points.Emplace(-Ridge, 0, Z);
        Mesh.Points.Emplace(0, -Width, Z);
        if (Start > 0)
            Mesh.JoinRings(Start - 4, Start, 4);
    };
    Ring(-.5, .36, .44);
    Ring(-.31, .5, .5);
    if (!bSimplified)
    {
        Ring(.11, .38, .41);
        Ring(.34, .22, .25);
    }
    Mesh.Fan(0, 4);
    const int32 Point = Mesh.Points.Add(FVector(0, 0, .5));
    for (int32 Side = 0; Side < 4; ++Side)
        Mesh.Faces.Emplace(Point - 4 + Side, Point - 4 + (Side + 1) % 4, Point);
    return Mesh;
}

FAncientPrimitiveMesh ElvenPrimitive(P Shape, bool bSimplified);

FAncientPrimitiveMesh Primitive(P Shape, bool bSimplified)
{
    if (Shape == P::ElfLeafShield)
        return ElfLeafShieldPrimitive(bSimplified);
    if (Shape == P::ElfBlade)
        return ElfBladePrimitive(bSimplified);
    if (Shape >= P::ElfHair && Shape <= P::ElfBow)
        return ElvenPrimitive(Shape, bSimplified);
    FAncientPrimitiveMesh Result;
    if (Shape == P::BatMembrane)
    {
        // The underside and upper folds meet along a scalloped trailing edge.
        const FVector2D Rim[] = {{.13, -.5}, {.5, -.11}, {-.12, .5}, {-.10, .27},
            {-.48, .30}, {-.23, .06}, {-.5, -.04}, {-.24, -.23}, {-.35, -.48}};
        for (const FVector2D Point : Rim)
            Result.Points.Emplace(Point.X, Point.Y, 0.);
        const int32 Count = UE_ARRAY_COUNT(Rim);
        Result.Points.Emplace(.19, -.10, .5);
        Result.Points.Emplace(.19, -.10, -.5);
        for (int32 I = 0; I < Count; ++I)
        {
            Result.Faces.Emplace(Count, I, (I + 1) % Count);
            Result.Faces.Emplace(Count + 1, (I + 1) % Count, I);
        }
        return Result;
    }
    if (Shape == P::Block || Shape == P::BeveledBlock)
    {
        const FVector2D Outline[] = {{-.5, -.5}, {.5, -.5}, {.5, .5}, {-.5, .5}};
        for (double Z : {-.5, .5})
        {
            if (bSimplified || Shape == P::Block)
                for (const FVector2D Corner : Outline)
                    Result.Points.Emplace(Corner.X, Corner.Y, Z);
            else
            {
                // Octagonal plan softens the silhouette and keeps joinery readable.
                const FVector2D Beveled[] = {{-.5, -.35}, {-.35, -.5}, {.35, -.5}, {.5, -.35},
                    {.5, .35}, {.35, .5}, {-.35, .5}, {-.5, .35}};
                for (const FVector2D Corner : Beveled)
                    Result.Points.Emplace(Corner.X, Corner.Y, Z);
            }
        }
        const int32 Sides = Result.Points.Num() / 2;
        Result.Fan(0, Sides);
        Result.JoinRings(0, Sides, Sides);
        Result.Fan(Sides, Sides);
        return Result;
    }
    const int32 RoundSides = Shape == P::Ring ? (bSimplified ? 10 : 16) : (bSimplified ? 6 : 10);
    const auto AddRing = [&](double Z, double Radius)
    {
        for (int32 Index = 0; Index < RoundSides; ++Index)
        {
            const double Angle = Index * (2 * PI / RoundSides);
            Result.Points.Emplace(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), Z);
        }
    };
    if (Shape == P::Ring)
    {
        AddRing(-.5, .5);
        AddRing(.5, .5);
        AddRing(.5, .40);
        AddRing(-.5, .40);
        Result.JoinRings(0, RoundSides, RoundSides);
        Result.JoinRings(RoundSides, 2 * RoundSides, RoundSides);
        Result.JoinRings(2 * RoundSides, 3 * RoundSides, RoundSides);
        Result.JoinRings(3 * RoundSides, 0, RoundSides);
        return Result;
    }
    if (Shape == P::HelmetDome)
    {
        AddRing(-.5, .5);
        AddRing(.08, .45);
        AddRing(.40, .28);
        AddRing(.5, .10);
        for (int32 Ring = 0; Ring < 3; ++Ring)
            Result.JoinRings(Ring * RoundSides, (Ring + 1) * RoundSides, RoundSides);
    }
    else if (Shape == P::Ellipsoid)
    {
        AddRing(-.5, .23);
        if (!bSimplified)
            AddRing(-.24, .435);
        AddRing(0, .5);
        if (!bSimplified)
            AddRing(.24, .435);
        AddRing(.5, .23);
        for (int32 Ring = 0; Ring < (bSimplified ? 2 : 4); ++Ring)
            Result.JoinRings(Ring * RoundSides, (Ring + 1) * RoundSides, RoundSides);
    }
    else
    {
        AddRing(-.5, Shape == P::Frustum ? .39 : .5);
        AddRing(.5, Shape == P::Taper ? .035 : .5);
        Result.JoinRings(0, RoundSides, RoundSides);
    }
    Result.Fan(0, RoundSides);
    Result.Fan(Result.Points.Num() - RoundSides, RoundSides);
    return Result;
}
}

int32 FRegimentAncientFigure::Count(ERegimentAncientFeature Feature) const
{
    return Algo::CountIf(Parts, [Feature](const FRegimentAncientPart& Part) { return Part.Feature == Feature; });
}

FVector RegimentAncientLaunchSocket(battle::BattlePlatform Platform)
{
    if (Platform == battle::BattlePlatform::Catapult)
        return FVector(70, 0, 231);
    if (Platform == battle::BattlePlatform::Ballista)
        return FVector(153, 0, 110);
    return FVector::ZeroVector;
}

FRegimentAncientFigure BuildRegimentAncientPlatform(battle::BattlePlatform Platform)
{
    switch (Platform)
    {
    case battle::BattlePlatform::IndianElephant: return Elephant(false);
    case battle::BattlePlatform::AfricanElephant: return Elephant(true);
    case battle::BattlePlatform::ScythedChariot: return Chariot();
    case battle::BattlePlatform::Catapult: return Engine(false);
    case battle::BattlePlatform::Ballista: return Engine(true);
    case battle::BattlePlatform::FieldGun: return FieldGun();
    default: return {};
    }
}

FRegimentAncientFigure RegimentPlatformSection(const FRegimentAncientFigure& Model, bool bLiving)
{
    FRegimentAncientFigure Section;
    Section.bSimplified = Model.bSimplified;
    Section.bGenerateSimplifiedLod = Model.bGenerateSimplifiedLod;
    const FBox UnitBounds(FVector(-.5), FVector(.5));
    for (const auto& Piece : Model.Parts)
        if (Piece.bLiving == bLiving)
        {
            Section.Parts.Add(Piece);
            Section.Bounds += UnitBounds.TransformBy(Piece.Transform);
        }
    return Section;
}

bool RegimentFieldGun::HasTrain(battle::BattlePlatform Platform, FStringView Era)
{
    return Platform == battle::BattlePlatform::FieldGun && Era.Equals(TEXT("napoleonic"));
}

bool RegimentFieldGun::StagesTrainBehindSlot(uint32 Slot, uint32 Columns, uint32 SlotCount)
{
    return Slot >= SlotCount - FMath::Min(Columns, SlotCount);
}

FTransform RegimentFieldGun::TrainPose(ETrainVehicle Vehicle, const FVector& GunGround, const FQuat& Facing)
{
    // Leave the rear command row clear even where the team pitches downhill.
    constexpr double LimberSetback = 775.0;
    constexpr double CaissonSpacing = 375.0;
    const double RearDistance = Vehicle == ETrainVehicle::Limber ? LimberSetback : LimberSetback + CaissonSpacing;
    return FTransform(Facing, GunGround - Facing.GetAxisX() * RearDistance);
}

FRegimentAncientFigure RegimentFieldGun::BuildTrainVehicle(ETrainVehicle Vehicle)
{
    FRegimentAncientFigure Model;
    Model.bGenerateSimplifiedLod = true;
    const bool bCaisson = Vehicle == ETrainVehicle::Caisson;
    constexpr double AxleHeight = 55.0;
    const auto AddAxle = [&](double X)
    {
        Bar(Model, M::Iron, {X, -69, AxleHeight}, {X, 69, AxleHeight}, 11, P::Disc);
        for (const double Side : {-1.0, 1.0})
        {
            const FVector Wheel(X, Side * 66, AxleHeight);
            Bar(Model, M::Iron, Wheel - FVector(0, 5, 0), Wheel + FVector(0, 5, 0), 110, P::Ring, F::WheelRim);
            Bar(Model, M::Wood, Wheel - FVector(0, 7, 0), Wheel + FVector(0, 7, 0), 101, P::Ring);
            Bar(Model, M::Wood, Wheel - FVector(0, 12, 0), Wheel + FVector(0, 12, 0), 25, P::Disc);
            for (int32 Spoke = 0; Spoke < 8; ++Spoke)
            {
                const double Angle = double(Spoke) * (UE_DOUBLE_PI * .25);
                const FVector Radial(FMath::Cos(Angle), 0, FMath::Sin(Angle));
                Bar(Model, M::Wood, Wheel + Radial * 9.0, Wheel + Radial * 48.0, 5, P::Block, F::WheelSpoke);
            }
        }
    };

    AddAxle(0.0);
    if (bCaisson)
    {
        // The leading axle carries the drawbar. The iron-bound wooden chest sits over the rear axle.
        AddAxle(-135.0);
        Part(Model, P::BeveledBlock, M::Wood, {-80, 0, 54}, {169, 74, 15});
        Part(Model, P::BeveledBlock, M::Paint, {-111, 0, 85}, {128, 96, 48});
        Part(Model, P::BeveledBlock, M::Wood, {-111, 0, 112}, {135, 104, 12});
        for (const double X : {-157.0, -113.0, -66.0})
        {
            Part(Model, P::Block, M::Iron, {X, 0, 119}, {7, 99, 3});
            for (const double Side : {-1.0, 1.0})
                Part(Model, P::Block, M::Iron, {X, Side * 49, 86}, {7, 4, 46});
        }
        Part(Model, P::Block, M::Bronze, {-177, 0, 99}, {4, 17, 11});
    }
    else
    {
        // A low tool chest leaves the single axle, cross-tree and towing eye visible.
        Part(Model, P::BeveledBlock, M::Paint, {-7, 0, 61}, {73, 90, 16});
        Part(Model, P::BeveledBlock, M::Wood, {2, 0, 79}, {39, 76, 24});
        Part(Model, P::Block, M::Iron, {2, 0, 92}, {43, 80, 4});
        Bar(Model, M::Wood, {-74, 0, 51}, {-8, 0, 60}, 13, P::BeveledBlock);
        Bar(Model, M::Iron, {-78, 0, 48}, {-78, 0, 55}, 21, P::Ring);
    }

    Bar(Model, M::Wood, {11, 0, 56}, {169, 0, 105}, 10, P::BeveledBlock);
    Bar(Model, M::Wood, {149, -57, 100}, {149, 57, 100}, 8, P::BeveledBlock);
    // The miniature uses a single pair in each lane to retain the artillery team silhouette.
    for (const double Side : {-1.0, 1.0})
    {
        const int32 FirstPart = Model.Parts.Num();
        const double Y = Side * 39.0;
        Horse(Model, {TrainHorseCenterCm, Y, 0}, Side < 0 ? M::Leather : M::Hide, Side * 5);
        for (const double Trace : {-1.0, 1.0})
            Bar(Model, M::Dark, {125, Y + Trace * 13, 96}, {199, Y + Trace * 20, 118}, 4, P::BeveledBlock);
        MarkLivingParts(Model, FirstPart);
    }
    return Model;
}

FRegimentAncientFigure RegimentFieldGun::BuildLightGun(bool bLimbered)
{
    auto Gun = FieldGun(true, bLimbered);
    if (!bLimbered)
        return Gun;

    auto Team = BuildTrainVehicle(ETrainVehicle::Limber);
    // The reversed gun trail rises to the limber's towing eye. Both axles still sit at road level.
    const FTransform TowPose = CarriagePose(1.);
    for (auto& Piece : Gun.Parts)
    {
        Piece.Transform *= TowPose;
        Team.Bounds += FBox(FVector(-.5), FVector(.5)).TransformBy(Piece.Transform);
        Team.Parts.Add(MoveTemp(Piece));
    }
    return Team;
}

FRegimentAncientFigure RegimentFieldGun::BuildLightGunCarriage()
{
    auto Model = FieldGun(true, true);
    Model.bSimplified = true;
    return Model;
}

FRegimentAncientFigure RegimentFieldGun::BuildLightGunCrew()
{
    FRegimentAncientFigure Model;
    Model.bSimplified = true;
    FieldGunStationCrew(Model);
    return Model;
}

FRegimentAncientFigure RegimentFieldGun::BuildWreckPart(EWreckPart Piece)
{
    FRegimentAncientFigure Model;
    Model.bSimplified = true;
    switch (Piece)
    {
    case EWreckPart::LeftWheel:
    case EWreckPart::RightWheel:
        FieldGunWheel(Model, FVector::ZeroVector, Piece == EWreckPart::LeftWheel ? -1. : 1., 65.);
        break;
    case EWreckPart::Barrel:
        FieldGunBarrel(Model, false, -89.0);
        break;
    case EWreckPart::Carriage:
        Bar(Model, M::Iron, {12, -61, 55}, {12, 63, 59}, 17, P::Disc);
        Bar(Model, M::Wood, {57, -32, 79}, {-66, -27, 18}, 23, P::BeveledBlock);
        Bar(Model, M::Wood, {52, 33, 81}, {-47, 34, 43}, 24, P::BeveledBlock);
        Bar(Model, M::Wood, {-61, 46, 34}, {-168, 68, 9}, 21, P::BeveledBlock);
        Bar(Model, M::Wood, {-85, -46, 11}, {-176, -32, 9}, 19, P::BeveledBlock);
        Bar(Model, M::Iron, {-36, -32, 51}, {-38, 34, 48}, 12, P::Disc);
        Part(Model, P::BeveledBlock, M::Iron, {-175, -32, 9}, {28, 33, 15}, FRotator(6, -11, 0));
        Part(Model, P::Block, M::Wood, {-89, 21, 8}, {42, 18, 11}, FRotator(9, 37, 2));
        break;
    default:
        break;
    }
    return Model;
}

ERegimentAncientShield RegimentAncientShieldStyle(FStringView Faction)
{
    if (Faction == TEXT("rome"))
        return ERegimentAncientShield::Scutum;
    if (Faction == TEXT("persia"))
        return ERegimentAncientShield::Wicker;
    if (Faction == TEXT("gauls"))
        return ERegimentAncientShield::Oval;
    if (Faction == TEXT("carthage"))
        return ERegimentAncientShield::Carthaginian;
    return ERegimentAncientShield::Aspis;
}

double RegimentAncientPikeLength(FStringView Faction)
{
    return Faction == TEXT("macedon") || Faction == TEXT("diadochi") ? 383.0 : 242.0;
}

ERegimentAncientShield RegimentPaintedShieldStyle(ERegimentAncientShield Shield, FStringView Faction, uint64 Id)
{
    using H = ERegimentAncientShield;
    if (Shield != H::Aspis)
        return Shield;
    const uint32 Variant = (RegimentFigureHash(Id) >> 12) & 3;
    if (Faction == TEXT("sparta"))
        return Variant == 0 ? H::Aspis : H::AspisLambda;
    constexpr H Designs[] = {H::Aspis, H::AspisLambda, H::AspisRosette, H::AspisSun};
    return Designs[Variant];
}

double RegimentAncientSpearLength(double BaseLength, uint64 Id)
{
    const int32 Variation = int32((RegimentFigureHash(Id) >> 20) % 5) - 2;
    const double Step = BaseLength >= 400.0 ? .02 : .04;
    return BaseLength * (1.0 + Step * Variation);
}

FRegimentAncientFigure BuildRegimentAncientShield(ERegimentAncientShield Shield, bool bOfficerGrip)
{
    FRegimentAncientFigure Model;
    const FRotator Facing(90, 0, 0);
    switch (Shield)
    {
    case ERegimentAncientShield::Scutum:
        for (double Y : {-17.0, 0.0, 17.0})
        {
            const double X = Y == 0 ? 5 : 1;
            const FRotator Arc(0, Y * .9, 0);
            Part(Model, P::BeveledBlock, M::Paint, {X, Y, 0}, {9, 21, 78}, Arc);
            for (double Z : {-38.0, 38.0})
                Part(Model, P::Block, M::Bronze, {X + 1, Y, Z}, {10, 21, 5}, Arc);
        }
        Part(Model, P::Ellipsoid, M::Bronze, {10, 0, 0}, {15, 19, 19});
        break;
    case ERegimentAncientShield::Wicker:
        Part(Model, P::BeveledBlock, M::Wicker, {0, 0, -10}, {10, 61, 104});
        Part(Model, P::BeveledBlock, M::Paint, {6, 0, 19}, {5, 62, 20});
        for (double Y : {-24.0, -12.0, 0.0, 12.0, 24.0})
            Part(Model, P::Block, M::Wood, {6, Y, -11}, {4, 3, 94});
        for (double Z : {-57.0, -37.0, -12.0, 40.0})
            Part(Model, P::Block, M::Leather, {8, 0, Z}, {4, 60, 7});
        break;
    case ERegimentAncientShield::Oval:
        Part(Model, P::Disc, M::Bronze, {0, 0, 0}, {85, 51, 8}, Facing);
        Part(Model, P::Ellipsoid, M::Paint, {4, 0, 0}, {78, 46, 13}, Facing);
        Part(Model, P::BeveledBlock, M::Wood, {10, 0, 0}, {9, 7, 70});
        Part(Model, P::Ellipsoid, M::Iron, {13, 0, 0}, {11, 15, 20});
        break;
    case ERegimentAncientShield::CavalryOval:
        Part(Model, P::Disc, M::Bronze, {0, 0, 0}, {68, 42, 7}, Facing);
        Part(Model, P::Ellipsoid, M::Paint, {5, 0, 0}, {63, 37, 12}, Facing);
        Part(Model, P::Ellipsoid, M::Iron, {12, 0, 0}, {11, 14, 18});
        for (double Z : {-14.0, 14.0})
            Part(Model, P::BeveledBlock, M::Bronze, {10, 0, Z}, {6, 24, 3});
        break;
    case ERegimentAncientShield::Macedonian:
        Part(Model, P::Disc, M::Bronze, {0, 0, 0}, {47, 47, 8}, Facing);
        Part(Model, P::Disc, M::Paint, {5, 0, 0}, {37, 37, 7}, Facing);
        Part(Model, P::Ellipsoid, M::Bronze, {11, 0, 0}, {10, 15, 15});
        break;
    case ERegimentAncientShield::Carthaginian:
        Part(Model, P::Disc, M::Leather, {0, 0, 0}, {58, 58, 9}, Facing);
        Part(Model, P::Disc, M::Paint, {5, 0, 0}, {53, 53, 9}, Facing);
        Part(Model, P::Ellipsoid, M::Bronze, {11, 0, 0}, {9, 13, 13});
        for (double Y : {-13.0, 13.0})
        {
            Bar(Model, M::Bronze, {11, Y, 9}, {11, Y * .6, -9}, 4);
            Part(Model, P::Ellipsoid, M::Bronze, {11, Y, 12}, {5, 7, 7});
        }
        break;
    case ERegimentAncientShield::Egyptian:
        Part(Model, P::BeveledBlock, M::Paint, {0, 0, -9}, {8, 44, 64});
        Part(Model, P::Disc, M::Paint, {0, 0, 20}, {34, 44, 8}, Facing);
        for (double Y : {-19., 19.})
            Bar(Model, M::Leather, {5, Y, -39}, {5, Y, 20}, 5);
        Part(Model, P::Disc, M::Bronze, {7, 0, 6}, {16, 16, 8}, Facing);
        break;
    case ERegimentAncientShield::RoundMedieval:
        Part(Model, P::Disc, M::Wood, {0, 0, 0}, {62, 62, 10}, Facing);
        Part(Model, P::Disc, M::Paint, {4, 0, 0}, {55, 55, 8}, Facing);
        Part(Model, P::Ellipsoid, M::Iron, {11, 0, 0}, {13, 18, 18});
        break;
    case ERegimentAncientShield::Kite:
        Part(Model, P::Taper, M::Wood, {0, 0, -9}, {10, 54, 65}, FRotator(0, 0, 180));
        Part(Model, P::Disc, M::Wood, {0, 0, 24}, {26, 55, 10}, Facing);
        Part(Model, P::Taper, M::Paint, {5, 0, -8}, {5, 47, 58}, FRotator(0, 0, 180));
        Part(Model, P::Disc, M::Paint, {5, 0, 22}, {23, 47, 4}, Facing);
        Part(Model, P::Ellipsoid, M::Iron, {10, 0, 13}, {9, 13, 13});
        break;
    case ERegimentAncientShield::ElvenLeaf:
    {
        const FVector Center(0, 0, -6);
        const FVector Size(13, 51, 112);
        Part(Model, P::ElfLeafShield, M::ElfGold, Center, Size);
        Model.bGenerateSimplifiedLod = true;
        const auto Surface = [&](double Height, double Span)
        {
            return Center + ElfLeafFace(Height, Span, true) * Size + FVector(.16, 0, 0);
        };
        const auto Stroke = [&](M Material, FVector Start, FVector End, double Width)
        {
            const FVector Overlap = (End - Start).GetSafeNormal() * .12;
            Bar(Model, Material, Start - Overlap, End + Overlap, Width,
                P::Block, F::ElvenFineDetail);
        };
        const auto Spine = [](double Height)
        {
            return .09 * FMath::Sin(2.0 * PI * (Height - .22)) * FMath::Sin(PI * Height);
        };
        constexpr int32 SpineSteps = 10;
        FVector Previous = Surface(.085, Spine(.085));
        for (int32 Segment = 1; Segment <= SpineSteps; ++Segment)
        {
            const double T = double(Segment) / SpineSteps;
            const double Height = FMath::Lerp(.085, .944, T);
            const FVector Point = Surface(Height, Spine(Height));
            Stroke(M::Chestnut, Previous, Point, FMath::Lerp(.70, .31, T));
            Previous = Point;
        }
        for (const double Side : {-1., 1.})
        {
            constexpr int32 TendrilSteps = 5;
            for (int32 Branch = 0; Branch < 6; ++Branch)
            {
                const double Root = .146 + .094 * Branch + Side * .009;
                const double Rise = .212 + .013 * Branch;
                Previous = Surface(Root, Spine(Root));
                for (int32 Segment = 1; Segment <= TendrilSteps; ++Segment)
                {
                    const double T = double(Segment) / TendrilSteps;
                    const double U = 1.0 - T;
                    const double Height = Root + Rise * T * (2.0 - T);
                    // The vein leaves the stem nearly upright, sweeps outward and curls at the tip.
                    const double Curl = 3.0 * U * T * (.11 * U + 1.02 * T) + .78 * T * T * T;
                    const FVector Point = Surface(Height, Spine(Height) * U + Side * Curl);
                    Stroke(M::Chestnut, Previous, Point, FMath::Lerp(.60, .27, T));
                    Previous = Point;
                }
            }
            // Follow the shell's curved edge and separate the raised gold lip with an inset incision.
            constexpr double RimHeights[] = {.015, .06, .13, .22, .32, .43, .52, .60, .70, .80, .89, .95, .984};
            constexpr int32 RimSteps = UE_ARRAY_COUNT(RimHeights) - 1;
            FVector RimPoint = Surface(RimHeights[0], 0);
            FVector InsetPoint = Surface(.032, 0);
            for (int32 Segment = 1; Segment <= RimSteps; ++Segment)
            {
                const double Height = RimHeights[Segment];
                const bool bTip = Segment == RimSteps;
                const FVector Outer = Surface(Height, bTip ? 0. : Side * .974);
                const FVector Inner = Surface(bTip ? .968 : Height, bTip ? 0. : Side * .893);
                Stroke(M::ElfGold, RimPoint, Outer, .79);
                Stroke(M::Chestnut, InsetPoint, Inner, .43);
                RimPoint = Outer;
                InsetPoint = Inner;
            }
        }
        break;
    }
    case ERegimentAncientShield::Pavise:
        Part(Model, P::BeveledBlock, M::Wood, {0, 0, -4}, {11, 54, 89});
        Part(Model, P::BeveledBlock, M::Paint, {5, 0, -4}, {8, 48, 83});
        Part(Model, P::BeveledBlock, M::Leather, {10, 0, -2}, {6, 9, 77});
        Part(Model, P::BeveledBlock, M::Linen, {10, 0, 19}, {4, 34, 7});
        break;
    case ERegimentAncientShield::Aspis:
    case ERegimentAncientShield::AspisLambda:
    case ERegimentAncientShield::AspisRosette:
    case ERegimentAncientShield::AspisSun:
    {
        using H = ERegimentAncientShield;
        Part(Model, P::Disc, M::Bronze, {0, 0, 0}, {67, 67, 9}, Facing);
        Part(Model, P::Disc, M::Paint, {4, 0, 0}, {59, 59, 8}, Facing);
        if (Shield == H::Aspis)
            Part(Model, P::Ellipsoid, M::Bronze, {9, 0, 0}, {10, 14, 14});
        else if (Shield == H::AspisLambda)
        {
            Bar(Model, M::Linen, {10, -15, -16}, {10, 0, 18}, 6);
            Bar(Model, M::Linen, {10, 0, 18}, {10, 15, -16}, 6);
        }
        else if (Shield == H::AspisRosette)
        {
            Part(Model, P::Disc, M::Dark, {7, 0, 0}, {44, 44, 5}, Facing);
            for (int32 Petal = 0; Petal < 6; ++Petal)
            {
                const double Angle = Petal * PI / 3.0;
                const FVector Axis(0, FMath::Cos(Angle), FMath::Sin(Angle));
                Bar(Model, M::Linen, FVector(11, 0, 0) + Axis * 5, FVector(11, 0, 0) + Axis * 16, 6, P::Disc);
            }
            Part(Model, P::Disc, M::Ochre, {12, 0, 0}, {10, 10, 4}, Facing);
        }
        else
        {
            Part(Model, P::Disc, M::Ochre, {7, 0, 0}, {43, 43, 5}, Facing);
            for (int32 Ray = 0; Ray < 8; ++Ray)
            {
                const double Angle = Ray * PI / 4.0;
                const FVector Axis(0, FMath::Cos(Angle), FMath::Sin(Angle));
                Bar(Model, M::Dark, FVector(11, 0, 0) + Axis * 9, FVector(11, 0, 0) + Axis * 18, 3.5);
            }
            Part(Model, P::Disc, M::Dark, {12, 0, 0}, {12, 12, 4}, Facing);
        }
        break;
    }
    }
    if (bOfficerGrip || Shield == ERegimentAncientShield::RoundMedieval)
    {
        const FVector Side(0, 9, 0);
        Bar(Model, M::Leather, RegimentShieldGrip - Side, RegimentShieldGrip + Side, 4, P::Disc);
        for (const double Sign : {-1., 1.})
            Bar(Model, M::Bronze, RegimentShieldGrip + Side * Sign, FVector(2, 0, 0) + Side * Sign, 3.5);
    }
    return Model;
}

namespace
{
using FantasyFigure = ERegimentHistoricalFigure;
constexpr double TrollSkullCenterZ = 145.0;
constexpr double TrollSkullHeight = 31.0;
enum class FFantasyRole : uint8
{
    Sword, Spear, Halberd, VeteranSword, VeteranHalberd, Bow, Rider, Leader, Count,
    Crossbow, VeteranSpear, Zombie, PlagueZombie, VeteranBow, Troll,
    HeavySwordRider, VeteranSwordRider, VeteranLanceRider, LightSwordRider, LightLanceRider,
    BowRider, CrossbowRider
};

struct FFantasyVariant
{
    const TCHAR* Key;
    FantasyFigure Style;
    FantasyFigure Army;
    FFantasyRole Role;
};

constexpr FFantasyVariant FantasyVariants[] = {
    {TEXT("human_crossbows"), FantasyFigure::CrownCrossbow, FantasyFigure::CrownSword, FFantasyRole::Crossbow},
    {TEXT("human_heavy_swords"), FantasyFigure::CrownHeavySwordRider, FantasyFigure::CrownSword, FFantasyRole::HeavySwordRider},
    {TEXT("human_veteran_heavy_swords"), FantasyFigure::CrownVeteranSwordRider, FantasyFigure::CrownSword, FFantasyRole::VeteranSwordRider},
    {TEXT("human_veteran_heavy_lances"), FantasyFigure::CrownVeteranLanceRider, FantasyFigure::CrownSword, FFantasyRole::VeteranLanceRider},
    {TEXT("human_light_swords"), FantasyFigure::CrownLightSwordRider, FantasyFigure::CrownSword, FFantasyRole::LightSwordRider},
    {TEXT("human_light_lances"), FantasyFigure::CrownLightLanceRider, FantasyFigure::CrownSword, FFantasyRole::LightLanceRider},
    {TEXT("human_mounted_archers"), FantasyFigure::CrownBowRider, FantasyFigure::CrownSword, FFantasyRole::BowRider},
    {TEXT("human_mounted_crossbows"), FantasyFigure::CrownCrossbowRider, FantasyFigure::CrownSword, FFantasyRole::CrossbowRider},
    {TEXT("undead_veteran_spears"), FantasyFigure::GraveVeteranSpear, FantasyFigure::GraveSword, FFantasyRole::VeteranSpear},
    {TEXT("undead_zombies"), FantasyFigure::GraveZombie, FantasyFigure::GraveSword, FFantasyRole::Zombie},
    {TEXT("undead_plague_zombies"), FantasyFigure::GravePlagueZombie, FantasyFigure::GraveSword, FFantasyRole::PlagueZombie},
    {TEXT("undead_veteran_cavalry"), FantasyFigure::GraveVeteranRider, FantasyFigure::GraveSword, FFantasyRole::VeteranSwordRider},
    {TEXT("undead_mounted_archers"), FantasyFigure::GraveBowRider, FantasyFigure::GraveSword, FFantasyRole::BowRider},
    {TEXT("orc_veteran_archers"), FantasyFigure::OrcVeteranBow, FantasyFigure::OrcSword, FFantasyRole::VeteranBow},
    {TEXT("orc_trolls"), FantasyFigure::OrcTroll, FantasyFigure::OrcSword, FFantasyRole::Troll},
    {TEXT("orc_veteran_cavalry"), FantasyFigure::OrcVeteranRider, FantasyFigure::OrcSword, FFantasyRole::VeteranSwordRider},
    {TEXT("elf_veteran_archers"), FantasyFigure::ElfVeteranBow, FantasyFigure::ElfSword, FFantasyRole::VeteranBow},
    {TEXT("elf_mounted_archers"), FantasyFigure::ElfBowRider, FantasyFigure::ElfSword, FFantasyRole::BowRider},
    {TEXT("orc_wolf_shaman"), FantasyFigure::OrcWolfShaman, FantasyFigure::OrcSword, FFantasyRole::Leader},
    {TEXT("orc_tiger_shaman"), FantasyFigure::OrcTigerShaman, FantasyFigure::OrcSword, FFantasyRole::Leader},
    {TEXT("orc_aurochs_shaman"), FantasyFigure::OrcAurochsShaman, FantasyFigure::OrcSword, FFantasyRole::Leader},
    {TEXT("undead_mage_uncloaked"), FantasyFigure::GraveMageUncloaked, FantasyFigure::GraveSword, FFantasyRole::Leader},
    {TEXT("undead_zombie_crawler"), FantasyFigure::GraveZombieCrawler, FantasyFigure::GraveSword, FFantasyRole::Zombie},
    {TEXT("undead_zombie_dagger"), FantasyFigure::GraveZombieDagger, FantasyFigure::GraveSword, FFantasyRole::Zombie},
    {TEXT("undead_zombie_flail"), FantasyFigure::GraveZombieFlail, FantasyFigure::GraveSword, FFantasyRole::Zombie},
    {TEXT("undead_zombie_board"), FantasyFigure::GraveZombieBoard, FantasyFigure::GraveSword, FFantasyRole::Zombie},
    {TEXT("undead_plague_zombie_crawler"), FantasyFigure::GravePlagueZombieCrawler, FantasyFigure::GraveSword, FFantasyRole::PlagueZombie},
    {TEXT("undead_plague_zombie_dagger"), FantasyFigure::GravePlagueZombieDagger, FantasyFigure::GraveSword, FFantasyRole::PlagueZombie},
    {TEXT("undead_plague_zombie_flail"), FantasyFigure::GravePlagueZombieFlail, FantasyFigure::GraveSword, FFantasyRole::PlagueZombie},
    {TEXT("undead_plague_zombie_board"), FantasyFigure::GravePlagueZombieBoard, FantasyFigure::GraveSword, FFantasyRole::PlagueZombie},
    {TEXT("human_nature_mage"), FantasyFigure::CrownNatureMage, FantasyFigure::CrownSword, FFantasyRole::Leader},
    {TEXT("human_air_mage"), FantasyFigure::CrownAirMage, FantasyFigure::CrownSword, FFantasyRole::Leader},
    {TEXT("human_water_mage"), FantasyFigure::CrownWaterMage, FantasyFigure::CrownSword, FFantasyRole::Leader},
    {TEXT("human_illusion_mage"), FantasyFigure::CrownIllusionMage, FantasyFigure::CrownSword, FFantasyRole::Leader},
    {TEXT("human_thunder_mage"), FantasyFigure::CrownThunderMage, FantasyFigure::CrownSword, FFantasyRole::Leader},
    {TEXT("human_absolute_mage"), FantasyFigure::CrownAbsoluteMage, FantasyFigure::CrownSword, FFantasyRole::Leader},
    {TEXT("elf_time_sorceress"), FantasyFigure::ElfSorceress, FantasyFigure::ElfSword, FFantasyRole::Leader},
    {TEXT("berserker_dual_swords"), FantasyFigure::BerserkerDualSwords, FantasyFigure::CrownSword, FFantasyRole::Sword},
    {TEXT("berserker_sword_shield"), FantasyFigure::BerserkerSwordShield, FantasyFigure::CrownSword, FFantasyRole::Sword},
    {TEXT("berserker_dual_axes"), FantasyFigure::BerserkerDualAxes, FantasyFigure::CrownSword, FFantasyRole::Sword},
    {TEXT("berserker_axe_shield"), FantasyFigure::BerserkerAxeShield, FantasyFigure::CrownSword, FFantasyRole::Sword},
    {TEXT("berserker_greatsword"), FantasyFigure::BerserkerGreatsword, FantasyFigure::CrownSword, FFantasyRole::Sword},
    {TEXT("royal_artillery_crew"), FantasyFigure::RoyalArtilleryCrew, FantasyFigure::CrownSword, FFantasyRole::Sword},
    {TEXT("grave_artillery_crew"), FantasyFigure::GraveArtilleryCrew, FantasyFigure::GraveSword, FFantasyRole::Sword},
    {TEXT("orc_artillery_crew"), FantasyFigure::OrcArtilleryCrew, FantasyFigure::OrcSword, FFantasyRole::Sword},
    {TEXT("elf_artillery_crew"), FantasyFigure::ElfArtilleryCrew, FantasyFigure::ElfSword, FFantasyRole::Sword},
    {TEXT("undead_mounted_necromancer"), FantasyFigure::GraveMountedNecromancer, FantasyFigure::GraveSword, FFantasyRole::Rider},
    {nullptr, FantasyFigure::ElfSwordMail, FantasyFigure::ElfSword, FFantasyRole::Sword},
    {TEXT("bansrot_sword"), FantasyFigure::BansrotSword, FantasyFigure::BansrotSword, FFantasyRole::Sword},
    {TEXT("bansrot_chain"), FantasyFigure::BansrotChain, FantasyFigure::BansrotSword, FFantasyRole::Sword},
    {TEXT("bansrot_flail"), FantasyFigure::BansrotFlail, FantasyFigure::BansrotSword, FFantasyRole::Sword},
    {nullptr, FantasyFigure::BansrotMarshal, FantasyFigure::BansrotSword, FFantasyRole::Troll}
};

constexpr int32 FirstFantasyVariant = int32(FantasyFigure::CrownCrossbow);
static_assert(UE_ARRAY_COUNT(FantasyVariants) == int32(FantasyFigure::BansrotMarshal) + 1 - FirstFantasyVariant);

bool IsFantasyFigure(FantasyFigure Style)
{
    return Style >= FantasyFigure::CrownSword && Style <= FantasyFigure::BansrotMarshal;
}

bool IsMercenaryOrCrew(FantasyFigure Style)
{
    return Style >= FantasyFigure::BerserkerDualSwords && Style <= FantasyFigure::ElfArtilleryCrew;
}

FFantasyRole FantasyRole(FantasyFigure Style)
{
    const int32 Index = int32(Style) - int32(FantasyFigure::CrownSword);
    if (int32(Style) >= FirstFantasyVariant)
        return FantasyVariants[int32(Style) - FirstFantasyVariant].Role;
    return FFantasyRole(Index % int32(FFantasyRole::Count));
}

FantasyFigure FantasyFigureArmy(FantasyFigure Style)
{
    if (int32(Style) >= FirstFantasyVariant)
        return FantasyVariants[int32(Style) - FirstFantasyVariant].Army;
    const int32 Index = int32(Style) - int32(FantasyFigure::CrownSword);
    return FantasyFigure(int32(Style) - Index % int32(FFantasyRole::Count));
}

bool IsFantasyMountedRole(FFantasyRole Role)
{
    return Role == FFantasyRole::Rider || Role >= FFantasyRole::HeavySwordRider;
}

bool IsFantasyBowRole(FFantasyRole Role)
{
    return Role == FFantasyRole::Bow || Role == FFantasyRole::VeteranBow || Role == FFantasyRole::BowRider;
}

bool IsFantasyVeteranRole(FFantasyRole Role)
{
    return Role == FFantasyRole::VeteranSword || Role == FFantasyRole::VeteranHalberd ||
        Role == FFantasyRole::VeteranSpear || Role == FFantasyRole::VeteranBow ||
        Role == FFantasyRole::VeteranSwordRider || Role == FFantasyRole::VeteranLanceRider;
}

FantasyFigure FantasyArmy(FStringView Faction)
{
    if (Faction == TEXT("humans")) return FantasyFigure::CrownSword;
    if (Faction == TEXT("undead")) return FantasyFigure::GraveSword;
    if (Faction == TEXT("orcs")) return FantasyFigure::OrcSword;
    if (Faction == TEXT("elves")) return FantasyFigure::ElfSword;
    if (Faction == TEXT("bansrot")) return FantasyFigure::BansrotSword;
    return FantasyFigure::None;
}

FantasyFigure FantasyStyle(FantasyFigure Army, FFantasyRole Role)
{
    if (Army == FantasyFigure::BansrotSword)
        return Role == FFantasyRole::Rider ? FantasyFigure::None : Army;
    return Army == FantasyFigure::None ? Army : FantasyFigure(uint8(Army) + uint8(Role));
}

FantasyFigure FantasyProfile(FStringView Profile)
{
    for (const auto& Variant : FantasyVariants)
        if (Variant.Key && Profile == Variant.Key)
            return Variant.Style;
    const auto Army = Profile.StartsWith(TEXT("human_")) ? FantasyFigure::CrownSword :
        Profile.StartsWith(TEXT("undead_")) ? FantasyFigure::GraveSword :
        Profile.StartsWith(TEXT("orc_")) ? FantasyFigure::OrcSword :
        Profile.StartsWith(TEXT("elf_")) ? FantasyFigure::ElfSword : FantasyFigure::None;
    if (Profile.EndsWith(TEXT("_veteran_halberds"))) return FantasyStyle(Army, FFantasyRole::VeteranHalberd);
    if (Profile.EndsWith(TEXT("_veteran_swords"))) return FantasyStyle(Army, FFantasyRole::VeteranSword);
    if (Profile.EndsWith(TEXT("_halberds"))) return FantasyStyle(Army, FFantasyRole::Halberd);
    if (Profile.EndsWith(TEXT("_spears"))) return FantasyStyle(Army, FFantasyRole::Spear);
    if (Profile.EndsWith(TEXT("_archers"))) return FantasyStyle(Army, FFantasyRole::Bow);
    if (Profile.EndsWith(TEXT("_cavalry"))) return FantasyStyle(Army, FFantasyRole::Rider);
    if (Profile.EndsWith(TEXT("_swords"))) return Army;
    return FantasyFigure::None;
}
}

FVector RegimentBansrotProxyGrip(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    if (Style == S::BansrotMarshal)
        return FVector(26, 44, 99);
    if (Style == S::BansrotFlail)
        return FVector(30, 43, 102);
    return FVector(22, 38, Style == S::BansrotChain ? 84. : 90.);
}

ERegimentHistoricalFigure RegimentFantasyMageStyle(FStringView Faction, battle::MagicSchool School)
{
    if (Faction == TEXT("elves") && School == battle::MagicSchool::Time)
        return FantasyFigure::ElfSorceress;
    if (Faction == TEXT("humans"))
    {
        switch (School)
        {
        case battle::MagicSchool::Nature: return FantasyFigure::CrownNatureMage;
        case battle::MagicSchool::Air: return FantasyFigure::CrownAirMage;
        case battle::MagicSchool::Water: return FantasyFigure::CrownWaterMage;
        case battle::MagicSchool::Illusion: return FantasyFigure::CrownIllusionMage;
        case battle::MagicSchool::Thunder: return FantasyFigure::CrownThunderMage;
        case battle::MagicSchool::Absolute: return FantasyFigure::CrownAbsoluteMage;
        default: return FantasyFigure::CrownMage;
        }
    }
    if (Faction == TEXT("orcs"))
    {
        switch (School)
        {
        case battle::MagicSchool::Wolf: return FantasyFigure::OrcWolfShaman;
        case battle::MagicSchool::Tiger: return FantasyFigure::OrcTigerShaman;
        case battle::MagicSchool::Aurochs: return FantasyFigure::OrcAurochsShaman;
        default: return FantasyFigure::None;
        }
    }
    const auto Army = FantasyArmy(Faction);
    return Army == FantasyFigure::CrownSword || Army == FantasyFigure::GraveSword
        ? FantasyStyle(Army, FFantasyRole::Leader) : FantasyFigure::None;
}

bool RegimentRoyalMageFigure(ERegimentHistoricalFigure Style)
{
    return Style == FantasyFigure::CrownMage ||
        (Style >= FantasyFigure::CrownNatureMage && Style <= FantasyFigure::CrownAbsoluteMage);
}

bool RegimentFantasyMageFigure(ERegimentHistoricalFigure Style)
{
    return RegimentRoyalMageFigure(Style) || Style == FantasyFigure::ElfSorceress || Style == FantasyFigure::GraveMage ||
        Style == FantasyFigure::GraveMageUncloaked || Style == FantasyFigure::GraveMountedNecromancer ||
        (Style >= FantasyFigure::OrcWolfShaman && Style <= FantasyFigure::OrcAurochsShaman);
}

ERegimentHistoricalFigure RegimentGraveMageStyle(uint64 UnitId)
{
    return RegimentFigureHash(UnitId ^ 0x4fe289cab106b763ull) % 2 == 0
        ? FantasyFigure::GraveMageUncloaked : FantasyFigure::GraveMage;
}

ERegimentHistoricalFigure RegimentZombieStyle(ERegimentHistoricalFigure BaseStyle, uint64 UnitId)
{
    using S = ERegimentHistoricalFigure;
    const uint64 Look = RegimentFigureHash(UnitId ^ 0x79a3d8b21061ce45ull) % 16;
    const bool bPlague = BaseStyle == S::GravePlagueZombie;
    if (BaseStyle != S::GraveZombie && !bPlague)
        return BaseStyle;
    switch (Look)
    {
    case 0:
    case 1: return bPlague ? S::GravePlagueZombieCrawler : S::GraveZombieCrawler;
    case 2: return bPlague ? S::GravePlagueZombieDagger : S::GraveZombieDagger;
    case 3: return bPlague ? S::GravePlagueZombieFlail : S::GraveZombieFlail;
    case 4: return bPlague ? S::GravePlagueZombieBoard : S::GraveZombieBoard;
    default: return BaseStyle;
    }
}

ERegimentHistoricalFigure RegimentHistoricalProfile(FStringView Profile)
{
    using S = ERegimentHistoricalFigure;
    static constexpr struct { const TCHAR* Id; S Style; } Profiles[] = {
        {TEXT("legionaries"), S::Legionary}, {TEXT("auxilia"), S::Auxiliary},
        {TEXT("sarissa_phalanx"), S::Sarissa}, {TEXT("hoplites"), S::Hoplite},
        {TEXT("persian_sparabara"), S::Sparabara}, {TEXT("loose_bow"), S::LooseBow},
        {TEXT("loose_sling"), S::LooseSling}, {TEXT("loose_javelin"), S::LooseJavelin},
        {TEXT("fusiliers"), S::Fusilier}, {TEXT("grenadiers"), S::Grenadier},
        {TEXT("chasseurs"), S::Chasseur}, {TEXT("old_guard"), S::OldGuard}, {TEXT("young_guard"), S::YoungGuard},
        {TEXT("russian_line"), S::RussianLine}, {TEXT("russian_grenadiers"), S::RussianGrenadier},
        {TEXT("russian_jaegers"), S::RussianJaeger},
        {TEXT("british_line"), S::BritishLine}, {TEXT("british_grenadiers"), S::BritishGrenadier},
        {TEXT("british_light"), S::BritishLight}, {TEXT("highlanders"), S::Highlander},
    };
    for (const auto& Entry : Profiles)
        if (Profile == Entry.Id)
            return Entry.Style;
    return FantasyProfile(Profile);
}

ERegimentHistoricalFigure RegimentHistoricalStyle(ERegimentHistoricalFigure Profile, FStringView Faction,
    const battle::UnitSpec& Unit, FStringView Era)
{
    using S = ERegimentHistoricalFigure;
    using T = battle::UnitTroop;
    using W = battle::RangedWeapon;
    const bool bMounted = Unit.troop == T::Mounted;
    const bool bHeavy = Unit.cavalry == battle::CavalryClass::Heavy;
    const bool bAncient = Era == TEXT("ancient");
    const bool bNapoleonic = Era == TEXT("napoleonic");
    if (Era == TEXT("magical_medieval"))
    {
        switch (Unit.bansrot)
        {
        case battle::BansrotProfile::Sword: return S::BansrotSword;
        case battle::BansrotProfile::Chain: return S::BansrotChain;
        case battle::BansrotProfile::Flail: return S::BansrotFlail;
        case battle::BansrotProfile::Marshal: return S::BansrotMarshal;
        default: break;
        }
        // A hired fighter keeps the selected kit in any army.
        if (!bMounted && Profile >= S::BerserkerDualSwords && Profile <= S::BerserkerGreatsword)
            return Profile;
        const auto Army = FantasyArmy(Faction);
        if (Army == S::ElfSword && Unit.troop == T::Infantry && !Unit.archer &&
            (Profile == S::ElfSword || Profile == S::None) && Unit.id &&
            RegimentFigureHash(Unit.id.value ^ 0x843d514c09f8ac3full) % 3 == 0)
            return S::ElfSwordMail;
        if (IsFantasyFigure(Profile) && FantasyFigureArmy(Profile) == Army &&
            IsFantasyMountedRole(FantasyRole(Profile)) == bMounted)
            return Profile;
        if (bMounted) return FantasyStyle(Army, FFantasyRole::Rider);
        if (Army == S::CrownSword && Unit.ranged_weapon == W::Crossbow) return S::CrownCrossbow;
        if (Unit.archer) return FantasyStyle(Army, FFantasyRole::Bow);
        return FantasyStyle(Army, Unit.troop == T::Spearman ? FFantasyRole::Spear : FFantasyRole::Sword);
    }
    if (bAncient && bMounted)
    {
        if (Faction == TEXT("rome")) return S::RomanCavalry;
        if (Faction == TEXT("carthage") && Unit.cavalry == battle::CavalryClass::Light) return S::Numidian;
        if ((Faction == TEXT("macedon") || Faction == TEXT("diadochi")) && bHeavy) return S::Companion;
        if (Faction == TEXT("parthians") || Faction == TEXT("sarmatians") || Faction == TEXT("scythians"))
            return bHeavy ? S::Cataphract : S::SteppeRider;
        return bHeavy ? S::AncientHeavyHorse : S::AncientLightHorse;
    }
    if (bAncient && Unit.archer)
    {
        if (Unit.ranged_weapon == W::Sling) return S::LooseSling;
        if (Unit.ranged_weapon == W::Javelin) return S::LooseJavelin;
        if (Faction == TEXT("persia") && Unit.ranged_weapon == W::Bow) return S::PersianArcher;
        if (Unit.ranged_weapon == W::Bow)
        {
            if (Profile == S::LooseBow) return S::LooseBow;
            if (Faction == TEXT("egypt")) return S::Egyptian;
            if (Faction == TEXT("porus")) return S::Indian;
            if (Faction == TEXT("scythians") || Faction == TEXT("sarmatians")) return S::Steppe;
            if (Faction == TEXT("parthians")) return S::Iranian;
            return S::LooseBow;
        }
    }
    if (!bMounted && Profile != S::None && (bAncient || bNapoleonic))
        return Profile;
    if (bAncient)
    {
        if (Faction == TEXT("rome")) return Unit.troop == T::Spearman ? S::Auxiliary : S::Legionary;
        if (Faction == TEXT("sparta") || Faction == TEXT("greece") || Faction == TEXT("athens") ||
            Faction == TEXT("greeks")) return S::Hoplite;
        if ((Faction == TEXT("macedon") || Faction == TEXT("diadochi")) && Unit.troop == T::Spearman)
            return S::Sarissa;
        if (Faction == TEXT("persia")) return S::Sparabara;
    }
    if (bNapoleonic)
    {
        if (bMounted)
        {
            if (bHeavy) return S::NapoleonicCuirassier;
            if (Faction == TEXT("russia") && Unit.cavalry == battle::CavalryClass::Light) return S::CossackRider;
            return Faction == TEXT("poland") ? S::NapoleonicLancer : S::NapoleonicHussar;
        }
        if (Faction == TEXT("france")) return S::Fusilier;
        if (Faction == TEXT("russia")) return S::RussianLine;
        if (Faction == TEXT("britain")) return S::BritishLine;
        if (Faction == TEXT("poland")) return S::NapoleonicPolish;
        if (Faction == TEXT("austria")) return S::NapoleonicAustrian;
        if (Faction == TEXT("spain") || Faction == TEXT("portugal")) return S::NapoleonicIberian;
        return S::NapoleonicCentral;
    }
    if (bAncient)
    {
        if (Faction == TEXT("egypt")) return S::Egyptian;
        if (Faction == TEXT("porus")) return S::Indian;
        if (Faction == TEXT("carthage")) return S::Punic;
        if (Faction == TEXT("gauls")) return S::Gallic;
        if (Faction == TEXT("scythians") || Faction == TEXT("sarmatians")) return S::Steppe;
        if (Faction == TEXT("parthians")) return S::Iranian;
        if (Faction == TEXT("macedon") || Faction == TEXT("diadochi")) return S::Hellenistic;
    }
    if (Era == TEXT("high_medieval"))
    {
        const bool bSteppe = Faction == TEXT("mongols") || Faction == TEXT("golden_horde");
        const bool bEastern = Faction == TEXT("saracens") || Faction == TEXT("byzantium") || Faction == TEXT("rus");
        if (bMounted && bHeavy && Faction == TEXT("livonian_order")) return S::LivonianKnight;
        if (bMounted) return bSteppe || bEastern ? S::MedievalSteppeHorse : S::MedievalKnight;
        if (bSteppe) return S::SteppeMedieval;
        return bEastern ? S::EasternMail : S::WesternMail;
    }
    if (Era == TEXT("late_medieval"))
    {
        if (Faction == TEXT("ottomans"))
            return bMounted ? S::MedievalSteppeHorse : S::EasternMail;
        if (bMounted) return S::LateKnight;
        if (Faction == TEXT("swiss") && Unit.troop == T::Spearman) return S::SwissPike;
        if (Faction == TEXT("hussites")) return S::PaviseInfantry;
        return Unit.archer ? S::MedievalBowman : S::GothicPlate;
    }
    if (Era == TEXT("renaissance"))
    {
        if (bMounted && bHeavy && Faction == TEXT("commonwealth"))
            return S::WingedHussar;
        if (bMounted && bHeavy && Faction == TEXT("austria")) return S::RenaissanceCuirassier;
        if (bMounted && Faction == TEXT("cossacks")) return S::CossackRider;
        if (bMounted) return S::EarlyModernHorse;
        if (Faction == TEXT("russian_tsardom") || Faction == TEXT("commonwealth") ||
            Faction == TEXT("cossacks") || Faction == TEXT("ottomans"))
            return S::EasternEarlyModern;
        return Unit.archer ? S::PikeAndShotMissile : S::PikeAndShot;
    }
    if (Era == TEXT("great_northern_war"))
    {
        if (bMounted && bHeavy && Faction == TEXT("saxony")) return S::NorthernCuirassier;
        if (bMounted && Faction == TEXT("russia") && Unit.cavalry == battle::CavalryClass::Light) return S::CossackRider;
        return bMounted ? S::NorthernHorse : S::NorthernInfantry;
    }
    return S::None;
}

ERegimentHistoricalFigure RegimentSengokuStyle(const battle::UnitSpec& Unit)
{
    using S = ERegimentHistoricalFigure;
    using T = battle::UnitTroop;
    if (Unit.troop == T::Mounted)
        return S::SengokuCavalry;
    if (Unit.archer)
        return battle::UsesGunpowder(Unit.ranged_weapon) ? S::SengokuArquebusier : S::SengokuArcher;
    return Unit.troop == T::Spearman ? S::SengokuAshigaru : S::SengokuSamurai;
}

ERegimentHistoricalFigure RegimentHistoricalOfficerStyle(FStringView Faction, const battle::UnitSpec& Unit,
    FStringView Era, bool bArmoured)
{
    using S = ERegimentHistoricalFigure;
    if (Era == TEXT("magical_medieval") && Faction == TEXT("elves") && Unit.troop != battle::UnitTroop::Mounted)
        return bArmoured ? S::ElfWarden : S::ElfSword;
    if (Era == TEXT("magical_medieval") && Faction == TEXT("undead") && Unit.troop == battle::UnitTroop::Mounted)
        return S::GraveMountedNecromancer;
    if (Era == TEXT("magical_medieval") && bArmoured && Unit.troop != battle::UnitTroop::Mounted)
    {
        if (Faction == TEXT("orcs")) return S::OrcVeteranSword;
        return FantasyStyle(FantasyArmy(Faction), FFantasyRole::VeteranSword);
    }
    if (Era == TEXT("high_medieval") && Faction == TEXT("livonian_order") &&
        Unit.troop == battle::UnitTroop::Mounted)
        return bArmoured ? S::LivonianKnight : S::LivonianRetainer;
    return RegimentHistoricalStyle(S::None, Faction, Unit, Era);
}

TOptional<ERegimentAncientShield> RegimentHistoricalShield(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    using H = ERegimentAncientShield;
    switch (Style)
    {
    case S::Legionary: return H::Scutum;
    case S::Auxiliary: return H::Oval;
    case S::RomanCavalry: return H::CavalryOval;
    case S::Sarissa: return H::Macedonian;
    case S::Hoplite: return H::Aspis;
    case S::Sparabara: return H::Wicker;
    case S::Egyptian: return H::Egyptian;
    case S::Punic: return H::Carthaginian;
    case S::Gallic: case S::Indian: return H::Oval;
    case S::Hellenistic: return H::Macedonian;
    case S::Steppe: case S::Iranian: case S::SteppeRider: case S::AncientLightHorse:
    case S::AncientHeavyHorse: return H::CavalryOval;
    case S::PaviseInfantry: return H::Pavise;
    case S::ElfSword: case S::ElfSwordMail: case S::ElfVeteranSword: return H::ElvenLeaf;
    default: return {};
    }
}

TOptional<ERegimentAncientShield> RegimentHistoricalShield(ERegimentHistoricalFigure Style,
    ERegimentEraShield FactionShield)
{
    using S = ERegimentHistoricalFigure;
    using H = ERegimentAncientShield;
    if (IsMercenaryOrCrew(Style) || Style == S::GraveMountedNecromancer || RegimentBansrotFigure(Style)) return {};
    if (IsFantasyFigure(Style))
    {
        const auto Role = FantasyRole(Style);
        if (Role == FFantasyRole::Halberd || Role == FFantasyRole::VeteranHalberd || Role == FFantasyRole::Leader ||
            Role == FFantasyRole::Zombie || Role == FFantasyRole::PlagueZombie || Role == FFantasyRole::Troll ||
            IsFantasyBowRole(Role) || Role == FFantasyRole::Crossbow || Role == FFantasyRole::CrossbowRider)
            return {};
        switch (Style)
        {
        case S::GraveSword: case S::GraveVeteranSword:
            return H::Scutum;
        case S::GraveSpear: case S::GraveVeteranSpear:
            return H::RoundMedieval;
        case S::ElfSpear: return {};
        case S::ElfSword: case S::ElfSwordMail: case S::ElfVeteranSword:
            return RegimentHistoricalShield(Style);
        default:
            return FactionShield == ERegimentEraShield::Kite ? H::Kite : H::RoundMedieval;
        }
    }
    switch (Style)
    {
    case S::WesternMail: case S::EasternMail: case S::SteppeMedieval:
    case S::MedievalKnight: case S::LivonianKnight: case S::MedievalSteppeHorse: case S::GothicPlate:
        if (FactionShield == ERegimentEraShield::Kite) return H::Kite;
        if (FactionShield == ERegimentEraShield::Rectangular) return H::Pavise;
        return H::RoundMedieval;
    default:
        return RegimentHistoricalShield(Style);
    }
}

double RegimentHistoricalSpearLength(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    switch (Style)
    {
    case S::Sarissa: return 480.0;
    case S::Companion: return 280.0;
    case S::RomanCavalry: return 225.0;
    case S::Auxiliary: return 220.0;
    case S::Hoplite: return 268.0;
    case S::Sparabara: case S::Egyptian: return 191.0;
    case S::Indian: case S::Punic: return 254.0;
    case S::Hellenistic: case S::GraveSpear: case S::GraveVeteranSpear: return 265.0;
    case S::SteppeRider: case S::AncientLightHorse: return 208.0;
    case S::AncientHeavyHorse: return 287.0;
    case S::Cataphract: return 344.0;
    case S::SwissPike: return 408.0;
    case S::PikeAndShot: return 310.0;
    case S::WingedHussar: return 420.0;
    case S::SengokuAshigaru: return 282.0;
    case S::SengokuCavalry: return 255.0;
    default: return 242.0;
    }
}

namespace
{
using HistoricalFigure = ERegimentHistoricalFigure;

bool IsRefreshedFigure(HistoricalFigure Style)
{
    return Style >= HistoricalFigure::Egyptian && !IsFantasyFigure(Style);
}

bool IsHistoricalRider(HistoricalFigure Style)
{
    using S = HistoricalFigure;
    if (IsFantasyFigure(Style))
        return IsFantasyMountedRole(FantasyRole(Style));
    switch (Style)
    {
    case S::RomanCavalry: case S::Numidian: case S::Companion: case S::SengokuCavalry:
    case S::AncientLightHorse: case S::AncientHeavyHorse: case S::SteppeRider: case S::Cataphract:
    case S::MedievalKnight: case S::LivonianKnight: case S::MedievalSteppeHorse: case S::LateKnight:
    case S::WingedHussar: case S::EarlyModernHorse: case S::NorthernHorse:
    case S::NapoleonicHussar: case S::NapoleonicCuirassier: case S::NapoleonicLancer: case S::CossackRider:
    case S::RenaissanceCuirassier: case S::NorthernCuirassier: case S::LivonianRetainer:
    case S::CamelRider:
        return true;
    default:
        return false;
    }
}

// The simplified rider's hips sit at this height in the unmounted recipe.
constexpr double SengokuProxyPelvisHeight = 65.0;

struct FHistoricalMountProportions
{
    FVector Scale;
};

TOptional<FHistoricalMountProportions> HistoricalMountProportions(HistoricalFigure Style)
{
    using S = HistoricalFigure;
    switch (Style)
    {
    case S::LivonianKnight: return FHistoricalMountProportions{{.88, 1.22, 1.14}};
    case S::LivonianRetainer: return FHistoricalMountProportions{{.72, .97, .99}};
    case S::RenaissanceCuirassier: case S::NorthernCuirassier: case S::NapoleonicCuirassier:
        return FHistoricalMountProportions{{.82, 1.10, 1.09}};
    case S::CossackRider: return FHistoricalMountProportions{{.71, .90, .93}};
    case S::Numidian: return FHistoricalMountProportions{{.67, .82, .87}};
    case S::SengokuCavalry:
        return FHistoricalMountProportions{{.72, 1.0, 1.0}};
    default: return {};
    }
}

bool UsesClassicalHorseBarrel(HistoricalFigure Style)
{
    using S = HistoricalFigure;
    switch (Style)
    {
    case S::RomanCavalry: case S::Companion: case S::AncientLightHorse: case S::AncientHeavyHorse:
    case S::SteppeRider: case S::Cataphract:
        return true;
    default:
        return false;
    }
}

void AppendScaledParts(FRegimentAncientFigure& Destination, const FRegimentAncientFigure& Source, const FVector& Scale)
{
    for (const auto& Piece : Source.Parts)
        Part(Destination, Piece.Primitive, Piece.Material, Piece.Transform.GetLocation() * Scale,
            Piece.Transform.GetScale3D() * Scale, Piece.Transform.Rotator(), Piece.Feature);
}

enum class EFieldHelmet : uint8
{
    Headcloth, WrappedCap, Crest, Conical, Fur, GreatHelm, Sallet, Felt, Morion, Lobster,
    CockedHat, Shako, Czapka, CrestedHelmet, Busby
};
enum class EFieldCoat : uint8 { Linen, Tunic, Coat, Mail, Lamellar, Plate, Braided, Cuirass };

struct FFieldOutfit
{
    EFieldHelmet Helmet;
    EFieldCoat Coat;
    M Trim;
};

FFieldOutfit FieldOutfit(HistoricalFigure Style)
{
    using S = HistoricalFigure;
    using H = EFieldHelmet;
    using C = EFieldCoat;
    switch (Style)
    {
    case S::Egyptian: return {H::Headcloth, C::Linen, M::Ochre};
    case S::Indian: return {H::WrappedCap, C::Linen, M::Scarlet};
    case S::Punic: return {H::Crest, C::Lamellar, M::Bronze};
    case S::Gallic: return {H::Conical, C::Tunic, M::Green};
    case S::Hellenistic: return {H::Crest, C::Linen, M::Bronze};
    case S::Steppe: case S::SteppeRider: return {H::Fur, C::Tunic, M::Leather};
    case S::Iranian: return {H::WrappedCap, C::Lamellar, M::Ochre};
    case S::AncientLightHorse: return {H::Conical, C::Tunic, M::Ochre};
    case S::AncientHeavyHorse: return {H::Crest, C::Lamellar, M::Bronze};
    case S::Cataphract: return {H::Conical, C::Lamellar, M::Iron};
    case S::WesternMail: return {H::Conical, C::Mail, M::Linen};
    case S::EasternMail: return {H::Conical, C::Lamellar, M::Bronze};
    case S::SteppeMedieval: case S::MedievalSteppeHorse: return {H::Fur, C::Lamellar, M::Leather};
    case S::CamelRider: return {H::Conical, C::Tunic, M::Linen};
    case S::MedievalKnight: case S::LivonianKnight: return {H::GreatHelm, C::Mail, M::Iron};
    case S::LivonianRetainer: return {H::Conical, C::Tunic, M::GreyWool};
    case S::GothicPlate: case S::LateKnight: return {H::Sallet, C::Plate, M::Iron};
    case S::MedievalBowman: case S::PaviseInfantry: return {H::Felt, C::Tunic, M::Linen};
    case S::SwissPike: return {H::Sallet, C::Tunic, M::Scarlet};
    case S::PikeAndShot: return {H::Morion, C::Plate, M::Linen};
    case S::PikeAndShotMissile: return {H::Felt, C::Coat, M::Leather};
    case S::EasternEarlyModern: return {H::Fur, C::Coat, M::Ochre};
    case S::WingedHussar: case S::EarlyModernHorse: return {H::Lobster, C::Plate, M::Bronze};
    case S::RenaissanceCuirassier: return {H::Lobster, C::Cuirass, M::Bronze};
    case S::NorthernInfantry: return {H::CockedHat, C::Coat, M::Ivory};
    case S::NorthernHorse: return {H::CockedHat, C::Coat, M::Ochre};
    case S::NorthernCuirassier: return {H::CockedHat, C::Cuirass, M::Ivory};
    case S::NapoleonicPolish: return {H::Czapka, C::Coat, M::Scarlet};
    case S::NapoleonicAustrian: return {H::CrestedHelmet, C::Coat, M::Linen};
    case S::NapoleonicIberian: return {H::Shako, C::Coat, M::Linen};
    case S::NapoleonicHussar: return {H::Busby, C::Braided, M::Ochre};
    case S::NapoleonicCuirassier: return {H::CrestedHelmet, C::Cuirass, M::Bronze};
    case S::NapoleonicLancer: return {H::Czapka, C::Braided, M::Scarlet};
    case S::CossackRider: return {H::Fur, C::Coat, M::Scarlet};
    default: return {H::Shako, C::Coat, M::Ochre};
    }
}

FRegimentAncientFigure RefreshedDress(HistoricalFigure Style, bool bSimplified)
{
    using H = EFieldHelmet;
    using C = EFieldCoat;
    using S = HistoricalFigure;
    const auto Outfit = FieldOutfit(Style);
    FRegimentAncientFigure Model;
    Model.bSimplified = bSimplified;
    const auto Add = [&](P Shape, M Surface, FVector At, FVector Size, FRotator Rotation = FRotator::ZeroRotator)
    {
        Part(Model, Shape, Surface, At, Size, Rotation);
    };

    const auto Helmet = Outfit.Helmet;
    if (Helmet == H::Headcloth || Helmet == H::WrappedCap || Helmet == H::Fur)
    {
        const bool bFur = Helmet == H::Fur;
        Add(P::Ellipsoid, bFur ? M::Leather : M::Linen, {-2, 0, 161}, {38, 41, 28});
        Add(P::Disc, Outfit.Trim, {-1, 0, 156}, {39, 42, 8}, FRotator(-7, 0, 0));
        if (Helmet == H::Headcloth)
            for (double Y : {-16., 16.})
                Add(P::BeveledBlock, M::Linen, {-8, Y, 145}, {21, 8, 26}, FRotator(-12, 0, Y));
        else
            Add(P::Ellipsoid, bFur ? M::Paint : Outfit.Trim, {-5, 0, 174}, {26, 27, bFur ? 25. : 15.});
    }
    else if (Helmet == H::Crest || Helmet == H::CrestedHelmet || Helmet == H::Morion)
    {
        const M Shell = Helmet == H::Crest ? M::Bronze : M::Iron;
        Add(P::Ellipsoid, Shell, {-3, 0, 162}, {38, 36, 30});
        Add(P::Disc, Shell, {0, 0, 154}, Helmet == H::Morion ? FVector(59, 43, 6) : FVector(43, 37, 5),
            FRotator(-8, 0, 0));
        Add(P::Ellipsoid, Helmet == H::Morion ? M::Iron : M::Dark, {-5, 0, 178}, {46, 9, 22},
            FRotator(-13, 0, 0));
        if (Style == S::NapoleonicCuirassier)
            Add(P::BeveledBlock, M::Dark, {-23, 0, 154}, {13, 13, 47}, FRotator(-17, 0, 0));
    }
    else if (Helmet == H::GreatHelm || Helmet == H::Sallet || Helmet == H::Lobster || Helmet == H::Conical)
    {
        if (Helmet == H::GreatHelm)
            Add(P::Frustum, M::Iron, {3, 0, 155}, {39, 39, 43});
        else if (Helmet == H::Conical)
            Add(P::Taper, M::Iron, {-1, 0, 172}, {39, 38, 32});
        else
            Add(P::Ellipsoid, M::Iron, {-2, 0, 159}, {45, 37, 32}, FRotator(-9, 0, 0));
        if (Helmet == H::GreatHelm || (Helmet == H::Sallet && Style != S::SwissPike))
            Add(P::BeveledBlock, M::Dark, {23, 0, 157}, {5, 27, 4}, FRotator(3, 0, 0));
        else if (Helmet == H::Sallet)
            Add(P::Disc, M::Iron, {1, 0, 159}, {45, 39, 5});
        else
            Add(P::BeveledBlock, M::Iron, {16, 0, 153}, {7, 5, 22});
        if (Helmet != H::GreatHelm)
            Add(P::BeveledBlock, M::Iron, {-16, 0, 147}, {22, 37, 14}, FRotator(-19, 0, 0));
    }
    else if (Helmet == H::Felt || Helmet == H::CockedHat)
    {
        Add(P::Disc, M::Dark, {-1, 0, 156}, {56, 53, 5}, FRotator(-6, 0, 0));
        Add(P::Frustum, M::Dark, {-2, 0, 165}, {35, 37, 21});
        if (Helmet == H::CockedHat)
            for (double Angle : {0., 120., 240.})
            {
                const FRotator Turn(0, Angle, 0);
                Add(P::BeveledBlock, M::Dark, Turn.RotateVector({18, 0, 163}), {12, 38, 16}, Turn);
                if (!bSimplified)
                    Add(P::BeveledBlock, Outfit.Trim, Turn.RotateVector({21, 0, 171}), {3, 32, 3}, Turn);
            }
    }
    else
    {
        Add(P::Frustum, M::Dark, {-1, 0, 171}, {35, 37, 33});
        Add(P::Disc, M::Dark, {13, 0, 154}, {31, 38, 5});
        if (Helmet == H::Czapka)
            Add(P::BeveledBlock, M::Paint, {-3, 0, 189}, {37, 37, 8}, FRotator(0, 45, 0));
        else if (Helmet == H::Busby)
            Add(P::Ellipsoid, M::Paint, {-4, 9, 180}, {19, 18, 34}, FRotator(0, 0, 17));
        else
            Add(P::Disc, Outfit.Trim, {0, 0, 185}, {36, 37, 5});
        Add(P::BeveledBlock, Outfit.Trim, {17, 0, 170}, {5, 12, 12});
    }
    const bool bCovered = RegimentHeadgearCoversFace(Style, ERegimentEraVisual::Classic);
    FitHeadgear(Model, 0, 150.0, bCovered);

    const auto Coat = Outfit.Coat;
    const bool bCuirass = Coat == C::Cuirass;
    const bool bPlate = Coat == C::Plate || bCuirass;
    const bool bMail = Coat == C::Mail;
    const bool bLamellar = Coat == C::Lamellar;
    const bool bLong = Coat == C::Coat || Coat == C::Braided;
    const bool bMounted = IsHistoricalRider(Style);
    const M Cloth = Coat == C::Linen ? M::Linen : M::Paint;
    Add(P::BeveledBlock, bMail ? M::GreyWool : Cloth, {0, 0, 105}, {38, 49, 49});
    if (bCuirass)
    {
        Add(P::Ellipsoid, M::Dark, {13, 0, 108}, {35, 50, 47}, FRotator(-7, 0, 0));
        Add(P::Ellipsoid, M::Iron, {19, 0, 109}, {36, 47, 44}, FRotator(-7, 0, 0));
        Add(P::BeveledBlock, M::Iron, {-15, 0, 107}, {17, 46, 37}, FRotator(10, 0, 0));
        for (double Y : {-16., 16.})
            Bar(Model, M::Bronze, {27, Y, 116}, {-5, Y, 131}, 6, P::BeveledBlock);
    }
    else if (bPlate || bLamellar)
        Add(P::BeveledBlock, bPlate ? M::Iron : Outfit.Trim, {11, 0, 109}, {24, 49, 42}, FRotator(-7, 0, 0));
    if (Style == S::LivonianKnight)
    {
        Add(P::BeveledBlock, M::Ivory, {11, 0, 105}, {28, 44, 49});
        Add(P::BeveledBlock, M::Scarlet, {26, 0, 109}, {4, 25, 5});
        Add(P::BeveledBlock, M::Scarlet, {26, 0, 109}, {4, 5, 29});
    }
    if (bLamellar)
        for (double Z : {93., 108., 123.})
            Add(P::BeveledBlock, M::Dark, {23, 0, Z}, {6, 43, 3});
    if (bMail && !bSimplified)
    {
        // Closed helmets have a fitted coif; place the torso panels at shoulder height.
        const double PanelHeight = bCovered ? 124.0 : 142.0;
        const double PanelDepth = bCovered ? 18.0 : 28.0;
        for (double Y : {-16., 16.})
            Add(P::BeveledBlock, M::GreyWool, {-9, Y, PanelHeight}, {28, 16, PanelDepth});
    }
    if (bLong || bMail || bPlate)
        for (double Y : {-13., 13.})
        {
            Add(P::BeveledBlock, bLong || bMail ? M::Paint : M::Leather,
                {-3, Y, bMounted ? 76. : 71.}, {35, 23, bMounted ? 21. : 29.}, FRotator(11, 0, Y * .3));
            if (bMounted || bPlate)
                Model.Parts.Last().Anchor = Y < 0 ? ERegimentFigureAnchor::LeftThigh : ERegimentFigureAnchor::RightThigh;
        }
    Add(P::BeveledBlock, M::Leather, {0, 0, 84}, {40, 51, 7});
    Add(P::BeveledBlock, Outfit.Trim, {7, 0, 128}, {33, 32, 7});
    if (bPlate || bMail)
        for (double Y : {-23., 23.})
        {
            Add(P::BeveledBlock, bPlate ? M::Iron : M::GreyWool, {0, Y, 120}, {31, 12, 12},
                FRotator(0, 0, Y * .7));
            Model.Parts.Last().Anchor = Y < 0 ? ERegimentFigureAnchor::LeftShoulder : ERegimentFigureAnchor::RightShoulder;
        }

    if (Coat == C::Braided)
        for (double Z : {93., 104., 115., 124.})
            Add(P::BeveledBlock, Outfit.Trim, {21, 0, Z}, {4, 31, 3});
    else if (!bCuirass && Style != S::LivonianKnight)
    {
        const M Strap = bLong ? M::Linen : M::Leather;
        Bar(Model, Strap, {22, -16, 124}, {22, 18, 87}, 5);
        if (!bSimplified)
            Add(P::BeveledBlock, M::Leather, {-12, 24, 85}, {22, 12, 18});
    }

    if (Style == S::WingedHussar)
        for (double Y : {-24., 24.})
        {
            Bar(Model, M::Leather, {-23, Y, 88}, {-39, Y, 176}, 7);
            for (double Z : {120., 141., 162., 183.})
                Add(P::BeveledBlock, M::Linen, {-35 - (Z - 120) * .19, Y, Z}, {24, 7, 24},
                    FRotator(-32, 0, 0));
        }
    return Model;
}

bool IsSengokuFigure(HistoricalFigure Style)
{
    return Style >= HistoricalFigure::SengokuSamurai && Style <= HistoricalFigure::SengokuCavalry;
}

FRegimentAncientFigure SengokuDress(HistoricalFigure Style, bool bSimplified)
{
    using S = HistoricalFigure;
    const bool bMounted = Style == S::SengokuCavalry;
    const bool bArmoured = Style == S::SengokuSamurai || bMounted;
    FRegimentAncientFigure Model;
    Model.bSimplified = bSimplified;
    Part(Model, P::BeveledBlock, M::Dark, {0, 0, 107}, {37, 50, 53});
    Part(Model, P::BeveledBlock, M::Leather, {1, 0, 81}, {41, 53, 7});
    const int32 Plates = bArmoured ? (bSimplified ? 3 : 5) : 2;
    for (int32 Plate = 0; Plate < Plates; ++Plate)
    {
        const double Height = bArmoured ? 7.0 : 10.0;
        const double Z = 89.0 + Plate * (bSimplified ? 15.0 : bArmoured ? 8.0 : 14.0);
        Part(Model, P::BeveledBlock, M::Paint, {1, 0, Z}, {40, 52, Height},
            FRotator::ZeroRotator, F::Lamellar);
        if (bArmoured && !bSimplified)
            Part(Model, P::Block, M::Linen, {21, 0, Z - 2}, {2.5, 34, 1.5});
    }
    const int32 FirstHeadgear = Model.Parts.Num();
    if (bArmoured)
    {
        Part(Model, P::Ellipsoid, M::Dark, {-2, 0, 163}, {38, 36, 28}, FRotator::ZeroRotator, F::Kabuto);
        Part(Model, P::Disc, M::Iron, {0, 0, 153}, {45, 49, 5});
        for (double Z : {143., 149.})
            Part(Model, P::BeveledBlock, M::Paint, {-12, 0, Z}, {24, 43 + (149. - Z) * .8, 6}, FRotator(-10, 0, 0));
        // A compact frontal crest leaves the head silhouette distinct from the broad ashigaru brim.
        Part(Model, P::Disc, M::Bronze, {17, 0, 168}, {13, 13, 3}, FRotator(90, 0, 0));
        if (bMounted)
            for (double Side : {-1.0, 1.0})
                Bar(Model, M::Bronze, {17, Side * 3, 168}, {16, Side * 14, 181}, 5, P::Taper);
        FitHeadgear(Model, FirstHeadgear);
        // The menpo remains a lower-face guard with open eyes above it.
        Part(Model, P::BeveledBlock, M::Dark, {14, 0, 137}, {12, 25, 10}, FRotator(-8, 0, 0));
        Model.Parts.Last().Anchor = ERegimentFigureAnchor::Head;
        for (double Side : {-1.0, 1.0})
        {
            const auto Shoulder = Side < 0 ? ERegimentFigureAnchor::LeftShoulder : ERegimentFigureAnchor::RightShoulder;
            const auto Thigh = Side < 0 ? ERegimentFigureAnchor::LeftThigh : ERegimentFigureAnchor::RightThigh;
            Part(Model, P::BeveledBlock, M::Paint, {-1, Side * 27, 115}, {29, 9, 32},
                FRotator(0, 0, Side * 19), F::Sode);
            Model.Parts.Last().Anchor = Shoulder;
            if (!bSimplified)
                for (double Z : {108., 116., 124.})
                {
                    Part(Model, P::Block, M::Dark, {-1, Side * 31, Z}, {28, 3, 2}, FRotator(0, 0, Side * 19));
                    Model.Parts.Last().Anchor = Shoulder;
                }
            for (double X : {-14., 16.})
            {
                Part(Model, P::BeveledBlock, M::Paint, {X, Side * 14, 70}, {11, 22, 25},
                    FRotator(X > 0 ? 21 : -21, 0, Side * 12));
                Model.Parts.Last().Anchor = Thigh;
            }
        }
        Bar(Model, M::Dark, {22, -24, 83}, {-37, -24, 73}, 7, P::Disc);
    }
    else
    {
        Part(Model, P::Taper, M::Dark, {1, 0, 161}, {59, 59, 21}, FRotator(-5, 0, 0), F::Jingasa);
        Part(Model, P::Disc, M::Leather, {0, 0, 151}, {58, 57, 4}, FRotator(-5, 0, 0));
        FitHeadgear(Model, FirstHeadgear);
        Part(Model, P::BeveledBlock, M::Linen, {16, 0, 124}, {9, 35, 11});
        for (double Side : {-1.0, 1.0})
            Part(Model, P::BeveledBlock, M::Paint, {16, Side * 13, 70}, {8, 20, 23}, FRotator(17, 0, Side * 7));
        if (Style == S::SengokuArcher)
        {
            Bar(Model, M::Leather, {-23, 16, 84}, {-26, 24, 145}, 12, P::Disc, F::Quiver);
            for (double Y : {21., 25., 29.})
                Bar(Model, M::Wood, {-26, Y, 139}, {-28, Y + 1, 157}, 3);
        }
        else if (Style == S::SengokuArquebusier)
        {
            Bar(Model, M::Leather, {21, -16, 123}, {22, 18, 84}, 4);
            Part(Model, P::BeveledBlock, M::Leather, {9, 25, 82}, {17, 10, 20});
        }
    }
    return Model;
}
}

namespace
{
#include "RegimentOrcLimbs.inl"
#include "RegimentOrcShamans.inl"

FRegimentAncientFigure OrcDress(FantasyFigure Style, FFantasyRole Role, bool bProxy)
{
    using A = ERegimentFigureAnchor;
    const bool bBow = IsFantasyBowRole(Role);
    const bool bHalberd = Role == FFantasyRole::Halberd || Role == FFantasyRole::VeteranHalberd;
    const bool bSpear = Role == FFantasyRole::Spear;
    const bool bRider = IsFantasyMountedRole(Role);
    const bool bChief = Role == FFantasyRole::Leader;
    const bool bTroll = Role == FFantasyRole::Troll;
    const bool bVeteran = IsFantasyVeteranRole(Role) || bChief;
    const double Width = bVeteran ? 66. : bHalberd ? 61. : bSpear ? 53. : 57.;
    const M Cloth = bSpear ? M::Ochre : bHalberd ? M::GreyWool :
        bRider ? M::Hemp : bVeteran ? M::Scarlet : M::Leather;

    FRegimentAncientFigure Model;
    const auto Add = [&](P Shape, M Surface, FVector At, FVector Size, A Anchor = A::Torso,
                         FRotator Rotation = FRotator::ZeroRotator, F Feature = F::None)
    {
        if (!bTroll && Anchor == A::Head)
        {
            const FRotator Tilt(-6, 0, 0);
            At = FVector(26, 0, 133) + Tilt.RotateVector((At - FVector(0, 0, 136)) * .72);
            Size *= .72;
            Rotation = (Tilt.Quaternion() * Rotation.Quaternion()).Rotator();
        }
        Part(Model, Shape, Surface, At, Size, Rotation, Feature);
        Model.Parts.Last().Anchor = Anchor;
    };

    if (bTroll)
    {
        Add(P::Ellipsoid, M::Green, {-4, 0, 100}, {61, 64, 59});
        Add(P::Ellipsoid, M::Green, {-6, 0, 120}, {65, 92, 54}, A::Torso, FRotator(19, 0, 0));
        Add(P::Ellipsoid, M::OrcSkin, {13, 0, 110}, {50, 66, 40}, A::Torso, FRotator(-14, 0, 0));
        Add(P::Ellipsoid, M::Green, {-16, 0, 137}, {54, 57, 48}, A::Torso, FRotator(27, 0, 0));
        Add(P::Ellipsoid, M::Green, {13, 0, 135}, {54, 50, 34}, A::Torso, FRotator(19, 0, 0));
        Add(P::Ellipsoid, M::Green, {33, 0, TrollSkullCenterZ}, {38, 40, TrollSkullHeight}, A::Head);
        Add(P::Ellipsoid, M::OrcSkin, {45, 0, 130}, {34, 42, 19}, A::Head, FRotator(-7, 0, 0));
        Add(P::Ellipsoid, M::OrcSkin, {55, 0, 131}, {16, 29, 11}, A::Head);
        Add(P::Ellipsoid, M::Dark, {56, 0, 137}, {18, 39, 10}, A::Head, FRotator(-5, 0, 0));
        Add(P::Ellipsoid, M::Green, {52, 0, 142}, {21, 33, 8}, A::Head, FRotator(-6, 0, 0));
        Add(P::Ellipsoid, M::OrcSkin, {56, 0, 147}, {22, 18, 13}, A::Head, FRotator(-15, 0, 0));
        for (double Tooth : {-1.5, -.5, .5, 1.5})
            Add(P::Taper, M::Ivory, {63, Tooth * 5, 139.5}, {5, 4, 7}, A::Head, FRotator(176, 0, 0));
        Add(P::BeveledBlock, M::Leather, {-5, 0, 75}, {54, 65, 22}, A::Torso, FRotator(-6, 0, 0));
        Add(P::Disc, M::Chestnut, {-2, 0, 85}, {59, 71, 10});
        Add(P::Ellipsoid, M::Bronze, {29, -7, 85}, {9, 15, 11});
        Bar(Model, M::Leather, {19, -35, 136}, {29, 21, 94}, 11., P::BeveledBlock);
        Bar(Model, M::Dark, {-39, -28, 137}, {-31, 21, 94}, 10., P::BeveledBlock);
        for (double Side : {-1., 1.})
        {
            const A Shoulder = Side < 0 ? A::LeftShoulder : A::RightShoulder;
            const A Thigh = Side < 0 ? A::LeftThigh : A::RightThigh;
            const FVector ShoulderAt = bProxy ? FVector(2, Side * 36, 118) : FVector(-6, Side * 33, 111);
            Add(P::Ellipsoid, M::Green, ShoulderAt, {47, 42, 43}, Shoulder, FRotator(13, 0, Side * 15));
            Add(P::Ellipsoid, M::OrcSkin, {44, Side * 17, 138}, {27, 18, 19}, A::Head, FRotator(-21, 0, Side * 11));
            Add(P::Taper, M::OrcSkin, {27, Side * 19, 142}, {12, 14, 18}, A::Head,
                FRotator(-31, -8 * Side, -49 * Side), F::Ear);
            Add(P::Ellipsoid, M::Dark, {53, Side * 13, 148}, {11, 14, 8}, A::Head);
            Add(P::Ellipsoid, M::SunYellow, {58, Side * 13, 148}, {6, 10, 6}, A::Head);
            Add(P::Ellipsoid, M::Dark, {61, Side * 12, 148}, {2.5, 3.5, 5}, A::Head);
            Add(P::Ellipsoid, M::Green, {50, Side * 13, 153}, {21, 19, 7}, A::Head,
                FRotator(-7, 0, Side * 17));
            Add(P::Ellipsoid, M::Dark, {64, Side * 5, 145}, {5, 6, 5}, A::Head,
                FRotator(0, 0, Side * 18));
            Add(P::Taper, M::Ivory, {61, Side * 16, 142}, {11, 8, 24}, A::Head,
                FRotator(19, 0, Side * 14), F::Tusk);
            Add(P::Frustum, Side < 0. ? M::Leather : M::Hide, {1, Side * 21, 70}, {46, 34, 34}, Thigh,
                FRotator(-9, 0, Side * 12));
            Add(P::BeveledBlock, Side < 0. ? M::Iron : M::Bronze, {25, Side * 22, 72}, {9, 23, 24}, Thigh,
                FRotator(12, 0, Side * 14));
            if (!bProxy)
            {
                Add(P::Ellipsoid, M::OrcSkin, {49, Side * 18, 142}, {10, 7, 5}, A::Head);
                Add(P::Ring, M::Bronze, {29, Side * 25, 137}, {12, 10, 4}, A::Head, FRotator(0, 13, 81));
            }
        }
        const FVector Armor = bProxy ? FVector(-6, -45, 136) : FVector(-10, -44, 125);
        Add(P::BeveledBlock, M::Leather, Armor, {42, 36, 17}, A::LeftShoulder, FRotator(-19, 0, -21));
        Add(P::BeveledBlock, M::Bronze, Armor + FVector(-3, -1, 7), {38, 29, 13}, A::LeftShoulder,
            FRotator(-24, -16, -24));
        Add(P::BeveledBlock, M::Iron, Armor + FVector(-11, -9, 1), {26, 22, 12}, A::LeftShoulder,
            FRotator(-13, 14, -38));
        for (const FVector Stud : {FVector(8, -8, 12), FVector(4, 5, 13), FVector(-8, -3, 15)})
            Add(P::Ellipsoid, M::Dark, Armor + Stud, {6, 6, 5}, A::LeftShoulder);
        AddOrcLimbs(Model, bProxy, true);
        return Model;
    }

    Add(P::Ellipsoid, M::OrcSkin, {-9, 0, 131}, {37, 38, 43}, A::Head, FRotator(-35, 0, 0));
    Add(P::Ellipsoid, M::OrcSkin, {7, 0, 148}, {43, 43, 44}, A::Head);
    Add(bBow ? P::Ellipsoid : P::BeveledBlock, M::OrcSkin, {12, 0, 137}, {36, 34, 24}, A::Head);
    Add(P::BeveledBlock, M::OrcSkin, {27, 0, 148}, {12, 7, 16}, A::Head, FRotator(-7, 0, 0));
    Add(P::Ellipsoid, M::OrcSkin, {29, 0, 144}, {10, 12, 7}, A::Head);
    Add(P::Ellipsoid, M::Dark, {30, 0, 137}, {4, 23, 3}, A::Head);
    for (double Side : {-1., 1.})
    {
        Add(P::Taper, M::OrcSkin, {1, Side * 22, 148}, {15, 11, 20}, A::Head,
            FRotator(-8, 0, Side * 42), F::Ear);
        Add(bBow ? P::Ellipsoid : P::BeveledBlock, M::OrcSkin, {19, Side * 13, 143}, {18, 12, 11}, A::Head,
            FRotator(0, Side * 17, Side * 15));
        Add(P::Taper, M::Ivory, {30.5, Side * 10, 137}, bBow ? FVector(6, 6, 13) : FVector(4.5, 4.5, 8), A::Head,
            FRotator(-5, Side * 8, 0), F::Tusk);
        Add(P::BeveledBlock, M::Dark, {26, Side * 10, 151}, {6, 10, 4}, A::Head);
        Add(P::Block, M::Ivory, {29, Side * 10, 151}, {2, 6, 2}, A::Head);
        Add(P::BeveledBlock, M::OrcSkin, {25.5, Side * 10, 155}, {9, 13, 6}, A::Head,
            FRotator(0, Side * 11, Side * 10));
    }
    if (RegimentFantasyMageFigure(Style))
    {
        AddOrcShamanDress(Model, Style, bProxy);
        if (!bProxy)
            AddOrcLimbs(Model, false, false);
        return Model;
    }
    if (bBow)
    {
        // A short central crest leaves both temples and the ridge of the brow exposed.
        Add(P::Ellipsoid, M::Dark, {3, 0, 167}, {26, 10, 10}, A::Head, FRotator(6, 0, 0));
        Add(P::Ellipsoid, M::Dark, {-9, 0, 165}, {17, 9, 11}, A::Head, FRotator(28, 0, 0));
        Add(P::Disc, M::Ochre, {-4, 0, 167}, {9.8, 10.5, 3.2}, A::Head, FRotator(75, 0, 0));

        Add(P::Frustum, M::Leather, {2, 0, 94}, {43, 48, 34}, A::Torso, FRotator(-7, 0, 0));
        Add(P::Ellipsoid, M::OrcSkin, {7, 0, 115}, {43, 56, 38}, A::Torso, FRotator(-10, 0, 0));
        Add(P::Ellipsoid, M::Hide, {12, 9, 113}, {39, 39, 34}, A::Torso, FRotator(-13, 0, 15));
        Add(P::BeveledBlock, M::Chestnut, {29, 1, 107}, {5, 8, 44}, A::Torso, FRotator(-10, 0, -34));
        Add(P::BeveledBlock, M::Bronze, {32, 4, 111}, {4, 10, 6}, A::Torso, FRotator(-10, 0, -34));
        const FVector Shoulder = bProxy ? FVector(3, 25, 122) : FVector(-2, 25, 114);
        Add(P::Ellipsoid, M::Leather, Shoulder, {35, 29, 17}, A::RightShoulder, FRotator(0, 0, 19));
        Add(P::Ellipsoid, bVeteran ? M::Bronze : M::Hide, Shoulder + FVector(0, 1, 5),
            {32, 26, 13}, A::RightShoulder, FRotator(0, 0, 19));
        Add(P::Disc, M::Chestnut, {2, 0, 84}, {47, 51, 8});
        Add(P::BeveledBlock, M::Bronze, {25, 2, 84}, {5, 11, 8});
        for (double Side : {-1., 1.})
            Add(P::Frustum, bVeteran ? M::Scarlet : M::GreyWool, {5, Side * 13, 72}, {36, 25, 22},
                Side < 0 ? A::LeftThigh : A::RightThigh, FRotator(-7, 0, Side * 8));

        const FVector Base(-18, 2, 79), Mouth(-24, 28, 139);
        const FVector Axis = (Mouth - Base).GetSafeNormal();
        Bar(Model, M::Leather, Base, Mouth, 15, P::Disc, F::Quiver);
        Bar(Model, M::Chestnut, Mouth - Axis * 6., Mouth, 17, P::Disc);
        Bar(Model, M::Ochre, Base, Base + Axis * 4., 16, P::Disc);
        for (int32 Arrow = 0; Arrow < (bProxy ? 2 : 3); ++Arrow)
        {
            const FVector Seat = Mouth + FVector((Arrow - 1) * 3.8, (1 - Arrow) * 2.7, -1.5);
            const FVector Tip = Seat + Axis * (16. + Arrow * 2.) + FVector((Arrow - 1) * 2., 0, 0);
            Bar(Model, M::Wood, Seat, Tip, 1.8, P::Disc);
            Add(P::Taper, M::Linen, Tip - Axis * 3., {5.8, 3.8, 8.5}, A::Torso,
                FRotationMatrix::MakeFromZ(-Axis).Rotator());
        }
        if (!bProxy)
            AddOrcLimbs(Model, false, false);
        return Model;
    }
    Add(P::BeveledBlock, Cloth, {5, 0, 105}, {44, Width, 50},
        A::Torso, FRotator(-17, 0, 0));
    Add(P::BeveledBlock, M::Dark, {1, 0, 83}, {47, Width, 9});
    Add(P::BeveledBlock, M::Ochre, {26, 0, 83}, {6, 12, 9}, A::Torso, FRotator(0, 0, -13));
    if (bVeteran)
    {
        Add(P::BeveledBlock, M::Bronze, {16, 0, 111}, {28, Width, 35}, A::Torso, FRotator(-13, 0, 0));
        if (!bProxy)
            for (double Z : {99., 111., 123.})
                Add(P::BeveledBlock, M::Iron, {30 + (Z - 111) * .22, -9, Z}, {6, 32, 7}, A::Torso,
                    FRotator(-13, 0, -11));
    }
    else
        Add(P::BeveledBlock, bHalberd ? M::Leather : M::Dark,
            {23, -12, 108}, {8, 24, 41}, A::Torso, FRotator(-11, 0, -26));

    Add(P::BeveledBlock, bVeteran ? M::Bronze : M::Iron, {-3, -Width * .49, 125},
            {bSpear ? 29. : 38., bVeteran ? 29. : 22., bVeteran ? 18. : 12.}, A::LeftShoulder, FRotator(-5, 0, -19));
    Add(P::BeveledBlock, bVeteran ? M::Iron : M::Leather, {1, Width * .48, 122},
            {29, bVeteran ? 23. : 16., 11}, A::RightShoulder, FRotator(5, 0, 12));
    if (bRider)
        Add(P::Ellipsoid, bVeteran ? M::Scarlet : M::Hemp, {-24, 0, 104}, {22, 61, 17},
            A::Torso, FRotator(12, 0, -6));
    else if (bHalberd)
        Add(P::Taper, bVeteran ? M::Scarlet : M::GreyWool, {-20, 12, 98}, {17, 38, 63},
            A::Torso, FRotator(172, 0, 13));
    else if (bSpear)
        Add(P::Disc, M::Wicker, {-24, 4, 109}, {33, 38, 13}, A::Torso, FRotator(77, 0, 9));
    else
        Add(P::BeveledBlock, bVeteran ? M::Scarlet : M::Hemp, {-20, -7, 104}, {22, 42, 33},
            A::Torso, FRotator(16, 0, -14));
    if (bChief)
        Add(P::BeveledBlock, M::Scarlet, {-32, 0, 96}, {12, 52, 62}, A::Torso, FRotator(14, 0, -8));
    Add(P::Frustum, bVeteran ? M::Scarlet : Cloth, {4, -15, 75}, {34, 24, bHalberd ? 31. : 23.},
        A::LeftThigh, FRotator(-7, 0, 9));
    Add(P::BeveledBlock, M::Leather, {-6, Width * .48, 83}, {20, 11, 13},
        A::Torso, FRotator(-9, 0, 14));
    if (!bProxy)
        AddOrcLimbs(Model, false, false);
    return Model;
}

FRegimentAncientFigure ZombieDress(bool bPlague)
{
    using A = ERegimentFigureAnchor;
    FRegimentAncientFigure Model;
    const auto Add = [&](P Shape, M Surface, FVector At, FVector Size, A Anchor,
                         FRotator Rotation = FRotator::ZeroRotator)
    {
        Part(Model, Shape, Surface, At, Size, Rotation);
        Model.Parts.Last().Anchor = Anchor;
    };
    const M Flesh = M::ZombieSkin;
    const M Rags = bPlague ? M::GreyWool : M::Linen;
    Add(P::Ellipsoid, Flesh, {11, 0, 130}, {29, 27, 38}, A::Head, FRotator(-24, 0, 0));
    Add(P::BeveledBlock, Flesh, {22, 0, 147}, {36, 32, 29}, A::Head, FRotator(-9, 0, -7));
    Add(P::BeveledBlock, Flesh, {30, 2, 134}, {26, 25, 10}, A::Head, FRotator(12, 0, 7));
    Add(P::BeveledBlock, M::Dark, {41, 0, 137}, {4, 17, 5}, A::Head, FRotator(0, 0, -5));
    Add(P::BeveledBlock, M::Dark, {38, -8, 151}, {5, 9, 7}, A::Head);
    Add(P::BeveledBlock, M::Ivory, {39, 8, 150}, {5, 5, 4}, A::Head);
    Add(P::BeveledBlock, Rags, {9, 0, 106}, {40, 47, 53}, A::Torso, FRotator(-7, 0, 0));
    Add(P::BeveledBlock, M::Paint, {30, -10, 106}, {6, 25, 39}, A::Torso, FRotator(-9, 0, -14));
    Add(P::BeveledBlock, Rags, {-1, -24, 119}, {29, 17, 25}, A::LeftShoulder, FRotator(3, 0, -11));
    Add(P::BeveledBlock, Flesh, {5, 23, 120}, {27, 17, 27}, A::RightShoulder);
    Add(P::BeveledBlock, Rags, {2, -13, 72}, {36, 19, 26}, A::LeftThigh, FRotator(-8, 0, -11));
    Add(P::BeveledBlock, Rags, {2, 13, 76}, {38, 17, 18}, A::RightThigh, FRotator(4, 0, 7));
    if (bPlague)
    {
        Add(P::Ellipsoid, Flesh, {25, 21, 111}, {28, 33, 38}, A::Torso);
        Add(P::Ellipsoid, Flesh, {25, -5, 119}, {16, 20, 24}, A::Torso);
        Add(P::Ellipsoid, Flesh, {24, 13, 154}, {21, 17, 19}, A::Head);
    }
    return Model;
}

FRegimentAncientFigure CrawlingZombieDress(bool bPlague, bool bProxy)
{
    FRegimentAncientFigure Model;
    const M Flesh = M::ZombieSkin;
    const M Rags = bPlague ? M::GreyWool : M::Linen;
    Part(Model, P::BeveledBlock, Rags, {2, 0, 39}, {59, bPlague ? 49. : 38., 28}, FRotator(13, 0, -8));
    Part(Model, P::BeveledBlock, M::Dark, {-22, 1, 28}, {27, 35, 18}, FRotator(9, 0, -8));
    Part(Model, P::BeveledBlock, Flesh, {38, -5, 49}, {29, 28, 27}, FRotator(-10, 0, 8));
    Part(Model, P::BeveledBlock, Flesh, {45, -5, 38}, {20, 22, 11});
    Part(Model, P::BeveledBlock, M::Dark, {54, -5, 41}, {3, 17, 3});
    for (double Side : {-1., 1.})
    {
        const bool bReach = Side > 0.;
        const FVector Shoulder(20, Side * 16, 42);
        const FVector Elbow(bReach ? 41. : 17., Side * 29, bReach ? 28. : 19.);
        const FVector Hand(bReach ? 67. : 39., Side * 26, 6);
        const FVector Hip(-20, Side * 10, 29);
        const FVector Knee(bReach ? -54. : -32., Side * 15, 6);
        const FVector Foot(bReach ? -75. : -53., Side * 20, 6);
        Bar(Model, bReach ? Flesh : Rags, Shoulder, Elbow, 13, P::BeveledBlock);
        Bar(Model, Flesh, Elbow, Hand, 10, P::BeveledBlock);
        Part(Model, P::BeveledBlock, Flesh, Hand + FVector(4, 0, 0), {15, 11, 7}, FRotator(5, 0, Side * 14));
        Bar(Model, Rags, Hip, Knee, 15, P::BeveledBlock);
        Bar(Model, M::Dark, Knee, Foot, 12, P::BeveledBlock);
        Part(Model, P::BeveledBlock, M::Leather, Foot, {14, 11, 9});
        if (!bProxy)
            Part(Model, P::BeveledBlock, M::Dark, {51, -5 + Side * 6., 52}, {5, 7, 5});
    }
    if (bPlague)
        Part(Model, P::Ellipsoid, Flesh, {5, 14, 53}, {32, 28, 23}, FRotator(-17, 0, 0));
    return Model;
}

#include "RegimentCrownGraveDress.inl"
#include "RegimentElvenDress.inl"
#include "RegimentTimeSorceress.inl"

void AddMercenaryWeapon(FRegimentAncientFigure& Model, bool bAxe, bool bGreat)
{
    if (bAxe)
    {
        Bar(Model, M::Wood, {0, 0, -16}, {0, 0, 54}, 6, P::Disc);
        Part(Model, P::Disc, M::Leather, {0, 0, 1}, {8, 8, 20});
        Part(Model, P::BeveledBlock, M::Dark, {0, 2, 48}, {9, 17, 10});
        Part(Model, P::Frustum, M::Iron, {0, 13, 46}, {6, 25, 23}, FRotator(0, 0, -17));
        Part(Model, P::Taper, M::Iron, {0, 20, 33}, {5, 12, 17}, FRotator(180, 0, 12));
        return;
    }
    const double Guard = bGreat ? 17 : 10;
    const double Blade = bGreat ? 91 : 61;
    Part(Model, P::Disc, M::Leather, {0, 0, -2}, {7, 7, bGreat ? 39. : 21.});
    Part(Model, P::Ellipsoid, M::Bronze, {0, 0, bGreat ? -22. : -13.}, {10, 10, 9});
    Part(Model, P::BeveledBlock, M::Bronze, {0, 0, Guard}, {7, bGreat ? 30. : 21., 5});
    Part(Model, P::BeveledBlock, M::Iron, {0, 0, Guard + Blade * .5}, {5, bGreat ? 13. : 9., Blade});
    Part(Model, P::Taper, M::Iron, {0, 0, Guard + Blade + 7}, {5, bGreat ? 13. : 9., 15});
}

// The close mesh shares the animated rig's rest pose. The proxy uses its baked hand positions.
FRegimentAncientFigure MercenaryOrCrewDress(FantasyFigure Style, bool bProxy)
{
    using S = FantasyFigure;
    using A = ERegimentFigureAnchor;
    FRegimentAncientFigure Model;
    const bool bMerc = Style < S::RoyalArtilleryCrew;
    const bool bBone = Style == S::GraveArtilleryCrew;
    const bool bOrc = Style == S::OrcArtilleryCrew;
    const bool bElf = Style == S::ElfArtilleryCrew;
    const M Skin = bOrc ? M::OrcSkin : bBone ? M::Ivory : M::Skin;
    const M Coat = bMerc ? M::Hide : bOrc ? M::Leather : bElf ? M::Seafoam : bBone ? M::GreyWool : M::RoyalAzure;
    const double Width = bOrc ? 60 : bMerc ? 53 : bElf ? 39 : 46;
    const auto Add = [&](P Shape, M Surface, FVector At, FVector Size, A Anchor = A::Torso,
        FRotator R = FRotator::ZeroRotator)
    {
        DressPart(Model, Shape, Surface, At, Size, Anchor, R);
    };
    const auto Rod = [&](M Surface, FVector From, FVector To, double Thick, A Anchor, P Shape, F Mark = F::None)
    {
        Bar(Model, Surface, From, To, Thick, Shape, Mark);
        Model.Parts.Last().Anchor = Anchor;
    };
    if (bBone)
    {
        Rod(M::Ivory, {-4, 0, 71}, {-4, 0, 125}, 9, A::Torso, P::Disc);
        for (int32 Row = 0; Row < 4; ++Row)
            Add(P::Ring, M::Ivory, {0, 0, 99. + 6 * Row}, {28., 33. + 2 * Row, 5});
        Add(P::Ellipsoid, M::Ivory, {1, 0, 76}, {25, 34, 17});
        Add(P::Frustum, M::Leather, {-2, -17, 119}, {24, 21, 12}, A::Torso, FRotator(0, 0, -18));
        Add(P::BeveledBlock, M::Bronze, {12, -9, 94}, {5, 6, 32}, A::Torso, FRotator(0, 0, -14));
    }
    else
    {
        Add(P::Frustum, bMerc ? Skin : Coat, {0, 0, 104}, {39, Width, 50});
        Add(P::Frustum, Coat, {-1, 0, 76}, {39, Width - 3, 32});
        Add(P::Ellipsoid, bMerc ? M::Hide : Coat, {-4, -11, 120}, {40, Width * .7, bMerc ? 25. : 18.});
        Add(P::BeveledBlock, bElf ? M::Linen : M::Leather, {17, 0, 105}, {5, 8, 49}, A::Torso, FRotator(0, 0, 32));
        if (Style == S::RoyalArtilleryCrew)
            for (double Z : {94., 102., 110., 118.})
                Add(P::BeveledBlock, M::Navy, {19, 0, Z}, {3, 33, 3});
    }
    Add(P::Disc, M::Leather, {0, 0, 83}, {40, Width, 8});
    Add(P::BeveledBlock, M::Bronze, {20, 1, 83}, {4, 11, 7});
    if (!bMerc)
    {
        Add(P::BeveledBlock, bElf ? M::Navy : M::Leather, {11, -16, 69}, {14, 17, 20}, A::Torso, FRotator(0, 7, 9));
        if (!bBone) Add(P::Frustum, bElf ? M::Linen : M::Hide, {17, 1, 67}, {9, 28, 29});
    }
    Add(P::Ellipsoid, Skin, {1, 0, 131}, {19, 19, 23}, A::Head);
    Add(bMerc ? P::Ellipsoid : P::BeveledBlock, Skin, {2, 0, 147}, {bOrc ? 36. : 28., bOrc ? 38. : 26., 33}, A::Head);
    Add(P::BeveledBlock, Skin, {9, 0, 138}, {bOrc ? 26. : 16., bOrc ? 33. : 20., 14}, A::Head);
    if (bMerc)
    {
        Add(P::Ellipsoid, M::Chestnut, {-3, 0, 158}, {30, 30, 17}, A::Head);
        Add(P::Frustum, M::Chestnut, {-11, 0, 143}, {13, 31, 32}, A::Head);
        Add(P::Disc, M::Scarlet, {0, 0, 154}, {32, 31, 5}, A::Head);
    }
    else if (!bBone)
    {
        Add(bElf ? P::Taper : P::Ellipsoid, Coat, {-1, 0, 158}, {32, bOrc ? 40. : 32., bElf ? 28. : 18.},
            A::Head, FRotator(bElf ? 22. : 0., 0, 0));
        Add(P::Disc, bOrc ? M::Iron : M::Leather, {0, 0, 155}, {33, bOrc ? 41. : 31., 5}, A::Head);
    }

    for (double Side : {-1., 1.})
    {
        const auto Upper = Side < 0 ? A::LeftShoulder : A::RightShoulder;
        const auto Lower = Side < 0 ? A::LeftForearm : A::RightForearm;
        const auto Thigh = Side < 0 ? A::LeftThigh : A::RightThigh;
        const auto Shin = Side < 0 ? A::LeftShin : A::RightShin;
        const FVector Shoulder = bProxy ? FVector(2, Side * Width * .45, 119) : FVector(-1, Side * 24, 109);
        FVector Elbow = bProxy ? FVector(9, Side * 26, 101) : FVector(0, Side * 47, 105);
        FVector Palm = bProxy ? FVector(21, Side * 28, 93) : FVector(0, Side * 71, 104);
        if (bProxy && Side < 0 && Style == S::BerserkerGreatsword)
        {
            // The distant rig carries its blade pitched forward by 35 degrees.
            Palm = FVector(21, 28, 94) - FRotator(-35, 0, 0).RotateVector({0, 0, 15});
            Elbow = SolveRegimentLimb(Shoulder, Palm, 30, 28, -FVector::UpVector).Joint;
        }
        const double EyeX = bMerc ? 14. : bOrc ? 20. : 16.;
        Add(P::Ellipsoid, M::Dark, {EyeX, Side * 6, 150}, {5, bBone ? 9. : 5., bBone ? 8. : 3.}, A::Head);
        if (bOrc)
            Rod(M::Ivory, {19, Side * 10, 137}, {23, Side * 12, 147}, 6, A::Head, P::Taper, F::Tusk);
        if (bElf)
            Rod(Skin, {0, Side * 11, 148}, {-12, Side * 24, 159}, 8, A::Head, P::Taper, F::Ear);
        Rod(bBone || bMerc ? Skin : Coat, Shoulder, Elbow, bBone ? 9 : bOrc ? 24 : 18, Upper, P::Ellipsoid);
        Rod(bBone ? Skin : bOrc ? M::Iron : M::Leather, Elbow, Palm, bBone ? 8 : bOrc ? 21 : 15, Lower, P::Frustum);
        Add(P::BeveledBlock, bOrc ? M::Leather : Skin, Palm, {12, 13, 13}, Lower);
        Rod(bBone ? Skin : bMerc ? M::Ochre : M::Dark, {0, Side * 12, 72}, {2, Side * 12, 35},
            bBone ? 10 : 20, Thigh, P::Frustum);
        Rod(bBone ? Skin : M::Leather, {2, Side * 12, 38}, {1, Side * 12, 9}, bBone ? 8 : 16, Shin, P::Frustum);
        Add(P::BeveledBlock, M::Leather, {4, Side * 12, 7}, {22, 16, 13}, Shin);
        if (!bProxy)
            Add(P::Disc, bBone || bMerc ? M::Bronze : M::Iron, {2, Side * 12, 23}, {18, 18, 4}, Shin);
        if (Side > 0 && !bMerc)
        {
            // Different station implements: rammer, hook, maul and fork.
            const FVector Axis = FVector(.38, 0, .925).GetSafeNormal();
            const FVector Tip = Palm + Axis * 51;
            Rod(M::Wood, Palm - Axis * 33, Tip, 5, Lower, P::Disc, F::ServiceTool);
            if (bElf)
            {
                for (double Branch : {-1., 1.})
                    Rod(M::Bronze, Tip, Tip + FVector(5, Branch * 8, 17), 4, Lower, P::Taper, F::ServiceTool);
            }
            else if (bBone)
                Rod(M::Iron, Tip, Tip + FVector(-13, 0, -7), 6, Lower, P::Taper, F::ServiceTool);
            else
                Add(bOrc ? P::BeveledBlock : P::Ellipsoid, bOrc ? M::Iron : M::Hemp, Tip,
                    bOrc ? FVector(28, 14, 14) : FVector(13, 13, 21), Lower);
        }
        if (Side < 0 && bMerc && Style != S::BerserkerGreatsword && (bProxy || Style != S::BerserkerDualAxes))
        {
            const bool bShield = Style == S::BerserkerSwordShield || Style == S::BerserkerAxeShield;
            FRegimentAncientFigure Equipment;
            if (bShield)
            {
                Part(Equipment, P::Disc, M::Wood, {0, 0, 0}, {57, 57, 6}, FRotator(0, 0, 90));
                Part(Equipment, P::Ring, M::Iron, {0, -3, 0}, {58, 58, 5}, FRotator(0, 0, 90));
                Part(Equipment, P::Ellipsoid, M::Bronze, {0, -5, 0}, {16, 9, 16});
            }
            else AddMercenaryWeapon(Equipment, Style == S::BerserkerDualAxes, false);
            const FTransform Grip = Style == S::BerserkerDualAxes
                ? FTransform(RegimentDualAxePose(0., true).GetRotation(), Palm)
                : FTransform(FRotator(bShield ? 0. : -27., 0, bShield ? 0. : -18.), Palm);
            for (const auto& Piece : Equipment.Parts)
            {
                const auto T = Piece.Transform * Grip;
                Part(Model, Piece.Primitive, Piece.Material, T.GetLocation(), T.GetScale3D(), T.Rotator(), F::OffhandEquipment);
                Model.Parts.Last().Anchor = Lower;
            }
        }
    }
    return Model;
}

#include "RegimentBansrotFigures.inl"

FRegimentAncientFigure FantasyDress(FantasyFigure Style, bool bProxy)
{
    if (IsMercenaryOrCrew(Style)) return MercenaryOrCrewDress(Style, bProxy);
    if (RegimentBansrotFigure(Style)) return BansrotDress(Style, bProxy);
    const auto Role = FantasyRole(Style);
    switch (FantasyFigureArmy(Style))
    {
    case FantasyFigure::OrcSword:
        return OrcDress(Style, Role, bProxy);
    case FantasyFigure::ElfSword:
        return Style == FantasyFigure::ElfSorceress ? TimeSorceressDress(bProxy) : BuildElvenDress(Style, bProxy);
    default:
        if (RegimentZombieFigure(Style))
        {
            const bool bPlague = Role == FFantasyRole::PlagueZombie;
            return RegimentCrawlingZombie(Style) ? CrawlingZombieDress(bPlague, bProxy) : ZombieDress(bPlague);
        }
        return BuildCrownGraveDress(Style, bProxy);
    }
}
}

FRegimentAncientFigure BuildRegimentElfTimeSkiff()
{
    auto Hull = TimeSorceressSkiff();
    // A continuous deep keel meets the upturned bow. Outboard vanes leave the caster's stance clear.
    Part(Hull, P::Ellipsoid, M::Seafoam, {-2, 0, -16}, {183, 70, 29});
    Part(Hull, P::Ellipsoid, M::Navy, {0, 0, -25}, {160, 43, 23});
    Part(Hull, P::Ellipsoid, M::Bronze, {-3, 0, -32}, {133, 16, 11});
    Bar(Hull, M::Seafoam, {67, 0, -16}, {102, 0, 15}, 23, P::Frustum);
    Bar(Hull, M::Ivory, {99, 0, 11}, {108, 0, 43}, 14, P::Frustum);
    Part(Hull, P::Taper, M::Bronze, {106, 0, 45}, {12, 12, 16}, FRotator(-23, 0, 0));
    for (double Side : {-1., 1.})
    {
        const FVector Bow(100, Side * 4, 17), Rail(49, Side * 29, -7);
        Bar(Hull, M::Ivory, Rail, Bow, 9, P::Frustum);
        Bar(Hull, M::Seafoam, {-52, Side * 24, -10}, {-91, Side * 21, 17}, 18, P::Frustum);
        Bar(Hull, M::Bronze, {-79, Side * 21, 7}, {-99, Side * 23, 27}, 7, P::Taper);
        for (int32 Fin = 0; Fin < 3; ++Fin)
        {
            const FVector Root(-8. - 19 * Fin, Side * (28. - Fin), -13);
            const FVector Tip = Root + FVector(-36., Side * (13. - Fin), 7. + 4 * Fin);
            const FRotator Turn = FRotationMatrix::MakeFromZ(Tip - Root).Rotator();
            Part(Hull, P::Taper, Fin == 1 ? M::Seafoam : M::Ivory, (Root + Tip) * .5,
                {12, 19, (Tip - Root).Size()}, Turn);
        }
    }
    FRegimentAncientFigure Scaled;
    Scaled.bGenerateSimplifiedLod = true;
    AppendScaledParts(Scaled, Hull, FVector(3.0));
    return Scaled;
}

static bool WearsRomanHelmet(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    return Style == S::Legionary || Style == S::Auxiliary || Style == S::RomanCavalry;
}

FRegimentAncientFigure BuildRegimentHistoricalDress(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    if (IsFantasyFigure(Style))
        return FantasyDress(Style, false);
    if (IsSengokuFigure(Style))
        return SengokuDress(Style, false);
    if (IsRefreshedFigure(Style))
        return RefreshedDress(Style, false);
    FRegimentAncientFigure Model;
    const auto Add = [&](P Shape, M Surface, FVector At, FVector Size, FRotator Rotation = FRotator::ZeroRotator,
        F Feature = F::None)
    {
        Part(Model, Shape, Surface, At, Size, Rotation, Feature);
    };
    const auto Helmet = [&](M Metal, bool bCrest)
    {
        if (WearsRomanHelmet(Style))
        {
            // The broad lower edge sits over the forehead. The cheek and neck
            // plates overlap that edge but leave the front of the face open.
            Add(P::HelmetDome, Metal, {0, 0, 161}, {40, 37, 14});
            Add(P::Disc, Metal, {1, 0, 155}, {44, 39, 3});
            Add(P::BeveledBlock, Metal, {-15, 0, 150}, {18, 38, 9}, FRotator(14, 0, 0));
            for (double Side : {-1., 1.})
                Add(P::BeveledBlock, Metal, {1, Side * 15, 145}, {16, 5, 23}, FRotator(-10, 0, Side * 6));
            if (bCrest)
                Add(P::Ellipsoid, M::Paint, {-2, 0, 172}, {35, 8, 14}, FRotator(-7, 0, 0));
            for (auto& Piece : Model.Parts)
                Piece.Anchor = ERegimentFigureAnchor::Head;
            return;
        }
        const double Seat = Style == S::Hoplite ? 4. : 0.;
        Add(P::Ellipsoid, Metal, {Seat - 2, 0, 157}, {37, 34, 27});
        Add(P::BeveledBlock, Metal, {Seat - 15, 0, 144}, {23, 37, 7}, FRotator(-13, 0, 0));
        for (double Side : {-1., 1.})
            Add(P::BeveledBlock, Metal, {Seat + 1, Side * 13, 144}, {18, 8, 21}, FRotator(-15, 0, Side * 13));
        if (bCrest)
            Add(P::Ellipsoid, M::Paint, {Seat - 4, 0, 174}, {38, 9, 17}, FRotator(-12, 0, 0));
        FitHeadgear(Model, 0);
    };
    const auto SoftCap = [&](M Cloth, bool bBowCap)
    {
        const FVector Seat(bBowCap ? 4. : Style == S::Sparabara ? 4. : 0., 0., bBowCap ? -3. : 0.);
        Add(P::Ellipsoid, Cloth, FVector(-3, 0, 155) + Seat, {36, 35, 23});
        Add(P::Taper, Cloth, FVector(-6, 0, 167) + Seat, {32, 30, 26}, FRotator(-29, 0, 0));
        Add(P::BeveledBlock, Cloth, FVector(-12, 0, 145) + Seat, {15, 33, 25});
        FitHeadgear(Model, 0, 150. + Seat.Z);
    };

    switch (Style)
    {
    case S::None:
        return Model;
    case S::Legionary:
        Helmet(M::Iron, false);
        Add(P::BeveledBlock, M::Iron, {0, 0, 108}, {39, 51, 43});
        for (double Z : {89., 98., 107., 116.})
            Add(P::BeveledBlock, M::Iron, {0, 0, Z}, {41, 53, 7});
        for (double Y : {-20., 20.})
        {
            Add(P::BeveledBlock, M::Iron, {0, Y, 125}, {39, 18, 8});
            Model.Parts.Last().Anchor = Y < 0 ? ERegimentFigureAnchor::LeftShoulder : ERegimentFigureAnchor::RightShoulder;
        }
        Add(P::BeveledBlock, M::Leather, {0, 0, 84}, {40, 49, 7});
        for (double Y : {-15., -5., 5., 15.})
            Add(P::Block, M::Leather, {21, Y, 72}, {5, 6, 24}, FRotator(8, 0, 0));
        return Model;
    case S::Auxiliary:
    case S::RomanCavalry:
        Helmet(Style == S::RomanCavalry ? M::Bronze : M::Iron, Style == S::RomanCavalry);
        Add(P::BeveledBlock, M::Iron, {0, 0, 103}, {37, 50, 49});
        Add(P::BeveledBlock, M::GreyWool, {-3, 0, 113}, {39, 52, 25});
        Add(P::BeveledBlock, M::Leather, {0, 0, 84}, {41, 53, 7});
        if (Style == S::RomanCavalry)
            Add(P::BeveledBlock, M::Paint, {-16, 0, 110}, {16, 34, 36}, FRotator(-12, 0, 0));
        return Model;
    case S::Hoplite:
    case S::Sarissa:
        Helmet(M::Bronze, true);
        if (Style == S::Hoplite)
        {
            Add(P::BeveledBlock, M::Bronze, {20, 0, 149}, {7, 5, 19});
            Model.Parts.Last().Anchor = ERegimentFigureAnchor::Head;
            Add(P::BeveledBlock, M::Bronze, {0, 0, 107}, {41, 52, 46});
        }
        else
        {
            Add(P::BeveledBlock, M::Linen, {0, 0, 107}, {42, 53, 48});
            for (double Y : {-11., 11.})
                Add(P::BeveledBlock, M::Ochre, {19, Y, 114}, {5, 8, 36});
        }
        for (double Y : {-15., -5., 5., 15.})
            Add(P::BeveledBlock, M::Linen, {21, Y, 80}, {5, 7, 22}, FRotator(9, 0, 0));
        return Model;
    case S::Companion:
        // Boeotian helmet with a projecting brim and an unshielded lance arm.
        Add(P::Disc, M::Bronze, {0, 0, 153}, {51, 47, 7}, FRotator(-8, 0, 0));
        Add(P::Ellipsoid, M::Bronze, {-2, 0, 162}, {33, 34, 25});
        FitHeadgear(Model, 0);
        Add(P::BeveledBlock, M::Linen, {0, 0, 108}, {45, 54, 50});
        Add(P::BeveledBlock, M::Paint, {-17, 0, 110}, {20, 45, 56}, FRotator(-15, 0, 0));
        Add(P::Disc, M::Bronze, {22, -14, 120}, {11, 11, 4}, FRotator(90, 0, 0));
        return Model;
    case S::Sparabara:
    case S::PersianArcher:
        SoftCap(Style == S::PersianArcher ? M::Ochre : M::Paint, Style == S::PersianArcher);
        Add(P::BeveledBlock, M::Paint, {0, 0, 104}, {40, 52, 51});
        Add(P::BeveledBlock, M::Ochre, {0, 0, 84}, {42, 53, 8});
        Bar(Model, M::Ochre, {22, -21, 124}, {22, 20, 90}, 5);
        if (Style == S::PersianArcher)
        {
            Bar(Model, M::Leather, {-24, 15, 82}, {-30, -18, 141}, 16, P::Disc, F::Quiver);
            for (double Y : {-21., -17., -13.})
                Bar(Model, M::Wood, {-29, Y, 133}, {-32, Y - 4, 153}, 3);
        }
        return Model;
    case S::Numidian:
        Add(P::Ellipsoid, M::Dark, {-5, 0, 154}, {32, 31, 19});
        Add(P::Disc, M::Linen, {-2, 0, 157}, {34, 34, 7});
        FitHeadgear(Model, 0);
        Add(P::BeveledBlock, M::Linen, {0, 0, 106}, {38, 50, 51});
        Bar(Model, M::Leather, {20, -19, 124}, {19, 20, 89}, 5);
        return Model;
    case S::LooseBow:
    case S::LooseSling:
    case S::LooseJavelin:
        if (Style == S::LooseSling)
        {
            Add(P::Disc, M::Linen, {0, 0, 156}, {34, 35, 8});
            FitHeadgear(Model, 0);
        }
        else
            SoftCap(Style == S::LooseJavelin ? M::Linen : M::Paint, Style == S::LooseBow);
        Add(P::BeveledBlock, M::Linen, {0, 0, 103}, {37, 47, 43});
        Add(P::BeveledBlock, M::Paint, {0, 0, 88}, {39, 48, 7});
        if (Style == S::LooseJavelin)
            for (double Y : {-16., -10.})
                Bar(Model, M::Wood, {-21, Y + 15, 72}, {-24, Y, 161}, 4, P::Disc);
        return Model;
    default:
        break;
    }

    const bool bRussian = Style == S::RussianLine || Style == S::RussianGrenadier || Style == S::RussianJaeger;
    const bool bBritish = Style == S::BritishLine || Style == S::BritishGrenadier ||
        Style == S::BritishLight || Style == S::Highlander;
    const M Coat = bRussian ? M::Green : bBritish ? M::Scarlet : M::Navy;
    const bool bLight = Style == S::Chasseur || Style == S::RussianJaeger || Style == S::BritishLight;
    const bool bGrenadier = Style == S::Grenadier || Style == S::RussianGrenadier || Style == S::BritishGrenadier;
    const bool bOldGuard = Style == S::OldGuard;
    const bool bHighlander = Style == S::Highlander;
    const bool bTallShako = Style == S::YoungGuard || bGrenadier;
    if (bOldGuard || bHighlander)
    {
        Add(P::Frustum, M::Dark, {-2, 0, bOldGuard ? 178.0 : 167.0},
            {39, 42, bOldGuard ? 54.0 : 34.0});
        Add(P::Ellipsoid, M::Dark, {-3, 0, bOldGuard ? 200.0 : 181.0}, {39, 41, 19});
        Add(P::BeveledBlock, bOldGuard ? M::Bronze : M::TartanStripe, {18, 0, bOldGuard ? 172.0 : 155.0},
            {6, 25, bOldGuard ? 20.0 : 7.0});
        Add(P::Ellipsoid, bOldGuard ? M::Scarlet : M::Ivory, {-3, -21, bOldGuard ? 207.0 : 182.0},
            {10, 11, bOldGuard ? 30.0 : 22.0}, FRotator(-14, 0, 0));
    }
    else
    {
        Add(P::Frustum, M::Dark, {0, 0, bTallShako ? 170.0 : 164.0}, {37, 37, bTallShako ? 33.0 : 25.0});
        Add(P::Disc, M::Dark, {14, 0, 153}, {31, 37, 5}, FRotator(-8, 0, 0));
        Add(P::BeveledBlock, M::Bronze, {16, 0, 166}, {6, 13, 12});
        const M Plume = bLight ? M::Green : Style == S::BritishGrenadier ? M::Ivory
            : bGrenadier || Style == S::YoungGuard ? M::Scarlet : bBritish ? M::Ivory : M::Ochre;
        const double PlumeHeight = Style == S::RussianGrenadier ? 32.0 : bGrenadier ? 22.0 : bLight ? 16.0 : 10.0;
        Add(P::Ellipsoid, Plume, {6, -10, (bTallShako ? 185.0 : 176.0) + PlumeHeight * .35},
            {11, 11, PlumeHeight});
        if (Style == S::Chasseur)
            Add(P::Ellipsoid, M::Ochre, {7, -10, 189}, {8, 9, 8});
        if (Style == S::BritishLine)
            Add(P::Ellipsoid, M::Scarlet, {6, -10, 177}, {11, 11, 7});
    }
    FitHeadgear(Model, 0);
    Add(P::BeveledBlock, Coat, {0, 0, 107}, {42, 54, 48});
    Add(P::BeveledBlock, bBritish ? M::Dark : M::Scarlet, {5, 0, 130}, {31, 40, 9});
    if (!bBritish && !bRussian)
        Add(P::BeveledBlock, bLight ? M::Navy : M::Ivory, {22, 0, 113}, {5, 24, 30});
    const M Straps = bLight && bRussian ? M::Dark : M::Linen;
    Bar(Model, Straps, {25, -18, 127}, {25, 19, 90}, 6);
    if (!bRussian)
        Bar(Model, Straps, {25, 18, 127}, {25, -19, 90}, 6);
    if (bGrenadier || bOldGuard || bLight)
        for (double Y : {-25., 25.})
        {
            Add(P::BeveledBlock, bLight ? M::Green : M::Scarlet, {1, Y, 126}, {30, 13, 7});
            Model.Parts.Last().Anchor = Y < 0 ? ERegimentFigureAnchor::LeftShoulder : ERegimentFigureAnchor::RightShoulder;
        }
    if (bRussian)
    {
        Bar(Model, M::GreyWool, {28, -25, 134}, {26, 24, 88}, 17, P::Disc, F::Greatcoat);
        Add(P::Disc, M::GreyWool, {-1, -23, 133}, {19, 20, 25}, FRotator(71, 0, 0));
        Bar(Model, M::GreyWool, {-22, -24, 131}, {-23, 22, 89}, 15, P::Disc);
    }
    if (bHighlander)
    {
        Add(P::Frustum, M::Tartan, {0, 0, 72}, {45, 61, 39}, FRotator(180, 0, 0), F::Kilt);
        for (double Z : {59., 72., 85.})
            Add(P::Disc, M::TartanStripe, {0, 0, Z},
                {42 + (72 - Z) * .27, 57 + (72 - Z) * .4, 4}, FRotator::ZeroRotator, F::Kilt);
        for (double Y : {-14., 0., 14.})
            Add(P::BeveledBlock, M::TartanStripe, {19, Y, 71}, {5, 3, 33}, FRotator(-9, 0, 0), F::Kilt);
        Add(P::BeveledBlock, M::Linen, {23, 0, 74}, {13, 19, 24});
    }
    return Model;
}

double RegimentHistoricalSeatOffset(ERegimentHistoricalFigure Style)
{
    return RegimentHistoricalRiderTack(Style).Seat.Z - SengokuProxyPelvisHeight;
}

FRegimentRiderTack RegimentHistoricalRiderTack(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    if (IsFantasyFigure(Style) && IsHistoricalRider(Style))
    {
        const auto Base = FantasyStyle(FantasyFigureArmy(Style), FFantasyRole::Rider);
        if (const auto Tack = RegimentFantasyMountTack(Base))
            return *Tack;
    }
    if (Style == S::SengokuCavalry)
        return {{-5, 0, RegimentSengokuSaddleHeight}, {11, 29, 110}};
    if (Style == S::Numidian)
        return {{-5, 0, 119}, {11, 28, 59}};
    if (Style == S::CamelRider)
        return {{-20, 0, 173}, {1, 34, 128}};
    if (const auto Proportions = HistoricalMountProportions(Style))
        return {FVector(-8, 0, 141) * Proportions->Scale, FVector(13, 31, 96) * Proportions->Scale};
    if (UsesClassicalHorseBarrel(Style))
        return {{-5, 0, 136}, {11, 29, 98}};
    if (Style >= S::WesternMail && IsHistoricalRider(Style))
        return {{-4, 0, 124}, {11, 28, 86}};
    return {};
}

FRegimentAncientFigure RegimentHistoricalDressSegment(const FRegimentAncientFigure& Dress, ERegimentFigureAnchor Anchor)
{
    FRegimentAncientFigure Segment;
    for (const auto& Piece : Dress.Parts)
        if (Piece.Anchor == Anchor)
        {
            Segment.Parts.Add(Piece);
            Segment.Bounds += FBox(FVector(-.5), FVector(.5)).TransformBy(Piece.Transform);
        }
    return Segment;
}

FRegimentAncientFigure BuildRegimentAdjutantKit()
{
    FRegimentAncientFigure Model;
    Bar(Model, M::Leather, {-18, -24, 131}, {5, 38, 86}, 7.0);
    Bar(Model, M::Ochre, {28, -24, 131}, {11, 42, 86}, 8.0, P::BeveledBlock);
    Part(Model, P::BeveledBlock, M::Leather, {-2, 33, 89}, {35, 21, 37}, FRotator(5, -11, 0), F::DispatchSatchel);
    Part(Model, P::BeveledBlock, M::Ochre, {0, 44, 99}, {34, 6, 15}, FRotator(5, -11, 0));
    Part(Model, P::Disc, M::Bronze, {10, 48, 96}, {9, 9, 3}, FRotator(0, 0, 90));
    Bar(Model, M::Linen, {-19, 36, 99}, {16, 34, 113}, 12.0, P::Disc);
    Bar(Model, M::Scarlet, {-3, 35, 105}, {5, 35, 109}, 12.5, P::Disc);
    Part(Model, P::BeveledBlock, M::GreyWool, {-26, 1, 107}, {19, 33, 22}, FRotator(-10, 0, 10));
    return Model;
}

FRegimentAncientFigure BuildRegimentLeaderKit(bool bGeneral)
{
    FRegimentAncientFigure Model;
    const M Binding = bGeneral ? M::Bronze : M::Ochre;
    Part(Model, P::BeveledBlock, M::Paint, {-22, 0, 118},
        bGeneral ? FVector(19, 60, 28) : FVector(15, 50, 20), FRotator(-15, 0, 0));
    for (double Side : {-1., 1.})
    {
        const FVector Shoulder(-10, Side * (bGeneral ? 29.0 : 23.0), 130);
        Part(Model, P::BeveledBlock, M::Paint, Shoulder,
            bGeneral ? FVector(40, 19, 13) : FVector(30, 12, 8), FRotator(-4, 0, Side * 21));
        Bar(Model, Binding, Shoulder + FVector(0, 0, -5), {26, Side * 11, 117}, 4.0, P::Disc);
    }
    Part(Model, P::Disc, Binding, {27, 0, 118}, {bGeneral ? 15. : 9., bGeneral ? 15. : 9., 4},
        FRotator(90, 0, 0));
    if (bGeneral)
        Part(Model, P::BeveledBlock, M::Paint, {-28, 0, 92}, {15, 53, 46}, FRotator(-14, 0, 0));
    return Model;
}

bool RegimentHistoricalHasCustomFace(ERegimentHistoricalFigure Dress)
{
    using S = ERegimentHistoricalFigure;
    if (!IsFantasyFigure(Dress))
        return false;
    const auto Army = FantasyFigureArmy(Dress);
    return Army == S::GraveSword || Army == S::OrcSword || Dress == S::ElfSorceress ||
        IsMercenaryOrCrew(Dress) || RegimentBansrotFigure(Dress);
}

bool RegimentOrcSkinFigure(ERegimentHistoricalFigure Style)
{
    return IsFantasyFigure(Style) && FantasyFigureArmy(Style) == ERegimentHistoricalFigure::OrcSword &&
        Style != ERegimentHistoricalFigure::OrcTroll;
}

bool RegimentHeadgearCoversFace(ERegimentHistoricalFigure Dress, ERegimentEraVisual Visual)
{
    using S = ERegimentHistoricalFigure;
    if (RegimentHistoricalHasCustomFace(Dress))
        return true;
    return IsCrownPlateKnight(Dress) || Dress == S::MedievalKnight || Dress == S::LivonianKnight || Dress == S::GothicPlate ||
        Dress == S::LateKnight || (Dress == S::None && Visual == ERegimentEraVisual::Undead);
}

ERegimentCostumeFace RegimentCostumeFaceStyle(ERegimentHistoricalFigure Dress, ERegimentEraVisual Visual)
{
    if (WearsRomanHelmet(Dress))
        return ERegimentCostumeFace::Roman;
    return RegimentHeadgearCoversFace(Dress, Visual) ? ERegimentCostumeFace::Covered : ERegimentCostumeFace::Open;
}

FRegimentAncientFigure BuildRegimentCostumeFace(ERegimentCostumeFace Style)
{
    FRegimentAncientFigure Model;
    if (Style == ERegimentCostumeFace::Covered)
    {
        AddClosedHelmetCoif(Model);
        return Model;
    }
    // The Hide slot is recolored per soldier. Keep eyes and hair in separate, opaque sections.
    Part(Model, P::BeveledBlock, M::Hide, {0, 0, 122}, {24, 23, 31});
    const bool bRoman = Style == ERegimentCostumeFace::Roman;
    AddSquareFace(Model, FTransform(FVector(2, 0, 145)), M::Hide, M::Ivory, F::None, bRoman ? 7. : 0.);
    // The helmet brim begins at 153.5 cm. Retain the nape below the rim
    // without pushing rectangular corners through either polygonal dome LOD.
    Part(Model, P::BeveledBlock, M::Dark, {-10, 0, bRoman ? 145.5 : 150.}, {11, 28, bRoman ? 14. : 23.});
    Part(Model, P::Block, M::Leather, {17, 0, 137}, {2, 8, 1.6});
    for (double Side : {-1.0, 1.0})
    {
        Part(Model, P::Ellipsoid, M::Hide, {0, Side * 13, 144}, {11, 6, 15});
        Part(Model, P::BeveledBlock, M::Dark, {-1, Side * 13, bRoman ? 148. : 150.}, {7, 3, bRoman ? 8. : 12.});
        Part(Model, P::Block, M::Leather, {17.25, Side * 6.2, 152}, {1.8, 7.3, 1.4}, FRotator(0, 0, Side * 5));
    }
    return Model;
}

FRegimentAncientFigure BuildRegimentHistoricalTack(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    FRegimentAncientFigure Model;
    if (Style == S::CamelRider)
    {
        Part(Model, P::BeveledBlock, M::Paint, {-20, 0, 156}, {76, 62, 16}, FRotator(6, 0, 0));
        Part(Model, P::BeveledBlock, M::Leather, {-20, 0, 169}, {53, 42, 10});
        for (const double Side : {-1., 1.})
        {
            Part(Model, P::BeveledBlock, M::Paint, {-23, Side * 30, 144}, {68, 9, 29});
            Bar(Model, M::Leather, {99, Side * 11, 197}, {1, Side * 23, 172}, 2.4, P::BeveledBlock, F::Reins);
            Bar(Model, M::Leather, {2, Side * 27, 159}, {1, Side * 33, 129}, 3.2);
            Part(Model, P::BeveledBlock, M::Leather, {1, Side * 34, 127}, {17, 8, 4});
        }
        return Model;
    }
    if (const auto Proportions = HistoricalMountProportions(Style); Proportions && Style != S::SengokuCavalry)
    {
        FRegimentAncientFigure Tack;
        if (Style == S::Numidian)
            Part(Tack, P::Disc, M::Leather, {53, 0, 132}, {42, 38, 5}, FRotator(29, 0, 0));
        else
        {
            const bool bBarded = Style == S::LivonianKnight;
            const bool bCossack = Style == S::CossackRider;
            const M Blanket = bBarded ? M::Ivory : bCossack ? M::GreyWool : M::Paint;
            Part(Tack, P::BeveledBlock, Blanket, {-13, 0, 125},
                bBarded ? FVector(110, 57, 13) : FVector(66, 54, 12));
            Part(Tack, P::BeveledBlock, M::Leather, {-8, 0, 134}, {48, 40, 13});
            for (double Side : {-1., 1.})
            {
                const double Y = Side * 26.0;
                Part(Tack, P::BeveledBlock, Blanket, {-18, Y, bBarded ? 95.0 : 113.0},
                    bBarded ? FVector(109, 9, 62) : FVector(63, 8, 26));
                if (bBarded)
                {
                    Part(Tack, P::BeveledBlock, M::Scarlet, {-24, Y + Side * 5, 97}, {28, 4, 5});
                    Part(Tack, P::BeveledBlock, M::Scarlet, {-24, Y + Side * 5, 97}, {6, 4, 31});
                    Part(Tack, P::BeveledBlock, M::Iron, {47, Y, 105}, {22, 12, 48}, FRotator(-22, 0, 0));
                }
                else
                    Part(Tack, P::BeveledBlock, bCossack ? M::Leather : M::Linen,
                        {-18, Y + Side * 4, 101}, {60, 4, 5});
                Bar(Tack, M::Leather, {72, Side * 16, 157}, {2, Side * 22, 139}, 3, P::BeveledBlock);
                Bar(Tack, M::Leather, {4, Side * 24, 129}, {12, Side * 30, 88}, 3.5);
                Part(Tack, P::BeveledBlock, M::Iron, {14, Side * 31, 87}, {15, 8, 5});
            }
            if (bBarded)
            {
                Part(Tack, P::Ellipsoid, M::Iron, {54, 0, 111}, {34, 56, 52}, FRotator(-17, 0, 0));
                Part(Tack, P::BeveledBlock, M::Iron, {82, 0, 170}, {34, 27, 37}, FRotator(-27, 0, 0));
                Part(Tack, P::BeveledBlock, M::Bronze, {88, 0, 176}, {22, 6, 30}, FRotator(-27, 0, 0));
            }
        }
        AppendScaledParts(Model, Tack, Proportions->Scale);
        return Model;
    }
    if (Style == S::RomanCavalry || Style == S::Companion)
        Part(Model, P::Disc, M::Leather, {41, 0, 132}, {28, 37, 6}, FRotator(-25, 0, 0));
    if (Style == S::RomanCavalry || Style == S::Companion)
    {
        Part(Model, P::BeveledBlock, M::Paint, {-5, 0, 127}, {55, 56, 17});
        for (double Y : {-23., 23.})
            Part(Model, P::BeveledBlock, M::Leather, {-3, Y, 125}, {43, 12, 19});
    }
    if (Style == S::SengokuCavalry)
    {
        Part(Model, P::BeveledBlock, M::Paint, {-5, 0, 127}, {71, 58, 14});
        Part(Model, P::BeveledBlock, M::Leather, {-5, 0, RegimentSengokuSaddleHeight - 4}, {48, 38, 8});
        for (double X : {-24., 21.})
            Part(Model, P::BeveledBlock, M::Dark, {X, 0, RegimentSengokuSaddleHeight}, {10, 47, 14},
                FRotator(X > 0 ? -13 : 13, 0, 0));
        for (double Side : {-1., 1.})
        {
            Bar(Model, M::Leather, {1, Side * 20, 135}, {7, Side * 29, 102}, 4);
            Part(Model, P::BeveledBlock, M::Iron, {11, Side * 29, 100}, {24, 10, 5}, FRotator(7, 0, 0));
        }
    }
    if (IsRefreshedFigure(Style) && IsHistoricalRider(Style))
    {
        const bool bPeriodStirrups = Style >= S::WesternMail;
        const double PadLift = UsesClassicalHorseBarrel(Style) ? 14.0 : 0.0;
        Part(Model, P::BeveledBlock, M::Paint, {-12, 0, 106 + PadLift}, {80, 55, 16});
        Part(Model, P::BeveledBlock, M::Leather, {-4, 0, 115 + PadLift}, {53, 39, 12});
        for (double Side : {-1., 1.})
        {
            Bar(Model, M::Leather, {56, Side * 12, 127}, {4, Side * 21, 123}, 3.5);
            Part(Model, P::BeveledBlock, M::Leather, {-18, Side * 21, 102}, {39, 12, 24});
            if (bPeriodStirrups)
            {
                Bar(Model, M::Leather, {4, Side * 24, 108}, {9, Side * 27, 78}, 4);
                Part(Model, P::BeveledBlock, M::Iron, {11, Side * 27, 77}, {14, 9, 5});
            }
            if (Style == S::Cataphract)
                for (double Z : {84., 96., 108.})
                    Part(Model, P::BeveledBlock, M::Iron, {-9, Side * 25, Z}, {92, 9, 12});
        }
        if (Style == S::Cataphract)
            Part(Model, P::BeveledBlock, M::Iron, {67, 0, 137}, {24, 22, 38}, FRotator(-23, 0, 0));
    }
    return Model;
}

FRegimentAncientFigure BuildRegimentHistoricalMount(ERegimentHistoricalFigure Style, bool bFlying)
{
    FRegimentAncientFigure Model;
    if (IsFantasyFigure(Style) && IsHistoricalRider(Style))
    {
        const auto Base = FantasyStyle(FantasyFigureArmy(Style), FFantasyRole::Rider);
        Model = BuildRegimentFantasyMount(Base, bFlying);
        if (Model.Parts.IsEmpty())
        {
            Model = BuildRegimentHistoricalTack(ERegimentHistoricalFigure::MedievalKnight);
            FRegimentAncientFigure HorseBody;
            Horse(HorseBody, FVector::ZeroVector, M::Hide, 6, false);
            AppendScaledParts(Model, HorseBody, FVector(.72, 1, .89));
        }
        return Model;
    }
    if (Style == ERegimentHistoricalFigure::CamelRider)
    {
        Part(Model, P::Ellipsoid, M::Ochre, {-4, 0, 118}, {156, 56, 70});
        Part(Model, P::Ellipsoid, M::Ochre, {-20, 0, 144}, {83, 49, 57});
        Bar(Model, M::Ochre, {53, 0, 122}, {82, 0, 166}, 32, P::Ellipsoid, F::HorseNeck);
        Bar(Model, M::Ochre, {77, 0, 158}, {80, 0, 197}, 22, P::Ellipsoid, F::HorseNeck);
        Part(Model, P::Ellipsoid, M::Ochre, {89, 0, 198}, {47, 29, 28}, FRotator(-8, 0, 0), F::HorseHead);
        Part(Model, P::Ellipsoid, M::Leather, {110, 0, 192}, {29, 25, 16}, FRotator(-8, 0, 0));
        Bar(Model, M::Ochre, {-77, 0, 133}, {-92, 0, 85}, 8, P::Ellipsoid);
        Part(Model, P::Ellipsoid, M::Leather, {-92, 0, 84}, {11, 9, 20});
        for (const double Side : {-1., 1.})
        {
            const double Y = Side * 20.0;
            Part(Model, P::Ellipsoid, M::Ochre, {77, Side * 13, 213}, {12, 8, 15},
                FRotator(-20, 0, Side * 20), F::Ear);
            Part(Model, P::Ellipsoid, M::Dark, {94, Side * 12.5, 204}, {5, 3, 5});
            const FVector FrontKnee(50 + Side * 6, Y, 60);
            const FVector RearKnee(-67 + Side * 6, Y, 62);
            const FVector FrontFoot(50 + Side * 14, Y, 5);
            const FVector RearFoot(-59 + Side * 15, Y, 5);
            Bar(Model, M::Ochre, {51, Y, 110}, FrontKnee, 17, P::Ellipsoid);
            Bar(Model, M::Ochre, FrontKnee, FrontFoot, 11);
            Bar(Model, M::Ochre, {-57, Y, 110}, RearKnee, 19, P::Ellipsoid);
            Bar(Model, M::Ochre, RearKnee, RearFoot, 11);
            Part(Model, P::Ellipsoid, M::Leather, FrontFoot + FVector(3, 0, 1), {20, 13, 12});
            Part(Model, P::Ellipsoid, M::Leather, RearFoot + FVector(3, 0, 1), {20, 13, 12});
        }
        auto Tack = BuildRegimentHistoricalTack(Style);
        Model.Bounds += Tack.Bounds;
        Model.Parts.Append(MoveTemp(Tack.Parts));
        return Model;
    }
    if (const auto Proportions = HistoricalMountProportions(Style); Proportions || UsesClassicalHorseBarrel(Style))
    {
        FRegimentAncientFigure HorseBody;
        Horse(HorseBody, FVector::ZeroVector, M::Hide, 6, false);
        AppendScaledParts(Model, HorseBody, Proportions ? Proportions->Scale : FVector(.72, 1, 1));
        const auto Tack = BuildRegimentHistoricalTack(Style);
        Model.Bounds += Tack.Bounds;
        Model.Parts.Append(Tack.Parts);
    }
    return Model;
}

static FRegimentAncientFigure HistoricalProxy(ERegimentHistoricalFigure Style, bool bDismounted,
    ERegimentSarissaRank Sarissa = ERegimentSarissaRank::None, bool bFlying = false,
    const FRegimentInstrumentHold* Hold = nullptr, const FRegimentAncientFigure* Instrument = nullptr)
{
    using S = ERegimentHistoricalFigure;
    const bool bSengoku = IsSengokuFigure(Style);
    const bool bRefreshed = IsRefreshedFigure(Style);
    const bool bFantasy = IsFantasyFigure(Style);
    auto Model = bFantasy ? FantasyDress(Style, true) : bSengoku ? SengokuDress(Style, true) :
        bRefreshed ? RefreshedDress(Style, true) : BuildRegimentHistoricalDress(Style);
    if (Model.Parts.IsEmpty() && !Hold)
        return Model;
    Model.bSimplified = true;
    if (RegimentCrawlingZombie(Style) || Style == S::ElfSorceress || Style == S::OrcTroll ||
        IsMercenaryOrCrew(Style) || RegimentBansrotFigure(Style))
        return Model;
    const bool bElf = bFantasy && FantasyFigureArmy(Style) == S::ElfSword;
    const bool bMounted = !bDismounted && IsHistoricalRider(Style);
    const auto Tack = RegimentHistoricalRiderTack(Style);
    const double RideHeight = bMounted ? RegimentHistoricalSeatOffset(Style) : 0.0;
    const double RiderX = bMounted ? Tack.Seat.X : 0.0;
    if (bMounted)
    {
        const FVector RiderOffset(RiderX, 0, RideHeight);
        for (auto& Piece : Model.Parts)
            Piece.Transform.AddToTranslation(RiderOffset);
        Model.Bounds = Model.Bounds.ShiftBy(RiderOffset);
        auto Mount = BuildRegimentHistoricalMount(Style, bFlying);
        if (Mount.Parts.IsEmpty())
        {
            Mount = BuildRegimentHistoricalTack(Style);
            FRegimentAncientFigure HorseBody;
            Horse(HorseBody, FVector::ZeroVector, M::Hide, 6, false);
            AppendScaledParts(Mount, HorseBody, FVector(.72, 1, .89));
        }
        Model.Bounds += Mount.Bounds;
        Model.Parts.Append(MoveTemp(Mount.Parts));
    }
    const FVector ShoulderCenter(RiderX, 0, 123 + RideHeight);
    FTransform WindPose;
    if (Hold)
    {
        WindPose = Hold->FromShoulders * FTransform(ShoulderCenter);
        for (const auto& Piece : Instrument->Parts)
        {
            const auto Pose = Piece.Transform * WindPose;
            Part(Model, Piece.Primitive, Piece.Material, Pose.GetLocation(), Pose.GetScale3D(), Pose.Rotator(), Piece.Feature);
        }
    }
    const bool bKilt = Style == S::Highlander;
    const bool bCrownPlate = IsCrownPlateKnight(Style);
    const bool bSkeletonArcher = RegimentSkeletonArcher(Style);
    const M Coat = bElf ? ElvenTunic(FantasyRole(Style), Style) :
        RegimentZombieFigure(Style) ? M::GreyWool : bCrownPlate ? M::Iron :
        bFantasy || bSengoku || bRefreshed ? M::Paint : Style >= S::BritishLine ? M::Scarlet : Style >= S::RussianLine ? M::Green :
        Style >= S::Fusilier ? M::Navy : Style == S::Numidian ? M::Linen : M::Paint;
    const bool bBareLegs = bKilt || Style == S::Numidian;
    const M Hands = bCrownPlate ? M::Iron : bFantasy && FantasyFigureArmy(Style) == S::OrcSword
        ? M::OrcSkin :
        RegimentZombieFigure(Style) ? M::ZombieSkin :
        bFantasy && FantasyFigureArmy(Style) == S::GraveSword ? M::Ivory : M::Skin;
    const M Trousers = bCrownPlate ? M::Iron : bFantasy || bSengoku || bRefreshed ? M::Dark : bBareLegs ? M::Skin
        : Style >= S::Fusilier ? M::Linen : M::Paint;
    if (!bSkeletonArcher && !bElf)
        Part(Model, P::BeveledBlock, Coat, {RiderX, 0, 89 + RideHeight}, {32, 43, 64});
    if (!RegimentHistoricalHasCustomFace(Style))
    {
        if (RegimentHeadgearCoversFace(Style, ERegimentEraVisual::Classic))
            AddClosedHelmetCoif(Model, {RiderX, 0, RideHeight});
        else
        {
            Part(Model, P::BeveledBlock, M::Skin, {RiderX, 0, 123 + RideHeight}, {24, 23, 30});
            const double CrownTrim = WearsRomanHelmet(Style) ? 5. : 0.;
            Part(Model, P::BeveledBlock, M::Skin, {2 + RiderX, 0, 144 + RideHeight - .5 * CrownTrim},
                {27, 26, 27. - CrownTrim});
        }
    }
    for (double Side : {-1., 1.})
    {
        if (Hold)
        {
            const FVector Shoulder = ShoulderCenter + FVector(0, 22 * Side, 0);
            const FVector Grip = WindPose.TransformPosition(Side < 0. ? Hold->LeftGrip : Hold->RightGrip);
            const auto Arm = SolveRegimentLimb(Shoulder, Grip, 29., 25., FVector(0, Side, -1.));
            Bar(Model, Coat, Shoulder, Arm.Joint, 14., P::BeveledBlock);
            Bar(Model, Coat, Arm.Joint, Arm.End, 11., P::BeveledBlock);
            Part(Model, P::BeveledBlock, Hands, Arm.End, {12, 12, 13});
        }
        else if (Style == S::Sarissa && Side > 0.0 && Sarissa != ERegimentSarissaRank::None)
        {
            const auto Arm = SolveRegimentLimb(RegimentSarissaProxyShoulder,
                RegimentSarissaProxyShoulder + RegimentSarissaStance(Sarissa).HandOffset, 29.0, 25.0, -FVector::UpVector);
            Bar(Model, Coat, RegimentSarissaProxyShoulder, Arm.Joint, 14.0, P::BeveledBlock);
            Bar(Model, Coat, Arm.Joint, Arm.End, 12.0, P::BeveledBlock);
            Part(Model, P::BeveledBlock, M::Skin, Arm.End, {13, 13, 15});
        }
        else if (bSkeletonArcher)
        {
            const FVector Offset(RiderX, 0, RideHeight);
            const FVector Elbow(10, Side * 22, 105);
            const FVector Hand(20, Side * 24, 93);
            Bar(Model, M::Ivory, Offset + FVector(0, Side * 17, 119), Offset + Elbow, 9, P::BeveledBlock);
            Bar(Model, M::Ivory, Offset + Elbow, Offset + Hand, 8, P::BeveledBlock);
            Part(Model, P::BeveledBlock, M::Ivory, Offset + Hand, {10, 10, 11});
        }
        else if (bElf)
        {
            Part(Model, P::ElfTunic, Coat, {6 + RiderX, Side * 24.7, 114 + RideHeight}, {16.5, 15.0, 27.0},
                FRotator(-23, 0, Side * -9.));
            Part(Model, P::ElfTunic, M::Leather, {14 + RiderX, Side * 28, 102 + RideHeight}, {12, 12, 19},
                FRotator(-25, 0, Side * -5.));
            Part(Model, P::Ellipsoid, Hands, RegimentElvenProxyGrip(Side < 0.) + FVector(RiderX, 0, RideHeight),
                {10.5, 10.5, 13});
        }
        else
        {
            Part(Model, P::BeveledBlock, Coat, {9 + RiderX, Side * 26, 110 + RideHeight}, {22, 14, 35}, FRotator(-22, 0, 0));
            Part(Model, P::BeveledBlock, Hands, {19 + RiderX, Side * 29, 93 + RideHeight}, {13, 13, 17});
        }
        if (bMounted)
        {
            const FVector Hip = Tack.Seat + FVector(0, Side * 13, 0);
            FVector Ankle = Tack.RightAnkle;
            Ankle.Y *= Side;
            const auto Leg = SolveRegimentLimb(Hip, Ankle, 39, 38, FVector::ForwardVector);
            const auto Thigh = Side < 0 ? ERegimentFigureAnchor::LeftThigh : ERegimentFigureAnchor::RightThigh;
            const auto Shin = Side < 0 ? ERegimentFigureAnchor::LeftShin : ERegimentFigureAnchor::RightShin;
            const FQuat Turn = FQuat::FindBetweenNormals(-FVector::UpVector, (Leg.Joint - Hip).GetSafeNormal());
            const FQuat ShinTurn = FQuat::FindBetweenNormals(-FVector::UpVector, (Leg.End - Leg.Joint).GetSafeNormal());
            const FVector StandingKnee(RiderX, Side * 12.0, RideHeight + 40.0);
            for (auto& Piece : Model.Parts)
            {
                if (Piece.Anchor == Thigh)
                {
                    const auto Offset = Piece.Transform.GetLocation() - Hip;
                    Piece.Transform.SetLocation(Hip + Turn.RotateVector(Offset));
                    Piece.Transform.SetRotation((Turn * Piece.Transform.GetRotation()).GetNormalized());
                    Model.Bounds += FBox(FVector(-.5), FVector(.5)).TransformBy(Piece.Transform);
                }
                else if (bElf && Piece.Anchor == Shin)
                {
                    Piece.Transform.SetLocation(Leg.Joint + ShinTurn.RotateVector(Piece.Transform.GetLocation() - StandingKnee));
                    Piece.Transform.SetRotation((ShinTurn * Piece.Transform.GetRotation()).GetNormalized());
                    Model.Bounds += FBox(FVector(-.5), FVector(.5)).TransformBy(Piece.Transform);
                }
            }
            Bar(Model, bSkeletonArcher ? M::Ivory : Trousers, Hip, Leg.Joint, bSkeletonArcher ? 11. : 17., P::BeveledBlock);
            const M Foot = bElf ? M::Leather : bCrownPlate ? M::Iron : Style == S::Numidian ? M::Skin : M::Dark;
            Bar(Model, bSkeletonArcher ? M::Ivory : Foot, Leg.Joint, Leg.End, bSkeletonArcher ? 10. : 14., P::BeveledBlock);
            Part(Model, bElf ? P::Ellipsoid : P::BeveledBlock, Foot, Leg.End + FVector(4, 0, -4), {23, 16, 12});
        }
        else if (bSkeletonArcher)
        {
            Part(Model, P::BeveledBlock, M::Ivory, {1, Side * 11, 40}, {9, 10, 53});
            Part(Model, P::BeveledBlock, M::Leather, {4, Side * 11, 8}, {20, 12, 12});
        }
        else if (bElf)
        {
            Part(Model, P::ElfTunic, Trousers, {0, Side * 11.8, 48}, {17.2, 17.2, 48});
            Part(Model, P::Ellipsoid, M::Leather, {4, Side * 12, 5.2}, {23, 15.5, 10.4},
                FRotator(0, Side * 5., 0));
        }
        else
        {
            Part(Model, P::BeveledBlock, Trousers, {bMounted ? 12.0 : 0.0, Side * (bMounted ? 23.0 : 12.0), 38 + RideHeight},
                {18, 17, bMounted ? 48.0 : 55.0}, FRotator(bMounted ? -22.0 : 0.0, 0, 0));
            Part(Model, P::BeveledBlock, Style == S::Numidian ? M::Skin : M::Dark,
                {bMounted ? 13.0 : 3.0, Side * (bMounted ? 25.0 : 12.0), (bMounted ? 25.0 : 15.0) + RideHeight},
                {22, 17, bKilt ? 30.0 : 27.0});
        }
    }
    if (bFantasy && FantasyFigureArmy(Style) == S::OrcSword)
        AddOrcLimbs(Model, true, false, bMounted ? &Tack : nullptr, RideHeight);
    return Model;
}

FRegimentAncientFigure BuildRegimentHistoricalProxy(ERegimentHistoricalFigure Style, ERegimentSarissaRank Sarissa,
    bool bFlying)
{
    return HistoricalProxy(Style, false, Sarissa, bFlying);
}

FRegimentAncientFigure BuildRegimentAncientMusicianProxy(ERegimentHistoricalFigure Style,
    const FRegimentInstrumentHold& Hold, const FRegimentAncientFigure& Instrument)
{
    return HistoricalProxy(Style, false, ERegimentSarissaRank::None, false, &Hold, &Instrument);
}

bool RegimentUsesStyledFallen(ERegimentHistoricalFigure Style)
{
    return RegimentBansrotFigure(Style) || RegimentFantasyMageFigure(Style) || (IsFantasyFigure(Style) &&
        FantasyFigureArmy(Style) == FantasyFigure::GraveSword);
}

bool RegimentUsesHorseCoat(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    // Camels and authored fantasy creatures have their own fixed materials.
    return Style != S::CamelRider && (!IsFantasyFigure(Style) || FantasyFigureArmy(Style) == S::CrownSword);
}

FRegimentAncientFigure BuildRegimentArchivedFallen(bool bMounted, ERegimentHistoricalFigure Style)
{
    FRegimentAncientFigure Model;
    Model.bGenerateSimplifiedLod = true;
    if (RegimentUsesStyledFallen(Style))
    {
        Model.bFaded = true;
        const auto LayDown = [&](const FRegimentAncientFigure& Figure, const FVector& Offset, const FRotator& Rotation, double Scale)
        {
            const FTransform Pose = RegimentGroundedFallenPose(Figure.Bounds, Offset, Rotation.Quaternion(), FVector(Scale));
            for (const auto& Piece : Figure.Parts)
            {
                const FTransform Posed = Piece.Transform * Pose;
                Part(Model, Piece.Primitive, Piece.Material, Posed.GetLocation(), Posed.GetScale3D(), Posed.Rotator(), Piece.Feature);
            }
        };
        LayDown(HistoricalProxy(Style, true), {0., bMounted ? 80. : 0., 0.}, FRotator(-88, 8, 14),
            RegimentHistoricalFigureStature(Style));
        if (bMounted)
            LayDown(BuildRegimentFallenMount(Style), {0, -32, 0}, FRotator(0, 10, -85), 1.);
        return Model;
    }
    const FVector Offset(0, bMounted ? 70.0 : 0.0, 0);
    const auto Limb = [&](M Material, FVector Start, FVector End, double Width)
    {
        Bar(Model, Material, Offset + Start, Offset + End, Width);
    };
    Part(Model, P::BeveledBlock, M::Paint, Offset + FVector(16, 0, 15), {65, 41, 28}, FRotator(0, -4, 0));
    Part(Model, P::BeveledBlock, M::Dark, Offset + FVector(-19, 0, 12), {25, 36, 22});
    Part(Model, P::Ellipsoid, M::Hide, Offset + FVector(58, 0, 14), {28, 24, 25});
    Limb(M::Paint, {40, -17, 15}, {18, -38, 11}, 16);
    Limb(M::Paint, {32, 19, 14}, {51, 35, 10}, 16);
    Limb(M::Dark, {-22, -9, 12}, {-49, -19, 11}, 18);
    Limb(M::Dark, {-49, -19, 11}, {-81, -18, 9}, 16);
    Limb(M::Dark, {-22, 10, 12}, {-51, 21, 17}, 18);
    Limb(M::Dark, {-51, 21, 17}, {-79, 32, 9}, 15);
    Part(Model, P::Block, M::Leather, Offset + FVector(-87, -18, 8), {18, 16, 13});
    Part(Model, P::Block, M::Leather, Offset + FVector(-84, 34, 8), {17, 16, 13});

    if (bMounted)
    {
        // Bay isolates the coat from the rider's leather boots, face and dark saddle.
        const bool bHorse = RegimentUsesHorseCoat(Style);
        const M Coat = bHorse ? M::Bay : M::Leather;
        Part(Model, P::Ellipsoid, Coat, {-23, -25, 26}, {132, 61, 50}, FRotator(0, 13, 0));
        Part(Model, P::Ellipsoid, Coat, {48, -30, 20}, {61, 37, 37}, FRotator(0, -23, 0));
        Part(Model, P::BeveledBlock, bHorse ? Coat : M::Hide, {82, -45, 16}, {42, 27, 24}, FRotator(0, -24, 0));
        Part(Model, P::BeveledBlock, M::Dark, {-26, -28, 47}, {36, 48, 10}, FRotator(0, 13, 0));
        for (const double X : {-68.0, 18.0})
        {
            Bar(Model, Coat, {X, -2, 20}, {X - 18, 43, 9}, 14);
            Bar(Model, Coat, {X - 11, -9, 18}, {X + 9, 38, 8}, 11);
        }
    }
    return Model;
}

FRegimentAncientFigure BuildRegimentFallenBody(ERegimentHistoricalFigure Style, bool bFallbackFaceCovered)
{
    if (RegimentCrawlingZombie(Style))
        Style = Style == FantasyFigure::GravePlagueZombieCrawler ? FantasyFigure::GravePlagueZombie : FantasyFigure::GraveZombie;
    auto Model = HistoricalProxy(Style, true);
    Model.bFaded = RegimentUsesStyledFallen(Style);
    if (Model.Parts.IsEmpty())
    {
        Model = BuildRegimentCostumeFace(bFallbackFaceCovered ? ERegimentCostumeFace::Covered : ERegimentCostumeFace::Open);
        Part(Model, P::BeveledBlock, M::Paint, {0, 0, 101}, {33, 46, 53}, FRotator(-3, 0, 0));
        Part(Model, P::BeveledBlock, M::Leather, {1, 0, 78}, {37, 46, 8});
        for (double Side : {-1.0, 1.0})
        {
            const FVector Elbow(-5, Side * 31, 93);
            const FVector Wrist(12, Side * 39, 75 + Side * 5);
            Bar(Model, M::Paint, {2, Side * 22, 123}, Elbow, 18, P::BeveledBlock);
            Bar(Model, M::Paint, Elbow, Wrist, 14, P::BeveledBlock);
            Part(Model, P::Ellipsoid, M::Hide, Wrist, {14, 13, 15});
            const FVector Knee(8 * Side, Side * 15, 40);
            const FVector Ankle(-4 * Side, Side * 16, 12);
            Bar(Model, M::Paint, {0, Side * 11, 75}, Knee, 19, P::BeveledBlock);
            Bar(Model, M::Dark, Knee, Ankle, 15, P::BeveledBlock);
            Part(Model, P::BeveledBlock, M::Leather, Ankle + FVector(6, 0, -4), {24, 16, 15});
        }
    }
    for (auto& Piece : Model.Parts)
        if (Piece.Material == M::Skin)
            Piece.Material = M::Hide;
    Model.bSimplified = true;
    return Model;
}

FRegimentAncientFigure BuildRegimentFallenBody(ERegimentHistoricalFigure Style)
{
    return BuildRegimentFallenBody(Style, false);
}

FRegimentAncientFigure BuildRegimentFallenMount(ERegimentHistoricalFigure Style)
{
    auto Model = BuildRegimentHistoricalMount(Style);
    if (Model.Parts.IsEmpty())
    {
        Model = BuildRegimentHistoricalTack(Style);
        FRegimentAncientFigure HorseBody;
        Horse(HorseBody, FVector::ZeroVector, M::Hide, 6, false);
        AppendScaledParts(Model, HorseBody, FVector(.72, 1, .89));
    }
    Model.bSimplified = true;
    return Model;
}

FRegimentAncientFigure BuildRegimentFallenEquipment(ERegimentFallenEquipment Equipment)
{
    using E = ERegimentFallenEquipment;
    using W = battle::RangedWeapon;
    if (Equipment == E::Bow)
        return BuildRegimentLooseWeapon(W::Bow);
    if (Equipment == E::Javelin)
        return BuildRegimentLooseWeapon(W::Javelin);
    if (Equipment == E::Sling)
        return BuildRegimentLooseWeapon(W::Sling);
    FRegimentAncientFigure Model;
    Model.bSimplified = true;
    switch (Equipment)
    {
    case E::Blade: case E::Dagger:
    {
        const double Blade = Equipment == E::Dagger ? 28.0 : 62.0;
        Part(Model, P::Disc, M::Leather, {0, 0, -10}, {8, 8, 18});
        Part(Model, P::BeveledBlock, M::Bronze, {0, 0, 0}, {19, 6, 5});
        Part(Model, P::BeveledBlock, M::Iron, {0, 0, Blade * .48}, {9, 4, Blade * .93});
        Part(Model, P::Taper, M::Iron, {0, 0, Blade}, {9, 4, 11});
        break;
    }
    case E::Polearm:
        Part(Model, P::Disc, M::Wood, {0, 0, 2}, {5.5, 5.5, RegimentFallenPikeModelLength - 18.0});
        Part(Model, P::Taper, M::Iron, {0, 0, 122.5}, {12, 8, 17.5});
        break;
    case E::Crossbow:
        Part(Model, P::BeveledBlock, M::Wood, {0, 0, 5}, {9, 10, 92});
        for (double Side : {-1.0, 1.0})
        {
            Bar(Model, M::Iron, {0, 0, 35}, {0, Side * 31, 18}, 5.0);
            Bar(Model, M::Linen, {0, Side * 31, 18}, {0, 0, 13}, 1.8);
        }
        break;
    case E::Musket:
        Part(Model, P::BeveledBlock, M::Wood, {0, 0, -11}, {8, 13, 102});
        Part(Model, P::Disc, M::Iron, {4, 0, 30}, {5.0, 5.0, 89});
        Part(Model, P::BeveledBlock, M::Wood, {0, 0, -56}, {12, 17, 27}, FRotator(5, 0, 0));
        break;
    case E::Staff:
        Part(Model, P::Disc, M::Wood, {0, 0, 0}, {7, 7, 146});
        Part(Model, P::Ellipsoid, M::Paint, {0, 0, 73}, {23, 22, 25});
        break;
    case E::Standard:
        Part(Model, P::Disc, M::Wood, {0, 0, 0}, {5.5, 5.5, 173});
        Part(Model, P::BeveledBlock, M::Paint, {0, 27, 58}, {3.5, 55, 53}, FRotator(0, 0, -12));
        Part(Model, P::BeveledBlock, M::Bronze, {0, 27, 32}, {4, 55, 5}, FRotator(0, 0, -12));
        Part(Model, P::Taper, M::Bronze, {0, 0, 90}, {13, 13, 20});
        break;
    default:
        break;
    }
    return Model;
}

FRegimentAncientFigure BuildRegimentSengokuWeapon(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    FRegimentAncientFigure Model;
    if (Style == S::SengokuArcher)
    {
        // The asymmetric limbs meet at the hand, about one third of the way up the bow.
        const FVector Limbs[] = {{-18, 0, -57}, {-5, 0, -41}, {0, 0, -17}, {0, 0, 17},
            {5, 0, 58}, {0, 0, 96}, {-23, 0, 123}};
        for (int32 Segment = 1; Segment < UE_ARRAY_COUNT(Limbs); ++Segment)
            Bar(Model, M::Wood, Limbs[Segment - 1], Limbs[Segment], Segment == 3 ? 4.5 : 3.2);
        Bar(Model, M::Linen, Limbs[0], Limbs[UE_ARRAY_COUNT(Limbs) - 1], 1.35);
        Bar(Model, M::Dark, {0, 0, -8}, {0, 0, 8}, 5.3, P::Disc);
    }
    else if (Style == S::SengokuArquebusier)
    {
        Bar(Model, M::Iron, {0, 0, 4}, {94, 0, 4}, 5.5, P::Disc);
        Bar(Model, M::Wood, {-12, 0, -1}, {72, 0, -1}, 7.0, P::BeveledBlock);
        Bar(Model, M::Wood, {-35, 0, -11}, {-12, 0, -1}, 9, P::BeveledBlock);
        Part(Model, P::BeveledBlock, M::Bronze, {8, 4, 4}, {14, 3, 7}, FRotator::ZeroRotator, F::Matchlock);
        Part(Model, P::Disc, M::Dark, {92, 0, 4}, {7, 7, 7}, FRotator(90, 0, 0));
    }
    else if (Style == S::SengokuSamurai)
    {
        Bar(Model, M::Iron, {0, 0, 12}, {4, 0, 47}, 3, P::BeveledBlock);
        Bar(Model, M::Iron, {4, 0, 47}, {14, 0, 81}, 3, P::BeveledBlock);
        Bar(Model, M::Iron, {14, 0, 81}, {18, 0, 90}, 3, P::Taper);
        Bar(Model, M::Dark, {0, 0, -15}, {0, 0, 12}, 5, P::Disc);
        Part(Model, P::Disc, M::Bronze, {0, 0, 12}, {11, 10, 3});
    }
    return Model;
}

bool RegimentFantasyMountedLance(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    return Style == S::CrownRider || Style == S::CrownVeteranLanceRider || Style == S::CrownLightLanceRider;
}

bool RegimentUsesFantasyBow(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    switch (Style)
    {
    case S::GraveBow: case S::GraveBowRider:
    case S::OrcBow: case S::OrcVeteranBow:
    case S::ElfBow: case S::ElfVeteranBow: case S::ElfBowRider:
        return true;
    default:
        return false;
    }
}

FRegimentAncientFigure BuildRegimentFantasyWeapon(ERegimentHistoricalFigure Style)
{
    using S = ERegimentHistoricalFigure;
    FRegimentAncientFigure Model;
    if (RegimentBansrotFigure(Style))
        return BansrotWeapon(Style);
    if (!IsFantasyFigure(Style))
        return Model;
    if (IsMercenaryOrCrew(Style))
    {
        if (Style < S::RoyalArtilleryCrew)
            AddMercenaryWeapon(Model, Style == S::BerserkerDualAxes || Style == S::BerserkerAxeShield,
                Style == S::BerserkerGreatsword);
        return Model;
    }
    switch (Style)
    {
    case S::GraveZombieDagger:
    case S::GravePlagueZombieDagger:
        Bar(Model, M::Leather, {0, 0, -10}, {0, 0, 8}, 6, P::Disc);
        Part(Model, P::BeveledBlock, M::Bronze, {0, 0, 7}, {6, 14, 4}, FRotator(0, 0, -10));
        Part(Model, P::BeveledBlock, M::Iron, {0, -1, 21}, {4, 10, 28}, FRotator(0, 0, -6));
        Part(Model, P::Taper, M::Iron, {0, 2, 36}, {3, 8, 10}, FRotator(0, 0, -22));
        return Model;
    case S::GraveZombieFlail:
    case S::GravePlagueZombieFlail:
        Bar(Model, M::Wood, {0, 0, -11}, {0, 0, 31}, 7, P::BeveledBlock);
        Part(Model, P::Disc, M::Leather, {0, 0, 0}, {8, 8, 15});
        for (int32 Link = 0; Link < 3; ++Link)
            Part(Model, P::Ring, M::Iron, {0, 4. + Link * 5., 33. - Link * 2.}, {8, 8, 2},
                FRotator(0, 90. * (Link % 2), 90));
        Part(Model, P::BeveledBlock, M::Iron, {0, 20, 26}, {13, 14, 12}, FRotator(0, 10, -12));
        return Model;
    case S::GraveZombieBoard:
    case S::GravePlagueZombieBoard:
        Bar(Model, M::Leather, {0, 0, -9}, {0, 0, 9}, 6, P::Disc);
        Part(Model, P::BeveledBlock, M::Wood, {0, 1, 28}, {7, 21, 44}, FRotator(0, 0, 7));
        Part(Model, P::Taper, M::Wood, {1, -3, 51}, {6, 12, 14}, FRotator(0, 0, -15));
        Part(Model, P::BeveledBlock, M::Iron, {4, 2, 35}, {2, 23, 5}, FRotator(0, 0, -8));
        return Model;
    default: break;
    }

    const auto Role = FantasyRole(Style);
    const bool bHalberd = Role == FFantasyRole::Halberd || Role == FFantasyRole::VeteranHalberd;
    const bool bVeteran = IsFantasyVeteranRole(Role);
    const auto Army = FantasyFigureArmy(Style);
    const bool bOrc = Army == FantasyFigure::OrcSword;
    const bool bLance = RegimentFantasyMountedLance(Style);
    const bool bSpear = Role == FFantasyRole::Spear || Role == FFantasyRole::VeteranSpear;
    if (Style == S::GraveMage || Style == S::GraveMageUncloaked || Style == S::GraveMountedNecromancer)
        return BuildGraveMageStaff();
    if (Style == S::ElfSorceress)
        return TimeSorceressStaff();
    if (bOrc && RegimentFantasyMageFigure(Style))
        return BuildOrcShamanStaff(Style);
    if (RegimentUsesFantasyBow(Style))
    {
        if (Army == FantasyFigure::ElfSword)
            return BuildElvenBow();
        const double LimbLength = bOrc ? 2.5 : 1.0;
        const double LimbThickness = bOrc ? 1.45 : 1.0;
        const double Reflex = bOrc ? 2.8 : 1.0;
        const double NockX = -7 * Reflex;
        for (const double Side : {-1., 1.})
        {
            const FVector Handle(0, 0, 0);
            const FVector Shoulder(8 * Reflex, 0, Side * 25 * LimbLength);
            const FVector Tip(5 * Reflex, 0, Side * 45 * LimbLength);
            const FVector Nock(NockX, 0, Side * 57 * LimbLength);
            Bar(Model, M::Wood, Handle, Shoulder, 4.1 * LimbThickness, P::Disc);
            Bar(Model, M::Wood, Shoulder, Tip, 3.2 * LimbThickness, P::Disc);
            if (bOrc)
            {
                const FVector HornBend(NockX - 7., 0, Side * 53. * LimbLength);
                Bar(Model, M::Ivory, Tip, HornBend, 3.8, P::Disc);
                Bar(Model, M::Ivory, HornBend, Nock, 3.1, P::Disc);
                const FVector Backing = FMath::Lerp(Shoulder, Tip, .93);
                Bar(Model, M::Chestnut, Backing, Tip, 5.6, P::Disc);
            }
            else
                Bar(Model, M::Ivory, Tip, Nock, 2.4 * LimbThickness, P::Disc);
        }
        Bar(Model, M::Linen, {NockX, 0, -57 * LimbLength}, {NockX, 0, 57 * LimbLength}, bOrc ? 1.25 : .8, P::Disc);
        Bar(Model, M::Leather, {0, 0, -8}, {0, 0, 8}, bOrc ? 7. : 5., P::Disc);
        return Model;
    }
    if (RegimentFantasyMageFigure(Style))
    {
        Bar(Model, M::Wood, {0, 0, -55}, {0, 0, 89}, 5, P::Disc);
        if (Style == S::CrownThunderMage)
        {
            Bar(Model, M::Iron, {0, 0, 83}, {0, -11, 104}, 5, P::Disc);
            Bar(Model, M::Iron, {0, -11, 104}, {0, 9, 104}, 5, P::Disc);
            Bar(Model, M::Ivory, {0, 9, 104}, {0, 1, 125}, 5, P::Taper);
        }
        else if (Style == S::CrownAbsoluteMage)
        {
            Part(Model, P::Ring, M::Iron, {0, 0, 103}, {5, 23, 24}, FRotator(90, 0, 0));
            Part(Model, P::Ellipsoid, M::Ivory, {0, 0, 103}, {10, 10, 12});
        }
        else
        {
            for (double Side : {-1., 1.})
                Bar(Model, M::Bronze, {0, 0, 83}, {0, Side * 13, 105}, 4, P::Taper);
            Part(Model, P::Ellipsoid, M::Ochre, {0, 0, 106}, {17, 15, 23});
        }
    }
    else if (bHalberd || bSpear || bLance)
    {
        constexpr double Butt = -70.0;
        constexpr double HeadOffset = 9.0;
        constexpr double HeadHeight = 27.0;
        double Tip = bLance ? (Role == FFantasyRole::LightLanceRider ? 127. : 145.) : bHalberd ? 112. : 133.;
        if (Style == S::ElfSpear)
        {
            Model.bGenerateSimplifiedLod = true;
            Part(Model, P::Disc, M::Wood, {0, 0, (Butt + Tip) * .5}, {3.8, 3.8, Tip - Butt});
            Part(Model, P::Disc, M::ElfGold, {0, 0, Tip - 3}, {4.7, 4.7, 9.0});
            Part(Model, P::ElfBlade, M::ElfSteel, {0, 0, Tip + 9}, {2.6, 8.5, 23});
            return Model;
        }
        if (bSpear && Army == FantasyFigure::GraveSword)
            Tip = RegimentHistoricalSpearLength(Style) + Butt - HeadOffset - HeadHeight * .5;
        Bar(Model, M::Wood, {0, 0, Butt}, {0, 0, Tip}, bLance ? 6.0 : 4.5, P::Disc);
        Part(Model, P::Taper, bVeteran ? M::Bronze : M::Iron, {0, 0, Tip + HeadOffset}, {4.5, 14, HeadHeight});
        if (bLance && bVeteran)
            Part(Model, P::Taper, M::Paint, {0, 10, Tip - 23}, {4, 21, 34}, FRotator(0, 0, 19));
        if (bHalberd)
        {
            Part(Model, P::BeveledBlock, M::Iron, {0, bOrc ? 13. : 9.5, Tip - 7},
                {4, bOrc ? 29. : 22., 23}, FRotator(0, 0, bOrc ? -28 : -16));
            Bar(Model, M::Iron, {0, -3, Tip - 4}, {0, -13, Tip - 10}, 5, P::Taper);
            if (bOrc)
                Bar(Model, M::Iron, {0, 21, Tip - 8}, {0, 26, Tip - 28}, 5, P::Taper);
            else
                Bar(Model, M::Iron, {0, 20, Tip - 14}, {0, 20, Tip + 4}, 2.5);
        }
        else if (bOrc && bSpear)
        {
            Bar(Model, M::Iron, {0, 0, Tip - 3}, {0, 13, Tip - 6}, 4.5, P::BeveledBlock);
            Bar(Model, M::Iron, {0, 13, Tip - 6}, {0, 16, Tip - 18}, 4.5, P::Taper);
        }
    }
    else if (Style == S::OrcChief)
    {
        Bar(Model, M::Wood, {0, 0, -23}, {0, 0, 81}, 7.5, P::Disc);
        Bar(Model, M::Leather, {0, 0, -9}, {0, 0, 14}, 9., P::Disc);
        Part(Model, P::BeveledBlock, M::Dark, {0, 0, 63}, {14, 14, 25});
        Part(Model, P::BeveledBlock, M::Iron, {0, 21, 65}, {7, 37, 38}, FRotator(0, 0, -15));
        Part(Model, P::Taper, M::Iron, {0, 38, 72}, {5, 28, 44}, FRotator(0, 0, -28));
        Bar(Model, M::Iron, {0, -1, 68}, {0, -19, 62}, 11, P::Taper);
    }
    else if (Role == FFantasyRole::Troll)
    {
        Bar(Model, M::Wood, {0, 0, -19}, {0, 0, 42}, 9., P::Disc);
        for (const double Z : {-8., -2., 4., 10.})
            Part(Model, P::Disc, M::Leather, {0, 0, Z}, {10, 10, 5}, FRotator(0, 0, 7));
        Bar(Model, M::Wood, {0, 0, 31}, {-4, 1, 75}, 15., P::Disc);
        Part(Model, P::Ellipsoid, M::Wood, {-7, 2, 80}, {26, 23, 58}, FRotator(9, 0, 4));
        Part(Model, P::Ellipsoid, M::Wood, {2, -4, 83}, {16, 14, 25}, FRotator(-31, 0, 8));
        Bar(Model, M::Chestnut, {-4, 9, 58}, {-17, 8, 99}, 7.5, P::BeveledBlock);
        Bar(Model, M::Dark, {9, -6, 78}, {5, -10, 104}, 5., P::BeveledBlock);
        Part(Model, P::Disc, M::Iron, {-7, 2, 66}, {27, 24, 6}, FRotator(9, 0, 4));
        for (double Side : {-1., 1.})
            Part(Model, P::BeveledBlock, M::Bronze, {-8, 13 * Side, 66}, {8, 7, 8}, FRotator(8, 0, Side * 17));
    }
    else if (Style == S::ElfSword || Style == S::ElfSwordMail || Style == S::ElfVeteranSword || Style == S::ElfWarden)
    {
        Model.bGenerateSimplifiedLod = true;
        Part(Model, P::ElfBlade, M::ElfSteel, {0, 0, 45}, {2.2, 5.2, 76});
        Part(Model, P::BeveledBlock, M::ElfGold, {0, 0, 8}, {4.3, 15, 3.6});
        for (const double Side : {-1., 1.})
        {
            Bar(Model, M::ElfGold, {0, 6.5 * Side, 8}, {0, 9.3 * Side, 8.3}, 2.8,
                P::BeveledBlock, F::ElvenFineDetail);
            Bar(Model, M::ElfGold, {0, 8.5 * Side, 8.2}, {0, 12.5 * Side, 10.7}, 2.2,
                P::Taper, F::ElvenFineDetail);
        }
        Part(Model, P::Disc, M::Leather, {0, 0, -3}, {4.5, 4.5, 19.0});
        Part(Model, P::Ellipsoid, M::ElfGold, {0, 0, -14.5}, {5.4, 6.0, 6.0});
    }
    else if (Role == FFantasyRole::Sword || Role == FFantasyRole::VeteranSword ||
        (IsFantasyMountedRole(Role) && !IsFantasyBowRole(Role) && Role != FFantasyRole::CrossbowRider))
    {
        const double Width = bOrc ? 14. : 7.5;
        Part(Model, P::BeveledBlock, M::Iron, {0, 0, 42}, {4, Width, 66});
        Part(Model, P::Taper, M::Iron, {0, bOrc ? 2. : 0., 80}, {4, Width, 14}, FRotator(0, 0, bOrc ? -17 : 0));
        Part(Model, P::BeveledBlock, bVeteran ? M::Bronze : M::Iron, {0, 0, 9}, {7, 23, 5});
        Bar(Model, M::Leather, {0, 0, -15}, {0, 0, 9}, 6, P::Disc);
        Part(Model, P::Ellipsoid, bVeteran ? M::Bronze : M::Iron, {0, 0, -15}, {8, 8, 5});
    }
    return Model;
}

int32 RegimentSengokuBannerVariant(uint64 UnitId)
{
    return int32(RegimentFigureHash(UnitId ^ 0x7b148ba19d48b79full) % RegimentSengokuBannerVariantCount);
}

FRegimentAncientFigure BuildRegimentSengokuBanner(int32 Variant)
{
    // Rectangular cloth on a common back mount, with different lengths of pole and crossarm.
    struct FDimensions { double Width, Height, PoleTop; };
    static constexpr FDimensions Sizes[RegimentSengokuBannerVariantCount] = {
        {26, 54, 222}, {31, 64, 238}, {27, 78, 254}, {39, 62, 242}
    };
    const auto [Width, Height, PoleTop] = Sizes[Variant];
    constexpr double Hoist = 10.0;
    constexpr double PoleX = -34.0;
    const double CenterY = Hoist + Width * .5;
    FRegimentAncientFigure Model;
    Model.bSimplified = true;
    Bar(Model, M::Wood, {-17, Hoist, 93}, {PoleX, Hoist, PoleTop}, 3.5);
    Bar(Model, M::Wood, {PoleX, Hoist - 1, PoleTop}, {PoleX, Hoist + Width + 3, PoleTop}, 3.0);
    Part(Model, P::BeveledBlock, M::Paint, {PoleX, CenterY, PoleTop - 1 - Height * .5},
        {4, Width, Height}, FRotator::ZeroRotator, F::Sashimono);
    const double MonSize = FMath::Min(Width * .47, 17.0);
    for (double X : {PoleX - 2.5, PoleX + 2.5})
        Part(Model, P::Disc, M::Linen, {X, CenterY, PoleTop - Height * .35}, {MonSize, MonSize, 2.6}, FRotator(90, 0, 0));
    return Model;
}

FRegimentAncientFigure BuildRegimentLooseWeapon(battle::RangedWeapon Weapon)
{
    using W = battle::RangedWeapon;
    FRegimentAncientFigure Model;
    if (Weapon == W::Crossbow)
    {
        Part(Model, P::BeveledBlock, M::Wood, {0, 0, 0}, {68, 7, 10});
        Part(Model, P::BeveledBlock, M::Wood, {-25, 0, -3}, {32, 8, 14}, FRotator(-8, 0, 0));
        Part(Model, P::BeveledBlock, M::Iron, {18, 0, 3}, {18, 12, 12});
        Part(Model, P::BeveledBlock, M::Iron, {-2, 0, -7}, {11, 6, 8});
        for (const double Side : {-1., 1.})
        {
            Bar(Model, M::Iron, {21, 0, 3}, {19, Side * 20, 3}, 5.0, P::BeveledBlock);
            Bar(Model, M::Iron, {19, Side * 20, 3}, {11, Side * 29, 3}, 3.5, P::BeveledBlock);
            Bar(Model, M::Linen, {11, Side * 29, 3}, {1, 0, 5}, 1.4);
        }
    }
    else if (Weapon == W::Javelin)
    {
        Bar(Model, M::Wood, {0, 0, -53}, {0, 0, 76}, 5, P::Disc);
        Bar(Model, M::Iron, {0, 0, 74}, {0, 0, 89}, 8, P::Taper);
    }
    else if (Weapon == W::Sling)
    {
        Bar(Model, M::Linen, {0, 0, 0}, {0, -9, 30}, 3);
        Bar(Model, M::Linen, {0, 0, 0}, {2, 12, 27}, 3);
        Bar(Model, M::Leather, {0, -9, 30}, {2, 12, 27}, 8, P::BeveledBlock, F::SlingPouch);
    }
    else if (Weapon == W::Bow)
    {
        for (double Side : {-1., 1.})
        {
            const FVector End(-17, 0, Side * 48);
            Bar(Model, M::Wood, FVector::ZeroVector, {0, 0, Side * 25}, 6);
            Bar(Model, M::Wood, {0, 0, Side * 25}, {-7, 0, Side * 39}, 5);
            Bar(Model, M::Wood, {-7, 0, Side * 39}, End, 4);
            Bar(Model, M::Linen, End, {-16, 0, 0}, 2);
        }
    }
    return Model;
}

double RegimentHistoricalFigureStature(ERegimentHistoricalFigure Style)
{
    if (Style == ERegimentHistoricalFigure::BansrotMarshal)
        return 2.1;
    if (Style == ERegimentHistoricalFigure::OrcChief)
        return 1.22;
    if (Style != ERegimentHistoricalFigure::OrcTroll)
        return 1.0;
    constexpr double TrollHeightInHumanStatures = 2.5;
    constexpr double Crown = TrollSkullCenterZ + TrollSkullHeight * .5;
    return TrollHeightInHumanStatures * RegimentFigureReferenceHeight /
        (Crown * RegimentEraFigureScale(ERegimentEraVisual::Orcish));
}

double RegimentEraFigureScale(ERegimentEraVisual Style)
{
    switch (Style)
    {
    case ERegimentEraVisual::Giant: return 1.62;
    case ERegimentEraVisual::Dwarven: return .81;
    case ERegimentEraVisual::Orcish: return 1.30;
    default: return 1.0;
    }
}

FRegimentAncientFigure BuildRegimentEraHeadgear(ERegimentEraVisual Style)
{
    FRegimentAncientFigure Figure;
    const auto Piece = [&](P Shape, M Surface, FVector At, FVector Size, FRotator Rotation = FRotator::ZeroRotator)
    {
        Part(Figure, Shape, Surface, At, Size, Rotation);
    };
    switch (Style)
    {
    case ERegimentEraVisual::Plate:
        Piece(P::Ellipsoid, M::Iron, {0, 0, 8}, {36, 35, 34});
        Piece(P::BeveledBlock, M::Dark, {16, 0, 4}, {7, 29, 7});
        Piece(P::BeveledBlock, M::Paint, {-5, 0, 25}, {31, 8, 12}, FRotator(17, 0, 0));
        break;
    case ERegimentEraVisual::PikeShot:
        Piece(P::Disc, M::Iron, {0, 0, 5}, {53, 39, 7}, FRotator(-14, 0, 0));
        Piece(P::Ellipsoid, M::Iron, {0, 0, 14}, {35, 33, 29});
        Piece(P::BeveledBlock, M::Bronze, {0, 0, 27}, {33, 6, 9});
        break;
    case ERegimentEraVisual::Eastern:
        Piece(P::Disc, M::Paint, {0, 0, 5}, {40, 39, 13});
        Piece(P::Taper, M::Iron, {0, 0, 22}, {35, 35, 32});
        Piece(P::Ellipsoid, M::Bronze, {0, 0, 40}, {7, 7, 9});
        break;
    case ERegimentEraVisual::Sengoku:
        Piece(P::Ellipsoid, M::Dark, {0, 0, 13}, {39, 38, 32});
        Piece(P::Disc, M::Iron, {-1, 0, 4}, {46, 50, 5});
        for (double Side : {-1.0, 1.0})
        {
            Piece(P::BeveledBlock, M::Paint, {-6, Side * 20, -4}, {28, 10, 20}, FRotator(0, 0, Side * 18));
            Piece(P::Taper, M::Bronze, {13, Side * 11, 24}, {8, 8, 24}, FRotator(-15, 0, Side * 24));
        }
        break;
    case ERegimentEraVisual::Tricorn:
        Piece(P::Disc, M::Dark, {0, 0, 8}, {40, 40, 21});
        for (double Angle : {0.0, 120.0, 240.0})
        {
            const FRotator Turn(0, Angle, 0);
            Piece(P::BeveledBlock, M::Dark, Turn.RotateVector({15, 0, 9}), {16, 34, 15}, Turn);
            Piece(P::BeveledBlock, M::Bronze, Turn.RotateVector({21, 0, 16}), {4, 31, 4}, Turn);
        }
        break;
    case ERegimentEraVisual::Shako:
        Piece(P::Disc, M::Dark, {0, 0, 24}, {33, 33, 42});
        Piece(P::Disc, M::Dark, {14, 0, 4}, {33, 35, 5});
        Piece(P::Disc, M::Bronze, {0, 0, 39}, {34, 34, 4});
        Piece(P::Ellipsoid, M::Paint, {1, 0, 53}, {11, 11, 19});
        break;
    case ERegimentEraVisual::Elven:
        Piece(P::Taper, M::Iron, {-4, 0, 20}, {32, 31, 42}, FRotator(-16, 0, 0));
        for (double Side : {-1.0, 1.0})
            Piece(P::Taper, M::Paint, {-5, Side * 17, 16}, {10, 8, 30}, FRotator(-22, 0, Side * 21));
        break;
    case ERegimentEraVisual::Undead:
        Piece(P::BeveledBlock, M::Ivory, {2, 0, 4}, {31, 31, 28});
        for (double Side : {-1.0, 1.0})
            Piece(P::Block, M::Dark, {18, Side * 8, 5}, {3, 8, 7});
        Piece(P::Disc, M::Iron, {-1, 0, 17}, {32, 34, 8});
        break;
    case ERegimentEraVisual::Dwarven:
        Piece(P::BeveledBlock, M::Bronze, {0, 0, 8}, {43, 43, 27});
        Piece(P::BeveledBlock, M::Paint, {12, 0, -21}, {12, 30, 12});
        Piece(P::BeveledBlock, M::Iron, {0, 0, 25}, {39, 12, 10});
        break;
    case ERegimentEraVisual::Giant:
        Piece(P::BeveledBlock, M::Hide, {-2, 0, 6}, {44, 42, 24});
        Piece(P::Block, M::Bronze, {10, 0, 4}, {27, 38, 6});
        Piece(P::Ellipsoid, M::Iron, {15, 0, 13}, {14, 12, 17});
        break;
    case ERegimentEraVisual::Arcane:
        Piece(P::Disc, M::Paint, {-3, 0, 7}, {55, 55, 7});
        Piece(P::Taper, M::Paint, {-5, 0, 33}, {38, 37, 50}, FRotator(-14, 0, 0));
        Piece(P::Disc, M::Bronze, {-2, 0, 14}, {36, 36, 5});
        break;
    default:
        break;
    }
    FitHeadgear(Figure, 0, 150.0 - RegimentEraHeadgearAnchorHeight,
        RegimentHeadgearCoversFace(ERegimentHistoricalFigure::None, Style));
    return Figure;
}

FRegimentAncientFigure BuildRegimentWingedDemonBody()
{
    FRegimentAncientFigure Body;
    Body.bSimplified = true;
    Part(Body, P::Ellipsoid, M::Dark, {0, 0, 0}, {82, 45, 50}, FRotator(14, 0, 0));
    Part(Body, P::Ellipsoid, M::Paint, {26, 0, 9}, {36, 45, 43});
    Part(Body, P::BeveledBlock, M::Dark, {42, 0, 23}, {37, 34, 36}, FRotator(-14, 0, 0));
    Bar(Body, M::Dark, {-22, 0, -5}, {-59, 0, -13}, 17, P::Taper);
    Bar(Body, M::Paint, {-56, 0, -13}, {-84, 0, 2}, 10, P::Taper);
    for (double Side : {-1., 1.})
    {
        Part(Body, P::BeveledBlock, M::Ivory, {57, Side * 11., 27}, {10, 9, 6}, FRotator(0, 0, Side * 15.));
        Bar(Body, M::Ivory, {39, Side * 11., 35}, {21, Side * 24., 58}, 12, P::Taper);
        Bar(Body, M::Dark, {16, Side * 14., -4}, {34, Side * 30., -23}, 14, P::Ellipsoid);
        Bar(Body, M::Ivory, {34, Side * 30., -23}, {47, Side * 27., -37}, 8, P::Taper);
    }
    return Body;
}

FRegimentAncientFigure BuildRegimentWingedDemonWing(double Side)
{
    FRegimentAncientFigure Wing;
    Wing.bSimplified = true;
    Part(Wing, P::BatMembrane, M::Paint, {-10, Side * 68., 0}, {108, Side * 136., 15});
    const FVector Wrist(44., Side * 53., 1.);
    Bar(Wing, M::Dark, {4, 0, 0}, Wrist, 11., P::Ellipsoid);
    Bar(Wing, M::Dark, Wrist, {-23, Side * 135., 0}, 7., P::Taper);
    Bar(Wing, M::Dark, Wrist, {-61, Side * 109., 0}, 4., P::Taper);
    Bar(Wing, M::Dark, Wrist, {-64, Side * 63., 0}, 4., P::Taper);
    return Wing;
}

FRegimentAncientFigure BuildRegimentSiegeMantlet()
{
    FRegimentAncientFigure Shield;
    Shield.bSimplified = true;
    constexpr double BoardBase = 100. * battle::SiegeMantletBoardBaseM;
    constexpr double BoardTop = 100. * battle::SiegeMantletBoardTopM;
    constexpr double TopVariation[] = {0., 5., 13., 9., 16., 4., 0.};
    constexpr double BoardWidth = 200. * battle::SiegeMantletHalfWidthM / UE_ARRAY_COUNT(TopVariation);
    for (int32 Board = 0; Board < UE_ARRAY_COUNT(TopVariation); ++Board)
    {
        const double Across = BoardWidth * (Board - 3);
        const double Top = BoardTop + TopVariation[Board];
        const auto Tone = Board % 3 == 2 ? M::Chestnut : Board % 3 == 0 ? M::Bay : M::Wood;
        Part(Shield, P::BeveledBlock, Tone, {0, Across, (BoardBase + Top) * .5}, {11, BoardWidth, Top - BoardBase});
    }
    for (double Height : {70., 188.})
    {
        Part(Shield, P::BeveledBlock, M::Wood, {-12, 0, Height}, {14, 228, 15});
        Part(Shield, P::Block, M::Dark, {7, 0, Height}, {4, 225, 7});
        for (double Across : {-96., -48., 0., 48., 96.})
            Part(Shield, P::BeveledBlock, M::Iron, {10, Across, Height}, {4, 5, 5});
    }
    Bar(Shield, M::Wood, {-18, -92, 63}, {-18, 92, 195}, 12, P::BeveledBlock);
    Bar(Shield, M::Iron, {-45, -125, 36}, {-45, 125, 36}, 9, P::Disc);
    for (double Side : {-1., 1.})
    {
        const double Across = 76. * Side;
        Bar(Shield, M::Wood, {4, Across, 41}, {-134, Across, 41}, 16, P::BeveledBlock);
        Bar(Shield, M::Wood, {-13, Across, 149}, {-124, Across, 41}, 15, P::BeveledBlock);
        Bar(Shield, M::Wood, {-124, Across, 43}, {-124, Across, 8}, 16, P::BeveledBlock);
        FieldGunWheel(Shield, {-45, 111. * Side, 36}, Side, 36);
    }
    return Shield;
}

namespace
{
bool HasElfSurface(M Material)
{
    return Material >= M::ElfGold && Material <= M::ElfSteel;
}

// Tile in part space so detailed surfaces follow animated armor, cloth and carried gear.
void MapElfSurface(const FRegimentAncientPart& Part, const FAncientPrimitiveMesh& Geometry,
    const FIntVector& Face, const FVector& Normal, FVector2D (&Out)[3])
{
    constexpr double TileSize = 26.0;
    const FVector Scale = Part.Transform.GetScale3D();
    const int32 Vertices[] = {Face.X, Face.Y, Face.Z};
    const FVector Local[] = {Geometry.Points[Face.X] * Scale, Geometry.Points[Face.Y] * Scale, Geometry.Points[Face.Z] * Scale};
    const int32 RingSides = Geometry.UVRingSides;
    const bool bLoftCap = RingSides > 0 && Face.X / RingSides == Face.Y / RingSides && Face.X / RingSides == Face.Z / RingSides;
    const bool bRevolvedSide = Part.Primitive >= P::Ellipsoid && Part.Primitive <= P::Ring
        && (!FMath::IsNearlyEqual(Local[0].Z, Local[1].Z) || !FMath::IsNearlyEqual(Local[0].Z, Local[2].Z));
    if ((RingSides > 0 && !bLoftCap) || bRevolvedSide)
    {
        constexpr double Turn = 2.0 * UE_DOUBLE_PI;
        const double Circumference = UE_DOUBLE_PI * .5 * (FMath::Abs(Scale.X) + FMath::Abs(Scale.Y));
        // Integer repeats keep an unwrapped azimuth continuous across the wrap seam.
        const double TilesAround = FMath::Max(1, FMath::RoundToInt(Circumference / TileSize));
        const auto AngleAt = [&](int32 Index)
        {
            // Swept lofts use ring columns so recentered and tapered sections keep their orientation.
            return RingSides > 0 ? (Vertices[Index] % RingSides) * Turn / RingSides
                : FMath::Atan2(Local[Index].Y, Local[Index].X);
        };
        const double FirstAngle = AngleAt(0);
        for (int32 Index = 0; Index < 3; ++Index)
        {
            const double Height = RingSides > 0
                ? Geometry.Points[(Vertices[Index] / RingSides) * RingSides].Z * Scale.Z : Local[Index].Z;
            const double Unwrapped = FirstAngle + FMath::FindDeltaAngleRadians(FirstAngle, AngleAt(Index));
            Out[Index] = FVector2D(Unwrapped * TilesAround / Turn, -Height / TileSize);
        }
        return;
    }

    const FVector Projection = Part.Transform.InverseTransformVectorNoScale(Normal).GetAbs();
    for (int32 Index = 0; Index < 3; ++Index)
    {
        const FVector& Point = Local[Index];
        if (bLoftCap || Projection.Z >= FMath::Max(Projection.X, Projection.Y))
            Out[Index] = FVector2D(Point.X, Point.Y) / TileSize;
        else
            Out[Index] = FVector2D(Projection.X >= Projection.Y ? Point.Y : Point.X, -Point.Z) / TileSize;
    }
}
}

UStaticMesh* MakeRegimentAncientMesh(UObject& Owner, const FRegimentAncientFigure& Figure,
    UMaterialInterface* MaterialParent, int32& PaintSlot, int32* TintSlot, ERegimentAncientMaterial TintMaterial)
{
    PaintSlot = INDEX_NONE;
    if (TintSlot)
        *TintSlot = INDEX_NONE;
    if (Figure.Parts.IsEmpty())
        return nullptr;
    auto* Mesh = NewObject<UStaticMesh>(&Owner, NAME_None, RF_Transient);
    UMaterialInterface* ElfSurfaces = nullptr;
    if (Figure.Parts.ContainsByPredicate([](const FRegimentAncientPart& Part) { return HasElfSurface(Part.Material); }))
        ElfSurfaces = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/Battle/Materials/M_RegimentElfSurfaces.M_RegimentElfSurfaces"), nullptr, LOAD_NoWarn | LOAD_Quiet);
    const FColor Colors[] = {FColor(115, 79, 139), FColor(185, 129, 65), FColor(121, 77, 43),
        FColor(86, 48, 37), FColor(238, 220, 174), FColor(103, 111, 121), FColor(41, 39, 40),
        FColor(192, 137, 97), FColor(159, 169, 178), FColor(209, 201, 176), FColor(176, 42, 37), FColor(42, 91, 55),
        FColor(37, 51, 95), FColor(44, 77, 78), FColor(119, 53, 42), FColor(189, 121, 56),
        FColor(109, 106, 98), FColor(177, 130, 72), FColor(110, 62, 34), FColor(143, 72, 38),
        FColor(162, 153, 138), FColor(159, 130, 84), FColor(116, 145, 78), FColor(174, 169, 174), FColor(34, 111, 173), FColor(122, 66, 156), FColor(103, 180, 174), FColor(248, 204, 37),
        FColor(207, 165, 92), FColor(141, 139, 131), FColor(175, 93, 52), FColor(201, 203, 208),
        FColor(179, 177, 152), FColor(100, 105, 88), FColor(55, 53, 51), FColor(156, 118, 63),
        FColor(98, 36, 44), FColor(255, 164, 41)};
    static_assert(UE_ARRAY_COUNT(Colors) == int32(M::Count));
    const auto BuildDescription = [&](FMeshDescription& Description, bool bSimplified, bool bCreateMaterials)
    {
        FStaticMeshAttributes Attributes(Description);
        Attributes.Register();
        auto Positions = Attributes.GetVertexPositions();
        auto Normals = Attributes.GetVertexInstanceNormals();
        auto Tangents = Attributes.GetVertexInstanceTangents();
        auto Signs = Attributes.GetVertexInstanceBinormalSigns();
        auto UVs = Attributes.GetVertexInstanceUVs();
        UVs.SetNumChannels(ElfSurfaces ? 2 : 1);
        auto SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
        TMap<int32, FPolygonGroupID> Groups;
        TMap<P, FAncientPrimitiveMesh> Geometry;
        for (const auto& Part : Figure.Parts)
        {
            if (bSimplified && Part.Feature == F::ElvenFineDetail)
                continue;
            const bool bTextured = ElfSurfaces && HasElfSurface(Part.Material);
            const bool bTint = TintSlot && Part.Material == TintMaterial;
            const bool bSharedSurface = bTextured && !bTint;
            const int32 GroupKey = int32(bSharedSurface ? M::Count : Part.Material);
            if (!Groups.Contains(GroupKey))
            {
                const auto Group = Description.CreatePolygonGroup();
                const FName Name = bSharedSurface ? FName(TEXT("ElfSurfaces"))
                    : FName(*FString::Printf(TEXT("Ancient_%d"), int32(Part.Material)));
                SlotNames[Group] = Name;
                if (bCreateMaterials)
                {
                    UMaterialInterface* Material = bTextured ? ElfSurfaces : nullptr;
                    if (!Material && MaterialParent)
                    {
                        auto* Palette = UMaterialInstanceDynamic::Create(MaterialParent, Mesh);
                        const auto Color = FLinearColor::FromSRGBColor(Colors[int32(Part.Material)]);
                        if (Palette)
                        {
                            Palette->SetVectorParameterValue(TEXT("Color"), Figure.bFaded ? Color.Desaturate(.38f) * .78f : Color);
                            const bool bDemonMetal = Part.Material == M::DemonIron || Part.Material == M::DemonTrim;
                            Palette->SetScalarParameterValue(TEXT("Roughness"), bDemonMetal ? .54f : .88f);
                        }
                        Material = Palette;
                    }
                    const int32 Index = Mesh->GetStaticMaterials().Emplace(Material, Name);
                    if (Part.Material == M::Paint)
                        PaintSlot = Index;
                    if (bTint)
                        *TintSlot = Index;
                }
                Groups.Add(GroupKey, Group);
            }
            if (!Geometry.Contains(Part.Primitive))
                Geometry.Add(Part.Primitive, Primitive(Part.Primitive, bSimplified));
            const auto& PrimitiveGeometry = Geometry.FindChecked(Part.Primitive);
            TArray<FVertexID, TInlineAllocator<64>> Vertices;
            for (const FVector& Point : PrimitiveGeometry.Points)
            {
                const auto Vertex = Description.CreateVertex();
                Positions[Vertex] = FVector3f(Part.Transform.TransformPosition(Point));
                Vertices.Add(Vertex);
            }
            const bool bSmooth = Part.Primitive == P::ElfHair ||
                (Part.Primitive == P::ElfCuirass && Part.Material == M::ElfGold);
            TArray<FVector> SmoothNormals;
            if (bSmooth)
            {
                SmoothNormals.Init(FVector::ZeroVector, Vertices.Num());
                for (const FIntVector& Face : PrimitiveGeometry.Faces)
                {
                    const FVector A(Positions[Vertices[Face.X]]);
                    const FVector B(Positions[Vertices[Face.Y]]);
                    const FVector C(Positions[Vertices[Face.Z]]);
                    const FVector AreaNormal = FVector::CrossProduct(B - A, C - A);
                    SmoothNormals[Face.X] += AreaNormal;
                    SmoothNormals[Face.Y] += AreaNormal;
                    SmoothNormals[Face.Z] += AreaNormal;
                }
                for (auto& Normal : SmoothNormals)
                    Normal.Normalize();
            }
            const FPolygonGroupID Group = Groups.FindChecked(GroupKey);
            for (const FIntVector& Face : PrimitiveGeometry.Faces)
            {
                const FVector A(Positions[Vertices[Face.X]]);
                const FVector B(Positions[Vertices[Face.Y]]);
                const FVector C(Positions[Vertices[Face.Z]]);
                FVector Normal = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
                // Legacy rims face their openings and legacy exterior surfaces face away from their centers.
                const bool bInnerWall = Part.Primitive == P::Ring &&
                    FMath::Min3(Face.X, Face.Y, Face.Z) >= PrimitiveGeometry.Points.Num() / 2;
                const bool bOutward = PrimitiveGeometry.bAuthoredWinding || ((FVector::DotProduct(Normal,
                    (A + B + C) / 3 - Part.Transform.GetLocation()) > 0) != bInnerWall);
                if (!bOutward)
                    Normal = -Normal;
                FVector Tangent = (B - A).GetSafeNormal();
                float BinormalSign = 1.f;
                FVector2D SurfaceUV[3];
                if (bTextured)
                {
                    MapElfSurface(Part, PrimitiveGeometry, Face, Normal, SurfaceUV);
                    const FVector2D UV1 = SurfaceUV[1] - SurfaceUV[0];
                    const FVector2D UV2 = SurfaceUV[2] - SurfaceUV[0];
                    const double Determinant = UV1.X * UV2.Y - UV1.Y * UV2.X;
                    if (!FMath::IsNearlyZero(Determinant))
                    {
                        const double Direction = FMath::Sign(Determinant);
                        Tangent = (((B - A) * UV2.Y - (C - A) * UV1.Y) * Direction).GetSafeNormal();
                        const FVector Bitangent = ((C - A) * UV1.X - (B - A) * UV2.X) * Direction;
                        BinormalSign = FMath::Sign(FVector::DotProduct(FVector::CrossProduct(Normal, Tangent), Bitangent));
                    }
                }
                const int32 VertexOrder[] = {Face.X, bOutward ? Face.Z : Face.Y, bOutward ? Face.Y : Face.Z};
                FVertexInstanceID Corners[3];
                const int32 UVOrder[] = {0, bOutward ? 2 : 1, bOutward ? 1 : 2};
                for (int32 Index = 0; Index < 3; ++Index)
                {
                    const int32 VertexIndex = VertexOrder[Index];
                    const auto Corner = Description.CreateVertexInstance(Vertices[VertexIndex]);
                    Corners[Index] = Corner;
                    const FVector CornerNormal = bSmooth ? SmoothNormals[VertexIndex] : Normal;
                    Normals[Corner] = FVector3f(CornerNormal);
                    Tangents[Corner] = FVector3f(bSmooth ? (Tangent - CornerNormal * (CornerNormal | Tangent)).GetSafeNormal() : Tangent);
                    Signs[Corner] = BinormalSign;
                    if (bTextured)
                    {
                        UVs.Set(Corner, 0, FVector2f(SurfaceUV[UVOrder[Index]]));
                        // Keep the profile order in sync with PrepareRegimentElfSurfaces.py.
                        UVs.Set(Corner, 1, FVector2f(int32(Part.Material) - int32(M::ElfGold), Figure.bFaded ? 1.f : 0.f));
                    }
                }
                Description.CreateTriangle(Group, Corners);
            }
        }
    };
    FMeshDescription NearDescription;
    BuildDescription(NearDescription, Figure.bSimplified, true);
    FMeshDescription FarDescription;
    TArray<const FMeshDescription*> Descriptions{&NearDescription};
    if (Figure.bGenerateSimplifiedLod)
    {
        BuildDescription(FarDescription, true, false);
        Descriptions.Add(&FarDescription);
    }
    UStaticMesh::FBuildMeshDescriptionsParams Params;
    Params.bFastBuild = true;
    Params.bCommitMeshDescription = false;
    Params.bMarkPackageDirty = false;
    if (!Mesh->BuildFromMeshDescriptions(Descriptions, Params))
    {
        PaintSlot = INDEX_NONE;
        return nullptr;
    }
    if (Figure.bGenerateSimplifiedLod)
        Mesh->GetRenderData()->ScreenSize[1].Default = .12f;
    return Mesh;
}
