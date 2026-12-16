#include "RegimentMusicians.h"

#include "RegimentAncientFigures.h"
#include "RegimentBattleAudio.h"
#include "Math/RotationMatrix.h"

#define LOCTEXT_NAMESPACE "RegimentMusicians"

namespace
{
using E = ERegimentInstrument;
using P = ERegimentAncientPrimitive;
using M = ERegimentAncientMaterial;

void Add(FRegimentAncientFigure& Figure, P Shape, M Material, FVector At, FVector Size, FRotator Rotation = FRotator::ZeroRotator)
{
    const FTransform Pose(Rotation, At, Size);
    Figure.Parts.Add({Shape, Material, Pose, ERegimentAncientFeature::None});
    Figure.Bounds += FBox(FVector(-.5), FVector(.5)).TransformBy(Pose);
}

void Tube(FRegimentAncientFigure& Figure, FVector From, FVector To, double Diameter, M Material,
    P Shape = P::Disc)
{
    Add(Figure, Shape, Material, (From + To) * .5, {Diameter, Diameter, FVector::Distance(From, To)},
        FRotationMatrix::MakeFromZ(To - From).Rotator());
}

void Bell(FRegimentAncientFigure& Figure, FVector Start, FVector End, double Diameter, M Material)
{
    const FVector Axis = (End - Start).GetSafeNormal();
    const auto Rotation = FRotationMatrix::MakeFromZ(Axis).Rotator();
    Tube(Figure, Start, End, Diameter, Material, P::Frustum);
    Add(Figure, P::Ring, Material, End + Axis, {Diameter * 1.03, Diameter * 1.03, 3.0}, Rotation);
    Add(Figure, P::Disc, M::Dark, End - Axis * 1.2, {Diameter * .84, Diameter * .84, .75}, Rotation);
}

void Drum(FRegimentAncientFigure& Figure)
{
    Add(Figure, P::Disc, M::Paint, FVector::ZeroVector, {46, 46, 32});
    for (double Height : {-17., 17.})
    {
        Add(Figure, P::Disc, M::Wood, {0, 0, Height}, {49, 49, 4.0});
        Add(Figure, P::Disc, M::Linen, {0, 0, Height * 1.13}, {44.5, 44.5, 1.8});
    }
    for (int32 Index = 0; Index < 6; ++Index)
    {
        const double Angle = Index * UE_DOUBLE_PI / 3.;
        const FVector Upper(FMath::Cos(Angle) * 23.9, FMath::Sin(Angle) * 23.9, 15.);
        const FVector Lower(FMath::Cos(Angle + UE_DOUBLE_PI / 6.) * 23.9,
            FMath::Sin(Angle + UE_DOUBLE_PI / 6.) * 23.9, -15.);
        const FVector Next(FMath::Cos(Angle + UE_DOUBLE_PI / 3.) * 23.9,
            FMath::Sin(Angle + UE_DOUBLE_PI / 3.) * 23.9, 15.);
        Tube(Figure, Upper, Lower, 1.9, M::Linen);
        Tube(Figure, Lower, Next, 1.9, M::Linen);
    }
    Tube(Figure, {-16, -14, 20}, {16, 13, 23}, 2.2, M::Wood);
    Tube(Figure, {-12, 15, 20}, {14, -14, 25}, 2.2, M::Wood);
}

void Kettles(FRegimentAncientFigure& Figure)
{
    // The bowls hang on opposite sides of the withers. A raised yoke clears the neck.
    constexpr double RackHeight = 32.;
    constexpr double RackHalfWidth = 24.;
    for (double Side : {-1., 1.})
    {
        const double Span = Side < 0. ? 38. : 32.;
        const double Center = Side * 45.;
        Add(Figure, P::Ellipsoid, M::Bronze, {0, Center, -5}, {Span, Span, 34.});
        Add(Figure, P::Disc, M::Linen, {0, Center, 8}, {Span, Span, 3.});
        Add(Figure, P::Ring, M::Leather, {0, Center, 7}, {Span + 2., Span + 2., 4.});
        Tube(Figure, {-15, Center + Side, 11}, {15, Center - Side * 3., 13}, 2.3, M::Wood);
        Tube(Figure, {-8, Center, 7}, {-8, Side * RackHalfWidth, RackHeight}, 4, M::Leather, P::Block);
    }
    Tube(Figure, {-8, -RackHalfWidth, RackHeight}, {-8, RackHalfWidth, RackHeight}, 4, M::Leather, P::Block);
}

void OrcDrums(FRegimentAncientFigure& Figure)
{
    for (double Side : {-1., 1.})
    {
        const double Y = Side * 26.;
        Add(Figure, P::Disc, M::Wood, {0, Y, -2}, {32, 32, 25});
        for (double Z : {-14., 10.})
            Add(Figure, P::Disc, M::Iron, {0, Y, Z}, {35, 35, 4});
        Add(Figure, P::Disc, M::Hide, {0, Y, 12.5}, {30, 30, 2.});
        Tube(Figure, {-13, Y + Side * 4., 10}, {-31, Side * 13., 38}, 4., M::Leather, P::Block);
        const FVector MalletTip(5, Y - Side * 5., 17);
        Tube(Figure, {-19, Y + Side * 7., 27}, MalletTip, 2.8, M::Wood);
        Add(Figure, P::Ellipsoid, M::Hide, MalletTip, {6, 6, 6});
    }
}

void Shell(FRegimentAncientFigure& Figure, bool bJapanese)
{
    const M Body = bJapanese ? M::Ivory : M::Linen;
    const M Cord = bJapanese ? M::Paint : M::Bronze;
    Add(Figure, P::Ellipsoid, Body, {7, 0, 0}, {31, 20, 20});
    Add(Figure, P::Ellipsoid, Body, {24, 0, 2}, {23, 16, 16});
    Add(Figure, P::Ellipsoid, Body, {34, 0, 4}, {14, 10, 10});
    Add(Figure, P::Taper, Body, {40, 0, 5}, {11, 10, 14}, FRotator(90, 0, 0));
    for (int32 Index = 0; Index < 4; ++Index)
    {
        const double Diameter = 21. - 3.3 * Index;
        Add(Figure, P::Ring, bJapanese ? M::Leather : M::Ochre, {8. + 7.3 * Index, 0, 1.2 * Index},
            {Diameter, Diameter, 1.85}, FRotator(90, 0, 0));
    }
    Tube(Figure, {-16, 0, 0}, {-5, 0, 0}, 7., bJapanese ? M::Wood : M::Bronze, P::Frustum);
    Tube(Figure, {-6, -7, -5}, {31, -4, -2}, 2.9, Cord);
    Tube(Figure, {-6, 7, -5}, {31, 4, -2}, 2.9, Cord);
}
}

