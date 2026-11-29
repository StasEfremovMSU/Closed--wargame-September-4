#pragma once

#include "CoreMinimal.h"

#include "RegimentLandscapePresentation.h"

class UMaterialInterface;
class UStaticMesh;

inline constexpr int32 RegimentGrassCullDistanceCm = 4000;

TArray<FTransform> BuildRegimentGrassTransforms(battle::MarchTerrain Terrain, battle::MarchField Field,
    const battle::TerrainHill* Hill, std::span<const battle::Obstacle> Areas,
    TConstArrayView<FRegimentScenicTrack> ScenicTracks = {});

UStaticMesh* MakeRegimentGrassMesh(UObject& Owner, UMaterialInterface& Material);
