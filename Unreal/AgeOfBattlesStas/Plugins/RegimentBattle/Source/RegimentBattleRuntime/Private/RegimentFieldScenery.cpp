#include "RegimentFieldScenery.h"
#include "RegimentMergon.h"
#include "RegimentHillPresentation.h"
#include "battle/FortressSiege.h"
#include <algorithm>

namespace
{
using Map = battle::MarchTerrain;
using Feature = battle::TerrainFeature;

void PlaceRun(FRegimentFieldScenery& Layout, FName Middle, FName Tip, FVector2D Center, bool AlongX, double Length,
              double PartLength, FVector CrossScale, FRegimentFieldScenery::FHeight Height, double OffsetZ = 0.,
              bool StartTip = true, bool EndTip = true)
{
    const int32 Count = FMath::Clamp(FMath::RoundToInt(Length / PartLength), 1, 150);
    const double Span = Length / Count;
    const FVector2D Direction = AlongX ? FVector2D(1, 0) : FVector2D(0, 1);
    for (int32 I = 0; I < Count; ++I)
    {
        const bool Reverse = StartTip && I == 0 && Count > 1 && !Tip.IsNone();
        const bool End = !Tip.IsNone() && (Reverse || (EndTip && I == Count - 1)) && Count >= 3;
        const double ModelLength = End && Tip == TEXT("DitchEnd") ? 400. : PartLength;
        const FVector2D P = Center + Direction * ((I + .5) * Span - .5 * Length);
        const FVector2D Half = Direction * (.5 * Span);
        const double A = Height(P - Half), B = Height(P + Half);
        const FVector Axis(Direction, (B - A) / Span);
        const FRotator Rotation = (End && Reverse ? -Axis : Axis).Rotation();
        Layout.Instances.FindOrAdd(End ? Tip : Middle)
            .Emplace(Rotation, FVector(P, (A + B) * .5 + OffsetZ),
                     FVector(Span * Axis.Length() / ModelLength, CrossScale.Y, CrossScale.Z));
    }
}

void EarthworkRevetment(FRegimentFieldScenery& Layout, const battle::Obstacle& Area,
    std::span<const battle::Obstacle> Areas, FVector2D Center, FVector2D Size,
    FRegimentFieldScenery::FHeight Height, bool bWeathered)
{
    const bool bAlongX = Area.feature == Feature::RedoubtBank && Size.X > Size.Y;
    FVector2D Inward(1.0, 0.0);
    if (bAlongX)
    {
        const bool bInteriorNorth = std::ranges::any_of(Areas, [&](const auto& Court)
        {
            return Court.feature == Feature::RedoubtInterior && FMath::IsNearlyEqual(Court.min_y, Area.max_y) &&
                Court.min_x < Area.max_x && Court.max_x > Area.min_x;
        });
        Inward = FVector2D(0.0, bInteriorNorth ? 1.0 : -1.0);
    }

    const double Length = bAlongX ? Size.X : Size.Y;
    const double Width = bAlongX ? Size.Y : Size.X;
    const double EndClearance = FMath::Min(135.0, .16 * Length);
    const double StartClearance = bAlongX ? FMath::Min(510.0, .23 * Length) : EndClearance;
    const double Run = Length - StartClearance - EndClearance;
    const int32 Count = FMath::Clamp(FMath::RoundToInt(Run / 390.0), 1, 120);
    const double Span = Run / Count;
    const double Yaw = bAlongX ? (Inward.Y > 0.0 ? 180.0 : 0.0) : 90.0;
    const FVector2D Axis = bAlongX ? FVector2D(1.0, 0.0) : FVector2D(0.0, 1.0);
    FRandomStream Random(GetTypeHash(Center));
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const double Along = -.5 * Length + StartClearance + (Index + .5) * Span;
        const double Across = Width * Random.FRandRange(.285f, .315f);
        const FVector2D At = Center + Axis * Along + Inward * Across;
        const double Soil = Height(At) + RegimentEarthworkHeightCm(Area, At.X, At.Y);
        const double SetIn = Random.FRandRange(25.f, 33.f);
        const double Scale = Random.FRandRange(.66f, .77f);
        if (!bWeathered || Index % 7 != 2)
            Layout.PlaceDecoration(TEXT("TimberRail"), FVector(At, Soil - SetIn), Yaw + Random.FRandRange(-1.1f, 1.1f),
                {Span * Random.FRandRange(.94f, .985f) / 400.0, 1.0, bWeathered ? .74 * Scale : Scale});
    }
}

