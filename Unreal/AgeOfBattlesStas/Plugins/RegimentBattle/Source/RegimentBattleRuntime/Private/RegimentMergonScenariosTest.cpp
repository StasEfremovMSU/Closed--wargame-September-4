#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "RegimentBattlePlayback.h"
#include "RegimentGameModules.h"
#include "RegimentMissionAuthoring.h"
#include "RegimentMissionProgress.h"
#include "RegimentMissionScenario.h"

#include "Algo/Count.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

#include <algorithm>

THIRD_PARTY_INCLUDES_START
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/Simulation.h"
#include "battle/Terrain.h"
#include "battle/command/Services.h"
THIRD_PARTY_INCLUDES_END

namespace
{
constexpr auto Flags = EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext |
    EAutomationTestFlags::EngineFilter;

const FGuid TimeCup(0xEAA66B67, 0xD97D4A56, 0x82CEB349, 0x6E834E6F);
const FGuid GoldenLion(0x18627BCD, 0x68974E3C, 0xA25685F0, 0x263244F1);
const FGuid MageCouncil(0x32F313E6, 0x763B4F84, 0xB9AA7FE7, 0xFD806F59);
const FGuid BloodScorpion(0xB853FB46, 0x360E4562, 0x8B0CD063, 0xD14642CB);

constexpr battle::Vec3 GoldenLionFortressPoint(float X, float Y)
{
    return {18.95f + (X - 18.95f) * 1.10f, Y * 1.10f, 0.f};
}

constexpr battle::Vec3 GoldenLionGateRoute[] = {{9.f, 0.f, 0.f}, GoldenLionFortressPoint(33.f, 0.f),
    GoldenLionFortressPoint(33.f, 5.25f), GoldenLionFortressPoint(45.5f, 5.25f),
    GoldenLionFortressPoint(45.5f, 22.f), GoldenLionFortressPoint(42.5f, 22.f),
    GoldenLionFortressPoint(42.5f, 30.5f), GoldenLionFortressPoint(32.f, 30.5f)};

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

bool IsOrdinaryRegiment(const FMissionRosterEntry& Entry)
{
    return Entry.bEnabled && Entry.Platform == battle::BattlePlatform::None &&
        !Entry.IsSoloFigure() && !Entry.IsTrollCompany();
}

bool IsUnderGroupCommand(const battle::World& World, battle::RegimentId Id)
{
    using namespace battle::command;
    if (!World.command_state)
        return false;
    const auto& Hierarchy = World.command_state->hierarchy;
    const auto Leaf = std::ranges::find(Hierarchy.nodes, Id, &CommandNode::regiment);
    if (Leaf == Hierarchy.nodes.end() || Leaf->level != Level::Regiment)
        return false;
    const auto* Group = FindNode(Hierarchy, Leaf->parent);
    if (!Group || Group->level != Level::Group || Group->team != Leaf->team ||
        std::ranges::find(Group->children, Leaf->id) == Group->children.end())
        return false;
    const auto Officer = std::ranges::find(World.officers, Group->commander, &battle::OfficerSpec::id);
    return Officer != World.officers.end() && battle::CanCommandRegiment(World, Officer->unit, Id);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMergonCatalogTest, "RegimentBattle.Mergon.Catalog", Flags)

bool FRegimentMergonCatalogTest::RunTest(const FString&)
{
    auto& Internationalization = FInternationalization::Get();
    const FString OriginalLanguage = Internationalization.GetCurrentLanguage()->GetName();
    ON_SCOPE_EXIT { Internationalization.SetCurrentLanguage(OriginalLanguage); };
    if (!TestTrue(TEXT("Russian is available"), Internationalization.SetCurrentLanguage(TEXT("ru"))))
        return false;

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

    const auto Common = RegimentMissionPresets::BuiltIns();
    for (const auto* Menu : {&Common, &Game, &Editor})
    {
        const auto LastChapter = Menu->IndexOfByPredicate([](const auto& Item) { return Item.Id == BloodScorpion; });
        TestEqual(TEXT("Stonewatch has one common, playable, and editor entry"),
            int32(Algo::CountIf(*Menu, [](const auto& Item) { return Item.Id == MissionDaykanId; })), 1);
        if (TestTrue(TEXT("The test siege is listed immediately after Mergon"),
                LastChapter != INDEX_NONE && Menu->IsValidIndex(LastChapter + 1)))
        {
            const auto& Item = (*Menu)[LastChapter + 1];
            TestTrue(TEXT("The next entry displays the Stonewatch test siege title"),
                Item.Id == MissionDaykanId && Item.Name == TEXT("Тестовая осада · Штурм Каменного Рубежа"));
        }
    }
    if (const auto* Item = Game.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionDaykanId; }))
    {
        FMissionPreset Daykan;
        FText Error;
        TestTrue(TEXT("The visible siege opens the original Stonewatch scenario"),
            RegimentGameModules::LoadPlayable(MagicalMedievalEraId, Directory, *Item, Daykan, Error) &&
            Daykan.Id == MissionDaykanId && Daykan.HistoricalIdentity == MissionDaykanId && Daykan.IsReadOnly() &&
            Daykan.Terrain == battle::MarchTerrain::EasternDaykan && Daykan.Name == Item->Name);
    }

    if (TestTrue(TEXT("English is available"), Internationalization.SetCurrentLanguage(TEXT("en"))))
    {
        const auto EnglishCatalog = RegimentGameModules::PlayablePresets(MagicalMedievalEraId, Directory);
        const auto* Siege = EnglishCatalog.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionDaykanId; });
        if (TestNotNull(TEXT("Stonewatch is listed in the English catalog"), Siege))
        {
            const FString Title(TEXT("Test siege · Assault on Stonewatch"));
            TestEqual(TEXT("Stonewatch uses the English catalog title"), Siege->Name, Title);
            FMissionPreset Preset;
            FText Error;
            if (TestTrue(TEXT("The English catalog entry loads the siege"),
                RegimentGameModules::LoadPlayable(MagicalMedievalEraId, Directory, *Siege, Preset, Error)))
                TestEqual(TEXT("The loaded siege has the same English title"), Preset.Name, Title);
        }
    }
    Internationalization.SetCurrentLanguage(TEXT("ru"));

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
            if (!TestTrue(FString::Printf(TEXT("%s retains its authored start (%.1f, %.1f), deployed at (%.1f, %.1f)"),
                    *Label, Company.pose.position.x, Company.pose.position.y, Regiment->pose.position.x,
                    Regiment->pose.position.y), Authored != World.scenario.regiments.end() && battle::Dot(Shift, Shift) < 1.f))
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
            const auto Cross = [&](battle::Vec3 From, battle::Vec3 To)
            {
                return Navigation.CanTraverse({From, 0.f}, {To, 0.f}, Column);
            };
            const auto CrossFortress = [&](float X0, float Y0, float X1, float Y1)
            {
                return Cross(GoldenLionFortressPoint(X0, Y0), GoldenLionFortressPoint(X1, Y1));
            };
            for (int32 Index = 1; Index < UE_ARRAY_COUNT(GoldenLionGateRoute); ++Index)
            {
                TestTrue(FString::Printf(TEXT("A narrow column travels segment %d from the west bridge to the lower gate"),
                    Index), Cross(GoldenLionGateRoute[Index - 1], GoldenLionGateRoute[Index]));
            }
            TestFalse(TEXT("Units cannot cross the gorge north of the bridge"), CrossFortress(9, -10, 23, -10));
            TestFalse(TEXT("Units cannot cross the gorge south of the bridge"), CrossFortress(9, 9, 22, 9));
            TestFalse(TEXT("The incoming river blocks crossing beside the north field edge"),
                Cross({10, -48, 0}, {23, -48, 0}));
            TestFalse(TEXT("The outgoing river blocks crossing east of the outer moat"),
                Cross({68, 16, 0}, {68, 30, 0}));
            TestFalse(TEXT("The river remains impassable beside the east field edge"),
                Cross({77, 19, 0}, {77, 34, 0}));
            const auto StairFoot = GoldenLionFortressPoint(45.5f, 23.f), StairHead = GoldenLionFortressPoint(45.5f, 18.f);
            TestTrue(TEXT("A column crosses the river on the rising stair deck"), Cross(StairHead, StairFoot));
            TestEqual(TEXT("Infantry keeps normal speed along the rising stairs"),
                battle::TerrainSpeedMultiplier(StairFoot, StairHead, World.scenario.obstacles,
                    battle::UnitTroop::Infantry, 3.f), 1.f);
            TestEqual(TEXT("Cavalry keeps normal speed along the rising stairs"),
                battle::TerrainSpeedMultiplier(StairFoot, StairHead, World.scenario.obstacles,
                    battle::UnitTroop::Mounted, 4.f), 1.f);
            TestFalse(TEXT("The rising stairs retain their original charge eligibility"),
                battle::TerrainForbidsCharge(StairFoot, StairHead, World.scenario.obstacles));
            TestTrue(TEXT("The west wooden bridge still forbids charges"),
                battle::TerrainForbidsCharge(GoldenLionFortressPoint(8.f, 0.f), GoldenLionFortressPoint(17.f, 0.f),
                    World.scenario.obstacles));
            TestFalse(TEXT("The river gorge does not block a shot between its two banks"),
                battle::EvaluateTerrainShot({9.f, -10.f, 1.f}, {23.f, -10.f, 1.f}, World.scenario.obstacles).blocked);
            TestTrue(TEXT("The lower gate remains independently accessible without the west bridge"),
                CrossFortress(9, 30.5f, 42, 30.5f));
            TestFalse(TEXT("The eastern moat stops a column clear of the masonry"), CrossFortress(63, 21.f, 54, 21.f));
            TestFalse(TEXT("The north masonry from west square to first round tower is impermeable"),
                CrossFortress(32, -9, 32, 0));
            TestFalse(TEXT("The north masonry between round towers is impermeable"), CrossFortress(45.5f, -9, 45.5f, 1));
            TestFalse(TEXT("The eastern wall blocks access from the field to the upper east court"),
                CrossFortress(56, 5, 46, 5));
            TestFalse(TEXT("The eastern wall blocks access from the field to the lower east court"),
                CrossFortress(56, 22, 46, 22));
            TestFalse(TEXT("The lower western wall blocks access between the southern towers"),
                CrossFortress(33, 19.5f, 44, 19.5f));
            TestFalse(TEXT("The southern wall joins the small and composite towers"), CrossFortress(43, 41, 43, 32));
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
            if (Path.status != battle::Status::Ok)
            {
                const auto Footprint = battle::Footprint(Regiment);
                const auto Ground = Navigation.FindPath({Regiment.pose, Objective.center, Footprint});
                AddInfo(FString::Printf(TEXT("%s company %llu route to %.1f,%.1f: formations %d, terrain %d (start %.1f,%.1f, footprint %.1fx%.1f)"),
                    *Preset.Name, Regiment.id.value, Objective.center.x, Objective.center.y, int32(Path.status), int32(Ground.status),
                    Regiment.pose.position.x, Regiment.pose.position.y, Footprint.width_m, Footprint.depth_m));
                for (const auto& Other : World.regiments)
                    if (Other.id != Regiment.id && !Other.units.empty() && battle::RectanglesOverlap(
                            {Objective.center, Regiment.pose.yaw}, Footprint, Other.pose, battle::Footprint(Other)))
                        AddInfo(FString::Printf(TEXT("Destination overlaps company %llu at %.1f,%.1f"),
                            Other.id.value, Other.pose.position.x, Other.pose.position.y));
            }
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
            WalkTo(GoldenLionGateRoute[0]) && WalkTo(GoldenLionGateRoute[1])))
        return false;
    if (!TestTrue(TEXT("The Lion can enter the upper courtyard through the western staircase and inner arch"),
            WalkTo(GoldenLionGateRoute[2]) && WalkTo(GoldenLionGateRoute[3])))
        return false;
    if (!TestTrue(TEXT("The Lion can cross the river on the southern stairs and leave by the lower gate"),
            WalkTo(GoldenLionGateRoute[4]) && WalkTo(GoldenLionGateRoute[5]) &&
            WalkTo(GoldenLionGateRoute[6]) && WalkTo(GoldenLionGateRoute[7])))
        return false;
    TestTrue(TEXT("The Lion can enter again through the lower gate"), WalkTo(GoldenLionGateRoute[6]));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMergonArmyScaleTest, "RegimentBattle.Mergon.ArmyScale", Flags)

