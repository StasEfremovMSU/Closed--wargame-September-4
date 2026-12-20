#include "RegimentMergon.h"

#include "Algo/Find.h"
#include "Containers/Map.h"
#include "RegimentEraCatalog.h"

#include <algorithm>

#define LOCTEXT_NAMESPACE "RegimentMergon"

namespace
{
using Feature = battle::TerrainFeature;
using Kind = EMissionIndividualKind;
using Structure = EMergonStructure;

const FGuid TimeCup(0xEAA66B67, 0xD97D4A56, 0x82CEB349, 0x6E834E6F);
const FGuid GoldenLion(0x18627BCD, 0x68974E3C, 0xA25685F0, 0x263244F1);
const FGuid MageCouncil(0x32F313E6, 0x763B4F84, 0xB9AA7FE7, 0xFD806F59);
const FGuid BloodScorpion(0xB853FB46, 0x360E4562, 0x8B0CD063, 0xD14642CB);

constexpr battle::Vec3 CupClearing{68.f, -40.f, 0.f};
constexpr battle::Vec3 ReliefPoint{74.f, 34.f, 0.f};
constexpr battle::Vec3 LegionCamp{68.f, 2.f, 0.f};

FMergonTerrainPiece Patch(Feature Type, float X0, float Y0, float X1, float Y1)
{
    return {{X0, Y0, X1, Y1, false, Type}};
}

FMergonTerrainPiece Barrier(Structure Type, float X0, float Y0, float X1, float Y1)
{
    return {{X0, Y0, X1, Y1, true, Feature::Barrier}, Type};
}

FMergonLayout UmbralFortress()
{
    FMergonLayout Layout;
    auto& Fort = Layout.Fortress.Emplace();
    const auto Bounds = Fort.Bounds();
    const float West = Bounds.min_x;
    const float East = Bounds.max_x;
    const float South = Bounds.min_y;
    const float North = Bounds.max_y;
    const float Wall = Fort.WallThickness;
    const float Tower = Fort.TowerWidth;
    const float GateSouth = Fort.CenterY - .5f * Fort.GateWidth;
    const float GateNorth = Fort.CenterY + .5f * Fort.GateWidth;
    Layout.Landmark = Fort.GateCenter();
    Layout.Pieces = {
        Patch(Feature::Road, -180.f, Fort.CenterY - 5.f, East - 26.f, Fort.CenterY + 5.f),
        Barrier(Structure::FortressWall, West, South + Tower, West + Wall, GateSouth - Tower),
        Barrier(Structure::FortressWall, West, GateNorth + Tower, West + Wall, North - Tower),
        Barrier(Structure::FortressWall, East - Wall, South + Tower, East, North - Tower),
        Barrier(Structure::FortressWall, West + Tower, South, East - Tower, South + Wall),
        Barrier(Structure::FortressWall, West + Tower, North - Wall, East - Tower, North),
        Barrier(Structure::FortressTower, West, GateSouth - Tower, West + Tower, GateSouth),
        Barrier(Structure::FortressTower, West, GateNorth, West + Tower, GateNorth + Tower),
        Barrier(Structure::FortressTower, West, South, West + Tower, South + Tower),
        Barrier(Structure::FortressTower, West, North - Tower, West + Tower, North),
        Barrier(Structure::FortressTower, East - Tower, South, East, South + Tower),
        Barrier(Structure::FortressTower, East - Tower, North - Tower, East, North),
    };
    return Layout;
}

void Place(FMissionPreset& Preset, int32 Team, int32 Slot, FMissionRosterEntry Entry,
    float X, float Y, int32 Group, int32 Files = 0)
{
    Entry.Group = Group;
    Entry.FormationFiles = Files;
    Entry.StartX = X;
    Entry.StartY = Y;
    Preset.Roster[MissionRosterIndex(Team, Slot)] = MoveTemp(Entry);
}

void SetIndividual(FMissionPreset& Preset, int32 Team, int32 Slot, Kind Role, float X, float Y)
{
    Preset.Individuals[Team][Slot] = {Role, false, X, Y};
}

void SetBreakthrough(FMissionPreset& Preset, battle::Vec3 Target, float Radius, int32 Group, int32 Required)
{
    Preset.Objective.Goal = EMissionGoal::Breakthrough;
    Preset.Objective.RequiredRegiments = Required;
    Preset.Objective.Breakthrough = FMissionBreakthrough{Target.x, Target.y, Radius, Group};
}

void MakeTimeCup(FMissionPreset& Preset)
{
    Preset.Field = {184, 136};
    Preset.Era.OrangeFaction = TEXT("orcs");
    Preset.Objective.TimeLimitSeconds = 210;
    SetBreakthrough(Preset, CupClearing, 12.f, 1, 1);
    FMissionRosterEntry Escort{0, 15, 5};
    Escort.FactionOverride = TEXT("elves");
    Place(Preset, 0, 0, {13, 0, 8}, -45.f, 0.f, 1, 5);
    Place(Preset, 0, 1, Escort, -59.f, 13.f, 2, 6);
    Place(Preset, 0, 2, {0, 13}, -65.f, -8.f, 3, 5);
    Place(Preset, 1, 0, {17, 0, 4}, 42.f, -24.f, 2, 5);
    Place(Preset, 1, 1, {0, 13}, 61.f, -55.f, 1, 6);
    Place(Preset, 1, 2, {12, 0, 7}, 76.f, -19.f, 3, 5);
    Place(Preset, 0, 3, {11, 0, 15}, -44.f, -17.f, 3, 6);
    Place(Preset, 0, 4, Escort, -41.f, 18.f, 2, 6);
    Place(Preset, 0, 5, {19, 0, 6}, -76.f, 7.f, 2, 6);
    Place(Preset, 1, 3, {14, 0, 11}, 44.f, -51.f, 1, 6);
    Place(Preset, 1, 4, {0, 21}, 78.f, -48.f, 2, 6);
    Place(Preset, 1, 5, {16, 0, 10}, 49.f, 6.f, 3, 6);
    SetIndividual(Preset, 0, 0, Kind::Hero, -53.f, -7.f);
}

void MakeGoldenLion(FMissionPreset& Preset)
{
    const auto& Fort = *RegimentMergon::FindLayout(Preset.Id)->Fortress;
    const float West = Fort.FrontX;
    const float Gate = Fort.CenterY;
    Preset.Field = {520, 390};
    Preset.Objective.TimeLimitSeconds = 360;
    Place(Preset, 0, 0, {26, 0, 16}, West - 69.f, Gate, 2, 8);
    Place(Preset, 0, 1, {0, 23}, West - 82.f, Gate - 21.f, 1, 8);
    Place(Preset, 0, 2, {22, 8, 8}, West - 94.f, Gate + 22.f, 3, 8);
    Place(Preset, 0, 3, {19, 0, 13}, West - 111.f, Gate + 4.f, 2, 7);
    Place(Preset, 1, 0, {36, 0, 12}, West + 30.f, Gate, 2, 7);
    Place(Preset, 1, 1, {0, 0, 37}, West + 50.f, Gate - 14.f, 1, 7);
    Place(Preset, 1, 2, {0, 24}, West + 53.f, Gate + 16.f, 3, 7);
    Place(Preset, 1, 3, {32, 0, 8}, West + 76.f, Gate, 2, 7);
    for (int32 Wing = 0; Wing < 2; ++Wing)
    {
        const int32 Slot = 4 + 3 * Wing;
        const int32 Group = Wing == 0 ? 1 : 3;
        const float Side = Wing == 0 ? -1.f : 1.f;
        Place(Preset, 0, Slot, {31, 0, 22}, West - 65.f, Gate + Side * 44.f, Group, 9);
        Place(Preset, 0, Slot + 1, {0, 32}, West - 92.f, Gate + Side * 55.f, Group, 9);
        Place(Preset, 0, Slot + 2, {19, 0, 31}, West - 120.f, Gate + Side * 35.f, Group, 9);
        Place(Preset, 1, Slot, {30, 0, 24}, West + 30.f, Gate + Side * 38.f, Group, 9);
        Place(Preset, 1, Slot + 1, {0, 33}, West + 61.f, Gate + Side * 52.f, Group, 9);
        Place(Preset, 1, Slot + 2, {39, 0, 14}, West + 92.f, Gate + Side * 32.f, Group, 9);
    }
    SetIndividual(Preset, 0, 0, Kind::Hero, West - 75.f, Gate + 11.f);
    SetIndividual(Preset, 1, 0, Kind::Grave, West + 69.f, Gate + 7.f);
}

void MakeMageCouncil(FMissionPreset& Preset)
{
    Preset.Field = {218, 158};
    Preset.Objective.TimeLimitSeconds = 240;
    SetBreakthrough(Preset, ReliefPoint, 15.f, 3, 2);
    Place(Preset, 0, 0, {24, 0, 10}, -53.f, 27.f, 3, 7);
    Place(Preset, 0, 1, {0, 9, 20}, -71.f, 43.f, 3, 7);
    Place(Preset, 0, 2, {0, 15}, ReliefPoint.x + 10.f, ReliefPoint.y + 5.f, 2, 7);
    Place(Preset, 0, 3, {0, 22}, -56.f, 5.f, 1, 7);
    Place(Preset, 1, 0, {28, 0, 6}, 21.f, 14.f, 1, 7);
    Place(Preset, 1, 1, {0, 19}, 48.f, 13.f, 2, 7);
    Place(Preset, 1, 2, {15, 0, 13}, 52.f, 54.f, 3, 7);
    Place(Preset, 1, 3, {0, 0, 25}, 94.f, 14.f, 2, 7);
    Place(Preset, 0, 4, {20, 0, 14}, -76.f, 7.f, 1, 7);
    Place(Preset, 0, 5, {0, 25}, -81.f, 24.f, 1, 7);
    Place(Preset, 0, 6, {15, 0, 16}, -52.f, 52.f, 2, 7);
    Place(Preset, 1, 4, {22, 0, 15}, 46.f, 34.f, 2, 7);
    Place(Preset, 1, 5, {0, 22}, 76.f, 59.f, 3, 7);
    Place(Preset, 1, 6, {16, 0, 15}, 72.f, 4.f, 1, 7);
    SetIndividual(Preset, 0, 0, Kind::Air, -61.f, 18.f);
    SetIndividual(Preset, 0, 1, Kind::Water, ReliefPoint.x + 7.f, ReliefPoint.y - 5.f);
}

void MakeBloodScorpion(FMissionPreset& Preset)
{
    Preset.Field = {210, 150};
    Preset.Objective.TimeLimitSeconds = 180;
    SetBreakthrough(Preset, LegionCamp, 11.f, 2, 1);
    FMissionRosterEntry Swords{19, 0};
    Swords.InfantryProfile = TEXT("human_veteran_swords");
    FMissionRosterEntry Berserker{1, 0};
    Berserker.InfantryProfile = TEXT("berserker_dual_axes");
    Place(Preset, 0, 0, Swords, -50.f, 3.f, 2, 5);
    Place(Preset, 0, 1, {0, 14}, -65.f, -10.f, 1, 5);
    Place(Preset, 0, 2, Berserker, -56.f, 15.f, 3);
    Place(Preset, 1, 0, {16, 0, 7}, 34.f, 17.f, 2, 6);
    Place(Preset, 1, 1, {0, 16}, 49.f, -21.f, 1, 6);
    Place(Preset, 1, 2, {0, 0, 21}, 76.f, 22.f, 3, 6);
    Place(Preset, 0, 3, {11, 0, 13}, -44.f, -22.f, 1, 6);
    Place(Preset, 0, 4, {16, 0, 9}, -69.f, 17.f, 3, 6);
    Place(Preset, 0, 5, {0, 18}, -80.f, 1.f, 3, 6);
    Place(Preset, 1, 3, {14, 0, 10}, 35.f, -32.f, 1, 6);
    Place(Preset, 1, 4, {0, 19}, 56.f, 33.f, 3, 6);
    Place(Preset, 1, 5, {19, 0, 5}, 89.f, -12.f, 2, 6);
    SetIndividual(Preset, 1, 0, Kind::Grave, LegionCamp.x + 8.f, LegionCamp.y);
}
}

