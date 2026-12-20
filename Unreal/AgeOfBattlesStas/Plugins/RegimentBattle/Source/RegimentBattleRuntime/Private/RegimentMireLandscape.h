#pragma once

#include "CoreMinimal.h"
#include "DynamicMesh/DynamicMesh3.h"

#include <span>

struct FMergonFortress;
class UTexture2D;
namespace battle { struct Obstacle; }

namespace RegimentMireLandscape
{
inline const FLinearColor IronWater(.094f, .017f, .0055f);
inline const FLinearColor CopperGlint(.355f, .105f, .028f);
inline constexpr uint32 BareSoil = 0x705039;

UTexture2D* BuildSoilAtlas(const FMergonFortress& Fort, FVector2D SurveySize,
    std::span<const battle::Obstacle> Areas);
UTexture2D* BuildMudDetail();
double ExteriorHeight(FVector2D Point, double Distance, double RimHeight);

struct FDetails
{
    UE::Geometry::FDynamicMesh3 Sedge;
    UE::Geometry::FDynamicMesh3 DistantSedge;
    UE::Geometry::FDynamicMesh3 Deadwood;
    UE::Geometry::FDynamicMesh3 Pools;
};

FDetails BuildDetails(const FMergonFortress& Fort, FVector2D HalfExtent, std::span<const battle::Obstacle> Areas,
    const UE::Geometry::FDynamicMesh3& Ground, const UE::Geometry::FDynamicMesh3* Exterior);
}
