#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"

THIRD_PARTY_INCLUDES_START
#include "battle/MarchMission.h"
THIRD_PARTY_INCLUDES_END

struct FMergonLayout;
struct FRegimentFieldScenery;

// One profile for the board meshes, moving figures and the officer camera, in local centimetres.
struct FRegimentBridgeDeck
{
    explicit FRegimentBridgeDeck(const battle::Obstacle& Area, const battle::TerrainHill* Hill);
    void Place(FRegimentFieldScenery& Scenery) const;
    TOptional<double> Surface(const FVector2D& Point) const;

private:
    double Start, End, CenterY, WidthScale;
    double West, East, WestFoot, EastFoot;
};

// Locations and mesh pivots are in board-local centimetres; the simulation owns all collision.
struct FRegimentFieldScenery
{
    using FHeight = TFunctionRef<double(const FVector2D&)>;
    static inline const FName FortressWallMesh = TEXT("AntiqueFortress/FortWall");
    static inline const FName CastleTownBartizanMesh = TEXT("RoyalCastle/WallBartizan");
    static inline const FName CastleRoundTowerMesh = TEXT("RoyalCastle/TowerRoundHigh");
    static inline const FName CastleRoofTurretMesh = TEXT("RoyalCastle/RoofTurret");
    FName FortressWallAsset = FortressWallMesh;
    TMap<FName, TArray<FTransform>> Instances;
    TArray<int32> FortressWallSegments;
    TArray<int32> FortressPlainWallSegments;
    TArray<int32> FortressBartizanSegments;
    struct FRoundTower
    {
        int32 BodyInstance;
        int32 TurretInstance;
    };
    TArray<FRoundTower> FortressRoundTowers;
    bool bSeparateGateMechanism = false;
    TOptional<FTransform> FortressGatehouse;
    int32 FortressGateSegment = INDEX_NONE;
    TOptional<FTransform> FortressOuterGatehouse;
    int32 FortressOuterGateSegment = INDEX_NONE;
    TOptional<FTransform> OpenFortressGatehouse;
    TOptional<FTransform> OpenLowerGatehouse;
    TOptional<FVector> RelicPlinthTop;
    std::vector<battle::SceneryCover> ScreenCover;
    void AddCover(const FVector& Position, double RadiusCm);

    void Place(FName Mesh, const FVector& Position, double Yaw = 0., FVector Scale = FVector::OneVector);
    void PlaceDecoration(FName Mesh, const FVector& Position, double Yaw = 0., FVector Scale = FVector::OneVector);
    void Fortress(const battle::MarchFortress& Fort);
    void Mergon(const FMergonLayout& Layout, battle::MarchTerrain Map, std::span<const battle::Obstacle> Areas,
        FHeight Height);
    void FortressSettlement(battle::MarchTerrain Map, battle::MarchField Field);
    void Crossing(const battle::MarchCrossing& Opening);
    bool TerrainArea(battle::MarchTerrain Map, const battle::Obstacle& Area, std::span<const battle::Obstacle> Areas,
                     FHeight Height, TFunctionRef<bool(FVector2D, double)> IsScenicTrack =
                         [](FVector2D, double) { return false; });
    void DressNorthernField(battle::MarchTerrain Map, FVector2D Half, std::span<const battle::Obstacle> Areas,
                           FHeight Height, bool bSurveyRiver);
    void DressNapoleonicField(battle::MarchTerrain Map, FVector2D Half, std::span<const battle::Obstacle> Areas,
        TFunctionRef<TOptional<double>(FVector2D)> GroundAt, TFunctionRef<bool(FVector2D, double)> IsScenicTrack);
    void Horizon(battle::MarchTerrain Map, FVector2D Half, FHeight Height,
                 TFunctionRef<bool(const FVector2D&)> IsWater);
};
