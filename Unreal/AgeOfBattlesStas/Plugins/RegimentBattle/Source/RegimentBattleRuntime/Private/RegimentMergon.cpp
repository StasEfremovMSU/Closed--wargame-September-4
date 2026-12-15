#include "RegimentMergon.h"

#include "Algo/Find.h"
#include "Containers/Map.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "RegimentEraCatalog.h"

#include <algorithm>

FMergonRavineSection FMergonRavine::Profile(float Along) const
{
    if (Along <= Sections[0].Along)
        return {Along, Sections[0].NearCrest, Sections[0].FarCrest, 0.f};
    if (Along >= Sections.Last().Along)
        return {Along, Sections.Last().NearCrest, Sections.Last().FarCrest, 0.f};
    const int32 Right = Sections.IndexOfByPredicate([Along](const FMergonRavineSection& Section)
    {
        return Section.Along > Along;
    });
    const auto& A = Sections[Right - 1];
    const auto& B = Sections[Right];
    const float T = (Along - A.Along) / (B.Along - A.Along);
    return {Along, FMath::Lerp(A.NearCrest, B.NearCrest, T), FMath::Lerp(A.FarCrest, B.FarCrest, T),
        FMath::Lerp(A.Depth, B.Depth, T)};
}

FVector2f FMergonRavine::Point(float Along, float Across) const
{
    return bAlongX ? FVector2f(Along, Across) : FVector2f(Across, Along);
}

float FMergonRavine::Height(FVector2f At) const
{
    const float Along = bAlongX ? At.X : At.Y;
    const float Across = bAlongX ? At.Y : At.X;
    const auto Section = Profile(Along);
    if (Section.Depth <= 0.f || Across <= Section.NearCrest || Across >= Section.FarCrest)
        return 0.f;
    const float T = (Across - Section.NearCrest) / (Section.FarCrest - Section.NearCrest);
    const float SectionDepth = FMath::SmoothStep(0.f, .26f, T) * (1.f - FMath::SmoothStep(.81f, 1.f, T));
    const float Fracture = FMath::PerlinNoise2D(FVector2D(At) * .68) + .43f * FMath::PerlinNoise2D(FVector2D(At) * 1.56);
    return -Section.Depth * SectionDepth * (1.f + .10f * Fracture);
}

double FMergonFortress::GroundHeightCm(FVector2D At) const
{
    double Height = 0.;
    for (const auto& Ravine : Ravines)
        Height = FMath::Min(Height, 100. * Ravine.Height(FVector2f(At / 100.)));
    return Height;
}

UE::Geometry::FDynamicMesh3 FMergonFortress::BuildGround(FVector2D HalfExtent) const
{
    using namespace UE::Geometry;
    FDynamicMesh3 Mesh;
    Mesh.EnableAttributes();
    Mesh.Attributes()->EnableMaterialID();
    auto* Materials = Mesh.Attributes()->GetMaterialID();
    auto* Normals = Mesh.Attributes()->PrimaryNormals();
    auto* UVs = Mesh.Attributes()->PrimaryUV();
    FBox2D ReliefBounds(ForceInit);
    for (const auto& Ravine : Ravines)
        for (const auto& Section : Ravine.Sections)
        {
            ReliefBounds += 100. * FVector2D(Ravine.Point(Section.Along, Section.NearCrest));
            ReliefBounds += 100. * FVector2D(Ravine.Point(Section.Along, Section.FarCrest));
        }
    const auto Axis = [&](double Half, double Min, double Max)
    {
        TArray<double> Positions{-Half};
        const auto SampleTo = [&](double End, double Pitch)
        {
            const double Start = Positions.Last();
            const int32 Steps = FMath::CeilToInt((End - Start) / Pitch);
            for (int32 I = 1; I <= Steps; ++I)
                Positions.Add(FMath::Lerp(Start, End, double(I) / Steps));
        };
        SampleTo(FMath::Clamp(Min - 180., -Half, Half), 380.);
        SampleTo(FMath::Clamp(Max + 180., -Half, Half), 57.);
        SampleTo(Half, 380.);
        return Positions;
    };
    const auto X = Axis(HalfExtent.X, ReliefBounds.Min.X, ReliefBounds.Max.X);
    const auto Y = Axis(HalfExtent.Y, ReliefBounds.Min.Y, ReliefBounds.Max.Y);
    const auto Height = [this](double X, double Y) { return GroundHeightCm({X, Y}); };
    for (double Py : Y)
        for (double Px : X)
        {
            const double Z = Height(Px, Py);
            const double SlopeX = (Height(Px + 25., Py) - Height(Px - 25., Py)) / 50.;
            const double SlopeY = (Height(Px, Py + 25.) - Height(Px, Py - 25.)) / 50.;
            Mesh.AppendVertex({Px, Py, Z});
            Normals->AppendElement(FVector3f(FVector(-SlopeX, -SlopeY, 1.).GetSafeNormal()));
            UVs->AppendElement(FVector2f(Px / 1000., Py / 1000.));
        }
    const auto AddTriangle = [&](int32 A, int32 B, int32 C)
    {
        using G = EMergonFortGround;
        const int32 Face = Mesh.AppendTriangle(A, C, B);
        const FVector P = Mesh.GetVertex(A), Q = Mesh.GetVertex(B), R = Mesh.GetVertex(C);
        const FVector Center = (P + Q + R) / 3.;
        const float Trace = FMath::PerlinNoise2D(FVector2D(Center.X, Center.Y) / 215.);
        const double Vein = FMath::Sin(Center.Z / 66. + Center.X / 422. - Center.Y / 531. + 1.2 * Trace);
        const double Up = FVector::CrossProduct(Q - P, R - P).GetSafeNormal().Z;
        G Tone = G::Meadow;
        if (Center.Z < -30. || Up < .85)
            Tone = Center.Z > -107. && Up > .62 ? G::Turf :
                Up > .91 ? G::Scree : Vein < -.43 ? G::Shale : G::Limestone;
        Materials->SetValue(Face, int32(Tone));
        Normals->SetTriangle(Face, {A, C, B});
        UVs->SetTriangle(Face, {A, C, B});
    };
    for (int32 Row = 0; Row + 1 < Y.Num(); ++Row)
        for (int32 Column = 0; Column + 1 < X.Num(); ++Column)
        {
            const int32 A = Row * X.Num() + Column;
            const int32 C = A + X.Num();
            if ((Row + Column) % 2 == 0)
            {
                AddTriangle(A, A + 1, C + 1);
                AddTriangle(A, C + 1, C);
            }
            else
            {
                AddTriangle(A, A + 1, C);
                AddTriangle(A + 1, C + 1, C);
            }
        }
    return Mesh;
}