FString FMergonEpisode::MenuName() const
{
    const FText Number = ChapterNumber == 1 ? LOCTEXT("ChapterOne", "I") : LOCTEXT("ChapterTwo", "II");
    return FText::Format(LOCTEXT("EpisodeTitle", "{0}. {1} · {2}. {3}"),
        Number, Chapter, FText::AsNumber(EpisodeNumber), Title).ToString();
}

battle::Obstacle FMergonFortress::Bounds() const
{
    return {FrontX, CenterY - .5f * Frontage, FrontX + Depth, CenterY + .5f * Frontage};
}

TConstArrayView<FMergonEpisode> RegimentMergon::Episodes()
{
    static const FText ChapterOne = LOCTEXT("ForgottenGrievances", "Забытые обиды");
    static const FText ChapterTwo = LOCTEXT("FallOfElagon", "Падение Элагона");
    static const FText Decker = LOCTEXT("Decker", "Деккер");
    static const FMergonEpisode Data[] = {
        {MissionFirstEncounterId, ChapterOne, LOCTEXT("FirstEncounter", "Первая встреча"),
            LOCTEXT("Lognir", "Логнир"), {}, LOCTEXT("Column", "Прикройте королевскую колонну"), 1, 1},
        {TimeCup, ChapterOne, LOCTEXT("TimeCup", "Чаша Времени"),
            {}, {}, LOCTEXT("CupClearing", "Поляна у Чаши Времени"), 1, 2, true},
        {GoldenLion, ChapterOne, LOCTEXT("GoldenLion", "Гибель Златоокого Льва"),
            LOCTEXT("Lion", "Златоокий Лев"), Decker, LOCTEXT("UmbralGate", "Ворота Умбрельштада"), 1, 3},
        {MissionLargeSoLeylId, ChapterOne, LOCTEXT("DeckerMercy", "Милосердие Деккера"),
            {}, Decker, LOCTEXT("SoLeylFord", "Центральный брод Со-Лейла"), 1, 4},
        {MissionSinenaBridgeId, ChapterTwo, LOCTEXT("LastBridge", "Последний мост"),
            LOCTEXT("Evian", "Эвиан"), {}, LOCTEXT("NorthBridgeExit", "Северный выход с моста"), 2, 1},
        {MageCouncil, ChapterTwo, LOCTEXT("MageCouncil", "Совет магов"),
            LOCTEXT("Tian", "Тиан"), {}, LOCTEXT("CutOffAllies", "Позиция отрезанного отряда"), 2, 2, true},
        {BloodScorpion, ChapterTwo, LOCTEXT("BloodScorpion", "Кровавый Скорпион"),
            LOCTEXT("Deldir", "Д’эльдир"), Decker, LOCTEXT("LegionHeadquarters", "Внешний штаб Легиона"), 2, 3, true},
    };
    return Data;
}