bool FRegimentMergonArmyScaleTest::RunTest(const FString&)
{
    using battle::command::CommandNode;
    using battle::command::Level;
    constexpr int32 MinFighters = 16;
    for (const auto Mission : {MissionFirstEncounterId, TimeCup, MissionLargeSoLeylId, MageCouncil, BloodScorpion})
    {
        FMissionPreset Preset;
        battle::World World;
        if (!LoadWorld(*this, Mission, Preset, World))
            continue;
        TestTrue(Preset.Name + TEXT(" begins directly on the authored battlefield"), Preset.bDirectDeployment);
        TestEqual(Preset.Name + TEXT(" uses two complete roster blocks"), MissionRosterExtent(Preset.Roster), 24);
        if (!TestTrue(Preset.Name + TEXT(" has an army hierarchy"), World.command_state.has_value()))
            continue;
        const auto& Nodes = World.command_state->hierarchy.nodes;
        battle::RegimentId PlayerRecipient;
        battle::UnitId Issuer;
        for (int32 Team = 0; Team < 2; ++Team)
        {
            const FString Label = FString::Printf(TEXT("%s side %d"), *Preset.Name, Team);
            TSet<int32> Roles;
            TSet<uint64> Groups;
            int32 Companies = 0;
            int32 ExtendedCompanies = 0;
            for (const auto& Regiment : World.regiments)
            {
                const int32 Slot = MissionAuthoredRegimentSlot(Regiment.id);
                if (Regiment.team != Team || Slot == INDEX_NONE || !IsOrdinaryRegiment(Preset.Roster[Slot]))
                    continue;
                const auto& Entry = Preset.Roster[Slot];
                const FString Company = FString::Printf(TEXT("%s company %llu"), *Label, Regiment.id.value);
                TestEqual(Company + TEXT(" has a distinct authored ID"), Regiment.id.value, uint64(Slot + 1));
                const auto Fighters = std::ranges::count_if(Regiment.units, [&](const auto Member)
                {
                    const auto* Unit = battle::FindUnit(World, Member);
                    return Unit && Unit->alive && Unit->regiment == Regiment.id &&
                        battle::EffectiveMonsterKind(*Unit) == battle::MonsterKind::None;
                });
                TestTrue(Company + TEXT(" has substantial troops apart from its staff"),
                    Fighters >= MinFighters + Entry.CommandStaffCount());
                Companies += Fighters >= MinFighters + Entry.CommandStaffCount();
                ExtendedCompanies += Slot >= 12;
                Roles.Add(Entry.bCavalry ? 3 : Entry.Archers > Entry.Swords + Entry.Spearmen ? 2 :
                    Entry.Spearmen > Entry.Swords ? 1 : 0);
                const auto Leaf = std::ranges::find(Nodes, Regiment.id, &CommandNode::regiment);
                if (!TestTrue(Company + TEXT(" receives its own command leaf"), Leaf != Nodes.end() &&
                        Leaf->level == Level::Regiment && Leaf->team == Team && bool(Leaf->parent)))
                    continue;
                Groups.Add(Leaf->parent.value);
                if (Team == 0 && Slot >= 12 && !Issuer)
                {
                    const auto Officer = std::ranges::find(World.officers, Leaf->commander, &battle::OfficerSpec::id);
                    if (Officer != World.officers.end())
                    {
                        PlayerRecipient = Regiment.id;
                        Issuer = Officer->unit;
                    }
                }
            }
            TestTrue(Label + TEXT(" fields 10–12 full regiments plus specials"), Companies >= 10 && Companies <= 12);
            TestTrue(Label + TEXT(" fields at least four second-block regiments"), ExtendedCompanies >= 4);
            TestTrue(Label + TEXT(" fields complementary troop roles in three command groups"),
                Roles.Num() >= 3 && Groups.Num() == 3);
            bool bHasIndividual = false;
            for (int32 Slot = 0; Slot < MissionIndividualSlots; ++Slot)
            {
                const auto& Special = Preset.Individuals[Team][Slot];
                if (Special.Kind == EMissionIndividualKind::None)
                    continue;
                const auto* Unit = battle::FindUnit(World, MissionIndividualId(Team, Slot));
                bool bDeployed = Unit && Unit->alive && !Unit->regiment && Unit->independent_team == Team;
                if (Special.Kind == EMissionIndividualKind::Troll && Unit && Unit->alive)
                {
                    // The tactical builder gives an individual troll its own autonomous formation.
                    const auto* Troll = battle::FindRegiment(World, Unit->regiment);
                    bDeployed = battle::EffectiveMonsterKind(*Unit) == battle::MonsterKind::Troll &&
                        Troll && Troll->team == Team && Troll->autonomous_single_figure &&
                        MissionAuthoredRegimentSlot(Troll->id) == INDEX_NONE &&
                        Troll->units.size() == 1 && Troll->units.front() == Unit->id;
                }
                TestTrue(Label + TEXT(" deploys its individual alongside the line troops"), bDeployed);
                bHasIndividual |= bDeployed;
            }
            TestTrue(Label + TEXT(" has an additional independent character"), bHasIndividual);
        }

        if (!TestTrue(Preset.Name + TEXT(" has a controllable officer in the second block"), bool(Issuer)))
            continue;
        FRegimentMissionProgress Progress(Preset, World);
        const auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        // The tactical battlefield enables local voice commands as it starts play.
        World.scenario.rules.local_player_signals = true;
        if (!TestTrue(Preset.Name + TEXT(" can select that regiment's officer"),
                battle::AcquireControl(World, Issuer) == battle::Status::Ok))
            continue;
        constexpr auto Hold = battle::OfficerOrderAction::HoldFormation;
        const battle::CommandEnvelope Signal{World.tick, 1, {.kind = battle::CommandKind::OfficerOrder,
            .regiment = PlayerRecipient, .unit = Issuer, .officer_order = Hold}};
        if (TestTrue(Preset.Name + TEXT(" accepts a tactical tick for the expanded roster"),
                bool(battle::Step(World, {&Signal, 1}, {}, Navigation))))
        {
            TestTrue(Preset.Name + TEXT(" routes a voice order to the selected high-ID regiment"),
                battle::FindRegiment(World, PlayerRecipient)->officer_order.action == Hold);
            Progress.Update(World);
            TestTrue(Preset.Name + TEXT(" stays playable after the opening tick"), World.outcome == battle::BattleOutcome::Running);
        }
    }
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
    TSet<int32> ConcealedGroups;
    int32 ExtendedArrivals = 0;
    for (const auto Id : Hidden)
    {
        const int32 Slot = MissionAuthoredRegimentSlot(Id);
        ConcealedGroups.Add(MissionGroup(Slot, Preset.Roster[Slot]));
        if (Slot >= 12)
        {
            ++ExtendedArrivals;
            TestFalse(TEXT("A concealed second-block company is not yet attached to an active group"),
                IsUnderGroupCommand(World, Id));
        }
    }
    TestEqual(TEXT("The concealed ambush attacks from three directions"), ConcealedGroups.Num(), 3);
    TestTrue(TEXT("The ambush releases second-block regiments"), ExtendedArrivals >= 3);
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
    TMap<battle::Tick, TArray<battle::RegimentId>> Arrivals;
    for (const auto Id : Hidden)
    {
        const int32 Slot = MissionAuthoredRegimentSlot(Id);
        const auto Arrival = battle::Tick(Preset.Roster[Slot].ArrivalSeconds) * Rate;
        if (TestTrue(TEXT("A concealed company has a positive release time"), Arrival > 1))
            Arrivals.FindOrAdd(Arrival).Add(Id);
    }
    TArray<battle::Tick> ArrivalTicks;
    Arrivals.GetKeys(ArrivalTicks);
    ArrivalTicks.Sort();
    for (const auto Arrival : ArrivalTicks)
    {
        World.tick = Arrival - 1;
        Progress.Update(World);
        for (const auto Id : Arrivals[Arrival])
            TestTrue(TEXT("A flanking company stays hidden until its scheduled release"), Progress.HidesRegiment(Id));
        World.tick = Arrival;
        Progress.Update(World);
        for (const auto Id : Arrivals[Arrival])
        {
            TestTrue(TEXT("The flanking company becomes actionable once released"),
                !Progress.HidesRegiment(Id) && !battle::FindRegiment(World, Id)->units.empty());
            if (MissionAuthoredRegimentSlot(Id) >= 12)
                TestTrue(TEXT("A released second-block company accepts its group command"),
                    IsUnderGroupCommand(World, Id));
        }
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMergonReinforcementClearanceTest, "RegimentBattle.Mergon.ReinforcementClearance", Flags)

bool FRegimentMergonReinforcementClearanceTest::RunTest(const FString&)
{
    constexpr auto Rate = FRegimentBattlePlayback::StepsPerSecond;
    for (const auto Mission : {MissionFirstEncounterId, MissionLargeSoLeylId})
    {
        FMissionPreset Preset;
        battle::World World;
        if (!LoadWorld(*this, Mission, Preset, World))
            continue;
        FRegimentMissionProgress Progress(Preset, World);
        const auto Delay = [&](battle::RegimentId Id)
        {
            return Preset.Roster[MissionAuthoredRegimentSlot(Id)].ArrivalSeconds;
        };
        TArray<battle::RegimentId> FirstArrivals;
        for (const auto& Regiment : World.regiments)
            if (Regiment.team == 1 && MissionAuthoredRegimentSlot(Regiment.id) != INDEX_NONE &&
                Progress.HidesRegiment(Regiment.id))
                FirstArrivals.Add(Regiment.id);
        FirstArrivals.StableSort([&](auto A, auto B) { return Delay(A) < Delay(B); });
        if (!TestTrue(Preset.Name + TEXT(" has two scheduled attackers"), FirstArrivals.Num() >= 2))
            continue;
        FirstArrivals.SetNum(2);
        auto& Occupant = *battle::FindRegiment(World, {1});
        const auto OccupiedStart = battle::FindRegiment(World, FirstArrivals[0])->pose.position;
        const auto Displacement = OccupiedStart - Occupant.pose.position;
        Occupant.pose.position = OccupiedStart;
        for (auto& Slot : Occupant.slots)
            Slot.position = Slot.position + Displacement;
        for (const auto Id : Occupant.units)
        {
            auto* Unit = battle::FindUnit(World, Id);
            Unit->pose.position = Unit->pose.position + Displacement;
            Unit->slot.position = Unit->slot.position + Displacement;
        }
        const auto BlockedStart = battle::FindRegiment(World, FirstArrivals[1])->pose.position;
        World.scenario.obstacles.push_back({BlockedStart.x - 2.f, BlockedStart.y - 2.f,
            BlockedStart.x + 2.f, BlockedStart.y + 2.f, true, battle::TerrainFeature::Barrier});

        for (const auto Id : FirstArrivals)
        {
            World.tick = battle::Tick(Delay(Id)) * Rate;
            Progress.Update(World);
            const auto& Released = *battle::FindRegiment(World, Id);
            if (!TestTrue(Preset.Name + TEXT(" deploys the wave despite local obstacles"),
                    !Progress.HidesRegiment(Id) && !Released.units.empty()))
                continue;
            const auto Footprint = battle::Footprint(Released);
            TestTrue(Preset.Name + TEXT(" releases onto free terrain"), battle::FormationTerrainFits(World, Released.pose, Footprint));
            TestFalse(Preset.Name + TEXT(" avoids intersecting an active formation"), std::ranges::any_of(World.regiments,
                [&](const auto& Other)
                {
                    return Other.id != Id && !Other.units.empty() &&
                        battle::RectanglesOverlap(Released.pose, Footprint, Other.pose, battle::Footprint(Other));
                }));
            TestTrue(Preset.Name + TEXT(" spawns every living member onto clear ground"),
                std::ranges::all_of(Released.units, [&](const auto Member)
                {
                    const auto* Unit = battle::FindUnit(World, Member);
                    return Unit && Unit->alive && battle::FormationTerrainFits(World, Unit->pose, {.4f, .4f});
                }));
        }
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
    TMap<int32, int32> OrdinaryCompanies;
    for (const auto& Regiment : World.regiments)
    {
        const int32 Slot = MissionAuthoredRegimentSlot(Regiment.id);
        if (Regiment.team == 1 && Slot != INDEX_NONE)
        {
            Waves.FindOrAdd(Preset.Roster[Slot].ArrivalSeconds).Add(Regiment.id);
            if (IsOrdinaryRegiment(Preset.Roster[Slot]))
                ++OrdinaryCompanies.FindOrAdd(Preset.Roster[Slot].ArrivalSeconds);
        }
    }
    TestEqual(TEXT("Exactly three Legion waves participate"), Waves.Num(), 3);
    for (const int32 Delay : {0, 55, 110})
        TestEqual(FString::Printf(TEXT("The %d-second wave fields four full regiments"), Delay),
            OrdinaryCompanies.FindRef(Delay), 4);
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
        {
            const auto* Regiment = battle::FindRegiment(World, Id);
            if (!TestTrue(TEXT("Each later wave enters with living troops"),
                    !Progress.HidesRegiment(Id) && Regiment && !Regiment->units.empty()))
                continue;
            const auto Footprint = battle::Footprint(*Regiment);
            TestTrue(TEXT("Later waves deploy on clear ground, including the final wave"),
                battle::FormationTerrainFits(World, Regiment->pose, Footprint));
            TestFalse(TEXT("Later waves do not overlap an active formation"), std::ranges::any_of(World.regiments,
                [&](const auto& Other)
                {
                    return Other.id != Id && !Other.units.empty() &&
                        battle::RectanglesOverlap(Regiment->pose, Footprint, Other.pose, battle::Footprint(Other));
                }));
            if (MissionAuthoredRegimentSlot(Id) >= 12)
                TestTrue(TEXT("A released second-block Legion company accepts its group command"),
                    IsUnderGroupCommand(World, Id));
        }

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