#define LOCTEXT_NAMESPACE "RegimentMergon"

namespace
{
using Feature = battle::TerrainFeature;
using Kind = EMissionIndividualKind;
using Structure = EMergonStructure;

const FGuid TimeCup(0xEAA66B67, 0xD97D4A56, 0x82CEB349, 0x6E834E6F);
const FGuid GoldenLion(0x18627BCD, 0x68974E3C, 0xA25685F0, 0x263244F1);
const FGuid MageCouncil(0x32F313E6, 0x763B4F84, 0xB9AA7FE7, 0xFD806F59);
const FGuid BloodScorpion(0xB853FB46, 0x360E4562, 0x8B0CD063, 0xD14642CB);

constexpr battle::Vec3 CupClearing{68.f, -40.f, 0.f};
constexpr battle::Vec3 ReliefPoint{74.f, 34.f, 0.f};
constexpr battle::Vec3 LegionCamp{68.f, 2.f, 0.f};

FMergonTerrainPiece Patch(Feature Type, float X0, float Y0, float X1, float Y1)
{
    return {{X0, Y0, X1, Y1, false, Type}};
}

FMergonTerrainPiece Barrier(Structure Type, float X0, float Y0, float X1, float Y1)
{
    return {{X0, Y0, X1, Y1, true, Feature::Barrier}, Type};
}

void BlockRavines(FMergonLayout& Layout, const FMergonFortress& Fort)
{
    const auto BlockRun = [&](const FMergonRavine& Ravine, float Start, float End)
    {
        const int32 Count = FMath::CeilToInt((End - Start) / 1.15f);
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const auto A = Ravine.Profile(FMath::Lerp(Start, End, float(Index) / Count));
            const auto B = Ravine.Profile(FMath::Lerp(Start, End, float(Index + 1) / Count));
            if (FMath::Max(A.Depth, B.Depth) < .32f)
                continue;
            // The crest is ragged. Keep each blocker within a step of the actual drop.
            const auto Min = Ravine.Point(A.Along, FMath::Min(A.NearCrest, B.NearCrest) + .13f);
            const auto Max = Ravine.Point(B.Along, FMath::Max(A.FarCrest, B.FarCrest) - .13f);
            Layout.Pieces.Add(Patch(Feature::Barrier, Min.X, Min.Y, Max.X, Max.Y));
        }
    };
    for (const auto& Ravine : Fort.Ravines)
    {
        const float Start = Ravine.Sections[0].Along;
        const float End = Ravine.Sections.Last().Along;
        if (Ravine.bAlongX)
            BlockRun(Ravine, Start, End);
        else
        {
            const float HalfDeck = .5f * Fort.BridgeWidth;
            BlockRun(Ravine, Start, Fort.WestGate.Y - HalfDeck);
            BlockRun(Ravine, Fort.WestGate.Y + HalfDeck, End);
        }
    }
}

