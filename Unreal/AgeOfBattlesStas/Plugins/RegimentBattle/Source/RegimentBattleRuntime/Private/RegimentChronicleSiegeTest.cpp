#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "RegimentBattleField.h"
#include "RegimentFieldScenery.h"
#include "RegimentMissionProgress.h"
#include "RegimentMissionScenario.h"
#include "battle/Terrain.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/Magic.h"
#include "battle/Officers.h"
#include "battle/Simulation.h"
THIRD_PARTY_INCLUDES_END

namespace
{
battle::Result<battle::World> CreateChronicleWorld(FAutomationTestBase& Test, const FMissionPreset& Preset,
    const battle::Scenario& Scenario)
{
    auto Created = battle::CreateWorld(Scenario, 42);
    if (!Created)
        for (const auto& Diagnostic : Created.diagnostics)
            Test.AddError(FString::Printf(TEXT("%s [%s:%u] %s"), *Preset.Name,
                UTF8_TO_TCHAR(Diagnostic.source.c_str()), Diagnostic.line, UTF8_TO_TCHAR(Diagnostic.message.c_str())));
    return Created;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentChronicleSiegeTest, "RegimentBattle.Mission.ChronicleSieges",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentChronicleSiegeTest::RunTest(const FString&)
{
    using namespace battle;
    for (const int32 DefendingTeam : {0, 1})
    {
        FMissionPreset Preset;
        const FGuid Id = DefendingTeam == 0 ? MissionDaykanId : MissionLargeThirdOutpostId;
        if (!TestTrue(TEXT("The chronicle siege loads from the catalogue"), RegimentMissionPresets::LoadBuiltIn(Id, Preset)))
            continue;

        const auto Opening = MakeMissionOpening(Preset);
        for (const auto& Regiment : Opening)
            TestTrue(TEXT("The defenders face west and the besiegers face east"),
                (Forward(Regiment.pose.yaw).x < 0.f) == (Regiment.team == DefendingTeam));
        const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
        if (!TestTrue(TEXT("The siege enables the fortress and tactical command"),
            Scenario.fortress.has_value() && Scenario.command_setup.has_value()))
            continue;
        const auto& Fortress = *Scenario.fortress;
        const bool bDaykan = DefendingTeam == 0;
        TestTrue(TEXT("The battle uses its own terrain layout"),
            Preset.Terrain == (bDaykan ? MarchTerrain::EasternDaykan : MarchTerrain::ThirdOutpost));
        TestTrue(TEXT("The battle opens on an expanded siege field"),
            bDaykan ? Preset.Field.width_m >= 350 && Preset.Field.height_m >= 250
                    : Preset.Field.width_m >= 210 && Preset.Field.height_m >= 140);
        TestTrue(TEXT("The active walls match their defended sector"),
            bDaykan ? Fortress.castle_town && Fortress.half_width == 17.5f && Fortress.half_height == 22.5f
                    : Fortress.half_width >= 32.f && Fortress.half_height >= 27.f);
        TestEqual(TEXT("There is one defendable citadel gate"),
            int32(std::ranges::count(Scenario.siege_segments, SiegeSegmentKind::Gate, &SiegeSegmentSpec::kind)), 1);
        TestEqual(TEXT("Daykan's two additional gates occupy the outer curtain"),
            int32(std::ranges::count(Scenario.siege_segments, SiegeSegmentKind::OuterGate, &SiegeSegmentSpec::kind)), bDaykan ? 2 : 0);
        TestEqual(TEXT("The fortress belongs to the human side"), Fortress.defending_team, DefendingTeam);
        TSet<uint64> RegimentIds;
        for (const auto& Regiment : Scenario.regiments)
            RegimentIds.Add(Regiment.id.value);
        TestEqual(TEXT("Garrison stations and magical circles have distinct regiment IDs"),
            RegimentIds.Num(), int32(Scenario.regiments.size()));
        TestTrue(TEXT("Archers occupy human wall posts above the courtyard"), std::ranges::any_of(Scenario.units,
            [&Scenario, DefendingTeam](const auto& Unit) {
                if (!Unit.archer || Unit.pose.position.z <= 0.f)
                    return false;
                const auto Post = std::ranges::find(Scenario.regiments, Unit.regiment, &RegimentSpec::id);
                return Post != Scenario.regiments.end() && Post->wall_detachment && Post->team == DefendingTeam;
            }));
        for (const auto& Task : Scenario.command_setup->missions)
        {
            const auto Node = std::ranges::find(Scenario.command_setup->hierarchy.nodes, Task.recipient,
                &command::CommandNode::id);
            if (Node != Scenario.command_setup->hierarchy.nodes.end() && Node->level == command::Level::Army)
                TestTrue(TEXT("Human army defends, enemy army advances to the gate"),
                    Task.action == (Node->team == DefendingTeam ? command::TaskKind::Defend : command::TaskKind::MoveToArea));
        }

        auto Created = CreateChronicleWorld(*this, Preset, Scenario);
        if (!TestTrue(TEXT("The chronicle siege creates a tactical world"),
            bool(Created) && Created.value.command_state.has_value()))
            continue;
        auto& World = Created.value;
        if (bDaykan)
        {
            int32 Batteries = 0, AssaultCompanies = 0;
            for (const auto& Regiment : World.regiments)
                if (Regiment.team != DefendingTeam && Regiment.id.value <= MissionRosterCapacity &&
                    Preset.Roster[Regiment.id.value - 1].Platform == BattlePlatform::None && !Regiment.units.empty())
                    ++AssaultCompanies;
            TestEqual(TEXT("All 48 Legion infantry companies deploy"), AssaultCompanies, 48);
            for (const auto& Gun : World.units)
            {
                if (Gun.platform != BattlePlatform::Catapult || !IsSiegeAttacker(World, UnitTeam(World, Gun)))
                    continue;
                ++Batteries;
                TestEqual(TEXT("Each captured catapult has twelve stones"), Gun.ammunition_remaining, 12u);
                TestTrue(TEXT("Both batteries deploy beyond bow range of the outer curtain"),
                    Gun.pose.position.x <= -115.f);
                bool bWallInRange = false;
                for (uint32 Segment = 1; Segment <= World.siege_segments.size(); ++Segment)
                {
                    if (World.scenario.siege_segments[Segment - 1].kind != SiegeSegmentKind::Wall)
                        continue;
                    const auto FireStatus = AssessRegimentSiegeTarget(World, Gun.regiment, Segment);
                    bWallInRange |= FireStatus == RegimentFireStatus::Ready || FireStatus == RegimentFireStatus::Waiting;
                }
                TestTrue(TEXT("The catapult can reach the citadel wall from its actual position"), bWallInRange);
            }
            TestEqual(TEXT("The Legion brings two catapults"), Batteries, 2);
            int32 Outer = 0, Inner = 0, Outside = 0;
            for (const auto& Unit : World.units)
            {
                const auto* Regiment = FindRegiment(World, Unit.regiment);
                if (!Unit.archer || Unit.platform != BattlePlatform::None || !Regiment || Regiment->team != DefendingTeam)
                    continue;
                if (Regiment->id.value <= MissionRosterCapacity && Preset.Roster[Regiment->id.value - 1].ArrivalSeconds > 0)
                    continue;
                const auto Point = Unit.pose.position;
                Outside += !Regiment->wall_detachment && !InDaykanOuterCurtain(Fortress, Point, -.1f);
                if (!Regiment->wall_detachment)
                    continue;
                TestTrue(TEXT("A wall archer stands on the authored deck"), FortressDeckMeleePath(World, Point, Point));
                const bool bCitadel = FMath::Abs(Point.x - Fortress.center.x) <= Fortress.half_width + 3.f &&
                    FMath::Abs(Point.y - Fortress.center.y) <= Fortress.half_height + 3.f;
                (bCitadel ? Inner : Outer) += 1;
            }
            TestEqual(TEXT("Opening defenders have no archers outside the outer curtain"), Outside, 0);
            TestTrue(TEXT("Both rings have substantial archer garrisons"), Outer >= 60 && Inner >= 20);
            TestTrue(TEXT("The royal garrison belongs to the battle's figure budget"), Scenario.units.size() < 10100);
        }
        else
        {
            const auto UpperArcher = std::ranges::find_if(World.units, [&](const auto& Unit)
            {
                return Unit.archer && UnitTeam(World, Unit) == DefendingTeam && Unit.pose.position.z > 14.f;
            });
            TestTrue(TEXT("The large Third Outpost has a garrison on the donjon's upper terrace"),
                UpperArcher != World.units.end() && FortressDeckMeleePath(World, UpperArcher->pose.position, UpperArcher->pose.position));
        }
        const auto& Nodes = World.command_state->hierarchy.nodes;
        const auto Defense = std::ranges::find_if(Nodes, [DefendingTeam](const auto& Node) {
            return Node.team == DefendingTeam && Node.level == command::Level::Army;
        });
        if (TestTrue(TEXT("The garrison has an army commander"), Defense != Nodes.end()))
        {
            const auto General = std::ranges::find(World.officers, Defense->commander, &OfficerSpec::id);
            const auto* Figure = General != World.officers.end() ? FindUnit(World, General->unit) : nullptr;
            TestTrue(TEXT("The defense commander starts inside the fortress"),
                Figure && std::abs(Figure->pose.position.x - Fortress.center.x) < Fortress.half_width &&
                std::abs(Figure->pose.position.y - Fortress.center.y) < Fortress.half_height);
        }
        for (const auto Kind : {SiegeEquipmentKind::Ladder, SiegeEquipmentKind::Ram})
            TestTrue(TEXT("Siege equipment is staged on the western approach"),
                std::ranges::any_of(World.siege_equipment, [&](const auto& Device) {
                    return Device.kind == Kind && Device.pose.position.x < Fortress.center.x - Fortress.half_width;
                }));

        if (DefendingTeam == 1)
            TestTrue(TEXT("The breakthrough objective is inside the human fortress"),
                Scenario.objective && Scenario.objective->defending_team == DefendingTeam &&
                std::abs(Scenario.objective->center.x - Fortress.center.x) + Scenario.objective->radius_m < Fortress.half_width &&
                std::abs(Scenario.objective->center.y - Fortress.center.y) + Scenario.objective->radius_m < Fortress.half_height);

        const uint32 Gate = FortressGateSegment(World);
        const auto Wall = std::ranges::find(Scenario.siege_segments, SiegeSegmentKind::Wall, &SiegeSegmentSpec::kind);
        if (!TestTrue(TEXT("The fort includes a gate and wall segments"), Gate > 0 && Wall != Scenario.siege_segments.end()))
            continue;
        const auto Besiegers = std::ranges::find(World.regiments, 1 - DefendingTeam, &RegimentState::team);
        if (!TestTrue(TEXT("The attackers have an infantry regiment"),
            Besiegers != World.regiments.end() && !Besiegers->units.empty()))
            continue;
        TOptional<FRegimentMissionProgress> DaykanProgress;
        if (bDaykan)
        {
            DaykanProgress.Emplace(Preset, World);
            TestTrue(TEXT("The opening objective shows the exterior defense"),
                DaykanProgress->Status(World).ToString().Contains(TEXT("Рубеж 1/2")));
            auto OpeningTick = World;
            const auto InitialAlive = std::ranges::count(OpeningTick.units, true, &UnitState::alive);
            const auto InitialNavigation = MakeMissionNavigation(OpeningTick.scenario.obstacles, Preset.Field);
            if (TestTrue(TEXT("The intact siege takes its first step with the relief waiting"),
                bool(Step(OpeningTick, {}, {}, InitialNavigation))))
            {
                const auto AliveAfterStep = std::ranges::count(OpeningTick.units, true, &UnitState::alive);
                TestTrue(FString::Printf(TEXT("The opening armies remain intact on tick 1 (%lld of %lld active figures)"),
                    int64(AliveAfterStep), int64(InitialAlive)), AliveAfterStep >= InitialAlive - 8);
            }
            TestTrue(TEXT("The tactical world contains about 10,000 actual units"),
                World.units.size() >= 10000 && World.units.size() < 10400);
            TestTrue(TEXT("Every besieging figure deploys beyond the outer curtain"),
                std::ranges::all_of(World.units, [&](const auto& Unit) {
                    return UnitTeam(World, Unit) == DefendingTeam || Unit.pose.position.x < -50.f;
                }));
            int32 OuterDefenders = 0;
            int32 CitadelDefenders = 0;
            for (const auto& Unit : World.units)
            {
                if (UnitTeam(World, Unit) != DefendingTeam || Unit.pose.position.x >= 90.f)
                    continue;
                const bool bCitadel = FMath::Abs(Unit.pose.position.x - Fortress.center.x) < Fortress.half_width &&
                    FMath::Abs(Unit.pose.position.y - Fortress.center.y) < Fortress.half_height;
                if (bCitadel)
                    ++CitadelDefenders;
                else if (Unit.pose.position.x >= -50.f)
                    ++OuterDefenders;
            }
            TestTrue(TEXT("Both lines deploy substantial royal forces"), OuterDefenders >= 1000 && CitadelDefenders >= 400);
            const uint32 Outer = FortressOuterGateSegment(World);
            if (!TestTrue(TEXT("The outer gate is the first ram target"), Outer && FortressAssaultGateSegment(World) == Outer))
                continue;
            auto Column = *Besiegers;
            Column.pose = {{-57.f, -20.f, 0.f}, 0.f};
            const Pose Town{{-39.f, -20.f, 0.f}, 0.f};
            const auto AssignedLadder = std::ranges::find_if(World.siege_equipment, [&](const SiegeEquipmentState& Device)
            {
                return Device.kind == SiegeEquipmentKind::Ladder && Device.phase == SiegeEquipmentPhase::Carrying &&
                    Device.crew_regiment == Column.id;
            });
            TOptional<SiegeEquipmentState> Carrying;
            if (AssignedLadder != World.siege_equipment.end())
            {
                Carrying = *AssignedLadder;
                // This gate route models the same ranks after putting down their ladder.
                AssignedLadder->phase = SiegeEquipmentPhase::Parked;
                AssignedLadder->crew_regiment = {};
                AssignedLadder->crew = {};
            }
            TestTrue(TEXT("The citadel cannot be damaged during the exterior assault"),
                !DamageSiegeSegment(World, Gate, Besiegers->units.front(), World.siege_segments[Gate - 1].remaining_hits));
            TestTrue(TEXT("The closed exterior gate stops infantry"),
                FindFortressTransitRoute(World, Column, Town).status == Status::NoPath);
            TestTrue(TEXT("Damage opens the exterior gate"), DamageSiegeSegment(World, Outer, Besiegers->units.front(),
                World.siege_segments[Outer - 1].remaining_hits));
            if (Carrying)
            {
                const auto Parked = std::exchange(*AssignedLadder, *Carrying);
                TestTrue(TEXT("A company carrying a ladder cannot take the open gateway in formation"),
                    FindFortressTransitRoute(World, Column, Town).status == Status::NoPath);
                *AssignedLadder = Parked;
            }
            const auto OuterRoute = FindFortressTransitRoute(World, Column, Town);
            TestTrue(TEXT("The outer breach admits assault files into the town"),
                OuterRoute.status == Status::Ok && OuterRoute.waypoints.size() >= 3 &&
                OuterRoute.waypoints[0].position.x < -50.f && OuterRoute.waypoints[1].position.x > -50.f &&
                FMath::IsNearlyEqual(OuterRoute.waypoints[1].position.y, -20.f));
            TestEqual(TEXT("The ram's next target is the citadel gate"), FortressAssaultGateSegment(World), Gate);
            TestTrue(TEXT("The objective switches to citadel defense when the exterior opens"),
                DaykanProgress->Status(World).ToString().Contains(TEXT("Рубеж 2/2 · удержите ворота цитадели")));
        }
        const auto GatePoint = SiegeSegmentAimPoint(World, Gate);
        auto Approach = *Besiegers;
        Approach.pose = {{GatePoint.x - 8.f, GatePoint.y, 0.f}, 0.f};
        // Daykan's storming company must regroup past the piers before it reaches the keep.
        const Pose Courtyard{bDaykan ? Vec3{GatePoint.x + 9.f, GatePoint.y, Fortress.center.z}
                                    : Fortress.center, 0.f};
        TestTrue(TEXT("Infantry cannot march through the closed gate"),
            FindFortressTransitRoute(World, Approach, Courtyard).status == Status::NoPath);
        TestTrue(TEXT("Siege damage opens the gate"),
            DamageSiegeSegment(World, Gate, Besiegers->units.front(), World.siege_segments[Gate - 1].remaining_hits));
        const auto InnerRoute = FindFortressTransitRoute(World, Approach, Courtyard);
        TestTrue(TEXT("Infantry can march into the courtyard through the breached gate"),
            InnerRoute.status == Status::Ok && InnerRoute.waypoints.size() >= 3 &&
            InnerRoute.waypoints[0].position.x < GatePoint.x && InnerRoute.waypoints[1].position.x > GatePoint.x &&
            FMath::IsNearlyEqual(InnerRoute.waypoints[1].position.y, GatePoint.y));
        if (DaykanProgress)
            TestTrue(TEXT("The objective identifies the fight for the courtyard after the citadel opens"),
                DaykanProgress->Status(World).ToString().Contains(TEXT("Рубеж 2/2 · бой за двор цитадели")));

        auto Autonomous = CreateChronicleWorld(*this, Preset, Scenario);
        if (!TestTrue(TEXT("The intact siege can run without player orders"), bool(Autonomous)))
            continue;
        const auto Navigation = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
        FRegimentFieldScenery Scenery;
        Scenery.Fortress(Fortress);
        Scenery.FortressSettlement(Preset.Terrain, Preset.Field);
        TestEqual(TEXT("The skeletal gate tracks the west gate's damage state"),
            Scenery.FortressGateSegment, int32(Gate - 1));
        if (bDaykan)
        {
            TestFalse(TEXT("The streamed gates occupy the openings without a second wall mesh"),
                Scenery.FortressWallSegments.ContainsByPredicate([&](int32 Segment)
                {
                    return Scenario.siege_segments[Segment].kind == SiegeSegmentKind::OuterGate;
                }));
            TestFalse(TEXT("The intact outer gateway prevents entry even in column"),
                Navigation.CanTraverse({{-59.f, -20.f, 0.f}, 0.f}, {{-41.f, -20.f, 0.f}, 0.f}, {2.f, 3.f}));
            TestFalse(TEXT("The adjacent outer curtain still blocks movement"),
                Navigation.CanTraverse({{-59.f, -25.f, 0.f}, 0.f}, {{-41.f, -25.f, 0.f}, 0.f}, {2.f, 3.f}));
            const Pose Keep{{15.f, -28.f, 0.f}, 0.f};
            TestFalse(TEXT("The authored keep footprint blocks movement"),
                Navigation.CanTraverse(Keep, Keep, {1.f, 1.f}));
            const auto Relief = std::ranges::find_if(Autonomous.value.regiments, [&](const auto& Regiment) {
                if (Regiment.team != DefendingTeam || !Regiment.id || Regiment.id.value > MissionRosterCapacity)
                    return false;
                const auto& Entry = Preset.Roster[int32(Regiment.id.value - 1)];
                return Entry.ArrivalSeconds == 90 && Entry.bCavalry;
            });
            if (TestTrue(TEXT("The world includes the scheduled relief cavalry"), Relief != Autonomous.value.regiments.end()))
            {
                TestTrue(TEXT("The relief cavalry stages near the east edge"),
                    Relief->pose.position.x >= Preset.Field.HalfWidth() - 25.f);
                TestTrue(TEXT("The relief formation waits off the field before it arrives"), DaykanProgress->HidesRegiment(Relief->id));
                PathRequest Flank;
                Flank.start = Relief->pose;
                Flank.goal = {-70.f, -20.f, 0.f};
                Flank.footprint = Footprint(*Relief);
                TestTrue(TEXT("The full relief cavalry can reach the west approach around the outer walls"),
                    Navigation.FindPath(Flank).status == Status::Ok);
            }
        }
        else
        {
            const auto* Keep = Scenery.Instances.Find(TEXT("RoyalCastle/KeepTerrace"));
            TestTrue(TEXT("A frontier keep anchors the interior of the outpost"),
                Keep && Keep->Num() == 1 && !Scenery.Instances.Contains(TEXT("RoyalCastle/TowerRound")));
            if (Scenario.objective)
            {
                const Pose Objective{Scenario.objective->center, 0.f};
                TestTrue(TEXT("The breakthrough zone remains open to the two storming companies"),
                    Navigation.CanTraverse(Objective, Objective, {12.f, 12.f}));
            }
        }
        bool bAdvanced = false;
        for (int32 Tick = 0; Tick < 240 && !bAdvanced; ++Tick)
        {
            if (!TestTrue(TEXT("The siege simulation advances"), bool(Step(Autonomous.value, {}, {}, Navigation))))
                return false;
            bAdvanced = std::ranges::any_of(Scenario.regiments, [&](const auto& Regiment) {
                if (Regiment.team == DefendingTeam)
                    return false;
                const auto* Company = FindRegiment(Autonomous.value, Regiment.id);
                return Company && Company->pose.position.x > Regiment.pose.position.x + 3.f;
            });
        }
        TestTrue(TEXT("Besieging regiments advance to the west wall under AI orders"), bAdvanced);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDaykanCastingTowerTest, "RegimentBattle.Mission.DaykanCastingTower",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDaykanCastingTowerTest::RunTest(const FString&)
{
    using namespace battle;
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The East Daykan preset loads"), RegimentMissionPresets::LoadBuiltIn(MissionDaykanId, Preset)))
        return false;
    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    auto Created = CreateChronicleWorld(*this, Preset, Scenario);
    if (!Created || !Created.value.scenario.fortress)
        return false;
    auto& World = Created.value;
    const auto& Fort = *World.scenario.fortress;
    auto CastingDeck = MarchFortressTowers(Fort)[1];
    CastingDeck.z = MarchFortressTowerWalkHeight(Fort);
    std::vector<UnitId> TowerMages;
    for (const auto& Officer : World.officers)
    {
        if (!Officer.magic_circle)
            continue;
        const auto* Mage = FindUnit(World, Officer.unit);
        if (!Mage || UnitTeam(World, *Mage) != Fort.defending_team)
            continue;
        TowerMages.push_back(Mage->id);
        TestTrue(TEXT("The Ring of Power mage stands on the open round tower deck"),
            FMath::Abs(Mage->pose.position.z - CastingDeck.z) < .02f &&
            Distance(Mage->pose.position, CastingDeck) <= MarchRoundTowerGalleryRadius(Fort) &&
            CanStandOnFortressDeck(World, Mage->pose.position));
    }
    if (!TestEqual(TEXT("All five mages occupy the casting tower"), int32(TowerMages.size()), 5))
        return false;
    if (!TestTrue(TEXT("A player can select a tower mage"), AcquireControl(World, TowerMages.front()) == Status::Ok))
        return false;
    TestTrue(TEXT("The other four schools are available through the Ring of Power"),
        std::ranges::all_of(TowerMages, [&](UnitId Mage) { return CanDirectSpellCaster(World, Mage); }));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDaykanTowerAssaultTest, "RegimentBattle.Mission.DaykanTowerAssault",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDaykanTowerAssaultTest::RunTest(const FString&)
{
    using namespace battle;
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The complete East Daykan preset loads"),
        RegimentMissionPresets::LoadBuiltIn(MissionDaykanId, Preset)))
        return false;
    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    auto Created = CreateChronicleWorld(*this, Preset, Scenario);
    if (!Created)
        return false;
    auto& World = Created.value;
    if (!TestTrue(TEXT("Both assault towers and the full roster deploy"),
        World.siege_towers.size() == 2 && World.units.size() >= 10000))
        return false;

    const auto& Fort = *World.scenario.fortress;
    const float Scale = Fort.wall_half_thickness / .8f;
    const Vec3 SquareRoof{-50.f * Scale, -45.f * Scale, 7.58f * Scale};
    std::vector<const UnitState*> RoofArchers;
    for (const auto& Unit : World.units)
    {
        const auto Offset = Unit.pose.position - SquareRoof;
        if (Unit.archer && Unit.platform == BattlePlatform::None && UnitTeam(World, Unit) == Fort.defending_team &&
            FMath::Abs(Offset.z) < .02f && FMath::Abs(Offset.x) < 2.38f * Scale && FMath::Abs(Offset.y) < 2.38f * Scale)
            RoofArchers.push_back(&Unit);
    }
    TestEqual(TEXT("The square garrison tower opens with six archers on its roof"), int32(RoofArchers.size()), 6);
    for (std::size_t Index = 0; Index < RoofArchers.size(); ++Index)
    {
        const auto Point = RoofArchers[Index]->pose.position;
        TestTrue(TEXT("Each square tower archer stands on the stone deck"), CanStandOnFortressDeck(World, Point));
        for (std::size_t Other = 0; Other < Index; ++Other)
            TestTrue(TEXT("Square tower stations leave room between archers"),
                Distance(Point, RoofArchers[Other]->pose.position) >= .65f * Scale);
    }

    struct FTowerProgress
    {
        Tick Docked = 0;
        Tick Destroyed = 0;
        int32 Hits = 0;
        TSet<uint64> FirstPassengers;
        TSet<uint64> Approaching;
        TSet<uint64> Climbers;
        TSet<uint64> InitialLandings;
        TSet<uint64> ReserveLandings;
        TSet<uint64> Attackers;
    };
    std::vector<FTowerProgress> Tracks(World.siege_towers.size());
    for (size_t Index = 0; Index < Tracks.size(); ++Index)
        for (size_t Seat = 0; Seat < 4; ++Seat)
            Tracks[Index].FirstPassengers.Add(World.siege_towers[Index].passengers[Seat].value);

    const auto GroundDistance = [](Vec3 A, Vec3 B)
    {
        const auto Delta = A - B;
        return FMath::Sqrt(Delta.x * Delta.x + Delta.y * Delta.y);
    };
    const auto InsideOuterCurtain = [&](Vec3 Point) { return InDaykanOuterCurtain(Fort, Point, 0.2f); };
    const auto CrossedOuterCurtain = [&](Vec3 Point)
    {
        return InsideOuterCurtain(Point) || (Point.z > Fort.center.z + 1.f && CanStandOnFortressDeck(World, Point));
    };
    const auto Foot = [](const UnitState& Unit)
    {
        return Unit.alive && Unit.speed > 0.f && Unit.troop != UnitTroop::Mounted &&
            Unit.platform == BattlePlatform::None && EffectiveMonsterKind(Unit) == MonsterKind::None;
    };
    std::vector<Vec3> Gates;
    struct FGateSample
    {
        Vec3 Point;
        bool Attacker;
    };
    struct FGateProgress
    {
        uint32 Segment;
        Vec3 Center;
        bool CrossesX;
        float Inward, HalfDepth, HalfWidth;
        Tick Opened = 0, FirstCrossing = 0, LastCrossing = 0;
        Tick Sampled = 0, StallStart = 0;
        TMap<uint64, FGateSample> Previous;
        TSet<uint64> Entrants;
        TSet<uint64> MarkedUnits, ClearedUnits;
        Tick FirstMarked = 0, LastCleared = 0;
        int32 Marks = 0, Clears = 0;
        int32 Crossings = 0, PeakQueue = 0, PeakStagnant = 0;
        int32 PeakMelee = 0, PeakScreened = 0, PeakUnscreened = 0;
        std::vector<std::pair<Tick, Tick>> Stalls;

        float Depth(Vec3 Point) const
        {
            return Inward * (CrossesX ? Point.x - Center.x : Point.y - Center.y);
        }

        float Lateral(Vec3 Point) const
        {
            return CrossesX ? Point.y - Center.y : Point.x - Center.x;
        }
    };
    std::vector<FGateProgress> GateProgress;
    for (uint32 Id = 1; Id <= World.siege_segments.size(); ++Id)
        if (World.scenario.siege_segments[Id - 1].kind != SiegeSegmentKind::Wall)
        {
            const auto Center = SiegeSegmentAimPoint(World, Id);
            Gates.push_back(Center);
            const auto& Segment = World.scenario.siege_segments[Id - 1];
            const auto& Bounds = Segment.bounds;
            const float X = Bounds.max_x - Bounds.min_x;
            const float Y = Bounds.max_y - Bounds.min_y;
            // The citadel collider spans its entire west-wall tunnel.
            const bool CrossesX = Segment.kind == SiegeSegmentKind::Gate || X < Y;
            const bool InwardPositive = CrossesX ? Center.x < Fort.center.x : Center.y < Fort.center.y;
            GateProgress.push_back({Id, Center, CrossesX, InwardPositive ? 1.f : -1.f,
                0.5f * (CrossesX ? X : Y), 0.5f * (CrossesX ? Y : X)});
        }

    constexpr Tick GateSamplePeriod = 10;
    TMap<uint64, Tick> LastMelee;
    const auto SampleGates = [&]()
    {
        for (auto& Gate : GateProgress)
        {
            if (!Gate.Opened)
                continue;
            TMap<uint64, FGateSample> Nearby;
            int32 Crossings = 0, Queue = 0, Stagnant = 0, Melee = 0, Screened = 0, Unscreened = 0;
            for (const auto& Unit : World.units)
            {
                const auto Point = Unit.pose.position;
                const float Depth = Gate.Depth(Point);
                const float Lane = Gate.Lateral(Point);
                if (FMath::Abs(Depth) > Gate.HalfDepth + 10.f || FMath::Abs(Lane) > Gate.HalfWidth + 3.f ||
                    FMath::Abs(Point.z - Fort.center.z) > 1.f || !Foot(Unit))
                    continue;
                const bool Attacker = IsSiegeAttacker(World, UnitTeam(World, Unit));
                Nearby.Add(Unit.id.value, FGateSample{Point, Attacker});
                if (!Attacker)
                    continue;
                Queue += Depth < 0.f && Depth >= -Gate.HalfDepth - 6.f &&
                    FMath::Abs(Lane) <= Gate.HalfWidth + 1.f;
                const auto* Previous = Gate.Previous.Find(Unit.id.value);
                if (!Previous)
                    continue;
                const float Before = Gate.Depth(Previous->Point);
                if (Before <= 0.f && Depth > 0.f)
                {
                    const float CrossingLane = FMath::Lerp(Gate.Lateral(Previous->Point), Lane, -Before / (Depth - Before));
                    if (FMath::Abs(CrossingLane) <= Gate.HalfWidth)
                    {
                        ++Crossings;
                        Gate.Entrants.Add(Unit.id.value);
                    }
                }
            }
            for (const auto& Entry : Nearby)
            {
                const auto Point = Entry.Value.Point;
                const float Depth = Gate.Depth(Point);
                const float Lane = Gate.Lateral(Point);
                const auto* Previous = Gate.Previous.Find(Entry.Key);
                if (!Entry.Value.Attacker || !Previous || FMath::Abs(Depth) > Gate.HalfDepth + 2.f ||
                    FMath::Abs(Lane) > Gate.HalfWidth || GroundDistance(Previous->Point, Point) >= 0.15f)
                    continue;
                ++Stagnant;
                const Tick* LastStrike = LastMelee.Find(Entry.Key);
                if (LastStrike && World.tick - *LastStrike <= 20)
                {
                    ++Melee;
                    continue;
                }
                bool bAllyAhead = false;
                for (const auto& Other : Nearby)
                {
                    const float Ahead = Gate.Depth(Other.Value.Point) - Depth;
                    if (Other.Value.Attacker && Ahead > 0.f && Ahead <= 1.5f &&
                        FMath::Abs(Gate.Lateral(Other.Value.Point) - Lane) <= 0.65f)
                    {
                        bAllyAhead = true;
                        break;
                    }
                }
                Screened += bAllyAhead;
                Unscreened += !bAllyAhead;
            }
            Gate.Crossings += Crossings;
            if (Crossings)
            {
                if (!Gate.FirstCrossing)
                    Gate.FirstCrossing = World.tick;
                Gate.LastCrossing = World.tick;
            }
            Gate.PeakQueue = FMath::Max(Gate.PeakQueue, Queue);
            Gate.PeakStagnant = FMath::Max(Gate.PeakStagnant, Stagnant);
            Gate.PeakMelee = FMath::Max(Gate.PeakMelee, Melee);
            Gate.PeakScreened = FMath::Max(Gate.PeakScreened, Screened);
            Gate.PeakUnscreened = FMath::Max(Gate.PeakUnscreened, Unscreened);
            if (Gate.Sampled && Queue >= 3 && !Crossings)
            {
                if (!Gate.StallStart)
                    Gate.StallStart = Gate.Sampled;
            }
            else if (Gate.StallStart)
            {
                Gate.Stalls.emplace_back(Gate.StallStart, Gate.Sampled);
                Gate.StallStart = 0;
            }
            Gate.Sampled = World.tick;
            Gate.Previous = MoveTemp(Nearby);
        }
    };

    std::vector<Vec3> Equipment;
    for (const auto& Device : World.siege_equipment)
        Equipment.push_back(Device.pose.position);
    for (const auto& Tower : World.siege_towers)
        Equipment.push_back(Tower.pose.position);

    struct FStartingFootman
    {
        UnitId Id;
        Vec3 Start;
    };
    struct FRearOrderFailures
    {
        int32 Count = 0;
        Tick First = 0;
        Vec3 Goal{};
        FString Decision;
    };
    struct FRearCompany
    {
        RegimentId Id;
        Vec3 Start;
        Vec3 Equipment;
        Vec3 Gate;
        std::vector<FStartingFootman> Footmen;
        int32 Bows = 0;
        std::optional<float> AdvanceAt600;
        Tick FirstMoveOrder = 0;
        Tick FirstMeter = 0;
        Tick FirstTenMeters = 0;
        Tick FirstFailure = 0;
        OrderId LastFailedOrder{};
        int32 FailedOrders = 0;
        int32 LastFailedPriority = 0;
        TMap<int32, FRearOrderFailures> FailuresByPriority;
        TSet<uint64> Entrants;
        Tick FirstShot = 0;
        Tick LastShot = 0;
        int32 Shots = 0;
        FString FirstRejection;
        FString EquipmentOwner;
        FString QueueOwner;
        Tick FirstFiringPost = 0;
        Tick FirstLaneStall = 0;
        float PeakLaneStall = 0.f;
        float MinAdvance = 0.f;
        float MaxAdvance = 0.f;
        Vec3 Previous{};
        Tick FirstStall = 0;
        std::optional<Order> StallOrder;
        FString StallSweep;
        bool AssignedEquipment = false;
        bool EquipmentQueue = false;
        bool Entered = false;
        bool Moved = false;
        bool ApproachedEquipment = false;
        bool ApproachedGate = false;
        bool ApproachedBreach = false;
    };
    TSet<uint64> Officers;
    for (const auto& Officer : World.officers)
        Officers.Add(Officer.unit.value);
    TMap<uint64, Vec3> PreviousWestMouth;
    const auto TraceWestMouth = [&]()
    {
        const auto Gate = std::ranges::find(GateProgress, FortressOuterGateSegment(World), &FGateProgress::Segment);
        if (Gate == GateProgress.end() || !Gate->Opened)
            return;
        const bool bReport = World.tick > 1401;
        const auto& Bounds = World.scenario.siege_segments[Gate->Segment - 1].bounds;
        TMap<uint64, Vec3> Current;
        int32 Queue = 0;
        for (const auto& Unit : World.units)
        {
            const auto Point = Unit.pose.position;
            const float Depth = Gate->Depth(Point);
            const float Lane = FMath::Abs(Gate->Lateral(Point));
            if (!Unit.alive || FMath::Abs(Point.z - Fort.center.z) > 1.f ||
                Lane > Gate->HalfWidth + 1.5f)
                continue;
            const int32 Team = UnitTeam(World, Unit);
            Queue += Depth < 0.f && Depth >= -Gate->HalfDepth - 6.f && IsSiegeAttacker(World, Team);
            if (FMath::Abs(Depth) > Gate->HalfDepth + 2.5f)
                continue;
            Current.Add(Unit.id.value, Point);
            const auto* Previous = PreviousWestMouth.Find(Unit.id.value);
            const float Moved = Previous ? GroundDistance(*Previous, Point) : -1.f;
            if (!bReport || Moved < 0.f || Moved >= .18f)
                continue;
            const auto* Regiment = FindRegiment(World, Unit.regiment);
            const auto* Order = Regiment && Regiment->order ? &*Regiment->order : nullptr;
            const auto Jam = std::ranges::find_if(World.gate_jams, [&](const auto& Entry)
            {
                return Entry.segment == Gate->Segment && Entry.unit == Unit.id;
            });
            float Enemy = TNumericLimits<float>::Max();
            for (const auto& Other : World.units)
                if (Other.alive && FMath::Abs(Other.pose.position.z - Point.z) < .5f &&
                    UnitTeam(World, Other) != Team)
                    Enemy = FMath::Min(Enemy, GroundDistance(Point, Other.pose.position));
            AddInfo(FString::Printf(
                TEXT("West mouth @%llu unit=%llu team=%d regiment=%llu xyz=(%.2f,%.2f,%.2f) moved40=%.3f transit=%u order=%llu/%d/%d officer=%d crew=%d control=%d selected=%d threat=%llu/%llu melee=%d enemy=%.2f observed=%llu slot=(%.2f,%.2f)"),
                World.tick, Unit.id.value, Team, Unit.regiment.value, Point.x, Point.y, Point.z, Moved,
                Regiment && Regiment->fortress_transit ? Regiment->fortress_transit->segment : 0,
                Order ? Order->id.value : 0ull, Order ? int32(Order->type) : -1, Order ? int32(Order->status) : -1,
                Officers.Contains(Unit.id.value), IsSiegeEquipmentCrew(World, Unit.id), int32(Unit.control),
                World.controlled == Unit.id, Unit.melee_threat.value, Unit.melee_threat_until,
                Regiment && Regiment->melee_engaged, Enemy < TNumericLimits<float>::Max() ? Enemy : -1.f,
                Jam == World.gate_jams.end() ? 0ull : Jam->observed_tick, Unit.slot.position.x, Unit.slot.position.y));
        }
        PreviousWestMouth = MoveTemp(Current);
        if (!bReport)
            return;
        AddInfo(FString::Printf(
            TEXT("West channel @%llu gate=%u bounds=(%.2f,%.2f)-(%.2f,%.2f) queue=%d lastCross=%llu mouthBodies=%d"),
            World.tick, Gate->Segment, Bounds.min_x, Bounds.min_y, Bounds.max_x, Bounds.max_y,
            Queue, Gate->LastCrossing, PreviousWestMouth.Num()));
        for (const auto& Regiment : World.regiments)
        {
            if (!Regiment.fortress_transit || Regiment.fortress_transit->segment != Gate->Segment)
                continue;
            const auto& Transit = *Regiment.fortress_transit;
            AddInfo(FString::Printf(
                TEXT("West transit @%llu regiment=%llu team=%d order=%llu entry=(%.2f,%.2f,%.2f) exit=(%.2f,%.2f,%.2f) progress=%llu melee=%d panic=%d"),
                World.tick, Regiment.id.value, Regiment.team, Transit.order.value,
                Transit.entry.x, Transit.entry.y, Transit.entry.z, Transit.exit.x, Transit.exit.y, Transit.exit.z,
                Transit.progress_tick, Regiment.melee_engaged, Regiment.panic));
        }
        for (const auto& Jam : World.gate_jams)
            if (Jam.segment == Gate->Segment)
                AddInfo(FString::Printf(
                    TEXT("West observation @%llu unit=%llu waiting=%llu first=%llu observed=%llu marked=%llu cleared=%llu"),
                    World.tick, Jam.unit.value, Jam.waiting.value, Jam.stalled_since, Jam.observed_tick,
                    Jam.marked_tick, Jam.cleared_tick));
    };
    std::vector<FRearCompany> RearCompanies;
    for (const auto& Regiment : World.regiments)
    {
        if (!IsSiegeAttacker(World, Regiment.team) || Regiment.speed <= 0.f || Equipment.empty() || Gates.empty())
            continue;
        const auto Start = Regiment.pose.position;
        const auto NearestEquipment = *std::ranges::min_element(Equipment, {}, [&](Vec3 Point)
        {
            return GroundDistance(Start, Point);
        });
        const auto NearestGate = *std::ranges::min_element(Gates, {}, [&](Vec3 Point)
        {
            return GroundDistance(Start, Point);
        });
        if (InsideOuterCurtain(Start) ||
            FMath::Min(GroundDistance(Start, NearestEquipment), GroundDistance(Start, NearestGate)) < 25.f)
            continue;
        FRearCompany Company{};
        Company.Id = Regiment.id;
        Company.Start = Start;
        Company.Equipment = NearestEquipment;
        Company.Gate = NearestGate;
        Company.Previous = Start;
        for (const auto Id : Regiment.units)
        {
            const auto* Unit = FindUnit(World, Id);
            if (Unit && Foot(*Unit) && !Officers.Contains(Id.value) && !InsideOuterCurtain(Unit->pose.position))
            {
                Company.Footmen.push_back({Id, Unit->pose.position});
                Company.Bows += Unit->archer;
            }
        }
        if (Company.Footmen.size() > Regiment.units.size() / 2)
            RearCompanies.push_back(std::move(Company));
    }

    std::vector<FStartingFootman> DeckGarrison;
    for (const auto& Unit : World.units)
        if (Unit.pose.position.z > Fort.center.z + 1.f && Foot(Unit) && !Officers.Contains(Unit.id.value) &&
            UnitTeam(World, Unit) == Fort.defending_team && CanStandOnFortressDeck(World, Unit.pose.position))
            DeckGarrison.push_back({Unit.id, Unit.pose.position});

    enum class EThreat { Gate, Ladder, Tower };
    struct FDeckThreat
    {
        Vec3 Point;
        EThreat Kind;
    };
    TSet<uint64> RelievedGarrison;
    TSet<uint64> GateRelief;
    TSet<uint64> LadderRelief;
    TSet<uint64> TowerRelief;
    const auto Advance = [&](const FRearCompany& Company, Vec3 Position)
    {
        return FMath::Max(GroundDistance(Company.Start, Company.Equipment) - GroundDistance(Position, Company.Equipment),
            GroundDistance(Company.Start, Company.Gate) - GroundDistance(Position, Company.Gate));
    };
    FRegimentMissionProgress Mission(Preset, World);
    auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    const auto Sweep = [&](const RegimentState& Regiment)
    {
        Pose Goal = Regiment.pose;
        const TCHAR* Source = TEXT("+20mX");
        if (Regiment.waypoint < Regiment.route.size())
        {
            Goal = Regiment.route[Regiment.waypoint];
            Source = TEXT("waypoint");
        }
        else if (Regiment.order && !IsHolding(Regiment.order->type))
        {
            Goal = {Regiment.order->point, Regiment.order->facing.value_or(Regiment.pose.yaw)};
            Source = TEXT("order");
        }
        if (GroundDistance(Regiment.pose.position, Goal.position) <= 1.f)
        {
            Goal = Regiment.pose;
            Goal.position = Goal.position + Vec3{20.f, 0.f, 0.f};
            Source = TEXT("+20mX");
        }
        const auto Size = Footprint(Regiment);
        const auto Delta = Goal.position - Regiment.pose.position;
        FString Allies;
        for (const auto& Other : World.regiments)
        {
            const auto Offset = Other.pose.position - Regiment.pose.position;
            if (Other.id == Regiment.id || Other.team != Regiment.team || Other.units.empty() ||
                FlightSeparates(Regiment, Other) || Offset.x * Delta.x + Offset.y * Delta.y <= 0.f)
                continue;
            const auto OtherSize = Footprint(Other);
            const float Fraction = SweepLimit(Regiment.pose, Goal, Size, Other.pose, OtherSize);
            if (Fraction < .99999f || RectanglesOverlap(Goal, Size, Other.pose, OtherSize))
                Allies += FString::Printf(TEXT("%s%llu@%.2f"), Allies.IsEmpty() ? TEXT("") : TEXT(","),
                    Other.id.value, Fraction);
        }
        return FString::Printf(TEXT("%s=(%.1f,%.1f) allies=%s grid=%s endpointTerrain=%s"),
            Source, Goal.position.x, Goal.position.y, Allies.IsEmpty() ? TEXT("-") : *Allies,
            Navigation.CanTraverse(Regiment.pose, Goal, Size) ? TEXT("clear") : TEXT("blocked"),
            FormationTerrainFits(World, Goal, Size) ? TEXT("clear") : TEXT("blocked"));
    };
    const auto SampleMovement = [&]()
    {
        std::vector<Vec3> Breaches;
        for (uint32 Id = 1; Id <= World.siege_segments.size(); ++Id)
            if (!SiegeSegmentIntact(World, Id))
                Breaches.push_back(SiegeSegmentAimPoint(World, Id));

        for (auto& Company : RearCompanies)
        {
            const auto* Regiment = FindRegiment(World, Company.Id);
            if (Regiment)
            {
                const auto Point = Regiment->pose.position;
                const float Closure = Advance(Company, Point);
                const float Moved = GroundDistance(Company.Start, Point);
                Company.MinAdvance = FMath::Min(Company.MinAdvance, Closure);
                Company.MaxAdvance = FMath::Max(Company.MaxAdvance, Closure);
                if (World.tick == 600)
                    Company.AdvanceAt600 = Closure;
                if (!Company.FirstMeter && Moved >= 1.f)
                    Company.FirstMeter = World.tick;
                if (!Company.FirstTenMeters && Moved >= 10.f)
                    Company.FirstTenMeters = World.tick;
                if (!Company.FirstFiringPost && Regiment->siege_firing_post)
                    Company.FirstFiringPost = World.tick;
                if (Regiment->march_lane)
                {
                    Company.PeakLaneStall = FMath::Max(Company.PeakLaneStall, Regiment->march_lane->stalled_seconds);
                    if (!Company.FirstLaneStall && Regiment->march_lane->stalled_seconds >= MarchLane::StallSeconds)
                        Company.FirstLaneStall = World.tick;
                }
                if (!Company.FirstStall && World.tick >= 100 &&
                    (Company.FirstMeter || Company.FirstMoveOrder || World.tick >= 200) &&
                    GroundDistance(Company.Previous, Point) < .2f)
                {
                    Company.FirstStall = World.tick;
                    Company.StallOrder = Regiment->order;
                    Company.StallSweep = Sweep(*Regiment);
                }
                Company.Previous = Point;
            }
            if (Regiment && !Company.AssignedEquipment)
            {
                Company.AssignedEquipment = AssignedToSiegeTower(World, *Regiment) ||
                    std::ranges::any_of(World.siege_equipment, [&](const SiegeEquipmentState& Device)
                    {
                        return Device.crew_regiment == Company.Id;
                    });
                if (Company.AssignedEquipment)
                {
                    for (size_t Index = 0; Index < World.siege_equipment.size(); ++Index)
                        if (const auto& Device = World.siege_equipment[Index]; Device.crew_regiment == Company.Id)
                            Company.EquipmentOwner += FString::Printf(TEXT("%s#%d/phase%d@%llu "),
                                Device.kind == SiegeEquipmentKind::Ladder ? TEXT("ladder") : TEXT("ram"),
                                int32(Index + 1), int32(Device.phase), World.tick);
                    for (size_t Index = 0; Index < World.siege_towers.size(); ++Index)
                        if (const auto& Tower = World.siege_towers[Index]; Tower.regiment == Company.Id)
                            Company.EquipmentOwner += FString::Printf(TEXT("tower#%d/phase%d@%llu "),
                                int32(Index + 1), int32(Tower.phase), World.tick);
                }
            }
            if (Regiment && !Company.EquipmentQueue && Regiment->order &&
                Regiment->order->priority == PlayerOrderPriority - 2 && Regiment->order->facing &&
                (Regiment->order->type == OrderType::MoveTo || Regiment->order->type == OrderType::HoldLine))
            {
                const auto Size = Footprint(*Regiment);
                const auto MatchesQueue = [&](Pose Device)
                {
                    if (Dot(Forward(*Regiment->order->facing), Forward(Device.yaw)) < .95f)
                        return false;
                    const auto Offset = Regiment->order->point - Device.position;
                    const float Back = -Dot(Offset, Forward(Device.yaw)) - (.5f * Size.depth_m + 4.f);
                    const float Side = FMath::Abs(Dot(Offset, Right(Device.yaw)));
                    return FMath::Abs(Offset.z) < .25f && FMath::Min(FMath::Abs(Back), FMath::Abs(Back - Size.depth_m - 2.f)) <= 2.f &&
                        FMath::Min(Side, FMath::Abs(Side - Size.width_m - .7f)) <= 2.f;
                };
                for (size_t Index = 0; Index < World.siege_equipment.size(); ++Index)
                    if (const auto& Device = World.siege_equipment[Index]; Device.phase != SiegeEquipmentPhase::Emplaced &&
                        Device.phase != SiegeEquipmentPhase::Withdrawing && MatchesQueue(Device.pose))
                        Company.QueueOwner += FString::Printf(TEXT("%s#%d/crew%llu@%llu "),
                            Device.kind == SiegeEquipmentKind::Ladder ? TEXT("ladder") : TEXT("ram"),
                            int32(Index + 1), Device.crew_regiment.value, World.tick);
                for (size_t Index = 0; Index < World.siege_towers.size(); ++Index)
                    if (const auto& Tower = World.siege_towers[Index]; Tower.phase != SiegeTowerPhase::Destroyed && MatchesQueue(Tower.pose))
                        Company.QueueOwner += FString::Printf(TEXT("tower#%d/crew%llu@%llu "),
                            int32(Index + 1), Tower.regiment.value, World.tick);
                Company.EquipmentQueue = !Company.QueueOwner.IsEmpty();
            }
            if (Company.Entered)
                continue;
            size_t Moved = 0, EquipmentApproaches = 0, GateApproaches = 0;
            std::vector<size_t> BreachApproaches(Breaches.size());
            for (const auto& Footman : Company.Footmen)
            {
                const auto* Unit = FindUnit(World, Footman.Id);
                if (!Unit || !Unit->alive)
                    continue;
                const auto Point = Unit->pose.position;
                if (CrossedOuterCurtain(Point))
                {
                    Company.Entered = true;
                    break;
                }
                Moved += GroundDistance(Footman.Start, Point) >= 10.f;
                const auto Approached = [&](Vec3 Target)
                {
                    return GroundDistance(Footman.Start, Target) - GroundDistance(Point, Target) >= 10.f;
                };
                EquipmentApproaches += Approached(Company.Equipment);
                GateApproaches += Approached(Company.Gate);
                for (size_t Index = 0; Index < Breaches.size(); ++Index)
                    BreachApproaches[Index] += Approached(Breaches[Index]);
            }
            if (Company.Entered)
                continue;
            const auto HalfCompany = Company.Footmen.size() / 2;
            Company.Moved |= Moved > HalfCompany;
            Company.ApproachedEquipment |= EquipmentApproaches > HalfCompany;
            Company.ApproachedGate |= GateApproaches > HalfCompany;
            Company.ApproachedBreach |= std::ranges::any_of(BreachApproaches, [&](size_t Count) { return Count > HalfCompany; });
        }

        std::vector<FDeckThreat> Threats;
        for (const auto& Gate : Gates)
        {
            const bool UnderAttack = std::ranges::any_of(World.units, [&](const UnitState& Unit)
            {
                return Unit.alive && GroundDistance(Unit.pose.position, Gate) <= 10.f &&
                    IsSiegeAttacker(World, UnitTeam(World, Unit));
            });
            if (UnderAttack)
            {
                auto Point = Gate;
                Point.z = Fort.center.z + MarchFortressGateWalkHeight(Fort);
                Threats.push_back({Point, EThreat::Gate});
            }
        }
        for (const auto& Device : World.siege_equipment)
            if (Device.kind == SiegeEquipmentKind::Ladder && Device.phase == SiegeEquipmentPhase::Emplaced &&
                (Device.outer_landing || SiegeSegmentIntact(World, Device.siege_segment)))
            {
                const auto Top = Device.pose.position + Forward(Device.pose.yaw) * SiegeExteriorLadderRunM +
                    Vec3{0.f, 0.f, Fort.walk_height};
                Threats.push_back({Device.outer_landing.value_or(Top), EThreat::Ladder});
            }
        for (const auto& Tower : World.siege_towers)
            if (Tower.phase == SiegeTowerPhase::Deployed)
                Threats.push_back({Tower.landing, EThreat::Tower});

        for (const auto& Guard : DeckGarrison)
        {
            const auto* Unit = FindUnit(World, Guard.Id);
            if (!Unit || !Foot(*Unit) || Unit->fortress_descending || Unit->jump_started_tick)
                continue;
            const auto Point = Unit->pose.position;
            if (Point.z <= Fort.center.z + 1.f || GroundDistance(Guard.Start, Point) < 5.f ||
                !CanStandOnFortressDeck(World, Point))
                continue;
            for (const auto& Threat : Threats)
            {
                const float InitialDistance = GroundDistance(Guard.Start, Threat.Point);
                const float CurrentDistance = GroundDistance(Point, Threat.Point);
                if (InitialDistance < 12.f || CurrentDistance > 7.f || InitialDistance - CurrentDistance < 5.f ||
                    FMath::Abs(Point.z - Threat.Point.z) > 2.f)
                    continue;
                RelievedGarrison.Add(Guard.Id.value);
                switch (Threat.Kind)
                {
                case EThreat::Gate: GateRelief.Add(Guard.Id.value); break;
                case EThreat::Ladder: LadderRelief.Add(Guard.Id.value); break;
                case EThreat::Tower: TowerRelief.Add(Guard.Id.value); break;
                }
            }
        }
    };

    TMap<uint64, size_t> RearIndex;
    for (size_t Index = 0; Index < RearCompanies.size(); ++Index)
        RearIndex.Add(RearCompanies[Index].Id.value, Index);
    for (constexpr Tick Deadline = 1800; World.tick < Deadline && World.outcome == BattleOutcome::Running;)
    {
        const auto ObstacleCount = World.scenario.obstacles.size();
        if (const auto Result = Step(World, {}, {}, Navigation); !Result)
        {
            AddError(FString::Printf(TEXT("The full siege stopped at tick %llu"), World.tick));
            for (const auto& Diagnostic : Result.diagnostics)
                AddError(UTF8_TO_TCHAR(Diagnostic.message.c_str()));
            return false;
        }
        Mission.Update(World);
        for (auto& Company : RearCompanies)
        {
            for (const auto& Footman : Company.Footmen)
                if (!Company.Entrants.Contains(Footman.Id.value))
                    if (const auto* Unit = FindUnit(World, Footman.Id); Unit && Unit->alive && CrossedOuterCurtain(Unit->pose.position))
                        Company.Entrants.Add(Footman.Id.value);
            const auto* Regiment = FindRegiment(World, Company.Id);
            if (!Regiment || !Regiment->order)
                continue;
            const auto& Order = *Regiment->order;
            if (!Company.FirstMoveOrder && Order.type == OrderType::MoveTo)
                Company.FirstMoveOrder = World.tick;
            if (Order.status == OrderStatus::Failed && (!Company.FailedOrders || Company.LastFailedOrder != Order.id))
            {
                if (!Company.FirstFailure)
                    Company.FirstFailure = World.tick;
                Company.LastFailedOrder = Order.id;
                Company.LastFailedPriority = Order.priority;
                ++Company.FailedOrders;
                auto& Failure = Company.FailuresByPriority.FindOrAdd(Order.priority);
                if (!Failure.Count)
                {
                    Failure.First = World.tick;
                    Failure.Goal = Order.point;
                }
                ++Failure.Count;
            }
        }
        bool bGateOpened = false;
        for (const auto& Event : World.events)
        {
            if (Event.kind == EventKind::SiegeBreached)
                for (auto& Gate : GateProgress)
                    if (Gate.Segment == Event.siege_segment && !Gate.Opened)
                    {
                        Gate.Opened = World.tick;
                        bGateOpened = true;
                    }
            if (Event.kind == EventKind::AttackLaunched && !Event.projectile && Event.source && Event.target)
            {
                LastMelee.Add(Event.source.value, World.tick);
                LastMelee.Add(Event.target.value, World.tick);
            }
            if (Event.kind != EventKind::CommandRejected && Event.kind != EventKind::DecisionTrace &&
                (Event.kind != EventKind::AttackLaunched || !Event.projectile))
                continue;
            const auto* Index = RearIndex.Find(Event.regiment.value);
            if (!Index)
                continue;
            auto& Company = RearCompanies[*Index];
            if (Event.kind == EventKind::DecisionTrace)
            {
                auto* Failure = Company.FailuresByPriority.Find(Company.LastFailedPriority);
                if (Failure && Failure->First == World.tick)
                    Failure->Decision = UTF8_TO_TCHAR(Event.reason.c_str());
                continue;
            }
            if (Event.kind == EventKind::CommandRejected)
            {
                if (Company.FirstRejection.IsEmpty())
                    Company.FirstRejection = FString::Printf(TEXT("%s@%llu"), UTF8_TO_TCHAR(Event.reason.c_str()), World.tick);
                continue;
            }
            if (!Company.FirstShot)
                Company.FirstShot = World.tick;
            Company.LastShot = World.tick;
            ++Company.Shots;
        }
        if (ObstacleCount != World.scenario.obstacles.size() ||
            std::ranges::any_of(World.events, [](const auto& Event) { return Event.kind == EventKind::SiegeBreached; }))
            Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        if (World.tick % 20 == 0 || World.tick == Deadline || World.outcome != BattleOutcome::Running)
            SampleMovement();
        if (bGateOpened || World.tick % GateSamplePeriod == 0 || World.tick == Deadline ||
            World.outcome != BattleOutcome::Running)
            SampleGates();
        if (World.tick >= 1401 && World.tick <= 1601 && (World.tick - 1401) % 40 == 0)
            TraceWestMouth();
        for (const auto& Jam : World.gate_jams)
        {
            const bool bMarked = Jam.marked_tick == World.tick;
            const bool bCleared = Jam.cleared_tick == World.tick;
            if (!bMarked && !bCleared)
                continue;
            const auto Gate = std::ranges::find(GateProgress, Jam.segment, &FGateProgress::Segment);
            if (Gate == GateProgress.end())
                continue;
            if (bMarked)
            {
                if (!Gate->FirstMarked)
                    Gate->FirstMarked = World.tick;
                ++Gate->Marks;
                Gate->MarkedUnits.Add(Jam.unit.value);
            }
            if (bCleared)
            {
                Gate->LastCleared = World.tick;
                ++Gate->Clears;
                Gate->ClearedUnits.Add(Jam.unit.value);
            }
        }

        for (size_t Index = 0; Index < Tracks.size(); ++Index)
        {
            const auto& Tower = World.siege_towers[Index];
            auto& Track = Tracks[Index];
            if (!Track.Docked && Tower.phase == SiegeTowerPhase::Deployed)
                Track.Docked = World.tick;
            if (!Track.Destroyed && Tower.phase == SiegeTowerPhase::Destroyed)
                Track.Destroyed = World.tick;
            if (Tower.phase == SiegeTowerPhase::Deployed)
            {
                for (const auto& Boarder : Tower.boarders)
                    if (const auto* Unit = FindUnit(World, Boarder.unit); Unit && Unit->alive)
                    {
                        if (Boarder.phase == SiegeTowerBoardingPhase::Approaching)
                            Track.Approaching.Add(Unit->id.value);
                        if (Boarder.phase == SiegeTowerBoardingPhase::Climbing && Track.Approaching.Contains(Unit->id.value))
                            Track.Climbers.Add(Unit->id.value);
                    }
                const auto NoteLandings = [&](const TSet<uint64>& Candidates, TSet<uint64>& Landings)
                {
                    for (const auto Id : Candidates)
                    {
                        const auto* Unit = FindUnit(World, {Id});
                        if (!Landings.Contains(Id) && Unit && Unit->alive && !IsSiegeEquipmentCrew(World, Unit->id) &&
                            Distance(Unit->pose.position, Tower.landing) < 2.5f && CanStandOnFortressDeck(World, Unit->pose.position))
                            Landings.Add(Id);
                    }
                };
                NoteLandings(Track.FirstPassengers, Track.InitialLandings);
                NoteLandings(Track.Climbers, Track.ReserveLandings);
            }
            for (const auto& Event : World.events)
            {
                if (Event.kind == EventKind::Hit && Event.siege_tower == Index + 1 && Event.amount > 0.f)
                    ++Track.Hits;
                if (Event.kind == EventKind::AttackLaunched && Event.target && !Event.projectile &&
                    (Track.InitialLandings.Contains(Event.source.value) || Track.ReserveLandings.Contains(Event.source.value)))
                    Track.Attackers.Add(Event.source.value);
            }
        }
    }

    AddInfo(TEXT("Daykan gate samples every 10 ticks: inward crossings interpolate the ground-level opening plane. Queued means at least three foot attackers on the approach. Stagnant means under 0.15 m of motion at the mouth, with melee launches in the previous 20 ticks or a nearby ally ahead reported separately."));
    for (auto& Gate : GateProgress)
    {
        if (Gate.StallStart)
            Gate.Stalls.emplace_back(Gate.StallStart, Gate.Sampled);
        FString Intervals;
        Tick Longest = 0;
        for (const auto& [Start, End] : Gate.Stalls)
        {
            Longest = FMath::Max(Longest, End - Start);
            if (End - Start >= 20)
                Intervals += FString::Printf(TEXT("%s%llu-%llu"), Intervals.IsEmpty() ? TEXT("") : TEXT(","), Start, End);
        }
        AddInfo(FString::Printf(
            TEXT("Daykan gate %u (%.1f,%.1f) opened=%llu inward=%d unique=%d first=%llu last=%llu peakQueue=%d peakStagnant=%d peakMelee=%d peakAllyScreen=%d peakUnscreened=%d longestQueuedNoFlow=%llu noFlowAtLeast20=%s"),
            Gate.Segment, Gate.Center.x, Gate.Center.y, Gate.Opened, Gate.Crossings, Gate.Entrants.Num(),
            Gate.FirstCrossing, Gate.LastCrossing, Gate.PeakQueue, Gate.PeakStagnant, Gate.PeakMelee,
            Gate.PeakScreened, Gate.PeakUnscreened, Longest, Intervals.IsEmpty() ? TEXT("-") : *Intervals));
        AddInfo(FString::Printf(
            TEXT("Daykan gate %u watchdog markEpisodes=%d markedSoldiers=%d firstMark=%llu successfulMoves=%d movedSoldiers=%d lastMove=%llu"),
            Gate.Segment, Gate.Marks, Gate.MarkedUnits.Num(), Gate.FirstMarked,
            Gate.Clears, Gate.ClearedUnits.Num(), Gate.LastCleared));
    }

    AddInfo(FString::Printf(
        TEXT("Daykan rear foot companies at tick %llu (20-tick samples, start >=25 m from equipment and gates, living majority of original footmen before sampled entry): %d/%d moved >=10 m, %d approached fixed nearest starting equipment, %d approached fixed nearest gate, %d approached an open breach (each >=10 m)"),
        World.tick, int32(std::ranges::count(RearCompanies, true, &FRearCompany::Moved)), int32(RearCompanies.size()),
        int32(std::ranges::count(RearCompanies, true, &FRearCompany::ApproachedEquipment)),
        int32(std::ranges::count(RearCompanies, true, &FRearCompany::ApproachedGate)),
        int32(std::ranges::count(RearCompanies, true, &FRearCompany::ApproachedBreach))));
    AddInfo(FString::Printf(
        TEXT("Daykan deck garrison at tick %llu (20-tick samples, >=5 m moved and approached from >=12 m to <=7 m while alive on a deck): %d/%d foot defenders reached threatened sectors, %d gate with attackers within 10 m, %d emplaced ladder, %d deployed tower"),
        World.tick, RelievedGarrison.Num(), int32(DeckGarrison.size()), GateRelief.Num(), LadderRelief.Num(), TowerRelief.Num()));
    const TCHAR* const OrderTypes[] = {TEXT("Hold"), TEXT("MoveTo"), TEXT("Attack"), TEXT("Withdraw"), TEXT("Rally"),
        TEXT("HoldLine"), TEXT("FallBack"), TEXT("Brace"), TEXT("Pursue"), TEXT("MeleeAssault"), TEXT("AttachToInfantry")};
    const TCHAR* const OrderStatuses[] = {TEXT("pending"), TEXT("active"), TEXT("done"), TEXT("failed"), TEXT("cancelled")};
    int32 Advanced = 0, Lateral = 0, Anchored = 0;
    AddInfo(TEXT("Daykan rear diagnostics: advance is signed closure of the formation anchor toward its initial nearest equipment or gate, whichever improved most, at tick 600/end. Queue marks a sampled staging goal matching equipment geometry."));
    AddInfo(TEXT("Daykan stall details: first stall is the first 20-tick sample with <0.2 m anchor motion after mobilization (or tick 200 without mobilization). Sweep tests allied footprints ahead; @0 means immediate intersection. survivedEntry counts original footmen who entered during any tick and are alive at the end. Zero tick means unobserved."));
    for (const auto& Company : RearCompanies)
    {
        const auto* Regiment = FindRegiment(World, Company.Id);
        if (!Regiment)
            continue;
        const bool bAdvanced = Company.ApproachedEquipment || Company.ApproachedGate || Company.ApproachedBreach;
        Advanced += bAdvanced;
        Lateral += !bAdvanced && Company.Moved;
        Anchored += !bAdvanced && !Company.Moved;
        const auto* Order = Regiment->order ? &*Regiment->order : nullptr;
        const auto Goal = Order ? Order->point : Regiment->pose.position;
        const auto Live = std::ranges::count_if(Company.Footmen, [&](const FStartingFootman& Footman)
        {
            const auto* Unit = FindUnit(World, Footman.Id);
            return Unit && Unit->alive;
        });
        const auto At600 = Company.AdvanceAt600 ? FString::Printf(TEXT("%.1f"), *Company.AdvanceAt600) : FString(TEXT("n/a"));
        int32 SurvivingEntrants = 0;
        for (const auto Id : Company.Entrants)
        {
            const auto* Unit = FindUnit(World, {Id});
            SurvivingEntrants += Unit && Unit->alive;
        }
        FString FailureDetails;
        for (const auto& Entry : Company.FailuresByPriority)
        {
            const auto& Failure = Entry.Value;
            FailureDetails += FString::Printf(TEXT("%s%d:%d first@%llu=(%.1f,%.1f) [%s]"),
                FailureDetails.IsEmpty() ? TEXT("") : TEXT(" "), Entry.Key,
                Failure.Count, Failure.First, Failure.Goal.x, Failure.Goal.y, *Failure.Decision);
        }
        AddInfo(FString::Printf(
            TEXT("Rear %llu %s%s start=(%.0f,%.0f) bows=%d live=%d/%d advance=%s/%.1f m order=%s/%s/%d goal=(%.0f,%.0f) path=%d/%d%s%s equipment=%s%s"),
            Company.Id.value, bAdvanced ? TEXT("advanced") : Company.Moved ? TEXT("lateral") : TEXT("anchored"),
            Company.Entered ? TEXT("+entered") : TEXT(""), Company.Start.x, Company.Start.y, Company.Bows,
            int32(Live), int32(Company.Footmen.size()), *At600,
            Advance(Company, Regiment->pose.position), Order ? OrderTypes[int(Order->type)] : TEXT("none"),
            Order ? OrderStatuses[int(Order->status)] : TEXT("-"), Order ? Order->priority : 0, Goal.x, Goal.y,
            int32(Regiment->waypoint), int32(Regiment->route.size()), Regiment->march_lane ? TEXT("+lane") : TEXT(""),
            Regiment->fortress_transit ? TEXT("+transit") : TEXT(""), Company.AssignedEquipment ? TEXT("assigned") : TEXT("-"),
            Company.EquipmentQueue ? TEXT("+queue") : TEXT("")));
        const auto* Lane = Regiment->march_lane ? &*Regiment->march_lane : nullptr;
        AddInfo(FString::Printf(
            TEXT("Rear %llu trace release=%llu moveOrder=%llu moved1m/10m=%llu/%llu closureMin/Max=%.1f/%.1f firstStall=%llu/%s/%s/%d firstSweep=[%s] finalSweep=[%s] failures=%d(first=%llu) rejection=[%s] lane=%.2fs/attempt%d/yield%llu peak=%.2fs firstLaneStall=%llu post=%llu shots=%d(%llu..%llu) owner=[%s] queue=[%s] survivedEntry=%d failureByPriority=[%s]"),
            Company.Id.value, Regiment->siege_assault_release.value_or(0), Company.FirstMoveOrder, Company.FirstMeter,
            Company.FirstTenMeters, Company.MinAdvance, Company.MaxAdvance, Company.FirstStall,
            Company.StallOrder ? OrderTypes[int(Company.StallOrder->type)] : TEXT("none"),
            Company.StallOrder ? OrderStatuses[int(Company.StallOrder->status)] : TEXT("-"),
            Company.StallOrder ? Company.StallOrder->priority : 0, *Company.StallSweep, *Sweep(*Regiment),
            Company.FailedOrders, Company.FirstFailure, *Company.FirstRejection,
            Lane ? Lane->stalled_seconds : 0.f, Lane ? int32(Lane->recovery_attempts) : 0,
            Lane ? Lane->yield_to.value : uint64(0), Company.PeakLaneStall, Company.FirstLaneStall,
            Company.FirstFiringPost, Company.Shots, Company.FirstShot, Company.LastShot,
            *Company.EquipmentOwner, *Company.QueueOwner, SurvivingEntrants, *FailureDetails));
    }
    AddInfo(FString::Printf(TEXT("Daykan rear outcome: %d advanced, %d moved sideways or away, %d stayed anchored"),
        Advanced, Lateral, Anchored));

    bool bLandingCouldOperate = false;
    int32 ReserveLandings = 0;
    int32 Attackers = 0;
    for (size_t Index = 0; Index < Tracks.size(); ++Index)
    {
        const auto& Track = Tracks[Index];
        AddInfo(FString::Printf(
            TEXT("Tower %u at tick %llu: bridge lowered %llu, destroyed %llu, hits %d, first arrivals %d, reserve approaches %d, climbs %d, reserve arrivals %d, melee attackers %d"),
            uint32(Index + 1), World.tick, Track.Docked, Track.Destroyed, Track.Hits, Track.InitialLandings.Num(),
            Track.Approaching.Num(), Track.Climbers.Num(), Track.ReserveLandings.Num(), Track.Attackers.Num()));
        TestTrue(TEXT("An AI tower completes its approach unless the garrison destroys it"),
            Track.Docked || Track.Hits >= int32(SiegeTowerMaxHits));
        if (Track.Destroyed)
            TestEqual(TEXT("Only accumulated ballista hits destroy a tower"), Track.Hits, int32(SiegeTowerMaxHits));
        if (Track.Docked && (Track.Destroyed ? Track.Destroyed : World.tick) - Track.Docked >= 400)
            bLandingCouldOperate = true;
        ReserveLandings += Track.ReserveLandings.Num();
        Attackers += Track.Attackers.Num();
    }
    if (bLandingCouldOperate)
    {
        TestTrue(TEXT("A company sends fresh infantry through the deployed tower"), ReserveLandings > 0);
        TestTrue(TEXT("Infantry leaving the bridge launch real melee attacks"), Attackers > 0);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentChronicleOutpostWallTest, "RegimentBattle.Mission.ChronicleOutpostWall",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentChronicleOutpostWallTest::RunTest(const FString&)
{
    using namespace battle;
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The Third Outpost loads from the catalogue"),
        RegimentMissionPresets::LoadBuiltIn(MissionThirdOutpostId, Preset)))
        return false;
    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    auto Created = CreateChronicleWorld(*this, Preset, Scenario);
    if (!TestTrue(TEXT("The Third Outpost creates a tactical world"), bool(Created)))
        return false;
    auto& World = Created.value;
    const auto Lizard = std::ranges::find(World.units, BattlePlatform::Catapult, &UnitSpec::platform);
    if (!TestTrue(TEXT("The orc attackers deploy a siege lizard"),
            Lizard != World.units.end() && UnitTeam(World, *Lizard) == 0))
        return false;
    const auto* Carrier = FindRegiment(World, Lizard->regiment);
    if (!TestTrue(TEXT("The siege lizard deploys independently without crew or commander"),
            Carrier && Carrier->autonomous_single_figure && Carrier->units.size() == 1 &&
            !Commander(World, Carrier->id)))
        return false;

    const auto Navigation = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    const auto LizardId = Lizard->id;
    const Vec3 LizardStart = Lizard->pose.position;
    bool bDamagedFortification = false;
    while (World.tick < 900 && World.outcome == BattleOutcome::Running && !bDamagedFortification)
    {
        if (!TestTrue(TEXT("The siege lizard's bombardment advances"), bool(Step(World, {}, {}, Navigation))))
            return false;
        bDamagedFortification = std::ranges::any_of(World.events, [LizardId](const auto& Event)
        { return Event.kind == EventKind::SiegeDamaged && Event.source == LizardId && Event.projectile; });
    }
    TestTrue(TEXT("The siege lizard damages the fortress without a command"), bDamagedFortification);

    // Check access through a wall breach with the gate still intact.
    uint32 Wall = 0;
    float Closest = MAX_flt;
    for (uint32 Segment = 1; Segment <= World.siege_segments.size(); ++Segment)
    {
        if (Scenario.siege_segments[Segment - 1].kind != SiegeSegmentKind::Wall)
            continue;
        const auto Target = SiegeSegmentAimPoint(World, Segment);
        const float Range = Distance(LizardStart, {Target.x, Target.y, LizardStart.z});
        if (Range >= 10.f && Range < Closest)
        {
            Wall = Segment;
            Closest = Range;
        }
    }
    if (!TestTrue(TEXT("The outpost has a wall section near the assault"), Wall != 0))
        return false;
    auto Routing = CreateChronicleWorld(*this, Preset, Scenario);
    if (!TestTrue(TEXT("The outpost has a fresh deployment and a breakthrough objective"),
        bool(Routing) && Scenario.objective.has_value()))
        return false;
    auto& RouteWorld = Routing.value;
    const auto* Assault = FindRegiment(RouteWorld, RegimentId{1});
    if (!TestTrue(TEXT("The leading assault company is present"), Assault && !Assault->units.empty()))
        return false;
    auto Approach = *Assault;
    const auto Breach = SiegeSegmentAimPoint(RouteWorld, Wall);
    Approach.pose = {{Breach.x - 8.f, Breach.y, 0.f}, 0.f};
    const Pose Objective{Scenario.objective->center, 0.f};
    TestTrue(TEXT("Intact walls and gate prevent entry to the breakthrough zone"),
        FindFortressTransitRoute(RouteWorld, Approach, Objective).status == Status::NoPath);
    TestTrue(TEXT("The chosen wall section opens in the route fixture"),
        DamageSiegeSegment(RouteWorld, Wall, Assault->units.front(), RouteWorld.siege_segments[Wall - 1].remaining_hits));
    TestTrue(TEXT("The west gate remains intact in the route fixture"),
        SiegeSegmentIntact(RouteWorld, FortressGateSegment(RouteWorld)));
    TestTrue(TEXT("Infantry can cross the selected breach to reach the breakthrough zone"),
        FindFortressTransitRoute(RouteWorld, Approach, Objective).status == Status::Ok);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosBombardmentTest, "RegimentBattle.Mission.PalaepaphosBombardment",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosBombardmentTest::RunTest(const FString&)
{
    using namespace battle;
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Palaepaphos loads from the catalogue"),
        RegimentMissionPresets::LoadBuiltIn(MissionPalaepaphosId, Preset)))
        return false;
    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    auto Created = CreateChronicleWorld(*this, Preset, Scenario);
    if (!TestTrue(TEXT("Palaepaphos creates a tactical world"), bool(Created)))
        return false;
    auto& World = Created.value;
    const auto Gun = std::ranges::find(World.units, BattlePlatform::Catapult, &UnitSpec::platform);
    if (!TestTrue(TEXT("The catapults retain their historical attacking roster"),
        Gun != World.units.end() && UnitTeam(World, *Gun) == 1 && IsSiegeAttacker(World, 1)))
        return false;
    const auto Battery = Gun->regiment;
    const auto Officer = std::ranges::find_if(World.officers, [&](const auto& Record) {
        const auto* Figure = FindUnit(World, Record.unit);
        return Record.role == 2 && Figure && Figure->regiment == Battery;
    });
    if (!TestTrue(TEXT("The Persian battery commander can signal their catapults in the simulation"),
        Officer != World.officers.end() && AcquireControl(World, Officer->unit) == Status::Ok &&
        AssessLocalSignal(World, Officer->unit, Battery).status == LocalSignalStatus::Ready))
        return false;
    uint32 Target = 0;
    for (uint32 Segment = 1; Segment <= World.siege_segments.size(); ++Segment)
    {
        const auto Aim = SiegeSegmentAimPoint(World, Segment);
        const float Gap = std::hypot(Aim.x - Gun->pose.position.x, Aim.y - Gun->pose.position.y);
        if (Gap >= 10.f && Gap <= Gun->weapon.range)
        {
            Target = Segment;
            break;
        }
    }
    if (!TestTrue(TEXT("The Persian battery starts within range of a wall section"), Target != 0))
        return false;
    Command Shot;
    Shot.kind = CommandKind::OrderSiegeAttack;
    Shot.unit = Officer->unit;
    Shot.regiment = Battery;
    Shot.siege_segment = Target;
    const CommandEnvelope Orders[] = {{World.tick, 1, Shot}};
    const auto Navigation = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    if (!TestTrue(TEXT("The Persian battery receives the siege attack order"),
        bool(Step(World, Orders, {}, Navigation))))
        return false;
    TestEqual(TEXT("The Persian order designates the chosen section"), FindRegiment(World, Battery)->siege_target, Target);
    const auto InitialHits = World.siege_segments[Target - 1].remaining_hits;
    const Tick FireDeadline = World.tick + 400;
    while (World.tick < FireDeadline && World.siege_segments[Target - 1].remaining_hits == InitialHits)
        if (!TestTrue(TEXT("The Persian bombardment advances"), bool(Step(World, {}, {}, Navigation))))
            return false;
    TestTrue(TEXT("The Persian catapult damages its assigned section"),
        World.siege_segments[Target - 1].remaining_hits < InitialHits);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentChronicleFootCommandTest, "RegimentBattle.Mission.ChronicleFootCommand",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentChronicleFootCommandTest::RunTest(const FString&)
{
    using namespace battle;
    for (const FGuid Id : {MissionSoLeylId, MissionDaykanId})
    {
        FMissionPreset Preset;
        if (!TestTrue(TEXT("The infantry legion's mission loads"), RegimentMissionPresets::LoadBuiltIn(Id, Preset)))
            continue;
        const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
        auto Created = CreateChronicleWorld(*this, Preset, Scenario);
        if (!TestTrue(TEXT("The legion's command hierarchy loads"), bool(Created) && Created.value.command_state.has_value()))
            continue;
        const auto& World = Created.value;
        const int32 Legion = Preset.Era.BlueFaction == TEXT("undead") ? 0 : 1;
        for (const auto& Unit : World.units)
        {
            const auto* Regiment = FindRegiment(World, Unit.regiment);
            if ((Regiment ? Regiment->team : Unit.independent_team) == Legion)
                TestTrue(TEXT("All Legion figures are on foot"), Unit.troop != UnitTroop::Mounted);
        }
        const auto& Hierarchy = World.command_state->hierarchy;
        const auto Army = std::ranges::find_if(Hierarchy.nodes, [Legion](const auto& Node) {
            return Node.team == Legion && Node.level == command::Level::Army;
        });
        TestTrue(TEXT("The Legion retains its army commander and group links"),
            Army != Hierarchy.nodes.end() && Army->commander && !Army->children.empty());
        for (const auto& Node : Hierarchy.nodes)
        {
            if (Node.team != Legion)
                continue;
            const auto Officer = std::ranges::find(World.officers, Node.commander, &OfficerSpec::id);
            const auto* Figure = Officer != World.officers.end() ? FindUnit(World, Officer->unit) : nullptr;
            TestTrue(TEXT("Every Legion command node retains a commander on foot"),
                Figure && Figure->troop != UnitTroop::Mounted);
        }
    }
    return !HasAnyErrors();
}

#endif