void DressUmbrelstadt(FRegimentFieldScenery& Layout, const FMergonFortress& Fort,
    FRegimentFieldScenery::FHeight Height)
{
    using Module = EMergonFortModule;
    using Kit = FMergonFortress;
    constexpr double WallDeck = 480.;
    constexpr double CellCm = 100. * Kit::Cell;
    for (const auto& Piece : Fort.Modules)
    {
        const FVector2D Center = 100. * FVector2D(Piece.Center);
        const FVector Position(Center, Piece.BaseCm);
        switch (Piece.Kind)
        {
        case Module::Tower:
        case Module::TowerEnd:
        case Module::TowerStraight:
        case Module::TowerTee:
        {
            const FName Mesh = Piece.Kind == Module::TowerEnd ? TEXT("AntiqueFortress/FortTowerHighEnd") :
                Piece.Kind == Module::TowerStraight ? TEXT("AntiqueFortress/FortTowerHighStraight") :
                Piece.Kind == Module::TowerTee ? TEXT("AntiqueFortress/FortTowerHighTee") : TEXT("AntiqueFortress/FortTowerHigh");
            Layout.PlaceDecoration(Mesh, Position, Piece.Yaw);
            break;
        }
        case Module::Platform:
        {
            const auto Parapets = [&](FVector2D Out, double Yaw, double Trim)
            {
                const auto Edge = Center + Out * (50. * Piece.Length - 26.);
                const FVector2D Along(-Out.Y, Out.X);
                for (double Side : {-1., 1.})
                {
                    const auto At = Edge + Along * (.5 * Side * (CellCm - Trim));
                    // The stone body buries each stock wall up to its battlements.
                    Layout.PlaceDecoration(TEXT("AntiqueFortress/FortWall"),
                        FVector(At, Position.Z - WallDeck - 1.), Yaw, {(CellCm - Trim) / CellCm, .30, 1.});
                }
            };
            Parapets({0., -1.}, 180., 0.);
            Parapets({1., 0.}, -90., 49.);
            Parapets({0., 1.}, 0., 0.);
            Parapets({-1., 0.}, 90., 49.);
            break;
        }
        case Module::RoundTower:
        {
            const double Scale = Kit::RoundRadius / 2.5;
            const bool bHigh = Position.Z > Kit::UpperCourtCm;
            Layout.PlaceDecoration(bHigh ? TEXT("RoyalCastle/TowerRoundHigh") : TEXT("RoyalCastle/TowerRound"),
                Position, 0., {Scale, Scale, 1.});
            // The kit's two sockets face -X and -Y. Close the arch cuts with ashlar at their springing level.
            for (const FVector2D Out : {FVector2D(-1., 0.), FVector2D(0., -1.)})
                Layout.PlaceDecoration(TEXT("AntiqueFortress/FortWallPlain"),
                    Position + FVector(238. * Scale * Out, bHigh ? 713. : 473.), Out.X != 0. ? 90. : 0.,
                    {.386 * Scale, .18, .51});
            break;
        }
        case Module::Wall:
        {
            const FName Mesh = Piece.BaseCm == 0. ? TEXT("AntiqueFortress/FortWall") : TEXT("AntiqueFortress/FortWallHigh");
            for (const auto& Section : Fort.WallSections(Piece))
                Layout.PlaceDecoration(Mesh, Section.Center, Piece.Yaw, {Section.LengthCm / CellCm, 1., 1.});
            break;
        }
        case Module::Arch:
            Layout.PlaceDecoration(TEXT("AntiqueFortress/FortWalkBridge"), Position, Piece.Yaw,
                {Piece.Length / Kit::Cell, 1., 1.});
            break;
        case Module::GateTower:
            Layout.OpenFortressGatehouse.Emplace(FRotator(0., Piece.Yaw, 0.),
                FVector(Center, 100. * Kit::GateFloor), FVector(Kit::GateWidthScale, Kit::GateDepthScale, 1.));
            break;
        case Module::LowerGateTower:
        {
            const FVector Pivot(Center, 100. * Kit::GateFloor);
            Layout.OpenLowerGatehouse.Emplace(FRotator(0., Piece.Yaw, 0.), Pivot,
                FVector(Kit::GateWidthScale, Kit::GateDepthScale, 1.));
            break;
        }
        case Module::WoodenBridge:
        {
            // The fixed spans meet the stock gatehouse drawbridge at its open deck height.
            constexpr double Ramp = 120.;
            constexpr double DeckTop = Kit::DeckCm;
            constexpr double Base = -24.;
            constexpr double HeightScale = (DeckTop - Base) / 102.5;
            const double Start = Center.X - 50. * Piece.Length;
            const double Span = (100. * Piece.Length - Ramp) / 2.;
            const double Width = Kit::BridgeWidth / 3.85;
            const auto At = [&](double X) { return FVector(X, Center.Y, Base); };
            Layout.PlaceDecoration(TEXT("BridgeApproach"), At(Start + .5 * Ramp), 0.,
                {Ramp / 400., Width, HeightScale});
            for (int32 Index = 0; Index < 2; ++Index)
                Layout.PlaceDecoration(TEXT("BridgeSpan"), At(Start + Ramp + (Index + .5) * Span), 0.,
                    {Span / 400., Width, HeightScale});
            for (double X : {Start + Ramp + Span, Center.X + 50. * Piece.Length + 102.})
            {
                constexpr double BentTop = 83.;
                constexpr double BentBottom = -155.;
                const double Feet = FMath::Min(Height({X, Center.Y - 160. * Width}),
                    Height({X, Center.Y + 160. * Width})) - 38.;
                const double Cap = DeckTop - 14.;
                const double Scale = (Cap - Feet) / (BentTop - BentBottom);
                Layout.PlaceDecoration(TEXT("BridgeSupport"), {X, Center.Y, Cap - BentTop * Scale}, 0.,
                    {1., Width, Scale});
            }
            break;
        }
        }
    }
    for (const auto& Arch : Fort.RiverCrossings)
        Layout.PlaceDecoration(TEXT("AntiqueFortress/FortWalkBridge"), FVector(100. * Arch.Center, Arch.BaseCm),
            90., {Arch.Span / Kit::Cell, Arch.Depth / Kit::ArchDepth, Arch.HeightScale()});
}

