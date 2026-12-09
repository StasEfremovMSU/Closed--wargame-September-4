#include "RegimentFantasyMounts.h"

namespace
{
using P = ERegimentAncientPrimitive;
using M = ERegimentAncientMaterial;
using F = ERegimentAncientFeature;
using S = ERegimentHistoricalFigure;
constexpr double PegasusScale = 1.50;

void MountPart(FRegimentAncientFigure& Model, P Shape, M Surface, FVector Center, FVector Size,
    FRotator Rotation = FRotator::ZeroRotator, F Feature = F::None)
{
    const FTransform Transform(Rotation, Center, Size);
    Model.Parts.Add({Shape, Surface, Transform, Feature});
    Model.Bounds += FBox(FVector(-.5), FVector(.5)).TransformBy(Transform);
}

void MountSegment(FRegimentAncientFigure& Model, P Shape, M Surface, FVector From, FVector To,
    double Depth, double Width, F Feature = F::None)
{
    const FVector Axis = To - From;
    MountPart(Model, Shape, Surface, (From + To) * .5, {Depth, Width, Axis.Size()},
        FRotationMatrix::MakeFromZY(Axis, FVector::RightVector).Rotator(), Feature);
}

void AddMountLeg(FRegimentAncientFigure& Model, M Coat, M Hoof, FVector Hip, FVector Hock,
    FVector Foot, double Thickness)
{
    MountSegment(Model, P::Ellipsoid, Coat, Hip, Hock - FVector(0, 0, 5), Thickness, Thickness);
    MountSegment(Model, P::BeveledBlock, Coat, Hock, Foot, Thickness * .63, Thickness * .68);
    // Flat hoof soles set the contact plane, independent of the pitch of the pastern.
    MountPart(Model, P::BeveledBlock, Hoof, {Foot.X + 2, Foot.Y, 7}, {Thickness + 6, Thickness, 14});
}

void AddMountSaddle(FRegimentAncientFigure& Model, const FRegimentRiderTack& Tack,
    double SaddleWidth, M Cloth, double Scale = 1.0)
{
    const FVector Seat = Tack.Seat;
    MountPart(Model, P::BeveledBlock, Cloth, Seat - FVector(2, 0, 13) * Scale, FVector(51, SaddleWidth + 6, 9) * Scale);
    MountPart(Model, P::BeveledBlock, M::Leather, Seat - FVector(0, 0, 6) * Scale, FVector(40, SaddleWidth, 12) * Scale);
    MountPart(Model, P::Ellipsoid, M::Leather, Seat + FVector(-19, 0, -2) * Scale, FVector(11, SaddleWidth, 13) * Scale);
    MountPart(Model, P::Ellipsoid, M::Leather, Seat + FVector(18, 0, -3) * Scale, FVector(9, SaddleWidth - 4, 10) * Scale);
    for (double Side : {-1., 1.})
    {
        const FVector Ankle(Tack.RightAnkle.X, Tack.RightAnkle.Y * Side, Tack.RightAnkle.Z);
        MountSegment(Model, P::BeveledBlock, M::Leather, Seat + FVector(8, Side * SaddleWidth * .42, -8) * Scale,
            Ankle - FVector(0, 0, 7), 5 * Scale, 4 * Scale);
        const double StirrupHeight = 5 * Scale;
        const FVector Stirrup = Ankle - FVector(0, 0, 5 + StirrupHeight * .5);
        MountPart(Model, P::BeveledBlock, M::Iron, Stirrup, {17 * Scale, 10 * Scale, StirrupHeight});
    }
}

void AddMountBridle(FRegimentAncientFigure& Model, const FVector& Nose, const FVector& Neck,
    double BitWidth, double ReinWidth)
{
    MountPart(Model, P::BeveledBlock, M::Leather, Nose, {8, BitWidth * 2 + 5, 19},
        FRotator(-15, 0, 0), F::HorseHead);
    for (double Side : {-1., 1.})
    {
        const FVector Bit = Nose + FVector(0, Side * BitWidth, 0);
        MountPart(Model, P::Ellipsoid, M::Bronze, Bit, {8, 6, 8}, FRotator::ZeroRotator, F::HorseHead);
        MountSegment(Model, P::BeveledBlock, M::Leather, Bit, Neck + FVector(0, Side * ReinWidth, 0),
            3, 3, F::Reins);
    }
}

FRegimentAncientFigure GraveHorseMount(const FRegimentRiderTack& Tack)
{
    FRegimentAncientFigure Mount;
    Mount.bGenerateSimplifiedLod = true;
    // The saddle rests on a dark spine. The rib arcs leave the lower
    // torso open between a solid shoulder and the ragged hindquarters.
    MountPart(Mount, P::BeveledBlock, M::Dark, {-9, 0, 117}, {128, 24, 21},
        FRotator::ZeroRotator, F::Horse);
    MountPart(Mount, P::Ellipsoid, M::Dark, {38, 0, 101}, {48, 44, 60});
    MountPart(Mount, P::Ellipsoid, M::Dark, {-61, 0, 98}, {44, 43, 58});
    MountSegment(Mount, P::Frustum, M::Dark, {64, 0, 158}, {37, 0, 102},
        37, 33, F::HorseNeck);
    MountSegment(Mount, P::Taper, M::GreyWool, {45, 0, 166}, {16, 0, 118}, 15, 14);
    MountPart(Mount, P::BeveledBlock, M::Dark, {73, 0, 161}, {51, 29, 34},
        FRotator(-23, 0, 0), F::HorseHead);
    MountPart(Mount, P::BeveledBlock, M::Ivory, {80, 0, 167}, {46, 26, 19},
        FRotator(-25, 0, 0), F::HorseHead);
    MountPart(Mount, P::BeveledBlock, M::Iron, {97, 0, 151}, {22, 23, 16},
        FRotator(-25, 0, 0), F::HorseHead);
    MountSegment(Mount, P::Taper, M::GreyWool, {-74, 0, 113}, {-109, 0, 55}, 14, 14);

    for (double Side : {-1., 1.})
    {
        const double Y = Side * 17;
        AddMountLeg(Mount, M::Dark, M::Iron, {37, Y, 110}, {37, Y, 57}, {43, Y, 12}, 17);
        AddMountLeg(Mount, M::Dark, M::Iron, {-59, Y, 108}, {-62, Y, 47}, {-51, Y, 12}, 18);
        MountSegment(Mount, P::Taper, M::Dark, {60, Side * 9, 171}, {54, Side * 13, 195},
            11, 9, F::Ear);
        MountPart(Mount, P::Ellipsoid, M::Scarlet, {76, Side * 13, 164}, {8, 4, 6},
            FRotator::ZeroRotator, F::HorseHead);
        for (const double X : {-26., -13., 0., 13.})
        {
            const FVector RibTop(X + 4, Side * 9, 117);
            const FVector RibFlank(X, Side * 23, 97);
            const FVector RibEnd(X - 8, Side * 9, 78);
            MountSegment(Mount, P::Frustum, M::Ivory, RibFlank, RibTop, 7, 7);
            MountSegment(Mount, P::Taper, M::Ivory, RibFlank + FVector(1, 0, 2), RibEnd, 7, 7);
        }
    }

    AddMountSaddle(Mount, Tack, 34, M::Scarlet);
    AddMountBridle(Mount, {96, 0, 150}, {39, 0, 130}, 12, 15);
    return Mount;
}

FRegimentAncientFigure WarAurochsMount(const FRegimentRiderTack& Tack)
{
    FRegimentAncientFigure Mount;
    Mount.bGenerateSimplifiedLod = true;
    MountPart(Mount, P::Ellipsoid, M::Bay, {-9, 0, 105}, {145, 71, 74},
        FRotator::ZeroRotator, F::Horse);
    MountPart(Mount, P::Ellipsoid, M::Chestnut, {35, 0, 118}, {83, 87, 88},
        FRotator(-8, 0, 0));
    MountPart(Mount, P::Ellipsoid, M::Bay, {-61, 0, 108}, {58, 68, 64});
    MountPart(Mount, P::BeveledBlock, M::Dark, {62, 0, 130}, {59, 67, 73},
        FRotator(-15, 0, 0), F::HorseNeck);
    MountPart(Mount, P::BeveledBlock, M::Bay, {94, 0, 143}, {50, 59, 47},
        FRotator(-27, 0, 0), F::HorseHead);
    MountPart(Mount, P::BeveledBlock, M::Leather, {116, 0, 124}, {31, 51, 24},
        FRotator(-14, 0, 0), F::HorseHead);
    MountPart(Mount, P::BeveledBlock, M::Iron, {91, 0, 161}, {27, 41, 12},
        FRotator(-25, 0, 0), F::HorseHead);
    MountSegment(Mount, P::Taper, M::Dark, {-82, 0, 122}, {-102, 3, 62}, 11, 13);

    for (double Side : {-1., 1.})
    {
        const double Y = Side * 27;
        AddMountLeg(Mount, M::Bay, M::Dark, {40, Y, 120}, {37, Y, 61}, {43, Y, 12}, 26);
        AddMountLeg(Mount, M::Bay, M::Dark, {-64, Y, 111}, {-73, Y, 52}, {-62, Y, 12}, 24);
        MountSegment(Mount, P::Taper, M::Chestnut, {72, Side * 22, 152}, {66, Side * 42, 149},
            13, 13, F::Ear);
        MountPart(Mount, P::Ellipsoid, M::Dark, {100, Side * 26, 151}, {7, 5, 7},
            FRotator::ZeroRotator, F::HorseHead);
        const FVector HornRoot(81, Side * 19, 158);
        const FVector HornElbow(78, Side * 47, 166);
        const FVector HornTip(103, Side * 64, 188);
        MountSegment(Mount, P::Frustum, M::Ivory, HornElbow, HornRoot, 20, 20, F::HorseHead);
        MountSegment(Mount, P::Taper, M::Ivory, HornElbow + FVector(-2, -Side * 4, -2), HornTip,
            17, 17, F::HorseHead);
    }

    AddMountSaddle(Mount, Tack, 48, M::Ochre);
    AddMountBridle(Mount, {116, 0, 126}, {36, 0, 150}, 25, 24);
    return Mount;
}

FRegimentAncientFigure PegasusMount(const FRegimentRiderTack& Tack, bool bFlying)
{
    FRegimentAncientFigure Mount;
    Mount.bGenerateSimplifiedLod = true;
    MountPart(Mount, P::Ellipsoid, M::Dapple, {-17, 0, 107}, {139, 49, 61},
        FRotator::ZeroRotator, F::Horse);
    MountPart(Mount, P::Ellipsoid, M::Ivory, {33, 0, 108}, {55, 55, 63});
    MountSegment(Mount, P::Frustum, M::Dapple, {58, 0, 161}, {32, 0, 105},
        42, 38, F::HorseNeck);
    MountSegment(Mount, P::Ellipsoid, M::Linen, {50, 0, 178}, {23, 0, 117}, 19, 25);
    MountPart(Mount, P::BeveledBlock, M::Ivory, {72, 0, 169}, {50, 28, 33},
        FRotator(-25, 0, 0), F::HorseHead);
    MountPart(Mount, P::Ellipsoid, M::Dapple, {92, 0, 158}, {27, 25, 20},
        FRotator(-25, 0, 0), F::HorseHead);
    MountSegment(Mount, P::Frustum, M::Ivory, {-96, 0, 82}, {-73, 0, 118}, 19, 20);
    MountSegment(Mount, P::Taper, M::Linen, {-93, 0, 89}, {-122, 0, 61}, 17, 19);

    for (double Side : {-1., 1.})
    {
        const double Y = Side * 18;
        AddMountLeg(Mount, M::Dapple, M::GreyWool, {34, Y, 111}, {40, Y, 61}, {43, Y, 12}, 19);
        AddMountLeg(Mount, M::Dapple, M::GreyWool, {-58, Y, 111}, {-67, Y, 51}, {-54, Y, 12}, 20);
        MountSegment(Mount, P::Taper, M::Ivory, {61, Side * 8, 181}, {56, Side * 11, 204},
            10, 9, F::Ear);
        MountPart(Mount, P::Ellipsoid, M::Dark, {75, Side * 12.5, 174}, {6, 4, 6},
            FRotator::ZeroRotator, F::HorseHead);

        const auto WingPoint = [Side, bFlying](double X, double Span, double Z)
        {
            if (bFlying)
                return FVector(X, Side * Span, 123 + (Z - 123) * .19);
            return FVector(X, Side * (20.0 + (Span - 20.0) * .55), Z + (Span - 20.0) * .20);
        };
        MountSegment(Mount, P::Ellipsoid, M::Dapple, WingPoint(32, 20, 123), WingPoint(24, 76, 182), 28, 25);
        MountSegment(Mount, P::Frustum, M::Linen, WingPoint(21, 63, 168), WingPoint(-4, 108, 200), 21, 21);
        for (int32 Feather = 0; Feather < 6; ++Feather)
        {
            const double RootY = 45 + Feather * 11;
            const double RootZ = 147 + Feather * 9;
            const FVector Root = WingPoint(22 - Feather * 5, RootY, RootZ);
            const FVector Tip = WingPoint(-43 - Feather * 6, RootY + 27 + Feather * 2, RootZ + Feather * 2);
            MountSegment(Mount, P::Taper, M::Ivory, Root, Tip, 14, 23);
        }
        for (int32 Feather = 0; Feather < 3; ++Feather)
        {
            const double RootY = 38 + Feather * 14;
            const double RootZ = 141 + Feather * 12;
            MountSegment(Mount, P::Taper, M::Linen, WingPoint(31 - Feather * 3., RootY, RootZ),
                WingPoint(-16 - Feather * 6., RootY + 18, RootZ + 3), 15, 22);
        }
    }

    AddMountBridle(Mount, {91, 0, 157}, {35, 0, 143}, 12, 16);
    for (auto& Piece : Mount.Parts)
    {
        Piece.Transform.SetTranslation(Piece.Transform.GetTranslation() * PegasusScale);
        Piece.Transform.SetScale3D(Piece.Transform.GetScale3D() * PegasusScale);
    }
    Mount.Bounds = FBox(Mount.Bounds.Min * PegasusScale, Mount.Bounds.Max * PegasusScale);
    AddMountSaddle(Mount, Tack, 38, M::Navy, PegasusScale);
    return Mount;
}
}

TOptional<FRegimentRiderTack> RegimentFantasyMountTack(ERegimentHistoricalFigure Style)
{
    switch (Style)
    {
    case S::GraveRider: return FRegimentRiderTack{{-6, 0, 141}, {9, 34, 84}};
    case S::OrcRider: return FRegimentRiderTack{{-12, 0, 154}, {12, 47, 79}};
    case S::ElfRider:
    {
        const FVector Seat = FVector(-8, 0, 152) * PegasusScale;
        // The saddle rises with the mount. Retain the old leg reach and move the
        // stirrups outward to clear the wider barrel and folded wing roots.
        return FRegimentRiderTack{Seat, Seat + FVector(17, 43, -58)};
    }
    default: return {};
    }
}

FRegimentAncientFigure BuildRegimentFantasyMount(ERegimentHistoricalFigure Style, bool bFlying)
{
    const auto Tack = RegimentFantasyMountTack(Style);
    switch (Style)
    {
    case S::GraveRider: return GraveHorseMount(Tack.GetValue());
    case S::OrcRider: return WarAurochsMount(Tack.GetValue());
    case S::ElfRider: return PegasusMount(Tack.GetValue(), bFlying);
    default: return {};
    }
}