ERegimentInstrument RegimentMusicians::Instrument(FStringView Era, FStringView Faction, bool bMounted)
{
    if (Era.Equals(TEXT("ancient")))
    {
        if (Faction.Equals(TEXT("rome")))
            return bMounted ? E::StraightTrumpet : E::RomanCornu;
        if (Faction.Equals(TEXT("sparta")) || Faction.Equals(TEXT("greece")))
            return bMounted ? E::StraightTrumpet : E::Aulos;
        if (Faction.Equals(TEXT("gauls")))
            return bMounted ? E::Horn : E::Carnyx;
        if (Faction.Equals(TEXT("egypt")))
            return E::StraightTrumpet;
        if (Faction.Equals(TEXT("porus")))
            return bMounted ? E::KettleDrums : E::WarConch;
        if (Faction.Equals(TEXT("parthians")))
            return E::KettleDrums;
        return bMounted ? E::StraightTrumpet : E::Horn;
    }
    if (Era.Equals(TEXT("sengoku")))
        return E::Horagai;
    if (Faction.Equals(TEXT("ottomans")))
        return bMounted ? E::KettleDrums : E::Zurna;
    if (Era.Equals(TEXT("high_medieval")))
    {
        if (Faction.Equals(TEXT("mongols")) || Faction.Equals(TEXT("golden_horde")))
            return bMounted ? E::KettleDrums : E::Drum;
        if (Faction.Equals(TEXT("saracens")))
            return bMounted ? E::KettleDrums : E::Horn;
        if (Faction.Equals(TEXT("byzantium")))
            return E::StraightTrumpet;
        if (Faction.Equals(TEXT("rus")) || Faction.Equals(TEXT("anglo_saxons")))
            return E::Horn;
        return bMounted ? E::Trumpet : E::Horn;
    }
    if (Era.Equals(TEXT("late_medieval")) && Faction.Equals(TEXT("swiss")))
        return bMounted ? E::Trumpet : E::Fife;
    if (Era.Equals(TEXT("renaissance")))
    {
        if (Faction.Equals(TEXT("cossacks")))
            return bMounted ? E::KettleDrums : E::Drum;
        if (Faction.Equals(TEXT("german_principalities")))
            return bMounted ? E::Trumpet : E::Fife;
    }
    if (Era.Equals(TEXT("napoleonic")) && Faction.Equals(TEXT("britain")))
        return bMounted ? E::Trumpet : E::Fife;
    if (Era.Equals(TEXT("magical_medieval")))
    {
        if (Faction.Equals(TEXT("humans")))
            return E::Trumpet;
        if (Faction.Equals(TEXT("undead")))
            return E::RomanCornu;
        if (Faction.Equals(TEXT("elves")))
            return bMounted ? E::ElvenFlute : E::ElvenHorn;
        if (Faction.Equals(TEXT("orcs")))
            return bMounted ? E::KettleDrums : E::OrcDrums;
    }
    if (Era.Equals(TEXT("fantasy")))
    {
        if (Faction.Equals(TEXT("elves")))
            return bMounted ? E::Horn : E::Fife;
        if (Faction.Equals(TEXT("orcs")) || Faction.Equals(TEXT("giants")))
            return E::KettleDrums;
        if (Faction.Equals(TEXT("beastmen")) || Faction.Equals(TEXT("undead")))
            return E::Horn;
    }
    return bMounted ? E::Trumpet : E::Drum;
}

