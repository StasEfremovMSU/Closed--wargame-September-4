#include "RegimentPalaepaphosSettlement.h"
#include "RegimentPalaepaphosGround.h"

#include <algorithm>

namespace
{
using Finish = EPalaepaphosFinish;
constexpr double YardDepth = 424.;

struct FPlot
{
    FVector2D Center;
    FVector2D Size;
    double Yaw;
    double WallHeight;
    Finish Wall;
    bool bUpperRoom = false;
    bool bYard = false;
    bool bTemple = false;
};

struct FPalaepaphosMasonry
{
    TArray<FPalaepaphosBox>& Boxes;
    FRegimentFieldScenery::FHeight Height;
    FVector2D Origin;
    double Yaw;
    double Z = 0.;

    FVector2D World(FVector2D Point) const { return Origin + Point.GetRotated(Yaw); }

    void Block(Finish Surface, FVector2D Point, double Base, const FVector& Size, double Turn = 0.,
               bool bRound = false, double Pitch = 0.) const
    {
        Boxes.Add({Surface, FVector(World(Point), Z + Base + .5 * Size.Z), Size, Yaw + Turn, bRound, Pitch});
    }

    FVector2D ElevationRange(FVector2D Size) const
    {
        FVector2D Range(Height(Origin));
        for (const double X : {-.5, 0., .5})
            for (const double Y : {-.5, 0., .5})
            {
                const double Sample = Height(World(Size * FVector2D(X, Y)));
                Range.X = FMath::Min(Range.X, Sample);
                Range.Y = FMath::Max(Range.Y, Sample);
            }
        return Range;
    }

