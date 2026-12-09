#include "RegimentStandardPresentation.h"

#include "RegimentAncientFigures.h"

namespace
{
using M = ERegimentAncientMaterial;
using P = ERegimentAncientPrimitive;
constexpr double W = RegimentStandardClothWidth;
constexpr double H = RegimentStandardClothHeight;
constexpr double Center = W * .5;

void Put(FRegimentAncientFigure& Flag, M Color, FVector At, FVector Size,
    P Shape = P::Block, FRotator Rotation = FRotator::ZeroRotator)
{
    const FTransform Pose(Rotation, At, Size);
    Flag.Parts.Add({Shape, Color, Pose, ERegimentAncientFeature::None});
    Flag.Bounds += FBox(FVector(-.5), FVector(.5)).TransformBy(Pose);
}

void Edge(FRegimentAncientFigure& Flag)
{
    for (const double Direction : {-1.0, 1.0})
    {
        Put(Flag, M::Bronze, {Center, 0, Direction * (H * .5 - 2)}, {W, 2.1, 3.6});
        Put(Flag, M::Bronze, {Center + Direction * (W * .5 - 1.4), 0, 0}, {2.8, 2.1, H});
    }
}

void RussianCloth(FRegimentAncientFigure& Flag)
{
    Put(Flag, M::Ivory, {Center, 0, 0}, {W, .94, H});
    for (const double Tilt : {-49.0, 49.0})
        Put(Flag, M::Green, {Center, 0, 0}, {10.9, 1.22, 119}, P::BeveledBlock, FRotator(Tilt, 0, 0));
    Put(Flag, M::Green, {Center, 0, 0}, {W - 2.8, 1.28, 29});
    Put(Flag, M::Green, {Center, 0, 0}, {33, 1.28, H - 3.1});
    Put(Flag, M::Bronze, {Center, 0, 0}, {43, 45, 1.72}, P::Disc, FRotator(0, 0, 90));
    Put(Flag, M::Ivory, {Center, 0, 0}, {38, 39, 1.97}, P::Disc, FRotator(0, 0, 90));
    Put(Flag, M::Dark, {Center, 0, -1}, {9, 2.27, 14}, P::BeveledBlock);
    Put(Flag, M::Scarlet, {Center, 0, -2.5}, {6, 2.65, 8}, P::BeveledBlock);
    for (const double Side : {-1.0, 1.0})
    {
        Put(Flag, M::Dark, {Center + Side * 9.2, 0, 3.0}, {5.1, 2.27, 13.8},
            P::Taper, FRotator(Side * 63., 0, 0));
        for (int32 Feather = 0; Feather < 3; ++Feather)
            Put(Flag, M::Dark, {Center + Side * (9. + 2.35 * Feather), 0, -.3 - Feather * .7},
                {2.7, 2.27, 10.5 - Feather * 1.4}, P::Taper, FRotator(Side * (19. + 6. * Feather), 0, 0));
        Put(Flag, M::Dark, {Center + Side * 4.25, 0, 9.7}, {4.8, 2.27, 5.6}, P::BeveledBlock);
        Put(Flag, M::Bronze, {Center + Side * 6.8, 0, 10.5}, {3.3, 2.43, 1.7});
        Put(Flag, M::Bronze, {Center + Side * 4.2, 0, 14.2}, {4.9, 2.30, 2.1});
    }
    Put(Flag, M::Bronze, {Center, 0, -7.2}, {8., 2.52, 1.9});
}

void FrenchCloth(FRegimentAncientFigure& Flag)
{
    const M Colors[] = {M::Navy, M::Ivory, M::Scarlet};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Colors); ++Index)
        Put(Flag, Colors[Index], {(Index + .5) * W / 3., 0, 0}, {W / 3. + .04, 1.05, H});
    Put(Flag, M::Bronze, {Center, 0, 0}, {28, 34, 1.68}, P::Ring, FRotator(0, 0, 90));
    Put(Flag, M::Navy, {Center, 0, -1.1}, {7.8, 1.74, 12.4}, P::BeveledBlock);
    Put(Flag, M::Bronze, {Center, 0, 6.4}, {5.0, 1.96, 3.8}, P::BeveledBlock);
    for (const double Side : {-1.0, 1.0})
    {
        Put(Flag, M::Bronze, {Center + Side * 6.9, 0, 1.7}, {5.1, 2.08, 12.3},
            P::Taper, FRotator(Side * 65., 0, 0));
        Put(Flag, M::Bronze, {Center, 0, Side * 23.0}, {22, 1.75, 2.1});
        Put(Flag, M::Bronze, {Center, 0, Side * 27.5}, {16, 1.72, 1.7});
    }
}