FMergonLayout Umbrelstadt()
{
    using Module = EMergonFortModule;
    using Edge = EMergonFortEdge;
    using Kit = FMergonFortress;
    FMergonLayout Layout;
    auto& Fort = Layout.Fortress.Emplace();
    // The supplied plan has X right and Y down. Coordinates below are battlefield metres.
    const FVector2f WestNorth(24.f, -5.f), WestSouth(24.f, 5.f);
    const FVector2f RoundWest(40.f, -3.6f), RoundEast(51.f, -3.6f);
    const FVector2f MiddleWest(40.f, 13.5f), MiddleEast(51.f, 13.5f);
    const FVector2f LowerNorth(37.5f, 25.5f), LowerSouth(39.f, 35.5f);
    const FVector2f PlatformWest(28.75f, 12.5f), PlatformEast(50.f, 33.f);
    Fort.WestGate = {WestNorth.X - 1.75f, 0.f};
    // Keep the opening deployment tied to the original axis. The larger gatehouse
    // sits forward of the square towers so their masonry and crowns remain distinct.
    const FVector2f Gate(18.95f, Fort.WestGate.Y);
    Layout.Landmark = battle::Vec3{Gate.X, Gate.Y, 0.f};

    const auto Block = [&](FVector2f Center, FVector2f Half)
    {
        const auto Min = Center - Half;
        const auto Max = Center + Half;
        Layout.Pieces.Add(Barrier(Structure::None, Min.X, Min.Y, Max.X, Max.Y));
        Fort.Bounds += Min;
        Fort.Bounds += Max;
    };
    const auto AddSquare = [&](Module Kind, FVector2f Center, float Yaw = 0.f, Edge Outside = Edge::None)
    {
        Fort.Modules.Add({Kind, Center, Kit::Cell, Yaw, Outside});
        Block(Center, FVector2f(.5f * Kit::Cell));
    };
    const auto AddPlatform = [&](FVector2f Center)
    {
        const auto AddSection = [&](float X, float Y, Edge Outside)
        {
            AddSquare(Module::PlatformSection, Center + .5f * Kit::Cell * FVector2f(X, Y), 0.f, Outside);
        };
        AddSection(-1.f, -1.f, Edge::North | Edge::West);
        AddSection(1.f, -1.f, Edge::North | Edge::East);
        AddSection(-1.f, 1.f, Edge::South | Edge::West);
        AddSection(1.f, 1.f, Edge::South | Edge::East);
    };
    const auto AddRound = [&](FVector2f Center)
    {
        Fort.Modules.Add({Module::RoundTower, Center});
        // BattleCore takes rectangles. Short strips inscribe the round drum instead of blocking its corners.
        constexpr int32 Strips = 9;
        constexpr float HalfStrip = Kit::RoundRadius / Strips;
        for (int32 Index = -Strips / 2; Index <= Strips / 2; ++Index)
        {
            const float Y = 2.f * Index * HalfStrip;
            const float EdgeY = FMath::Abs(Y) + .75f * HalfStrip;
            const float X = FMath::Sqrt(FMath::Square(Kit::RoundRadius) - FMath::Square(EdgeY));
            Block(Center + FVector2f(0.f, Y), FVector2f(X, HalfStrip));
        }
    };
    const auto AddWall = [&](FVector2f From, FVector2f To)
    {
        const auto Run = To - From;
        const float Length = Run.Size();
        Fort.Modules.Add({Module::Wall, .5f * (From + To), Length,
            FMath::RadiansToDegrees(FMath::Atan2(Run.Y, Run.X))});
        // Only the northwestern run is diagonal. Subdivide it to keep its blocking boundary fitted.
        const int32 Count = (Run.X == 0.f || Run.Y == 0.f) ? 1 : FMath::CeilToInt(Length / 1.5f);
        const auto Step = Run / float(Count);
        const auto Normal = FVector2f(-Run.Y, Run.X) * (.5f * Kit::WallWidth / Length);
        const FVector2f Half(.5f * FMath::Abs(Step.X) + FMath::Abs(Normal.X),
            .5f * FMath::Abs(Step.Y) + FMath::Abs(Normal.Y));
        for (int32 Index = 0; Index < Count; ++Index)
            Block(From + (Index + .5f) * Step, Half);
    };
    const auto Road = [&](FVector2f Min, FVector2f Max)
    {
        Layout.Pieces.Add(Patch(Feature::Road, Min.X, Min.Y, Max.X, Max.Y));
    };
    const auto AddArch = [&](FVector2f Center, float Span, bool bAlongX)
    {
        Fort.Modules.Add({Module::Arch, Center, Span, bAlongX ? 0.f : 90.f});
        const float Clear = .5f * Kit::ArchClearWidth * Span / Kit::Cell;
        const float PierHalf = .5f * (.5f * Span - Clear);
        const auto Along = bAlongX ? FVector2f(1.f, 0.f) : FVector2f(0.f, 1.f);
        const FVector2f Across(Along.Y, Along.X);
        const auto Pier = PierHalf * Along + .5f * Kit::ArchDepth * Across;
        Block(Center - (Clear + PierHalf) * Along, Pier);
        Block(Center + (Clear + PierHalf) * Along, Pier);
        const auto RoadHalf = Clear * Along + .5f * Kit::ArchDepth * Across;
        Road(Center - RoadHalf, Center + RoadHalf);
    };

    AddSquare(Module::TowerEnd, WestNorth);
    AddSquare(Module::Tower, WestSouth);
    AddSquare(Module::TowerTee, MiddleWest, 0.f);
    AddSquare(Module::TowerStraight, MiddleEast, 90.f);
    AddSquare(Module::Tower, LowerNorth);
    AddSquare(Module::TowerEnd, LowerSouth);
    AddPlatform(PlatformWest);
    AddPlatform(PlatformEast);
    AddRound(RoundWest);
    AddRound(RoundEast);

    // From/To also orient the outward crenels (+Y in the imported wall mesh).
    constexpr float Seam = .08f;
    constexpr float HalfCell = .5f * Kit::Cell;
    const auto NorthWestAxis = (RoundWest - WestNorth).GetSafeNormal();
    AddWall(RoundWest - (Kit::RoundRadius - Seam) * NorthWestAxis,
        WestNorth + (HalfCell - Seam) * NorthWestAxis);
    AddWall({RoundEast.X - Kit::RoundRadius + Seam, RoundEast.Y},
        {RoundWest.X + Kit::RoundRadius - Seam, RoundWest.Y});
    AddWall({MiddleEast.X, MiddleEast.Y - HalfCell + Seam},
        {RoundEast.X, RoundEast.Y + Kit::RoundRadius - Seam});
    AddWall({MiddleWest.X - HalfCell + Seam, MiddleWest.Y},
        {PlatformWest.X + Kit::Cell - Seam, MiddleWest.Y});

    const FVector2f InnerWest(MiddleWest.X, 5.25f), InnerEast(.5f * (MiddleWest.X + MiddleEast.X), MiddleWest.Y);
    constexpr float InnerWestSpan = 5.f, InnerEastSpan = 5.f;
    AddWall({RoundWest.X, RoundWest.Y + Kit::RoundRadius - Seam},
        {InnerWest.X, InnerWest.Y - .5f * InnerWestSpan + Seam});
    AddWall({InnerWest.X, InnerWest.Y + .5f * InnerWestSpan - Seam},
        {MiddleWest.X, MiddleWest.Y - HalfCell + Seam});
    AddWall({MiddleWest.X + HalfCell - Seam, MiddleWest.Y},
        {InnerEast.X - .5f * InnerEastSpan + Seam, InnerEast.Y});
    AddWall({InnerEast.X + .5f * InnerEastSpan - Seam, InnerEast.Y},
        {MiddleEast.X - HalfCell + Seam, MiddleEast.Y});

    const float LowerWallX = .5f * (MiddleWest.X + LowerNorth.X);
    AddWall({LowerWallX, MiddleWest.Y + HalfCell - Seam},
        {LowerWallX, LowerNorth.Y - HalfCell + Seam});
    AddWall({MiddleEast.X, PlatformEast.Y - Kit::Cell + Seam},
        {MiddleEast.X, MiddleEast.Y + HalfCell - Seam});
    AddWall({LowerSouth.X + HalfCell - Seam, LowerSouth.Y},
        {PlatformEast.X - Kit::Cell + Seam, LowerSouth.Y});

    AddArch(InnerWest, InnerWestSpan, false);
    AddArch(InnerEast, InnerEastSpan, true);
    AddArch({LowerSouth.X, .5f * (LowerSouth.Y + LowerNorth.Y)},
        LowerSouth.Y - LowerNorth.Y - Kit::Cell + 2.f * Seam, false);

    Fort.Modules.Add({Module::GateTower, Gate, Kit::Cell, 90.f});
    const float HalfClear = .5f * Kit::GateClearWidth;
    const float HalfGate = HalfCell * Kit::GateWidthScale;
    for (float Side : {-1.f, 1.f})
    {
        Block(Gate + FVector2f(0.f, Side * .5f * (HalfClear + HalfGate)),
            {Kit::GateFace, .5f * (HalfGate - HalfClear)});
        AddWall({Gate.X + 1.05f, Gate.Y + Side * (HalfGate - .22f)},
            {WestNorth.X - HalfCell + Seam, Gate.Y + Side * 3.45f});
    }

    const float BridgeEnd = Gate.X - Kit::GateFace;
    const float HalfBridge = .5f * Kit::BridgeWidth;
    const float FixedBridgeEnd = Gate.X - Kit::DrawbridgeTip;
    const float FixedLength = FixedBridgeEnd - Kit::BridgeStart;
    Fort.Modules.Add({Module::WoodenBridge, {.5f * (Kit::BridgeStart + FixedBridgeEnd), Gate.Y}, FixedLength});
    Fort.Bounds += FVector2f(Kit::BridgeStart, Gate.Y);
    Road({Kit::BridgeStart - 66.f, Gate.Y - HalfBridge}, {Kit::BridgeStart, Gate.Y + HalfBridge});
    Road({BridgeEnd, Gate.Y - HalfClear}, {Fort.WestGate.X + 1.f, Gate.Y + HalfClear});
    Road({-8.5f, 29.3f}, {LowerSouth.X, 31.7f});
    Layout.Pieces.Add(Patch(Feature::Bridge, Kit::BridgeStart, Gate.Y - HalfBridge, BridgeEnd, Gate.Y + HalfBridge));

    // The dry channel bends into the northern escarpment. Its southern end
    // levels out before the separate road to the lower gate.
    Fort.Ravines = {
        {false, {{-23.f, 16.3f, 17.4f, 0.f}, {-19.f, 13.2f, 19.65f, 2.4f},
            {-15.f, 11.80f, 19.80f, 5.10f}, {-11.f, 11.05f, 19.45f, 5.45f},
            {-7.f, 10.64f, 18.90f, 5.5f}, {-4.6f, 9.02f, 18.65f, 5.45f},
            {-3.35f, 8.34f, BridgeEnd - .36f, 5.48f}, {-1.85f, Kit::BridgeStart, BridgeEnd - .36f, 5.48f},
            {1.85f, Kit::BridgeStart, BridgeEnd - .36f, 5.48f}, {3.35f, 8.38f, BridgeEnd - .36f, 5.48f},
            {5.4f, 9.52f, 19.10f, 5.20f},
            {8.5f, 10.55f, 19.60f, 5.15f}, {12.7f, 12.0f, 21.80f, 4.85f},
            {16.9f, 14.4f, 22.70f, 4.0f}, {22.f, 19.5f, 23.3f, 1.0f}, {26.f, 23.f, 24.f, 0.f}}},
        {true, {{15.f, -14.5f, -11.5f, 0.f}, {19.f, -16.2f, -9.4f, 3.8f},
            {24.f, -15.8f, -7.95f, 5.f}, {29.f, -14.3f, -7.5f, 4.6f},
            {34.f, -15.6f, -7.35f, 4.8f}, {40.f, -14.9f, -6.8f, 4.7f}, {46.f, -14.8f, -6.95f, 4.9f},
            {51.f, -15.2f, -6.9f, 4.1f}, {56.f, -13.75f, -7.6f, 2.1f}, {60.f, -11.4f, -9.f, 0.f}}}
    };
    BlockRavines(Layout, Fort);
    return Layout;
}