    void Footing(FVector2D Size)
    {
        const auto Range = ElevationRange(Size);
        Z = Range.Y + 12.;
        const double Depth = Z - Range.X + 33.;
        Block(Finish::StoneShade, {}, -Depth, FVector(Size, Depth));
    }
};

// Every facade is constructed around a clear opening. A dark panel well behind
// the outer plane reads as a shaded room, with a timber lintel and stone sill.
void Facade(FPalaepaphosMasonry Wall, double Length, double WallHeight, Finish Surface, int32 Opening)
{
    constexpr double Thickness = 43.;
    constexpr double PlinthTop = 67.;
    const bool bDoor = Opening == 1;
    const double Span = bDoor ? 113. : Opening == 2 ? 56. : 0.;
    const double DoorX = bDoor ? -.13 * Length : .18 * Length;
    const double Lintel = bDoor ? 202. : WallHeight - 52.;
    const double Sill = bDoor ? 0. : Lintel - 69.;
    const auto Course = [&](Finish Face, double Left, double Right, double Bottom, double Top)
    {
        if (Top > Bottom)
            Wall.Block(Face, { .5 * (Left + Right), 0. }, Bottom, {Right - Left, Thickness, Top - Bottom});
    };
    const double Left = -.5 * Length, Right = .5 * Length;
    const double OpeningLeft = DoorX - .5 * Span, OpeningRight = DoorX + .5 * Span;
    if (Span > 0.)
    {
        for (const auto& Jamb : {FVector2D(Left, OpeningLeft), FVector2D(OpeningRight, Right)})
        {
            Course(Finish::StoneShade, Jamb.X, Jamb.Y, 0., PlinthTop);
            Course(Surface, Jamb.X, Jamb.Y, PlinthTop, Lintel);
        }
        Course(Finish::StoneShade, OpeningLeft, OpeningRight, 0., FMath::Min(Sill, PlinthTop));
        Course(Surface, OpeningLeft, OpeningRight, PlinthTop, Sill);
        Course(Surface, Left, Right, Lintel, WallHeight);
        Wall.Block(Finish::Timber, {DoorX, -9.}, Lintel - 4., {Span + 24., 41., 14.});
        Wall.Block(Finish::Limestone, {DoorX, -5.}, Sill, {Span + 12., 50., 9.});
        Wall.Block(Finish::Shadow, {DoorX, 37.}, Sill + 2., {Span + 2., 12., Lintel - Sill - 2.});
        if (!bDoor)
            for (const double Offset : {-12., 12.})
                Wall.Block(Finish::Timber, {DoorX + Offset, 3.}, Sill + 9., {4., 7., Lintel - Sill - 9.});
    }
    else
    {
        Course(Finish::StoneShade, Left, Right, 0., PlinthTop);
        Course(Surface, Left, Right, PlinthTop, WallHeight);
    }

    // Two offset courses of rough local limestone over the deeper footing.
    const int32 Count = FMath::Max(2, FMath::RoundToInt(Length / 72.));
    const double Pitch = Length / Count;
    for (int32 Row = 0; Row < 2; ++Row)
        for (int32 Column = 0; Column <= Count; ++Column)
        {
            const double Joint = Left + (Column - Row * .45) * Pitch;
            const double Start = FMath::Max(Joint + 2., Left + 1.);
            const double End = FMath::Min(Joint + Pitch - 2., Right - 1.);
            if (End - Start < 12. || (bDoor && Start < OpeningRight && End > OpeningLeft))
                continue;
            const auto Shade = (Column + Row * 2) % 4 == 2 ? Finish::RoofLight : Finish::Limestone;
            Wall.Block(Shade, {.5 * (Start + End), -21.}, Row * 32. + 2., {End - Start, 12., 29.});
        }
}

void RoofDeck(const FPalaepaphosMasonry& House, FVector2D Size, double Top, bool bParapet)
{
    House.Block(Finish::Roof, {}, Top - 2., FVector(Size, 19.));
    if (bParapet)
    {
        for (const double Side : {-1., 1.})
        {
            House.Block(Finish::RoofLight, {0., Side * (.5 * Size.Y - 14.)}, Top + 16., {Size.X, 28., 26.});
            House.Block(Finish::RoofLight, {Side * (.5 * Size.X - 14.), 0.}, Top + 16., {28., Size.Y - 56., 26.});
        }
    }
    // Beam ends sit in the plaster immediately under the clay roof edge.
    const int32 Bays = FMath::Max(3, FMath::RoundToInt(Size.X / 83.));
    for (int32 Bay = 0; Bay < Bays; ++Bay)
    {
        const double X = ((Bay + .5) / Bays - .5) * (Size.X - 24.);
        for (const double Side : {-1., 1.})
            House.Block(Finish::Timber, {X, Side * (.5 * Size.Y - 10.)}, Top - 29., {15., 20., 15.});
    }
}

void Dwelling(TArray<FPalaepaphosBox>& Boxes, FRegimentFieldScenery::FHeight Height, const FPlot& Plan)
{
    FPalaepaphosMasonry House{Boxes, Height, Plan.Center, Plan.Yaw};
    House.Footing(Plan.Size);
    const auto Face = [&](FVector2D Center, double Yaw, double Length, int32 Opening)
    {
        Facade({Boxes, Height, House.World(Center), Plan.Yaw + Yaw, House.Z}, Length, Plan.WallHeight, Plan.Wall, Opening);
    };
    const double Front = .5 * Plan.Size.Y - 34., Side = .5 * Plan.Size.X - 34.;
    Face({0., -Front}, 0., Plan.Size.X - 24., 1);
    Face({0., Front}, 180., Plan.Size.X - 24., 2);
    Face({-Side, 0.}, -90., Plan.Size.Y - 108., 2);
    Face({Side, 0.}, 90., Plan.Size.Y - 108., 0);
    RoofDeck(House, Plan.Size - FVector2D(2.), Plan.WallHeight, Plan.bUpperRoom || Plan.WallHeight > 303.);

    if (Plan.Wall == Finish::ClayPlaster || Plan.bUpperRoom)
    {
        // A low timber frame carries the reed mat used to dry produce.
        // Put it on the accessible part of the roof beside the upper room.
        const double X = -.22 * Plan.Size.X, Y = -.10 * Plan.Size.Y;
        const double Top = Plan.WallHeight + 17.;
        for (const double Offset : {-82., 82.})
            House.Block(Finish::Timber, {X + Offset, Y}, Top, {15., 132., 17.});
        for (int32 Strip = 0; Strip < 6; ++Strip)
            House.Block(Strip % 3 == 2 ? Finish::RoofLight : Finish::Reed,
                {X, Y + 21. * (Strip - 2.5)}, Top + 16., {182., 20., 4.});
    }

    if (Plan.bUpperRoom)
    {
        const FVector2D Size(.48 * Plan.Size.X, .62 * Plan.Size.Y);
        const FPalaepaphosMasonry Storey{
            Boxes, Height, House.World(Plan.Size * FVector2D(.19, .12)), Plan.Yaw, House.Z + Plan.WallHeight + 16.};
        constexpr double WallHeight = 166.;
        for (const double SideSign : {-1., 1.})
        {
            Facade({Boxes, Height, Storey.World({0., SideSign * (.5 * Size.Y - 26.)}),
                Plan.Yaw + (SideSign > 0. ? 180. : 0.), Storey.Z}, Size.X - 8., WallHeight, Plan.Wall, 2);
            Storey.Block(Plan.Wall, {SideSign * (.5 * Size.X - 23.), 0.}, 0., {40., Size.Y - 44., WallHeight});
        }
        RoofDeck(Storey, Size, WallHeight, false);
    }
}

void Temple(TArray<FPalaepaphosBox>& Boxes, FRegimentFieldScenery::FHeight Height, const FPlot& Plan)
{
    FPalaepaphosMasonry Shrine{Boxes, Height, Plan.Center, Plan.Yaw};
    Shrine.Footing({544., 540.});
    Shrine.Block(Finish::StoneShade, {}, 0., {544., 540., 16.});
    Shrine.Block(Finish::Limestone, {0., 11.}, 16., {522., 518., 15.});
    Shrine.Block(Finish::RoofLight, {0., 22.}, 31., {498., 496., 14.});

    constexpr double Deck = 45.;
    constexpr double Cornice = 337.;
    constexpr double PorchY = -162.;
    for (const double X : {-186., -62., 62., 186.})
    {
        Shrine.Block(Finish::Limestone, {X, PorchY}, Deck, {53., 53., 16.});
        Shrine.Block(Finish::Limestone, {X, PorchY}, Deck + 16., {39., 39., 248.}, 0., true);
        Shrine.Block(Finish::RoofLight, {X, PorchY}, Cornice - 30., {48., 48., 14.}, 0., true);
        Shrine.Block(Finish::Limestone, {X, PorchY}, Cornice - 16., {55., 55., 16.});
    }

    // The shaded doorway opens onto the porch. Two thick flank walls support
    // the roof behind the colonnade.
    const double WallHeight = Cornice - Deck;
    for (const double Side : {-1., 1.})
    {
        Shrine.Block(Finish::Plaster, {Side * 195., 83.}, Deck, {38., 285., WallHeight});
        Shrine.Block(Finish::Limestone, {Side * 130., -46.}, Deck, {135., 39., WallHeight});
        Shrine.Block(Finish::RoofLight, {Side * 65., -69.}, Deck, {19., 21., 209.});
    }
    Shrine.Block(Finish::Plaster, {0., 217.}, Deck, {428., 40., WallHeight});
    Shrine.Block(Finish::Limestone, {0., -46.}, Deck + 208., {126., 43., WallHeight - 208.});
    Shrine.Block(Finish::Shadow, {0., 37.}, Deck, {128., 10., 210.});
    Shrine.Block(Finish::Limestone, {0., 20.}, Cornice, {487., 486., 35.});
    Shrine.Block(Finish::RoofLight, {0., 20.}, Cornice + 35., {509., 502., 15.});

    constexpr double Eaves = Cornice + 50.;
    constexpr double RoofPitch = 24.;
    const double Slope = FMath::Tan(FMath::DegreesToRadians(RoofPitch));
    constexpr double Run = 248.;
    for (int32 Course = 0; Course < 8; ++Course)
    {
        constexpr double Rise = 13.;
        const double Width = 2. * (Run - (Course + 1.) * Rise / Slope);
        for (const double Side : {-1., 1.})
            Shrine.Block(Finish::Limestone, {0., 20. + Side * 238.}, Eaves + Course * Rise, {Width, 24., Rise});
    }
    for (const double Side : {-1., 1.})
        Shrine.Block(Finish::Terracotta, {Side * Run * .5, 20.}, Eaves + Run * .5 * Slope,
            {Run / FMath::Cos(FMath::DegreesToRadians(RoofPitch)), 522., 21.}, 0., false, -Side * RoofPitch);
    Shrine.Block(Finish::RoofLight, {0., 20.}, Eaves + Run * Slope + 12., {33., 527., 17.});
}

void Yard(TArray<FPalaepaphosBox>& Boxes, FRegimentFieldScenery::FHeight Height, const FPlot& House)
{
    const auto YardWorld = [&](FVector2D Point) { return House.Center + Point.GetRotated(House.Yaw); };
    const double HalfWidth = .5 * House.Size.X - 12.;
    const double Near = -.5 * House.Size.Y;
    const double Far = Near - YardDepth;
    // Build the garden enclosure in short level runs that step with the terrace.
    const auto Wall = [&](FVector2D Start, FVector2D End)
    {
        const auto Delta = End - Start;
        const int32 Runs = FMath::CeilToInt(Delta.Size() / 175.);
        const double Span = Delta.Size() / Runs;
        for (int32 Run = 0; Run < Runs; ++Run)
        {
            FPalaepaphosMasonry Section{
                Boxes, Height, YardWorld(Start + Delta * ((Run + .5) / Runs)),
                House.Yaw + FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X))};
            Section.Footing({Span, 36.});
            Section.Block(Finish::Limestone, {}, 0., {Span - 1., 36., 84.});
            Section.Block(Finish::RoofLight, {}, 83., {Span + 1., 42., 15.});
        }
    };
    Wall({-HalfWidth, Near}, {-HalfWidth, Far});
    Wall({HalfWidth, Near}, {HalfWidth, Far});
    Wall({-HalfWidth, Far}, {-152., Far});
    Wall({-25., Far}, {HalfWidth, Far});

    // Reed shade over one end of the courtyard, leaving its central path open.
    const double AwningX = HalfWidth - 116.;
    const double AwningY = Near - 104.;
    FPalaepaphosMasonry Awning{Boxes, Height, YardWorld({AwningX, AwningY}), House.Yaw};
    const auto Range = Awning.ElevationRange({216., 230.});
    Awning.Z = Range.Y;
    const double Extension = Range.Y - Range.X + 25.;
    for (const double X : {-99., 99.})
        for (const double Y : {-104., 104.})
            Awning.Block(Finish::Timber, {X, Y}, -Extension, {12., 12., 207. + Extension});
    for (const double Y : {-105., 101.})
        Awning.Block(Finish::Timber, {0., Y}, 205., {226., 15., 12.});
    for (int32 Run = 0; Run < 8; ++Run)
        Awning.Block(Run % 3 == 0 ? Finish::RoofLight : Finish::Reed, {-98. + 28. * Run, -2.}, 218., {27., 225., 7.});

    const FVector2D Jar = YardWorld({-HalfWidth + 66., Near - 100.});
    for (int32 Index = 0; Index < 3; ++Index)
    {
        const double Scale = 1. - .18 * Index;
        const FVector2D Point = Jar + FVector2D(36. * Index, -27. * Index).GetRotated(House.Yaw);
        FPalaepaphosMasonry Vessel{Boxes, Height, Point, House.Yaw, Height(Point) - 5.};
        Vessel.Block(Finish::Terracotta, {}, 0., FVector(53., 53., 55.) * Scale, 0., true);
        Vessel.Block(Finish::ClayPlaster, {}, 54. * Scale, FVector(34., 34., 12.) * Scale, 0., true);
        Vessel.Block(Finish::Shadow, {}, 65. * Scale, FVector(20., 20., 2.) * Scale, 0., true);
    }
}
TArray<FPlot> RearPlots(battle::MarchField Field)
{
    TArray<FPlot> Plots;
    for (const auto& Bounds : battle::MarchPalaepaphosHouses(Field))
    {
        const FVector2D Center(50. * (Bounds.min_x + Bounds.max_x), 50. * (Bounds.min_y + Bounds.max_y));
        const FVector2D Size(100. * (Bounds.max_x - Bounds.min_x), 100. * (Bounds.max_y - Bounds.min_y));
        const bool bFarSide = Bounds.min_y > 0.f;
        const bool bWest = Bounds.max_x - Bounds.min_x < 8.f;
        const bool bLarge = Size.X > 790.;
        Plots.Add({Center, Size, bFarSide ? 0. : 180., bWest ? 278. : 319.,
            bWest ? Finish::ClayPlaster : Finish::Plaster, bLarge});
    }
    return Plots;
}
} // namespace

