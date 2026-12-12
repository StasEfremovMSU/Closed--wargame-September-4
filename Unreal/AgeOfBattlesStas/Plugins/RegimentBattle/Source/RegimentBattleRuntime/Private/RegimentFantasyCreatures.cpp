#include "RegimentFantasyCreatures.h"

namespace
{
using C = ERegimentFantasyCreature;
using P = ERegimentAncientPrimitive;
using M = ERegimentAncientMaterial;
using F = ERegimentAncientFeature;

const FVector DragonBreath(215, 0, 237);
const FVector CinderBreath(434, 0, 463);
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
    const FVector Wrist = Wing.TransformPosition({.5, -.11, 0});
    const FVector Elbow(5, Side * 63, 154);
    Link(Model, P::Ellipsoid, Bone, {34, Side * 25, 137}, Elbow, 28, 29);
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
    Piece(Model, P::Ellipsoid, Ridge, bIce ? DragonBreath : CinderBreath * .5, {3,20,4}, FRotator::ZeroRotator, F::LaunchPoint);
    Model.Current = Part::Tail;
    Link(Model, P::Frustum, Hide, {-158,6,91}, {-76,0,106}, 67, 67);
    Model.Current = Part::TailTip;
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
        if (Root.X < -85)
            Model.Current = Root.X < -150 ? Part::TailTip : Part::Tail;
        else
            Model.Current = Root.X > 60 ? Part::Neck : Part::Body;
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
    if (Creature == C::FireDragon)
        return CinderBreath;
    return Creature == C::OrcSiegeLizard ? TailCradle : DragonBreath * 2.;
}

