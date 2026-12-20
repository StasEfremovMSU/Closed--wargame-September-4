#include "RegimentGameModules.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Algo/Count.h"
#include "Algo/Find.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "RegimentEraCatalog.h"
#include "RegimentHistoricalCampaign.h"
#include "RegimentMissionScenario.h"
#include "RegimentOfficerOrders.h"
#include "RegimentTacticalSpellTarget.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/Magic.h"
#include "battle/Officers.h"
#include "battle/Simulation.h"
#include "battle/Snapshot.h"

namespace
{
const FGuid Cannae(0xBD8E7423, 0xCDA541E0, 0xAD6DAF78, 0xD4C9F547);
const FGuid Zama(0x03BAE43F, 0x906A4969, 0xAD2D5FE8, 0x5C976925);
const FGuid Jena(0x33BC0C6F, 0x226A5081, 0x95759648, 0xC085EA58);
const FGuid AncientPlatforms(0x6C326E44, 0xB6484ABB, 0x893D83EE, 0xDB4F9D6F);
const FGuid Peipus(0x8E7D530F, 0x47E5433E, 0x92ED12CA, 0x13FD89C8);
const FGuid Stirling(0x0C79AE21, 0xF7BC42D8, 0x91DE32A5, 0x598C19E9);
const FGuid Hill(0xA16D79C4, 0xB2474F66, 0x98D7143E, 0x622FCE91);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGameModuleCatalogTest, "RegimentBattle.GameModules.Catalog",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentGameModuleCatalogTest::RunTest(const FString& Parameters)
{
    const auto Modules = RegimentGameModules::List();
    TestFalse(TEXT("The archived fantasy era is absent from module selection"),
        Modules.ContainsByPredicate([](const auto& Module) { return Module.Id == TEXT("fantasy"); }));
    const TCHAR* Ids[] = {
        TEXT("ancient"), TEXT("high_medieval"), TEXT("late_medieval"), TEXT("renaissance"),
        TEXT("sengoku"), TEXT("great_northern_war"), TEXT("napoleonic"), TEXT("magical_medieval"),
    };
    constexpr int32 FactionCounts[] = {13, 14, 11, 10, 8, 5, 9, 5};
    TestEqual(TEXT("The seven historical modules and the magic module appear"), Modules.Num(), int32(UE_ARRAY_COUNT(Ids)));
    for (int32 Index = 0; Index < FMath::Min(Modules.Num(), int32(UE_ARRAY_COUNT(Ids))); ++Index)
    {
        TestEqual(TEXT("Module order follows the documented catalog"), Modules[Index].Id, FString(Ids[Index]));
        TestTrue(FString(Ids[Index]) + TEXT(" opens from the module menu"), Modules[Index].bAvailable);
        TestEqual(FString(Ids[Index]) + TEXT(" exposes every agreed faction"), Modules[Index].FactionCount, FactionCounts[Index]);
    }

    FMissionPreset Preset;
    TestTrue(TEXT("Ancient starts its own authored battle"), RegimentGameModules::Open(TEXT("ancient"), Preset));
    TestEqual(TEXT("The Ancient opening keeps its module"), Preset.Era.Id, FString(TEXT("ancient")));
    TestTrue(TEXT("Medieval starts its own authored battle"), RegimentGameModules::Open(TEXT("high_medieval"), Preset));
    TestEqual(TEXT("The Medieval opening keeps its module"), Preset.Era.Id, FString(TEXT("high_medieval")));
    TestFalse(TEXT("The archived era cannot be opened by id"), RegimentGameModules::Open(TEXT("fantasy"), Preset));
    TestTrue(TEXT("The archived era has no playable preset list"),
        RegimentGameModules::Presets(TEXT("fantasy"), RegimentMissionPresets::Directory()).IsEmpty());
    TestFalse(TEXT("An unknown module cannot open"), RegimentGameModules::Open(TEXT("unknown"), Preset));
    TestEqual(TEXT("Failed opens leave the setup intact"), Preset.Era.Id, FString(TEXT("high_medieval")));
    TestTrue(TEXT("The generic path opens the independent default"), RegimentGameModules::Open({}, Preset));
    TestFalse(TEXT("The generic default has no era"), Preset.Era.IsSet());
    TestEqual(TEXT("The separate generic label"), RegimentGameModules::Name({}).ToString(), FString(TEXT("Полигон")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGameModuleScopeTest, "RegimentBattle.GameModules.Scope",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentGameModuleScopeTest::RunTest(const FString& Parameters)
{
    const FString Directory = FPaths::ProjectSavedDir() / (TEXT("ModuleScopeTest-") + FGuid::NewGuid().ToString());
    struct FSavedCopies
    {
        const FString& Directory;
        TArray<FGuid> Ids;
        ~FSavedCopies()
        {
            auto& Files = IFileManager::Get();
            for (FGuid Id : Ids)
                Files.Delete(*(Directory / (Id.ToString(EGuidFormats::Digits) + TEXT(".json"))));
            Files.DeleteDirectory(*Directory);
        }
    } Saves{Directory, {}};

    FText Error;
    const FStringView Ancient = TEXT("ancient");
    const FStringView Medieval = TEXT("high_medieval");
    const FStringView Scopes[] = {{}, Ancient, Medieval};
    for (const FStringView Scope : Scopes)
    {
        FMissionPreset Draft;
        FGuid Saved;
        const bool bOpened = Scope.Equals(Ancient)
            ? RegimentMissionPresets::LoadBuiltIn(Zama, Draft)
            : RegimentGameModules::Open(Scope, Draft);
        if (!TestTrue(TEXT("Opens a preset to make a saved copy"), bOpened))
            return false;
        Draft.Name = FString(TEXT("Saved copy ")) + FString(Scope) + TEXT(" generic-compatible");
        if (!TestTrue(TEXT("Saves a scoped copy"), RegimentMissionPresets::SaveCopy(Directory, Draft, Saved, Error)))
        {
            AddError(Error.ToString());
            return false;
        }
        Saves.Ids.Add(Saved);
    }

    const auto GenericMissions = RegimentGameModules::Presets({}, Directory);
    const auto AncientMissions = RegimentGameModules::Presets(Ancient, Directory);
    const auto MedievalMissions = RegimentGameModules::Presets(Medieval, Directory);
    const auto Find = [](const auto& Items, FGuid Id) {
        return Algo::FindBy(Items, Id, &FMissionPresetListItem::Id);
    };
    TestNotNull(TEXT("Legacy Stirling stays in the generic path"), Find(GenericMissions, Stirling));
    TestNull(TEXT("Ancient excludes Stirling"), Find(AncientMissions, Stirling));
    TestNull(TEXT("Medieval excludes Stirling"), Find(MedievalMissions, Stirling));
    TestNotNull(TEXT("Ancient includes Cannae"), Find(AncientMissions, Cannae));
    TestNull(TEXT("Ancient excludes the retired platform exercise"), Find(AncientMissions, AncientPlatforms));
    TestNull(TEXT("Medieval excludes the Ancient platform exercise"), Find(MedievalMissions, AncientPlatforms));
    TestNull(TEXT("Generic excludes the Ancient platform exercise"), Find(GenericMissions, AncientPlatforms));
    TestNotNull(TEXT("Medieval includes Peipus"), Find(MedievalMissions, Peipus));
    TestNull(TEXT("Ancient excludes Peipus"), Find(AncientMissions, Peipus));
    TestNull(TEXT("Medieval excludes Cannae"), Find(MedievalMissions, Cannae));
    TestNull(TEXT("Generic excludes Ancient history"), Find(GenericMissions, Cannae));
    TestNull(TEXT("Generic excludes Medieval history"), Find(GenericMissions, Peipus));
    TestTrue(TEXT("Unknown module has no preset menu"),
        RegimentGameModules::Presets(TEXT("unknown"), Directory).IsEmpty());

    const TArray<FMissionPresetListItem>* Lists[] = {&GenericMissions, &AncientMissions, &MedievalMissions};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Scopes); ++Index)
    {
        const auto& List = *Lists[Index];
        for (int32 Copy = 0; Copy < Saves.Ids.Num(); ++Copy)
            TestEqual(TEXT("Only the active scope's saved copy appears"), Find(List, Saves.Ids[Copy]) != nullptr, Copy == Index);
        const auto* Shared = Find(List, Hill);
        if (!TestNotNull(TEXT("The hill exercise appears in every scope"), Shared))
            return false;
        FMissionPreset Adapted;
        TestTrue(TEXT("The hill exercise loads in the active scope"),
            RegimentGameModules::Load(Scopes[Index], Directory, *Shared, Adapted, Error));
        TestTrue(TEXT("The shared exercise keeps its objective"), Adapted.Objective.Goal == EMissionGoal::HillHold);
        TestTrue(TEXT("The shared exercise uses the selected era"), Scopes[Index].Equals(Adapted.Era.Id));
        TestFalse(TEXT("Shared built-ins keep their read-only identity"), Adapted.EditableCopyId.IsValid());
    }

    const auto PlayableAncient = RegimentGameModules::PlayablePresets(Ancient, Directory);
    const auto* AncientCopy = Find(PlayableAncient, Saves.Ids[1]);
    TestNotNull(TEXT("A saved copy of a delisted battle remains visible"), AncientCopy);
    const auto* AncientHistory = Find(AncientMissions, Cannae);
    if (!AncientCopy || !AncientHistory)
        return false;
    FMissionPreset Kept;
    TestTrue(TEXT("An Ancient copy reloads unchanged"),
        RegimentGameModules::Load(Ancient, Directory, *AncientCopy, Kept, Error));
    TestEqual(TEXT("The saved identity survives matching scope load"), Kept.EditableCopyId, Saves.Ids[1]);
    TestFalse(TEXT("Foreign saved data cannot bypass the listing filter"),
        RegimentGameModules::Load(Medieval, Directory, *AncientCopy, Kept, Error));
    TestFalse(TEXT("Foreign built-in data cannot bypass the listing filter"),
        RegimentGameModules::Load(Medieval, Directory, *AncientHistory, Kept, Error));
    TestFalse(TEXT("Unknown scope cannot load even a correctly registered history item"),
        RegimentGameModules::Load(TEXT("unknown"), Directory, *AncientHistory, Kept, Error));
    TestFalse(TEXT("Failure yields an explanation"), Error.IsEmpty());
    TestEqual(TEXT("Failed cross-module loads preserve the current setup"), Kept.Era.Id, FString(Ancient));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentEraMissionPortfolioTest, "RegimentBattle.GameModules.EraMissionPortfolio",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentEraMissionPortfolioTest::RunTest(const FString&)
{
    const FString Directory = FPaths::ProjectSavedDir() / (TEXT("EraPortfolio-") + FGuid::NewGuid().ToString());
    for (const auto& Module : RegimentGameModules::List())
    {
        const auto* Era = RegimentEraCatalog::Find(Module.Id);
        if (!TestNotNull(*Module.Id, Era))
            continue;
        const auto Missions = RegimentGameModules::Presets(Module.Id, Directory);
        int32 AuthoredMissions = 0;
        for (const auto& Item : Missions)
        {
            if (!Item.bBuiltIn || Item.bSharedAcrossModules || Item.EraId != Module.Id)
                continue;
            ++AuthoredMissions;
            const FString Label = Module.Id + TEXT(" / ") + Item.Name;
            FMissionPreset Preset;
            FText Error;
            if (!TestTrue(Label + TEXT(" opens in this module"),
                    RegimentGameModules::Load(Module.Id, Directory, Item, Preset, Error)))
                continue;
            if (!TestTrue(Label + TEXT(" validates"), RegimentMissionPresets::Validate(Preset, Error)))
            {
                AddError(Error.ToString());
                continue;
            }
            const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field, Preset.FigureTarget);
            const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
            auto World = battle::CreateWorld(Scenario, 42);
            if (!TestTrue(Label + TEXT(" creates a BattleCore world"), bool(World)))
                continue;
            TestEqual(Label + TEXT(" uses its era discipline"), Scenario.rules.panic_fraction, Era->Rules.panic_fraction);
            if (Preset.FigureTarget < MissionMaxFigureTarget)
            {
                const auto Nav = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
                for (int32 Tick = 0; Tick < 40; ++Tick)
                    if (!TestTrue(Label + TEXT(" advances in real time"), bool(battle::Step(World.value, {}, {}, Nav))))
                        break;
            }
            if (Item.Id != Era->MissionId)
                continue;
            Preset.Name = TEXT("Проверка копии");
            FGuid Copy;
            if (TestTrue(Label + TEXT(" saves an edited copy"),
                    RegimentMissionPresets::SaveCopy(Directory, Preset, Copy, Error)))
            {
                const auto Copies = RegimentMissionPresets::ListForEra(Directory, Module.Id);
                TestNotNull(Label + TEXT(" lists the edited copy in its era"),
                    Algo::FindBy(Copies, Copy, &FMissionPresetListItem::Id));
                FMissionPreset Loaded;
                TestTrue(Label + TEXT(" reloads the edited copy"),
                    RegimentMissionPresets::Load(Directory, Copy, Loaded, Error));
                TestEqual(Label + TEXT(" keeps the era after saving"), Loaded.Era.Id, Module.Id);
                IFileManager::Get().Delete(*(Directory / (Copy.ToString(EGuidFormats::Digits) + TEXT(".json"))));
            }
        }
        TestTrue(Module.Id + TEXT(" has at least two era missions"), AuthoredMissions >= 2);
    }
    IFileManager::Get().DeleteDirectory(*Directory);
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPlayableHistoryTest, "RegimentBattle.GameModules.PlayableHistory",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPlayableHistoryTest::RunTest(const FString&)
{
    const FString Directory = FPaths::ProjectSavedDir() / TEXT("PlayableHistoryTest");
    const FGuid Issus(0x458A83AA, 0x2AFE423F, 0x8A6DE3E1, 0x7F556DBC);
    const FGuid FrenchAgincourt(0x56A27E2B, 0xAD0C4AAF, 0x9FCA2F98, 0x69C34DF2);
    const struct
    {
        const TCHAR* EraId;
        int32 MenuCount;
        FGuid Delisted;
        FGuid Opening;
        FGuid InEditor;
    } Cases[] = {
        {TEXT("ancient"), 8, Zama, Cannae, Issus},
        {TEXT("high_medieval"), 4, FGuid(0xE9487555, 0x480B53DD, 0xB55F05CE, 0xE1885F45), Peipus,
            FGuid(0x8DCBBD50, 0x057A5ECA, 0xBAE1A0A5, 0x8D94849D)}, // Bouvines
        {TEXT("late_medieval"), 5, FGuid(0x22E674A1, 0x6632562B, 0x9E4F1718, 0xE52E2859),
            FGuid(0x594814A7, 0x04264AB5, 0x91F9D5E8, 0xCF0E04E9), FrenchAgincourt},
        {TEXT("renaissance"), 2, FGuid(0xB1E062E2, 0x1CF65B29, 0xAF0A6401, 0x0823367B),
            FGuid(0x704AA980, 0xC0865695, 0x80FC7766, 0xDE9388EC),
            FGuid(0xF63E551F, 0x8B3152D3, 0x99681B39, 0x4B5F531A)}, // Rocroi
        {TEXT("sengoku"), 3, FGuid(0x6D7EE258, 0x07D4514B, 0x8F6C6E69, 0xA2C87431),
            FGuid(0x7A49D258, 0x5A5F42CE, 0xB72F85D7, 0x0E1600AD),
            FGuid(0xF65ECD8A, 0xB8845E6C, 0xACAEDA0D, 0xD1708EE2)}, // Kawanakajima
        {TEXT("great_northern_war"), 3, FGuid(0x2DB8DD75, 0x30105076, 0x9300FF90, 0x6C1C84DE),
            FGuid(0x655310A0, 0x48854A4A, 0xBDE3DE48, 0x9EE8DA84),
            FGuid(0x831D2E85, 0x792C5DFC, 0xAFBF95C9, 0x977A4114)}, // Fraustadt
        {TEXT("napoleonic"), 5, Jena, FGuid(0x7E801C0A, 0x1E9941BD, 0x983E0DFE, 0x4DC07B33), {}},
    };
    const FGuid Pavia(0x27C8FD9B, 0xAA5B4EA2, 0x8C65042B, 0xBAE21B60);
    FMissionPreset Retired;
    TestFalse(TEXT("The retired Pavia mission does not load by ID"), RegimentMissionPresets::LoadBuiltIn(Pavia, Retired));
    const auto Catalog = RegimentGameModules::Catalog();
    TestNull(TEXT("The retired Pavia mission does not appear in the historical catalogue"),
        Algo::FindBy(Catalog, Pavia, &FMissionPresetListItem::Id));
    const auto Custom = RegimentGameModules::PlayablePresets(FStringView{}, Directory);
    TestEqual(TEXT("The editor lists a custom battle, Stirling and six historical templates"), Custom.Num(), 8);
    const auto* Bridge = Algo::FindBy(Custom, Stirling, &FMissionPresetListItem::Id);
    TestTrue(TEXT("Stirling is still playable"), Bridge && Bridge->bHistorical);

    TSet<FGuid> HistoricalIds;
    TSet<FString> HistoricalNames;
    TSet<FString> HistoricalBriefings;
    for (const auto& Case : Cases)
    {
        const FString EraId(Case.EraId);
        FMissionPreset Startup;
        if (!TestTrue(EraId + TEXT(" opens through the game menu"), RegimentGameModules::OpenPlayable(EraId, Startup)))
            continue;
        TestEqual(EraId + TEXT(" opens its usual battle"), Startup.HistoricalIdentity, Case.Opening);
        TestTrue(EraId + TEXT(" opens at an authored historical scale"),
            Startup.FigureTarget > 0 && Startup.FigureTarget <= 7500);
        const auto Items = RegimentGameModules::PlayablePresets(EraId, Directory);
        TestNull(EraId + TEXT(" delists the selected battle"), Algo::FindBy(Items, Case.Delisted, &FMissionPresetListItem::Id));

        const auto LegacyItems = RegimentGameModules::Presets(EraId, Directory);
        const auto* LegacyItem = Algo::FindBy(LegacyItems, Case.Delisted, &FMissionPresetListItem::Id);
        TestTrue(EraId + TEXT(" keeps the historical entry in the underlying catalog"),
            LegacyItem && LegacyItem->bBuiltIn && LegacyItem->bHistorical);
        FMissionPreset Legacy;
        TestTrue(EraId + TEXT(" can load the delisted battle by ID"),
            RegimentMissionPresets::LoadBuiltIn(Case.Delisted, Legacy));
        TestEqual(EraId + TEXT(" keeps the delisted battle's historical identity"), Legacy.HistoricalIdentity, Case.Delisted);
        TestNull(EraId + TEXT(" keeps the previously delisted battle out of the editor"),
            Algo::FindBy(Custom, Case.Delisted, &FMissionPresetListItem::Id));
        if (LegacyItem)
        {
            FText Error;
            FMissionPreset Out;
            TestFalse(EraId + TEXT(" cannot open a previously delisted battle through the editor"),
                RegimentGameModules::LoadPlayable({}, Directory, *LegacyItem, Out, Error));
        }

        if (Case.InEditor.IsValid())
        {
            TestNull(EraId + TEXT(" moves its selected battle out of the individual menu"),
                Algo::FindBy(Items, Case.InEditor, &FMissionPresetListItem::Id));
            const auto* CatalogItem = Algo::FindBy(Catalog, Case.InEditor, &FMissionPresetListItem::Id);
            TestTrue(EraId + TEXT(" retains the original catalogue entry"),
                CatalogItem && CatalogItem->bBuiltIn && CatalogItem->bHistorical && CatalogItem->EraId == EraId);
            TestEqual(EraId + TEXT(" appears exactly once in the editor"),
                int32(Algo::CountIf(Custom, [&](const auto& Item) { return Item.Id == Case.InEditor; })), 1);
            if (const auto* Item = Algo::FindBy(Custom, Case.InEditor, &FMissionPresetListItem::Id))
            {
                FText Error;
                FMissionPreset Template;
                TestFalse(Item->Name + TEXT(" rejects a different playable era"),
                    RegimentGameModules::LoadPlayable(TEXT("magical_medieval"), Directory, *Item, Template, Error));
                TestFalse(Item->Name + TEXT(" retains the generic low-level module check"),
                    RegimentGameModules::Load({}, Directory, *Item, Template, Error));
                if (TestTrue(Item->Name + TEXT(" loads from the editor"),
                        RegimentGameModules::LoadPlayable({}, Directory, *Item, Template, Error)))
                {
                    TestTrue(Item->Name + TEXT(" retains its era, identity and read-only state"),
                        Template.Era.Id == EraId && Template.HistoricalIdentity == Case.InEditor && Template.IsReadOnly());
                    const FString CopyDirectory = Directory / FGuid::NewGuid().ToString();
                    Template.Name = TEXT("Test copy · ") + Template.Name;
                    FGuid CopyId;
                    if (TestTrue(Item->Name + TEXT(" can be saved as an editable copy"),
                            RegimentMissionPresets::SaveCopy(CopyDirectory, Template, CopyId, Error)))
                    {
                        const auto EraOptions = RegimentGameModules::PlayablePresets(EraId, CopyDirectory);
                        TestNotNull(Item->Name + TEXT(" keeps its saved copies in the matching era"),
                            Algo::FindBy(EraOptions, CopyId, &FMissionPresetListItem::Id));
                        FMissionPreset Copy;
                        TestTrue(Item->Name + TEXT(" reloads as an editable copy using its original era and terrain"),
                            RegimentMissionPresets::Load(CopyDirectory, CopyId, Copy, Error) &&
                            Copy.EditableCopyId == CopyId && !Copy.IsReadOnly() &&
                            Copy.Era.Id == EraId && Copy.Terrain == Template.Terrain);
                        IFileManager::Get().Delete(*(CopyDirectory / (CopyId.ToString(EGuidFormats::Digits) + TEXT(".json"))));
                    }
                    IFileManager::Get().DeleteDirectory(*CopyDirectory);
                }
            }
        }

        int32 ModuleHistoricalCount = 0;
        const auto* Range = Algo::FindBy(Items, AncientPlatforms, &FMissionPresetListItem::Id);
        TestNull(EraId + TEXT(" excludes the retired platform exercise"), Range);
        const auto* StressTest = Algo::FindBy(Items, MissionWaterlooStressId, &FMissionPresetListItem::Id);
        TestNull(EraId + TEXT(" excludes the Waterloo benchmark"), StressTest);
        for (const auto& Item : Items)
        {
            if (!Item.bBuiltIn)
                continue;
            if (!TestTrue(Item.Name + TEXT(" is a historical battle"), Item.bHistorical))
                continue;
            ++ModuleHistoricalCount;
            TestFalse(Item.Name + TEXT(" has a unique catalogue ID"), HistoricalIds.Contains(Item.Id));
            HistoricalIds.Add(Item.Id);
            FText Error;
            FMissionPreset Preset;
            if (!TestTrue(Item.Name + TEXT(" loads from the menu"),
                    RegimentGameModules::LoadPlayable(EraId, Directory, Item, Preset, Error)))
                continue;
            TestTrue(Item.Name + TEXT(" has an authored briefing and sources"),
                !Preset.Briefing.IsEmpty() && !Preset.Sources.IsEmpty());
            TestFalse(Item.Name + TEXT(" has a unique menu title"), HistoricalNames.Contains(Item.Name));
            TestFalse(Item.Name + TEXT(" has a unique briefing"), HistoricalBriefings.Contains(Preset.Briefing));
            HistoricalNames.Add(Item.Name);
            HistoricalBriefings.Add(Preset.Briefing);
            TestTrue(Item.Name + TEXT(" opens at authored positions"), Preset.StartsInBattle());
            TestTrue(Item.Name + TEXT(" allows at least eight minutes"), Preset.Objective.TimeLimitSeconds >= 480);
            TestTrue(Item.Name + TEXT(" opens read-only"), Preset.IsReadOnly());
            const auto Opening = MakeMissionOpening(Preset);
            const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
            const int32 FigureBudget = Item.Id == MissionPalaepaphosId
                ? MissionFigureCount(Preset.Roster, true) : Preset.FigureTarget;
            TestTrue(Item.Name + TEXT(" declares a playable historical scale"),
                FigureBudget > 0 && FigureBudget <= 7500);
            const auto FirstPost = std::ranges::find(Scenario.regiments, true, &battle::RegimentSpec::wall_detachment);
            const int32 FieldFigures = int32(std::ranges::count_if(Scenario.units, [&](const auto& Unit)
            {
                return FirstPost == Scenario.regiments.end() || Unit.regiment < FirstPost->id;
            }));
            TestEqual(Item.Name + TEXT(" deploys its authored field figure budget"), FieldFigures, FigureBudget);
            const int32 EnabledRegiments = Algo::CountIf(Preset.Roster, [](const auto& Entry) { return Entry.bEnabled; });
            TestEqual(Item.Name + TEXT(" deploys every enabled field regiment"),
                int32(FirstPost - Scenario.regiments.begin()), EnabledRegiments);
            if (Preset.Objective.Goal != EMissionGoal::Eliminate)
                TestTrue(Item.Name + TEXT(" has a tactical objective"), Scenario.objective.has_value());
            TestTrue(Item.Name + TEXT(" starts with valid forces"), bool(battle::CreateWorld(Scenario, 42)));
        }
        TestEqual(EraId + TEXT(" lists the expected number of historical battles"), ModuleHistoricalCount, Case.MenuCount);
    }

    TSet<FGuid> RetainedCampaignStages;
    for (const auto& Campaign : RegimentHistoricalCampaign::Catalog())
        for (const auto& Stage : Campaign.Stages)
        {
            if (Stage.MissionId == Jena || Stage.MissionId == Issus || Stage.MissionId == FrenchAgincourt)
                RetainedCampaignStages.Add(Stage.MissionId);
            else
                TestTrue(Stage.Label.ToString() + TEXT(" remains listed for individual play"),
                    HistoricalIds.Contains(Stage.MissionId));
        }
    TestTrue(TEXT("Jena, Issus and French Agincourt are still available through their campaigns"),
        RetainedCampaignStages.Contains(Jena) && RetainedCampaignStages.Contains(Issus) &&
        RetainedCampaignStages.Contains(FrenchAgincourt));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentNapoleonicTacticsTest, "RegimentBattle.GameModules.NapoleonicTactics",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentNapoleonicTacticsTest::RunTest(const FString&)
{
    const FStringView Scope = TEXT("napoleonic");
    const FString Directory = FPaths::ProjectSavedDir() / TEXT("NapoleonicTacticsTest");
    const auto* Era = RegimentEraCatalog::Find(Scope);
    if (!TestNotNull(TEXT("Napoleonic rules are available"), Era))
        return false;
    const FGuid Waterloo(0x7E801C0A, 0x1E9941BD, 0x983E0DFE, 0x4DC07B33);
    const auto Missions = RegimentGameModules::Presets(Scope, Directory);
    for (const auto Id : {Era->MissionId, Waterloo})
    {
        const auto* Item = Algo::FindBy(Missions, Id, &FMissionPresetListItem::Id);
        if (!TestNotNull(TEXT("Napoleonic mission is listed"), Item))
            continue;
        FText Error;
        FMissionPreset Preset;
        if (!TestTrue(Item->Name + TEXT(" loads"), RegimentGameModules::Load(Scope, Directory, *Item, Preset, Error)))
            continue;
        const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field, Preset.FigureTarget);
        const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
        auto Result = battle::CreateWorld(Scenario, 42);
        if (!TestTrue(Item->Name + TEXT(" creates a world"), bool(Result)))
            continue;
        auto& World = Result.value;
        const auto Navigation = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
        const auto& Attackers = *battle::FindRegiment(World, {1});
        const auto Origin = Attackers.pose;
        if (Id == Waterloo)
        {
            TestEqual(TEXT("Waterloo has eighteen formations per side"), int32(World.regiments.size()), 36);
            TestTrue(TEXT("Crest orders stay at ground-level coordinates"),
                Scenario.objective && Scenario.objective->center.x > 50.f &&
                Scenario.objective->center.z == 0.f);
            TestEqual(TEXT("Waterloo has 7,500 figures"), int32(World.units.size()), 7500);
            TestFalse(TEXT("French central assault starts in column"), battle::IsLinearFiringLine(Attackers));
            TestTrue(TEXT("French flank starts in line"), battle::IsLinearFiringLine(*battle::FindRegiment(World, {2})));
            const auto& BritishFront = *battle::FindRegiment(World, {MissionRegimentsPerTeam + 1});
            const auto& BritishReserve = *battle::FindRegiment(World, {MissionRegimentsPerTeam + 4});
            TestTrue(TEXT("Both British echelons start in line"),
                battle::IsLinearFiringLine(BritishFront) && battle::IsLinearFiringLine(BritishReserve));
            TestTrue(TEXT("British second line deploys separately"), BritishReserve.pose.position.x > BritishFront.pose.position.x + 15.f);
        }
        float ColumnAdvance = 0.f;
        bool bColumnReachedMelee = false;
        int32 LineShots = 0;
        int32 AssaultShots = 0;
        int32 GunShots = 0;
        int32 GunHits = 0;
        int32 GunKills = 0;
        const int32 MaxTicks = Id == Waterloo ? 900 : 3000;
        for (int32 Tick = 0; Tick < MaxTicks && World.outcome == battle::BattleOutcome::Running; ++Tick)
        {
            if (!TestTrue(Item->Name + TEXT(" advances"), bool(battle::Step(World, {}, {}, Navigation))))
                break;
            const bool bInColumn = !battle::IsLinearFiringLine(Attackers);
            const bool bColumnAttack = bInColumn && Attackers.ai_action == battle::OrderType::Attack;
            if (bColumnAttack || (Id == Waterloo && bInColumn && Attackers.ai_action == battle::OrderType::MoveTo))
                ColumnAdvance = FMath::Max(ColumnAdvance,
                    battle::Dot(Attackers.pose.position - Origin.position, battle::Forward(Origin.yaw)));
            for (const auto& Event : World.events)
            {
                const auto* Source = battle::FindUnit(World, Event.source);
                if (Source && Source->platform == battle::BattlePlatform::FieldGun)
                {
                    GunShots += Event.kind == battle::EventKind::AttackLaunched;
                    GunHits += Event.kind == battle::EventKind::Hit;
                    GunKills += Event.kind == battle::EventKind::Died;
                }
                if (Event.kind != battle::EventKind::AttackLaunched)
                    continue;
                bColumnReachedMelee |= bColumnAttack && Event.regiment == Attackers.id && !Event.projectile;
                AssaultShots += bColumnAttack && Event.regiment == Attackers.id && Event.projectile &&
                    Source && Source->alive && !Source->skirmisher;
                if (!Event.projectile || !Source || Source->ranged_weapon != battle::RangedWeapon::Musket ||
                    Source->skirmisher)
                    continue;
                const auto* Regiment = battle::FindRegiment(World, Event.regiment);
                if (!Regiment)
                    continue;
                if (battle::IsLinearFiringLine(*Regiment) && Source->slot_index < Regiment->formation.columns)
                    ++LineShots;
            }
            if (Id == Waterloo && LineShots > 0 && ColumnAdvance > 20.f && GunKills > 0)
                break;
        }
        AddInfo(FString::Printf(TEXT("%s: firing line shots %d, assault column shots %d, column advanced %.1f m, melee %d"),
            *Item->Name, LineShots, AssaultShots, ColumnAdvance, bColumnReachedMelee));
        AddInfo(FString::Printf(TEXT("%s: field gun shots %d, hits %d, kills %d"),
            *Item->Name, GunShots, GunHits, GunKills));
        TestTrue(Item->Name + TEXT(" uses a firing line"), LineShots > 0);
        TestEqual(Item->Name + TEXT(" holds fire in the assault column"), AssaultShots, 0);
        TestTrue(Item->Name + TEXT(" advances its blue assault column across the field"), ColumnAdvance > 20.f);
        if (Id == Era->MissionId)
            TestTrue(Item->Name + TEXT(" the blue assault column reaches melee on the open field"),
                bColumnReachedMelee);
        TestTrue(Item->Name + TEXT(" field artillery causes actual casualties"),
            GunHits > 0 && GunKills > 0);
    }
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicMissionsTest, "RegimentBattle.GameModules.MagicalMedieval",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicMissionsTest::RunTest(const FString&)
{
    constexpr auto EraId = TEXT("magical_medieval");
    const auto* Era = RegimentEraCatalog::Find(EraId);
    if (!TestNotNull(TEXT("The magical medieval catalog loads"), Era))
        return false;
    TestNotNull(TEXT("Bansrot is selectable"), RegimentEraCatalog::FindFaction(*Era, TEXT("bansrot")));
    struct FRosterSize
    {
        const TCHAR* FactionId;
        int32 InfantryCount;
    };
    const FRosterSize Rosters[] = {
        {TEXT("humans"), 14}, {TEXT("orcs"), 5}, {TEXT("elves"), 5}, {TEXT("undead"), 7},
    };
    for (const auto& Roster : Rosters)
    {
        const auto* Faction = RegimentEraCatalog::FindFaction(*Era, Roster.FactionId);
        if (!TestNotNull(Roster.FactionId, Faction))
            continue;
        TestEqual(FString(Roster.FactionId) + TEXT(" has its own infantry roster"),
            Faction->InfantryProfiles.Num(), Roster.InfantryCount);
        using School = battle::MagicSchool;
        TArray<School> Schools;
        const FStringView Id(Roster.FactionId);
        if (Id == TEXT("humans"))
            Schools = {School::Fire, School::Nature, School::Air, School::Water, School::Illusion};
        else if (Id == TEXT("orcs"))
            Schools = {School::Wolf, School::Tiger, School::Aurochs};
        else if (Id == TEXT("undead"))
            Schools = {School::Grave};
        else if (Id == TEXT("elves"))
            Schools = {School::Time};
        TestTrue(FString(Roster.FactionId) + TEXT(" has its book schools"), Faction->MagicSchools == Schools);
        if (Id == TEXT("orcs"))
            for (const auto& Entry : Faction->InfantryProfiles)
                TestFalse(TEXT("No orc infantry choice uses the spear role"), Entry.Value.Role == ERegimentEraRole::Spearmen);
    }

    FMissionPreset Bridge;
    if (!TestTrue(TEXT("The archived Copper Road bridge loads by ID"),
        RegimentMissionPresets::LoadBuiltIn(MissionLargeCopperRoadBridgeId, Bridge)))
        return false;
    TestTrue(TEXT("The starter uses the crossing objective"), Bridge.Objective.Goal == EMissionGoal::Crossing);
    TestFalse(TEXT("The bridge has no historical identity"), Bridge.HistoricalIdentity.IsValid());

    auto MountedGroup = Bridge;
    for (auto& Row : MountedGroup.Roster)
    {
        if (!Row.bEnabled)
            continue;
        Row.bCavalry = true;
        Row.Mounted = 5;
        Row.InfantryProfile.Reset();
    }
    const auto MountedScenario = BuildPresetBattle(MountedGroup, MakeMissionOpening(MountedGroup), EMissionDeployment::AuthoredStart);
    using School = battle::MagicSchool;
    auto ZombiePreset = Bridge;
    ZombiePreset.Era.BlueFaction = TEXT("undead");
    const int32 ZombieIndex = MissionRosterIndex(0, 0);
    for (int32 Slot = 0; Slot < MissionMaxRegimentsPerTeam; ++Slot)
    {
        auto& Row = ZombiePreset.Roster[MissionRosterIndex(0, Slot)];
        Row.InfantryProfile.Reset();
        Row.MountedProfile.Reset();
    }
    ZombiePreset.Roster[ZombieIndex].InfantryProfile = TEXT("undead_zombies");
    const auto ZombieScenario = BuildPresetBattle(ZombiePreset, MakeMissionOpening(ZombiePreset),
        EMissionDeployment::AuthoredStart);
    auto ZombieWorld = battle::CreateWorld(ZombieScenario, 42);
    if (TestTrue(TEXT("The zombie regiment creates a battle"), bool(ZombieWorld)))
    {
        const auto Caster = RegimentOfficerOrders::ResolvePickerUnit(ZombieWorld.value, uint64(ZombieIndex + 1));
        const auto Officer = std::ranges::find(ZombieWorld.value.officers, Caster, &battle::OfficerSpec::unit);
        TestTrue(TEXT("The zombie regiment's commander can be possessed and casts Grave magic individually"),
            Officer != ZombieWorld.value.officers.end() && Officer->magic_school == School::Grave && !Officer->magic_circle);
    }
    constexpr std::array RoyalSchools{School::Fire, School::Nature, School::Air, School::Water, School::Illusion};
    constexpr std::array GraveSchools{School::Grave, School::Grave, School::Grave, School::Grave, School::Grave};
    const auto CheckCircle = [this](const battle::Scenario& Scenario, int32 Team, const auto& Schools)
    {
        if (!TestTrue(TEXT("The circle's army has a command hierarchy"), Scenario.command_setup.has_value()) ||
            !TestTrue(TEXT("The circle's battlefield has bounds"), Scenario.field_bounds.has_value()))
            return;

        const auto& Nodes = Scenario.command_setup->hierarchy.nodes;
        const auto Army = std::ranges::find_if(Nodes, [Team](const auto& Node)
        { return Node.team == Team && Node.level == battle::command::Level::Army; });
        if (!TestTrue(TEXT("The circle's army has a command node"), Army != Nodes.end()))
            return;
        const auto General = std::ranges::find(Scenario.officers, Army->commander, &battle::OfficerSpec::id);
        if (!TestTrue(TEXT("The army has a commanding officer"), General != Scenario.officers.end()))
            return;
        const auto GeneralFigure = std::ranges::find(Scenario.units, General->unit, &battle::UnitSpec::id);
        if (!TestTrue(TEXT("The commander has a deployment facing"), GeneralFigure != Scenario.units.end()))
            return;
        const auto ArmyFacing = battle::Forward(GeneralFigure->pose.yaw);
        std::vector<const battle::UnitSpec*> Mages;
        std::vector<School> ActualSchools;
        for (const auto& Officer : Scenario.officers)
        {
            const auto Unit = std::ranges::find(Scenario.units, Officer.unit, &battle::UnitSpec::id);
            const auto Regiment = Unit == Scenario.units.end() ? Scenario.regiments.end()
                : std::ranges::find(Scenario.regiments, Unit->regiment, &battle::RegimentSpec::id);
            if (!Officer.magic_circle || Regiment == Scenario.regiments.end() || Regiment->team != Team)
                continue;
            Mages.push_back(&*Unit);
            ActualSchools.push_back(Officer.magic_school);
            TestTrue(TEXT("A circle mage is a distinct, named foot officer"),
                Officer.role == 1 && Officer.magic_circle && !Unit->name.empty() &&
                Unit->troop == battle::UnitTroop::Infantry && Unit->cavalry == battle::CavalryClass::None);
            const auto Leaf = std::ranges::find(Nodes, Unit->regiment, &battle::command::CommandNode::regiment);
            TestTrue(TEXT("A ring member can lead its tactical regiment"), Leaf != Nodes.end() &&
                (Leaf->commander == Officer.id || std::ranges::find(Leaf->succession, Officer.id) != Leaf->succession.end()));
        }
        TestEqual(TEXT("The ring regiment uses exactly five existing mages"), int32(Mages.size()), 5);
        TestTrue(TEXT("The circle fields the expected schools"), std::ranges::is_permutation(ActualSchools, Schools));

        for (const auto& Node : Nodes)
        {
            if (Node.team != Team)
                continue;
            const auto Commander = std::ranges::find(Scenario.officers, Node.commander, &battle::OfficerSpec::id);
            if (Commander != Scenario.officers.end() && Commander->magic_circle)
                continue;
            if (Node.level == battle::command::Level::Group)
            {
                TestEqual(TEXT("Each fantasy group has one junior commander"), int32(Node.succession.size()), 1);
                if (!Node.succession.empty())
                    TestTrue(TEXT("The lieutenant is a real commanding officer"), std::ranges::any_of(Scenario.officers,
                        [&](const auto& Deputy) { return Deputy.id == Node.succession.front() && Deputy.role == 1 && Deputy.lead_dist > 0.f; }));
            }
            const auto Regiment = std::ranges::find(Scenario.regiments, Node.regiment, &battle::RegimentSpec::id);
            const auto ExpectedSchool = Regiment != Scenario.regiments.end() && Regiment->disallow_temporary_command
                ? School::Grave : School::None;
            TestTrue(TEXT("Every ordinary commander keeps their command without joining the circle"),
                Commander != Scenario.officers.end() && Commander->magic_school == ExpectedSchool &&
                !Commander->magic_circle);
        }

        for (size_t Index = 0; Index < Mages.size(); ++Index)
        {
            const auto& Mage = *Mages[Index];
            const auto& Bounds = *Scenario.field_bounds;
            TestTrue(TEXT("The circle deploys inside the battlefield"),
                std::abs(Mage.pose.position.x) < Bounds.half_width_m &&
                std::abs(Mage.pose.position.y) < Bounds.half_height_m);
            TestTrue(TEXT("The circle stays on its army's side of the field"),
                battle::Dot(Mage.pose.position, ArmyFacing) < 0.f);
            for (size_t Other = 0; Other < Index; ++Other)
            {
                const float Distance = battle::Distance(Mage.pose.position, Mages[Other]->pose.position);
                TestTrue(TEXT("The five mages occupy a compact area at distinct stations"),
                    Distance > 1.f && Distance < 5.f);
            }
            for (const auto& Regiment : Scenario.regiments)
            {
                if (Regiment.id == Mage.regiment)
                    continue;
                const uint32 MemberCount = uint32(std::ranges::count(Scenario.units, Regiment.id, &battle::UnitSpec::regiment));
                TestFalse(TEXT("Circle stations are outside the formations"),
                    battle::RectanglesOverlap(Mage.pose, {.6f, .6f}, Regiment.pose,
                        battle::Footprint(Regiment.formation, MemberCount)));
            }
        }
    };
    CheckCircle(MountedScenario, 0, RoyalSchools);
    CheckCircle(MountedScenario, 1, GraveSchools);

    auto OneRegimentPerArmy = Bridge;
    for (int32 Index = 0; Index < OneRegimentPerArmy.Roster.Num(); ++Index)
        OneRegimentPerArmy.Roster[Index].bEnabled = MissionTeamSlot(Index) == 0;
    const auto SmallScenario = BuildPresetBattle(OneRegimentPerArmy, MakeMissionOpening(OneRegimentPerArmy),
        EMissionDeployment::AuthoredStart);
    TestEqual(TEXT("The small scenario has an infantry and a magic regiment per army"), int32(SmallScenario.regiments.size()), 4);
    TestTrue(TEXT("Two single-regiment armies with entire circles create a world"),
        bool(battle::CreateWorld(SmallScenario, 42)));
    CheckCircle(SmallScenario, 0, RoyalSchools);
    CheckCircle(SmallScenario, 1, GraveSchools);

    auto DeathCirclePreset = OneRegimentPerArmy;
    Swap(DeathCirclePreset.Era.BlueFaction, DeathCirclePreset.Era.OrangeFaction);
    for (auto& Row : DeathCirclePreset.Roster)
        Row.InfantryProfile.Reset();
    const auto DeathCircleScenario = BuildPresetBattle(DeathCirclePreset, MakeMissionOpening(DeathCirclePreset),
        EMissionDeployment::AuthoredStart);

    for (const auto* Scenario : {&SmallScenario, &DeathCircleScenario})
    {
        for (const bool bRosterChoice : {false, true})
        {
            auto Built = battle::CreateWorld(*Scenario, 42);
            if (!TestTrue(TEXT("A playable circle scenario creates a world"), bool(Built)))
                continue;
            auto& World = Built.value;
            const auto Mage = std::ranges::find_if(World.officers, [&](const auto& Officer)
            {
                const auto* Unit = battle::FindUnit(World, Officer.unit);
                return Officer.magic_circle && Unit && battle::UnitTeam(World, *Unit) == 0;
            });
            if (!TestTrue(TEXT("The player side fields an authored circle"), Mage != World.officers.end()))
                continue;
            const auto RegimentId = battle::FindUnit(World, Mage->unit)->regiment;
            const auto* Regiment = battle::FindRegiment(World, RegimentId);
            const auto Roster = battle::MagicCircleRoster(World, Mage->unit);
            if (!TestTrue(TEXT("The ring is a dedicated five-mage regiment"), Regiment && Roster.size() == 5))
                continue;
            const auto CheckInwardFacing = [&](const TCHAR* Phase)
            {
                battle::Vec3 Center{};
                for (const auto Member : Roster)
                    Center = Center + battle::FindUnit(World, Member)->pose.position;
                Center = Center * (1.f / float(Roster.size()));
                for (const auto Member : Roster)
                {
                    const auto& Pose = battle::FindUnit(World, Member)->pose;
                    auto Inward = Center - Pose.position;
                    Inward.z = 0.f;
                    const float Radius = battle::Length(Inward);
                    TestTrue(FString::Printf(TEXT("Circle member %u faces the center %s"), uint32(Member.value), Phase),
                        Radius > .01f && battle::Dot(battle::Forward(Pose.yaw), Inward) > .999f * Radius);
                }
            };
            CheckInwardFacing(TEXT("at spawn"));
            const auto& Nodes = World.command_state->hierarchy.nodes;
            const auto Node = std::ranges::find(Nodes, RegimentId, &battle::command::CommandNode::regiment);
            if (!TestTrue(TEXT("The circle has a picker entry in the command hierarchy"), Node != Nodes.end()))
                continue;
            const auto Picker = bRosterChoice ? RegimentOfficerOrders::MagicPickerNode(Roster.front()) : Node->id.value;
            const auto Anchor = RegimentOfficerOrders::ResolvePickerUnit(World, Picker);
            if (!TestTrue(TEXT("The selected entry resolves to a living member of the circle"),
                    std::ranges::find(Roster, Anchor) != Roster.end()))
                continue;
            battle::Command Acquire;
            Acquire.kind = battle::CommandKind::AcquireControl;
            Acquire.unit = Anchor;
            const battle::CommandEnvelope Enter{World.tick, 1, Acquire};
            const battle::FlatNavigationService Navigation;
            if (!TestTrue(TEXT("The possession command enters the circle"), bool(battle::Step(World, {&Enter, 1}, {}, Navigation))))
                continue;
            CheckInwardFacing(TEXT("after possession"));
            const auto Previous = Regiment->pose.position;
            std::vector<battle::Vec3> Stations;
            for (const auto Member : Roster)
                Stations.push_back(battle::FindUnit(World, Member)->pose.position);
            battle::Command Move;
            Move.kind = battle::CommandKind::MoveControlledUnit;
            Move.unit = Anchor;
            Move.velocity = battle::Forward(Regiment->pose.yaw) * -1.5f;
            const battle::CommandEnvelope Walk{World.tick, 2, Move};
            if (!TestTrue(TEXT("The directional command is processed"), bool(battle::Step(World, {&Walk, 1}, {}, Navigation))))
                continue;
            const auto Delta = Regiment->pose.position - Previous;
            TestTrue(TEXT("The circle center moves and the possession anchor stays selected"),
                battle::Length(Delta) > .01f && World.controlled == Anchor);
            for (size_t Index = 0; Index < Roster.size(); ++Index)
                TestTrue(TEXT("All five mages move by the same step"),
                    battle::Distance(battle::FindUnit(World, Roster[Index])->pose.position, Stations[Index] + Delta) < .001f);
            CheckInwardFacing(TEXT("after translating in the same step"));

            battle::Command Release;
            Release.kind = battle::CommandKind::ReleaseControl;
            Release.unit = Anchor;
            const battle::CommandEnvelope Exit{World.tick, 3, Release};
            if (TestTrue(TEXT("The release command exits the circle"),
                    bool(battle::Step(World, {&Exit, 1}, {}, Navigation)) && !World.controlled))
                CheckInwardFacing(TEXT("after release"));
        }
    }

    for (const auto* Faction : {TEXT("elves"), TEXT("orcs")})
    {
        auto FactionPreset = Bridge;
        FactionPreset.Era.BlueFaction = Faction;
        for (int32 Slot = 0; Slot < MissionMaxRegimentsPerTeam; ++Slot)
        {
            auto& Row = FactionPreset.Roster[MissionRosterIndex(0, Slot)];
            Row.InfantryProfile.Reset();
            Row.MountedProfile.Reset();
        }
        const auto FactionScenario = BuildPresetBattle(FactionPreset, MakeMissionOpening(FactionPreset),
            EMissionDeployment::AuthoredStart);
        auto Created = battle::CreateWorld(FactionScenario, 42);
        TestTrue(FString(Faction) + TEXT(" creates a world"), bool(Created));
        const bool bOrcs = FStringView(Faction) == TEXT("orcs");
        TestEqual(FString(Faction) + TEXT(" spawns the expected non-necromantic casters"),
            int32(std::ranges::count_if(FactionScenario.officers, [](const auto& Officer)
            { return Officer.magic_school != battle::MagicSchool::None && Officer.magic_school != battle::MagicSchool::Grave; })),
            bOrcs ? 3 : 1);
        if (bOrcs)
        {
            int32 OrcFootRegiments = 0;
            for (const auto& Regiment : FactionScenario.regiments)
            {
                if (Regiment.team != 0 || Regiment.wall_detachment)
                    continue;
                const auto Member = std::ranges::find(FactionScenario.units, Regiment.id, &battle::UnitSpec::regiment);
                if (Member == FactionScenario.units.end())
                    continue;
                const bool bFoot = Member->troop != battle::UnitTroop::Mounted && Member->platform == battle::BattlePlatform::None;
                OrcFootRegiments += bFoot ? 1 : 0;
                TestEqual(TEXT("Orc foot regiments deploy in Avalanche without assigning skirmisher detachments"),
                    Regiment.formation.shape == battle::FormationShape::Avalanche && !Regiment.skirmisher_count, bFoot);
                if (bFoot && Created)
                {
                    const auto* Deployed = battle::FindRegiment(Created.value, Regiment.id);
                    if (TestNotNull(TEXT("Orc foot regiment is deployed"), Deployed) && Deployed->slots.size() > 2)
                    {
                        const auto Forward = battle::Forward(Deployed->pose.yaw);
                        const auto Difference = Deployed->slots[0].position - Deployed->slots[1].position;
                        TestTrue(TEXT("Orc front rank has visible offsets along its direction of travel"),
                            std::abs(battle::Dot(Forward, Difference)) > .05f);
                        TestEqual(TEXT("Orc formation is active in the actual battle world"),
                            Deployed->formation.shape == battle::FormationShape::Avalanche, true);
                    }
                }
            }
            TestTrue(TEXT("The scenario exercises orc foot deployment"), OrcFootRegiments > 0);
            for (const auto Totem : {School::Wolf, School::Tiger, School::Aurochs})
            {
                const auto Shaman = std::ranges::find(FactionScenario.officers, Totem, &battle::OfficerSpec::magic_school);
                TestTrue(TEXT("An orc totem belongs to a shaman outside the circles"),
                    Shaman != FactionScenario.officers.end() && !Shaman->magic_circle);
            }
        }
        CheckCircle(FactionScenario, 1, GraveSchools);
    }

    const FString Directory = FPaths::ProjectSavedDir() / TEXT("MagicalMedievalTest");
    const auto Items = RegimentGameModules::PlayablePresets(EraId, Directory);
    TestNull(TEXT("The Copper Road bridge is hidden"),
        Algo::FindBy(Items, MissionLargeCopperRoadBridgeId, &FMissionPresetListItem::Id));
    TestNull(TEXT("The random encounter is hidden"),
        Algo::FindBy(Items, MissionRandomEncounterId, &FMissionPresetListItem::Id));
    for (const auto& Item : RegimentGameModules::Presets(EraId, Directory))
    {
        if (Item.Id != MissionLargeCopperRoadBridgeId && Item.Id != MissionRandomEncounterId)
            continue;
        TestFalse(TEXT("The mission is fictional"), Item.bHistorical);
        FMissionPreset Preset;
        FText Error;
        if (!TestTrue(TEXT("The mission loads from the menu"),
                RegimentGameModules::LoadPlayable(EraId, Directory, Item, Preset, Error)))
            continue;
        const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
        TestTrue(TEXT("The mission creates a world"), bool(battle::CreateWorld(Scenario, 42)));
        const int32 HumanTeam = Preset.Era.BlueFaction == TEXT("humans") ? 0 : 1;
        CheckCircle(Scenario, HumanTeam, RoyalSchools);
        CheckCircle(Scenario, 1 - HumanTeam, GraveSchools);
        TestTrue(TEXT("The legions include skeletons eligible for resurrection"),
            std::ranges::any_of(Scenario.units, &battle::UnitSpec::raiseable_skeleton));

        const auto Warriors = std::ranges::count_if(Scenario.units, [](const auto& Unit) { return Unit.d20.has_value(); });
        TestTrue(TEXT("Regiment troops carry their d20 profiles"), Warriors > 100);
        if (Item.Id == MissionRandomEncounterId)
            TestTrue(TEXT("A menu encounter has a seed"), Preset.EncounterSeed.IsSet());
        else
            TestTrue(TEXT("Veteran legion spearmen retain their parsed defense"),
                std::ranges::any_of(Scenario.units, [](const auto& Unit)
                {
                    return Unit.regiment.value == MissionRegimentsPerTeam + 1 &&
                        Unit.d20 && Unit.d20->defense == 16 && Unit.d20->attack_bonus == 5;
                }));
    }

    TSet<uint8> Terrains;
    TSet<uint8> PlayerSchools;
    bool bSawFootCrossbows = false;
    bool bSawMountedBows = false;
    for (int32 Seed = 0; Seed < 3; ++Seed)
    {
        FMissionPreset A, B;
        if (!TestTrue(TEXT("Every encounter variant loads by seed"),
                RegimentMissionPresets::LoadEncounter(Seed, A) && RegimentMissionPresets::LoadEncounter(Seed, B)))
            continue;
        TestTrue(TEXT("The same seed selects the same variant"),
            A.Briefing == B.Briefing && A.Terrain == B.Terrain && A.Field == B.Field);
        TestTrue(TEXT("The encounter keeps its seed"), A.EncounterSeed && *A.EncounterSeed == Seed);
        Terrains.Add(uint8(A.Terrain));
        const auto Scenario = BuildPresetBattle(A, MakeMissionOpening(A), EMissionDeployment::AuthoredStart);
        TestTrue(TEXT("Every encounter variant creates a world"), bool(battle::CreateWorld(Scenario, Seed)));
        bSawFootCrossbows |= std::ranges::any_of(Scenario.units, [](const auto& Unit)
        {
            return Unit.cavalry == battle::CavalryClass::None && Unit.ranged_weapon == battle::RangedWeapon::Crossbow;
        });
        bSawMountedBows |= std::ranges::any_of(Scenario.units, [](const auto& Unit)
        {
            return Unit.cavalry == battle::CavalryClass::Light && Unit.ranged_weapon == battle::RangedWeapon::Bow;
        });
        for (const auto& Officer : Scenario.officers)
        {
            if (Officer.magic_school == battle::MagicSchool::None)
                continue;
            const auto Unit = std::ranges::find(Scenario.units, Officer.unit, &battle::UnitSpec::id);
            const auto Regiment = Unit == Scenario.units.end() ? Scenario.regiments.end()
                : std::ranges::find(Scenario.regiments, Unit->regiment, &battle::RegimentSpec::id);
            if (Unit != Scenario.units.end() && (Regiment != Scenario.regiments.end()
                ? Regiment->team == 0 : Unit->independent_team == 0))
                PlayerSchools.Add(uint8(Officer.magic_school));
        }
    }
    TestEqual(TEXT("The encounter varies the battlefield"), Terrains.Num(), 3);
    TestTrue(TEXT("The stone walls encounter spawns human foot crossbowmen"), bSawFootCrossbows);
    TestTrue(TEXT("The open encounter spawns light mounted bowmen"), bSawMountedBows);
    TestTrue(TEXT("The player can command the legacy schools across seeded encounters"),
        PlayerSchools.Contains(uint8(battle::MagicSchool::Fire)) &&
        PlayerSchools.Contains(uint8(battle::MagicSchool::Nature)) &&
        PlayerSchools.Contains(uint8(battle::MagicSchool::Grave)));
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFantasyFiguresMissionTest, "RegimentBattle.GameModules.FantasyFigures",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFantasyFiguresMissionTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("The archived figures mission loads by ID and passes validation"),
            RegimentMissionPresets::LoadBuiltIn(MissionFantasyFiguresId, Preset) &&
            RegimentMissionPresets::Validate(Preset, Error)))
    {
        AddError(Error.ToString());
        return false;
    }

    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    auto Created = battle::CreateWorld(Scenario, 12);
    if (!TestTrue(TEXT("The mission creates a valid BattleCore world"), bool(Created)))
        return false;
    const auto FindProfile = [&](FStringView Profile)
    {
        for (int32 Slot = 0; Slot < MissionRosterCapacity; ++Slot)
            if (Preset.Roster[Slot].bEnabled && Preset.Roster[Slot].InfantryProfile == Profile)
                return battle::RegimentId{uint64(Slot + 1)};
        return battle::RegimentId{};
    };
    const auto FindDragon = [&](FStringView Profile) -> const battle::UnitSpec*
    {
        const auto Regiment = FindProfile(Profile);
        const auto Figure = std::ranges::find_if(Scenario.units, [&](const auto& Unit)
        {
            return Unit.regiment == Regiment && Unit.ranged_weapon == battle::RangedWeapon::Arcane;
        });
        return Regiment && Figure != Scenario.units.end() ? &*Figure : nullptr;
    };
    const auto* Fire = FindDragon(TEXT("fire_dragon"));
    const auto* Ice = FindDragon(TEXT("ice_dragon"));
    if (TestNotNull(TEXT("Fire dragon has a ranged breath attack"), Fire) &&
        TestNotNull(TEXT("Ice dragon has a ranged breath attack"), Ice))
    {
        TestTrue(TEXT("Ice dragon is faster on the ground"), Ice->speed > Fire->speed);
        TestTrue(TEXT("Fire dragon has defense 16 and Ice dragon 14"),
            Fire->d20 && Ice->d20 && Fire->d20->defense == 16 && Ice->d20->defense == 14);
        TestTrue(TEXT("Each dragon has six breaths and Ice breath reaches farther"),
            Fire->ammunition == 6 && Ice->ammunition == 6 && Fire->ranged_attack && Ice->ranged_attack &&
            Ice->ranged_attack->range > Fire->ranged_attack->range);
        for (const auto* Dragon : {Fire, Ice})
        {
            const auto* Carrier = battle::FindRegiment(Created.value, Dragon->regiment);
            TestTrue(TEXT("The dragon uses a flying single-figure carrier"),
                Carrier && Carrier->flight_capable && Carrier->units.size() == 1);
        }
        TestTrue(TEXT("Breaths have distinct range and power"),
            Fire->ranged_attack && Ice->ranged_attack && Fire->ranged_attack->range != Ice->ranged_attack->range &&
            Fire->ranged_attack->damage != Ice->ranged_attack->damage);
        auto World = Created.value;
        const battle::FlatNavigationService Navigation;
        bool bFireLaunched = false;
        bool bIceLaunched = false;
        for (int32 Tick = 0; Tick < 180 && World.outcome == battle::BattleOutcome::Running &&
            !(bFireLaunched && bIceLaunched); ++Tick)
        {
            if (!TestTrue(TEXT("The figures mission advances"), bool(battle::Step(World, {}, {}, Navigation))))
                break;
            for (const auto& Event : World.events)
            {
                if (Event.kind == battle::EventKind::AttackLaunched && Event.projectile)
                {
                    bFireLaunched |= Event.source == Fire->id;
                    bIceLaunched |= Event.source == Ice->id;
                }
            }
        }
        TestTrue(TEXT("The fire dragon uses its breath in the mission"), bFireLaunched);
        TestTrue(TEXT("The ice dragon uses its breath in the mission"), bIceLaunched);
    }
    for (const TCHAR* Profile : {TEXT("berserker_dual_swords"), TEXT("berserker_sword_shield"), TEXT("berserker_dual_axes"),
        TEXT("berserker_axe_shield"), TEXT("berserker_greatsword")})
    {
        const auto* Carrier = battle::FindRegiment(Created.value, FindProfile(Profile));
        TestTrue(FString(Profile) + TEXT(" deploys alone"),
            Carrier && Carrier->units.size() == 1 && !battle::Commander(Created.value, Carrier->id));
        if (Carrier && Carrier->units.size() == 1)
        {
            const auto Id = Carrier->units.front();
            const auto* Unit = battle::FindUnit(Created.value, Id);
            TestTrue(FString(Profile) + TEXT(" uses the independent melee rules"),
                Unit && battle::IsIndependentMeleeFigure(Created.value, *Unit));
            TestTrue(FString(Profile) + TEXT(" can be possessed only by its own side"),
                RegimentOfficerOrders::ResolvePickerUnit(Created.value,
                    RegimentOfficerOrders::IndependentMeleePickerNode(Id)) == (Carrier->team == 0 ? Id : battle::UnitId{}));
        }
    }
    TSet<FString> BallistaFactions;
    int32 LizardCount = 0;
    for (const auto& Unit : Scenario.units)
    {
        if (Unit.platform == battle::BattlePlatform::Ballista && Unit.regiment)
        {
            const int32 Slot = int32(Unit.regiment.value - 1);
            const auto& Entry = Preset.Roster[Slot];
            BallistaFactions.Add(!Entry.FactionOverride.IsEmpty() ? Entry.FactionOverride :
                MissionTeam(Slot) == 0 ? Preset.Era.BlueFaction : Preset.Era.OrangeFaction);
        }
        if (Unit.platform == battle::BattlePlatform::Catapult && Unit.archer)
        {
            ++LizardCount;
            const auto* Carrier = battle::FindRegiment(Created.value, Unit.regiment);
            TestTrue(TEXT("The orc siege lizard has no crew or regiment commander"),
                Carrier && Carrier->units.size() == 1 && !battle::Commander(Created.value, Carrier->id));
        }
    }
    TestEqual(TEXT("The three allowed factions can deploy their ballistas together"), BallistaFactions.Num(), 3);
    TestFalse(TEXT("No orc ballista is deployed"), BallistaFactions.Contains(TEXT("orcs")));
    TestEqual(TEXT("The rock-throwing siege lizard is deployed"), LizardCount, 1);
    TestTrue(TEXT("The elf sorceress brings the flying skiff"), std::ranges::any_of(Scenario.units,
        [](const auto& Unit) { return Unit.time_skiff; }));
    TestTrue(TEXT("The enemy commander belongs to the orc chief's faction"), Preset.Era.OrangeFaction == TEXT("orcs"));
    if (Scenario.command_setup)
    {
        const auto& Hierarchy = Scenario.command_setup->hierarchy;
        const auto Army = std::ranges::find_if(Hierarchy.nodes, [](const auto& Node)
            { return Node.level == battle::command::Level::Army && Node.team == 1; });
        if (TestTrue(TEXT("Orcs have an army commander"), Army != Hierarchy.nodes.end()))
        {
            TestTrue(TEXT("The orc chief deploys without army staff"),
                std::ranges::none_of(Hierarchy.support, [&](const auto& Assignment) { return Assignment.command == Army->id; }));
        }
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentElvenTimeScoutTest, "RegimentBattle.GameModules.ElvenTimeScout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentElvenTimeScoutTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("The archived elven patrol loads by ID"),
            RegimentMissionPresets::LoadBuiltIn(MissionElvenTimeScoutId, Preset)))
        return false;
    TestTrue(TEXT("The patrol passes preset validation"), RegimentMissionPresets::Validate(Preset, Error));

    for (bool bSkiff : {false, true})
    {
        if (bSkiff)
            Preset.Era.TimeLoadouts[0] = {12, battle::TimeRing::Area, true};
        const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
        const auto IsSorceress = [](const auto& Officer) { return Officer.magic_school == battle::MagicSchool::Time; };
        TestEqual(TEXT("Exactly one Time caster is deployed"), int32(std::ranges::count_if(Scenario.officers, IsSorceress)), 1);
        const auto Officer = std::ranges::find_if(Scenario.officers, IsSorceress);
        if (Officer == Scenario.officers.end())
            return false;
        TestFalse(TEXT("The sorceress has no magic circle"), Officer->magic_circle);
        TestEqual(TEXT("The sorceress brings the configured crystal stock"), int32(Officer->time_mana_crystals), bSkiff ? 12 : 30);
        TestTrue(TEXT("The sorceress wears the configured ring"),
            Officer->time_ring == (bSkiff ? battle::TimeRing::Area : battle::TimeRing::Range));
        auto Created = battle::CreateWorld(Scenario, 12);
        if (!TestTrue(TEXT("The patrol creates a valid world"), bool(Created)))
            return false;
        auto& World = Created.value;
        const auto* Unit = battle::FindUnit(World, Officer->unit);
        if (!TestNotNull(TEXT("The sorceress is present in the field"), Unit))
            return false;
        TestTrue(TEXT("The sorceress belongs to the player side and is independent"),
            Unit->independent_team == 0 && !Unit->regiment);
        TestTrue(TEXT("The skiff begins at the low flight setting, and the foot profile begins on the ground"),
            Unit->time_skiff == bSkiff && Unit->pose.position.z == (bSkiff ? 1.f : 0.f) &&
            Unit->speed == (bSkiff ? 16.f : 6.f));
        TestTrue(TEXT("The sorceress has the authored hit, defense and resistance"),
            Unit->d20 && *Unit->d20 == battle::D20Profile{8, 6, 14});
        const auto UnitId = Unit->id;
        const auto Picker = RegimentOfficerOrders::MagicPickerNode(UnitId);
        const auto Picked = RegimentOfficerOrders::ResolvePickerUnit(World, Picker);
        TestTrue(TEXT("The independent magic picker resolves the sorceress"), Picked == UnitId);
        battle::Command Acquire;
        Acquire.kind = battle::CommandKind::AcquireControl;
        Acquire.unit = Picked;
        const battle::CommandEnvelope Enter{World.tick, 1, Acquire};
        const battle::FlatNavigationService Navigation;
        if (!TestTrue(TEXT("The player can possess the sorceress"),
                bool(battle::Step(World, {&Enter, 1}, {}, Navigation)) && World.controlled == UnitId))
            return false;
        TestEqual(TEXT("The Time school exposes all eight spells"), int32(battle::SpellsForSchool(battle::MagicSchool::Time).size()), 8);

        const auto* Player = battle::FindUnit(World, UnitId);
        auto Aim = Player->pose.position + battle::Forward(Player->pose.yaw) * 2.f;
        Aim.z = 0.f;
        const auto Boost = bSkiff ? battle::SpellBoost::AreaLength : battle::SpellBoost::Range;
        const auto Spell = battle::SpellKind::BookTimeStasis;
        const auto Target = RegimentTacticalSpellTarget(World, *Player, Spell, Aim, 1.f, 0, Boost, 1);
        const auto Preview = battle::PreviewSpellCast(World, UnitId, Spell, Boost, 1);
        TestTrue(TEXT("The configured ring can boost a normal aiming command"), Target.has_value() && Preview.boost_valid);
        if (Target)
        {
            const battle::CommandEnvelope Cast{World.tick, 2, *Target};
            TestTrue(TEXT("The battle processes the requested cast"), bool(battle::Step(World, {&Cast, 1}, {}, Navigation)));
            const auto Pending = std::ranges::find(World.magic_casts, UnitId, &battle::MagicCastState::caster);
            TestTrue(TEXT("Possessing the sorceress lets the player cast"),
                Pending != World.magic_casts.end() && Pending->spell == Spell && Pending->due_tick > World.tick);
        }

        if (bSkiff)
        {
            uint64 Sequence = 3;
            const auto Fly = [&](battle::FlightAltitude Altitude)
            {
                battle::Command Command;
                Command.kind = battle::CommandKind::SetFlightAltitude;
                Command.unit = UnitId;
                Command.flight_altitude = Altitude;
                const battle::CommandEnvelope Change{World.tick, Sequence++, Command};
                return bool(battle::Step(World, {&Change, 1}, {}, Navigation));
            };
            TestTrue(TEXT("The skiff can ascend to six metres"),
                Fly(battle::FlightAltitude::High) && battle::FindUnit(World, UnitId)->pose.position.z == 6.f);
            TestTrue(TEXT("Changing altitude temporarily reduces top speed"),
                battle::FindUnit(World, UnitId)->time_skiff_climb_until > World.tick);
            const auto Restored = battle::Restore(battle::Capture(World));
            TestTrue(TEXT("An airborne skiff restores at its current elevation"),
                bool(Restored) && battle::StateHash(Restored.value) == battle::StateHash(World) &&
                battle::FindUnit(Restored.value, UnitId)->pose.position.z == 6.f);
            TestTrue(TEXT("The skiff cannot land"),
                Fly(battle::FlightAltitude::Ground) && battle::FindUnit(World, UnitId)->pose.position.z == 6.f);
            TestTrue(TEXT("The skiff can return to low flight"),
                Fly(battle::FlightAltitude::Low) && battle::FindUnit(World, UnitId)->pose.position.z == 1.f);
        }
    }

    Preset.Era.BlueFaction = TEXT("orcs");
    const auto NonElven = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    TestFalse(TEXT("Changing the faction removes the Time caster"),
        std::ranges::any_of(NonElven.officers, [](const auto& Officer) { return Officer.magic_school == battle::MagicSchool::Time; }));
    return !HasAnyErrors();
}
#endif