TArray<FPalaepaphosBox> BuildPalaepaphosRearHouses(battle::MarchField Field, FRegimentFieldScenery::FHeight Height)
{
    TArray<FPalaepaphosBox> Boxes;
    for (const FPlot& Plan : RearPlots(Field))
        Dwelling(Boxes, Height, Plan);
    return Boxes;
}

TArray<FPalaepaphosBox> BuildPalaepaphosGatePiers(const battle::MarchFortress& Fort)
{
    TArray<FPalaepaphosBox> Boxes;
    const double DepthScale = Fort.wall_half_thickness / .8;
    const double HeightScale = Fort.walk_height / 4.8;
    const auto Gate = battle::MarchFortressGatehouse(Fort);
    const double OuterFace = 100. * Gate.min_x;
    const double Ground = 100. * Fort.center.z;
    for (const auto& Pier : battle::MarchFortressGatePiers(Fort))
    {
        const double Y = 50. * (Pier.min_y + Pier.max_y);
        const auto Stone = [&](Finish Surface, double BehindFace, double Depth, double Width,
                               double Base, double Height)
        {
            Boxes.Add({Surface, {OuterFace + (BehindFace + .5 * Depth) * DepthScale, Y,
                                Ground + (Base + .5 * Height) * HeightScale},
                       {Depth * DepthScale, Width * DepthScale, Height * HeightScale}, 0.});
        };
        // Plate 85 shows the gate as two vertical masses. The cooked gate has
        // a shared roof; keep it, and articulate its cheeks below the cornice.
        // All of this stonework remains in the piers after the gate opens.
        Stone(Finish::StoneShade, 5., 74., 84., 0., 628.);
        for (int32 Course = 0; Course < 12; ++Course)
            Stone(Course % 4 == 2 ? Finish::RoofLight : Finish::Limestone,
                Course < 2 ? 1. : 3., 72., Course < 2 ? 96. : 88., 1. + 52. * Course, 50.);
        Stone(Finish::Limestone, 1., 79., 100., 625., 19.);
    }
    return Boxes;
}

