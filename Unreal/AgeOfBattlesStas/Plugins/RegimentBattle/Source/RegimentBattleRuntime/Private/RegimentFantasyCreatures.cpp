#include "RegimentFantasyCreatures.h"
#include "RegimentBattlePlayback.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Combat.h"
THIRD_PARTY_INCLUDES_END

namespace
{
using C = ERegimentFantasyCreature;
using P = ERegimentAncientPrimitive;
using M = ERegimentAncientMaterial;
using F = ERegimentAncientFeature;

// The flight strokes run at about 1.1 beats per real second at normal battle playback.
constexpr double DragonFlightTempo = 1.65;

const FVector FrostBreath(432, 0, 460);
const FVector LizardHips(-68, 0, 90);
const FQuat LizardRear = FRotator(30, 0, 0).Quaternion();
const FVector CinderBreath(434, 0, 463);
const FVector TailCradle(-243, 20, 162);
using Part = ERegimentCreaturePart;
FVector LizardRaised(FVector Point)
{
    return LizardHips + LizardRear.RotateVector(Point - LizardHips);
}

struct FBuild : FRegimentAncientFigure
{
    Part Current = Part::Body;
    Part Desired = Part::Count;
    bool bDragon = false;
};


void Piece(FBuild& Model, P Shape, M Finish, FVector At, FVector Size,
    FRotator Rotation = FRotator::ZeroRotator, F Feature = F::None)
{
    if (Model.Desired != Part::Count && Model.Desired != Model.Current)
        return;
    if (Model.bDragon)
    {
        At *= 2.;
        Size *= 2.;
    }
    else if (Model.Current != Part::LeftHindleg && Model.Current != Part::RightHindleg && Model.Current != Part::Tail && Model.Current != Part::TailTip && Model.Current != Part::LoadedStone)
    {
        At = LizardRaised(At);
        Rotation = (LizardRear * Rotation.Quaternion()).Rotator();
    }
    const FTransform Pose(Rotation, At, Size);
    Model.Parts.Add({Shape, Finish, Pose, Feature});
    Model.Bounds += FBox(FVector(-.5), FVector(.5)).TransformBy(Pose);
}

void Link(FBuild& Model, P Shape, M Finish, FVector Start, FVector End,
    double Width, double Depth)
{
    Piece(Model, Shape, Finish, (Start + End) * .5, {Width, Depth, FVector::Dist(Start, End)},
        FRotationMatrix::MakeFromZ(End - Start).Rotator());
}

void Leg(FBuild& Model, M Hide, M Claw, FVector Hip, FVector Knee, FVector Hock,
    FVector Paw, double Width)
{
    Link(Model, P::Ellipsoid, Hide, Hip, Knee, Width * 1.45, Width * 1.45);
    Piece(Model, P::Ellipsoid, Hide, Knee, FVector(Width * .90));
    Link(Model, P::Frustum, Hide, Hock, Knee, Width * .82, Width * .82);
    Link(Model, P::Frustum, Hide, Paw, Hock, Width * .58, Width * .58);
    Piece(Model, P::Ellipsoid, Hide, Paw, {Width * 1.4, Width, Width * .42});
    const int32 ToeStep = Model.bSimplified ? 2 : 1;
    for (int32 I = -1; I <= 1; I += ToeStep)
    {
        const FVector Toe = Paw + FVector(Width * .32, I * Width * .22, -1);
        Link(Model, P::Taper, Claw, Toe, {Toe.X + Width * .66, Toe.Y + I * Width * .17, Paw.Z - 5}, Width * .26, Width * .26);
    }
}

void DragonWing(FBuild& Model, double Side, M Bone, M Membrane, M Horn, bool bIce)
{
    const FVector Shoulder(34, Side * 25, 137);
    const FVector BindOrigin(-16, Side * 168, 181);
    const FVector Size(205, Side * 305, 24);
    const FRotator Fold(0, 0, bIce ? -Side * 37. : 0.);
    const FVector Origin = Shoulder + Fold.RotateVector(BindOrigin - Shoulder);
    const FTransform Wing(FRotator(0, 0, -Side * 17) + Fold, Origin, Size);
    const FVector Wrist = Wing.TransformPosition({.5, -.11, 0});
    const FVector Elbow = Shoulder + Fold.RotateVector(FVector(5, Side * 63, 154) - Shoulder);
    Link(Model, P::Ellipsoid, Bone, Shoulder, Elbow, 28, 29);
    Model.Current = Side < 0. ? Part::LeftWingTip : Part::RightWingTip;
    Piece(Model, P::BatMembrane, Membrane, Origin, Size, Wing.Rotator());
    Link(Model, P::Frustum, Bone, Wrist, Elbow, 16, 16);
    Link(Model, P::Taper, Horn, Wrist, Wrist + FVector(12, Side * 1, 21), 9, 9);
    for (const FVector Tip : {FVector(-.12,.5,0), FVector(-.48,.30,0), FVector(-.5,-.04,0), FVector(-.35,-.48,0)})
        Link(Model, P::Taper, Bone, Wrist, Wing.TransformPosition(Tip), 9, 9);
}

void Dragon(FBuild& Model, bool bIce)
{
    const M Hide = bIce ? M::RoyalAzure : M::Scarlet;
    const M Throat = bIce ? M::Seafoam : M::Ochre;
    const M Wing = bIce ? M::Seafoam : M::Ochre;
    const M Ridge = bIce ? M::Navy : M::Chestnut;
    const M Horn = bIce ? M::Linen : M::Ivory;
    Piece(Model, P::Ellipsoid, Hide, {-19,0,110}, {182,85,91});
    Piece(Model, P::Ellipsoid, Hide, {44,0,124}, {92,88,102}, FRotator(20,0,0));
    Model.Current = Part::Neck;
    Link(Model, P::Frustum, Hide, {105,0,167}, {46,0,121}, 66, 66);
    Link(Model, P::Frustum, Hide, {129,0,222}, {96,0,157}, 48, 48);
    Link(Model, P::Ellipsoid, Throat, {82,0,127}, {141,0,223}, 32, 34);
    Model.Current = Part::Head;
    Link(Model, P::Frustum, Hide, {160,0,244}, {122,0,214}, 38, 38);
    Piece(Model, P::Ellipsoid, Hide, {158,0,242}, {65,48,43});
    Piece(Model, P::BeveledBlock, Hide, {192,0,245}, {50,36,19}, FRotator(-3,0,0));
    Model.Current = Part::Jaw;
    Piece(Model, P::BeveledBlock, Throat, {190,0,229}, {49,29,10}, FRotator(-4,0,0));
    Piece(Model, P::Ellipsoid, Ridge, (bIce ? FrostBreath : CinderBreath) * .5, {3,20,4}, FRotator::ZeroRotator, F::LaunchPoint);
    Model.Current = Part::Tail;
    Link(Model, P::Frustum, Hide, {-158,6,91}, {-76,0,106}, 67, 67);
    Model.Current = Part::TailTip;
    Link(Model, P::Frustum, Hide, {-220,24,71}, {-148,5,92}, 44, 44);
    Link(Model, P::Taper, Hide, {-211,21,72}, {-307,41,98}, 32, 32);
    for (double S : {-1.,1.})
    {
        Model.Current = S < 0 ? Part::LeftWing : Part::RightWing;
        DragonWing(Model, S, Ridge, Wing, Horn, bIce);
        Model.Current = S < 0 ? Part::LeftForeleg : Part::RightForeleg;
        Leg(Model, Hide, Horn, {54,26*S,118}, {35,45*S,67}, {63,46*S,21}, {69,46*S,8}, 28);
        Model.Current = S < 0 ? Part::LeftHindleg : Part::RightHindleg;
        Leg(Model, Hide, Horn, {-65,22*S,113}, {-35,46*S,65}, {-79,55*S,36}, {-68,57*S,9}, 37);
        Model.Current = Part::Head;
        Link(Model, P::Taper, Horn, {151,16*S,253}, {114,33*S,278}, 15, 15);
        Link(Model, P::Taper, Throat, {148,18*S,240}, {125,36*S,227}, 13, 13);
        Piece(Model, P::Ellipsoid, Horn, {174,20*S,250}, {14,6,7}, FRotator(-12,0,0));
        if (!Model.bSimplified)
        {
            Piece(Model, P::Ellipsoid, M::Dark, {175,22*S,250}, {4,3,7});
            Link(Model, P::Taper, Horn, {202,14*S,240}, {204,14*S,229}, 5, 5);
        }
    }
    for (const FVector Root : {FVector(-174,9,101), FVector(-128,4,117), FVector(-80,0,137),
        FVector(-42,0,150), FVector(-4,0,152), FVector(70,0,161), FVector(99,0,192), FVector(121,0,222)})
    {
        if (Root.X < -85)
            Model.Current = Root.X < -150 ? Part::TailTip : Part::Tail;
        else
            Model.Current = Root.X > 60 ? Part::Neck : Part::Body;
        Link(Model, P::Taper, Ridge, Root, Root + FVector(-12,0,24), 15, 15);
    }

    if (bIce)
    {
        Model.Current = Part::Head;
        Link(Model, P::Taper, M::Seafoam, {124, 0, 251}, {96, 0, 316}, 23, 12);
        Link(Model, P::Taper, M::Linen, {149, 0, 260}, {134, 0, 301}, 15, 9);
        for (double Side : {-1., 1.})
        {
            Link(Model, P::Taper, M::Seafoam, {130, 15 * Side, 256}, {87, 35 * Side, 306}, 18, 12);
            Link(Model, P::Taper, M::Linen, {148, 18 * Side, 246}, {116, 35 * Side, 280}, 15, 12);
            Model.Current = Part::Body;
            Link(Model, P::Taper, M::Seafoam, {9, 18 * Side, 144}, {-18, 31 * Side, 186}, 16, 11);
            Model.Current = Part::Head;
        }
    }
}

void OrcRider(FBuild& Model)
{
    Piece(Model, P::Ellipsoid, M::Leather, {-24, 0, 158}, {51, 56, 31});
    Piece(Model, P::Ellipsoid, M::Chestnut, {-23, 0, 182}, {50, 56, 53}, FRotator(4, 0, 0), F::Driver);
    Piece(Model, P::BeveledBlock, M::Iron, {-7, 0, 190}, {16, 41, 34}, FRotator(5, 0, 0));
    Piece(Model, P::Ellipsoid, M::Scarlet, {-16, 0, 203}, {33, 37, 15}, FRotator(8, 0, 0));
    Piece(Model, P::Ellipsoid, M::OrcSkin, {-14, 0, 219}, {35, 38, 35});
    Piece(Model, P::Ellipsoid, M::OrcSkin, {2, 0, 212}, {28, 32, 16}, FRotator(-14, 0, 0));
    Piece(Model, P::Ellipsoid, M::Dark, {12, 0, 216}, {11, 25, 7}, FRotator(4, 0, 0));
    Piece(Model, P::Ellipsoid, M::OrcSkin, {11, 0, 222}, {17, 15, 12}, FRotator(-13, 0, 0));
    Piece(Model, P::Ellipsoid, M::Dark, {-18, 0, 232}, {37, 43, 19}, FRotator(-5, 0, 0));
    Piece(Model, P::BeveledBlock, M::Bronze, {-3, 0, 230}, {17, 32, 7}, FRotator(-6, 0, 0));
    Link(Model, P::BeveledBlock, M::Leather, {-7, -21, 195}, {1, 16, 175}, 7, 6);
    Piece(Model, P::Ring, M::Bronze, {2, 9, 181}, {12, 13, 4}, FRotator(0, 0, 90));
    for (double Side : {-1., 1.})
    {
        Link(Model, P::Taper, M::OrcSkin, {-16, 13 * Side, 222}, {-28, 33 * Side, 229}, 15, 12);
        Piece(Model, P::Ellipsoid, M::Dark, {6, 10 * Side, 223}, {10, 11, 8}, FRotator(0, 0, Side * 11));
        Piece(Model, P::Ellipsoid, M::SunYellow, {10, 11 * Side, 223}, {5, 7, 4});
        Piece(Model, P::Ellipsoid, M::Dark, {13, 11 * Side, 223}, {2.2, 2.8, 3.1});
        Link(Model, P::Taper, M::Ivory, {10, 12 * Side, 210}, {15, 14 * Side, 221}, 8, 7);
        Piece(Model, P::BeveledBlock, M::Iron, {-19, 24 * Side, 198}, {24, 18, 13}, FRotator(0, -6, Side * 22));
        Link(Model, P::Ellipsoid, M::Leather, {-23, 15 * Side, 155}, {1, 35 * Side, 142}, 19, 20);
        Link(Model, P::Frustum, M::Dark, {-8, 48 * Side, 120}, {1, 35 * Side, 145}, 15, 17);
        Piece(Model, P::BeveledBlock, M::Leather, {-4, 47 * Side, 119}, {21, 17, 12});
        Link(Model, P::Ellipsoid, M::OrcSkin, {-22, 22 * Side, 201}, {-3, 34 * Side, 180}, 16, 16);
        Link(Model, P::Ellipsoid, M::OrcSkin, {-4, 34 * Side, 180}, {17, 24 * Side, 179}, 14, 14);
        Link(Model, P::Frustum, M::Leather, {4, 29 * Side, 179}, {13, 26 * Side, 179}, 15, 15);
        Piece(Model, P::Ellipsoid, M::OrcSkin, {17, 24 * Side, 179}, {13, 12, 11});
        Link(Model, P::BeveledBlock, M::Hemp, {17, 24 * Side, 179}, {85, 42 * Side, 121}, 3.5, 3.5);
        Link(Model, P::BeveledBlock, M::Hemp, {85, 42 * Side, 121}, {144, 37 * Side, 118}, 3.5, 3.5);
        if (!Model.bSimplified)
        {
            Piece(Model, P::Ellipsoid, M::Bronze, {-5, 17 * Side, 231}, {5, 5, 5});
            Piece(Model, P::Ring, M::Bronze, {-26, 27 * Side, 226}, {10, 9, 3}, FRotator(0, 0, 90));
            Piece(Model, P::Ellipsoid, M::Dark, {17, 5 * Side, 221}, {5, 4, 4});
        }
    }
}

void SiegeLizard(FBuild& Model)
{
    constexpr M Scale = M::OrcSkin;
    constexpr M Belly = M::Ochre;
    constexpr M Plate = M::Green;
    constexpr M Crest = M::Green;
    Piece(Model, P::Ellipsoid, Crest, {-39, 0, 87}, {164, 125, 108});
    Piece(Model, P::Ellipsoid, Scale, {31, 0, 91}, {165, 119, 106}, FRotator(-6, 0, 0));
    Piece(Model, P::Ellipsoid, Belly, {43, 0, 69}, {159, 92, 63}, FRotator(11, 0, 0));
    for (double X : {-62., -33., -3., 25., 53.})
        Piece(Model, P::BeveledBlock, Plate, {X, 0, 138}, {33, 39, 15}, FRotator(-14, 0, 0));

    Model.Current = Part::Neck;
    Link(Model, P::Ellipsoid, Scale, {54, 0, 94}, {130, 0, 122}, 91, 83);
    Link(Model, P::Ellipsoid, Belly, {66, 0, 69}, {132, 0, 92}, 62, 32);
    for (double X : {77., 93., 109.})
        Piece(Model, P::BeveledBlock, Plate, {X, 0, 135 + (X - 77.) * .25}, {25, 45, 16}, FRotator(-8, 0, 0));

    Model.Current = Part::Head;
    Piece(Model, P::Ellipsoid, Scale, {128, 0, 115}, {88, 88, 66}, FRotator(-6, 0, 0));
    Piece(Model, P::Ellipsoid, Scale, {162, 0, 120}, {77, 65, 34}, FRotator(-9, 0, 0));
    Piece(Model, P::Ellipsoid, Crest, {185, 0, 113}, {29, 54, 20}, FRotator(-9, 0, 0));
    Piece(Model, P::Ellipsoid, M::Dark, {159, 0, 103}, {86, 66, 16}, FRotator(-6, 0, 0));

    Model.Current = Part::Jaw;
    Piece(Model, P::Ellipsoid, Belly, {155, 0, 93}, {86, 58, 19}, FRotator(-7, 0, 0));
    Piece(Model, P::Ellipsoid, M::Leather, {154, 0, 99}, {79, 57, 8});
    Piece(Model, P::Ellipsoid, Scale, {183, 0, 95}, {27, 49, 12}, FRotator(-8, 0, 0));

    Model.Current = Part::Tail;
    Link(Model, P::Frustum, Scale, {-164, 5, 65}, {-77, 0, 83}, 77, 70);
    Link(Model, P::Frustum, Crest, {-211, 17, 79}, {-150, 5, 67}, 54, 49);
    Link(Model, P::Taper, Scale, {-204, 16, 78}, {-248, 20, 148}, 39, 36);
    Piece(Model, P::Ellipsoid, Belly, {-241, 20, 144}, {68, 61, 18});
    Piece(Model, P::Disc, M::Leather, {-230, 20, 118}, {43, 44, 14}, FRotator(-30, 0, 0));
    Piece(Model, P::Disc, M::Bronze, {-238, 20, 135}, {39, 43, 9}, FRotator(-19, 0, 0));
    for (double Side : {-1., 1.})
    {
        Link(Model, P::Frustum, M::Bronze, {-218, 20 + Side * 13, 144}, {-263, 20 + Side * 25, 161}, 13, 15);
        Link(Model, P::Taper, M::Ivory, {-257, 20 + Side * 23, 159}, {-279, 20 + Side * 24, 164}, 13, 12);
        Link(Model, P::BeveledBlock, M::Hemp, {-212, 20 + Side * 12, 144}, {-263, 20 + Side * 22, 148}, 4, 4);
    }
    Piece(Model, P::Ellipsoid, M::Leather, TailCradle, {6, 6, 6}, FRotator::ZeroRotator, F::LaunchPoint);
    Model.Current = Part::LoadedStone;
    Piece(Model, P::BeveledBlock, M::GreyWool, TailCradle, {32, 29, 29}, FRotator(21, 33, -10));
    Piece(Model, P::BeveledBlock, M::Iron, TailCradle + FVector(-5, 3, 5), {21, 23, 20}, FRotator(30, 24, 29));

    Model.Current = Part::Body;
    Piece(Model, P::BeveledBlock, M::Wood, {-27, 0, 141}, {88, 78, 13}, FRotator(-5, 0, 0));
    Piece(Model, P::Ellipsoid, M::Leather, {-25, 0, 148}, {77, 67, 18});
    for (double Side : {-1., 1.})
    {
        Model.Current = Side < 0 ? Part::LeftForeleg : Part::RightForeleg;
        Leg(Model, Scale, M::Ivory, {58, 36 * Side, 91}, {48, 68 * Side, 71}, {85, 64 * Side, 76}, {98, 64 * Side, 69}, 30);
        Piece(Model, P::BeveledBlock, Plate, {56, 76 * Side, 77}, {32, 13, 26}, FRotator(-8, 0, Side * 10));
        Model.Current = Side < 0 ? Part::LeftHindleg : Part::RightHindleg;
        Leg(Model, Crest, M::Ivory, {-68, 36 * Side, 90}, {-42, 81 * Side, 56}, {-84, 81 * Side, 25}, {-78, 86 * Side, 9}, 43);
        Piece(Model, P::Ellipsoid, Scale, {-42, 73 * Side, 66}, {51, 37, 43}, FRotator(-29, 0, 0));
        Piece(Model, P::BeveledBlock, Plate, {-51, 94 * Side, 58}, {32, 15, 30}, FRotator(-19, 0, Side * 12));

        Model.Current = Part::Head;
        Piece(Model, P::Ellipsoid, M::Dark, {139, 40 * Side, 129}, {27, 13, 17}, FRotator(-17, 0, 0));
        Piece(Model, P::Ellipsoid, M::SunYellow, {142, 46 * Side, 129}, {14, 6, 9});
        Piece(Model, P::Ellipsoid, M::Dark, {145, 49 * Side, 129}, {4, 3, 8});
        Piece(Model, P::BeveledBlock, Plate, {135, 40 * Side, 140}, {38, 17, 12}, FRotator(-17, 0, Side * 12));
        Piece(Model, P::Ellipsoid, M::Dark, {184, 23 * Side, 121}, {15, 7, 5}, FRotator(-10, 0, Side * 16));
        for (const double X : {145., 160., 174.})
            Link(Model, P::Taper, M::Ivory, {X, 27 * Side, 106}, {X + 4, 29 * Side, 96}, 7, 6);
        for (const double X : {98., 117.})
            Link(Model, P::Taper, Plate, {X, 30 * Side, 140}, {X - 19, 47 * Side, 163}, 20, 15);
        Model.Current = Part::Jaw;
        Link(Model, P::Frustum, M::Ivory, {153, 27 * Side, 91}, {168, 36 * Side, 102}, 13, 11);
        Link(Model, P::Taper, M::Ivory, {167, 36 * Side, 101}, {172, 37 * Side, 120}, 10, 8);
        Link(Model, P::Taper, M::Ivory, {178, 20 * Side, 96}, {182, 21 * Side, 106}, 6, 5);

        Model.Current = Part::Body;
        for (const double X : {-56., 10.})
        {
            Link(Model, P::BeveledBlock, M::Leather, {X, 26 * Side, 145}, {X, 60 * Side, 106}, 10, 9);
            Link(Model, P::BeveledBlock, M::Leather, {X, 60 * Side, 106}, {X, 54 * Side, 64}, 10, 9);
            Piece(Model, P::Disc, M::Bronze, {X, 62 * Side, 109}, {15, 14, 5}, FRotator(0, 0, 90));
        }
        // Three panels carry the basket weave and keep the stone cargo clear of the rider.
        Piece(Model, P::BeveledBlock, M::Wicker, {-74, 56 * Side, 111}, {47, 35, 29}, FRotator(-6, 0, Side * 15));
        Piece(Model, P::BeveledBlock, M::Leather, {-74, 57 * Side, 124}, {47, 36, 6}, FRotator(-6, 0, Side * 15));
        Piece(Model, P::BeveledBlock, M::GreyWool, {-82, 57 * Side, 130}, {23, 22, 23}, FRotator(39, 11, 26));
        Piece(Model, P::BeveledBlock, M::Iron, {-62, 57 * Side, 127}, {19, 21, 18}, FRotator(31, 26, 19));
        if (!Model.bSimplified)
        {
            for (double X : {-90., -73., -56.})
                Link(Model, P::BeveledBlock, M::Hemp, {X, 71 * Side, 100}, {X + 4, 72 * Side, 125}, 3.5, 3.5);
            for (double X : {-87., -65., -38., -17., 11., 34., 54.})
            {
                const double Width = 57. - .10 * FMath::Abs(X);
                Piece(Model, P::BeveledBlock, Plate, {X, Width * Side, 112}, {19, 11, 10}, FRotator(19, 0, Side * 15));
                Piece(Model, P::BeveledBlock, Belly, {X + 8, (Width + 3) * Side, 94}, {14, 8, 8}, FRotator(14, 0, Side * 8));
            }
        }
        Model.Current = Part::Neck;
        Link(Model, P::BeveledBlock, M::Leather, {81, 29 * Side, 133}, {95, 42 * Side, 96}, 9, 9);
        Piece(Model, P::Ring, M::Bronze, {96, 45 * Side, 106}, {21, 21, 7}, FRotator(0, 0, 89));
    }
    Model.Current = Part::Body;
    OrcRider(Model);
}
}