void Place(FMissionPreset& Preset, int32 Team, int32 Slot, FMissionRosterEntry Entry,
    float X, float Y, int32 Group, int32 Files = 0)
{
    Entry.Group = Group;
    Entry.FormationFiles = Files;
    Entry.StartX = X;
    Entry.StartY = Y;
    Preset.Roster[MissionRosterIndex(Team, Slot)] = MoveTemp(Entry);
}

void SetIndividual(FMissionPreset& Preset, int32 Team, int32 Slot, Kind Role, float X, float Y)
{
    Preset.Individuals[Team][Slot] = {Role, false, X, Y};
}

void SetBreakthrough(FMissionPreset& Preset, battle::Vec3 Target, float Radius, int32 Group, int32 Required)
{
    Preset.Objective.Goal = EMissionGoal::Breakthrough;
    Preset.Objective.RequiredRegiments = Required;
    Preset.Objective.Breakthrough = FMissionBreakthrough{Target.x, Target.y, Radius, Group};
}

FMissionRosterEntry Infantry(FMissionRosterEntry Entry, const TCHAR* Profile)
{
    Entry.InfantryProfile = Profile;
    return Entry;
}

FMissionRosterEntry Cavalry(int32 Mounted, const TCHAR* Profile)
{
    FMissionRosterEntry Entry{0, 0};
    Entry.bCavalry = true;
    Entry.Mounted = Mounted;
    Entry.MountedProfile = Profile;
    return Entry;
}

void MakeFirstEncounter(FMissionPreset& Preset)
{
    Preset.HistoricalIdentity.Invalidate();
    Preset.Era.OrangeFaction = TEXT("elves");
    Preset.Field = {204, 154};
    Preset.Objective.TimeLimitSeconds = 270;

    // The center marches in narrow road columns, screened by the two foot detachments.
    Place(Preset, 0, 0, {27, 0, 15}, -12.f, 0.f, 2, 4);
    Place(Preset, 0, 1, {0, 29}, -32.f, 0.f, 2, 4);
    Place(Preset, 0, 2, {30, 0, 11}, -53.f, 0.f, 2, 4);
    Place(Preset, 0, 3, {0, 0, 39}, -74.f, 0.f, 2, 4);
    Place(Preset, 0, 4, {0, 24, 7}, -38.f, -12.f, 1, 6);
    Place(Preset, 0, 5, {0, 0, 37}, -58.f, -12.f, 1, 6);
    Place(Preset, 0, 6, {24, 4, 10}, -78.f, -15.f, 1, 6);
    Place(Preset, 0, 7, {0, 25}, -41.f, 10.f, 3, 6);
    Place(Preset, 0, 8, {22, 0, 12}, -58.f, 12.f, 3, 6);
    Place(Preset, 0, 9, {0, 0, 35}, -78.f, 14.f, 3, 6);

    // Only the road scout is visible. The wings and the force ahead release together.
    const auto Conceal = [&](int32 Slot, FMissionRosterEntry Entry, float X, float Y, int32 Group)
    {
        Entry.ArrivalSeconds = 12;
        Place(Preset, 1, Slot, MoveTemp(Entry), X, Y, Group, 7);
    };
    Conceal(0, {0, 24, 13}, -12.f, -34.f, 1);
    Conceal(1, {26, 0, 16}, 45.f, 0.f, 2);
    Conceal(2, {0, 23, 13}, -12.f, 34.f, 3);
    Place(Preset, 1, 3, {0, 24}, 25.f, 0.f, 2, 6);
    Conceal(4, {0, 0, 35}, -4.f, -22.f, 1);
    Conceal(5, Infantry({35, 0, 8}, TEXT("elf_veteran_swords")), -4.f, 22.f, 3);
    Conceal(6, {24, 0, 12}, 10.f, -30.f, 1);
    Conceal(7, {0, 0, 38}, 60.f, 0.f, 2);
    Conceal(8, {34, 0, 5}, 10.f, 30.f, 3);
    Conceal(9, {0, 25}, 75.f, 8.f, 2);
    SetIndividual(Preset, 0, 0, Kind::Hero, -63.f, 4.f);
    SetIndividual(Preset, 1, 0, Kind::Hero, 30.f, 8.f);
}

