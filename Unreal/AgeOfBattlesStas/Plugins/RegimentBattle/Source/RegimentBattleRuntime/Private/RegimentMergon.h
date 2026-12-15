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

enum class EMergonStructure { None, FortressWall, FortressTower, CampPalisade };
enum class EMergonLandmark { None, Relic, Relief, Camp };

struct FMergonTerrainPiece
{
    battle::Obstacle Area;
    EMergonStructure Structure = EMergonStructure::None;
};

struct FMergonFortress
{
    float FrontX = 24.f;
    float CenterY = 0.f;
    float Frontage = 300.f;
    float Depth = 180.f;
    float WallThickness = 6.f;
    float GateWidth = 32.f;
    float TowerWidth = 16.f;

    battle::Obstacle Bounds() const;
    battle::Vec3 GateCenter() const { return {FrontX + .5f * WallThickness, CenterY, 0.f}; }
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
