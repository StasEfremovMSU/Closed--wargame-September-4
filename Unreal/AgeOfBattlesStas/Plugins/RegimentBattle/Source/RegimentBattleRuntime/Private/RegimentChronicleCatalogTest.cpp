#include "RegimentGameModules.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Algo/Count.h"
#include "Algo/Find.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentChronicleCatalogTest, "RegimentBattle.GameModules.MagicalMedievalChronicles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentChronicleCatalogTest::RunTest(const FString&)
{
    const FString Directory = FPaths::ProjectSavedDir() / TEXT("MagicalMedievalChroniclesTest");
    const auto Items = RegimentGameModules::PlayablePresets(MagicalMedievalEraId, Directory);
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
