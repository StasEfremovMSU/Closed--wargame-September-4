#pragma once

#include "RegimentMissionPreset.h"
#include "Containers/ArrayView.h"

#include <vector>

struct FMergonEpisode
{
    FGuid Id;
    FText Chapter;
    FText Title;
    FText BlueCommander;
    FText OrangeCommander;
    FText ObjectiveLabel;
    int32 ChapterNumber;
    int32 EpisodeNumber;
    bool bAdaptation = false;

    FString MenuName() const;
};

enum class EMergonStructure { None, CampPalisade };
enum class EMergonLandmark { None, Relic, Relief, Camp };

struct FMergonTerrainPiece
{
    battle::Obstacle Area;
    EMergonStructure Structure = EMergonStructure::None;
};

enum class EMergonFortModule
{
    Tower,
    TowerEnd,
    TowerStraight,
    TowerTee,
    PlatformSection,
    RoundTower,
    Wall,
    Arch,
    WoodenBridge
};

enum class EMergonFortEdge : uint8 { None = 0, North = 1, East = 2, South = 4, West = 8 };
ENUM_CLASS_FLAGS(EMergonFortEdge);

struct FMergonFortModule
{
    EMergonFortModule Kind;
    FVector2f Center;
    float Length = 5.f;
    float Yaw = 0.f;
    EMergonFortEdge RoofEdges = EMergonFortEdge::None;
};

struct FMergonFortress
{
    static constexpr float Cell = 5.f;
    static constexpr float WallWidth = 1.6f;
    static constexpr float ArchDepth = 1.7f;
    static constexpr float ArchClearWidth = 4.05f;
    static constexpr float RoundRadius = 2.65f;
    static constexpr float BridgeWidth = 4.f;

    TArray<FMergonFortModule> Modules;
    FVector2f WestGate = FVector2f::ZeroVector;
    FBox2f Bounds{ForceInit};
};

struct FMergonLayout
{
    TArray<FMergonTerrainPiece> Pieces;
    TOptional<FMergonFortress> Fortress;
    TOptional<battle::Vec3> Landmark;
    EMergonLandmark LandmarkKind = EMergonLandmark::None;
};

namespace RegimentMergon
{
TConstArrayView<FMergonEpisode> Episodes();
const FMergonEpisode* FindEpisode(FGuid Id);
const FMergonLayout* FindLayout(FGuid Id);
void AppendTerrain(FGuid Id, std::vector<battle::Obstacle>& Areas, bool bBlockingOnly = false);
bool IsHiddenAmbushArrival(FGuid Id, int32 Team, int32 ArrivalSeconds);
bool LoadStandalone(FGuid Id, const FRegimentEraDefinition& Era, FMissionPreset& OutPreset);
void ApplyEpisode(FMissionPreset& Preset);
}
