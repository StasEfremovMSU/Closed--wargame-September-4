#include "RegimentRingMapScenery.h"
#include "RegimentMissionPreset.h"
#include "RegimentSinenaLayout.h"
#include "Engine/StaticMesh.h"

namespace
{
void PlaceCopperBeacon(FRegimentFieldScenery& Layout, FVector Base, FVector TowerScale)
{
    Layout.PlaceDecoration(TEXT("RoyalCastle/TowerRound"), Base, 0., TowerScale);
    // This kit seats the turret one storey below the tower parapet crest.
    Layout.PlaceDecoration(TEXT("RoyalCastle/RoofTurret"), Base + FVector(0., 0., 1000. * TowerScale.Z),
        0., TowerScale * FVector(1.0, 1.0, .86));
}

void PlaceSettlement(FRegimentFieldScenery& Layout, FRegimentFieldScenery::FHeight Height,
    FVector2D Center, double Yaw, bool bFarm)
{
    const auto Place = [&](FName Mesh, FVector2D Offset, double Facing, double Scale, double Embed)
    {
        const FVector2D P = Center + Offset.GetRotated(Yaw);
        Layout.PlaceDecoration(Mesh, FVector(P, Height(P) - Embed), Facing + Yaw, FVector(Scale));
    };

    const auto Building = [&](FName Walls, FName Roof, FVector2D Offset, double Facing,
        FVector2D Footprint, double RoofHeight, double Scale)
    {
        const FVector2D P = Center + Offset.GetRotated(Yaw);
        const double Angle = Facing + Yaw;
        const FVector2D Size = Footprint * Scale;
        double Low = Height(P), High = Low;
        for (double X : {-.5, 0., .5})
            for (double Y : {-.5, 0., .5})
            {
                const double Z = Height(P + FVector2D(X * Size.X, Y * Size.Y).GetRotated(Angle));
                Low = FMath::Min(Low, Z);
                High = FMath::Max(High, Z);
            }
        const double Ground = High + 8.;
        Layout.PlaceDecoration(TEXT("FarmPlinth"), FVector(P, Ground), Angle,
            {(Size.X + 10.) / 620., (Size.Y + 10.) / 445., (Ground - Low + 15.) / 100.});
        Layout.PlaceDecoration(Walls, FVector(P, Ground), Angle, FVector(Scale));
        Layout.PlaceDecoration(Roof, FVector(P, Ground + RoofHeight * Scale), Angle,
            {Size.X / 800., Size.Y / 470., Scale});
    };

    Place(TEXT("Windmill"), bFarm ? FVector2D(-1900., -640.) : FVector2D(1730., -620.),
        bFarm ? -43. : -21., 1.16, 43.);
    Building(TEXT("Farmhouse"), TEXT("RoofTile"), {-1200., -20.}, 14., {620., 445.}, 365., 1.14);
    Building(TEXT("Farmhouse"), TEXT("RoofSlate"), {420., -725.}, -8., {620., 445.}, 365., 1.10);
    if (bFarm)
        Building(TEXT("Barn"), TEXT("RoofTile"), {1370., -830.}, 8., {800., 470.}, 295., 1.07);

    const FName Stall(TEXT("CastleTown/Art/MarketBooth"));
    Place(Stall, {-440., 290.}, 5., 1.08, 12.);
    Place(Stall, {20., 305.}, -6., 1.03, 12.);
    Place(Stall, {545., 215.}, -22., 1.12, 12.);
    if (!bFarm)
        Place(Stall, {-170., -255.}, 178., 1.07, 12.);
}

void PlaceElagon(FRegimentFieldScenery& Layout, FVector2D HalfExtent, FRegimentFieldScenery::FHeight Height)
{
    const FVector2D Origin(-HalfExtent.X, RegimentSinena::ElagonCenterYCm);
    const auto Footing = [&](FVector2D Center, FVector2D HalfSize)
    {
        FVector2D Range(Height(Center));
        for (const double X : {-HalfSize.X, HalfSize.X})
            for (const double Y : {-HalfSize.Y, HalfSize.Y})
            {
                const double Z = Height(Center + FVector2D(X, Y));
                Range.X = FMath::Min(Range.X, Z);
                Range.Y = FMath::Max(Range.Y, Z);
            }
        return Range;
    };

    // The first tier is the city wall. A second curtain rises behind the roof line.
    for (const FVector2D Tier : {FVector2D(RegimentSinena::ElagonGateSetbackCm, 3700.), FVector2D(6370., 2670.)})
    {
        const FVector2D Center = Origin - FVector2D(Tier.X, 0.);
        const double Crest = Footing(Center, FVector2D(95., Tier.Y)).Y + 520.;
        const auto Curtain = [&](double From, double To)
        {
            const int32 Bays = FMath::CeilToInt((To - From) / 640.);
            const double Bay = (To - From) / Bays;
            for (int32 Index = 0; Index < Bays; ++Index)
            {
                const FVector2D P(Center.X, From + (Index + .5) * Bay);
                const double Base = Footing(P, FVector2D(115., Bay * .5)).X - 115.;
                Layout.PlaceDecoration(TEXT("AntiqueFortress/FortWall"), FVector(P, Base), 90.,
                    {(Bay + 12.) / 500., 1.44, (Crest - Base) / 480.});
            }
        };
        if (Tier.X == RegimentSinena::ElagonGateSetbackCm)
        {
            const FVector2D Gate(Center.X, RegimentSinena::ElagonGateYCm);
            constexpr double GateHalfWidth = 580.;
            Curtain(Center.Y - Tier.Y, Gate.Y - GateHalfWidth);
            Curtain(Gate.Y + GateHalfWidth, Center.Y + Tier.Y);
            Layout.PlaceDecoration(TEXT("AntiqueFortress/FortGateBent"),
                FVector(Gate, Height(Gate + FVector2D(590., 0.)) - 12.), -90., {.80, .80, 1.03});
        }
        else
            Curtain(Center.Y - Tier.Y, Center.Y + Tier.Y);
        for (const double Side : {-1., 1.})
        {
            const FVector2D P = Center + FVector2D(-90., Side * Tier.Y);
            const double Base = Footing(P, FVector2D(407., 407.)).X - 44.;
            PlaceCopperBeacon(Layout, FVector(P, Base), {1.38, 1.38, 1.18});
        }
    }

    struct FHouseRow { double Setback; int32 Count; double Scale; };
    constexpr FHouseRow Rows[] = {{4300., 8, 1.18}, {5310., 7, 1.08}, {7180., 6, 1.11}, {8140., 5, 1.02}};
    for (const auto& Row : Rows)
        for (int32 Index = 0; Index < Row.Count; ++Index)
        {
            const FVector2D P = Origin + FVector2D(-Row.Setback - 155. * (Index % 2),
                (Index - (Row.Count - 1) * .5) * 855. + 55. * FMath::Sin(Index * 2.));
            if (Row.Setback < 5500. && FMath::Abs(P.Y - RegimentSinena::ElagonGateYCm) < 510.)
                continue;
            const double Scale = Row.Scale * (1. + .11 * (Index % 3));
            const FVector2D Level = Footing(P, FVector2D(340., 265.) * Scale);
            const double LevelTop = Level.Y + 13.;
            const double Yaw = Index == Row.Count - 1 ? 12. : 90. + (Index % 3 - 1) * 13.;
            Layout.PlaceDecoration(TEXT("FarmPlinth"), FVector(P, LevelTop), Yaw,
                {Scale * 1.10, Scale * 1.22, (LevelTop - Level.X + 22.) / 100.});
            Layout.PlaceDecoration(TEXT("Farmhouse"), FVector(P, LevelTop), Yaw, FVector(Scale));
            const FName Roof = Index == 0 ? TEXT("RoofHipped") : Index % 3 == 1 ? TEXT("RoofSlate") : TEXT("RoofTile");
            Layout.PlaceDecoration(Roof,
                FVector(P, LevelTop + 365. * Scale), Yaw, {Scale * 620. / 800., Scale * 445. / 470., Scale});
        }

    const FVector2D Keep = Origin + FVector2D(-9620., 520.);
    const FVector2D Level = Footing(Keep, FVector2D(1350., 920.));
    Layout.PlaceDecoration(TEXT("RoyalCastle/KeepGabled"), FVector(Keep, Level.X - 95.), 0., {1.8, 1.8, 1.85});
    for (const FVector2D Offset : {FVector2D(-750., -1650.), FVector2D(460., 1730.)})
    {
        const FVector2D P = Keep + Offset;
        const double Base = Footing(P, FVector2D(440., 440.)).X - 55.;
        const FVector Scale(1.48, 1.48, Offset.Y < 0. ? 1.54 : 1.43);
        Layout.PlaceDecoration(TEXT("RoyalCastle/TowerRoundHigh"), FVector(P, Base), 0., Scale);
        Layout.PlaceDecoration(TEXT("RoyalCastle/RoofTurret"), FVector(P, Base + 1240. * Scale.Z), 0., Scale);
    }
}
}