static FRegimentAncientFigure BuildCreature(C Creature, bool bProxy, Part Section)
{
    FBuild Model;
    Model.Desired = Section;
    Model.bDragon = Creature != C::OrcSiegeLizard;
    Model.bSimplified = bProxy;
    Model.bGenerateSimplifiedLod = !bProxy;
    if (Model.bDragon)
        Dragon(Model, Creature == C::IceDragon);
    else
        SiegeLizard(Model);
    return MoveTemp(static_cast<FRegimentAncientFigure&>(Model));
}

FRegimentAncientFigure BuildRegimentFantasyCreature(C Creature, bool bProxy)
{
    return BuildCreature(Creature, bProxy, Part::Count);
}

FRegimentAncientFigure RegimentCreatureSection(C Creature, Part Section)
{
    return BuildCreature(Creature, false, Section);
}

FVector RegimentFantasyCreatureMuzzle(C Creature)
{
    if (Creature == C::FireDragon)
        return CinderBreath;
    return Creature == C::OrcSiegeLizard ? TailCradle : FrostBreath;
}

namespace
{
FTransform RotateAround(FVector Pivot, FRotator Rotation)
{
    const FQuat Q = Rotation.Quaternion();
    return FTransform(Q, Pivot - Q.RotateVector(Pivot));
}

struct FDragonFlinch
{
    FVector Away;
    double Weight;

