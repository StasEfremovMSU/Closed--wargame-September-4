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

FMissionRosterEntry Infantry(FMissionRosterEntry Entry, const TCHAR* Profile)
{
    Entry.InfantryProfile = Profile;
    return Entry;
}

FMissionRosterEntry Cavalry(int32 Mounted, const TCHAR* Profile)
{
    FMissionRosterEntry Entry{0, 0};
    Entry.bCavalry = true;
    Entry.Mounted = Mounted;
    Entry.MountedProfile = Profile;
    return Entry;
}

void MakeFirstEncounter(FMissionPreset& Preset)
{
    Preset.HistoricalIdentity.Invalidate();
    Preset.Era.OrangeFaction = TEXT("elves");
    Preset.Field = {204, 154};
    Preset.Objective.TimeLimitSeconds = 270;

    // The center marches in narrow road columns, screened by the two foot detachments.
    Place(Preset, 0, 0, {27, 0, 15}, -12.f, 0.f, 2, 4);
    Place(Preset, 0, 1, {0, 29}, -32.f, 0.f, 2, 4);
    Place(Preset, 0, 2, {30, 0, 11}, -53.f, 0.f, 2, 4);
    Place(Preset, 0, 3, {0, 0, 39}, -74.f, 0.f, 2, 4);
    Place(Preset, 0, 4, {0, 24, 7}, -38.f, -12.f, 1, 6);
    Place(Preset, 0, 5, {0, 0, 37}, -58.f, -12.f, 1, 6);
    Place(Preset, 0, 6, {24, 4, 10}, -78.f, -15.f, 1, 6);
    Place(Preset, 0, 7, {0, 25}, -41.f, 10.f, 3, 6);
    Place(Preset, 0, 8, {22, 0, 12}, -58.f, 12.f, 3, 6);
    Place(Preset, 0, 9, {0, 0, 35}, -78.f, 14.f, 3, 6);

    // Only the road scout is visible. The wings and the force ahead release together.
    const auto Conceal = [&](int32 Slot, FMissionRosterEntry Entry, float X, float Y, int32 Group)
    {
        Entry.ArrivalSeconds = 12;
        Place(Preset, 1, Slot, MoveTemp(Entry), X, Y, Group, 7);
    };
    Conceal(0, {0, 24, 13}, -12.f, -34.f, 1);
    Conceal(1, {26, 0, 16}, 45.f, 0.f, 2);
    Conceal(2, {0, 23, 13}, -12.f, 34.f, 3);
    Place(Preset, 1, 3, {0, 24}, 25.f, 0.f, 2, 6);
    Conceal(4, {0, 0, 35}, -4.f, -22.f, 1);
    Conceal(5, Infantry({35, 0, 8}, TEXT("elf_veteran_swords")), -4.f, 22.f, 3);
    Conceal(6, {24, 0, 12}, 10.f, -30.f, 1);
    Conceal(7, {0, 0, 38}, 60.f, 0.f, 2);
    Conceal(8, {34, 0, 5}, 10.f, 30.f, 3);
    Conceal(9, {0, 25}, 75.f, 8.f, 2);
    SetIndividual(Preset, 0, 0, Kind::Hero, -63.f, 4.f);
    SetIndividual(Preset, 1, 0, Kind::Hero, 30.f, 8.f);
}

