#include "RegimentMissionPreset.h"
#include "RegimentEraCatalog.h"
#include "RegimentMergon.h"

#include "Algo/Find.h"
#include "Internationalization/Internationalization.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "RegimentMissionBuiltins"

namespace
{
const FGuid StirlingId(0x0C79AE21, 0xF7BC42D8, 0x91DE32A5, 0x598C19E9);
const FGuid ReserveId(0x3EAF8C19, 0x7A714ABD, 0x8F0107C4, 0x1C947D41);
const FGuid TacticsId(0x2C6CDE24, 0x1F8F47C4, 0x8A20B991, 0x284BDC14);
const FGuid HillHoldId(0xA16D79C4, 0xB2474F66, 0x98D7143E, 0x622FCE91);
const FGuid CannaeBenchmarkId(0x39FA5E9A, 0x273F4DCE, 0xB950627B, 0xFA9D8921);
const FGuid RetiredAncientRangeId(0x6C326E44, 0xB6484ABB, 0x893D83EE, 0xDB4F9D6F);
const FGuid RetiredPaviaId(0x27C8FD9B, 0xAA5B4EA2, 0x8C65042B, 0xBAE21B60);

bool IsEraMissionId(FGuid Id)
{
    return Id.IsValid() && Id != StirlingId && Id != ReserveId && Id != TacticsId && Id != HillHoldId &&
        Id != MissionSmokeExerciseId && Id != RetiredAncientRangeId && Id != RetiredPaviaId && Id != MissionPalaepaphosId;
}

void EmptyRoster(FMissionPreset& Preset)
{
    for (auto& Entry : Preset.Roster)
        Entry.bEnabled = false;
}

void Place(FMissionPreset& Preset, int32 Slot, FMissionRosterEntry Entry, float X, float Y, int32 Group = 2)
{
    Entry.Group = Group;
    Entry.StartX = X;
    Entry.StartY = Y;
    Preset.Roster[Slot] = Entry;
}

FMissionPreset StirlingPreset()
{
    FMissionPreset Preset;
    Preset.Name = LOCTEXT("StirlingTitle", "Стерлингский мост, 1297").ToString();
    Preset.Terrain = battle::MarchTerrain::StirlingBridge;
    Preset.Objective = { EMissionGoal::Crossing, MissionDefaultTimeLimit, 1, 1, 1 };
    Preset.bDirectDeployment = true;
    Preset.Briefing = LOCTEXT("StirlingBriefing",
        "Английский авангард у узкого моста через Форт. Шотландские копейщики ждут на выходе. "
        "Синим нужно удержать переправу до конца боя. Англия победит, если разгромит оборону "
        "или проведёт через мост хотя бы половину исходного состава одного полка в строю.").ToString();
    Preset.Sources = {
        TEXT("https://portal.historicenvironment.scot/apex/f?p=1505:300:::::VIEWTYPE,VIEWREF:designation,BTL28"),
        TEXT("https://portal.historicenvironment.scot/apex/f?p=1505:300:::::VIEWTYPE,VIEWREF:designation,SM8264")
    };
    EmptyRoster(Preset);
    Place(Preset, 0, {0, 0, 28}, -18.f, 0.f);
    Place(Preset, 1, {7, 0, 18}, -24.f, -10.f);
    Place(Preset, 2, {5, 0, 15}, -24.f, 10.f);
    FMissionRosterEntry Vanguard{0, 0};
    Vanguard.bCavalry = true;
    Vanguard.Mounted = 18;
    Place(Preset, MissionRegimentsPerTeam, Vanguard, 12.f, 0.f);
    Place(Preset, MissionRegimentsPerTeam + 1, {20, 2, 8}, 24.f, 0.f);
    Place(Preset, MissionRegimentsPerTeam + 2, {18, 0, 8}, 36.f, 0.f);
    return Preset;
}

FMissionPreset ReservePreset()
{
    FMissionPreset Preset;
    Preset.Name = LOCTEXT("ReserveTitle", "Учение · когда вводить резерв").ToString();
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.Objective = { EMissionGoal::ReserveExercise, MissionDefaultTimeLimit, 1, 1, 0 };
    Preset.Briefing = LOCTEXT("ReserveBriefing",
        "Под твоим командованием два синих полка. Передовой идёт в бой, второй ждёт приказа. "
        "Нажми «Ввести резерв», когда посчитаешь нужным. Цель — довести резерв до ближнего боя, "
        "пока у передового полка осталось не меньше половины состава. Нажатие отдаёт приказ с задержкой доставки.").ToString();
    EmptyRoster(Preset);
    Place(Preset, 0, {14, 4, 8}, -11.f, 0.f);
    Place(Preset, 1, {12, 0, 4}, -16.f, 9.f);
    Place(Preset, MissionRegimentsPerTeam, {33, 0, 8}, 12.f, 0.f);
    return Preset;
}

FMissionPreset HillHoldPreset()
{
    FMissionPreset Preset;
    if (const auto* Era = RegimentEraCatalog::Find(TEXT("ancient")))
        RegimentMissionPresets::ApplyEra(Preset, *Era);
    Preset.Name = LOCTEXT("HillHoldTitle", "Учение · удержать высоту").ToString();
    Preset.Terrain = battle::MarchTerrain::Hill;
    Preset.bDirectDeployment = true;
    Preset.Objective.Goal = EMissionGoal::HillHold;
    Preset.Briefing = FText::Format(LOCTEXT("HillHoldBriefing",
        "Займите вершину за {0} мин и удерживайте её {1} секунд подряд. "
        "На вершине должна оставаться хотя бы половина исходного состава одного синего полка. "
        "Оранжевые бойцы в строю прерывают отсчёт. "
        "Возьмите управление офицером, отдайте приказ «За мной», а на вершине прикажите полку «Стоять»."),
        Preset.Objective.TimeLimitSeconds / 60, MissionHillHoldSeconds).ToString();
    EmptyRoster(Preset);
    Place(Preset, 0, {20, 0, 6}, -20.f, 0.f);
    Place(Preset, 1, {14, 0, 4}, -26.f, -18.f);
    Place(Preset, MissionRegimentsPerTeam, {14, 0, 3}, 27.f, 0.f);
    Place(Preset, MissionRegimentsPerTeam + 1, {10, 0, 3}, 34.f, -16.f);
    return Preset;
}

FMissionPreset TacticsPreset()
{
    FMissionPreset Preset;
    Preset.Name = LOCTEXT("TacticsTitle", "Полигон · полковая тактика").ToString();
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.bDirectDeployment = true;
    Preset.Briefing = LOCTEXT("TacticsBriefing",
        "У каждой стороны два пехотных полка. У оранжевых есть отдельный конный отряд. "
        "Открой «Решения офицеров», чтобы следить за боевым духом, строем и направлением ударов. "
        "В копии миссии можно разрешить стрельбу по полкам в рукопашной и сравнить результаты.").ToString();
    EmptyRoster(Preset);
    Place(Preset, 0, {21, 0, 15}, -13.f, 0.f);
    Place(Preset, 1, {8, 15, 5}, -23.f, 3.f);
    FMissionRosterEntry Cavalry{0, 0};
    Cavalry.bCavalry = true;
    Cavalry.Mounted = 20;
    const int32 Orange = MissionRegimentsPerTeam;
    Place(Preset, Orange, {21, 0, 12}, 13.f, 0.f);
    Place(Preset, Orange + 1, {7, 14, 7}, 23.f, -3.f);
    Place(Preset, Orange + 2, Cavalry, 15.f, 16.f);
    Preset.Roster[Orange + 2].Group = 3;
    return Preset;
}

FMissionPreset SmokeExercisePreset()
{
    FMissionPreset Preset;
    Preset.Name = LOCTEXT("SmokeExerciseTitle", "Полигон · пороховой дым").ToString();
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.bDirectDeployment = true;
    Preset.bSmokeExercise = true;
    Preset.Briefing = LOCTEXT("SmokeExerciseBriefing",
        "Синий полк пороховых стрелков открывает огонь, когда противник сближается. "
        "После выстрелов облака дыма закрывают обзор и рассеиваются. "
        "У оранжевых есть конница на фланге. В замедлении легче увидеть дым и услышать приближение.").ToString();
    EmptyRoster(Preset);
    Place(Preset, 0, {0, 16}, -14.f, -4.f);
    Place(Preset, 1, {4, 0, 13}, -17.f, 13.f);
    Place(Preset, MissionRegimentsPerTeam, {20, 0, 8}, 14.f, -4.f);
    FMissionRosterEntry Cavalry{0, 0};
    Cavalry.bCavalry = true;
    Cavalry.Mounted = 14;
    Place(Preset, MissionRegimentsPerTeam + 1, Cavalry, 26.f, 13.f);
    return Preset;
}

FMissionPreset PalaepaphosPreset(const FRegimentEraDefinition& Era)
{
    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, Era);
    Preset.Era.BlueFaction = TEXT("greece");
    Preset.Era.OrangeFaction = TEXT("persia");
    Preset.Name = LOCTEXT("PalaepaphosTitle", "Палайпафос · осада, ок. 498 до н. э.").ToString();
    Preset.Terrain = battle::MarchTerrain::Palaepaphos;
    Preset.Field = {200, 122};
    Preset.Objective.TimeLimitSeconds = 20 * 60;
    Preset.bDirectDeployment = true;
    Preset.HistoricalIdentity = MissionPalaepaphosId;
    Preset.Briefing = LOCTEXT("PalaepaphosSkirmisherBriefing",
        "Персы идут на укрепления Марчелло с лестницами и катапультами. Тяжёлый таран бьёт внешние ворота, "
        "лёгкий следует через двор к внутренним. "
        "Кипрские пращники прикрывают ворота со стены и из двора. Если створки падут, "
        "сведите копейщиков у входа и прикройте двор. Разгромите осаждающих или к концу двадцатой "
        "минуты сохраните в строю большую долю исходного войска.").ToString();
    Preset.Sources = {
        TEXT("https://mc.dlib.nyu.edu/files/books/brill_awdl000095/brill_awdl000095_lo.pdf#page=145"),
        TEXT("https://www.hist.uzh.ch/de/fachbereiche/altegeschichte/lehrstuehle/kolb/forschung/angegeliederte_projekte/paphos/projects/north-east-gate.html"),
        TEXT("https://www.ucy.ac.cy/pulp/2006-2/"),
        TEXT("https://ucyweb.ucy.ac.cy/pulp/documents/Publications/Iacovou_M._2013_Paphos_before_Palaepapho.pdf")
    };
    EmptyRoster(Preset);
    const auto Fortress = battle::MarchFortressLayout(Preset.Field, Preset.Terrain);
    const float West = Fortress.center.x - Fortress.half_width;
    const float GateY = Fortress.center.y + Fortress.gate_y_offset;
    FMissionRosterEntry Javelinmen{0, 9};
    Javelinmen.InfantryProfile = TEXT("loose_javelin");
    FMissionRosterEntry Slingers{0, 9};
    Slingers.InfantryProfile = TEXT("loose_sling");
    Place(Preset, 0, {13, 14, 6}, West + 12.f, -8.f);
    Place(Preset, 1, {12, 12, 6}, West + 12.f, 13.f);
    // Leave the inner outlet clear and station the light companies to either side.
    Place(Preset, 2, Javelinmen, West + 12.f, 6.f);
    Place(Preset, 3, Slingers, West + 7.f, GateY + 14.5f);

