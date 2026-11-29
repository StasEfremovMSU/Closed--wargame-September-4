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
}

ERegimentFieldStandard RegimentFieldStandard(FStringView Era, FStringView Faction)
{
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

FRegimentAncientFigure BuildRegimentFieldStandard(ERegimentFieldStandard Style, bool bWithPole)
{
    FRegimentAncientFigure Flag;
    Flag.bSimplified = true;
    if (Style == ERegimentFieldStandard::Russian)
        RussianCloth(Flag);
    else if (Style == ERegimentFieldStandard::French)
        FrenchCloth(Flag);
    else if (Style == ERegimentFieldStandard::Livonian)
        LivonianCloth(Flag);
    else
        Put(Flag, M::Paint, {Center, 0, 0}, {W, 1.05, H});
    Edge(Flag);
    if (bWithPole)
    {
        Put(Flag, M::Wood, {0, 0, -43}, {4.2, 4.2, 184}, P::Disc);
        Put(Flag, M::Bronze, {0, 0, 50.5}, {7.4, 7.4, 13.3}, P::Taper);
    }
    return Flag;
}
