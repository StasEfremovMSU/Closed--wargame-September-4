#include "RegimentGameModules.h"
#include "RegimentEraCatalog.h"
#include "RegimentUiText.h"

#include "Algo/Find.h"

#define LOCTEXT_NAMESPACE "RegimentGameModules"

namespace
{
struct FModuleDefinition
{
    const TCHAR* Id;
    FText Name;
    FGuid OpeningBattle;
    FGuid DelistedBattle;
    FText Section;
};

template<bool bEnglish>
TConstArrayView<FModuleDefinition> ModuleDefinitionsForLanguage()
{
    static const FText Medieval = bEnglish ? LOCTEXT("MedievalSectionEnglish", "Medieval") : LOCTEXT("MedievalSection", "Средневековье");
    static const FText Gunpowder = bEnglish ? LOCTEXT("GunpowderSectionEnglish", "Gunpowder") : LOCTEXT("GunpowderSection", "Эпоха пороха");
    static const FModuleDefinition Definitions[] = {
        {TEXT("ancient"), bEnglish ? LOCTEXT("AncientEnglish", "Antiquity") : LOCTEXT("Ancient", "Античность"),
            FGuid(0xBD8E7423, 0xCDA541E0, 0xAD6DAF78, 0xD4C9F547),
            FGuid(0x03BAE43F, 0x906A4969, 0xAD2D5FE8, 0x5C976925), {}}, // Zama
        {TEXT("high_medieval"), bEnglish ? LOCTEXT("HighMedievalEnglish", "High Middle Ages") : LOCTEXT("HighMedieval", "Классическое средневековье"),
            FGuid(0x8E7D530F, 0x47E5433E, 0x92ED12CA, 0x13FD89C8),
            FGuid(0xE9487555, 0x480B53DD, 0xB55F05CE, 0xE1885F45), Medieval}, // Hastings: Norman attack
        {TEXT("late_medieval"), bEnglish ? LOCTEXT("LateMedievalEnglish", "Late Middle Ages") : LOCTEXT("LateMedieval", "Позднее средневековье"),
            FGuid(0x594814A7, 0x04264AB5, 0x91F9D5E8, 0xCF0E04E9),
            FGuid(0x22E674A1, 0x6632562B, 0x9E4F1718, 0xE52E2859), Medieval}, // Bosworth
        {TEXT("renaissance"), bEnglish ? LOCTEXT("RenaissanceEnglish", "Renaissance and Early Modern Era") : LOCTEXT("Renaissance", "Возрождение и раннее Новое время"),
            FGuid(0x704AA980, 0xC0865695, 0x80FC7766, 0xDE9388EC), // Breitenfeld
            FGuid(0xB1E062E2, 0x1CF65B29, 0xAF0A6401, 0x0823367B), Gunpowder}, // Lutzen
        {TEXT("sengoku"), bEnglish ? LOCTEXT("SengokuEnglish", "Sengoku Japan") : LOCTEXT("Sengoku", "Япония эпохи Сэнгоку"),
            FGuid(0x7A49D258, 0x5A5F42CE, 0xB72F85D7, 0x0E1600AD),
            FGuid(0x6D7EE258, 0x07D4514B, 0x8F6C6E69, 0xA2C87431), Gunpowder}, // Mikatagahara
        {TEXT("great_northern_war"), bEnglish ? LOCTEXT("GreatNorthernWarEnglish", "Great Northern War") : LOCTEXT("GreatNorthernWar", "Северная война"),
            FGuid(0x655310A0, 0x48854A4A, 0xBDE3DE48, 0x9EE8DA84),
            FGuid(0x2DB8DD75, 0x30105076, 0x9300FF90, 0x6C1C84DE), Gunpowder}, // Kliszow
        {TEXT("napoleonic"), bEnglish ? LOCTEXT("NapoleonicEnglish", "Napoleonic") : LOCTEXT("Napoleonic", "Наполеоновские войны"),
            FGuid(0x7E801C0A, 0x1E9941BD, 0x983E0DFE, 0x4DC07B33),
            FGuid(0x33BC0C6F, 0x226A5081, 0x95759648, 0xC085EA58), {}}, // Jena
        {MagicalMedievalEraId, bEnglish ? LOCTEXT("ArcaneEnglish", "Arcane") : LOCTEXT("Arcane", "Фэнтезийные сражения"),
            MissionFirstEncounterId, {}, {}},
    };
    return Definitions;
}

TConstArrayView<FModuleDefinition> ModuleDefinitions()
{
    return RegimentUiText::IsEnglish() ? ModuleDefinitionsForLanguage<true>() : ModuleDefinitionsForLanguage<false>();
}

const FModuleDefinition* FindModule(FStringView Id)
{
    return Algo::FindByPredicate(ModuleDefinitions(), [Id](const FModuleDefinition& Module)
    {
        return Id.Equals(Module.Id);
    });
}

const FRegimentEraDefinition* FindInstalledModule(FStringView Id)
{
    return FindModule(Id) ? RegimentEraCatalog::Find(Id) : nullptr;
}

bool IsStaffEditorBattle(const FMissionPresetListItem& Item)
{
    static constexpr FGuid Battles[] = {
        FGuid(0x458A83AA, 0x2AFE423F, 0x8A6DE3E1, 0x7F556DBC), // Issus
        FGuid(0x8DCBBD50, 0x057A5ECA, 0xBAE1A0A5, 0x8D94849D), // Bouvines
        FGuid(0x56A27E2B, 0xAD0C4AAF, 0x9FCA2F98, 0x69C34DF2), // Agincourt: France
        FGuid(0xF63E551F, 0x8B3152D3, 0x99681B39, 0x4B5F531A), // Rocroi
        FGuid(0xF65ECD8A, 0xB8845E6C, 0xACAEDA0D, 0xD1708EE2), // Kawanakajima
        FGuid(0x831D2E85, 0x792C5DFC, 0xAFBF95C9, 0x977A4114), // Fraustadt
    };
    return Item.bBuiltIn && Algo::Find(Battles, Item.Id) != nullptr;
}

bool LoadStartingPreset(const FRegimentEraDefinition& Era, FMissionPreset& Preset)
{
    FText Error;
    const FGuid Id = FStringView(Era.Id).Equals(MagicalMedievalEraId) ? MissionFirstEncounterId : Era.MissionId;
    return RegimentMissionPresets::LoadBuiltIn(Id, Preset) &&
        FStringView(Era.Id).Equals(Preset.Era.Id) &&
        RegimentMissionPresets::Validate(Preset, Error);
}
}