    // Spearmen cover the courtyard flanks, with a sword reserve south of the gate road.
    Place(Preset, MissionRosterIndex(0, 4), {0, 0, 44}, West + 20.f, -17.f, 1);
    Place(Preset, MissionRosterIndex(0, 5), {0, 0, 44}, West + 20.f, 18.f, 3);
    Place(Preset, MissionRosterIndex(0, 6), {46, 0, 0}, West + 20.f, -5.f, 1);
    // Wide, shallow ranks fit inside the east wall and leave its ladder approach open.
    FMissionRosterEntry RearBowmen{0, 45};
    RearBowmen.FormationFiles = 9;
    FMissionRosterEntry RearSlingers = Slingers;
    RearSlingers.Archers = 49;
    RearSlingers.FormationFiles = 9;
    Place(Preset, MissionRosterIndex(0, 7), RearBowmen, West + 29.f, -16.f, 1);
    Place(Preset, MissionRosterIndex(0, 8), RearSlingers, West + 29.f, 16.f, 3);
    Place(Preset, MissionRosterIndex(0, 9), {22, 0, 25}, West + 30.f, -4.f);

    const auto PlacePersians = [&](int32 Slot, FMissionRosterEntry Entry, float Depth, float Y, int32 Group = 2)
    {
        Place(Preset, MissionRosterIndex(1, Slot), Entry, West - Depth, Y, Group);
    };
    PlacePersians(0, {21, 17, 0}, 39.f, GateY - 2.5f);
    PlacePersians(1, {20, 15, 5}, 46.f, -13.f);
    PlacePersians(2, {21, 12, 5}, 46.f, 24.f);
    PlacePersians(3, {0, 0, 28}, 45.f, -27.f);
    PlacePersians(4, {19, 14, 6}, 57.f, GateY);
    PlacePersians(5, Javelinmen, 31.f, GateY - 5.f);