void DressUmbrelstadtRavines(FRegimentFieldScenery& Layout, const FMergonFortress& Fort,
    FRegimentFieldScenery::FHeight Height)
{
    FRandomStream Random(5814);
    const auto ClearOfPortals = [](const FVector2D& At)
    {
        return At.X < 3200. || At.X > 5800. || FMath::Abs(At.Y - 2000.) > 465.;
    };
    for (const bool bRightBank : {true, false})
    {
        const double Side = bRightBank ? 1. : -1.;
        for (int32 Index = 4; Index < Fort.River.Num() - 3; Index += Random.RandRange(4, 8))
        {
            const auto& Section = Fort.River[Index];
            if (Section.Center.Y < -51. || Section.Center.X > 79. ||
                (Section.Center.X < 23. && FMath::Abs(Section.Center.Y) < 5.8))
                continue;
            const FVector2D Flow = Fort.RiverDirection(Index);
            const FVector2D Out = Side * FVector2D(-Flow.Y, Flow.X);
            const double Width = bRightBank ? Section.RightBank : Section.LeftBank;
            const FVector2D Bank = 100. * (Section.Center + Random.FRandRange(.82f, .97f) * Width * Out);
            if (!ClearOfPortals(Bank))
                continue;
            const bool bCrest = Random.FRand() < .72f;
            const double Toe = FMath::Lerp(Section.BedWidth, Width, .17);
            const FVector2D Stone = bCrest ? Bank + 155. * Out : 100. * (Section.Center + Toe * Out);
            const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(Flow.Y, Flow.X));
            const FName Rock = Random.FRand() < .72f ? TEXT("CliffLedge") : TEXT("CliffCorner");
            const double RockYaw = Yaw + Random.FRandRange(-14.f, 14.f);
            const FVector Scale{Random.FRandRange(.34f, .55f), Random.FRandRange(.27f, .40f),
                Random.FRandRange(.31f, .47f)};
            double Low = Height(Stone), High = Low;
            for (const FVector2D& Edge : {75. * Out, -75. * Out, 125. * Flow, -125. * Flow})
            {
                const double Z = Height(Stone + Edge);
                Low = FMath::Min(Low, Z);
                High = FMath::Max(High, Z);
            }
            if (ClearOfPortals(Stone) && High - Low < (bCrest ? 52. : 120.))
            {
                // Support the footprint on a shelf or the bed at the toe.
                // The steep face between them stays clear of individual blocks.
                const FVector At(Stone, Low - 24.);
                if (bCrest)
                    Layout.PlaceDecoration(Rock, At, RockYaw, Scale);
                else
                    Layout.PlaceDecoration(TEXT("FieldBoulder"), At, RockYaw, Scale * FVector(2.4, 2.1, 3.8));
            }
            if (Random.FRand() < .65f)
            {
                const FVector2D Crown = 100. * (Section.Center + Random.FRandRange(1.02f, 1.18f) * Width * Out) +
                    Random.FRandRange(-110.f, 140.f) * Flow;
                Layout.PlaceDecoration(TEXT("HazelShrub"), FVector(Crown, Height(Crown) - 12.),
                    Random.FRandRange(-180.f, 180.f), FVector(Random.FRandRange(.55f, .86f)));
            }
        }
    }
    for (const auto& Ravine : Fort.Ravines)
    {
        const float AxisYaw = Ravine.bAlongX ? 0.f : 90.f;
        const bool bLowerMoat = &Ravine == &Fort.Ravines[1];
        for (float Along = Ravine.Sections[0].Along + 2.7f; Along < Ravine.Sections.Last().Along - 1.6f;
             Along += Random.FRandRange(3.9f, 5.2f))
        {
            const auto Section = Ravine.Profile(Along);
            if (Section.Depth < 1.7f || (bLowerMoat && FMath::Abs(Along - Fort.LowerGate.Y) < 4.0f))
                continue;
            const auto At = [&](float Fraction)
            {
                return 100. * FVector2D(Ravine.Point(Along, FMath::Lerp(Section.NearCrest, Section.FarCrest, Fraction)));
            };
            const FVector2D Talus = At(Random.FRandRange(.39f, .65f));
            if (!ClearOfPortals(Talus) || Fort.RiverHeightCm(Talus) < -100.)
                continue;
            for (float Fraction : {.15f, .86f})
            {
                const FVector2D P = At(Fraction);
                const bool bCorner = Random.FRand() > .52f;
                const double Yaw = AxisYaw + Random.FRandRange(-17.f, 18.f);
                const FVector Scale{Random.FRandRange(.59f, .92f), Random.FRandRange(.61f, .89f),
                    Section.Depth * (bCorner ? .183f : .224f)};
                if (ClearOfPortals(P) && Fort.RiverHeightCm(P) > -70.)
                    Layout.PlaceDecoration(bCorner ? TEXT("CliffCorner") : TEXT("CliffLedge"),
                        FVector(P, -100. * Section.Depth - 24.), Yaw, Scale);
            }
            Layout.PlaceDecoration(TEXT("FieldBoulder"), FVector(Talus, Height(Talus) - 16.),
                Random.FRandRange(-180.f, 180.f), FVector(Random.FRandRange(1.0f, 2.4f)));
            const FVector2D Soil = At(Random.FRandRange(.12f, .20f));
            Layout.PlaceDecoration(TEXT("HazelShrub"), FVector(Soil, Height(Soil) - 12.),
                Random.FRandRange(-180.f, 180.f), FVector(Random.FRandRange(.65f, 1.08f)));
        }
    }

    // Broadleaf stands sit on the toes outside the approach and below the outer rampart.
    for (const FVector2D P : {FVector2D(550., -1900.), FVector2D(2690., -2230.),
            FVector2D(1350., 1810.), FVector2D(1900., 2500.),
            FVector2D(2830., -1090.), FVector2D(3500., -1160.), FVector2D(4150., -1350.),
            FVector2D(4660., -1080.), FVector2D(5210., -1310.), FVector2D(6610., 3140.)})
    {
        const double Scale = P.X < 2050. && P.Y > 0. ? Random.FRandRange(.56f, .72f) : Random.FRandRange(.76f, 1.0f);
        Layout.PlaceDecoration(TEXT("WoodEdgeSparse"), FVector(P, Height(P) - 27.),
            Random.FRandRange(-14.f, 14.f), FVector(Scale, Scale, Scale * 1.42));
    }

    for (int32 Index = 0; Index < 86; ++Index)
    {
        const auto& Ravine = Fort.Ravines[Index % Fort.Ravines.Num()];
        const float Along = Random.FRandRange(Ravine.Sections[0].Along, Ravine.Sections.Last().Along);
        const auto Section = Ravine.Profile(Along);
        if (Section.Depth < .5f ||
            (&Ravine == &Fort.Ravines[1] && FMath::Abs(Along - Fort.LowerGate.Y) < 2.75f))
            continue;
        const float Across = Index % 3 == 0 ? Section.FarCrest + Random.FRandRange(.17f, .67f) :
            Section.NearCrest - Random.FRandRange(.12f, .75f);
        const FVector2D P = 100. * FVector2D(Ravine.Point(Along, Across));
        if (!ClearOfPortals(P) || Fort.RiverHeightCm(P) < -100.)
            continue;
        Layout.PlaceDecoration(TEXT("MeadowTuft"), FVector(P, Height(P) - 3.),
            Random.FRandRange(-180.f, 180.f), FVector(Random.FRandRange(.67f, 1.1f)));
    }
}

void Farm(FRegimentFieldScenery& Layout, FVector2D P, FVector2D Size, FRegimentFieldScenery::FHeight Height, bool Barn,
          FName Roof)
{
    const double Yaw = Size.Y > Size.X ? 90. : 0.;
    const double Long = FMath::Max(Size.X, Size.Y), Short = FMath::Min(Size.X, Size.Y);
    const FVector ShellScale(Long / (Barn ? 800. : 620.), Short / (Barn ? 470. : 445.), 1.);
    double Low = Height(P), High = Low;
    for (double X : {-.5, 0., .5})
        for (double Y : {-.5, 0., .5})
        {
            const double Sample = Height(P + FVector2D(X * Size.X, Y * Size.Y));
            Low = FMath::Min(Low, Sample);
            High = FMath::Max(High, Sample);
        }
    const double Z = High + 13.;
    Layout.Place(TEXT("FarmPlinth"), FVector(P, Z), Yaw,
                 {(Long + 10.) / 620., (Short + 10.) / 445., (Z - Low + 15.) / 100.});
    Layout.Place(Barn ? TEXT("Barn") : TEXT("Farmhouse"), FVector(P, Z), Yaw, ShellScale);
    // All three interchangeable roofs share the barn's deck; the house has a narrower shell.
    Layout.Place(Roof, FVector(P, Z + (Barn ? 295. : 365.)), Yaw, {Long / 800., Short / 470., 1.});
}
} // namespace

void FRegimentFieldScenery::PlaceDecoration(FName Mesh, const FVector& Position, double Yaw, FVector Scale)
{
    Instances.FindOrAdd(Mesh).Emplace(FRotator(0, Yaw, 0), Position, Scale);
}

void FRegimentFieldScenery::Place(FName Mesh, const FVector& Position, double Yaw, FVector Scale)
{
    const FTransform Transform(FRotator(0, Yaw, 0), Position, Scale);
    Instances.FindOrAdd(Mesh).Add(Transform);
    if (Mesh == TEXT("HazelShrub") || Mesh == TEXT("DryThorn") || Mesh == TEXT("BankWillow"))
        AddCover(Position, 65. * Scale.X);
    else if (Mesh == TEXT("FieldBoulder"))
        AddCover(Position, 95. * Scale.X);
    // Trunk pivots within the compound grove FBXs, in imported local centimetres.
    else if (Mesh == TEXT("WoodEdgeSparse") || Mesh == TEXT("WoodEdgeOpening") || Mesh == TEXT("WoodEdgeDense"))
    {
        const auto Trunk = [&](double X, double Y) { AddCover(Transform.TransformPosition({X, Y, 0.}), 26. * Scale.X); };
        if (Mesh == TEXT("WoodEdgeDense"))
        {
            Trunk(-300, 40); Trunk(-165, -135); Trunk(65, 45); Trunk(290, -85);
        }
        else if (Mesh == TEXT("WoodEdgeOpening"))
        {
            Trunk(-330, -35); Trunk(330, -115);
        }
        else
        {
            Trunk(-250, -65); Trunk(190, 45);
        }
    }
}

void FRegimentFieldScenery::AddCover(const FVector& Position, double RadiusCm)
{
    ScreenCover.push_back({{float(Position.X / 100.), float(Position.Y / 100.), 0.f}, float(RadiusCm / 100.)});
}