ERegimentSound RegimentMusicians::Signal(E Instrument)
{
    switch (Instrument)
    {
    case E::KettleDrums: case E::OrcDrums: return ERegimentSound::KettleSignal;
    case E::Horn: return ERegimentSound::AttackSignal;
    case E::Trumpet: case E::StraightTrumpet: return ERegimentSound::Rally;
    case E::RomanCornu: return ERegimentSound::CornuSignal;
    case E::Aulos: return ERegimentSound::AulosSignal;
    case E::Fife: case E::ElvenFlute: case E::ElvenHorn: return ERegimentSound::FifeSignal;
    case E::Horagai: case E::WarConch: return ERegimentSound::ConchSignal;
    case E::Carnyx: return ERegimentSound::CarnyxSignal;
    case E::Zurna: return ERegimentSound::ZurnaSignal;
    default: return ERegimentSound::RegimentSignal;
    }
}

FText RegimentMusicians::RoleName(E Instrument)
{
    switch (Instrument)
    {
    case E::Drum: case E::OrcDrums: return LOCTEXT("Drummer", "Барабанщик");
    case E::KettleDrums: return LOCTEXT("Kettledrummer", "Литаврист");
    case E::Horn: case E::ElvenHorn: return LOCTEXT("HornPlayer", "Горнист");
    case E::Trumpet: case E::StraightTrumpet: return LOCTEXT("Trumpeter", "Трубач");
    case E::RomanCornu: return LOCTEXT("CornuPlayer", "Горнист с корну");
    case E::Aulos: return LOCTEXT("AulosPlayer", "Музыкант с авлосом");
    case E::Fife: case E::ElvenFlute: return LOCTEXT("Fifer", "Флейтист");
    case E::Horagai: return LOCTEXT("HoragaiPlayer", "Музыкант с хорагаем");
    case E::Carnyx: return LOCTEXT("CarnyxPlayer", "Трубач с карниксом");
    case E::Zurna: return LOCTEXT("ZurnaPlayer", "Музыкант с зурной");
    case E::WarConch: return LOCTEXT("ConchPlayer", "Музыкант с боевой раковиной");
    default: return LOCTEXT("Musician", "Музыкант");
    }
}