const FMergonEpisode* RegimentMergon::FindEpisode(FGuid Id)
{
    return Algo::FindBy(Episodes(), Id, &FMergonEpisode::Id);
}

const FMergonLayout* RegimentMergon::FindLayout(FGuid Id)
{
    static const TMap<FGuid, FMergonLayout> Layouts = {
        {MissionFirstEncounterId, {{
            Patch(Feature::Road, -70.f, -5.f, 67.f, 5.f),
            Patch(Feature::Forest, -67.f, -49.f, -31.f, -16.f),
            Patch(Feature::Forest, -67.f, 16.f, -31.f, 49.f),
            Patch(Feature::Forest, -25.f, -51.f, 21.f, -41.f),
            Patch(Feature::Forest, -25.f, 41.f, 21.f, 51.f),
            Patch(Feature::Forest, 26.f, -49.f, 64.f, -18.f),
            Patch(Feature::Forest, 26.f, 18.f, 64.f, 49.f)}}},
        {TimeCup, {{
            Patch(Feature::Road, -83.f, -7.f, 40.f, 7.f),
            Patch(Feature::Road, 31.f, -45.f, 43.f, 7.f),
            Patch(Feature::Road, 31.f, -45.f, 79.f, -35.f),
            Patch(Feature::Forest, -15.f, -63.f, 25.f, -12.f),
            Patch(Feature::Forest, -6.f, 25.f, 64.f, 62.f),
            Patch(Feature::Forest, 50.f, -27.f, 69.f, -11.f)}, {}, CupClearing}},
        {GoldenLion, UmbralFortress()},
        {MageCouncil, {{
            Patch(Feature::Road, -102.f, 25.f, 90.f, 34.f),
            Patch(Feature::PloughedField, -43.f, -61.f, -15.f, 14.f),
            Patch(Feature::PloughedField, 38.f, -47.f, 87.f, 5.f),
            Patch(Feature::Marsh, -1.f, -62.f, 13.f, 12.f),
            Patch(Feature::Hedge, 17.f, 44.f, 40.f, 48.f)}, {}, ReliefPoint}},
        {BloodScorpion, {{
            Patch(Feature::Road, -92.f, -3.f, 82.f, 7.f),
            Patch(Feature::Forest, -25.f, 29.f, 8.f, 64.f),
            Barrier(Structure::CampPalisade, 23.f, -55.f, 26.f, -9.f),
            Barrier(Structure::CampPalisade, 23.f, 13.f, 26.f, 52.f),
            Barrier(Structure::CampPalisade, 26.f, -55.f, 72.f, -52.f),
            Barrier(Structure::CampPalisade, 26.f, 49.f, 72.f, 52.f)}, {}, LegionCamp}},
    };
    return Layouts.Find(Id);
}