    // The second javelin company deploys in the narrow lane between the gate road and the north ladder.
    FMissionRosterEntry SecondJavelinmen = Javelinmen;
    SecondJavelinmen.Archers = 57;
    SecondJavelinmen.FormationFiles = 4;
    PlacePersians(6, {0, 0, 58}, 66.f, -36.f, 1);
    PlacePersians(7, {57, 0}, 68.f, 31.f, 3);
    PlacePersians(8, {0, 56}, 74.f, -18.f, 1);
    PlacePersians(9, SecondJavelinmen, 20.8f, 11.8f, 3);
    PlacePersians(10, {0, 0, 59}, 83.f, -40.f, 1);
    PlacePersians(11, {58, 0}, 84.f, 38.f, 3);
    PlacePersians(12, {0, 60}, 94.f, -20.f, 1);
    PlacePersians(13, {26, 0, 36}, 96.f, 16.f, 3);
    PlacePersians(14, {34, 0, 29}, 109.f, GateY - 4.f);

    FMissionRosterEntry Battery;
    Battery.Platform = battle::BattlePlatform::Catapult;
    Battery.PlatformCount = 2;
    PlacePersians(15, Battery.Clamped(), 29.f, 44.f, 3);

    // Reinforcements fill out the second line and extend the assault to the south wall.
    PlacePersians(16, {42, 0, 33}, 7.f, -49.f, 1);
    PlacePersians(17, {24, 0, 44}, 32.f, -51.f, 1);
    PlacePersians(18, {0, 74}, 58.f, -51.f, 1);
    PlacePersians(19, {32, 0, 42}, 58.f, 48.f, 3);
    PlacePersians(20, {0, 76}, 81.f, 52.f, 3);
    PlacePersians(21, {44, 0, 27}, 112.f, -47.f, 1);
    PlacePersians(22, {0, 75}, 113.f, 48.f, 3);
    PlacePersians(23, {40, 0, 35}, 115.f, 23.f, 3);
    return Preset;
}