FRegimentAncientFigure RegimentMusicians::Build(E Instrument, bool bAncient)
{
    FRegimentAncientFigure Figure;
    switch (Instrument)
    {
    case E::Drum:
        Drum(Figure);
        break;
    case E::KettleDrums:
        Kettles(Figure);
        break;
    case E::OrcDrums:
        OrcDrums(Figure);
        break;
    case E::Horn:
        Tube(Figure, {-23, 0, -5}, {-10, 0, -8}, 6.5, M::Ivory);
        Tube(Figure, {-11, 0, -8}, {4, 0, -5}, 11., M::Ivory);
        Tube(Figure, {2, 0, -5}, {15, 0, 0}, 16., M::Ivory);
        Bell(Figure, {13, 0, 0}, {28, 0, 12}, 25., M::Ivory);
        Add(Figure, P::Ring, M::Bronze, {-20, 0, -6}, {8.5, 8.5, 3.}, FRotator(90, 0, 0));
        if (bAncient)
        {
            Tube(Figure, {-23, 0, -5}, {-31, 0, 25}, 5., M::Ivory);
            Tube(Figure, {-31, 0, 25}, {-37, -14, 21}, 3.8, M::Bronze);
        }
        break;
    case E::ElvenHorn:
    {
        // The narrow throat passes through the grip. The flare sweeps out past the forearm.
        const FVector Neck(0, 0, -2);
        const FVector Heel(6, 2, -15);
        const FVector Turn(18, 5, -20);
        const FVector Flare(29, 8, -16);
        Tube(Figure, {-3, 0, 16}, {0, 0, -4}, 6.5, M::Ivory);
        Tube(Figure, {-4, 0, 15}, {-5, 0, 20}, 8.5, M::ElfGold, P::Frustum);
        Tube(Figure, Neck, Heel, 8.5, M::Ivory, P::Frustum);
        Tube(Figure, Heel, Turn, 12.0, M::Ivory, P::Frustum);
        Tube(Figure, Turn, Flare, 16.0, M::Ivory, P::Frustum);
        Tube(Figure, Heel - FVector(1.0, 0, .6), Heel + FVector(1.2, .4, -.4), 10.8, M::ElfGold);
        const FVector Mouth(39, 11, -7);
        const FVector Axis = (Mouth - Flare).GetSafeNormal();
        const FRotator TurnToMouth = FRotationMatrix::MakeFromZ(Axis).Rotator();
        Tube(Figure, Flare, Mouth - Axis * .4, 25.0, M::ElfGold, P::Frustum);
        Add(Figure, P::Ring, M::ElfGold, Mouth + Axis, {26, 26, 3.2}, TurnToMouth);
        Add(Figure, P::Disc, M::Dark, Mouth, {22, 22, .7}, TurnToMouth);
        break;
    }
    case E::Trumpet:
        Tube(Figure, {-37, 0, 0}, {19, 0, 0}, 4.7, M::Bronze);
        Tube(Figure, {-42, 0, 0}, {-36, 0, 0}, 8., M::Bronze, P::Frustum);
        Tube(Figure, {-25, 0, 0}, {-25, 0, -13}, 2.4, M::Bronze);
        Tube(Figure, {-25, 0, -13}, {14, 0, -13}, 3.3, M::Bronze);
        Tube(Figure, {14, 0, -13}, {19, 0, 0}, 3.2, M::Bronze);
        Tube(Figure, {16, 0, 0}, {31, 0, 0}, 10., M::Bronze, P::Frustum);
        Bell(Figure, {29, 0, 0}, {43, 0, 0}, 19., M::Bronze);
        break;
    case E::StraightTrumpet:
        Tube(Figure, {-36, 0, 0}, {-31, 0, 0}, 7.4, M::Ivory, P::Frustum);
        Tube(Figure, {-33, 0, 0}, {13, 0, 0}, 4.5, M::Bronze);
        Tube(Figure, {12, 0, 0}, {25, 0, 0}, 8.8, M::Bronze, P::Frustum);
        Bell(Figure, {24, 0, 0}, {37, 0, 0}, 17.5, M::Bronze);
        break;
    case E::RomanCornu:
    {
        const auto RimPoint = [](int32 Index)
        {
            const double Angle = FMath::DegreesToRadians(36. + 29. * Index);
            return FVector(FMath::Cos(Angle) * 37., 0, FMath::Sin(Angle) * 38.);
        };
        for (int32 Index = 0; Index < 9; ++Index)
            Tube(Figure, RimPoint(Index), RimPoint(Index + 1), 5.0 + Index * .32, M::Bronze);
        Tube(Figure, {-30, 0, -21}, {27, 0, 22}, 4.4, M::Wood);
        Tube(Figure, {31, 0, 24}, {40, 0, 20}, 7.5, M::Bronze);
        Bell(Figure, RimPoint(9), RimPoint(9) + FVector(22., 0, 5.), 20., M::Bronze);
        if (bAncient)
        {
            // The mouth tube bends back from the big hoop, leaving its plane in front of the armour.
            Tube(Figure, {40, 0, 20}, {42, -4, 33}, 4.5, M::Bronze);
            Tube(Figure, {42, -4, 33}, {46, -14, 45}, 3.6, M::Bronze);
        }
        break;
    }
    case E::Aulos:
        for (double Side : {-1., 1.})
        {
            const FVector Tip(-23., Side * 3., 2.);
            const FVector End(22., Side * 13., -3.);
            Tube(Figure, Tip, End, 4.5, M::Wood);
            Tube(Figure, Tip - FVector(5., 0, 0), Tip + FVector(4., 0, 0), 5.3, M::Ivory);
            for (int32 Index = 0; Index < 4; ++Index)
                Add(Figure, P::Disc, M::Dark, FMath::Lerp(Tip, End, .36 + .14 * Index) + FVector(0, 0, 2.25),
                    {1.75, 1.75, .45});
            Tube(Figure, End - FVector(3., 0, 0), End + FVector(1., 0, 0), 5.7, M::Bronze);
        }
        break;
    case E::Fife:
        Tube(Figure, {-25, 0, 0}, {25, 0, 0}, 4., M::Wood);
        for (double X : {-22., 22.})
            Tube(Figure, {X - 2., 0, 0}, {X + 2., 0, 0}, 5.1, M::Bronze);
        for (double X : {-17., -3., 1., 5., 9., 13., 17.})
            Add(Figure, P::Disc, M::Dark, {X, 0, 2.1}, {1.7, 1.7, .45});
        break;
    case E::ElvenFlute:
        Tube(Figure, {-11, 0, 0}, {36, 0, 0}, 4.5, M::Ivory);
        for (double X : {-8., 33.})
            Tube(Figure, {X - 1.6, 0, 0}, {X + 1.6, 0, 0}, 5.5, M::Bronze);
        for (double X : {0., 10., 14.5, 19., 23.5, 28.})
            Add(Figure, P::Disc, M::Dark, {X, 0, 2.3}, {1.8, 1.8, .45});
        break;
    case E::Horagai: case E::WarConch:
        Shell(Figure, Instrument == E::Horagai);
        if (Instrument == E::WarConch)
            Add(Figure, P::Ring, M::Bronze, {10, 0, 0}, {27., 27., 5.}, FRotator(90, 0, 0));
        break;
    case E::Carnyx:
        Tube(Figure, {-11, 0, -64}, {0, 0, -58}, 5.5, M::Bronze);
        Tube(Figure, {0, 0, -59}, {0, 0, 73}, 5.3, M::Bronze);
        Tube(Figure, {0, 0, 69}, {16, 0, 79}, 14., M::Bronze);
        Add(Figure, P::Ellipsoid, M::Bronze, {17, 0, 79}, {30., 18., 21.});
        Add(Figure, P::BeveledBlock, M::Bronze, {30, 0, 76}, {21., 13., 9.});
        Add(Figure, P::Disc, M::Dark, {38, 0, 77}, {8., 7., 2.}, FRotator(90, 0, 0));
        for (double Side : {-1., 1.})
        {
            Add(Figure, P::Taper, M::Bronze, {9, Side * 6., 94}, {7., 5., 17.}, FRotator(-18, 0, 0));
            Add(Figure, P::Ellipsoid, M::Ivory, {22, Side * 8.4, 84}, {4., 2., 3.});
        }
        break;
    case E::Zurna:
        Tube(Figure, {-26, 0, 0}, {-17, 0, 0}, 3.4, M::Bronze);
        Tube(Figure, {-17, 0, 0}, {11, 0, 0}, 6.1, M::Wood);
        for (int32 Index = 0; Index < 5; ++Index)
            Add(Figure, P::Disc, M::Dark, {-12. + Index * 4.5, 0, 3.15}, {2., 2., .55});
        Bell(Figure, {10, 0, 0}, {27, 0, 0}, 15., M::Wood);
        break;
    default:
        break;
    }
    return Figure;
}

