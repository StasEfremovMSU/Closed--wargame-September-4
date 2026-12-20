#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "RegimentBattlePlayback.h"
#include "RegimentGameModules.h"
#include "RegimentMissionAuthoring.h"
#include "RegimentMissionProgress.h"
#include "RegimentMissionScenario.h"

#include "Algo/Count.h"
#include "Misc/Paths.h"

#include <algorithm>

THIRD_PARTY_INCLUDES_START
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/Simulation.h"
#include "battle/Terrain.h"
THIRD_PARTY_INCLUDES_END

namespace
{
constexpr auto Flags = EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext |
    EAutomationTestFlags::EngineFilter;

const FGuid TimeCup(0xEAA66B67, 0xD97D4A56, 0x82CEB349, 0x6E834E6F);
const FGuid GoldenLion(0x18627BCD, 0x68974E3C, 0xA25685F0, 0x263244F1);
const FGuid MageCouncil(0x32F313E6, 0x763B4F84, 0xB9AA7FE7, 0xFD806F59);
const FGuid BloodScorpion(0xB853FB46, 0x360E4562, 0x8B0CD063, 0xD14642CB);

struct FEpisode
{
    FGuid Id;
    FGuid Source;
    const TCHAR* Chapter;
    const TCHAR* Title;
    EMissionGoal Goal;
};

const FEpisode Episodes[] = {
    {MissionFirstEncounterId, {}, TEXT("Забытые обиды"), TEXT("Первая встреча"), EMissionGoal::Eliminate},
    {TimeCup, TimeCup, TEXT("Забытые обиды"), TEXT("Чаша Времени"), EMissionGoal::Breakthrough},
    {GoldenLion, GoldenLion, TEXT("Забытые обиды"), TEXT("Гибель Златоокого Льва"), EMissionGoal::Eliminate},
    {MissionLargeSoLeylId, MissionSoLeylId, TEXT("Забытые обиды"), TEXT("Милосердие Деккера"), EMissionGoal::Crossing},
    {MissionSinenaBridgeId, MissionSinenaBridgeId, TEXT("Падение Элагона"), TEXT("Последний мост"), EMissionGoal::Crossing},
    {MageCouncil, MageCouncil, TEXT("Падение Элагона"), TEXT("Совет магов"), EMissionGoal::Breakthrough},
    {BloodScorpion, BloodScorpion, TEXT("Падение Элагона"), TEXT("Кровавый Скорпион"), EMissionGoal::Breakthrough},
};

bool LoadWorld(FAutomationTestBase& Test, FGuid Id, FMissionPreset& Preset, battle::World& World)
{
    if (!Test.TestTrue(TEXT("Episode loads by its permanent identity"), RegimentMissionPresets::LoadBuiltIn(Id, Preset)))
        return false;
    FText Error;
    if (!RegimentMissionPresets::Validate(Preset, Error))
    {
        Test.AddError(Preset.Name + TEXT(" — ") + Error.ToString());
        return false;
    }
    const auto Opening = MakeMissionOpening(Preset);
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
    if (!Created)
    {
        Test.AddError(Preset.Name + TEXT(" failed world creation."));
        for (const auto& Diagnostic : Created.diagnostics)
            Test.AddError(UTF8_TO_TCHAR(Diagnostic.message.c_str()));
        return false;
    }
    World = std::move(Created.value);
    return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMergonCatalogTest, "RegimentBattle.Mergon.Catalog", Flags)

bool FRegimentMergonCatalogTest::RunTest(const FString&)
{
    const FString Directory = FPaths::ProjectSavedDir() / TEXT("MergonChapterCatalogTest");
    const auto Game = RegimentGameModules::PlayablePresets(MagicalMedievalEraId, Directory);
    const auto Editor = RegimentGameModules::Catalog().FilterByPredicate([](const auto& Item)
    {
        return Item.EraId == MagicalMedievalEraId;
    });
    for (const auto* Menu : {&Game, &Editor})
    {
        TestTrue(TEXT("Both menus contain the chapters and at least two subsequent chronicles"),
            Menu->Num() >= UE_ARRAY_COUNT(Episodes) + 2);
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Episodes); ++Index)
        {
            const auto& Episode = Episodes[Index];
            const FString Title(Episode.Title);
            TestEqual(Title + TEXT(" has one menu entry"),
                int32(Algo::CountIf(*Menu, [&](const auto& Item) { return Item.Id == Episode.Id; })), 1);
            if (Menu->IsValidIndex(Index))
            {
                const auto& Item = (*Menu)[Index];
                TestTrue(Title + TEXT(" appears in sequence with chapter and episode titles"),
                    Item.Id == Episode.Id && Item.Name.Contains(Title) && Item.Name.Contains(Episode.Chapter));
            }
        }
        for (const auto Id : {MissionDaykanId, MissionLargeThirdOutpostId})
            TestEqual(TEXT("Later chronicles still have one entry"),
                int32(Algo::CountIf(*Menu, [&](const auto& Item) { return Item.Id == Id; })), 1);
    }

    FMissionPreset Starter;
    TestTrue(TEXT("First Encounter is the magical module starter"),
        RegimentGameModules::OpenPlayable(MagicalMedievalEraId, Starter) && Starter.Id == MissionFirstEncounterId);
    for (const auto& Episode : Episodes)
    {
        const auto* Item = Game.FindByPredicate([&](const auto& Entry) { return Entry.Id == Episode.Id; });
        if (!Item)
            continue;
        FMissionPreset Preset;
        FText Error;
        if (!RegimentGameModules::LoadPlayable(MagicalMedievalEraId, Directory, *Item, Preset, Error))
        {
            AddError(Item->Name + TEXT(" — ") + Error.ToString());
            continue;
        }
        TestTrue(Item->Name + TEXT(" preserves its source identity and opens as a read-only authored battle"),
            Preset.Id == Episode.Id && Preset.HistoricalIdentity == Episode.Source &&
            Preset.IsReadOnly() && Preset.bDirectDeployment && Preset.PaintedTerrain.IsEmpty());
        TestTrue(Item->Name + TEXT(" presents an actionable briefing for its own goal"),
            Preset.Objective.Goal == Episode.Goal && !Preset.Briefing.IsEmpty());
    }
    FMissionPreset Editable;
    TestTrue(TEXT("Legacy So-Leyl still opens by the original source ID"),
        RegimentMissionPresets::LoadBuiltIn(MissionSoLeylId, Editable) &&
        Editable.HistoricalIdentity == MissionSoLeylId);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMergonWorldTest, "RegimentBattle.Mergon.AuthoredWorlds", Flags)