    explicit FDragonFlinch(const FVector& Direction) : Away(Direction), Weight(Direction.Size2D()) {}

    FTransform Body(double Height, double Air) const
    {
        auto Pose = RotateAround(FVector(0, 0, Height),
            FRotator(2. * Weight - 5. * Away.X, 0., 5. * Away.Y));
        Pose.AddToTranslation(Away * FMath::Lerp(6., 14., Air) - FVector(0., 0., Weight * FMath::Lerp(6., 10., Air)));
        return Pose;
    }

    FRotator Wing(double Side) const { return FRotator(2. * Weight, 0., Side * 8. * Weight + 5. * Away.Y); }
    FRotator Neck() const { return FRotator(4. * Weight - 8. * Away.X, 12. * Away.Y, -3. * Away.Y); }
    FRotator Head() const { return FRotator(2. * Weight - 3. * Away.X, 5. * Away.Y, 0.); }
};

FTransform BraceDragonLeg(FTransform Leg, const FTransform& BodyRecoil, FVector Hip, FVector Claw, double Air)
{
    if (BodyRecoil.Equals(FTransform::Identity))
        return Leg;
    const auto RecoiledLeg = Leg * BodyRecoil;
    if (Air >= .34)
        return RecoiledLeg;

    // Keep the claw on the underlying gait path while the joint follows the recoiling torso.
    // The leg yields at the hip and stretches along its local Z axis, then releases into flight.
    const double Release = FMath::SmoothStep(0., .34, Air);
    const FVector Contact = FMath::Lerp(Leg.TransformPosition(Claw), RecoiledLeg.TransformPosition(Claw), Release);
    const FVector Reach = RecoiledLeg.TransformPosition(Hip) - Contact;
    FVector Scale = Leg.GetScale3D();
    const FVector BindReach = Hip - Claw;
    const double LateralReach = (BindReach * Scale).SizeSquared2D();
    Scale.Z = FMath::Sqrt(FMath::Max(0., Reach.SizeSquared() - LateralReach)) / BindReach.Z;
    const FQuat Rotation = FQuat::Slerp(Leg.GetRotation(), RecoiledLeg.GetRotation(), Release);
    const FVector CurrentReach = Rotation.RotateVector(BindReach * Scale);
    Leg.SetScale3D(Scale);
    Leg.SetRotation(FQuat::FindBetweenVectors(CurrentReach, Reach) * Rotation);
    Leg.SetLocation(Contact - Leg.TransformVector(Claw));
    return Leg;
}

struct FCinderKey
{
    double Frame;
    FRotator Neck;
    FRotator Head;
    double Jaw;
    FRotator Tail;
    FRotator TailTip;
    double Wing;
    double Bank = 0.;
    double Bob = 0.;
};

// Cinder's Blender clips use 24 frames per second. Angles below are converted
// to Unreal pitch/yaw/roll, with one signed shoulder stroke for both wings.
const FCinderKey CinderIdle[] = {
    {1, {}, {}, 0., {}, {}, 0.},
    {25, {1.7, 1., 0.}, {-1., -.6, 0.}, 0., {-.35, 2.5, 0.}, {1., 2.2, 0.}, -2.1, -.65, 1.},
    {49, {}, {}, 0., {}, {}, 0.},
    {73, {.7, -1., 0.}, {-.6, .65, 0.}, 0., {.4, -2., 0.}, {1., -2.2, 0.}, 1.5, .65, 1.},
    {97, {}, {}, 0., {}, {}, 0.}
};

const FCinderKey CinderFlight[] = {
    {1, {-10., 0., 0.}, {-7., 0., 0.}, -2.5, {6., 0., 0.}, {4., 0., -25.}, 52.},
    {9, {-7., 0., 0.}, {-7., 0., 0.}, -2.5, {6., 1., 0.}, {4., 2., -25.}, 38., -2., 12.},
    {21, {-14., 0., 0.}, {-7., 0., 0.}, -2.5, {6., 0., 0.}, {4., 0., -25.}, 66., 0., -20.},
    {32, {-10., 0., 0.}, {-7., 0., 0.}, -2.5, {6., -1., 0.}, {4., -2., -25.}, 57., 2., -10.},
    {43, {-10., 0., 0.}, {-7., 0., 0.}, -2.5, {6., 0., 0.}, {4., 0., -25.}, 52.}
};

const FCinderKey CinderBreathWindup[] = {
    {1, {}, {}, 0., {}, {}, 0.},
    {13, {5., -2., 0.}, {4., 1., 0.}, -6., {}, {}, -4.},
    {26, {13., -2., 0.}, {-1.4, 2., 0.}, -22., {.8, -5., 0.}, {2., -3., 0.}, -8.},
    {32, {-6.5, 0., 0.}, {5., 0., 0.}, -29., {2., 4., 0.}, {-2., 2., 0.}, 6.},
    {42, {-6., 0., 0.}, {4.5, 0., 0.}, -23., {1.5, 2., 0.}, {-1., 5., 0.}, 0.},
    {60, {}, {}, 0., {}, {}, 0.}
};

template <SIZE_T Count>
FCinderKey SampleCinder(const FCinderKey (&Keys)[Count], double Frame)
{
    for (SIZE_T Next = 1; Next < Count; ++Next)
    {
        const auto& A = Keys[Next - 1];
        const auto& B = Keys[Next];
        if (Frame > B.Frame)
            continue;
        const double Alpha = FMath::SmoothStep(A.Frame, B.Frame, Frame);
        return {Frame, A.Neck + (B.Neck - A.Neck) * Alpha, A.Head + (B.Head - A.Head) * Alpha,
            FMath::Lerp(A.Jaw, B.Jaw, Alpha), A.Tail + (B.Tail - A.Tail) * Alpha,
            A.TailTip + (B.TailTip - A.TailTip) * Alpha, FMath::Lerp(A.Wing, B.Wing, Alpha),
            FMath::Lerp(A.Bank, B.Bank, Alpha), FMath::Lerp(A.Bob, B.Bob, Alpha)};
    }
    return Keys[Count - 1];
}

double CinderClipFrame(double Phase, double Frames)
{
    const double Progress = FMath::Fmod(Phase * (24. / 5.2), Frames);
    return 1. + (Progress < 0. ? Progress + Frames : Progress);
}

double CinderBreathFrame(double Age, double SpellWindup)
{
    // At age zero the projectile and the visible muzzle share the neutral frame.
    // The following pose reaches the authored release before settling into recoil.
    if (Age >= 0. && Age < RegimentDragonBreathPoseSeconds)
    {
        if (Age < .12)
            return FMath::Lerp(1., 32., Age / .12);
        if (Age < RegimentDragonBreathEndSeconds)
            return FMath::Lerp(32., 42., (Age - .12) / (RegimentDragonBreathEndSeconds - .12));
        return FMath::Lerp(42., 60., (Age - RegimentDragonBreathEndSeconds) /
            (RegimentDragonBreathPoseSeconds - RegimentDragonBreathEndSeconds));
    }

    // Spell casting gives the full anticipation room to play before the pulse.
    if (SpellWindup < .62)
        return FMath::Lerp(1., 26., FMath::Clamp(SpellWindup / .62, 0., 1.));
    return FMath::Lerp(26., 60., FMath::Clamp((SpellWindup - .62) / .38, 0., 1.));
}

struct FDragonBite
{
    double Brace;
    double Lunge;
    double Gape;
    double Sweep;
};

FDragonBite SampleDragonBite(double Phase)
{
    // At the impact beat (.5) the jaws close and the neck is at full reach.
    return {
        FMath::SmoothStep(.02, .20, Phase) * (1. - FMath::SmoothStep(.22, .49, Phase)),
        FMath::SmoothStep(.25, .50, Phase) * (1. - FMath::SmoothStep(.50, .79, Phase)),
        FMath::SmoothStep(.12, .34, Phase) * (1. - FMath::SmoothStep(.36, .50, Phase)),
        FMath::SmoothStep(.47, .71, Phase) * (1. - FMath::SmoothStep(.74, 1., Phase)),
    };
}

FTransform CinderPartPose(Part Section, const FRegimentCreatureMotion& M)
{
    const double Air = FMath::Clamp(M.Flight, 0., 1.);
    const double Transition = 4. * Air * (1. - Air);
    const double Rise = FMath::Clamp(M.Climb, -1., 1.);
    const double Climb = Rise * Transition;
    const double HighAir = FMath::Clamp(M.HighFlight, 0., 1.) * Air;
    const double Side = Section == Part::LeftWing || Section == Part::LeftWingTip ||
        Section == Part::LeftForeleg || Section == Part::LeftHindleg ? -1. : 1.;
    const double Phase = M.Phase;
    const auto Idle = SampleCinder(CinderIdle, CinderClipFrame(Phase, 96.));
    const auto Flight = SampleCinder(CinderFlight, CinderClipFrame(1.75 * DragonFlightTempo * Phase, 42.));
    const auto Breath = SampleCinder(CinderBreathWindup, CinderBreathFrame(M.ShotAge, M.SpellWindup));

    const auto [Brace, Lunge, Gape, Sweep] = SampleDragonBite(M.StrikePhase);
    const double Release = FMath::SmoothStep(0., .12, M.ShotAge) *
        (1. - FMath::SmoothStep(RegimentDragonBreathFlowSeconds, RegimentDragonBreathEndSeconds, M.ShotAge));
    const double Recoil = FMath::SmoothStep(.14, .34, M.ShotAge) *
        (1. - FMath::SmoothStep(.39, RegimentDragonBreathPoseSeconds, M.ShotAge));
    const double Walk = M.Walk * (1. - FMath::Max(Release, Lunge));
    const double Step = Walk * FMath::Sin(Phase);
    const double IdleWeight = (1. - Air) * (1. - .65 * Walk);
    const double Bank = Air * (Flight.Bank + 10. * FMath::Sin(.39 * Phase));
    const double Glide = FMath::Lerp(.08, .20, HighAir);
    const double Stroke = 1. - Glide;

    auto BaseBody = RotateAround(FVector(0, 0, 210),
        FRotator(3. * Air + 13. * Climb + 4. * Rise * Air - 3. * Lunge + 2. * Recoil + Step,
            0., Bank + Idle.Bank * IdleWeight + 1.3 * Step));
    const double Inhale = IdleWeight * (1. - Release) * (.5 - .5 * FMath::Cos(.48 * Phase));
    BaseBody.AddToTranslation(FVector(42. * Lunge + FMath::Lerp(24., 20., Air) * Release, 0., Air * Flight.Bob * Stroke +
        IdleWeight * Idle.Bob + (1. - Air) * 2. * FMath::Square(Step)));
    const FDragonFlinch Hit(M.HitRecoil * (1. - .55 * FMath::Max(Release, Lunge)));
    const auto BodyRecoil = Hit.Body(210., Air);
    const auto Body = BaseBody * BodyRecoil;

    switch (Section)
    {
    case Part::LeftWing: case Part::RightWing: case Part::LeftWingTip: case Part::RightWingTip:
    {
        // Cinder's bind wings are raised. Lower them through the shoulder;
        // the outer mesh shares the transform so the continuous membrane cannot split.
        const double Open = FMath::SmoothStep(0., .84, Air);
        const double Swing = 52. + 1.58 * (Flight.Wing - 52.) * Stroke + 7. * Climb;
        return RotateAround(FVector(68, Side * 50, 274),
            FRotator(3. * Open + 4. * Climb, 3. * Side * Open,
                Side * (Open * Swing + Idle.Wing * IdleWeight + Breath.Wing - 3. * Lunge)) + Hit.Wing(Side)) * Body;
    }
    case Part::Neck: case Part::Head: case Part::Jaw:
    {
        auto Neck = RotateAround(FVector(92, 0, 242),
            Idle.Neck * IdleWeight + Flight.Neck * Air + Breath.Neck +
                FRotator(13. * Brace - 16. * Lunge - 1.5 * Step + 3. * Climb + 6. * Recoil + 2.4 * Inhale,
                    -5. * Brace + 13. * Sweep, -Bank * .35) + Hit.Neck());
        Neck.AddToTranslation(FVector(-11. * Brace + 28. * Lunge + 12. * Release - 14. * Recoil, 0., 0.));
        if (Section == Part::Neck)
            return Neck * Body;
        const auto Head = RotateAround(FVector(244, 0, 428),
            Idle.Head * IdleWeight + Flight.Head * Air + Breath.Head +
                FRotator(-6. * Brace + 4. * Lunge - 3. * Climb, -2. * Step + 8. * Sweep, -Bank * .20) + Hit.Head());
        if (Section == Part::Head)
            return Head * Neck * Body;
        const auto Jaw = RotateAround(FVector(316, 0, 474), FRotator(Air * Flight.Jaw + Breath.Jaw - 35. * Gape, 0., 0.));
        return Jaw * Head * Neck * Body;
    }
    case Part::Tail: case Part::TailTip:
    {
        const auto Tail = RotateAround(FVector(-152, 0, 212),
            Idle.Tail * IdleWeight + Flight.Tail * Air + Breath.Tail +
                FRotator(5. * Lunge - 6. * Climb, 8. * Walk * FMath::Sin(Phase - .4) + .4 * Bank, -Bank * .2));
        if (Section == Part::Tail)
            return Tail * Body;
        const auto Tip = RotateAround(FVector(-296, 10, 184),
            Idle.TailTip * IdleWeight + Flight.TailTip * Air + Breath.TailTip +
                FRotator(5. * Recoil, 11. * Walk * FMath::Sin(Phase - 1.2) + .5 * Bank, 0.));
        return Tip * Tail * Body;
    }
    case Part::LeftForeleg: case Part::RightForeleg: case Part::LeftHindleg: case Part::RightHindleg:
    {
        const bool bFore = Section == Part::LeftForeleg || Section == Part::RightForeleg;
        const FVector Pivot = bFore ? FVector(108, Side * 52, 236) : FVector(-130, Side * 44, 226);
        const double Stride = (bFore ? 1. : -1.) * Side * Walk * FMath::Sin(Phase - (bFore ? 0. : .35));
        const double Tuck = Air * (bFore ? -33. : -23.);
        const auto Turn = FRotator(12. * Stride + Tuck - (bFore ? 38. : 19.) * Climb +
            (bFore ? 18. * Lunge : -5. * Brace), -Side * Air * (bFore ? 2. : 3.), Side * (4. * Air - 6. * Climb));
        const FVector Claw = bFore ? FVector(138, Side * 92, 16) : FVector(-136, Side * 96, 16);
        return BraceDragonLeg(RotateAround(Pivot, Turn) * BaseBody, BodyRecoil, Pivot, Claw, Air);
    }
    default:
        return Body;
    }
}


FTransform FrostPartPose(Part Section, const FRegimentCreatureMotion& M)
{
    const double Flight = FMath::Clamp(M.Flight, 0., 1.);
    const double Side = Section == Part::LeftWing || Section == Part::LeftWingTip ||
        Section == Part::LeftForeleg || Section == Part::LeftHindleg ? -1. : 1.;
    const double Phase = M.Phase;
    const double Climb = M.Climb * 4. * Flight * (1. - Flight);
    const double Bank = 15. * FMath::Sin(.31 * Phase) * Flight;
    const double High = FMath::Clamp(M.HighFlight, 0., 1.) * Flight;
    const double Stroke = FMath::Lerp(27., 25., High);
    const double FlightPhase = 1.24 * DragonFlightTempo * Phase;

    const auto [Brace, Lunge, Gape, Sweep] = SampleDragonBite(M.StrikePhase);
    const double Release = FMath::SmoothStep(0., .11, M.ShotAge) *
        (1. - FMath::SmoothStep(RegimentDragonBreathFlowSeconds, RegimentDragonBreathEndSeconds, M.ShotAge));
    const double Recoil = FMath::SmoothStep(.18, .34, M.ShotAge) *
        (1. - FMath::SmoothStep(.39, RegimentDragonBreathPoseSeconds, M.ShotAge));
    const double Charge = FMath::SmoothStep(.03, .55, M.SpellWindup) *
        (1. - FMath::SmoothStep(.78, 1., M.SpellWindup));
    const double Walk = M.Walk * (1. - FMath::Max3(Release, Charge, Lunge));
    const double Step = Walk * FMath::Sin(Phase);

    auto BaseBody = RotateAround(FVector(0, 0, 206),
        FRotator((15. - 6. * High) * Climb + 3. * Flight + 2. * Recoil - 3. * Lunge + 2. * Step, 0., Bank + 2. * Step));
    const double Inhale = (1. - Flight) * (1. - Walk) * (1. - Release) * (.5 - .5 * FMath::Cos(.52 * Phase));
    BaseBody.AddToTranslation(FVector(42. * Lunge + 14. * Release, 0., Flight * FMath::Lerp(10., 7., High) * FMath::Sin(FlightPhase - .65) +
        (1. - Flight) * (2. * FMath::Sin(.52 * Phase) + 3. * FMath::Square(Step))));
    const FDragonFlinch Hit(M.HitRecoil * (1. - .55 * FMath::Max(Release, Lunge)));
    const auto BodyRecoil = Hit.Body(206., Flight);
    const auto Body = BaseBody * BodyRecoil;

    switch (Section)
    {
    case Part::LeftWing: case Part::RightWing: case Part::LeftWingTip: case Part::RightWingTip:
    {
        // The modeled outer membrane shares the shoulder transform at the seam.
        const double WingPhase = FlightPhase + Side * .18;
        const double Open = FMath::SmoothStep(0., .86, Flight);
        const double Spread = Open * (50. + Stroke * FMath::Sin(WingPhase)) + 11. * Climb;
        return RotateAround(FVector(68, Side * 50, 274),
            FRotator(2. * Open + 7. * Climb, Side * (6. * Open - 8. * Climb),
                Side * (Spread + 2. * FMath::Sin(.47 * Phase) * (1. - Flight) - 5. * Charge)) + Hit.Wing(Side)) * Body;
    }
    case Part::Neck: case Part::Head: case Part::Jaw:
    {
        const double Aim = 13. * Brace - 16. * Lunge - 12. * Release + 7. * Recoil + 13. * Charge;
        auto Neck = RotateAround(FVector(92, 0, 242),
            FRotator(Aim - 2. * Step + 3. * Climb - 6. * Flight + 2.6 * Inhale,
                3. * FMath::Sin(Phase - .45) * Flight - 5. * Brace + 13. * Sweep, -Bank * .35) + Hit.Neck());
        Neck.AddToTranslation(FVector(-14. * Brace + 32. * Lunge + 19. * Release - 13. * Recoil, 0., 0.));
        if (Section == Part::Neck)
            return Neck * Body;
        const auto Head = RotateAround(FVector(244, 0, 428),
            FRotator(-6. * Brace + 4. * Lunge + 5. * Release - 3. * Charge, -2. * Step + 8. * Sweep, -Bank * .25) + Hit.Head());
        if (Section == Part::Head)
            return Head * Neck * Body;
        const auto Jaw = RotateAround(FVector(316, 0, 474),
            FRotator(-32. * Release - 15. * Recoil - 35. * Gape - 19. * Charge, 0., 0.));
        return Jaw * Head * Neck * Body;
    }
    case Part::Tail: case Part::TailTip:
    {
        const auto Tail = RotateAround(FVector(-152, 0, 212),
            FRotator(Flight * (4. + 6. * FMath::Sin(.82 * Phase - .75)) + 6. * Lunge - 7. * Climb,
                8. * Walk * FMath::Sin(Phase - .4) + (2. + Flight * 7.) * FMath::Sin(.55 * Phase), -Bank * .3));
        if (Section == Part::Tail)
            return Tail * Body;
        const auto Tip = RotateAround(FVector(-296, 10, 184),
            FRotator(Flight * 8. * FMath::Sin(Phase - 1.35) + 8. * Recoil,
                11. * Walk * FMath::Sin(Phase - 1.2) + Flight * 11. * FMath::Sin(.55 * Phase - 1.3), 0.));
        return Tip * Tail * Body;
    }
    case Part::LeftForeleg: case Part::RightForeleg: case Part::LeftHindleg: case Part::RightHindleg:
    {
        const bool bFore = Section == Part::LeftForeleg || Section == Part::RightForeleg;
        const FVector Pivot = bFore ? FVector(108, Side * 52, 236) : FVector(-130, Side * 44, 226);
        const double StepPhase = Phase - (bFore ? 0. : .25);
        const double Direction = (bFore ? 1. : -1.) * Side;
        const double Stride = Direction * Walk * FMath::Sin(StepPhase);
        const double Tuck = Flight * ((bFore ? -39. : -48.) + 5. * FMath::Sin(Phase - 1.2));
        auto Leg = RotateAround(Pivot, FRotator(18. * Stride + Tuck - (bFore ? 34. : 14.) * Climb +
            (bFore ? 26. * Lunge : -7. * Brace), 0., Side * (6. * Flight - 7. * Climb))) * BaseBody;

        const double Ground = 1. - FMath::SmoothStep(0., .34, Flight);
        if (Ground > 0.)
        {
            // The plane through the lowest authored heel and toes surrounds each foot.
            // Shortening the limb about its joint raises that plane without sliding the shoulder.
            const double Heel = bFore ? 131. : -165.;
            const double Toe = bFore ? 241. : -55.;
            const double Inner = bFore ? 52. : 54.;
            const double Outer = bFore ? 137. : 140.;
            const double Floor = FMath::Min(
                FMath::Min(Leg.TransformPosition({Heel, Side * Inner, 0.}).Z, Leg.TransformPosition({Toe, Side * Inner, 0.}).Z),
                FMath::Min(Leg.TransformPosition({Heel, Side * Outer, 0.}).Z, Leg.TransformPosition({Toe, Side * Outer, 0.}).Z));
            const double Lift = 15. * Walk * FMath::Square(FMath::Max(0., Direction * FMath::Cos(StepPhase)));
            const double VerticalReach = Pivot.Z * Leg.GetRotation().GetAxisZ().Z;
            const double Flex = Ground * (Floor - Lift) / VerticalReach;
            const FVector Joint = Leg.TransformPosition(Pivot);
            Leg.SetScale3D(FVector(1., 1., 1. + Flex));
            Leg.AddToTranslation(Joint - Leg.TransformPosition(Pivot));
        }
        const FVector Claw = bFore ? FVector(186, Side * 94, 0) : FVector(-110, Side * 97, 0);
        return BraceDragonLeg(Leg, BodyRecoil, Pivot, Claw, Flight);
    }
    default:
        return Body;
    }
}
}

