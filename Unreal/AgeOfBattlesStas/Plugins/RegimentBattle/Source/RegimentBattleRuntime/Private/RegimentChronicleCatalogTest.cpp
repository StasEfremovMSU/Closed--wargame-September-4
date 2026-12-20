#include "RegimentGameModules.h"
#include "RegimentMergon.h"
#include "RegimentMissionScenario.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Algo/Count.h"
#include "Algo/Find.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

#include <algorithm>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentChronicleCatalogTest, "RegimentBattle.GameModules.MagicalMedievalChronicles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentChronicleCatalogTest::RunTest(const FString&)
{
    const FString Directory = FPaths::ProjectSavedDir() / TEXT("MagicalMedievalChroniclesTest");
    const auto Items = RegimentGameModules::PlayablePresets(MagicalMedievalEraId, Directory);
    const FGuid Chronicles[] = {MissionSinenaBridgeId, MissionLargeSoLeylId, MissionDaykanId, MissionLargeThirdOutpostId};
    const auto EditorCatalog = RegimentGameModules::Catalog();
    for (const FGuid Id : Chronicles)
    {
        const auto* InGame = Algo::FindBy(Items, Id, &FMissionPresetListItem::Id);
        const auto* InEditor = Algo::FindBy(EditorCatalog, Id, &FMissionPresetListItem::Id);
        TestTrue(TEXT("A documented chronicle is available from both menus"),
            InGame && InEditor && InGame->bHistorical && InEditor->bHistorical);
    }

    for (const auto& Episode : RegimentMergon::Episodes())
    {
        FMissionPreset Preset;
        if (!TestTrue(TEXT("The chapter battle loads"), RegimentMissionPresets::LoadBuiltIn(Episode.Id, Preset)))
            continue;
        const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
        TestFalse(Preset.Name + TEXT(" has no automatic faction ring"),
            std::ranges::any_of(Scenario.officers, [](const auto& Officer) { return Officer.magic_circle; }));
        int32 Counts[2] = {};
        for (const auto& Regiment : Scenario.regiments)
            if (MissionAuthoredRegimentSlot(Regiment.id) != INDEX_NONE)
                ++Counts[Regiment.team];
        const int32 Minimum = Episode.Id == MissionFirstEncounterId || Episode.Id == MissionLargeSoLeylId ? 10 : 6;
        TestTrue(Preset.Name + TEXT(" fields the authored companies on both sides"),
            Counts[0] >= Minimum && Counts[1] >= Minimum);
    }
    FMissionPreset Starter;
    TestTrue(TEXT("The module starts with the first chapter of Mergon"),
        RegimentGameModules::OpenPlayable(MagicalMedievalEraId, Starter) && Starter.Id == MissionFirstEncounterId);
    for (const FGuid Id : {MissionLargeCopperRoadBridgeId, MissionFantasyFiguresId, MissionRandomEncounterId,
            MissionElvenTimeScoutId, MissionLargeOpenFieldEncounterId, MissionLargeHillEncounterId,
            MissionLargeStoneWallsEncounterId, MissionSoLeylId, MissionThirdOutpostId})
    {
        FMissionPreset Archived;
        TestTrue(TEXT("A hidden scenario still loads by its previous ID"), RegimentMissionPresets::LoadBuiltIn(Id, Archived));
    }

    const struct
    {
        FGuid Id;
        FGuid ChronicleId;
        const TCHAR* BlueFaction;
        const TCHAR* OrangeFaction;
        battle::MarchTerrain Terrain;
        EMissionGoal Goal;
    } Cases[] = {
        {MissionLargeSoLeylId, MissionSoLeylId, TEXT("orcs"), TEXT("undead"), battle::MarchTerrain::River, EMissionGoal::Crossing},
        {MissionDaykanId, MissionDaykanId, TEXT("humans"), TEXT("undead"), battle::MarchTerrain::EasternDaykan, EMissionGoal::Eliminate},
        {MissionLargeThirdOutpostId, MissionThirdOutpostId, TEXT("orcs"), TEXT("humans"), battle::MarchTerrain::ThirdOutpost, EMissionGoal::Breakthrough},
    };

    for (const auto& Case : Cases)
    {
        const auto* Item = Algo::FindBy(Items, Case.Id, &FMissionPresetListItem::Id);
        if (!TestNotNull(TEXT("Chronicle appears in the normal battle menu"), Item))
            continue;

        FMissionPreset Preset;
        FText Error;
        if (!RegimentGameModules::LoadPlayable(MagicalMedievalEraId, Directory, *Item, Preset, Error))
        {
            AddError(Item->Name + TEXT(" — ") + Error.ToString());
            continue;
        }
        TestTrue(Item->Name + TEXT(" has built-in chronicle identity"),
            Item->bBuiltIn && Preset.IsReadOnly() && Preset.HistoricalIdentity == Case.ChronicleId &&
            (Case.Id == Case.ChronicleId || Preset.Id == Case.Id));
        TestTrue(Item->Name + TEXT(" opens with its own briefing and terrain"),
            Preset.bDirectDeployment && Preset.Terrain == Case.Terrain &&
            !Preset.Briefing.IsEmpty() && !Preset.Sources.IsEmpty());
        TestTrue(Item->Name + TEXT(" keeps its sides and goal"), Preset.Era.BlueFaction == Case.BlueFaction &&
            Preset.Era.OrangeFaction == Case.OrangeFaction && Preset.Objective.Goal == Case.Goal);

        if (Case.Id == MissionDaykanId)
        {
            const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
            const auto World = battle::CreateWorld(Scenario, 42);
            if (TestTrue(TEXT("Daykan starts a tactical battle with its new specialists"), bool(World)))
            {
                const auto Dragon = std::ranges::find(Scenario.units, 4, &battle::UnitSpec::dragon_body_wound_limit);
                const auto* Carrier = Dragon != Scenario.units.end() ? battle::FindRegiment(World.value, Dragon->regiment) : nullptr;
                TestTrue(TEXT("The defenders deploy a living fire dragon"),
                    Carrier && Carrier->team == 0 && Carrier->flight_capable && Carrier->units.size() == 1);
                const auto WaterMage = MissionIndividualId(0, 0);
                const auto* Mage = battle::FindUnit(World.value, WaterMage);
                TestTrue(TEXT("The defenders deploy a Water mage"), Mage && Mage->alive &&
                    std::ranges::any_of(Scenario.officers, [WaterMage](const auto& Officer)
                    {
                        return Officer.unit == WaterMage && Officer.magic_school == battle::MagicSchool::Water;
                    }));
            }
        }
        if (Case.Goal == EMissionGoal::Crossing)
        {
            const auto Crossings = battle::MarchCrossingsFor(Preset.Terrain);
            TestTrue(TEXT("Orange attacks at the center ford"),
                Preset.Objective.CrossingTeam == 1 && Preset.Objective.Crossing == 1 &&
                Crossings.size() > 1 && Crossings[1].ford);
        }
        if (Case.Goal == EMissionGoal::Breakthrough)
        {
            const auto& Zone = Preset.Objective.Breakthrough;
            const auto Fort = battle::MarchFortressLayout(Preset.Field, Preset.Terrain);
            TestTrue(TEXT("Orc infantry of group two must enter the fort"),
                Zone && Zone->Group == 2 && FMath::IsNearlyEqual(Zone->X, Fort.center.x) && Zone->Y == Fort.center.y);
        }
    }
    return !HasAnyErrors();
}
#endif
