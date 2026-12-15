#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentHeroism.h"
#include "Engine/SkeletalMesh.h"
#include "RegimentFigureRig.h"
#include "RegimentBattleReport.h"
#include "RegimentGameModules.h"
#include "RegimentEraCatalog.h"
#include "RegimentMissionScenario.h"
#include "RegimentStepWorker.h"
#include "battle/PersonalContribution.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHeroMissionTest, "RegimentBattle.Heroism.Missions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHeroMissionTest::RunTest(const FString&)
{
    using EEra = battle::HeroEra;
    struct FModule { const TCHAR* Id; EEra Era; };
    const FModule Modules[] = {
        {TEXT("ancient"), EEra::Ancient}, {TEXT("high_medieval"), EEra::HighMedieval},
        {TEXT("late_medieval"), EEra::LateMedieval}, {TEXT("renaissance"), EEra::Renaissance},
        {TEXT("sengoku"), EEra::Sengoku}, {TEXT("great_northern_war"), EEra::NorthernWar},
        {TEXT("napoleonic"), EEra::Napoleonic}, {TEXT("magical_medieval"), EEra::Magic}
    };
    for (const auto& Module : Modules)
    {
        FMissionPreset Preset;
        if (!TestTrue(TEXT("Open module"), RegimentGameModules::Open(Module.Id, Preset)))
            continue;
        const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
        TestTrue(Module.Id, Scenario.rules.hero_era == Module.Era);
        if (Module.Era == EEra::Renaissance)
            TestTrue(TEXT("Pikes present in Renaissance opening"),
                std::ranges::any_of(Scenario.units, [](const auto& Unit) { return Unit.pikeman; }));
        TestFalse(TEXT("Era technique in officer help"), RegimentHeroism::Tip(Module.Era).IsEmpty());
    }
    TestTrue(TEXT("Archived identifier maps even without an installed module"),
        RegimentHeroism::Profile(TEXT("fantasy")) == EEra::Magic);
    if (const auto* Archived = RegimentEraCatalog::Find(TEXT("fantasy")))
        TestTrue(TEXT("Archived fantasy profile"), Archived->Rules.hero_era == EEra::Magic);
    FMissionPreset Orcs;
    if (!TestTrue(TEXT("Orc mission"), RegimentMissionPresets::LoadBuiltIn(MissionElvenTimeScoutId, Orcs)))
        return false;
    Orcs.Individuals[1][0].Kind = EMissionIndividualKind::Troll;
    for (bool bMounted : {false, true})
    {
        Orcs.Era.SetMountedOrcCommander(1, bMounted);
        const auto Scenario = BuildPresetBattle(Orcs, MakeMissionOpening(Orcs), EMissionDeployment::AuthoredStart);
        const auto Created = battle::CreateWorld(Scenario, 42);
        if (!TestTrue(TEXT("Playable orc scenario"), bool(Created)))
            return false;
        const auto& World = Created.value;
        const auto* Troll = battle::FindUnit(World, MissionIndividualId(1, 0));
        TestTrue(TEXT("Individual troll has a regiment for impact"),
            Troll && Troll->regiment && Troll->monster_kind == battle::MonsterKind::Troll);
        TestTrue(TEXT("Orc soldiers are tagged"), std::ranges::any_of(World.units, [](const auto& Unit)
            { return Unit.regiment && Unit.orc && !Unit.orc_chief; }));
        TestEqual(TEXT("Only the foot chief leads the charge"), int32(std::ranges::count_if(World.units,
            [](const auto& Unit) { return Unit.orc && Unit.orc_chief; })), bMounted ? 0 : 1);
    }
    TestTrue(TEXT("No technique for legacy missions"), RegimentHeroism::Tip(EEra::None).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHeroResponseTest, "RegimentBattle.Heroism.Response",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHeroResponseTest::RunTest(const FString&)
{
    using EEvent = battle::EventKind;
    using EDeed = battle::HeroicDeed;
    battle::World World;
    for (uint64 Id = 1; Id <= 2; ++Id)
    {
        auto& Regiment = World.regiments.emplace_back();
        Regiment.id = {Id};
        Regiment.team = int(Id - 1);
    }
    for (uint64 Id = 1; Id <= 4; ++Id)
    {
        auto& Unit = World.units.emplace_back();
        Unit.id = {Id};
        Unit.regiment = {Id == 4 ? uint64(2) : uint64(1)};
        World.regiments[Unit.regiment.value - 1].units.push_back(Unit.id);
    }
    World.units[2].pose.position.x = 40.f;
    World.officers = {{.id = {1}, .unit = {1}, .role = 1}, {.id = {2}, .unit = {2}, .role = 2}};
    World.scenario.rules.hero_era = battle::HeroEra::Ancient;
    FRegimentBattleReportAccumulator Played(World);
    World.controlled = {1};
    World.tick = 1;
    World.events = {{{1}, 1, EEvent::ControlChanged, {}, {1}, {1}, 0.f, "player acquired control"},
        {{2}, 1, EEvent::StandardCaptured, {1}, {}, {2}}};
    battle::BattleEvent Event{{}, 1, EEvent::HeroicDeed, {1}, {}, {2}};
    Event.aim_point = battle::Vec3{};
    Event.deed = EDeed::StandardCaptured;
    World.events.push_back(Event);
    const battle::PersonalContribution First{{1}, {}};
    Played.Observe(World, &First);
    World.tick = 2;
    World.controlled = {2};
    Event.tick = 2;
    Event.regiment = {1};
    Event.deed = EDeed::OfficerDefeated;
    Event.amount = .1f;
    World.events = {{{3}, 2, EEvent::ControlChanged, {}, {2}, {1}, 0.f, "player acquired control"}, Event};
    const battle::PersonalContribution Second{{2}, {}};
    Played.Observe(World, &Second);
    World.tick = 3;
    auto Rally = Event;
    Rally.tick = 3;
    Rally.deed = EDeed::Rallied;
    World.events = {Rally, {{4}, 3, EEvent::OrderChanged, {}, {}, {1}, 0.f, "rallied: hold and reform ranks"}};
    Played.Observe(World, &Second);
    World.tick = 4;
    World.events = {{{5}, 4, EEvent::OrderChanged, {}, {}, {1}, 0.f, "rallied: hold and reform ranks"}};
    Played.Observe(World, &Second);
    World.outcome = battle::BattleOutcome::Draw;
    const auto Result = Played.Finish(World);
    if (!Result || !TestEqual(TEXT("Two actors"), Result->PersonalCards.Num(), 2))
        return false;
    const auto& Actor = Result->PersonalCards[0];
    TestEqual(TEXT("Capture counted once"), Actor.StandardsCaptured, 1);
    TestEqual(TEXT("Rally belongs to issuing officer"), Actor.Rallies, 1);
    TestEqual(TEXT("Capture plus delayed victory and rally"), Actor.Episodes.Num(), 3);
    TestTrue(TEXT("Victory remains with shooter"), Actor.Episodes.ContainsByPredicate([](const auto& Episode)
        { return Episode.Description.ToString().Contains(TEXT("офицер")); }));
    TestEqual(TEXT("Neither the typed rally nor a subsequent automatic recovery belongs to the current officer"), Result->PersonalCards[1].Rallies, 0);
    TestTrue(TEXT("No credit to new actor"), Result->PersonalCards[1].Episodes.IsEmpty());

    RegimentHeroism::FResponse Response;
    Response.Observe(World, Event);
    TestTrue(TEXT("Local ally salutes"), Response.Cheer(World.units[1], 9) > .5f);
    TestEqual(TEXT("Distant ally excluded"), Response.Cheer(World.units[2], 9), 0.f);
    TestEqual(TEXT("Enemy excluded"), Response.Cheer(World.units[3], 9), 0.f);
    TestEqual(TEXT("Expires"), Response.Cheer(World.units[1], 60), 0.f);
    TestFalse(TEXT("Deed message published immediately"), Response.Notice(2).IsEmpty());
    TestTrue(TEXT("Message ends after three seconds"), Response.Notice(62).IsEmpty());
    World.units[1].pose.position.x = 13.f;
    TestEqual(TEXT("A departing witness stops saluting"), Response.Cheer(World.units[1], 9), 0.f);
    World.units[1].pose.position.x = 0.f;
    World.units[2].pose.position.x = 3.f;
    World.officers.push_back({.id = {3}, .unit = {3}, .role = 4});
    auto Next = Event;
    Next.tick = 11;
    Response.Observe(World, Next);
    TestTrue(TEXT("Overlapping cheers do not restart"), Response.Start == Event.tick && !Response.Musician);
    Next.tick = 25;
    Response.Observe(World, Next);
    TestTrue(TEXT("The local musician provides the signal"), Response.Musician == World.units[2].id);
    TestTrue(TEXT("A separate witness speaks"), Response.Speaker == World.units[1].id);
    TestFalse(TEXT("Ordinary spears are not pikes"), RegimentHeroism::IsPike(TEXT("russian_spear_foot")));
    TestTrue(TEXT("Unknown module preserves legacy rules"), RegimentHeroism::Profile(TEXT("unknown")) == battle::HeroEra::None);
    for (uint8 Index = 1; Index <= uint8(EDeed::SoulHarvest); ++Index)
    {
        Next.deed = EDeed(Index);
        TestFalse(TEXT("Every deed has feedback"), RegimentHeroism::Message(Next).IsEmpty());
    }
    Event.deed = EDeed::FirstOnWall;
    Event.regiment = {};
    Event.amount = 0.f;
    const auto Wall = RegimentHeroism::Message(Event).ToString();
    TestTrue(TEXT("No fictitious push"), Wall.Contains(TEXT("стене")) && !Wall.Contains(TEXT("натиск")));
    Event.deed = EDeed::SoulHarvest;
    Event.amount = 7.f;
    TestTrue(TEXT("Actual income"), RegimentHeroism::Message(Event).ToString().Contains(TEXT("7")));
    RegimentHeroism::FResponse Landing;
    Event.kind = EEvent::PersonalCombat;
    Event.personal_result = battle::PersonalCombatResult::Stagger;
    Event.target = {4};
    Event.due_tick = 18;
    Event.deed = EDeed::None;
    Landing.Observe(World, Event);
    TestEqual(TEXT("Ordinary stagger does not flatten victim"), Landing.Knockdown({4}, 9), 0.f);
    Event.kind = EEvent::HeroicDeed;
    Event.deed = EDeed::DragonLanding;
    Landing.Observe(World, Event);
    TestTrue(TEXT("Victim falls"), Landing.Knockdown({4}, 9) > .8f);
    TestTrue(TEXT("Victim starts to stand"), Landing.Knockdown({4}, 16) < .5f);
    TestEqual(TEXT("Survivor gets up"), Landing.Knockdown({4}, 18), 0.f);
    TestEqual(TEXT("Actor stays up"), Landing.Knockdown({1}, 9), 0.f);
    TestTrue(TEXT("An outcome on the landing tick keeps presentation time running"), Landing.NeedsTimeAt(2));
    TestTrue(TEXT("A fallen victim needs another post-battle frame"), Landing.HasPoseAt(9));
    TestTrue(TEXT("The last cheer frame must schedule the return to rest"), Landing.HasPoseAt(21));
    TestFalse(TEXT("No extra pose frames at rest"), Landing.HasPoseAt(22));
    TestTrue(TEXT("The notice alone can drive the clock"), Landing.NeedsTimeAt(61));
    TestFalse(TEXT("Clock can stop after the final notice"), Landing.NeedsTimeAt(62));
    const FString Folder = TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/");
    for (const TCHAR* Name : {TEXT("Mercenary_Captain"), TEXT("Mercenary_Archer")})
    {
        const auto* Mesh = LoadObject<USkeletalMesh>(nullptr, *(Folder + Name + TEXT(".") + Name));
        if (!TestNotNull(Name, Mesh))
            return false;
        const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
        if (!TestTrue(TEXT("Witness rig loads"), Rig.IsValid()))
            return false;
        FRegimentFigureMotion Motion;
        Motion.bArcher = FStringView(Name) == TEXT("Mercenary_Archer");
        TArray<FTransform> Local;
        const auto Rest = Rig.Evaluate(Motion, Local, nullptr);
        RegimentHeroism::Salute(Motion, 1.f);
        const auto Raised = Rig.Evaluate(Motion, Local, nullptr);
        TestTrue(TEXT("Weapon hand rises above resting grip"), Raised.GetLocation().Z > Rest.GetLocation().Z);
        Motion = {};
        Motion.bParrying = true;
        const auto Guard = Rig.Evaluate(Motion, Local, nullptr);
        RegimentHeroism::Salute(Motion, 1.f);
        TestTrue(TEXT("Parry takes priority"), Rig.Evaluate(Motion, Local, nullptr).Equals(Guard));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHeroWorkerTest, "RegimentBattle.Heroism.Worker",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHeroWorkerTest::RunTest(const FString&)
{
    battle::Scenario Scenario;
    Scenario.rules.hero_era = battle::HeroEra::Ancient;
    for (uint64 Team = 0; Team < 2; ++Team)
    {
        auto& Regiment = Scenario.regiments.emplace_back();
        Regiment.id = {Team + 1};
        Regiment.team = int32(Team);
        Regiment.pose = {{Team ? 30.f : -30.f, 0.f, 0.f}, Team ? battle::Pi : 0.f};
        for (uint64 Index = 1; Index <= 2; ++Index)
        {
            auto& Unit = Scenario.units.emplace_back();
            Unit.id = {2 * Team + Index};
            Unit.regiment = Regiment.id;
            Unit.pose = Regiment.pose;
        }
    }
    Scenario.officers = {{.id = {1}, .unit = {1}, .role = 1}, {.id = {2}, .unit = {2}, .role = 3}};
    const auto Initial = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("Hero worker fixture initializes"), bool(Initial)))
        return false;
    const battle::FlatNavigationService Navigation;
    for (bool bWorker : {false, true})
    {
        auto World = Initial.value;
        FRegimentBattleReportAccumulator Played(World);
        battle::PersonalContribution Contribution;
        std::vector<battle::CommandEnvelope> Commands{{0, 1, {.kind = battle::CommandKind::AcquireControl, .unit = {1}}}};
        if (!TestTrue(TEXT("Possess the holder"), bool(battle::StepWithPersonalContribution(
            World, Commands, {}, Navigation, Contribution)) && World.controlled == battle::UnitId{1}))
            return false;
        Played.Observe(World, &Contribution);
        // Resume at the last tick of a hold. BattleCore must generate the actual zero-ID event.
        auto& Hold = World.regiments[0].hero;
        Hold.holder = {1};
        Hold.fallen_bearer = {2};
        Hold.fall_point = World.units[0].pose.position;
        Hold.hold_until = World.tick + 1;
        Commands.clear();
        if (bWorker)
        {
            FRegimentStepWorker Worker;
            Worker.Start(World, Commands, {}, Navigation, false, nullptr, true);
            const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            while (!Worker.Ready() && std::chrono::steady_clock::now() < Deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (!TestTrue(TEXT("Worker publishes the hold step"), Worker.Ready() && Worker.Commit(World, &Contribution)))
                return false;
        }
        else if (!TestTrue(TEXT("Synchronous hold step"),
            bool(battle::StepWithPersonalContribution(World, Commands, {}, Navigation, Contribution))))
            return false;
        TestTrue(TEXT("The published step identifies the holder"), std::ranges::any_of(World.events, [](const auto& Event)
        {
            return Event.kind == battle::EventKind::HeroicDeed && Event.deed == battle::HeroicDeed::StandardHeld &&
                !Event.id && Event.source == battle::UnitId{1};
        }));
        Played.Observe(World, &Contribution);
        World.outcome = battle::BattleOutcome::Draw;
        const auto Report = Played.Finish(World);
        TestTrue(TEXT("Both paths retain one hold for the same actor"), Report && Report->PersonalCards.Num() == 1 &&
            Report->PersonalCards[0].Unit == battle::UnitId{1} && Report->PersonalCards[0].Episodes.Num() == 1 &&
            Report->PersonalCards[0].Episodes[0].Deed == battle::HeroicDeed::StandardHeld);
    }
    return true;
}
#endif