double RegimentMusicians::SignalPoseWeight(double AgeTicks)
{
    return FMath::SmoothStep(0., 4., AgeTicks) * (1. - FMath::SmoothStep(17., 24., AgeTicks));
}

TOptional<FRegimentInstrumentHold> RegimentMusicians::AncientWindHold(E Instrument, double Playing)
{
    const auto Hold = [Playing](FVector Left, FVector Right, FVector Mouthpiece, FRotator Rotation,
        FVector CarryCenter = FVector(23, 0, -16), FVector Lips = FVector(10, 0, 14))
    {
        const auto Turn = Rotation.Quaternion();
        const FVector Carry = CarryCenter - Turn.RotateVector((Left + Right) * .5);
        const FVector Play = Lips - Turn.RotateVector(Mouthpiece);
        return FRegimentInstrumentHold{FTransform(Turn, FMath::Lerp(Carry, Play, Playing)), Left, Right};
    };
    switch (Instrument)
    {
    case E::RomanCornu:
        // The hands are 78% and 53% of the way along the wooden crossbar.
        return Hold({14.46, 0, 12.54}, {.21, 0, 1.79}, {46, -14, 45}, {38, -90, 0}, {32, 0, -10}, {19, 0, 39});
    case E::Horn:
    {
        const FVector Left(-10, 0, -8), Right(-22, 0, -5.23), Mouth(-37, -14, 21);
        const FVector Mid = (Left + Right) * .5;
        const FRotator Rest(-74, 5, 0), Play(-23, -63, 0);
        const FVector RaisedGrip = FVector(19, 0, 39) + Play.RotateVector(Mid - Mouth);
        const FVector Grip = FMath::Lerp(FVector(34, -3, -5), RaisedGrip, Playing);
        // Turn about the hands as the musician raises the bell. The mouth tube
        // approaches the lips above the Punic collar rather than crossing it.
        const auto Turn = FMath::Lerp(Rest, Play, Playing).Quaternion();
        return FRegimentInstrumentHold{FTransform(Turn, Grip - Turn.RotateVector(Mid)), Left, Right};
    }
    case E::StraightTrumpet:
        return Hold({-4, 0, 0}, {-18, 0, 0}, {-36, 0, 0}, {-24, -22, 0});
    case E::Aulos:
        return Hold({4, -9, -1}, {4, 9, -1}, {-28, 0, 2}, {-35, 0, 0});
    case E::Carnyx:
        return Hold({0, 0, -47}, {0, 0, -58}, {-11, 0, -64}, {8, -18, 0});
    case E::WarConch:
        return Hold({12, -5, -3}, {-10, 0, 0}, {-16, 0, 0}, {-18, -16, 0});
    default:
        return {};
    }
}