void LivonianCloth(FRegimentAncientFigure& Flag)
{
    Put(Flag, M::Ivory, {Center, 0, 0}, {W, 1.05, H});
    Put(Flag, M::Scarlet, {Center, 0, 0}, {W - 5.6, 1.42, 9});
    Put(Flag, M::Scarlet, {Center, 0, 0}, {8, 1.45, H - 7.2});
}

void RoyalCloth(FRegimentAncientFigure& Flag)
{
    Put(Flag, M::Green, {Center, 0, 0}, {W, 1.05, H});
    Edge(Flag);
    // Three towers and a dark gate read as a gold castle from either face.
    Put(Flag, M::Bronze, {Center, 0, -9}, {53, 2.4, 20});
    for (double Side : {-1., 1.})
    {
        Put(Flag, M::Bronze, {Center + Side * 20., 0, 3}, {12, 2.4, 26});
        for (double Tooth : {-3.5, 3.5})
            Put(Flag, M::Bronze, {Center + Side * 20. + Tooth, 0, 17.}, {4.5, 2.4, 6});
    }
    Put(Flag, M::Bronze, {Center, 0, 7}, {15, 2.4, 34});
    Put(Flag, M::Bronze, {Center, 0, 27}, {18, 2.4, 11}, P::Taper);
    Put(Flag, M::Dark, {Center, 0, -13}, {10, 2.8, 13}, P::BeveledBlock);
}

void Signum(FRegimentAncientFigure& Flag)
{
    Put(Flag, M::Iron, {0, 0, -9}, {5, 5, 103}, P::Disc);
    for (int32 Index = 0; Index < 3; ++Index)
    {
        const double Z = -41. + Index * 24.;
        const double Diameter = 20. + Index * 3.;
        Put(Flag, M::Bronze, {0, 0, Z}, {Diameter, Diameter, 5.}, P::Disc, FRotator(0, 0, 90));
        Put(Flag, M::Dark, {0, 0, Z}, {Diameter - 6, Diameter - 6, 5.8}, P::Disc, FRotator(0, 0, 90));
        Put(Flag, M::Bronze, {0, 0, Z}, {7., 8., 7.5}, P::Ellipsoid);
    }
    Put(Flag, M::Bronze, {0, 0, 28}, {38, 6, 5}, P::BeveledBlock);
    Put(Flag, M::Ivory, {0, 0, 37}, {17, 8, 21}, P::BeveledBlock);
    for (double Side : {-1., 1.})
    {
        Put(Flag, M::Bronze, {Side * 14., 0, 39}, {10, 5, 19}, P::Taper, FRotator(Side * 28., 0, 0));
        Put(Flag, M::Dark, {Side * 4., 0, 39}, {4, 8.5, 3});
    }
}

void OrcTotem(FRegimentAncientFigure& Flag)
{
    Put(Flag, M::Wood, {0, 0, 25}, {82, 8, 9}, P::BeveledBlock, FRotator(5, 0, 0));
    Put(Flag, M::Leather, {-5, 0, -10}, {61, 2.5, 66}, P::BeveledBlock, FRotator(-6, 0, 0));
    Put(Flag, M::Scarlet, {-10, 0, -43}, {30, 2.5, 36}, P::Taper, FRotator(171, 0, 0));
    Put(Flag, M::Scarlet, {13, 0, -36}, {20, 2.5, 26}, P::Taper, FRotator(188, 0, 0));
    Put(Flag, M::Ivory, {0, 0, 19}, {35, 18, 29}, P::BeveledBlock);
    Put(Flag, M::Ivory, {0, 0, 7}, {19, 16, 15}, P::BeveledBlock);
    for (double Side : {-1., 1.})
    {
        Put(Flag, M::Ivory, {Side * 24., 0, 35}, {17, 10, 37}, P::Taper, FRotator(Side * 45., 0, 0));
        Put(Flag, M::Dark, {Side * 8., 0, 19}, {8, 18.5, 6}, P::BeveledBlock, FRotator(Side * 17., 0, 0));
    }
}

