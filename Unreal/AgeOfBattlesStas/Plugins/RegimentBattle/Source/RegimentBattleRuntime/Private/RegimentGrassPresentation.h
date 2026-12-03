#pragma once

#include "CoreMinimal.h"

#include "RegimentLandscapePresentation.h"

class UMaterialInterface;
class UStaticMesh;

inline constexpr int32 RegimentGrassCullDistanceCm = 4000;
inline constexpr int32 RegimentMeadowCullDistanceCm = 2850;
inline constexpr int32 RegimentButterflyCullDistanceCm = 2100;

struct FRegimentMeadowDetails
{
    TArray<FTransform> SeedHeads;
    TArray<FTransform> Butterflies;
};

TArray<FTransform> BuildRegimentGrassTransforms(battle::MarchTerrain Terrain, battle::MarchField Field,
    const battle::TerrainHill* Hill, std::span<const battle::Obstacle> Areas,
    TConstArrayView<FRegimentScenicTrack> ScenicTracks = {},
    const UE::Geometry::FDynamicMesh3* RenderedGround = nullptr);

UStaticMesh* MakeRegimentGrassMesh(UObject& Owner, UMaterialInterface& Material);

FRegimentMeadowDetails BuildRegimentMeadowDetails(battle::MarchTerrain Terrain,
    TConstArrayView<FTransform> Grass, std::span<const battle::Obstacle> Areas);

UStaticMesh* MakeRegimentMeadowMesh(UObject& Owner, UMaterialInterface& Material, bool bButterfly);
