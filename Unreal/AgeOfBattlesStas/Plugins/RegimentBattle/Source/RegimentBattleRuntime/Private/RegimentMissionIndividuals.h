#pragma once

#include "RegimentMissionRoster.h"
#include "Containers/ArrayView.h"
#include "Internationalization/Text.h"

namespace battle { struct FormationFootprint; }

enum class EMissionIndividualKind : uint8
{
    None, Hero, Troll, Fire, Nature, Air, Water, Illusion, Grave, Wolf, Tiger, Aurochs, Thunder, Absolute, BansrotMarshal
};

struct FMissionIndividual
{
    EMissionIndividualKind Kind = EMissionIndividualKind::None;
    bool bMedallion = false;
    std::optional<float> StartX;
    std::optional<float> StartY;

    bool operator==(const FMissionIndividual&) const = default;
};

struct FMissionIndividualProfile
{
    EMissionIndividualKind Kind;
    const TCHAR* Key;
    FText Name;
    battle::MagicSchool School = battle::MagicSchool::None;
};

inline constexpr int32 MissionIndividualSlots = 12;
inline constexpr int32 SimplificationMedallionPrice = 10;

// Keep tactical identities independent of the roster size and all authored regiment IDs.
inline constexpr uint64 FirstMissionIndividualId = uint64{1} << 20;
constexpr battle::UnitId MissionIndividualId(int32 Team, int32 Slot)
{
    return {FirstMissionIndividualId + uint64(Team * MissionIndividualSlots + Slot)};
}

constexpr bool IsMissionIndividualId(battle::UnitId Id)
{
    return Id.value >= FirstMissionIndividualId && Id.value < FirstMissionIndividualId + 2 * MissionIndividualSlots;
}

struct FMissionPreset;
struct FRegimentEraFaction;
TConstArrayView<FMissionIndividualProfile> MissionIndividualProfiles();
const FMissionIndividualProfile* MissionIndividualProfile(EMissionIndividualKind Kind);
bool MissionCanRecruit(const FRegimentEraFaction& Faction, const FMissionIndividualProfile& Profile);
int32 MissionIndividualCount(const FMissionPreset& Preset, int32 Team);
int32 MissionIndividualEquipmentCost(const FMissionPreset& Preset, int32 Team);
battle::Pose MissionIndividualPose(const FMissionPreset& Preset, int32 Team, int32 Slot);
battle::FormationFootprint MissionIndividualFootprint(EMissionIndividualKind Kind);