void ElvenPennant(FRegimentAncientFigure& Flag)
{
    Put(Flag, M::Navy, {38, 0, 0}, {76, 1.2, 48});
    Put(Flag, M::Bronze, {2, 0, 0}, {4, 1.9, 48});
    for (double Side : {-1., 1.})
    {
        Put(Flag, M::Navy, {104, 0, Side * 13.}, {22, 1.2, 58}, P::Taper, FRotator(-90, 0, 0));
        Put(Flag, M::Bronze, {39, 0, Side * 23.}, {74, 1.8, 2.});
        Put(Flag, M::Bronze, {43 + Side * 10., 0, 1}, {9, 2.4, 21},
            P::Taper, FRotator(Side * 42., 0, 0));
    }
    Put(Flag, M::Ivory, {43, 0, 1}, {9, 2.7, 37}, P::Ellipsoid);
    Put(Flag, M::Bronze, {43, 0, 1}, {2.3, 3., 25});
}
}

ERegimentFieldStandard RegimentFieldStandard(FStringView Era, FStringView Faction)
{
    if (Era.Equals(TEXT("magical_medieval")))
    {
        if (Faction.Equals(TEXT("humans"))) return ERegimentFieldStandard::Royal;
        if (Faction.Equals(TEXT("undead"))) return ERegimentFieldStandard::Signum;
        if (Faction.Equals(TEXT("orcs"))) return ERegimentFieldStandard::OrcTotem;
        if (Faction.Equals(TEXT("elves"))) return ERegimentFieldStandard::Elven;
    }
    if (Era.Equals(TEXT("high_medieval")) && Faction.Equals(TEXT("livonian_order")))
        return ERegimentFieldStandard::Livonian;
    if (Era.Equals(TEXT("napoleonic")))
    {
        if (Faction.Equals(TEXT("russia")))
            return ERegimentFieldStandard::Russian;
        if (Faction.Equals(TEXT("france")))
            return ERegimentFieldStandard::French;
    }
    return ERegimentFieldStandard::Generic;
}

bool RegimentFieldStandardFlutters(ERegimentFieldStandard Style)
{
    return Style != ERegimentFieldStandard::Signum && Style != ERegimentFieldStandard::OrcTotem;
}

FRegimentAncientFigure BuildRegimentFieldStandard(ERegimentFieldStandard Style, bool bWithPole)
{
    FRegimentAncientFigure Flag;
    Flag.bSimplified = true;
    switch (Style)
    {
    case ERegimentFieldStandard::Russian: RussianCloth(Flag); Edge(Flag); break;
    case ERegimentFieldStandard::French: FrenchCloth(Flag); Edge(Flag); break;
    case ERegimentFieldStandard::Livonian: LivonianCloth(Flag); Edge(Flag); break;
    case ERegimentFieldStandard::Royal: RoyalCloth(Flag); break;
    case ERegimentFieldStandard::Signum: Signum(Flag); break;
    case ERegimentFieldStandard::OrcTotem: OrcTotem(Flag); break;
    case ERegimentFieldStandard::Elven: ElvenPennant(Flag); break;
    default: Put(Flag, M::Paint, {Center, 0, 0}, {W, 1.05, H}); Edge(Flag); break;
    }
    if (bWithPole)
    {
        Put(Flag, M::Wood, {0, 0, -43}, {4.2, 4.2, 184}, P::Disc);
        if (RegimentFieldStandardFlutters(Style))
            Put(Flag, M::Bronze, {0, 0, 50.5}, {7.4, 7.4, 13.3}, P::Taper);
    }
    return Flag;
}