void DeployDaykanAssault(FMissionPreset& Preset)
{
    // Each original entry is a weight in the 10,000-figure deployment. Split the weights,
    // keeping odd soldiers with the first file. Both halves stay in the same assault lane.
    // Pair centres in the four assault ranks. Keep the two battery lanes clear between
    // the reserves and leave space around the centre road for the ram and its relief crew.
    constexpr battle::Vec3 Centres[] = {
        {-68,-20}, {-77,-55}, {-75,18}, {-88,-87}, {-88,52}, {-86,-20},
        {-105,-26}, {-91,-3}, {-102,-55}, {-102,18}, {-81,-117}, {-77,85},
        {-125,-87}, {-129,-57}, {-131,-23}, {-128,17}, {-132,50}, {-128,85},
        {-157,-104}, {-157,-68}, {-157,-31}, {-157,-4}, {-157,32}, {-162,70}
    };
    constexpr int32 Companies = UE_ARRAY_COUNT(Centres);
    static_assert(Companies * 2 + 2 <= MissionMaxRegimentsPerTeam);
    for (int32 Slot = 0; Slot < Companies; ++Slot)
    {
        auto& First = Preset.Roster[MissionRosterIndex(1, Slot)];
        auto& Second = Preset.Roster[MissionRosterIndex(1, Slot + Companies)];
        Second = First;
        for (auto Role : {&FMissionRosterEntry::Swords, &FMissionRosterEntry::Archers, &FMissionRosterEntry::Spearmen})
        {
            Second.*Role /= 2;
            First.*Role -= Second.*Role;
        }
        // Scale both dimensions by sqrt(1/2). Halving only the frontage creates deep
        // columns that cannot turn between the approaching towers and their escorts.
        First.FormationFiles = Second.FormationFiles = FMath::RoundToInt(First.FormationFiles * .707107f);
        const float Spacing = First.Archers ? 1.8f : 1.1f;
        const float Offset = .5f * Spacing * (First.FormationFiles + 1);
        First.StartX = Second.StartX = Centres[Slot].x;
        First.StartY = Centres[Slot].y - Offset;
        Second.StartY = Centres[Slot].y + Offset;
    }

    // Captured royal engines fire over the outer rampart at the west wall of the citadel.
    // Leave the ram road and both tower approaches clear.
    FMissionRosterEntry Battery;
    Battery.Platform = battle::BattlePlatform::Catapult;
    Battery.PlatformCount = 1;
    Battery.FactionOverride = TEXT("humans");
    Preset.Briefing += LOCTEXT("DaykanBatteries",
        "\n\nУ Легиона две трофейные катапульты. Каждая может выпустить 12 камней по западной стене цитадели. "
        "Прикройте возможные проломы.").ToString();
    Place(Preset, MissionRosterIndex(1, 2 * Companies), Battery.Clamped(), -123.f, -40.f, 1);
    Place(Preset, MissionRosterIndex(1, 2 * Companies + 1), Battery.Clamped(), -123.f, -7.f, 3);
}

struct FHistoricalPreset
{
    FMissionPresetListItem Item;
    FMissionPreset Preset;
};

TConstArrayView<FHistoricalPreset> HistoricalPresets()
{
    static const auto Presets = []
    {
        TArray<FHistoricalPreset> Loaded;
        const FString Directory = FPaths::ProjectContentDir() / TEXT("Battle/HistoricalPresets");
        for (auto Item : RegimentMissionPresets::List(Directory))
        {
            if (!IsEraMissionId(Item.Id) || RegimentEraCatalog::All().ContainsByPredicate(
                [&Item](const auto& Era) { return Era.MissionId == Item.Id; }))
                continue;

            FMissionPreset Preset;
            FText Error;
            if (!RegimentMissionPresets::Load(Directory, Item.Id, Preset, Error))
            {
                UE_LOG(LogTemp, Warning, TEXT("Could not load built-in historical mission %s: %s"),
                    *Item.Id.ToString(), *Error.ToString());
                continue;
            }
            if (Item.Id == MissionDaykanId)
                DeployDaykanAssault(Preset);
            Preset.EditableCopyId.Invalidate();
            Item.bBuiltIn = true;
            Item.bPlayableExercise = Item.Id == MissionWaterlooStressId;
            const bool bChronicle = Item.Id == MissionDaykanId || Item.Id == MissionSoLeylId ||
                Item.Id == MissionThirdOutpostId || Item.Id == MissionSinenaBridgeId;
            Item.bHistorical = Preset.Era.Id == MagicalMedievalEraId ? bChronicle :
                Item.Id != CannaeBenchmarkId && !Item.bPlayableExercise && Preset.Era.Id != TEXT("fantasy");
            Item.bPlayableFiction = Item.Id == MissionDaykanId;
            Item.EraId = Preset.Era.Id;
            if (Item.bHistorical)
                Preset.HistoricalIdentity = Item.Id;
            Loaded.Add({MoveTemp(Item), MoveTemp(Preset)});
        }
        return Loaded;
    }();
    return Presets;
}

FMissionPreset EraPreset(const FRegimentEraDefinition& Era)
{
    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, Era);
    Preset.Name = Era.MissionName;
    Preset.Briefing = Era.Briefing;
    Preset.Roster = Era.Roster;
    Preset.Terrain = Era.Terrain;
    if (Era.Id == MagicalMedievalEraId)
    {
        Preset.Id = Era.MissionId;
        Preset.Field = {126, 84};
        Preset.Objective = {EMissionGoal::Crossing, MissionDefaultTimeLimit, 2, 1, 0};
        Preset.bReadOnlyPreset = true;
    }
    Preset.bDirectDeployment = true;
    return Preset;
}