void FRegimentFieldScenery::Mergon(const FMergonLayout& Layout, Map Terrain,
    std::span<const battle::Obstacle> Areas, FHeight Height)
{
    const auto Floor = [&](const FVector2D& At) { return FVector(At, Height(At)); };
    for (const auto& Piece : Layout.Pieces)
    {
        const auto& Area = Piece.Area;
        const FVector2D Min(100. * Area.min_x, 100. * Area.min_y);
        const FVector2D Max(100. * Area.max_x, 100. * Area.max_y);
        const FVector2D Center = (Min + Max) * .5;
        const FVector2D Size = Max - Min;
        const bool bAlongX = Size.X >= Size.Y;
        switch (Piece.Structure)
        {
        case EMergonStructure::CampPalisade:
        {
            constexpr double ModuleLength = 400.;
            const double CountAlong = bAlongX ? Size.X : Size.Y;
            const double Width = bAlongX ? Size.Y : Size.X;
            const int32 Count = FMath::Max(1, FMath::RoundToInt(CountAlong / ModuleLength));
            const double Step = CountAlong / Count;
            const double Yaw = bAlongX ? 0. : 90.;
            const FVector Scale(Step / ModuleLength, Width / 100., 1.65);
            for (int32 Index = 0; Index < Count; ++Index)
            {
                FVector2D At = Center;
                (bAlongX ? At.X : At.Y) = (bAlongX ? Min.X : Min.Y) + (Index + .5) * Step;
                PlaceDecoration(TEXT("TimberRail"), Floor(At), Yaw, Scale);
            }
            break;
        }
        case EMergonStructure::None:
            if (Area.feature == Feature::Forest)
            {
                const int32 Columns = FMath::Max(1, FMath::RoundToInt(Size.X / 780.));
                const int32 Rows = FMath::Max(1, FMath::RoundToInt(Size.Y / 780.));
                const FVector2D Cell(Size.X / Columns, Size.Y / Rows);
                FRandomStream Random(GetTypeHash(Center));
                for (int32 Row = 0; Row < Rows; ++Row)
                    for (int32 Column = 0; Column < Columns; ++Column)
                    {
                        const FVector2D At = Min + Cell * FVector2D(Column + Random.FRandRange(.34f, .66f),
                            Row + Random.FRandRange(.34f, .66f));
                        const FName Mesh = (Column + 2 * Row) % 5 == 4 ? TEXT("WoodEdgeSparse") : TEXT("WoodEdgeDense");
                        const double Yaw = Random.FRandRange(-165.f, 165.f);
                        const double Scale = Random.FRandRange(.68f, .96f);
                        PlaceDecoration(Mesh, Floor(At), Yaw, FVector(Scale));
                    }
            }
            else if (const auto Shared = std::ranges::find(Areas, Area); Shared != Areas.end())
                TerrainArea(Terrain, *Shared, Areas, Height);
            break;
        }
    }

    if (Layout.Fortress)
    {
        DressUmbrelstadt(*this, *Layout.Fortress, Height);
        DressUmbrelstadtRavines(*this, *Layout.Fortress, Height);
    }
    if (!Layout.Landmark)
        return;
    const FVector2D At(100. * Layout.Landmark->x, 100. * Layout.Landmark->y);
    switch (Layout.LandmarkKind)
    {
    case EMergonLandmark::Relic:
    {
        // Move south of the road while keeping the relic in reach of the objective circle.
        const FVector2D Site = At + FVector2D(0., -920.);
        RelicPlinthTop = Floor(Site) + FVector(0., 0., 55.);
        PlaceDecoration(TEXT("FarmPlinth"), *RelicPlinthTop, 0., {.38, .48, .55});
        for (const FVector2D& Edge : {FVector2D(-285., 20.), FVector2D(200., -115.), FVector2D(325., 10.)})
            PlaceDecoration(TEXT("FieldBoulder"), Floor(Site + Edge), Edge.X * .2, {.72, .72, 1.2});
        break;
    }
    case EMergonLandmark::Relief:
        // The refuge is behind the rally point, clear of the relief column and the cut-off crossbows.
        Farm(*this, At + FVector2D(400., 2150.), {620., 445.}, Height, false, TEXT("RoofHipped"));
        break;
    case EMergonLandmark::Camp:
        PlaceDecoration(TEXT("Watchtower"), Floor(At + FVector2D(1300., 1100.)), 14., FVector(.92));
        Farm(*this, At + FVector2D(1500., -1780.), {800., 470.}, Height, true, TEXT("RoofSlate"));
        Farm(*this, At + FVector2D(2570., -1230.), {800., 470.}, Height, true, TEXT("RoofSlate"));
        break;
    case EMergonLandmark::None:
        break;
    }
}