FTransform RegimentCreaturePartPose(C Creature, Part Section, const FRegimentCreatureMotion& M)
{
    if (Creature == C::FireDragon)
        return CinderPartPose(Section, M);
    if (Creature == C::IceDragon)
        return FrostPartPose(Section, M);

    const double Side = Section == Part::LeftForeleg || Section == Part::LeftHindleg ? -1. : 1.;
    const double Brace = FMath::SmoothStep(.04, .23, M.StrikePhase) * (1. - FMath::SmoothStep(.26, .49, M.StrikePhase));
    const double Lunge = FMath::SmoothStep(.24, .50, M.StrikePhase) * (1. - FMath::SmoothStep(.51, .87, M.StrikePhase));
    const double Gape = FMath::SmoothStep(.14, .35, M.StrikePhase) * (1. - FMath::SmoothStep(.39, .55, M.StrikePhase));
    const double LiftSeconds = battle::SiegeLizardWindupTicks * FRegimentBattlePlayback::StepSeconds;
    const double Throw = FMath::SmoothStep(-LiftSeconds, 0., M.ShotAge) *
        (1. - FMath::SmoothStep(0., RegimentLizardTailRecoverySeconds, M.ShotAge));
    const double Recover = FMath::SmoothStep(.16, .40, M.ShotAge) * (1. - FMath::SmoothStep(.40, .85, M.ShotAge));
    const double IdleWeight = 1. - Throw;
    const double Walk = M.Walk * (1. - FMath::Max(Throw, Lunge));
    const double WeightShift = Walk * FMath::Sin(.78 * M.Phase);
    auto Body = RotateAround(LizardHips,
        FRotator(1.7 * IdleWeight * FMath::Sin(.34 * M.Phase) + 10. * Brace - 14. * Lunge - 8. * Throw + 4. * Recover,
            1.8 * WeightShift, 6. * WeightShift));
    Body.AddToTranslation(FVector(-8. * Brace + 17. * Lunge + 9. * Throw - 5. * Recover,
        5. * WeightShift, 1.5 * IdleWeight * FMath::Sin(.69 * M.Phase) + 4.2 * Walk * FMath::Square(FMath::Cos(.78 * M.Phase))));
    switch (Section)
    {
    case Part::Tail: case Part::LoadedStone:
        // The hull also pitches during the throw. Keep their combined rotation short of
        // carrying the cradle past vertical so its height peaks on the release frame.
        return RotateAround(FVector(-77, 0, 83), FRotator(-50. * Throw + 24. * Recover + 6. * Brace,
            3. * IdleWeight * FMath::Sin(.45 * M.Phase) + 12. * Walk * FMath::Sin(.78 * M.Phase - .62), 0.)) * Body;
    case Part::Neck: case Part::Head: case Part::Jaw:
    {
        const auto Neck = RotateAround(LizardRaised({67, 0, 95}),
            FRotator(7. * Brace - 10. * Lunge + 7. * Throw, -2. * WeightShift, 0.));
        if (Section == Part::Neck)
            return Neck * Body;
        const auto Head = RotateAround(LizardRaised({123, 0, 118}),
            FRotator(-2. * Brace + 8. * Lunge - 3. * Throw, 2.5 * FMath::Sin(.37 * M.Phase), 0.));
        if (Section == Part::Head)
            return Head * Neck * Body;
        const auto Jaw = RotateAround(LizardRaised({126, 0, 100}),
            FRotator(-29. * Gape - 8. * Throw, 0., 0.));
        return Jaw * Head * Neck * Body;
    }
    case Part::LeftForeleg: case Part::RightForeleg: case Part::LeftHindleg: case Part::RightHindleg:
    {
        const bool bFore = Section == Part::LeftForeleg || Section == Part::RightForeleg;
        const FVector Pivot = bFore ? LizardRaised({58, Side * 36, 91}) : FVector(-68, Side * 36, 90);
        const double StepPhase = .78 * M.Phase + (Side > 0. ? PI : 0.) - (bFore ? .52 : 0.);
        const double Swing = Walk * FMath::Sin(StepPhase);
        const double Lift = Walk * FMath::Square(FMath::Max(0., FMath::Cos(StepPhase)));
        auto Leg = RotateAround(Pivot, FRotator((bFore ? -16. : 23.) * Swing +
            M.Flight * (bFore ? -36. : -51.) + (bFore ? -14. * Brace + 27. * Lunge : -4. * Throw),
            0., Side * (bFore ? 5. * Brace : -4. * Lift)));
        // Hoist the free foot while letting the support foot absorb the trunk's bob.
        if (!bFore)
            Leg.AddToTranslation(FVector(0, 0, 7.5 * Lift - Body.GetTranslation().Z * (1. - Lift)));
        return Leg * Body;
    }
    default:
        return Body;
    }
}