FMissionPreset FirstEncounterPreset(const FRegimentEraDefinition& Era)
{
    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, Era);
    Preset.Id = MissionFirstEncounterId;
    Preset.Era.BlueFaction = TEXT("humans");
    Preset.Era.OrangeFaction = TEXT("elves");
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.Field = {144, 106};
    Preset.Objective.TimeLimitSeconds = 270;
    Preset.bDirectDeployment = true;
    Preset.bReadOnlyPreset = true;
    EmptyRoster(Preset);

    // A four-file column on the road, with an escort on either shoulder.
    const auto March = [&](int32 Slot, FMissionRosterEntry Entry, float X, float Y, int32 Group)
    {
        Entry.FormationFiles = 4;
        Place(Preset, MissionRosterIndex(0, Slot), Entry, X, Y, Group);
    };
    March(0, {20, 0, 14}, -12.f, 0.f, 2);
    March(1, {0, 22}, -27.f, 0.f, 2);
    March(2, {24, 0, 8}, -42.f, 0.f, 2);
    March(3, {12, 0, 20}, -57.f, 0.f, 2);
    for (int32 Wing = 0; Wing < 2; ++Wing)
    {
        const int32 Slot = 4 + 3 * Wing;
        const int32 Group = Wing == 0 ? 1 : 3;
        const float Y = Wing == 0 ? -10.f : 10.f;
        March(Slot, {13, 0, 19}, -12.f, Y, Group);
        March(Slot + 1, {0, 23}, -31.f, Y, Group);
        March(Slot + 2, {21, 0, 10}, -50.f, Y, Group);
    }

    // Scouts pin the vanguard. The flanks close successively from front to rear.
    const auto Ambush = [&](int32 Slot, FMissionRosterEntry Entry, float X, float Y, int32 Group, int32 Arrival)
    {
        Entry.ArrivalSeconds = Arrival;
        Place(Preset, MissionRosterIndex(1, Slot), Entry, X, Y, Group);
    };
    Ambush(0, {0, 16, 22}, 14.f, -31.f, 1, 11);
    Ambush(1, {23, 0, 18}, 57.f, 0.f, 2, 12);
    Ambush(2, {0, 17, 21}, 14.f, 31.f, 3, 13);
    Ambush(3, {0, 24}, 24.f, 0.f, 2, 0);
    Ambush(4, {19, 0, 20}, 41.f, -11.f, 2, 0);
    Ambush(5, {19, 0, 20}, 41.f, 11.f, 2, 0);
    for (int32 Rank = 0; Rank < 3; ++Rank)
    {
        const float X = 2.f - 12.f * Rank;
        Ambush(6 + 2 * Rank, {0, 18, 19}, X, -31.f, 1, 15 + 3 * Rank);
        Ambush(7 + 2 * Rank, {0, 19, 18}, X, 31.f, 3, 16 + 3 * Rank);
    }
    RegimentMergon::ApplyEpisode(Preset);
    return Preset;
}

FText ElvenTimeScoutName()
{
    return LOCTEXT("ElvenTimeScout", "Дозор Межекроны");
}

FText BansrotName()
{
    return LOCTEXT("BansrotTitle", "Последний день королевства · Демоны Бансрота");
}

FMissionPreset BansrotPreset(const FRegimentEraDefinition& Era)
{
    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, Era);
    Preset.Id = MissionBansrotId;
    Preset.Name = BansrotName().ToString();
    Preset.Briefing = LOCTEXT("BansrotBriefing",
        "На равнине встали двадцать полков Медного Двора. Им навстречу идут три отряда демонов Бансрота Проклятого. "
        "Впереди один шагает Маршал. Стрелы и клинки бессильны против их доспехов. "
        "Сохраните рыцарям место для разгона и ударьте в открытый фланг, пока пехота держит строй.").ToString();
    Preset.Era.BlueFaction = TEXT("humans");
    Preset.Era.OrangeFaction = TEXT("bansrot");
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.Field = {300, 240};
    Preset.Objective.Goal = EMissionGoal::Eliminate;
    Preset.Objective.TimeLimitSeconds = 900;
    Preset.bRegimentTactics = true;
    Preset.bDirectDeployment = true;
    Preset.FigureTarget = 0; // Preserve the deliberately unequal troop counts.
    EmptyRoster(Preset);
    for (int32 Row = 0; Row < 4; ++Row)
        for (int32 File = 0; File < 5; ++File)
        {
            const bool bKnights = Row == 0 && (File == 0 || File == 4);
            FMissionRosterEntry Entry = Row == 2 ? FMissionRosterEntry(12, 72, 10)
                : Row == 0 ? FMissionRosterEntry(36, 0, 58) : FMissionRosterEntry(72, 0, 22);
            if (bKnights)
            {
                Entry.bCavalry = true;
                Entry.Mounted = 64;
            }
            Entry.FormationFiles = bKnights ? 12 : 16;
            Place(Preset, MissionRosterIndex(0, Row * 5 + File), Entry.Clamped(),
                -30.f - Row * 24.f, (File - 2) * 32.f, File < 2 ? 1 : File == 2 ? 2 : 3);
        }

    const TCHAR* Profiles[] = {TEXT("bansrot_chain"), TEXT("bansrot_sword"), TEXT("bansrot_flail")};
    for (int32 File = 0; File < 3; ++File)
    {
        FMissionRosterEntry Entry(27, 0);
        Entry.InfantryProfile = Profiles[File];
        Place(Preset, MissionRosterIndex(1, File), Entry.Clamped(), File == 1 ? 21.f : 26.f,
            (File - 1) * 24.f, File + 1);
    }
    auto& Monster = Preset.Individuals[1][0];
    Monster.Kind = EMissionIndividualKind::BansrotMarshal;
    Monster.StartX = 10.f;
    Monster.StartY = 0.f;
    return Preset;
}

FText FantasyFiguresName()
{
    return LOCTEXT("FantasyFigures", "Драконы и осадный обоз");
}

