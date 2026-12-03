#pragma once

#include "RegimentHillPresentation.h"

struct FRegimentPalaepaphosEarthworkSample
{
    double HeightCm = 0.0;
    ERegimentGroundMaterial Material = ERegimentGroundMaterial::Meadow;
    double ExposedSoil = 0.0;
    double FosseFloor = 0.0;
    double Scree = 0.0;
};

FRegimentPalaepaphosEarthworkSample RegimentPalaepaphosEarthworkAt(const battle::Obstacle& Area, FVector2D Point);
double RegimentPalaepaphosReliefCm(std::span<const battle::Obstacle> Areas, FVector2D Point);
double RegimentPalaepaphosWallCrestCm(const battle::Obstacle& Area);
inline constexpr double RegimentPalaepaphosReliefLimitCm = 150.0;

enum class ERegimentPalaepaphosMasonryMaterial : int32
{
    Weathered, Limestone, Chalk
};

UE::Geometry::FDynamicMesh3 BuildRegimentPalaepaphosMasonry(const battle::TerrainHill* Hill,
    std::span<const battle::Obstacle> Areas);