void FRegimentFieldScenery::Fortress(const battle::MarchFortress& Fort)
{
    const auto ToCentimetres = [](battle::Vec3 Point) { return FVector(Point.x, Point.y, Point.z) * 100.; };
    const double DepthScale = Fort.wall_half_thickness / .8f;
    const double HeightScale = Fort.walk_height / 4.8;
    const double WallHeightScale = Fort.castle_town ? DepthScale : HeightScale;
    if (Fort.castle_town)
        FortressWallAsset = TEXT("AntiqueFortress/FortWallHigh");
    const auto Segments = battle::MarchFortressSegments(Fort);
    const auto Court = battle::MarchPalaepaphosCourt(Fort);
    if (Court)
        Place(TEXT("AntiqueFortress/FortGateBent"), ToCentimetres(Court->center), 90., FVector(Court->scale));
    // The authored wall segment is 5 m long with its parapet on local +Y.
    for (std::size_t Index = 0; Index < Segments.size(); ++Index)
    {
        // Daykan's streamed town supplies its own outer gatehouses.
        if (Segments[Index].kind == battle::SiegeSegmentKind::OuterGate)
        {
            if (Court)
            {
                FortressOuterGatehouse.Emplace(FRotator(0., 90., 0.),
                    ToCentimetres(Court->Point(-2.5f, -4.95f)),
                    FVector(.81 * Court->scale, Court->scale, Court->scale));
                FortressOuterGateSegment = int32(Index);
            }
            continue;
        }
        const auto& Wall = Segments[Index].bounds;
        const FVector Center(50. * (Wall.min_x + Wall.max_x), 50. * (Wall.min_y + Wall.max_y), 0.);
        if (Segments[Index].kind == battle::SiegeSegmentKind::Gate)
        {
            bSeparateGateMechanism = Court.has_value();
            if (Court)
                FortressGatehouse.Emplace(FRotator(0., 90., 0.), ToCentimetres(Court->Point(2.5f, 5.75f)),
                    FVector(.81 * Court->scale, Court->scale, Court->scale));
            else
                FortressGatehouse.Emplace(FRotator(0., 90., 0.), Center,
                    FVector(DepthScale, DepthScale, WallHeightScale));
            FortressGateSegment = int32(Index);
            continue;
        }
        const bool bAlongX = FMath::IsNearlyEqual(FMath::Abs(Center.Y - 100. * Fort.center.y),
                                                 100. * Fort.half_height, 1.);
        const double Length = bAlongX ? Wall.max_x - Wall.min_x : Wall.max_y - Wall.min_y;
        const double Yaw = bAlongX ? (Center.Y < 100. * Fort.center.y ? 180. : 0.)
            : (Center.X < 100. * Fort.center.x ? 90. : -90.);
        if (Court)
        {
            if (const auto Landing = Court->StairLanding(Wall))
            {
                Place(TEXT("AntiqueFortress/FortWallPlain"), Center, Yaw, {Length / 5., DepthScale, HeightScale});
                FortressPlainWallSegments.Add(int32(Index));
                Place(Landing->y < Court->center.y ? TEXT("AntiqueFortress/FortStairStone") : TEXT("AntiqueFortress/FortStairWood"),
                    ToCentimetres(*Landing), 90., FVector(Court->scale));
                continue;
            }
        }
        Place(FortressWallAsset, Center, Yaw, {Length / 5., DepthScale, WallHeightScale});
        FortressWallSegments.Add(int32(Index));
        if (Fort.castle_town)
        {
            // These five authored bartizans share the collapse state of the curtain beneath them.
            constexpr double BartizanBays[][2] = {{-5., -35.}, {-5., -10.}, {15., 0.}, {30., -20.}, {10., -45.}};
            for (const auto& Bay : BartizanBays)
            {
                const double X = Bay[0] * DepthScale, Y = Bay[1] * DepthScale;
                if (X < Wall.min_x || X > Wall.max_x || Y < Wall.min_y || Y > Wall.max_y)
                    continue;
                const FVector Inward = FRotator(0., Yaw - 90., 0.).Vector();
                Place(CastleTownBartizanMesh, FVector(100. * X, 100. * Y, 720. * DepthScale) - 80. * DepthScale * Inward,
                    Yaw, FVector(DepthScale));
                FortressBartizanSegments.Add(int32(Index));
            }
        }
    }

    const auto Towers = battle::MarchFortressTowers(Fort);
    // The corner asset has open arches on local +X and -Y.
    constexpr double TowerYaws[] = {90., 0., 180., -90.};
    constexpr double CastleTownTowerYaws[] = {180., 90., -90., 0.};
    for (std::size_t Corner = 0; Corner < Towers.size(); ++Corner)
    {
        const FVector At = ToCentimetres(Towers[Corner]);
        if (Fort.castle_town)
        {
            const int32 BodyInstance = Instances.FindOrAdd(CastleRoundTowerMesh).Num();
            int32 TurretInstance = INDEX_NONE;
            Place(CastleRoundTowerMesh, At, CastleTownTowerYaws[Corner], FVector(DepthScale));
            if (Corner != 1)
            {
                TurretInstance = Instances.FindOrAdd(CastleRoofTurretMesh).Num();
                Place(CastleRoofTurretMesh, At + FVector(0., 0., 1240. * DepthScale), 90., FVector(DepthScale));
            }
            FortressRoundTowers.Add({BodyInstance, TurretInstance});
        }
        else
            Place(TEXT("AntiqueFortress/FortTowerCorner"), At, TowerYaws[Corner], {DepthScale, DepthScale, HeightScale});
    }

    if (Fort.castle_town)
        Place(TEXT("AntiqueFortress/FortStairStone"), FVector(-420., -3500., 0.) * DepthScale, 90.,
            FVector(1., 1., 1.5) * DepthScale);

    // The authored ladder leans 164 cm toward local -Y and rises 612 cm.
    // Bring it down to the inside lip, leaving 32 cm of rail above the walk.
    constexpr double LadderYaws[] = {-90., 90., 0., 180.};
    for (std::size_t Side = 0; Side < Fort.ladder_feet.size(); ++Side)
    {
        const FVector Foot = ToCentimetres(Fort.ladder_feet[Side]);
        const FVector Walk = ToCentimetres(Fort.ladder_tops[Side]);
        const double RunToLip = FVector::Dist2D(Foot, Walk) - 100. * Fort.wall_half_thickness;
        const double LadderHeight = Walk.Z + 32. * HeightScale;
        const double LadderRun = RunToLip * (LadderHeight / Walk.Z);
        Place(TEXT("AntiqueFortress/FortLadder"), Foot, LadderYaws[Side],
              {DepthScale, LadderRun / 164., LadderHeight / 612.});
    }
    for (const auto& Ladder : battle::FortressRoofLadderPaths(Fort))
    {
        const auto Tip = Ladder.roof_lip ? Ladder.roof_lip->front() : Ladder.upper;
        const FVector Delta = ToCentimetres(Tip - Ladder.lower);
        const double Yaw = Delta.Rotation().Yaw + 90.;
        Place(TEXT("AntiqueFortress/FortLadder"), ToCentimetres(Ladder.lower), Yaw,
              {DepthScale, Delta.Size2D() / 164., Delta.Z / 612.});
    }
}

void FRegimentFieldScenery::FortressSettlement(battle::MarchTerrain Map, battle::MarchField Field)
{
    using Kind = battle::MarchFortressLotKind;
    for (const auto& Lot : battle::MarchFortressLots(Map, Field))
    {
        const auto& Bounds = Lot.bounds;
        const FVector Center(50. * (Bounds.min_x + Bounds.max_x), 50. * (Bounds.min_y + Bounds.max_y), 0.);
        const FVector2D Size(100. * (Bounds.max_x - Bounds.min_x), 100. * (Bounds.max_y - Bounds.min_y));
        switch (Lot.kind)
        {
        case Kind::Road:
            break; // The terrain road mesh uses the same bounds.
        case Kind::TiledHouse:
        case Kind::SlateHouse:
            Farm(*this, FVector2D(Center), Size, [](const FVector2D&) { return 0.; }, false,
                Lot.kind == Kind::TiledHouse ? TEXT("RoofTile") : TEXT("RoofSlate"));
            break;
        case Kind::Keep:
            Place(Map == battle::MarchTerrain::EasternDaykan ? TEXT("RoyalCastle/KeepGabled") : TEXT("RoyalCastle/KeepTerrace"),
                Center, 0., {Size.X / 1500., Size.Y / 1000., Size.X / 1500.});
            break;
        case Kind::Curtain:
        {
            const bool bAlongX = Size.X > Size.Y;
            const FVector Axis = bAlongX ? FVector::XAxisVector : FVector::YAxisVector;
            const double Length = bAlongX ? Size.X : Size.Y;
            const double Depth = bAlongX ? Size.Y : Size.X;
            const int32 Bays = FMath::Max(1, FMath::RoundToInt(Length / (500. * Depth / 160.)));
            const double Run = Length / Bays;
            for (int32 Bay = 0; Bay < Bays; ++Bay)
                Place(TEXT("AntiqueFortress/FortWallPlain"), Center + Axis * ((Bay + .5) * Run - .5 * Length),
                    bAlongX ? 180. : 90., {Run / 500., Depth / 160., Depth / 160.});
            break;
        }
        case Kind::RoundTower:
            Place(TEXT("RoyalCastle/TowerRound"), Center, Lot.yaw_degrees, FVector(Size.X / 500.));
            break;
        }
    }
}