void MakeTimeCup(FMissionPreset& Preset)
{
    Preset.Field = {246, 170};
    Preset.Era.OrangeFaction = TEXT("orcs");
    Preset.Objective.TimeLimitSeconds = 210;
    SetBreakthrough(Preset, CupClearing, 12.f, 1, 1);
    FMissionRosterEntry Escort{0, 27, 6};
    Escort.FactionOverride = TEXT("elves");
    Place(Preset, 0, 0, {24, 0, 18}, -45.f, 0.f, 1, 7);
    Place(Preset, 0, 1, Escort, -59.f, 15.f, 2, 8);
    Place(Preset, 0, 2, {0, 24}, -63.f, -10.f, 3, 7);
    Place(Preset, 0, 3, {0, 0, 42}, -53.f, -30.f, 1, 7);
    Place(Preset, 0, 4, {32, 0, 9}, -73.f, 24.f, 2, 7);
    Place(Preset, 0, 5, Escort, -78.f, -29.f, 3, 7);
    Place(Preset, 0, 6, {34, 0, 8}, -77.f, 1.f, 1, 7);
    Place(Preset, 0, 7, {0, 27}, -89.f, 42.f, 2, 8);
    Place(Preset, 0, 8, Cavalry(20, TEXT("human_light_lances")), -98.f, -15.f, 3, 6);
    Place(Preset, 0, 9, {28, 0, 10}, -105.f, 17.f, 2, 7);

    // Hold the wooded approaches and the flanks without occupying the Cup itself.
    Place(Preset, 1, 0, {37, 0}, 42.f, -24.f, 2, 7);
    Place(Preset, 1, 1, {0, 27}, 61.f, -58.f, 1, 8);
    Place(Preset, 1, 2, {36, 0}, 76.f, -19.f, 3, 7);
    Place(Preset, 1, 3, Cavalry(22, TEXT("orc_cavalry")), 92.f, -58.f, 1, 5);
    Place(Preset, 1, 4, Infantry({45, 0}, TEXT("orc_veteran_swords")), 90.f, -34.f, 1, 8);
    Place(Preset, 1, 5, {0, 31}, 83.f, 13.f, 3, 8);
    Place(Preset, 1, 6, {36, 0}, 37.f, 14.f, 2, 7);
    Place(Preset, 1, 7, {0, 25}, 75.f, 43.f, 3, 8);
    Place(Preset, 1, 8, {38, 0}, 59.f, 8.f, 3, 8);
    Place(Preset, 1, 9, {0, 24}, 26.f, 1.f, 2, 7);
    SetIndividual(Preset, 0, 0, Kind::Hero, -53.f, -7.f);
    SetIndividual(Preset, 1, 0, Kind::Hero, 94.f, -18.f);
    SetIndividual(Preset, 1, 1, Kind::Troll, 51.f, -17.f);
}

void MakeGoldenLion(FMissionPreset& Preset)
{
    const auto& Fort = *RegimentMergon::FindLayout(Preset.Id)->Fortress;
    const float West = Fort.WestGate.X;
    const float Gate = Fort.WestGate.Y;
    Preset.Field = {158, 104};
    Preset.Objective.TimeLimitSeconds = 360;
    Place(Preset, 0, 0, {26, 0, 16}, West - 60.f, Gate, 2, 8);
    Place(Preset, 0, 1, {0, 23}, West - 70.f, Gate - 12.f, 1, 8);
    Place(Preset, 0, 2, {22, 8, 8}, West - 71.f, Gate + 13.f, 3, 8);
    Place(Preset, 0, 3, {19, 0, 13}, West - 83.f, Gate + 1.f, 2, 7);
    Place(Preset, 1, 0, {36, 0, 12}, West - 22.f, Gate, 2, 7);
    Place(Preset, 1, 1, {0, 0, 37}, West - 31.f, Gate - 12.f, 1, 7);
    Place(Preset, 1, 2, {0, 24}, West - 31.f, Gate + 13.f, 3, 7);
    Place(Preset, 1, 3, {32, 0, 8}, West - 39.f, Gate + 1.f, 2, 7);
    SetIndividual(Preset, 0, 0, Kind::Hero, West - 65.f, Gate + 7.f);
    SetIndividual(Preset, 1, 0, Kind::Grave, West - 26.f, Gate + 7.f);
}