FMissionPreset FantasyFiguresPreset(const FRegimentEraDefinition& Era)
{
    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, Era);
    Preset.Id = MissionFantasyFiguresId;
    Preset.Name = FantasyFiguresName().ToString();
    Preset.Briefing = LOCTEXT("FantasyFiguresBriefing",
        "Перед эльфийским дозором — орочий вождь и осадный ящер. На обеих сторонах сражаются наёмники и драконы. "
        "У баллист работают расчёты Медного Двора, эльфов и Проклятого легиона. "
        "Выберите волшебницу в списке командиров, чтобы осмотреть поле с летучей ладьи.").ToString();
    Preset.Era.BlueFaction = TEXT("elves");
    Preset.Era.OrangeFaction = TEXT("orcs");
    Preset.Era.TimeLoadouts[0] = {30, battle::TimeRing::Range, true};
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.Field = {124, 84};
    Preset.Objective.Goal = EMissionGoal::Eliminate;
    Preset.bRegimentTactics = true;
    Preset.bDirectDeployment = true;
    EmptyRoster(Preset);

    const auto AddMercenaries = [&](int32 Team, int32 Slot, const TCHAR* Profile, float X, float Y)
    {
        FMissionRosterEntry Entry(1, 0);
        Entry.Mounted = 0;
        Entry.InfantryProfile = Profile;
        Entry.FactionOverride = TEXT("humans");
        Place(Preset, MissionRosterIndex(Team, Slot), Entry, X, Y, Slot % MissionGroupsPerTeam + 1);
    };
    const auto AddPlatform = [&](int32 Team, int32 Slot, battle::BattlePlatform Platform,
        float X, float Y, const TCHAR* Faction = TEXT(""))
    {
        FMissionRosterEntry Entry(0, 0);
        Entry.Platform = Platform;
        Entry.PlatformCount = 1;
        Entry.FactionOverride = Faction;
        Place(Preset, MissionRosterIndex(Team, Slot), Entry.Clamped(), X, Y, Slot % MissionGroupsPerTeam + 1);
    };
    using Platform = battle::BattlePlatform;
    AddMercenaries(0, 0, TEXT("fire_dragon"), -8.f, 0.f);
    AddPlatform(0, 1, Platform::Ballista, -22.f, -11.f);
    AddPlatform(0, 2, Platform::Ballista, -22.f, 11.f, TEXT("humans"));
    AddMercenaries(0, 3, TEXT("berserker_dual_swords"), -17.f, -23.f);
    AddMercenaries(0, 4, TEXT("berserker_sword_shield"), -17.f, 23.f);
    AddMercenaries(0, 5, TEXT("berserker_dual_axes"), -24.f, 0.f);
    AddMercenaries(1, 0, TEXT("ice_dragon"), 8.f, 0.f);
    AddPlatform(1, 1, Platform::Ballista, 22.f, 11.f, TEXT("undead"));
    AddPlatform(1, 3, Platform::Catapult, 24.f, 0.f);
    AddMercenaries(1, 4, TEXT("berserker_greatsword"), 17.f, 23.f);
    AddMercenaries(1, 5, TEXT("berserker_axe_shield"), 17.f, -23.f);
    return Preset;
}

FMissionPreset ElvenTimeScoutPreset(const FRegimentEraDefinition& Era)
{
    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, Era);
    Preset.Id = MissionElvenTimeScoutId;
    Preset.Name = ElvenTimeScoutName().ToString();
    Preset.Briefing = LOCTEXT("ElvenTimeScoutBriefing",
        "Орочий авангард вышел на опушку Межекроны. Синие — эльфийский дозор, оранжевые — орки. "
        "Выберите эльфийскую волшебницу в списке командиров и прикройте стрелков магией времени. "
        "Запас кристаллов, перстень и летучую ладью можно выбрать во вкладке армий перед боем.").ToString();
    Preset.Era.BlueFaction = TEXT("elves");
    Preset.Era.OrangeFaction = TEXT("orcs");
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.Field = {124, 84};
    Preset.Objective.Goal = EMissionGoal::Eliminate;
    Preset.bRegimentTactics = true;
    Preset.bDirectDeployment = true;
    EmptyRoster(Preset);
    Place(Preset, MissionRosterIndex(0, 0), {0, 0, 25}, -20.f, 0.f);
    Place(Preset, MissionRosterIndex(0, 1), {0, 22}, -24.f, -13.f, 1);
    FMissionRosterEntry Riders;
    Riders.bCavalry = true;
    Riders.Mounted = 15;
    Place(Preset, MissionRosterIndex(0, 2), Riders, -22.f, 17.f, 3);
    Place(Preset, MissionRosterIndex(1, 0), {32, 0}, 19.f, 0.f);
    Place(Preset, MissionRosterIndex(1, 1), {0, 19}, 23.f, 13.f, 1);
    Place(Preset, MissionRosterIndex(1, 2), {0, 0, 24}, 21.f, -17.f, 3);
    return Preset;
}

struct FLargeMap
{
    FGuid Id;
    FGuid SourceId;
    FText Name;
    battle::MarchField Field;
    int32 InfantryPercent;
    float DepthScale;
    float FrontageScale;
    int32 EncounterSeed = INDEX_NONE;
};

