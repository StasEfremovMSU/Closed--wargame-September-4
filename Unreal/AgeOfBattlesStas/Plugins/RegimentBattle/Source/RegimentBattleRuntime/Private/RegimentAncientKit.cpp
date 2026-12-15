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
    const auto Edge = [Side](const battle::Obstacle& Area) { return Cm * (Side < 0. ? Area.min_y : Area.max_y); };
    const double Bank = Edge(Reach);
    if (!bSurvey)
        return Bank;
    double Start = Bank, End = Bank;
    for (const auto& Other : Areas)
    {
        if (Other.feature != F::River)
            continue;
        if (Other.max_x == Reach.min_x)
            Start = .5 * (Bank + Edge(Other));
        if (Other.min_x == Reach.max_x)
            End = .5 * (Bank + Edge(Other));
    }
    const double Left = Cm * Reach.min_x - (Cm * Reach.min_x <= -HalfX + .1 ? 29000. : 0.);
    const double Right = Cm * Reach.max_x + (Cm * Reach.max_x >= HalfX - .1 ? 29000. : 0.);
    const double Mid = .5 * (Left + Right);
    const double Across = .5 * FMath::Abs(FMath::Lerp(Start, End, FMath::SmoothStep(Left, Right, X)) -
        (Side < 0. ? Cm * Reach.max_y + 29000. : Cm * Reach.min_y));
    const double Bend = FMath::Clamp(Across * .19, 12., 360.) *
        (.74 * FMath::Sin(X * .00086 + Mid * .000013) + .26 * FMath::Sin(X * .0023 + .4));
    const double Noise = FMath::Clamp(Across * .084, 10., 130.) * FMath::Sin(X * .0032 + .6 * FMath::Sin(X * .0015));
    const double Weight = 1. - FMath::SmoothStep(.76, 1., FMath::Abs(X - Mid) / (.5 * (Right - Left)));
    return FMath::Lerp(Start, End, FMath::SmoothStep(Left, Right, X)) + Weight * (Bend + Side * Noise);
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
            Scatter(TEXT("WoodEdgeSparse"), Bank + Inland * R.FRandRange(850.f, 1550.f), Scale * 1.24, 13.);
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
                    Layout.PlaceDecoration(TEXT("RiverBluff"), FVector(Lip, Height(Lip) - 53. * Scale),
                        -Side * 90. + R.FRandRange(-12.f, 12.f), {Scale, 1.05, Scale * .83});
                    Scatter(TEXT("Scree"), Bank, .95, 10., .71);
                    Scatter(TEXT("FieldBoulder"), Lip + FVector2D(Side * 226., 72.), Scale * 1.7, 18.);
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
            for (double X = Cm * Area.min_x + 570.; X < Cm * Area.max_x - 570.; X += R.FRandRange(825.f, 1760.f))
            {
                const double Y = NearBank(Area, Areas, X, Half.X, Side, bSurveyRiver);
                if (Terrain == T::Thermopylae)
                {
                    Scatter(TEXT("FieldBoulder"), {X, Y + 144.}, R.FRandRange(1.2f, 3.8f), 26.);
                    Scatter(TEXT("Scree"), {X + 235., Y + 168.}, 1.35, 10.);
                }
                else
                    WetGroup({X, Y}, {0., Side});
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
    FRandomStream R(7231 + int32(Terrain));
    for (const double Side : {-1., 1.})
    {
        if ((Side < 0. && (Terrain == T::Thermopylae || Terrain == T::Chaeronea)) ||
            (Side > 0. && Terrain == T::Hydaspes))
            continue;
        for (const double Fraction : {-.83, -.46, .32, .91})
        {
            const double Depth = R.FRandRange(8400.f, 20300.f);
            const FVector2D Center(Half.X * Fraction, Side * (Half.Y + Depth));
            const double Peak = Relief * R.FRandRange(.72f, 1.35f);
            const double Bearing = R.FRandRange(-28.f, 28.f);
            const FVector2D Axis = FVector2D(1., 0.).GetRotated(Bearing);
            for (int32 I = -3; I <= 3; ++I)
            {
                const double Scale = Peak * (1. - .18 * FMath::Abs(I)) * R.FRandRange(.73f, 1.23f);
                const FVector2D P = Center + Axis * (I * 1090.) + FVector2D(0., R.FRandRange(-510.f, 510.f));
                if (Terrain == T::Granicus && FMath::Abs(P.X) < 4000.)
                    continue;
                const double Yaw = Bearing + R.FRandRange(-25.f, 25.f) + (Side < 0. ? 180. : 0.);
                Layout.PlaceDecoration(I % 2 ? TEXT("CliffCorner") : TEXT("CliffLedge"),
                    FVector(P, Height(P) - 134. * Scale), Yaw, {Scale * 1.42, Scale, Scale});
                const FVector2D Foot = P - FVector2D(0., Side * 173. * Scale);
                Layout.PlaceDecoration(TEXT("Scree"), FVector(Foot, Height(Foot) - 14. * Scale),
                    Yaw, {Scale * 1.25, Scale, Scale * .82});
            }
        }
    }
}
}