void MakeMageCouncil(FMissionPreset& Preset)
{
    Preset.Field = {258, 182};
    Preset.Objective.TimeLimitSeconds = 240;
    SetBreakthrough(Preset, ReliefPoint, 15.f, 3, 2);
    Place(Preset, 0, 0, {32, 0, 12}, -53.f, 27.f, 3, 8);
    Place(Preset, 0, 1, {0, 12, 30}, -71.f, 43.f, 3, 8);
    // Keep the cut-off crossbows apart from the relief objective and the two advance regiments.
    Place(Preset, 0, 2, Infantry({0, 29}, TEXT("human_crossbows")), ReliefPoint.x + 18.f, ReliefPoint.y + 12.f, 2, 8);
    Place(Preset, 0, 3, Infantry({0, 28}, TEXT("human_crossbows")), -55.f, 5.f, 1, 8);
    Place(Preset, 0, 4, {38, 0, 5}, -68.f, -18.f, 1, 8);
    Place(Preset, 0, 5, {0, 0, 38}, -91.f, 16.f, 2, 8);
    Place(Preset, 0, 6, {33, 0, 8}, -87.f, 58.f, 2, 8);
    Place(Preset, 0, 7, Cavalry(24, TEXT("human_heavy_swords")), -100.f, -25.f, 1, 6);
    Place(Preset, 0, 8, {0, 25}, -88.f, 39.f, 2, 7);
    Place(Preset, 0, 9, {22, 0, 21}, -109.f, 2.f, 1, 8);
    Place(Preset, 0, 10, Cavalry(21, TEXT("human_light_lances")), -101.f, 70.f, 2, 6);
    Place(Preset, 0, 11, Infantry({1, 0}, TEXT("fire_dragon")), -102.f, -50.f, 1);

    Place(Preset, 1, 0, {32, 0, 12}, 21.f, 14.f, 1, 8);
    Place(Preset, 1, 1, {0, 29}, 48.f, 13.f, 2, 7);
    Place(Preset, 1, 2, {24, 0, 19}, 52.f, 54.f, 3, 8);
    Place(Preset, 1, 3, {0, 0, 38}, 94.f, 14.f, 2, 8);
    Place(Preset, 1, 4, {41, 0}, 27.f, -11.f, 1, 8);
    Place(Preset, 1, 5, {0, 26}, 55.f, -22.f, 1, 8);
    Place(Preset, 1, 6, {0, 0, 44}, 46.f, 74.f, 3, 8);
    Place(Preset, 1, 7, {30, 0, 11}, 82.f, 69.f, 3, 8);
    Place(Preset, 1, 8, {0, 27}, 104.f, 64.f, 3, 8);
    Place(Preset, 1, 9, {38, 0}, 72.f, -8.f, 2, 8);
    Place(Preset, 1, 10, Cavalry(22, TEXT("undead_cavalry")), 109.f, -16.f, 2, 6);
    SetIndividual(Preset, 0, 0, Kind::Air, -61.f, 18.f);
    SetIndividual(Preset, 0, 1, Kind::Water, ReliefPoint.x + 16.f, ReliefPoint.y + 8.f);
    SetIndividual(Preset, 0, 2, Kind::Hero, -62.f, 35.f);
    SetIndividual(Preset, 1, 0, Kind::Hero, 66.f, 61.f);
}

void MakeBloodScorpion(FMissionPreset& Preset)
{
    Preset.Field = {244, 172};
    Preset.Objective.TimeLimitSeconds = 180;
    SetBreakthrough(Preset, LegionCamp, 11.f, 2, 1);
    Place(Preset, 0, 0, Infantry({40, 0}, TEXT("human_veteran_swords")), -50.f, 3.f, 2, 7);
    Place(Preset, 0, 1, {0, 26}, -65.f, -12.f, 1, 7);
    Place(Preset, 0, 2, Infantry({1, 0}, TEXT("berserker_dual_axes")), -56.f, 15.f, 3);
    Place(Preset, 0, 3, {0, 0, 40}, -66.f, 9.f, 2, 7);
    Place(Preset, 0, 4, {32, 0, 11}, -80.f, -26.f, 1, 8);
    Place(Preset, 0, 5, {0, 29}, -42.f, 22.f, 3, 8);
    Place(Preset, 0, 6, {34, 0, 10}, -84.f, 1.f, 2, 7);
    Place(Preset, 0, 7, {0, 0, 37}, -82.f, 19.f, 3, 7);
    Place(Preset, 0, 8, {0, 25}, -65.f, 41.f, 3, 7);
    Place(Preset, 0, 9, Cavalry(21, TEXT("human_light_lances")), -99.f, -15.f, 1, 6);
    Place(Preset, 0, 10, {27, 0, 13}, -103.f, 18.f, 3, 8);

    // Protect the camp from both flanks, leaving room to march through its gate.
    Place(Preset, 1, 0, {25, 0, 16}, 34.f, 18.f, 2, 8);
    Place(Preset, 1, 1, {0, 28}, 49.f, -21.f, 1, 7);
    Place(Preset, 1, 2, {0, 0, 40}, 76.f, 22.f, 3, 8);
    Place(Preset, 1, 3, {35, 0, 9}, 64.f, -33.f, 1, 7);
    Place(Preset, 1, 4, {0, 0, 37}, 42.f, 43.f, 3, 8);
    Place(Preset, 1, 5, {0, 25}, 61.f, 38.f, 3, 8);
    Place(Preset, 1, 6, {36, 0, 7}, 89.f, -19.f, 2, 8);
    Place(Preset, 1, 7, {0, 24}, 106.f, 2.f, 2, 7);
    Place(Preset, 1, 8, Cavalry(20, TEXT("undead_cavalry")), 93.f, 36.f, 3, 6);
    Place(Preset, 1, 9, {33, 0, 10}, 41.f, -40.f, 1, 8);
    SetIndividual(Preset, 0, 0, Kind::Hero, -51.f, 10.f);
    SetIndividual(Preset, 1, 0, Kind::Grave, LegionCamp.x + 8.f, LegionCamp.y);
    SetIndividual(Preset, 1, 1, Kind::Hero, 79.f, -11.f);
}

