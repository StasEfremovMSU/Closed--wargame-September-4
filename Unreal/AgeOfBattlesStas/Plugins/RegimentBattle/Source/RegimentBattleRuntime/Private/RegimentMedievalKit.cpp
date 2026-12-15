#include "RegimentMedievalKit.h"
#include "RegimentSceneryKit.h"
#include "Math/RandomStream.h"

#include <algorithm>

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

namespace
{
using Feature = battle::TerrainFeature;

bool IsLateMedieval(T Terrain)
{
    return Terrain == T::Crecy || Terrain == T::Grunwald || Terrain == T::Agincourt ||
        Terrain == T::Patay || Terrain == T::Castillon || Terrain == T::Bosworth;
}

FBox2D Bounds(const battle::Obstacle& Area)
{
    return {{100. * Area.min_x, 100. * Area.min_y}, {100. * Area.max_x, 100. * Area.max_y}};
}

struct FRegionalPlanting
{
    FRegimentFieldScenery& Layout;
    FHeight Height;
    FRandomStream Random;
    FVector2D Half;
    std::span<const battle::Obstacle> Areas;
    bool bExterior = false;
    double EarthworkSetback = 110.;
    double BarrierSetback = 110.;

    FVector2D Offset(FVector2D Spread)
    {
        return Spread * FVector2D(FMath::Sqrt(Random.FRand()), 0.).GetRotated(Random.FRandRange(-180.f, 180.f));
    }

    bool HasRoom(FVector2D P, double Radius) const
    {
        const double Edge = FMath::Max(FMath::Abs(P.X) - Half.X, FMath::Abs(P.Y) - Half.Y);
        if (bExterior)
            return Edge > Radius;
        if (Edge >= -Radius)
            return false;
        for (const auto& Area : Areas)
        {
            double Setback = 0.;
            switch (Area.feature)
            {
                case Feature::Road: Setback = 540.; break;
                case Feature::River: Setback = 185.; break;
                case Feature::RedoubtRamp: Setback = FMath::Max(880., EarthworkSetback); break;
                case Feature::RedoubtBank: Setback = EarthworkSetback; break;
                case Feature::Barrier:
                case Feature::Hedge: Setback = BarrierSetback; break;
                default: continue;
            }
            if (Bounds(Area).ExpandBy(Radius + Setback).IsInside(P))
                return false;
        }
        return true;
    }

    void Detail(FName Mesh, FVector2D P, double Scale, double Depth = 8., double Rise = 1., double Footprint = 135.)
    {
        if (HasRoom(P, Footprint * Scale))
            Layout.PlaceDecoration(Mesh, FVector(P, Height(P) - Depth * Scale), Random.FRandRange(-180.f, 180.f),
                {Scale, Scale, Rise * Scale});
    }

    void TreePair(FVector2D P, double Scale)
    {
        if (HasRoom(P, 480. * Scale))
            RegimentSceneryKit::PlantPair(Layout, P, Height, Random.FRandRange(-180.f, 180.f), Scale);
    }

