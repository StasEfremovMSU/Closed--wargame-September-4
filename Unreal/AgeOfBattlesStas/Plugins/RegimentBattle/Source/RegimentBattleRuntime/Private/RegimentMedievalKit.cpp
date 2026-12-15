#include "RegimentMedievalKit.h"
#include "RegimentSceneryKit.h"
#include "Math/RandomStream.h"

namespace RegimentMedievalKit
{
using T = battle::MarchTerrain;
using FHeight = FRegimentFieldScenery::FHeight;

// Ground samples and model pivots are in board centimetres.
static void Outcrop(FRegimentFieldScenery& Layout, FHeight Height, FRandomStream& R,
    FVector2D Center, double Peak, int32 Count)
{
    const double Strike = R.FRandRange(-180.f, 180.f);
    for (int32 I = 0; I < Count; ++I)
    {
        const double Radius = double(I) / Count;
        const double Size = Peak * (1. - .81 * Radius) * R.FRandRange(.76f, 1.14f);
        const FVector2D Offset = FVector2D(285., 0.).GetRotated(I * 137.5) * (Radius * Peak);
        const FVector2D P = Center + FVector2D(Offset.X, Offset.Y * .63).GetRotated(Strike);
        const double Rise = Size * R.FRandRange(.61f, 1.11f);
        Layout.PlaceDecoration(TEXT("FieldBoulder"), FVector(P, Height(P) - 39. * Rise),
            Strike + R.FRandRange(-40.f, 40.f), {Size * 1.24, Size, Rise});
    }
}

void DressField(FRegimentFieldScenery& Layout, T Terrain, FVector2D Half, std::span<const battle::Obstacle> Areas,
    FHeight Height, bool bSurveyRiver, bool bSurveyLake)
{
    const bool bSteppe = Terrain == T::Kalka;
    const bool bDry = Terrain == T::Dorylaeum;
    if (!bSteppe && !bDry && Terrain != T::Peipus && Terrain != T::Hastings)
        return;

    FRandomStream R(10661 + int32(Terrain));
    const auto Inside = [&](FVector2D P, double Margin)
    {
        return FMath::Abs(P.X) + Margin < Half.X && FMath::Abs(P.Y) + Margin < Half.Y;
    };
    const auto Scatter = [&](FName Mesh, FVector2D P, double Scale, double Depth = 8., double Rise = 1.)
    {
        if (Inside(P, 150. * Scale))
            Layout.PlaceDecoration(Mesh, FVector(P, Height(P) - Depth * Scale), R.FRandRange(-180.f, 180.f),
                {Scale, Scale, Rise * Scale});
    };
    const auto Offset = [&](double Spread)
    {
        const double Radius = Spread * FMath::Sqrt(R.FRand());
        return FVector2D(Radius, 0.).GetRotated(R.FRandRange(-180.f, 180.f));
    };
    if (Terrain == T::Peipus)
    {
        // First ice in PrepareRegimentMappedGround, with a conservative setback
        // for the stepped shoreline in the fallback material.
        for (double Fraction : {-.92, -.85, -.71, -.28, .23, .36, .78, .93})
        {
            const double X = Fraction * Half.X;
            const double Limit = bSurveyLake ? 2. * Half.Y * (.002 + .027 * FMath::Sin(X * .00013) +
                .008 * FMath::Sin(X * .00041)) : -220.;
            const FVector2D Base(X, Limit - 580.);
            const int32 Count = R.RandRange(3, 8);
            for (int32 I = 0; I < Count; ++I)
            {
                const FVector2D P = Base + Offset(340.);
                Scatter(TEXT("Sedge"), P, R.FRandRange(.55f, .97f), 12., .72);
            }
        }
        for (int32 I = 0; I < 26; ++I)
        {
            const double X = Half.X * R.FRandRange(-.96f, .96f);
            const FVector2D P(X, Half.Y * R.FRandRange(-.97f, -.61f));
            if (!Inside(P, 1150.))
                continue;
            const double Size = R.FRandRange(.83f, 1.75f);
            Layout.PlaceDecoration(TEXT("Snowbank"), FVector(P, Height(P) - 36. * Size),
                R.FRandRange(-23.f, 4.f), {Size * 1.27, Size * .76, Size});
            if (I % 3)
                Outcrop(Layout, Height, R, P + FVector2D(227., -97.), Size, 5);
        }
        return;
    }

    // Follow the authored wetlands. Leave the raised centre and rear approach
    // of Senlac open, even where an existing wood extends behind the ridge.
    for (const auto& Area : Areas)
    {
        const bool bWood = Area.feature == battle::TerrainFeature::Forest && Terrain == T::Hastings;
        if (!bWood && Area.feature != battle::TerrainFeature::Marsh)
            continue;
        for (int32 Group = 0; Group < (bWood ? 15 : 10); ++Group)
        {
            const double X = R.FRandRange(Area.min_x, Area.max_x) * 100.;
            const FVector2D Center(X, R.FRandRange(Area.min_y, Area.max_y) * 100.);
            if (FMath::Abs(Center.Y) < .57 * Half.Y || !Inside(Center, 780.) ||
                (Terrain != T::Hastings && FMath::Abs(X) < 2250.))
                continue;
            if (bWood)
            {
                const double Scale = R.FRandRange(.87f, 1.61f);
                RegimentSceneryKit::PlantPair(Layout, Center, Height, R.FRandRange(-180.f, 180.f), Scale);
            }
            else
                Scatter(TEXT("BankWillow"), Center, R.FRandRange(1.13f, 2.46f));
            for (int32 I = 0; I < 6; ++I)
            {
                const FVector2D P = Center + Offset(590.);
                if (FMath::Abs(P.Y) < .52 * Half.Y)
                    continue;
                const FName Mesh = I % 3 ? (bWood ? TEXT("HazelShrub") : TEXT("Sedge")) : TEXT("MeadowTuft");
                Scatter(Mesh, P, R.FRandRange(.77f, 1.73f), 13.);
            }
        }
    }
    if (!bSteppe && !bDry)
        return;

    // Break the banks into uneven islands. Recompute the shader edge for
    // every clump, and keep the full width of every crossing free.
    const auto Fords = battle::MarchCrossingsFor(Terrain);
    for (const double Side : {-1., 1.})
        for (double Y = -Half.Y + 850.; Y < Half.Y - 850.; Y += R.FRandRange(860.f, 2120.f))
        {
            bool bOpening = false;
            for (const auto& Ford : Fords)
                bOpening |= FMath::Abs(Y - 100. * Ford.y) <= 100. * Ford.half_width + 740.;
            if (bOpening)
                continue;
            const auto Bank = [&](double Along, double Inset)
            {
                return FVector2D(RegimentSceneryKit::StreamBank(Along, Side, bSurveyRiver) + Side * Inset, Along);
            };
            const int32 Count = R.RandRange(4, bSteppe ? 11 : 7);
            for (int32 I = 0; I < Count; ++I)
            {
                const double Along = Y + R.FRandRange(-435.f, 435.f);
                const FVector2D P = Bank(Along, R.FRandRange(235.f, 585.f));
                Scatter(I % 4 ? TEXT("Sedge") : TEXT("RiverPebbles"), P,
                    R.FRandRange(.82f, 1.46f), I % 4 ? 7. : 2.);
            }
            const double WillowSize = R.FRandRange(1.5f, bSteppe ? 3.2f : 2.15f);
            Scatter(TEXT("BankWillow"), Bank(Y, R.FRandRange(645.f, 980.f)), WillowSize);
            if (bSteppe)
            {
                Scatter(TEXT("BankWillow"), Bank(Y + 248., 655.), R.FRandRange(.9f, 1.85f));
                if (FMath::Abs(Y) > .57 * Half.Y && R.FRand() < .58f)
                    RegimentSceneryKit::PlantPair(Layout, Bank(Y, 1560.), Height, Side * 73., 1.18);
            }
            else
                Scatter(TEXT("FieldBoulder"), Bank(Y - 135., 328.), R.FRandRange(.62f, 1.96f), 34.);
        }

    // The dry shoulders sit opposite the existing woods. On the steppe the
    // same loose group pattern tapers away from the three Kalka copses.
    const FVector2D DrySites[] = {{-.70, .72}, {-.34, .84}, {.72, -.78}, {.52, -.62}};
    const FVector2D MeadowSites[] = {{-.76, .77}, {.70, -.72}, {.77, .70}};
    const auto Sites = bDry ? TConstArrayView<FVector2D>(DrySites) : TConstArrayView<FVector2D>(MeadowSites);
    for (const FVector2D Site : Sites)
        for (int32 Group = 0; Group < 11; ++Group)
        {
            const FVector2D Center = Half * Site + Offset(bDry ? 3560. : 5150.);
            if (!Inside(Center, 1800.) || FMath::Abs(Center.Y) < .56 * Half.Y || FMath::Abs(Center.X) < 3900.)
                continue;
            if (bDry && Group % 2 == 0)
                Outcrop(Layout, Height, R, Center, R.FRandRange(1.8f, 4.3f), 7);
            for (int32 I = 0; I < 7; ++I)
            {
                const FVector2D P = Center + Offset(1130.);
                const FName Mesh = bDry ? (I % 3 ? TEXT("DryThorn") : TEXT("ShaleChips")) :
                    (I % 3 ? TEXT("MeadowTuft") : TEXT("HazelShrub"));
                Scatter(Mesh, P, R.FRandRange(.77f, 2.19f), bDry ? 4. : 8.);
            }
        }
}

void DressHorizon(FRegimentFieldScenery& Layout, T Terrain, FVector2D Half, FHeight Height)
{
    const bool bSnow = Terrain == T::Peipus;
    const bool bRock = Terrain == T::Dorylaeum || bSnow;
    if (!bRock && Terrain != T::Hastings && Terrain != T::Kalka)
        return;
    FRandomStream R(12672 + int32(Terrain));
    for (const double Side : {-1., 1.})
    {
        if (bSnow && Side > 0.)
            continue;
        for (double X : {-.89, -.54, -.21, .29, .45, .90})
        {
            const double Depth = R.FRandRange(5600.f, 19300.f);
            const FVector2D Center(X * Half.X, Side * (Half.Y + Depth));
            if (bRock)
            {
                const double Peak = R.FRandRange(3.2f, bSnow ? 5.2f : 8.7f);
                Outcrop(Layout, Height, R, Center, Peak, 14);
                continue;
            }
            const int32 Pairs = Terrain == T::Kalka ? R.RandRange(2, 5) : R.RandRange(7, 14);
            for (int32 I = 0; I < Pairs; ++I)
            {
                const double Along = R.FRandRange(-3100.f, 3100.f);
                const FVector2D P = Center + FVector2D(Along, .31 * Along + R.FRandRange(-1130.f, 1130.f));
                if (Terrain == T::Kalka && FMath::Abs(P.X) < 2900.)
                    continue;
                const double Size = R.FRandRange(.9f, 1.82f);
                RegimentSceneryKit::PlantPair(Layout, P, Height, R.FRandRange(-180.f, 180.f), Size);
            }
        }
    }
}
}