bool FRegimentMergonWorldTest::RunTest(const FString&)
{
    for (const auto& Episode : Episodes)
    {
        FMissionPreset Preset;
        battle::World World;
        if (!LoadWorld(*this, Episode.Id, Preset, World))
            continue;
        FRegimentMissionProgress Progress(Preset, World);
        for (int32 Team = 0; Team < 2; ++Team)
        {
            TestTrue(Preset.Name + TEXT(" fields a playable force on each side"),
                std::ranges::any_of(World.regiments, [Team](const auto& Regiment)
                {
                    return Regiment.team == Team && !Regiment.units.empty();
                }));
        }
        if (Episode.Id == MissionSinenaBridgeId)
            continue; // An existing bridge and garrison start are covered by RegimentBattle.Mission.SinenaBridge.
        const auto Opening = MakeMissionOpening(Preset);
        TArray<const battle::RegimentState*> Deployed;
        for (const auto& Company : Opening)
        {
            const auto* Regiment = battle::FindRegiment(World, Company.id);
            const FString Label = FString::Printf(TEXT("%s company %llu"), *Preset.Name, Company.id.value);
            if (!TestNotNull(Label + TEXT(" has a tactical formation"), Regiment))
                continue;
            const auto Authored = std::ranges::find(World.scenario.regiments, Company.id, &battle::RegimentSpec::id);
            const auto Shift = Regiment->pose.position - Company.pose.position;
            if (!TestTrue(Label + TEXT(" retains its authored start"),
                    Authored != World.scenario.regiments.end() && battle::Dot(Shift, Shift) < 1.f))
                continue;
            if (Regiment->units.empty())
                continue;
            const auto Footprint = battle::Footprint(*Regiment);
            TestTrue(Label + TEXT(" starts clear of terrain"), battle::FormationTerrainFits(World, Regiment->pose, Footprint));
            TestFalse(Label + TEXT(" does not overlap another company"), Deployed.ContainsByPredicate([&](const auto* Other)
            {
                return battle::RectanglesOverlap(Regiment->pose, Footprint, Other->pose, battle::Footprint(*Other));
            }));
            Deployed.Add(Regiment);
        }
        if (Episode.Id == GoldenLion)
        {
            const auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
            const battle::FormationFootprint Column{2.4f, 2.4f};
            const auto Cross = [&](float X0, float Y0, float X1, float Y1)
            {
                return Navigation.CanTraverse({{X0, Y0, 0.f}, 0.f}, {{X1, Y1, 0.f}, 0.f}, Column);
            };
            const battle::Vec3 Route[] = {{9.f, 0.f, 0.f}, {33.f, 0.f, 0.f}, {33.f, 5.25f, 0.f},
                {45.5f, 5.25f, 0.f}, {45.5f, 22.f, 0.f}, {42.5f, 22.f, 0.f},
                {42.5f, 30.5f, 0.f}, {32.f, 30.5f, 0.f}};
            for (int32 Index = 1; Index < UE_ARRAY_COUNT(Route); ++Index)
            {
                const auto From = Route[Index - 1];
                const auto To = Route[Index];
                TestTrue(FString::Printf(TEXT("A narrow column travels segment %d from the west bridge to the lower gate"),
                    Index), Cross(From.x, From.y, To.x, To.y));
            }
            TestFalse(TEXT("Units cannot cross the gorge north of the bridge"), Cross(9, -10, 23, -10));
            TestFalse(TEXT("Units cannot cross the gorge south of the bridge"), Cross(9, 9, 22, 9));
            TestFalse(TEXT("The incoming river blocks crossing beside the north field edge"), Cross(10, -48, 23, -48));
            TestFalse(TEXT("The outgoing river blocks crossing east of the outer moat"), Cross(68, 16, 68, 30));
            TestFalse(TEXT("The river remains impassable beside the east field edge"), Cross(77, 19, 77, 34));
            TestTrue(TEXT("A column crosses the river on the rising stair deck"), Cross(45.5, 18, 45.5, 23));
            const battle::Vec3 StairFoot{45.5f, 23.f, 0.f}, StairHead{45.5f, 18.f, 0.f};
            TestEqual(TEXT("Infantry keeps normal speed along the rising stairs"),
                battle::TerrainSpeedMultiplier(StairFoot, StairHead, World.scenario.obstacles,
                    battle::UnitTroop::Infantry, 3.f), 1.f);
            TestEqual(TEXT("Cavalry keeps normal speed along the rising stairs"),
                battle::TerrainSpeedMultiplier(StairFoot, StairHead, World.scenario.obstacles,
                    battle::UnitTroop::Mounted, 4.f), 1.f);
            TestFalse(TEXT("The rising stairs retain their original charge eligibility"),
                battle::TerrainForbidsCharge(StairFoot, StairHead, World.scenario.obstacles));
            TestTrue(TEXT("The west wooden bridge still forbids charges"),
                battle::TerrainForbidsCharge({8.f, 0.f, 0.f}, {17.f, 0.f, 0.f}, World.scenario.obstacles));
            TestFalse(TEXT("The river gorge does not block a shot between its two banks"),
                battle::EvaluateTerrainShot({9.f, -10.f, 1.f}, {23.f, -10.f, 1.f}, World.scenario.obstacles).blocked);
            TestTrue(TEXT("The lower gate remains independently accessible without the west bridge"), Cross(9, 30.5f, 42, 30.5f));
            TestFalse(TEXT("The eastern moat stops a column clear of the masonry"), Cross(63, 21.f, 54, 21.f));
            TestFalse(TEXT("The north masonry from west square to first round tower is impermeable"), Cross(32, -9, 32, 0));
            TestFalse(TEXT("The north masonry between round towers is impermeable"), Cross(45.5f, -9, 45.5f, 1));
            TestFalse(TEXT("The eastern wall blocks access from the field to the upper east court"), Cross(56, 5, 46, 5));
            TestFalse(TEXT("The eastern wall blocks access from the field to the lower east court"), Cross(56, 22, 46, 22));
            TestFalse(TEXT("The lower western wall blocks access between the southern towers"), Cross(33, 19.5f, 44, 19.5f));
            TestFalse(TEXT("The southern wall joins the small and composite towers"), Cross(43, 41, 43, 32));
            TestEqual(TEXT("Both armies retain ten deployed companies"), Deployed.Num(), 20);
            for (int32 Team = 0; Team < 2; ++Team)
            {
                TestEqual(TEXT("All ten companies on this side deploy west of the bridge"),
                    int32(Algo::CountIf(Deployed, [Team](const auto* Regiment)
                    {
                        return Regiment->team == Team && Regiment->pose.position.x < 12.f;
                    })), 10);
                const auto* Regiment = battle::FindRegiment(World,
                    {uint64(MissionRosterIndex(Team, 2) + 1)});
                if (TestNotNull(TEXT("Both flanks retain a deployed line company"), Regiment))
                {
                    const battle::Vec3 Contact{Team == 0 ? -24.f : -17.f, 13.f, 0.f};
                    const auto Path = battle::FindGroundMarchRoute(Navigation, World, *Regiment, Contact, std::nullopt);
                    TestTrue(TEXT("Both lines can close to fighting distance in front of the fortress"),
                        Path.status == battle::Status::Ok && !Path.waypoints.empty() &&
                        battle::Dot(Path.waypoints.back().position - Contact, Path.waypoints.back().position - Contact) < 1.f);
                }
                const auto* Individual = battle::FindUnit(World, MissionIndividualId(Team, 0));
                if (TestNotNull(TEXT("The Lion and the Legion mage remain in the opening"), Individual))
                {
                    const auto& Entry = Preset.Individuals[Team][0];
                    const auto Footprint = MissionIndividualFootprint(Entry.Kind);
                    TestTrue(TEXT("The independent figures start clear of masonry and the troops"), Individual->alive &&
                        battle::FormationTerrainFits(World, Individual->pose, Footprint) &&
                        !Deployed.ContainsByPredicate([&](const auto* Other)
                        {
                            return battle::RectanglesOverlap(Individual->pose, Footprint, Other->pose, battle::Footprint(*Other));
                        }));
                }
            }
        }
        if (Episode.Goal != EMissionGoal::Breakthrough || !World.scenario.objective)
            continue;
        const auto& Objective = *World.scenario.objective;
        const auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        int32 Routed = 0;
        Progress.Update(World);
        TestTrue(Preset.Name + TEXT(" does not begin in victory"), World.outcome == battle::BattleOutcome::Running);
        for (auto& Regiment : World.regiments)
        {
            const int32 Slot = MissionAuthoredRegimentSlot(Regiment.id);
            if (Slot == INDEX_NONE || !IsMissionBreakthroughInfantry(Slot, Preset.Roster[Slot],
                    Preset.Objective.Breakthrough->Group))
                continue;
            const auto Path = battle::FindGroundMarchRoute(Navigation, World, Regiment, Objective.center, std::nullopt);
            Routed += Path.status == battle::Status::Ok && !Path.waypoints.empty();
        }
        TestTrue(Preset.Name + TEXT(" has sufficient eligible infantry routes to the goal"),
            Routed >= Preset.Objective.RequiredRegiments);
        // Deliver eligible companies with enough living fighters, exercising the real objective scorer.
        for (auto& Regiment : World.regiments)
        {
            const int32 Slot = MissionAuthoredRegimentSlot(Regiment.id);
            if (Slot == INDEX_NONE || !IsMissionBreakthroughInfantry(Slot, Preset.Roster[Slot],
                    Preset.Objective.Breakthrough->Group))
                continue;
            Regiment.pose.position = Objective.center;
            for (const auto Member : Regiment.units)
                battle::FindUnit(World, Member)->pose.position = Objective.center;
        }
        ++World.tick;
        Progress.Update(World);
        TestTrue(Preset.Name + TEXT(" awards victory to the infantry that reaches the actual objective"),
            World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGoldenLionGateTraversalTest, "RegimentBattle.Mergon.GateTraversal", Flags)

bool FRegimentGoldenLionGateTraversalTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    battle::World World;
    if (!LoadWorld(*this, GoldenLion, Preset, World))
        return false;

    const auto HeroId = MissionIndividualId(0, 0);
    const auto* Hero = battle::FindUnit(World, HeroId);
    if (!TestNotNull(TEXT("The battle fields the playable Lion"), Hero) ||
        !TestTrue(TEXT("The player can take control of the Lion"), battle::ApplyControlCommand(World,
            {.kind = battle::CommandKind::AcquireControl, .unit = HeroId}) == battle::Status::Ok))
        return false;

    const auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    constexpr float StepSeconds = float(FRegimentBattlePlayback::StepSeconds);
    // The road movement bonus adds five centimetres per walking step.
    constexpr float WaypointTolerance = .075f;
    const auto WalkTo = [&](battle::Vec3 Destination)
    {
        battle::Command Move;
        Move.kind = battle::CommandKind::MoveControlledUnit;
        Move.unit = HeroId;
        // Use the time step and movement command from battle input, without advancing enemy AI.
        for (int32 Step = 0; Step < 1000; ++Step)
        {
            const auto From = Hero->pose.position;
            const auto Delta = Destination - From;
            const float Distance = battle::Length(Delta);
            if (Distance < WaypointTolerance)
                return true;
            const float Speed = FMath::Min(2.f, Distance / StepSeconds);
            Move.velocity = Delta * (Speed / Distance);
            if (battle::ApplyControlCommand(World, Move) != battle::Status::Ok)
                return false;
            battle::AdvanceControlled(World, StepSeconds, nullptr, &Navigation);
            if (battle::Length(Hero->pose.position - From) < .001f)
                return false;
        }
        return false;
    };
    if (!TestTrue(TEXT("The Lion can leave his authored start and cross the western bridge and gate"),
            WalkTo({9.f, 0.f, 0.f}) && WalkTo({33.f, 0.f, 0.f})))
        return false;
    if (!TestTrue(TEXT("The Lion can enter the upper courtyard through the western staircase and inner arch"),
            WalkTo({33.f, 5.25f, 0.f}) && WalkTo({45.5f, 5.25f, 0.f})))
        return false;
    if (!TestTrue(TEXT("The Lion can cross the river on the southern stairs and leave by the lower gate"),
            WalkTo({45.5f, 22.f, 0.f}) && WalkTo({42.5f, 22.f, 0.f}) &&
            WalkTo({42.5f, 30.5f, 0.f}) && WalkTo({32.f, 30.5f, 0.f})))
        return false;
    TestTrue(TEXT("The Lion can enter again through the lower gate"), WalkTo({42.5f, 30.5f, 0.f}));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMergonAmbushTest, "RegimentBattle.Mergon.Ambush", Flags)

bool FRegimentMergonAmbushTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    battle::World World;
    if (!LoadWorld(*this, MissionFirstEncounterId, Preset, World))
        return false;
    constexpr battle::Tick Rate = FRegimentBattlePlayback::StepsPerSecond;
    FRegimentMissionProgress Progress(Preset, World);
    auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    TArray<battle::RegimentId> Hidden;
    const FString OpeningStatus = Progress.Status(World).ToString();
    TestFalse(TEXT("The defender HUD receives no warning of hidden units at the start"),
        OpeningStatus.Contains(TEXT("Подкрепление прибудет")));
    for (const auto& Regiment : World.regiments)
        if (Regiment.team == 1 && Progress.HidesRegiment(Regiment.id))
        {
            Hidden.Add(Regiment.id);
            TestTrue(TEXT("A hidden regiment has no targetable soldiers"), Regiment.units.empty());
        }
    TestTrue(TEXT("At least two separate flanking companies are hidden"), Hidden.Num() >= 2);
    if (Hidden.IsEmpty())
        return false;
    FText AuthoringError;
    if (const auto Preview = BuildMissionAuthoringPreview(Preset, AuthoringError))
        for (const auto Id : Hidden)
            TestFalse(TEXT("The briefing map does not reveal the ambush positions"),
                Preview->Spawns.ContainsByPredicate([Id](const auto& Spawn)
                {
                    return Spawn.Slot == MissionAuthoredRegimentSlot(Id);
                }));
    else
        AddError(AuthoringError.ToString());
    if (!TestTrue(TEXT("The marching column can take its opening simulation step"), bool(battle::Step(World, {}, {}, Navigation))))
        return false;
    Progress.Update(World);
    TestTrue(TEXT("The opening manoeuvre remains playable"), World.outcome == battle::BattleOutcome::Running);
    for (const auto Id : Hidden)
    {
        const int32 Slot = MissionAuthoredRegimentSlot(Id);
        const auto Arrival = battle::Tick(Preset.Roster[Slot].ArrivalSeconds) * Rate;
        if (!TestTrue(TEXT("A concealed company has a positive release time"), Arrival > 1))
            continue;
        World.tick = Arrival - 1;
        Progress.Update(World);
        TestTrue(TEXT("A flanking company stays hidden until its scheduled release"), Progress.HidesRegiment(Id));
        World.tick = Arrival;
        Progress.Update(World);
        TestTrue(TEXT("The flanking company becomes actionable once released"),
            !Progress.HidesRegiment(Id) && !battle::FindRegiment(World, Id)->units.empty());
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMergonFordWavesTest, "RegimentBattle.Mergon.FordWaves", Flags)

bool FRegimentMergonFordWavesTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    battle::World World;
    if (!LoadWorld(*this, MissionLargeSoLeylId, Preset, World))
        return false;
    TMap<int32, TArray<battle::RegimentId>> Waves;
    for (const auto& Regiment : World.regiments)
    {
        const int32 Slot = MissionAuthoredRegimentSlot(Regiment.id);
        if (Regiment.team == 1 && Slot != INDEX_NONE)
            Waves.FindOrAdd(Preset.Roster[Slot].ArrivalSeconds).Add(Regiment.id);
    }
    TestTrue(TEXT("The undead attack with an opening line and at least two separate later waves"),
        Waves.Contains(0) && Waves.Num() >= 3);
    if (!Waves.Contains(0) || Waves.Num() < 3)
        return false;

    FRegimentMissionProgress Progress(Preset, World);
    const auto Eliminate = [&](const TArray<battle::RegimentId>& Ids)
    {
        for (const auto Id : Ids)
        {
            auto* Regiment = battle::FindRegiment(World, Id);
            for (const auto UnitId : Regiment->units)
            {
                auto* Unit = battle::FindUnit(World, UnitId);
                Unit->alive = false;
                Unit->control = battle::ControlMode::Dead;
            }
            Regiment->units.clear();
        }
    };
    Eliminate(Waves[0]);
    ++World.tick;
    World.outcome = battle::BattleOutcome::Victory;
    World.winner_team = 0; // BattleCore sees only the deployed force.
    Progress.Update(World);
    TestTrue(TEXT("Killing the first undead wave does not award the defenders victory"),
        World.outcome == battle::BattleOutcome::Running);

    TArray<int32> Arrivals;
    Waves.GetKeys(Arrivals);
    Arrivals.Sort();
    for (const int32 Delay : Arrivals)
    {
        if (!Delay)
            continue;
        World.tick = battle::Tick(Delay) * FRegimentBattlePlayback::StepsPerSecond - 1;
        Progress.Update(World);
        for (const auto Id : Waves[Delay])
            TestTrue(TEXT("Each later wave remains concealed until its own arrival"), Progress.HidesRegiment(Id));
        ++World.tick;
        Progress.Update(World);
        for (const auto Id : Waves[Delay])
            TestTrue(TEXT("Each later wave enters with living troops"),
                !Progress.HidesRegiment(Id) && !battle::FindRegiment(World, Id)->units.empty());

        Eliminate(Waves[Delay]);
        ++World.tick;
        World.outcome = battle::BattleOutcome::Victory;
        World.winner_team = 0;
        Progress.Update(World);
        for (const auto Id : Waves[Delay])
            TestTrue(TEXT("A released company is never spawned a second time"),
                battle::FindRegiment(World, Id)->units.empty());
        TestTrue(TEXT("Only eliminating the final wave ends the defence"),
            World.outcome == (Delay == Arrivals.Last() ? battle::BattleOutcome::Victory : battle::BattleOutcome::Running));
    }
    TestEqual(TEXT("The defenders win with no viable company left to cross"), World.winner_team, 0);
    return !HasAnyErrors();
}

#endif