FTransform RegimentMusicians::Carry(E Instrument, bool bMounted)
{
    switch (Instrument)
    {
    case E::Drum: return FTransform(FRotator(9, 0, 0), FVector(31, -8, 95));
    case E::KettleDrums: return FTransform(FRotator(5, 0, 0), FVector(bMounted ? 54 : 35, 0, bMounted ? 78 : 91));
    case E::OrcDrums: return FTransform(FRotator(7, 0, 0), FVector(41, 0, 84));
    case E::RomanCornu: return FTransform(FRotator(0, -79, -8), FVector(21, -15, 113));
    case E::Carnyx: return FTransform(FRotator(-10, -7, 0), FVector(21, 29, 127));
    case E::Fife: return FTransform(FRotator(-8, 75, 0), FVector(25, 5, 126));
    case E::ElvenFlute: return FTransform(FRotator(-7, 83, 0), FVector(21, 0, 130));
    case E::ElvenHorn: return FTransform(FRotator(0, 18, 0), RegimentElvenProxyGrip(false));
    case E::Aulos: case E::Zurna:
        return FTransform(FRotator(-34, -6, 8), FVector(33, 5, 126));
    case E::Horagai: case E::WarConch:
        return FTransform(FRotator(-22, -13, 0), FVector(27, bMounted ? -26 : -19, 111));
    default: return FTransform(FRotator(-24, 48, 0), FVector(40, 13, bMounted ? 114 : 119));
    }
}

#undef LOCTEXT_NAMESPACE