    void Patch(FName Mesh, FVector2D P, FVector2D Spread, int32 Count, float Size, double Rise = 1.)
    {
        for (int32 I = 0; I < Count; ++I)
        {
            const FVector2D Plant = P + Offset(Spread);
            Detail(Mesh, Plant, Size * Random.FRandRange(.59f, 1.24f), 8., Rise);
        }
    }
};

void BreitenfeldStubble(FRegionalPlanting& Planting)
{
    for (const auto& Area : Planting.Areas)
    {
        if (Area.feature != Feature::PloughedField)
            continue;
        const FBox2D Field = Bounds(Area);
        for (int32 I = 0; I < 12; ++I)
        {
            const double Progress = (I + Planting.Random.FRandRange(.22f, .78f)) / 12.;
            const FVector2D Center(
                FMath::Lerp(Field.Min.X, Field.Max.X, Progress),
                FMath::Lerp(Field.Min.Y, Field.Max.Y, Planting.Random.FRandRange(.21f, .79f)));
            // Flatten the existing dry scrub to low, broken clumps within the strip of stubble.
            Planting.Patch(TEXT("DryThorn"), Center, {590., 580.}, 9, 1.08f, .32);
        }
    }

    // Grassy islands at the far margins lead into the exterior tree line.
    for (const double Side : {-1., 1.})
    {
        for (const double X : {-.81, -.48, -.12, .43, .81})
        {
            const FVector2D Center(Planting.Half.X * X,
                Side * Planting.Half.Y * Planting.Random.FRandRange(.76f, .90f));
            Planting.Patch(TEXT("MeadowTuft"), Center, {1360., 1050.}, 13, 1.54f, .71);
        }
    }
}

void AlbuchShoulders(FRegionalPlanting& Planting)
{
    FBox2D Works(ForceInit);
    for (const auto& Area : Planting.Areas)
        if (Area.feature == Feature::RedoubtBank || Area.feature == Feature::RedoubtRamp)
            Works += Bounds(Area);
    if (!Works.bIsValid)
        return;

    for (const double Side : {-1., 1.})
    {
        const double Edge = Side < 0. ? Works.Min.X : Works.Max.X;
        for (int32 I = 0; I < 7; ++I)
        {
            const double Along = (I + Planting.Random.FRandRange(.18f, .82f)) / 7.;
            const FVector2D Center(Edge + Side * Planting.Random.FRandRange(2320.f, 4320.f),
                FMath::Lerp(Works.Min.Y, Works.Max.Y, .12 + .76 * Along));
            Planting.Patch(TEXT("ShaleChips"), Center, {1070., 930.}, 12, 1.86f, .67);
            for (int32 Stone = 0; Stone < 3; ++Stone)
            {
                const FVector2D Site = Center + Planting.Offset({680., 550.});
                Planting.Detail(TEXT("FieldBoulder"), Site, Planting.Random.FRandRange(.78f, 1.78f),
                    29., .86, 280.);
            }
        }
    }
}

void ValleyMargins(FRegionalPlanting& Planting, bool bOkehazama)
{
    for (const auto& Area : Planting.Areas)
    {
        if (Area.feature != Feature::Forest)
            continue;
        const FBox2D Wood = Bounds(Area);
        const double Inward = Wood.GetCenter().Y < 0. ? 1. : -1.;
        const double Woodline = Inward > 0. ? Wood.Max.Y : Wood.Min.Y;
        const double GroupSpacing = bOkehazama ? 2450. : 2190.;
        const int32 Groups = FMath::Clamp(FMath::RoundToInt(Wood.GetSize().X / GroupSpacing), 2, 6);
        for (int32 I = 0; I < Groups; ++I)
        {
            const double Progress = (I + Planting.Random.FRandRange(.14f, .86f)) / Groups;
            const FVector2D Center(FMath::Lerp(Wood.Min.X, Wood.Max.X, Progress),
                Woodline + Inward * Planting.Random.FRandRange(660.f, 1340.f));
            Planting.Patch(TEXT("HazelShrub"), Center, {750., 430.}, bOkehazama ? 4 : 3,
                bOkehazama ? 1.85f : 1.33f, .78);
            if (bOkehazama)
            {
                // A lower damp layer steps away from the canopies, above the open ravine floor.
                const FVector2D Toe = Center + FVector2D(210., Inward * 810.);
                Planting.Patch(TEXT("Sedge"), Toe, {780., 540.}, 6, 1.77f, .70);
            }
            else if (I % 2 == 0)
            {
                for (int32 Stone = 0; Stone < 3; ++Stone)
                {
                    const FVector2D Site = Center + Planting.Offset({590., 390.});
                    Planting.Detail(TEXT("FieldBoulder"), Site, Planting.Random.FRandRange(.79f, 1.44f),
                        27., .79, 280.);
                }
            }
        }
    }
}

void RengogawaBanks(FRegionalPlanting& Planting, bool bSurveyRiver)
{
    const auto Crossings = battle::MarchCrossingsFor(T::Nagashino);
    constexpr double TacticalBank = 100. * battle::MarchRiverHalfWidth;
    constexpr int32 GroupsPerBank = 19;
    for (const double Side : {-1., 1.})
    {
        for (int32 Group = 0; Group < GroupsPerBank; ++Group)
        {
            const double Progress = (Group + Planting.Random.FRandRange(.16f, .84f)) / GroupsPerBank;
            const double CenterY = (2. * Progress - 1.) * (Planting.Half.Y - 560.);
            for (int32 I = 0; I < 7; ++I)
            {
                const double Y = CenterY + Planting.Random.FRandRange(-460.f, 460.f);
                const bool bAtFord = std::ranges::any_of(Crossings, [Y](const auto& Ford)
                {
                    return FMath::Abs(Y - 100. * Ford.y) <= 100. * Ford.half_width + 740.;
                });
                if (bAtFord)
                    continue;

                // The shader bends the water inside the wider tactical strip. Sample at every
                // instance and leave a dry shoulder beyond both courses, including the fallback.
                const double Shore = Side * RegimentSceneryKit::StreamBank(Y, Side, bSurveyRiver);
                const double Bank = FMath::Max(TacticalBank + 240., Shore + 525.);
                const FVector2D Site(Side * (Bank + Planting.Random.FRandRange(95.f, 465.f)), Y);
                const bool bPebble = I % 3 == 0;
                Planting.Detail(bPebble ? TEXT("RiverPebbles") : TEXT("Sedge"), Site,
                    Planting.Random.FRandRange(.89f, 1.42f), bPebble ? 3. : 8., bPebble ? .67 : .76);
            }
        }
    }
}

void DressEarlyModernField(FRegimentFieldScenery& Layout, T Terrain, FVector2D Half,
    std::span<const battle::Obstacle> Areas, FHeight Height, bool bSurveyRiver)
{
    FRegionalPlanting Planting{Layout, Height, FRandomStream(23897 + int32(Terrain)), Half, Areas,
        false, 1100., 560.};
    switch (Terrain)
    {
        case T::Breitenfeld: BreitenfeldStubble(Planting); break;
        case T::Nordlingen: AlbuchShoulders(Planting); break;
        case T::Okehazama: ValleyMargins(Planting, true); break;
        case T::Nagashino: RengogawaBanks(Planting, bSurveyRiver); break;
        case T::Sekigahara: ValleyMargins(Planting, false); break;
        default: break;
    }
}

void WoodlandMargins(FRegionalPlanting& Planting, T Terrain, const FBox2D& Wood)
{
    const FVector2D Center = Wood.GetCenter();
    const FVector2D Size = Wood.GetSize();
    const double IntoField = Center.Y > 0. ? -1. : 1.;
    const bool bWet = Terrain == T::Agincourt;
    const int32 Sites = FMath::Clamp(FMath::RoundToInt(Size.X / 1470.), 3, 17);
    for (int32 I = 0; I < Sites; ++I)
    {
        const double Along = (I + Planting.Random.FRandRange(.05f, .95f)) / Sites;
        // Leave openings along the front of the existing canopy and layer smaller plants below it.
        const double Depth = .30 + .16 * FMath::Sin(Along * 11. + Center.X / 5750.) +
            Planting.Random.FRandRange(-.13f, .16f);
        const FVector2D P(FMath::Lerp(Wood.Min.X, Wood.Max.X, .07 + .86 * Along),
            Center.Y + IntoField * Size.Y * Depth);
        if (FMath::Abs(P.Y) > .49 * Planting.Half.Y)
            Planting.TreePair(P, Planting.Random.FRandRange(.92f, 1.53f));
        Planting.Patch(TEXT("HazelShrub"), P + FVector2D(0., IntoField * 280.), {630., 490.}, 3, 1.33f);
        Planting.Patch(bWet ? TEXT("Sedge") : TEXT("MeadowTuft"), P + FVector2D(0., IntoField * 480.),
            {790., 600.}, 5, bWet ? 1.76f : 1.52f, bWet ? .67 : .75);
    }
}

void FieldMargins(FRegionalPlanting& Planting, T Terrain, const FBox2D& Field)
{
    const bool bAlongX = Field.GetSize().X > Field.GetSize().Y;
    const FVector2D Size = Field.GetSize();
    const double Length = bAlongX ? Size.X : Size.Y;
    const int32 Count = FMath::Clamp(FMath::RoundToInt(Length / 2310.), 3, 12);
    for (int32 I = 0; I < Count; ++I)
    {
        const double Along = (I + Planting.Random.FRandRange(.18f, .83f)) / Count;
        const double Offset = Planting.Random.FRandRange(-230.f, 420.f);
        const FVector2D P = bAlongX
            ? FVector2D(FMath::Lerp(Field.Min.X, Field.Max.X, Along), Field.Max.Y + Offset)
            : FVector2D(Field.Max.X + Offset, FMath::Lerp(Field.Min.Y, Field.Max.Y, Along));
        Planting.Patch(Terrain == T::Patay ? TEXT("DryThorn") : TEXT("MeadowTuft"), P,
            {610., 415.}, 6, 1.28f, .68);
    }
}

void CastillonBanks(FRegionalPlanting& Planting, const FBox2D& Bank, bool bChannel)
{
    const bool bAlongX = Bank.GetSize().X > Bank.GetSize().Y;
    const double Start = bAlongX ? Bank.Min.X : Bank.Min.Y;
    const double End = bAlongX ? Bank.Max.X : Bank.Max.Y;
    for (double Along = Start + 940.; Along < End - 1070.; Along += Planting.Random.FRandRange(1200.f, 2660.f))
    {
        const double Inset = Planting.Random.FRandRange(510.f, 990.f);
        // Use the landward bank of the old channel and the toe of the camp embankment.
        // The surveyed inland reach starts east of its tactical rectangle at the shared bend.
        // Leave room for the bank profile before bringing the clumps back towards the shore.
        const double BendSetback = bChannel && !bAlongX && Bank.Min.Y > 0.
            ? .055 * Planting.Half.X * (1. - FMath::SmoothStep(.54, .74, Along / Planting.Half.Y)) : 0.;
        const FVector2D P = bAlongX ? FVector2D(Along, Bank.Max.Y + Inset)
                                   : FVector2D(Bank.Max.X + Inset + BendSetback, Along);
        const FVector2D Span = bAlongX ? FVector2D(770., 410.) : FVector2D(410., 770.);
        Planting.Patch(TEXT("Sedge"), P, Span, bChannel ? 6 : 5, bChannel ? 2.45f : 1.86f, .83);
        Planting.Patch(TEXT("RiverPebbles"), P, .64 * Span, 3, 2.1f, .59);
        if (bChannel && Planting.Random.FRand() < .18f)
            Planting.Detail(TEXT("BankWillow"), P + FVector2D(260., 240.), Planting.Random.FRandRange(1.34f, 2.03f));
    }
}

void MarshIsland(FRegionalPlanting& Planting, T Terrain, const FBox2D& Wetland)
{
    const bool bRedemore = Terrain == T::Bosworth;
    const FVector2D Spread = Wetland.GetSize() * FVector2D(.26, .30);
    for (int32 I = 0; I < (bRedemore ? 7 : 5); ++I)
    {
        const FVector2D P = Wetland.GetCenter() + Planting.Offset(Spread);
        Planting.Patch(TEXT("Sedge"), P, {770., 535.}, 12, bRedemore ? 2.46f : 1.88f, .77);
        if (bRedemore && I < 3)
            Planting.Detail(TEXT("BankWillow"), P, Planting.Random.FRandRange(1.25f, 2.05f), 10., .78);
    }
}

void DressLateField(FRegimentFieldScenery& Layout, T Terrain, FVector2D Half,
    std::span<const battle::Obstacle> Areas, FHeight Height)
{
    FRegionalPlanting Planting{Layout, Height, FRandomStream(41983 + int32(Terrain)), Half, Areas};
    for (const auto& Area : Areas)
    {
        const FBox2D Box = Bounds(Area);
        if (Area.feature == Feature::Forest)
            WoodlandMargins(Planting, Terrain, Box);
        else if (Area.feature == Feature::PloughedField)
            FieldMargins(Planting, Terrain, Box);
        else if (Area.feature == Feature::Marsh && (Terrain == T::Bosworth || Terrain == T::Castillon))
            MarshIsland(Planting, Terrain, Box);
        else if (Terrain == T::Castillon && (Area.feature == Feature::River || Area.feature == Feature::RedoubtBank))
            CastillonBanks(Planting, Box, Area.feature == Feature::River);
        else if (Terrain == T::Patay && Area.feature == Feature::Hedge)
            Planting.Patch(TEXT("DryThorn"), Box.GetCenter() + FVector2D(340., -440.),
                Box.GetSize() * .48 + FVector2D(560., 490.), 15, 1.45f, .64);
    }

    if (Terrain == T::Crecy)
    {
        // The eastern shoulder of the oblique chalk ridge. Separate lenses keep the crest traversable.
        const FVector2D Spurs[] = {{.30, -.71}, {.43, -.56}, {.58, -.35}, {.58, -.03}, {.67, .37}, {.73, .57}};
        for (const FVector2D Spur : Spurs)
        {
            const FVector2D P = Half * Spur;
            if (Planting.HasRoom(P, 1510.))
                Outcrop(Layout, Height, Planting.Random, P, Planting.Random.FRandRange(1.4f, 2.6f), 8);
            Planting.Patch(TEXT("FieldFlints"), P, {1740., 910.}, 14, 2.52f, .65);
            Planting.Patch(TEXT("DryThorn"), P, {1920., 1120.}, 8, 1.32f, .61);
        }
    }
    else if (Terrain == T::Patay)
    {
        // Dry remnants at the shoulders of the swale, clear of the actual junction.
        const FVector2D Knolls[] = {{-.26, -.49}, {-.28, -.24}, {-.23, -.13}, {-.29, .17}, {-.34, .39}, {-.26, .57}};
        for (const FVector2D Knoll : Knolls)
        {
            const FVector2D P = Half * Knoll;
            Planting.Patch(TEXT("ShaleChips"), P, {1380., 890.}, 12, 1.94f, .64);
            Planting.Patch(TEXT("DryThorn"), P, {1610., 920.}, 9, 1.67f, .70);
        }
    }
}

void DressLateHorizon(FRegimentFieldScenery& Layout, T Terrain, FVector2D Half, FHeight Height)
{
    FRegionalPlanting Planting{Layout, Height, FRandomStream(14621 + int32(Terrain)), Half, {}, true};
    TArray<FVector2D, TInlineAllocator<8>> Margins;
    FName GroundCover = TEXT("MeadowTuft");
    const bool bWoods = Terrain == T::Crecy || Terrain == T::Grunwald || Terrain == T::Agincourt;
    switch (Terrain)
    {
        case T::Crecy:
            Margins = {{-.61, -1.19}, {-.41, -1.37}, {.83, 1.19}, {.59, 1.34}};
            GroundCover = TEXT("FieldFlints");
            break;
        case T::Grunwald:
            Margins = {{-.78, -1.24}, {-.45, -1.16}, {-.22, -1.37}, {.18, 1.31}, {.48, 1.17}, {.71, 1.30}};
            break;
        case T::Agincourt:
            Margins = {{-.75, -1.25}, {-.31, -1.16}, {.22, -1.20}, {.72, -1.29},
                       {-.60, 1.23}, {-.16, 1.28}, {.33, 1.18}, {.70, 1.27}};
            GroundCover = TEXT("Sedge");
            break;
        case T::Patay:
            Margins = {{-.63, -1.21}, {.41, -1.17}, {-.49, 1.19}, {.55, 1.34}};
            GroundCover = TEXT("DryThorn");
            break;
        case T::Castillon:
            Margins = {{-.53, 1.18}, {-.32, 1.24}, {.11, 1.20}, {.55, 1.33}};
            GroundCover = TEXT("Sedge");
            break;
        case T::Bosworth:
            Margins = {{-.59, -1.24}, {-.25, -1.17}, {-.51, 1.22}, {.49, 1.29}};
            break;
        default: return;
    }
    for (const FVector2D Margin : Margins)
    {
        const FVector2D P = Half * Margin;
        for (int32 I = 0; I < 6; ++I)
        {
            const FVector2D Site = P + Planting.Offset({3260., 1170.});
            if (bWoods)
                Planting.TreePair(Site, Planting.Random.FRandRange(.95f, 1.65f));
            else if (I % 3 == 0)
                Planting.Detail(Terrain == T::Castillon ? TEXT("BankWillow") : TEXT("HazelShrub"), Site, 1.68);
            Planting.Patch(GroundCover, Site + FVector2D(0., Margin.Y > 0. ? -340. : 340.),
                {740., 580.}, 4, 1.63f, .75);
        }
    }
}
}

void DressField(FRegimentFieldScenery& Layout, T Terrain, FVector2D Half, std::span<const battle::Obstacle> Areas,
    FHeight Height, bool bSurveyRiver, bool bSurveyLake)
{
    if (IsLateMedieval(Terrain))
    {
        DressLateField(Layout, Terrain, Half, Areas, Height);
        return;
    }
    const bool bSteppe = Terrain == T::Kalka;
    const bool bDry = Terrain == T::Dorylaeum;
    if (!bSteppe && !bDry && Terrain != T::Peipus && Terrain != T::Hastings)
    {
        DressEarlyModernField(Layout, Terrain, Half, Areas, Height, bSurveyRiver);
        return;
    }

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

void DressHorizon(FRegimentFieldScenery& Layout, T Terrain, FVector2D Half, FHeight Height, bool bAllowLateMedieval)
{
    if (bAllowLateMedieval && IsLateMedieval(Terrain))
    {
        DressLateHorizon(Layout, Terrain, Half, Height);
        return;
    }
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