ERegimentRingMapScenery RegimentRingMapSceneryFor(const FGuid& MissionId, battle::MarchTerrain Terrain)
{
    using S = ERegimentRingMapScenery;
    using T = battle::MarchTerrain;
    if (Terrain == T::River && MissionId == MissionLargeCopperRoadBridgeId)
        return S::CopperRoad;
    if (Terrain == T::River && MissionId == MissionLargeSoLeylId)
        return S::SoLeyl;
    if (Terrain == T::ThirdOutpost && MissionId == MissionLargeThirdOutpostId)
        return S::ThirdOutpost;
    if (Terrain == T::OpenField && MissionId == MissionLargeOpenFieldEncounterId)
        return S::SaltPillars;
    if (Terrain == T::Hill && MissionId == MissionLargeHillEncounterId)
        return S::WatchHill;
    if (Terrain == T::StoneWalls && MissionId == MissionLargeStoneWallsEncounterId)
        return S::RuinedEstate;
    if (Terrain == T::SinenaBridge)
        return MissionId == MissionSinenaBridgeId ? S::PairedSinenaBridge : S::SinenaBridge;
    return S::None;
}

void AddRegimentRingFieldScenery(FRegimentFieldScenery& Layout, ERegimentRingMapScenery Site,
    battle::MarchTerrain Terrain, battle::MarchField Field)
{
    using S = ERegimentRingMapScenery;
    constexpr double Bank = 100. * battle::MarchRiverHalfWidth;
    if (Site == S::SinenaBridge || Site == S::PairedSinenaBridge)
    {
        if (Site == S::SinenaBridge)
            for (const auto& Tower : battle::SinenaWatchtowers)
            {
                const FVector Base(100. * Tower.center.x, 100. * Tower.center.y, 0.);
                const double Width = Tower.radius_m / 2.5;
                if (Tower.center.x > 0.f)
                {
                    // The original fighting platform is 7.58 m above the kit pivot.
                    Layout.PlaceDecoration(TEXT("AntiqueFortress/FortTowerCorner"), Base,
                        Tower.center.y < 0.f ? 0. : -90., {Width, Width, Tower.deck_m / 7.58});
                    continue;
                }
                const FVector Scale(Width, Width, Tower.deck_m / 12.4);
                Layout.PlaceDecoration(TEXT("RoyalCastle/TowerRoundHigh"), Base, 180., Scale);
                Layout.PlaceDecoration(TEXT("RoyalCastle/RoofTurret"),
                    Base + FVector(0., 0., 100. * Tower.deck_m), 180., Scale);
            }
        // Fit the textured rubble walls to the navigation shoulders, leaving both openings clear.
        if (const auto* Rubble = LoadObject<UStaticMesh>(nullptr, TEXT("/BattleScenery/Meshes/WallBreach.WallBreach")))
        {
            const auto Bounds = Rubble->GetBounds();
            const auto Size = 2. * Bounds.BoxExtent;
            const FRotator Rotation(0., 90., 0.);
            for (const auto& Area : battle::MarchTerrainAreas(Terrain, Field))
            {
                if (Area.feature != battle::TerrainFeature::StoneWall)
                    continue;
                const FVector Scale = FVector(100. * (Area.max_y - Area.min_y),
                    100. * (Area.max_x - Area.min_x), 224.) / Size;
                const FVector Center(50. * (Area.min_x + Area.max_x), 50. * (Area.min_y + Area.max_y), 112.);
                Layout.PlaceDecoration(TEXT("WallBreach"), Center - Rotation.RotateVector(Bounds.Origin * Scale),
                    Rotation.Yaw, Scale);
            }
        }
        return;
    }
    if (Site == S::CopperRoad)
    {
        // The surviving towers stand in the channel beyond each deck. Low posts mark its opposite edge.
        for (const auto& Opening : battle::MarchCrossingsFor(Terrain))
        {
            if (Opening.ford)
                continue;
            const double Outward = Opening.y < 0.f ? -1. : 1.;
            const double CenterY = 100. * Opening.y;
            const double HalfOpening = 100. * Opening.half_width;
            for (double Side : {-1., 1.})
            {
                PlaceCopperBeacon(Layout, {Side * .49 * Bank, CenterY + Outward * (HalfOpening + 415.), -82.},
                    {.57, .60, Side > 0. ? .60 : .68});
                Layout.PlaceDecoration(TEXT("GatePier"),
                    {Side * .60 * Bank, CenterY - Outward * (HalfOpening + 210.), -60.},
                    0., {1.32, 1.30, 1.33});
            }
        }
    }
    else if (Site == S::SoLeyl)
    {
        // The middle ford stays broad and clear. The drowned stone rows track its north and south margins.
        for (double Side : {-1., 1.})
            for (int32 Index = 0; Index < 7; ++Index)
            {
                const double Y = Side * (790. + 142. * Index);
                const double X = Side * (245. + 26. * FMath::Sin(Index * .8));
                Layout.PlaceDecoration(TEXT("Sedge"), {X, Y, -54.}, Index * 37., {.76, .68, 1.25});
                if (Index % 2 == 0)
                    Layout.PlaceDecoration(TEXT("GatePier"), {X * -.54, Y, -63.}, Index * 17.,
                        {.71, .72, .26 + .09 * (Index % 3)});
            }
    }
}

