#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/Count.h"
#include "Engine/StaticMesh.h"
#include "RegimentEraCatalog.h"
#include "RegimentGameModules.h"
#include "RegimentMissionScenario.h"
#include "RegimentOfficerOrders.h"
#include "RegimentSiegePresentation.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Control.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/Simulation.h"
#include <map>
THIRD_PARTY_INCLUDES_END

namespace
{
bool MakeSiegeEngineeringFixture(FMissionPreset& Preset)
{
    const auto* Era = RegimentEraCatalog::Find(TEXT("ancient"));
    if (!Era)
        return false;
    RegimentMissionPresets::ApplyEra(Preset, *Era);
    Preset.Era.BlueFaction = TEXT("persia");
    Preset.Era.OrangeFaction = TEXT("greece");
    Preset.Terrain = battle::MarchTerrain::AntiqueFortress;
    Preset.Field = {200, 122};
    Preset.Objective.TimeLimitSeconds = MissionMaxTimeLimit;
    Preset.bDirectDeployment = true;
    for (auto& Entry : Preset.Roster)
        Entry.bEnabled = false;
    const auto Fort = battle::MarchFortressLayout(Preset.Field, Preset.Terrain);
    const float West = Fort.center.x - Fort.half_width;
    const auto Deploy = [&](int32 Slot, FMissionRosterEntry Entry, float X, float Y, int32 Group = 2)
    {
        Entry.Group = Group;
        Entry.StartX = West + X;
        Entry.StartY = Y;
        Preset.Roster[Slot] = Entry;
    };

    Deploy(0, {17, 18, 8}, -44.f, 0.f);
    Deploy(1, {20, 12, 10}, -47.f, -15.f);
    Deploy(2, {18, 12, 10}, -47.f, 15.f);
    Deploy(3, {0, 28, 0}, -40.f, -25.f);
    FMissionRosterEntry Catapult;
    Catapult.Platform = battle::BattlePlatform::Catapult;
    Catapult.PlatformCount = 1;
    Deploy(4, Catapult.Clamped(), -30.f, -13.f, 1);
    Deploy(5, Catapult.Clamped(), -34.f, 13.f, 3);
    Deploy(MissionRosterIndex(0, 6), {6, 0, 19}, -57.f, -16.f);
    Deploy(MissionRosterIndex(0, 7), {23, 0, 7}, -57.f, 16.f);
    Deploy(MissionRosterIndex(1, 0), {10, 13, 9}, 9.f, -8.f);
    Deploy(MissionRosterIndex(1, 1), {12, 12, 6}, 9.f, 8.f);
    return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeRamPickupTest, "RegimentBattle.Eras.SiegeRamPickup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeRamPickupTest::RunTest(const FString& Parameters)
{
    using namespace battle;
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Ancient equipment is available for the test"), MakeSiegeEngineeringFixture(Preset)))
        return false;
    const auto Opening = MakeMissionOpening(Preset);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    auto Created = CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The fixture creates a tactical world"), bool(Created)))
        return false;
    auto& World = Created.value;
    if (!TestEqual(TEXT("Both ladder and ram are staged"), int32(World.siege_equipment.size()), 2))
        return false;
    const auto Ram = std::ranges::find(World.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    const auto Ladder = std::ranges::find(World.siege_equipment, SiegeEquipmentKind::Ladder, &SiegeEquipmentState::kind);
    if (!TestTrue(TEXT("The two staged props have different kinds"),
        Ram != World.siege_equipment.end() && Ladder != World.siege_equipment.end()))
        return false;
    const uint32 RamId = uint32(Ram - World.siege_equipment.begin() + 1);
    const auto MainOfficer = RegimentOfficerOrders::FindOfficer(World, 0);
    if (!TestTrue(TEXT("The normal player picker resolves the Persian commander"), bool(MainOfficer)) ||
        !TestTrue(TEXT("The normal commander can be possessed"), AcquireControl(World, MainOfficer) == Status::Ok))
        return false;
    const auto LocalRegiments = RegimentOfficerOrders::Regiments(World, MainOfficer);
    if (!TestFalse(TEXT("The command panel has a regiment to receive the pickup"), LocalRegiments.empty()))
        return false;
    Command Claim;
    Claim.kind = CommandKind::ClaimSiegeEquipment;
    Claim.unit = MainOfficer;
    Claim.regiment = LocalRegiments.front();
    Claim.siege_segment = RamId;
    TestTrue(TEXT("The default Persian command panel enables taking the ram at the authored start"),
        AssessFortressPickup(World, Claim) == FortressPickupStatus::Ready);

    const auto Other = std::ranges::find_if(World.officers, [&](const auto& Candidate)
    {
        const auto* Figure = FindUnit(World, Candidate.unit);
        const auto* Company = Figure ? FindRegiment(World, Figure->regiment) : nullptr;
        return Candidate.role == 2 && Company && Company->team == 0 &&
            Candidate.unit != MainOfficer && Distance(Company->pose.position, Ram->pose.position) > 13.f &&
            std::ranges::none_of(Company->units, [&](auto Id) {
                return IsSiegeEngine(FindUnit(World, Id)->platform);
            }) &&
            std::ranges::count_if(Company->units, [&](auto Id) {
                const auto* Member = FindUnit(World, Id);
                return Member && !Member->archer && Member->platform == BattlePlatform::None;
            }) >= 6;
    });
    if (!TestTrue(TEXT("A flank officer starts far enough to require the pickup march"),
        Other != World.officers.end()) ||
        !TestTrue(TEXT("The player can switch to that officer"), AcquireControl(World, Other->unit) == Status::Ok))
        return false;
    Claim.unit = Other->unit;
    Claim.regiment = FindUnit(World, Other->unit)->regiment;
    if (!TestTrue(TEXT("The flank infantry can take the distant ram"), CanClaimFortressEquipment(World, Claim)))
        return false;

    const auto Grid = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    const CommandEnvelope Input{World.tick, 1, Claim};
    if (!TestTrue(TEXT("The player's ram command enters the ordinary simulation"), bool(Step(World, std::span{&Input, 1}, {}, Grid))))
        return false;
    TestTrue(TEXT("The selected ram receives the march order"), Ram->phase == SiegeEquipmentPhase::Approaching);
    TestTrue(TEXT("The ladder stays parked"), Ladder->phase == SiegeEquipmentPhase::Parked);
    TestTrue(TEXT("The pickup initially assigns the regiment, not a teleporting crew"),
        Ram->crew_regiment == Claim.regiment && !Ram->crew.front());
    for (int32 TickIndex = 0; TickIndex < 650 && Ram->phase == SiegeEquipmentPhase::Approaching; ++TickIndex)
        if (!Step(World, {}, {}, Grid))
            break;
    TestTrue(TEXT("The regiment reaches the ram and assigns a crew"), Ram->phase == SiegeEquipmentPhase::Carrying);
    TestEqual(TEXT("Four infantrymen staff the ram"),
        int32(std::ranges::count_if(Ram->crew, [](auto Id) { return bool(Id); })), 4);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeArtilleryTest, "RegimentBattle.Eras.SiegeArtillery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeArtilleryTest::RunTest(const FString& Parameters)
{
    using namespace battle;
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Ancient artillery is available for the test"), MakeSiegeEngineeringFixture(Preset)))
        return false;
    const auto Opening = MakeMissionOpening(Preset);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    if (!TestTrue(TEXT("The artillery fixture has fortress commands"), Scenario.fortress && Scenario.command_setup))
        return false;
    const auto& Fort = *Scenario.fortress;
    const auto Gate = MarchFortressGatehouse(Fort);
    const Vec3 GateCenter{.5f * (Gate.min_x + Gate.max_x), Fort.center.y + Fort.gate_y_offset, Fort.center.z};
    const auto& Setup = *Scenario.command_setup;
    TSet<uint64> BatteryGroups;
    TSet<FVector> FiringStations;
    for (const auto& Piece : Scenario.units)
    {
        if (Piece.platform != BattlePlatform::Catapult)
            continue;
        const auto Leaf = std::ranges::find(Setup.hierarchy.nodes, Piece.regiment, &command::CommandNode::regiment);
        if (!TestTrue(TEXT("Every catapult has a regiment command"), Leaf != Setup.hierarchy.nodes.end()))
            return false;
        const auto Group = std::ranges::find(Setup.hierarchy.nodes, Leaf->parent, &command::CommandNode::id);
        if (!TestTrue(TEXT("Every battery belongs to an artillery group"), Group != Setup.hierarchy.nodes.end()))
            return false;
        TestTrue(TEXT("The battery group is an independent command with only its own regiment"),
            command::IsCommandRoot(*Group) && bool(Group->commander) && bool(Leaf->commander) &&
            Group->children.size() == 1 && Group->children.front() == Leaf->id);
        BatteryGroups.Add(Group->id.value);
        const auto Task = std::ranges::find(Setup.missions, Group->id, &command::CommandTask::recipient);
        if (!TestTrue(TEXT("The group has a firing-area hold task"),
            Task != Setup.missions.end() && Task->action == command::TaskKind::HoldArea))
            return false;
        const auto At = Task->intent.objective_position;
        FiringStations.Add(FVector(At.x, At.y, At.z));
        const auto Regiment = std::ranges::find(Scenario.regiments, Piece.regiment, &RegimentSpec::id);
        TestTrue(TEXT("The battery starts on its assigned station"),
            Regiment != Scenario.regiments.end() && Distance(At, Regiment->pose.position) < .1f);
        const float Range = Distance(At, GateCenter);
        TestTrue(TEXT("The station has clearance from the catapult's range limits"), Range > 15.f && Range < 38.f);
    }
    TestEqual(TEXT("Two catapults report to separate battery groups"), BatteryGroups.Num(), 2);
    TestEqual(TEXT("The batteries occupy different firing stations"), FiringStations.Num(), 2);

    auto Created = CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The artillery fixture creates a tactical world"), bool(Created)))
        return false;
    auto& World = Created.value;
    auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    bool bBreached = false;
    bool bCatapultShotAtPost = false;
    bool bCatapultShotAtBallista = false;
    bool bBallistaShotAtCatapult = false;
    bool bBallistaShotAtInfantry = false;
    for (int32 TickIndex = 0; TickIndex < 1400; ++TickIndex)
    {
        const auto Obstacles = World.scenario.obstacles.size();
        if (!Step(World, {}, {}, Navigation))
        {
            AddError(TEXT("The artillery test battle failed to advance"));
            return false;
        }
        if (World.scenario.obstacles.size() != Obstacles)
            Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        for (const auto& Event : World.events)
        {
            bBreached |= Event.kind == EventKind::SiegeBreached;
            if (Event.kind != EventKind::AttackLaunched || !Event.projectile)
                continue;
            const auto* Source = FindUnit(World, Event.source);
            const auto* Target = FindUnit(World, Event.target);
            if (!Source || !Target)
                continue;
            if (bBreached && Source->platform == BattlePlatform::Catapult)
            {
                const auto* Post = FindRegiment(World, Target->regiment);
                bCatapultShotAtPost |= Target->platform == BattlePlatform::None && Post && Post->wall_detachment;
                bCatapultShotAtBallista |= Target->platform == BattlePlatform::Ballista;
            }
            if (Source->platform == BattlePlatform::Ballista)
            {
                bBallistaShotAtCatapult |= Target->platform == BattlePlatform::Catapult;
                bBallistaShotAtInfantry |= Target->platform == BattlePlatform::None && Target->troop == UnitTroop::Infantry;
            }
        }
        if (bCatapultShotAtPost && bCatapultShotAtBallista && bBallistaShotAtCatapult && bBallistaShotAtInfantry)
            break;
    }
    TestTrue(TEXT("catapults attack occupied posts after a breach"), bCatapultShotAtPost);
    TestTrue(TEXT("catapults attack the tower artillery after a breach"), bCatapultShotAtBallista);
    TestTrue(TEXT("tower artillery has a clear shot at a catapult"), bBallistaShotAtCatapult);
    TestTrue(TEXT("tower artillery also shoots infantry"), bBallistaShotAtInfantry);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosDeploymentTest, "RegimentBattle.Eras.PalaepaphosDeployment",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosDeploymentTest::RunTest(const FString&)
{
    using namespace battle;
    const auto Items = RegimentGameModules::PlayablePresets(TEXT("ancient"), FString{});
    const auto* Item = Items.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionPalaepaphosId; });
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("Palaepaphos opens from the Antiquity menu"),
        Item && RegimentGameModules::LoadPlayable(TEXT("ancient"), FString{}, *Item, Preset, Error)))
        return false;
    auto Created = CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("The battle spawns a valid world"), bool(Created)))
        return false;
    const auto& World = Created.value;
    int32 Figures[2] = {};
    int32 Bowmen[2] = {};
    int32 Javelinmen[2] = {};
    int32 Slingers = 0;
    int32 Spears[2] = {};
    for (const auto& Unit : World.units)
    {
        const int32 Team = UnitTeam(World, Unit);
        if (!Unit.alive || Team < 0 || Team > 1)
            continue;
        ++Figures[Team];
        Spears[Team] += Unit.troop == UnitTroop::Spearman;
        Bowmen[Team] += Unit.archer && Unit.ranged_weapon == RangedWeapon::Bow;
        Javelinmen[Team] += Unit.archer && Unit.ranged_weapon == RangedWeapon::Javelin && Unit.ammunition_remaining == 3;
        Slingers += Team == 0 && Unit.archer && Unit.ranged_weapon == RangedWeapon::Sling && Unit.ammunition_remaining == 8;
    }
    TestEqual(TEXT("The original garrison is intact"), Figures[0], 463);
    TestTrue(FString::Printf(TEXT("Persia fields a reinforced army (actual %d)"), Figures[1]),
        Figures[1] >= 1300 && Figures[1] <= 1500);
    TestTrue(TEXT("Both armies deploy substantial bow and spear contingents"),
        Bowmen[0] >= 60 && Bowmen[1] >= 100 && Spears[0] >= 100 && Spears[1] >= 100);
    TestTrue(TEXT("The Cypriot slingers and Persian javelinmen deploy in force"),
        Javelinmen[0] >= 9 && Javelinmen[1] >= 50 && Slingers >= 50);

    if (!TestTrue(TEXT("The field companies have a command hierarchy"), World.scenario.command_setup.has_value()))
        return false;
    const auto& Nodes = World.scenario.command_setup->hierarchy.nodes;
    int32 FieldCompanies[2] = {};
    for (const auto& Regiment : World.regiments)
    {
        if (Regiment.wall_detachment)
            continue;
        ++FieldCompanies[Regiment.team];
        const auto Node = std::ranges::find(Nodes, Regiment.id, &command::CommandNode::regiment);
        const auto Officer = Node == Nodes.end() ? World.scenario.officers.end()
            : std::ranges::find(World.scenario.officers, Node->commander, &OfficerSpec::id);
        const auto* Commander = Officer == World.scenario.officers.end() ? nullptr : FindUnit(World, Officer->unit);
        TestTrue(FString::Printf(TEXT("Field company %llu deploys its own officer"), Regiment.id.value),
            Commander && Commander->alive && Commander->regiment == Regiment.id);
    }
    TestTrue(FString::Printf(TEXT("Both teams command beyond the first block of roster slots (blue %d, orange %d)"),
        FieldCompanies[0], FieldCompanies[1]), FieldCompanies[0] >= 10 && FieldCompanies[1] >= 14);
    return !HasAnyErrors();
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRegimentPalaepaphosSiegeTest, "RegimentBattle.Eras.PalaepaphosSiege",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

