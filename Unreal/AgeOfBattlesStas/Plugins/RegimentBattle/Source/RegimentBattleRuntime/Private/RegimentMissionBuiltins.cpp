#include "RegimentMissionPreset.h"
#include "RegimentEraCatalog.h"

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
const FGuid AncientRangeId(0x6C326E44, 0xB6484ABB, 0x893D83EE, 0xDB4F9D6F);

bool IsEraMissionId(FGuid Id)
{
    return Id.IsValid() && Id != StirlingId && Id != ReserveId && Id != TacticsId && Id != HillHoldId &&
        Id != MissionSmokeExerciseId && Id != AncientRangeId && Id != MissionAntiqueFortressId &&
        Id != MissionAntiqueFortressAttackId && Id != MissionPalaepaphosId;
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
    Preset.Objective = { EMissionGoal::Crossing, 120, 1, 1, 1 };
    Preset.bDirectDeployment = true;
    Preset.Briefing = LOCTEXT("StirlingBriefing",
        "11 сентября 1297 года шотландцы атаковали английские силы у узкого моста через Форт. "
        "Синие — Шотландия, оранжевые — Англия. Держите шотландских копейщиков у выхода с моста, "
        "пока английский авангард отделён от остальной армии. "
        "Река спрямлена, ширина моста, численность, позиции и время заданы для игрового эпизода. "
        "Источники — реестр полей сражений Historic Environment Scotland (BTL28) и запись об остатках моста (SM8264).").ToString();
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
    Preset.Objective = { EMissionGoal::ReserveExercise, 60, 1, 1, 0 };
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
    Preset.Objective.TimeLimitSeconds = 90;
    Preset.Briefing = FText::Format(LOCTEXT("HillHoldBriefing",
        "За 90 секунд займите вершину и удерживайте её {0} секунд подряд. "
        "На вершине должна оставаться хотя бы половина исходного состава одного синего полка. "
        "Оранжевые бойцы в строю прерывают отсчёт. "
        "Возьмите управление офицером, отдайте приказ «За мной», а на вершине прикажите полку «Стоять»."),
        MissionHillHoldSeconds).ToString();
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

FMissionPreset AncientRangePreset(const FRegimentEraDefinition& Era)
{
    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, Era);
    Preset.Era.BlueFaction = TEXT("persia");
    Preset.Era.OrangeFaction = TEXT("carthage");
    Preset.Name = LOCTEXT("AncientRangeTitle", "Полигон · катапульты, баллисты и колесницы").ToString();
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.bDirectDeployment = true;
    Preset.Briefing = LOCTEXT("AncientRangeBriefing",
        "Учебный бой Персии и Карфагена. Слева у персов стоят две катапульты, справа две баллисты. "
        "Карфаген выставил против катапульт африканских слонов, а против баллист пехоту. "
        "Персидские индийские слоны и серпоносные колесницы поддерживают свои полки. "
        "Катапульта стреляет по дуге на 10–40 м. Баллиста остаётся на месте и стреляет по прямой до 30 м. "
        "Экипаж слона стреляет из лука. Для удара колесницам нужен разгон.").ToString();

    EmptyRoster(Preset);
    const auto PlacePlatform = [&Preset](int32 Slot, battle::BattlePlatform Type, int32 Count, float X, float Y, int32 Group)
    {
        FMissionRosterEntry Entry;
        Entry.Platform = Type;
        Entry.PlatformCount = Count;
        Place(Preset, Slot, Entry.Clamped(), X, Y);
        Preset.Roster[Slot].Group = Group;
    };
    using enum battle::BattlePlatform;
    Place(Preset, 0, {18, 5, 10}, -11.f, 0.f);
    PlacePlatform(1, IndianElephant, 2, -18.f, -9.f, 2);
    PlacePlatform(2, ScythedChariot, 3, -15.f, 11.f, 3);
    PlacePlatform(3, Catapult, 2, -20.f, -23.f, 1);
    PlacePlatform(4, Ballista, 2, -12.f, 23.f, 3);
    const int32 Orange = MissionRegimentsPerTeam;
    Place(Preset, Orange, {22, 6, 10}, 12.f, 0.f);
    PlacePlatform(Orange + 1, AfricanElephant, 2, 12.f, -21.f, 1);
    Place(Preset, Orange + 2, {16, 0, 8}, 9.f, 23.f);
    Preset.Roster[Orange + 2].Group = 3;
    return Preset;
}

