#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include <algorithm>

#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "RegimentBattlePlayback.h"
#include "RegimentMissionProgress.h"
#include "RegimentMissionScenario.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Simulation.h"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionScheduledReinforcementsTest,
    "RegimentBattle.MissionObjectives.ScheduledReinforcements",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionScheduledReinforcementsTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Daykan loads"), RegimentMissionPresets::LoadBuiltIn(MissionDaykanId, Preset)))
        return false;
    // Keep an authored garrison, besieger and relief company with their usual officers.
    // ChronicleSieges exercises the complete roster and both assault phases.
    constexpr int32 GarrisonSlot = MissionRosterIndex(0, 0);
    constexpr int32 BesiegerSlot = MissionRosterIndex(1, 0);
    constexpr int32 ReliefSlot = MissionRosterIndex(0, 3);
    Preset.FigureTarget = 0;
    for (int32 Slot = 0; Slot < MissionRosterCapacity; ++Slot)
        Preset.Roster[Slot].bEnabled &= Slot == GarrisonSlot || Slot == BesiegerSlot || Slot == ReliefSlot;
    if (!TestEqual(TEXT("The authored elven cavalry is scheduled for 90 s"), Preset.Roster[ReliefSlot].ArrivalSeconds, 90))
        return false;
    const auto Opening = MakeMissionOpening(Preset);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    auto Created = battle::CreateWorld(Scenario, 42);
    if (!Created)
    {
        AddError(TEXT("Daykan failed to deploy."));
        for (const auto& Diagnostic : Created.diagnostics)
            AddError(UTF8_TO_TCHAR(Diagnostic.message.c_str()));
        return false;
    }
    auto& World = Created.value;
    const auto* Relief = battle::FindRegiment(World, {uint64(ReliefSlot + 1)});
    if (!TestTrue(TEXT("Royal relief has an eastern deployment"), Relief && Relief->team == 0 && Relief->pose.position.x > 90.f) ||
        !TestTrue(TEXT("Relief begins with soldiers in the authored roster"), !Relief->units.empty()))
        return false;

    const auto Id = Relief->id;
    const auto Position = Relief->pose.position;
    const auto Members = Relief->units;
    const auto Count = World.units.size();
    FRegimentMissionProgress Progress(Preset, World);
    auto Navigation = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    constexpr auto Arrival = 90 * FRegimentBattlePlayback::StepsPerSecond;
    const auto Advance = [&](battle::Tick Through)
    {
        while (World.tick < Through)
        {
            const auto Obstacles = World.scenario.obstacles.size();
            if (World.outcome != battle::BattleOutcome::Running)
            {
                AddError(FString::Printf(TEXT("Daykan ended early at tick %llu (winner %d)."),
                    World.tick, World.winner_team));
                return false;
            }
            if (const auto Step = battle::Step(World, {}, {}, Navigation); !Step)
            {
                for (const auto& Diagnostic : Step.diagnostics)
                    AddError(UTF8_TO_TCHAR(Diagnostic.message.c_str()));
                return false;
            }
            if (Obstacles != World.scenario.obstacles.size() ||
                std::ranges::any_of(World.events, [](const auto& Event) { return Event.kind == battle::EventKind::SiegeBreached; }))
                Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
            Progress.Update(World);
            if (std::ranges::any_of(World.events, [&](const auto& Event)
                {
                    return World.tick <= Arrival && Event.kind == battle::EventKind::Died &&
                        std::ranges::find(Members, Event.target) != Members.end();
                }))
                return false;
        }
        return true;
    };
    if (!TestTrue(TEXT("Daykan can simulate with the relief waiting"), Advance(FRegimentBattlePlayback::StepsPerSecond)))
        return false;
    TestTrue(TEXT("Relief remains off the field after the opening second"), Progress.HidesRegiment(Id) && Relief->units.empty());

    // Exercise ordinary simulation ticks on both sides of the scheduled boundary.
    World.tick = Arrival - 2;
    if (!TestTrue(TEXT("Daykan steps to 89.95 s without losing unreleased units"), Advance(Arrival - 1)))
        return false;
    TestTrue(TEXT("Relief is hidden one tick before arrival"), Progress.HidesRegiment(Id));
    TestTrue(TEXT("Relief has no combatants in the field"), Relief->units.empty());
    for (const auto Member : Members)
        TestFalse(TEXT("Waiting soldier cannot be targeted"), battle::FindUnit(World, Member)->alive);

    if (!TestTrue(TEXT("Battle can reach arrival"), Advance(Arrival)))
        return false;
    TestEqual(TEXT("Battle clock at arrival"), World.tick, battle::Tick(Arrival));
    TestFalse(TEXT("Relief appears on the arrival tick"), Progress.HidesRegiment(Id));
    TestTrue(TEXT("Relief recovers its full formation"), Relief->units == Members);
    TestTrue(TEXT("Relief faces west at the eastern edge"), battle::Forward(Relief->pose.yaw).x < -.99f);
    TestEqual(TEXT("World unit array keeps all original indices"), World.units.size(), Count);
    for (size_t Index = 0; Index < Count; ++Index)
        TestTrue(TEXT("Runtime and scenario indices still identify the same unit"),
            World.units[Index].id == World.scenario.units[Index].id);
    for (const auto Member : Members)
        TestTrue(TEXT("Arrived soldier is a living combatant"), battle::FindUnit(World, Member)->alive);

    battle::Order Move;
    Move.recipient = Id;
    Move.type = battle::OrderType::MoveTo;
    Move.point = Relief->pose.position + battle::Vec3{-8.f, 0.f, 0.f};
    Move.priority = 200;
    TestTrue(TEXT("The relief accepts movement orders"), battle::SubmitOrder(World, Move) == battle::Status::Ok);
    if (!TestTrue(TEXT("Battle can step with the deployed command hierarchy"), Advance(Arrival + 1)))
        return false;
    TestTrue(TEXT("Reinforcements retain the movement order after later updates"),
        Relief->order && Relief->order->type == battle::OrderType::MoveTo);
    if (!TestTrue(TEXT("Simulation advances after relief accepts the order"),
        Advance(Arrival + 5 * FRegimentBattlePlayback::StepsPerSecond)))
        return false;
    TestTrue(TEXT("Arrived regiment moves west when commanded"), Relief->pose.position.x < Position.x - 1.f);

    auto Restarted = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("Daykan can start again"), bool(Restarted)))
        return false;
    FRegimentMissionProgress RestartProgress(Preset, Restarted.value);
    TestTrue(TEXT("Restart begins with the relief waiting again"), RestartProgress.HidesRegiment(Id));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionReinforcementPresetTest,
    "RegimentBattle.MissionObjectives.ScheduledReinforcementsPreset",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionReinforcementPresetTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Daykan preset loads"), RegimentMissionPresets::LoadBuiltIn(MissionDaykanId, Preset)))
        return false;
    Preset.Name = TEXT("Daykan reinforcement round trip");
    const FString Directory = FPaths::ProjectIntermediateDir() / TEXT("MissionReinforcementTests") /
        FGuid::NewGuid().ToString(EGuidFormats::Digits);
    FGuid Copy;
    FText Error;
    ON_SCOPE_EXIT
    {
        if (Copy.IsValid())
            IFileManager::Get().Delete(*(Directory / (Copy.ToString(EGuidFormats::Digits) + TEXT(".json"))));
        IFileManager::Get().DeleteDirectory(*Directory);
    };
    if (!RegimentMissionPresets::SaveCopy(Directory, Preset, Copy, Error))
    {
        AddError(Error.ToString());
        return false;
    }

    FMissionPreset Loaded;
    if (!RegimentMissionPresets::Load(Directory, Copy, Loaded, Error))
    {
        AddError(Error.ToString());
        return false;
    }
    int32 ElvenRegiments = 0;
    for (int32 Slot = 0; Slot < MissionRosterCapacity; ++Slot)
    {
        TestEqual(TEXT("Faction override round trips"), Loaded.Roster[Slot].FactionOverride, Preset.Roster[Slot].FactionOverride);
        TestEqual(TEXT("Arrival delay round trips"), Loaded.Roster[Slot].ArrivalSeconds, Preset.Roster[Slot].ArrivalSeconds);
        if (Loaded.Roster[Slot].FactionOverride == TEXT("elves"))
        {
            ++ElvenRegiments;
            TestEqual(TEXT("Elf formation arrives after 90 s"), Loaded.Roster[Slot].ArrivalSeconds, 90);
            TestEqual(TEXT("Elf formation remains on the royal team"), MissionTeam(Slot), 0);
        }
    }
    TestEqual(TEXT("Nine formations receive the allied profile"), ElvenRegiments, 9);

    Loaded.Roster[0].FactionOverride = TEXT("no_such_faction");
    TestFalse(TEXT("Unknown allied faction is rejected"), RegimentMissionPresets::Validate(Loaded, Error));
    Loaded.Roster[0] = Preset.Roster[0];
    Loaded.Roster[0].ArrivalSeconds = -1;
    TestFalse(TEXT("Negative arrival time is rejected"), RegimentMissionPresets::Validate(Loaded, Error));
    return !HasAnyErrors();
}
#endif
