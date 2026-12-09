#include "RegimentFantasyCreatures.h"

namespace
{
using C = ERegimentFantasyCreature;
using P = ERegimentAncientPrimitive;
using M = ERegimentAncientMaterial;
using F = ERegimentAncientFeature;

const FVector DragonBreath(215, 0, 237);
const FVector TailCradle(-243, 20, 162);
using Part = ERegimentCreaturePart;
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
    else if (Model.Current != Part::LeftHindleg && Model.Current != Part::RightHindleg && Model.Current != Part::Tail && Model.Current != Part::LoadedStone)
    {
        const FVector Hips(-68,0,90);
        const FQuat Rear = FRotator(30,0,0).Quaternion();
        At = Hips + Rear.RotateVector(At - Hips);
        Rotation = (Rear * Rotation.Quaternion()).Rotator();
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

void DragonWing(FBuild& Model, double Side, M Bone, M Membrane, M Horn)
{
    const FVector Origin(-16, Side * 168, 181);
    const FVector Size(205, Side * 305, 24);
    const FTransform Wing(FRotator(0, 0, -Side * 17), Origin, Size);
    Piece(Model, P::BatMembrane, Membrane, Origin, Size, Wing.Rotator());
    const FVector Wrist = Wing.TransformPosition({.5, -.11, 0});
    const FVector Elbow(5, Side * 63, 154);
    Link(Model, P::Ellipsoid, Bone, {34, Side * 25, 137}, Elbow, 28, 29);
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
    Model.Current = Part::Head;
    Link(Model, P::Frustum, Hide, {105,0,167}, {46,0,121}, 66, 66);
    Link(Model, P::Frustum, Hide, {129,0,222}, {96,0,157}, 48, 48);
    Link(Model, P::Frustum, Hide, {160,0,244}, {122,0,214}, 38, 38);
    Link(Model, P::Ellipsoid, Throat, {82,0,127}, {141,0,223}, 32, 34);
    Piece(Model, P::Ellipsoid, Hide, {158,0,242}, {65,48,43});
    Piece(Model, P::BeveledBlock, Hide, {192,0,245}, {50,36,19}, FRotator(-3,0,0));
    Model.Current = Part::Jaw;
    Piece(Model, P::BeveledBlock, Throat, {190,0,229}, {49,29,10}, FRotator(-4,0,0));
    Piece(Model, P::Ellipsoid, Ridge, DragonBreath, {3,20,4}, FRotator::ZeroRotator, F::LaunchPoint);
    Model.Current = Part::Tail;
    Link(Model, P::Frustum, Hide, {-158,6,91}, {-76,0,106}, 67, 67);
    Link(Model, P::Frustum, Hide, {-220,24,71}, {-148,5,92}, 44, 44);
    Link(Model, P::Taper, Hide, {-211,21,72}, {-307,41,98}, 32, 32);
    for (double S : {-1.,1.})
    {
        Model.Current = S < 0 ? Part::LeftWing : Part::RightWing;
        DragonWing(Model, S, Ridge, Wing, Horn);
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
        Model.Current = Root.X < -85 ? Part::Tail : Root.X > 60 ? Part::Head : Part::Body;
        Link(Model, P::Taper, Ridge, Root, Root + FVector(-12,0,24), 15, 15);
    }
}

void OrcRider(FBuild& Model)
{
    Piece(Model, P::Ellipsoid, M::Leather, {-24,0,158}, {51,56,31});
    Piece(Model, P::Frustum, M::Iron, {-23,0,184}, {45,55,47}, FRotator::ZeroRotator, F::Driver);
    Piece(Model, P::Ellipsoid, M::OrcSkin, {-16,0,218}, {33,38,33});
    Piece(Model, P::BeveledBlock, M::OrcSkin, {-3,0,212}, {20,31,14});
    Piece(Model, P::Ellipsoid, M::Dark, {-22,0,230}, {32,40,16});
    for (double S : {-1.,1.})
    {
        Link(Model, P::Taper, M::OrcSkin, {-21,15*S,219}, {-34,30*S,226}, 13, 13);
        Link(Model, P::Taper, M::Ivory, {2,11*S,209}, {6,13*S,219}, 7, 7);
        Link(Model, P::Ellipsoid, M::Leather, {-23,15*S,155}, {1,35*S,142}, 19, 20);
        Link(Model, P::Frustum, M::Dark, {-8,48*S,120}, {1,35*S,145}, 15, 17);
        Piece(Model, P::BeveledBlock, M::Leather, {-4,47*S,119}, {21,17,12});
        Link(Model, P::Ellipsoid, M::OrcSkin, {-22,22*S,201}, {-3,34*S,180}, 16, 16);
        Link(Model, P::Ellipsoid, M::OrcSkin, {-4,34*S,180}, {17,24*S,179}, 14, 14);
        Link(Model, P::BeveledBlock, M::Hemp, {17,24*S,179}, {85,42*S,121}, 3.5, 3.5);
        Link(Model, P::BeveledBlock, M::Hemp, {85,42*S,121}, {144,37*S,118}, 3.5, 3.5);
    }
}

void SiegeLizard(FBuild& Model)
{
    Piece(Model, P::Ellipsoid, M::Hide, {-8,0,86}, {219,121,107});
    Piece(Model, P::Ellipsoid, M::Ochre, {82,0,96}, {107,91,72});
    Piece(Model, P::Ellipsoid, M::Hide, {123,0,118}, {91,86,60});
    Piece(Model, P::BeveledBlock, M::Hide, {150,0,121}, {56,69,21});
    Piece(Model, P::Ellipsoid, M::Ochre, {145,0,98}, {66,63,18});
    Model.Current = Part::Tail;
    Link(Model, P::Frustum, M::Hide, {-159,6,67}, {-77,0,83}, 75, 75);
    Link(Model, P::Frustum, M::Hide, {-210,17,80}, {-150,5,67}, 51, 51);
    Link(Model, P::Taper, M::Hide, {-202,15,78}, {-247,20,147}, 35, 35);
    Piece(Model, P::Ellipsoid, M::Hide, {-242,20,144}, {68,58,18});
    for (double Side : {-1.,1.})
        Link(Model, P::Frustum, M::Ochre, {-213,20+Side*11,137}, {-260,20+Side*24,160}, 13, 14);
    Piece(Model, P::Ellipsoid, M::Ochre, TailCradle, {6,6,6}, FRotator::ZeroRotator, F::LaunchPoint);
    Model.Current = Part::LoadedStone;
    Piece(Model, P::Ellipsoid, M::GreyWool, TailCradle, {32,30,31});
    Model.Current = Part::Body;
    Piece(Model, P::BeveledBlock, M::Leather, {-23,0,137}, {86,72,17});
    for (double S : {-1.,1.})
    {
        Model.Current = S < 0 ? Part::LeftForeleg : Part::RightForeleg;
        Leg(Model, M::Hide, M::Ivory, {58,36*S,91}, {48,68*S,71}, {85,64*S,76}, {98,64*S,69}, 30);
        Model.Current = S < 0 ? Part::LeftHindleg : Part::RightHindleg;
        Leg(Model, M::Hide, M::Ivory, {-68,36*S,90}, {-42,81*S,56}, {-84,81*S,25}, {-78,86*S,9}, 43);
        Model.Current = Part::Body;
        Piece(Model, P::Ellipsoid, M::Ochre, {130,38*S,132}, {23,9,13}, FRotator(-14,0,0));
        Piece(Model, P::Ellipsoid, M::Dark, {135,42*S,133}, {8,4,8});
        for (const double X : {129.,148.,164.})
            Link(Model, P::Taper, M::Ivory, {X,28*S,114}, {X+2,29*S,103}, 6, 6);
        for (const double X : {-53.,9.})
        {
            Link(Model, P::BeveledBlock, M::Leather, {X,25*S,141}, {X,57*S,104}, 9, 9);
            Link(Model, P::BeveledBlock, M::Leather, {X,57*S,104}, {X,52*S,62}, 9, 9);
        }
        // Open wicker panniers carry stones aft of the rider and clear of his legs.
        Piece(Model, P::BeveledBlock, M::Wicker, {-74,49*S,107}, {46,32,28});
        Piece(Model, P::Ellipsoid, M::GreyWool, {-76,49*S,124}, {31,29,30});
        if (!Model.bSimplified)
        {
            Piece(Model, P::Ellipsoid, M::Iron, {-62,55*S,122}, {18,16,19});
            Link(Model, P::BeveledBlock, M::Hemp, {-92,61*S,100}, {-89,49*S,131}, 4, 4);
        }
        for (const double X : {91.,111.,130.})
            Link(Model, P::Taper, M::Bronze, {X,24*S,141}, {X-11,34*S,158}, 16, 16);
    }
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
    return Creature == C::OrcSiegeLizard ? TailCradle : DragonBreath * 2.;
}

FTransform RegimentCreaturePartPose(C Creature, Part Section, const FRegimentCreatureMotion& M)
{
    const bool bDragon = Creature != C::OrcSiegeLizard;
    const double Size = bDragon ? 2. : 1.;
    const double Side = Section == Part::LeftWing || Section == Part::LeftForeleg || Section == Part::LeftHindleg ? -1. : 1.;
    const double Swing = FMath::Sin(M.Phase) * M.Walk;
    const double Strike = FMath::Sin(PI * M.StrikePhase);
    const double Shot = M.ShotAge >= 0. && M.ShotAge < .85 ? FMath::Sin(PI * M.ShotAge / .85) : 0.;
    FVector Pivot = FVector::ZeroVector;
    FRotator Turn = FRotator::ZeroRotator;
    switch (Section)
    {
    case Part::LeftWing: case Part::RightWing:
    {
        Pivot = {34, Side * 25, 137};
        const double Glide = FMath::SmoothStep(-.2, .5, FMath::Sin(M.Phase * .24));
        Turn.Roll = -Side * FMath::Lerp(57. + 2. * Swing, -8. + 38. * Glide * FMath::Sin(M.Phase), M.Flight);
        break;
    }
    case Part::Head: case Part::Jaw:
        Pivot = {46,0,121};
        Turn.Pitch = -16. * Strike + 8. * Shot;
        break;
    case Part::Tail: case Part::LoadedStone:
        Pivot = bDragon ? FVector(-76,0,106) : FVector(-77,0,83);
        Turn.Yaw = bDragon ? 9. * Swing + 13. * Strike : 0.;
        Turn.Pitch = bDragon ? 6. * M.Flight : -62. * Shot;
        break;
    case Part::LeftForeleg: case Part::RightForeleg: case Part::LeftHindleg: case Part::RightHindleg:
    {
        const bool Fore = Section == Part::LeftForeleg || Section == Part::RightForeleg;
        Pivot = Fore ? FVector(54,Side*26,118) : FVector(-65,Side*22,113);
        if (!bDragon)
            Pivot = Fore ? FVector(40,Side*36,155) : FVector(-68,Side*36,90);
        Turn.Pitch = Side * Swing * (Fore ? 23. : -23.) + M.Flight * (Fore ? -36. : -51.) + (Fore ? 25. * Strike : 0.);
        break;
    }
    default: break;
    }
    Pivot *= Size;
    const auto Around = [](FVector Center, FQuat Q) { return FTransform(Q, Center - Q.RotateVector(Center)); };
    FTransform Delta = Around(Pivot, Turn.Quaternion());
    if (Section == Part::Jaw)
        Delta = Around(FVector(158,0,237)*Size, FRotator(-25.*Shot - 18.*Strike,0,0).Quaternion()) * Delta;
    if (bDragon)
        Delta.AddToTranslation(FVector(-19.*Shot + 16.*Strike,0,0));
    return Delta;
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
        const double Side = Section == Part::LeftWing ? -1. : 1.;
        FQuat Turn = FQuat::Identity;
        FVector Pivot = FVector::ZeroVector;
        if (bDragon && (Section == Part::Head || Section == Part::Jaw))
        {
            Turn = FRotator(-46,12,0).Quaternion();
            Pivot = FVector(46,0,121) * 2.;
        }
        else if (Section == Part::LeftWing || Section == Part::RightWing)
        {
            Turn = FRotator(0,Side*22,Side*19).Quaternion();
            Pivot = FVector(34,Side*25,137) * 2.;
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