void FRegimentPalaepaphosSiegeTest::GetTests(TArray<FString>& OutNames, TArray<FString>& OutCommands) const
{
    OutNames = {TEXT("FullGarrison"), TEXT("OriginalGarrison")};
    OutCommands = OutNames;
}

bool FRegimentPalaepaphosSiegeTest::RunTest(const FString& Parameters)
{
    using namespace battle;
    const bool bFullGarrison = Parameters == TEXT("FullGarrison");
    const auto Items = RegimentGameModules::PlayablePresets(TEXT("ancient"), FString{});
    const auto* Item = Items.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionPalaepaphosId; });
    if (!TestNotNull(TEXT("Palaepaphos has a separate Antiquity entry"), Item))
        return false;
    TestTrue(TEXT("Palaepaphos is shown as a historical battle"), Item->bHistorical);
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("The Palaepaphos battle loads from the menu"),
        RegimentGameModules::LoadPlayable(TEXT("ancient"), FString{}, *Item, Preset, Error)))
        return false;
    if (!bFullGarrison)
    {
        // Retain the original gate-throughput check with its opening forces.
        for (int32 Index = 0; Index < MissionRosterCapacity; ++Index)
        {
            const int32 OriginalCompanies = MissionTeam(Index) == 0 ? 4 : 6;
            if (MissionTeamSlot(Index) >= OriginalCompanies)
                Preset.Roster[Index].bEnabled = false;
        }
    }
    if (!RegimentMissionPresets::Validate(Preset, Error))
    {
        AddError(FString::Printf(TEXT("The Palaepaphos preset must pass runtime validation: %s"), *Error.ToString()));
        return false;
    }
    const auto Opening = MakeMissionOpening(Preset);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    auto Created = CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("Palaepaphos assembles the authored world"), bool(Created)))
        return false;
    auto& World = Created.value;
    if (!TestTrue(TEXT("Blue defends the fortress and orange starts outside"),
        Scenario.fortress && Scenario.fortress->defending_team == 0))
        return false;
    TSet<uint64> BatteryRegiments;
    int32 Catapults = 0;
    for (const auto& Unit : World.units)
        if (Unit.platform == BattlePlatform::Catapult && UnitTeam(World, Unit) == 1)
        {
            ++Catapults;
            BatteryRegiments.Add(Unit.regiment.value);
        }
    TestEqual(TEXT("The full siege deploys two Persian catapults"), Catapults, bFullGarrison ? 2 : 0);
    TestEqual(TEXT("The catapults share their own regiment"), BatteryRegiments.Num(), bFullGarrison ? 1 : 0);
    const uint32 GateId = FortressGateSegment(World);
    const uint32 OuterGateId = FortressOuterGateSegment(World);
    if (!TestTrue(TEXT("Both doors of the dogleg start closed"),
        GateId && OuterGateId && SiegeSegmentIntact(World, GateId) && SiegeSegmentIntact(World, OuterGateId)))
        return false;
    const auto& Gate = Scenario.siege_segments[GateId - 1].bounds;
    const float GateY = .5f * (Gate.min_y + Gate.max_y);
    TestTrue(TEXT("The gate is offset toward one flank"), GateY > Scenario.fortress->center.y + 3.f);
    auto Grid = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    bool bBatteryHitWall = false;
    bool bHeavyRamStruck = false;
    bool bLightRamStruck = false;
    bool bBatterySupportedAfterOuterBreach = false;
    const auto TraceGate = [&] {
        if (World.tick % 250 != 0) return;
        for (const auto& R : World.regiments) {
            if (R.team != 1 || R.wall_detachment) continue;
            const auto Ground = std::ranges::count_if(R.units, [&](auto Id) {
                const auto* U = FindUnit(World, Id);
                return U && U->alive && U->pose.position.z < .25f && !U->archer;
            });
            AddInfo(FString::Printf(TEXT("GateTrace %llu %llu n=%d/%d x=%.1f y=%.1f transit=%d order=%d priority=%d"),
                World.tick, R.id.value, int32(Ground), int32(R.units.size()), R.pose.position.x, R.pose.position.y,
                int32(bool(R.fortress_transit)), R.order ? int32(R.order->type) : -1, R.order ? int32(R.order->priority) : 0));
        }
    };
    for (int32 TickIndex = 0; TickIndex < 3600 &&
        (SiegeSegmentIntact(World, GateId) || (bFullGarrison && !bBatteryHitWall)); ++TickIndex)
    {
        const auto ObstacleCount = World.scenario.obstacles.size();
        TraceGate();
        if (!TestTrue(TEXT("The ordinary siege simulation advances"), bool(Step(World, {}, {}, Grid))))
            return false;
        if (World.scenario.obstacles.size() != ObstacleCount)
            Grid = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        for (const auto& Ram : World.siege_equipment)
        {
            if (Ram.kind != SiegeEquipmentKind::Ram || Ram.phase != SiegeEquipmentPhase::Striking)
                continue;
            if (IsPalaepaphosLightRam(World, Ram))
                bLightRamStruck |= Ram.siege_segment == GateId && !SiegeSegmentIntact(World, OuterGateId);
            else
                bHeavyRamStruck |= Ram.siege_segment == OuterGateId && SiegeSegmentIntact(World, GateId);
        }
        bBatteryHitWall |= std::ranges::any_of(World.events, [&](const auto& Event)
        {
            return Event.kind == EventKind::SiegeDamaged && Event.projectile && Event.siege_segment &&
                Scenario.siege_segments[Event.siege_segment - 1].kind == SiegeSegmentKind::Wall &&
                BatteryRegiments.Contains(Event.regiment.value);
        });
        if (!SiegeSegmentIntact(World, OuterGateId))
            bBatterySupportedAfterOuterBreach |= std::ranges::any_of(World.events, [&](const auto& Event)
            {
                return Event.kind == EventKind::AttackLaunched && Event.projectile &&
                    BatteryRegiments.Contains(Event.regiment.value);
            });
    }
    if (bFullGarrison)
    {
        TestTrue(TEXT("The Persian battery lands a stone on the wall from outside the fortress"), bBatteryHitWall);
        TestTrue(TEXT("The battery continues to fire after the first breach"), bBatterySupportedAfterOuterBreach);
    }
    TestTrue(TEXT("The heavy ram attacks the first gate while the inner gate holds"), bHeavyRamStruck);
    TestTrue(TEXT("The light ram attacks the inner gate after the first breach"), bLightRamStruck);
    if (!TestTrue(TEXT("The Persian rams open both gates"), !SiegeSegmentIntact(World, OuterGateId) &&
        !SiegeSegmentIntact(World, GateId)))
    {
        for (const auto& Ram : World.siege_equipment)
            if (Ram.kind == SiegeEquipmentKind::Ram)
                AddInfo(FString::Printf(TEXT("Ram at %.2f,%.2f on tick %llu. Phase %d, target %u, crew %llu, waypoint %d"),
                    Ram.pose.position.x, Ram.pose.position.y, World.tick, int32(Ram.phase), Ram.siege_segment,
                    Ram.crew_regiment.value, int32(Ram.withdrawal_target.has_value())));
        return false;
    }
    Grid = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);

    struct FInfantryTrack
    {
        UnitId Unit;
        RegimentId Regiment;
        Vec3 Previous;
        bool bCrossedGate = false;
        bool bReachedCourt = false;
        bool bAdvancedInCourt = false;
        bool bInCourt = false;
        Tick FirstMeleeHit = 0;
        bool bSustainedMelee = false;
    };
    struct FRegimentIngress
    {
        int32 CrossedGate = 0;
        int32 ReachedCourt = 0;
        int32 AdvancedInCourt = 0;
        int32 InCourt = 0;
        int32 PeakInCourt = 0;
    };
    TArray<FInfantryTrack> Infantry;
    std::map<RegimentId, FRegimentIngress> Regiments;
    for (const auto& Unit : World.units)
        if (Unit.alive && Unit.regiment && UnitTeam(World, Unit) == 1 && Unit.troop != UnitTroop::Mounted &&
            Unit.platform == BattlePlatform::None && !Unit.archer)
        {
            Infantry.Add({Unit.id, Unit.regiment, Unit.pose.position});
            Regiments.try_emplace(Unit.regiment);
        }

    const auto& Fort = *Scenario.fortress;
    const auto Court = MarchPalaepaphosCourt(Fort);
    if (!TestTrue(TEXT("The authored gate court exists"), Court.has_value()))
        return false;
    const float GatePlane = .5f * (Gate.min_x + Gate.max_x);
    const float CourtyardOutlet = Court->Passage().back().x;
    int32 EngagedInfantry = 0;
    bool bBatterySupportedAfterInnerBreach = false;
    // Both armies field additional echelons, still entering through a two-file gate.
    const int32 AssaultTicks = bFullGarrison ? 3600 : 1600;
    for (int32 TickIndex = 0; TickIndex < AssaultTicks && World.outcome == BattleOutcome::Running; ++TickIndex)
    {
        const auto ObstacleCount = World.scenario.obstacles.size();
        TraceGate();
        if (!TestTrue(TEXT("Simulation advances after the breach"), bool(Step(World, {}, {}, Grid))))
            return false;
        if (World.scenario.obstacles.size() != ObstacleCount)
            Grid = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        for (auto& [Id, Regiment] : Regiments)
            Regiment.InCourt = 0;
        for (auto& Track : Infantry)
        {
            const auto* Unit = FindUnit(World, Track.Unit);
            if (!Unit->alive)
                continue;
            auto& Regiment = Regiments.at(Track.Regiment);
            const auto P = Unit->pose.position;
            const auto Previous = Track.Previous;
            Track.Previous = P;
            if (!Track.bCrossedGate && Previous.x < GatePlane && P.x >= GatePlane)
            {
                const float Fraction = (GatePlane - Previous.x) / (P.x - Previous.x);
                const float Y = std::lerp(Previous.y, P.y, Fraction);
                const float Z = std::lerp(Previous.z, P.z, Fraction);
                if (Y > Gate.min_y && Y < Gate.max_y && FMath::Abs(Z - Fort.center.z) < .25f)
                {
                    Track.bCrossedGate = true;
                    ++Regiment.CrossedGate;
                }
            }
            const bool bWithinCourt = P.x >= CourtyardOutlet - .025f &&
                P.x < Fort.center.x + Fort.half_width - Fort.wall_half_thickness &&
                FMath::Abs(P.y - Fort.center.y) < Fort.half_height - Fort.wall_half_thickness;
            if (!Track.bReachedCourt && Track.bCrossedGate && bWithinCourt &&
                FMath::Abs(P.z - Fort.center.z) < .25f)
            {
                Track.bReachedCourt = true;
                ++Regiment.ReachedCourt;
            }
            // Count proven entrants while they fight in the court or on the
            // walls. Climbing inside the fort does not undo a successful entry.
            Track.bInCourt = bWithinCourt || CanStandOnFortressDeck(World, P);
            if (Track.bReachedCourt && Track.bInCourt)
                ++Regiment.InCourt;
            if (Track.bReachedCourt && !Track.bAdvancedInCourt && Track.bInCourt &&
                (P.x > CourtyardOutlet + 5.f || FMath::Abs(P.y - GateY) > 6.f))
            {
                Track.bAdvancedInCourt = true;
                ++Regiment.AdvancedInCourt;
            }
        }
        for (auto& [Id, Regiment] : Regiments)
            Regiment.PeakInCourt = FMath::Max(Regiment.PeakInCourt, Regiment.InCourt);
        for (const auto& Event : World.events)
        {
            bBatterySupportedAfterInnerBreach |= Event.kind == EventKind::AttackLaunched && Event.projectile &&
                BatteryRegiments.Contains(Event.regiment.value);
            if (Event.kind != EventKind::Hit || Event.projectile || Event.amount <= 0.f)
                continue;
            const auto* Target = FindUnit(World, Event.target);
            if (!Target || UnitTeam(World, *Target) != Fort.defending_team)
                continue;
            auto* Track = Infantry.FindByPredicate([&](const FInfantryTrack& Figure) { return Figure.Unit == Event.source; });
            if (!Track || !Track->bReachedCourt || (bFullGarrison && !Track->bInCourt))
                continue;
            if (!Track->FirstMeleeHit)
            {
                Track->FirstMeleeHit = World.tick;
                ++EngagedInfantry;
            }
            else if (World.tick >= Track->FirstMeleeHit + 20)
                Track->bSustainedMelee = true;
        }
    }
    int32 CrossedGate = 0;
    int32 ReachedCourt = 0;
    int32 AdvancedInCourt = 0;
    int32 FormedCompanies = 0;
    for (const auto& [Id, Regiment] : Regiments)
    {
        CrossedGate += Regiment.CrossedGate;
        ReachedCourt += Regiment.ReachedCourt;
        AdvancedInCourt += Regiment.AdvancedInCourt;
        FormedCompanies += Regiment.PeakInCourt >= 6;
        AddInfo(FString::Printf(TEXT("Persian regiment %u: through gate %d, into courtyard %d, peak together %d, continued inside %d"),
            Id.value, Regiment.CrossedGate, Regiment.ReachedCourt, Regiment.PeakInCourt, Regiment.AdvancedInCourt));
    }
    const int32 RequiredEntrants = bFullGarrison ? 24 : 12;
    TestTrue(FString::Printf(TEXT("At least %d distinct infantry cross the gate and reach the courtyard (%d crossed, %d reached)"),
        RequiredEntrants, CrossedGate, ReachedCourt), CrossedGate >= RequiredEntrants && ReachedCourt >= RequiredEntrants);
    TestTrue(FString::Printf(TEXT("At least two regiments each get six living entrants inside the fort together (%d regiments)"),
        FormedCompanies), FormedCompanies >= 2);
    if (bFullGarrison)
    {
        TestTrue(TEXT("The battery supports the infantry after the second gate opens"), bBatterySupportedAfterInnerBreach);
        const int32 Participating = Algo::CountIf(Infantry, [](const FInfantryTrack& Track)
        {
            return Track.bAdvancedInCourt || Track.bSustainedMelee;
        });
        const int32 SustainedFighters = Algo::CountIf(Infantry, &FInfantryTrack::bSustainedMelee);
        TestTrue(FString::Printf(TEXT("Entrants fan out into the defended courtyard (%d advanced)"), AdvancedInCourt),
            AdvancedInCourt >= 6);
        TestTrue(FString::Printf(TEXT("At least three entrants land spaced melee hits (%d sustained fighters)"),
            SustainedFighters), SustainedFighters >= 3);
        TestTrue(FString::Printf(TEXT("Most entrants advance or repeatedly land melee hits (%d of %d)"),
            Participating, ReachedCourt), Participating > ReachedCourt / 2);
    }
    else
    {
        TestTrue(FString::Printf(TEXT("Most infantry entering the courtyard continue farther in or deploy to the flanks (%d of %d)"),
            AdvancedInCourt, ReachedCourt), AdvancedInCourt > ReachedCourt / 2);
    }
    const int32 RequiredFighters = bFullGarrison ? 8 : 2;
    TestTrue(FString::Printf(TEXT("At least %d infantry who reach the courtyard deal melee damage to defenders (%d infantry)"),
        RequiredFighters, EngagedInfantry), EngagedInfantry >= RequiredFighters);
    const auto Ram = std::ranges::find(World.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    if (!TestTrue(TEXT("The ram has parked and released its crew"),
        Ram != World.siege_equipment.end() && Ram->phase == SiegeEquipmentPhase::Emplaced && !Ram->crew_regiment))
        return false;
    const auto* RamMesh = LoadObject<UStaticMesh>(nullptr,
        TEXT("/BattleScenery/Meshes/AntiqueFortress/FortRam.FortRam"));
    if (!TestNotNull(TEXT("The ram mesh is available for the clearance check"), RamMesh))
        return false;
    const auto MeshBounds = RamMesh->GetBoundingBox();
    const auto P = Ram->pose.position;
    const auto ParkedBounds = MeshBounds.TransformBy(RegimentSiegePresentation::DeviceTransform(
        World, *Ram, FVector::ZeroVector, FVector(100. * P.x, 100. * P.y, 100. * P.z), 0., MeshBounds,
        [](const FVector&) { return 0.; }));
    const auto& OuterGate = Scenario.siege_segments[OuterGateId - 1].bounds;
    TestTrue(FString::Printf(TEXT("The parked mesh clears the outer gate lane (mesh %.2f..%.2f m, gate %.2f..%.2f m)"),
        ParkedBounds.Min.Y * .01, ParkedBounds.Max.Y * .01, OuterGate.min_y, OuterGate.max_y),
        ParkedBounds.Min.Y > 100. * OuterGate.max_y || ParkedBounds.Max.Y < 100. * OuterGate.min_y);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosSkirmishersTest, "RegimentBattle.Eras.PalaepaphosSkirmishers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosSkirmishersTest::RunTest(const FString&)
{
    using namespace battle;
    const auto Items = RegimentGameModules::PlayablePresets(TEXT("ancient"), FString{});
    const auto* Item = Items.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionPalaepaphosId; });
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("Palaepaphos loads from the historical battle menu"),
        Item && RegimentGameModules::LoadPlayable(TEXT("ancient"), FString{}, *Item, Preset, Error)))
        return false;
    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    auto Created = CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The authored formations deploy in the simulation"), bool(Created)))
        return false;
    auto& World = Created.value;

    struct FSkirmisher
    {
        int32 Team;
        const TCHAR* Name;
        RangedWeapon Weapon;
        uint32 Ammunition;
        bool bWallPost;
        RegimentId Regiment{};
        bool bLaunched = false;
    };
    FSkirmisher Skirmishers[] = {
        {0, TEXT("Метатели дротиков"), RangedWeapon::Javelin, 3, false},
        {0, TEXT("Пращники"), RangedWeapon::Sling, 8, false},
        {0, TEXT("Западная стена · пращники"), RangedWeapon::Sling, 8, true},
        {1, TEXT("Метатели дротиков 6"), RangedWeapon::Javelin, 3, false},
        {1, TEXT("Метатели дротиков 10"), RangedWeapon::Javelin, 3, false},
    };
    for (auto& Company : Skirmishers)
    {
        const FString Label = FString::Printf(TEXT("Team %d · %s"), Company.Team, Company.Name);
        const auto Regiment = std::ranges::find_if(World.regiments, [&](const RegimentState& Candidate)
        {
            return Candidate.team == Company.Team && Candidate.wall_detachment == Company.bWallPost &&
                FString(UTF8_TO_TCHAR(Candidate.name.c_str())).Contains(Company.Name);
        });
        if (!TestTrue(Label + TEXT(" has a named formation"), Regiment != World.regiments.end()))
            continue;
        Company.Regiment = Regiment->id;
        if (Company.bWallPost)
            TestTrue(Label + TEXT(" starts on the rampart deck"), Regiment->pose.position.z > 3.f);
        else
            TestTrue(Label + TEXT(" starts in loose order"), Regiment->loose_skirmish);
        const auto Armed = std::ranges::count_if(World.units, [&](const UnitState& Unit)
        {
            return Unit.regiment == Company.Regiment && Unit.alive && Unit.archer &&
                Unit.ranged_weapon == Company.Weapon && Unit.ammunition_remaining == Company.Ammunition;
        });
        TestTrue(Label + TEXT(" has specialist troops with the correct stock"),
            Armed >= (Company.bWallPost ? 2 : 6));
    }
    if (HasAnyErrors())
        return false;

    auto Grid = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    for (int32 TickIndex = 0; TickIndex < 4000 && World.outcome == BattleOutcome::Running; ++TickIndex)
    {
        const auto Frame = Step(World, {}, {}, Grid);
        if (!Frame)
        {
            AddError(TEXT("The siege simulation failed to advance"));
            return false;
        }
        for (const auto& Event : Frame.value.events)
        {
            if (Event.kind == EventKind::SiegeBreached)
                Grid = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
            if (Event.kind != EventKind::AttackLaunched || !Event.projectile)
                continue;
            const auto* Source = FindUnit(World, Event.source);
            const auto* Target = FindUnit(World, Event.target);
            if (!Source || !Target)
                continue;
            for (auto& Company : Skirmishers)
                if (Source->regiment == Company.Regiment && Source->ranged_weapon == Company.Weapon &&
                    Source->ammunition_remaining < Company.Ammunition && UnitTeam(World, *Target) != Company.Team)
                    Company.bLaunched = true;
        }
        if (std::ranges::all_of(Skirmishers, &FSkirmisher::bLaunched))
            break;
    }
    for (const auto& Company : Skirmishers)
        TestTrue(FString::Printf(TEXT("Team %d · %s expends its own ammunition against the enemy"),
            Company.Team, Company.Name), Company.bLaunched);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosLightRamVisualTest,
    "RegimentBattle.Presentation.PalaepaphosLightRam",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosLightRamVisualTest::RunTest(const FString&)
{
    constexpr auto Map = battle::MarchTerrain::Palaepaphos;
    const battle::MarchField Field{200, 122};
    battle::World World;
    World.scenario.fortress = battle::MarchFortressLayout(Field, Map);
    World.scenario.obstacles = battle::MarchTerrainAreas(Map, Field);
    World.siege_equipment.resize(2);
    const FVector Origin(80., 130., 50.);
    const FBox HeavyBounds(FVector(-114., -298., -4.), FVector(114., 216., 282.));
    const auto Ground = [&](const FVector&) { return Origin.Z; };
    for (auto& Ram : World.siege_equipment)
        Ram.kind = battle::SiegeEquipmentKind::Ram;

    const auto Heavy = RegimentSiegePresentation::DeviceTransform(
        World, World.siege_equipment.front(), Origin, Origin, 0., HeavyBounds, Ground);
    const auto Light = RegimentSiegePresentation::DeviceTransform(
        World, World.siege_equipment.back(), Origin, Origin, 0., HeavyBounds, Ground);
    TestTrue(TEXT("The entrance ram keeps the original size"), Heavy.GetScale3D().Equals(FVector::OneVector));
    TestTrue(TEXT("The second ram matches the simulation's smaller footprint and sits on the ground"),
        Light.GetScale3D().Equals(FVector(battle::PalaepaphosLightRamScale)) && Light.GetTranslation().Equals(Origin));

    FBox Bounds(ForceInit);
    for (const auto& Part : RegimentSiegePresentation::LightRamParts)
        Bounds += FBox(FVector(-50.), FVector(50.)).TransformBy(Part.Pose * Light);
    TestTrue(TEXT("The exposed beam and carriage fit through the bend"),
        FMath::IsNearlyEqual(Bounds.Min.Z, Origin.Z) && Bounds.GetSize().X <= 514. * battle::PalaepaphosLightRamScale &&
        Bounds.GetSize().Y <= 228. * battle::PalaepaphosLightRamScale && Bounds.GetSize().Z < 90.);
    return !HasAnyErrors();
}

#endif
