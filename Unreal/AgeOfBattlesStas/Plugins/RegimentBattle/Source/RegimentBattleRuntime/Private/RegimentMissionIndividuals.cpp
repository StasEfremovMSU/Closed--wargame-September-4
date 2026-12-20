#include "RegimentMissionIndividuals.h"
#include "RegimentEraCatalog.h"
#include "RegimentMissionPreset.h"
#include "RegimentMissionScenario.h"

#include "Algo/Find.h"

#define LOCTEXT_NAMESPACE "RegimentMissionIndividuals"

TConstArrayView<FMissionIndividualProfile> MissionIndividualProfiles()
{
    using Kind = EMissionIndividualKind;
    using School = battle::MagicSchool;
    static const FMissionIndividualProfile Profiles[]{
        {Kind::Hero, TEXT("hero"), LOCTEXT("Hero", "Герой")},
        {Kind::Troll, TEXT("orc_troll"), LOCTEXT("Troll", "Тролль")},
        {Kind::BansrotMarshal, TEXT("bansrot_marshal"), LOCTEXT("BansrotMarshal", "Маршал Бансрота")},
        {Kind::Fire, TEXT("fire"), LOCTEXT("Fire", "Маг огня"), School::Fire},
        {Kind::Nature, TEXT("nature"), LOCTEXT("Nature", "Маг живой природы"), School::Nature},
        {Kind::Air, TEXT("air"), LOCTEXT("Air", "Маг воздуха"), School::Air},
        {Kind::Water, TEXT("water"), LOCTEXT("Water", "Маг воды"), School::Water},
        {Kind::Illusion, TEXT("illusion"), LOCTEXT("Illusion", "Маг иллюзий"), School::Illusion},
        {Kind::Grave, TEXT("grave"), LOCTEXT("Grave", "Некромант Долгой Ночи"), School::Grave},
        {Kind::Wolf, TEXT("wolf"), LOCTEXT("Wolf", "Шаман Снежного Волка"), School::Wolf},
        {Kind::Tiger, TEXT("tiger"), LOCTEXT("Tiger", "Шаман Саблезубого Тигра"), School::Tiger},
        {Kind::Aurochs, TEXT("aurochs"), LOCTEXT("Aurochs", "Шаман Каменного Тура"), School::Aurochs},
        {Kind::Thunder, TEXT("thunder"), LOCTEXT("Thunder", "Грозовой маг"), School::Thunder},
        {Kind::Absolute, TEXT("absolute"), LOCTEXT("Absolute", "Маг-Абсолют"), School::Absolute},
    };
    return MakeArrayView(Profiles);
}

const FMissionIndividualProfile* MissionIndividualProfile(EMissionIndividualKind Kind)
{
    return Algo::FindBy(MissionIndividualProfiles(), Kind, &FMissionIndividualProfile::Kind);
}

bool MissionCanRecruit(const FRegimentEraFaction& Faction, const FMissionIndividualProfile& Profile)
{
    if (Faction.Id == RegimentEraCatalog::BansrotFactionId)
        return Profile.Kind == EMissionIndividualKind::BansrotMarshal;
    switch (Profile.Kind)
    {
    case EMissionIndividualKind::Hero:
        return true;
    case EMissionIndividualKind::Troll:
        return Faction.InfantryProfiles.Contains(TEXT("orc_trolls"));
    case EMissionIndividualKind::Thunder:
    case EMissionIndividualKind::Absolute:
        return Faction.Id == TEXT("humans");
    default:
        return Faction.MagicSchools.Contains(Profile.School);
    }
}

int32 MissionIndividualCount(const FMissionPreset& Preset, int32 Team)
{
    int32 Count = 0;
    for (const auto& Entry : Preset.Individuals[Team])
        Count += int32(Entry.Kind != EMissionIndividualKind::None);
    return Count;
}

int32 MissionIndividualEquipmentCost(const FMissionPreset& Preset, int32 Team)
{
    int32 Coins = 0;
    for (const auto& Entry : Preset.Individuals[Team])
        if (const auto* Profile = MissionIndividualProfile(Entry.Kind);
            Entry.bMedallion && Profile && Profile->School != battle::MagicSchool::None)
            Coins += SimplificationMedallionPrice;
    return Coins;
}

battle::FormationFootprint MissionIndividualFootprint(EMissionIndividualKind Kind)
{
    return Kind == EMissionIndividualKind::Troll || Kind == EMissionIndividualKind::BansrotMarshal ? battle::FormationFootprint{1.5f, 1.5f}
        : battle::FormationFootprint{.6f, .6f};
}

#undef LOCTEXT_NAMESPACE
