#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "RegimentSiegePresentation.h"
#include "RegimentSiegePotential.h"
#include "RegimentGameModules.h"
#include "RegimentHillPresentation.h"
#include "RegimentMissionScenario.h"
#include "RegimentPalaepaphosEarthworks.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Control.h"
#include "battle/FieldPotential.h"
#include "battle/FortressSiege.h"
#include "battle/Magic.h"
#include "battle/MarchMission.h"
#include "battle/Simulation.h"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegePotentialViewTest, "RegimentBattle.Eras.SiegePotentialView",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegePotentialViewTest::RunTest(const FString&)
{
    using namespace RegimentSiegePotential;
    TestTrue(TEXT("Siege maps suppress floating battle labels"),
        IsMapMode(EMode::Walls) && IsMapMode(EMode::Attack) && IsMapMode(EMode::Defense));
    TestFalse(TEXT("Motion preserves floating battle labels"), IsMapMode(EMode::Motion));
    TestFalse(TEXT("Off preserves floating battle labels"), IsMapMode(EMode::Off));
    TestTrue(TEXT("Disabled by default"), FView{}.Mode == EMode::Off);
    TestTrue(TEXT("The open-field cycle ends after motion"), NextMode(EMode::Motion, false) == EMode::Off);
    TestTrue(TEXT("The siege cycle starts with ramparts"), NextMode(EMode::Off, true) == EMode::Walls);
    TestTrue(TEXT("Attack follows ramparts"), NextMode(EMode::Walls, true) == EMode::Attack);
    TestTrue(TEXT("Defense follows attack"), NextMode(EMode::Attack, true) == EMode::Defense);
    TestTrue(TEXT("Defense returns to off"), NextMode(EMode::Defense, true) == EMode::Off);
    TestTrue(TEXT("The siege shortcut enters the siege cycle from motion"), NextMode(EMode::Motion, true) == EMode::Walls);
    TestTrue(TEXT("Motion launch option"), ParseMode(TEXT("MOTION")) == EMode::Motion);
    TestTrue(TEXT("Ground launch option aliases attack"), ParseMode(TEXT("ground")) == EMode::Attack);
    TestTrue(TEXT("Attack launch option"), ParseMode(TEXT("ATTACK")) == EMode::Attack);
    TestTrue(TEXT("Defense launch option"), ParseMode(TEXT("defense")) == EMode::Defense);
    TestTrue(TEXT("Walls launch option"), ParseMode(TEXT("WALLS")) == EMode::Walls);
    TestTrue(TEXT("Unknown launch option leaves it off"), ParseMode(TEXT("other")) == EMode::Off);
    TestEqual(TEXT("Attack uses an absolute 0-100 scale"), Heat(EMode::Attack, 50.f), .5f);
    TestEqual(TEXT("Defense uses the same absolute scale"), Heat(EMode::Defense, 50.f), .5f);
    TestEqual(TEXT("Zero potential is cool"), Heat(EMode::Attack, 0.f), 0.f);
    TestEqual(TEXT("Maximum potential is hot"), Heat(EMode::Defense, 100.f), 1.f);
    TestEqual(TEXT("First rank is hot"), Heat(EMode::Walls, 1.f), 1.f);
    TestEqual(TEXT("Sixth rank is cool"), Heat(EMode::Walls, 6.f), 0.f);

    battle::World World;
    World.scenario.fortress.emplace();
    World.scenario.siege_segments = {
        {{-2.f, -1.f, 2.f, 1.f}, battle::SiegeSegmentKind::Gate},
        {{-2.f, 9.f, 2.f, 11.f}, battle::SiegeSegmentKind::OuterGate},
    };
    World.siege_segments.resize(2);
    World.tick = 50;
    World.gate_jams = {
        {.segment = 1, .unit = {1}, .marked_tick = 49},
        {.segment = 1, .unit = {2}, .marked_tick = 50},
        {.segment = 2, .unit = {3}, .marked_tick = 50},
        {.segment = 2, .unit = {4}},
    };
    FView View;
    View.Mode = EMode::Motion;
    const auto RefreshMarkers = [&]
    {
        UpdateJamMarkers(View, World, [](const battle::Vec3& Point) { return FVector(Point.x, Point.y, Point.z); });
    };
    RefreshMarkers();
    if (TestEqual(TEXT("Motion shows one marker per blocked gate"), View.JamMarkers.Num(), 2))
    {
        TestEqual(TEXT("The inner gate groups both confirmed units"), View.JamMarkers[0].Blocked, 2);
        TestEqual(TEXT("The outer gate ignores unconfirmed units"), View.JamMarkers[1].Blocked, 1);
        TestEqual(TEXT("The outer marker is anchored at the gate"), View.JamMarkers[1].Location.Y, 10.);
    }

    World.units.resize(2);
    World.units[0].id = {1};
    World.units[0].pose.position.x = 15.f;
    auto& FrozenFigure = World.units[1];
    FrozenFigure.id = {2};
    World.magic_effects.push_back({.spell = battle::SpellKind::BookTimeStasis, .expires_tick = World.tick + 120,
        .location = FrozenFigure.pose.position,
        .time_length_m = 20.f, .time_width_m = 10.f});
    RefreshMarkers();
    if (TestEqual(TEXT("Both reasons share the same gate anchor"), View.JamMarkers.Num(), 2))
    {
        TestEqual(TEXT("Magical immobilization has its own count"), View.JamMarkers[0].Immobilized, 1);
        TestEqual(TEXT("The other unit retains its jam count"), View.JamMarkers[0].Blocked, 1);
    }

    World.magic_effects.clear();
    RefreshMarkers();
    if (TestEqual(TEXT("Both gates remain marked after stasis"), View.JamMarkers.Num(), 2))
    {
        TestEqual(TEXT("Expired stasis removes the immobilization badge"), View.JamMarkers[0].Immobilized, 0);
        TestEqual(TEXT("Both units return to the ordinary jam count"), View.JamMarkers[0].Blocked, 2);
    }

    World.gate_jams[0].cleared_tick = World.gate_jams[1].cleared_tick = World.tick;
    RefreshMarkers();
    if (TestEqual(TEXT("A recent clearance retains the gate marker"), View.JamMarkers.Num(), 2))
    {
        TestEqual(TEXT("Recovered units leave the jam count"), View.JamMarkers[0].Blocked, 0);
        TestEqual(TEXT("The gate shows both successful clearances"), View.JamMarkers[0].Cleared, 2);
    }
    World.tick += 40;
    RefreshMarkers();
    TestEqual(TEXT("Clearance expires after two battle seconds"), View.JamMarkers.Num(), 1);
    View.Mode = EMode::Off;
    RefreshMarkers();
    TestTrue(TEXT("Turning off debug removes gate markers"), View.JamMarkers.IsEmpty());
    View.Mode = EMode::Attack;
    RefreshMarkers();
    TestEqual(TEXT("The attack map also shows gate jams"), View.JamMarkers.Num(), 1);
    World.gate_jams.clear();
    RefreshMarkers();
    TestTrue(TEXT("A reset removes the previous gate markers"), View.JamMarkers.IsEmpty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFieldPotentialViewTest, "RegimentBattle.Eras.FieldPotentialView",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFieldPotentialViewTest::RunTest(const FString&)
{
    using namespace RegimentSiegePotential;
    using battle::FieldRejection;
    using battle::FieldSector;
    TestTrue(TEXT("Ctrl+F8 enters field opportunities before motion"), NextMode(EMode::Off, false) == EMode::Field);
    TestTrue(TEXT("Motion follows field opportunities"), NextMode(EMode::Field, false) == EMode::Motion);
    TestTrue(TEXT("Field launch option is case independent"), ParseMode(TEXT("FIELD")) == EMode::Field);
    TestTrue(TEXT("Field launch is only available outside siege"),
        IsModeAvailable(EMode::Field, false) && !IsModeAvailable(EMode::Field, true));
    TestFalse(TEXT("Field opportunities leave regiment selection enabled"), IsMapMode(EMode::Field));

    TestFalse(TEXT("New battles default to established command rules"), UseTacticalCommand(TEXT("")));
    TestTrue(TEXT("New battles can opt into tactical command"), UseTacticalCommand(TEXT("-RegimentTacticalCommand")));
    TestFalse(TEXT("The legacy override takes precedence"),
        UseTacticalCommand(TEXT("-RegimentTacticalCommand -RegimentLegacyCommand")));

    FView View;
    TestFalse(TEXT("Off skips field scoring"), ShouldSampleField(View, 41, 5));
    View.Mode = EMode::Field;
    TestTrue(TEXT("Opening field opportunities samples the current selection"), ShouldSampleField(View, 41, 5));
    View.LastPotentialTick = 41;
    View.LastFieldRegiment = 5;
    TestFalse(TEXT("The same snapshot and selection are reused"), ShouldSampleField(View, 41, 5));
    TestTrue(TEXT("A paused selection change is sampled"), ShouldSampleField(View, 41, 6));
    TestTrue(TEXT("A newly published tick is sampled"), ShouldSampleField(View, 42, 5));

    const auto SlopedGround = [](const battle::Vec3& Point) { return FVector(100. * Point.x, 100. * Point.y, 13. * Point.x); };
    const battle::Vec3 MoverAt{-2.f, -1.f, 0.f};
    battle::FieldPotential Potential;
    BuildFieldView(View, Potential, MoverAt, true, SlopedGround);
    const auto NoSelection = View.FieldStatus;
    TestFalse(TEXT("An empty selection has an instruction"), NoSelection.IsEmpty());
    Potential.mover = {5};
    BuildFieldView(View, Potential, MoverAt, true, SlopedGround);
    TestFalse(TEXT("No observed enemy is explained separately"), View.FieldStatus.EqualTo(NoSelection));
    const auto NoEnemy = View.FieldStatus;
    Potential.observations.push_back({.regiment = {3}, .allegiance = battle::command::Allegiance::Enemy});
    BuildFieldView(View, Potential, MoverAt, true, SlopedGround);
    TestFalse(TEXT("A known enemy without a maneuver is explained separately"), View.FieldStatus.EqualTo(NoEnemy));

    Potential.target = {3};
    Potential.candidates = {
        {.sector = FieldSector::Front, .pose = {{1.f, 2.f, 0.f}, 1.57f}, .score = 7.f, .target = {3}},
        {.sector = FieldSector::LeftFlank, .pose = {{3.f, 2.f, 0.f}, 0.f}, .score = 12.f,
            .route = {{{0.f, 1.f, 0.f}, 0.f}, {{3.f, 2.f, 0.f}, 0.f}}, .target = {3}},
        {.sector = FieldSector::RearLeft, .rejection = FieldRejection::RearScreened,
            .pose = {{5.f, 2.f, 0.f}, -1.57f}, .target = {3}},
    };
    Potential.selected = 1;
    BuildFieldView(View, Potential, MoverAt, true, SlopedGround);
    if (TestEqual(TEXT("Each observed contact approach has a region"), View.Patches.Num(), 3) &&
        TestEqual(TEXT("Each region carries diagnostics"), View.FieldMarkers.Num(), 3))
    {
        TestTrue(TEXT("The indicated winner follows the planner"), View.FieldMarkers[1].bPreferred);
        TestTrue(TEXT("A higher score is visibly warmer"), View.Patches[1].Color.R > View.Patches[0].Color.R);
        TestTrue(TEXT("A screened rear is neutral"), FMath::IsNearlyEqual(View.Patches[2].Color.R, View.Patches[2].Color.G) &&
            FMath::IsNearlyEqual(View.Patches[2].Color.G, View.Patches[2].Color.B));
        TestTrue(TEXT("A screened rear identifies the rejection"), View.FieldMarkers[2].bRejected &&
            !View.FieldMarkers[2].Reason.IsEmpty());
        for (const auto& Point : View.Patches[1].Rim)
            TestTrue(TEXT("Patch corners follow the slope"), FMath::IsNearlyEqual(Point.Z, .13 * Point.X + FieldLiftCm));
    }
    if (TestEqual(TEXT("Only the preferred route is shown"), View.Routes.Num(), 1))
        TestEqual(TEXT("The route starts at the selected regiment"), View.Routes[0][0].X, -200.);
    Potential.observations[0].regiment = {4};
    BuildFieldView(View, Potential, MoverAt, true, SlopedGround);
    TestTrue(TEXT("A target without a matching observation reveals no positions"),
        View.Patches.IsEmpty() && View.Routes.IsEmpty());
    BuildFieldView(View, Potential, MoverAt, false, SlopedGround);
    TestFalse(TEXT("Inactive command rules are explained separately"), View.FieldStatus.EqualTo(NoEnemy));
    BuildFieldView(View, {}, MoverAt, true, SlopedGround);
    TestTrue(TEXT("Clearing the selection removes stale regions and routes"), View.Patches.IsEmpty() && View.Routes.IsEmpty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeClimbJamMarkersTest, "RegimentBattle.Eras.SiegeClimbJamMarkers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeClimbJamMarkersTest::RunTest(const FString&)
{
    using namespace battle;
    using namespace RegimentSiegePotential;
    World State;
    State.tick = 100;
    State.scenario.fortress = MarchFortressLayout({360, 260}, MarchTerrain::EasternDaykan);
    const auto& Fort = *State.scenario.fortress;
    State.scenario.siege_segments = MarchFortressSegments(Fort);
    State.siege_segments.resize(State.scenario.siege_segments.size(), {1});

    const auto Ladders = FortressRoofLadderPaths(Fort);
    const Vec3 Roof{-51.56f, -45.f, 7.58f};
    const auto Flight = std::ranges::find_if(Ladders, [&](const auto& Ladder)
    {
        return Ladder.roof_lip && Distance(Ladder.upper, Roof) < 3.5f && Ladder.lower.y > Roof.y;
    });
    if (!TestTrue(TEXT("The western Daykan roof has a usable ladder"), Flight != Ladders.end()))
        return false;
    const uint32 Ascent = 1 + 2 * uint32(Fort.ladder_feet.size() + FortressGroundStairs(Fort).size()
        + (Flight - Ladders.begin()));
    const auto Queue = [&](UnitId Id, uint32 Departure, Vec3 Position, Tick Stall)
    {
        auto& Unit = State.units.emplace_back();
        Unit.id = Id;
        Unit.alive = true;
        Unit.pose.position = Position;
        State.fortress_climbs.push_back({.unit = Id, .departure = Departure, .queued_tick = 1,
            .requested_tick = State.tick, .observed_tick = State.tick, .stalled_ticks = Stall, .sample = Position});
    };
    Queue({1}, Ascent, Flight->lower, 40);
    const auto Trapped = Flight->lower + (Flight->upper - Flight->lower) * .4f;
    Queue({2}, Ascent, Trapped, 80);
    Queue({3}, Ascent + 1, Flight->upper, 40);
    if (!TestEqual(TEXT("BattleCore supplies all three blocked climbers"), int32(SiegeClimbJamsDebug(State).size()), 3))
        return false;

    FView View;
    const auto WorldLocation = [](const Vec3& Point) { return FVector(100. * Point.x, 100. * Point.y, 100. * Point.z); };
    const auto Refresh = [&] { UpdateJamMarkers(View, State, WorldLocation); };
    for (const EMode Mode : {EMode::Motion, EMode::Defense})
    {
        View.Mode = Mode;
        Refresh();
        if (TestEqual(TEXT("The two ascenders share a marker and descent has its own"), View.JamMarkers.Num(), 2))
        {
            TestTrue(TEXT("The ascent marker follows the longest-stalled climber"),
                View.JamMarkers[0].Location.Equals(WorldLocation(Trapped), .01));
            TestTrue(TEXT("The ascent label shows both soldiers and the longest wait"),
                View.JamMarkers[0].Climb && View.JamMarkers[0].Climb->Label() == TEXT("Подъём · 2 чел. · 4 с"));
            TestTrue(TEXT("The descent label reports its own count and wait"),
                View.JamMarkers[1].Climb && View.JamMarkers[1].Climb->Label() == TEXT("Спуск · 1 чел. · 2 с"));
        }
    }
    View.Mode = EMode::Off;
    Refresh();
    TestTrue(TEXT("Turning off debug clears the ladder markers"), View.JamMarkers.IsEmpty());
    View.Mode = EMode::Attack;
    Refresh();
    TestEqual(TEXT("Reopening the map shows jams still in progress"), View.JamMarkers.Num(), 2);
    State.fortress_climbs.clear();
    Refresh();
    TestTrue(TEXT("When the ladder clears the overlay discards its labels"), View.JamMarkers.IsEmpty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeDeviceLabelTest, "RegimentBattle.Eras.SiegeDeviceLabels",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeDeviceLabelTest::RunTest(const FString&)
{
    using namespace battle;
    using namespace RegimentSiegePotential;
    using Kind = SiegePotentialKind;
    World WorldState;
    WorldState.scenario.fortress.emplace().wall_half_thickness = .8f;
    auto& Ladder = WorldState.siege_equipment.emplace_back();
    Ladder.pose.position = {-52.45f, -30.f, 0.f};
    Ladder.outer_landing = Vec3{-50.f, -30.f, 4.8f};
    auto& Ram = WorldState.siege_equipment.emplace_back();
    Ram.kind = SiegeEquipmentKind::Ram;
    Ram.pose.position = {-54.f, -20.f, 0.f};
    auto& Tower = WorldState.siege_towers.emplace_back();
    Tower.pose.position = {-55.f, -35.f, 0.f};
    Tower.landing = {-50.f, -35.f, 4.8f};
    Tower.phase = SiegeTowerPhase::Deployed;
    Tower.remaining_hits = 3;

    const auto Label = [&](EMode Mode, Kind Type, Vec3 Position, float Value)
    {
        const TCHAR* Device = DeviceSourceLabel(Mode, WorldState, {Position, Type, Value});
        return FString(Device ? Device : TEXT(""));
    };
    TestEqual(TEXT("Ladder equipment peak"), Label(EMode::Attack, Kind::Equipment, {-52.45f, -30.f, 0.f}, 93.f),
        FString(TEXT("Лестница")));
    TestEqual(TEXT("Ram equipment peak"), Label(EMode::Attack, Kind::Equipment, {-54.f, -20.f, 0.f}, 96.f),
        FString(TEXT("Таран")));
    TestEqual(TEXT("Tower equipment peak"), Label(EMode::Attack, Kind::Equipment, {-55.f, -35.f, 0.f}, 98.f),
        FString(TEXT("Осадная башня")));
    TestTrue(TEXT("A parked ladder does not mark a defense post"),
        Label(EMode::Defense, Kind::Threat, {-46.5f, -30.f, 0.f}, 96.f).IsEmpty());

    WorldState.siege_equipment.front().phase = SiegeEquipmentPhase::Emplaced;
    TestEqual(TEXT("Attached ladder entrance is at its foot"),
        Label(EMode::Attack, Kind::Entrance, {-52.45f, -30.f, 0.f}, 95.f), FString(TEXT("Лестница")));
    TestEqual(TEXT("The ladder defense post is on the ground inside its landing"),
        Label(EMode::Defense, Kind::Threat, {-46.5f, -30.f, 0.f}, 96.f), FString(TEXT("У лестницы")));
    TestEqual(TEXT("The tower defense post is on the ground inside its landing"),
        Label(EMode::Defense, Kind::Threat, {-46.5f, -35.f, 0.f}, 98.f), FString(TEXT("У осадной башни")));
    TestTrue(TEXT("An ordinary threatened wall at the same position keeps its generic label"),
        Label(EMode::Defense, Kind::Threat, {-46.5f, -35.f, 0.f}, 80.f).IsEmpty());
    TestTrue(TEXT("Nearby but separate peaks keep their generic labels"),
        Label(EMode::Defense, Kind::Threat, {-46.4f, -35.f, 0.f}, 98.f).IsEmpty());
    TestTrue(TEXT("A breach is not relabeled as equipment"),
        Label(EMode::Attack, Kind::Breach, {-52.45f, -30.f, 0.f}, 100.f).IsEmpty());

    World GateWorld;
    const auto& Fort = GateWorld.scenario.fortress.emplace(MarchFortressLayout({}, MarchTerrain::EasternDaykan));
    GateWorld.scenario.siege_segments = MarchFortressSegments(Fort);
    GateWorld.siege_segments.resize(GateWorld.scenario.siege_segments.size(), {SiegeGateHits, 0});
    const auto Gate = FortressOuterGateSegment(GateWorld);
    if (!TestTrue(TEXT("Daykan has an outer gate"), Gate != 0))
        return false;
    const float Scale = Fort.wall_half_thickness / .8f;
    const auto Threshold = SiegeSegmentAimPoint(GateWorld, Gate);
    const auto Decks = MarchAuxiliaryFortressDecks(Fort);
    const auto Roof = std::ranges::find_if(Decks, [&](const MarchFortressDeck& Deck)
    {
        return Deck.kind == MarchFortressDeckKind::Gatehouse && FMath::Abs(Deck.center.x * Scale - Threshold.x) < .1f &&
            FMath::Abs(Deck.center.y * Scale - Threshold.y) < .1f;
    });
    if (!TestTrue(TEXT("The outer gate has an authored roof deck"), Roof != Decks.end()))
        return false;
    for (uint64 Id = 1; Id <= 6; ++Id)
    {
        auto& Unit = GateWorld.units.emplace_back();
        Unit.id = {Id};
        Unit.independent_team = Id == 5 ? 1 - Fort.defending_team : Fort.defending_team;
        Unit.alive = Id != 6;
        Unit.pose.position = Roof->center * Scale + Vec3{0.f, 0.f, Fort.center.z};
    }
    const auto Shoulder = Vec3{Threshold.x + 5.f * Scale, Threshold.y + FMath::Max(8.f, 5.5f * Scale), Fort.center.z};
    const auto Manning = SiegeGateRoofManningDebug(GateWorld);
    const SiegePotentialPoint GatePost{Shoulder, Kind::Gatehouse, 72.f};
    TestEqual(TEXT("The gate shoulder identifies its roof and counts only living defenders"),
        GateRoofSourceLabel(EMode::Defense, Manning, GatePost), FString(TEXT("Ворота · крыша 4/4")));
    TestTrue(TEXT("The attack map leaves gate labels unchanged"), GateRoofSourceLabel(EMode::Attack, Manning, GatePost).IsEmpty());
    TestTrue(TEXT("A broken gate keeps the generic defense label"),
        GateRoofSourceLabel(EMode::Defense, Manning, {Shoulder, Kind::Gatehouse, 100.f}).IsEmpty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeCourtLabelTest, "RegimentBattle.Eras.SiegeCourtLabels",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeCourtLabelTest::RunTest(const FString&)
{
    using namespace RegimentSiegePotential;
    const FBox2D Area({6., 74.}, {314., 220.});
    TArray<FBox2D> Used;
    for (const FVector2D Anchor : {FVector2D(159., 137.), FVector2D(164., 144.), FVector2D(164., 143.)})
    {
        FBox2D Bounds;
        if (!TestTrue(TEXT("Each cluster of court anchors gets a label"),
            PlaceCourtLabel(Anchor, {125., 18.}, Area, Used, Bounds)))
            return false;
        TestTrue(TEXT("The court label stays within the label area"), Area.IsInside(Bounds.Min) && Area.IsInside(Bounds.Max));
        TestFalse(TEXT("Court labels do not overlap"), Used.ContainsByPredicate([&](const FBox2D& Prior)
        {
            return Prior.Intersect(Bounds);
        }));
        Used.Add(Bounds);
    }
    FBox2D Edge;
    TestTrue(TEXT("A visible court near the top edge still gets a label"),
        PlaceCourtLabel({15., 32.}, {125., 18.}, Area, Used, Edge));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeTerrainBoundaryTest, "RegimentBattle.Eras.SiegeTerrainBoundary",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeTerrainBoundaryTest::RunTest(const FString&)
{
    using namespace RegimentSiegePotential;
    FView View;
    View.SurfaceVertices = {
        {FVector(0., 0., 0.), FColor::Blue, 0},
        {FVector(4., 0., 0.), FColor::Red, 1},
        {FVector(0., 4., 0.), FColor::Blue, 0}
    };
    AddTerrainTriangle(View, 0, 1, 2);
    double TwiceArea = 0.;
    for (const FIntVector& Face : View.SurfaceTriangles)
    {
        const auto& A = View.SurfaceVertices[Face.X];
        const auto& B = View.SurfaceVertices[Face.Y];
        const auto& C = View.SurfaceVertices[Face.Z];
        TestTrue(TEXT("No terrain face crosses an enclosure boundary"), A.Enclosure == B.Enclosure && B.Enclosure == C.Enclosure);
        TestTrue(TEXT("The wall does not smear attack potential between courts"),
            A.Color == (A.Enclosure == 0 ? FColor::Blue : FColor::Red) &&
            B.Color == A.Color && C.Color == A.Color);
        TwiceArea += FVector::CrossProduct(B.Location - A.Location, C.Location - A.Location).Z;
    }
    TestTrue(TEXT("The split covers the original triangle"), FMath::IsNearlyEqual(TwiceArea, 16., .00001));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMovementFieldTest, "RegimentBattle.Eras.MovementField",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMovementFieldTest::RunTest(const FString&)
{
    using namespace RegimentSiegePotential;
    TestFalse(TEXT("Three 50 ms ticks are below the sample interval"), ShouldSampleMotion(3, 0));
    TestTrue(TEXT("Four 50 ms ticks give the next sample"), ShouldSampleMotion(4, 0));
    TestFalse(TEXT("A paused tick preserves the sample"), ShouldSampleMotion(4, 4));
    TestTrue(TEXT("Five centimeters in one tick is one meter per second"),
        MotionVelocity(FVector::ZeroVector, FVector(.05, 0., 0.)).Equals(FVector(1., 0., 0.)));
    TestTrue(TEXT("Stationary units have zero measured speed"),
        MotionVelocity(FVector(2., 4., 1.), FVector(2., 4., 1.)).IsZero());
    TestTrue(TEXT("The palette distinguishes stationary, walking and fast motion"),
        MotionColor(0.f).B > MotionColor(0.f).G && MotionColor(1.5f).G > MotionColor(1.5f).B &&
        MotionColor(4.f).R > MotionColor(4.f).G);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeTowerRopeTest, "RegimentBattle.Eras.SiegeTowerRopes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeTowerRopeTest::RunTest(const FString&)
{
    using namespace battle;
    using namespace RegimentSiegePresentation;
    const FTransform Body(FRotator(0., 34., 0.), FVector(470., 230., -85.), FVector(114., 114., 151.));
    const auto Bridge = [&](SiegeTowerPhase Phase, double Ticks)
    {
        return TowerBridgePose(Body, Phase, Ticks);
    };
    const auto Raised = Bridge(SiegeTowerPhase::Advancing, 0.);
    const auto Middle = Bridge(SiegeTowerPhase::Lowering, .5 * SiegeTowerLowerTicks);
    const auto Lowered = Bridge(SiegeTowerPhase::Deployed, 0.);
    for (const double Side : {-1., 1.})
    {
        const auto RaisedLine = TowerRopePose(Body, Raised, Side);
        const auto MiddleLine = TowerRopePose(Body, Middle, Side);
        const auto LoweredLine = TowerRopePose(Body, Lowered, Side);
        const auto End = [](const FTransform& Line, double Z) { return Line.TransformPosition({0., 0., Z}); };
        TestTrue(TEXT("The upper fairlead moves with the tower, and stays fixed as its bridge turns"),
            End(RaisedLine, -50.).Equals(End(MiddleLine, -50.), .01) &&
            End(RaisedLine, -50.).Equals(End(LoweredLine, -50.), .01));
        TestTrue(TEXT("The lower attachment follows the offset on the moving deck"),
            End(MiddleLine, 50.).Equals(Middle.TransformPosition({Side * 1.41, 3.14, .02}), .01) &&
            End(LoweredLine, 50.).Equals(Lowered.TransformPosition({Side * 1.41, 3.14, .02}), .01));
        TestTrue(TEXT("Both strands pay out as the bridge lowers"),
            RaisedLine.GetScale3D().Z < MiddleLine.GetScale3D().Z &&
            MiddleLine.GetScale3D().Z < LoweredLine.GetScale3D().Z);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCoveredTowerMageTest, "RegimentBattle.Eras.CoveredTowerMage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCoveredTowerMageTest::RunTest(const FString&)
{
    using namespace battle;
    using namespace RegimentSiegePresentation;
    World WorldState;
    WorldState.scenario.fortress = MarchFortressLayout(MarchField{360, 260}, MarchTerrain::EasternDaykan);
    const auto& Fort = *WorldState.scenario.fortress;
    auto& Mage = WorldState.units.emplace_back();
    Mage.id = {1};
    Mage.alive = true;
    Mage.pose.position = MarchFortressTowers(Fort)[1];
    Mage.pose.position.z += MarchFortressTowerWalkHeight(Fort);
    auto& Officer = WorldState.officers.emplace_back();
    Officer.unit = Mage.id;
    Officer.magic_school = MagicSchool::Fire;
    WorldState.controlled = Mage.id;
    TestEqual(TEXT("Selecting the gallery mage opens the correct corner canopy"), SelectedMageTower(&WorldState), 1);
    Mage.pose.position.z -= 1.;
    TestEqual(TEXT("A mage below the gallery keeps its canopy"), SelectedMageTower(&WorldState), INDEX_NONE);
    Mage.pose.position.z += 1.;
    Officer.magic_school = MagicSchool::None;
    TestEqual(TEXT("Selecting a nonmagical officer leaves the canopy visible"), SelectedMageTower(&WorldState), INDEX_NONE);
    Officer.magic_school = MagicSchool::Fire;
    WorldState.controlled = {};
    TestEqual(TEXT("Selecting the mage's marker opens the canopy without possession"),
        SelectedMageTower(&WorldState, Mage.id), 1);
    TestEqual(TEXT("Deselecting the mage closes the canopy on the same tick"), SelectedMageTower(&WorldState), INDEX_NONE);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeEquipmentPoseTest, "RegimentBattle.Eras.SiegeEquipmentPose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeEquipmentPoseTest::RunTest(const FString& Parameters)
{
    using namespace battle;
    using namespace RegimentSiegePresentation;
    World Battle;
    Battle.scenario.fortress.emplace().walk_height = 4.8f;
    const FVector Origin(300., 200., 100.);
    const auto* Mesh = LoadObject<UStaticMesh>(nullptr, RegimentSiegePresentation::LadderAsset);
    if (!TestNotNull(TEXT("The actual cooked exterior-ladder asset loads"), Mesh))
        return false;
    const auto Bounds = Mesh->GetBoundingBox();
    SiegeEquipmentState Ladder;
    Ladder.pose.position = {-9.f, -5.f, 0.f};
    Ladder.kind = SiegeEquipmentKind::Ladder;
    Ladder.phase = SiegeEquipmentPhase::Parked;
    const auto Ground = Origin + FVector(-900., -500., 0.);
    const auto FlatGroundZ = [&Origin](const FVector&) { return Origin.Z; };
    const auto Transform = [&] { return DeviceTransform(Battle, Ladder, Origin, Ground, 0., Bounds, FlatGroundZ); };
    const auto Parked = Transform();
    const auto ParkedFoot = Parked.TransformPosition(LadderRailFoot);
    const auto ParkedTip = Parked.TransformPosition(LadderRailTip);
    TestTrue(TEXT("Both ends are above the ground and level in the actual parked mesh"),
        ParkedFoot.Z >= Ground.Z && ParkedTip.Z >= Ground.Z && FMath::IsNearlyEqual(ParkedTip.Z, ParkedFoot.Z, 1.));
    Ladder.phase = SiegeEquipmentPhase::Carrying;
    const auto Carried = Transform();
    TestTrue(TEXT("The carried ladder stays level near the crew's hands"),
        FMath::IsNearlyEqual(Carried.TransformPosition(LadderRailTip).Z, Ground.Z + 108., 5.) &&
        FMath::IsNearlyEqual(Carried.TransformPosition(LadderRailFoot).Z, Ground.Z + 108., 5.));
    Ladder.phase = SiegeEquipmentPhase::Raising;
    const auto Start = Transform();
    Battle.tick = SiegeLadderRaiseTicks / 2;
    const auto Middle = Transform();
    Battle.tick = SiegeLadderRaiseTicks;
    const auto Top = Transform();
    const auto StartedRail = Start.TransformPosition(LadderRailTip) - Start.TransformPosition(LadderRailFoot);
    const auto SettledRail = Top.TransformPosition(LadderRailTip) - Top.TransformPosition(LadderRailFoot);
    TestTrue(TEXT("The crew raises the tip from behind the foot through an obtuse arc"),
        StartedRail.X < -300. && StartedRail.Z >= 0. && FVector::DotProduct(StartedRail, SettledRail) < 0.);
    TestTrue(TEXT("The tip passes above its final wall contact before leaning forward"),
        Middle.TransformPosition(LadderRailTip).Z > Top.TransformPosition(LadderRailTip).Z);
    TestTrue(TEXT("The grounded rail foot is fixed throughout the lift"),
        Start.TransformPosition(LadderRailFoot).Equals(Top.TransformPosition(LadderRailFoot), .01) &&
        Middle.TransformPosition(LadderRailFoot).Equals(Top.TransformPosition(LadderRailFoot), .01));
    Ladder.phase = SiegeEquipmentPhase::Emplaced;
    TestTrue(TEXT("The final phase preserves the exact rail tip position"), Top.Equals(Transform(), .001));
    TestTrue(TEXT("Upright ladder's foot ends at the simulation placement"),
        Top.TransformPosition(LadderRailFoot).Equals(Ground + FVector(0., 0., LadderRailEnvelope), 1.));

    SiegeEquipmentState Ram;
    Ram.pose.position = {-9.f, 0.f, 0.f};
    Ram.kind = SiegeEquipmentKind::Ram;
    Ram.phase = SiegeEquipmentPhase::Striking;
    Battle.tick = 0;
    const FBox RamBounds(FVector(-120., -270., 0.), FVector(120., 230., 270.));
    const auto RamGround = Origin + FVector(-900., 0., 0.);
    const auto RamTransform = [&] { return DeviceTransform(Battle, Ram, Origin, RamGround, 0., RamBounds, FlatGroundZ); };
    const auto Initial = RamTransform();
    Battle.tick = SiegeRamImpactTicks;
    const auto Strike = RamTransform();
    Battle.tick = SiegeRamPeriodTicks - 1;
    const auto Rest = RamTransform();
    TestTrue(TEXT("Ram advances at the damage tick and recoils afterwards"),
        Strike.GetLocation().X > Initial.GetLocation().X + 20. &&
        Rest.GetLocation().Equals(Initial.GetLocation(), 1.));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosLadderGeometryTest,
    "RegimentBattle.Eras.PalaepaphosLadderGeometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosLadderGeometryTest::RunTest(const FString&)
{
    using namespace battle;
    const MarchField Field{200, 122};
    constexpr auto Map = MarchTerrain::Palaepaphos;
    World Battle;
    Battle.scenario.fortress = MarchFortressLayout(Field, Map);
    auto& Fort = *Battle.scenario.fortress;
    Battle.scenario.siege_segments = MarchFortressSegments(Fort);
    const auto Areas = MarchTerrainAreas(Map, Field);
    const auto Ramp = std::ranges::find(Areas, TerrainFeature::RedoubtRamp, &Obstacle::feature);
    if (!TestTrue(TEXT("The stock field contains the Marcello ditch"), Ramp != Areas.end()))
        return false;
    const auto* Mesh = LoadObject<UStaticMesh>(nullptr, RegimentSiegePresentation::LadderAsset);
    const auto* WallMesh = LoadObject<UStaticMesh>(nullptr,
        TEXT("/BattleScenery/Meshes/AntiqueFortress/FortWall.FortWall"));
    if (!TestNotNull(TEXT("The siege ladder loads"), Mesh) || !TestNotNull(TEXT("The fortress wall loads"), WallMesh))
        return false;

    const auto GroundMesh = BuildRegimentGroundMesh(nullptr, 100. * Field.HalfWidth(), 100. * Field.HalfHeight(),
        Areas, false, false, true);
    const UE::Geometry::FDynamicMeshAABBTree3 GroundTree(&GroundMesh, true);
    const FVector Origin(350., 32000., 75.);
    const auto GroundZ = [&](const FVector& WorldPoint)
    {
        const auto Point = WorldPoint - Origin;
        double Time = 0.;
        int32 Triangle = INDEX_NONE;
        if (GroundTree.FindNearestHitTriangle(FRay3d({Point.X, Point.Y, 1000.}, -FVector::UpVector),
            Time, Triangle))
            return Origin.Z + 1000. - Time;
        AddError(TEXT("Ladder point is off the rendered field"));
        return Origin.Z;
    };
    SiegeEquipmentState Ladder;
    Ladder.kind = SiegeEquipmentKind::Ladder;
    Ladder.pose.position = {std::lerp(Ramp->min_x, Ramp->max_x, .25f),
                            std::lerp(Ramp->min_y, Ramp->max_y, .5f), 0.f};
    const auto TerrainZ = [&](const FVector& Point)
    {
        return Origin.Z + RegimentPalaepaphosReliefCm(Areas, FVector2D(Point - Origin));
    };
    const auto Transform = [&]
    {
        FVector Ground = RegimentTerrainLocation(Ladder.pose.position, Origin, nullptr);
        Ground.Z = TerrainZ(Ground);
        return RegimentSiegePresentation::DeviceTransform(Battle, Ladder, Origin, Ground, 0., Mesh->GetBoundingBox(),
            TerrainZ);
    };
    const auto Parked = Transform();
    const auto &Vertices = Mesh->GetRenderData()->LODResources[0].VertexBuffers.PositionVertexBuffer;
    double LeastClearance = TNumericLimits<double>::Max();
    for (uint32 Index = 0; Index < Vertices.GetNumVertices(); ++Index)
    {
        const auto Wood = Parked.TransformPosition(FVector(Vertices.VertexPosition(Index)));
        LeastClearance = FMath::Min(LeastClearance, Wood.Z - GroundZ(Wood));
    }
    TestTrue(FString::Printf(TEXT("The rendered ladder stays visible over the ditch (clearance %.1f cm)"), LeastClearance),
        LeastClearance >= -3. && LeastClearance <= 24.);

    const auto Segment = std::ranges::find_if(Battle.scenario.siege_segments, [&](const auto& Entry)
    {
        return Entry.kind == SiegeSegmentKind::Wall && Entry.bounds.min_x == Fort.center.x - Fort.half_width - Fort.wall_half_thickness &&
            Entry.bounds.max_x - Entry.bounds.min_x < 2. && Entry.bounds.max_y < Fort.gate_y_offset;
    });
    if (!TestTrue(TEXT("A west wall segment is available outside the offset gate"), Segment != Battle.scenario.siege_segments.end()))
        return false;
    const auto& Box = Segment->bounds;
    const float WallX = .5f * (Box.min_x + Box.max_x);
    Ladder.pose.position = {WallX - SiegeExteriorLadderRunM, .5f * (Box.min_y + Box.max_y), 0.f};
    Ladder.phase = SiegeEquipmentPhase::Emplaced;
    Ladder.siege_segment = uint32(Segment - Battle.scenario.siege_segments.begin()) + 1;
    const auto Raised = Transform();
    const auto Foot = Raised.TransformPosition(FVector(0., 0., 1.2));
    const auto Tip = Raised.TransformPosition(FVector(0., -164., 612.));
    const double Battlement = Origin.Z + WallMesh->GetBoundingBox().Max.Z * (Fort.walk_height / 4.8);
    TestTrue(TEXT("The emplaced ladder's rail foot meets the exterior ground"),
        FMath::Abs(Foot.Z - GroundZ(Foot)) <= 20.);
    TestTrue(FString::Printf(TEXT("The ladder reaches over the wall's battlement (tip %.1f cm, crest %.1f cm)"), Tip.Z, Battlement),
        Tip.Z > Battlement && Tip.X >= Origin.X + 100. * Box.min_x - 8.);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosLadderAssaultTest,
    "RegimentBattle.Eras.PalaepaphosLadderAssault",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosLadderAssaultTest::RunTest(const FString&)
{
    using namespace battle;
    const auto Items = RegimentGameModules::PlayablePresets(TEXT("ancient"), FString{});
    const auto* Item = Items.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionPalaepaphosId; });
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("The real Palaepaphos preset loads through the Antiquity menu"),
        Item && RegimentGameModules::LoadPlayable(TEXT("ancient"), FString{}, *Item, Preset, Error)))
        return false;
    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    auto Created = CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The stock siege starts"), bool(Created)))
        return false;
    auto& World = Created.value;
    struct FLadderTrack
    {
        size_t Index;
        Vec3 InitialPosition;
        RegimentId CarrierCompany;
        Tick LiftStarted = 0;
        uint32 Segment = 0;
        bool bCarried = false;
        TSet<uint64> CarrierSoldiers, AtFoot, Climbing, Landed, FollowOnSoldiers;
        TSet<uint64> OtherCompanies;
    };
    std::vector<FLadderTrack> Ladders;
    for (size_t Index = 0; Index < World.siege_equipment.size(); ++Index)
    {
        const auto& Device = World.siege_equipment[Index];
        if (Device.kind == SiegeEquipmentKind::Ladder && Device.phase == SiegeEquipmentPhase::Parked)
            Ladders.push_back({Index, Device.pose.position});
    }
    if (!TestEqual(TEXT("Four exterior ladders start parked in Palaepaphos"), int32(Ladders.size()), 4))
        return false;
    auto Grid = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    const auto& Fort = *Scenario.fortress;
    const auto OnWallDeck = [&](const UnitState& Soldier)
    {
        return FMath::IsNearlyEqual(Soldier.pose.position.z, Fort.center.z + Fort.walk_height, .05f) &&
            CanStandOnFortressDeck(World, Soldier.pose.position);
    };
    bool bDeckStrike = false;
    for (int32 TickIndex = 0; TickIndex < 4800 && World.outcome == BattleOutcome::Running; ++TickIndex)
    {
        const auto ObstacleCount = World.scenario.obstacles.size();
        if (!TestTrue(TEXT("The unassisted battle steps"), bool(Step(World, {}, {}, Grid))))
            return false;
        if (World.scenario.obstacles.size() != ObstacleCount)
            Grid = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        for (auto& Track : Ladders)
        {
            const auto& Ladder = World.siege_equipment[Track.Index];
            Track.bCarried |= Ladder.phase == SiegeEquipmentPhase::Carrying &&
                Distance(Ladder.pose.position, Track.InitialPosition) > 5.f;
            if (Ladder.phase == SiegeEquipmentPhase::Raising && Ladder.phase_started != Track.LiftStarted)
            {
                Track.LiftStarted = Ladder.phase_started;
                Track.Segment = 0;
                Track.CarrierCompany = Ladder.crew_regiment;
                Track.CarrierSoldiers.Reset();
                for (const UnitId Id : Ladder.crew)
                    if (Id)
                        Track.CarrierSoldiers.Add(Id.value);
                Track.AtFoot.Reset();
                Track.Climbing.Reset();
                Track.Landed.Reset();
                Track.FollowOnSoldiers.Reset();
                Track.OtherCompanies.Reset();
            }
            if (Ladder.phase != SiegeEquipmentPhase::Emplaced || !SiegeSegmentIntact(World, Ladder.siege_segment))
                continue;
            Track.Segment = Ladder.siege_segment;
            const auto Top = Ladder.pose.position + Forward(Ladder.pose.yaw) * SiegeExteriorLadderRunM +
                Vec3{0.f, 0.f, Fort.walk_height};
            for (const UnitId Id : Ladder.crew)
                if (const auto* Soldier = FindUnit(World, Id); Soldier && Soldier->alive &&
                    UnitTeam(World, *Soldier) != Fort.defending_team)
                {
                    const float Height = Soldier->pose.position.z - Fort.center.z;
                    if (Height < .3f && Distance(Soldier->pose.position, Ladder.pose.position) < 1.5f)
                        Track.AtFoot.Add(Id.value);
                    else if (Height >= .3f && Height < Fort.walk_height - .05f && Track.AtFoot.Contains(Id.value))
                        Track.Climbing.Add(Id.value);
                }
            // The simulation releases the rung slot when a figure steps onto the deck.
            for (uint64 Id : Track.Climbing)
                if (const auto* Soldier = FindUnit(World, UnitId{Id}); Soldier && Soldier->alive &&
                    !Track.Landed.Contains(Id) && Distance(Soldier->pose.position, Top) < 1.5f && OnWallDeck(*Soldier) &&
                    std::ranges::find(Ladder.crew, UnitId{Id}) == Ladder.crew.end())
                {
                    Track.Landed.Add(Id);
                    if (!Track.CarrierSoldiers.Contains(Id))
                        Track.FollowOnSoldiers.Add(Id);
                    if (Soldier->regiment && Soldier->regiment != Track.CarrierCompany)
                        Track.OtherCompanies.Add(Soldier->regiment.value);
                }
        }
        bDeckStrike |= std::ranges::any_of(World.events, [&](const auto& Event)
        {
            if (Event.kind != EventKind::Hit || Event.projectile || Event.amount <= 0.f)
                return false;
            const auto* Source = FindUnit(World, Event.source);
            const auto* Target = FindUnit(World, Event.target);
            return Source && Target && IsSiegeAttacker(World, UnitTeam(World, *Source)) &&
                UnitTeam(World, *Target) == Fort.defending_team && OnWallDeck(*Source) && OnWallDeck(*Target) &&
                std::ranges::any_of(Ladders, [&](const FLadderTrack& Track) { return Track.Landed.Contains(Event.source.value); });
        });
        if (bDeckStrike && std::ranges::all_of(Ladders, [](const FLadderTrack& Track) {
                return Track.bCarried && Track.CarrierCompany && Track.Segment && !Track.FollowOnSoldiers.IsEmpty();
            }) && std::ranges::any_of(Ladders, [](const FLadderTrack& Track) { return !Track.OtherCompanies.IsEmpty(); }))
            break;
    }
    for (const auto& Track : Ladders)
    {
        AddInfo(FString::Printf(TEXT("Ladder %d: company %llu, wall %u, %d ascents, %d landings, %d follow-on soldiers, %d other companies"),
            int32(Track.Index + 1), static_cast<unsigned long long>(Track.CarrierCompany.value), Track.Segment,
            Track.Climbing.Num(), Track.Landed.Num(), Track.FollowOnSoldiers.Num(), Track.OtherCompanies.Num()));
        TestTrue(TEXT("Persian infantry carry the ladder from its staging position"), Track.bCarried);
        TestTrue(TEXT("The ladder is raised by two soldiers against an intact wall segment"),
            Track.CarrierCompany && Track.CarrierSoldiers.Num() == 2 && Track.Segment &&
            Scenario.siege_segments[Track.Segment - 1].kind == SiegeSegmentKind::Wall);
        TestFalse(TEXT("Other infantry follow the original carriers up this ladder"), Track.FollowOnSoldiers.IsEmpty());
    }
    TSet<uint32> WallSegments;
    TSet<uint64> CarrierCompanies;
    for (const auto& Track : Ladders)
    {
        if (Track.Segment)
            WallSegments.Add(Track.Segment);
        if (Track.CarrierCompany)
            CarrierCompanies.Add(Track.CarrierCompany.value);
    }
    TestEqual(TEXT("Four ladders reach different wall segments"), WallSegments.Num(), 4);
    TestTrue(TEXT("Multiple Persian infantry companies carry the ladders"), CarrierCompanies.Num() >= 2);
    TestTrue(TEXT("Infantry use a ladder carried by another company"), std::ranges::any_of(Ladders,
        [](const FLadderTrack& Track) { return !Track.OtherCompanies.IsEmpty(); }));
    TestTrue(TEXT("A Persian ladder climber damages a defender on the deck"), bDeckStrike);
    return !HasAnyErrors();
}

#endif