void MakeTimeCup(FMissionPreset& Preset)
{
    Preset.Field = {246, 170};
    Preset.Era.OrangeFaction = TEXT("orcs");
    Preset.Objective.TimeLimitSeconds = 210;
    SetBreakthrough(Preset, CupClearing, 12.f, 1, 1);
    FMissionRosterEntry Escort{0, 27, 6};
    Escort.FactionOverride = TEXT("elves");
    Place(Preset, 0, 0, {24, 0, 18}, -45.f, 0.f, 1, 7);
    Place(Preset, 0, 1, Escort, -59.f, 15.f, 2, 8);
    Place(Preset, 0, 2, {0, 24}, -63.f, -10.f, 3, 7);
    Place(Preset, 0, 3, {0, 0, 42}, -53.f, -30.f, 1, 7);
    Place(Preset, 0, 4, {32, 0, 9}, -73.f, 24.f, 2, 7);
    Place(Preset, 0, 5, Escort, -78.f, -29.f, 3, 7);
    Place(Preset, 0, 6, {34, 0, 8}, -77.f, 1.f, 1, 7);
    Place(Preset, 0, 7, {0, 27}, -89.f, 42.f, 2, 8);
    Place(Preset, 0, 8, Cavalry(20, TEXT("human_light_lances")), -98.f, -15.f, 3, 6);
    Place(Preset, 0, 9, {28, 0, 10}, -105.f, 17.f, 2, 7);

    // Hold the wooded approaches and the flanks without occupying the Cup itself.
    Place(Preset, 1, 0, {37, 0}, 42.f, -24.f, 2, 7);
    Place(Preset, 1, 1, {0, 27}, 61.f, -58.f, 1, 8);
    Place(Preset, 1, 2, {36, 0}, 76.f, -19.f, 3, 7);
    Place(Preset, 1, 3, Cavalry(22, TEXT("orc_cavalry")), 92.f, -58.f, 1, 5);
    Place(Preset, 1, 4, Infantry({45, 0}, TEXT("orc_veteran_swords")), 90.f, -34.f, 1, 8);
    Place(Preset, 1, 5, {0, 31}, 83.f, 13.f, 3, 8);
    Place(Preset, 1, 6, {36, 0}, 37.f, 14.f, 2, 7);
    Place(Preset, 1, 7, {0, 25}, 75.f, 43.f, 3, 8);
    Place(Preset, 1, 8, {38, 0}, 59.f, 8.f, 3, 8);
    Place(Preset, 1, 9, {0, 24}, 26.f, 1.f, 2, 7);
    SetIndividual(Preset, 0, 0, Kind::Hero, -53.f, -7.f);
    SetIndividual(Preset, 1, 0, Kind::Hero, 94.f, -18.f);
    SetIndividual(Preset, 1, 1, Kind::Troll, 51.f, -17.f);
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
    SetIndividual(Preset, 0, 0, Kind::Hero, West - 75.f, Gate + 11.f);
    SetIndividual(Preset, 1, 0, Kind::Grave, West + 69.f, Gate + 7.f);
}

void MakeMageCouncil(FMissionPreset& Preset)
{
    Preset.Field = {258, 182};
    Preset.Objective.TimeLimitSeconds = 240;
    SetBreakthrough(Preset, ReliefPoint, 15.f, 3, 2);
    Place(Preset, 0, 0, {32, 0, 12}, -53.f, 27.f, 3, 8);
    Place(Preset, 0, 1, {0, 12, 30}, -71.f, 43.f, 3, 8);
    // Keep the cut-off crossbows apart from the relief objective and the two advance regiments.
    Place(Preset, 0, 2, Infantry({0, 29}, TEXT("human_crossbows")), ReliefPoint.x + 18.f, ReliefPoint.y + 12.f, 2, 8);
    Place(Preset, 0, 3, Infantry({0, 28}, TEXT("human_crossbows")), -55.f, 5.f, 1, 8);
    Place(Preset, 0, 4, {38, 0, 5}, -68.f, -18.f, 1, 8);
    Place(Preset, 0, 5, {0, 0, 38}, -91.f, 16.f, 2, 8);
    Place(Preset, 0, 6, {33, 0, 8}, -87.f, 58.f, 2, 8);
    Place(Preset, 0, 7, Cavalry(24, TEXT("human_heavy_swords")), -100.f, -25.f, 1, 6);
    Place(Preset, 0, 8, {0, 25}, -88.f, 39.f, 2, 7);
    Place(Preset, 0, 9, {22, 0, 21}, -109.f, 2.f, 1, 8);
    Place(Preset, 0, 10, Cavalry(21, TEXT("human_light_lances")), -101.f, 70.f, 2, 6);
    Place(Preset, 0, 11, Infantry({1, 0}, TEXT("fire_dragon")), -102.f, -50.f, 1);

    Place(Preset, 1, 0, {32, 0, 12}, 21.f, 14.f, 1, 8);
    Place(Preset, 1, 1, {0, 29}, 48.f, 13.f, 2, 7);
    Place(Preset, 1, 2, {24, 0, 19}, 52.f, 54.f, 3, 8);
    Place(Preset, 1, 3, {0, 0, 38}, 94.f, 14.f, 2, 8);
    Place(Preset, 1, 4, {41, 0}, 27.f, -11.f, 1, 8);
    Place(Preset, 1, 5, {0, 26}, 55.f, -22.f, 1, 8);
    Place(Preset, 1, 6, {0, 0, 44}, 46.f, 74.f, 3, 8);
    Place(Preset, 1, 7, {30, 0, 11}, 82.f, 69.f, 3, 8);
    Place(Preset, 1, 8, {0, 27}, 104.f, 64.f, 3, 8);
    Place(Preset, 1, 9, {38, 0}, 72.f, -8.f, 2, 8);
    Place(Preset, 1, 10, Cavalry(22, TEXT("undead_cavalry")), 109.f, -16.f, 2, 6);
    SetIndividual(Preset, 0, 0, Kind::Air, -61.f, 18.f);
    SetIndividual(Preset, 0, 1, Kind::Water, ReliefPoint.x + 16.f, ReliefPoint.y + 8.f);
    SetIndividual(Preset, 0, 2, Kind::Hero, -62.f, 35.f);
    SetIndividual(Preset, 1, 0, Kind::Hero, 66.f, 61.f);
}