void RegimentMergon::AppendTerrain(FGuid Id, std::vector<battle::Obstacle>& Areas, bool bBlockingOnly)
{
    if (const auto* Layout = FindLayout(Id))
        for (const auto& Piece : Layout->Pieces)
            if (!bBlockingOnly || battle::TerrainBlocksMovement(Piece.Area))
                Areas.push_back(Piece.Area);
}

bool RegimentMergon::IsHiddenAmbushArrival(FGuid Id, int32 Team, int32 ArrivalSeconds)
{
    return Id == MissionFirstEncounterId && Team == 1 && ArrivalSeconds > 0;
}

bool RegimentMergon::LoadStandalone(FGuid Id, const FRegimentEraDefinition& Era, FMissionPreset& OutPreset)
{
    struct FBuilder { FGuid Id; void (*Create)(FMissionPreset&); };
    const FBuilder Builders[] = {
        {TimeCup, MakeTimeCup}, {GoldenLion, MakeGoldenLion}, {MageCouncil, MakeMageCouncil}, {BloodScorpion, MakeBloodScorpion}
    };
    const auto Builder = std::ranges::find(Builders, Id, &FBuilder::Id);
    if (Builder == std::end(Builders))
        return false;

    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, Era);
    Preset.Id = Id;
    Preset.HistoricalIdentity = Id;
    Preset.bDirectDeployment = true;
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.Era.BlueFaction = TEXT("humans");
    Preset.Era.OrangeFaction = TEXT("undead");
    for (auto& Entry : Preset.Roster)
        Entry.bEnabled = false;
    Builder->Create(Preset);
    ApplyEpisode(Preset);
    OutPreset = MoveTemp(Preset);
    return true;
}

