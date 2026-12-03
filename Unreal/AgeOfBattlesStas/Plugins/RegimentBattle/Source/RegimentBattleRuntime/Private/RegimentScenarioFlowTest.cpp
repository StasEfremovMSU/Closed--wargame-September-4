#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "Layout/Children.h"
#include "RegimentGameModules.h"
#include "RegimentHistoricalCampaign.h"
#include "RegimentMissionTutorial.h"
#include "SRegimentMissionHud.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
bool HasCaption(const TSharedRef<SWidget>& Widget, const FString& Caption, bool bVisibleOnly = false, bool bContains = false)
{
    if (bVisibleOnly && !Widget->GetVisibility().IsVisible())
        return false;
    if (Widget->GetType() == FName(TEXT("STextBlock")))
    {
        const FString Text = StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString();
        if (bContains ? Text.Contains(Caption) : Text == Caption)
            return true;
    }
    if (auto* Children = Widget->GetChildren())
        for (int32 Index = 0; Index < Children->Num(); ++Index)
            if (HasCaption(Children->GetChildAt(Index), Caption, bVisibleOnly, bContains))
                return true;
    return false;
}

TSharedPtr<SSearchBox> FindSearchBox(const TSharedRef<SWidget>& Widget)
{
    if (Widget->GetType() == FName(TEXT("SSearchBox")))
        return StaticCastSharedRef<SSearchBox>(Widget);
    if (auto* Children = Widget->GetChildren())
        for (int32 Index = 0; Index < Children->Num(); ++Index)
            if (auto Search = FindSearchBox(Children->GetChildAt(Index)))
                return Search;
    return nullptr;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentScenarioFlowTest, "RegimentBattle.Presentation.ScenarioFlow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentScenarioFlowTest::RunTest(const FString&)
{
    FMissionPreset Draft;
    if (!TestTrue(TEXT("Sengoku opens a historical scenario"), RegimentGameModules::OpenPlayable(TEXT("sengoku"), Draft)))
        return false;

    auto Hud = SNew(SRegimentMissionHud);
    const auto TerrainSelector = Hud->MakeTerrainSelector();
    Hud->SlatePrepass(1.f);
    TestTrue(TEXT("The main menu offers an exit action"), HasCaption(Hud, TEXT("Выйти")));
    TestTrue(TEXT("Individual battles have their own entry on the home screen"),
        HasCaption(Hud, TEXT("Исторические битвы"), true));
    TestFalse(TEXT("The home screen leaves era selection to the battle library"),
        HasCaption(Hud, TEXT("Античность"), true));
    Hud->ShowBattleLibrary();
    Hud->SlatePrepass(1.f);
    TestTrue(TEXT("The battle library exposes the historical eras"), HasCaption(Hud, TEXT("Античность"), true));
    Hud->BackToMainMenu();
    TArray<ERegimentTutorial> TutorialLaunches;
    Hud->OnStartTutorial = [&TutorialLaunches](ERegimentTutorial Id) { TutorialLaunches.Add(Id); };
    Hud->ShowTutorialMenu();
    Hud->SelectTutorial(2);
    Hud->SlatePrepass(1.f);
    TestEqual(TEXT("Selecting a lesson never launches it"), TutorialLaunches.Num(), 0);
    TestTrue(TEXT("The selected lesson shows its instructions alongside the launch action"),
        HasCaption(Hud, RegimentMissionTutorial::Lessons()[2].Description.ToString(), true) &&
        HasCaption(Hud, TEXT("Начать урок"), true));
    Hud->LaunchTutorial();
    TestTrue(TEXT("The launch action starts the selected lesson"),
        TutorialLaunches.Num() == 1 && TutorialLaunches[0] == ERegimentTutorial::Artillery);
    Hud->BackToMainMenu();
    Hud->SetModuleContext(TEXT("sengoku"), Draft);
    Hud->SlatePrepass(1.f);
    TerrainSelector->SlatePrepass(1.f);
    using EStep = SRegimentMissionHud::ESetupStep;
    TestTrue(TEXT("Setup starts at scenario selection"), Hud->SetupStep == EStep::Scenario);
    TestTrue(TEXT("Scenario names are shown on the setup screen"), HasCaption(Hud, TEXT("Готовые сценарии")));
    TestTrue(TEXT("The catalogue has a visible era rail"), HasCaption(Hud, TEXT("Эпохи")));
    TestTrue(TEXT("Setup exposes the era troop catalogue"), HasCaption(Hud, TEXT("Войска эпохи"), true));
    const auto Troops = Hud->MakeEraTroopCatalogue();
    TestTrue(TEXT("Sengoku catalogue includes the named yari profile"),
        HasCaption(Troops, TEXT("Асигару с яри")));
    TestTrue(TEXT("An already constructed terrain list shows the current era's maps"),
        HasCaption(TerrainSelector, TEXT("Каванакадзима"), true));
    TestFalse(TEXT("The terrain list hides another era's additional maps"),
        HasCaption(TerrainSelector, TEXT("Аустерлиц"), true));

    const auto Options = RegimentGameModules::PlayablePresets(TEXT("sengoku"), RegimentMissionPresets::Directory());
    const auto* Alternate = Options.FindByPredicate([&](const FMissionPresetListItem& Item)
    {
        return Item.bBuiltIn && Item.bHistorical && Item.Name != Draft.Name;
    });
    if (!TestNotNull(TEXT("Another Sengoku historical scenario is available"), Alternate))
        return false;
    if (auto Search = FindSearchBox(Hud))
    {
        Search->SetText(FText::FromString(TEXT("   ") + Alternate->Name.ToLower() + TEXT("   ")));
        TestTrue(TEXT("Case-insensitive search preserves the matching row"),
            HasCaption(Hud->ScenarioList.ToSharedRef(), Alternate->Name));
        TestFalse(TEXT("Search filters out other scenarios"),
            HasCaption(Hud->ScenarioList.ToSharedRef(), Draft.Name));
        Search->SetText(FText::FromString(TEXT("несуществующая битва")));
        TestTrue(TEXT("No results has a recovery hint"),
            HasCaption(Hud->ScenarioList.ToSharedRef(), TEXT("Битвы не найдены. Измените поиск или фильтр.")));
        TestEqual(TEXT("Search never rewrites the active draft"), Hud->Draft.Name, Draft.Name);
        Hud->SetModuleContext(TEXT("sengoku"), Draft);
        TestTrue(TEXT("Entering a catalogue clears a previous search"),
            HasCaption(Hud->ScenarioList.ToSharedRef(), Draft.Name));
    }
    else
        AddError(TEXT("The scenario catalogue needs a search field."));
    Hud->PreviewScenario(*Alternate);
    TestEqual(TEXT("Preview preserves the active draft"), Hud->Draft.Name, Draft.Name);
    TestEqual(TEXT("Preview shows the selected scenario"), Hud->PreviewedPreset().Name, Alternate->Name);
    TestTrue(TEXT("Historical previews carry both terrain and opening geometry"),
        Hud->ScenarioBriefingMap.IsSet() && !Hud->ScenarioBriefingMap->Spawns.IsEmpty());
    TestTrue(TEXT("The historical briefing labels both map views"),
        HasCaption(Hud, TEXT("Местность")) && HasCaption(Hud, TEXT("Стартовая расстановка")));
    Hud->SetSetupStep(EStep::Launch);
    TestTrue(TEXT("Navigation cannot accidentally launch the old draft"), Hud->SetupStep == EStep::Scenario);

    Hud->SlatePrepass(1.f);
    TestTrue(TEXT("A ready scenario has a direct launch action"), HasCaption(Hud, TEXT("Начать битву"), true));
    TestTrue(TEXT("A ready scenario offers an editable copy directly"), HasCaption(Hud, TEXT("Создать копию"), true));
    TestFalse(TEXT("A historical preview hides wizard navigation"), HasCaption(Hud, TEXT("2. Карта и цель"), true));
    TestFalse(TEXT("A historical preview hides the template and its dimensions"),
        HasCaption(Hud, TEXT("Шаблон карты"), true, true));
    const auto HistoricalTerrain = Hud->PreviewedPreset().Terrain;
    const auto HistoricalIdentity = Hud->PreviewedPreset().HistoricalIdentity;
    TOptional<FMissionPreset> HistoricalLaunch;
    Hud->OnStart = [&HistoricalLaunch](const FMissionPreset& Preset) { HistoricalLaunch = Preset; };
    Hud->AdvanceSetup();
    TestTrue(TEXT("The primary action launches the selected scenario without entering the wizard"),
        Hud->SetupStep == EStep::Scenario && HistoricalLaunch && HistoricalLaunch->HistoricalIdentity == HistoricalIdentity &&
        HistoricalLaunch->StartsInBattle());
    Hud->ChooseTerrain(battle::MarchTerrain::OpenField);
    TestTrue(TEXT("An edit callback cannot change historical terrain"), Hud->Draft.Terrain == HistoricalTerrain);

    Hud->SetModuleContext(TEXT("sengoku"), Draft);
    Hud->PreviewScenario(*Alternate);
    Hud->BriefingCopyName->SetText(FText::FromString(TEXT("Scenario Flow ") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    Hud->SavePresetCopy(true);
    TestTrue(TEXT("The copy action opens the custom battlefield editor"), Hud->SetupStep == EStep::Battlefield);
    TestTrue(TEXT("Creating a copy uses the previewed scenario"), Hud->Draft.Terrain == HistoricalTerrain);
    const auto CopyId = Hud->Draft.EditableCopyId;
    if (TestTrue(TEXT("Saving a historical scenario creates an editable copy"), CopyId.IsValid()))
    {
        const auto PresetDirectory = RegimentMissionPresets::Directory();
        FMissionPreset Reloaded;
        FText Error;
        TestTrue(TEXT("The copy can be reloaded as a custom scenario"),
            RegimentMissionPresets::Load(PresetDirectory, CopyId, Reloaded, Error) && !Reloaded.IsReadOnly());
        IFileManager::Get().Delete(*(PresetDirectory / (CopyId.ToString(EGuidFormats::Digits) + TEXT(".json"))));
        TestFalse(TEXT("The copy drops the historical identity and read-only state"), Hud->Draft.IsReadOnly());
        FMissionPreset Original;
        TestTrue(TEXT("The built-in remains read-only"), RegimentMissionPresets::LoadBuiltIn(HistoricalIdentity, Original) &&
            Original.IsReadOnly() && Original.Terrain == HistoricalTerrain);
        const float InitialWidth = Hud->Draft.Field.width_m;
        auto Field = Hud->Draft.Field;
        Field.width_m += 20.f;
        Hud->ChooseFieldSize(Field);
        Hud->SetSetupStep(EStep::Scenario);
        TestTrue(TEXT("Returning to the briefing refreshes the edited copy"),
            Hud->ScenarioBriefingMap && Hud->ScenarioBriefingMap->Field.width_m == InitialWidth + 20.f);
        Hud->SetSetupStep(EStep::Deployment);
        TestFalse(TEXT("Opening the deployment editor is lazy"), Hud->DeploymentPreview.IsSet());
        Hud->RefreshDeploymentPreview();
        TestTrue(TEXT("The deployment editor previews the editable copy"), Hud->DeploymentPreview.IsSet());
        Hud->Draft.Roster[0].StartX = 5000.f;
        Hud->ClearPresetNotice();
        TestFalse(TEXT("Editing invalidates the old preview snapshot"), Hud->DeploymentPreview.IsSet());
        Hud->RefreshDeploymentPreview();
        TestFalse(TEXT("An invalid new draft does not reuse old map geometry"), Hud->DeploymentPreview.IsSet());
        TestTrue(TEXT("The deployment step names the invalid coordinate"),
            Hud->DeploymentReport.ToString().Contains(TEXT("regiments[0].start_x")));
    }

    FMissionPreset Custom;
    if (!TestTrue(TEXT("The custom scenario is available"), RegimentGameModules::OpenPlayable(FStringView{}, Custom)))
        return false;
    Hud->SetModuleContext(FString(), Custom);
    Hud->SetSetupStep(EStep::Launch);
    Hud->SlatePrepass(1.f);
    TestTrue(TEXT("Starting mode is on its own step"), HasCaption(Hud, TEXT("Способ начала")));

    TArray<bool> StartsOnPositions;
    Hud->OnStart = [&StartsOnPositions](const FMissionPreset& Preset)
    {
        StartsOnPositions.Add(Preset.StartsInBattle());
    };
    Hud->SetPreset(Custom);
    Hud->Draft.bDirectDeployment = false;
    Hud->AdvanceSetup();
    Hud->Draft.bDirectDeployment = true;
    Hud->AdvanceSetup();
    TestEqual(TEXT("Both launch modes produce a valid preset"), StartsOnPositions.Num(), 2);
    if (StartsOnPositions.Num() == 2)
    {
        TestFalse(TEXT("March starts the detection phase"), StartsOnPositions[0]);
        TestTrue(TEXT("Direct opening starts on the chosen positions"), StartsOnPositions[1]);
    }

    Hud->SetModuleContext(TEXT("sengoku"), Draft);
    TOptional<FMissionPreset> Archived;
    Hud->OnReturnToModules = [&Hud, &Archived](const FMissionPreset& Preset)
    {
        Archived = Preset;
        Hud->SetStatus(EMissionHudStage::Modules, 0);
    };
    Hud->OnSelectModule = [&Hud](const FString& Id)
    {
        FMissionPreset AnotherEra;
        if (RegimentGameModules::OpenPlayable(Id, AnotherEra))
            Hud->SetModuleContext(Id, AnotherEra);
    };
    Hud->Draft.bDirectDeployment = false;
    Hud->ChangeScenarioSearch(FText::FromString(TEXT("Сэкигахара")));
    Hud->SwitchScenarioEra(TEXT("napoleonic"));
    TerrainSelector->SlatePrepass(1.f);
    TestEqual(TEXT("The atlas rail switches to the chosen era"), Hud->ModuleId, FString(TEXT("napoleonic")));
    const auto Artillery = Hud->MakeEraTroopCatalogue();
    TestTrue(TEXT("Light and heavy field guns have actual separate catalogue rows"),
        HasCaption(Artillery, TEXT("6-фунтовая конная пушка")) && HasCaption(Artillery, TEXT("12-фунтовая пушка")));
    const auto FrenchRoster = Hud->MakeRosterTable(0);
    TestTrue(TEXT("Napoleonic counts use actual troop types"),
        HasCaption(FrenchRoster, TEXT("Гренадеры"), true) && HasCaption(FrenchRoster, TEXT("Линейная пехота"), true) &&
        HasCaption(FrenchRoster, TEXT("Стрелки"), true));
    TestFalse(TEXT("Napoleonic counts are not grouped by bayonets"), HasCaption(FrenchRoster, TEXT("Штыки"), true));
    FMissionPreset Prussian = Hud->Draft;
    Prussian.Era.BlueFaction = TEXT("prussia");
    Hud->SetPreset(Prussian);
    FrenchRoster->SlatePrepass(1.f);
    TestTrue(TEXT("Changing faction updates the real infantry category"),
        HasCaption(FrenchRoster, TEXT("Прусский ландвер"), true));
    TestFalse(TEXT("One count column never keeps the previous faction's label"),
        HasCaption(FrenchRoster, TEXT("Линейная пехота"), true));
    TestTrue(TEXT("Era switches archive the former draft before loading"), Archived.IsSet() &&
        Archived->Era.Id == TEXT("sengoku") && !Archived->bDirectDeployment);
    TestTrue(TEXT("The switched catalogue exposes the new era's opening battle"),
        HasCaption(Hud->ScenarioList.ToSharedRef(), Hud->Draft.Name));
    TestFalse(TEXT("The switched catalogue excludes prior-era scenarios"),
        HasCaption(Hud->ScenarioList.ToSharedRef(), Draft.Name));
    TestTrue(TEXT("Era switches update the terrain list in place"),
        HasCaption(TerrainSelector, TEXT("Аустерлиц"), true));
    int32 Launches = 0;
    Hud->OnCampaignUnlocked = [](int32, int32 Stage) { return Stage == 0; };
    Hud->OnStartCampaign = [&Launches](int32, int32) { ++Launches; };
    Hud->ShowCampaignMenu();
    Hud->PreviewCampaignStage(0, 1);
    TestFalse(TEXT("Locked campaign missions cannot be selected"), Hud->CampaignPreview.IsSet());
    Hud->PreviewCampaignStage(0, 0);
    TestTrue(TEXT("Opening a campaign stage presents its briefing first"),
        Hud->CampaignPreview.IsSet() && Hud->CampaignBriefingMap.IsSet());
    Hud->SlatePrepass(1.f);
    TestFalse(TEXT("A campaign briefing hides the template and its dimensions"),
        HasCaption(Hud, TEXT("Шаблон карты"), true, true));
    TestEqual(TEXT("Viewing the stage never launches the mission"), Launches, 0);
    Hud->LaunchCampaignStage();
    TestEqual(TEXT("The launch action starts the selected campaign stage"), Launches, 1);
    return true;
}
#endif