FVector RegimentCreatureLaunchAt(C Creature, const FRegimentCreatureMotion& Motion)
{
    const Part Socket = Creature == C::OrcSiegeLizard ? Part::Tail : Part::Jaw;
    return RegimentCreaturePartPose(Creature, Socket, Motion).TransformPosition(RegimentFantasyCreatureMuzzle(Creature));
}

FRegimentAncientFigure BuildRegimentFallenCreature(C Creature)
{
    FRegimentAncientFigure Model;
    Model.bGenerateSimplifiedLod = true;
    const bool bDragon = Creature != C::OrcSiegeLizard;
    for (int32 I = 0; I < int32(Part::Count); ++I)
    {
        const Part Section = Part(I);
        auto Pieces = BuildCreature(Creature, false, Section);
        const double Side = Section == Part::LeftWing || Section == Part::LeftWingTip ? -1. : 1.;
        FQuat Turn = FQuat::Identity;
        FVector Pivot = FVector::ZeroVector;
        if (bDragon && (Section == Part::Head || Section == Part::Jaw || Section == Part::Neck))
        {
            Turn = FRotator(-46,12,0).Quaternion();
            Pivot = FVector(46,0,121) * 2.;
        }
        else if (Section == Part::LeftWing || Section == Part::RightWing ||
            Section == Part::LeftWingTip || Section == Part::RightWingTip)
        {
            Turn = FRotator(0, Side * 22, Side * (Creature == C::IceDragon ? 56. : 19.)).Quaternion();
            Pivot = FVector(34,Side*25,137) * 2.;
        }
        if (!bDragon)
        {
            const bool bLeft = Section == Part::LeftForeleg || Section == Part::LeftHindleg;
            const double LimbSide = bLeft ? -1. : 1.;
            switch (Section)
            {
            case Part::Neck: case Part::Head: case Part::Jaw:
                Turn = FRotator(-37, -17, 0).Quaternion();
                Pivot = LizardRaised({67, 0, 95});
                break;
            case Part::Tail: case Part::LoadedStone:
                Turn = FRotator(-4, 28, 0).Quaternion();
                Pivot = FVector(-77, 0, 83);
                break;
            case Part::LeftForeleg: case Part::RightForeleg:
                Turn = FRotator(bLeft ? 31. : -26., LimbSide * 17., 0).Quaternion();
                Pivot = LizardRaised({58, LimbSide * 36, 91});
                break;
            case Part::LeftHindleg: case Part::RightHindleg:
                Turn = FRotator(bLeft ? -34. : 29., LimbSide * 12., 0).Quaternion();
                Pivot = FVector(-68, LimbSide * 36, 90);
                break;
            default:
                break;
            }
        }
        const FTransform FallenPart(Turn, Pivot - Turn.RotateVector(Pivot));
        const FTransform Collapse(FRotator(0,0,bDragon ? 23. : 71.));
        for (auto& Piece : Pieces.Parts)
        {
            Piece.Transform = Piece.Transform * FallenPart * Collapse;
            Model.Bounds += FBox(FVector(-.5),FVector(.5)).TransformBy(Piece.Transform);
            Model.Parts.Add(MoveTemp(Piece));
        }
    }
    return Model;
}