void FRegimentFieldScenery::Crossing(const battle::MarchCrossing& Opening)
{
    const double Y = 100. * Opening.y, Width = 200. * Opening.half_width;
    constexpr double Channel = 200. * battle::MarchRiverHalfWidth;
    if (Opening.ford)
    {
        Place(TEXT("Ford"), {0, Y, -19.}, 90., {Width / 600., Channel / 550., .48});
        return;
    }
    const double WidthScale = Width / 365.;
    constexpr int32 Spans = 3;
    constexpr double Span = Channel / Spans;
    for (int32 I = 0; I < Spans; ++I)
        Place(TEXT("BridgeSpan"), {(I + .5) * Span - Channel * .5, Y, 0.}, 0., {Span / 400., WidthScale, .53});
    for (int32 I = 0; I <= Spans; ++I)
        Place(TEXT("BridgeSupport"), {I * Span - Channel * .5, Y, -5.}, 0., {1., WidthScale, .67});
    for (const double Side : {-1., 1.})
        Place(TEXT("BridgeApproach"), {Side * (Channel * .5 + 145.), Y, 0.}, Side < 0 ? 0. : 180.,
              {.725, Width / 380., .52});
}

bool FRegimentFieldScenery::TerrainArea(Map MapId, const battle::Obstacle& Area,
                                        std::span<const battle::Obstacle> Areas, FHeight Height,
                                        TFunctionRef<bool(FVector2D, double)> IsScenicTrack)
{
    const FVector2D Center((Area.min_x + Area.max_x) * 50., (Area.min_y + Area.max_y) * 50.);
    const FVector2D Size((Area.max_x - Area.min_x) * 100., (Area.max_y - Area.min_y) * 100.);
    const bool AlongX = Size.X >= Size.Y;
    const double Long = FMath::Max(Size.X, Size.Y), Short = FMath::Min(Size.X, Size.Y);
    if (Long <= 0. || Short <= 0.)
        return false;
    const bool Dry = MapId == Map::Thermopylae || MapId == Map::Issus || MapId == Map::Granicus ||
                     MapId == Map::Gaugamela || MapId == Map::Zama || MapId == Map::Dorylaeum ||
                     MapId == Map::Chaeronea || MapId == Map::Cannae;
    const bool Winter = MapId == Map::Narva || MapId == Map::Fraustadt || MapId == Map::Peipus;
    const bool BoulderMap = MapId == Map::Waterloo || MapId == Map::Borodino || MapId == Map::Jena ||
                            MapId == Map::Marengo || MapId == Map::Wachau || MapId == Map::Austerlitz;
    const FName Shrub = Dry ? TEXT("DryThorn") : TEXT("HazelShrub");
    const FName Stone = Dry ? TEXT("ShaleChips") : TEXT("FieldFlints");
    const auto ClearOfOtherFeatures = [&](const FVector2D& Site, double Clearance) {
        return std::ranges::none_of(Areas, [&](const battle::Obstacle& Other) {
            return &Area != &Other && Other.feature != Feature::Forest &&
                Site.X >= 100. * Other.min_x - Clearance && Site.X <= 100. * Other.max_x + Clearance &&
                Site.Y >= 100. * Other.min_y - Clearance && Site.Y <= 100. * Other.max_y + Clearance;
        });
    };
    const auto Decorate = [&](FName Mesh, FVector2D Site, float Scale, float Yaw, double Clearance) {
        if (ClearOfOtherFeatures(Site, Clearance) && !IsScenicTrack(Site, Clearance))
            PlaceDecoration(Mesh, FVector(Site, Height(Site) - 2.), Yaw, FVector(Scale));
    };
    switch (Area.feature)
    {
    case Feature::Forest: {
        const int32 Count = FMath::Clamp(FMath::RoundToInt(Long / 370.), 3, 22);
        FRandomStream Random(GetTypeHash(Center) ^ uint32(MapId));
        for (int32 I = 0; I < Count; ++I)
        {
            const double Along = ((I + .5) / Count - .5) * .92;
            const double Across = (I % 2 ? 1. : -1.) * Random.FRandRange(.30f, .46f);
            const FVector2D P = Center + Size * (AlongX ? FVector2D(Along, Across) : FVector2D(Across, Along));
            const bool Occupied = std::ranges::any_of(Areas, [&](const auto& Other) {
                return Other.feature != Feature::Forest && P.X >= 100. * Other.min_x - 120. &&
                       P.X <= 100. * Other.max_x + 120. && P.Y >= 100. * Other.min_y - 120. &&
                       P.Y <= 100. * Other.max_y + 120.;
            });
            if (Occupied)
                continue;
            const FName Mesh = BoulderMap && I % 9 == 4 ? TEXT("FieldBoulder")
                             : Winter || I % 3 == 1 ? (Dry ? TEXT("ShaleChips") : TEXT("FieldFlints"))
                                                    : (Dry ? TEXT("DryThorn") : TEXT("HazelShrub"));
            const double Scale = Random.FRandRange(.75f, 1.16f);
            const double Yaw = Random.FRandRange(-180.f, 180.f);
            Place(Mesh, FVector(P, Height(P) - 1.), Yaw, FVector(Scale));
        }
        // Fill small clearings along the edge without adding simulation cover points.
        FRandomStream Edge(GetTypeHash(Center) ^ uint32(MapId) ^ 0x266F);
        const int32 Patches = FMath::Clamp(FMath::RoundToInt(Long / 410.), 3, 12);
        const FVector2D Axis = AlongX ? FVector2D(1., 0.) : FVector2D(0., 1.);
        const FVector2D Across(-Axis.Y, Axis.X);
        for (int32 Index = 0; Index < Patches; ++Index)
        {
            const double T = ((Index + Edge.FRandRange(.18f, .82f)) / Patches - .5) * .87;
            const double Side = Index % 2 ? 1. : -1.;
            const FVector2D Site = Center + Axis * (T * Long) +
                Across * (Side * Short * Edge.FRandRange(.32f, .44f));
            const double Spacing = FMath::Min(170., Long / Patches * .33);
            const float Yaw = Edge.FRandRange(-180.f, 180.f);
            const float Scale = Edge.FRandRange(1.25f, 1.65f);
            if (!Winter)
                Decorate(Shrub, Site, Scale, Yaw, 180.);
            Decorate(Stone, Site + Axis * Spacing, Scale, Yaw + 43.f, 140.);
            Decorate(Stone, Site - Axis * Spacing, Scale * .77f, Yaw - 79.f, 140.);
            if ((Dry || BoulderMap) && Index % 4 == 2)
                Decorate(TEXT("FieldBoulder"), Site + Across * (Side * 140.), Scale * .76f, Yaw + 21.f, 200.);
        }
        return false; // Continue with the existing trees in this grove.
    }
    case Feature::Road: {
        // Palaepaphos uses its surveyed curved lane edges.
        if (MapId == Map::Palaepaphos || Long < 1400. || Short > 1300.)
            return false;
        FRandomStream Verge(GetTypeHash(Center) ^ uint32(MapId) ^ 0x71A3);
        const FVector2D Axis = AlongX ? FVector2D(1., 0.) : FVector2D(0., 1.);
        const FVector2D Across(-Axis.Y, Axis.X);
        const int32 Patches = FMath::Clamp(FMath::RoundToInt(Long / 1350.), 2, 14);
        for (int32 Index = 0; Index < Patches; ++Index)
        {
            const double T = ((Index + Verge.FRandRange(.19f, .81f)) / Patches - .5) * .96;
            const double Side = Index % 2 ? 1. : -1.;
            const FVector2D Site = Center + Axis * (T * Long) +
                Across * (Side * (Short * .5 + Verge.FRandRange(210.f, 510.f)));
            const float Yaw = Verge.FRandRange(-180.f, 180.f);
            const float Scale = Verge.FRandRange(1.28f, 1.86f);
            Decorate(Stone, Site, Scale, Yaw, 170.);
            Decorate(Stone, Site + Axis * 130., Scale * .70f, Yaw + 59.f, 140.);
            if (!Winter && Index % 3 != 1)
                Decorate(Shrub, Site - Axis * 185. + Across * (Side * 75.), Scale, Yaw - 42.f, 185.);
        }
        return false;
    }
    case Feature::RedoubtBank:
    case Feature::RedoubtFrontBank:
        // Seat the timbers in the inner slope of the continuous earthwork.
        if (MapId == Map::Narva)
        {
            EarthworkRevetment(*this, Area, Areas, Center, Size, Height, true);
            return true;
        }
        if (MapId == Map::Poltava)
        {
            EarthworkRevetment(*this, Area, Areas, Center, Size, Height, true);
            const FVector2D Axis = AlongX ? FVector2D(1., 0.) : FVector2D(0., 1.);
            const FVector2D Across(-Axis.Y, Axis.X);
            FRandomStream Toe(GetTypeHash(Center) ^ 0xD43B);
            const int32 Patches = FMath::Clamp(FMath::CeilToInt(Long / 410.), 2, 19);
            for (int32 Index = 0; Index < Patches; ++Index)
            {
                const double T = (Index + Toe.FRandRange(.20f, .80f)) / Patches - .5;
                const double Outward = Index % 2 == 0 ? 1. : -1.;
                const FVector2D Side = Outward * Across;
                const FVector2D Site = Center + Axis * (Long * T) + Side * (.5 * Short + Toe.FRandRange(35.f, 145.f));
                const float Yaw = Toe.FRandRange(-180.f, 180.f);
                Decorate(TEXT("FieldFlints"), Site, Toe.FRandRange(.83f, 1.52f), Yaw, 55.);
                if (Index % 3 == 1)
                    Decorate(TEXT("HazelShrub"), Site + Side * 120., Toe.FRandRange(.55f, .87f), Yaw + 37.f, 130.);
            }
            return true;
        }
        // Alesia has its own timber palisade over the shaped bank.
        if (MapId == Map::Alesia)
            return false;
        if (MapId == Map::Nordlingen)
            return true; // Use the joined heightfield at the abutting bank ends.
        {
            double First = (AlongX ? Center.X : Center.Y) - Long * .5, Last = First + Long;
            bool StartTip = true, EndTip = true;
            // Cut the two straight runs back to the sockets of an actual right-angle joint.
            // Separate banks and open entrances never receive a corner.
            for (const auto& Other : Areas)
            {
                if ((Area.feature == Feature::RedoubtFrontBank && Other.feature != Feature::RedoubtBank) ||
                    (Area.feature == Feature::RedoubtBank && Other.feature != Feature::RedoubtFrontBank))
                    continue;
                const auto& Front = Area.feature == Feature::RedoubtFrontBank ? Area : Other;
                const auto& Side = Area.feature == Feature::RedoubtBank ? Area : Other;
                const FVector2D Joint(50. * (Front.min_x + Front.max_x), 50. * (Side.min_y + Side.max_y));
                if (Side.max_x < Front.min_x || Side.min_x > Front.max_x || Side.max_y < Front.min_y ||
                    Side.min_y > Front.max_y)
                    continue;
                const double Sx = 100. * (Front.max_x - Front.min_x) / 440.,
                             Sy = 100. * (Side.max_y - Side.min_y) / 440.;
                const int32 Dx = Joint.X < 50. * (Side.min_x + Side.max_x) ? 1 : -1;
                const int32 Dy = Joint.Y < 50. * (Front.min_y + Front.max_y) ? 1 : -1;
                const double Socket = AlongX ? Joint.X + Dx * 300. * Sx : Joint.Y + Dy * 300. * Sy;
                if ((AlongX ? Dx : Dy) > 0)
                {
                    First = Socket;
                    StartTip = false;
                }
                else
                {
                    Last = Socket;
                    EndTip = false;
                }
                if (Area.feature == Feature::RedoubtFrontBank)
                {
                    const double Yaw = Dx > 0 ? (Dy > 0 ? 0. : 270.) : (Dy > 0 ? 90. : 180.);
                    Place(TEXT("RedoubtCorner"), FVector(Joint, Height(Joint)), Yaw,
                          Dx == Dy ? FVector(Sx, Sy, 1.3) : FVector(Sy, Sx, 1.3));
                }
            }
            if (Last > First)
            {
                const FVector2D Mid =
                    AlongX ? FVector2D((First + Last) * .5, Center.Y) : FVector2D(Center.X, (First + Last) * .5);
                PlaceRun(*this, TEXT("RedoubtStraight"), TEXT("RedoubtEnd"), Mid, AlongX, Last - First, 600.,
                         {1., Short / 440., Area.feature == Feature::RedoubtFrontBank || !AlongX ? 1.46 : 1.17}, Height,
                         0., StartTip, EndTip);
            }
            return true;
        }
    case Feature::RedoubtRamp: {
        if (MapId == Map::Narva || MapId == Map::Poltava ||
            MapId == Map::Alesia || MapId == Map::Nordlingen)
            return true;
        // Only the forward, recessed portion of this native profile carries the ditch lining.
        const FVector2D Cut(100. * Area.min_x + .255 * Size.X, Center.Y);
        PlaceRun(*this, TEXT("Ditch"), TEXT("DitchEnd"), Cut, false, Size.Y, 600., {1., Size.X * .30 / 380., .48},
                 Height, 3.);
        return true;
    }
    case Feature::StoneWall:
        if (MapId == Map::Thermopylae || MapId == Map::StoneWalls)
            return false;
        if (MapId == Map::Narva || MapId == Map::Borodino || MapId == Map::Poltava)
            PlaceRun(*this, TEXT("RedoubtStraight"), TEXT("RedoubtEnd"), Center, AlongX, Long, 600.,
                     {1., Short / 440., .95}, Height, -3.);
        else
            PlaceRun(*this, TEXT("ParkWall"), NAME_None, Center, AlongX, Long, 400., {1., Short / 54., 1.}, Height,
                     -3.);
        return true;
    case Feature::Hedge: {
        if (MapId == Map::Nagashino)
            return false; // The board places the open timber palisades on the authored fence line.
        const bool ShortHedge = Long < 390.;
        PlaceRun(*this, ShortHedge ? TEXT("HedgeShort") : TEXT("HedgeLong"), NAME_None, Center, AlongX, Long,
                 ShortHedge ? 240. : 600., {1., FMath::Clamp(Short / 170., .65, 1.8), 1.}, Height, -3.);
        return true;
    }
    case Feature::Barrier:
        if (MapId == Map::Lesnaya)
        {
            // Three log farmhouses share the authored village footprint around a narrow yard.
            const FVector2D House(FMath::Min(605., .28 * Size.X), FMath::Min(402., .26 * Size.Y));
            for (const FVector2D Lot : {FVector2D(-.26, -.28), FVector2D(.24, -.25), FVector2D(-.19, .23)})
                Farm(*this, Center + Size * Lot, House, Height, false,
                    Lot.Y < 0. ? TEXT("RoofHipped") : TEXT("RoofSlate"));
            Farm(*this, Center + Size * FVector2D(.29, .29), House * .82, Height, true, TEXT("RoofHipped"));
            return true;
        }
        if (MapId == Map::Narva)
        {
            // Keep a yard and a lane through the occupied camp footprint.
            const FVector2D Cabin(FMath::Min(820.0, Size.X * .19), FMath::Min(520.0, Size.Y * .15));
            for (const double Face : {-.31, .29})
                for (const double Row : {-.28, -.02, .25})
                {
                    const FVector2D Location = Center + Size * FVector2D(Face, Row + (Face > 0. ? .035 : 0.));
                    const bool bStorehouse = Face > 0. && Row < 0.;
                    Farm(*this, Location, bStorehouse ? Cabin * 1.18 : Cabin, Height,
                        bStorehouse, bStorehouse ? TEXT("RoofHipped") : TEXT("RoofSlate"));
                }
            return true;
        }
        if (MapId == Map::Waterloo || MapId == Map::Pavia || MapId == Map::Wachau)
        {
            FName Roof = TEXT("RoofTile");
            const bool Barn = MapId == Map::Waterloo && Center.Y > 0.;
            if (Barn)
                Roof = TEXT("RoofHipped");
            else if (MapId == Map::Waterloo && FMath::Abs(Center.Y) < Size.Y * 3.)
                Roof = TEXT("RoofSlate");
            Farm(*this, Center, Size, Height, Barn, Roof);
            return true;
        }
        break;
    case Feature::Ford:
        // Tile the surveyed opening across its frontage; each strip follows the relief.
        PlaceRun(*this, TEXT("Ford"), NAME_None, Center, false, Size.Y, 600., {1., Size.X / 550., .22}, Height, 1.);
        return true;
    case Feature::Marsh: {
        const int32 Count = FMath::Clamp(FMath::RoundToInt(Long / 760.), 2, 18);
        for (int32 I = 0; I < Count; ++I)
        {
            const double T = (I + .5) / Count - .5;
            const double Drift = .25 * FMath::Sin(2.4 * I);
            const FVector2D Point = Center + Size * FVector2D(AlongX ? T : Drift, AlongX ? Drift : T);
            Place(TEXT("Sedge"), FVector(Point, Height(Point) - 5.), I * 71.);
        }
        return true;
    }
    default:
        break;
    }
    return false;
}