namespace
{
TArray<FPlot> ExteriorPlots(FVector2D Half)
{
    TArray<FPlot> Plots;
    // The street behind the garrison broadens into two small quarters, divided
    // by the continuation of the open east-west lane through the playable town.
    const FPlot East[] = {
        {{ 760., -4280.}, {700., 610.},   -7., 315., Finish::Plaster, true},
        {{1690., -3940.}, {692., 498.},    6., 269., Finish::ClayPlaster},
        {{2690., -4660.}, {763., 570.},   12., 284., Finish::Plaster},
        {{3580., -3730.}, {570., 575.},  175., 337., Finish::Plaster, false, false, true},
        {{ 920., -2020.}, {810., 570.},  174., 290., Finish::ClayPlaster},
        {{1950., -1740.}, {718., 522.},  174., 323., Finish::Plaster, true},
        {{2840., -2240.}, {590., 512.}, -165., 272., Finish::ClayPlaster},
        {{ 850.,  1960.}, {795., 608.},    8., 317., Finish::Plaster, true},
        {{1730.,  2450.}, {686., 524.},    8., 282., Finish::ClayPlaster},
        {{2710.,  2040.}, {742., 576.},   -6., 300., Finish::Plaster},
        {{3800.,  2820.}, {935., 674.},  183., 327., Finish::ClayPlaster, true},
        {{ 960.,  4480.}, {768., 633.},  182., 306., Finish::ClayPlaster},
        {{2040.,  4210.}, {882., 622.},  186., 330., Finish::Plaster, true},
        {{2970.,  4910.}, {662., 586.},  170., 302., Finish::Plaster},
        {{3990.,  4430.}, {794., 568.},   82., 276., Finish::ClayPlaster},
        {{4780.,  5470.}, {638., 507.},   93., 256., Finish::Plaster},
    };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(East); ++Index)
    {
        FPlot Plan = East[Index];
        Plan.Center.X += Half.X;
        Plan.bYard = !Plan.bTemple && (Index % 3 != 1 || Index == 4 || Index == 7);
        Plots.Add(Plan);
    }