TConstArrayView<FLargeMap> LargeMaps()
{
    static const FLargeMap Maps[] = {
        {MissionLargeCopperRoadBridgeId, MissionCopperRoadBridgeId,
            LOCTEXT("LargeCopperRoadBridge", "Медный Тракт · Большая переправа"),
            {190, 132}, 200, 1.28f, 1.22f},
        {MissionLargeSoLeylId, MissionSoLeylId,
            LOCTEXT("LargeSoLeyl", "Со-Лейл · Берега Сухого моря"),
            {216, 150}, 150, 1.19f, 1.26f},
        {MissionLargeThirdOutpostId, MissionThirdOutpostId,
            LOCTEXT("LargeThirdOutpost", "Третья застава · Подножие Дрикха"),
            {306, 216}, 150, 1.16f, 1.22f},
        {MissionLargeOpenFieldEncounterId, MissionRandomEncounterId,
            LOCTEXT("LargeOpenFieldEncounter", "Пустошь соляных столбов"),
            {252, 156}, 200, 1.30f, 1.40f, 0},
        {MissionLargeHillEncounterId, MissionRandomEncounterId,
            LOCTEXT("LargeHillEncounter", "Сторожевой бугор"),
            {210, 144}, 175, 1.22f, 1.25f, 1},
        {MissionLargeStoneWallsEncounterId, MissionRandomEncounterId,
            LOCTEXT("LargeStoneWallsEncounter", "Разорённая усадьба"),
            {216, 144}, 150, 1.25f, 1.12f, 2},
    };
    return Maps;
}

bool LoadLargeMap(const FLargeMap& Map, FMissionPreset& OutPreset)
{
    FMissionPreset Preset;
    const bool bLoaded = Map.EncounterSeed == INDEX_NONE
        ? RegimentMissionPresets::LoadBuiltIn(Map.SourceId, Preset)
        : RegimentMissionPresets::LoadEncounter(Map.EncounterSeed, Preset);
    if (!bLoaded)
        return false;

    const auto OriginalField = Preset.Field;
    Preset.Id = Map.Id;
    Preset.Name = Map.Name.ToString();
    Preset.Field = Map.Field;
    Preset.bReadOnlyPreset = true;
    const auto ScaleInfantry = [&Map](int32 Count)
    {
        return FMath::DivideAndRoundUp(Count * Map.InfantryPercent, 100);
    };
    for (int32 Index = 0; Index < MissionRosterCapacity; ++Index)
    {
        auto& Entry = Preset.Roster[Index];
        if (!Entry.bEnabled)
            continue;

        const bool bPlatform = Entry.Platform != battle::BattlePlatform::None;
        // Keep authored formation files so larger units grow in depth at bridges and gates.
        if (!Entry.bCavalry && !bPlatform && Entry.InfantryProfile != TEXT("orc_trolls"))
        {
            Entry.Swords = ScaleInfantry(Entry.Swords);
            Entry.Archers = ScaleInfantry(Entry.Archers);
            Entry.Spearmen = ScaleInfantry(Entry.Spearmen);
        }

        // The outpost's existing courtyard and catapult firing position stay tied to the walls.
        if (Preset.Terrain == battle::MarchTerrain::ThirdOutpost && (MissionTeam(Index) == 1 || bPlatform))
            continue;
        const auto Start = MissionStartingPosition(Index, Entry, OriginalField);
        Entry.StartX = Start.x * Map.DepthScale;
        Entry.StartY = Start.y * Map.FrontageScale;
        // Leave a full regiment's landing space between the ford and the enlarged orc center.
        if (Map.Id == MissionLargeSoLeylId && MissionTeam(Index) == 0 && MissionGroup(Index, Entry) == 2)
            *Entry.StartX -= 15.f;
    }

    RegimentMergon::ApplyEpisode(Preset);
    FText Error;
    if (!RegimentMissionPresets::Validate(Preset, Error))
    {
        UE_LOG(LogTemp, Warning, TEXT("Could not load large map %s: %s"),
            *Map.Id.ToString(), *Error.ToString());
        return false;
    }
    OutPreset = MoveTemp(Preset);
    return true;
}
}

TArray<FMissionPresetListItem> RegimentMissionPresets::BuiltIns()
{
    TArray<FMissionPresetListItem> Presets = {
        {FGuid(), LOCTEXT("DefaultTitle", "Тестовая миссия").ToString(), true},
        {StirlingId, LOCTEXT("StirlingTitle", "Стерлингский мост, 1297").ToString(), true, {}, false, true},
        {ReserveId, LOCTEXT("ReserveTitle", "Учение · когда вводить резерв").ToString(), true, {}, true},
        {HillHoldId, LOCTEXT("HillHoldTitle", "Учение · удержать высоту").ToString(), true, {}, true},
        {TacticsId, LOCTEXT("TacticsTitle", "Полигон · полковая тактика").ToString(), true, {}, true},
        {MissionSmokeExerciseId, LOCTEXT("SmokeExerciseTitle", "Полигон · пороховой дым").ToString(), true}
    };
    for (const FRegimentEraDefinition& Era : RegimentEraCatalog::All())
        if (IsEraMissionId(Era.MissionId) && CurrentPlayableMissionId(Era.MissionId) == Era.MissionId)
            Presets.Add({Era.MissionId, Era.MissionName, true, Era.Id, false, false,
                Era.Id == MagicalMedievalEraId});
    if (RegimentEraCatalog::Find(MagicalMedievalEraId))
    {
        for (const auto& Episode : RegimentMergon::Episodes())
            Presets.Add({Episode.Id, Episode.MenuName(), true, MagicalMedievalEraId, false, true, false, true});
        Presets.Add({MissionRandomEncounterId, LOCTEXT("RandomEncounter", "Случайная встреча").ToString(),
            true, MagicalMedievalEraId, false, false, true});
        Presets.Add({MissionElvenTimeScoutId, ElvenTimeScoutName().ToString(),
            true, MagicalMedievalEraId, false, false, true});
        Presets.Add({MissionBansrotId, BansrotName().ToString(),
            true, MagicalMedievalEraId, false, false, true});
        Presets.Add({MissionFantasyFiguresId, FantasyFiguresName().ToString(),
            true, MagicalMedievalEraId, false, false, true});
        for (const auto& Map : LargeMaps())
        {
            if (RegimentMergon::FindEpisode(Map.Id))
                continue;
            const bool bChronicle = Map.Id == MissionLargeThirdOutpostId;
            Presets.Add({Map.Id, Map.Name.ToString(), true, MagicalMedievalEraId, false, bChronicle, false, true});
        }
    }
    if (const auto* Era = RegimentEraCatalog::Find(TEXT("ancient")))
    {
        Presets.Add({MissionPalaepaphosId, PalaepaphosPreset(*Era).Name,
            true, TEXT("ancient"), false, true});
    }
    for (const auto& Historical : HistoricalPresets())
        if (CurrentPlayableMissionId(Historical.Item.Id) == Historical.Item.Id &&
            !RegimentMergon::FindEpisode(Historical.Item.Id))
            Presets.Add(Historical.Item);
    return Presets;
}

