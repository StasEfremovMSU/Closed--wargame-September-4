#pragma once

#include "CoreMinimal.h"
#include "RegimentHillPresentation.h"

THIRD_PARTY_INCLUDES_START
#include "battle/MarchMission.h"
THIRD_PARTY_INCLUDES_END

class UMaterialInterface;
class UStaticMesh;

struct FRegimentScenicTrack
{
    TArray<FVector2D> Stations;
    double HalfWidthCm;
};

inline constexpr double RegimentScenicRoadLiftCm = 12.0;
inline constexpr int32 RegimentBorodinoFirstGroundTone = int32(ERegimentGroundMaterial::Limestone) + 1;

// Additional render features never enter BattleCore's mission layout.
std::vector<battle::Obstacle> RegimentVisualTerrainAreas(battle::MarchTerrain Terrain, battle::MarchField Field);
TArray<FRegimentScenicTrack> BuildRegimentBorodinoTracks(battle::MarchField Field);
void ApplyRegimentBorodinoGroundPattern(UE::Geometry::FDynamicMesh3& Mesh,
    std::span<const battle::Obstacle> Areas);
bool RegimentNearScenicTrack(FVector2D PointCm, TConstArrayView<FRegimentScenicTrack> Tracks, double MarginCm);
UE::Geometry::FDynamicMesh3 BuildRegimentScenicTrackMesh(const battle::TerrainHill* Hill,
    TConstArrayView<FRegimentScenicTrack> Tracks);
UStaticMesh* MakeRegimentFacetedCanopy(UObject& Owner, UMaterialInterface& Material);