void FRegimentFieldScenery::Horizon(Map MapId, FVector2D Half, FHeight Height,
                                    TFunctionRef<bool(const FVector2D&)> IsWater)
{
    const auto At = [&](FName Name, FVector2D Point, double Yaw, FVector Scale, double Embed = 0.) {
        if (!IsWater(Point))
            Place(Name, FVector(Point, Height(Point) - Embed), Yaw, Scale);
    };
    if (MapId == Map::River || MapId == Map::StirlingBridge || MapId == Map::Granicus)
    {
        const double Bank = 100. * battle::MarchRiverHalfWidth;
        At(TEXT("RiverBluff"), {Bank + 195., Half.Y + 1050.}, 90., {1.7, .85, .85}, 58.);
        At(TEXT("Sedge"), {Bank + 20., Half.Y + 1600.}, 35., FVector(1.));
    }
    if (MapId == Map::Waterloo)
        At(TEXT("Church"), {-.43 * Half.X, Half.Y + 2550.}, 12., FVector(1.34));
    if (MapId == Map::Narva)
        At(TEXT("Watchtower"), {-Half.X - 2520., .36 * Half.Y}, 24., FVector(1.33));
    if (MapId == Map::Breitenfeld || MapId == Map::Lutzen)
        At(TEXT("Windmill"), {.38 * Half.X, Half.Y + 2650.}, -37., FVector(1.25));
    if (MapId == Map::OpenField || MapId == Map::Thermopylae || MapId == Map::Issus || MapId == Map::Chaeronea)
    {
        const double Side = MapId == Map::Thermopylae || MapId == Map::Issus ? 1. : -1.;
        const FVector2D Base(.31 * Half.X, Side * (Half.Y + 2450.));
        At(TEXT("CliffLedge"), Base, 21., {1.8, 1.4, 1.35}, 55.);
        At(TEXT("CliffCorner"), Base + FVector2D(770, 190), -13., {1.35, 1.3, 1.1}, 48.);
        At(TEXT("Scree"), Base + FVector2D(-440, -170 * Side), 8., FVector(1.55), 8.);
    }
    if (MapId == Map::Peipus || MapId == Map::Fraustadt || MapId == Map::Narva)
    {
        for (int32 I = 0; I < 7; ++I)
            At(TEXT("Snowbank"), {(.38 - .12 * I) * Half.X, -Half.Y - 730. - 90. * FMath::Cos(double(I))}, I * 9. - 27.,
               {2.1, 1.5, 1.1}, 16.);
        return;
    }
    if (MapId == Map::Pavia || MapId == Map::Waterloo || MapId == Map::Wachau)
    {
        // A gate and a broken garden wall belong outside the playable footprint.
        const FVector2D P(.57 * Half.X, Half.Y + 1870.);
        At(TEXT("CourtyardGate"), P, -4., FVector(1.));
        At(TEXT("WallCorner"), P + FVector2D(-610., 0.), 0., FVector(1.));
        At(TEXT("WallBreach"), P + FVector2D(445., 0.), 0., FVector(1.));
        At(TEXT("GatePier"), P + FVector2D(825., 12.), 0., FVector(1.));
        At(TEXT("TimberRail"), P + FVector2D(1030., 20.), 0., FVector(1.));
        At(TEXT("HedgeLong"), P + FVector2D(-575., 500.), 80., FVector(1.));
        At(TEXT("HedgeShort"), P + FVector2D(580., 660.), -15., FVector(1.));
        const FVector2D House = P + FVector2D(75., 600.);
        if (!IsWater(House))
            Farm(*this, House, {670., 450.}, Height, false, TEXT("RoofTile"));
    }
    if (MapId == Map::Agincourt || MapId == Map::Grunwald || MapId == Map::Jena || MapId == Map::Sekigahara)
    {
        At(TEXT("Ridge"), {-.37 * Half.X, Half.Y + 5900.}, 18., {3.1, 2.1, 1.7}, 145.);
        At(TEXT("Saddle"), {-.37 * Half.X + 6900., Half.Y + 6750.}, -12., {2.6, 2., 1.5}, 125.);
    }
}
