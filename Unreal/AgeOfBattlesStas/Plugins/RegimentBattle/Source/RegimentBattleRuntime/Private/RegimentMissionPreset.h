#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"
#include "Misc/Guid.h"
#include "RegimentMissionRoster.h"
#include "RegimentMissionIndividuals.h"

THIRD_PARTY_INCLUDES_START
#include "battle/MarchMission.h"
THIRD_PARTY_INCLUDES_END

enum class EMissionGoal : uint8 { Eliminate, Crossing, ReserveExercise, HillHold, Breakthrough, HillDefense };
enum class ERegimentTutorial : uint8 { None, Infantry, Cavalry, Artillery, Command, Mage, Dragon, Heroism, Charge,
    TacticalFront, TacticalReserve, TacticalContact, TacticalPassage };
inline constexpr float MissionStartMaxX = battle::MarchHalfWidth - 4.f;
inline constexpr float MissionStartMaxY = battle::MarchHalfHeight - 4.f;
inline constexpr int32 MissionMinTimeLimit = 10;
inline constexpr int32 MissionHillHoldSeconds = 20;
inline constexpr int32 MissionDefaultTimeLimit = 8 * 60;
inline constexpr int32 MissionMaxTimeLimit = 1200;
inline constexpr int32 MissionMinFieldWidth = 80;
inline constexpr int32 MissionMaxFieldWidth = 1000;
inline constexpr int32 MissionMinFieldHeight = 60;
inline constexpr int32 MissionMaxFieldHeight = 700;
inline constexpr int32 MissionMaxPaintedAreas = 64;
inline constexpr float MissionMinPaintedAreaSize = 2.f;
inline constexpr int32 MissionStandardFigureTarget = 5000;
inline constexpr int32 MissionMaxFigureTarget = 10000;
inline const FGuid MissionSmokeExerciseId(0x8A5DF38B, 0x7650418A, 0x96349670, 0x0BAFEC20);
inline const FGuid MissionPalaepaphosId(0x2744BD2A, 0x29CA4878, 0xB0F069C2, 0xF5D0418B);
inline constexpr const TCHAR* MagicalMedievalEraId = TEXT("magical_medieval");
inline const FGuid MissionCopperRoadBridgeId(0x7D34A2CE, 0xCCF14C09, 0x9805607A, 0x1419DF84);
inline const FGuid MissionElvenTimeScoutId(0x9E08ED99, 0xCE4E4C16, 0xBE2B1D61, 0xA452DA17);
inline const FGuid MissionBansrotId(0xB4A57501, 0x452941CC, 0xAC8A2011, 0x6CE13DAC);
inline const FGuid MissionFantasyFiguresId(0xDB4DFC2F, 0x482C48AB, 0xA924F061, 0x6F62B8AF);
inline const FGuid MissionFirstEncounterId(0x136B393A, 0x7E464613, 0xBFA31798, 0x71F7BDCF);
inline const FGuid MissionRandomEncounterId(0x9AD3BF03, 0xB4374C77, 0xBE409F05, 0x5CAFD273);
inline const FGuid MissionSoLeylId(0xA92D43EC, 0x60724DAC, 0x83494967, 0x380A7A3A);
inline const FGuid MissionSinenaBridgeId(0xA96EEDE4, 0x1D1C4E3B, 0x91750DE6, 0x5A102ADE);
inline const FGuid MissionDaykanId(0x0032A30C, 0xCDEC442B, 0x96220AD8, 0x2D4A5678);
inline const FGuid MissionThirdOutpostId(0x13DB1586, 0x1ECC4425, 0xA4C48D4B, 0xBF46CE3C);
inline const FGuid MissionLargeCopperRoadBridgeId(0xE4825577, 0xF3AB44C2, 0xA52A7933, 0xC6C2FDEA);
inline const FGuid MissionLargeSoLeylId(0xB3CB25E2, 0x22564B69, 0x862D3F2F, 0x92AC5E03);
inline const FGuid MissionLargeThirdOutpostId(0x6AFE0F7C, 0xEE7F4AA1, 0xBCF6FD71, 0x2FF0965A);

inline FGuid CurrentPlayableMissionId(FGuid Id)
{
    if (Id == MissionCopperRoadBridgeId)
        return MissionLargeCopperRoadBridgeId;
    if (Id == MissionSoLeylId)
        return MissionLargeSoLeylId;
    if (Id == MissionThirdOutpostId)
        return MissionLargeThirdOutpostId;
    return Id;
}
inline const FGuid MissionLargeOpenFieldEncounterId(0x8CCCAF88, 0x3C5D4D98, 0x9CCDBB9F, 0xA470C8BE);
inline const FGuid MissionLargeHillEncounterId(0xB5C9EC60, 0xBF994A52, 0xA1A239B4, 0x064F7247);
inline const FGuid MissionLargeStoneWallsEncounterId(0xD2AE7844, 0xCDE4473A, 0xBCAFCB43, 0xB8A3FD76);
inline const FGuid MissionWaterlooStressId(0xB04051C2, 0x38784B79, 0xA4845C24, 0x8086264C);

inline bool IsCrestObjective(EMissionGoal Goal) { return Goal == EMissionGoal::HillHold || Goal == EMissionGoal::HillDefense; }

