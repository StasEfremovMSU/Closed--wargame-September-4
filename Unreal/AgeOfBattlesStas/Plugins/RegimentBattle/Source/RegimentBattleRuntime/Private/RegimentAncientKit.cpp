#include "RegimentAncientKit.h"

namespace RegimentAncientKit
{
using T = battle::MarchTerrain;
using F = battle::TerrainFeature;
constexpr double Cm = 100.;

// Match the moving shore in RegimentRiverMaterial.py. The simulation owns the
// wider exclusion strip, so only sample this curve outside its ford openings.
static double GranicusBank(double Y, double Side, bool bSurvey)
{
    constexpr double Width = Cm * battle::MarchRiverHalfWidth;
    if (!bSurvey)
        return Side * Width;
    const double Variation = .64 * FMath::Sin(Y * .0011 + .9) + .23 * FMath::Sin(Y * .0027 + 1.2);
    const double Half = Width * (.47 + .14 * Variation);
    const double Turns = .65 * FMath::Sin(Y * .00105 + .3) + .27 * FMath::Sin(Y * .00029 + 1.1) +
        .08 * FMath::Sin(Y * .0035);
    const double Breaks = .6 * FMath::Sin(Y * .0093 + .8 * FMath::Sin(Y * .0023));
    return (Width * .92 - Half) * Turns + Side * (Half + Width * .045 * Breaks);
}

// The near bank of each transverse reach interpolates between shared junctions.
// The outer reaches continue beyond the survey, as in ConfigureSurveyRiver.
static double NearBank(const battle::Obstacle& Reach, std::span<const battle::Obstacle> Areas,
    double X, double HalfX, double Side, bool bSurvey)
{
    const auto Edges = [Side](const battle::Obstacle& Area)
    {
        return FVector2D(Cm * Area.min_y, Cm * Area.max_y + (Side < 0. ? 29000. : 0.));
    };
    const FVector2D Banks = Edges(Reach);
    if (!bSurvey)
        return Side < 0. ? Banks.X : Banks.Y;
    FVector2D Start = Banks, End = Banks;
    for (const auto& Other : Areas)
    {
        if (Other.feature != F::River)
            continue;
        if (Other.max_x == Reach.min_x)
            Start = (Banks + Edges(Other)) * .5;
        if (Other.min_x == Reach.max_x)
            End = (Banks + Edges(Other)) * .5;
    }
    const double Left = Cm * Reach.min_x - (Cm * Reach.min_x <= -HalfX + .1 ? 29000. : 0.);
    const double Right = Cm * Reach.max_x + (Cm * Reach.max_x >= HalfX - .1 ? 29000. : 0.);
    const double Mid = .5 * (Left + Right);
    const FVector2D Joined = FMath::Lerp(Start, End, FMath::SmoothStep(Left, Right, X));
    const double Across = FMath::Max(24., .5 * (Joined.Y - Joined.X));
    const double Bend = FMath::Clamp(Across * .19, 12., 360.) *
        (.74 * FMath::Sin(X * .00086 + Mid * .000013) + .26 * FMath::Sin(X * .0023 + .4));
    const double Noise = FMath::Clamp(Across * .084, 10., 130.) * FMath::Sin(X * .0032 + .6 * FMath::Sin(X * .0015));
    const double Weight = 1. - FMath::SmoothStep(.76, 1., FMath::Abs(X - Mid) / (.5 * (Right - Left)));
    return (Side < 0. ? Joined.X : Joined.Y) + Weight * (Bend + Side * Noise);
}

// PrepareRegimentMappedGround.py uses full survey dimensions. Allow the
// complete .005 wet edge plus room for the rock on a curving shoreline.
static double DryBeach(double X, FVector2D Half, double Scale)
{
    const double Inlet = (X / (2. * Half.X) - .051) / .131;
    const double Shore = -.247 + .043 * FMath::Exp(-Inlet * Inlet) +
        .005 * FMath::Sin(X * .00029) + .002 * FMath::Sin(X * .00115);
    return 2. * Half.Y * (Shore + .005) + 165. * Scale;
}

static void PlantPair(FRegimentFieldScenery& Layout, FVector2D P, FRegimentFieldScenery::FHeight Height,
    double Yaw, double Scale)
{
    // Both trunks and the two small shrubs are part of the same imported mesh.
    double Base = Height(P);
    for (const FVector2D Root : {FVector2D(-250., -65.), FVector2D(190., 45.),
                               FVector2D(-350., 10.), FVector2D(90., 120.)})
        Base = FMath::Min(Base, Height(P + Root.GetRotated(Yaw) * Scale));
    Layout.PlaceDecoration(TEXT("WoodEdgeSparse"), FVector(P, Base - 12. * Scale), Yaw, FVector(Scale));
}

void DressField(FRegimentFieldScenery& Layout, T Terrain, FVector2D Half, std::span<const battle::Obstacle> Areas,
    FRegimentFieldScenery::FHeight Height, bool bSurveyRiver)
{
    FRandomStream R(7893 + int32(Terrain));
    const auto Scatter = [&](FName Model, FVector2D P, double Scale, double Depth = 5., double Vertical = 1.)
    {
        if (FMath::Abs(P.X) >= Half.X || FMath::Abs(P.Y) >= Half.Y)
            return;
        Layout.PlaceDecoration(Model, FVector(P, Height(P) - Depth * Scale), R.FRandRange(-180.f, 180.f),
            {Scale, Scale, Vertical * Scale});
    };
    const bool bFloodplain = Terrain == T::Hydaspes;
    const auto WetGroup = [&](FVector2D Bank, FVector2D Inland)
    {
        const FVector2D Along(-Inland.Y, Inland.X);
        const double Scale = R.FRandRange(.76f, 1.46f);
        const int32 Count = bFloodplain ? 6 : 3;
        for (int32 I = 0; I < Count; ++I)
        {
            const double Offset = R.FRandRange(-245.f, 245.f);
            const FVector2D P = Bank + Inland * R.FRandRange(38.f, 305.f) + Along * Offset;
            Scatter(TEXT("Sedge"), P, Scale * R.FRandRange(.65f, 1.34f));
        }
        Scatter(TEXT("BankWillow"), Bank + Inland * R.FRandRange(345.f, 635.f), Scale * (bFloodplain ? 2.2 : 1.45));
        if (bFloodplain && R.FRand() < .47f)
        {
            const FVector2D P = Bank + Inland * R.FRandRange(850.f, 1550.f);
            if (FMath::Abs(P.X) + 660. < Half.X && FMath::Abs(P.Y) + 660. < Half.Y)
                PlantPair(Layout, P, Height, R.FRandRange(-180.f, 180.f), Scale * 1.24);
        }
        else
            Scatter(TEXT("RiverPebbles"), Bank + Inland * 64., 1.8 * Scale, 2., .55);
    };

    if (Terrain == T::Granicus)
    {
        const auto Fords = battle::MarchCrossingsFor(Terrain);
        for (const double Side : {-1., 1.})
        {
            for (double Y = -Half.Y + 700.; Y < Half.Y - 700.; Y += R.FRandRange(710.f, 1480.f))
            {
                bool bOpen = false;
                for (const auto& Ford : Fords)
                    bOpen |= FMath::Abs(Y - Cm * Ford.y) < Cm * Ford.half_width + 670.;
                if (bOpen)
                    continue;
                const FVector2D Bank(GranicusBank(Y, Side, bSurveyRiver), Y);
                if (R.FRand() < (Side > 0. ? .72f : .28f))
                {
                    const double Scale = R.FRandRange(.84f, 1.67f);
                    const FVector2D Lip = Bank + FVector2D(Side * 200., 0.);
                    Scatter(TEXT("FieldBoulder"), Lip, Scale * 2.1, 34., .89);
                    Scatter(TEXT("FieldBoulder"), Lip + FVector2D(Side * 112., -232.), Scale * 1.55, 27.);
                    Scatter(TEXT("FieldBoulder"), Lip + FVector2D(-Side * 71., 195.), Scale * 1.28, 22., .74);
                    Scatter(TEXT("Scree"), Bank, .95, 10., .71);
                }
                else
                    WetGroup(Bank, {Side, 0.});
            }
            // Gravel fans taper into the worn approaches in PrepareRegimentMappedGround.py.
            for (const auto& Ford : Fords)
            {
                const double Center = Cm * Ford.y;
                for (int32 I = 0; I < 26; ++I)
                {
                    const double X = Side * (286. + I * 163.);
                    const double Weight = FMath::SmoothStep(0., 2600., FMath::Abs(X) - Cm * battle::MarchRiverHalfWidth - 180.);
                    const double Bend = Weight * (540. * FMath::Sin(X * .00029 + Center * .00041) +
                        180. * FMath::Sin(X * .00067 - Center * .00101) + Center * .16);
                    const double Y = Center + Bend + (I % 2 ? 1. : -1.) * R.FRandRange(195.f, 370.f);
                    Scatter(I < 8 ? TEXT("RiverPebbles") : TEXT("ShaleChips"), {X, Y},
                        R.FRandRange(1.05f, 2.4f), 1.5, .28);
                }
            }
        }
        return;
    }
    if (bFloodplain || Terrain == T::Chaeronea || Terrain == T::Thermopylae || Terrain == T::Alesia)
    {
        const double Side = bFloodplain ? -1. : 1.;
        for (const auto& Area : Areas)
        {
            if (Terrain == T::Alesia && Area.feature == F::RedoubtBank)
            {
                for (double Y = Cm * Area.min_y + 430.; Y < Cm * Area.max_y - 430.; Y += R.FRandRange(430.f, 950.f))
                {
                    const FVector2D P(Cm * Area.max_x + R.FRandRange(130.f, 340.f), Y);
                    Scatter(TEXT("FieldFlints"), P, 1.55);
                    Scatter(TEXT("MeadowTuft"), P + FVector2D(72., 115.), 1.27);
                }
            }
            if (Area.feature != F::River)
                continue;
            const bool bBeach = Terrain == T::Thermopylae;
            const double Start = bBeach ? R.FRandRange(680.f, 2450.f) : 570.;
            for (double X = Cm * Area.min_x + Start; X < Cm * Area.max_x - 570.;
                 X += bBeach ? R.FRandRange(1900.f, 5880.f) : R.FRandRange(825.f, 1760.f))
            {
                if (!bBeach)
                {
                    WetGroup({X, NearBank(Area, Areas, X, Half.X, Side, bSurveyRiver)}, {0., Side});
                    continue;
                }
                const int32 Count = R.RandRange(2, 9);
                const double Setback = R.FRandRange(50.f, 980.f);
                const double Peak = R.FRandRange(1.3f, 4.f);
                for (int32 I = 0; I < Count; ++I)
                {
                    const double Flank = I ? X + R.FRandRange(-890.f, 890.f) : X;
                    const double Size = I ? Peak * R.FRandRange(.21f, .81f) : Peak;
                    const double Y = FMath::Max(DryBeach(Flank, Half, Size), Cm * Area.max_y + 110. * Size);
                    const double Inward = FMath::Max(0., Setback + R.FRandRange(-375.f, 375.f));
                    Scatter(TEXT("FieldBoulder"), {Flank, Y + Inward}, Size, 26., R.FRandRange(.63f, 1.07f));
                }
            }
        }
        return;
    }
    if (Terrain != T::Gaugamela && Terrain != T::Cannae)
        return;
    const bool bHarvest = Terrain == T::Cannae;
    for (const double Side : {-1., 1.})
        for (int32 Group = 0; Group < (bHarvest ? 39 : 27); ++Group)
        {
            const double X = R.FRandRange(-.96f, .96f);
            const double Y = bHarvest ? Side * .72 + .28 * X : Side * R.FRandRange(.62f, .97f);
            if (FMath::Abs(Y) < .59 || FMath::Abs(Y) > .97)
                continue;
            const int32 Count = R.RandRange(3, 8);
            for (int32 I = 0; I < Count; ++I)
            {
                const double DX = R.FRandRange(-670.f, 670.f);
                const double DY = bHarvest ? .28 * DX * Half.Y / Half.X + R.FRandRange(-84.f, 84.f)
                    : R.FRandRange(-390.f, 390.f);
                const FVector2D P(Half.X * X + DX, Half.Y * Y + DY);
                if (FMath::Abs(P.Y) <= .55 * Half.Y)
                    continue;
                Scatter(I % 3 ? TEXT("DryThorn") : TEXT("ShaleChips"), P, R.FRandRange(.82f, 2.17f), 4., .72);
                if (!I && !bHarvest)
                    Scatter(TEXT("Scree"), P + FVector2D(171., 0.), 1.25, 7., .45);
            }
        }
}

void DressHorizon(FRegimentFieldScenery& Layout, T Terrain, FVector2D Half, FRegimentFieldScenery::FHeight Height)
{
    // Broken limestone shoulders on one side of the valley, low isolated
    // outcrops in the plains. Leave the river mouths and coastal water open.
    double Relief;
    switch (Terrain)
    {
    case T::Thermopylae: Relief = 8.8; break;
    case T::Chaeronea: Relief = 6.4; break;
    case T::Palaepaphos: Relief = 4.5; break;
    case T::Granicus: Relief = 4.1; break;
    case T::Gaugamela: Relief = 3.7; break;
    case T::Alesia: Relief = 3.1; break;
    case T::Cannae: Relief = 2.5; break;
    case T::Hydaspes: Relief = 2.1; break;
    default: return;
    }
    const bool bGreen = Terrain == T::Alesia || Terrain == T::Hydaspes ||
        Terrain == T::Chaeronea || Terrain == T::Granicus;
    FRandomStream R(7231 + int32(Terrain));
    for (const double Side : {-1., 1.})
    {
        if ((Side < 0. && (Terrain == T::Thermopylae || Terrain == T::Chaeronea)) ||
            (Side > 0. && Terrain == T::Hydaspes))
            continue;
        for (const double Fraction : {-.83, -.46, .32, .91})
        {
            const double Depth = R.FRandRange(9100.f, 20300.f);
            const FVector2D Center(Half.X * Fraction, Side * (Half.Y + Depth));
            if (Terrain == T::Granicus && FMath::Abs(Center.X) < 5100.)
                continue;
            const double Peak = Relief * R.FRandRange(1.22f, 2.03f);
            const int32 Count = R.RandRange(7, 13);
            for (int32 I = 0; I < Count; ++I)
            {
                const double Radius = double(I) / Count;
                const double Scale = Peak * (1. - .82 * Radius) * R.FRandRange(.68f, 1.14f);
                const FVector2D Offset = FVector2D(Radius * Peak * 279., 0.).GetRotated(R.FRandRange(-180.f, 180.f));
                const FVector2D P = Center + Offset;
                const double Rise = Scale * R.FRandRange(.69f, 1.34f);
                Layout.PlaceDecoration(TEXT("FieldBoulder"), FVector(P, Height(P) - 38. * Rise),
                    R.FRandRange(-180.f, 180.f), {Scale * 1.48, Scale, Rise});
            }
            if (!bGreen)
                continue;
            const double Bearing = R.FRandRange(-180.f, 180.f);
            const FVector2D Grove = Center + FVector2D(Peak * 241. + 470., 0.).GetRotated(Bearing);
            const int32 Pairs = R.RandRange(2, 4);
            for (int32 I = 0; I < Pairs; ++I)
            {
                const double Radius = R.FRandRange(340.f, 1340.f);
                const FVector2D P = Grove + FVector2D(Radius, 0.).GetRotated(Bearing + I * 137.5);
                const double Scale = R.FRandRange(.85f, 1.61f);
                PlantPair(Layout, P, Height, Bearing + 82. * I, Scale);
                const FVector2D Bush = P + FVector2D(520., 0.).GetRotated(R.FRandRange(-180.f, 180.f));
                Layout.PlaceDecoration(TEXT("HazelShrub"), FVector(Bush, Height(Bush) - 13.),
                    Bearing + I * 36., FVector(Scale * 1.45));
            }
        }
    }
}
}