void MakeBloodScorpion(FMissionPreset& Preset)
{
    Preset.Field = {244, 172};
    Preset.Objective.TimeLimitSeconds = 180;
    SetBreakthrough(Preset, LegionCamp, 11.f, 2, 1);
    Place(Preset, 0, 0, Infantry({40, 0}, TEXT("human_veteran_swords")), -50.f, 3.f, 2, 7);
    Place(Preset, 0, 1, {0, 26}, -65.f, -12.f, 1, 7);
    Place(Preset, 0, 2, Infantry({1, 0}, TEXT("berserker_dual_axes")), -56.f, 15.f, 3);
    Place(Preset, 0, 3, {0, 0, 40}, -66.f, 9.f, 2, 7);
    Place(Preset, 0, 4, {32, 0, 11}, -80.f, -26.f, 1, 8);
    Place(Preset, 0, 5, {0, 29}, -42.f, 22.f, 3, 8);
    Place(Preset, 0, 6, {34, 0, 10}, -84.f, 1.f, 2, 7);
    Place(Preset, 0, 7, {0, 0, 37}, -82.f, 19.f, 3, 7);
    Place(Preset, 0, 8, {0, 25}, -65.f, 41.f, 3, 7);
    Place(Preset, 0, 9, Cavalry(21, TEXT("human_light_lances")), -99.f, -15.f, 1, 6);
    Place(Preset, 0, 10, {27, 0, 13}, -103.f, 18.f, 3, 8);

    // Protect the camp from both flanks, leaving room to march through its gate.
    Place(Preset, 1, 0, {25, 0, 16}, 34.f, 18.f, 2, 8);
    Place(Preset, 1, 1, {0, 28}, 49.f, -21.f, 1, 7);
    Place(Preset, 1, 2, {0, 0, 40}, 76.f, 22.f, 3, 8);
    Place(Preset, 1, 3, {35, 0, 9}, 64.f, -33.f, 1, 7);
    Place(Preset, 1, 4, {0, 0, 37}, 42.f, 43.f, 3, 8);
    Place(Preset, 1, 5, {0, 25}, 61.f, 38.f, 3, 8);
    Place(Preset, 1, 6, {36, 0, 7}, 89.f, -19.f, 2, 8);
    Place(Preset, 1, 7, {0, 24}, 106.f, 2.f, 2, 7);
    Place(Preset, 1, 8, Cavalry(20, TEXT("undead_cavalry")), 93.f, 36.f, 3, 6);
    Place(Preset, 1, 9, {33, 0, 10}, 41.f, -40.f, 1, 8);
    SetIndividual(Preset, 0, 0, Kind::Hero, -51.f, 10.f);
    SetIndividual(Preset, 1, 0, Kind::Grave, LegionCamp.x + 8.f, LegionCamp.y);
    SetIndividual(Preset, 1, 1, Kind::Hero, 79.f, -11.f);
}