void RegimentMergon::ApplyEpisode(FMissionPreset& Preset)
{
    const auto* Episode = FindEpisode(Preset.Id);
    if (!Episode)
        return;

    Preset.Name = Episode->Title.ToString();
    Preset.bReadOnlyPreset = true;
    const FGuid Id = Preset.Id;
    if (Id == MissionFirstEncounterId)
        Preset.Briefing = LOCTEXT("FirstBrief",
            "Логнир ведёт десять полков королевской пехоты по лесной дороге. Передовой дозор заметил эльфов. "
            "Продвигайтесь по дороге, прикройте стрелков в центре колонны и сохраните строй. "
            "Разгромите неприятеля или к концу боя сохраните большую долю исходного войска в строю.").ToString();
    else if (Id == TimeCup)
        Preset.Briefing = LOCTEXT("CupBrief",
            "После столкновения у лесной дороги эльфийский дозор согласился провести небольшой королевский отряд к Чаше Времени. "
            "Орки заняли подступы к поляне. Ведите пехоту синей группы 1 по дороге в обход чащи. "
            "Выведите на поляну хотя бы половину исходного состава её полка в строю. Эпизод — игровая адаптация.").ToString();
    else if (Id == GoldenLion)
        Preset.Briefing = LOCTEXT("LionBrief",
            "Поход приводит людей к Умбрельштадту. Златоокий Лев строит войско перед западными воротами. "
            "Деккер выводит Проклятый легион из крепостного двора. Удержите открытый подход и разгромите Легион "
            "или к концу боя сохраните большую долю исходного войска в строю.").ToString();
    else if (Id == MissionLargeSoLeylId)
    {
        Preset.Briefing = LOCTEXT("FordBrief",
            "После боя у Умбрельштадта войска Деккера идут через Сухое море. Три орочьих племени держат брод у Со-Лейла. "
            "Используйте тотемы Снежного Волка, Саблезубого Тигра и Каменного Тура. "
            "Десять ваших полков противостоят трём волнам Легиона по четыре полка в каждой. Разбейте их или продержитесь восемь минут. "
            "Легион побеждает, если уничтожит оборону или проведёт через центральный брод два полка, "
            "сохранивших не менее половины исходного состава.").ToString();
        // Each tribe holds its bank with a second line. Reinforce all three waves equally.
        constexpr battle::Vec3 Reserves[] = {{-79, 0}, {-56, -34}, {-72, 26}, {-91, -24}, {-72, 46}};
        for (int32 Slot = 0; Slot < UE_ARRAY_COUNT(Reserves); ++Slot)
        {
            const auto& Entry = Preset.Roster[MissionRosterIndex(0, Slot)];
            Place(Preset, 0, Slot + 5, Entry, Reserves[Slot].x, Reserves[Slot].y, Entry.Group, Entry.FormationFiles);
        }
        constexpr battle::Vec3 Attackers[] = {{42, -39}, {45, 37}, {72, -4}, {82, 24}, {91, -31}, {88, 48}};
        for (int32 Slot = 0; Slot < UE_ARRAY_COUNT(Attackers); ++Slot)
        {
            auto& Entry = Preset.Roster[MissionRosterIndex(1, Slot)];
            Entry.ArrivalSeconds = 55 * (Slot / 2);
            Place(Preset, 1, Slot + 6, Entry, Attackers[Slot].x, Attackers[Slot].y, Entry.Group, Entry.FormationFiles);
        }
    }
    else if (Id == MissionSinenaBridgeId)
        Preset.Briefing = LOCTEXT("BridgeBrief",
            "Проклятый легион идёт на Элагон с юга. Эвиан держит мост Синены через Илдер. "
            "Задержите передовые отряды огнём с южных башен и у первой баррикады. "
            "Отведите уцелевших ко второй баррикаде, где стоят пехота и берсеркеры. "
            "Удерживайте северный выход восемь минут. Легион побеждает, если разгромит оборону "
            "или проведёт через мост два полка, сохранивших не менее половины исходного состава. "
            "Численность отрядов уменьшена для игры.").ToString();
    else if (Id == MageCouncil)
        Preset.Briefing = LOCTEXT("CouncilBrief",
            "После боя за мост Тиан выводит полевой отряд на помощь арбалетчикам и магу воды, "
            "отрезанным на востоке. Прикройте выдвижение магией воздуха. "
            "К позиции союзников должны выйти оба пехотных полка синей группы 3, "
            "сохранившие не менее половины исходного состава в строю. Эпизод — игровая адаптация.").ToString();
    else if (Id == BloodScorpion)
        Preset.Briefing = LOCTEXT("ScorpionBrief",
            "Сведения спасённого отряда выводят Д’эльдира к внешнему лагерю Легиона. "
            "Стрелки и берсеркер прикрывают мечников. Пройдите через разрыв в частоколе к командной площадке Деккера. "
            "До неё должен дойти пехотный полк синей группы 2, сохранив не менее половины исходного состава в строю. "
            "Эпизод — игровая адаптация.").ToString();
}

#undef LOCTEXT_NAMESPACE