TArray<FRegimentGameModule> RegimentGameModules::List()
{
    TArray<FRegimentGameModule> Modules;
    const auto Definitions = ModuleDefinitions();
    Modules.Reserve(Definitions.Num());
    for (const FModuleDefinition& Definition : Definitions)
    {
        const FRegimentEraDefinition* Installed = RegimentEraCatalog::Find(Definition.Id);
        FMissionPreset StartingPreset;
        const bool bAvailable = Installed && LoadStartingPreset(*Installed, StartingPreset);
        Modules.Add({Definition.Id, Definition.Name, bAvailable, Installed ? Installed->Factions.Num() : 0, Definition.Section});
    }
    return Modules;
}

FText RegimentGameModules::Name(FStringView Id)
{
    if (Id.IsEmpty())
        return LOCTEXT("PracticeGround", "Полигон");
    if (const auto* Module = FindModule(Id))
        return Module->Name;
    return FText::GetEmpty();
}

bool RegimentGameModules::Open(FStringView Id, FMissionPreset& Out)
{
    FMissionPreset StartingPreset;
    if (Id.IsEmpty())
    {
        if (!RegimentMissionPresets::LoadBuiltIn(FGuid{}, StartingPreset))
            return false;
    }
    else
    {
        const FRegimentEraDefinition* Installed = FindInstalledModule(Id);
        if (!Installed || !LoadStartingPreset(*Installed, StartingPreset))
            return false;
    }
    Out = MoveTemp(StartingPreset);
    return true;
}

TArray<FMissionPresetListItem> RegimentGameModules::Presets(FStringView Id, const FString& Directory)
{
    FMissionPreset StartingPreset;
    if (!Open(Id, StartingPreset))
        return {};

    auto Items = RegimentMissionPresets::BuiltIns();
    Items.RemoveAll([Id](const FMissionPresetListItem& Item)
    {
        return !Item.bSharedAcrossModules && !Id.Equals(Item.EraId);
    });
    Items.Append(RegimentMissionPresets::ListForEra(Directory, Id));
    return Items;
}

TArray<FMissionPresetListItem> RegimentGameModules::Catalog()
{
    return RegimentMissionPresets::BuiltIns().FilterByPredicate([](const FMissionPresetListItem& Item)
    {
        const auto* Module = FindModule(Item.EraId);
        return Item.bHistorical && (!Module || Item.Id != Module->DelistedBattle);
    });
}

TArray<FMissionPresetListItem> RegimentGameModules::PlayablePresets(FStringView Id, const FString& Directory)
{
    FMissionPreset StartingPreset;
    if (!Open(Id, StartingPreset))
        return {};

    auto Items = Catalog();
    Items.RemoveAll([Id](const FMissionPresetListItem& Item)
    {
        const bool bStaffEditorBattle = IsStaffEditorBattle(Item);
        return Id.IsEmpty() ? !Item.EraId.IsEmpty() && !bStaffEditorBattle
            : !Id.Equals(Item.EraId) || bStaffEditorBattle;
    });
    // Keep this standalone encounter out of the historical chronicle and its campaign order.
    if (Id.Equals(MagicalMedievalEraId))
    {
        const auto BuiltIns = RegimentMissionPresets::BuiltIns();
        if (const auto* Encounter = Algo::FindBy(BuiltIns, MissionBansrotId, &FMissionPresetListItem::Id))
            Items.Add(*Encounter);
    }
    if (Id.IsEmpty())
        Items.Insert({FGuid{}, LOCTEXT("CustomBattle", "Своя битва").ToString(), true}, 0);
    Items.Append(RegimentMissionPresets::ListForEra(Directory, Id));
    return Items;
}

