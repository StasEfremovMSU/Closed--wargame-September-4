#pragma once

#include "RegimentMissionPreset.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"

#include <vector>

namespace UE::Geometry { class FDynamicMesh3; }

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
    Platform,
    RoundTower,
    Wall,
    Arch,
    GateTower,
    LowerGateTower,
    WoodenBridge
};

struct FMergonFortModule
{
    EMergonFortModule Kind;
    FVector2f Center;
    float Length = 5.f;
    float Yaw = 0.f;
    double BaseCm = 0.;
    int32 RiverCrossing = INDEX_NONE;
};

struct FMergonWallSection
{
    FVector Center;
    double LengthCm;
};

struct FMergonRavineSection
{
    float Along;
    float NearCrest;
    float FarCrest;
    float Depth;
};

struct FMergonRavine
{
    // Along is measured in battlefield metres. For a north–south run it is Y.
    bool bAlongX;
    TArray<FMergonRavineSection> Sections;
    FMergonRavineSection Profile(float Along) const;
    FVector2f Point(float Along, float Across) const;
    float Height(FVector2f At) const;
};

enum class EMergonFortGround : int32 { Meadow, Turf, Scree, Limestone, Shale, Count };

struct FMergonRiverSection
{
    FVector2D Center;
    // Bank widths on either side of the downstream axis, in metres.
    double RightBank;
    double LeftBank;
    double BedWidth;
    double Depth;
};

struct FMergonRiverCrossing
{
    FVector2D Center;
    double Span;
    double Depth;
    double BaseCm;
    double TopCm;

    // FortWalkBridge measures 5 × 1.7 m, with 4.8 m to the deck and 5.48 m to the crown.
    double HeightScale() const { return (TopCm - BaseCm) / 548.; }
    double StoneJoinCm() const { return BaseCm + 480. * HeightScale() - 6.; }
    double FirstY() const { return Center.Y - .5 * Span; }
    double LastY() const { return Center.Y + .5 * Span; }
};

struct FMergonTerraceBand
{
    // Axial limits and transverse edges are in metres. Heights are relative to the field.
    bool bAlongX;
    double Start;
    double End;
    FVector2D EdgesAtStart;
    FVector2D EdgesAtEnd;
    double StartCm;
    double EndCm;
};

struct FMergonFortress
{
    // The west gatehouse is the common anchor of the fortress plan and its crossings.
    static constexpr double Scale = 1.10;
    static constexpr double WestGatehouseX = 18.95;
    static constexpr double BattlefieldX(double X) { return WestGatehouseX + (X - WestGatehouseX) * Scale; }
    static constexpr double BattlefieldAxis(double At, bool bXAxis) { return bXAxis ? BattlefieldX(At) : At * Scale; }

    // The authored plan below gives dimensions before scaling. RiverCm is the field's water level.
    static constexpr float Cell = 5.f;
    static constexpr float WallWidth = 1.6f;
    static constexpr float ArchDepth = 1.7f;
    static constexpr float ArchClearWidth = 4.05f;
    static constexpr float RoundRadius = 2.65f;
    static constexpr float BridgeWidth = 3.f;
    static constexpr float BridgeStart = 7.65f;
    static constexpr float GateWidthScale = 1.08f;
    static constexpr float GateDepthScale = .68f;
    static constexpr float GateFloor = -.19f;
    static constexpr float GateClearWidth = 2.64f;
    static constexpr float GateFace = 2.40f * GateDepthScale;
    static constexpr float DrawbridgeTip = 6.37f * GateDepthScale;
    static constexpr double DeckCm = 8.;
    static constexpr double UpperCourtCm = 1140.;
    static constexpr double IntermediateCourtCm = 750.;
    static constexpr double RiverCm = -550.;
    static constexpr double RampWest = 40.7;
    static constexpr double RampEast = 49.9;
    static constexpr double RampTop = 14.35;
    static constexpr double RampFoot = 29.4;

    TArray<FMergonFortModule> Modules;
    TArray<FMergonRavine> Ravines;
    TArray<FMergonRiverSection> River;
    TArray<FMergonRiverCrossing> RiverCrossings;
    int32 StairRiverCrossing = INDEX_NONE;
    FBox2D RiverBounds{ForceInit};
    TMap<FIntPoint, TArray<int32>> RiverReachIndex;
    TArray<FMergonTerraceBand> Paving;
    FVector2f WestGate = FVector2f::ZeroVector;
    FVector2f WestGatehouse = FVector2f::ZeroVector;
    FVector2f LowerGate = FVector2f::ZeroVector;
    FBox2f Bounds{ForceInit};

    double GroundHeightCm(FVector2D At) const;
    void SetRiverCourse(TConstArrayView<FMergonRiverSection> Stations);
    FVector2D RiverDirection(int32 Section) const;
    double RiverHeightCm(FVector2D At, FVector2D* Direction = nullptr) const;
    double WalkingHeightCm(FVector2D At) const;
    TArray<FMergonWallSection, TInlineAllocator<4>> WallSections(const FMergonFortModule& Wall) const;
    UE::Geometry::FDynamicMesh3 BuildGround(FVector2D HalfExtent) const;
    UE::Geometry::FDynamicMesh3 BuildPaving() const;
    UE::Geometry::FDynamicMesh3 BuildMasonry() const;
    UE::Geometry::FDynamicMesh3 BuildRiver(const UE::Geometry::FDynamicMesh3& Ground) const;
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
const FMergonFortress* FindFortress(FGuid Id);
void AppendTerrain(FGuid Id, std::vector<battle::Obstacle>& Areas, bool bBlockingOnly = false);
bool IsHiddenAmbushArrival(FGuid Id, int32 Team, int32 ArrivalSeconds);
bool LoadStandalone(FGuid Id, const FRegimentEraDefinition& Era, FMissionPreset& OutPreset);
void ApplyEpisode(FMissionPreset& Preset);
}