    const FPlot North[] = {
        {{-4790.,  970.}, {626., 491.}, 143., 275., Finish::ClayPlaster},
        {{-3870.,  760.}, {712., 571.}, 161., 320., Finish::Plaster, true},
        {{-2840.,  930.}, {867., 633.}, 162., 307., Finish::Plaster},
        {{-1730., 1270.}, {648., 594.}, 167., 292., Finish::ClayPlaster},
        {{ -640., 1570.}, {915., 633.}, 165., 347., Finish::Plaster, true},
        {{-4300., 2390.}, {749., 584.}, -14., 293., Finish::Plaster},
        {{-3060., 2560.}, {858., 608.}, -11., 311., Finish::ClayPlaster, true},
        {{-2010., 2790.}, {686., 581.},   6., 278., Finish::Plaster},
        {{ -810., 3170.}, {813., 633.},   1., 297., Finish::ClayPlaster},
        {{  280., 2680.}, {720., 570.},  17., 284., Finish::Plaster},
    };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(North); ++Index)
    {
        FPlot Plan = North[Index];
        Plan.Center += Half;
        Plan.bYard = Index % 3 == 1;
        Plots.Add(Plan);
    }
    return Plots;
}

bool OccupiesPlot(const FPlot& Plan, const FVector2D& Point, double Radius)
{
    const FVector2D Local = (Point - Plan.Center).GetRotated(-Plan.Yaw);
    const FVector2D Half = Plan.Size * .5;
    const double CourtFront = -Half.Y - (Plan.bYard ? YardDepth : 0.);
    if (FMath::Abs(Local.X) < Half.X + Radius && Local.Y > CourtFront - Radius && Local.Y < Half.Y + Radius)
        return true;
    const double EntryX = Plan.bYard ? -88.5 : -.13 * (Plan.Size.X - 24.);
    return Local.Y <= CourtFront && Local.Y > CourtFront - 220. - Radius &&
        FMath::Abs(Local.X - EntryX) < 70. + Radius;
}
} // namespace

