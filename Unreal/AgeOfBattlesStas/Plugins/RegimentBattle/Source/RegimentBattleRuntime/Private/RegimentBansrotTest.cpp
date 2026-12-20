#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentEraCatalog.h"
#include "RegimentGameModules.h"
#include "RegimentMissionScenario.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "battle/Simulation.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBansrotEncounterTest, "RegimentBattle.Bansrot.Encounter",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FBansrotEncounterTest::RunTest(const FString&)
{
    using namespace battle;
    const auto List = RegimentGameModules::PlayablePresets(MagicalMedievalEraId, FString{});
    const auto* Item = List.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionBansrotId; });
    if (!TestNotNull(TEXT("Standalone encounter appears in the fantasy menu"), Item))
        return false;
    FMissionPreset Preset;
    FText Error;
    if (!RegimentGameModules::LoadPlayable(MagicalMedievalEraId, FString{}, *Item, Preset, Error) ||
        !RegimentMissionPresets::Validate(Preset, Error))
    {
        AddError(TEXT("Bansrot preset: ") + Error.ToString());
        return false;
    }
    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    auto Created = CreateWorld(Scenario, 42);
    for (const auto& Problem : Created.diagnostics)
        AddError(UTF8_TO_TCHAR(Problem.message.c_str()));
    if (!TestTrue(TEXT("Battle can start"), bool(Created)))
        return false;
    auto& World = Created.value;
    int32 Humans = 0, Companies = 0;
    for (const auto& Regiment : World.regiments)
    {
        if (MissionAuthoredRegimentSlot(Regiment.id) == INDEX_NONE)
            continue;
        if (!Regiment.team)
        {
            ++Humans;
            continue;
        }
        ++Companies;
        TestEqual(TEXT("Thirty demons per company"), int32(Regiment.units.size()), 30);
        TestTrue(TEXT("Demon company uses avalanche"), Regiment.formation.shape == FormationShape::Avalanche);
        for (auto Id : Regiment.units)
            if (!TestTrue(TEXT("Regiment including command has demon protection"),
                FindUnit(World, Id)->bansrot != BansrotProfile::None))
                return false;
    }
    TestEqual(TEXT("Royal regiments"), Humans, 20);
    TestEqual(TEXT("Demon infantry regiments"), Companies, 3);
    TestFalse(TEXT("No automatic ring"), std::ranges::any_of(Scenario.officers,
        [](const auto& Officer) { return Officer.magic_circle; }));
    const auto Id = MissionIndividualId(1, 0);
    const auto* Marshal = FindUnit(World, Id);
    if (!TestTrue(TEXT("Marshal stands apart from infantry"), Marshal && Marshal->bansrot == BansrotProfile::Marshal))
        return false;
    const auto* Solo = FindRegiment(World, Marshal->regiment);
    TestTrue(TEXT("Marshal has no escort"), Solo && Solo->units.size() == 1 && Solo->units.front() == Id);
    TestTrue(TEXT("Crown has shock cavalry"), std::ranges::any_of(World.units,
        [](const auto& Unit) { return Unit.royal_heavy_knight; }));
    const auto Start = Marshal->pose.position;
    auto Navigation = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    int32 Ticks = 120;
    FParse::Value(FCommandLine::Get(), TEXT("BansrotTicks="), Ticks);
    for (int32 I = 0; I < Ticks && World.outcome == BattleOutcome::Running; ++I)
    {
        if (!Step(World, {}, {}, Navigation))
            return false;
        if (I == 119)
            TestTrue(TEXT("Marshal advances independently"), Distance(FindUnit(World, Id)->pose.position, Start) > 1.f);
        if (I % 400 == 119 || I + 1 == Ticks || World.outcome != BattleOutcome::Running)
        {
            int32 Alive[2]{}, Routed[2]{};
            for (const auto& Unit : World.units)
                if (Unit.alive)
                    ++Alive[UnitTeam(World, Unit)];
            for (const auto& Regiment : World.regiments)
                if (Regiment.panic)
                    ++Routed[Regiment.team];
            if (Ticks > 120 && I % 1200 == 119)
                for (const auto& R : World.regiments)
                    UE_LOG(LogTemp, Display, TEXT("BanTrace %d %d %d %.1f %.1f act=%d order=%d priority=%d melee=%d fear=%d route=%d"),
                        I + 1, R.team, int32(R.id.value), R.pose.position.x, R.pose.position.y, int32(R.ai_action),
                        R.order ? int32(R.order->type) : -1, R.order ? int32(R.order->priority) : -1,
                        int32(R.melee_engaged), int32(R.panic), int32(R.route.size()));
            UE_LOG(LogTemp, Display, TEXT("Bansrot tick %d alive %d/%d panic %d/%d outcome %d winner %d"),
                I + 1, Alive[0], Alive[1], Routed[0], Routed[1], int32(World.outcome), World.winner_team);
        }
    }
    return true;
}
#endif