struct FMissionBreakthrough
{
    float X = 0.f;
    float Y = 0.f;
    float Radius = 0.f;
    int32 Group = 2;
};

struct FMissionObjective
{
    EMissionGoal Goal = EMissionGoal::Eliminate;
    int32 TimeLimitSeconds = MissionDefaultTimeLimit;
    int32 Crossing = 1;
    int32 RequiredRegiments = 1;
    int32 CrossingTeam = 0;
    TOptional<FMissionBreakthrough> Breakthrough;
};

inline bool IsMissionBreakthroughInfantry(int32 Slot, const FMissionRosterEntry& Entry, int32 Group)
{
    return MissionTeam(Slot) == 0 && Entry.bEnabled && !Entry.bCavalry &&
        Entry.Platform == battle::BattlePlatform::None && MissionGroup(Slot, Entry) == Group &&
        Entry.Total() > Entry.CommandStaffCount();
}

struct FMissionTimeLoadout
{
    static constexpr int32 MaxCrystals = 30;
    int32 Crystals = MaxCrystals;
    battle::TimeRing Ring = battle::TimeRing::Range;
    bool bSkiff = false;
    bool operator==(const FMissionTimeLoadout&) const = default;
};

enum class EMissionCommanderStyle : uint8 { Generated, Rapid, Watchful };

struct FMissionEraSelection
{
    FString Id;
    int32 Version = 0;
    uint8 MountedOrcCommandTeams = 0;
    EMissionCommanderStyle ArmyCommanderStyles[2] = {};
    FString BlueFaction;
    FString OrangeFaction;
    TStaticArray<FMissionTimeLoadout, 2> TimeLoadouts;

    bool IsSet() const { return !Id.IsEmpty(); }
    bool UsesMountedOrcCommander(int32 Team) const
    {
        return Team >= 0 && Team < 2 && (MountedOrcCommandTeams & (1u << Team)) != 0;
    }
    void SetMountedOrcCommander(int32 Team, bool bMounted)
    {
        if (Team < 0 || Team >= 2)
            return;
        const uint8 TeamBit = uint8(1u << Team);
        MountedOrcCommandTeams = bMounted ? MountedOrcCommandTeams | TeamBit : MountedOrcCommandTeams & ~TeamBit;
    }
};

struct FMissionPreset
{
    FGuid Id; // Standalone built-in map identity, independent of source scenario mechanics.
    FGuid EditableCopyId;
    FString Name;
    FMissionRoster Roster = MakeDefaultMissionRoster();
    TStaticArray<TStaticArray<FMissionIndividual, MissionIndividualSlots>, 2> Individuals;
    battle::MarchTerrain Terrain = battle::MarchTerrain::River;
    battle::MarchField Field;
    int32 FigureTarget = 0;
    FMissionObjective Objective;
    FString Briefing;
    TArray<FString> Sources;
    bool bRegimentTactics = true;
    bool bRiskyVolley = false;
    bool bDirectDeployment = false;
    bool bAdaptiveBattle = false;
    FMissionEraSelection Era;
    bool bSmokeExercise = false;
    ERegimentTutorial Tutorial = ERegimentTutorial::None;
    TOptional<int32> EncounterSeed;
    FGuid HistoricalIdentity; // Assigned by the built-in catalogue.
    bool bReadOnlyPreset = false; // Menu policy, never serialized into player copies.

    bool IsReadOnly() const { return bReadOnlyPreset || HistoricalIdentity.IsValid(); }

    bool StartsInBattle() const { return bDirectDeployment || Objective.Goal != EMissionGoal::Eliminate || !PaintedTerrain.IsEmpty(); }

    TArray<battle::Obstacle> PaintedTerrain;
};

struct FMissionPresetListItem
{
    FGuid Id;
    FString Name;
    bool bBuiltIn = false;
    FString EraId;
    bool bSharedAcrossModules = false;
    bool bHistorical = false;
    bool bPlayableExercise = false;
    bool bPlayableFiction = false;
};

struct FRegimentEraDefinition;

namespace RegimentMissionPresets
{
TOptional<battle::MarchTerrain> FindTerrain(FStringView Name);
const TCHAR* TerrainKey(battle::MarchTerrain Terrain);
FString Directory();
TArray<FMissionPresetListItem> BuiltIns();
bool LoadBuiltIn(FGuid Id, FMissionPreset& OutPreset);
bool LoadEncounter(int32 Seed, FMissionPreset& OutPreset);
void ApplyEra(FMissionPreset& Preset, const FRegimentEraDefinition& Era);
bool Validate(const FMissionPreset& Preset, FText& OutError);
TArray<FMissionPresetListItem> List(const FString& Directory);
TArray<FMissionPresetListItem> ListForEra(const FString& Directory, FStringView EraId);
bool Load(const FString& Directory, FGuid Id, FMissionPreset& OutPreset, FText& OutError);
bool Save(const FString& Directory, FGuid Id, const FMissionPreset& Preset, FText& OutError);
bool SaveCopy(const FString& Directory, const FMissionPreset& Preset, FGuid& OutId, FText& OutError);
}