TArray<FPalaepaphosBox> BuildPalaepaphosExteriorSettlement(FVector2D Half, FRegimentFieldScenery::FHeight Height)
{
    TArray<FPalaepaphosBox> Boxes;
    for (const FPlot& Plan : ExteriorPlots(Half))
    {
        if (Plan.bTemple)
        {
            Temple(Boxes, Height, Plan);
            continue;
        }
        Dwelling(Boxes, Height, Plan);
        if (Plan.bYard)
            Yard(Boxes, Height, Plan);
    }
    return Boxes;
}

void AddPalaepaphosDressing(FRegimentFieldScenery& Scenery, battle::MarchField Field,
    std::span<const battle::Obstacle> Areas, FRegimentFieldScenery::FHeight Height, bool bExterior)
{
    using Feature = battle::TerrainFeature;
    const FVector2D Half(100. * Field.HalfWidth(), 100. * Field.HalfHeight());
    const auto Fort = battle::MarchFortressLayout(Field, battle::MarchTerrain::Palaepaphos);
    auto Roads = BuildPalaepaphosApproachTracks(Areas);
    Roads.Append(BuildPalaepaphosCivicLanes(Field, Fort));
    const auto Rear = RearPlots(Field);
    const auto Exterior = ExteriorPlots(Half);
    const auto IsClear = [&](const FVector2D& Point, double Radius)
    {
        const bool bOutside = FMath::Abs(Point.X) >= Half.X || FMath::Abs(Point.Y) >= Half.Y;
        if (bOutside != bExterior)
            return false;
        const auto Occupies = [&](const FPlot& Plan) { return OccupiesPlot(Plan, Point, Radius); };
        if (Rear.ContainsByPredicate(Occupies) || Exterior.ContainsByPredicate(Occupies))
            return false;
        if (std::ranges::any_of(Areas, [&](const battle::Obstacle& Area)
        {
            const auto Type = Area.feature;
            return (Type == Feature::Barrier || Type == Feature::StoneWall ||
                    Type == Feature::RedoubtRamp || Type == Feature::RedoubtBank) &&
                Point.X > 100. * Area.min_x - Radius && Point.X < 100. * Area.max_x + Radius &&
                Point.Y > 100. * Area.min_y - Radius && Point.Y < 100. * Area.max_y + Radius;
        }))
            return false;
        return !Roads.ContainsByPredicate([&](const FPalaepaphosRoadSection& Road)
        {
            const FVector2D Start = Road.Start * 100.;
            const FVector2D Delta = (Road.End - Road.Start) * 100.;
            const double Progress = FMath::Clamp(FVector2D::DotProduct(Point - Start, Delta) / Delta.SizeSquared(),
                0., 1.);
            return FVector2D::DistSquared(Point, Start + Delta * Progress) <
                FMath::Square(100. * Road.HalfWidth + Radius);
        });
    };

    FRandomStream Garden(bExterior ? 15619 : 25601);
    TArray<FVector2D> Shrubs;
    for (const FPlot& Plan : bExterior ? Exterior : Rear)
    {
        const FVector2D Wall = Plan.Size * .5;
        const auto Plant = [&](const FVector2D& Offset, double Scale)
        {
            const FVector2D Point = Plan.Center + Offset.GetRotated(Plan.Yaw);
            if (!IsClear(Point, 114. * Scale) || Shrubs.ContainsByPredicate([&](const FVector2D& Other)
                { return FVector2D::DistSquared(Other, Point) < FMath::Square(175.); }))
                return;
            Shrubs.Add(Point);
            Scenery.PlaceDecoration(TEXT("DryThorn"), FVector(Point, Height(Point) - 3.),
                Garden.FRandRange(-180.f, 180.f), FVector(Scale));
        };
        for (const double Side : {-1., 1.})
        {
            Plant({Side * (Wall.X + Garden.FRandRange(143.f, 188.f)), Wall.Y * Garden.FRandRange(-.55f, .52f)},
                Garden.FRandRange(.88f, 1.22f));
            Plant({Side * Wall.X * Garden.FRandRange(.35f, .85f), Wall.Y + Garden.FRandRange(125.f, 194.f)},
                Garden.FRandRange(.78f, 1.08f));
        }
    }

    FRandomStream Gravel(63019);
    TArray<FVector2D> Stones;
    for (const auto& Road : Roads)
    {
        const FVector2D Delta = (Road.End - Road.Start) * 100.;
        const double Length = Delta.Size();
        const FVector2D Side(-Delta.Y / Length, Delta.X / Length);
        const int32 Count = FMath::Max(1, FMath::RoundToInt(Length / 435.));
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const double Along = (Index + Gravel.FRandRange(.15f, .86f)) / Count;
            const double Scale = Gravel.FRandRange(.76f, 1.22f);
            const double Shoulder = 100. * Road.HalfWidth + Gravel.FRandRange(96.f, 164.f);
            const double Sign = Gravel.RandRange(0, 1) ? 1. : -1.;
            const FVector2D Point = Road.Start * 100. + Delta * Along + Side * (Sign * Shoulder);
            const FName Mesh = Gravel.RandRange(0, 3) ? TEXT("FieldFlints") : TEXT("ShaleChips");
            const double Yaw = Gravel.FRandRange(-180.f, 180.f);
            if (!IsClear(Point, 70. * Scale) || Stones.ContainsByPredicate([&](const FVector2D& Other)
                { return FVector2D::DistSquared(Other, Point) < FMath::Square(110.); }))
                continue;
            Stones.Add(Point);
            Scenery.PlaceDecoration(Mesh, FVector(Point, Height(Point) - 2.), Yaw, FVector(Scale));
        }
    }
}