bool RegimentMissionPresets::LoadEncounter(int32 Seed, FMissionPreset& OutPreset)
{
    if (Seed < 0)
        return false;
    const FGuid Variants[] = {
        FGuid(0xC965BA38, 0x8B434423, 0xAF86A490, 0x7DE10BCD),
        FGuid(0x504E93F4, 0xAD0543E2, 0x905848D6, 0x28BFC720),
        FGuid(0x0B3FA1ED, 0xE4054347, 0xA48EB26B, 0x5F319C72)
    };
    const FString Directory = FPaths::ProjectContentDir() / TEXT("Battle/eras/08_magical_medieval/presets");
    FMissionPreset Preset;
    FText Error;
    const FGuid Variant = Variants[Seed % UE_ARRAY_COUNT(Variants)];
    if (!Load(Directory, Variant, Preset, Error))
    {
        UE_LOG(LogTemp, Warning, TEXT("Could not load encounter variant %s: %s"),
            *Variant.ToString(), *Error.ToString());
        return false;
    }
    Preset.EditableCopyId.Invalidate();
    Preset.EncounterSeed = Seed;
    Preset.bReadOnlyPreset = true;
    OutPreset = MoveTemp(Preset);
    return true;
}

bool RegimentMissionPresets::LoadBuiltIn(FGuid Id, FMissionPreset& OutPreset)
{
    if (const auto* Map = Algo::FindBy(LargeMaps(), Id, &FLargeMap::Id))
        return LoadLargeMap(*Map, OutPreset);
    if (Id == MissionRandomEncounterId)
        return LoadEncounter(0, OutPreset);
    if (const auto* Era = RegimentEraCatalog::Find(MagicalMedievalEraId);
        Era && RegimentMergon::LoadStandalone(Id, *Era, OutPreset))
        return true;
    if (Id == MissionBansrotId || Id == MissionFantasyFiguresId || Id == MissionElvenTimeScoutId || Id == MissionFirstEncounterId)
    {
        const auto* Era = RegimentEraCatalog::Find(MagicalMedievalEraId);
        if (!Era)
            return false;
        if (Id == MissionBansrotId)
            OutPreset = BansrotPreset(*Era);
        else if (Id == MissionFantasyFiguresId)
            OutPreset = FantasyFiguresPreset(*Era);
        else if (Id == MissionFirstEncounterId)
            OutPreset = FirstEncounterPreset(*Era);
        else
            OutPreset = ElvenTimeScoutPreset(*Era);
    }
    else if (Id == StirlingId)
    {
        OutPreset = StirlingPreset();
        OutPreset.HistoricalIdentity = Id;
    }
    else if (Id == ReserveId)
        OutPreset = ReservePreset();
    else if (Id == TacticsId)
        OutPreset = TacticsPreset();
    else if (Id == HillHoldId)
        OutPreset = HillHoldPreset();
    else if (Id == MissionSmokeExerciseId)
        OutPreset = SmokeExercisePreset();
    else if (Id == MissionPalaepaphosId)
    {
        const auto* Era = RegimentEraCatalog::Find(TEXT("ancient"));
        if (!Era)
            return false;
        OutPreset = PalaepaphosPreset(*Era);
    }
    else if (!Id.IsValid())
    {
        OutPreset = FMissionPreset{};
        OutPreset.Name = LOCTEXT("DefaultTitle", "Тестовая миссия").ToString();
    }
    else
    {
        for (const FRegimentEraDefinition& Era : RegimentEraCatalog::All())
        {
            if (Id != Era.MissionId)
                continue;
            OutPreset = EraPreset(Era);
            return true;
        }
        for (const auto& Historical : HistoricalPresets())
        {
            if (Id == Historical.Item.Id)
            {
                OutPreset = Historical.Preset;
                if (Id == MissionSinenaBridgeId)
                {
                    OutPreset.Id = Id;
                    RegimentMergon::ApplyEpisode(OutPreset);
                }
                return true;
            }
        }
        return false;
    }
    return true;
}

#undef LOCTEXT_NAMESPACE