void EnlargeSoLeyl(FMissionPreset& Preset)
{
    // Retain the original fording line and put the added defenders on the bank or in reserve.
    Place(Preset, 0, 5, Cavalry(22, TEXT("orc_cavalry")), -67.f, -38.f, 1, 5);
    Place(Preset, 0, 6, {38, 0}, -49.f, -43.f, 1, 8);
    Place(Preset, 0, 7, {0, 30}, -53.f, -22.f, 1, 8);
    Place(Preset, 0, 8, Infantry({44, 0}, TEXT("orc_veteran_swords")), -79.f, 0.f, 2, 8);
    Place(Preset, 0, 9, {0, 31}, -52.f, 56.f, 3, 8);
    Place(Preset, 0, 10, Cavalry(23, TEXT("orc_veteran_cavalry")), -75.f, 33.f, 3, 5);
    SetIndividual(Preset, 0, 3, Kind::Troll, -36.f, -8.f);

    Place(Preset, 1, 6, {34, 0, 9}, 27.f, -36.f, 1, 7);
    Place(Preset, 1, 7, {0, 29}, 37.f, 38.f, 3, 7);
    Place(Preset, 1, 8, {32, 0, 13}, 70.f, -14.f, 1, 7);
    Place(Preset, 1, 9, {0, 0, 43}, 73.f, 13.f, 2, 7);
    Place(Preset, 1, 10, {35, 0, 10}, 86.f, -4.f, 2, 7);
    Place(Preset, 1, 11, {0, 29}, 84.f, 43.f, 3, 7);
    SetIndividual(Preset, 1, 0, Kind::Hero, 47.f, 15.f);
    constexpr int32 ArrivalSeconds[] = {0, 0, 55, 55, 110, 110, 0, 0, 55, 55, 110, 110};
    for (int32 Slot = 0; Slot < UE_ARRAY_COUNT(ArrivalSeconds); ++Slot)
        Preset.Roster[MissionRosterIndex(1, Slot)].ArrivalSeconds = ArrivalSeconds[Slot];
}
}

FString FMergonEpisode::MenuName() const
{
    const FText Number = ChapterNumber == 1 ? LOCTEXT("ChapterOne", "I") : LOCTEXT("ChapterTwo", "II");
    return FText::Format(LOCTEXT("EpisodeTitle", "{0}. {1} · {2}. {3}"),
        Number, Chapter, FText::AsNumber(EpisodeNumber), Title).ToString();
}

TConstArrayView<FMergonEpisode> RegimentMergon::Episodes()
{
    static const FText ChapterOne = LOCTEXT("ForgottenGrievances", "Забытые обиды");
    static const FText ChapterTwo = LOCTEXT("FallOfElagon", "Падение Элагона");
    static const FText Decker = LOCTEXT("Decker", "Деккер");
    static const FMergonEpisode Data[] = {
        {MissionFirstEncounterId, ChapterOne, LOCTEXT("FirstEncounter", "Первая встреча"),
            LOCTEXT("Lognir", "Логнир"), {}, LOCTEXT("Column", "Прикройте королевскую колонну"), 1, 1},
        {TimeCup, ChapterOne, LOCTEXT("TimeCup", "Чаша Времени"),
            {}, {}, LOCTEXT("CupClearing", "Поляна у Чаши Времени"), 1, 2, true},
        {GoldenLion, ChapterOne, LOCTEXT("GoldenLion", "Гибель Златоокого Льва"),
            LOCTEXT("Lion", "Златоокий Лев"), Decker, LOCTEXT("UmbralGate", "Ворота Умбрельштада"), 1, 3},
        {MissionLargeSoLeylId, ChapterOne, LOCTEXT("DeckerMercy", "Милосердие Деккера"),
            {}, Decker, LOCTEXT("SoLeylFord", "Центральный брод Со-Лейла"), 1, 4},
        {MissionSinenaBridgeId, ChapterTwo, LOCTEXT("LastBridge", "Последний мост"),
            LOCTEXT("Evian", "Эвиан"), {}, LOCTEXT("NorthBridgeExit", "Северный выход с моста"), 2, 1},
        {MageCouncil, ChapterTwo, LOCTEXT("MageCouncil", "Совет магов"),
            LOCTEXT("Tian", "Тиан"), {}, LOCTEXT("CutOffAllies", "Позиция отрезанного отряда"), 2, 2, true},
        {BloodScorpion, ChapterTwo, LOCTEXT("BloodScorpion", "Кровавый Скорпион"),
            LOCTEXT("Deldir", "Д’эльдир"), Decker, LOCTEXT("LegionHeadquarters", "Внешний штаб Легиона"), 2, 3, true},
    };
    return Data;
}

const FMergonEpisode* RegimentMergon::FindEpisode(FGuid Id)
{
    return Algo::FindBy(Episodes(), Id, &FMergonEpisode::Id);
}

const FMergonLayout* RegimentMergon::FindLayout(FGuid Id)
{
    static const TMap<FGuid, FMergonLayout> Layouts = {
        {MissionFirstEncounterId, {{
            Patch(Feature::Road, -96.f, -5.f, 90.f, 5.f),
            Patch(Feature::Forest, -67.f, -49.f, -31.f, -16.f),
            Patch(Feature::Forest, -67.f, 16.f, -31.f, 49.f),
            Patch(Feature::Forest, -25.f, -51.f, 21.f, -41.f),
            Patch(Feature::Forest, -25.f, 41.f, 21.f, 51.f),
            Patch(Feature::Forest, 26.f, -49.f, 64.f, -18.f),
            Patch(Feature::Forest, 26.f, 18.f, 64.f, 49.f)}}},
        {TimeCup, {{
            Patch(Feature::Road, -83.f, -7.f, 40.f, 7.f),
            Patch(Feature::Road, 31.f, -45.f, 43.f, 7.f),
            Patch(Feature::Road, 31.f, -45.f, 79.f, -35.f),
            Patch(Feature::Forest, -15.f, -63.f, 25.f, -12.f),
            Patch(Feature::Forest, -6.f, 25.f, 64.f, 62.f),
            Patch(Feature::Forest, 50.f, -27.f, 69.f, -11.f)}, {}, CupClearing, EMergonLandmark::Relic}},
        {GoldenLion, Umbrelstadt()},
        {MageCouncil, {{
            Patch(Feature::Road, -102.f, 25.f, 90.f, 34.f),
            Patch(Feature::PloughedField, -43.f, -61.f, -15.f, 14.f),
            Patch(Feature::PloughedField, 38.f, -47.f, 87.f, 5.f),
            Patch(Feature::Marsh, -1.f, -62.f, 13.f, 12.f),
            Patch(Feature::Hedge, 17.f, 44.f, 40.f, 48.f)}, {}, ReliefPoint, EMergonLandmark::Relief}},
        {BloodScorpion, {{
            Patch(Feature::Road, -92.f, -3.f, 82.f, 7.f),
            Patch(Feature::Forest, -25.f, 29.f, 8.f, 64.f),
            Barrier(Structure::CampPalisade, 23.f, -55.f, 26.f, -9.f),
            Barrier(Structure::CampPalisade, 23.f, 13.f, 26.f, 52.f),
            Barrier(Structure::CampPalisade, 26.f, -55.f, 72.f, -52.f),
            Barrier(Structure::CampPalisade, 26.f, 49.f, 72.f, 52.f)}, {}, LegionCamp, EMergonLandmark::Camp}},
    };
    return Layouts.Find(Id);
}