void AddRegimentRingExteriorScenery(FRegimentFieldScenery& Layout, ERegimentRingMapScenery Site,
    FVector2D HalfExtent, FRegimentFieldScenery::FHeight Height)
{
    using S = ERegimentRingMapScenery;
    const auto Place = [&](FName Mesh, FVector2D P, double Yaw, FVector Scale, double Embed = 40.)
    {
        Layout.PlaceDecoration(Mesh, FVector(P, Height(P) - Embed), Yaw, Scale);
    };
    switch (Site)
    {
    case S::PairedSinenaBridge:
        PlaceElagon(Layout, HalfExtent, Height);
        break;
    case S::CopperRoad:
    {
        // Paired customs beacons cap the line of stone processional markers.
        const double Y = -HalfExtent.Y - 1260.;
        for (double Side : {-1., 1.})
        {
            const FVector2D Beacon(Side * 990., Y);
            PlaceCopperBeacon(Layout, FVector(Beacon, Height(Beacon) - 85.), {1.19, 1.19, 1.24});
            Place(TEXT("GatePier"), {Side * 640., Y + 525.}, 0., {1.06, 1.06, 1.20}, 18.);
            Place(TEXT("RiverPebbles"), {Side * 870., Y + 475.}, Side * 25., {2., 2.1, 1.});
        }
        PlaceSettlement(Layout, Height, {HalfExtent.X * .49, Y - 480.}, -9., false);
        break;
    }
    case S::SoLeyl:
    {
        // A broad drowned shoal beyond the open ford, backed by low banks and crooked willows.
        const double Y = HalfExtent.Y + 1030.;
        Place(TEXT("RiverBluff"), {-960., Y + 360.}, 82., {2.15, 1.25, 1.1}, 82.);
        Place(TEXT("RiverBluff"), {1930., Y + 1390.}, -76., {2.65, 1.80, 1.2}, 120.);
        for (int32 Index = 0; Index < 12; ++Index)
        {
            const double X = -1880. + Index * 360.;
            const double Back = 238. * FMath::Sin(Index * 1.7);
            Place(TEXT("Sedge"), {X, Y + Back}, 47. * Index, {1.6, 1.7, 1.36}, 16.);
            if (Index % 2 == 0)
                Place(TEXT("BankWillow"), {X + 150., Y + 310. + Back}, 54. * Index,
                    {1.74, 1.50, 1.78}, 24.);
        }
        break;
    }
    case S::ThirdOutpost:
    {
        // A ruined outer ward sits at the flank of the intact and mechanically active fortification.
        const double Y = -HalfExtent.Y - 950.;
        const double X = HalfExtent.X * .21;
        Place(TEXT("WallBreach"), {X - 750., Y}, 12., {2.05, 2.8, 2.7}, 62.);
        Place(TEXT("WallBreach"), {X + 760., Y + 70.}, 174., {1.92, 3.1, 2.18}, 62.);
        Place(TEXT("RoyalCastle/TowerRound"), {X - 1390., Y - 195.}, 0., {1.25, 1.25, .80}, 73.);
        Place(TEXT("WallCorner"), {X + 1310., Y + 170.}, -92., {2.15, 2.34, 1.70}, 77.);
        for (int32 Index = 0; Index < 6; ++Index)
            Place(TEXT("Scree"), {X - 950. + 378. * Index, Y + 420. + 120. * FMath::Sin(double(Index))},
                Index * 37., {1.34, 1.10, 1.65}, 16.);
        break;
    }
    case S::SaltPillars:
    {
        // Thin, uneven pinnacles frame the barren flat in two staggered groups.
        const double Y = -HalfExtent.Y - 1100.;
        const double X = -HalfExtent.X * .22;
        struct FPillar { double X, Y, ZScale, Yaw; };
        constexpr FPillar Pillars[] = {
            {-2430., -420., 1.22, -18.}, {-1540., -10., 2.62, 22.}, {-1120., -330., 1.53, 65.},
            {-610., 235., .89, -29.}, {480., -100., 1.19, 39.}, {1170., -340., 2.01, 75.},
            {1530., 52., 1.55, -65.}, {2200., -195., 1.09, -12.},
        };
        for (const auto& Pillar : Pillars)
        {
            Place(TEXT("CliffCorner"), {X + Pillar.X, Y + Pillar.Y}, Pillar.Yaw,
                {.72, .87, Pillar.ZScale}, 114.);
            Place(TEXT("ShaleChips"), {X + Pillar.X + 115., Y + Pillar.Y + 250.}, 2. * Pillar.Yaw,
                {2.5, 1.7, 1.1}, 15.);
        }
        break;
    }
    case S::WatchHill:
    {
        // One watchtower on the skyline, with two offset rock shoulders below it.
        const double X = HalfExtent.X * .24;
        const double Y = -HalfExtent.Y - 1860.;
        Place(TEXT("CliffLedge"), {X, Y}, -9., {3.25, 3.28, 1.54}, 125.);
        const FVector2D Tower(X + 185., Y - 80.);
        Layout.PlaceDecoration(TEXT("Watchtower"), FVector(Tower, Height({X, Y}) + 500.),
            19., {1.29, 1.29, 1.42});
        Place(TEXT("CliffCorner"), {X - 1250., Y + 438.}, 18., {2.23, 1.95, 1.0}, 134.);
        Place(TEXT("CliffCorner"), {X + 1080., Y + 242.}, -54., {2.24, 2.05, 1.27}, 125.);
        Place(TEXT("Scree"), {X - 810., Y + 1020.}, 27., {2.49, 1.85, 1.3}, 15.);
        Place(TEXT("Scree"), {X + 1140., Y + 890.}, -22., {2.85, 1.64, 1.4}, 15.);
        PlaceSettlement(Layout, Height, {-HalfExtent.X * .35, -HalfExtent.Y - 1380.}, 11., true);
        break;
    }
    case S::RuinedEstate:
    {
        // The old estate sits beyond the wall gaps. Missing roof panels and scattered wall sections read as a ruin.
        const double X = -HalfExtent.X * .21;
        const double Y = -HalfExtent.Y - 1680.;
        const FVector2D House(X - 670., Y - 410.);
        Place(TEXT("Farmhouse"), House, -12., {1.65, 1.72, 1.25}, 70.);
        const FVector2D Barn(X + 690., Y - 160.);
        Place(TEXT("Barn"), Barn, 21., {1.29, 1.28, 1.20}, 55.);
        Layout.PlaceDecoration(TEXT("RoofTile"), FVector(Barn, Height(Barn) + 299.),
            21., {1.19, 1.26, 1.19});
        Place(TEXT("WallCorner"), {X - 1350., Y + 460.}, 2., {1.49, 1.66, 1.17}, 49.);
        Place(TEXT("WallBreach"), {X - 780., Y + 830.}, 2., {1.46, 1.25, 1.27}, 38.);
        Place(TEXT("WallBreach"), {X + 1150., Y + 734.}, 171., {1.57, 1.33, 1.11}, 44.);
        Place(TEXT("WoodEdgeSparse"), {X - 2120., Y - 400.}, 22., {1.32, 1.27, 1.18}, 49.);
        Place(TEXT("WoodEdgeOpening"), {X + 2030., Y - 722.}, -33., {1.40, 1.38, 1.29}, 51.);
        break;
    }
    case S::SinenaBridge:
    case S::None:
        break;
    }
}