bool RegimentGameModules::OpenPlayable(FStringView Id, FMissionPreset& Out)
{
    if (Id.IsEmpty())
    {
        if (!Open(Id, Out))
            return false;
        Out.Name = LOCTEXT("CustomBattle", "Своя битва").ToString();
        Out.Terrain = battle::MarchTerrain::OpenField;
        Out.Field = {680, 450};
        Out.bRegimentTactics = true;
        Out.bAdaptiveBattle = true;
        Out.bDirectDeployment = true;
        if (const auto* Era = RegimentEraCatalog::Find(MagicalMedievalEraId))
            RegimentMissionPresets::ApplyEra(Out, *Era);
        for (int32 Index = 0; Index < Out.Roster.Num(); ++Index)
        {
            auto& Regiment = Out.Roster[Index];
            if (!Regiment.bEnabled)
                continue;
            const int32 Slot = Index % MissionRegimentsPerTeam;
            const float Side = Index < MissionRegimentsPerTeam ? -1.f : 1.f;
            Regiment.StartX = Side * (Slot % 2 ? 108.f : 62.f);
            Regiment.StartY = float(Slot / 2 - 1) * 72.f;
        }
        return true;
    }

    const FString Directory = RegimentMissionPresets::Directory();
    const auto Items = PlayablePresets(Id, Directory);
    FText Error;
    if (const auto* Module = FindModule(Id))
        if (const auto* Preferred = Algo::FindBy(Items, Module->OpeningBattle, &FMissionPresetListItem::Id))
            if (LoadPlayable(Id, Directory, *Preferred, Out, Error))
                return true;
    for (const auto& Item : Items)
        if (Item.bHistorical && LoadPlayable(Id, Directory, Item, Out, Error))
            return true;
    return false;
}

bool RegimentGameModules::LoadPlayable(FStringView Id, const FString& Directory, const FMissionPresetListItem& Item,
    FMissionPreset& Out, FText& Error)
{
    if (Id.IsEmpty() && Item.bBuiltIn && !Item.Id.IsValid())
        return OpenPlayable(Id, Out);
    const FStringView LoadScope = Id.IsEmpty() && IsStaffEditorBattle(Item) ? FStringView(Item.EraId) : Id;
    if (Item.bBuiltIn && Item.Id == MissionRandomEncounterId && Id.Equals(MagicalMedievalEraId))
    {
        const int32 Seed = int32(FGuid::NewGuid().A & uint32(MAX_int32));
        if (!RegimentMissionPresets::LoadEncounter(Seed, Out))
        {
            Error = LOCTEXT("MissingEncounter", "Не удалось загрузить вариант случайной встречи.");
            return false;
        }
        Error = FText::GetEmpty();
    }
    else if (!Load(LoadScope, Directory, Item, Out, Error))
    {
        return false;
    }
    Out.bReadOnlyPreset = Item.bBuiltIn;
    return true;
}

bool RegimentGameModules::Load(FStringView Id, const FString& Directory, const FMissionPresetListItem& Item,
    FMissionPreset& Out, FText& Error)
{
    const auto* Era = Id.IsEmpty() ? nullptr : FindInstalledModule(Id);
    FMissionPreset Loaded;
    if (!Id.IsEmpty() && (!Era || !LoadStartingPreset(*Era, Loaded)))
    {
        Error = LOCTEXT("UnavailableModule", "Этот модуль недоступен.");
        return false;
    }

    if (Item.bBuiltIn)
    {
        const auto BuiltIns = RegimentMissionPresets::BuiltIns();
        const auto* Registered = Algo::FindBy(BuiltIns, Item.Id, &FMissionPresetListItem::Id);
        const bool bLegacyMission = CurrentPlayableMissionId(Item.Id) != Item.Id;
        if ((!Registered && !bLegacyMission) || !RegimentMissionPresets::LoadBuiltIn(Item.Id, Loaded))
        {
            Error = LOCTEXT("MissingBuiltIn", "Встроенная миссия не найдена.");
            return false;
        }
        if (Registered && Registered->bSharedAcrossModules)
        {
            if (Era)
                RegimentMissionPresets::ApplyEra(Loaded, *Era);
            else
                Loaded.Era = {};
            if (!RegimentMissionPresets::Validate(Loaded, Error))
                return false;
        }
    }
    else if (!RegimentMissionPresets::Load(Directory, Item.Id, Loaded, Error))
    {
        return false;
    }

    if (!Id.Equals(Loaded.Era.Id))
    {
        Error = LOCTEXT("WrongModule", "Эта миссия относится к другому модулю.");
        return false;
    }
    Out = MoveTemp(Loaded);
    Error = FText::GetEmpty();
    return true;
}

#undef LOCTEXT_NAMESPACE
