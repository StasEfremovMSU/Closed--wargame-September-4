#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Layout/Children.h"
#include "Misc/ScopeExit.h"
#include "RegimentGameModules.h"
#include "RegimentHistoricalCampaign.h"
#include "RegimentMissionTutorial.h"
#include "RegimentUiText.h"
#include "SRegimentMissionHud.h"
#include "SRegimentSignIn.h"
#include "Widgets/Input/SButton.h"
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

TSharedPtr<SButton> FindVisibleButton(const TSharedRef<SWidget>& Widget, const FString& Caption)
{
    if (!Widget->GetVisibility().IsVisible())
        return nullptr;
    if (Widget->GetType() == FName(TEXT("SButton")) && HasCaption(Widget, Caption, true))
        return StaticCastSharedRef<SButton>(Widget);
    if (auto* Children = Widget->GetChildren())
        for (int32 Index = 0; Index < Children->Num(); ++Index)
            if (auto Button = FindVisibleButton(Children->GetChildAt(Index), Caption))
                return Button;
    return nullptr;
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
    TestFalse(TEXT("Packaged games use Russian with no language options"), RegimentUiText::IsEnglishRequested(TEXT("")));
    TestTrue(TEXT("Packaged games accept an explicit English language"),
        RegimentUiText::IsEnglishRequested(TEXT("-language=en")));
    TestTrue(TEXT("Packaged games accept a regional English culture"),
        RegimentUiText::IsEnglishRequested(TEXT("-culture=en-GB")));
    TestFalse(TEXT("An explicit Russian language overrides the English culture"),
        RegimentUiText::IsEnglishRequested(TEXT("-culture=en -language=ru")));

    auto& Internationalization = FInternationalization::Get();
    const FString OriginalLanguage = Internationalization.GetCurrentLanguage()->GetName();
    ON_SCOPE_EXIT { Internationalization.SetCurrentLanguage(OriginalLanguage); };
    if (!TestTrue(TEXT("Russian is available"), Internationalization.SetCurrentLanguage(TEXT("ru"))))
        return false;

    FMissionPreset Draft;
    if (!TestTrue(TEXT("Sengoku opens a historical scenario"), RegimentGameModules::OpenPlayable(TEXT("sengoku"), Draft)))
        return false;

    auto Hud = SNew(SRegimentMissionHud);
    const auto TerrainSelector = Hud->MakeTerrainSelector();
    Hud->SlatePrepass(1.f);
    const auto SignIn = SNew(SRegimentSignIn);
    for (const TCHAR* Caption : {TEXT("BANNERS OF REALMS"), TEXT("Wargames Realms: BOR"), TEXT("БОР · Знамёна миров"),
        TEXT("Командуй армией. Возглавь свой полк. Измени ход истории.")})
    {
        TestTrue(Caption, HasCaption(Hud, Caption, true) && HasCaption(SignIn, Caption, true));
    }
    TestTrue(TEXT("Russian sign-in uses a Russian account heading"), HasCaption(SignIn, TEXT("Вход в аккаунт"), true));
    TestFalse(TEXT("The Russian home screen no longer shows Arcane"), HasCaption(Hud, TEXT("Arcane"), true));
    TestTrue(TEXT("The main menu offers an exit action"), HasCaption(Hud, TEXT("Выйти")));
    TestTrue(TEXT("Individual battles have their own entry on the home screen"),
        HasCaption(Hud, TEXT("Каталог сражений"), true));
    TestFalse(TEXT("The home screen leaves era selection to the battle library"),
        HasCaption(Hud, TEXT("Античность"), true));
    Hud->ShowBattleLibrary();
    Hud->SlatePrepass(1.f);
    for (const TCHAR* Section : {TEXT("Античность"), TEXT("Средневековье"),
        TEXT("Эпоха пороха"), TEXT("Наполеоновские войны"), TEXT("Фэнтезийные сражения")})
        TestTrue(Section, HasCaption(Hud, Section, true));
    for (const auto& Module : RegimentGameModules::List())
        TestTrue(Module.Id, FindVisibleButton(Hud, Module.Name.ToString()).IsValid());
    if (TestTrue(TEXT("A regional English language is available"), Internationalization.SetCurrentLanguage(TEXT("en-GB"))))
    {
        const auto EnglishSignIn = SNew(SRegimentSignIn);
        const auto EnglishHud = SNew(SRegimentMissionHud);
        EnglishHud->SlatePrepass(1.f);
        TestTrue(TEXT("English sign-in and menu show the English motto"),
            HasCaption(EnglishSignIn, TEXT("Command an army. Lead your regiment. Change the course of history."), true) &&
            HasCaption(EnglishHud, TEXT("Command an army. Lead your regiment. Change the course of history."), true));
        TestTrue(TEXT("English sign-in has an English account heading"),
            HasCaption(EnglishSignIn, TEXT("Sign in to your account"), true));
        TestTrue(TEXT("The English home screen offers fantasy battles"),
            FindVisibleButton(EnglishHud, TEXT("Arcane")).IsValid());
        EnglishHud->ShowBattleLibrary();
        EnglishHud->SlatePrepass(1.f);
        for (const TCHAR* Section : {TEXT("Antiquity"), TEXT("Medieval"), TEXT("Gunpowder"),
            TEXT("Napoleonic"), TEXT("Arcane")})
            TestTrue(Section, HasCaption(EnglishHud, Section, true));
        EnglishHud->ShowTutorialMenu();
        EnglishHud->SlatePrepass(1.f);
        TestTrue(TEXT("English training displays an English heading and directions"),
            HasCaption(EnglishHud, TEXT("Training"), true) &&
            HasCaption(EnglishHud, TEXT("Choose a lesson to see which skills it covers."), true));
        EnglishHud->ShowCampaignMenu();
        EnglishHud->SlatePrepass(1.f);
        TestTrue(TEXT("English campaigns display an English heading and progression rules"),
            HasCaption(EnglishHud, TEXT("Campaigns"), true) &&
            HasCaption(EnglishHud, TEXT("Win to unlock the next battle. You can replay completed stages."), true));
    }
    Internationalization.SetCurrentLanguage(TEXT("ru"));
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
    const auto Lessons = RegimentMissionTutorial::Lessons();
    if (!TestTrue(TEXT("Both cavalry exercises are selectable in the academy"),
        Lessons.IsValidIndex(7) && FindVisibleButton(Hud, Lessons[1].Name.ToString()).IsValid() &&
        FindVisibleButton(Hud, Lessons[7].Name.ToString()).IsValid()))
        return false;
    Hud->SelectTutorial(7);
    Hud->SlatePrepass(1.f);
    TestTrue(TEXT("The charge exercise has its own briefing"),
        HasCaption(Hud, Lessons[7].Description.ToString(), true));
    Hud->LaunchTutorial();
    Hud->SelectTutorial(1);
    Hud->LaunchTutorial();
    TestTrue(TEXT("Launching the charge lesson leaves the reserve lesson available"),
        TutorialLaunches.Num() == 3 && TutorialLaunches[1] == ERegimentTutorial::Charge &&
        TutorialLaunches[2] == ERegimentTutorial::Cavalry);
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
    Hud->SlatePrepass(1.f);
    TestTrue(TEXT("The historical briefing presents a plan and an oblique panorama"),
        HasCaption(Hud, TEXT("План поля"), true) && HasCaption(Hud, TEXT("Панорама позиций"), true));
    TestFalse(TEXT("The historical plates replace the two default map views"),
        HasCaption(Hud, TEXT("Стартовая расстановка"), true));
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

    TOptional<FMissionPreset> TerrainPreview;
    Hud->OnTerrainChanged = [&TerrainPreview](const FMissionPreset& Preview) { TerrainPreview = Preview; };
    Hud->SetModuleContext(TEXT("sengoku"), Draft);
    Hud->PreviewScenario(*Alternate);
    Hud->BriefingCopyName->SetText(FText::FromString(TEXT("Scenario Flow ") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    Hud->SavePresetCopy(true);
    TestTrue(TEXT("The copy action opens the custom battlefield editor"), Hud->SetupStep == EStep::Battlefield);
    TestTrue(TEXT("Creating a copy uses the previewed scenario"), Hud->Draft.Terrain == HistoricalTerrain);
    const auto CopyId = Hud->Draft.EditableCopyId;
    TestTrue(TEXT("The battlefield preview receives the saved draft identity when a historical briefing is copied"),
        CopyId.IsValid() && TerrainPreview && TerrainPreview->EditableCopyId == CopyId &&
        !TerrainPreview->Id.IsValid() && TerrainPreview->Terrain == HistoricalTerrain);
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
        Hud->SlatePrepass(1.f);
        TestFalse(TEXT("The historical plates do not persist on an edited copy"),
            HasCaption(Hud, TEXT("Панорама позиций"), true));
        Hud->SetSetupStep(EStep::Deployment);
        TestTrue(TEXT("Opening deployment immediately previews the editable copy"), Hud->DeploymentPreview.IsSet());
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
    Hud->ShowModuleMenu();
    Hud->OnSelectModule = [&Hud](const FString& Id)
    {
        FMissionPreset Starter;
        if (RegimentGameModules::OpenPlayable(Id, Starter))
            Hud->SetModuleContext(Id, Starter);
    };
    Hud->SlatePrepass(1.f);
    const auto FantasyButton = FindVisibleButton(Hud, TEXT("Фэнтези"));
    if (TestNotNull(TEXT("The main menu offers a dedicated fantasy entry"), FantasyButton.Get()))
    {
        TestTrue(TEXT("The fantasy entry describes battles with magic"),
            HasCaption(FantasyButton.ToSharedRef(), TEXT("Сражения с магией"), true));
        FantasyButton->SimulateClick();
    }
    TestTrue(TEXT("The fantasy entry opens its own scenario catalogue"),
        Hud->ModuleId == MagicalMedievalEraId && Hud->SetupStep == EStep::Scenario);
    Hud->ShowModuleMenu();
    Hud->SlatePrepass(1.f);
    const auto StaffButton = FindVisibleButton(Hud, TEXT("Открыть редактор"));
    if (TestNotNull(TEXT("The main menu exposes the staff editor"), StaffButton.Get()))
        StaffButton->SimulateClick();
    TestTrue(TEXT("The home action opens the editable custom scenario at deployment"),
        Hud->SetupStep == EStep::Deployment && !Hud->Draft.IsReadOnly() &&
        Hud->DeploymentPreview && !Hud->DeploymentPreview->Spawns.IsEmpty());
    TestEqual(TEXT("A new custom battle starts with recruitable magical factions"),
        Hud->Draft.Era.Id, FString(MagicalMedievalEraId));
    Hud->SetSetupStep(EStep::Armies);
    Hud->SlatePrepass(1.f);
    TestTrue(TEXT("The custom battlefield exposes factions and individual recruits in Armies"),
        HasCaption(Hud, TEXT("Фракция синих"), true) && HasCaption(Hud, TEXT("Фракция оранжевых"), true) &&
        HasCaption(Hud, TEXT("Добавить героя, монстра или мага"), true));
    TestTrue(TEXT("The mixed infantry columns identify the roles directly"),
        HasCaption(Hud, TEXT("Мечники"), true) && HasCaption(Hud, TEXT("Копейщики"), true));
    TestTrue(TEXT("Both magical factions can be selected in the home editor"),
        HasCaption(Hud->MakeFactionMenu(true), TEXT("Племена Круга Глины")) &&
        HasCaption(Hud->MakeFactionMenu(false), TEXT("Эльфийские дома Межекроны")));
    Hud->ChooseFaction(true, TEXT("orcs"));
    Hud->ChooseFaction(false, TEXT("elves"));
    const auto MagicEra = Hud->Draft.Era;
    TestTrue(TEXT("Faction changes edit the battle draft on either side"),
        MagicEra.BlueFaction == TEXT("orcs") && MagicEra.OrangeFaction == TEXT("elves"));
    const auto OrcTroops = Hud->MakeRosterProfileMenu(0);
    TestTrue(TEXT("The editor includes the chosen faction's archers and siege beasts"),
        HasCaption(OrcTroops, TEXT("Стрелки Яровых оврагов")) &&
        HasCaption(OrcTroops, TEXT("Осадный ящер орков")));
    const auto MixedOrcs = Hud->Draft.Roster[0];
    Hud->Draft.Roster[0].FormationFiles = 6;
    Hud->Draft.Roster[0].bCavalry = true;
    Hud->Draft.Roster[0].bStartInWedge = true;
    Hud->ChoosePlatform(0, battle::BattlePlatform::Catapult, battle::FieldGunClass::Heavy);
    const auto& SiegeBeast = Hud->Draft.Roster[0];
    TestTrue(TEXT("Replacing a cavalry formation with an Orc siege beast clears its deployment stance"),
        SiegeBeast.Platform == battle::BattlePlatform::Catapult && SiegeBeast.PlatformCount == 1 &&
        SiegeBeast.FormationFiles == 0 && !SiegeBeast.bStartInWedge && !SiegeBeast.bCavalry);
    Hud->Draft.Roster[0] = MixedOrcs;
    TestTrue(TEXT("Orc swordsmen are exposed as a named option"), HasCaption(OrcTroops, TEXT("Рубаки Красной глины")));
    Hud->ChooseInfantryProfile(0, TEXT("orc_swords"));
    TestEqual(TEXT("Recruiting named swordsmen updates the playable roster"), Hud->Draft.Roster[0].InfantryProfile,
        FString(TEXT("orc_swords")));
    TestTrue(TEXT("The army step offers both historical and magical rules"),
        HasCaption(Hud->MakeStaffEraMenu(), TEXT("Япония эпохи Сэнгоку")) &&
        HasCaption(Hud->MakeStaffEraMenu(), TEXT("Фэнтезийные сражения")));
    const auto BeforeEraChange = Hud->Draft.Roster[0];
    Hud->ChooseStaffEra(TEXT("sengoku"));
    TestTrue(TEXT("Changing the army era keeps the map and returns to a usable army editor"),
        Hud->SetupStep == EStep::Armies && Hud->ModuleId.IsEmpty() && Hud->Draft.Era.Id == TEXT("sengoku") &&
        Hud->Draft.Roster[0].StartX == BeforeEraChange.StartX);
    Hud->ChooseStaffEra(MagicalMedievalEraId);
    TestTrue(TEXT("Returning to the first era restores the configured factions"),
        Hud->Draft.Era.BlueFaction == MagicEra.BlueFaction && Hud->Draft.Era.OrangeFaction == MagicEra.OrangeFaction &&
        Hud->Draft.Roster[0].InfantryProfile == TEXT("orc_swords"));
    Hud->SetSetupStep(EStep::Deployment);
    Hud->SlatePrepass(1.f);
    TestTrue(TEXT("Deployment provides immediate access to the named save action"),
        HasCaption(Hud, TEXT("Сохранить копию"), true));
    Hud->SetSetupStep(EStep::Battlefield);
    const auto OriginalField = Hud->Draft.Field;
    Hud->Draft.bDirectDeployment = false;
    Hud->Draft.PaintedTerrain.Add({OriginalField.HalfWidth() - 12.f, -8.f,
        OriginalField.HalfWidth() - 3.f, 8.f, false, battle::TerrainFeature::Forest});
    auto CroppingField = OriginalField;
    CroppingField.width_m -= 40;
    Hud->ChooseFieldSize(CroppingField);
    TestTrue(TEXT("Shrinking the battlefield preserves terrain that would be cropped"),
        Hud->Draft.Field == OriginalField && Hud->Draft.PaintedTerrain.Num() == 1 && Hud->bPresetError);
    TerrainPreview.Reset();
    Hud->ChooseTerrain(battle::MarchTerrain::Hill);
    TestTrue(TEXT("The battlefield preview receives current paint when the base map changes"),
        TerrainPreview && TerrainPreview->Terrain == battle::MarchTerrain::Hill &&
        TerrainPreview->PaintedTerrain == Hud->Draft.PaintedTerrain);
    TestTrue(TEXT("Changing the base map keeps the painted area"),
        Hud->Draft.Terrain == battle::MarchTerrain::Hill && Hud->Draft.PaintedTerrain.Num() == 1);
    Hud->SetSetupStep(EStep::Deployment);
    TestTrue(TEXT("Returning to deployment previews the current field"), Hud->DeploymentPreview.IsSet());
    Hud->PresetName->SetText(FText::FromString(TEXT("Staff Map ") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    const uint64 BeforeSaveRevision = Hud->StaffMapDraftRevision;
    Hud->SavePresetCopy();
    const auto StaffCopyId = Hud->Draft.EditableCopyId;
    if (TestTrue(TEXT("Saving at deployment creates a selectable scenario"), StaffCopyId.IsValid()))
    {
        TestEqual(TEXT("Saving preserves the map undo history"), Hud->StaffMapDraftRevision, BeforeSaveRevision);
        const auto PresetDirectory = RegimentMissionPresets::Directory();
        FMissionPreset Reloaded;
        FText Error;
        const bool bLoaded = RegimentMissionPresets::Load(PresetDirectory, StaffCopyId, Reloaded, Error);
        TestTrue(TEXT("The saved scenario retains the drawn area and starts in battle"),
            bLoaded && Reloaded.StartsInBattle() && Reloaded.PaintedTerrain == Hud->Draft.PaintedTerrain);
        const auto* SavedOption = Hud->ScenarioOptions.FindByPredicate([StaffCopyId](const FMissionPresetListItem& Option)
        {
            return Option.Id == StaffCopyId;
        });
        if (TestNotNull(TEXT("The home editor lists saved copies with a chosen era"), SavedOption))
        {
            Hud->SetPreset(Custom);
            Hud->SetSetupStep(EStep::Scenario);
            Hud->PreviewScenario(*SavedOption);
            Hud->AdvanceSetup();
            TestTrue(TEXT("Reopening a copy restores its era, factions and drawn map"),
                Hud->Draft.Era.Id == MagicalMedievalEraId && Hud->Draft.Era.BlueFaction == MagicEra.BlueFaction &&
                Hud->Draft.Era.OrangeFaction == MagicEra.OrangeFaction &&
                Hud->Draft.Roster[0].InfantryProfile == TEXT("orc_swords") &&
                Hud->Draft.PaintedTerrain == Reloaded.PaintedTerrain);
        }
        IFileManager::Get().Delete(*(PresetDirectory / (StaffCopyId.ToString(EGuidFormats::Digits) + TEXT(".json"))));
    }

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
    TestTrue(TEXT("The campaign briefing presents the same pair of illustrations"),
        HasCaption(Hud, TEXT("План поля"), true) && HasCaption(Hud, TEXT("Панорама позиций"), true));
    TestFalse(TEXT("A campaign briefing hides the template and its dimensions"),
        HasCaption(Hud, TEXT("Шаблон карты"), true, true));
    TestEqual(TEXT("Viewing the stage never launches the mission"), Launches, 0);
    Hud->LaunchCampaignStage();
    TestEqual(TEXT("The launch action starts the selected campaign stage"), Launches, 1);

    Hud->ShowModuleMenu();
    Hud->SlatePrepass(1.f);
    if (const auto Editor = FindVisibleButton(Hud, TEXT("Открыть редактор")))
        Editor->SimulateClick();
    Hud->SlatePrepass(1.f);
    if (const auto Scenarios = FindVisibleButton(Hud, TEXT("1. Сценарий")))
        Scenarios->SimulateClick();
    Hud->SlatePrepass(1.f);

    const FGuid Issus(0x458A83AA, 0x2AFE423F, 0x8A6DE3E1, 0x7F556DBC);
    FMissionPreset Original;
    if (!TestTrue(TEXT("Issus has an original built-in template"), RegimentMissionPresets::LoadBuiltIn(Issus, Original)))
        return false;
    const auto Template = FindVisibleButton(Hud->ScenarioList.ToSharedRef(), Original.Name);
    if (!TestNotNull(TEXT("The staff editor offers Issus on the scenario step"), Template.Get()))
        return false;
    Template->SimulateClick();
    TestTrue(TEXT("Issus previews from the editor with its authored era and identity"),
        Hud->ModuleId.IsEmpty() && Hud->ScenarioPreview && Hud->PreviewId == Issus &&
        Hud->ScenarioPreview->IsReadOnly() && Hud->ScenarioPreview->Era.Id == TEXT("ancient") &&
        Hud->ScenarioPreview->HistoricalIdentity == Issus);

    Hud->SlatePrepass(1.f);
    const auto CreateCopy = FindVisibleButton(Hud, TEXT("Создать копию"));
    if (TestNotNull(TEXT("The Issus briefing offers a copy action"), CreateCopy.Get()))
    {
        Hud->BriefingCopyName->SetText(FText::FromString(TEXT("Staff Issus ") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
        CreateCopy->SimulateClick();
        const FGuid Saved = Hud->Draft.EditableCopyId;
        TestTrue(TEXT("Copying Issus opens the editable scenario on the authored battlefield"),
            Hud->SetupStep == EStep::Battlefield && Saved.IsValid() && !Hud->Draft.IsReadOnly() &&
            Hud->Draft.Terrain == Original.Terrain && Hud->Draft.Era.Id == Original.Era.Id);
        const auto* SavedOption = Hud->ScenarioOptions.FindByPredicate([Saved](const auto& Item) { return Item.Id == Saved; });
        const auto* OriginalOption = Hud->ScenarioOptions.FindByPredicate([Issus](const auto& Item) { return Item.Id == Issus; });
        TestTrue(TEXT("The editor identifies the new copy as current by its own ID"),
            SavedOption && Hud->IsCurrentScenario(*SavedOption) && OriginalOption && !Hud->IsCurrentScenario(*OriginalOption));
        if (Saved.IsValid())
            IFileManager::Get().Delete(*(RegimentMissionPresets::Directory() / (Saved.ToString(EGuidFormats::Digits) + TEXT(".json"))));
    }
    return !HasAnyErrors();
}
#endif