namespace
{
FTransform RotateAround(FVector Pivot, FRotator Rotation)
{
    const FQuat Q = Rotation.Quaternion();
    return FTransform(Q, Pivot - Q.RotateVector(Pivot));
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
    if (Age >= 0. && Age < .92)
    {
        if (Age < .12)
            return FMath::Lerp(1., 32., Age / .12);
        if (Age < .32)
            return FMath::Lerp(32., 42., (Age - .12) / .20);
        return FMath::Lerp(42., 60., (Age - .32) / .60);
    }

    // Spell casting gives the full anticipation room to play before the pulse.
    if (SpellWindup < .62)
        return FMath::Lerp(1., 26., FMath::Clamp(SpellWindup / .62, 0., 1.));
    return FMath::Lerp(26., 60., FMath::Clamp((SpellWindup - .62) / .38, 0., 1.));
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
    const auto Flight = SampleCinder(CinderFlight, CinderClipFrame(Phase, 42.));
    const auto Breath = SampleCinder(CinderBreathWindup, CinderBreathFrame(M.ShotAge, M.SpellWindup));

    // The battle clock places bite contact at phase .5 and starts breath at age zero.
    const double Strike = M.StrikePhase;
    const double Brace = FMath::SmoothStep(.02, .20, Strike) * (1. - FMath::SmoothStep(.22, .49, Strike));
    const double Lunge = FMath::SmoothStep(.25, .50, Strike) * (1. - FMath::SmoothStep(.50, .78, Strike));
    const double Bite = FMath::SmoothStep(.14, .38, Strike) * (1. - FMath::SmoothStep(.42, .61, Strike));
    const double Release = FMath::SmoothStep(0., .12, M.ShotAge) * (1. - FMath::SmoothStep(.14, .49, M.ShotAge));
    const double Recoil = FMath::SmoothStep(.12, .31, M.ShotAge) * (1. - FMath::SmoothStep(.31, .92, M.ShotAge));
    const double Walk = M.Walk * (1. - FMath::Max(Release, Lunge));
    const double Step = Walk * FMath::Sin(Phase);
    const double IdleWeight = (1. - Air) * (1. - .65 * Walk);
    const double Bank = Air * (Flight.Bank + 10. * FMath::Sin(.39 * Phase));
    const double Glide = FMath::Lerp(.16 * FMath::SmoothStep(-.2, .75, FMath::Sin(.27 * Phase)), .78, HighAir);
    const double Stroke = 1. - Glide;

    auto Body = RotateAround(FVector(0, 0, 210),
        FRotator(3. * Air + 13. * Climb + 4. * Rise * Air - 3. * Lunge + 2. * Recoil + Step,
            0., Bank + Idle.Bank * IdleWeight + 1.3 * Step));
    Body.AddToTranslation(FVector(20. * Air * Release, 0., Air * Flight.Bob * Stroke +
        IdleWeight * Idle.Bob + (1. - Air) * 2. * FMath::Square(Step)));

    switch (Section)
    {
    case Part::LeftWing: case Part::RightWing: case Part::LeftWingTip: case Part::RightWingTip:
    {
        // Cinder's bind wings are raised. Lower them through the shoulder;
        // the outer mesh shares the transform so the continuous membrane cannot split.
        const double Open = FMath::SmoothStep(0., .84, Air);
        const double Swing = 52. + (Flight.Wing - 52.) * Stroke + 7. * Climb;
        return RotateAround(FVector(68, Side * 50, 274),
            FRotator(3. * Open + 4. * Climb, 3. * Side * Open,
                Side * (Open * Swing + Idle.Wing * IdleWeight + Breath.Wing - 3. * Lunge))) * Body;
    }
    case Part::Neck: case Part::Head: case Part::Jaw:
    {
        auto Neck = RotateAround(FVector(92, 0, 242),
            Idle.Neck * IdleWeight + Flight.Neck * Air + Breath.Neck +
                FRotator(13. * Brace - 16. * Lunge - 1.5 * Step + 3. * Climb + 6. * Recoil,
                    0., -Bank * .35));
        Neck.AddToTranslation(FVector(-8. * Brace + 12. * Lunge + 12. * Release - 14. * Recoil, 0., 0.));
        if (Section == Part::Neck)
            return Neck * Body;
        const auto Head = RotateAround(FVector(244, 0, 428),
            Idle.Head * IdleWeight + Flight.Head * Air + Breath.Head +
                FRotator(-6. * Brace + 4. * Lunge - 3. * Climb, -2. * Step, -Bank * .20));
        if (Section == Part::Head)
            return Head * Neck * Body;
        const auto Jaw = RotateAround(FVector(316, 0, 474), FRotator(Air * Flight.Jaw + Breath.Jaw - 27. * Bite, 0., 0.));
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
        return RotateAround(Pivot, Turn) * Body;
    }
    default:
        return Body;
    }
}


FTransform DragonPartPose(Part Section, const FRegimentCreatureMotion& M)
{
    const double Flight = FMath::Clamp(M.Flight, 0., 1.);
    const double Side = Section == Part::LeftWing || Section == Part::LeftWingTip ||
        Section == Part::LeftForeleg || Section == Part::LeftHindleg ? -1. : 1.;
    const double Phase = M.Phase;
    const double Climb = M.Climb * 4. * Flight * (1. - Flight);
    const double Bank = 13. * FMath::Sin(.39 * Phase) * Flight;
    const double Glide = FMath::SmoothStep(-.2, .75, FMath::Sin(.27 * Phase));
    const double Stroke = FMath::Lerp(43., 10., Glide);

    // The battle clock places bite contact at phase .5 and starts breath at age zero.
    const double Strike = M.StrikePhase;
    const double Brace = FMath::SmoothStep(.02, .20, Strike) * (1. - FMath::SmoothStep(.22, .49, Strike));
    const double Lunge = FMath::SmoothStep(.25, .50, Strike) * (1. - FMath::SmoothStep(.50, .83, Strike));
    const double Bite = FMath::SmoothStep(.14, .38, Strike) * (1. - FMath::SmoothStep(.42, .61, Strike));
    const double Release = FMath::SmoothStep(0., .11, M.ShotAge) *
        (1. - FMath::SmoothStep(.13, .62, M.ShotAge));
    const double Recoil = M.ShotAge >= 0. ? FMath::SmoothStep(.08, .30, M.ShotAge) *
        (1. - FMath::SmoothStep(.30, .92, M.ShotAge)) : 0.;
    const double Charge = FMath::SmoothStep(.03, .55, M.SpellWindup) *
        (1. - FMath::SmoothStep(.78, 1., M.SpellWindup));
    const double Walk = M.Walk * (1. - FMath::Max(Release, Charge));
    const double Step = Walk * FMath::Sin(Phase);

    auto Body = RotateAround(FVector(0, 0, 206),
        FRotator(8. * Climb + 2. * Recoil - 3. * Lunge + 2. * Step, 0., Bank + 3. * Step));
    Body.AddToTranslation(FVector(0., 0., Flight * 7. * FMath::Sin(Phase - .65) +
        (1. - Flight) * (2. * FMath::Sin(.52 * Phase) + 3. * FMath::Square(Step))));

    switch (Section)
    {
    case Part::LeftWing: case Part::RightWing: case Part::LeftWingTip: case Part::RightWingTip:
    {
        const double WingPhase = Phase + Side * .18;
        const double Fold = FMath::Lerp(57. + 3. * Side * Step,
            -5. + Stroke * FMath::Sin(WingPhase) + 10. * Climb - 6. * Lunge, Flight);
        const auto Wing = RotateAround(FVector(68, Side * 50, 274),
            FRotator(Flight * (5. * FMath::Sin(WingPhase - .6) + 8. * Climb),
                Side * FMath::Lerp(9., 7. * FMath::Sin(WingPhase - 1.), Flight), -Side * Fold));
        if (Section == Part::LeftWing || Section == Part::RightWing)
            return Wing * Body;
        // The membrane follows through after the shoulder stroke and rotates at the elbow.
        const auto Tip = RotateAround(FVector(10, Side * 126, 308),
            FRotator(0., Side * 4. * Flight * FMath::Sin(WingPhase - .9),
                -Side * Flight * (9. * FMath::Sin(WingPhase - .72) - 6. * Climb)));
        return Tip * Wing * Body;
    }
    case Part::Neck: case Part::Head: case Part::Jaw:
    {
        const double Aim = 13. * Brace - 16. * Lunge - 12. * Release + 7. * Recoil + 13. * Charge;
        auto Neck = RotateAround(FVector(92, 0, 242),
            FRotator(Aim - 2. * Step + 3. * Climb, 3. * FMath::Sin(Phase - .45) * Flight, -Bank * .35));
        Neck.AddToTranslation(FVector(-13. * Brace + 18. * Lunge + 19. * Release - 13. * Recoil, 0., 0.));
        if (Section == Part::Neck)
            return Neck * Body;
        const auto Head = RotateAround(FVector(244, 0, 428),
            FRotator(-6. * Brace + 4. * Lunge + 5. * Release - 3. * Charge, -2. * Step, -Bank * .25));
        if (Section == Part::Head)
            return Head * Neck * Body;
        const auto Jaw = RotateAround(FVector(316, 0, 474),
            FRotator(-32. * Release - 15. * Recoil - 29. * Bite - 19. * Charge, 0., 0.));
        return Jaw * Head * Neck * Body;
    }
    case Part::Tail: case Part::TailTip:
    {
        const auto Tail = RotateAround(FVector(-152, 0, 212),
            FRotator(Flight * (4. + 6. * FMath::Sin(Phase - .75)) + 6. * Lunge - 7. * Climb,
                8. * Walk * FMath::Sin(Phase - .4) + Flight * 7. * FMath::Sin(.55 * Phase - .65), -Bank * .3));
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
        const double Stride = (bFore ? 1. : -1.) * Side * Walk * FMath::Sin(Phase - (bFore ? 0. : .25));
        const double Tuck = Flight * ((bFore ? -36. : -50.) + 5. * FMath::Sin(Phase - 1.2));
        return RotateAround(Pivot, FRotator(18. * Stride + Tuck - (bFore ? 32. : 12.) * Climb +
            (bFore ? 26. * Lunge : -7. * Brace), 0., Side * (6. * Flight - 7. * Climb))) * Body;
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
        return DragonPartPose(Section, M);

    const double Side = Section == Part::LeftForeleg || Section == Part::LeftHindleg ? -1. : 1.;
    const double Swing = FMath::Sin(M.Phase) * M.Walk;
    const double Strike = FMath::Sin(PI * M.StrikePhase);
    const double Shot = M.ShotAge >= 0. && M.ShotAge < .85 ? FMath::Sin(PI * M.ShotAge / .85) : 0.;
    FVector Pivot = FVector::ZeroVector;
    FRotator Turn = FRotator::ZeroRotator;
    switch (Section)
    {
    case Part::Tail: case Part::LoadedStone:
        Pivot = FVector(-77,0,83);
        Turn.Pitch = -62. * Shot;
        break;
    case Part::LeftForeleg: case Part::RightForeleg: case Part::LeftHindleg: case Part::RightHindleg:
    {
        const bool Fore = Section == Part::LeftForeleg || Section == Part::RightForeleg;
        Pivot = Fore ? FVector(40,Side*36,155) : FVector(-68,Side*36,90);
        Turn.Pitch = Side * Swing * (Fore ? 23. : -23.) + M.Flight * (Fore ? -36. : -51.) + (Fore ? 25. * Strike : 0.);
        break;
    }
    default: break;
    }
    return RotateAround(Pivot, Turn);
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