void RegimentMergon::AppendTerrain(FGuid Id, std::vector<battle::Obstacle>& Areas, bool bBlockingOnly)
{
    if (const auto* Layout = FindLayout(Id))
        for (const auto& Piece : Layout->Pieces)
            if (!bBlockingOnly || battle::TerrainBlocksMovement(Piece.Area))
                Areas.push_back(Piece.Area);
}

bool RegimentMergon::IsHiddenAmbushArrival(FGuid Id, int32 Team, int32 ArrivalSeconds)
{
    return Id == MissionFirstEncounterId && Team == 1 && ArrivalSeconds > 0;
}

bool RegimentMergon::LoadStandalone(FGuid Id, const FRegimentEraDefinition& Era, FMissionPreset& OutPreset)
{
    struct FBuilder { FGuid Id; void (*Create)(FMissionPreset&); };
    const FBuilder Builders[] = {
        {MissionFirstEncounterId, MakeFirstEncounter}, {TimeCup, MakeTimeCup}, {GoldenLion, MakeGoldenLion},
        {MageCouncil, MakeMageCouncil}, {BloodScorpion, MakeBloodScorpion}
    };
    const auto Builder = std::ranges::find(Builders, Id, &FBuilder::Id);
    if (Builder == std::end(Builders))
        return false;

    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, Era);
    Preset.Id = Id;
    Preset.HistoricalIdentity = Id;
    Preset.bDirectDeployment = true;
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.Era.BlueFaction = TEXT("humans");
    Preset.Era.OrangeFaction = TEXT("undead");
    for (auto& Entry : Preset.Roster)
        Entry.bEnabled = false;
    Builder->Create(Preset);
    ApplyEpisode(Preset);
    OutPreset = MoveTemp(Preset);
    return true;
}

void RegimentMergon::ApplyEpisode(FMissionPreset& Preset)
{
    const auto* Episode = FindEpisode(Preset.Id);
    if (!Episode)
        return;

    Preset.Name = Episode->Title.ToString();
    Preset.bReadOnlyPreset = true;
    const FGuid Id = Preset.Id;
    if (Id == MissionFirstEncounterId)
        Preset.Briefing = LOCTEXT("FirstBrief",
            "Логнир ведёт королевскую пехоту и Кольцо Власти по лесной дороге. Передовой дозор заметил эльфов. "
            "Продвигайтесь по дороге, прикройте магов и сохраните строй при встрече с противником. "
            "Разгромите неприятеля или к концу боя сохраните большую долю исходного войска в строю.").ToString();
    else if (Id == TimeCup)
        Preset.Briefing = LOCTEXT("CupBrief",
            "После столкновения у лесной дороги эльфийский дозор согласился провести королевское войско к Чаше Времени. "
            "Орки заняли подступы к поляне. Ведите пехоту синей группы 1 по дороге в обход чащи. "
            "Выведите на поляну хотя бы половину исходного состава её полка в строю. Эпизод — игровая адаптация.").ToString();
    else if (Id == GoldenLion)
        Preset.Briefing = LOCTEXT("LionBrief",
            "Поход приводит людей к Умбрельштадту. Златоокий Лев строит войско перед западными воротами. "
            "Деккер уже вывел Проклятый легион на поле перед деревянным мостом. Удержите подход и разгромите Легион "
            "или к концу боя сохраните большую долю исходного войска в строю.").ToString();
    else if (Id == MissionLargeSoLeylId)
    {
        Preset.Briefing = LOCTEXT("FordBrief",
            "После боя у Умбрельштадта войска Деккера идут через Сухое море. Три орочьих племени держат брод у Со-Лейла. "
            "Используйте тотемы Снежного Волка, Саблезубого Тигра и Каменного Тура. "
            "Легион приходит несколькими волнами. Разбейте их или продержитесь восемь минут. "
            "Легион побеждает, если уничтожит оборону или проведёт через центральный брод два полка, "
            "сохранивших не менее половины исходного состава.").ToString();
        EnlargeSoLeyl(Preset);
    }
    else if (Id == MissionSinenaBridgeId)
        Preset.Briefing = LOCTEXT("BridgeBrief",
            "Проклятый легион идёт на Элагон с юга. Эвиан держит мост Синены через Илдер. "
            "Между каменными стражами на обоих берегах стоят двое открытых ворот. "
            "Арбалетчики и иллюзионист держат южную пару башен. Задержите передовые отряды у первой баррикады. "
            "Отведите уцелевших ко второй баррикаде, где стоят пехота и берсеркеры. "
            "Удерживайте северный выход восемь минут. Легион побеждает, если разгромит оборону "
            "или проведёт через мост два полка, сохранивших не менее половины исходного состава. "
            "Численность отрядов уменьшена для игры.").ToString();
    else if (Id == MageCouncil)
        Preset.Briefing = LOCTEXT("CouncilBrief",
            "После боя за мост Тиан выводит полевой отряд на помощь арбалетчикам и магу воды, "
            "отрезанным на востоке. Прикройте выдвижение магией воздуха. "
            "К позиции союзников должны выйти оба пехотных полка синей группы 3, "
            "сохранившие не менее половины исходного состава в строю. Эпизод — игровая адаптация.").ToString();
    else if (Id == BloodScorpion)
        Preset.Briefing = LOCTEXT("ScorpionBrief",
            "Сведения спасённого отряда выводят Д’эльдира к внешнему лагерю Легиона. "
            "Стрелки и берсеркер прикрывают мечников. Пройдите через разрыв в частоколе к командной площадке Деккера. "
            "До неё должен дойти пехотный полк синей группы 2, сохранив не менее половины исходного состава в строю. "
            "Эпизод — игровая адаптация.").ToString();
}

#undef LOCTEXT_NAMESPACE