void EnlargeSoLeyl(FMissionPreset& Preset)
{
    // Retain the original fording line and put the added defenders on the bank or in reserve.
    Place(Preset, 0, 5, Cavalry(22, TEXT("orc_cavalry")), -67.f, -38.f, 1, 5);
    Place(Preset, 0, 6, {38, 0}, -49.f, -43.f, 1, 8);
    Place(Preset, 0, 7, {0, 30}, -53.f, -22.f, 1, 8);
    Place(Preset, 0, 8, Infantry({44, 0}, TEXT("orc_veteran_swords")), -79.f, 0.f, 2, 8);
    Place(Preset, 0, 9, {0, 31}, -52.f, 56.f, 3, 8);
    Place(Preset, 0, 10, Cavalry(23, TEXT("orc_veteran_cavalry")), -75.f, 33.f, 3, 5);
    SetIndividual(Preset, 0, 3, Kind::Troll, -36.f, -8.f);

    Place(Preset, 1, 6, {34, 0, 9}, 27.f, -36.f, 1, 7);
    Place(Preset, 1, 7, {0, 29}, 37.f, 38.f, 3, 7);
    Place(Preset, 1, 8, {32, 0, 13}, 70.f, -14.f, 1, 7);
    Place(Preset, 1, 9, {0, 0, 43}, 73.f, 13.f, 2, 7);
    Place(Preset, 1, 10, {35, 0, 10}, 86.f, -4.f, 2, 7);
    Place(Preset, 1, 11, {0, 29}, 84.f, 43.f, 3, 7);
    SetIndividual(Preset, 1, 0, Kind::Hero, 47.f, 15.f);
    constexpr int32 ArrivalSeconds[] = {0, 0, 55, 55, 110, 110, 0, 0, 55, 55, 110, 110};
    for (int32 Slot = 0; Slot < UE_ARRAY_COUNT(ArrivalSeconds); ++Slot)
        Preset.Roster[MissionRosterIndex(1, Slot)].ArrivalSeconds = ArrivalSeconds[Slot];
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
            Patch(Feature::Road, -96.f, -5.f, 90.f, 5.f),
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
            Patch(Feature::Forest, 50.f, -27.f, 69.f, -11.f)}, {}, CupClearing, EMergonLandmark::Relic}},
        {GoldenLion, UmbralFortress()},
        {MageCouncil, {{
            Patch(Feature::Road, -102.f, 25.f, 90.f, 34.f),
            Patch(Feature::PloughedField, -43.f, -61.f, -15.f, 14.f),
            Patch(Feature::PloughedField, 38.f, -47.f, 87.f, 5.f),
            Patch(Feature::Marsh, -1.f, -62.f, 13.f, 12.f),
            Patch(Feature::Hedge, 17.f, 44.f, 40.f, 48.f)}, {}, ReliefPoint, EMergonLandmark::Relief}},
        {BloodScorpion, {{
            Patch(Feature::Road, -92.f, -3.f, 82.f, 7.f),
            Patch(Feature::Forest, -25.f, 29.f, 8.f, 64.f),
            Barrier(Structure::CampPalisade, 23.f, -55.f, 26.f, -9.f),
            Barrier(Structure::CampPalisade, 23.f, 13.f, 26.f, 52.f),
            Barrier(Structure::CampPalisade, 26.f, -55.f, 72.f, -52.f),
            Barrier(Structure::CampPalisade, 26.f, 49.f, 72.f, 52.f)}, {}, LegionCamp, EMergonLandmark::Camp}},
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
        {MissionFirstEncounterId, MakeFirstEncounter}, {TimeCup, MakeTimeCup}, {GoldenLion, MakeGoldenLion},
        {MageCouncil, MakeMageCouncil}, {BloodScorpion, MakeBloodScorpion}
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
            "Логнир ведёт королевскую пехоту и Кольцо Власти по лесной дороге. Передовой дозор заметил эльфов. "
            "Продвигайтесь по дороге, прикройте магов и сохраните строй при встрече с противником. "
            "Разгромите неприятеля или к концу боя сохраните большую долю исходного войска в строю.").ToString();
    else if (Id == TimeCup)
        Preset.Briefing = LOCTEXT("CupBrief",
            "После столкновения у лесной дороги эльфийский дозор согласился провести королевское войско к Чаше Времени. "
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
            "Легион приходит несколькими волнами. Разбейте их или продержитесь восемь минут. "
            "Легион побеждает, если уничтожит оборону или проведёт через центральный брод два полка, "
            "сохранивших не менее половины исходного состава.").ToString();
        EnlargeSoLeyl(Preset);
    }
    else if (Id == MissionSinenaBridgeId)
        Preset.Briefing = LOCTEXT("BridgeBrief",
            "Проклятый легион идёт на Элагон с юга. Эвиан держит мост Синены через Илдер. "
            "Между каменными стражами на обоих берегах стоят двое открытых ворот. "
            "Арбалетчики и иллюзионист держат южную пару башен. Задержите передовые отряды у первой баррикады. "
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