FMissionPreset AntiqueFortressPreset(const FRegimentEraDefinition& Era, bool bAttack)
{
    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, Era);
    Preset.Era.BlueFaction = bAttack ? TEXT("persia") : TEXT("greece");
    Preset.Era.OrangeFaction = bAttack ? TEXT("greece") : TEXT("persia");
    Preset.Name = (bAttack
        ? LOCTEXT("AntiqueFortressAttackTitle", "Полигон · Штурм античной крепости")
        : LOCTEXT("AntiqueFortressTitle", "Полигон · Оборона античной крепости")).ToString();
    Preset.Terrain = battle::MarchTerrain::AntiqueFortress;
    Preset.Field = {200, 122};
    Preset.Objective.TimeLimitSeconds = MissionMaxTimeLimit;
    Preset.bDirectDeployment = true;
    Preset.Briefing = (bAttack
        ? LOCTEXT("AntiqueFortressAttackBriefing",
            "Персидская армия подходит с запада. Используйте катапульты, таран и осадную лестницу. "
            "Чтобы назначить цель катапульте, возьмите управление офицером её батареи. "
            "Греки держат стены и башни. На штурм отведено десять минут боя.")
        : LOCTEXT("AntiqueFortressBriefing",
            "Греческие стрелки и баллисты держат крепость. Два пехотных полка ждут во дворе, "
            "персы подходят с запада. Пеший офицер может подняться по внутренней лестнице. "
            "Через панель Tab отдавайте приказы ближайшим постам и пополняйте их из резерва.")).ToString();
    EmptyRoster(Preset);
    const auto Fortress = battle::MarchFortressLayout(Preset.Field);
    const float West = Fortress.center.x - Fortress.half_width;
    const int32 Defender = bAttack ? MissionRegimentsPerTeam : 0;
    const int32 AttackingTeam = bAttack ? 0 : 1;
    const int32 Attacker = MissionRosterIndex(AttackingTeam, 0);
    Place(Preset, Defender, {10, 13, 9}, West + 9.f, -8.f);
    Place(Preset, Defender + 1, {12, 12, 6}, West + 9.f, 8.f);
    Place(Preset, Attacker, {17, 18, 8}, West - 44.f, 0.f);
    Place(Preset, Attacker + 1, {20, 12, 10}, West - 47.f, -15.f);
    Place(Preset, Attacker + 2, {18, 12, 10}, West - 47.f, 15.f);
    Place(Preset, Attacker + 3, {0, 28, 0}, West - 40.f, -25.f);
    FMissionRosterEntry Catapult;
    Catapult.Platform = battle::BattlePlatform::Catapult;
    Catapult.PlatformCount = 1;
    Place(Preset, Attacker + 4, Catapult.Clamped(), West - 30.f, -13.f, 1);
    Place(Preset, Attacker + 5, Catapult.Clamped(), West - 34.f, 13.f, 3);
    // The second line starts behind the flank infantry, clear of the ram approach.
    Place(Preset, MissionRosterIndex(AttackingTeam, 6), {6, 0, 19}, West - 57.f, -16.f);
    Place(Preset, MissionRosterIndex(AttackingTeam, 7), {23, 0, 7}, West - 57.f, 16.f);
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
    Preset.Objective.TimeLimitSeconds = MissionMaxTimeLimit;
    Preset.bDirectDeployment = true;
    Preset.HistoricalIdentity = MissionPalaepaphosId;
    Preset.Briefing = LOCTEXT("PalaepaphosSkirmisherBriefing",
        "Кипр, современная Куклия, около 498 года до н. э. В ходе Ионийского восстания "
        "персидские силы подходят к укреплениям Марчелло. Вы командуете киприотами. Держите ворота "
        "и прикройте двор, если таран проломит створки. На бой отведено десять минут.\n\n"
        "У обеих сторон есть отряды метателей дротиков. Кипрские пращники прикрывают ворота со стены и из двора.\n\n"
        "Карта в сжатом масштабе передаёт раскопанный северо-восточный участок. Он обращён к игровому "
        "западу. Излом подхода, ров и насыпь схематично показаны в пределах игрового поля. Двор, "
        "тыльные стены и жилые кварталы за ними воссозданы условно. Ров и насыпь основаны на интерпретации "
        "швейцарско-германской экспедиции, которую пересматривают исследователи Университета Кипра. Греческие модели "
        "представляют киприотов. Таран и лестницы "
        "служат игровой механике.").ToString();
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
    Place(Preset, 2, Javelinmen, West + 7.f, GateY - 5.f);
    Place(Preset, 3, Slingers, West + 7.f, GateY + 12.f);
    const int32 Persia = MissionRosterIndex(1, 0);
    Place(Preset, Persia, {21, 17, 0}, West - 39.f, GateY - 2.5f);
    Place(Preset, Persia + 1, {20, 15, 5}, West - 46.f, -13.f);
    Place(Preset, Persia + 2, {21, 12, 5}, West - 46.f, 24.f);
    Place(Preset, Persia + 3, {0, 0, 28}, West - 45.f, -27.f);
    Place(Preset, Persia + 4, {19, 14, 6}, West - 57.f, GateY);
    Place(Preset, Persia + 5, Javelinmen, West - 31.f, GateY - 5.f);
    return Preset;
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
            Preset.EditableCopyId.Invalidate();
            Item.bBuiltIn = true;
            Item.bPlayableExercise = Item.Id == MissionWaterlooStressId;
            Item.bHistorical = Item.Id != CannaeBenchmarkId && !Item.bPlayableExercise && Preset.Era.Id != TEXT("fantasy");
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
    Preset.bDirectDeployment = true;
    return Preset;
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
        if (IsEraMissionId(Era.MissionId))
            Presets.Add({Era.MissionId, Era.MissionName, true, Era.Id});
    if (RegimentEraCatalog::Find(TEXT("ancient")))
        Presets.Add({AncientRangeId, LOCTEXT("AncientRangeTitle", "Полигон · катапульты, баллисты и колесницы").ToString(),
            true, TEXT("ancient"), false, false, true});
    if (const auto* Era = RegimentEraCatalog::Find(TEXT("ancient")))
    {
        Presets.Add({MissionAntiqueFortressId, AntiqueFortressPreset(*Era, false).Name,
            true, TEXT("ancient"), false, false, true});
        Presets.Add({MissionAntiqueFortressAttackId, AntiqueFortressPreset(*Era, true).Name,
            true, TEXT("ancient"), false, false, true});
        Presets.Add({MissionPalaepaphosId, PalaepaphosPreset(*Era).Name,
            true, TEXT("ancient"), false, true});
    }
    for (const auto& Historical : HistoricalPresets())
        Presets.Add(Historical.Item);
    return Presets;
}

bool RegimentMissionPresets::LoadBuiltIn(FGuid Id, FMissionPreset& OutPreset)
{
    if (Id == StirlingId)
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
    else if (Id == AncientRangeId)
    {
        const auto* Era = RegimentEraCatalog::Find(TEXT("ancient"));
        if (!Era)
            return false;
        OutPreset = AncientRangePreset(*Era);
    }
    else if (Id == MissionAntiqueFortressId || Id == MissionAntiqueFortressAttackId)
    {
        const auto* Era = RegimentEraCatalog::Find(TEXT("ancient"));
        if (!Era)
            return false;
        OutPreset = AntiqueFortressPreset(*Era, Id == MissionAntiqueFortressAttackId);
    }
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
                return true;
            }
        }
        return false;
    }
    return true;
}

#undef LOCTEXT_NAMESPACE
