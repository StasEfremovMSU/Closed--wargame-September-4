#include "RegimentMarchBoard.h"
#include "RegimentAncientKit.h"
#include "RegimentMedievalKit.h"
#include "RegimentBattlePlayback.h"
#include "RegimentDaykanTown.h"
#include "RegimentFieldScenery.h"
#include "RegimentSiegePresentation.h"
#include "RegimentGeneratedGround.h"
#include "RegimentRingMapScenery.h"
#include "RegimentGrassPresentation.h"
#include "RegimentHillPresentation.h"
#include "RegimentLandscapePresentation.h"
#include "RegimentMergon.h"
#include "RegimentMireLandscape.h"
#include "RegimentMireStone.h"
#include "RegimentMissionPreset.h"
#include "RegimentMissionRoster.h"
#include "RegimentSinenaLayout.h"
#include "RegimentPalaepaphosEarthworks.h"
#include "RegimentPalaepaphosGround.h"
#include "RegimentPalaepaphosSettlement.h"
#include "RegimentWallPresentation.h"

#include "Algo/BinarySearch.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/LocalFogVolumeComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/Level.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/LocalFogVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "MeshDescription.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "StaticMeshAttributes.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Intersection/IntrTriangle2AxisAlignedBox2.h"
#include "Misc/AutomationTest.h"
#include "StaticMeshResources.h"
#endif
#include "UObject/StrongObjectPtr.h"
#include "Async/ParallelFor.h"

THIRD_PARTY_INCLUDES_START
#include "battle/MarchMission.h"
#include "battle/World.h"
THIRD_PARTY_INCLUDES_END

namespace
{
constexpr double Cm = 100.0;
constexpr double DefaultViewDistance = 21100.0;
constexpr double LandscapeReach = 280000.0;
constexpr uint32 MergonMeadowColor = 0x77865F;
constexpr double SinenaWaterZ = -224.0;
constexpr double SinenaShoreOffsets[] = {-700., -450., -260., 0., 200., 420., 760., 1250., 2200., 4000., 8000.};

double SinenaShoreHeight(FVector2D Point, FVector2D HalfExtent)
{
    constexpr double Deck = Cm * battle::SinenaBridgeHalfWidth;
    const double Bank = FMath::Min(Cm * battle::SinenaBridgeHalfLength, HalfExtent.X);
    const double Inlet = FMath::SmoothStep(Deck + 180., Deck + 850., FMath::Abs(Point.Y));
    const double Local = 1. - FMath::SmoothStep(HalfExtent.Y - 1700., HalfExtent.Y, FMath::Abs(Point.Y));
    const double Bend = (290. * FMath::Sin(Point.Y / 1370. + FMath::Sign(Point.X)) +
        105. * FMath::Sin(Point.Y / 415. - FMath::Sign(Point.X))) * Local;
    const double Distance = FMath::Abs(Point.X) - Bank - Bend * Inlet;
    const double Shelf = -370. * (1. - FMath::SmoothStep(-520., 320., Distance));
    const double Approach = -370. * (1. - FMath::SmoothStep(-450., 0., Distance));
    const double Relief = (71. * FMath::PerlinNoise2D(Point / 695.) +
        124. * FMath::PerlinNoise2D(Point / 2550. + FVector2D(3.1, 2.7))) * Local;
    return FMath::Lerp(Approach, Shelf + Relief * FMath::SmoothStep(-370., 620., Distance), Inlet);
}

double SinenaRoadBend(double Side, double Run)
{
    return Side * FMath::SmoothStep(0., 2200., Run) * (410. * FMath::Sin(Run / 2200.) +
        110. * FMath::Sin(Run / 925. + Side));
}

UTexture2D* MakeDressedFieldAtlas(battle::MarchField Field, std::span<const battle::Obstacle> Areas, bool bSinena)
{
    using F = battle::TerrainFeature;
    constexpr int32 Size = 1024;
    const FVector2D Extent(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
    TArray<FColor> Colors;
    Colors.SetNumUninitialized(Size * Size);
    ParallelFor(Size, [&](int32 Y)
    {
        const double Row = FMath::Lerp(-Extent.Y, Extent.Y, (Y + .5) / Size);
        TArray<const battle::Obstacle*, TInlineAllocator<12>> Banks;
        for (const auto& Area : Areas)
            if ((Area.feature == F::RedoubtRamp || Area.feature == F::RedoubtBank || Area.feature == F::RedoubtFrontBank) &&
                Row > Cm * Area.min_y - 430. && Row < Cm * Area.max_y + 430.)
                Banks.Add(&Area);
        for (int32 X = 0; X < Size; ++X)
        {
            const FVector2D P(FMath::Lerp(-Extent.X, Extent.X, (X + .5) / Size), Row);
            const double Coarse = FMath::PerlinNoise2D(P / (bSinena ? 1870. : 7100.) + FVector2D(2.6, 8.6));
            const double Mottling = FMath::PerlinNoise2D(P / (bSinena ? 450. : 1350.) + FVector2D(4.3, 5.));
            const double Grain = FMath::PerlinNoise2D(P / (bSinena ? 88. : 280.) + FVector2D(1.7, 2.8));
            const double Mix = FMath::SmoothStep(-.56, .58, Coarse + .49 * Mottling + .17 * Grain);
            FVector Grass = bSinena ? FMath::Lerp(FVector(87., 109., 69.), FVector(145., 148., 92.), Mix) :
                FMath::Lerp(FVector(126., 133., 91.), FVector(177., 156., 107.), Mix);
            Grass *= 1. + .17 * Mottling + .13 * Grain;
            if (bSinena && FMath::Abs(P.X) < Cm * battle::SinenaBridgeHalfLength + 1250.)
            {
                const double Z = SinenaShoreHeight(P, Extent);
                const double Silt = (1. - FMath::SmoothStep(-180., 25., Z + 47. * Mottling + 29. * Grain)) * .96;
                const FVector Sediment = FMath::Lerp(FVector(96., 88., 65.), FVector(152., 137., 98.),
                    FMath::SmoothStep(-.51, .49, Mottling * .7 + Grain * .58));
                Grass = FMath::Lerp(Grass, Sediment, Silt);
            }
            for (const auto* Area : Banks)
            {
                const double A = Cm * Area->min_x, B = Cm * Area->max_x;
                if (P.X < A - 430. || P.X > B + 430.)
                    continue;
                const double Edge = FMath::Min(FMath::Min(P.X - A, B - P.X),
                    FMath::Min(P.Y - Cm * Area->min_y, Cm * Area->max_y - P.Y));
                const double Relief = RegimentEarthworkHeightCm(*Area, P.X, P.Y);
                const double Wash = FMath::SmoothStep(-330., 310., Edge + 115. * Mottling + 85. * Grain);
                const double Dry = FMath::SmoothStep(-70., 119., Relief + 70. * Mottling + 30. * Grain);
                const FVector Soil = FMath::Lerp(FVector(98., 78., 57.), FVector(152., 123., 85.), Dry);
                Grass = FMath::Lerp(Grass, Soil * (1. + .22 * Mottling + .23 * Grain), Wash * (.70 + .13 * Grain));
            }
            const auto Byte = [](double Value) { return uint8(FMath::Clamp(FMath::RoundToInt(Value), 0, 255)); };
            Colors[Y * Size + X] = FColor(Byte(Grass.X), Byte(Grass.Y), Byte(Grass.Z));
        }
    });
    return MakeRegimentGroundAtlas(Size, Size, Colors);
}

constexpr double RiverHalfWidth = 100.0 * battle::MarchRiverHalfWidth;
constexpr double CrossingHalfWidth = 100.0 * battle::MarchCrossings[0].half_width;
constexpr auto DaykanSceneryPath = TEXT("/BattleScenery/Maps/CastleTown/DaykanScenery.DaykanScenery");

FTransform FortressCollapsePose(FTransform Wall, double Progress)
{
    const double Angle = FMath::DegreesToRadians(-54. * Progress);
    Wall.SetRotation(Wall.GetRotation() * FQuat(FVector::ForwardVector, Angle));
    Wall.AddToTranslation(FVector(0, 0, Progress >= 1. ? -1500. : -680. * Progress * Progress));
    return Wall;
}

UTexture2D* LoadGroundSurvey(battle::MarchTerrain Terrain)
{
    const FString Name = FString::Printf(TEXT("T_Survey_%s_Albedo"), RegimentMissionPresets::TerrainKey(Terrain));
    const FString Path = FString::Printf(TEXT("/Game/Battle/Materials/Terrain/%s.%s"), *Name, *Name);
    return LoadObject<UTexture2D>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
}

constexpr int32 SurveyFieldMaterialSlot = int32(ERegimentGroundMaterial::Limestone) + 1;

bool HasBakedFordApproaches(battle::MarchTerrain Terrain, battle::MarchField Field, bool bStockSurvey, bool bSurveyRiver)
{
    // These maps have only the short approach zones from MarchTerrainAreas.
    // The survey already paints a gravel wash on either side of all three fords.
    using T = battle::MarchTerrain;
    // Resizing stretches the atlas, but the simulated fords stay at fixed world coordinates.
    return bStockSurvey && bSurveyRiver &&
        ((Terrain == T::Kalka && Field == battle::MarchField{765, 480}) ||
         (Terrain == T::Dorylaeum && Field == battle::MarchField{735, 480}));
}

bool UsesSurveyGroundSlot(int32 Slot)
{
    using G = ERegimentGroundMaterial;
    return Slot == int32(G::Meadow) || Slot == int32(G::Crest) || Slot == int32(G::Wood) ||
        Slot == int32(G::Marsh) || Slot == SurveyFieldMaterialSlot;
}

void MarkScenicFieldsForSurvey(UE::Geometry::FDynamicMesh3& Mesh, std::span<const battle::Obstacle> Areas,
    bool bBlendEarthworks = false, bool bBlendScree = false)
{
    using F = battle::TerrainFeature;
    using G = ERegimentGroundMaterial;
    auto* Materials = Mesh.Attributes()->GetMaterialID();
    for (const int32 Face : Mesh.TriangleIndicesItr())
    {
        const int32 Slot = Materials->GetValue(Face);
        if ((bBlendEarthworks && (Slot == int32(G::Ditch) || Slot == int32(G::EarthBank) || Slot == int32(G::BankTurf))) ||
            (bBlendScree && (Slot == int32(G::Scree) || Slot == int32(G::Limestone))))
        {
            Materials->SetValue(Face, SurveyFieldMaterialSlot);
            continue;
        }
        if (Slot != int32(G::Field))
            continue;
        const auto Triangle = Mesh.GetTriangle(Face);
        const auto Center = (Mesh.GetVertex(Triangle.A) + Mesh.GetVertex(Triangle.B) + Mesh.GetVertex(Triangle.C)) /
            (3.0 * Cm);
        // Only cultivated plots receive the painted parcels.
        for (const auto& Area : Areas)
        {
            if ((Area.feature != F::PloughedField && Area.feature != F::RedoubtInterior) ||
                Center.X < Area.min_x || Center.X > Area.max_x || Center.Y < Area.min_y || Center.Y > Area.max_y)
                continue;
            if (Area.feature == F::PloughedField)
                Materials->SetValue(Face, SurveyFieldMaterialSlot);
            break;
        }
    }
}

enum class EShape : uint8 { Box, Cylinder, Cone, Sphere, Canopy, HorizonBroadleaf, HorizonConifer, Count };

enum class EBoardColor : uint8
{
    Earth, Rim, Meadow, Lawn, DryGrass, Bank, DeepWater, Ford,
    Stone, Dust, Bridge, Plank, LightPlank, Timber, PineShade, Pine, PineLight,
    Blue, BlueLight, Orange, OrangeLight, Ivory, Brass,
    Harvest, Stubble, WallMortar, WallStone, WallPale, WallCap,
    Plain, Reed, Snow, ShelteredSnow, Ice, IceBand, IceStreak, RouteOpen, RouteBlocked,
    DistantGrass, DistantField, DistantTrees, WinterTrees, Rut, WetGravel, Ditch, EarthBank, BankTurf, Scree, Limestone, RockSeam,
    PaphosLimestone, PaphosStoneShade, PaphosPlaster, PaphosClayPlaster, PaphosRoof, PaphosRoofLight,
    PaphosTimber, PaphosReed, PaphosShadow, PaphosTerracotta, MarshSurface, Count
};

const TCHAR* const ShapePaths[] =
{
    TEXT("/Engine/BasicShapes/Cube.Cube"),
    TEXT("/Engine/BasicShapes/Cylinder.Cylinder"),
    TEXT("/Engine/BasicShapes/Cone.Cone"),
    TEXT("/Engine/BasicShapes/Sphere.Sphere")
};

constexpr uint32 BoardColors[] =
{
    0x3B372D, 0x776546, 0x8B9C62, 0x839459, 0x96A369, 0xAA9669,
    0x315C75, 0x729D96, 0x827B6E, 0xB69A66,
    0x51402E, 0x996C42, 0xAC8152, 0x654B34, 0x415739, 0x526B41, 0x657C48,
    0x255F99, 0x69AEE0, 0xA8472A, 0xEC9663, 0xF3E5C3, 0xF0C46E,
    0xB7A371, 0xC4AE73, 0x645D55, 0x938F83, 0xAFABA0, 0xC0B7A8,
    0xC2AA70, 0x9D9360, 0xCDD9D5, 0xA9B9B4, 0x93BBC7, 0xAEC9D0, 0xD7E5DF,
    0x8FF4BB, 0xFE6F62, 0x82927F, 0xA49E80, 0x586E60, 0x60736F,
    0x89724A, 0x958974, 0x715941, 0x967551, 0x9A8E5C, 0x9F9273, 0xA39B89, 0x847D70,
    0xBDA981, 0x9B8C73, 0xDECB9F, 0xC6A17A, 0xAD8F61, 0xC4AE84,
    0x574332, 0xB29B63, 0x382C22, 0x985938, 0x4B7065
};

static_assert(UE_ARRAY_COUNT(ShapePaths) == int32(EShape::Canopy));
static_assert(UE_ARRAY_COUNT(BoardColors) == int32(EBoardColor::Count));

UStaticMesh* MakeHorizonTreeMesh(UObject& Owner, UMaterialInterface& Material, bool bConifer)
{
    FMeshDescription Description;
    FStaticMeshAttributes Attributes(Description);
    Attributes.Register();
    auto Positions = Attributes.GetVertexPositions();
    auto Normals = Attributes.GetVertexInstanceNormals();
    auto Tangents = Attributes.GetVertexInstanceTangents();
    auto Signs = Attributes.GetVertexInstanceBinormalSigns();
    Attributes.GetVertexInstanceUVs().SetNumChannels(1);
    const auto Group = Description.CreatePolygonGroup();
    const FName Slot(TEXT("Tree"));
    Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Slot;

    const auto Vertex = [&](FVector3f Position)
    {
        const auto Id = Description.CreateVertex();
        Positions[Id] = Position;
        return Id;
    };
    const auto Face = [&](FVertexID A, FVertexID B, FVertexID C)
    {
        const auto Edge = Positions[B] - Positions[A];
        const auto Normal = FVector3f::CrossProduct(Positions[C] - Positions[A], Edge).GetSafeNormal();
        const FVertexInstanceID Corners[] = {Description.CreateVertexInstance(A),
            Description.CreateVertexInstance(B), Description.CreateVertexInstance(C)};
        for (const auto Corner : Corners)
        {
            Normals[Corner] = Normal;
            Tangents[Corner] = Edge.GetSafeNormal();
            Signs[Corner] = 1.f;
        }
        Description.CreateTriangle(Group, Corners);
    };

    // The trunk ends inside the crown, so neither end needs a cap.
    constexpr int32 TrunkSides = 3;
    FVertexID Root[TrunkSides], TrunkTop[TrunkSides];
    for (int32 Side = 0; Side < TrunkSides; ++Side)
    {
        const float Angle = Side * (2.f * UE_PI / TrunkSides);
        const FVector3f Base(5.f * FMath::Cos(Angle), 5.f * FMath::Sin(Angle), 0.f);
        Root[Side] = Vertex(Base);
        TrunkTop[Side] = Vertex(FVector3f(.7f * Base.X, .7f * Base.Y, 50.f));
    }
    for (int32 Side = 0; Side < TrunkSides; ++Side)
    {
        const int32 Next = (Side + 1) % TrunkSides;
        Face(Root[Side], TrunkTop[Next], Root[Next]);
        Face(Root[Side], TrunkTop[Side], TrunkTop[Next]);
    }

    constexpr int32 CrownSides = 5;
    constexpr float Radii[] = {48.f, 42.f, 50.f, 43.f, 47.f};
    const auto Bottom = Vertex(FVector3f(0.f, 0.f, bConifer ? 23.f : 29.f));
    const auto Tip = Vertex(bConifer ? FVector3f(3.f, -1.f, 100.f) : FVector3f(-8.f, 5.f, 100.f));
    FVertexID Lower[CrownSides], Upper[CrownSides];
    for (int32 Side = 0; Side < CrownSides; ++Side)
    {
        const float Angle = Side * (2.f * UE_PI / CrownSides);
        const float Radius = Radii[Side];
        Lower[Side] = Vertex(FVector3f(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle),
            (bConifer ? 36.f : 53.f) + 2.f * (Side % 3)));
        if (!bConifer)
            Upper[Side] = Vertex(FVector3f(.73f * Radius * FMath::Cos(Angle + .24f),
                .73f * Radius * FMath::Sin(Angle + .24f), 80.f + 3.f * (Side % 3)));
    }
    for (int32 Side = 0; Side < CrownSides; ++Side)
    {
        const int32 Next = (Side + 1) % CrownSides;
        Face(Bottom, Lower[Side], Lower[Next]);
        if (bConifer)
            Face(Lower[Side], Tip, Lower[Next]);
        else
        {
            Face(Lower[Side], Upper[Next], Lower[Next]);
            Face(Lower[Side], Upper[Side], Upper[Next]);
            Face(Upper[Side], Tip, Upper[Next]);
        }
    }

    auto* Mesh = NewObject<UStaticMesh>(&Owner, NAME_None, RF_Transient);
    Mesh->bSupportRayTracing = false;
    Mesh->GetStaticMaterials().Emplace(&Material, Slot);
    UStaticMesh::FBuildMeshDescriptionsParams Params;
    Params.bFastBuild = true;
    Params.bCommitMeshDescription = false;
    Params.bMarkPackageDirty = false;
    return Mesh->BuildFromMeshDescriptions({&Description}, Params) ? Mesh : nullptr;
}

struct FShapeBatch
{
    EShape Shape;
    EBoardColor Color;
    TArray<FTransform> Instances;
    bool bCastShadow = true;
};

struct FFortressGateVisual
{
    TWeakObjectPtr<USkeletalMeshComponent> Component;
    int32 Segment = INDEX_NONE;
    bool bOpen = false;
};

struct FBoardVisual
{
    TWeakObjectPtr<USceneComponent> Root;
    TArray<TWeakObjectPtr<UDynamicMeshComponent>> Surfaces;
    TArray<TWeakObjectPtr<UInstancedStaticMeshComponent>> Meshes;
    FFortressGateVisual Gatehouse;
    FFortressGateVisual OuterGatehouse;
    FFortressGateVisual OpenGatehouse;
    FFortressGateVisual OpenLowerGatehouse;
    TArray<TWeakObjectPtr<UInstancedStaticMeshComponent>> FortressWalls;
    TArray<int32> FortressWallInstances;
    TArray<FTransform> FortressIntactWalls;
    TArray<int32> FortressWallSegments;
    TBitArray<> CollapsedWalls;
    TMap<int32, battle::Tick> ActiveWallCollapses;
    TOptional<battle::Tick> FortressDamageTick;
    TArray<FRegimentFieldScenery::FRoundTower> FortressRoundTowers;
    TWeakObjectPtr<UInstancedStaticMeshComponent> FortressTowerBodies;
    TWeakObjectPtr<UInstancedStaticMeshComponent> FortressTowerTurrets;
    TWeakObjectPtr<UStaticMeshComponent> OpenFortressTower;
    struct FHiddenCanopy
    {
        int32 Corner;
        FTransform Body;
        TOptional<FTransform> Turret;
    };
    TOptional<FHiddenCanopy> HiddenCanopy;
    TWeakObjectPtr<UTextRenderComponent> Label;

    void Destroy()
    {
        if (auto* Tower = OpenFortressTower.Get())
            Tower->DestroyComponent();
        OpenFortressTower.Reset();
        HiddenCanopy.Reset();
        for (auto* Visual : {&Gatehouse, &OuterGatehouse, &OpenGatehouse, &OpenLowerGatehouse})
        {
            if (auto* Gate = Visual->Component.Get())
                Gate->DestroyComponent();
            *Visual = {};
        }
        if (UTextRenderComponent* Text = Label.Get())
            Text->DestroyComponent();
        Label.Reset();

        for (const auto& Mesh : Surfaces)
            if (UDynamicMeshComponent* Component = Mesh.Get())
                Component->DestroyComponent();
        Surfaces.Reset();

        for (const auto& Mesh : Meshes)
            if (UInstancedStaticMeshComponent* Component = Mesh.Get())
                Component->DestroyComponent();
        Meshes.Reset();

        if (USceneComponent* Component = Root.Get())
            Component->DestroyComponent();
        Root.Reset();
    }
};

struct FRegimentVisual
{
    FBoardVisual Token;
    FBoardVisual Selection;
    FBoardVisual Waypoint;
    int32 Team = 0;

    void Destroy()
    {
        Waypoint.Destroy();
        Selection.Destroy();
        Token.Destroy();
    }
};

void AddShape(TArray<FShapeBatch>& Batches, EShape Shape, EBoardColor Color, const FVector& Position,
    const FVector& Size, const FRotator& Rotation = FRotator::ZeroRotator, bool bCastShadow = true)
{
    FShapeBatch* Batch = Batches.FindByPredicate([Shape, Color, bCastShadow](const FShapeBatch& Candidate)
    {
        return Candidate.Shape == Shape && Candidate.Color == Color && Candidate.bCastShadow == bCastShadow;
    });
    if (!Batch)
        Batch = &Batches.Add_GetRef({Shape, Color, {}, bCastShadow});

    Batch->Instances.Emplace(Rotation, Position, Size / 100.0);
}

void AddBox(TArray<FShapeBatch>& Batches, EBoardColor Color, const FVector& Position, const FVector& Size,
    double Yaw = 0.0)
{
    AddShape(Batches, EShape::Box, Color, Position, Size, FRotator(0.0, Yaw, 0.0));
}

void AddRelicChalice(TArray<FShapeBatch>& Batches, const FVector& PlinthTop)
{
    using B = EBoardColor;
    AddShape(Batches, EShape::Cylinder, B::Brass, PlinthTop + FVector(0., 0., 8.), {95., 95., 16.});
    AddShape(Batches, EShape::Cylinder, B::Brass, PlinthTop + FVector(0., 0., 43.), {24., 24., 58.});
    AddShape(Batches, EShape::Cone, B::Brass, PlinthTop + FVector(0., 0., 106.), {176., 176., 76.},
        FRotator(180., 0., 0.));
    AddShape(Batches, EShape::Cylinder, B::Brass, PlinthTop + FVector(0., 0., 143.), {184., 184., 10.});
    AddShape(Batches, EShape::Cylinder, B::PaphosShadow, PlinthTop + FVector(0., 0., 149.), {158., 158., 2.});
}

void AddPalaepaphosArchitecture(TArray<FShapeBatch>& Batches, TConstArrayView<FPalaepaphosBox> Boxes)
{
    using B = EBoardColor;
    constexpr B Finishes[] = {B::PaphosLimestone, B::PaphosStoneShade, B::PaphosPlaster, B::PaphosClayPlaster,
        B::PaphosRoof, B::PaphosRoofLight, B::PaphosTimber, B::PaphosReed, B::PaphosShadow, B::PaphosTerracotta};
    static_assert(UE_ARRAY_COUNT(Finishes) == int32(EPalaepaphosFinish::Count));
    for (const auto& Box : Boxes)
        AddShape(Batches, Box.bRound ? EShape::Cylinder : EShape::Box, Finishes[int32(Box.Finish)],
                 Box.Position, Box.Size, FRotator(Box.Pitch, Box.Yaw, 0.));
}

void AddBridge(TArray<FShapeBatch>& Batches, double Y)
{
    const double BridgeLength = 2.0 * (RiverHalfWidth + 220.0);
    const double BridgeWidth = 2.0 * CrossingHalfWidth;
    AddBox(Batches, EBoardColor::Bridge, { 0.0, Y, -19.0 }, { BridgeLength, BridgeWidth, 100.0 });
    for (double X : { -380.0, 380.0 })
        AddBox(Batches, EBoardColor::Stone, { X, Y, -99.0 }, { 180.0, BridgeWidth + 70.0, 180.0 });

    constexpr int32 PlankCount = 18;
    const double PlankPitch = BridgeLength / PlankCount;
    for (int32 Index = 0; Index < PlankCount; ++Index)
    {
        const double X = (Index + 0.5) * PlankPitch - BridgeLength / 2.0;
        const EBoardColor Color = Index % 3 == 1 ? EBoardColor::LightPlank : EBoardColor::Plank;
        AddBox(Batches, Color, { X, Y, 40.0 }, { PlankPitch - 5.0, BridgeWidth - 4.0, 18.0 });
    }

    for (const double Edge : { Y - CrossingHalfWidth - 25.0, Y + CrossingHalfWidth + 25.0 })
    {
        AddBox(Batches, EBoardColor::Timber, { 0.0, Edge, 142.0 }, { BridgeLength, 42.0, 38.0 });
        for (const double X : { -645.0, -215.0, 215.0, 645.0 })
            AddBox(Batches, EBoardColor::Timber, { X, Edge, 98.0 }, { 50.0, 50.0, 139.0 });
    }
}

void AddFord(TArray<FShapeBatch>& Batches)
{
    AddBox(Batches, EBoardColor::Ford, { 0.0, 0.0, -34.0 },
        { RiverHalfWidth * 2.0, CrossingHalfWidth * 2.0, 54.0 });
    FRandomStream Gravel(1681);
    for (int32 Index = 0; Index < 34; ++Index)
    {
        const double X = Gravel.FRandRange(-.92f, .92f) * RiverHalfWidth;
        const double Y = Gravel.FRandRange(-.93f, .93f) * CrossingHalfWidth;
        const double Width = Gravel.FRandRange(23.f, 89.f);
        AddShape(Batches, EShape::Cylinder, Index % 5 == 0 ? EBoardColor::Stone : EBoardColor::WetGravel,
            {X, Y, -8.0}, {Width, Width * Gravel.FRandRange(.57f, .87f), Gravel.FRandRange(4.f, 14.f)},
            FRotator(5.0, Gravel.FRandRange(0.f, 180.f), -4.0));
    }
}

void AddTree(TArray<FShapeBatch>& Batches, FRandomStream& Random, const FVector& Ground,
    double Height, bool bConifer, bool bLayered, bool bFaceted = false)
{
    const double Crown = Height * Random.FRandRange(.52f, .76f);
    const FRotator Lean(Random.FRandRange(-8.f, 8.f), Random.FRandRange(0.f, 360.f),
        Random.FRandRange(-7.f, 7.f));
    const auto Raised = [&](double Scale) { return Ground + Lean.RotateVector(FVector(0, 0, Height * Scale)); };
    const EBoardColor Options[] = {EBoardColor::PineShade, EBoardColor::Pine, EBoardColor::PineLight};
    const EBoardColor Color = Options[Random.RandRange(0, UE_ARRAY_COUNT(Options) - 1)];
    AddShape(Batches, EShape::Cylinder, EBoardColor::Timber, Raised(.23),
        {.20 * Crown, .20 * Crown, .48 * Height}, Lean);
    if (bLayered)
        AddShape(Batches, EShape::Cone, EBoardColor::PineShade, Raised(.48),
            {Crown, Crown * .84, .62 * Height}, Lean);
    const EShape CrownShape = bConifer ? EShape::Cone : bFaceted ? EShape::Canopy : EShape::Sphere;
    AddShape(Batches, CrownShape, Color, Raised(bLayered ? .74 : .69),
        {Crown * (bLayered ? .78 : 1.0), Crown * Random.FRandRange(.72f, .94f), .64 * Height}, Lean);
}

constexpr EBoardColor PaintedPatchMaterials[] = {
    EBoardColor::Earth, EBoardColor::Rut, EBoardColor::MarshSurface, EBoardColor::Dust
};

struct FPaintedTerrainVisual
{
    UE::Geometry::FDynamicMesh3 Ground;
    TArray<FShapeBatch> Trees;
};

FPaintedTerrainVisual MakePaintedTerrain(TConstArrayView<battle::Obstacle> Areas,
    const battle::TerrainHill* Hill, const UE::Geometry::FDynamicMesh3* RenderedGround)
{
    using namespace UE::Geometry;
    using F = battle::TerrainFeature;
    FPaintedTerrainVisual Result;
    auto& Mesh = Result.Ground;
    Mesh.EnableAttributes();
    Mesh.Attributes()->EnableMaterialID();
    auto* Materials = Mesh.Attributes()->GetMaterialID();
    auto* Normals = Mesh.Attributes()->PrimaryNormals();
    auto* UVs = Mesh.Attributes()->PrimaryUV();
    const bool bSampleGround = RenderedGround && RenderedGround->TriangleCount() > 0;
    const FDynamicMeshAABBTree3 GroundTree(RenderedGround, bSampleGround);
    const double RayHeight = bSampleGround ? RenderedGround->GetBounds().Max.Z + 50. : 0.;
    const auto GroundAt = [&](double X, double Y)
    {
        double Distance = 0.;
        int32 Face = INDEX_NONE;
        if (bSampleGround && GroundTree.FindNearestHitTriangle(
                FRay3d(FVector(X, Y, RayHeight), -FVector::UpVector), Distance, Face))
            return RayHeight - Distance;
        return Hill ? Cm * battle::HillHeight(*Hill, {float(X / Cm), float(Y / Cm), 0.f}) : 0.;
    };
    FRandomStream Forest(4189);
    for (int32 Index = 0; Index < Areas.Num(); ++Index)
    {
        const auto& Area = Areas[Index];
        const FVector2D Min(Cm * Area.min_x, Cm * Area.min_y);
        const FVector2D Max(Cm * Area.max_x, Cm * Area.max_y);
        const FVector2D Size = Max - Min;
        if (Area.feature == F::Forest)
        {
            const int32 Count = FMath::Clamp(FMath::CeilToInt(Size.X * Size.Y / 300000.), 1, 24);
            for (int32 Tree = 0; Tree < Count; ++Tree)
            {
                const double X = Min.X + Size.X * Forest.FRandRange(.04f, .96f);
                const double Y = Min.Y + Size.Y * Forest.FRandRange(.04f, .96f);
                const double Height = Forest.FRandRange(350.f, 710.f);
                AddTree(Result.Trees, Forest, {X, Y, GroundAt(X, Y) - 6.}, Height, false, false, true);
            }
            continue;
        }

        const double Lift = 4. + .04 * Index;
        const bool bTessellate = Hill || bSampleGround;
        const int32 Cols = bTessellate ? FMath::Clamp(FMath::CeilToInt(Size.X / 240.), 1, 24) : 1;
        const bool bFurrows = Area.feature == F::PloughedField;
        const int32 Rows = bTessellate || bFurrows
            ? FMath::Clamp(FMath::CeilToInt(Size.Y / (bFurrows ? 80. : 240.)), bFurrows ? 3 : 1, 32)
            : 1;
        const int32 Start = Mesh.VertexCount();
        const int32 Stride = Cols + 1;
        for (int32 Row = 0; Row <= Rows; ++Row)
            for (int32 Col = 0; Col <= Cols; ++Col)
            {
                const double X = FMath::Lerp(Min.X, Max.X, double(Col) / Cols);
                const double Y = FMath::Lerp(Min.Y, Max.Y, double(Row) / Rows);
                Mesh.AppendVertex({X, Y, GroundAt(X, Y) + Lift});
                Normals->AppendElement(FVector3f::UpVector);
                UVs->AppendElement(FVector2f(float(X / Cm), float(Y / Cm)));
            }
        const auto Face = [&](int32 A, int32 B, int32 C, int32 Material)
        {
            const int32 Id = Mesh.AppendTriangle(A, B, C);
            Materials->SetValue(Id, Material);
            Normals->SetTriangle(Id, {A, B, C});
            UVs->SetTriangle(Id, {A, B, C});
        };
        for (int32 Row = 0; Row < Rows; ++Row)
        {
            const int32 Material = bFurrows ? Row % 2 : Area.feature == F::Marsh ? 2 : 3;
            for (int32 Col = 0; Col < Cols; ++Col)
            {
                const int32 A = Start + Row * Stride + Col;
                const int32 B = A + 1;
                const int32 C = A + Stride;
                const int32 D = C + 1;
                Face(A, D, B, Material);
                Face(A, C, D, Material);
            }
        }
    }
    return Result;
}

void AddWoodland(TArray<FShapeBatch>& Batches, battle::MarchField Field, const battle::TerrainHill* Hill = nullptr,
                 FRegimentFieldScenery* Scenery = nullptr, const TOptional<FVector>& RelicPlinthTop = {})
{
    const FVector2D Groves[] =
    {
        { -5020.0, -2970.0 }, { -2550.0, -3040.0 }, { -4400.0, 2790.0 }, { -1890.0, 3070.0 },
        { 1920.0, -3010.0 }, { 4620.0, -2850.0 }, { 2710.0, 2940.0 }, { 5130.0, 2850.0 }
    };

    const double HorizontalScale = Field.HalfWidth() / battle::MarchHalfWidth;
    const double VerticalScale = Field.HalfHeight() / battle::MarchHalfHeight;
    FRandomStream Random(7027);
    for (const FVector2D& Grove : Groves)
    {
        for (int32 Index = 0; Index < 6; ++Index)
        {
            const double X = Grove.X * HorizontalScale + Random.FRandRange(-550.0f, 550.0f);
            const double Y = Grove.Y * VerticalScale + Random.FRandRange(-325.0f, 325.0f);
            const double Height = Random.FRandRange(235.0f, 550.0f);
            const double Ground = Hill ? Cm * battle::HillHeight(*Hill, {float(X / Cm), float(Y / Cm), 0.f}) : 0.0;
            // These fallback copses are separate from the authored woods. Keep their foliage off the relic.
            constexpr double RelicClearingRadiusCm = 1150.;
            const bool bInRelicClearing = RelicPlinthTop &&
                FVector2D(X - RelicPlinthTop->X, Y - RelicPlinthTop->Y).SizeSquared() <
                    FMath::Square(RelicClearingRadiusCm);
            if (Scenery)
            {
                if (Index % 3 == 0)
                {
                    const double Yaw = Random.FRandRange(-180.f, 180.f);
                    if (!bInRelicClearing)
                        Scenery->Place(Index == 0 ? TEXT("WoodEdgeSparse") : TEXT("WoodEdgeOpening"), {X, Y, Ground - 5.},
                            Yaw, FVector(Height / 500.));
                }
            }
            else if (!bInRelicClearing)
                AddTree(Batches, Random, {X, Y, Ground}, Height, true, true);
        }
    }
}

TArray<FShapeBatch> MakeRiverTerrain(battle::MarchTerrain Terrain, battle::MarchField Field, bool bSurveyGround,
    bool bSurveyRiver, FRegimentFieldScenery* Scenery)
{
    TArray<FShapeBatch> Batches;
    const auto Crossings = battle::MarchCrossingsFor(Terrain);
    const auto NearCrossing = [Crossings](double Y, double Distance)
    {
        return std::ranges::any_of(Crossings, [=](const auto& Crossing)
        {
            return FMath::Abs(Y - 100.0 * Crossing.y) < Distance;
        });
    };
    const double BoardHalfWidth = Cm * Field.HalfWidth();
    const double BoardHalfDepth = Cm * Field.HalfHeight();
    const double Width = 2.0 * BoardHalfWidth;
    const double Depth = 2.0 * BoardHalfDepth;
    const double MeadowWidth = BoardHalfWidth - RiverHalfWidth;
    AddBox(Batches, EBoardColor::Earth, { 0.0, 0.0, -260.0 }, { Width, Depth, 360.0 });
    AddBox(Batches, EBoardColor::Rim, { 0.0, 0.0, -378.0 }, { Width + 95.0, Depth + 95.0, 50.0 });
    if (!bSurveyRiver)
    {
        AddBox(Batches, EBoardColor::DeepWater, { 0.0, 0.0, -65.0 }, { RiverHalfWidth * 2.0, Depth, 50.0 });

        for (double Side : { -1.0, 1.0 })
        {
            AddBox(Batches, EBoardColor::Meadow, { Side * (BoardHalfWidth + RiverHalfWidth) / 2.0, 0.0, -40.0 },
                { MeadowWidth, Depth, 80.0 });
            AddBox(Batches, EBoardColor::Bank, { Side * (RiverHalfWidth - 38.0), 0.0, -28.0 },
                { 75.0, Depth, 47.0 });

            for (const auto& Opening : Crossings)
            {
                const double Crossing = Opening.y * 100.0;
                // The worn track continues into the meadow beyond its packed surface.
                AddBox(Batches, EBoardColor::Bank, { Side * 1740.0, Crossing + Side * 48.0, 1.0 },
                    { 725.0, 350.0, 4.0 }, Side * 7.0);
            }

            if (bSurveyGround)
                continue;
            for (const double Edge : { -1.0, 1.0 })
            {
                const double MeadowScale = MeadowWidth / (Cm * battle::MarchHalfWidth - RiverHalfWidth);
                const double GrassX = RiverHalfWidth + (3710.0 - RiverHalfWidth) * MeadowScale;
                const double LawnX = RiverHalfWidth + (4020.0 - RiverHalfWidth) * MeadowScale;
                AddBox(Batches, EBoardColor::DryGrass, { Side * GrassX, Edge * (BoardHalfDepth - 280.0), 1.0 },
                    { 4550.0 * MeadowScale, 525.0, 3.0 });
                AddBox(Batches, EBoardColor::Lawn, { Side * LawnX, Edge * (BoardHalfDepth - 650.0), 1.5 },
                    { 2600.0 * MeadowScale, 470.0, 4.0 }, Side * Edge * 8.0);
            }
        }
    }

    FRandomStream Shore(344);
    const float ShoreLimit = float(BoardHalfDepth - 210.0);
    const int32 StoneCount = FMath::RoundToInt(17.0 * BoardHalfDepth / (Cm * battle::MarchHalfHeight));
    for (int32 Index = 0; Index < StoneCount; ++Index)
    {
        const double Y = Shore.FRandRange(-ShoreLimit, ShoreLimit);
        if (NearCrossing(Y, 500.0))
            continue;

        const double Side = Index % 2 == 0 ? -1.0 : 1.0;
        const double Bank = Side * RiverHalfWidth;
        if (Scenery && Index % 3 == 0 && !std::ranges::any_of(Crossings, [Y](const auto& Opening)
            { return FMath::Abs(Y - Cm * Opening.y) < Cm * Opening.half_width + 320.0; }))
        {
            // The painted banks can extend inland from the tactical channel.
            const double BankOffset = bSurveyRiver ? 180.0 : 0.0;
            Scenery->Place(TEXT("Sedge"), {Bank + Side * BankOffset, Y, -20.0}, Index * 37.0);
            if (!bSurveyRiver)
                Scenery->Place(Index % 2 ? TEXT("Sandbar") : TEXT("Riverbank"),
                    {Bank, Y, -35.0}, Bank < 0 ? -90.0 : 90.0, {1.0, .52, .62});
            Scenery->Place(TEXT("RiverPebbles"), {Bank + Side * (BankOffset + 86.0), Y, 0.0}, Index * 53.0);
            Scenery->Place(TEXT("BankWillow"), {Bank + Side * (BankOffset + 196.0), Y + 69.0, 0.0}, Index * 67.0);
        }
        else if (!bSurveyRiver)
            AddShape(Batches, EShape::Sphere, EBoardColor::Stone, {Bank, Y, -13.0},
                {Shore.FRandRange(65.0f, 135.0f), Shore.FRandRange(45.0f, 118.0f), 55.0});
    }

    for (const auto& Opening : Crossings)
    {
        if (Opening.ford && bSurveyRiver)
            continue;
        if (Scenery)
            Scenery->Crossing(Opening);
        else if (Opening.ford)
            AddFord(Batches);
        else
            AddBridge(Batches, Opening.y * 100.0);
    }
    AddWoodland(Batches, Field, nullptr, Scenery);
    return Batches;
}

void AddHedge(TArray<FShapeBatch>& Batches, const battle::Obstacle& Hedge)
{
    const double X = (Hedge.min_x + Hedge.max_x) * Cm / 2.0;
    const double Y = (Hedge.min_y + Hedge.max_y) * Cm / 2.0;
    const double Width = (Hedge.max_x - Hedge.min_x) * Cm;
    const double Length = (Hedge.max_y - Hedge.min_y) * Cm;
    const int32 Panels = FMath::Max(1, FMath::CeilToInt(Length / 210.0));
    const double Span = Length / Panels;
    AddBox(Batches, EBoardColor::Timber, { X, Y, 72.0 }, { Width * .62, Length, 104.0 });
    for (int32 Panel = 0; Panel < Panels; ++Panel)
    {
        const double Center = Hedge.min_y * Cm + (Panel + .5) * Span;
        AddBox(Batches, Panel % 2 == 0 ? EBoardColor::Bridge : EBoardColor::Timber,
            { X, Center, 138.0 }, { Width, Span, 28.0 });
        AddBox(Batches, EBoardColor::Bridge, { X, Center, 92.0 }, { Width, FMath::Min(28.0, Span), 184.0 });
        for (const double Side : {-1.0, 1.0})
            AddBox(Batches, EBoardColor::Plank, { X + Side * Width * .34, Center, 41.0 },
                { Width * .28, Span, 28.0 });
    }
}

void AddNagashinoPalisade(TArray<FShapeBatch>& Batches, const battle::Obstacle& Fence,
    TFunctionRef<double(double, double)> Ground)
{
    const double X = Cm * .5 * (Fence.min_x + Fence.max_x);
    const double Start = Cm * Fence.min_y, End = Cm * Fence.max_y;
    const int32 Bays = FMath::Max(1, FMath::CeilToInt((End - Start) / 295.0));
    FRandomStream Timber(GetTypeHash(Fence.min_y));
    const auto Log = [&](FVector A, FVector B, double Diameter, EBoardColor Color)
    {
        const FVector Axis = B - A;
        AddShape(Batches, EShape::Cylinder, Color, .5 * (A + B), {Diameter, Diameter, Axis.Size()},
            FRotationMatrix::MakeFromZ(Axis).Rotator());
    };
    FVector Previous = FVector::ZeroVector;
    for (int32 Post = 0; Post <= Bays; ++Post)
    {
        const double Y = FMath::Lerp(Start + 12.0, End - 12.0, double(Post) / Bays);
        const double PostX = X + Timber.FRandRange(-17.f, 17.f);
        const FVector Base(PostX, Y, Ground(PostX, Y));
        const double Height = Timber.FRandRange(135.f, 166.f);
        Log(Base - FVector(0., 0., 13.), Base + FVector(0., 0., Height),
            Timber.FRandRange(21.f, 30.f), EBoardColor::Timber);
        if (Post != 0)
            for (const double Rail : {52.0, 112.0})
            {
                const FVector Offset(13.0, 0.0, Rail);
                Log(Previous + Offset, Base + Offset, Timber.FRandRange(14.f, 20.f),
                    Post % 4 == 2 ? EBoardColor::Bridge : EBoardColor::Timber);
            }
        if (Post % 3 == 0)
        {
            const double BraceX = PostX - Timber.FRandRange(66.f, 92.f);
            Log({BraceX, Y, Ground(BraceX, Y) - 8.0}, Base + FVector(0., 0., 95.0),
                16.0, EBoardColor::Timber);
        }
        Previous = Base;
    }
}

TArray<FShapeBatch> MakeHistoricTerrain(battle::MarchTerrain Terrain, battle::MarchField Field,
    bool bSurveyLake, bool bSurveyRiver, FRegimentFieldScenery* Scenery)
{
    TArray<FShapeBatch> Batches;
    const double BoardHalfWidth = Cm * Field.HalfWidth();
    const double BoardHalfDepth = Cm * Field.HalfHeight();
    const double Width = 2.0 * BoardHalfWidth;
    const double Depth = 2.0 * BoardHalfDepth;
    const bool bCannae = Terrain == battle::MarchTerrain::Cannae;
    AddBox(Batches, EBoardColor::Earth, {0.0, 0.0, -260.0}, {Width, Depth, 360.0});
    if (!bCannae)
        AddBox(Batches, EBoardColor::Snow, {0.0, 0.0, -40.0}, {Width, Depth, 80.0});

    if (bCannae)
    {
        // The river borders the table beyond the playable formation bounds.
        const double BankY = -BoardHalfDepth - 118.0;
        const double RiverY = -BoardHalfDepth - 980.0;
        if (!bSurveyRiver)
        {
            AddBox(Batches, EBoardColor::Bank, {0.0, BankY, -30.0}, {Width, 236.0, 56.0});
            AddBox(Batches, EBoardColor::DeepWater, {0.0, RiverY, -69.0}, {Width, 1570.0, 65.0});
        }

        FRandomStream Shore(216);
        const float ShoreLimit = float(BoardHalfWidth - 50.0);
        const int32 ShoreCount = FMath::RoundToInt(54.0 * BoardHalfWidth / (Cm * battle::MarchHalfWidth));
        for (int32 Index = 0; Index < ShoreCount; ++Index)
        {
            const double X = Shore.FRandRange(-ShoreLimit, ShoreLimit);
            if (Scenery && Index % 7 == 0)
            {
                if (!bSurveyRiver)
                    Scenery->Place(TEXT("Riverbank"), {X, BankY, -38.}, 180., {1.1, .58, .65});
                Scenery->Place(TEXT("Sedge"), {X + 65., BankY - 42., -12.}, Index * 31.);
            }
            else if (Index % 3 == 0)
                AddShape(Batches, EShape::Cone, EBoardColor::Reed, {X, BankY, 14.0}, {57.0, 42.0, 38.0});
        }
        return Batches;
    }

    // The rock is a landmark outside the playable area.
    AddShape(Batches, EShape::Sphere, EBoardColor::Stone, {-BoardHalfWidth - 270.0, 270.0, 18.0}, {480.0, 420.0, 340.0});
    AddShape(Batches, EShape::Sphere, EBoardColor::Snow, {-BoardHalfWidth - 270.0, 270.0, 173.0}, {340.0, 292.0, 65.0});
    if (bSurveyLake)
        return Batches;

    // Older materials still need a visual shoreline. The model uses continuous, walkable ice.
    constexpr double Shoreline[] = {530.0, 295.0, 120.0, -20.0, -95.0, 60.0, 268.0, 465.0};
    const double Span = Width / UE_ARRAY_COUNT(Shoreline);
    for (int32 Section = 0; Section < UE_ARRAY_COUNT(Shoreline); ++Section)
    {
        const double X = -BoardHalfWidth + (Section + .5) * Span;
        const double BankY = Shoreline[Section];
        const double IceDepth = BoardHalfDepth - BankY;
        AddBox(Batches, EBoardColor::Ice, {X, BankY + IceDepth * .5, 0.0}, {Span, IceDepth, 2.0});
        AddBox(Batches, EBoardColor::IceBand, {X, BankY, 1.0}, {Span, 133.0, 2.0});
        AddBox(Batches, EBoardColor::ShelteredSnow, {X, BankY - 140.0, .5}, {Span, 145.0, 2.0});
    }
    FRandomStream Ice(1242);
    const float IceLimitX = float(BoardHalfWidth - 370.0);
    const float IceLimitY = float(BoardHalfDepth - 200.0);
    const double IceAreaScale = Width * Depth / (4.0 * Cm * Cm * battle::MarchHalfWidth * battle::MarchHalfHeight);
    const int32 IceStreakCount = FMath::Clamp(FMath::RoundToInt(38.0 * IceAreaScale), 38, 440);
    for (int32 Index = 0; Index < IceStreakCount; ++Index)
    {
        const double X = Ice.FRandRange(-IceLimitX, IceLimitX);
        const double Y = Ice.FRandRange(765.0f, IceLimitY);
        AddBox(Batches, EBoardColor::IceStreak, {X, Y, 1.2},
            {Ice.FRandRange(57.0f, 445.0f), 9.0, 1.0}, Ice.FRandRange(-35.0f, 35.0f));
    }
    return Batches;
}

void DressKalkaWoods(FRegimentFieldScenery& Scenery, battle::MarchField Field,
    std::span<const battle::Obstacle> Areas, FRegimentFieldScenery::FHeight Height)
{
    using Feature = battle::TerrainFeature;
    const FVector2D Half(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
    FRandomStream Random(5119);
    for (const FVector2D Center : {FVector2D(-.76, .77), FVector2D(.70, -.72), FVector2D(.77, .70)})
        for (int32 Index = 0; Index < 21; ++Index)
        {
            const double Angle = Random.FRandRange(0.f, 2.f * UE_PI);
            const double Radius = FMath::Sqrt(Random.FRand());
            const FVector2D Point = Half * (Center +
                FVector2D(.18 * FMath::Cos(Angle), .21 * FMath::Sin(Angle)) * Radius);
            if (std::ranges::any_of(Areas, [&](const battle::Obstacle& Area)
            {
                return Area.feature != Feature::Forest &&
                    Point.X >= Cm * Area.min_x - 290. && Point.X <= Cm * Area.max_x + 290. &&
                    Point.Y >= Cm * Area.min_y - 290. && Point.Y <= Cm * Area.max_y + 290.;
            }))
                continue;
            const FName Mesh = Radius < .87 ? TEXT("WoodEdgeDense") : TEXT("WoodEdgeSparse");
            const double Yaw = Random.FRandRange(-180.f, 180.f);
            const double Scale = Random.FRandRange(.76f, 1.23f);
            Scenery.PlaceDecoration(Mesh, FVector(Point, Height(Point) - 6.), Yaw, FVector(Scale));
        }
}

TArray<FShapeBatch> MakeDetailedTerrain(battle::MarchTerrain Terrain, battle::MarchField Field,
    FRegimentFieldScenery* Scenery, bool bSurveyRiver)
{
    using T = battle::TerrainFeature;
    TArray<FShapeBatch> Batches;
    const auto Hill = battle::MarchHill(Terrain, Field);
    const auto Areas = RegimentVisualTerrainAreas(Terrain, Field);
    const bool bBorodino = Terrain == battle::MarchTerrain::Borodino;
    const bool bAlesia = Terrain == battle::MarchTerrain::Alesia;
    const bool bPalaepaphos = Terrain == battle::MarchTerrain::Palaepaphos;
    const double Width = Cm * Field.width_m, Depth = Cm * Field.height_m;
    // The backing slab sits below the lowest possible depression in the detailed profiles.
    const double GroundBacking = bPalaepaphos ? -330.0 : -225.0;
    const double Basement = Hill && Hill->relief >= battle::TerrainRelief::HistoricalFirst
        ? GroundBacking - Cm * Hill->height_m : GroundBacking;
    AddBox(Batches, EBoardColor::Earth, {0.0, 0.0, Basement}, {Width, Depth, 300.0});
    if (battle::MarchHasFortress(Terrain))
    {
        if (Scenery)
        {
            Scenery->Fortress(battle::MarchFortressLayout(Field, Terrain));
            Scenery->FortressSettlement(Terrain, Field);
        }
        if (!bPalaepaphos)
            return Batches;
    }

    const auto Ground = [&](double X, double Y)
    {
        return Hill ? Cm * battle::HillHeight(*Hill, {float(X / Cm), float(Y / Cm), 0.f}) : 0.0;
    };
    if (Terrain == battle::MarchTerrain::Palaepaphos)
    {
        AddPalaepaphosArchitecture(Batches, BuildPalaepaphosRearHouses(Field,
            [&](const FVector2D& P) { return Ground(P.X, P.Y); }));
        if (Scenery)
            AddPalaepaphosDressing(*Scenery, Field, Areas, [&](const FVector2D& P)
            {
                return Ground(P.X, P.Y) + RegimentPalaepaphosReliefCm(Areas, P);
            }, false);
    }
    if (Scenery && Terrain == battle::MarchTerrain::Kalka)
        DressKalkaWoods(*Scenery, Field, Areas, [&](FVector2D P) { return Ground(P.X, P.Y); });

    const auto ScenicTracks = Scenery && bBorodino ? BuildRegimentBorodinoTracks(Field) : TArray<FRegimentScenicTrack>{};
    const auto IsScenicTrack = [&](FVector2D Point, double Margin)
    {
        return RegimentNearScenicTrack(Point, ScenicTracks, Margin);
    };
    FRandomStream Random(8609 + int32(Terrain));
    for (const auto& Area : Areas)
    {
        if (bPalaepaphos && (Area.feature == T::Barrier || Area.feature == T::StoneWall ||
            Area.feature == T::RedoubtRamp || Area.feature == T::RedoubtBank))
            continue; // The fortress and fitted earthworks supply these features.
        if (bSurveyRiver && Area.feature == T::Ford)
        {
            if (Scenery && (Terrain == battle::MarchTerrain::Lesnaya || Terrain == battle::MarchTerrain::Granicus))
            {
                // A gravel wash highlights each shallow crossing without laying a deck across the river.
                const double Mid = Cm * .5 * (Area.min_y + Area.max_y);
                const double Frontage = Cm * (Area.max_y - Area.min_y);
                for (int32 Stone = 0; Stone < 13; ++Stone)
                {
                    const double X = Cm * FMath::Lerp(Area.min_x, Area.max_x, (Stone + .5) / 13.);
                    const double Y = Mid + FMath::Min(Frontage * .15, 265.) * Random.FRandRange(-1.f, 1.f);
                    const double Yaw = Random.FRandRange(-180.f, 180.f);
                    const double Scale = Random.FRandRange(.68f, 1.15f);
                    Scenery->PlaceDecoration(TEXT("RiverPebbles"), {X, Y, Ground(X, Y) - 2.}, Yaw,
                        {Scale, Scale, .34 * Scale});
                }
            }
            continue;
        }
        const double X = Cm * .5 * (Area.min_x + Area.max_x);
        const double Y = Cm * .5 * (Area.min_y + Area.max_y);
        const double SizeX = Cm * (Area.max_x - Area.min_x);
        const double SizeY = Cm * (Area.max_y - Area.min_y);
        const double Z = Ground(X, Y);
        if (Scenery && Scenery->TerrainArea(Terrain, Area, Areas, [&](const FVector2D& P) { return Ground(P.X, P.Y); },
            IsScenicTrack))
            continue;
        switch (Area.feature)
        {
        case T::Bridge:
            if (Scenery && Terrain == battle::MarchTerrain::Bouvines)
                FRegimentBridgeDeck(Area, Hill ? &*Hill : nullptr).Place(*Scenery);
            break;
        case T::Forest:
        {
            const double AreaPerTree = bBorodino ? 1370000.0 : 515000.0;
            const bool bBatteryCopse = bBorodino && X > 0.0 && X < Width * .09 && FMath::Abs(Y) < Depth * .12;
            using Map = battle::MarchTerrain;
            const bool bSengokuWood = Terrain == Map::Sekigahara || Terrain == Map::Nagashino ||
                Terrain == Map::Kawanakajima || Terrain == Map::Mikatagahara || Terrain == Map::Okehazama;
            const int32 Count = bBatteryCopse ? 3
                : FMath::Clamp(FMath::RoundToInt(SizeX * SizeY / AreaPerTree), 3, bBorodino ? 34 : bSengokuWood ? 112 : 80);
            const FVector2D ClearingTrees[] = {{-.32, -.23}, {.25, -.19}, {.02, .30}};
            for (int32 Index = 0; Index < Count; ++Index)
            {
                const FVector2D Sample = bBatteryCopse ? ClearingTrees[Index]
                    : FVector2D(Random.FRandRange(-.46f, .46f), Random.FRandRange(-.46f, .46f));
                // Round the visible grove at the corners of its tactical footprint.
                const FVector2D Offset(Sample.X * FMath::Sqrt(1.0 - 1.8 * Sample.Y * Sample.Y),
                    Sample.Y * FMath::Sqrt(1.0 - 1.8 * Sample.X * Sample.X));
                const double Tx = X + SizeX * Offset.X;
                const double Ty = Y + SizeY * Offset.Y;
                const double Tz = Ground(Tx, Ty);
                const bool bConifer = bSengokuWood ? Index % 5 != 3 : bBorodino && Index % 5 == 4;
                const bool bOnEdge = !bBatteryCopse && Sample.SizeSquared() > .132;
                const double Height = Random.FRandRange(bBatteryCopse ? 490.f : bOnEdge ? 230.f : 390.f,
                    bBorodino ? 650.f : bOnEdge ? 515.f : 790.f);
                if (Scenery && !bSengokuWood && !bBatteryCopse && Terrain != Map::Narva && Terrain != Map::Fraustadt)
                {
                    if (Index % 3 == 0)
                    {
                        const bool AtEdge = FMath::Max(FMath::Abs(Sample.X), FMath::Abs(Sample.Y)) > .31;
                        const FName Mesh = AtEdge ? (Index % 2 ? TEXT("WoodEdgeOpening") : TEXT("WoodEdgeSparse"))
                                                  : TEXT("WoodEdgeDense");
                        const bool Occupied = std::ranges::any_of(Areas, [&](const battle::Obstacle& Other) {
                            return (Other.feature == T::Barrier || Other.feature == T::Road ||
                                    Other.feature == T::River) &&
                                   Tx >= Cm * Other.min_x - 320. && Tx <= Cm * Other.max_x + 320. &&
                                   Ty >= Cm * Other.min_y - 320. && Ty <= Cm * Other.max_y + 320.;
                        });
                        if (!Occupied)
                            Scenery->Place(Mesh, {Tx, Ty, Tz - 7.}, Random.FRandRange(-180.f, 180.f),
                                           FVector(Height / 530.));
                    }
                    continue;
                }
                if (Scenery)
                    Scenery->AddCover({Tx, Ty, Tz}, Height * .035);
                AddTree(Batches, Random, {Tx, Ty, Tz}, Height,
                    bConifer, bConifer && (bBorodino || Index % 3 == 0), true);
            }
            break;
        }
        case T::Marsh:
        {
            if (Terrain != battle::MarchTerrain::Thermopylae)
                break;
            const int32 Tufts = FMath::Clamp(FMath::RoundToInt(SizeX / 520.0), 3, 32);
            for (int32 Index = 0; Index < Tufts; ++Index)
            {
                const double Tx = X + SizeX * Random.FRandRange(-.48f, .48f);
                const double Ty = Y + SizeY * Random.FRandRange(-.38f, .38f);
                const double Height = Random.FRandRange(36.f, 92.f);
                AddShape(Batches, EShape::Cone, EBoardColor::Reed,
                    {Tx, Ty, Ground(Tx, Ty) + .32 * Height}, {34.0, 25.0, Height},
                    FRotator(Random.FRandRange(-18.f, 18.f), Random.FRandRange(0.f, 360.f), 0.f));
            }
            break;
        }
        case T::RedoubtBank:
        {
            if (!bAlesia)
                break;
            for (double Along = -SizeY * .5 + 195.0; Along < SizeY * .5 - 195.0; Along += 46.0)
            {
                const double PostX = X + Random.FRandRange(-24.f, 24.f);
                const double PostY = Y + Along + Random.FRandRange(-5.f, 5.f);
                const double Root = Ground(PostX, PostY) + RegimentEarthworkHeightCm(Area, PostX, PostY);
                const double PostHeight = Random.FRandRange(122.f, 164.f);
                const double Diameter = Random.FRandRange(40.f, 51.f);
                const EBoardColor Tone = Random.RandRange(0, 4) == 0 ? EBoardColor::Bridge : EBoardColor::Timber;
                const FRotator Lean(Random.FRandRange(-4.f, 4.f), 0, Random.FRandRange(-3.f, 3.f));
                AddShape(Batches, EShape::Cylinder, Tone, {PostX, PostY, Root + .5 * PostHeight - 12.0},
                    {Diameter, Diameter, PostHeight + 24.0}, Lean);
                AddShape(Batches, EShape::Cone, Tone, {PostX, PostY, Root + PostHeight + 10.0},
                    {Diameter, Diameter, 45.0}, Lean);
            }
            // The paired lookout decks sit on the banks beside the central opening.
            const bool bNorth = Area.min_y > 0.f && Area.min_y < .23f * Field.HalfHeight();
            const bool bSouth = Area.max_y < 0.f && Area.max_y > -.23f * Field.HalfHeight();
            if (bNorth || bSouth)
            {
                const double GateY = bNorth ? Cm * Area.min_y + 260.0 : Cm * Area.max_y - 260.0;
                const double Footing = Ground(X, GateY) + RegimentEarthworkHeightCm(Area, X, GateY);
                const double Deck = Footing + 357.0;
                for (const double DX : {-132., 132.})
                    for (const double DY : {-153., 153.})
                    {
                        const double Base = Ground(X + DX, GateY + DY) +
                            RegimentEarthworkHeightCm(Area, X + DX, GateY + DY) - 30.0;
                        AddBox(Batches, EBoardColor::Timber, {X + DX, GateY + DY, .5 * (Base + Deck)},
                            {28., 28., Deck - Base});
                    }
                AddBox(Batches, EBoardColor::Plank, {X, GateY, Deck}, {344., 390., 36.});
                for (const double Side : {-1., 1.})
                {
                    AddBox(Batches, EBoardColor::Bridge, {X + Side * 157., GateY, Deck + 48.}, {21., 374., 91.});
                    AddBox(Batches, EBoardColor::Bridge, {X, GateY + Side * 177., Deck + 48.}, {319., 21., 91.});
                    AddShape(Batches, EShape::Box, EBoardColor::Timber,
                        {X, GateY + Side * 100., Deck + 226.}, {387., 218., 24.}, FRotator(0., 0., Side * 24.));
                    AddBox(Batches, EBoardColor::Timber, {X + Side * 132., GateY + Side * 153., Deck + 105.},
                        {21., 21., 224.});
                }
            }
            break;
        }
        case T::Barrier:
        {
            const double Height = FMath::Clamp(FMath::Min(SizeX, SizeY) * .4, 310.0, 510.0);
            double Low = Z, High = Z;
            for (double EdgeX : {-.5, 0.0, .5})
                for (double EdgeY : {-.5, 0.0, .5})
                {
                    const double Floor = Ground(X + (SizeX + 26.0) * EdgeX, Y + (SizeY + 26.0) * EdgeY);
                    Low = FMath::Min(Low, Floor);
                    High = FMath::Max(High, Floor);
                }
            const double Base = High + 24.0;
            const double Foundation = Base - Low + 35.0;
            AddBox(Batches, EBoardColor::WallMortar, {X, Y, Base - .5 * Foundation},
                {SizeX + 26.0, SizeY + 26.0, Foundation});
            AddBox(Batches, EBoardColor::WallPale, {X, Y, Base + .5 * Height}, {SizeX, SizeY, Height});
            const double RoofPanel = SizeY * .53;
            for (const double Side : {-1.0, 1.0})
            {
                AddShape(Batches, EShape::Box, EBoardColor::Orange,
                    {X, Y + Side * RoofPanel * .45, Base + Height + RoofPanel * .15},
                    {SizeX + 80.0, RoofPanel + 32.0, 25.0}, FRotator(0.0, 0.0, Side * 17.0));
                const double Face = Y + Side * (SizeY * .5 + 3.0);
                AddBox(Batches, EBoardColor::WallStone, {X, Face, Base + 43.0}, {SizeX, 16.0, 105.0});
                AddBox(Batches, EBoardColor::Timber, {X, Face, Base + Height * .24}, {119.0, 19.0, Height * .49});
                const int32 Windows = FMath::Clamp(FMath::RoundToInt(SizeX / 410.0), 2, 8);
                for (int32 Index = 0; Index < Windows; ++Index)
                {
                    const double SillX = X + ((Index + .5) / Windows - .5) * SizeX * .84;
                    if (FMath::Abs(SillX - X) < 95.0)
                        continue;
                    AddBox(Batches, EBoardColor::Earth, {SillX, Face, Base + Height * .60}, {79.0, 11.0, 91.0});
                    AddBox(Batches, EBoardColor::WallCap, {SillX, Face + Side * 8.0, Base + Height * .60 - 50.0}, {95.0, 19.0, 13.0});
                }
            }
            AddBox(Batches, EBoardColor::WallStone, {X + SizeX * .27, Y, Base + Height + RoofPanel * .22},
                {105.0, 97.0, 182.0});
            break;
        }
        case T::StoneWall:
        {
            if (Terrain == battle::MarchTerrain::Thermopylae)
                break; // These obstruction footprints are rendered by the rocky shoulders.
            const bool bRedoubt = Terrain == battle::MarchTerrain::Poltava ||
                Terrain == battle::MarchTerrain::Narva || Terrain == battle::MarchTerrain::Borodino;
            const double Height = bRedoubt ? 145.0 : 245.0;
            const bool bAlongX = SizeX > SizeY;
            const double Length = FMath::Max(SizeX, SizeY);
            const int32 Count = FMath::Clamp(FMath::CeilToInt(Length / 390.0), 1, 180);
            const double Span = Length / Count;
            const double WallWidth = FMath::Min(SizeX, SizeY);
            for (int32 Part = 0; Part < Count; ++Part)
            {
                const double Along = -Length * .5 + (Part + .5) * Span;
                const double WallX = X + (bAlongX ? Along : 0.0), WallY = Y + (bAlongX ? 0.0 : Along);
                const double DX = (bAlongX ? Span : WallWidth) * .5;
                const double DY = (bAlongX ? WallWidth : Span) * .5;
                double Lowest = Ground(WallX, WallY);
                for (const double SideX : {-1.0, 1.0})
                    for (const double SideY : {-1.0, 1.0})
                        Lowest = FMath::Min(Lowest, Ground(WallX + DX * SideX, WallY + DY * SideY));
                const double Top = Ground(WallX, WallY) + Height;
                const double Bottom = Lowest - 32.0;
                const double CapWidth = WallWidth * (bRedoubt ? .72 : 1.05);
                AddBox(Batches, bRedoubt ? EBoardColor::Bank : EBoardColor::WallStone,
                    {WallX, WallY, .5 * (Top + Bottom)}, {2.0 * DX + 2.0, 2.0 * DY + 2.0, Top - Bottom});
                AddBox(Batches, bRedoubt ? EBoardColor::Earth : EBoardColor::WallCap,
                    {WallX, WallY, Top}, {bAlongX ? Span : CapWidth, bAlongX ? CapWidth : Span, 42.0});
            }
            break;
        }
        case T::Hedge:
        {
            if (Terrain == battle::MarchTerrain::Nagashino)
            {
                AddNagashinoPalisade(Batches, Area, Ground);
                break;
            }
            const bool bAlongX = SizeX > SizeY;
            const double Length = FMath::Max(SizeX, SizeY);
            for (double Along = -Length * .5 + 95.0; Along < Length * .5; Along += Random.FRandRange(128.f, 192.f))
            {
                const double Drift = Random.FRandRange(-37.f, 37.f);
                const double BushX = X + (bAlongX ? Along : Drift), BushY = Y + (bAlongX ? Drift : Along);
                const double Height = Random.FRandRange(92.f, 162.f);
                AddShape(Batches, EShape::Canopy, Random.RandRange(0, 2) == 0 ? EBoardColor::PineLight : EBoardColor::Pine,
                    {BushX, BushY, Ground(BushX, BushY) + Height * .39},
                    {Random.FRandRange(245.f, 354.f), Random.FRandRange(201.f, 314.f), Height},
                    FRotator(0, Random.FRandRange(0.f, 360.f), 0));
            }
            break;
        }
        default:
            break;
        }
    }
    return Batches;
}

UE::Geometry::FDynamicMesh3 MakeThermopylaeOutcrops(const battle::TerrainHill& Hill,
    std::span<const battle::Obstacle> Areas)
{
    using namespace UE::Geometry;
    FDynamicMesh3 Mesh;
    Mesh.EnableAttributes();
    Mesh.Attributes()->EnableMaterialID();
    auto* Normals = Mesh.Attributes()->PrimaryNormals();
    auto* UVs = Mesh.Attributes()->PrimaryUV();
    auto* Materials = Mesh.Attributes()->GetMaterialID();
    FRandomStream Noise(35819);
    const auto Ground = [&Hill](double X, double Y)
    {
        return Cm * battle::HillHeight(Hill, {float(X / Cm), float(Y / Cm), 0.f});
    };
    const auto AddFace = [&](int32 A, int32 B, int32 C, int32 Material)
    {
        const int32 Id = Mesh.AppendTriangle(A, C, B);
        if (Id < 0)
            return;
        const FVector P = Mesh.GetVertex(A);
        const FVector3f Normal(FVector::CrossProduct(Mesh.GetVertex(B) - P, Mesh.GetVertex(C) - P).GetSafeNormal());
        Normals->SetTriangle(Id, FIndex3i(
            Normals->AppendElement(Normal), Normals->AppendElement(Normal), Normals->AppendElement(Normal)));
        UVs->SetTriangle(Id, FIndex3i(A, C, B));
        Materials->SetValue(Id, Material);
    };
    for (const auto& Area : Areas)
    {
        // The coast has a short wave-cut shelf, while the inland bank widens as
        // it climbs toward the scree. Both bury their outer edges in the ground.
        const bool bShoulder = Area.feature == battle::TerrainFeature::StoneWall;
        if (!bShoulder && Area.feature != battle::TerrainFeature::Forest)
            continue;
        const FVector2D Min(Cm * Area.min_x, Cm * Area.min_y);
        const FVector2D Max(Cm * Area.max_x, Cm * Area.max_y);
        const FVector2D Size = Max - Min;
        const bool bInland = Area.min_y > 0.f;
        const double LowY = Min.Y - (bShoulder && !bInland ? 150.0 : 0.0);
        const double HighY = Max.Y + (bShoulder && bInland ? 2500.0 : 0.0);
        const auto CrossSection = [&](double Y)
        {
            double Along = FMath::Clamp((Y - LowY) / (HighY - LowY), 0.0, 1.0);
            if (!bInland)
                Along = 1.0 - Along;
            const double Fade = FMath::SmoothStep(0.0, .19, Along) *
                (1.0 - FMath::SmoothStep(bInland ? .76 : .88, 1.0, Along));
            const double Center = .5 * (Min.X + Max.X) + Size.X *
                (.42 * FMath::Sin(9.0 * Along + .35) + (bInland ? 1.65 : -.48) * Along * Along);
            const double Width = Size.X * ((bInland ? .93 : 1.14) + (bInland ? 1.06 : .55) * Along +
                .32 * FMath::Sin(15.0 * Along)) * (.44 + .56 * Fade);
            const double Height = Fade * (bInland ? 365.0 : 230.0) *
                (.76 + .31 * FMath::Sin(11.0 * Along + .45) + .31 * Along);
            return FVector(Center, Width, Height);
        };
        const auto BankHeight = [&](double X, double Y)
        {
            const FVector Section = CrossSection(Y);
            const double Across = (X - Section.X) / Section.Y;
            const double Edge = FMath::Abs(Across) * (Across < 0. ? 1.22 : 1.0);
            const double Fracture = .86 + .15 * FMath::Sin(X / 205. + Y / 390.) +
                .10 * FMath::Sin(Y / 135. - X / 240.);
            return Ground(X, Y) - 25.0 +
                Section.Z * Fracture * (1.0 - FMath::SmoothStep(.08, .96, Edge));
        };
        const auto AddVertex = [&](double X, double Y, double Z)
        {
            Mesh.AppendVertex({X, Y, Z});
            UVs->AppendElement(FVector2f(float(X / 1000.0), float((Y + Z) / 1000.0)));
        };
        if (bShoulder)
        {
            constexpr int32 CrossSteps = 9;
            const int32 Steps = bInland ? 24 : 15;
            const int32 First = Mesh.VertexCount();
            for (int32 Step = 0; Step <= Steps; ++Step)
            {
                const double Y = FMath::Lerp(LowY, HighY, double(Step) / Steps);
                const FVector Section = CrossSection(Y);
                for (int32 Cross = 0; Cross < CrossSteps; ++Cross)
                {
                    double Across = FMath::Lerp(-1.0, 1.0, double(Cross) / (CrossSteps - 1));
                    if (Cross != 0 && Cross != CrossSteps - 1)
                        Across += Noise.FRandRange(-.08f, .08f);
                    const double X = Section.X + Across * Section.Y;
                    AddVertex(X, Y, BankHeight(X, Y));
                    if (Step == 0 || Cross == 0)
                        continue;
                    const int32 D = First + Step * CrossSteps + Cross;
                    const int32 Material = FMath::Abs(Across - .07) < .57 && Step % 5 != 2 ? 1 : 0;
                    AddFace(D - CrossSteps - 1, D - CrossSteps, D, Material);
                    AddFace(D - CrossSteps - 1, D, D - 1, Material);
                }
            }
        }
        const int32 Rows = bShoulder ? (bInland ? 7 : 5) : 3;
        const int32 Columns = bShoulder ? 2 : FMath::Clamp(FMath::FloorToInt(Size.X / 1600.0), 4, 10);
        for (int32 Row = 0; Row < Rows; ++Row)
            for (int32 Column = 0; Column < Columns; ++Column)
            {
                if (bShoulder && (Row + 2 * Column) % 4 == 3)
                    continue;
                const double SpanX = Size.X / Columns, SpanY = (HighY - LowY) / Rows;
                const double Y = LowY + (Row + .52 + Noise.FRandRange(-.24f, .24f)) * SpanY;
                const FVector Section = CrossSection(Y);
                const double X = bShoulder
                    ? Section.X + Section.Y * ((Column == 0 ? -.38 : .47) + Noise.FRandRange(-.24f, .24f))
                    : Min.X + (Column + .5 + Noise.FRandRange(-.14f, .14f)) * SpanX;
                const double Rx = bShoulder ? Section.Y * Noise.FRandRange(.19f, .42f) : SpanX * Noise.FRandRange(.25f, .46f);
                const double Ry = SpanY * Noise.FRandRange(bShoulder ? .10f : .20f, bShoulder ? .35f : .42f);
                const double Height = FMath::Min(Rx, Ry) * (bShoulder ? Noise.FRandRange(.40f, 1.25f)
                    : Noise.FRandRange(.96f, 2.25f));
                const double Bend = Noise.FRandRange(-.16f, .16f);
                const double Azimuth = Noise.FRandRange(0.f, 2.f * UE_PI);
                constexpr int32 Sides = 7;
                constexpr double Heights[] = {-.12, .47, .85};
                constexpr double Radii[] = {1.0, .95, .62};
                const int32 First = Mesh.VertexCount();
                for (int32 Ring = 0; Ring < UE_ARRAY_COUNT(Heights); ++Ring)
                    for (int32 Side = 0; Side < Sides; ++Side)
                    {
                        const double Angle = Azimuth + Side * (2.0 * UE_DOUBLE_PI / Sides);
                        const double Radius = Radii[Ring] * Noise.FRandRange(.83f, 1.f);
                        const double RockX = X + Rx * (Radius * FMath::Cos(Angle) + Bend * Ring);
                        const double Px = bShoulder ? RockX : FMath::Clamp(RockX, Min.X + 5.0, Max.X - 5.0);
                        const double Py = FMath::Clamp(Y + Ry * (Radius * FMath::Sin(Angle) + .08 * Ring),
                            LowY + 5.0, HighY - 5.0);
                        const double Base = bShoulder ? BankHeight(Px, Py) - .19 * Height : Ground(Px, Py);
                        const double Z = Base + Height * (Heights[Ring] + Noise.FRandRange(-.08f, .08f));
                        AddVertex(Px, Py, Z);
                    }
                for (int32 Ring = 0; Ring < 2; ++Ring)
                    for (int32 Side = 0; Side < Sides; ++Side)
                    {
                        const int32 Bottom = First + Ring * Sides;
                        const int32 Next = (Side + 1) % Sides;
                        const int32 Stone = Noise.RandRange(0, 4) == 0 ? 2 : Ring;
                        AddFace(Bottom + Side, Bottom + Next, Bottom + Sides + Next, Stone);
                        AddFace(Bottom + Side, Bottom + Sides + Next, Bottom + Sides + Side, Stone);
                    }
                for (int32 Side = 1; Side + 1 < Sides; ++Side)
                    AddFace(First + 2 * Sides, First + 2 * Sides + Side, First + 2 * Sides + Side + 1, 1);
            }
    }
    return Mesh;
}

struct FBoardSurfaceMaterials
{
    UMaterialInterface* Ground = nullptr;
    UMaterialInterface* DistantGround = nullptr;
    UMaterialInterface* Soil = nullptr;
    UMaterialInterface* River = nullptr;
    UMaterialInterface* Ice = nullptr;
    UMaterialInterface* SaltCrust = nullptr;
    UMaterialInterface* BridgeAshlar = nullptr;
    UMaterialInterface* BridgeLimestone = nullptr;
    bool bExterior = false;
    bool bSurveyLake = false;
    bool bSurveyCoast = false;
    bool bSurveyRiver = false;
};

bool UsesCoastalSurvey(EBoardColor Color)
{
    using B = EBoardColor;
    return Color == B::DeepWater || Color == B::Bank || Color == B::Ditch ||
        Color == B::Scree || Color == B::Limestone || Color == B::RockSeam;
}

UMaterialInterface* PaintedShapeMaterial(EBoardColor Color, const FBoardSurfaceMaterials& Paint)
{
    using B = EBoardColor;
    switch (Color)
    {
    case B::Meadow: case B::Lawn: case B::DryGrass: case B::Plain:
    case B::Snow: case B::ShelteredSnow:
        return Paint.Ground;
    case B::DistantGrass: case B::DistantField:
        return Paint.DistantGround ? Paint.DistantGround : Paint.Ground;
    case B::Ice:
        return Paint.Ice;
    case B::WallStone:
        return Paint.BridgeAshlar;
    case B::WallCap: case B::WallPale:
        return Paint.BridgeLimestone;
    default:
        return nullptr;
    }
}

constexpr int32 SurveyRiverRegionLimit = 8;

struct FBorodinoRiverStation
{
    double X;
    FVector2D Banks;
};

using FBorodinoRiver = TArray<FBorodinoRiverStation, TInlineAllocator<6>>;

FBorodinoRiver BorodinoExteriorRiver(FVector2D HalfExtent, std::span<const battle::Obstacle> Areas)
{
    FBorodinoRiver Stations;
    for (const auto& Area : Areas)
    {
        if (Area.feature != battle::TerrainFeature::River || Cm * Area.min_x > -HalfExtent.X + .1)
            continue;
        const double Center = .5 * Cm * (Area.min_y + Area.max_y);
        const double Width = .5 * Cm * (Area.max_y - Area.min_y);
        const double Distances[] = {0., 10500., 29500., 62000., 126000., LandscapeReach};
        const double Offsets[] = {0., -3300., -10200., -6900., -26800., -49400.};
        const double Widths[] = {1., .86, .73, .84, .68, .69};
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Distances); ++Index)
        {
            const double Mid = Center + Offsets[Index];
            const double HalfWidth = Width * Widths[Index];
            Stations.Add({-HalfExtent.X - Distances[Index], FVector2D(Mid - HalfWidth, Mid + HalfWidth)});
        }
        break;
    }
    return Stations;
}

FVector2D BorodinoRiverBanks(const FBorodinoRiver& Stations, int32 Section, double X)
{
    const auto& East = Stations[Section - 1];
    const auto& West = Stations[Section];
    return FMath::Lerp(West.Banks, East.Banks, FMath::SmoothStep(West.X, East.X, X));
}

double BorodinoRiverBankDistance(const FBorodinoRiver& Stations, FVector2D Point)
{
    for (int32 Section = 1; Section < Stations.Num(); ++Section)
        if (Point.X >= Stations[Section].X && Point.X <= Stations[Section - 1].X)
        {
            const auto Banks = BorodinoRiverBanks(Stations, Section, Point.X);
            return FMath::Max(Banks.X - Point.Y, Point.Y - Banks.Y);
        }
    return TNumericLimits<double>::Max();
}

bool ConfigureSurveyRiver(UMaterialInstanceDynamic& Ground, battle::MarchTerrain Terrain,
    battle::MarchField Field, std::span<const battle::Obstacle> Areas, bool bStockSurvey)
{
    const bool bJoinCastillon = Terrain == battle::MarchTerrain::Castillon && bStockSurvey;
    using F = battle::TerrainFeature;
    using T = battle::MarchTerrain;
    const FName Width(TEXT("StreamHalfWidthCm"));
    float DefaultWidth = 0.f;
    if (Terrain == T::Thermopylae || !Ground.GetScalarParameterValue(FMaterialParameterInfo(Width), DefaultWidth))
        return false;

    if (battle::MarchHasWaterCrossings(Terrain))
    {
        const auto Crossings = battle::MarchCrossingsFor(Terrain);
        FLinearColor Centers(0, 0, 0, 0), HalfWidths(0, 0, 0, 0);
        FLinearColor RoadCenters(0, 0, 0, 0);
        int32 Index = 0;
        int32 RoadIndex = 0;
        for (const auto& Crossing : Crossings)
        {
            if ((Terrain == T::River || Terrain == T::Granicus || Terrain == T::Lesnaya) && RoadIndex < 3 &&
                FMath::Abs(Crossing.y) < Field.HalfHeight() + Crossing.half_width)
                RoadCenters.Component(RoadIndex++) = float(Cm * Crossing.y);
            if (!Crossing.ford)
                continue;
            if (Index == 3)
                return false;
            Centers.Component(Index) = float(Cm * Crossing.y);
            HalfWidths.Component(Index++) = float(Cm * Crossing.half_width);
        }
        Ground.SetScalarParameterValue(Width, FMath::Min(RiverHalfWidth, Cm * Field.HalfWidth()));
        Ground.SetVectorParameterValue(TEXT("StreamFordCentersCm"), Centers);
        Ground.SetVectorParameterValue(TEXT("StreamFordHalfWidthsCm"), HalfWidths);
        RoadCenters.A = float(RoadIndex);
        Ground.SetVectorParameterValue(TEXT("StreamRoadCentersCm"), RoadCenters);
        return true;
    }

    TArray<FLinearColor, TInlineAllocator<SurveyRiverRegionLimit>> Regions;
    uint32 AlongXMask = 0, FordMask = 0;
    int32 BasinStart = INDEX_NONE;
    FBox2D Extent(ForceInit);
    const double HalfX = Cm * Field.HalfWidth(), HalfY = Cm * Field.HalfHeight();
    const double BeyondField = Terrain == T::Narva ? LandscapeReach : 29000.0;
    const auto AddRegion = [&](FVector2D Low, FVector2D High, bool bFord, bool bExtendAcrossField = true,
        bool bNarvaEastReach = false)
    {
        const uint32 Bit = 1u << Regions.Num();
        const bool bAusterlitzBasin = Terrain == T::Austerlitz && Low.X > 0.;
        if (Terrain == T::Narva ? bNarvaEastReach : bAusterlitzBasin || High.X - Low.X >= High.Y - Low.Y)
            AlongXMask |= Bit;
        if (bFord)
            FordMask |= Bit;
        if (Terrain != T::Borodino && Low.X <= -HalfX + .1) Low.X -= BeyondField;
        if (High.X >= HalfX - .1 && (Terrain != T::Narva || bNarvaEastReach))
            High.X += BeyondField;
        if (bExtendAcrossField && Low.Y <= -HalfY + .1 && !bFord && !bJoinCastillon)
            Low.Y -= BeyondField;
        if (bExtendAcrossField && High.Y >= HalfY - .1)
        {
            if (Terrain == T::Austerlitz && bFord)
                High.Y += 900.;
            else if (!bFord)
                High.Y += BeyondField;
        }
        Extent += Low;
        Extent += High;
        Regions.Emplace(float(Low.X), float(Low.Y), float(High.X), float(High.Y));
    };
    if (Terrain == T::Cannae)
    {
        // The playable ground ends at the banks of the Aufidus.
        AddRegion({-HalfX, -HalfY - 1765.0}, {HalfX, -HalfY - 235.0}, false, false);
    }
    else
    {
        const battle::Obstacle* EastMouth = nullptr;
        const battle::Obstacle* Basin = nullptr;
        for (size_t Index = 0; Index < Areas.size(); ++Index)
        {
            const auto& Area = Areas[Index];
            const bool bBridge = Terrain == T::Bouvines && Area.feature == F::Bridge;
            if (Area.feature != F::River && Area.feature != F::Ford && !bBridge)
                continue;
            if (Terrain == T::Austerlitz && Area.min_x > 0. && Area.feature == F::River)
            {
                Basin = &Area;
                continue;
            }
            if (Regions.Num() == SurveyRiverRegionLimit)
                return false;

            // Both reaches are unbroken water. Sharing a single material slot keeps
            // room for the two curved sections of the basin without removing any ford.
            if (Terrain == T::Austerlitz && Area.feature == F::River && Index + 1 < Areas.size() &&
                Cm * Area.min_y <= -HalfY + .1 && Areas[Index + 1].feature == F::River &&
                FMath::IsNearlyEqual(Area.max_y, Areas[Index + 1].min_y))
            {
                const auto& Next = Areas[++Index];
                AddRegion({Cm * FMath::Min(Area.min_x, Next.min_x), Cm * Area.min_y},
                    {Cm * FMath::Max(Area.max_x, Next.max_x), Cm * Next.max_y}, false);
                continue;
            }
            AddRegion({Cm * Area.min_x, Cm * Area.min_y}, {Cm * Area.max_x, Cm * Area.max_y},
                Area.feature == F::Ford);
            if (Terrain == T::Narva && Area.feature == F::River && Cm * Area.max_x >= HalfX - .1)
                EastMouth = &Area;
        }
        if (Basin)
        {
            if (Regions.Num() + 2 > SurveyRiverRegionLimit)
                return false;
            const auto AddAusterlitzBasin = [&]()
            {
                BasinStart = Regions.Num();
                const double Low = Cm * Basin->min_x, High = Cm * Basin->max_x;
                const double Middle = FMath::Lerp(Low, High, .53);
                const double South = Cm * Basin->min_y, North = Cm * Basin->max_y;
                AddRegion({Low, South}, {Middle, North + 1600.}, false, false);
                AddRegion({Middle, South + 330.}, {High, North + 1130.}, false, false);
            };
            AddAusterlitzBasin();
        }
        // Narva's seven transverse slices form one longitudinal reach. Let the
        // short finishing reach turn east while overlapping the last slice.
        if (EastMouth)
        {
            if (Regions.Num() == SurveyRiverRegionLimit)
                return false;
            const double JoinX = Cm * FMath::Lerp(EastMouth->min_x, EastMouth->max_x, .38f);
            AddRegion({JoinX, Cm * EastMouth->min_y}, {HalfX, Cm * EastMouth->max_y}, false, false, true);
        }
    }
    if (Regions.IsEmpty())
        return false;

    const int32 PlayableCount = Regions.Num();
    const FBorodinoRiver Exterior = Terrain == T::Borodino ? BorodinoExteriorRiver({HalfX, HalfY}, Areas) : FBorodinoRiver{};
    if (PlayableCount + FMath::Max(0, Exterior.Num() - 1) > SurveyRiverRegionLimit)
        return false;
    for (int32 Section = 1; Section < Exterior.Num(); ++Section)
    {
        const auto& East = Exterior[Section - 1];
        const auto& West = Exterior[Section];
        AlongXMask |= 1u << Regions.Num();
        AddRegion({West.X, FMath::Min(West.Banks.X, East.Banks.X)},
            {East.X, FMath::Max(West.Banks.Y, East.Banks.Y)}, false, false);
    }

    for (int32 Index = 0; Index < Regions.Num(); ++Index)
    {
        FLinearColor Water = Regions[Index];
        const FName RegionParameter(*FString::Printf(TEXT("StreamRegion%d"), Index));
        const FName BanksParameter(*FString::Printf(TEXT("StreamBanks%d"), Index));
        if (Index >= PlayableCount)
        {
            Ground.SetVectorParameterValue(RegionParameter, Water);
            const auto& East = Exterior[Index - PlayableCount];
            const auto& West = Exterior[Index - PlayableCount + 1];
            Ground.SetVectorParameterValue(BanksParameter, FLinearColor(West.Banks.X, West.Banks.Y, East.Banks.X, East.Banks.Y));
            continue;
        }
        const uint32 Bit = 1u << Index;
        const bool bAlongX = (AlongXMask & Bit) != 0;
        const bool bFord = (FordMask & Bit) != 0;
        const FVector2D Banks(bAlongX ? Water.G : Water.R, bAlongX ? Water.A : Water.B);
        const auto AtJoin = [&](bool bDownstream)
        {
            const float End = bDownstream ? (bAlongX ? Water.B : Water.A) : (bAlongX ? Water.R : Water.G);
            // The Castillon channel has two surveyed reaches offset at their shared end.
            double LargestOverlap = bJoinCastillon && !bAlongX ? -.011 * HalfX : 0.;
            FVector2D Joined = Banks;
            for (int32 Next = 0; Next < PlayableCount; ++Next)
            {
                if (Next == Index || ((AlongXMask >> Next) & 1u) != uint32(bAlongX))
                    continue;
                const auto& Neighbour = Regions[Next];
                const float Start = bDownstream ? (bAlongX ? Neighbour.R : Neighbour.G)
                    : (bAlongX ? Neighbour.B : Neighbour.A);
                if (!FMath::IsNearlyEqual(End, Start, 55.f))
                    continue;
                const FVector2D Other(bAlongX ? Neighbour.G : Neighbour.R, bAlongX ? Neighbour.A : Neighbour.B);
                const double Overlap = FMath::Min(Banks.Y, Other.Y) - FMath::Max(Banks.X, Other.X);
                if (Overlap <= LargestOverlap)
                    continue;
                LargestOverlap = Overlap;
                const bool bOtherFord = (FordMask & (1u << Next)) != 0;
                // The tactical crossing may be wider than the river it crosses.
                if (bFord != bOtherFord)
                    Joined = bFord ? Other : Banks;
                else
                    Joined = (Banks + Other) * .5;
            }
            return Joined;
        };
        FVector2D Entry = AtJoin(false), Exit = AtJoin(true);
        if (BasinStart != INDEX_NONE && Index >= BasinStart)
        {
            // An elongated pond bulges at the shared cross section then curls
            // inward at both ends. Offset the two tips along opposite banks.
            const double BasinWidth = Banks.Y - Banks.X;
            const bool bWest = Index == BasinStart;
            const double Tip = FMath::Lerp(Banks.X, Banks.Y, bWest ? .64 : .43);
            FVector2D& TipBanks = bWest ? Entry : Exit;
            TipBanks = {Tip - .043 * BasinWidth, Tip + .043 * BasinWidth};
        }
        else if (Terrain == T::Austerlitz && bFord && Water.A > HalfY)
            Exit = FVector2D(.5 * (Exit.X + Exit.Y));
        if (bJoinCastillon && !bAlongX)
        {
            // Narrow the inland end and widen only the shader's across-channel bounds at bends.
            if (Water.A > .75 * HalfY && Water.A < HalfY && Exit.Equals(Banks, .1))
            {
                const double Tip = .5 * (Exit.X + Exit.Y);
                Exit = {Tip - 24., Tip + 24.};
            }
            Water.R = float(FMath::Min(double(Water.R), FMath::Min(Entry.X, Exit.X)));
            Water.B = float(FMath::Max(double(Water.B), FMath::Max(Entry.Y, Exit.Y)));
        }
        Ground.SetVectorParameterValue(RegionParameter, Water);
        Ground.SetVectorParameterValue(BanksParameter, FLinearColor(Entry.X, Entry.Y, Exit.X, Exit.Y));
    }
    Ground.SetVectorParameterValue(TEXT("StreamRegionInfo"),
        FLinearColor(float(Regions.Num()), float(AlongXMask), float(FordMask), 0.f));
    Ground.SetVectorParameterValue(TEXT("StreamRegionExtent"),
        FLinearColor(Extent.Min.X, Extent.Min.Y, Extent.Max.X, Extent.Max.Y));
    return true;
}

struct FSurroundingLandscape
{
    UE::Geometry::FDynamicMesh3 Ground;
    TArray<EBoardColor> Materials;
    TArray<FShapeBatch> Groves;
    TArray<FShapeBatch> Landmarks;
    FRegimentFieldScenery Scenery;
    TArray<FTransform> VistaBoulders;
    TArray<FShapeBatch> Village;
    UE::Geometry::FDynamicMesh3 VillageRoads;
    UE::Geometry::FDynamicMesh3 InteriorRoads;
    UE::Geometry::FDynamicMesh3 ExteriorRoads;
};


EBoardColor ExteriorFieldColor(battle::MarchTerrain Terrain)
{
    using T = battle::MarchTerrain;
    if (Terrain == T::Peipus)
        return EBoardColor::Snow;
    if (Terrain == T::Cannae)
        return EBoardColor::Plain;
    if (Terrain == T::OpenField)
        return EBoardColor::Harvest;
    return EBoardColor::Meadow;
}

bool HasDrySurroundings(battle::MarchTerrain Terrain)
{
    using T = battle::MarchTerrain;
    return Terrain == battle::MarchTerrain::Thermopylae || Terrain == battle::MarchTerrain::Issus ||
        Terrain == battle::MarchTerrain::Hydaspes || Terrain == battle::MarchTerrain::Chaeronea ||
        Terrain == battle::MarchTerrain::OpenField || Terrain == battle::MarchTerrain::Cannae || Terrain == T::Gaugamela || Terrain == T::Zama ||
        Terrain == T::Kalka || Terrain == T::Dorylaeum || Terrain == T::Palaepaphos;
}

bool HasWinterSurroundings(battle::MarchTerrain Terrain)
{
    return Terrain == battle::MarchTerrain::Narva || Terrain == battle::MarchTerrain::Peipus ||
        Terrain == battle::MarchTerrain::Fraustadt;
}

auto HorizonRoadCorridors(std::span<const battle::Obstacle> Areas, FVector2D HalfExtent)
{
    TArray<FBox2D, TInlineAllocator<8>> RoadCorridors;
    for (const auto& Area : Areas)
    {
        if (Area.feature != battle::TerrainFeature::Road)
            continue;
        FBox2D Corridor({Cm * Area.min_x, Cm * Area.min_y}, {Cm * Area.max_x, Cm * Area.max_y});
        // Continue roads that cross the board edge through the distant groves.
        if (Corridor.GetSize().X > Corridor.GetSize().Y)
        {
            if (Corridor.Min.X <= -HalfExtent.X + .1)
                Corridor.Min.X -= LandscapeReach;
            if (Corridor.Max.X >= HalfExtent.X - .1)
                Corridor.Max.X += LandscapeReach;
        }
        else
        {
            if (Corridor.Min.Y <= -HalfExtent.Y + .1)
                Corridor.Min.Y -= LandscapeReach;
            if (Corridor.Max.Y >= HalfExtent.Y - .1)
                Corridor.Max.Y += LandscapeReach;
        }
        RoadCorridors.Add(Corridor.ExpandBy(850.));
    }
    return RoadCorridors;
}

template <typename FSurfaceHeight>
void AddHorizonForest(TArray<FShapeBatch>& Groves, battle::MarchTerrain Terrain, FVector2D HalfExtent,
    TConstArrayView<FBox2D> RoadCorridors, FSurfaceHeight GroundAt)
{
    using T = battle::MarchTerrain;
    const bool bWinter = HasWinterSurroundings(Terrain);
    const bool bDry = HasDrySurroundings(Terrain);
    const bool bNeedles = bWinter || Terrain == T::Sekigahara || Terrain == T::Nagashino ||
        Terrain == T::Kawanakajima || Terrain == T::Mikatagahara || Terrain == T::Okehazama;
    const auto Color = bWinter ? EBoardColor::WinterTrees : bDry ? EBoardColor::Pine : EBoardColor::DistantTrees;

    FRandomStream Forest(85417 + int32(Terrain));
    const int32 GroveCount = Terrain == T::Gaugamela ? 19 : bDry ? 13 : 17;
    // A second, closer layer uses the same water, ice and road exclusions.
    const int32 MidGroves = Terrain == T::Gaugamela ? 17 : bDry ? 7 : 12;
    const bool bKeepRiverOpen = battle::MarchHasWaterCrossings(Terrain);
    for (int32 Grove = 0; Grove < GroveCount + MidGroves; ++Grove)
    {
        const bool bMiddle = Grove >= GroveCount;
        // Stagger copse positions and depths so they don't read as a continuous ring.
        const double Angle = (Grove + Forest.FRandRange(.05f, .95f)) *
            (2. * UE_DOUBLE_PI / (bMiddle ? MidGroves : GroveCount));
        const FVector2D Out(FMath::Cos(Angle), FMath::Sin(Angle));
        const FVector2D Along(-Out.Y, Out.X);
        const double Beyond = bMiddle ? Forest.FRandRange(31000.f, 46500.f) : Forest.FRandRange(68000.f, 100000.f);
        const double Radius = FMath::Min((HalfExtent.X + Beyond) / FMath::Max(.001, FMath::Abs(Out.X)),
            (HalfExtent.Y + Beyond) / FMath::Max(.001, FMath::Abs(Out.Y)));
        const FVector2D Center = Out * Radius;
        const float Spread = Forest.FRandRange(3150.f, 7400.f);
        const bool bConifer = bNeedles || (!bDry && Grove % 5 == 2);
        const auto Shape = bConifer ? EShape::HorizonConifer : EShape::HorizonBroadleaf;
        const int32 TreeCount = bMiddle ? Forest.RandRange(17, 26) : Forest.RandRange(7, bDry ? 9 : 10);
        for (int32 Tree = 0; Tree < TreeCount; ++Tree)
        {
            const FVector2D Point = Center + Along * Forest.FRandRange(-Spread, Spread) +
                Out * Forest.FRandRange(-2400.f, 2400.f);
            if ((bKeepRiverOpen && FMath::Abs(Point.Y) >= HalfExtent.Y && FMath::Abs(Point.X) < RiverHalfWidth + 850.) ||
                RoadCorridors.ContainsByPredicate([&](const FBox2D& Corridor) { return Corridor.IsInside(Point); }))
                continue;
            if (const auto HeightAtPoint = GroundAt(Point))
            {
                const double Height = bDry ? Forest.FRandRange(540.f, 925.f) : Forest.FRandRange(670.f, 1230.f);
                const double Width = Height * (bConifer ? .65 : .95) * Forest.FRandRange(.83f, 1.13f);
                const double Yaw = Forest.FRandRange(-180.f, 180.f);
                AddShape(Groves, Shape, Color, FVector(Point, *HeightAtPoint - 18.),
                    {Width, Width * .93, Height}, FRotator(0., Yaw, 0.), false);
            }
        }
    }
}

bool HasNorthernWarDressing(battle::MarchTerrain Terrain)
{
    using T = battle::MarchTerrain;
    return Terrain == T::Lesnaya || Terrain == T::Narva || Terrain == T::Poltava;
}

bool HasNapoleonicVistas(battle::MarchTerrain Terrain)
{
    using T = battle::MarchTerrain;
    switch (Terrain)
    {
    case T::Austerlitz: case T::Borodino: case T::Marengo: case T::Wachau: case T::Waterloo:
        return true;
    default:
        return false;
    }
}

bool HasStockVistaTerrain(battle::MarchTerrain Terrain)
{
    using T = battle::MarchTerrain;
    switch (Terrain)
    {
    case T::Alesia: case T::Cannae: case T::Chaeronea: case T::Gaugamela: case T::Granicus:
    case T::Hydaspes: case T::Thermopylae: case T::Palaepaphos: case T::Dorylaeum: case T::Hastings:
    case T::Kalka: case T::Peipus: case T::Agincourt: case T::Bosworth: case T::Castillon: case T::Crecy:
    case T::Grunwald: case T::Patay: case T::Breitenfeld: case T::Nordlingen: case T::Nagashino:
    case T::Okehazama: case T::Sekigahara: case T::Lesnaya: case T::Narva: case T::Poltava:
        return true;
    default:
        return HasNapoleonicVistas(Terrain);
    }
}

bool UsesStockVistas(battle::MarchTerrain Terrain, bool bStock, ERegimentRingMapScenery RingSite, bool bUnpainted)
{
    return bStock && RingSite == ERegimentRingMapScenery::None && bUnpainted && HasStockVistaTerrain(Terrain);
}

bool IsStockVistaMission(const FGuid& MissionId)
{
    if (!MissionId.IsValid())
        return true; // Stock preview without a selected mission.
    FMissionPreset BuiltIn;
    return RegimentMissionPresets::LoadBuiltIn(MissionId, BuiltIn) && BuiltIn.Era.Id != MagicalMedievalEraId;
}

bool HasStockVistaRoads(battle::MarchTerrain Terrain)
{
    using T = battle::MarchTerrain;
    switch (Terrain)
    {
    case T::Breitenfeld: case T::Sekigahara: case T::Bosworth: case T::Crecy:
    case T::Thermopylae: case T::Okehazama: case T::Chaeronea: case T::Poltava:
        return true;
    default:
        return HasNapoleonicVistas(Terrain);
    }
}

template <typename FSurfaceHeight>
void AddStockHorizonWoods(TArray<FShapeBatch>& Groves, battle::MarchTerrain Terrain, FVector2D Half,
    FSurfaceHeight GroundAt)
{
    using T = battle::MarchTerrain;
    using B = EBoardColor;
    const bool bDry = HasDrySurroundings(Terrain);
    const bool bWinter = HasWinterSurroundings(Terrain);
    const bool bConiferForest = bWinter || Terrain == T::Nagashino || Terrain == T::Okehazama || Terrain == T::Sekigahara;
    struct FBand
    {
        float MinDepth, MaxDepth;
        float FirstCenter, LastCenter;
        float SpanScale;
        int32 Stands;
    };
    constexpr FBand Bands[] = {{5000.f, 18000.f, 8200.f, 14600.f, .84f, 4},
        {19000.f, 38200.f, 23500.f, 33600.f, 1.14f, 4},
        {35100.f, 56000.f, 40200.f, 49900.f, 1.4f, 3}};
    const FVector2D Edges[] = {{1., 0.}, {-1., 0.}, {0., 1.}, {0., -1.}};
    for (const FVector2D Out : Edges)
    {
        const FVector2D Along(-Out.Y, Out.X);
        const double Edge = FMath::Abs(FVector2D::DotProduct(Out, Half));
        const double HalfLength = FMath::Abs(FVector2D::DotProduct(Along, Half));
        for (const auto& Band : Bands)
        {
            // Separate streams per belt and side keep the outlines independent of local exclusions.
            FRandomStream Random(5119 + int32(Terrain) * 157 + int32(Band.MinDepth) + int32(Out.X + 2. * Out.Y));
            const int32 Count = bDry ? Band.Stands - 1 : Band.Stands;
            const bool bNear = Band.MinDepth == 5000.f;
            for (int32 Stand = 0; Stand < Count; ++Stand)
            {
                const double Position = (Stand + Random.FRandRange(.05f, .95f)) / Count;
                const double Offset = (2. * Position - 1.) * (HalfLength + (bNear ? 2500. : 9100.));
                const double Depth = Random.FRandRange(Band.FirstCenter, Band.LastCenter);
                const FVector2D Center = Out * (Edge + Depth) + Along * Offset;
                const double Span = Band.SpanScale * Random.FRandRange(3600.f, 6800.f) * (bDry ? .78 : 1.);
                const auto Front = GroundAt(Center - Out * 1350.);
                const auto Back = GroundAt(Center + Out * 1350.);
                const double Slope = Front && Back ? (*Back - *Front) / 2700. : 0.;
                const double Drift = Random.FRandRange(-.4f, .4f) * FMath::Clamp(1. - FMath::Abs(Slope), .4, 1.);
                const bool bNeedleStand = bConiferForest || (!bDry && Random.FRand() < .32f);
                TArray<FVector2D, TInlineAllocator<60>> Planted;
                for (int32 Lobe = -1; Lobe <= 1; ++Lobe)
                {
                    // Offset the smaller outer groups from a dense core, leaving scallops and gaps at the edge.
                    const bool bCore = Lobe == 0;
                    const double OffsetAlong = Span * Lobe * Random.FRandRange(.50f, .79f);
                    const FVector2D LobeCenter = Center + Along * OffsetAlong +
                        Out * (Drift * OffsetAlong + Span * Random.FRandRange(-.39f, .39f));
                    const FVector2D LobeAxis = Along.GetRotated(Random.FRandRange(-36.f, 36.f));
                    const FVector2D Across(-LobeAxis.Y, LobeAxis.X);
                    const double Width = Span * Random.FRandRange(.42f, bCore ? .72f : .57f);
                    const double Length = Span * Random.FRandRange(.23f, bCore ? .58f : .45f);
                    const double HeightScale = Random.FRandRange(.82f, 1.17f) * (bCore ? 1. : .78);
                    const int32 Trees = bDry ? (bCore ? 21 : 12) : (bCore ? 24 : 15);
                    for (int32 Tree = 0; Tree < Trees; ++Tree)
                    {
                        const double Angle = Random.FRand() * 2. * UE_DOUBLE_PI;
                        const double Radius = FMath::Sqrt(Random.FRand());
                        const FVector2D Point = LobeCenter + Radius *
                            (LobeAxis * (Width * FMath::Cos(Angle)) + Across * (Length * FMath::Sin(Angle)));
                        const bool bNeedles = bConiferForest || (!bDry && (Random.FRand() < .86f ? bNeedleStand : !bNeedleStand));
                        const double Height = HeightScale * (1. - .31 * Radius * Radius) *
                            (bDry ? Random.FRandRange(630.f, 1290.f) : Random.FRandRange(920.f, 1840.f));
                        const double Crown = Height * (bNeedles ? .59 : .9) * Random.FRandRange(.78f, 1.17f);
                        const double Yaw = Random.FRandRange(-180.f, 180.f);
                        const auto NearColor = Random.FRand() < .34f ? B::PineLight : B::Pine;
                        const auto Color = bWinter ? B::WinterTrees : bNear ? NearColor : bDry ? B::Pine : B::DistantTrees;
                        const double Beyond = FMath::Max(FMath::Abs(Point.X) - Half.X, FMath::Abs(Point.Y) - Half.Y);
                        if (Beyond < Band.MinDepth || Beyond > Band.MaxDepth ||
                            Planted.ContainsByPredicate([&](FVector2D Other)
                                { return FVector2D::DistSquared(Other, Point) < FMath::Square(bDry ? 495. : 300.); }))
                            continue;
                        if (const auto Ground = GroundAt(Point))
                        {
                            Planted.Add(Point);
                            AddShape(Groves, bNeedles ? EShape::HorizonConifer : EShape::HorizonBroadleaf,
                                Color, FVector(Point, *Ground - 24.), {Crown, Crown * .93, Height}, FRotator(0., Yaw, 0.), false);
                        }
                    }
                }
            }
        }
    }
}

FVector2D ScenicVillageCenter(battle::MarchTerrain Terrain, FVector2D HalfExtent)
{
    if (Terrain == battle::MarchTerrain::Wachau)
        return {-HalfExtent.X * .33, HalfExtent.Y + 2840.0};
    return {-HalfExtent.X * .61, -HalfExtent.Y - 2470.0};
}

template <typename FSurfaceHeight>
void MakeScenicVillage(FSurroundingLandscape& Landscape, battle::MarchTerrain Terrain, FVector2D HalfExtent,
    FSurfaceHeight HeightAt, bool bRidgeRoad = false)
{
    using B = EBoardColor;
    auto& Batches = Landscape.Village;
    const FVector2D Center = ScenicVillageCenter(Terrain, HalfExtent);
    const bool bWachau = Terrain == battle::MarchTerrain::Wachau;
    const auto Building = [&](FVector2D Plan, double Yaw, FVector Size, B Walls, B Roof, double StreetSide, bool bChurch)
    {
        const double Length = Size.X;
        const double Width = Size.Y;
        const double WallTop = Size.Z;
        FVector Position(Center + Plan, 0.0);
        const FQuat Rotation = FRotator(0, Yaw, 0).Quaternion();
        const auto XY = [&](double X, double Y)
        {
            const FVector Point = Position + Rotation.RotateVector({X, Y, 0.0});
            return FVector2D(Point.X, Point.Y);
        };
        double Lowest = HeightAt(XY(0, 0));
        double Highest = Lowest;
        for (const double X : {-Length * .5 - 12., Length * .5 + 12.})
            for (const double Y : {-Width * .5 - 12., Width * .5 + 12.})
            {
                const double Height = HeightAt(XY(X, Y));
                Lowest = FMath::Min(Lowest, Height);
                Highest = FMath::Max(Highest, Height);
            }
        Position.Z = Highest + (bChurch ? 38.0 : 22.0);
        const auto Box = [&](B Color, FVector Local, FVector Dimensions, double Roll = 0.0)
        {
            AddShape(Batches, EShape::Box, Color, Position + Rotation.RotateVector(Local), Dimensions,
                FRotator(0, Yaw, Roll));
        };
        const double Foundation = Position.Z - Lowest + 20.0;
        Box(B::WallStone, {0, 0, -.5 * Foundation}, {Length + 24, Width + 24, Foundation});
        Box(Walls, {0, 0, .5 * WallTop}, Size);

        const double Pitch = FMath::DegreesToRadians(bChurch ? 37.0 : 33.0);
        const double Slope = FMath::Tan(Pitch);
        const double Ridge = WallTop + .5 * Width * Slope;
        const double Run = .5 * Width + (bChurch ? 38.0 : 28.0);
        for (const double Side : {-1.0, 1.0})
        {
            Box(Roof, {0, Side * Run * .5, Ridge - Run * Slope * .5},
                {Length + 58, Run / FMath::Cos(Pitch) + 5, 21}, Side * FMath::RadiansToDegrees(Pitch));
            for (int32 Course = 0; Course < 6; ++Course)
            {
                const double Step = (Ridge - WallTop) / 6.0;
                Box(Walls, {Side * (.5 * Length - 9), 0, WallTop + (Course + .5) * Step},
                    {18, Width * (1.0 - (Course + .25) / 6.0), Step + 2.0});
            }
        }
        Box(Roof, {0, 0, Ridge + 2.0}, {Length + 62, 30, 19});

        // A door and trim give each house an identifiable side facing its lane.
        const double Front = StreetSide * (.5 * Width + 2.0);
        Box(B::Timber, {-.10 * Length, Front, 68}, {61, 9, 136});
        if (WallTop < 190.0)
            return;
        for (const double Offset : {-.32, .25})
        {
            const double Window = bChurch ? 113.0 : 72.0;
            Box(bChurch ? B::WallPale : B::Ivory, {Offset * Length, Front, .57 * WallTop}, {63, 10, Window + 16});
            Box(B::Timber, {Offset * Length, Front + StreetSide * 6.0, .57 * WallTop}, {49, 6, Window});
        }
        if (bChurch)
        {
            const double TowerX = -.35 * Length;
            Box(B::Ivory, {TowerX, 0, 380}, {272, 270, 760});
            Box(B::WallPale, {TowerX, 0, 611}, {294, 291, 24});
            Box(B::WallPale, {TowerX, 0, 756}, {305, 299, 37});
            for (const double Side : {-1.0, 1.0})
            {
                Box(B::Timber, {TowerX, Side * 138, 680}, {61, 9, 101});
                Box(B::Timber, {TowerX + Side * 138, 0, 680}, {9, 61, 101});
            }
            AddShape(Batches, EShape::Cone, B::Bridge, Position + Rotation.RotateVector({TowerX, 0, 878}),
                {351, 351, 248}, FRotator(0, Yaw, 0));
            Box(B::Brass, {TowerX, 0, 1023}, {15, 15, 93});
            Box(B::Brass, {TowerX, 0, 1035}, {70, 13, 13});
        }
        else
        {
            Box(B::WallPale, {.29 * Length, -.17 * Width, Ridge - 7}, {55, 48, 119});
            Box(B::Timber, {.29 * Length, -.17 * Width, Ridge + 51}, {67, 60, 14});
            if (Walls == B::Plank)
                for (double Course = 27.0; Course < WallTop - 10.0; Course += 36.0)
                    Box(B::Bridge, {0, -Front, Course}, {Length - 9, 7, 4});
        }
    };

    struct FHouse
    {
        FVector2D Plan;
        double Yaw;
        FVector Size;
        B Walls;
        B Roof;
    };
    const FHouse Houses[] = {
        {{-3200, 650}, 4, {530, 323, 217}, B::Plank,    B::Bridge},
        {{-2110, 700}, -3, {468, 311, 201}, B::WallCap, B::Orange},
        {{-1050, 665}, -5, {590, 357, 241}, B::WallPale, B::Bridge},
        {{  335, 720}, 7, {430, 302, 212}, B::Plank,    B::Orange},
        {{ 1610, 779}, 10, {510, 383, 238}, B::WallCap, B::Bridge},
        {{ 2820, 680}, -4, {571, 334, 240}, B::WallPale, B::Orange},
        {{-2725,-700}, 6, {611, 369, 248}, B::WallPale, B::Orange},
        {{-1510,-885}, -4, {515, 318, 211}, B::Plank,   B::Bridge},
        {{ 1290,-845}, -8, {545, 385, 228}, B::WallCap, B::Orange},
        {{ 2600,-717}, 2, {419, 322, 204}, B::Plank,    B::Bridge}
    };
    for (const auto& House : MakeArrayView(Houses, bWachau ? 6 : UE_ARRAY_COUNT(Houses)))
        Building(House.Plan, House.Yaw, House.Size, House.Walls, House.Roof, -FMath::Sign(House.Plan.Y), false);
    Building({525,-1410}, 3, {971, 487, 418}, B::Ivory, bWachau ? B::Orange : B::Bridge, 1, true);
    Building({-2120, -1370}, 88, {284, 245, 154}, B::Plank, B::Bridge, 1, false);
    Building({2180, 1380}, -12, {299, 217, 147}, B::Plank, B::Bridge, -1, false);

    const auto Fence = [&](FVector2D Start, FVector2D End)
    {
        Start += Center;
        End += Center;
        const FVector2D Step = End - Start;
        const int32 Posts = FMath::CeilToInt(Step.Size() / 175.0) + 1;
        for (int32 Index = 0; Index < Posts; ++Index)
        {
            const auto Point = Start + Step * (double(Index) / (Posts - 1));
            const FVector Foot(Point, HeightAt(Point));
            AddBox(Batches, EBoardColor::Timber, Foot + FVector(0, 0, 47), {15, 15, 105});
            if (Index + 1 == Posts)
                continue;
            const auto Next = Point + Step / (Posts - 1);
            const FVector Span = FVector(Next, HeightAt(Next)) - Foot;
            for (const double Rail : {42., 77.})
                AddShape(Batches, EShape::Box, EBoardColor::Bridge, Foot + Span * .5 + FVector(0, 0, Rail),
                    {Span.Size() + 18., 11, 12}, Span.Rotation());
        }
    };
    Fence({-3560, 510}, {-3560, 1380});
    Fence({-3560, 1380}, {-2550, 1410});
    Fence({-3170,-1035}, {-3170,-1510});
    Fence({-3170,-1510}, {-2370,-1540});
    Fence({1560, 1280}, {1830, 1550});
    Fence({1830, 1550}, {2910, 1490});
    if (bWachau)
    {
        FRandomStream Orchard(1813);
        for (int32 Row = 0; Row < 3; ++Row)
            for (int32 Tree = 0; Tree < 5; ++Tree)
            {
                const FVector2D Point = Center + FVector2D(1660 + Tree * 375 + Orchard.FRandRange(-55.f, 55.f),
                    -1060 - Row * 375 + Orchard.FRandRange(-40.f, 40.f));
                AddTree(Batches, Orchard, FVector(Point, HeightAt(Point)), Orchard.FRandRange(280.f, 403.f),
                    false, false, true);
            }
        const FVector2D OrchardCorner = Center + FVector2D(1420., -2070.);
        for (int32 Index = 0; Index < 10; ++Index)
        {
            const FVector2D Point = OrchardCorner + FVector2D(Index * 228.0, .015 * Index * Index);
            const double Top = HeightAt(Point) + 91.0;
            const double Bottom = FMath::Min(HeightAt(Point - FVector2D(119., 0.)),
                HeightAt(Point + FVector2D(119., 0.))) - 29.0;
            AddBox(Batches, B::WallStone, {Point.X, Point.Y, .5 * (Top + Bottom)}, {231., 63., Top - Bottom});
            AddBox(Batches, B::WallCap, {Point.X, Point.Y, Top}, {233., 77., 25.});
        }
    }

    TArray<FRegimentScenicTrack> Tracks;
    const auto Lane = [&](TConstArrayView<FVector2D> Knots, double Width)
    {
        auto& Track = Tracks.Add_GetRef({{}, Width});
        for (int32 Index = 0; Index + 1 < Knots.Num(); ++Index)
        {
            const int32 Segments = FMath::CeilToInt(FVector2D::Distance(Knots[Index], Knots[Index + 1]) / 260.0);
            for (int32 Step = 0; Step < Segments; ++Step)
                Track.Stations.Add(Center + FMath::Lerp(Knots[Index], Knots[Index + 1], double(Step) / Segments));
        }
        Track.Stations.Add(Center + Knots.Last());
    };
    const FVector2D MainLane[] = {{-4130,-240}, {-2890,0}, {-1030,0}, {1050,0}, {2570,115}, {3820,340}};
    const FVector2D ChurchLane[] = {{-500,-2080}, {-335,-1340}, {-360,-830}, {-380,-187}};
    const FVector2D WachauLane[] = {{0,-2710}, {-180,-1800}, {-335,-1340}, {-360,-830}, {-375,0}};
    Lane(MainLane, 207.0);
    if (!bRidgeRoad)
        Lane(bWachau ? MakeArrayView(WachauLane) : MakeArrayView(ChurchLane), 148.0);
    auto& Road = Landscape.VillageRoads;
    Road = BuildRegimentScenicTrackMesh(nullptr, Tracks);
    auto* Normals = Road.Attributes()->PrimaryNormals();
    const int32 MainVertexCount = bRidgeRoad ? Road.VertexCount() : Road.VertexCount() * Tracks[0].Stations.Num() /
        (Tracks[0].Stations.Num() + Tracks[1].Stations.Num());
    for (const int32 Id : Road.VertexIndicesItr())
    {
        FVector Vertex = Road.GetVertex(Id);
        const FVector2D Point(Vertex.X, Vertex.Y);
        // Lift the branch a fraction where the two ribbons meet.
        Vertex.Z += HeightAt(Point) + (Id < MainVertexCount ? 0.0 : .5);
        Road.SetVertex(Id, Vertex);
        const double SlopeX = (HeightAt(Point + FVector2D(25, 0)) - HeightAt(Point - FVector2D(25, 0))) / 50.0;
        const double SlopeY = (HeightAt(Point + FVector2D(0, 25)) - HeightAt(Point - FVector2D(0, 25))) / 50.0;
        Normals->SetElement(Id, FVector3f(FVector(-SlopeX, -SlopeY, 1.0).GetSafeNormal()));
    }
}

template <typename FSurfaceHeight>
TArray<FShapeBatch> MakeExteriorLandmark(battle::MarchTerrain Terrain, FVector2D HalfExtent, FSurfaceHeight HeightAt)
{
    using T = battle::MarchTerrain;
    using B = EBoardColor;
    TArray<FShapeBatch> Batches;
    if (Terrain == T::OpenField)
    {
        // Low limestone outcrop at the entrance to the dry valley.
        const FVector2D Center(.31 * HalfExtent.X, -HalfExtent.Y - 2420.0);
        for (const double Offset : {-620.0, -160.0, 350.0})
        {
            const FVector2D P = Center + FVector2D(Offset, .17 * Offset);
            const double RockHeight = 345.0 + .40 * FMath::Abs(Offset);
            const double Z = HeightAt(P);
            AddBox(Batches, B::WallPale, {P.X, P.Y, Z + .28 * RockHeight}, {690, 780, RockHeight}, 12.0 + .02 * Offset);
            AddBox(Batches, B::WallStone, {P.X - 106, P.Y + 24, Z + .65 * RockHeight}, {475, 610, .39 * RockHeight}, -16.0);
        }
    }
    else if (Terrain == T::Waterloo)
    {
        // A small steeple and church roof give the surrounding farmland a stable bearing.
        const FVector2D P(-.43 * HalfExtent.X, HalfExtent.Y + 2550.0);
        const double Z = HeightAt(P);
        AddBox(Batches, B::WallPale, {P.X, P.Y, Z + 275.0}, {1170, 625, 590});
        AddBox(Batches, B::WallStone, {P.X - 540, P.Y, Z + 465.0}, {335, 350, 960});
        AddShape(Batches, EShape::Cone, B::Bridge, {P.X - 540, P.Y, Z + 1135.0}, {390, 390, 450});
        for (const double Side : {-1.0, 1.0})
            AddShape(Batches, EShape::Box, B::Bridge, {P.X + 35, P.Y + Side * 151, Z + 634.0},
                {1120, 351, 32}, FRotator(0.0, 0.0, Side * 25.0));
    }
    else if (Terrain == T::Narva)
    {
        const FVector2D P(-HalfExtent.X - 2520.0, .36 * HalfExtent.Y);
        const double Z = HeightAt(P);
        AddBox(Batches, B::WallStone, {P.X, P.Y, Z + 409.0}, {630, 680, 870});
        AddBox(Batches, B::ShelteredSnow, {P.X, P.Y, Z + 838.0}, {695, 741, 96});
        AddShape(Batches, EShape::Cone, B::Bridge, {P.X, P.Y, Z + 1040.0}, {740, 780, 440});
        AddBox(Batches, B::Timber, {P.X, P.Y + 340.0, Z + 543.0}, {120, 22, 180});
    }
    return Batches;
}

TArray<double> ExteriorAxis(double Half, TArray<double> EdgeSamples, TConstArrayView<double> AdditionalSamples,
    TConstArrayView<double> Offsets)
{
    if (EdgeSamples.IsEmpty())
        for (int32 Index = -8; Index <= 8; ++Index)
            EdgeSamples.Add(Half * (Index / 8.0));
    EdgeSamples.Append(AdditionalSamples.GetData(), AdditionalSamples.Num());
    for (const double Offset : Offsets)
    {
        EdgeSamples.Add(-Half - Offset);
        EdgeSamples.Add(Half + Offset);
    }
    EdgeSamples.Sort();
    for (int32 Index = EdgeSamples.Num() - 1; Index > 0; --Index)
        if (FMath::Abs(EdgeSamples[Index] - EdgeSamples[Index - 1]) < .001)
            EdgeSamples.RemoveAt(Index, 1, EAllowShrinking::No);
    return EdgeSamples;
}

// The streamed TownGround has a coarse, undulating skirt. Start underneath it,
// cross it beyond the playable edge, then break up its skyline in successive folds.
double DaykanHighlandHeight(const battle::TerrainHill& Hill, FVector2D Point, double Distance)
{
    const double Base = Cm * battle::HillHeight(Hill, {float(Point.X / Cm), float(Point.Y / Cm), 0.f});
    // Sample spacing grows with distance. Fade each octave before individual grid
    // vertices can become isolated peaks, including the authored skirt's short waves.
    const double Fold = FMath::PerlinNoise2D(Point / 16000. + FVector2D(3.2, 8.7)) *
        (1. - FMath::SmoothStep(48000., 90000., Distance));
    const double Spur = FMath::PerlinNoise2D(Point / 5800. + FVector2D(1.7, 4.3)) *
        (1. - FMath::SmoothStep(14000., 31000., Distance));
    const double Crags = FMath::PerlinNoise2D(Point / 2700.);
    const double Near = 880. + 990. * Fold + 490. * Spur + 230. * Crags * (1. - FMath::SmoothStep(8000., 16000., Distance));
    const double Ridge = FMath::PerlinNoise2D(Point / 35500. + FVector2D(4.5, 1.3)) + .21 * Fold;
    const double Peaks = 5400. + 8100. * FMath::Exp(-5. * Ridge * Ridge) + 2600. * Fold;
    const double Shoulder = FMath::Lerp(Near, Peaks, FMath::SmoothStep(21000., 82000., Distance));
    const double Floor = FMath::Lerp(Base, 3600., FMath::SmoothStep(35000., 72000., Distance));
    return Floor + FMath::Lerp(-330., Shoulder, FMath::SmoothStep(0., 6900., Distance)) *
        (1. - FMath::SmoothStep(112000., 220000., Distance));
}

void DressDaykanHighlands(FSurroundingLandscape& Landscape, FVector2D Half, FRegimentFieldScenery::FHeight Ground)
{
    using B = EBoardColor;
    FRandomStream Random(81789);
    // The low copses follow the foot of the hills, with gaps at the open approaches.
    const FVector2D Foot[] = {
        {-13600., -5200.}, {-9800., -3400.}, {-7300., -5900.}, {-3600., -4150.},
        {-850., -5400.}, {2900., -3250.}, {7800., -4600.}, {13800., -3800.},
        {-15200., 3500.}, {-9100., 5800.}, {-2600., 3800.}, {2300., 5300.}, {11200., 3900.}
    };
    for (int32 Layer = 0; Layer < 4; ++Layer)
    {
        const bool bFoot = Layer == 3;
        const int32 Stands = bFoot ? int32(UE_ARRAY_COUNT(Foot)) : 18 + 5 * Layer;
        for (int32 Stand = 0; Stand < Stands; ++Stand)
        {
            const double Angle = (Stand + Random.FRandRange(.05f, .95f)) * 2. * UE_DOUBLE_PI / Stands;
            const FVector2D Out = bFoot ? FVector2D(0., FMath::Sign(Foot[Stand].Y)) :
                FVector2D(FMath::Cos(Angle), FMath::Sin(Angle));
            const FVector2D Along(-Out.Y, Out.X);
            const double Depth = Layer == 0 ? Random.FRandRange(7200.f, 15800.f) :
                Layer == 1 ? Random.FRandRange(19000.f, 33000.f) : Random.FRandRange(37000.f, 65000.f);
            const double Radius = FMath::Min((Half.X + Depth) / FMath::Max(.001, FMath::Abs(Out.X)),
                (Half.Y + Depth) / FMath::Max(.001, FMath::Abs(Out.Y)));
            const FVector2D Center = bFoot ? Foot[Stand] + Out * Half.Y : Out * Radius;
            const float Span = bFoot ? Random.FRandRange(910.f, 1850.f) : Random.FRandRange(1900.f, 5200.f) + 750.f * Layer;
            const double Drift = Random.FRandRange(-.8f, .8f);
            const bool bFirs = !bFoot && Random.FRand() < .18f + .27f * Layer;
            const int32 Count = bFoot ? Random.RandRange(18, 30) : Random.RandRange(23, 45);
            const double Breadth = Span * Random.FRandRange(.23f, .72f);
            for (int32 Tree = 0; Tree < Count; ++Tree)
            {
                const double T = Random.FRandRange(-1.f, 1.f);
                const double Swell = FMath::Sin(T * 4.) * .45 + Random.FRandRange(-1.f, 1.f) * (1. - .67 * T * T);
                const FVector2D Point = Center + Along * (T * Span) + Out * (Drift * T * Span + Breadth * Swell);
                if (FMath::Max(FMath::Abs(Point.X) - Half.X, FMath::Abs(Point.Y) - Half.Y) < 2650.)
                    continue;
                const bool bNeedles = Random.FRand() < .84f ? bFirs : !bFirs;
                const double Height = (bFoot ? Random.FRandRange(340.f, 780.f) : Random.FRandRange(620.f, 1470.f)) *
                    (1. - .32 * T * T);
                const double Width = Height * (bNeedles ? .6 : .97) * Random.FRandRange(.82f, 1.1f);
                const B Color = Layer == 2 ? B::DistantTrees : Random.FRand() < .32f ? B::PineLight : B::Pine;
                AddShape(Landscape.Groves, bNeedles ? EShape::HorizonConifer : EShape::HorizonBroadleaf,
                    Color, FVector(Point, Ground(Point) - Height * .11), {Width, Width * .93, Height},
                    FRotator(0., Random.FRandRange(-180.f, 180.f), 0.), false);
            }
            if (!bFoot && Random.FRand() < .43f)
                continue;
            // A slumped outcrop with smaller fragments falling away down the slope.
            const FVector2D Shelf = Center + Along * (Random.FRandRange(-1.4f, 1.4f) * Span) + Out * (bFoot ? 460. : 1700.);
            const double Size = bFoot ? Random.FRandRange(2.6f, 4.8f) : Random.FRandRange(5.f, 10.f);
            for (int32 Rock = 0; Rock < 4; ++Rock)
            {
                const FVector2D Point = Shelf + Along * (Size * Random.FRandRange(-155.f, 155.f)) -
                    Out * (Size * Rock * Random.FRandRange(21.f, 58.f));
                if (FMath::Max(FMath::Abs(Point.X) - Half.X, FMath::Abs(Point.Y) - Half.Y) < 2650.)
                    continue;
                const double Scale = Size * (1. - .21 * Rock);
                const double Yaw = Random.FRandRange(-180.f, 180.f);
                Landscape.Scenery.PlaceDecoration(TEXT("FieldBoulder"), FVector(Point, Ground(Point) - 41. * Scale),
                    Yaw, {Scale * 1.4, Scale, Scale * Random.FRandRange(.65f, 1.2f)});
            }
        }
    }
}

std::vector<battle::Obstacle> VistaRoadAreas(battle::MarchTerrain Terrain, battle::MarchField Field,
    std::span<const battle::Obstacle> Areas)
{
    using T = battle::MarchTerrain;
    using F = battle::TerrainFeature;
    std::vector<battle::Obstacle> RoadAreas(Areas.begin(), Areas.end());
    for (auto& Area : RoadAreas)
    {
        if (Area.feature != F::Road)
            continue;
        // Extend the visible approach only. The original gameplay road remains unchanged.
        if ((Terrain == T::Okehazama && Area.min_x <= -.95 * Field.HalfWidth()) ||
            (Terrain == T::Chaeronea && Area.min_x <= -.89 * Field.HalfWidth()) ||
            (Terrain == T::Poltava && Area.min_x <= -.82 * Field.HalfWidth() && Area.max_x < 0.f) ||
            (Terrain == T::Borodino && Area.min_x <= -.87 * Field.HalfWidth()))
            Area.min_x = -Field.HalfWidth();
        if (Terrain == T::Chaeronea && Area.max_x >= .93 * Field.HalfWidth())
            Area.max_x = Field.HalfWidth();
    }
    return RoadAreas;
}

// Intersect a village lane's textured edge with the narrow ridge road at the village junction.
TOptional<FVector> VistaRoadJunctionEdge(const UE::Geometry::FDynamicMesh3& Lane, double X, float Across)
{
    const auto* UVs = Lane.Attributes()->PrimaryUV();
    for (const int32 Id : Lane.EdgeIndicesItr())
    {
        if (!Lane.IsBoundaryEdge(Id))
            continue;
        const auto Ends = Lane.GetEdgeV(Id);
        if (UVs->GetElement(Ends.A).X != Across || UVs->GetElement(Ends.B).X != Across)
            continue;
        const FVector A = Lane.GetVertex(Ends.A), B = Lane.GetVertex(Ends.B);
        if (A.X != B.X && X >= FMath::Min(A.X, B.X) && X <= FMath::Max(A.X, B.X))
            return FMath::Lerp(A, B, (X - A.X) / (B.X - A.X));
    }
    return {};
}

// Take the exact last row from the interior strip. This carries its ruts, width and texture
// through the seam without having to duplicate the profile or its along-road phase.
void AddStockVistaRoads(FSurroundingLandscape& Landscape, battle::MarchTerrain Terrain, FVector2D Half,
    std::span<const battle::Obstacle> Areas, TConstArrayView<double> XAxis, TConstArrayView<double> YAxis,
    TFunctionRef<TOptional<double>(FVector2D)> GroundAt, TArray<FBox2D, TInlineAllocator<3>>& Clearings)
{
    using namespace UE::Geometry;
    using T = battle::MarchTerrain;
    const battle::MarchField Field{FMath::RoundToInt32(2. * Half.X / Cm), FMath::RoundToInt32(2. * Half.Y / Cm)};
    const auto Hill = battle::MarchHill(Terrain, Field);
    auto& Interior = Landscape.InteriorRoads;
    Interior = BuildRegimentRoadMesh(Hill ? &*Hill : nullptr, Half.X, Half.Y, VistaRoadAreas(Terrain, Field, Areas));
    auto* InnerUVs = Interior.Attributes()->PrimaryUV();
    auto* InnerNormals = Interior.Attributes()->PrimaryNormals();
    auto& Exterior = Landscape.ExteriorRoads;
    Exterior.EnableAttributes();
    Exterior.Attributes()->EnableMaterialID();
    auto* UVs = Exterior.Attributes()->PrimaryUV();
    auto* Normals = Exterior.Attributes()->PrimaryNormals();
    const auto HillAt = [&](FVector2D P)
    {
        return Hill ? Cm * battle::HillHeight(*Hill, {float(P.X / Cm), float(P.Y / Cm), 0.f}) : 0.;
    };
    const auto NormalAt = [&](FVector2D P, double Z)
    {
        constexpr double Step = 25.;
        const auto Sample = [&](FVector2D Offset) { return GroundAt(P + Offset).Get(Z); };
        const double Dx = (Sample({Step, 0.}) - Sample({-Step, 0.})) / (FMath::Abs(P.X) == Half.X ? Step : 2. * Step);
        const double Dy = (Sample({0., Step}) - Sample({0., -Step})) / (FMath::Abs(P.Y) == Half.Y ? Step : 2. * Step);
        return FVector3f(FVector(-Dx, -Dy, 1.).GetSafeNormal());
    };
    const auto AddExit = [&](bool bAlongX, double Side)
    {
        const auto Along = [&](FVector V) { return bAlongX ? V.X : V.Y; };
        const auto Across = [&](FVector V) { return bAlongX ? V.Y : V.X; };
        const auto PointAt = [&](double A, double B) { return bAlongX ? FVector2D(A, B) : FVector2D(B, A); };
        const double Edge = Side * (bAlongX ? Half.X : Half.Y);
        TArray<int32, TInlineAllocator<9>> Seam;
        for (const int32 Id : Interior.VertexIndicesItr())
            if (FMath::IsNearlyEqual(Along(Interior.GetVertex(Id)), Edge, .01) &&
                FMath::IsNearlyEqual(InnerUVs->GetElement(Id).Y, float(Edge / 1000.), .001f))
                Seam.Add(Id);
        if (Seam.IsEmpty())
            return;
        Seam.Sort([&](int32 A, int32 B) { return Across(Interior.GetVertex(A)) < Across(Interior.GetVertex(B)); });
        const double Center = Across(Interior.GetVertex(Seam[Seam.Num() / 2]));
        TArray<double, TInlineAllocator<9>> Lifts;
        for (const int32 Id : Seam)
        {
            const FVector V = Interior.GetVertex(Id);
            Lifts.Add(V.Z - HillAt(FVector2D(V)));
        }

        // Fade the last interior tangent into a gentle bend, then narrow the road into the landscape.
        double Tangent = 0., Closest = 1200.;
        for (const int32 Id : Interior.VertexIndicesItr())
        {
            const FVector V = Interior.GetVertex(Id);
            const double Gap = Side * (Edge - Along(V));
            if (Gap > .01 && Gap < Closest && InnerUVs->GetElement(Id).X == .5f &&
                FMath::Abs(Across(V) - Center) < 400.)
            {
                Closest = Gap;
                Tangent = (Center - Across(V)) / Gap;
            }
        }
        const double Reach = Terrain == T::Thermopylae ? 22000. : Terrain == T::Sekigahara ? 32500. : 27500.;
        const double Bend = 1230. * FMath::Sin(int32(Terrain) * 1.47 + Side * 2.56);
        const bool bVillageJunction = Terrain == T::Wachau && !bAlongX && Side > 0. &&
            Landscape.VillageRoads.TriangleCount() > 0;
        const FVector2D Village = ScenicVillageCenter(Terrain, Half);
        const double JunctionDepth = Village.Y - Half.Y;
        const double JunctionNear = JunctionDepth - 200., JunctionFar = JunctionDepth + 200.;
        TArray<double> Stations{0., Reach};
        if (bVillageJunction)
        {
            Stations.Add(JunctionNear);
            Stations.Add(JunctionFar);
        }
        for (double D = 155.; D < Reach; D += 155.)
            Stations.Add(D);
        // Keep the strip segmented at the exterior grid's changes of longitudinal grade.
        for (const double A : bAlongX ? XAxis : YAxis)
        {
            const double D = Side * (A - Edge);
            if (D > 0. && D < Reach)
                Stations.Add(D);
        }
        Stations.Sort();

        FBox2D Clearing(ForceInit);
        int32 Previous = INDEX_NONE;
        double LastStation = -1.;
        for (const double D : Stations)
        {
            if (D - LastStation < .01 || (bVillageJunction && D > JunctionNear && D < JunctionFar))
                continue;
            LastStation = D;
            const bool bAtVillageLane = bVillageJunction && (D == JunctionNear || D == JunctionFar);
            if (bVillageJunction && D == JunctionFar)
                Previous = INDEX_NONE; // The existing transverse lane fills this junction.
            const double Width = 1. - .82 * FMath::SmoothStep(3500., Reach, D);
            double Shift = FMath::Clamp(Tangent, -.13, .13) * 3500. * (1. - FMath::Exp(-D / 3500.)) +
                Bend * FMath::SmoothStep(0., Reach, D);
            if (bVillageJunction)
            {
                // Settle into the narrow lane west of the church before reaching its foundation.
                constexpr double ApproachBendCm = 1150.;
                const double FollowLane = FMath::SmoothStep(0., ApproachBendCm, D) *
                    (1. - FMath::SmoothStep(JunctionFar + 1150., JunctionFar + 5500., D));
                Shift = FMath::Lerp(Shift, Village.X - 375. - Center, FollowLane);
            }
            struct FRoadVertex
            {
                FVector2D Point;
                double Ground;
                double Height;
            };
            TArray<FRoadVertex, TInlineAllocator<9>> Row;
            for (int32 I = 0; I < Seam.Num(); ++I)
            {
                const FVector V = Interior.GetVertex(Seam[I]);
                FVector2D P = PointAt(Edge + Side * D, Center + (Across(V) - Center) * Width + Shift);
                TOptional<FVector> Contact;
                if (bAtVillageLane)
                {
                    Contact = VistaRoadJunctionEdge(Landscape.VillageRoads, P.X, D == JunctionNear ? 0.f : 1.f);
                    if (Contact)
                        P.Y = Contact->Y;
                }
                const auto Ground = GroundAt(P);
                if (!Ground)
                    break;
                const double LiftBlend = bVillageJunction
                    ? 1. - FMath::SmoothStep(250., 800., FMath::Abs(D - JunctionDepth)) : 0.;
                const double Height = Contact ? Contact->Z : *Ground + FMath::Lerp(Lifts[I], RegimentScenicRoadLiftCm, LiftBlend);
                Row.Add({P, *Ground, Height});
            }
            if (Row.Num() != Seam.Num())
                break;

            const int32 First = Exterior.VertexCount();
            for (int32 I = 0; I < Row.Num(); ++I)
            {
                const auto& V = Row[I];
                const auto UV = InnerUVs->GetElement(Seam[I]);
                Normals->AppendElement(NormalAt(V.Point, V.Ground));
                UVs->AppendElement({UV.X, float((bAlongX ? V.Point.X : V.Point.Y) / 1000.)});
                Exterior.AppendVertex(FVector(V.Point, V.Height));
                Clearing += V.Point;
            }
            if (Previous != INDEX_NONE)
            {
                const auto Face = [&](int32 A, int32 B, int32 C)
                {
                    if ((Side > 0.) == bAlongX)
                        Swap(B, C);
                    const int32 Id = Exterior.AppendTriangle(A, B, C);
                    Exterior.Attributes()->GetMaterialID()->SetValue(Id, 0);
                    UVs->SetTriangle(Id, {A, B, C});
                    Normals->SetTriangle(Id, {A, B, C});
                };
                for (int32 I = 0; I + 1 < Row.Num(); ++I)
                {
                    Face(Previous + I, First + I, First + I + 1);
                    Face(Previous + I, First + I + 1, Previous + I + 1);
                }
            }
            Previous = First;
        }
        if (!Clearing.bIsValid)
            return;
        Clearings.Add(Clearing.ExpandBy(1150.));

        // At the seam the original analytic height can differ slightly from the rendered triangles.
        // Match the exact exterior samples and blend that correction into the last few interior metres.
        for (const int32 Id : Interior.VertexIndicesItr())
        {
            FVector V = Interior.GetVertex(Id);
            const double Depth = Side * (Edge - Along(V));
            if (Depth < -.01 || Depth > 950. || FMath::Abs(Across(V) - Center) > 800.)
                continue;
            const FVector2D AtEdge = PointAt(Edge, Across(V));
            if (const auto Ground = GroundAt(AtEdge))
            {
                const double Blend = 1. - FMath::SmoothStep(0., 950., Depth);
                V.Z += Blend * (*Ground - HillAt(AtEdge));
                Interior.SetVertex(Id, V);
                const FVector3f Normal = FMath::Lerp(InnerNormals->GetElement(Id), NormalAt(AtEdge, *Ground), float(Blend));
                InnerNormals->SetElement(Id, Normal.GetSafeNormal());
            }
        }
    };
    for (const double Side : {-1., 1.})
    {
        AddExit(true, Side);
        if (Terrain == T::Wachau)
            AddExit(false, Side);
    }
}

void AddStockVistaOutcrops(FSurroundingLandscape& Landscape, battle::MarchTerrain Terrain, FVector2D Half,
    TFunctionRef<TOptional<double>(FVector2D)> GroundAt)
{
    using T = battle::MarchTerrain;
    const bool bRugged = Terrain == T::Thermopylae || Terrain == T::Chaeronea || Terrain == T::Dorylaeum ||
        Terrain == T::Nagashino || Terrain == T::Okehazama || Terrain == T::Sekigahara || Terrain == T::Hastings ||
        Terrain == T::Palaepaphos;
    const double Scale = (bRugged ? 1.24 : .88) * (HasWinterSurroundings(Terrain) ? .78 : 1.0);
    const int32 GroupLimit = bRugged ? 7 : 4;
    struct FClearance
    {
        FVector2D Position;
        double Radius;
    };
    TArray<FClearance> Occupied;
    for (const auto& Batch : Landscape.Groves)
        for (const auto& Tree : Batch.Instances)
            Occupied.Add({FVector2D(Tree.GetLocation()),
                FMath::Clamp(57. * Tree.GetScale3D().GetMax(), 150., 1160.)});
    for (const auto& Entry : Landscape.Scenery.Instances)
        for (const auto& Marker : Entry.Value)
            Occupied.Add({FVector2D(Marker.GetLocation()), 1380.});
    for (const auto& Batch : Landscape.Village)
        for (const auto& Marker : Batch.Instances)
            Occupied.Add({FVector2D(Marker.GetLocation()), 1350.});
    const auto IsClear = [&](FVector2D P, double Margin)
    {
        return !Occupied.ContainsByPredicate([&](const FClearance& Obstacle)
        {
            return FVector2D::DistSquared(P, Obstacle.Position) < FMath::Square(Margin + Obstacle.Radius);
        });
    };

    struct FShoulder
    {
        FVector2D Position;
        FVector2D Contour;
        double Score;
    };
    TArray<FShoulder> Shoulders;
    FRandomStream Random(83047 + 759 * int32(Terrain));
    for (int32 I = 0; I < 184; ++I)
    {
        const double Angle = Random.FRandRange(-UE_PI, UE_PI);
        const double Depth = Random.FRandRange(6200.f, 43200.f);
        const FVector2D Direction(FMath::Cos(Angle), FMath::Sin(Angle));
        const double ToBoundary = 1. / FMath::Max(FMath::Abs(Direction.X) / Half.X, FMath::Abs(Direction.Y) / Half.Y);
        const FVector2D P = Direction * (ToBoundary + Depth);
        const auto Z = GroundAt(P);
        if (!Z)
            continue;
        constexpr double Step = 420.;
        const auto W = GroundAt(P - FVector2D(Step, 0.)), E = GroundAt(P + FVector2D(Step, 0.));
        const auto S = GroundAt(P - FVector2D(0., Step)), N = GroundAt(P + FVector2D(0., Step));
        if (!W || !E || !S || !N)
            continue;
        const FVector2D Gradient((*E - *W) / (2. * Step), (*N - *S) / (2. * Step));
        const double Grade = Gradient.Size();
        if (Grade < .035 || Grade > (bRugged ? .34 : .24) || !IsClear(P, 970.))
            continue;

        // Prefer a broad shoulder over a level valley floor or a steep face.
        const double GradeScore = 1. - FMath::Abs(Grade - (bRugged ? .19 : .115)) * 3.9;
        const double DepthScore = 1. - .32 * FMath::SmoothStep(6500., 36000., Depth);
        Shoulders.Add({P, FVector2D(-Gradient.Y, Gradient.X) / Grade, GradeScore * DepthScore * Random.FRandRange(.76f, 1.16f)});
    }

    Shoulders.Sort([](const FShoulder& A, const FShoulder& B) { return A.Score > B.Score; });
    TArray<FVector2D, TInlineAllocator<7>> Groups;
    for (const auto& Shoulder : Shoulders)
    {
        const FVector2D P = Shoulder.Position;
        if (Groups.ContainsByPredicate([&](FVector2D Other) { return FVector2D::DistSquared(P, Other) < FMath::Square(7100.); }))
            continue;
        Groups.Add(P);
        const FVector2D Along = Shoulder.Contour.GetRotated(Random.FRandRange(-26.f, 26.f));
        const FVector2D Down(-Along.Y, Along.X);
        const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(Along.Y, Along.X));
        const double GroupScale = Scale * Random.FRandRange(.87f, 1.22f);
        const double Lean = Random.FRandRange(10.f, 23.f);
        const auto PlaceStone = [&](FVector2D Point, FVector Size, double Pitch, double LocalYaw, double Roll)
        {
            if (const auto Z = GroundAt(Point))
                if (IsClear(Point, Size.GetMax() * 100.))
                    Landscape.VistaBoulders.Emplace(
                        FRotator(Pitch, LocalYaw, Roll), FVector(Point, *Z - 46. * Size.Z), Size);
        };

        // Offset large tilted masses from one another, then spill smaller fragments downhill.
        PlaceStone(P, GroupScale * FVector(6.10, 3.55, 3.12), -Lean, Yaw, .67 * Lean);
        PlaceStone(P - Along * (680. * GroupScale) + Down * (166. * GroupScale),
            GroupScale * FVector(3.92, 2.64, 2.38), -.73 * Lean, Yaw - 17., -.48 * Lean);
        for (int32 Fragment = 0; Fragment < (bRugged ? 6 : 4); ++Fragment)
        {
            const FVector2D Point = P + GroupScale *
                (Along * Random.FRandRange(-1280.f, 1080.f) + Down * Random.FRandRange(330.f, 1130.f));
            const double Size = GroupScale * Random.FRandRange(.55f, 1.7f);
            PlaceStone(Point, FVector(1.39, .87, .66) * Size, Random.FRandRange(-9.f, 11.f),
                Yaw + Random.FRandRange(-55.f, 65.f), Random.FRandRange(-9.f, 9.f));
        }
        if (Groups.Num() == GroupLimit)
            break;
    }
}

FSurroundingLandscape MakeSurroundingLandscape(battle::MarchTerrain Terrain, FVector2D HalfExtent,
    const UE::Geometry::FDynamicMesh3* Core, std::span<const battle::Obstacle> Areas, bool bSurveyGround = false,
    bool bSurveyLake = false, bool bSurveyRiver = false, bool bFieldScenery = false,
    ERegimentRingMapScenery RingSite = ERegimentRingMapScenery::None, bool bUnpaintedBattlefield = true,
    bool bStockVistaMission = true, bool bPracticeField = false, const FMergonFortress* Fort = nullptr)
{
    using namespace UE::Geometry;
    using T = battle::MarchTerrain;
    const bool bStockVistaGround = UsesStockVistas(Terrain, bStockVistaMission, RingSite, bUnpaintedBattlefield);
    const bool bNarvaStockGround = Terrain == T::Narva && bStockVistaGround;
    FSurroundingLandscape Result;
    FDynamicMesh3& Mesh = Result.Ground;
    Mesh.EnableAttributes();
    Mesh.Attributes()->EnableMaterialID();
    auto* UVs = Mesh.Attributes()->PrimaryUV();
    auto* Normals = Mesh.Attributes()->PrimaryNormals();
    auto* MaterialIds = Mesh.Attributes()->GetMaterialID();

    // Reuse the rendered hill edge samples so the exterior meets the mesh at its exact elevations.
    TArray<double> InnerX, InnerY;
    TMap<FVector2D, double> Rim;
    if (Core)
    {
        for (const int32 Id : Core->VertexIndicesItr())
        {
            const FVector Vertex = Core->GetVertex(Id);
            if (FMath::Abs(Vertex.X) > HalfExtent.X || FMath::Abs(Vertex.Y) > HalfExtent.Y)
                continue;
            const bool bSideX = FMath::Abs(Vertex.X) == HalfExtent.X;
            const bool bSideY = FMath::Abs(Vertex.Y) == HalfExtent.Y;
            if (bSideX)
                InnerY.Add(Vertex.Y);
            if (bSideY)
                InnerX.Add(Vertex.X);
            if (bSideX || bSideY)
                Rim.Add(FVector2D(Vertex.X, Vertex.Y), Vertex.Z);
        }
    }
    const bool bSinena = Terrain == T::SinenaBridge;
    const bool bPairedSinena = RingSite == ERegimentRingMapScenery::PairedSinenaBridge;
    const bool bChannel = !bSurveyRiver &&
        (Terrain == T::River || Terrain == T::StirlingBridge || Terrain == T::Granicus);
    const double ChannelHalfWidth = Cm * battle::MarchCrossingBankX(Terrain);
    const bool bValley = Terrain == T::Sekigahara;
    const bool bThermopylae = Terrain == T::Thermopylae;
    const bool bCoast = bThermopylae || Terrain == T::Issus;
    FVector2D CoastAtFieldEdge(-HalfExtent.Y, -HalfExtent.Y);
    if (bThermopylae)
        for (const auto& Area : Areas)
            if (Area.feature == battle::TerrainFeature::River)
            {
                if (Cm * Area.min_x <= -HalfExtent.X + .01)
                    CoastAtFieldEdge.X = Cm * Area.max_y;
                if (Cm * Area.max_x >= HalfExtent.X - .01)
                    CoastAtFieldEdge.Y = Cm * Area.max_y;
            }
    const double ChannelSamples[] = {-ChannelHalfWidth, -ChannelHalfWidth + 90.0,
        ChannelHalfWidth - 90.0, ChannelHalfWidth};
    const double CannaeSamples[] = {-HalfExtent.Y - 1765.0, -HalfExtent.Y - 235.0};
    TConstArrayView<double> WaterXSamples, WaterYSamples;
    double EastRiverMouth[2] = {}, SouthRiverMouth[2] = {};
    if (bChannel)
        WaterXSamples = ChannelSamples;
    if (Terrain == T::Cannae)
        WaterYSamples = CannaeSamples;
    else if (Terrain == T::Narva)
    {
        for (const auto& Area : Areas)
        {
            if (Area.feature != battle::TerrainFeature::River)
                continue;
            if (Cm * Area.max_x >= HalfExtent.X - .01)
            {
                EastRiverMouth[0] = Cm * Area.min_y;
                EastRiverMouth[1] = Cm * Area.max_y;
                WaterYSamples = EastRiverMouth;
            }
            if (Cm * Area.min_y <= -HalfExtent.Y + .01)
            {
                SouthRiverMouth[0] = Cm * Area.min_x;
                SouthRiverMouth[1] = Cm * Area.max_x;
                WaterXSamples = SouthRiverMouth;
            }
        }
    }
    const FBorodinoRiver BorodinoRiver = Terrain == T::Borodino ? BorodinoExteriorRiver(HalfExtent, Areas) : FBorodinoRiver{};
    TArray<double> RiverX, RiverY;
    // Sample the floodplain between waypoints, leaving the playable boundary's vertex grid intact.
    for (int32 Section = 1; Section < BorodinoRiver.Num(); ++Section)
        for (const double Fraction : {0., .25, .50, .75})
        {
            const double X = FMath::Lerp(BorodinoRiver[Section].X, BorodinoRiver[Section - 1].X, Fraction);
            RiverX.Add(X);
            const auto Banks = BorodinoRiverBanks(BorodinoRiver, Section, X);
            for (const double Y : {Banks.X - 1800., Banks.X, .5 * (Banks.X + Banks.Y), Banks.Y, Banks.Y + 1800.})
                if (Y < -HalfExtent.Y)
                    RiverY.Add(Y);
        }
    if (!BorodinoRiver.IsEmpty())
    {
        WaterXSamples = RiverX;
        WaterYSamples = RiverY;
    }
    // Survey water is painted on this mesh. Include an extra sample beyond
    // the last wet cell so the coarse outer triangles cannot tilt the river.
    const bool bFloodplain = bSurveyRiver && Terrain == T::Hydaspes;
    const bool bKephissos = bSurveyRiver && Terrain == T::Chaeronea;
    const bool bSurveyStream = bSurveyRiver && (Terrain == T::Granicus || Terrain == T::Kalka || Terrain == T::Dorylaeum);
    constexpr double SurveyReach = 29000.; // ConfigureSurveyRiver
    const double OutletX[] = {-HalfExtent.X - SurveyReach - 2100., HalfExtent.X + SurveyReach + 2100.};
    const double FarBank[] = {HalfExtent.Y + SurveyReach + 2100.};
    if (bFloodplain || bKephissos)
        WaterXSamples = OutletX;
    if (bFloodplain)
        WaterYSamples = FarBank;
    const auto SurveyBankDistance = [=](FVector2D Point)
    {
        if (bSurveyStream)
            return FMath::Max(FMath::Abs(Point.X) - ChannelHalfWidth, FMath::Abs(Point.Y) - HalfExtent.Y * 1.86);
        // Only the two mouths and (at Hydaspes) the far shore enter the exterior.
        // Include both adjoining reaches at each mouth to allow for their bends.
        const double Across = bFloodplain ? FMath::Max(.76 * HalfExtent.Y - Point.Y,
            Point.Y - HalfExtent.Y - SurveyReach) : FMath::Abs(Point.Y + .875 * HalfExtent.Y) - .075 * HalfExtent.Y;
        return FMath::Max(Across, FMath::Abs(Point.X) - HalfExtent.X - SurveyReach);
    };
    const bool bSurveyOutlets = bFloodplain || bKephissos || bSurveyStream;
    const bool bTownSkirt = Terrain == T::EasternDaykan && !Core && bFieldScenery;
    const auto TownHill = bTownSkirt ? battle::MarchHill(Terrain, {360, 260}) : std::nullopt;
    if (bTownSkirt)
    {
        const auto Refine = [](TArray<double>& Axis, double Half)
        {
            for (int32 I = -16; I <= 16; ++I)
                Axis.Add(Half * (I / 16.));
            for (double D = 850.; D < 140000.; D += FMath::Max(900., D * .095))
            {
                Axis.Add(Half + D);
                Axis.Add(-Half - D);
            }
        };
        Refine(InnerX, HalfExtent.X);
        Refine(InnerY, HalfExtent.Y);
    }
    if (Fort)
    {
        // Add cross sections outside the playable boundary. Keep the existing
        // edge samples intact so the soil and water meet without a seam.
        constexpr double Pitch = 110.;
        for (double X = HalfExtent.X + Pitch; X < Fort->RiverBounds.Max.X + Pitch; X += Pitch)
            InnerX.Add(X);
        for (double Y = -HalfExtent.Y - Pitch; Y > Fort->RiverBounds.Min.Y - Pitch; Y -= Pitch)
            InnerY.Add(Y);
        for (double Y = HalfExtent.Y + Pitch; Y < Fort->RiverBounds.Max.Y + Pitch; Y += Pitch)
            InnerY.Add(Y);
    }
    const bool bGaugamela = Terrain == T::Gaugamela;
    if (bGaugamela)
    {
        // Add bank lips around the existing 42 m and 85 m skirt rows.
        if (InnerY.IsEmpty())
            for (int32 I = -8; I <= 8; ++I)
                InnerY.Add(HalfExtent.Y * I / 8.);
        InnerY.Add(-HalfExtent.Y - 3650.);
        InnerY.Add(-HalfExtent.Y - 9050.);
        if (InnerX.IsEmpty())
            for (int32 I = -16; I <= 16; ++I)
                InnerX.Add(HalfExtent.X * I / 16.);
    }
    constexpr double StandardOffsets[] = {1300., 4200., 8500., 15500., 27000., 48000., 90000., 160000., LandscapeReach};
    // Narva's earthworks and curved shore require a dense rim. Keep every rim and mouth
    // sample, and reduce the number of distance bands that reuse that grid outside the field.
    constexpr double NarvaOffsets[] = {1300., 4200., 15500., 48000., LandscapeReach};
    constexpr double MireOffsets[] = {310., 680., 1080., 1540., 2150., 3000., 4100., 5600., 7200.,
        9100., 11200., 13800., 17700., 23000., 30500., 48000., 90000., 160000., LandscapeReach};
    TConstArrayView<double> Offsets = StandardOffsets;
    if (bNarvaStockGround)
        Offsets = NarvaOffsets;
    if (Fort)
        Offsets = MireOffsets;
    const TArray<double> XAxis = ExteriorAxis(HalfExtent.X, MoveTemp(InnerX), WaterXSamples, Offsets);
    if (bThermopylae)
        for (const double Offset : {450., 900., 2100., 3150., 5700., 6900., 10200., 12900., 18100., 22300., 37000.})
            InnerY.Add(HalfExtent.Y + Offset);
    const TArray<double> YAxis = ExteriorAxis(HalfExtent.Y, MoveTemp(InnerY), WaterYSamples, Offsets);
    const auto CliffWeight = [HalfExtent](FVector2D Point)
    {
        const double Side = FMath::Max(0.0, FMath::Abs(Point.X) - HalfExtent.X);
        return (1.0 - FMath::SmoothStep(28000.0, 124000.0, Side)) *
            (1.0 - FMath::SmoothStep(37000.0, 169000.0, Point.Y - HalfExtent.Y));
    };

    const auto ExteriorDistance = [HalfExtent](FVector2D Point)
    {
        return FMath::Max(FMath::Abs(Point.X) - HalfExtent.X, FMath::Abs(Point.Y) - HalfExtent.Y);
    };
    const auto NarvaBankDistance = [&](FVector2D P)
    {
        constexpr double NoMouth = TNumericLimits<double>::Max();
        const auto Gap = [](double Value, TConstArrayView<double> Mouth)
        {
            return Mouth.Num() == 2 ? FMath::Max(Mouth[0] - Value, Value - Mouth[1]) : TNumericLimits<double>::Max();
        };
        return FMath::Min(P.X >= HalfExtent.X ? Gap(P.Y, WaterYSamples) : NoMouth,
            P.Y <= -HalfExtent.Y ? Gap(P.X, WaterXSamples) : NoMouth);
    };
    // Displace only the four river rows, never the seam with playable ground.
    // Interpolate the same bend as the rendered triangles for foliage exclusions.
    TArray<double> Bends;
    if (bGaugamela)
        for (double X : XAxis)
            Bends.Add(1400. * FMath::Sin(X / 10200.) + 480. * FMath::Sin(X / 3900.));
    const auto BendAt = [&](double X)
    {
        const int32 I = FMath::Clamp(Algo::UpperBound(XAxis, X) - 1, 0, XAxis.Num() - 2);
        return FMath::Lerp(Bends[I], Bends[I + 1], (X - XAxis[I]) / (XAxis[I + 1] - XAxis[I]));
    };
    const auto RowY = [&](int32 Column, int32 Row)
    {
        const double D = -YAxis[Row] - HalfExtent.Y;
        return YAxis[Row] + (bGaugamela && D >= 3649. && D <= 9051. ? Bends[Column] : 0.);
    };
    const auto IsWater = [&](FVector2D Point)
    {
        if (bGaugamela)
            return FMath::Abs(Point.Y + HalfExtent.Y + 6350. - BendAt(Point.X)) <= 2150.01;
        if (Terrain == T::Borodino)
            return BorodinoRiverBankDistance(BorodinoRiver, Point) <= 0.;
        if (bChannel)
            return FMath::Abs(Point.Y) >= HalfExtent.Y && FMath::Abs(Point.X) < ChannelHalfWidth;
        if (bThermopylae)
            return Point.Y < (Point.X < 0 ? CoastAtFieldEdge.X : CoastAtFieldEdge.Y);
        if (bCoast)
            return Point.Y < -HalfExtent.Y;
        if (Terrain == T::Cannae)
            return Point.Y < -HalfExtent.Y - 235.0 && Point.Y > -HalfExtent.Y - 1765.0;
        if (Terrain == T::Narva)
            return NarvaBankDistance(Point) <= .001;
        return false;
    };
    const auto AvoidWater = [&](FVector2D Point)
    {
        return IsWater(Point) || (bSurveyOutlets && SurveyBankDistance(Point) <= 1500.);
    };
    const bool bSnow = HasWinterSurroundings(Terrain);
    const bool bDry = HasDrySurroundings(Terrain);
    const bool bPalaepaphos = Terrain == T::Palaepaphos;
    const auto GroundHeight = [&](FVector2D Point)
    {
        const double Distance = ExteriorDistance(Point);
        if (TownHill)
            return DaykanHighlandHeight(*TownHill, Point, Distance);
        const FVector2D PlayablePoint(FMath::Clamp(Point.X, -HalfExtent.X, HalfExtent.X),
            FMath::Clamp(Point.Y, -HalfExtent.Y, HalfExtent.Y));
        const double EdgeHeight = Fort && Distance > 0. && Fort->RiverHeightCm(PlayablePoint) < 0. ?
            0. : Rim.FindRef(PlayablePoint);
        if (bGaugamela && Point.Y < -HalfExtent.Y)
        {
            if (IsWater(Point))
                return -65.;
            const double Gap = FMath::Abs(Point.Y + HalfExtent.Y + 6350. - BendAt(Point.X));
            if (Gap <= 2700.01)
                return 22.;
        }
        if (Terrain == T::Narva && IsWater(Point))
            return 0.0;
        if (Terrain == T::Cannae && Point.Y <= -HalfExtent.Y - 235.0 && Point.Y >= -HalfExtent.Y - 1765.0)
            return -42.0;
        if (bChannel && IsWater(Point))
            return -40.0;
        if (bCoast && !bThermopylae && Point.Y <= -HalfExtent.Y)
            return EdgeHeight * FMath::Exp(-Distance / 4200.0) - 30.0 * FMath::Min(1.0, Distance / 4200.0);
        const double Undulation = FMath::PerlinNoise2D(Point / 38200.0 + FVector2D(3.7, 5.8)) +
            .36 * FMath::PerlinNoise2D(Point / 12500.0 + FVector2D(19.1, -4.5));
        const double Relief = Undulation * (bDry ? 5800.0 : 8400.0);
        const double OrdinaryHeight = EdgeHeight * (1.0 - FMath::SmoothStep(0., 4200., Distance)) +
            (Relief - 240.0) * FMath::SmoothStep(1200., 40000., Distance);
        if (Fort)
        {
            const double Bed = Fort->RiverHeightCm(Point);
            const double MireHeight = RegimentMireLandscape::ExteriorHeight(Point, Distance, EdgeHeight);
            return Bed < 0. ? FMath::Min(MireHeight, Bed) : MireHeight;
        }
        if (Terrain == T::Peipus && bSurveyLake)
        {
            // The mapped lake extends beyond +Y. Leave the first 480 m level,
            // then merge into low distant shoulders without changing the dry bank.
            const double Ice = FMath::SmoothStep(-.16 * HalfExtent.Y, .12 * HalfExtent.Y, Point.Y);
            const double Shore = FMath::SmoothStep(48000., 105000., Distance);
            return FMath::Lerp(OrdinaryHeight, Shore * (710. + .34 * Relief), Ice);
        }
        if (bSurveyOutlets)
        {
            // Keep the exact inner rim even where authored terrain is not at zero.
            const double Shoulder = FMath::SmoothStep(2100., 14600., SurveyBankDistance(Point));
            return EdgeHeight * (1. - FMath::SmoothStep(0., 4200., Distance)) +
                Shoulder * (Relief - 240.) * FMath::SmoothStep(1200., 40000., Distance);
        }
        if (bThermopylae && Point.Y < 0.)
        {
            const double Sea = FMath::Lerp(EdgeHeight, -30., FMath::SmoothStep(0., 4200., Distance));
            return FMath::Lerp(Sea, OrdinaryHeight, FMath::SmoothStep(-.45 * HalfExtent.Y, 0., Point.Y));
        }
        if (bSinena)
        {
            const double Shoulder = FMath::Abs(Point.X) - ChannelHalfWidth;
            const double Setback = -Point.X - HalfExtent.X;
            const double CityRise = bPairedSinena ? 2420. * FMath::SmoothStep(1640., 8300., Setback) *
                (1. - FMath::SmoothStep(10800., 22200., Setback)) *
                (1. - FMath::SmoothStep(3800., 7600., FMath::Abs(Point.Y - RegimentSinena::ElagonCenterYCm))) : 0.;
            return FMath::Lerp(SinenaShoreHeight(Point, HalfExtent), OrdinaryHeight,
                FMath::SmoothStep(700., 2200., Shoulder) * FMath::SmoothStep(0., 2500., Distance)) + CityRise;
        }
        if (Terrain == T::Borodino && Point.X < -HalfExtent.X)
        {
            const double BankDistance = BorodinoRiverBankDistance(BorodinoRiver, Point);
            const double RiverFlat = -80. * FMath::SmoothStep(0., 8500., -HalfExtent.X - Point.X);
            return FMath::Lerp(RiverFlat, OrdinaryHeight, FMath::SmoothStep(0., 4200., BankDistance));
        }
        if (bPalaepaphos)
        {
            // Low rolling slopes rise in the distance from the playable plateau and town.
            const double Shoulder = FMath::Sin(Point.X / 28200. + Point.Y / 33700. + 1.2);
            return EdgeHeight + (720. + 2650. * Undulation + 1040. * Shoulder) *
                FMath::SmoothStep(3250., 22000., Distance);
        }
        if ((Terrain == T::Hastings || Terrain == T::Austerlitz || Terrain == T::Kawanakajima) &&
            Point.Y > HalfExtent.Y)
        {
            // The distant saddle grows out of the land surface on the far side of the battlefield.
            const double Up = Point.Y - HalfExtent.Y;
            const double Saddle = Point.X + .37 * HalfExtent.X - .22 * Up;
            const double Shoulders = 1500. * FMath::Exp(-FMath::Square((Saddle + 3500.) / 6600.)) +
                1110. * FMath::Exp(-FMath::Square((Saddle - 5100.) / 5100.));
            const double Hill = Shoulders * FMath::Exp(-FMath::Square((Up - 8300.) / 6400.));
            return OrdinaryHeight + Hill * FMath::SmoothStep(0., 3900., Up);
        }
        if (bValley && FMath::Abs(Point.Y) > HalfExtent.Y)
        {
            // Extend the side hills outside the game board while leaving the central road corridor open.
            const double Beyond = FMath::Abs(Point.Y) - HalfExtent.Y;
            const double Side = Point.Y > 0.0 ? .72 : -.63;
            const double FrontRidge = 42900.0 + 10300.0 * FMath::Sin(Point.X / 35900.0 + Side);
            const double BackRidge = 103000.0 + 11900.0 * FMath::Cos(Point.X / 43800.0 - Side);
            const double Shape = 10100.0 * FMath::Exp(-FMath::Square((Beyond - FrontRidge) / 23600.0)) +
                11700.0 * FMath::Exp(-FMath::Square((Beyond - BackRidge) / 42000.0));
            const double Fold = .81 + .19 * FMath::Cos(Point.X / 52000.0 + Side);
            return OrdinaryHeight + FMath::SmoothStep(0.0, 18500.0, Beyond) * Fold * Shape;
        }
        if (bThermopylae && Point.Y > HalfExtent.Y)
        {
            const double Up = Point.Y - HalfExtent.Y;
            const double Fold = FMath::PerlinNoise2D(FVector2D(Point.X / 9500.0, Up / 4200.0));
            const double Fissure = 1.0 - FMath::Abs(FMath::PerlinNoise2D(FVector2D(Point.X / 2100.0, Up / 8700.0)));
            const double Scarp = 11500.0 * FMath::SmoothStep(600., 10900., Up) +
                6400.0 * FMath::SmoothStep(12500., 27000., Up);
            const double Detail = (5200.0 * Fold - 2250.0 * Fissure) * FMath::SmoothStep(0., 7800., Up);
            const double Blend = CliffWeight(Point) * FMath::SmoothStep(0., 3150., Up);
            return FMath::Lerp(OrdinaryHeight, EdgeHeight + Scarp + Detail, Blend);
        }
        if (Terrain == T::Narva)
        {
            const double BankHeight = OrdinaryHeight * FMath::SmoothStep(0., 9000., NarvaBankDistance(Point));
            return bNarvaStockGround ? FMath::Lerp(EdgeHeight, BankHeight, FMath::SmoothStep(0., 4200., Distance)) : BankHeight;
        }
        return OrdinaryHeight;
    };
    const auto CellColor = [&](FVector2D Point)
    {
        const double Distance = ExteriorDistance(Point);
        if (IsWater(Point))
            return EBoardColor::DeepWater;
        if (bThermopylae && Point.Y > HalfExtent.Y && CliffWeight(Point) > .6)
        {
            const double Up = Point.Y - HalfExtent.Y;
            const double Fracture = FMath::PerlinNoise2D(FVector2D(Point.X / 3700.0, Up / 1550.0));
            const double Stratum = FMath::Sin((GroundHeight(Point) + .022 * Point.X + 630.0 * Fracture) / 780.0);
            if (Up < 1800.0 || (Up > 25500.0 && Fracture < .05))
                return EBoardColor::Scree;
            return Stratum < -.32 ? EBoardColor::RockSeam : EBoardColor::Limestone;
        }
        if (Terrain == T::Peipus && !bSurveyLake && Point.Y > HalfExtent.Y && Point.Y < HalfExtent.Y + 4500.0 &&
            FMath::Abs(Point.X) < HalfExtent.X + 4200.0)
            return EBoardColor::Ice;
        if (Fort && Distance > 15300. + 2600. * FMath::PerlinNoise2D(Point / 4700.))
            return EBoardColor::DistantField;
        if (bSurveyGround)
            return EBoardColor::Meadow;
        if (Distance < 3100.0)
            return ExteriorFieldColor(Terrain);
        const float Variation = FMath::PerlinNoise2D(Point / 9300.0 + FVector2D(9.3, 6.2));
        if (bSnow)
            return Variation > .19f ? EBoardColor::ShelteredSnow : EBoardColor::Snow;
        if (Distance > 40000.0)
            return Variation > .08f ? EBoardColor::DistantField : EBoardColor::DistantGrass;
        if (bDry)
            return Variation > .13f ? EBoardColor::Harvest : EBoardColor::Plain;
        return Variation > .18f ? EBoardColor::DryGrass : Variation < -.18f ? EBoardColor::Lawn : EBoardColor::Meadow;
    };

    TArray<int32> Vertices;
    Vertices.Init(INDEX_NONE, XAxis.Num() * YAxis.Num());
    for (int32 Row = 0; Row < YAxis.Num(); ++Row)
        for (int32 Column = 0; Column < XAxis.Num(); ++Column)
        {
            const FVector2D Point(XAxis[Column], RowY(Column, Row));
            if (ExteriorDistance(Point) >= 0.0)
            {
                const double Height = GroundHeight(Point);
                // Match TownGround's local east/-north turf coordinates, then rotate the component back
                // onto the battle axes. The height sampler below only reads Z from these vertices.
                const FVector2D Local = bTownSkirt ? FVector2D(Point.Y, -Point.X) : Point;
                Vertices[Row * XAxis.Num() + Column] = Mesh.AppendVertex(FVector(Local, Height));
                UVs->AppendElement(FVector2f(float(Point.X / 1000.0), float(Point.Y / 1000.0)));
                if (bSurveyGround)
                    Normals->AppendElement(FVector3f::UpVector);
            }
        }
    TArray<FVector> SmoothNormals;
    if (bSurveyGround)
        SmoothNormals.SetNumZeroed(Mesh.VertexCount());
    const auto AddTriangle = [&](int32 A, int32 B, int32 C, int32 Material)
    {
        const int32 Triangle = Mesh.AppendTriangle(A, C, B);
        const FVector P = Mesh.GetVertex(A);
        const FVector Normal = FVector::CrossProduct(Mesh.GetVertex(B) - P, Mesh.GetVertex(C) - P);
        UVs->SetTriangle(Triangle, FIndex3i(A, C, B));
        if (bSurveyGround)
        {
            SmoothNormals[A] += Normal;
            SmoothNormals[B] += Normal;
            SmoothNormals[C] += Normal;
            Normals->SetTriangle(Triangle, FIndex3i(A, C, B));
        }
        else
        {
            const FVector3f Flat(Normal.GetSafeNormal());
            Normals->SetTriangle(Triangle, FIndex3i(
                Normals->AppendElement(Flat), Normals->AppendElement(Flat), Normals->AppendElement(Flat)));
        }
        MaterialIds->SetValue(Triangle, Material);
    };
    for (int32 Row = 0; Row + 1 < YAxis.Num(); ++Row)
        for (int32 Column = 0; Column + 1 < XAxis.Num(); ++Column)
        {
            const FVector2D Center(.5 * (XAxis[Column] + XAxis[Column + 1]), .5 * (YAxis[Row] + YAxis[Row + 1]));
            if (ExteriorDistance(Center) < 0.0)
                continue;
            if (bSinena && FMath::Abs(Center.X) < ChannelHalfWidth - 700.)
                continue; // One water sheet covers the whole valley, including the playable crossing.
            EBoardColor Shade;
            const double South = -Center.Y - HalfExtent.Y;
            if (bGaugamela && South > 3650. && South < 9050.)
                Shade = South > 4200. && South < 8500. ? EBoardColor::DeepWater : EBoardColor::Bank;
            else
                Shade = CellColor(Center);
            const int32 Material = Result.Materials.AddUnique(Shade);
            const int32 Lower = Row * XAxis.Num() + Column;
            const int32 Upper = Lower + XAxis.Num();
            AddTriangle(Vertices[Lower], Vertices[Lower + 1], Vertices[Upper + 1], Material);
            AddTriangle(Vertices[Lower], Vertices[Upper + 1], Vertices[Upper], Material);
        }

    if (bSurveyGround)
        for (const int32 Id : Mesh.VertexIndicesItr())
            Normals->SetElement(Id, FVector3f(SmoothNormals[Id].GetSafeNormal()));

    // The same wetland geometry dresses both sides of Umbrelstadt's playable boundary.
    if (Fort)
        return Result;

    const auto SampleExteriorHeight = [&](const FVector2D& Point) -> TOptional<double>
    {
        if (ExteriorDistance(Point) < 0. || Point.X < XAxis[0] || Point.X > XAxis.Last() ||
            Point.Y < YAxis[0] || Point.Y > YAxis.Last())
            return {};
        int32 Column = FMath::Min(Algo::UpperBound(XAxis, Point.X) - 1, XAxis.Num() - 2);
        int32 Row = FMath::Min(Algo::UpperBound(YAxis, Point.Y) - 1, YAxis.Num() - 2);
        // West and south edge coordinates otherwise select the cell inside the playable hole.
        if (Point.X == -HalfExtent.X && FMath::Abs(Point.Y) <= HalfExtent.Y)
            --Column;
        if (Point.Y == -HalfExtent.Y && FMath::Abs(Point.X) <= HalfExtent.X)
            --Row;
        if (Column < 0 || Row < 0)
            return {};
        const double U = (Point.X - XAxis[Column]) / (XAxis[Column + 1] - XAxis[Column]);
        double V = (Point.Y - YAxis[Row]) / (YAxis[Row + 1] - YAxis[Row]);
        if (bGaugamela && Point.Y < -HalfExtent.Y - 1300. && Point.Y > -HalfExtent.Y - 15500.)
        {
            const auto Edge = [&](int32 R) { return FMath::Lerp(RowY(Column, R), RowY(Column + 1, R), U); };
            while (Row > 0 && Point.Y < Edge(Row)) --Row;
            while (Row + 2 < YAxis.Num() && Point.Y > Edge(Row + 1)) ++Row;
            const double Diagonal = FMath::Lerp(RowY(Column, Row), RowY(Column + 1, Row + 1), U);
            const int32 SideColumn = Point.Y <= Diagonal ? Column + 1 : Column;
            V = U + (Point.Y - Diagonal) / (RowY(SideColumn, Row + 1) - RowY(SideColumn, Row));
        }
        const int32 Lower = Row * XAxis.Num() + Column;
        const int32 Upper = Lower + XAxis.Num();
        const int32 AId = Vertices[Lower], BId = Vertices[Upper + 1];
        const int32 SideId = Vertices[U >= V ? Lower + 1 : Upper];
        if (AId == INDEX_NONE || BId == INDEX_NONE || SideId == INDEX_NONE)
            return {};
        const double A = Mesh.GetVertex(AId).Z;
        const double B = Mesh.GetVertex(BId).Z;
        const double Side = Mesh.GetVertex(SideId).Z;
        return A + (B - A) * FMath::Min(U, V) + (Side - A) * FMath::Abs(U - V);
    };
    const auto RenderedHeight = [&](const FVector2D& Point)
    {
        const auto Sample = SampleExteriorHeight(Point);
        return Sample ? Sample.GetValue() : GroundHeight(Point);
    };
    if (bTownSkirt)
    {
        DressDaykanHighlands(Result, HalfExtent, RenderedHeight);
        return Result;
    }
    const bool bStockVistas = bFieldScenery && bStockVistaGround;
    const bool bNapoleonicVistas = bStockVistas && HasNapoleonicVistas(Terrain);
    const bool bVillage = Terrain == T::Borodino || Terrain == T::Wachau;
    const FVector2D VillageCenter = ScenicVillageCenter(Terrain, HalfExtent);
    if (bVillage)
        MakeScenicVillage(Result, Terrain, HalfExtent, RenderedHeight, bNapoleonicVistas && Terrain == T::Wachau);
    TArray<FBox2D, TInlineAllocator<3>> VistaRoadClearings;
    if (bStockVistas && HasStockVistaRoads(Terrain))
        AddStockVistaRoads(Result, Terrain, HalfExtent, Areas, XAxis, YAxis, [&](FVector2D Point) -> TOptional<double>
        {
            return AvoidWater(Point) ? TOptional<double>{} : SampleExteriorHeight(Point);
        }, VistaRoadClearings);

    const auto InVistaRoadClearing = [&](FVector2D Point)
    {
        return VistaRoadClearings.ContainsByPredicate([&](const FBox2D& Road) { return Road.IsInside(Point); });
    };
    const auto MoveToVerge = [&](FVector2D Point)
    {
        for (const auto& Road : VistaRoadClearings)
        {
            if (!Road.IsInside(Point))
                continue;
            const double Gap = 590. + 270. * FMath::Sin(Point.X / 1400.);
            Point.Y = Point.Y < Road.GetCenter().Y ? Road.Min.Y - Gap : Road.Max.Y + Gap;
        }
        return Point;
    };
    std::vector<battle::Obstacle> PatayRoadAreas;
    if (Terrain == T::Patay)
    {
        const battle::MarchField Field{float(2. * HalfExtent.X / Cm), float(2. * HalfExtent.Y / Cm)};
        const auto PatayHill = battle::MarchHill(Terrain, Field);
        for (auto Area : Areas)
        {
            if (Area.feature != battle::TerrainFeature::Road)
                continue;
            const bool bAlongX = Area.max_x - Area.min_x >= Area.max_y - Area.min_y;
            // Keep the west approach and both arms of the cross-track visible beyond the playable field.
            if (bAlongX && Area.min_x < -.5f * Field.HalfWidth())
                Area.min_x = -1.60f * Field.HalfWidth();
            if (!bAlongX && Area.min_y < -.5f * Field.HalfHeight())
                Area.min_y = -1.60f * Field.HalfHeight();
            if (!bAlongX && Area.max_y > .5f * Field.HalfHeight())
                Area.max_y = 1.60f * Field.HalfHeight();
            PatayRoadAreas.push_back(Area);
        }

        auto& Roads = Result.ExteriorRoads;
        Roads = BuildRegimentRoadMesh(nullptr, 1.64 * HalfExtent.X, 1.64 * HalfExtent.Y, PatayRoadAreas);
        const auto RoadGround = [&](FVector2D Point)
        {
            if (ExteriorDistance(Point) >= 0.0)
                return RenderedHeight(Point);
            return PatayHill ? Cm * battle::HillHeight(*PatayHill, {float(Point.X / Cm), float(Point.Y / Cm), 0.f}) : 0.;
        };
        auto* RoadNormals = Roads.Attributes()->PrimaryNormals();
        for (const int32 Id : Roads.VertexIndicesItr())
        {
            FVector Vertex = Roads.GetVertex(Id);
            const FVector2D Point(Vertex.X, Vertex.Y);
            Vertex.Z += RoadGround(Point);
            Roads.SetVertex(Id, Vertex);
            const double SlopeX = (RoadGround(Point + FVector2D(25, 0)) - RoadGround(Point - FVector2D(25, 0))) / 50.;
            const double SlopeY = (RoadGround(Point + FVector2D(0, 25)) - RoadGround(Point - FVector2D(0, 25))) / 50.;
            RoadNormals->SetElement(Id, FVector3f(FVector(-SlopeX, -SlopeY, 1.).GetSafeNormal()));
        }
    }
    const auto ClearWater = [&](auto& Clearings)
    {
        for (const auto& Area : Areas)
        {
            if (Area.feature != battle::TerrainFeature::River && Area.feature != battle::TerrainFeature::Ford)
                continue;
            FBox2D Water({Cm * Area.min_x, Cm * Area.min_y}, {Cm * Area.max_x, Cm * Area.max_y});
            // Project the surveyed mouths into the exterior, including room for banks and reeds.
            if (Water.Min.X <= -HalfExtent.X + .1) Water.Min.X -= SurveyReach;
            if (Water.Max.X >= HalfExtent.X - .1) Water.Max.X += SurveyReach;
            if (Water.Min.Y <= -HalfExtent.Y + .1) Water.Min.Y -= SurveyReach;
            if (Water.Max.Y >= HalfExtent.Y - .1) Water.Max.Y += SurveyReach;
            Clearings.Add(Water.ExpandBy(1500.));
        }
    };
    const auto DressOutcrops = [&]
    {
        auto Clearings = HorizonRoadCorridors(Areas, HalfExtent);
        Clearings.Append(VistaRoadClearings);
        for (const auto& Road : PatayRoadAreas)
            Clearings.Add(FBox2D({Cm * Road.min_x, Cm * Road.min_y}, {Cm * Road.max_x, Cm * Road.max_y}).ExpandBy(1150.));
        ClearWater(Clearings);
        AddStockVistaOutcrops(Result, Terrain, HalfExtent, [&](FVector2D Point) -> TOptional<double>
        {
            const double Distance = ExteriorDistance(Point);
            if (Distance < 3000. || AvoidWater(Point) ||
                (Terrain == T::Narva && NarvaBankDistance(Point) < 1600.) ||
                (Terrain == T::Lesnaya && FMath::Abs(Point.X) < RiverHalfWidth + 1500.) ||
                (bSurveyLake && Point.Y > HalfExtent.Y * .18 - 850.) ||
                (bSnow && CellColor(Point) == EBoardColor::Ice) ||
                (bThermopylae && (Point.Y < -.12 * HalfExtent.Y || CellColor(Point) == EBoardColor::RockSeam ||
                    CellColor(Point) == EBoardColor::Limestone)) ||
                (bPalaepaphos && Point.X > HalfExtent.X - 6700. && Point.X < HalfExtent.X + 11500. &&
                    Point.Y < HalfExtent.Y + 8200. && Point.Y > -8700.) ||
                Clearings.ContainsByPredicate([&](const FBox2D& Clearing) { return Clearing.IsInside(Point); }))
                return {};
            return SampleExteriorHeight(Point);
        });
    };
    if (bPairedSinena)
    {
        FRegimentScenicTrack Approach{{}, 610.};
        const double RoadRun = HalfExtent.X - Cm * battle::SinenaBridgeHalfLength - 240.;
        const double StartY = SinenaRoadBend(-1., RoadRun);
        constexpr int32 Stations = 44;
        for (int32 Index = 0; Index < Stations; ++Index)
        {
            const double Distance = FMath::Lerp(-78., RegimentSinena::ElagonGateSetbackCm - 170.,
                double(Index) / (Stations - 1));
            Approach.Stations.Add({-HalfExtent.X - Distance, FMath::Lerp(StartY, RegimentSinena::ElagonGateYCm,
                FMath::SmoothStep(0., RegimentSinena::ElagonGateSetbackCm - 680., Distance))});
        }
        auto& Road = Result.ExteriorRoads;
        Road = BuildRegimentScenicTrackMesh(nullptr, MakeArrayView(&Approach, 1));
        const auto GroundAt = [&](FVector2D P)
        {
            return P.X > -HalfExtent.X ? SinenaShoreHeight(P, HalfExtent) : RenderedHeight(P);
        };
        auto* RoadNormals = Road.Attributes()->PrimaryNormals();
        for (const int32 Id : Road.VertexIndicesItr())
        {
            FVector Vertex = Road.GetVertex(Id);
            const FVector2D P(Vertex.X, Vertex.Y);
            Vertex.Z = GroundAt(P) + 4.;
            Road.SetVertex(Id, Vertex);
            const double Dx = (GroundAt(P + FVector2D(20., 0.)) - GroundAt(P - FVector2D(20., 0.))) / 40.;
            const double Dy = (GroundAt(P + FVector2D(0., 20.)) - GroundAt(P - FVector2D(0., 20.))) / 40.;
            RoadNormals->SetElement(Id, FVector3f(FVector(-Dx, -Dy, 1.).GetSafeNormal()));
        }
    }
    if (bFieldScenery)
    {
        const bool bSaltFlat = RingSite == ERegimentRingMapScenery::SaltPillars;
        const auto IsSceneryWater = [&](const FVector2D& Point)
        {
            return IsWater(Point) || (Fort && Fort->RiverHeightCm(Point) < -100.) ||
                (bPairedSinena && SinenaShoreHeight(Point, HalfExtent) <= SinenaWaterZ + 36.);
        };
        if (!bSaltFlat && !bPracticeField)
            Result.Scenery.Horizon(Terrain, HalfExtent, RenderedHeight, IsSceneryWater);
        AddRegimentRingExteriorScenery(Result.Scenery, RingSite, HalfExtent, RenderedHeight);
        if (RingSite == ERegimentRingMapScenery::None)
        {
            RegimentAncientKit::DressHorizon(Result.Scenery, Terrain, HalfExtent, RenderedHeight);
            RegimentMedievalKit::DressHorizon(Result.Scenery, Terrain, HalfExtent, RenderedHeight, bUnpaintedBattlefield);
        }
        const auto ForestHeight = [&](FVector2D Point) -> TOptional<double>
        {
            if (IsSceneryWater(Point) || AvoidWater(Point) || (bSurveyLake && Point.Y > HalfExtent.Y * .18 - 850.) ||
                (bSnow && CellColor(Point) == EBoardColor::Ice))
                return {};
            return SampleExteriorHeight(Point);
        };
        auto Roads = HorizonRoadCorridors(Areas, HalfExtent);
        Roads.Append(VistaRoadClearings);
        if (!bSaltFlat)
            AddHorizonForest(Result.Groves, Terrain, HalfExtent, Roads, ForestHeight);
        if (RingSite == ERegimentRingMapScenery::None && bUnpaintedBattlefield && HasStockVistaTerrain(Terrain))
        {
            auto Clearings = Roads;
            for (const auto& Area : PatayRoadAreas)
                Clearings.Add(FBox2D({Cm * Area.min_x, Cm * Area.min_y}, {Cm * Area.max_x, Cm * Area.max_y}).ExpandBy(850.));
            ClearWater(Clearings);
            TArray<FVector2D, TInlineAllocator<48>> Landmarks;
            for (const auto& Entry : Result.Scenery.Instances)
                for (const auto& Instance : Entry.Value)
                    Landmarks.Emplace(Instance.GetLocation());

            const bool bCrossing = battle::MarchHasWaterCrossings(Terrain);
            AddStockHorizonWoods(Result.Groves, Terrain, HalfExtent, [&](FVector2D Point) -> TOptional<double>
            {
                const FVector2D VillageOffset = Point - VillageCenter;
                if ((bCrossing && FMath::Abs(Point.Y) >= HalfExtent.Y && FMath::Abs(Point.X) < ChannelHalfWidth + 1500.) ||
                    (Terrain == T::Borodino && BorodinoRiverBankDistance(BorodinoRiver, Point) < 1200.) ||
                    (bVillage && FMath::Abs(VillageOffset.X) < 6200. && FMath::Abs(VillageOffset.Y) < 4200.) ||
                    (bPalaepaphos && Point.X > HalfExtent.X - 6700. && Point.X < HalfExtent.X + 9500. &&
                        Point.Y < HalfExtent.Y + 5800. && Point.Y > -7300.) ||
                    Clearings.ContainsByPredicate([&](const FBox2D& Clearing) { return Clearing.IsInside(Point); }) ||
                    Landmarks.ContainsByPredicate([&](FVector2D Pivot)
                        { return FVector2D::DistSquared(Pivot, Point) < FMath::Square(2100.); }))
                    return {};
                const auto Ground = ForestHeight(Point);
                if (Ground && bThermopylae && Point.Y > HalfExtent.Y)
                {
                    // Keep the scarp exposed while allowing sparse trees on the shelves above it.
                    constexpr double Step = 400.;
                    const double RiseX = RenderedHeight(Point + FVector2D(Step, 0.)) -
                        RenderedHeight(Point - FVector2D(Step, 0.));
                    const double RiseY = RenderedHeight(Point + FVector2D(0., Step)) -
                        RenderedHeight(Point - FVector2D(0., Step));
                    if (FMath::Square(RiseX) + FMath::Square(RiseY) > FMath::Square(2. * Step * .55))
                        return {};
                }
                return Ground;
            });
        }
    }
    else
        Result.Landmarks = MakeExteriorLandmark(Terrain, HalfExtent, RenderedHeight);
    if (bGaugamela && bFieldScenery)
    {
        // Put clustered crowns against the near skyline. The higher, outer bank
        // leaves gaps in the view of the water from the ranks.
        FRandomStream Grove(331);
        const auto Plant = [&](FVector2D P)
        {
            if (IsWater(P) || ExteriorDistance(P) < 2100.)
                return;
            const double Height = Grove.FRandRange(680.f, 1320.f);
            const double Width = Height * Grove.FRandRange(.65f, .98f);
            AddShape(Result.Groves, EShape::HorizonBroadleaf,
                Grove.FRand() < .30f ? EBoardColor::PineLight : EBoardColor::Pine,
                FVector(P, RenderedHeight(P) - 16.), {Width, Width * .86, Height},
                FRotator(0., Grove.FRandRange(-180.f, 180.f), 0.), false);
        };
        for (int32 Stand = -7; Stand <= 7; ++Stand)
        {
            const double X = Stand * 8050. + Grove.FRandRange(-2100.f, 2100.f);
            const int32 Count = Grove.RandRange(13, 30);
            for (int32 Tree = 0; Tree < Count; ++Tree)
            {
                const double Along = X + Grove.FRandRange(-3000.f, 3000.f);
                const double Gap = Grove.FRandRange(650.f, 3600.f);
                Plant({Along, -HalfExtent.Y - 8500. + BendAt(Along) - Gap});
            }
        }
        for (double Side : {-1., 1.})
            for (int32 Stand = -3; Stand <= 3; ++Stand)
            {
                const double Back = Grove.FRandRange(5200.f, 17500.f);
                const double Y = Stand * HalfExtent.Y / 3. + Grove.FRandRange(-2400.f, 2400.f);
                for (int32 Tree = 0; Tree < 19; ++Tree)
                    Plant({Side * (HalfExtent.X + Back + Grove.FRandRange(-2100.f, 2100.f)),
                        Y + Grove.FRandRange(-3500.f, 3500.f)});
            }
    }
    if (bPalaepaphos)
    {
        AddPalaepaphosArchitecture(Result.Village, BuildPalaepaphosExteriorSettlement(HalfExtent, RenderedHeight));
        if (bFieldScenery)
            AddPalaepaphosDressing(Result.Scenery,
                {FMath::RoundToInt32(2. * HalfExtent.X / Cm), FMath::RoundToInt32(2. * HalfExtent.Y / Cm)},
                Areas, RenderedHeight, true);
        FRandomStream Garden(4531);
        const FVector2D CourtyardTrees[] = {{HalfExtent.X + 717., 1401.},
            {HalfExtent.X + 1172., -1534.}, HalfExtent + FVector2D(-297., 2078.)};
        for (const FVector2D Point : CourtyardTrees)
            AddTree(Result.Village, Garden, FVector(Point, RenderedHeight(Point) - 6.),
                Garden.FRandRange(222.f, 273.f), false, false, true);
        FRandomStream Cyprus(23139);
        // Sparse irregular stands leave the Marchello ridge and the settlement visible.
        const FVector2D GroveCenters[] = {
            {-HalfExtent.X - 7200., -.65 * HalfExtent.Y},
            {-HalfExtent.X - 4200., HalfExtent.Y + 6700.},
            {-.18 * HalfExtent.X, HalfExtent.Y + 4600.},
            {HalfExtent.X + 8600., HalfExtent.Y + 7600.},
            {HalfExtent.X + 11400., -.34 * HalfExtent.Y},
            {.25 * HalfExtent.X, -HalfExtent.Y - 5600.},
            {-.35 * HalfExtent.X, -HalfExtent.Y - 8300.},
            {HalfExtent.X + 23900., -HalfExtent.Y - 12500.},
            {HalfExtent.X + 21900., HalfExtent.Y + 8600.},
        };
        const auto PlantGrove = [&](const FVector2D& Center, float Reach, float Width,
                                    int32 MinCount, int32 MaxCount, float MinHeight, float MaxHeight)
        {
            const double Angle = Cyprus.FRandRange(-UE_PI, UE_PI);
            const FVector2D Axis(FMath::Cos(Angle), FMath::Sin(Angle));
            const FVector2D Across(-Axis.Y, Axis.X);
            const int32 Count = Cyprus.RandRange(MinCount, MaxCount);
            for (int32 Index = 0; Index < Count; ++Index)
            {
                const FVector2D Point = Center + Axis * Cyprus.FRandRange(-Reach, Reach) +
                    Across * Cyprus.FRandRange(-Width, Width);
                const auto TreeGround = SampleExteriorHeight(Point);
                if (!TreeGround)
                    continue;
                AddTree(Result.Groves, Cyprus, FVector(Point, TreeGround.GetValue() - 16.),
                    Cyprus.FRandRange(MinHeight, MaxHeight), false, false, true);
                if (!bFieldScenery || ExteriorDistance(Point) > 16000.)
                    continue;
                const FVector2D Shrub = Point + Axis * Cyprus.FRandRange(240.f, 520.f) + Across * 155.;
                if (const auto ShrubGround = SampleExteriorHeight(Shrub))
                    Result.Scenery.PlaceDecoration(Index % 3 ? TEXT("DryThorn") : TEXT("ShaleChips"),
                        FVector(Shrub, ShrubGround.GetValue() - 4.),
                        Cyprus.FRandRange(-180.f, 180.f), FVector(Cyprus.FRandRange(.62f, 1.18f)));
            }
        };
        for (const FVector2D Center : GroveCenters)
            PlantGrove(Center, 2100.f, 840.f, 4, 8, 310.f, 535.f);

        // Shorter stands frame the plateau and rear district. Keep the low ground
        // around the gates, the open east street and the built-up plots clear.
        const FVector2D FoothillGroves[] = {
            {-.76 * HalfExtent.X, HalfExtent.Y + 2230.},
            { .38 * HalfExtent.X, HalfExtent.Y + 5290.},
            { HalfExtent.X + 5620., HalfExtent.Y + 1930.},
            { HalfExtent.X + 5960., -HalfExtent.Y - 910.},
            { .52 * HalfExtent.X, -HalfExtent.Y - 2060.},
            {-.44 * HalfExtent.X, -HalfExtent.Y - 3200.},
            {-HalfExtent.X - 3200., .66 * HalfExtent.Y},
        };
        for (const FVector2D Center : FoothillGroves)
            PlantGrove(Center, 1160.f, 660.f, 6, 8, 245.f, 407.f);
        if (bStockVistas)
            DressOutcrops();
        return Result;
    }

    TArray<FVector2D, TInlineAllocator<24>> LandmarkPivots;
    for (const auto& Entry : Result.Scenery.Instances)
        for (const FTransform& Instance : Entry.Value)
            LandmarkPivots.Emplace(Instance.GetLocation());

    const bool bConifers = bSnow || Terrain == T::Sekigahara || Terrain == T::Nagashino || Terrain == T::Kawanakajima;
    const int32 NumberOfGroves = Terrain == T::Gaugamela ? 29 : bDry ? 12 : bValley ? 20 : 23;
    FRandomStream Random(21479 + int32(Terrain));
    for (int32 Index = 0; Index < NumberOfGroves; ++Index)
    {
        const double Angle = (Index + Random.FRandRange(.1f, .9f)) * (2.0 * UE_DOUBLE_PI / NumberOfGroves);
        const double Radius = Random.FRandRange(7400.0f, 49000.0f);
        FVector2D Center(FMath::Cos(Angle) * (HalfExtent.X + Radius),
            FMath::Sin(Angle) * (HalfExtent.Y + Radius));
        if (bValley)
        {
            const int32 PerSlope = NumberOfGroves / 2;
            const double Along = (Index % PerSlope + Random.FRandRange(.12f, .88f)) / PerSlope;
            const double Side = Index < PerSlope ? -1.0 : 1.0;
            Center.X = (2.0 * Along - 1.0) * (HalfExtent.X + 29800.0);
            Center.Y = Side * (HalfExtent.Y + Random.FRandRange(6400.f, 53200.f));
        }
        for (int32 Tree = 0; Tree < 7; ++Tree)
        {
            const float SpreadX = bValley ? 4300.f : 1700.f;
            const float SpreadY = bValley ? 2840.f : 1350.f;
            const FVector2D Candidate = Center + FVector2D(Random.FRandRange(-SpreadX, SpreadX),
                Random.FRandRange(-SpreadY, SpreadY));
            const double Distance = ExteriorDistance(Candidate);
            const auto VillageOffset = Candidate - VillageCenter;
            if (bVillage && FMath::Abs(VillageOffset.X) < 4550.0 && FMath::Abs(VillageOffset.Y) < 2450.0)
                continue;
            if (Distance < 2200.0 || AvoidWater(Candidate) || (bSnow && CellColor(Candidate) == EBoardColor::Ice) ||
                (bSurveyLake && Candidate.Y > HalfExtent.Y * .18) || (bNapoleonicVistas && InVistaRoadClearing(Candidate)))
                continue;
            const FVector2D Point = MoveToVerge(Candidate);
            if (Terrain == T::Poltava && Point != Candidate &&
                (AvoidWater(Point) || LandmarkPivots.ContainsByPredicate([&](FVector2D Pivot)
                    { return FVector2D::DistSquared(Pivot, Point) < FMath::Square(2200.); })))
                continue;
            const double Height = Random.FRandRange(410.f, 830.f);
            const double Crown = Height * Random.FRandRange(.53f, .72f);
            const double Root = RenderedHeight(Point);
            if (bFieldScenery && !bSnow && !bConifers && Distance < 28000.)
            {
                if (Tree % 2 == 0)
                    Result.Scenery.Place(Tree % 3 ? TEXT("WoodEdgeSparse") : TEXT("WoodEdgeDense"),
                                         FVector(Point, Root - 10.), Angle * 180. / UE_DOUBLE_PI + 17. * Tree,
                                         FVector(Height / 530.));
                continue;
            }
            const EBoardColor Color = bSnow ? EBoardColor::WinterTrees :
                Distance > 21000.0 ? EBoardColor::DistantTrees : (Tree % 3 == 0 ? EBoardColor::PineLight : EBoardColor::Pine);
            const auto CrownShape = bConifers || (Terrain == T::Borodino && Tree == 4) ? EShape::Cone
                : Terrain == T::Borodino ? EShape::Canopy : EShape::Sphere;
            if (Terrain == T::Borodino && Distance < 19000.0)
            {
                AddTree(Result.Groves, Random, {Point.X, Point.Y, Root}, Height, CrownShape == EShape::Cone,
                    CrownShape == EShape::Cone, true);
                continue;
            }
            AddShape(Result.Groves, CrownShape, Color,
                {Point.X, Point.Y, Root + Height * .34}, {Crown, Crown * Random.FRandRange(.70f, 1.0f), Height * 1.04},
                FRotator(Random.FRandRange(-9.f, 9.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-7.f, 7.f)));
        }
    }
    if (!bFieldScenery)
        return Result;

    // Keep the approaches and distant horizon open, with small copses between the near landmarks.
    const FVector2D CopseCenters[] = {
        {-.76 * HalfExtent.X, -HalfExtent.Y - 3650.}, {.26 * HalfExtent.X, -HalfExtent.Y - 10500.},
        {.74 * HalfExtent.X, -HalfExtent.Y - 4250.}, {-.79 * HalfExtent.X, HalfExtent.Y + 7100.},
        {.67 * HalfExtent.X, HalfExtent.Y + 4650.}, {-HalfExtent.X - 6300., -.58 * HalfExtent.Y},
        {HalfExtent.X + 7900., -.68 * HalfExtent.Y}, {HalfExtent.X + 10300., .67 * HalfExtent.Y},
    };
    TArray<FBox2D, TInlineAllocator<12>> EdgeCorridors;
    for (const auto& Area : Areas)
    {
        using F = battle::TerrainFeature;
        if (Area.feature != F::River && Area.feature != F::Ford && Area.feature != F::Road)
            continue;
        FBox2D Corridor({Cm * Area.min_x, Cm * Area.min_y}, {Cm * Area.max_x, Cm * Area.max_y});
        if (Corridor.Min.X <= -HalfExtent.X + .1) Corridor.Min.X -= 14000.;
        if (Corridor.Min.Y <= -HalfExtent.Y + .1) Corridor.Min.Y -= 14000.;
        if (Corridor.Max.X >= HalfExtent.X - .1) Corridor.Max.X += 14000.;
        if (Corridor.Max.Y >= HalfExtent.Y - .1) Corridor.Max.Y += 14000.;
        EdgeCorridors.Add(Corridor.ExpandBy(850.));
    }
    const auto CopseGround = [&](FVector2D Point) -> TOptional<double>
    {
        const auto VillageOffset = Point - VillageCenter;
        if (ExteriorDistance(Point) < 2200. || AvoidWater(Point) ||
            (bSurveyLake && Point.Y > HalfExtent.Y * .18 - 850.) ||
            (bSnow && CellColor(Point) == EBoardColor::Ice) ||
            (battle::MarchHasWaterCrossings(Terrain) && FMath::Abs(Point.Y) >= HalfExtent.Y &&
                FMath::Abs(Point.X) < ChannelHalfWidth + 850.) ||
            (bVillage && FMath::Abs(VillageOffset.X) < 5400. && FMath::Abs(VillageOffset.Y) < 3550.) ||
            (bNapoleonicVistas && InVistaRoadClearing(Point)) ||
            EdgeCorridors.ContainsByPredicate([&](const FBox2D& Corridor) { return Corridor.IsInside(Point); }) ||
            LandmarkPivots.ContainsByPredicate([&](FVector2D Pivot) { return (Point - Pivot).SizeSquared() < FMath::Square(2200.); }))
            return {};
        return SampleExteriorHeight(Point);
    };
    const bool bCopseConifers = bConifers || Terrain == T::Mikatagahara || Terrain == T::Okehazama;
    const FName Shrub = bDry ? TEXT("DryThorn") : TEXT("HazelShrub");
    const FName Stone = bDry ? TEXT("ShaleChips") : TEXT("FieldBoulder");
    FRandomStream Copses(40291 + int32(Terrain));
    for (const FVector2D Anchor : CopseCenters)
    {
        const FVector2D Center = Anchor + FVector2D(Copses.FRandRange(-880.f, 880.f), Copses.FRandRange(-810.f, 810.f));
        if (!CopseGround(Center))
            continue;
        const int32 Trees = bCopseConifers ? 3 : bDry ? 2 : 1;
        for (int32 Index = 0; Index < Trees; ++Index)
        {
            const FVector2D Candidate = Center + FVector2D((Index - (Trees - 1) * .5) * 570. + Copses.FRandRange(-155.f, 155.f),
                Copses.FRandRange(-460.f, 460.f));
            if (!CopseGround(Candidate))
                continue;
            const FVector2D Point = MoveToVerge(Candidate);
            if (Terrain == T::Poltava && Point != Candidate && !CopseGround(Point))
                continue;
            const double Ground = RenderedHeight(Point);
            const double Height = Copses.FRandRange(420.f, 705.f);
            const double Yaw = Copses.FRandRange(-180.f, 180.f);
            if (bCopseConifers)
                AddShape(Result.Groves, EShape::Cone, bSnow ? EBoardColor::WinterTrees : EBoardColor::Pine,
                    FVector(Point, Ground + .38 * Height), {Height * .55, Height * .49, Height}, FRotator(2., Yaw, -3.));
            else if (bDry)
                AddTree(Result.Groves, Copses, FVector(Point, Ground - 10.), .75 * Height, false, false, true);
            else
                Result.Scenery.PlaceDecoration(TEXT("WoodEdgeSparse"), FVector(Point, Ground - 14.), Yaw,
                    FVector(Height / 500.));
        }

        const FVector2D Inward = -Center.GetSafeNormal();
        const FVector2D Along(-Inward.Y, Inward.X);
        const auto Understory = [&](FName Model, FVector2D Candidate, double Scale)
        {
            if (CopseGround(Candidate))
            {
                const FVector2D Point = MoveToVerge(Candidate);
                if (Terrain == T::Poltava && Point != Candidate && !CopseGround(Point))
                    return;
                Result.Scenery.PlaceDecoration(Model, FVector(Point, RenderedHeight(Point) - 8.),
                    Copses.FRandRange(-180.f, 180.f), FVector(Scale));
            }
        };
        if (!bSnow)
        {
            Understory(Shrub, Center + Inward * 550. + Along * 315., Copses.FRandRange(1.05f, 1.65f));
            if (!bDry)
                Understory(Shrub, Center + Inward * 460. - Along * 380., Copses.FRandRange(.85f, 1.32f));
        }
        Understory(Stone, Center + Inward * 925. - Along * 205.,
            bDry ? Copses.FRandRange(1.5f, 2.45f) : Copses.FRandRange(.75f, 1.28f));
    }
    if (bStockVistas)
        DressOutcrops();
    return Result;
}

bool IsStockBattleMap(const UWorld& World)
{
    if (!World.PersistentLevel)
        return false;
    return UWorld::StripPIEPrefixFromPackageName(World.PersistentLevel->GetOutermost()->GetName(),
        World.StreamingLevelsPrefix) == TEXT("/Game/Battle/Maps/RegimentField");
}

void ConfigureLandscapePrimitive(UPrimitiveComponent& Component)
{
    Component.SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Component.SetCanEverAffectNavigation(false);
    Component.SetCastShadow(false);
    Component.SetAffectDistanceFieldLighting(false);
    Component.SetAffectDynamicIndirectLighting(false);
    Component.SetVisibleInRayTracing(false);
    Component.SetReceivesDecals(false);
}

struct FRegimentSkyProfile
{
    FLinearColor Zenith;
    FLinearColor Horizon;
    FLinearColor CloudShade;
    FLinearColor CloudLight;
    FLinearColor SunGlow;
    FLinearColor CloudLayout;
    float SunPitch;
    float Temperature;
    float SunYawOffset = 0.f;
    float DirectIntensity = 8.f;
    float AmbientIntensity = 1.38f;
    float SourceAngle = 1.4f;
    float CloudShadowBaseStrength = .28f;
};

// Mean coverage of the mip-2 cloud mask after the light function's smoothstep, rounded from .2695.
constexpr float MeanProjectedCloudCoverage = .27f;
constexpr float CloudShadowContrast = 2.f;

const FRegimentSkyProfile& SkyProfileFor(battle::MarchTerrain Terrain)
{
    using T = battle::MarchTerrain;
    static constexpr FRegimentSkyProfile Temperate{
        {.073f, .24f, .53f}, {.46f, .63f, .78f}, {.38f, .47f, .61f}, {.96f, .99f, 1.06f},
        {.31f, .22f, .11f}, {.42f, .86f, .44f, .53f}, -49.f, 6150.f };
    static constexpr FRegimentSkyProfile Dry{
        {.035f, .20f, .57f}, {.58f, .69f, .71f}, {.51f, .46f, .41f}, {1.04f, .96f, .79f},
        {.48f, .29f, .10f}, {.49f, .72f, .12f, .37f}, -63.f, 5550.f, 0.f, 8.5f, 1.24f, 1.1f, .23f };
    static constexpr FRegimentSkyProfile Winter{
        {.16f, .24f, .36f}, {.49f, .57f, .67f}, {.28f, .35f, .48f}, {.76f, .82f, .91f},
        {.15f, .17f, .22f}, {.26f, .94f, .68f, .46f}, -32.f, 7200.f, 0.f, 7.2f, 1.50f, 1.8f, .24f };
    static constexpr FRegimentSkyProfile Amber{
        {.11f, .16f, .43f}, {.98f, .48f, .28f}, {.30f, .25f, .43f}, {1.04f, .68f, .48f},
        {.82f, .39f, .12f}, {.37f, .82f, .33f, .83f}, -18.f, 4750.f, 180.f };
    static constexpr FRegimentSkyProfile Harvest{
        {.12f, .24f, .49f}, {.59f, .65f, .73f}, {.42f, .45f, .55f}, {.94f, .96f, 1.04f},
        {.49f, .29f, .13f}, {.33f, .81f, .51f, .68f}, -26.f, 5100.f, 23.f, 8.1f, 1.70f, 2.4f, .27f };
    static constexpr FRegimentSkyProfile Valley{
        {.21f, .34f, .49f}, {.57f, .69f, .73f}, {.42f, .52f, .62f}, {.86f, .92f, .96f},
        {.21f, .21f, .17f}, {.29f, .90f, .37f, .76f}, -54.f, 6750.f, -17.f, 5.7f, 1.95f, 3.7f, .22f };
    static constexpr FRegimentSkyProfile Wachau{
        {.085f, .22f, .46f}, {.58f, .65f, .74f}, {.42f, .47f, .53f}, {.94f, .94f, .91f},
        {.40f, .28f, .16f}, {.40f, .83f, .28f, .60f}, -39.f, 5800.f, 29.f, 7.6f, 1.60f, 1.9f, .32f };
    static constexpr FRegimentSkyProfile Alesia{
        {.09f, .26f, .53f}, {.48f, .67f, .77f}, {.40f, .49f, .57f}, {.92f, .96f, 1.f},
        {.34f, .28f, .16f}, {.37f, .90f, .33f, .62f}, -42.f, 6050.f, -28.f, 7.65f, 1.66f, 1.75f };
    static constexpr FRegimentSkyProfile Cyprus{
        {.057f, .26f, .57f}, {.54f, .66f, .76f}, {.49f, .53f, .57f}, {1.02f, .98f, .91f},
        {.40f, .30f, .17f}, {.42f, .78f, .085f, .32f}, -36.f, 5900.f, 22.f, 6.05f, 1.62f, 1.4f, .08f };
    static constexpr FRegimentSkyProfile Monsoon{
        {.14f, .29f, .39f}, {.50f, .64f, .65f}, {.31f, .41f, .47f}, {.86f, .92f, .91f},
        {.29f, .26f, .17f}, {.28f, .91f, .53f, .77f}, -47.f, 6650.f, 19.f, 6.35f, 1.91f, 3.1f, .24f };
    static constexpr FRegimentSkyProfile Hellespont{
        {.061f, .23f, .51f}, {.57f, .69f, .74f}, {.37f, .45f, .56f}, {1.f, .96f, .86f},
        {.51f, .31f, .16f}, {.37f, .82f, .30f, .58f}, -33.f, 5650.f, -34.f, 7.9f, 1.56f, 1.6f, .24f };
    static constexpr FRegimentSkyProfile Stubble{
        {.086f, .26f, .58f}, {.68f, .70f, .68f}, {.48f, .47f, .53f}, {1.f, .95f, .83f},
        {.51f, .31f, .11f}, {.46f, .79f, .21f, .42f}, -39.f, 5400.f, 27.f, 8.f, 1.49f, 1.65f, .20f };
    static constexpr FRegimentSkyProfile Daykan{
        {.073f, .24f, .53f}, {.46f, .63f, .78f}, {.38f, .47f, .61f}, {.96f, .99f, 1.06f},
        {.31f, .22f, .11f}, {.37f, .89f, .44f, .53f}, -49.f, 6150.f, 0.f, 8.f, 1.38f, 1.4f, .34f };
    static constexpr FRegimentSkyProfile Downs{
        {.09f, .23f, .43f}, {.58f, .68f, .76f}, {.34f, .42f, .55f}, {.94f, .96f, 1.f},
        {.34f, .26f, .14f}, {.33f, .87f, .50f, .71f}, -36.f, 6200.f, 21.f, 7.45f, 1.77f, 2.4f, .29f };
    static constexpr FRegimentSkyProfile Steppe{
        {.064f, .23f, .56f}, {.60f, .70f, .76f}, {.40f, .48f, .57f}, {.99f, .97f, .92f},
        {.46f, .32f, .14f}, {.38f, .87f, .32f, .38f}, -35.f, 5850.f, -26.f, 7.85f, 1.55f, 1.6f, .22f };
    if (Terrain == T::Hastings)
        return Downs;
    if (Terrain == T::Kalka)
        return Steppe;
    if (Terrain == T::Dorylaeum)
        return Stubble;
    if (Terrain == T::Hydaspes)
        return Monsoon;
    if (Terrain == T::Granicus)
        return Hellespont;
    if (Terrain == T::Cannae)
        return Stubble;
    if (Terrain == T::Chaeronea)
        return Temperate;
    if (Terrain == T::EasternDaykan)
        return Daykan;
    if (Terrain == T::Borodino)
        return Harvest;
    if (Terrain == T::Sekigahara || Terrain == T::Nagashino || Terrain == T::Mikatagahara)
        return Valley;
    if (Terrain == T::Wachau)
        return Wachau;
    if (Terrain == T::Alesia)
        return Alesia;
    if (Terrain == T::Palaepaphos)
        return Cyprus;
    if (HasWinterSurroundings(Terrain))
        return Winter;
    if (Terrain == T::Waterloo || Terrain == T::Pavia || Terrain == T::Kawanakajima)
        return Amber;
    return HasDrySurroundings(Terrain) ? Dry : Temperate;
}

struct FRegimentDaylight
{
    TWeakObjectPtr<UDirectionalLightComponent> StockSun;
    TWeakObjectPtr<USkyLightComponent> StockSky;
    TWeakObjectPtr<ADirectionalLight> SpawnedSun;
    TWeakObjectPtr<ADirectionalLight> ProfileFill;
    TWeakObjectPtr<ASkyLight> SpawnedSky;
    TWeakObjectPtr<AExponentialHeightFog> Haze;
    TWeakObjectPtr<AActor> BoardOwner;
    TWeakObjectPtr<ALocalFogVolume> ValleyMist[3];
    TWeakObjectPtr<UStaticMeshComponent> SkyDome;
    TStrongObjectPtr<UMaterialInstanceDynamic> StockDomeMaterial;
    TStrongObjectPtr<UMaterialInstanceDynamic> MireDomeMaterial;
    TStrongObjectPtr<UMaterialInterface> OriginalLightFunction;
    TStrongObjectPtr<UMaterialInstanceDynamic> CloudProjection;
    const FRegimentSkyProfile* ActiveSkyProfile = nullptr;
    FVector BoardOrigin = FVector::ZeroVector;
    FRotator OriginalSunRotation = FRotator::ZeroRotator;
    EComponentMobility::Type OriginalSunMobility = EComponentMobility::Movable;
    bool bOriginalSkyRealTime = false;
    float OriginalSunIntensity = 0.f;
    float OriginalSunTemperature = 6500.f;
    float OriginalSunAngle = 0.f;
    float OriginalLightFunctionFade = 0.f;
    float OriginalLightFunctionBrightness = 1.f;
    float OriginalSkyIntensity = 0.f;
    FLinearColor OriginalSunColor = FLinearColor::White;
    bool bOriginalUseTemperature = false;

    void Initialize(UWorld& World, AActor& Owner, const FVector& Origin)
    {
        BoardOwner = &Owner;
        BoardOrigin = Origin;
        // Only the stock battlefield calls this. Reuse its active lights across different level revisions.
        for (TActorIterator<ADirectionalLight> It(&World); It; ++It)
        {
            ADirectionalLight* Sun = *It;
            auto* Light = Cast<UDirectionalLightComponent>(Sun->GetLightComponent());
            if (Sun->GetLevel() != World.PersistentLevel || !Light || Light->Mobility == EComponentMobility::Static ||
                !Light->IsVisible() || !Light->bAtmosphereSunLight || Sun->GetActorForwardVector().Z >= -.20)
                continue;
            StockSun = Light;
            OriginalSunIntensity = Light->Intensity;
            OriginalSunColor = Light->GetLightColor();
            OriginalSunRotation = Light->GetComponentRotation();
            OriginalSunMobility = Light->Mobility;
            OriginalLightFunction.Reset(Light->LightFunctionMaterial.Get());
            OriginalLightFunctionFade = Light->LightFunctionFadeDistance;
            OriginalLightFunctionBrightness = Light->DisabledBrightness;
            // A registered Stationary light keeps its authored angle in a play world.
            Light->SetMobility(EComponentMobility::Movable);
            OriginalSunTemperature = Light->Temperature;
            OriginalSunAngle = Light->LightSourceAngle;
            bOriginalUseTemperature = Light->bUseTemperature;
            break;
        }
        FActorSpawnParameters Spawn;
        Spawn.Owner = &Owner;
        Spawn.ObjectFlags |= RF_Transient;
        if (!StockSun.IsValid())
        {
            if (auto* Sun = World.SpawnActor<ADirectionalLight>(Origin, FRotator(-49, -27, 0), Spawn))
            {
                auto* Light = CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent());
                Light->SetMobility(EComponentMobility::Movable);
                Light->SetAtmosphereSunLight(true);
                StockSun = Light;
                OriginalSunRotation = Light->GetComponentRotation();
                OriginalLightFunctionFade = Light->LightFunctionFadeDistance;
                OriginalLightFunctionBrightness = Light->DisabledBrightness;
                SpawnedSun = Sun;
            }
        }
        for (TActorIterator<ASkyLight> It(&World); It; ++It)
        {
            ASkyLight* Sky = *It;
            USkyLightComponent* Light = Sky->GetLightComponent();
            if (Sky->GetLevel() != World.PersistentLevel || !Light || Light->Mobility == EComponentMobility::Static ||
                !Light->IsVisible())
                continue;
            StockSky = Light;
            OriginalSkyIntensity = Light->Intensity;
            bOriginalSkyRealTime = Light->bRealTimeCapture;
            break;
        }
        if (!StockSky.IsValid())
        {
            if (auto* Sky = World.SpawnActor<ASkyLight>(Origin + FVector(0, 0, 600), FRotator::ZeroRotator, Spawn))
            {
                auto* Light = Sky->GetLightComponent();
                Light->SetMobility(EComponentMobility::Movable);
                Light->RecaptureSky();
                StockSky = Light;
                SpawnedSky = Sky;
            }
        }
        CreateSkyDome(World, Owner, Origin);
        if (USkyLightComponent* Light = StockSky.Get(); SkyDome.IsValid() && Light && Light->bRealTimeCapture)
            Light->SetRealTimeCapture(false);
        if (TActorIterator<AExponentialHeightFog>(&World))
            return;
        Haze = World.SpawnActor<AExponentialHeightFog>(Origin - FVector(0, 0, 700), FRotator::ZeroRotator, Spawn);
    }

    void CreateSkyDome(UWorld& World, AActor& Owner, const FVector& Origin)
    {
        auto* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
        auto* Material = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/Battle/Materials/Terrain/M_RegimentSkyDome.M_RegimentSkyDome"));
        if (!Sphere || !Material)
            return;
        auto* Dome = NewObject<UStaticMeshComponent>(&Owner, NAME_None, RF_Transient);
        Owner.AddInstanceComponent(Dome);
        ConfigureLandscapePrimitive(*Dome);
        Dome->SetMobility(EComponentMobility::Movable);
        Dome->SetStaticMesh(Sphere);
        Dome->SetAbsolute(true, true, true);
        Dome->SetWorldTransform(FTransform(FQuat::Identity, Origin, FVector(20000.0)));
        StockDomeMaterial.Reset(UMaterialInstanceDynamic::Create(Material, &Owner));
        Dome->SetMaterial(0, StockDomeMaterial.Get());
        Dome->RegisterComponentWithWorld(&World);
        SkyDome = Dome;
    }

    void ClearValleyMist()
    {
        for (auto& Patch : ValleyMist)
        {
            if (auto* Fog = Patch.Get())
                Fog->Destroy();
            Patch.Reset();
        }
    }

    void PlaceValleyMist(battle::MarchField Field)
    {
        AActor* Owner = BoardOwner.Get();
        UWorld* World = Owner ? Owner->GetWorld() : nullptr;
        if (!World)
            return;

        // The open basin follows the east-west road. Uniform volumes fit between
        // the ridges, with height falloff concentrating the mist near the valley floor.
        const double Radius = FMath::Min(Field.HalfHeight() * .41, Field.HalfWidth() * .38) * Cm;
        FActorSpawnParameters Spawn;
        Spawn.Owner = Owner;
        Spawn.ObjectFlags |= RF_Transient;
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(ValleyMist); ++Index)
        {
            const FVector Location = BoardOrigin + FVector((Index - 1) * Field.HalfWidth() * .42 * Cm, 0, 0);
            const FVector Scale(Radius / ULocalFogVolumeComponent::GetBaseVolumeSize());
            ALocalFogVolume* Fog = ValleyMist[Index].Get();
            if (!Fog)
            {
                Fog = World->SpawnActor<ALocalFogVolume>(Location, FRotator::ZeroRotator, Spawn);
                if (!Fog)
                    continue;
                auto* Layer = Fog->GetComponent();
                // Unreal combines radial and height coverage. Low density in both
                // gives soft edges without a curtain through the center of the pass.
                Layer->SetRadialFogExtinction(.04f);
                Layer->SetHeightFogExtinction(.053f);
                Layer->SetHeightFogFalloff(1350.f);
                Layer->SetFogAlbedo(FLinearColor(.66f, .75f, .80f));
                Layer->SetFogPhaseG(.05f);
                Layer->SetFogStartDistance(1800.f);
                ValleyMist[Index] = Fog;
            }
            Fog->SetActorTransform(FTransform(FQuat::Identity, Location, Scale));
        }
    }

    void ApplySunProjection(UDirectionalLightComponent& Light, float Strength, float UnprojectedBrightness)
    {
        if (!CloudProjection.IsValid())
        {
            auto* Material = LoadObject<UMaterialInterface>(nullptr,
                TEXT("/Game/Battle/Materials/Terrain/M_RegimentCloudShadow.M_RegimentCloudShadow"));
            if (!Material)
                return;
            CloudProjection.Reset(UMaterialInstanceDynamic::Create(Material, &Light));
            Light.SetLightFunctionFadeDistance(750000.f);
        }
        CloudProjection->SetScalarParameterValue(TEXT("CloudShadowStrength"), Strength);
        Light.SetLightFunctionDisabledBrightness(UnprojectedBrightness);
        Light.SetLightFunctionMaterial(CloudProjection.Get());
    }

    void UseProfile(battle::MarchTerrain Terrain, battle::MarchField Field, bool bStockVistas = false,
        bool bMire = false)
    {
        static constexpr FRegimentSkyProfile StormSunset{
            {.016f, .006f, .008f}, {.094f, .035f, .017f}, {.007f, .004f, .005f}, {.087f, .032f, .019f},
            {.33f, .115f, .027f}, {.235f, .99f, .30f, .59f}, -20.f, 10500.f, 0.f, 5.85f, 1.6f, 4.5f, .12f};
        const bool bCold = HasWinterSurroundings(Terrain);
        const bool bDry = HasDrySurroundings(Terrain);
        const bool bValleyMist = Terrain == battle::MarchTerrain::Hydaspes ||
            Terrain == battle::MarchTerrain::Sekigahara ||
            Terrain == battle::MarchTerrain::Nagashino || Terrain == battle::MarchTerrain::Mikatagahara;
        const auto& SkyProfile = bMire ? StormSunset : SkyProfileFor(Terrain);
        const double SunYaw = bMire ? -11. : OriginalSunRotation.Yaw + SkyProfile.SunYawOffset;
        const FRotator LightingAngle(SkyProfile.SunPitch, SunYaw, 0.);
        const bool bPalaepaphos = Terrain == battle::MarchTerrain::Palaepaphos;
        const bool bVistaDry = bDry || Terrain == battle::MarchTerrain::Poltava ||
            Terrain == battle::MarchTerrain::Marengo;
        const bool bVistaCold = bCold || Terrain == battle::MarchTerrain::Austerlitz;
        if (bPalaepaphos || bMire)
        {
            const FRotator FillAngle(bMire ? -35. : -50., bMire ? 67. : LightingAngle.Yaw + 141., 0.);
            if (!ProfileFill.IsValid())
                if (AActor* Owner = BoardOwner.Get())
                {
                    FActorSpawnParameters Spawn;
                    Spawn.Owner = Owner;
                    Spawn.ObjectFlags |= RF_Transient;
                    ProfileFill = Owner->GetWorld()->SpawnActor<ADirectionalLight>(BoardOrigin, FillAngle, Spawn);
                    if (auto* Fill = ProfileFill.Get())
                    {
                        auto* Light = CastChecked<UDirectionalLightComponent>(Fill->GetLightComponent());
                        Light->SetMobility(EComponentMobility::Movable);
                        Light->SetAtmosphereSunLight(false);
                        Light->SetCastShadows(false);
                    }
                }
            if (auto* Fill = ProfileFill.Get())
            {
                auto* Light = CastChecked<UDirectionalLightComponent>(Fill->GetLightComponent());
                Light->SetWorldRotation(FillAngle);
                Light->SetLightColor(bMire ? FLinearColor(.52f, .73f, 1.f) : FLinearColor(.74f, .84f, 1.f));
                Light->SetIntensity(bMire ? 3.60f : 1.75f);
            }
        }
        else
        {
            if (auto* Fill = ProfileFill.Get())
                Fill->Destroy();
            ProfileFill.Reset();
        }
        if (UDirectionalLightComponent* Light = StockSun.Get())
        {
            Light->SetWorldRotation(LightingAngle);
            if (bMire || ActiveSkyProfile == &StormSunset)
                Light->SetLightColor(bMire ? FLinearColor(.74f, .87f, 1.f) : OriginalSunColor);
            Light->SetTemperature(SkyProfile.Temperature);
            Light->SetUseTemperature(true);
            Light->SetLightSourceAngle(SkyProfile.SourceAngle);
            const float BaseStrength = SkyProfile.CloudShadowBaseStrength;
            const float StrongerShadow = BaseStrength * CloudShadowContrast;
            // Balance the deeper shadows with brighter gaps across the moving cloud pattern.
            const float ClearSunBoost = (1.f - MeanProjectedCloudCoverage * BaseStrength) /
                (1.f - MeanProjectedCloudCoverage * StrongerShadow);
            if (ActiveSkyProfile != &SkyProfile)
                ApplySunProjection(*Light, StrongerShadow, 1.f / ClearSunBoost);
            Light->SetIntensity(SkyProfile.DirectIntensity * (CloudProjection.IsValid() ? ClearSunBoost : 1.f));
        }
        if (Terrain == battle::MarchTerrain::Sekigahara)
            PlaceValleyMist(Field);
        else
            ClearValleyMist();
        if (USkyLightComponent* Light = StockSky.Get())
            Light->SetIntensity(SkyProfile.AmbientIntensity);
        if (ActiveSkyProfile != &SkyProfile)
        {
            if (auto* Dome = SkyDome.Get())
            {
                if (bMire && !MireDomeMaterial.IsValid())
                    if (auto* MireSky = LoadObject<UMaterialInterface>(nullptr,
                        TEXT("/Game/Battle/Materials/Terrain/M_RegimentMireSky.M_RegimentMireSky"), nullptr,
                        LOAD_NoWarn | LOAD_Quiet))
                        MireDomeMaterial.Reset(UMaterialInstanceDynamic::Create(MireSky, Dome));
                auto* Material = bMire && MireDomeMaterial.IsValid() ? MireDomeMaterial.Get() : StockDomeMaterial.Get();
                Dome->SetMaterial(0, Material);
                // The bright cloud opening sits toward the horizon while the direct light rakes the walls.
                const FVector Sun = bMire ? -FRotator(-10., 127., 0.).Vector() : -LightingAngle.Vector();
                Material->SetVectorParameterValue(TEXT("SunDirection"), {float(Sun.X), float(Sun.Y), float(Sun.Z), 1.f});
                Material->SetVectorParameterValue(TEXT("Zenith"), SkyProfile.Zenith);
                Material->SetVectorParameterValue(TEXT("Horizon"), SkyProfile.Horizon);
                Material->SetVectorParameterValue(TEXT("CloudShade"), SkyProfile.CloudShade);
                Material->SetVectorParameterValue(TEXT("CloudLight"), SkyProfile.CloudLight);
                Material->SetVectorParameterValue(TEXT("SunGlow"), SkyProfile.SunGlow);
                Material->SetVectorParameterValue(TEXT("CloudLayout"), SkyProfile.CloudLayout);
                if (auto* Light = StockSky.Get(); Light && Light->SourceType == SLS_CapturedScene)
                    Light->RecaptureSky();
            }
            ActiveSkyProfile = &SkyProfile;
        }
        if (AExponentialHeightFog* Fog = Haze.Get())
        {
            auto* Component = Fog->GetComponent();
            Component->SetVolumetricFog(false);
            Component->SetDirectionalInscatteringColor(FLinearColor::Black);
            const double HalfSize = Cm * FMath::Max(Field.HalfWidth(), Field.HalfHeight());
            if (bMire)
            {
                Component->SetFogHeightFalloff(.24f);
                Component->SetFogInscatteringColor(FLinearColor(.049f, .021f, .014f));
                Component->SetStartDistance(11100.f);
                Component->SetFogMaxOpacity(.49f);
                Component->SetFogDensity(.021f);
            }
            else if (bStockVistas)
            {
                // A gentler height falloff keeps the far ridges in the haze at tactical camera elevations.
                Component->SetFogHeightFalloff(bValleyMist ? .125f : .095f);
                Component->SetFogInscatteringColor(bPalaepaphos ? FLinearColor(.39f, .44f, .48f) :
                    bValleyMist ? FLinearColor(.33f, .42f, .46f) :
                    bVistaCold ? FLinearColor(.37f, .43f, .50f) :
                    bVistaDry ? FLinearColor(.42f, .37f, .31f) : FLinearColor(.36f, .42f, .46f));
                Component->SetStartDistance(float(FMath::Clamp(HalfSize * (bValleyMist ? .79 : .90), 23000., 44000.)));
                Component->SetFogMaxOpacity(bValleyMist ? .54f : bVistaDry ? .43f : .49f);
                Component->SetFogDensity(bValleyMist ? .030f : bVistaCold ? .024f : bVistaDry ? .020f : .025f);
            }
            else
            {
                Component->SetFogHeightFalloff(bValleyMist ? .22f : .15f);
                Component->SetFogInscatteringColor(bPalaepaphos ? FLinearColor(.41f, .45f, .49f) :
                    bValleyMist ? FLinearColor(.38f, .47f, .49f) :
                    bCold ? FLinearColor(.34f, .40f, .49f) :
                    bDry ? FLinearColor(.42f, .34f, .22f) : FLinearColor(.29f, .36f, .40f));
                Component->SetStartDistance(float(FMath::Max(22000., HalfSize * (bValleyMist ? .86 : 1.65))));
                Component->SetFogMaxOpacity(bValleyMist ? .34f : bCold ? .30f : bDry ? .20f : .24f);
                Component->SetFogDensity(bPalaepaphos ? .010f : bValleyMist ? .012f : bCold ? .008f : bDry ? .005f : .006f);
            }
        }
    }

    ~FRegimentDaylight()
    {
        ClearValleyMist();
        if (auto* Fill = ProfileFill.Get())
            Fill->Destroy();
        const bool bHadDome = SkyDome.IsValid();
        if (auto* Dome = SkyDome.Get())
            Dome->DestroyComponent();
        if (AExponentialHeightFog* Fog = Haze.Get())
            Fog->Destroy();
        if (auto* Sky = SpawnedSky.Get())
            Sky->Destroy();
        else if (USkyLightComponent* Light = StockSky.Get())
        {
            Light->SetIntensity(OriginalSkyIntensity);
            if (Light->bRealTimeCapture != bOriginalSkyRealTime)
                Light->SetRealTimeCapture(bOriginalSkyRealTime);
            else if (bHadDome && Light->SourceType == SLS_CapturedScene)
                Light->RecaptureSky();
        }
        if (auto* Sun = SpawnedSun.Get())
            Sun->Destroy();
        else if (UDirectionalLightComponent* Light = StockSun.Get())
        {
            Light->SetWorldRotation(OriginalSunRotation);
            Light->SetLightColor(OriginalSunColor);
            Light->SetUseTemperature(bOriginalUseTemperature);
            Light->SetTemperature(OriginalSunTemperature);
            Light->SetIntensity(OriginalSunIntensity);
            Light->SetLightSourceAngle(OriginalSunAngle);
            Light->SetLightFunctionMaterial(OriginalLightFunction.Get());
            Light->SetLightFunctionFadeDistance(OriginalLightFunctionFade);
            Light->SetLightFunctionDisabledBrightness(OriginalLightFunctionBrightness);
            Light->SetMobility(OriginalSunMobility);
        }
    }
};

bool IsGroundColor(EBoardColor Color)
{
    using B = EBoardColor;
    switch (Color)
    {
    case B::Meadow: case B::Lawn: case B::DryGrass: case B::Bank:
    case B::Dust: case B::Rut: case B::Harvest: case B::Stubble: case B::Plain:
    case B::Snow: case B::ShelteredSnow: case B::DistantGrass: case B::DistantField:
    case B::Ditch: case B::EarthBank: case B::BankTurf:
    case B::Scree: case B::Limestone: case B::RockSeam:
        return true;
    default:
        return false;
    }
}

bool IsRiverColor(EBoardColor Color)
{
    return Color == EBoardColor::DeepWater || Color == EBoardColor::Ford;
}

FLinearColor LinearColor(uint32 SRGB)
{
    return FLinearColor::FromSRGBColor(FColor(uint8(SRGB >> 16), uint8(SRGB >> 8), uint8(SRGB), 255));
}

uint32 TerrainColor(EBoardColor Color, battle::MarchTerrain Terrain)
{
    using T = battle::MarchTerrain;
    using B = EBoardColor;
    if (Terrain == T::EasternDaykan)
    {
        if (Color == B::Pine) return 0x394F37;
        if (Color == B::PineLight) return 0x556A42;
        if (Color == B::DistantTrees) return 0x64776D;
    }
    if ((Terrain == T::Alesia || Terrain == T::Wachau) && Color == B::Dust)
        return 0xA39A7C;
    if (HasWinterSurroundings(Terrain))
    {
        switch (Color)
        {
        case B::Meadow:
        case B::Snow: return 0xC5D2D5;
        case B::Lawn:
        case B::ShelteredSnow: return 0xA9BBB9;
        case B::DistantGrass: return 0xB2BCBD;
        case B::DistantField: return 0x97A8AC;
        case B::BankTurf: return 0xA7B1A6;
        case B::EarthBank: return 0x706353;
        case B::Ditch: return 0x645A50;
        case B::DeepWater: return 0x3B667C;
        default: break;
        }
    }
    else if (Terrain == T::Borodino)
    {
        switch (Color)
        {
        case B::Meadow: return 0x9B9464;
        case B::Lawn: return 0x89865E;
        case B::DryGrass: return 0xAEA16D;
        case B::Bank: return 0x93896A;
        case B::Harvest: return 0xC3A675;
        case B::Stubble: return 0x9D835B;
        case B::Dust: return 0xB89B71;
        case B::Rut: return 0xAA8B63;
        case B::DistantGrass: return 0x8E916F;
        case B::DistantField: return 0xB1A07B;
        case B::PineShade: return 0x3F4B34;
        case B::Pine: return 0x555E3B;
        case B::PineLight: return 0x69754A;
        case B::DistantTrees: return 0x56604C;
        default: break;
        }
    }
    else if (Terrain == T::Waterloo)
    {
        switch (Color)
        {
        case B::Meadow: return 0x869779;
        case B::Lawn: return 0x76896B;
        case B::DryGrass: return 0xA19F70;
        case B::Harvest: return 0xA6A18A;
        case B::Bank: return 0x8B866A;
        case B::DistantGrass: return 0x80978B;
        case B::DistantField: return 0xA3A18A;
        case B::PineShade: return 0x495F4D;
        case B::Pine: return 0x576E55;
        case B::PineLight: return 0x6B8063;
        default: break;
        }
    }
    else if (Terrain == T::Poltava)
    {
        switch (Color)
        {
        case B::Ditch: return 0x645644;
        case B::EarthBank: return 0x8E6D48;
        case B::BankTurf: return 0x838356;
        case B::Dust: return 0xA58760;
        default: break;
        }
    }
    else if (Terrain == T::SinenaBridge)
    {
        switch (Color)
        {
        case B::Meadow: return 0x829267;
        case B::Bank: return 0x796E51;
        case B::DeepWater: return 0x2F5553;
        case B::Dust: return 0x9C8264;
        default: break;
        }
    }
    else if (Terrain == T::Sekigahara)
    {
        switch (Color)
        {
        case B::Meadow: return 0x898452;
        case B::Dust: return 0xAA925E;
        case B::Rut: return 0x8E784D;
        case B::PineShade: return 0x3A503A;
        case B::Pine: return 0x4B6244;
        case B::PineLight: return 0x62774D;
        case B::DistantTrees: return 0x53664A;
        default: break;
        }
    }
    else if (Terrain == T::Palaepaphos)
    {
        switch (Color)
        {
        case B::Meadow: return 0xA99768;
        case B::DryGrass: return 0xB2A274;
        case B::Plain: return 0xA79371;
        case B::Harvest: return 0xA99462;
        case B::Stubble: return 0xBA9B6F;
        case B::Dust: return 0xAF815A;
        case B::DistantGrass: return 0x9E956E;
        case B::DistantField: return 0xB0A078;
        case B::PineShade: return 0x505738;
        case B::Pine: return 0x687048;
        case B::PineLight: return 0x7C8157;
        case B::Ditch: return 0x8E6545;
        case B::EarthBank: return 0xA78055;
        case B::BankTurf: return 0xA99B63;
        case B::Scree: return 0xA89773;
        case B::Limestone: return 0xC5B58F;
        case B::RockSeam: return 0x96836A;
        default: break;
        }
    }
    else if (HasDrySurroundings(Terrain))
    {
        switch (Color)
        {
        case B::Meadow: return 0xAA9D62;
        case B::Lawn: return 0x96915A;
        case B::DryGrass: return 0xC0AC70;
        case B::Harvest: return 0xC3AC73;
        case B::Stubble: return 0xCDB981;
        case B::DistantGrass: return 0xA09771;
        case B::DistantField: return 0xBAA786;
        case B::PineShade: return 0x5A6440;
        case B::Pine: return 0x66734D;
        case B::PineLight: return 0x798559;
        default: break;
        }
    }
    return BoardColors[int32(Color)];
}

FLinearColor EarthTone(EBoardColor Color, battle::MarchTerrain Terrain, const FLinearColor& Base)
{
    using B = EBoardColor;
    if (Terrain == battle::MarchTerrain::Palaepaphos)
    {
        if (Color == B::BankTurf)
            return LinearColor(0x9D8959);
        if (Color == B::EarthBank || Color == B::Ditch)
            return LinearColor(0x7F5E43);
    }
    if (Terrain == battle::MarchTerrain::Narva)
    {
        if (Color == B::BankTurf)
            return LinearColor(0x8B968D);
        if (Color == B::EarthBank)
            return LinearColor(0x816D55);
        if (Color == B::Ditch)
            return LinearColor(0x524A40);
    }
    if (Color == B::Dust || Color == B::Rut)
        return FMath::Lerp(Base, LinearColor(0x6D6149), .72f);
    if (Color == B::Meadow || Color == B::Lawn || Color == B::Harvest || Color == B::Plain ||
        Color == B::DistantGrass || Color == B::Snow)
    {
        if (HasWinterSurroundings(Terrain))
            return LinearColor(0xA2ABAA);
        if (HasDrySurroundings(Terrain))
            return LinearColor(0x987E4C);
        if (Terrain == battle::MarchTerrain::Waterloo)
            return LinearColor(0x8A8462);
        if (Terrain == battle::MarchTerrain::Borodino)
        {
            if (Color == B::Lawn)
                return LinearColor(0x82774E);
            if (Color == B::Harvest)
                return LinearColor(0xBE9A62);
            return LinearColor(0xA08B56);
        }
        return LinearColor(0x9A9160);
    }
    return FMath::Lerp(Base, LinearColor(0x766244), .24f);
}

#include "RegimentSinenaBridgeBoard.inl"
#include "RegimentSinenaArchitecture.inl"

TArray<FShapeBatch> MakeTerrain(battle::MarchTerrain Terrain, battle::MarchField Field, bool bSurveyGround = false,
    bool bSurveyLake = false, FRegimentFieldScenery* Scenery = nullptr, bool bSurveyRiver = false,
    const TOptional<FVector>& RelicPlinthTop = {}, bool bPairedSinena = false)
{
    if (Terrain == battle::MarchTerrain::SinenaBridge)
        return MakeSinenaBridgeTerrain(Field, bPairedSinena);
    if (Terrain == battle::MarchTerrain::Cannae || Terrain == battle::MarchTerrain::Peipus)
        return MakeHistoricTerrain(Terrain, Field, bSurveyLake, bSurveyRiver, Scenery);
    if (Terrain == battle::MarchTerrain::River || Terrain == battle::MarchTerrain::StirlingBridge)
        return MakeRiverTerrain(Terrain, Field, bSurveyGround, bSurveyRiver, Scenery);

    if (battle::MarchUsesDetailedTerrain(Terrain))
        return MakeDetailedTerrain(Terrain, Field, Scenery, bSurveyRiver);

    TArray<FShapeBatch> Batches;
    const double BoardHalfWidth = Cm * Field.HalfWidth();
    const double BoardHalfDepth = Cm * Field.HalfHeight();
    const double Width = 2.0 * BoardHalfWidth;
    const double Depth = 2.0 * BoardHalfDepth;
    const bool bWalls = Terrain == battle::MarchTerrain::StoneWalls;
    AddBox(Batches, EBoardColor::Earth, {0.0, 0.0, -260.0}, {Width, Depth, 360.0});
    AddBox(Batches, EBoardColor::Rim, {0.0, 0.0, -378.0}, {Width + 95.0, Depth + 95.0, 50.0});
    if (const auto Hill = battle::MarchHill(Terrain, Field))
    {
        AddWoodland(Batches, Field, &*Hill, Scenery);
        return Batches;
    }
    if (bWalls)
        AddBox(Batches, EBoardColor::Meadow, {0.0, 0.0, -40.0}, {Width, Depth, 80.0});

    if (bWalls)
    {
        const auto Walls = battle::MarchObstacles(Terrain, Field);
        for (const auto& Wall : Walls)
            if (Wall.feature == battle::TerrainFeature::Hedge &&
                !(Scenery && Scenery->TerrainArea(Terrain, Wall, Walls, [](const FVector2D&) { return 0.; })))
                AddHedge(Batches, Wall);
    }
    else if (!bSurveyGround)
    {
        // Harvest strips are kept to the sides of the three approach lanes.
        for (double Side : {-1.0, 1.0})
            for (int32 Strip = 0; Strip < 5; ++Strip)
            {
                const double Y = Side * (900.0 + Strip * 159.0) * BoardHalfDepth / (Cm * battle::MarchHalfHeight);
                AddBox(Batches, Strip % 2 == 0 ? EBoardColor::Stubble : EBoardColor::DryGrass,
                    {Side * 500.0, Y, .6}, {Width - 2000.0, 98.0, 2.0}, Side * 1.0);
            }
    }
    AddWoodland(Batches, Field, nullptr, Scenery, RelicPlinthTop);
    return Batches;
}

TArray<FShapeBatch> MakeToken(int32 Team)
{
    const EBoardColor TeamColor = Team == 0 ? EBoardColor::Blue : EBoardColor::Orange;
    const EBoardColor LightColor = Team == 0 ? EBoardColor::BlueLight : EBoardColor::OrangeLight;
    TArray<FShapeBatch> Batches;
    AddBox(Batches, EBoardColor::Earth, { 0.0, 0.0, 64.0 },
        { FRegimentMarchBoard::TokenLengthCm, FRegimentMarchBoard::TokenWidthCm, 62.0 });
    AddBox(Batches, TeamColor, { 0.0, 0.0, 97.0 }, { 545.0, 375.0, 58.0 });
    AddBox(Batches, LightColor, { 245.0, 0.0, 131.0 }, { 38.0, 325.0, 13.0 });

    for (double X : { -116.0, 0.0, 116.0 })
    {
        for (double Y : { -82.0, 82.0 })
        {
            AddShape(Batches, EShape::Cylinder, LightColor, { X, Y, 173.0 }, { 56.0, 56.0, 93.0 });
            AddShape(Batches, EShape::Sphere, EBoardColor::Ivory, { X + 7.0, Y, 234.0 }, { 42.0, 42.0, 43.0 });
        }
    }

    AddShape(Batches, EShape::Cylinder, EBoardColor::Ivory, { -205.0, -117.0, 251.0 }, { 23.0, 23.0, 258.0 });
    AddShape(Batches, EShape::Box, LightColor, { -205.0, -49.0, 358.0 }, { 91.0, 150.0, 18.0 },
        FRotator(0.0, 0.0, -26.0));
    return Batches;
}

TArray<FShapeBatch> MakeSelection()
{
    TArray<FShapeBatch> Batches;
    AddBox(Batches, EBoardColor::Brass, { 0.0, 0.0, 49.0 }, { 652.0, 482.0, 24.0 });
    return Batches;
}

TArray<FShapeBatch> MakeWaypoint()
{
    TArray<FShapeBatch> Batches;
    AddBox(Batches, EBoardColor::Timber, { 0.0, 0.0, 55.0 }, { 185.0, 185.0, 50.0 }, 45.0);
    AddBox(Batches, EBoardColor::Brass, { 0.0, 0.0, 82.0 }, { 143.0, 143.0, 28.0 }, 45.0);
    AddShape(Batches, EShape::Cylinder, EBoardColor::Ivory, { 0.0, 0.0, 212.0 }, { 26.0, 26.0, 263.0 });
    AddShape(Batches, EShape::Box, EBoardColor::Brass, { 76.0, 0.0, 322.0 }, { 162.0, 100.0, 16.0 },
        FRotator(-23.0, 0.0, 0.0));
    AddShape(Batches, EShape::Box, EBoardColor::Ivory, { 142.0, 0.0, 353.0 }, { 28.0, 100.0, 15.0 },
        FRotator(-23.0, 0.0, 0.0));
    return Batches;
}
}

UStaticMesh* MakeRegimentForestSpellTree(UObject& Owner, UMaterialInterface& Material)
{
    return MakeHorizonTreeMesh(Owner, Material, false);
}

void ApplyRegimentBattleCameraExposure(UCameraComponent& Camera)
{
    const UWorld* World = Camera.GetWorld();
    if (World && IsStockBattleMap(*World))
    {
        auto& Settings = Camera.PostProcessSettings;
        Settings.bOverride_AutoExposureMethod = true;
        Settings.AutoExposureMethod = AEM_Manual;
        Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
        Settings.AutoExposureApplyPhysicalCameraExposure = false;
        Settings.bOverride_AutoExposureBias = true;
        Settings.AutoExposureBias = -.25f;
        Settings.bOverride_LocalExposureShadowContrastScale = true;
        Settings.LocalExposureShadowContrastScale = .72f;
        Settings.bOverride_BloomIntensity = true;
        Settings.BloomIntensity = .10f;
        Camera.PostProcessBlendWeight = 1.f;
    }
}

struct FRegimentMarchBoard::FScene
{
    FScene(AActor& InOwner, const FVector& Origin, bool bWithOverviewCamera)
        : Owner(&InOwner), BoardOrigin(Origin)
    {
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(ShapePaths); ++Index)
            Shapes[Index].Reset(LoadObject<UStaticMesh>(nullptr, ShapePaths[Index]));

        UMaterialInterface* Basic = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
        if (Basic)
            Shapes[int32(EShape::Canopy)].Reset(MakeRegimentFacetedCanopy(InOwner, *Basic));
        if (!Shapes[int32(EShape::Canopy)])
            Shapes[int32(EShape::Canopy)].Reset(Shapes[int32(EShape::Sphere)].Get());
        UMaterialInterface* Ground = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/Battle/Materials/Terrain/M_RegimentTerrain.M_RegimentTerrain"));
        if (auto* Road = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/Battle/Materials/Terrain/M_RegimentRoad.M_RegimentRoad")))
            RoadMaterial.Reset(UMaterialInstanceDynamic::Create(Road, &InOwner));
        UMaterialInterface* Water = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/Battle/Materials/Terrain/M_RegimentRiver.M_RegimentRiver"));
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(BoardColors); ++Index)
        {
            const auto Color = EBoardColor(Index);
            UMaterialInterface* Base = IsGroundColor(Color) && Ground ? Ground
                : IsRiverColor(Color) && Water ? Water : Basic;
            if (Base)
                Colors[Index].Reset(UMaterialInstanceDynamic::Create(Base, &InOwner));
        }

        if (UWorld* World = InOwner.GetWorld())
        {
            bStockMap = IsStockBattleMap(*World);
            if (bStockMap)
            {
                Daylight = MakeUnique<FRegimentDaylight>();
                Daylight->Initialize(*World, InOwner, BoardOrigin);
                if (!FParse::Param(FCommandLine::Get(), TEXT("RegimentNoGrass")))
                {
                    auto* Meadow = LoadObject<UMaterialInterface>(nullptr,
                        TEXT("/Game/Battle/Materials/Terrain/M_RegimentMeadow.M_RegimentMeadow"));
                    if (auto* GrassMaterial = Meadow ? Meadow : Basic)
                        GrassMesh.Reset(MakeRegimentGrassMesh(InOwner, *GrassMaterial));
                    if (Meadow)
                    {
                        SeedHeadMesh.Reset(MakeRegimentMeadowMesh(InOwner, *Meadow, false));
                        ButterflyMesh.Reset(MakeRegimentMeadowMesh(InOwner, *Meadow, true));
                    }
                }
            }

            const FRotator View(-80.0, -90.0, 0.0);
            FActorSpawnParameters Spawn;
            Spawn.Owner = &InOwner;
            Spawn.ObjectFlags |= RF_Transient;
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

            if (ACameraActor* Camera = bWithOverviewCamera
                ? World->SpawnActor<ACameraActor>(Origin - View.Vector() * DefaultViewDistance, View, Spawn) : nullptr)
            {
                UCameraComponent* Lens = Camera->GetCameraComponent();
                Lens->SetFieldOfView(45.0f);
                Lens->SetAspectRatio(16.0f / 9.0f);
                Lens->SetConstraintAspectRatio(true);
                Lens->PostProcessSettings.bOverride_AutoExposureBias = true;
                Lens->PostProcessSettings.AutoExposureBias = -1.65f;
                Lens->PostProcessSettings.bOverride_BloomIntensity = true;
                Lens->PostProcessSettings.BloomIntensity = .10f;
                Lens->PostProcessBlendWeight = 1.f;
                ApplyRegimentBattleCameraExposure(*Lens);
                OverviewCamera = Camera;
            }
        }
        SetTerrain(bWithOverviewCamera ? battle::MarchTerrain::River : battle::MarchTerrain::OpenField, {});
    }

    ~FScene()
    {
        ReleaseDaykanScenery();
        ClearMarkers();
        RoutePreview.Destroy();
        Exterior.Destroy();
        Village.Destroy();
        RallyFlags.Destroy();
        PaintedTrees.Destroy();
        Terrain.Destroy();
        if (ACameraActor* Camera = OverviewCamera.Get())
            Camera->Destroy();
    }

    bool HasDaykanScenery() const
    {
        const auto* Level = DaykanScenery.Get();
        return Level && Level->IsLevelVisible();
    }

    static bool PlayFortressGate(USkeletalMeshComponent& Gate, bool bOpen, bool bHoldOpen = false)
    {
        const TCHAR* Path = bOpen ? TEXT("/BattleScenery/Meshes/AntiqueFortress/GateOpen.GateOpen")
            : TEXT("/BattleScenery/Meshes/AntiqueFortress/GateClose.GateClose");
        auto* Animation = LoadObject<UAnimSequence>(nullptr, Path);
        if (!Animation)
            return false;
        Gate.PlayAnimation(Animation, false);
        if (!bOpen || bHoldOpen)
        {
            Gate.SetPosition(Animation->GetPlayLength(), false);
            Gate.Stop();
        }
        return true;
    }

    void ReleaseDaykanScenery()
    {
        DaykanOuterGates.Reset();
        if (auto* Level = DaykanScenery.Get())
        {
            Level->SetShouldBeVisible(false);
            Level->SetShouldBeLoaded(false);
            Level->SetIsRequestingUnloadAndRemoval(true);
        }
        DaykanScenery.Reset();
    }

    bool LoadDaykanScenery(AActor& Actor, const battle::MarchFortress& Fortress)
    {
        const double Scale = Fortress.wall_half_thickness / .8f;
        if (HasDaykanScenery() && DaykanScenery->LevelTransform.GetScale3D().Equals(FVector(Scale)))
            return true;
        auto* World = Actor.GetWorld();
        if (!World || !World->IsGameWorld())
            return false;

        // CastleTown was exported as (east, -north). The battle uses (north, east).
        ReleaseDaykanScenery();
        bool bRequested = false;
        const FTransform LevelTransform(FRotator(0., 90., 0.), BoardOrigin, FVector(Scale));
        DaykanScenery = ULevelStreamingDynamic::LoadLevelInstanceBySoftObjectPtr(
            &Actor, TSoftObjectPtr<UWorld>(FSoftObjectPath(DaykanSceneryPath)), LevelTransform, bRequested);
        if (bRequested)
            World->FlushLevelStreaming();
        if (!HasDaykanScenery())
        {
            ReleaseDaykanScenery();
            return false;
        }
        RegimentDaykanTown::DressHouses(*DaykanScenery->GetLoadedLevel());
        const auto Sections = battle::MarchFortressSegments(Fortress);
        for (AActor* GateActor : DaykanScenery->GetLoadedLevel()->Actors)
        {
            auto* Gate = GateActor ? GateActor->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
            if (!Gate || !Gate->GetSkeletalMeshAsset() || Gate->GetSkeletalMeshAsset()->GetFName() != FName(TEXT("FortGatehouse")))
                continue;
            const FVector Local = (Gate->GetComponentLocation() - BoardOrigin) / Cm;
            const auto Segment = std::ranges::find_if(Sections, [&](const auto& Part)
            {
                return Part.kind == battle::SiegeSegmentKind::OuterGate &&
                    FMath::IsNearlyEqual(Local.X, double(Part.bounds.min_x + Part.bounds.max_x) * .5, .15) &&
                    FMath::IsNearlyEqual(Local.Y, double(Part.bounds.min_y + Part.bounds.max_y) * .5, .15);
            });
            if (Segment != Sections.end() && PlayFortressGate(*Gate, false))
                DaykanOuterGates.Add({Gate, int32(Segment - Sections.begin()), false});
        }
        ensureMsgf(DaykanOuterGates.Num() == 2, TEXT("Daykan's authored outer gates must match the siege segments"));
        return true;
    }

    FBoardVisual CreateVisual(USceneComponent* Parent, const TArray<FShapeBatch>& Batches,
        bool bBackground = false, const FBoardSurfaceMaterials& Survey = {}) const
    {
        FBoardVisual Visual;
        AActor* Actor = Owner.Get();
        if (!Actor)
            return Visual;

        USceneComponent* Root = NewObject<USceneComponent>(Actor, NAME_None, RF_Transient);
        Root->SetMobility(EComponentMobility::Movable);
        Actor->AddInstanceComponent(Root);
        if (Parent)
            Root->SetupAttachment(Parent);
        Root->RegisterComponent();
        Visual.Root = Root;

        for (const FShapeBatch& Batch : Batches)
        {
            UStaticMesh* Mesh = Shapes[int32(Batch.Shape)].Get();
            if (!Mesh)
                continue;

            auto* Component = NewObject<UInstancedStaticMeshComponent>(Actor, NAME_None, RF_Transient);
            Component->SetMobility(EComponentMobility::Movable);
            Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Component->SetCanEverAffectNavigation(false);
            if (bBackground || !Batch.bCastShadow)
                ConfigureLandscapePrimitive(*Component);
            const bool bHorizon = Batch.Shape == EShape::HorizonBroadleaf || Batch.Shape == EShape::HorizonConifer;
            if (bBackground && !bHorizon)
                Component->SetCullDistances(0, ActiveTerrain == battle::MarchTerrain::Sekigahara ? 162000 : 85000);
            Component->SetStaticMesh(Mesh);
            UMaterialInterface* Material = PaintedShapeMaterial(Batch.Color, Survey);
            if (!Material)
                Material = Colors[int32(Batch.Color)].Get();
            if (Material)
                Component->SetMaterial(0, Material);
            Actor->AddInstanceComponent(Component);
            Component->SetupAttachment(Root);
            Component->AddInstances(Batch.Instances, false, false, false);
            Component->RegisterComponent();
            Visual.Meshes.Add(Component);
        }
        return Visual;
    }

    void AddFieldScenery(USceneComponent& Parent, FBoardVisual& Visual, const FRegimentFieldScenery& Layout,
                         bool bDistant = false) const
    {
        AActor* Actor = Parent.GetOwner();
        for (const auto& Entry : Layout.Instances)
        {
            const FString Name = Entry.Key.ToString();
            const FString AssetName = Name.RightChop(Name.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromEnd) + 1);
            const TCHAR* Folder = Name.StartsWith(TEXT("CastleTown/")) ? TEXT("Maps") : TEXT("Meshes");
            const FString Path = FString::Printf(TEXT("/BattleScenery/%s/%s.%s"), Folder, *Name, *AssetName);
            UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path);
            if (!ensureMsgf(Mesh, TEXT("Missing field scenery %s"), *Path))
                continue;
            auto* Component = NewObject<UInstancedStaticMeshComponent>(Actor, NAME_None, RF_Transient);
            Component->SetMobility(EComponentMobility::Movable);
            Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Component->SetCanEverAffectNavigation(false);
            if (bDistant)
                ConfigureLandscapePrimitive(*Component);
            Component->SetStaticMesh(Mesh);
            if (ActiveRingSite == ERegimentRingMapScenery::CopperRoad && Entry.Key == TEXT("RoyalCastle/RoofTurret"))
            {
                for (int32 Slot = 0; Slot < Mesh->GetStaticMaterials().Num(); ++Slot)
                    if (const auto* Slate = Mesh->GetMaterial(Slot); Slate && Slate->GetFName() == TEXT("M_Slate"))
                        if (auto* CopperTile = LoadObject<UMaterialInterface>(nullptr,
                            TEXT("/BattleScenery/Meshes/RoyalCastle/Materials/M_Clay.M_Clay")))
                            Component->SetMaterial(Slot, CopperTile);
            }
            if (ActiveRingSite == ERegimentRingMapScenery::SaltPillars && Entry.Key == TEXT("CliffCorner"))
                if (auto* SaltCrust = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/BattleScenery/Materials/MI_Field_Frost.MI_Field_Frost")))
                    Component->SetMaterial(0, SaltCrust);
            Actor->AddInstanceComponent(Component);
            Component->SetupAttachment(&Parent);
            Component->AddInstances(Entry.Value, false, false, false);
            Component->RegisterComponent();
            Visual.Meshes.Add(Component);
            if (!Layout.FortressRoundTowers.IsEmpty())
            {
                if (Entry.Key == FRegimentFieldScenery::CastleRoundTowerMesh)
                    Visual.FortressTowerBodies = Component;
                else if (Entry.Key == FRegimentFieldScenery::CastleRoofTurretMesh)
                    Visual.FortressTowerTurrets = Component;
            }
            const TArray<int32>* Segments = nullptr;
            if (Entry.Key == Layout.FortressWallAsset)
                Segments = &Layout.FortressWallSegments;
            else if (Entry.Key == TEXT("AntiqueFortress/FortWallPlain"))
                Segments = &Layout.FortressPlainWallSegments;
            else if (Entry.Key == FRegimentFieldScenery::CastleTownBartizanMesh)
                Segments = &Layout.FortressBartizanSegments;
            if (Segments)
            {
                for (int32 I = 0; I < Segments->Num(); ++I)
                {
                    Visual.FortressWalls.Add(Component);
                    Visual.FortressWallInstances.Add(I);
                    Visual.FortressIntactWalls.Add(Entry.Value[I]);
                    Visual.FortressWallSegments.Add((*Segments)[I]);
                    Visual.CollapsedWalls.Add(false);
                }
            }
        }
        if (Visual.FortressTowerBodies.IsValid())
        {
            Visual.FortressRoundTowers = Layout.FortressRoundTowers;
            if (auto* Mesh = LoadObject<UStaticMesh>(nullptr, RegimentSiegePresentation::OpenRoundTowerAsset))
            {
                auto* Tower = NewObject<UStaticMeshComponent>(Actor, NAME_None, RF_Transient);
                Tower->SetMobility(EComponentMobility::Movable);
                Tower->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Tower->SetCanEverAffectNavigation(false);
                Tower->SetStaticMesh(Mesh);
                Tower->SetVisibility(false);
                Actor->AddInstanceComponent(Tower);
                Tower->SetupAttachment(&Parent);
                Tower->RegisterComponent();
                Visual.OpenFortressTower = Tower;
            }
        }
        const auto AddGate = [&](const TOptional<FTransform>& Pose, int32 Segment, FFortressGateVisual& GateVisual,
                                 bool bHeldOpen = false)
        {
            if (!Pose)
                return;
            auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
                Layout.bSeparateGateMechanism ? TEXT("/BattleScenery/Meshes/AntiqueFortress/FortGateMechanism.FortGateMechanism")
                    : TEXT("/BattleScenery/Meshes/AntiqueFortress/FortGatehouse.FortGatehouse"));
            if (!ensureMsgf(Mesh, TEXT("Missing fortress gatehouse mesh")))
                return;
            auto* Gate = NewObject<USkeletalMeshComponent>(Actor, NAME_None, RF_Transient);
            Gate->SetMobility(EComponentMobility::Movable);
            Gate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Gate->SetCanEverAffectNavigation(false);
            Gate->SetSkeletalMeshAsset(Mesh);
            Actor->AddInstanceComponent(Gate);
            Gate->SetupAttachment(&Parent);
            Gate->SetRelativeTransform(Pose.GetValue());
            Gate->RegisterComponent();
            ensureMsgf(PlayFortressGate(*Gate, bHeldOpen, bHeldOpen), TEXT("Missing fortress gatehouse animation"));
            if (bHeldOpen)
            {
                Gate->TickAnimation(0.f, false);
                Gate->RefreshBoneTransforms();
            }
            GateVisual = {Gate, Segment, bHeldOpen};
        };
        AddGate(Layout.FortressGatehouse, Layout.FortressGateSegment, Visual.Gatehouse);
        AddGate(Layout.FortressOuterGatehouse, Layout.FortressOuterGateSegment, Visual.OuterGatehouse);
        AddGate(Layout.OpenFortressGatehouse, INDEX_NONE, Visual.OpenGatehouse, true);
        AddGate(Layout.OpenLowerGatehouse, INDEX_NONE, Visual.OpenLowerGatehouse, true);
    }

    void SetFortressTowerCanopy(const battle::World* World, battle::UnitId OverviewMage)
    {
        auto* Open = Terrain.OpenFortressTower.Get();
        auto* Bodies = Terrain.FortressTowerBodies.Get();
        if (!Open || !Bodies)
            return;
        const int32 Corner = RegimentSiegePresentation::SelectedMageTower(World, OverviewMage);
        const int32 Previous = Terrain.HiddenCanopy ? Terrain.HiddenCanopy->Corner : INDEX_NONE;
        if (Corner == Previous)
            return;

        auto* Turrets = Terrain.FortressTowerTurrets.Get();
        if (Terrain.HiddenCanopy)
        {
            const auto& Saved = *Terrain.HiddenCanopy;
            const auto& Slots = Terrain.FortressRoundTowers[Saved.Corner];
            Bodies->UpdateInstanceTransform(Slots.BodyInstance, Saved.Body, false, true, true);
            if (Turrets && Saved.Turret)
                Turrets->UpdateInstanceTransform(Slots.TurretInstance, *Saved.Turret, false, true, true);
            Terrain.HiddenCanopy.Reset();
        }
        FTransform Body;
        if (!Terrain.FortressRoundTowers.IsValidIndex(Corner) ||
            !Bodies->GetInstanceTransform(Terrain.FortressRoundTowers[Corner].BodyInstance, Body))
        {
            Open->SetVisibility(false);
            return;
        }

        const auto& Slots = Terrain.FortressRoundTowers[Corner];
        auto& Saved = Terrain.HiddenCanopy.Emplace(FBoardVisual::FHiddenCanopy{Corner, Body, {}});
        const auto Hide = [](UInstancedStaticMeshComponent& Component, int32 Index, FTransform Pose)
        {
            Pose.SetScale3D(FVector::ZeroVector);
            Component.UpdateInstanceTransform(Index, Pose, false, true, true);
        };
        Hide(*Bodies, Slots.BodyInstance, Body);
        FTransform Turret;
        if (Turrets && Slots.TurretInstance != INDEX_NONE && Turrets->GetInstanceTransform(Slots.TurretInstance, Turret))
        {
            Saved.Turret = Turret;
            Hide(*Turrets, Slots.TurretInstance, Turret);
        }
        Open->SetRelativeTransform(Body);
        Open->SetVisibility(true);
    }

    void SetFortressDamage(const battle::World* World, battle::UnitId OverviewMage)
    {
        SetFortressTowerCanopy(World, OverviewMage);
        if (World && Terrain.FortressDamageTick && World->tick == Terrain.FortressDamageTick.GetValue())
            return;
        if (World)
            Terrain.FortressDamageTick = World->tick;
        else
            Terrain.FortressDamageTick.Reset();
        const auto Collapsed = [World](int32 Segment)
        {
            return World && Segment >= 0 && std::size_t(Segment) < World->siege_segments.size() &&
                World->siege_segments[Segment].remaining_hits == 0;
        };
        if (!Terrain.FortressWalls.IsEmpty())
        {
            for (int32 Index = 0; Index < Terrain.FortressWallSegments.Num(); ++Index)
            {
                const bool bCollapsed = Collapsed(Terrain.FortressWallSegments[Index]);
                if (Terrain.CollapsedWalls[Index] == bCollapsed)
                    continue;
                if (bCollapsed)
                    Terrain.ActiveWallCollapses.Add(Index, World->tick);
                else
                {
                    Terrain.ActiveWallCollapses.Remove(Index);
                    if (auto* Walls = Terrain.FortressWalls[Index].Get())
                        Walls->UpdateInstanceTransform(Terrain.FortressWallInstances[Index], Terrain.FortressIntactWalls[Index], false, true, true);
                }
                Terrain.CollapsedWalls[Index] = bCollapsed;
            }
            if (World)
                for (auto It = Terrain.ActiveWallCollapses.CreateIterator(); It; ++It)
                {
                    constexpr double CollapseTicks = .75 * FRegimentBattlePlayback::StepsPerSecond;
                    const double Progress = FMath::Clamp((double(World->tick) - double(It.Value())) / CollapseTicks, 0., 1.);
                    const int32 Index = It.Key();
                    if (auto* Walls = Terrain.FortressWalls[Index].Get())
                        Walls->UpdateInstanceTransform(Terrain.FortressWallInstances[Index], FortressCollapsePose(Terrain.FortressIntactWalls[Index], Progress),
                        false, true, true);
                    if (Progress >= 1.)
                        It.RemoveCurrent();
                }
        }
        for (auto& Outer : DaykanOuterGates)
        {
            const bool bOpen = Collapsed(Outer.Segment);
            if (auto* Gate = Outer.Component.Get(); Gate && bOpen != Outer.bOpen && PlayFortressGate(*Gate, bOpen))
                Outer.bOpen = bOpen;
        }
        const auto& Outer = Terrain.OuterGatehouse;
        // A saved battle from before the second gate retains its single panel at the entrance.
        const bool bSinglePalaepaphosGate = World && Outer.Segment != INDEX_NONE &&
            std::size_t(Outer.Segment) >= World->siege_segments.size();
        if (auto* Inner = Terrain.Gatehouse.Component.Get())
            Inner->SetVisibility(!bSinglePalaepaphosGate);
        for (auto* Visual : {&Terrain.Gatehouse, &Terrain.OuterGatehouse})
        {
            const int32 Segment = bSinglePalaepaphosGate ? Terrain.Gatehouse.Segment : Visual->Segment;
            const bool bOpen = Collapsed(Segment);
            if (auto* Gate = Visual->Component.Get(); Gate && bOpen != Visual->bOpen && PlayFortressGate(*Gate, bOpen))
                Visual->bOpen = bOpen;
        }
    }

    void SetExterior(USceneComponent& Parent, FSurroundingLandscape Landscape, FBoardSurfaceMaterials Survey = {})
    {
        if (!Shapes[int32(EShape::HorizonBroadleaf)])
        {
            if (auto* Basic = LoadObject<UMaterialInterface>(nullptr,
                TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
            {
                Shapes[int32(EShape::HorizonBroadleaf)].Reset(MakeHorizonTreeMesh(*Parent.GetOwner(), *Basic, false));
                Shapes[int32(EShape::HorizonConifer)].Reset(MakeHorizonTreeMesh(*Parent.GetOwner(), *Basic, true));
            }
        }
        for (auto& Batch : Landscape.Landmarks)
        {
            auto* Existing = Landscape.Groves.FindByPredicate([&Batch](const FShapeBatch& Other)
            {
                return Other.Shape == Batch.Shape && Other.Color == Batch.Color;
            });
            if (Existing)
                Existing->Instances.Append(MoveTemp(Batch.Instances));
            else
                Landscape.Groves.Add(MoveTemp(Batch));
        }
        Exterior = CreateVisual(&Parent, Landscape.Groves, true);
        Survey.bExterior = true;
        if (USceneComponent* Root = Exterior.Root.Get())
        {
            if (!Landscape.VistaBoulders.IsEmpty())
                Landscape.Scenery.Instances.FindOrAdd(TEXT("FieldBoulder")).Append(MoveTemp(Landscape.VistaBoulders));
            AddFieldScenery(*Root, Exterior, Landscape.Scenery, true);
            AddSurface(*Root, Exterior, MoveTemp(Landscape.Ground), Landscape.Materials, true, Survey);
            if (Landscape.InteriorRoads.TriangleCount() > 0)
            {
                constexpr EBoardColor LaneMaterials[] = {EBoardColor::Dust};
                AddSurface(Parent, Terrain, MoveTemp(Landscape.InteriorRoads), LaneMaterials, true, {}, RoadMaterial.Get());
            }
            if (Landscape.ExteriorRoads.TriangleCount() > 0)
            {
                constexpr EBoardColor LaneMaterials[] = {EBoardColor::Dust};
                AddSurface(*Root, Exterior, MoveTemp(Landscape.ExteriorRoads), LaneMaterials, true, {}, RoadMaterial.Get());
            }
        }
        if (!Landscape.Village.IsEmpty())
        {
            Village = CreateVisual(&Parent, Landscape.Village);
            constexpr EBoardColor LaneMaterials[] = {EBoardColor::Dust};
            if (USceneComponent* Root = Village.Root.Get())
                AddSurface(*Root, Village, MoveTemp(Landscape.VillageRoads), LaneMaterials, true, {}, RoadMaterial.Get());
        }
    }

    void UpdateTerrainPalette(battle::MarchTerrain Choice, const battle::MarchField& Field,
        ERegimentRingMapScenery RingSite, bool bMergonWoodland, bool bMire) const
    {
        const FLinearColor Origin(float(BoardOrigin.X), float(BoardOrigin.Y), float(BoardOrigin.Z), 1.f);
        const FLinearColor Meadow = LinearColor(bMire ? RegimentMireLandscape::BareSoil :
            bMergonWoodland ? MergonMeadowColor : TerrainColor(EBoardColor::Meadow, Choice));
        if (auto* Road = RoadMaterial.Get())
        {
            using B = EBoardColor;
            const bool bWaterloo = Choice == battle::MarchTerrain::Waterloo;
            Road->SetVectorParameterValue(TEXT("BoardOrigin"), Origin);
            Road->SetScalarParameterValue(TEXT("RoadTrackDetail"), 1.f);
            Road->SetVectorParameterValue(TEXT("RoadSoil"),
                FMath::Lerp(LinearColor(TerrainColor(B::Dust, Choice)),
                    LinearColor(bWaterloo ? 0xAD9473 : 0x86745B), .35f));
            Road->SetVectorParameterValue(TEXT("RoadVerge"), Meadow);
        }
        const bool bLongBattlefield = Field.HalfWidth() > 140.f;
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(BoardColors); ++Index)
        {
            auto* Material = Colors[Index].Get();
            if (!Material)
                continue;

            const auto Color = EBoardColor(Index);
            // A ford changes movement, but its surface belongs to the same body of water.
            const auto Shade = IsRiverColor(Color) ? EBoardColor::DeepWater : Color;
            FLinearColor BaseColor = Shade == EBoardColor::Meadow ? Meadow : LinearColor(TerrainColor(Shade, Choice));
            using S = ERegimentRingMapScenery;
            if (IsGroundColor(Color))
            {
                switch (RingSite)
                {
                case S::SoLeyl: BaseColor = FMath::Lerp(BaseColor, LinearColor(0x59644E), .60f); break;
                case S::ThirdOutpost: BaseColor = FMath::Lerp(BaseColor, LinearColor(0x947854), .40f); break;
                case S::SaltPillars: BaseColor = FMath::Lerp(BaseColor, LinearColor(0xB7ABA0), .78f); break;
                case S::WatchHill: BaseColor = FMath::Lerp(BaseColor, LinearColor(0x647A55), .54f); break;
                default: break;
                }
            }
            else if (IsRiverColor(Color) && RingSite == S::SoLeyl)
                BaseColor = LinearColor(0x454F39);
            if (bMire)
            {
                if (IsRiverColor(Color))
                    BaseColor = RegimentMireLandscape::IronWater;
                else if (Color == EBoardColor::DistantField)
                    BaseColor = LinearColor(0x60412F);
            }
            Material->SetVectorParameterValue(TEXT("Color"), BaseColor);
            Material->SetScalarParameterValue(TEXT("Roughness"), .89f);
            if (IsGroundColor(Color))
            {
                Material->SetVectorParameterValue(TEXT("BoardOrigin"), Origin);
                const FLinearColor Soil = bMire && Color == EBoardColor::DistantField ? LinearColor(0x513124) :
                    bMergonWoodland && Color == EBoardColor::Meadow ? LinearColor(0x646A4F) : EarthTone(Color, Choice, BaseColor);
                Material->SetVectorParameterValue(TEXT("EarthTone"), Soil);
                const bool bNarvaEarthwork = Choice == battle::MarchTerrain::Narva &&
                    (Color == EBoardColor::BankTurf || Color == EBoardColor::EarthBank || Color == EBoardColor::Ditch);
                const bool bPoltavaEarthwork = Choice == battle::MarchTerrain::Poltava &&
                    (Color == EBoardColor::BankTurf || Color == EBoardColor::EarthBank || Color == EBoardColor::Ditch);
                const float Pattern = bMire && Color == EBoardColor::DistantField ? .0012f : bPoltavaEarthwork ? .0047f : bNarvaEarthwork ? .0017f
                    : Choice == battle::MarchTerrain::SinenaBridge && Color == EBoardColor::Bank ? .0041f
                    : Color == EBoardColor::Dust || Color == EBoardColor::Rut ? .0080f
                    : Choice == battle::MarchTerrain::Borodino
                        ? (Color == EBoardColor::Meadow || Color == EBoardColor::Lawn ? .00032f : .00066f)
                        : bLongBattlefield ? .00022f : .00070f;
                Material->SetScalarParameterValue(TEXT("PatternScale"), Pattern);
            }
            else if (IsRiverColor(Color))
            {
                const bool bAcross = Choice == battle::MarchTerrain::Cannae ||
                    Choice == battle::MarchTerrain::Borodino || Choice == battle::MarchTerrain::Narva;
                Material->SetVectorParameterValue(TEXT("BoardOrigin"), Origin);
                Material->SetVectorParameterValue(TEXT("FlowDirection"),
                    Choice == battle::MarchTerrain::Narva ? FLinearColor(.6f, .8f, 0) :
                    bAcross ? FLinearColor(1, 0, 0) : FLinearColor(0, 1, 0));
                const bool bSinena = Choice == battle::MarchTerrain::SinenaBridge;
                Material->SetVectorParameterValue(TEXT("Sheen"),
                    bMire ? RegimentMireLandscape::CopperGlint :
                    LinearColor(RingSite == S::SoLeyl ? 0x7C8270 : bSinena ? 0x638989 : 0x709DAD));
                Material->SetScalarParameterValue(TEXT("Speed"), bMire ? 21.f : bSinena ? 29.f : 66.f);
                Material->SetScalarParameterValue(TEXT("SurfaceBreakup"), bMire || bSinena ? 1.f : 0.f);
            }
        }
    }

    UDynamicMeshComponent* AddSurface(USceneComponent& Parent, FBoardVisual& Visual,
        UE::Geometry::FDynamicMesh3 Mesh, TConstArrayView<EBoardColor> Materials, bool bBackground = false,
        const FBoardSurfaceMaterials& Survey = {}, UMaterialInterface* Override = nullptr) const
    {
        AActor* Actor = Owner.Get();
        if (!Actor || Mesh.TriangleCount() == 0)
            return nullptr;
        auto* Component = NewObject<UDynamicMeshComponent>(Actor, NAME_None, RF_Transient);
        Component->SetMobility(EComponentMobility::Movable);
        Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Component->SetCanEverAffectNavigation(false);
        if (bBackground)
            ConfigureLandscapePrimitive(*Component);
        for (int32 Index = 0; Index < Materials.Num(); ++Index)
        {
            UMaterialInterface* Material = Colors[int32(Materials[Index])].Get();
            const bool bNarvaShore = ActiveTerrain == battle::MarchTerrain::Narva && Materials[Index] == EBoardColor::Bank;
            if (Survey.SaltCrust && IsGroundColor(Materials[Index]))
                Material = Survey.SaltCrust;
            else if ((Survey.bSurveyCoast && UsesCoastalSurvey(Materials[Index])) ||
                (Survey.bSurveyRiver && (IsRiverColor(Materials[Index]) || bNarvaShore)))
                Material = Survey.Ground;
            else if (Survey.bExterior)
            {
                if (auto* Paint = PaintedShapeMaterial(Materials[Index], Survey))
                    Material = Paint;
            }
            else if (Survey.Ground && UsesSurveyGroundSlot(Index))
                Material = Survey.Ground;
            else if (Survey.Soil && Index == int32(ERegimentGroundMaterial::Field))
                Material = Survey.Soil;
            else if (Survey.River && Index == int32(ERegimentGroundMaterial::Water))
                Material = Survey.River;
            Component->SetMaterial(Index, Override ? Override : Material);
        }
        Component->SetMesh(MoveTemp(Mesh));
        Actor->AddInstanceComponent(Component);
        Component->SetupAttachment(&Parent);
        Component->RegisterComponent();
        Visual.Surfaces.Add(Component);
        return Component;
    }

    void AddMireDetails(USceneComponent& Root, RegimentMireLandscape::FDetails Details)
    {
        auto* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
        const auto DryLayer = [&](UE::Geometry::FDynamicMesh3 Mesh, FName Tag, TConstArrayView<uint32> Shades,
            bool bDistant = false)
        {
            TArray<EBoardColor, TInlineAllocator<8>> Slots;
            Slots.Init(EBoardColor::Timber, Shades.Num());
            if (auto* Component = AddSurface(Root, Terrain, MoveTemp(Mesh), Slots, bDistant))
            {
                Component->ComponentTags.Add(Tag);
                if (Base)
                    for (int32 Slot = 0; Slot < Shades.Num(); ++Slot)
                    {
                        auto* Material = UMaterialInstanceDynamic::Create(Base, Component);
                        Material->SetVectorParameterValue(TEXT("Color"), LinearColor(Shades[Slot]));
                        Component->SetMaterial(Slot, Material);
                    }
            }
        };
        constexpr uint32 ReedColors[] = {0x592F18, 0x9D5B27, 0x6E3618, 0xAD6C34, 0x4A2816, 0x844723, 0x4F2213, 0x7F3C1E};
        constexpr uint32 BarkColors[] = {0x3D2D24, 0x584337, 0x776151};
        // The narrow blades shade each other poorly in the tactical shadow map and flood its VSM page queue.
        DryLayer(MoveTemp(Details.Sedge), TEXT("MireSedge"), ReedColors, true);
        DryLayer(MoveTemp(Details.DistantSedge), TEXT("MireSedge"), ReedColors, true);
        DryLayer(MoveTemp(Details.Deadwood), TEXT("MireDeadwood"), BarkColors);
        constexpr EBoardColor PoolSlots[] = {EBoardColor::DeepWater, EBoardColor::DeepWater};
        if (auto* Component = AddSurface(Root, Terrain, MoveTemp(Details.Pools), PoolSlots, true))
        {
            Component->ComponentTags.Add(TEXT("MirePools"));
            if (auto* Water = Colors[int32(EBoardColor::DeepWater)].Get())
            {
                auto* Pool = UMaterialInstanceDynamic::Create(Water->Parent, Component);
                Pool->CopyParameterOverrides(Water);
                Pool->SetScalarParameterValue(TEXT("Speed"), 4.f);
                Pool->SetVectorParameterValue(TEXT("Sheen"), FLinearColor(.42f, .135f, .039f));
                Component->SetMaterial(0, Pool);
                auto* Margin = UMaterialInstanceDynamic::Create(Water->Parent, Component);
                Margin->CopyParameterOverrides(Pool);
                Margin->SetVectorParameterValue(TEXT("Color"), FLinearColor(.027f, .010f, .005f));
                Margin->SetVectorParameterValue(TEXT("Sheen"), FLinearColor(.106f, .030f, .009f));
                Component->SetMaterial(1, Margin);
            }
        }
    }

    void AddGrass(USceneComponent& Parent, battle::MarchTerrain Choice, const TArray<FTransform>& Instances,
        std::span<const battle::Obstacle> Areas, bool bMergonWoodland)
    {
        AActor* Actor = Owner.Get();
        UStaticMesh* Mesh = GrassMesh.Get();
        if (!Actor || !Mesh)
            return;

        const auto AddGrassLayer = [&](UStaticMesh* LayerMesh, const TArray<FTransform>& Layer,
            FLinearColor Tint, int32 CullDistance, FLinearColor Accent = FLinearColor::Transparent, bool bFlight = false)
        {
            if (!LayerMesh || Layer.IsEmpty())
                return;
            auto* Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(Actor, NAME_None, RF_Transient);
            Component->SetMobility(EComponentMobility::Movable);
            ConfigureLandscapePrimitive(*Component);
            Component->SetGenerateOverlapEvents(false);
            Component->SetCullDistances(0, CullDistance);
            Component->SetStaticMesh(LayerMesh);
            if (!bFlight)
                Component->SetWorldPositionOffsetDisableDistance(2500);
            if (auto* Material = UMaterialInstanceDynamic::Create(LayerMesh->GetMaterial(0), Component))
            {
                Material->SetVectorParameterValue(TEXT("Color"), Tint);
                if (Accent.A > 0.f)
                {
                    Material->SetVectorParameterValue(TEXT("Accent"), Accent);
                    Material->SetScalarParameterValue(TEXT("HeadTint"), 1.f);
                }
                if (bFlight)
                    Material->SetScalarParameterValue(TEXT("Flight"), 1.f);
                Component->SetMaterial(0, Material);
            }
            Actor->AddInstanceComponent(Component);
            Component->SetupAttachment(&Parent);
            Component->bAutoRebuildTreeOnInstanceChanges = false;
            Component->AddInstances(Layer, false, false, false);
            Component->BuildTreeIfOutdated(false, false);
            Component->RegisterComponent();
            Terrain.Meshes.Add(Component);
        };

        const EBoardColor Floor = Choice == battle::MarchTerrain::Cannae ? EBoardColor::Plain : EBoardColor::Meadow;
        const FLinearColor Ground = LinearColor(bMergonWoodland ? MergonMeadowColor : TerrainColor(Floor, Choice));
        const bool bBorodino = Choice == battle::MarchTerrain::Borodino;
        const bool bDried = bBorodino || HasDrySurroundings(Choice);
        if (bBorodino)
        {
            TArray<FTransform> Short, Tall;
            for (const auto& Instance : Instances)
                (Instance.GetScale3D().Z < .96 ? Short : Tall).Add(Instance);
            AddGrassLayer(Mesh, Short, FMath::Lerp(Ground, LinearColor(0x77633C), .80f), 3350,
                LinearColor(0xBB9E5E));
            AddGrassLayer(Mesh, Tall, FMath::Lerp(Ground, LinearColor(0x545834), .77f),
                RegimentGrassCullDistanceCm, LinearColor(0xA6A566));
        }
        else if (Choice == battle::MarchTerrain::Palaepaphos)
            AddGrassLayer(Mesh, Instances, LinearColor(0x9C8954), RegimentGrassCullDistanceCm,
                LinearColor(0xC4AB6E));
        else
            AddGrassLayer(Mesh, Instances, FMath::Lerp(Ground, LinearColor(bDried ? 0x76633B : 0x425632),
                .75f), RegimentGrassCullDistanceCm, LinearColor(bDried ? 0xB49B5E : 0x98A563));

        const auto Details = BuildRegimentMeadowDetails(Choice, Instances, Areas);
        AddGrassLayer(SeedHeadMesh.Get(), Details.SeedHeads,
            LinearColor(bDried ? 0x87744E : 0x566744), RegimentMeadowCullDistanceCm,
            LinearColor(bDried ? 0xB9A16B : 0xCDB984));
        AddGrassLayer(ButterflyMesh.Get(), Details.Butterflies, LinearColor(0x665440), RegimentButterflyCullDistanceCm,
            LinearColor(bDried ? 0xBC9152 : 0xD4C28D), true);
    }

    void AddMarkerLabel(FBoardVisual& Visual, uint64 Id, float Height, float OffsetY, FColor Color) const
    {
        AActor* Actor = Owner.Get();
        USceneComponent* Root = Visual.Root.Get();
        if (!Actor || !Root)
            return;

        auto* Label = NewObject<UTextRenderComponent>(Actor, NAME_None, RF_Transient);
        Label->SetMobility(EComponentMobility::Movable);
        Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Label->SetCanEverAffectNavigation(false);
        Label->SetCastShadow(false);
        Label->SetText(FText::AsNumber(MissionTeamSlot(int32(Id - 1)) + 1));
        Label->SetHorizontalAlignment(EHTA_Center);
        Label->SetVerticalAlignment(EVRTA_TextCenter);
        Label->SetWorldSize(132.f);
        Label->SetTextRenderColor(Color);
        Actor->AddInstanceComponent(Label);
        Label->SetupAttachment(Root);
        // Keep the numeral readable from overhead while the regiment turns.
        Label->SetAbsolute(false, true, false);
        Label->SetRelativeLocation(FVector(0, OffsetY, Height));
        Label->SetRelativeRotation(FRotator(78, -90, 0));
        Label->RegisterComponent();
        Visual.Label = Label;
    }

    FBoardSurfaceMaterials PrepareGround(battle::MarchTerrain Choice, const battle::MarchField& Field,
        std::span<const battle::Obstacle> Areas, AActor& Actor)
    {
        using T = battle::MarchTerrain;
        const bool bBorodino = Choice == T::Borodino;
        auto* Base = LoadObject<UMaterialInterface>(nullptr, bBorodino
            ? TEXT("/Game/Battle/Materials/Terrain/M_RegimentSurvey.M_RegimentSurvey")
            : TEXT("/Game/Battle/Materials/Terrain/M_RegimentMappedGround.M_RegimentMappedGround"),
            nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (!Base)
            return {};
        using S = ERegimentRingMapScenery;
        const bool bWatchHill = ActiveRingSite == S::WatchHill;
        const bool bSiteGround = bWatchHill || ActiveRingSite == S::ThirdOutpost;
        const bool bPalaepaphos = Choice == T::Palaepaphos;
        if (bPalaepaphos && (!PalaepaphosAtlas.IsValid() || CachedPalaepaphosField != Field))
        {
            PalaepaphosAtlas.Reset(BuildRegimentPalaepaphosSurvey(Field, Areas));
            CachedPalaepaphosField = Field;
        }
        const bool bDressedField = Choice == T::SinenaBridge || Choice == T::Poltava;
        UTexture2D* SurveyAtlas = bDressedField ? MakeDressedFieldAtlas(Field, Areas, Choice == T::SinenaBridge) :
            bSiteGround ? BuildRegimentRingGround(ActiveRingSite, Field) : nullptr;
        if (!SurveyAtlas)
        {
            SurveyAtlas = bPalaepaphos ? PalaepaphosAtlas.Get() :
                LoadGroundSurvey(Choice == T::SinenaBridge ? T::OpenField : Choice);
        }
        const TStrongObjectPtr<UTexture2D> Atlas(SurveyAtlas);
        if (!Atlas.IsValid())
            return {};

        const auto MakeSurface = [&]()
        {
            auto* Material = UMaterialInstanceDynamic::Create(Base, &Actor);
            if (Material)
            {
                Material->SetTextureParameterValue(TEXT("SurveyAtlas"), Atlas.Get());
                Material->SetVectorParameterValue(TEXT("BoardOrigin"),
                    FLinearColor(float(BoardOrigin.X), float(BoardOrigin.Y), float(BoardOrigin.Z), 1.f));
                const double Scale = bPalaepaphos ? RegimentPalaepaphosSurveyScale : 1.;
                Material->SetVectorParameterValue(TEXT("SurveySizeCm"),
                    FLinearColor(float(Scale * Cm * Field.width_m), float(Scale * Cm * Field.height_m), 0.f, 0.f));
                if (ActiveRingSite == S::SoLeyl)
                {
                    FLinearColor MarshTone = LinearColor(0x697663);
                    MarshTone.A = .72f;
                    Material->SetVectorParameterValue(TEXT("Accent"), MarshTone);
                }
                if (bPalaepaphos)
                {
                    Material->SetScalarParameterValue(TEXT("DetailSizeCm"), 290.f);
                    Material->SetScalarParameterValue(TEXT("DetailStrength"), .72f);
                    Material->SetScalarParameterValue(TEXT("Roughness"), .94f);
                }
                if (bSiteGround)
                {
                    Material->SetScalarParameterValue(TEXT("DetailSizeCm"), bWatchHill ? 270.f : 180.f);
                    Material->SetScalarParameterValue(TEXT("DetailStrength"), bWatchHill ? .82f : .94f);
                    Material->SetScalarParameterValue(TEXT("Roughness"), bWatchHill ? .93f : .96f);
                }
                if (bDressedField)
                {
                    Material->SetScalarParameterValue(TEXT("DetailSizeCm"), 235.f);
                    Material->SetScalarParameterValue(TEXT("DetailStrength"), .92f);
                    Material->SetScalarParameterValue(TEXT("Roughness"), .94f);
                }
            }
            return Material;
        };

        FBoardSurfaceMaterials Result;
        auto* Ground = MakeSurface();
        if (!Ground)
            return Result;
        Result.Ground = Ground;
        const bool bStockSurvey = bStockMap && ActivePaintedTerrain.IsEmpty() && ActiveRingSite == S::None;
        Result.bSurveyRiver = Choice != T::SinenaBridge && ConfigureSurveyRiver(*Ground, Choice, Field, Areas, bStockSurvey);
        if (!bBorodino)
        {
            if (Choice == T::Sekigahara)
                Ground->SetScalarParameterValue(TEXT("ValleyLandscape"), 1.f);
            if (Choice == T::Thermopylae)
            {
                const FName CoastParameter(TEXT("CoastLandscape"));
                float CoastDefault = 0.f;
                Result.bSurveyCoast = Base->GetScalarParameterValue(FMaterialParameterInfo(CoastParameter), CoastDefault);
                if (Result.bSurveyCoast)
                    Ground->SetScalarParameterValue(CoastParameter, 1.f);
            }
            if (Choice == T::Peipus)
            {
                const FName LakeParameter(TEXT("LakeLandscape"));
                float LakeDefault = 0.f;
                Result.bSurveyLake = Base->GetScalarParameterValue(FMaterialParameterInfo(LakeParameter), LakeDefault);
                if (Result.bSurveyLake)
                    Ground->SetScalarParameterValue(LakeParameter, 1.f);
                else if (auto* Ice = MakeSurface())
                {
                    FLinearColor Accent = LinearColor(0x8DADBA);
                    Accent.A = .92f;
                    Ice->SetVectorParameterValue(TEXT("Accent"), Accent);
                    Ice->SetScalarParameterValue(TEXT("DetailSizeCm"), 900.f);
                    Ice->SetScalarParameterValue(TEXT("DetailStrength"), .17f);
                    Ice->SetScalarParameterValue(TEXT("Roughness"), .51f);
                    Ice->SetScalarParameterValue(TEXT("Specular"), .22f);
                    Result.Ice = Ice;
                }
            }
            return Result;
        }

        const FName RiverParameters[] = {FName(TEXT("RiverRectA")), FName(TEXT("RiverRectB")), FName(TEXT("RiverRectC"))};
        TArray<FLinearColor, TInlineAllocator<UE_ARRAY_COUNT(RiverParameters)>> RiverRects;
        for (const auto& Area : Areas)
            if (Area.feature == battle::TerrainFeature::River)
                RiverRects.Emplace(float(Area.min_x * Cm), float(Area.min_y * Cm),
                    float(Area.max_x * Cm), float(Area.max_y * Cm));
        float RiverSurfaceDefault = 0.f;
        const bool bSurveyShore = !Result.bSurveyRiver && RiverRects.Num() == UE_ARRAY_COUNT(RiverParameters) &&
            Base->GetScalarParameterValue(FMaterialParameterInfo(TEXT("RiverSurface")), RiverSurfaceDefault);
        const auto SetShore = [&](UMaterialInstanceDynamic* Material, bool bRiver = false)
        {
            if (!Material || !bSurveyShore)
                return;
            Material->SetScalarParameterValue(TEXT("ShoreEnabled"), 1.f);
            Material->SetScalarParameterValue(TEXT("RiverSurface"), bRiver ? 1.f : 0.f);
            for (int32 Index = 0; Index < RiverRects.Num(); ++Index)
                Material->SetVectorParameterValue(RiverParameters[Index], RiverRects[Index]);
        };
        auto* Soil = MakeSurface();
        if (Soil)
            Soil->SetScalarParameterValue(TEXT("PackedSoil"), 1.f);
        Result.Soil = Soil;
        SetShore(Ground);
        SetShore(Soil);
        if (bSurveyShore)
            if (auto* River = MakeSurface())
            {
                SetShore(River, true);
                River->SetScalarParameterValue(TEXT("Roughness"), .39f);
                River->SetScalarParameterValue(TEXT("Specular"), .25f);
                Result.River = River;
            }
        return Result;
    }

    void SetTerrain(battle::MarchTerrain Choice, const battle::MarchField& Field, const FGuid& MissionId = {},
        TConstArrayView<battle::Obstacle> PaintedTerrain = {}, const FMissionPreset* Draft = nullptr,
        bool bPracticeField = false)
    {
        AActor* Actor = Owner.Get();
        using S = ERegimentRingMapScenery;
        const S RequestedRingSite = RegimentRingMapSceneryFor(MissionId, Choice);
        const bool bPairedSinena = RequestedRingSite == S::PairedSinenaBridge &&
            Field.HalfWidth() > 66.f && Field.HalfHeight() > 23.f;
        const S RingSite = RequestedRingSite == S::PairedSinenaBridge && !bPairedSinena ?
            S::SinenaBridge : RequestedRingSite;
        const auto* MergonLayout = RegimentMergon::FindLayout(MissionId);
        const auto* MergonFortress = MergonLayout && MergonLayout->Fortress ? &*MergonLayout->Fortress : nullptr;
        FGuid VistaMissionId = MissionId;
        if (Draft)
            VistaMissionId = Draft->Id.IsValid() ? Draft->Id : Draft->HistoricalIdentity;
        const bool bStockDraft = !Draft || (VistaMissionId.IsValid() && !Draft->EditableCopyId.IsValid() &&
            Draft->PaintedTerrain.IsEmpty() && Draft->Era.Id != MagicalMedievalEraId);
        const bool bStockVistas = !bPracticeField && bStockDraft && UsesStockVistas(Choice, bStockMap, RingSite, PaintedTerrain.IsEmpty()) &&
            IsStockVistaMission(VistaMissionId);
        if (!Actor || (Choice == ActiveTerrain && Field == ActiveField && RingSite == ActiveRingSite &&
            MergonLayout == ActiveMergonLayout && bStockVistas == bActiveStockVistas &&
            bPracticeField == bActivePracticeField && Terrain.Root.IsValid() &&
            ActivePaintedTerrain.Num() == PaintedTerrain.Num() &&
            (PaintedTerrain.IsEmpty() || std::equal(ActivePaintedTerrain.GetData(),
                ActivePaintedTerrain.GetData() + ActivePaintedTerrain.Num(), PaintedTerrain.GetData()))))
            return;

        ClearMarkers();
        RoutePreview.Destroy();
        Exterior.Destroy();
        Village.Destroy();
        RallyFlags.Destroy();
        PaintedTrees.Destroy();
        Terrain.Destroy();
        ActiveTerrain = Choice;
        ActiveField = Field;
        ActiveRingSite = RingSite;
        ActiveMergonLayout = MergonLayout;
        bActivePracticeField = bPracticeField;
        bActiveStockVistas = bStockVistas;
        ActivePaintedTerrain.Reset();
        if (!PaintedTerrain.IsEmpty())
            ActivePaintedTerrain.Append(PaintedTerrain.GetData(), PaintedTerrain.Num());
        const bool bDaykan = Choice == battle::MarchTerrain::EasternDaykan;
        if (!bDaykan && HasDaykanScenery())
        {
            ReleaseDaykanScenery();
            Actor->GetWorld()->FlushLevelStreaming(EFlushLevelStreamingType::Visibility);
        }
        bool bAuthoredDaykan = false;
        FRegimentFieldScenery Scenery;
        if (bDaykan)
        {
            const auto Fortress = battle::MarchFortressLayout(Field, Choice);
            bAuthoredDaykan = LoadDaykanScenery(*Actor, Fortress);
            if (bAuthoredDaykan)
                Scenery.Fortress(Fortress);
        }
        const bool bMergonWoodland = MissionId == MissionFirstEncounterId ||
            (MergonLayout && MergonLayout->LandmarkKind == EMergonLandmark::Relic);
        UpdateTerrainPalette(Choice, Field, RingSite, bMergonWoodland, MergonFortress != nullptr);
        auto Areas = RegimentVisualTerrainAreas(Choice, Field);
        const auto Hill = battle::MarchHill(Choice, Field);
        if (MergonLayout)
        {
            RegimentMergon::AppendTerrain(MissionId, Areas);
            Scenery.Mergon(*MergonLayout, Choice, Areas, [&](const FVector2D& At)
            {
                if (MergonFortress)
                    return MergonFortress->GroundHeightCm(At);
                return Hill ? Cm * battle::HillHeight(*Hill, {float(At.X / Cm), float(At.Y / Cm), 0.f}) : 0.;
            });
        }
        PalaepaphosEarthworks.Reset();
        if (Choice == battle::MarchTerrain::Palaepaphos)
            for (const auto& Area : Areas)
                if (Area.feature == battle::TerrainFeature::RedoubtRamp || Area.feature == battle::TerrainFeature::RedoubtBank)
                    PalaepaphosEarthworks.Add(Area);
        FBoardSurfaceMaterials Survey;
        UE::Geometry::FDynamicMesh3 SinenaArchitecture;
        if (bAuthoredDaykan || MergonFortress)
            Terrain = CreateVisual(Actor->GetRootComponent(), {});
        else
        {
            if (RingSite != S::SaltPillars && !bMergonWoodland)
                Survey = PrepareGround(Choice, Field, Areas, *Actor);
            if (Choice == battle::MarchTerrain::SinenaBridge)
            {
                Survey.BridgeAshlar = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortAshlar.M_FortAshlar"));
                Survey.BridgeLimestone = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortLimestone.M_FortLimestone"));
                DressSinenaBanks(Scenery, FVector2D(Cm * Field.HalfWidth(), Cm * Field.HalfHeight()));
            }
            if (RingSite == S::SaltPillars)
            {
                if (auto* Salt = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/Game/Battle/Materials/Terrain/M_RegimentSaltCrust.M_RegimentSaltCrust")))
                {
                    if (auto* Material = UMaterialInstanceDynamic::Create(Salt, Actor))
                    {
                        Material->SetVectorParameterValue(TEXT("BoardOrigin"), FLinearColor(BoardOrigin.X, BoardOrigin.Y, BoardOrigin.Z));
                        Survey.SaltCrust = Material;
                    }
                }
            }
            const bool bFortress = battle::MarchHasFortress(Choice);
            const bool bPaintedRiver = Survey.bSurveyRiver && (Choice != battle::MarchTerrain::Cannae || bStockMap);
            const bool bContinuousGround = Survey.Ground || bMergonWoodland || RingSite == S::SaltPillars;
            auto Batches = MakeTerrain(Choice, Field, bContinuousGround,
                Survey.bSurveyLake, bStockMap || bFortress ? &Scenery : nullptr, bPaintedRiver, Scenery.RelicPlinthTop,
                bPairedSinena);
            if (bPairedSinena)
                SinenaArchitecture = MakeSinenaArchitecture(Batches);
            if (Scenery.RelicPlinthTop)
                AddRelicChalice(Batches, *Scenery.RelicPlinthTop);
            Terrain = CreateVisual(Actor->GetRootComponent(), Batches, false, Survey);
            AddRegimentRingFieldScenery(Scenery, RingSite, Choice, Field);
        }
        const FVector2D HalfExtent(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
        if (bStockMap && RingSite == S::None && PaintedTerrain.IsEmpty() && !MergonFortress)
        {
            const auto GroundAt = [&](const FVector2D& P)
            {
                return Hill ? Cm * battle::HillHeight(*Hill, {float(P.X / Cm), float(P.Y / Cm), 0.f}) : 0.;
            };
            RegimentAncientKit::DressField(Scenery, Choice, HalfExtent, Areas, GroundAt, Survey.bSurveyRiver);
            RegimentMedievalKit::DressField(Scenery, Choice, HalfExtent, Areas, GroundAt, Survey.bSurveyRiver, Survey.bSurveyLake);
        }
        ScreenCover = std::move(Scenery.ScreenCover);
        if ((bAuthoredDaykan || MergonFortress) && !Daylight)
        {
            Daylight = MakeUnique<FRegimentDaylight>();
            Daylight->Initialize(*Actor->GetWorld(), *Actor, BoardOrigin);
        }
        else if (!bAuthoredDaykan && !bStockMap && !MergonFortress)
            Daylight.Reset();
        if (Daylight)
            Daylight->UseProfile(Choice, Field, bStockVistas, MergonFortress != nullptr);
        if (auto* Camera = OverviewCamera.Get())
        {
            const double Distance = DefaultViewDistance * MissionCameraScale(Field);
            const double FocusHeight = Hill && !bAuthoredDaykan ? Hill->height_m * 25.0 : 0.0;
            Camera->SetActorLocation(BoardOrigin + FVector(0, 0, FocusHeight) - Camera->GetActorForwardVector() * Distance);
        }
        if (USceneComponent* Root = Terrain.Root.Get())
        {
            Root->SetAbsolute(true, true, true);
            Root->SetWorldLocationAndRotation(BoardOrigin, FRotator::ZeroRotator);
            Root->SetWorldScale3D(FVector::OneVector);
            const bool bNorthernDressing = bStockVistas && HasNorthernWarDressing(Choice);
            const bool bNapoleonicDressing = bStockVistas && HasNapoleonicVistas(Choice);
            if (!bNorthernDressing && !bNapoleonicDressing)
                AddFieldScenery(*Root, Terrain, Scenery);
            const auto PlacePaintedTerrain = [&](const UE::Geometry::FDynamicMesh3* Ground)
            {
                if (PaintedTerrain.IsEmpty())
                    return;
                auto Painted = MakePaintedTerrain(PaintedTerrain, Hill ? &*Hill : nullptr, Ground);
                AddSurface(*Root, Terrain, MoveTemp(Painted.Ground), PaintedPatchMaterials);
                if (!Painted.Trees.IsEmpty())
                    PaintedTrees = CreateVisual(Root, Painted.Trees);
            };
            if (battle::MarchHasFortress(Choice))
            {
                TArray<FShapeBatch> Banners;
                const auto Fort = battle::MarchFortressLayout(Field, Choice);
                for (const auto Flag : battle::MarchFortressRallyFlags(Fort))
                {
                    using C = EBoardColor;
                    const FVector At(Cm * Flag.x, Cm * Flag.y, Cm * Flag.z);
                    AddShape(Banners, EShape::Cylinder, C::Brass, At + FVector(0., 0., 4.),
                        {145., 145., 8.});
                    AddShape(Banners, EShape::Cylinder, C::WallStone, At + FVector(0., 0., 14.),
                        {70., 70., 28.});
                    AddShape(Banners, EShape::Cylinder, C::Timber, At + FVector(0., 0., 200.),
                        {14., 14., 400.});
                    AddShape(Banners, EShape::Sphere, C::Brass, At + FVector(0., 0., 411.),
                        {28., 28., 28.});
                    AddShape(Banners, EShape::Box, C::Timber, At + FVector(0., 0., 365.),
                        {180., 12., 12.});
                    AddShape(Banners, EShape::Box, C::Orange, At + FVector(0., 0., 276.),
                        {156., 7., 174.});
                    AddShape(Banners, EShape::Box, C::Ivory, At + FVector(0., 0., 281.),
                        {103., 9., 21.});
                    AddShape(Banners, EShape::Box, C::Ivory, At + FVector(0., 0., 281.),
                        {21., 9., 103.});
                }
                RallyFlags = CreateVisual(Root, Banners);
            }
            if (bAuthoredDaykan)
            {
                PlacePaintedTerrain(nullptr);
                // Work in the same unscaled centimetres as the streamed mesh and its local-space turf.
                const double Scale = DaykanScenery->LevelTransform.GetScale3D().X;
                const FVector2D Skirt(FMath::Max(15000., HalfExtent.X / Scale), FMath::Max(15000., HalfExtent.Y / Scale));
                Survey.Ground = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/BattleScenery/Maps/CastleTown/Art/M_TownGround.M_TownGround"));
                SetExterior(*Root, MakeSurroundingLandscape(Choice, Skirt, nullptr, {}, true, false, false, true), Survey);
                if (USceneComponent* ExteriorRoot = Exterior.Root.Get())
                    ExteriorRoot->SetRelativeScale3D(FVector(Scale));
                if (!Exterior.Surfaces.IsEmpty() && Exterior.Surfaces[0].IsValid())
                    Exterior.Surfaces[0]->SetRelativeRotation(FRotator(0., 90., 0.));
                return;
            }
            using B = EBoardColor;
            using T = battle::MarchTerrain;
            const auto Tracks = Choice == T::Borodino ? BuildRegimentBorodinoTracks(Field)
                : TArray<FRegimentScenicTrack>{};
            const auto PlantMeadow = [&](const UE::Geometry::FDynamicMesh3* Surface)
            {
                if (bStockMap && GrassMesh.Get() && RingSite != S::SaltPillars)
                {
                    const bool bExtendedApproach = bStockVistas &&
                        (Choice == T::Okehazama || Choice == T::Chaeronea || Choice == T::Poltava || Choice == T::Borodino);
                    auto MeadowOverrides = bExtendedApproach ? VistaRoadAreas(Choice, Field, Areas) :
                        PaintedTerrain.IsEmpty() ? std::vector<battle::Obstacle>{} : Areas;
                    for (const auto& Area : PaintedTerrain)
                        MeadowOverrides.push_back(Area);
                    const auto& MeadowAreas = bExtendedApproach || !PaintedTerrain.IsEmpty() ? MeadowOverrides : Areas;
                    AddGrass(*Root, Choice, BuildRegimentGrassTransforms(Choice, Field, Hill ? &*Hill : nullptr,
                        MeadowAreas, Tracks, Surface), MeadowAreas, bMergonWoodland);
                }
            };
            if (MergonFortress)
            {
                auto Ground = MergonFortress->BuildGround(HalfExtent);
                auto River = MergonFortress->BuildRiver(Ground);
                PlacePaintedTerrain(&Ground);
                FBoardSurfaceMaterials Paint;
                Paint.DistantGround = Colors[int32(B::DistantField)].Get();
                if (auto* Base = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/Game/Battle/Materials/Terrain/M_RegimentMappedGround.M_RegimentMappedGround")))
                {
                    // Share the mud atlas with the exterior, including the authored river banks.
                    const FVector2D SurveySize = 2.64 * HalfExtent;
                    const TStrongObjectPtr<UTexture2D> Atlas(
                        RegimentMireLandscape::BuildSoilAtlas(*MergonFortress, SurveySize, Areas));
                    if (Atlas.IsValid())
                    {
                        auto* Material = UMaterialInstanceDynamic::Create(Base, Actor);
                        Material->SetTextureParameterValue(TEXT("SurveyAtlas"), Atlas.Get());
                        Material->SetVectorParameterValue(TEXT("BoardOrigin"),
                            FLinearColor(BoardOrigin.X, BoardOrigin.Y, BoardOrigin.Z, 1.));
                        Material->SetVectorParameterValue(TEXT("SurveySizeCm"),
                            FLinearColor(SurveySize.X, SurveySize.Y, 0., 0.));
                        Material->SetTextureParameterValue(TEXT("DetailTile"), RegimentMireLandscape::BuildMudDetail());
                        Material->SetScalarParameterValue(TEXT("DetailSizeCm"), 232.f);
                        Material->SetScalarParameterValue(TEXT("DetailStrength"), 1.18f);
                        Material->SetScalarParameterValue(TEXT("Roughness"), .91f);
                        Material->SetScalarParameterValue(TEXT("Specular"), .045f);
                        Paint.Ground = Material;
                    }
                }
                const auto AddWater = [&](UE::Geometry::FDynamicMesh3 Mesh, bool bExterior)
                {
                    if (Mesh.TriangleCount() == 0)
                        return;
                    constexpr B WetMaterials[] = {B::DeepWater, B::DeepWater, B::DeepWater};
                    AddSurface(*Root, Terrain, MoveTemp(Mesh), WetMaterials, bExterior);
                    auto* Water = Colors[int32(B::DeepWater)].Get();
                    auto* Surface = Terrain.Surfaces.Last().Get();
                    if (!Water || !Surface)
                        return;
                    const FLinearColor Directions[] = {{.7071f, .7071f, 0.f}, {1.f, 0.f, 0.f}};
                    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Directions); ++Index)
                    {
                        auto* Downstream = UMaterialInstanceDynamic::Create(Water->Parent, Actor);
                        Downstream->CopyParameterOverrides(Water);
                        Downstream->SetVectorParameterValue(TEXT("FlowDirection"), Directions[Index]);
                        Surface->SetMaterial(Index + 1, Downstream);
                    }
                };
                TOptional<FSurroundingLandscape> Surroundings;
                if (bStockMap)
                    Surroundings.Emplace(MakeSurroundingLandscape(Choice, HalfExtent, &Ground, Areas,
                        true, false, false, true, RingSite, PaintedTerrain.IsEmpty(), bStockVistas,
                        bPracticeField, MergonFortress));
                auto Wetland = RegimentMireLandscape::BuildDetails(*MergonFortress, HalfExtent, Areas, Ground,
                    Surroundings ? &Surroundings->Ground : nullptr);
                if (Surroundings)
                {
                    AddWater(MergonFortress->BuildRiver(Surroundings->Ground), true);
                    SetExterior(*Root, MoveTemp(*Surroundings), Paint);
                }
                constexpr B GroundMaterials[] = {B::Meadow, B::BankTurf, B::Scree, B::Limestone, B::RockSeam};
                static_assert(UE_ARRAY_COUNT(GroundMaterials) == int32(EMergonFortGround::Count));
                AddSurface(*Root, Terrain, MoveTemp(Ground), GroundMaterials, false, {}, Paint.Ground);
                AddWater(MoveTemp(River), false);
                constexpr B StoneMaterials[] = {B::WallStone};
                auto* Paving = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortPaving.M_FortPaving"));
                auto* Ashlar = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortAshlar.M_FortAshlar"));
                AddSurface(*Root, Terrain, MergonFortress->BuildPaving(), StoneMaterials, false, {}, Paving);
                AddSurface(*Root, Terrain, MergonFortress->BuildMasonry(), StoneMaterials, false, {}, Ashlar);
                constexpr B StoneworkMaterials[] = {B::WallPale, B::WallStone, B::PaphosShadow};
                if (auto* Stonework = AddSurface(*Root, Terrain, RegimentMireStone::BuildStonework(Scenery), StoneworkMaterials))
                {
                    Stonework->ComponentTags.Add(TEXT("MergonFortressStonework"));
                    if (auto* Limestone = LoadObject<UMaterialInterface>(nullptr,
                        TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortLimestone.M_FortLimestone")))
                        Stonework->SetMaterial(0, Limestone);
                    if (Ashlar)
                        Stonework->SetMaterial(1, Ashlar);
                    if (auto* Shadow = LoadObject<UMaterialInterface>(nullptr,
                        TEXT("/BattleScenery/Meshes/RoyalCastle/Materials/M_Shadow.M_Shadow")))
                        Stonework->SetMaterial(2, Shadow);
                }
                for (const auto& Mesh : Terrain.Meshes)
                    if (auto* Component = Mesh.Get())
                        RegimentMireStone::Apply(*Component, BoardOrigin);
                for (const auto& Surface : Terrain.Surfaces)
                    if (auto* Component = Surface.Get())
                        RegimentMireStone::Apply(*Component, BoardOrigin);
                for (const auto& Gate : {Terrain.OpenGatehouse.Component, Terrain.OpenLowerGatehouse.Component})
                    if (auto* Component = Gate.Get())
                        RegimentMireStone::Apply(*Component, BoardOrigin);
                AddMireDetails(*Root, MoveTemp(Wetland));
                return;
            }
            if (Choice == T::SinenaBridge)
            {
                auto Banks = MakeSinenaBanks(HalfExtent);
                PlacePaintedTerrain(&Banks);
                if (bStockMap)
                    SetExterior(*Root, MakeSurroundingLandscape(Choice, HalfExtent, &Banks, Areas,
                        Survey.Ground != nullptr, false, false, true, RingSite), Survey);
                constexpr B BankMaterials[] = {B::Meadow};
                Survey.bExterior = true;
                AddSurface(*Root, Terrain, MoveTemp(Banks), BankMaterials, false, Survey);
                constexpr B ArchitectureMaterials[] = {B::WallStone, B::WallPale, B::PaphosShadow, B::Orange, B::Brass,
                    B::WallMortar, B::PaphosShadow};
                AddSurface(*Root, Terrain, MoveTemp(SinenaArchitecture), ArchitectureMaterials, false, Survey);
                constexpr B PavingMaterials[] = {B::WallStone};
                auto* Paving = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortPaving.M_FortPaving"));
                AddSurface(*Root, Terrain, MakeSinenaPaving(HalfExtent), PavingMaterials, false, {}, Paving);
                constexpr B RoadMaterials[] = {B::Dust};
                AddSurface(*Root, Terrain, MakeSinenaRoads(HalfExtent), RoadMaterials, true, {}, RoadMaterial.Get());
                return;
            }
            const bool bHasGroundMesh = Hill || battle::MarchUsesDetailedTerrain(Choice) || Survey.bSurveyRiver ||
                Choice == T::OpenField || Choice == T::Cannae;
            if (bHasGroundMesh)
            {
                auto Mesh = BuildRegimentGroundMesh(Hill ? &*Hill : nullptr, HalfExtent.X, HalfExtent.Y, Areas,
                    Choice == T::Thermopylae,
                    Choice == T::Narva || Choice == T::Poltava || Choice == T::Nordlingen, Choice == T::Palaepaphos);
                if (bNorthernDressing || bNapoleonicDressing)
                {
                    using namespace UE::Geometry;
                    const FDynamicMeshAABBTree3 Ground(&Mesh, true);
                    const double RayZ = Mesh.GetBounds().Max.Z + 100.;
                    const auto GroundAt = [&](FVector2D P) -> TOptional<double>
                    {
                        double Time = 0.;
                        int32 Triangle = INDEX_NONE;
                        if (!Ground.FindNearestHitTriangle(FRay3d({P.X, P.Y, RayZ}, -FVector::UpVector), Time, Triangle))
                            return {};
                        if (bNapoleonicDressing)
                        {
                            using G = ERegimentGroundMaterial;
                            const auto Material = G(Mesh.Attributes()->GetMaterialID()->GetValue(Triangle));
                            if (Material == G::Water || Material == G::Ford || Material == G::Marsh)
                                return {};
                        }
                        return RayZ - Time;
                    };
                    if (bNorthernDressing)
                        Scenery.DressNorthernField(Choice, HalfExtent, Areas, [&](const FVector2D& P)
                        {
                            if (const auto GroundZ = GroundAt(P))
                                return *GroundZ;
                            return Hill ? Cm * battle::HillHeight(*Hill, {float(P.X / Cm), float(P.Y / Cm), 0.f}) : 0.;
                        }, Survey.bSurveyRiver);
                    else
                    {
                        const auto AccentAreas = Choice == T::Borodino ? VistaRoadAreas(Choice, Field, Areas)
                            : std::vector<battle::Obstacle>{};
                        Scenery.DressNapoleonicField(Choice, HalfExtent, AccentAreas.empty() ? Areas : AccentAreas,
                            GroundAt, [&](FVector2D P, double Margin) { return RegimentNearScenicTrack(P, Tracks, Margin); });
                    }
                    AddFieldScenery(*Root, Terrain, Scenery);
                }
                PlacePaintedTerrain(&Mesh);
                PlantMeadow(&Mesh);
                if (bStockMap)
                    SetExterior(*Root, MakeSurroundingLandscape(Choice, HalfExtent, &Mesh, Areas,
                        Survey.Ground != nullptr || bMergonWoodland, Survey.bSurveyLake, Survey.bSurveyRiver, true, RingSite,
                        PaintedTerrain.IsEmpty(), bStockVistas, bPracticeField), Survey);
                const B BaseGround = Choice == T::Cannae ? B::Plain : Choice == T::Palaepaphos ? B::DryGrass : B::Meadow;
                const B GroundMaterials[] = {BaseGround,
                    B::Stubble, B::Dust, B::Harvest, MergonLayout && !bMergonWoodland ? B::PineShade : BaseGround,
                    B::DeepWater, B::Ford, MergonLayout ? B::MarshSurface : B::Bank,
                    B::Ditch, B::EarthBank, B::BankTurf, B::Scree, B::Limestone};
                static_assert(UE_ARRAY_COUNT(GroundMaterials) == SurveyFieldMaterialSlot);
                static_assert(SurveyFieldMaterialSlot == RegimentBorodinoFirstGroundTone);
                if (Survey.Ground)
                {
                    MarkScenicFieldsForSurvey(Mesh, Areas,
                        Choice == T::Alesia || Choice == T::Narva || Choice == T::Nordlingen ||
                            Choice == T::Borodino || Choice == T::Palaepaphos || Choice == T::Poltava,
                        Choice == T::Palaepaphos);
                    TArray<B> SurveyMaterials;
                    SurveyMaterials.Append(GroundMaterials, UE_ARRAY_COUNT(GroundMaterials));
                    SurveyMaterials.Add(B::Meadow);
                    AddSurface(*Root, Terrain, MoveTemp(Mesh), SurveyMaterials, Choice == T::Borodino, Survey);
                }
                else if (Choice == T::Borodino)
                {
                    ApplyRegimentBorodinoGroundPattern(Mesh, Areas);
                    TArray<B> BorodinoMaterials;
                    BorodinoMaterials.Append(GroundMaterials, UE_ARRAY_COUNT(GroundMaterials));
                    const B Tones[] = {B::Lawn, B::DryGrass, B::Stubble, B::Harvest};
                    BorodinoMaterials.Append(Tones, UE_ARRAY_COUNT(Tones));
                    AddSurface(*Root, Terrain, MoveTemp(Mesh), BorodinoMaterials, true);
                }
                else
                    AddSurface(*Root, Terrain, MoveTemp(Mesh), GroundMaterials, false, Survey);
                if (Choice == T::Thermopylae && Hill)
                {
                    constexpr B RockMaterials[] = {B::Scree, B::Limestone, B::RockSeam};
                    AddSurface(*Root, Terrain, MakeThermopylaeOutcrops(*Hill, Areas), RockMaterials);
                }
                if (Choice == T::Palaepaphos)
                {
                    constexpr B Masonry[] = {B::Scree, B::Limestone, B::WallPale};
                    AddSurface(*Root, Terrain, BuildRegimentPalaepaphosMasonry(Hill ? &*Hill : nullptr, Areas), Masonry);
                }
            }
            else if (bStockMap)
            {
                SetExterior(*Root,
                    MakeSurroundingLandscape(Choice, HalfExtent, nullptr, Areas, Survey.Ground != nullptr,
                        Survey.bSurveyLake, Survey.bSurveyRiver, true, RingSite,
                        PaintedTerrain.IsEmpty(), bStockVistas, bPracticeField), Survey);
            }

            if (Choice == T::StoneWalls)
            {
                constexpr B WallMaterials[] = {B::WallMortar, B::WallStone, B::WallPale, B::WallCap};
                const auto Walls = battle::MarchObstacles(Choice, Field);
                AddSurface(*Root, Terrain, BuildRegimentWallMesh(Walls), WallMaterials);
                for (const auto& Crossing : battle::MarchCrossings)
                    Areas.push_back({-19.5f, Crossing.y - 2.2f, 19.5f, Crossing.y + 2.2f, false, battle::TerrainFeature::Road});
            }
            constexpr B RoadMaterials[] = {B::Dust};
            // Surveyed river routes and the worn gate path are painted into the ground.
            FLinearColor StreamRoads;
            const bool bStockSurvey = bStockMap && RingSite == S::None && PaintedTerrain.IsEmpty();
            const bool bPaintedRoad = Survey.Ground && (Choice == T::Palaepaphos ||
                HasBakedFordApproaches(Choice, Field, bStockSurvey, Survey.bSurveyRiver) ||
                ((Choice == T::River || Choice == T::Granicus || Choice == T::Lesnaya) &&
                    Survey.Ground->GetVectorParameterValue(
                        FMaterialParameterInfo(TEXT("StreamRoadCentersCm")), StreamRoads) && StreamRoads.A > 0.f));
            if (!bPaintedRoad && !(bStockMap && Choice == T::Patay) && !(bStockVistas && HasStockVistaRoads(Choice)))
                AddSurface(*Root, Terrain,
                    BuildRegimentRoadMesh(Hill ? &*Hill : nullptr, HalfExtent.X, HalfExtent.Y, Areas),
                    RoadMaterials, true, {}, RoadMaterial.Get());
            if (!Tracks.IsEmpty())
            {
                AddSurface(*Root, Terrain, BuildRegimentScenicTrackMesh(Hill ? &*Hill : nullptr, Tracks),
                    RoadMaterials, true, {}, RoadMaterial.Get());
            }
            if (!bHasGroundMesh)
            {
                PlacePaintedTerrain(nullptr);
                PlantMeadow(nullptr);
            }
        }
    }

    void Update(TConstArrayView<FMarchBoardMarker> Markers, uint64 Selected)
    {
        USceneComponent* Root = Terrain.Root.Get();
        if (!Root || !Owner.IsValid())
            return;

        TSet<uint64> VisibleIds;
        for (const FMarchBoardMarker& Marker : Markers)
        {
            if (!Marker.bVisible)
                continue;

            VisibleIds.Add(Marker.Id);
            FRegimentVisual& Visual = Regiments.FindOrAdd(Marker.Id);
            if (!Visual.Token.Root.IsValid() || Visual.Team != Marker.Team)
            {
                Visual.Destroy();
                Visual.Team = Marker.Team;
                Visual.Token = CreateVisual(Root, MakeToken(Marker.Team));
                AddMarkerLabel(Visual.Token, Marker.Id, 410.f, 40.f, FColor(255, 248, 218));
                Visual.Selection = CreateVisual(Visual.Token.Root.Get(), MakeSelection());
            }

            if (USceneComponent* Token = Visual.Token.Root.Get())
            {
                Token->SetWorldLocationAndRotation(Marker.Position, FRotator(0.0, Marker.YawDegrees, 0.0));
                Token->SetWorldScale3D(FVector(Marker.SizeScale.X, Marker.SizeScale.Y, 1.0));
            }
            if (USceneComponent* Selection = Visual.Selection.Root.Get())
                Selection->SetVisibility(Marker.Id == Selected, true);

            if (Marker.Waypoint.IsSet())
            {
                if (!Visual.Waypoint.Root.IsValid())
                {
                    Visual.Waypoint = CreateVisual(Root, MakeWaypoint());
                    AddMarkerLabel(Visual.Waypoint, Marker.Id, 400.f, 0.f, FColor(255, 220, 136));
                }
                if (USceneComponent* Waypoint = Visual.Waypoint.Root.Get())
                    Waypoint->SetWorldLocation(Marker.Waypoint.GetValue());
            }
            else if (Visual.Waypoint.Root.IsValid())
            {
                Visual.Waypoint.Destroy();
            }
        }

        for (auto It = Regiments.CreateIterator(); It; ++It)
        {
            if (!VisibleIds.Contains(It.Key()))
            {
                It.Value().Destroy();
                It.RemoveCurrent();
            }
        }
    }

    void SetRoutePreview(TConstArrayView<FMarchBoardRouteSegment> Segments)
    {
        USceneComponent* Root = Terrain.Root.Get();
        if (!Root || (RouteSegments.Num() == Segments.Num() &&
            (Segments.IsEmpty() || std::equal(RouteSegments.GetData(),
                RouteSegments.GetData() + RouteSegments.Num(), Segments.GetData()))))
            return;

        if (!RoutePreview.Root.IsValid())
        {
            const TArray<FShapeBatch> Batches{
                {EShape::Box, EBoardColor::RouteOpen, {}},
                {EShape::Box, EBoardColor::RouteBlocked, {}}
            };
            RoutePreview = CreateVisual(Root, Batches);
        }

        const auto Hill = battle::MarchHill(ActiveTerrain, ActiveField);
        const auto* Fortress = ActiveMergonLayout && ActiveMergonLayout->Fortress ? &*ActiveMergonLayout->Fortress : nullptr;
        const std::span<const battle::Obstacle> Earthworks(PalaepaphosEarthworks.GetData(),
            size_t(PalaepaphosEarthworks.Num()));
        const auto SurfacePoint = [&](const FVector& World)
        {
            const FVector Local = World - BoardOrigin;
            if (Fortress)
                return FVector(Local.X, Local.Y, 66. + Fortress->WalkingHeightCm({Local.X, Local.Y}));
            const auto Meters = battle::Vec3{float(Local.X / Cm), float(Local.Y / Cm), 0.f};
            const double Relief = Earthworks.empty() ? 0.0
                : RegimentPalaepaphosReliefCm(Earthworks, FVector2D(Local.X, Local.Y));
            return FVector(Local.X, Local.Y, 66.0 + Relief + (Hill ? Cm * battle::HillHeight(*Hill, Meters) : 0.0));
        };
        TArray<FTransform> Instances[2];
        for (const auto& Segment : Segments)
        {
            const double Distance = FVector::Dist2D(Segment.From, Segment.To);
            if (Distance < 1.0)
                continue;
            const int32 Count = FMath::CeilToInt(Distance / (Segment.bReachable ? 165.0 : 85.0));
            auto& Batch = Instances[Segment.bReachable ? 0 : 1];
            const int32 PartStep = Segment.bReachable ? 1 : 2;
            for (int32 Part = 0; Part < Count; Part += PartStep)
            {
                const FVector From = SurfacePoint(FMath::Lerp(Segment.From, Segment.To, double(Part) / Count));
                const FVector To = SurfacePoint(FMath::Lerp(Segment.From, Segment.To, double(Part + 1) / Count));
                const FVector Direction = To - From;
                Batch.Emplace(Direction.Rotation(), (From + To) / 2.0,
                    FVector((Direction.Length() + 2.0) / Cm, .34, .055));
            }
        }
        for (int32 Batch = 0; Batch < RoutePreview.Meshes.Num(); ++Batch)
            if (auto* Mesh = RoutePreview.Meshes[Batch].Get())
            {
                Mesh->SetCastShadow(false);
                Mesh->ClearInstances();
                Mesh->AddInstances(Instances[Batch], false, false, false);
            }
        RouteSegments.Reset(Segments.Num());
        RouteSegments.Append(Segments.GetData(), Segments.Num());
    }

    void ClearMarkers()
    {
        SetRoutePreview({});
        for (auto& Pair : Regiments)
            Pair.Value.Destroy();
        Regiments.Reset();
    }

    TWeakObjectPtr<AActor> Owner;
    const FVector BoardOrigin;
    TWeakObjectPtr<ACameraActor> OverviewCamera;
    struct FDaykanGateVisual
    {
        TWeakObjectPtr<USkeletalMeshComponent> Component;
        int32 Segment;
        bool bOpen;
    };
    TWeakObjectPtr<ULevelStreamingDynamic> DaykanScenery;
    TArray<FDaykanGateVisual> DaykanOuterGates;
    TStrongObjectPtr<UStaticMesh> GrassMesh;
    TStrongObjectPtr<UStaticMesh> SeedHeadMesh;
    TStrongObjectPtr<UStaticMesh> ButterflyMesh;
    TStrongObjectPtr<UMaterialInstanceDynamic> RoadMaterial;
    TStrongObjectPtr<UTexture2D> PalaepaphosAtlas;
    battle::MarchField CachedPalaepaphosField;
    TStrongObjectPtr<UStaticMesh> Shapes[int32(EShape::Count)];
    TStrongObjectPtr<UMaterialInstanceDynamic> Colors[int32(EBoardColor::Count)];
    FBoardVisual Terrain;
    FBoardVisual RallyFlags;
    FBoardVisual PaintedTrees;
    std::vector<battle::SceneryCover> ScreenCover;
    TArray<battle::Obstacle, TInlineAllocator<2>> PalaepaphosEarthworks;
    FBoardVisual Exterior;
    FBoardVisual Village;
    TUniquePtr<FRegimentDaylight> Daylight;
    bool bStockMap = false;
    FBoardVisual RoutePreview;
    TArray<FMarchBoardRouteSegment> RouteSegments;
    bool bActivePracticeField = false;
    battle::MarchTerrain ActiveTerrain = battle::MarchTerrain::River;
    const FMergonLayout* ActiveMergonLayout = nullptr;
    battle::MarchField ActiveField;
    TArray<battle::Obstacle> ActivePaintedTerrain;
    ERegimentRingMapScenery ActiveRingSite = ERegimentRingMapScenery::None;
    bool bActiveStockVistas = false;
    TMap<uint64, FRegimentVisual> Regiments;
};

FRegimentMarchBoard::FRegimentMarchBoard(AActor& Owner, const FVector& Origin, bool bWithOverviewCamera)
    : Scene(MakeUnique<FScene>(Owner, Origin, bWithOverviewCamera))
{
}

FRegimentMarchBoard::~FRegimentMarchBoard() = default;

std::span<const battle::SceneryCover> FRegimentMarchBoard::GetScreenCover() const
{
    return Scene->ScreenCover;
}

std::span<const battle::Obstacle> FRegimentMarchBoard::GetPalaepaphosEarthworks() const
{
    const auto& Areas = Scene->PalaepaphosEarthworks;
    return {Areas.GetData(), size_t(Areas.Num())};
}

TUniquePtr<FRegimentMarchBoard> FRegimentMarchBoard::CreateStandalone(AActor& Owner, const FVector& Origin)
{
    const UWorld* World = Owner.GetWorld();
    return World && IsStockBattleMap(*World) ? MakeUnique<FRegimentMarchBoard>(Owner, Origin, false)
        : TUniquePtr<FRegimentMarchBoard>();
}

void FRegimentMarchBoard::SetTerrain(battle::MarchTerrain Terrain, const battle::MarchField& Field, const FGuid& MissionId,
    TConstArrayView<battle::Obstacle> PaintedTerrain, bool bPracticeField)
{
    Scene->SetTerrain(Terrain, Field, MissionId, PaintedTerrain, nullptr, bPracticeField);
}

void FRegimentMarchBoard::SetTerrain(const FMissionPreset& Draft, ERegimentBoardTerrainContext Context)
{
    using C = ERegimentBoardTerrainContext;
    // The setup preview uses authored scenery for the read-only Mergon episodes.
    const bool bStoryPreview = Draft.IsReadOnly() && RegimentMergon::FindEpisode(Draft.Id);
    const FGuid RingMissionId = Context == C::SetupPreview && !bStoryPreview ? FGuid{} : Draft.Id;
    const auto Paint = Context == C::Battle ? TConstArrayView<battle::Obstacle>(Draft.PaintedTerrain) :
        TConstArrayView<battle::Obstacle>{};
    const bool bPracticeField = Context == C::Battle && Draft.Tutorial == ERegimentTutorial::Artillery;
    Scene->SetTerrain(Draft.Terrain, Draft.Field, RingMissionId, Paint, &Draft, bPracticeField);
}

bool FRegimentMarchBoard::HasDaykanScenery() const
{
    return Scene->HasDaykanScenery();
}

void FRegimentMarchBoard::SetFortressDamage(const battle::World* World, uint64 OverviewMage)
{
    Scene->SetFortressDamage(World, {OverviewMage});
}

void FRegimentMarchBoard::Update(TConstArrayView<FMarchBoardMarker> Markers, uint64 Selected)
{
    Scene->Update(Markers, Selected);
}

void FRegimentMarchBoard::SetRoutePreview(TConstArrayView<FMarchBoardRouteSegment> Segments)
{
    Scene->SetRoutePreview(Segments);
}

void FRegimentMarchBoard::ClearMarkers()
{
    Scene->ClearMarkers();
}

ACameraActor* FRegimentMarchBoard::GetOverviewCamera() const
{
    return Scene->OverviewCamera.Get();
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPaintedTerrainBoardTest, "RegimentBattle.Presentation.PaintedTerrain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPaintedTerrainBoardTest::RunTest(const FString&)
{
    using F = battle::TerrainFeature;
    using T = battle::MarchTerrain;
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    AActor* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector);
        Board.SetTerrain(T::OpenField, {});
        const int32 GroundSurfaces = TInlineComponentArray<UDynamicMeshComponent*>(Owner).Num();
        const int32 BaseInstances = TInlineComponentArray<UInstancedStaticMeshComponent*>(Owner).Num();
        const battle::Obstacle Paint[] = {
            {-28.f, 10.f, -15.f, 21.f, false, F::Forest},
            {12.f, -18.f, 22.f, -8.f, false, F::PloughedField},
            {22.f, 8.f, 29.f, 16.f, false, F::Marsh},
            {14.f, 19.f, 32.f, 22.f, false, F::Road}
        };
        Board.SetTerrain(T::OpenField, {}, {}, Paint);
        TestEqual(TEXT("Painted surfaces render on top of the existing map"),
            TInlineComponentArray<UDynamicMeshComponent*>(Owner).Num(), GroundSurfaces + 1);
        TestTrue(TEXT("Painted forest places visible tree geometry"),
            TInlineComponentArray<UInstancedStaticMeshComponent*>(Owner).Num() > BaseInstances);
        Board.SetTerrain(T::OpenField, {});
        TestEqual(TEXT("Reloading the same map without strokes removes the painted surface"),
            TInlineComponentArray<UDynamicMeshComponent*>(Owner).Num(), GroundSurfaces);
        TestEqual(TEXT("Reloading the same map without strokes removes the painted forest"),
            TInlineComponentArray<UInstancedStaticMeshComponent*>(Owner).Num(), BaseInstances);
    }
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDaykanSceneryTest, "RegimentBattle.Presentation.DaykanScenery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDaykanSceneryTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    AActor* Owner = World->SpawnActor<AActor>();
    const FVector Origin(300., 32000., 200.);
    {
        FRegimentMarchBoard Board(*Owner, Origin);
        Board.SetTerrain(T::EasternDaykan, {360, 260});
        TestTrue(TEXT("Daykan displays the authored level"), Board.HasDaykanScenery());
        TestEqual(TEXT("Daykan has one streamed level instance"), World->GetStreamingLevels().Num(), 1);
        if (World->GetStreamingLevels().Num() == 1)
        {
            const auto* Scenery = World->GetStreamingLevels()[0];
            TestTrue(TEXT("The authored citadel gate overlaps the simulation gate"),
                Scenery->LevelTransform.TransformPosition(FVector(-2000., 500., 0.)).Equals(
                    Origin + FVector(-500., -2000., 0.)));
            int32 Panes = 0;
            int32 Shutters = 0;
            if (const ULevel* Level = Scenery->GetLoadedLevel())
                for (const AActor* Actor : Level->Actors)
                {
                    const auto* House = Actor ? Actor->FindComponentByClass<UStaticMeshComponent>() : nullptr;
                    if (!House || !House->GetStaticMesh() || House->GetStaticMesh()->GetFName() != TEXT("Farmhouse"))
                        continue;
                    for (int32 Slot = 0; Slot < House->GetNumMaterials(); ++Slot)
                        if (GetNameSafe(House->GetStaticMesh()->GetMaterial(Slot)) == TEXT("MI_Field_Glass"))
                        {
                            ++Panes;
                            Shutters += GetNameSafe(House->GetMaterial(Slot)) == TEXT("MI_Field_Timber");
                        }
                }
            TestTrue(TEXT("Every streamed farmhouse pane is shuttered"), Panes > 0 && Panes == Shutters);
            bool bHorizonGround = false;
            if (const ULevel* Level = Scenery->GetLoadedLevel())
                for (const AActor* Actor : Level->Actors)
                {
                    const auto* Ground = Actor ? Actor->FindComponentByClass<UStaticMeshComponent>() : nullptr;
                    if (Ground && Ground->GetStaticMesh() &&
                        Ground->GetStaticMesh()->GetFName() == FName(TEXT("TownGround")))
                    {
                        float Start = 0.f;
                        bHorizonGround = Ground->GetMaterial(0) && Ground->GetMaterial(0)->GetScalarParameterValue(
                            FMaterialParameterInfo(TEXT("HorizonStartCm")), Start) && Start > 10000.f && Start < 15000.f;
                        break;
                    }
                }
            TestTrue(TEXT("The authored paint feathers into local terrain before the UV skirt"), bHorizonGround);
        }
        bool bCloudShadows = false;
        const FMaterialParameterInfo CloudStrength(TEXT("CloudShadowStrength"));
        for (TActorIterator<ADirectionalLight> It(World); It; ++It)
        {
            const auto* Light = It->GetLightComponent();
            float Strength = 0.f;
            if (Light->LightFunctionMaterial &&
                Light->LightFunctionMaterial->GetScalarParameterValue(CloudStrength, Strength) && Strength >= .62f)
                bCloudShadows = true;
        }
        TestTrue(TEXT("Streamed Daykan projects moving cloud shadows onto the town"), bCloudShadows);
        const TInlineComponentArray<UDynamicMeshComponent*> Surfaces(Owner);
        if (TestEqual(TEXT("Only the exterior ridges supplement the authored ground"), Surfaces.Num(), 1))
        {
            const auto* Surface = Surfaces[0];
            TestTrue(TEXT("The ridges are visual only"), Surface->GetCollisionEnabled() == ECollisionEnabled::NoCollision &&
                !Surface->CanEverAffectNavigation());
            const auto* Mesh = Surface->GetMesh();
            bool bOutside = true;
            for (const int32 Id : Mesh->VertexIndicesItr())
            {
                const FVector P = Surface->GetComponentTransform().TransformPosition(Mesh->GetVertex(Id)) - Origin;
                bOutside &= FMath::Abs(P.X) >= 17999.99 || FMath::Abs(P.Y) >= 12999.99;
            }
            TestTrue(TEXT("Daykan retains its authored playing surface"), bOutside);
            TestTrue(TEXT("The broken skyline uses a bounded mesh"),
                Mesh->GetBounds().Max.Z > 9000. && Mesh->TriangleCount() < 45000);
        }
        Board.SetTerrain(T::EasternDaykan, {360, 260});
        TestEqual(TEXT("Reopening Daykan retains a single level"), World->GetStreamingLevels().Num(), 1);
        Board.SetTerrain(T::OpenField, {360, 260});
        World->FlushLevelStreaming();
        TestEqual(TEXT("Leaving Daykan removes the streamed level"), World->GetStreamingLevels().Num(), 0);
        TestFalse(TEXT("Leaving Daykan restores the host's daylight"), bool(TActorIterator<ADirectionalLight>(World)));
    }
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDaykanHighlandsTest, "RegimentBattle.Presentation.DaykanHighlands",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDaykanHighlandsTest::RunTest(const FString&)
{
    constexpr auto Map = battle::MarchTerrain::EasternDaykan;
    const FVector2D Half(18000., 15000.);
    const auto Layout = MakeSurroundingLandscape(Map, Half, nullptr, {}, true, false, false, true);
    int32 Near = 0, Far = 0, Foot = 0;
    bool bExterior = true;
    for (const auto& Batch : Layout.Groves)
    {
        TestFalse(TEXT("Distant woods cast no dynamic shadows"), Batch.bCastShadow);
        for (const auto& Instance : Batch.Instances)
        {
            const FVector P = Instance.GetLocation();
            const double Gap = FMath::Max(FMath::Abs(P.X) - Half.X, FMath::Abs(P.Y) - Half.Y);
            bExterior &= Gap > 1500.;
            if (P.Y < -Half.Y && Gap < 5800. && FMath::Abs(P.X + 2500.) < 9800.)
                ++Foot;
            if (Gap < 20000.)
                ++Near;
            else
                ++Far;
        }
    }
    TestTrue(TEXT("Foothills and ridgelines both carry woods"), Near > 300 && Far > 300);
    TestTrue(TEXT("Woods descend into the approach visible from the walls"), Foot > 45);
    TestTrue(TEXT("The woods leave the battlefield clear"), bExterior && Layout.Scenery.ScreenCover.empty());
    TestTrue(TEXT("Trees share a bounded set of batches"), Near + Far <= 3600 && Layout.Groves.Num() <= 6);
    const auto* Crags = Layout.Scenery.Instances.Find(TEXT("FieldBoulder"));
    TestTrue(TEXT("Exposed stone breaks the slopes"), Crags && Crags->Num() > 40 && Crags->Num() <= 390);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFortressCollapseTest, "RegimentBattle.Presentation.FortressCollapse",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFortressCollapseTest::RunTest(const FString&)
{
    const FTransform Wall(FRotator(0., 90., 0.), FVector(60., 180., 0.));
    TestTrue(TEXT("At the breach tick the module is intact"), FortressCollapsePose(Wall, 0.).Equals(Wall));
    const auto Falling = FortressCollapsePose(Wall, .5);
    TestTrue(TEXT("Halfway through the collapse the wall sinks and tilts"),
        Falling.GetTranslation().Z < 0. && Falling.GetTranslation().Z > -300. &&
        !Falling.GetRotation().Equals(Wall.GetRotation()));
    TestTrue(TEXT("The collapsed wall is entirely below the battlefield"),
        FortressCollapsePose(Wall, 1.).GetTranslation().Z < -1400.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSurveyCatalogTest, "RegimentBattle.Presentation.SurveyCatalog",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosGroundTest, "RegimentBattle.Presentation.PalaepaphosGround",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosDressingTest, "RegimentBattle.Presentation.PalaepaphosDressing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosDressingTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    constexpr battle::MarchField Field{200, 122};
    const FVector2D HalfExtent(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
    const auto Areas = RegimentVisualTerrainAreas(T::Palaepaphos, Field);
    const auto Ground = BuildRegimentGroundMesh(nullptr, HalfExtent.X, HalfExtent.Y, Areas, false, false, true);
    const auto Exterior = MakeSurroundingLandscape(T::Palaepaphos, HalfExtent, &Ground, Areas,
        true, false, false, true);
    FRegimentFieldScenery Playable;
    MakeTerrain(T::Palaepaphos, Field, true, false, &Playable);

    const auto Near = [](const FRegimentFieldScenery& Layout, FName Mesh, const FBox2D& Zone)
    {
        const auto* Instances = Layout.Instances.Find(Mesh);
        return Instances && Instances->ContainsByPredicate([&](const FTransform& Instance)
        {
            return Zone.IsInside(FVector2D(Instance.GetLocation()));
        });
    };
    const auto HasStones = [&](const FRegimentFieldScenery& Layout, const FBox2D& Zone)
    {
        return Near(Layout, TEXT("FieldFlints"), Zone) || Near(Layout, TEXT("ShaleChips"), Zone);
    };
    for (const auto& House : battle::MarchPalaepaphosHouses(Field))
    {
        const FVector2D Low(Cm * House.min_x, Cm * House.min_y);
        const FVector2D High(Cm * House.max_x, Cm * House.max_y);
        TestTrue(TEXT("A shrub grows beside each rear house"),
            Near(Playable, TEXT("DryThorn"), FBox2D(Low - FVector2D(230.), High + FVector2D(230.))));
        TestFalse(TEXT("Shrubs stay outside rear house foundations"),
            Near(Playable, TEXT("DryThorn"), FBox2D(Low, High)));
    }
    TestTrue(TEXT("Shrubs border the first house in the exterior district"),
        Near(Exterior.Scenery, TEXT("DryThorn"), FBox2D({10200., -4820.}, {11320., -3740.})));
    TestTrue(TEXT("Small stones border the uphill siege road"),
        HasStones(Playable, FBox2D({-1600., 160.}, {-750., 420.})) ||
        HasStones(Playable, FBox2D({-1600., 980.}, {-750., 1240.})));
    TestFalse(TEXT("The middle of the siege road is clear of stones"),
        HasStones(Playable, FBox2D({-1600., 540.}, {-750., 860.})));
    TestTrue(TEXT("Small stones follow the painted east street past the board rim"),
        HasStones(Exterior.Scenery, FBox2D({11300., 245.}, {13000., 530.})) ||
        HasStones(Exterior.Scenery, FBox2D({11300., 975.}, {13000., 1320.})));
    int32 Trees = 0;
    for (const auto& Batch : Exterior.Groves)
        if (Batch.Shape == EShape::Canopy)
            Trees += Batch.Instances.Num();
    TestTrue(TEXT("The surrounding hills have additional tree stands"), Trees > 72);
    TestTrue(TEXT("Exterior scenery has no tactical cover"), Exterior.Scenery.ScreenCover.empty());
    return !HasAnyErrors();
}

bool FRegimentPalaepaphosGroundTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    for (const battle::MarchField Field : {battle::MarchField{200, 122}, battle::MarchField{80, 50}})
    {
        const FVector2D HalfExtent(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
        const auto Areas = RegimentVisualTerrainAreas(T::Palaepaphos, Field);
        const auto Ground = BuildRegimentGroundMesh(nullptr, HalfExtent.X, HalfExtent.Y, Areas, false, false, true);
        const auto Surroundings = MakeSurroundingLandscape(T::Palaepaphos, HalfExtent, &Ground, Areas,
            true, false, false, true);
        TestFalse(TEXT("The stock exterior has grove instances"), Surroundings.Groves.IsEmpty());
        TestFalse(TEXT("The stock exterior has a residential neighborhood"), Surroundings.Village.IsEmpty());
        TestEqual(TEXT("Town lanes are ground paint instead of raised ribbons"), Surroundings.VillageRoads.TriangleCount(), 0);
    }

    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    AActor* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector);
        Board.SetTerrain(T::Palaepaphos, {200, 122});
        UTexture2D* Atlas = nullptr;
        for (const UDynamicMeshComponent* Surface : TInlineComponentArray<UDynamicMeshComponent*>(Owner))
        {
            UTexture* Candidate = nullptr;
            const auto* Material = Surface->GetMaterial(0);
            if (Material && Material->GetTextureParameterValue(FMaterialParameterInfo(TEXT("SurveyAtlas")), Candidate))
            {
                Atlas = Cast<UTexture2D>(Candidate);
                break;
            }
        }
        if (TestNotNull(TEXT("The main fortress ground uses a dedicated survey atlas"), Atlas))
        {
            TestEqual(TEXT("The Palaepaphos atlas matches the 4K survey catalog"),
                FIntPoint(Atlas->GetSizeX(), Atlas->GetSizeY()), FIntPoint(4096, 2048));
            TestEqual(TEXT("The Palaepaphos atlas keeps a full mip chain for the command view"), Atlas->GetNumMips(), 13);
            TestTrue(TEXT("The atlas is generated in game"), Atlas->HasAnyFlags(RF_Transient));
        }
    }
    World->DestroyWorld(false);
    return true;
}

bool FRegimentSurveyCatalogTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    AActor* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector);
        const FMaterialParameterInfo AtlasParameter(TEXT("SurveyAtlas"));
        for (int32 Index = int32(T::River); Index <= int32(T::Okehazama); ++Index)
        {
            const T Terrain = T(Index);
            const TCHAR* Key = RegimentMissionPresets::TerrainKey(Terrain);
            const auto Parsed = RegimentMissionPresets::FindTerrain(Key);
            TestTrue(FString::Printf(TEXT("%s round-trips through the scenario catalogue"), Key), Parsed && *Parsed == Terrain);
            auto* Atlas = LoadGroundSurvey(Terrain);
            if (!TestNotNull(FString::Printf(TEXT("%s has a baked ground map"), Key), Atlas))
                continue;
            TestEqual(FString::Printf(TEXT("%s has a 4096 x 2048 survey source"), Key),
                Atlas->GetImportedSize(), FIntPoint(4096, 2048));

            Board.SetTerrain(Terrain, {380, 250});
            TInlineComponentArray<UMeshComponent*> Meshes(Owner);
            const bool bGeneratedAtlas = Terrain == T::Poltava;
            const bool bHasAtlas = Meshes.ContainsByPredicate([&](const UMeshComponent* Mesh)
            {
                for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
                {
                    UTexture* Applied = nullptr;
                    if (const auto* Material = Mesh->GetMaterial(Slot);
                        Material && Material->GetTextureParameterValue(AtlasParameter, Applied) && Applied &&
                        (bGeneratedAtlas ? Applied->HasAnyFlags(RF_Transient) : Applied == Atlas))
                        return true;
                }
                return false;
            });
            TestTrue(FString::Printf(TEXT("%s displays its survey on the assembled board"), Key), bHasAtlas);
            if (Terrain == T::Waterloo)
            {
                const FMaterialParameterInfo Tracks(TEXT("RoadTrackDetail"));
                TestTrue(TEXT("Waterloo enables visible wheel tracks on the assembled board"),
                    Meshes.ContainsByPredicate([&Tracks](const UMeshComponent* Mesh)
                    {
                        for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
                        {
                            float Value = 0.f;
                            if (const auto* Material = Mesh->GetMaterial(Slot);
                                Material && Material->GetScalarParameterValue(Tracks, Value) && Value > .5f)
                                return true;
                        }
                        return false;
                    }));
            }
            if (Terrain == T::Thermopylae)
            {
                const FMaterialParameterInfo Coast(TEXT("CoastLandscape"));
                TestTrue(TEXT("The coastal survey controls the sea and the slope"), Meshes.ContainsByPredicate(
                    [&Coast](const UMeshComponent* Mesh)
                    {
                        for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
                        {
                            float Value = 0.f;
                            if (const auto* Material = Mesh->GetMaterial(Slot);
                                Material && Material->GetScalarParameterValue(Coast, Value) && Value > .5f)
                                return true;
                        }
                        return false;
                    }));
            }
        }
    }
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

static int32 CountRaisedLandscapeStrips(AActor& Owner)
{
    const auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    int32 Count = 0;
    TInlineComponentArray<UInstancedStaticMeshComponent*> Shapes(&Owner);
    for (const auto* Shape : Shapes)
    {
        if (Shape->GetStaticMesh() != Cube)
            continue;
        for (int32 Instance = 0; Instance < Shape->GetInstanceCount(); ++Instance)
        {
            FTransform Transform;
            if (!Shape->GetInstanceTransform(Instance, Transform))
                continue;
            const FVector Size = Transform.GetScale3D() * Cm;
            if (Size.X > 500.0 && Size.Z <= 4.0)
                ++Count;
        }
    }
    return Count;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSurveyGroundContinuityTest, "RegimentBattle.Presentation.SurveyGroundContinuity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSurveyGroundContinuityTest::RunTest(const FString&)
{
    using G = ERegimentGroundMaterial;
    using T = battle::MarchTerrain;
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    AActor* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector);
        for (const T Terrain : {T::Waterloo, T::OpenField})
        {
            const TCHAR* Key = RegimentMissionPresets::TerrainKey(Terrain);
            Board.SetTerrain(Terrain, {560, 380});
            TInlineComponentArray<UDynamicMeshComponent*> Surfaces(Owner);
            const auto* Ground = Surfaces.FindByPredicate([](const UDynamicMeshComponent* Surface)
            {
                return Surface->GetNumMaterials() > SurveyFieldMaterialSlot;
            });
            if (TestNotNull(FString::Printf(TEXT("%s has a playable survey surface"), Key), Ground))
            {
                auto* Meadow = (*Ground)->GetMaterial(int32(G::Meadow));
                TestTrue(FString::Printf(TEXT("%s shares the meadow material under woodland"), Key),
                    Meadow && Meadow == (*Ground)->GetMaterial(int32(G::Wood)));
                TestTrue(FString::Printf(TEXT("%s shares the meadow material under cultivated ground"), Key),
                    Meadow && Meadow == (*Ground)->GetMaterial(SurveyFieldMaterialSlot));
            }

            TestEqual(FString::Printf(TEXT("%s has no raised strips over the ground atlas"), Key),
                CountRaisedLandscapeStrips(*Owner), 0);
        }

        // Covers both legacy bridge scenes and rivers assembled from individual water areas.
        const T RiverMaps[] = {T::River, T::StirlingBridge, T::Cannae, T::Nagashino, T::Kalka, T::Dorylaeum,
            T::Kawanakajima, T::Narva, T::Lesnaya, T::Austerlitz, T::Borodino, T::Issus, T::Chaeronea,
            T::Hydaspes, T::Granicus, T::Fraustadt, T::Bouvines, T::Castillon};
        for (const T Terrain : RiverMaps)
        {
            Board.SetTerrain(Terrain, {735, 480});
            const TInlineComponentArray<UDynamicMeshComponent*> Surfaces(Owner);
            const auto* Ground = Surfaces.FindByPredicate([](const UDynamicMeshComponent* Surface)
            {
                return Surface->GetNumMaterials() > SurveyFieldMaterialSlot;
            });
            const TCHAR* Key = RegimentMissionPresets::TerrainKey(Terrain);
            if (!TestNotNull(FString::Printf(TEXT("%s has continuous river ground"), Key), Ground))
                continue;
            const auto* Surface = (*Ground)->GetMaterial(int32(G::Meadow));
            TestTrue(FString::Printf(TEXT("%s water, fords and banks share the landscape surface"), Key), Surface &&
                Surface == (*Ground)->GetMaterial(int32(G::Water)) &&
                Surface == (*Ground)->GetMaterial(int32(G::Ford)));
            if (!Surface)
                continue;
            if (battle::MarchHasWaterCrossings(Terrain))
            {
                float HalfWidth = 0.f;
                TestTrue(FString::Printf(TEXT("%s uses the fixed-width channel"), Key),
                    Surface->GetScalarParameterValue(FMaterialParameterInfo(TEXT("StreamHalfWidthCm")), HalfWidth) &&
                    FMath::IsNearlyEqual(HalfWidth, 500.f));
                if (Terrain == T::River)
                {
                    FLinearColor RoadCenters;
                    TestTrue(TEXT("The three continuous land routes meet the two bridges and middle ford"),
                        Surface->GetVectorParameterValue(FMaterialParameterInfo(TEXT("StreamRoadCentersCm")), RoadCenters) &&
                        RoadCenters.Equals(FLinearColor(-2400.f, 0.f, 2400.f, 3.f), .1f));
                    const FMaterialParameterInfo TrackDetail(TEXT("RoadTrackDetail"));
                    TestFalse(TEXT("River crossings have no short floating road sections"),
                        Surfaces.ContainsByPredicate([&](const UDynamicMeshComponent* Piece)
                        {
                            float Detail = 0.f;
                            const auto* Material = Piece->GetMaterial(0);
                            return Material && Material->GetScalarParameterValue(TrackDetail, Detail) && Detail > .5f;
                        }));
                }
            }
            else
            {
                FLinearColor Channels;
                TestTrue(FString::Printf(TEXT("%s binds its authored river areas"), Key),
                    Surface->GetVectorParameterValue(FMaterialParameterInfo(TEXT("StreamRegionInfo")), Channels) &&
                    Channels.R >= 1.f && Channels.R <= 8.f);
            }
        }

        const FMaterialParameterInfo WaterBreakup(TEXT("SurfaceBreakup"));
        for (const T Terrain : {T::SinenaBridge, T::River})
        {
            Board.SetTerrain(Terrain, {316, 200});
            const TInlineComponentArray<UInstancedStaticMeshComponent*> Instances(Owner);
            const auto* Water = Instances.FindByPredicate([&](const UInstancedStaticMeshComponent* Piece)
            {
                float Strength = 0.f;
                const auto* Material = Piece->GetMaterial(0);
                return Material && Material->GetScalarParameterValue(WaterBreakup, Strength) && Strength > .5f;
            });
            TestEqual(TEXT("Only Sinena selects the irregular surface recipe"), Water != nullptr, Terrain == T::SinenaBridge);
        }

        Board.SetTerrain(T::Nagashino, {735, 480});
        TInlineComponentArray<UDynamicMeshComponent*> Surfaces(Owner);
        const auto* Ground = Surfaces.FindByPredicate([](const UDynamicMeshComponent* Surface)
        {
            return Surface->GetNumMaterials() > SurveyFieldMaterialSlot;
        });
        if (TestNotNull(TEXT("Nagashino has a playable survey surface"), Ground))
        {
            const auto* Surface = (*Ground)->GetMaterial(int32(G::Meadow));
            TestTrue(TEXT("Nagashino renders both banks and the stream on a continuous surface"), Surface &&
                Surface == (*Ground)->GetMaterial(int32(G::Water)) &&
                Surface == (*Ground)->GetMaterial(int32(G::Ford)));
            if (Surface)
            {
                float HalfWidth = 0.f;
                FLinearColor FordCenters, FordHalfWidths;
                TestTrue(TEXT("The stream material receives the channel extent in centimetres"),
                    Surface->GetScalarParameterValue(FMaterialParameterInfo(TEXT("StreamHalfWidthCm")), HalfWidth) &&
                    FMath::IsNearlyEqual(HalfWidth, 500.f));
                TestTrue(TEXT("The three Nagashino fords shade the river at the actual crossing coordinates"),
                    Surface->GetVectorParameterValue(FMaterialParameterInfo(TEXT("StreamFordCentersCm")), FordCenters) &&
                    Surface->GetVectorParameterValue(FMaterialParameterInfo(TEXT("StreamFordHalfWidthsCm")), FordHalfWidths) &&
                    FordCenters.Equals(FLinearColor(-6500.f, 0.f, 6500.f, 0.f), .1f) &&
                    FordHalfWidths.Equals(FLinearColor(1700.f, 1900.f, 1700.f, 0.f), .1f));
            }
        }
    }
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCastillonChannelTest, "RegimentBattle.Presentation.LateMedievalKit.CastillonChannel",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCastillonChannelTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    constexpr battle::MarchField Field{765, 510};
    auto* Base = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/Battle/Materials/Terrain/M_RegimentMappedGround.M_RegimentMappedGround"));
    if (!TestNotNull(TEXT("Castillon uses the mapped ground material"), Base))
        return false;
    auto* Surface = UMaterialInstanceDynamic::Create(Base, GetTransientPackage());
    const auto Areas = RegimentVisualTerrainAreas(T::Castillon, Field);
    if (!TestTrue(TEXT("The surveyed channel is configured"), ConfigureSurveyRiver(*Surface, T::Castillon, Field, Areas, true)))
        return false;

    FLinearColor Upstream = FLinearColor::Black, Downstream = FLinearColor::Black, SouthReach = FLinearColor::Black;
    if (!TestTrue(TEXT("The two reaches expose bank coordinates"),
        Surface->GetVectorParameterValue(FMaterialParameterInfo(TEXT("StreamBanks2")), Upstream) &&
        Surface->GetVectorParameterValue(FMaterialParameterInfo(TEXT("StreamBanks3")), Downstream)))
        return false;
    const double HalfX = Cm * Field.HalfWidth();
    TestTrue(TEXT("The old channel shares a wetted cross section at the bend"),
        FMath::IsNearlyEqual(double(Upstream.B), -.775 * HalfX, 1.) &&
        FMath::IsNearlyEqual(double(Upstream.A), -.715 * HalfX, 1.) &&
        FMath::IsNearlyEqual(Upstream.B, Downstream.R, 1.f) &&
        FMath::IsNearlyEqual(Upstream.A, Downstream.G, 1.f));
    TestTrue(TEXT("The southern cross reach stops at its authored bank"),
        Surface->GetVectorParameterValue(FMaterialParameterInfo(TEXT("StreamRegion6")), SouthReach) &&
        FMath::IsNearlyEqual(double(SouthReach.G), -Cm * Field.HalfHeight(), 1.));

    TestTrue(TEXT("Custom or painted Castillon keeps its survey material"),
        ConfigureSurveyRiver(*Surface, T::Castillon, Field, Areas, false));
    FLinearColor Banks = FLinearColor::Black, South = FLinearColor::Black;
    TestTrue(TEXT("Custom or painted Castillon uses the legacy channel bounds"),
        Surface->GetVectorParameterValue(FMaterialParameterInfo(TEXT("StreamBanks2")), Banks) &&
        FMath::IsNearlyEqual(double(Banks.B), -.74 * HalfX, 1.) &&
        FMath::IsNearlyEqual(double(Banks.A), -.68 * HalfX, 1.) &&
        Surface->GetVectorParameterValue(FMaterialParameterInfo(TEXT("StreamRegion6")), South) &&
        FMath::IsNearlyEqual(double(South.G), -Cm * Field.HalfHeight() - 29000., 1.));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHistoricalGroundTest, "RegimentBattle.Presentation.HistoricalGround",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHistoricalGroundTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    using G = ERegimentGroundMaterial;
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    AActor* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector);
        for (const T Terrain : {T::Hydaspes, T::Hastings, T::Dorylaeum, T::Kalka, T::Castillon,
             T::Nordlingen, T::Rocroi, T::Kawanakajima, T::Lesnaya, T::Fraustadt, T::Austerlitz,
             T::Alesia, T::Narva, T::Granicus, T::Bouvines})
        {
            Board.SetTerrain(Terrain, {560, 380});
            const TInlineComponentArray<UDynamicMeshComponent*> Surfaces(Owner);
            const auto* Ground = Surfaces.FindByPredicate([](const UDynamicMeshComponent* Surface)
            {
                return Surface->GetNumMaterials() > SurveyFieldMaterialSlot;
            });
            const TCHAR* Key = RegimentMissionPresets::TerrainKey(Terrain);
            if (!TestNotNull(Key, Ground))
                continue;
            const auto* Surface = (*Ground)->GetMaterial(int32(G::Meadow));
            TestTrue(FString::Printf(TEXT("%s softens field and wetland transitions on a shared surface"), Key),
                Surface && Surface == (*Ground)->GetMaterial(SurveyFieldMaterialSlot) &&
                Surface == (*Ground)->GetMaterial(int32(G::Marsh)));
            if (!Surface)
                continue;
            UTexture* Atlas = nullptr;
            TestTrue(FString::Printf(TEXT("%s keeps the high-resolution authored atlas"), Key),
                Surface->GetTextureParameterValue(FMaterialParameterInfo(TEXT("SurveyAtlas")), Atlas) &&
                Atlas && Atlas == LoadGroundSurvey(Terrain));
            if (Terrain == T::Hydaspes)
            {
                FLinearColor River;
                TestTrue(TEXT("Hydaspes retains its four authored river reaches"),
                    Surface->GetVectorParameterValue(FMaterialParameterInfo(TEXT("StreamRegionInfo")), River) &&
                    FMath::IsNearlyEqual(River.R, 4.f));
            }
            if (Terrain == T::Granicus || Terrain == T::Lesnaya)
            {
                FLinearColor Roads;
                const auto Crossings = battle::MarchCrossingsFor(Terrain);
                TestTrue(FString::Printf(TEXT("%s approaches reach the actual three fords"), Key),
                    Crossings.size() == 3 && Surface->GetVectorParameterValue(
                        FMaterialParameterInfo(TEXT("StreamRoadCentersCm")), Roads) &&
                    Roads.Equals(FLinearColor(Cm * Crossings[0].y, Cm * Crossings[1].y, Cm * Crossings[2].y, 3.f), .1f));
            }
        }
        Board.SetTerrain(T::Austerlitz, {560, 380});
        const TInlineComponentArray<UDynamicMeshComponent*> Surfaces(Owner);
        const auto* Ground = Surfaces.FindByPredicate([](const UDynamicMeshComponent* Surface)
        {
            return Surface->GetNumMaterials() > SurveyFieldMaterialSlot;
        });
        FLinearColor NearBank, FarBank;
        TestTrue(TEXT("Austerlitz basin narrows at both ends with a wider middle"),
            Ground && (*Ground)->GetMaterial(int32(G::Meadow)) &&
            (*Ground)->GetMaterial(int32(G::Meadow))->GetVectorParameterValue(
                FMaterialParameterInfo(TEXT("StreamBanks6")), NearBank) &&
            (*Ground)->GetMaterial(int32(G::Meadow))->GetVectorParameterValue(
                FMaterialParameterInfo(TEXT("StreamBanks7")), FarBank) &&
            NearBank.A - NearBank.B > 3.f * (NearBank.G - NearBank.R) &&
            FarBank.G - FarBank.R > 3.f * (FarBank.A - FarBank.B));
    }
    World->DestroyWorld(false);

    FRegimentFieldScenery Alesia, Nordlingen, Lesnaya, Kalka, Bouvines;
    MakeTerrain(T::Alesia, {560, 380}, true, false, &Alesia, true);
    MakeTerrain(T::Nordlingen, {560, 380}, true, false, &Nordlingen, true);
    MakeTerrain(T::Lesnaya, {560, 380}, true, false, &Lesnaya, true);
    MakeTerrain(T::Kalka, {560, 380}, true, false, &Kalka, true);
    MakeTerrain(T::Bouvines, {560, 380}, true, false, &Bouvines, true);
    TestEqual(TEXT("Bouvines carries its road across the authored bridge opening"),
        Bouvines.Instances.FindRef(TEXT("BridgeSpan")).Num(), 3);
    TestFalse(TEXT("Alesia's sloped ditch carries no angular model caps"),
        Alesia.Instances.Contains(TEXT("Ditch")) || Alesia.Instances.Contains(TEXT("DitchEnd")));
    TestFalse(TEXT("Nordlingen earthworks carry no intersecting bank models"),
        Nordlingen.Instances.Contains(TEXT("RedoubtStraight")) || Nordlingen.Instances.Contains(TEXT("RedoubtEnd")));
    TestTrue(TEXT("Lesnaya has a cluster of houses within the existing village"),
        Lesnaya.Instances.FindRef(TEXT("Farmhouse")).Num() >= 3);
    TestTrue(TEXT("Kalka has additional woods without adding simulation cover"),
        Kalka.Instances.FindRef(TEXT("WoodEdgeDense")).Num() >= 24 && Kalka.ScreenCover.empty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMedievalSurveysTest, "RegimentBattle.Presentation.MedievalKit.Surveys",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMedievalSurveysTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    for (const T Terrain : {T::Kalka, T::Dorylaeum})
    {
        const battle::MarchField Field = Terrain == T::Kalka ? battle::MarchField{765, 480} : battle::MarchField{735, 480};
        TestFalse(TEXT("Keep raised roads on half-height surveys"),
            HasBakedFordApproaches(Terrain, {Field.width_m, 240}, true, true));
        TestFalse(TEXT("Keep raised roads on resized widths"),
            HasBakedFordApproaches(Terrain, {620, Field.height_m}, true, true));
        TestTrue(TEXT("Survey gravel replaces short raised roads"), HasBakedFordApproaches(Terrain, Field, true, true));
        TestFalse(TEXT("Keep roads without survey water"), HasBakedFordApproaches(Terrain, Field, true, false));
        TestFalse(TEXT("Keep roads on custom maps"), HasBakedFordApproaches(Terrain, Field, false, true));
    }
    for (const T Terrain : {T::Waterloo, T::Bouvines, T::Nagashino, T::StirlingBridge})
        TestFalse(TEXT("Other roads remain visible"), HasBakedFordApproaches(Terrain, {735, 480}, true, true));

    const FVector2D Half(36750., 24000.);
    const auto Lake = MakeSurroundingLandscape(T::Peipus, Half, nullptr, {}, true, true, false, true);
    int32 Samples = 0;
    double Rise = 0., FarRelief = 0.;
    for (const int32 Id : Lake.Ground.VertexIndicesItr())
    {
        const FVector P = Lake.Ground.GetVertex(Id);
        if (P.Y >= Half.Y && P.Y <= Half.Y + 32000. && FMath::Abs(P.X) <= Half.X + 6000.)
        {
            ++Samples;
            Rise = FMath::Max(Rise, FMath::Abs(P.Z));
        }
        if (P.Y > Half.Y + 60000.)
            FarRelief = FMath::Max(FarRelief, FMath::Abs(P.Z));
    }
    TestTrue(TEXT("Ice stays level beyond the field"), Samples > 0 && Rise < .1);
    TestTrue(TEXT("Distant winter relief remains"), FarRelief > 100.);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPeipusLakeGroundTest, "RegimentBattle.Presentation.PeipusLakeGround",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPeipusLakeGroundTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    AActor* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector);
        Board.SetTerrain(battle::MarchTerrain::Peipus, {300, 220});
        TInlineComponentArray<UInstancedStaticMeshComponent*> Shapes(Owner);
        const FMaterialParameterInfo LakeParameter(TEXT("LakeLandscape"));
        TestTrue(TEXT("The playable ground renders the lake in its surface material"),
            Shapes.ContainsByPredicate([&](const UInstancedStaticMeshComponent* Shape)
            {
                float Lake = 0.f;
                const auto* Material = Shape->GetMaterial(0);
                return Material && Material->GetScalarParameterValue(LakeParameter, Lake) && Lake > .5f;
            }));
        TestEqual(TEXT("No raised ice or snow strips interrupt the lake surface"),
            CountRaisedLandscapeStrips(*Owner), 0);
    }
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBorodinoSurveyGroundTest, "RegimentBattle.Presentation.BorodinoSurveyGround",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBorodinoRiverHorizonTest, "RegimentBattle.Presentation.BorodinoRiverHorizon",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBorodinoRiverHorizonTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    const battle::MarchField Field{820, 535};
    const FVector2D Half(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    AActor* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector);
        Board.SetTerrain(T::Borodino, Field);
        const TInlineComponentArray<UDynamicMeshComponent*> Surfaces(Owner);
        const auto* Core = Surfaces.FindByPredicate([](const UDynamicMeshComponent* Surface)
        {
            return Surface->GetNumMaterials() > SurveyFieldMaterialSlot;
        });
        if (TestNotNull(TEXT("The playable river has a survey surface"), Core))
        {
            const auto* Ground = (*Core)->GetMaterial(int32(ERegimentGroundMaterial::Water));
            FLinearColor Reach = FLinearColor::Black, Info = FLinearColor::Black;
            TestTrue(TEXT("The playable material supplies painted reaches"), Ground &&
                Ground->GetVectorParameterValue(FMaterialParameterInfo(TEXT("StreamRegionExtent")), Reach) &&
                Ground->GetVectorParameterValue(FMaterialParameterInfo(TEXT("StreamRegionInfo")), Info));
            TestTrue(TEXT("The painted river reaches the western horizon"), Reach.R <= -Half.X - LandscapeReach);
            double ConnectedX = -Half.X;
            double SeamCenter = -.865 * Half.Y;
            const double StartingCenter = SeamCenter;
            for (int32 Index = 3; Index < int32(Info.R); ++Index)
            {
                FLinearColor Region = FLinearColor::Black, Banks = FLinearColor::Black;
                const FName RegionName(*FString::Printf(TEXT("StreamRegion%d"), Index));
                const FName BankName(*FString::Printf(TEXT("StreamBanks%d"), Index));
                TestTrue(TEXT("The shader receives reach bounds and both bank profiles"),
                    Ground->GetVectorParameterValue(FMaterialParameterInfo(RegionName), Region) &&
                    Ground->GetVectorParameterValue(FMaterialParameterInfo(BankName), Banks));
                TestTrue(TEXT("Exterior reaches meet the preceding reach at the same endpoint"),
                    FMath::IsNearlyEqual(double(Region.B), ConnectedX, 1.) &&
                    FMath::IsNearlyEqual(.5 * (Banks.B + Banks.A), SeamCenter, 1.));
                ConnectedX = Region.R;
                SeamCenter = .5 * (Banks.R + Banks.G);
            }
            TestTrue(TEXT("The connected course meanders out to the horizon"),
                ConnectedX <= -Half.X - LandscapeReach && FMath::Abs(SeamCenter - StartingCenter) > 4000.);
            const auto Areas = battle::MarchTerrainAreas(T::Borodino, Field);
            const auto* Mesh = (*Core)->GetMesh();
            const auto Layout = MakeSurroundingLandscape(T::Borodino, Half, Mesh, Areas, true, false, true);
            TestTrue(TEXT("The exterior carries water geometry through the western bank corridor"),
                Layout.Materials.Contains(EBoardColor::DeepWater));
            TMap<double, double> ExteriorRim;
            for (const int32 Id : Layout.Ground.VertexIndicesItr())
            {
                const FVector Vertex = Layout.Ground.GetVertex(Id);
                if (Vertex.X == -Half.X)
                    ExteriorRim.Add(Vertex.Y, Vertex.Z);
            }
            int32 MouthVertices = 0;
            for (const int32 Id : Mesh->VertexIndicesItr())
            {
                const FVector Vertex = Mesh->GetVertex(Id);
                if (Vertex.X != -Half.X || Vertex.Y < -.99 * Half.Y - 1. || Vertex.Y > -.74 * Half.Y + 1.)
                    continue;
                ++MouthVertices;
                const double* Z = ExteriorRim.Find(Vertex.Y);
                TestTrue(TEXT("River mouth vertices meet the exterior without a step"), Z && FMath::IsNearlyEqual(*Z, Vertex.Z));
            }
            TestTrue(TEXT("The actual mesh contributes river mouth vertices"), MouthVertices >= 2);
        }
    }
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentRingSiteGroundTest, "RegimentBattle.Presentation.RingSiteGround",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentRingSiteGroundTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    AActor* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector);
        UTexture* PreviousAtlas = nullptr;
        const auto CheckSite = [&](T Terrain, battle::MarchField Field, const TCHAR* Guid)
        {
            FGuid Mission;
            FGuid::Parse(Guid, Mission);
            Board.SetTerrain(Terrain, Field, Mission);
            const TInlineComponentArray<UDynamicMeshComponent*> Surfaces(Owner);
            const auto* Core = Surfaces.FindByPredicate([](const UDynamicMeshComponent* Surface)
            {
                return Surface->GetNumMaterials() > SurveyFieldMaterialSlot;
            });
            if (!TestNotNull(TEXT("The site has a mapped playable surface"), Core))
                return;
            const auto* Ground = (*Core)->GetMaterial(int32(ERegimentGroundMaterial::Meadow));
            UTexture* Atlas = nullptr;
            float Detail = 0.f;
            TestTrue(TEXT("Each site layers close detail over its own albedo"), Ground &&
                Ground->GetTextureParameterValue(FMaterialParameterInfo(TEXT("SurveyAtlas")), Atlas) &&
                Ground->GetScalarParameterValue(FMaterialParameterInfo(TEXT("DetailStrength")), Detail) && Detail >= .70f &&
                Atlas && Atlas != PreviousAtlas && Atlas != LoadGroundSurvey(T::Hill));
            PreviousAtlas = Atlas;
            TestTrue(TEXT("Earthworks keep their earth material"),
                Ground != (*Core)->GetMaterial(int32(ERegimentGroundMaterial::EarthBank)));
        };
        CheckSite(T::Hill, {210, 144}, TEXT("b5c9ec60-bf99-4a52-a1a2-39b4064f7247"));
        CheckSite(T::ThirdOutpost, {306, 216}, TEXT("6afe0f7c-ee7f-4aa1-bcf6-fd712ff0965a"));
    }
    World->DestroyWorld(false);
    return !HasAnyErrors();
}

bool FRegimentBorodinoSurveyGroundTest::RunTest(const FString&)
{
    using G = ERegimentGroundMaterial;
    using F = battle::TerrainFeature;
    TestTrue(TEXT("The authored material continues under scenic vegetation"), UsesSurveyGroundSlot(int32(G::Meadow)) &&
        UsesSurveyGroundSlot(int32(G::Crest)) && UsesSurveyGroundSlot(int32(G::Wood)));
    TestFalse(TEXT("Native redoubt floors and surface materials keep their own materials"),
        UsesSurveyGroundSlot(int32(G::Field)) || UsesSurveyGroundSlot(int32(G::EarthBank)) ||
        UsesSurveyGroundSlot(int32(G::Road)) || UsesSurveyGroundSlot(int32(G::Water)));

    UE::Geometry::FDynamicMesh3 Mesh;
    Mesh.EnableAttributes();
    Mesh.Attributes()->EnableMaterialID();
    auto* Materials = Mesh.Attributes()->GetMaterialID();
    const auto Triangle = [&](double X, G Material)
    {
        const int32 A = Mesh.AppendVertex(FVector(X, 0, 0));
        const int32 B = Mesh.AppendVertex(FVector(X + 30, 0, 0));
        const int32 C = Mesh.AppendVertex(FVector(X, 30, 0));
        const int32 Face = Mesh.AppendTriangle(A, B, C);
        Materials->SetValue(Face, int32(Material));
        return Face;
    };
    const int32 Redoubt = Triangle(0, G::Field);
    const int32 Crop = Triangle(300, G::Field);
    const int32 Water = Triangle(400, G::Water);
    const battle::Obstacle Areas[] = {
        {-1.f, -1.f, 1.f, 1.f, false, F::RedoubtInterior},
        {-1.f, -1.f, 6.f, 1.f, false, F::PloughedField}
    };
    MarkScenicFieldsForSurvey(Mesh, Areas);
    TestEqual(TEXT("Authoring the field preserves the native redoubt floor"), Materials->GetValue(Redoubt), int32(G::Field));
    TestEqual(TEXT("The scenic crop uses the authored texture"), Materials->GetValue(Crop), SurveyFieldMaterialSlot);
    TestEqual(TEXT("The authored field cannot overwrite water"), Materials->GetValue(Water), int32(G::Water));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBattlefieldDaylightTest, "RegimentBattle.Presentation.BattlefieldDaylight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBattlefieldDaylightTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    AActor* Owner = World->SpawnActor<AActor>();
    auto* AuthoredSun = World->SpawnActor<ADirectionalLight>();
    auto* Light = CastChecked<UDirectionalLightComponent>(AuthoredSun->GetLightComponent());
    Light->SetMobility(EComponentMobility::Movable);
    Light->SetAtmosphereSunLight(true);
    Light->SetIntensity(2.f);
    Light->SetLightFunctionFadeDistance(123000.f);
    Light->SetLightFunctionDisabledBrightness(.79f);
    AuthoredSun->SetActorRotation(FRotator(-35, 150, 0));
    Light->SetMobility(EComponentMobility::Stationary);
    {
        FRegimentDaylight Daylight;
        Daylight.Initialize(*World, *Owner, FVector::ZeroVector);
        Daylight.UseProfile(battle::MarchTerrain::Waterloo, {790, 535});
        TestEqual(TEXT("A live daylight source is reused even when its rotation or intensity changes"),
            Daylight.StockSun.Get(), Light);
        TestEqual(TEXT("The sky can rotate the existing stationary sunlight during play"),
            Light->Mobility.GetValue(), EComponentMobility::Movable);
        TestTrue(TEXT("Waterloo has direct daylight"), Light->Intensity >= 5.f);
        TestNotNull(TEXT("The field gets ambient fill when the level has no skylight"), Daylight.StockSky.Get());
        const float Temperate = Light->Temperature;
        const FRotator WaterlooSun = Light->GetComponentRotation();
        auto* Dome = Daylight.SkyDome.Get();
        TestNotNull(TEXT("The packaged sky material creates a dome"), Dome);
        const auto* SkyMaterial = Dome ? Cast<UMaterialInstanceDynamic>(Dome->GetMaterial(0)) : nullptr;
        FLinearColor AmberHorizon = FLinearColor::Black;
        if (SkyMaterial)
            TestTrue(TEXT("The shared material exposes the horizon color"),
                SkyMaterial->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Horizon")), AmberHorizon));
        Daylight.UseProfile(battle::MarchTerrain::Narva, {700, 480});
        TestTrue(TEXT("Winter light stays cooler and keeps a direct sun"), Light->Temperature > Temperate &&
            Light->Intensity >= 4.5f);
        TestTrue(TEXT("The winter and amber skies have different sun elevations"),
            Light->GetComponentRotation().Pitch < WaterlooSun.Pitch - 8.0);
        TestEqual(TEXT("Changing skies reuses the original dome"), Daylight.SkyDome.Get(), Dome);
        Daylight.UseProfile(battle::MarchTerrain::Borodino, {820, 535});
        const double BorodinoElevation = Light->GetComponentRotation().Pitch;
        const float BorodinoTemperature = Light->Temperature;
        const float BorodinoDirect = Light->Intensity;
        Daylight.UseProfile(battle::MarchTerrain::Sekigahara, {780, 520});
        TestTrue(TEXT("Borodino uses lower, warmer light than Sekigahara"),
            BorodinoElevation > Light->GetComponentRotation().Pitch + 15.0 &&
            BorodinoTemperature < Light->Temperature - 1000.f);
        TestTrue(TEXT("Sekigahara gives faces more fill relative to direct light"),
            Daylight.StockSky.IsValid() && Daylight.StockSky->Intensity > 1.65f &&
            Light->Intensity < BorodinoDirect - 1.f);
        if (const auto* Fog = Daylight.Haze.Get())
            TestTrue(TEXT("The mist begins beyond the officer's immediate foreground"),
                Fog->GetComponent()->StartDistance > 20000.f);
        {
            int32 FogCount = 0;
            for (TActorIterator<ALocalFogVolume> It(World); It; ++It)
            {
                const auto* Layer = It->FindComponentByClass<ULocalFogVolumeComponent>();
                TestTrue(TEXT("Mist is softly bounded near the valley floor"), Layer &&
                    Layer->RadialFogExtinction > 0.f && Layer->HeightFogExtinction > 0.f &&
                    Layer->HeightFogFalloff >= 1000.f && It->GetActorLocation().Z < 300.0 &&
                    FMath::Abs(It->GetActorLocation().Y) < 100.0);
                ++FogCount;
            }
            TestTrue(TEXT("Sekigahara creates a bounded local valley mist"), FogCount > 0 && FogCount <= 3);
            Daylight.UseProfile(battle::MarchTerrain::Sekigahara, {780, 520});
            int32 RepeatedFogCount = 0;
            for (TActorIterator<ALocalFogVolume> It(World); It; ++It)
                ++RepeatedFogCount;
            TestEqual(TEXT("Reapplying the daylight profile does not duplicate fog"), RepeatedFogCount, FogCount);
        }
        Daylight.UseProfile(battle::MarchTerrain::Wachau, {780, 520});
        TestFalse(TEXT("Switching maps removes the local fog"), bool(TActorIterator<ALocalFogVolume>(World)));
        auto* Projection = Light->LightFunctionMaterial.Get();
        const FMaterialParameterInfo StrengthParameter(TEXT("CloudShadowStrength"));
        float DefaultStrength = 0.f;
        TestTrue(TEXT("The light function material defines cloud shadow strength"), Projection &&
            Projection->GetScalarParameterDefaultValue(StrengthParameter, DefaultStrength) &&
            FMath::IsNearlyEqual(DefaultStrength, .28f));
        using T = battle::MarchTerrain;
        struct FCloudBaseline
        {
            T Terrain;
            float Strength;
            float Sun;
            float Ambient;
        };
        const FCloudBaseline CloudBaselines[] = {
            {T::Wachau, .32f, 7.6f, 1.60f}, {T::River, .28f, 8.f, 1.38f},
            {T::Thermopylae, .23f, 8.5f, 1.24f}, {T::Waterloo, .28f, 8.f, 1.38f},
            {T::Borodino, .27f, 8.1f, 1.70f}, {T::Nagashino, .22f, 5.7f, 1.95f},
            {T::Alesia, .28f, 7.65f, 1.66f}, {T::Narva, .24f, 7.2f, 1.50f}
        };
        constexpr float MeasuredCloudCoverage = .27f;
        for (const auto& Baseline : CloudBaselines)
        {
            Daylight.UseProfile(Baseline.Terrain, {780, 520});
            auto* Material = Light->LightFunctionMaterial.Get();
            float Strength = 0.f;
            const TCHAR* Key = RegimentMissionPresets::TerrainKey(Baseline.Terrain);
            TestTrue(FString::Printf(TEXT("%s projects double the cloud contrast with the same material"), Key),
                Material && Material == Projection && Material->GetScalarParameterValue(StrengthParameter, Strength) &&
                FMath::IsNearlyEqual(Strength, 2.f * Baseline.Strength));
            const float MeanProjectedSun = Light->Intensity * (1.f - MeasuredCloudCoverage * Strength);
            const float OriginalMeanSun = Baseline.Sun * (1.f - MeasuredCloudCoverage * Baseline.Strength);
            TestTrue(FString::Printf(TEXT("%s preserves average daylight and ambient fill"), Key),
                FMath::IsNearlyEqual(MeanProjectedSun, OriginalMeanSun, .01f) &&
                Daylight.StockSky.IsValid() && FMath::IsNearlyEqual(Daylight.StockSky->Intensity, Baseline.Ambient));
            TestTrue(FString::Printf(TEXT("%s keeps its distant unprojected sun"), Key),
                FMath::IsNearlyEqual(Light->Intensity * Light->DisabledBrightness, Baseline.Sun, .01f));
        }
        if (SkyMaterial)
        {
            FLinearColor WinterHorizon;
            TestTrue(TEXT("The winter sky has a bluer horizon than the amber sky"),
                SkyMaterial->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Horizon")), WinterHorizon) &&
                WinterHorizon.B > AmberHorizon.B && WinterHorizon.R < AmberHorizon.R);
        }
        Daylight.UseProfile(battle::MarchTerrain::Wachau, {780, 520});
    }
    TestNull(TEXT("Leaving the battlefield restores the authored light function"), Light->LightFunctionMaterial.Get());
    TestEqual(TEXT("Leaving the battlefield restores the authored light function fade distance"),
        Light->LightFunctionFadeDistance, 123000.f);
    TestEqual(TEXT("Leaving the battlefield restores the authored light function brightness"), Light->DisabledBrightness, .79f);
    TestEqual(TEXT("Leaving the battlefield restores the authored sunlight"), Light->Intensity, 2.f);
    TestTrue(TEXT("Leaving the battlefield restores the original sun angle"),
        Light->GetComponentRotation().Equals(FRotator(-35, 150, 0), .01));
    TestEqual(TEXT("Leaving the battlefield restores stationary mobility"),
        Light->Mobility.GetValue(), EComponentMobility::Stationary);
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentNagashinoPalisadeTest, "RegimentBattle.Presentation.NagashinoPalisade",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentNagashinoPalisadeTest::RunTest(const FString&)
{
    constexpr auto Terrain = battle::MarchTerrain::Nagashino;
    const battle::MarchField Field{735, 480};
    const auto Areas = battle::MarchTerrainAreas(Terrain, Field);
    const auto Batches = MakeTerrain(Terrain, Field, true);
    int32 RailCount = 0;
    int32 SlabCount = 0;
    for (const auto& Batch : Batches)
    {
        if (Batch.Color != EBoardColor::Timber && Batch.Color != EBoardColor::Bridge && Batch.Color != EBoardColor::Plank)
            continue;
        for (const auto& Instance : Batch.Instances)
        {
            const FVector Seat = Instance.GetLocation() / Cm;
            if (!std::ranges::any_of(Areas, [&Seat](const auto& Area)
            {
                return Area.feature == battle::TerrainFeature::Hedge &&
                    Seat.X >= Area.min_x - 1.f && Seat.X <= Area.max_x + 1.f &&
                    Seat.Y >= Area.min_y && Seat.Y <= Area.max_y;
            }))
                continue;
            if (Batch.Shape == EShape::Box)
                ++SlabCount;
            if (Batch.Shape == EShape::Cylinder && FMath::Abs(Instance.GetRotation().GetAxisZ().Z) < .45)
                ++RailCount;
        }
    }
    TestEqual(TEXT("The Nagashino fences have no solid timber slabs"), SlabCount, 0);
    TestTrue(TEXT("Open timber rails follow the actual battle fence line"), RailCount >= 8);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentThermopylaeEscarpmentTest, "RegimentBattle.Presentation.ThermopylaeEscarpment",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentThermopylaeEscarpmentTest::RunTest(const FString&)
{
    using G = ERegimentGroundMaterial;
    constexpr auto Terrain = battle::MarchTerrain::Thermopylae;
    const battle::MarchField Field{735.0f, 455.0f};
    const FVector2D Half(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
    const auto Hill = battle::MarchHill(Terrain, Field);
    if (!TestTrue(TEXT("The pass has hill and shore geometry"), Hill.has_value()))
        return false;
    const auto Areas = battle::MarchTerrainAreas(Terrain, Field);
    const auto Outcrops = MakeThermopylaeOutcrops(*Hill, Areas);
    TestTrue(TEXT("Near-field rocks use one bounded mesh"), Outcrops.TriangleCount() > 0 && Outcrops.TriangleCount() < 3400);
    TMap<const battle::Obstacle*, FBox2D> RockShoulders;
    for (const int32 Id : Outcrops.VertexIndicesItr())
    {
        const FVector Point = Outcrops.GetVertex(Id) / Cm;
        const auto Obstacle = std::ranges::find_if(Areas, [&Point](const auto& Area)
        {
            return Area.feature == battle::TerrainFeature::Forest &&
                Point.X >= Area.min_x && Point.X <= Area.max_x && Point.Y >= Area.min_y && Point.Y <= Area.max_y;
        });
        if (Obstacle != Areas.end())
            continue;
        const auto Shoulder = std::ranges::find_if(Areas, [&Point](const auto& Area)
        {
            return Area.feature == battle::TerrainFeature::StoneWall &&
                Point.Y >= Area.min_y - (Area.min_y < 0.f ? 4. : 0.) &&
                Point.Y <= Area.max_y + (Area.min_y > 0.f ? 30. : 0.) &&
                Point.X > Area.min_x - 20. && Point.X < Area.max_x + 30.;
        });
        if (Shoulder == Areas.end())
            return TestTrue(TEXT("The rocky banks leave the playable gorge clear"), false);
        if (Point.Z > battle::HillHeight(*Hill, {float(Point.X), float(Point.Y), 0.f}) + .65f)
            RockShoulders.FindOrAdd(&*Shoulder, FBox2D(ForceInit)) += FVector2D(Point.X, Point.Y);
    }
    TestEqual(TEXT("Both approaches have raised rocky banks"), RockShoulders.Num(), 2);
    for (const auto& Shoulder : RockShoulders)
        TestTrue(TEXT("Each bank is broader than a single row of rocks"),
            Shoulder.Value.GetSize().X > 2. * (Shoulder.Key->max_x - Shoulder.Key->min_x));
    const auto Core = BuildRegimentGroundMesh(&*Hill, Half.X, Half.Y, Areas, true);
    const auto Exterior = MakeSurroundingLandscape(Terrain, Half, &Core, Areas);
    TestTrue(TEXT("The mountain rises behind the pass in one bounded exterior mesh"),
        Exterior.Ground.GetBounds().Max.Z > 10000 && Exterior.Ground.TriangleCount() <= 14000);
    TestTrue(TEXT("The cliff has both rock strata and talus materials"),
        Exterior.Materials.Contains(EBoardColor::Limestone) && Exterior.Materials.Contains(EBoardColor::RockSeam) &&
        Exterior.Materials.Contains(EBoardColor::Scree));
    bool bWestCoast = false;
    bool bEastCoast = false;
    const int32 Water = Exterior.Materials.IndexOfByKey(EBoardColor::DeepWater);
    for (const int32 Id : Exterior.Ground.TriangleIndicesItr())
    {
        if (Exterior.Ground.Attributes()->GetMaterialID()->GetValue(Id) != Water)
            continue;
        const auto Face = Exterior.Ground.GetTriangle(Id);
        const FVector Center = (Exterior.Ground.GetVertex(Face.A) + Exterior.Ground.GetVertex(Face.B) +
            Exterior.Ground.GetVertex(Face.C)) / 3.0;
        if (Center.Y > -Half.Y)
        {
            bWestCoast |= Center.X < -Half.X;
            bEastCoast |= Center.X > Half.X;
        }
    }
    TestTrue(TEXT("The sea continues beyond both edges of the pass"), bWestCoast && bEastCoast);

    int32 SlopeFaces = 0;
    for (const int32 Id : Core.TriangleIndicesItr())
    {
        const int32 Material = Core.Attributes()->GetMaterialID()->GetValue(Id);
        if (Material < int32(G::Scree))
            continue;
        ++SlopeFaces;
        const auto Face = Core.GetTriangle(Id);
        if (Core.GetVertex(Face.A).Y <= .25 * Half.Y || Core.GetVertex(Face.B).Y <= .25 * Half.Y ||
            Core.GetVertex(Face.C).Y <= .25 * Half.Y)
            return TestTrue(TEXT("Rock strata leave the road and gate approach clear"), false);
    }
    TestTrue(TEXT("Exposed stone starts on the playable mountain slopes"), SlopeFaces > 0);

    for (const int32 Id : Exterior.Ground.VertexIndicesItr())
    {
        const FVector P = Exterior.Ground.GetVertex(Id);
        if (FMath::Abs(P.X) <= Half.X && P.Y == Half.Y)
        {
            const double Z = Cm * battle::HillHeight(*Hill, {float(P.X / Cm), float(P.Y / Cm), 0.f});
            if (!FMath::IsNearlyEqual(P.Z, Z, .01))
                return TestTrue(TEXT("The exterior cliff matches the field elevation at the seam"), false);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAncientRiverExteriorTest, "RegimentBattle.Presentation.AncientKit.RiverExterior",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAncientRiverExteriorTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    for (const T Terrain : {T::Hydaspes, T::Chaeronea, T::Granicus, T::Thermopylae, T::Kalka, T::Dorylaeum})
    {
        const bool bSea = Terrain == T::Thermopylae;
        const battle::MarchField Field = bSea ? battle::MarchField{735, 455} :
            Terrain == T::Kalka ? battle::MarchField{765, 480} :
            Terrain == T::Dorylaeum ? battle::MarchField{735, 480} : battle::MarchField{765, 510};
        const FVector2D Half(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
        const auto Areas = battle::MarchTerrainAreas(Terrain, Field);
        const auto Hill = battle::MarchHill(Terrain, Field);
        const auto Core = BuildRegimentGroundMesh(Hill ? &*Hill : nullptr, Half.X, Half.Y, Areas, bSea);
        const auto Layout = MakeSurroundingLandscape(Terrain, Half, &Core, Areas, true, false, !bSea, true);
        const auto InChannel = [&](FVector P)
        {
            if (Terrain == T::Granicus || Terrain == T::Kalka || Terrain == T::Dorylaeum)
                return FMath::Abs(P.X) < 500. && FMath::Abs(P.Y) < Half.Y * 1.86;
            if (bSea)
                return P.Y < -.51 * Half.Y;
            if (FMath::Abs(P.X) > Half.X + 29000.)
                return false;
            if (Terrain == T::Hydaspes)
                return P.Y >= .85 * Half.Y && P.Y <= Half.Y + 29000.;
            return P.X < 0. ? P.Y >= -.86 * Half.Y && P.Y <= -.82 * Half.Y :
                              P.Y >= -.94 * Half.Y && P.Y <= -.90 * Half.Y;
        };
        TMap<FVector2D, double> Rim;
        for (const int32 Id : Core.VertexIndicesItr())
        {
            const FVector P = Core.GetVertex(Id);
            if (FMath::Abs(P.X) == Half.X || FMath::Abs(P.Y) == Half.Y)
                Rim.Add(FVector2D(P), P.Z);
        }
        int32 Samples = 0;
        double Error = 0.;
        for (const int32 Id : Layout.Ground.VertexIndicesItr())
        {
            const FVector P = Layout.Ground.GetVertex(Id);
            double AtSeam;
            if (Rim.RemoveAndCopyValue(FVector2D(P), AtSeam))
                Error = FMath::Max(Error, FMath::Abs(P.Z - AtSeam));
            const double Beyond = FMath::Max(FMath::Abs(P.X) - Half.X, FMath::Abs(P.Y) - Half.Y);
            if (Beyond >= 4200. && InChannel(P))
            {
                ++Samples;
                Error = FMath::Max(Error, FMath::Abs(P.Z - (bSea ? -30. : 0.)));
            }
        }
        TestTrue(FString::Printf(TEXT("Continuous rim and level exterior water on %s (%.2f cm)"),
            RegimentMissionPresets::TerrainKey(Terrain), Error), Rim.IsEmpty() && Samples > 0 && Error < .1);
        if (Terrain == T::Hydaspes || Terrain == T::Dorylaeum || Terrain == T::Kalka)
        {
            for (const auto& Batch : Layout.Groves)
                for (const auto& Tree : Batch.Instances)
                    TestFalse(TEXT("No distant trees in the floodplain channel"), InChannel(Tree.GetLocation()));
            for (const auto& Entry : Layout.Scenery.Instances)
                for (const auto& Instance : Entry.Value)
                    TestFalse(TEXT("No exterior decorations on the river"), InChannel(Instance.GetLocation()));
        }
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBattlefieldSurroundingsTest, "RegimentBattle.Presentation.BattlefieldSurroundings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBattlefieldSurroundingsTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    using S = ERegimentRingMapScenery;
    const std::pair<T, battle::MarchField> Cases[] = {
        {T::River, {80, 60}}, {T::Cannae, {}}, {T::Peipus, {300, 220}}, {T::Waterloo, {600, 400}},
        {T::OpenField, {160, 95}}, {T::Narva, {420, 300}}, {T::Narva, {790, 510}}
    };
    for (const auto& [Terrain, Field] : Cases)
    {
        const FVector2D HalfExtent(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
        const auto Hill = battle::MarchHill(Terrain, Field);
        const auto Areas = battle::MarchTerrainAreas(Terrain, Field);
        const bool bDetailedCore = Hill.has_value() || Terrain == T::Narva;
        const auto Core = bDetailedCore ? BuildRegimentGroundMesh(Hill ? &*Hill : nullptr,
            HalfExtent.X, HalfExtent.Y, Areas, false, Terrain == T::Narva) : UE::Geometry::FDynamicMesh3{};
        const auto Surroundings = MakeSurroundingLandscape(Terrain, HalfExtent, bDetailedCore ? &Core : nullptr, Areas);
        constexpr int32 TriangleLimit = 10000;
        const auto StockNarva = Terrain == T::Narva ?
            MakeSurroundingLandscape(Terrain, HalfExtent, &Core, Areas, true, false, true, true, S::None, true, true) :
            FSurroundingLandscape{};
        const int32 Triangles = Terrain == T::Narva ? StockNarva.Ground.TriangleCount() : Surroundings.Ground.TriangleCount();
        if (Terrain == T::Narva)
            TestEqual(TEXT("Standalone unpainted Narva uses the same exterior geometry budget"), Surroundings.Ground.TriangleCount(), Triangles);
        if (!TestTrue(FString::Printf(TEXT("%s (terrain %d, %d x %d m) exterior has %d triangles, expected 1 to %d"),
            RegimentMissionPresets::TerrainKey(Terrain), int32(Terrain), int32(Field.width_m), int32(Field.height_m),
            Triangles, TriangleLimit), Triangles > 0 && Triangles <= TriangleLimit))
            return false;
        const auto Bounds = Surroundings.Ground.GetBounds();
        TestTrue(TEXT("Visible countryside extends beyond each side"),
            Bounds.Min.X < -HalfExtent.X - 100000.0 && Bounds.Max.X > HalfExtent.X + 100000.0 &&
            Bounds.Min.Y < -HalfExtent.Y - 100000.0 && Bounds.Max.Y > HalfExtent.Y + 100000.0);
        for (const int32 Id : Surroundings.Ground.VertexIndicesItr())
        {
            const auto Vertex = Surroundings.Ground.GetVertex(Id);
            if (FMath::Abs(Vertex.X) < HalfExtent.X && FMath::Abs(Vertex.Y) < HalfExtent.Y)
                return TestTrue(TEXT("Exterior mesh leaves playable ground alone"), false);
        }
        if (Terrain == T::Narva)
        {
            const int32 Water = StockNarva.Materials.IndexOfByKey(EBoardColor::DeepWater);
            if (!TestTrue(TEXT("Narva's river continues beyond the bank"), Water != INDEX_NONE))
                return false;
            const auto& Mesh = StockNarva.Ground;
            bool bEastWater = false, bSouthWater = false;
            for (const int32 Id : Mesh.TriangleIndicesItr())
            {
                if (Mesh.Attributes()->GetMaterialID()->GetValue(Id) != Water)
                    continue;
                const auto Face = Mesh.GetTriangle(Id);
                for (const int32 Corner : {Face.A, Face.B, Face.C})
                {
                    const auto Vertex = Mesh.GetVertex(Corner);
                    bEastWater |= Vertex.X > HalfExtent.X;
                    bSouthWater |= Vertex.Y < -HalfExtent.Y;
                    if (!FMath::IsNearlyZero(Vertex.Z))
                        return TestTrue(TEXT("Narva's exterior river stays level with its playable water"), false);
                }
            }
            TestTrue(TEXT("Narva's water continues through both landscape edges"), bEastWater && bSouthWater);
            TMap<FVector2D, double> Rim;
            for (const int32 Id : Mesh.VertexIndicesItr())
            {
                const FVector P = Mesh.GetVertex(Id);
                if (FMath::Abs(P.X) <= HalfExtent.X && FMath::Abs(P.Y) <= HalfExtent.Y)
                    Rim.Add(FVector2D(P), P.Z);
            }
            bool bSeam = true;
            for (const int32 Id : Core.VertexIndicesItr())
            {
                const FVector P = Core.GetVertex(Id);
                if (FMath::Abs(P.X) == HalfExtent.X || FMath::Abs(P.Y) == HalfExtent.Y)
                {
                    const double* Z = Rim.Find(FVector2D(P));
                    bSeam &= Z && FMath::IsNearlyEqual(*Z, P.Z, .01);
                }
            }
            TestTrue(TEXT("Narva retains every playable rim sample at its original elevation"), bSeam);
            if (Field.width_m == 420)
            {
                // Reference heights from the original 420 x 300 m Narva exterior, in centimetres.
                // Sample dry shoulders near both mouths at 13 m and 42 m from the rim.
                const struct FBankSample
                {
                    FVector Position;
                    double Tolerance;
                } Samples[] = {
                    {{12000., -16300., .0020331}, .0001},
                    {{22300., -3000., .0035294}, .0001},
                    {{12000., -19200., 2.71844}, .001},
                    {{25200., -9000., 1.20401}, .001},
                };
                const auto CheckExcluded = [&](const TCHAR* Variant, S RingSite, bool bUnpainted, bool bStock)
                {
                    const auto Layout = MakeSurroundingLandscape(Terrain, HalfExtent, &Core, Areas,
                        true, false, true, true, RingSite, bUnpainted, bStock);
                    TestEqual(FString(Variant) + TEXT(" retains the original exterior sampling depth"),
                        Layout.Ground.TriangleCount(), 12348);
                    using namespace UE::Geometry;
                    const FDynamicMeshAABBTree3 Ground(&Layout.Ground, true);
                    const double RayZ = Layout.Ground.GetBounds().Max.Z + 100.;
                    for (const FBankSample& Sample : Samples)
                    {
                        const FVector P = Sample.Position;
                        double Time = 0.;
                        int32 Triangle = INDEX_NONE;
                        const FString Label = FString::Printf(TEXT("%s bank height at (%.0f, %.0f) cm"), Variant, P.X, P.Y);
                        if (TestTrue(Label + TEXT(" has ground"), Ground.FindNearestHitTriangle(
                            FRay3d({P.X, P.Y, RayZ}, -FVector::UpVector), Time, Triangle)))
                            TestEqual(Label, RayZ - Time, P.Z, Sample.Tolerance);
                    }
                };
                CheckExcluded(TEXT("Painted Narva"), S::None, false, true);
                CheckExcluded(TEXT("Editable or custom Narva"), S::None, true, false);
                CheckExcluded(TEXT("Ring Narva"), S::WatchHill, true, true);
            }
        }
        int32 Instances = 0;
        for (const auto& Batch : Surroundings.Groves)
        {
            Instances += Batch.Instances.Num();
            for (const auto& Transform : Batch.Instances)
            {
                const auto Position = Transform.GetLocation();
                if (FMath::Abs(Position.X) < HalfExtent.X + 1000.0 &&
                    FMath::Abs(Position.Y) < HalfExtent.Y + 1000.0)
                    return TestTrue(TEXT("Grove silhouettes stay beyond the playable edge"), false);
            }
        }
        TestTrue(TEXT("Grove mesh instances stay within the rendering budget"),
            Instances > 0 && Instances <= 180 && Surroundings.Groves.Num() <= 6);
        if (Terrain == T::OpenField || Terrain == T::Waterloo || Terrain == T::Narva)
        {
            int32 LandmarkPieces = 0;
            for (const auto& Batch : Surroundings.Landmarks)
                for (const auto& Transform : Batch.Instances)
                {
                    ++LandmarkPieces;
                    const FVector P = Transform.GetLocation();
                    TestTrue(TEXT("Landmark pieces stay beyond the playable edge"),
                        FMath::Abs(P.X) > HalfExtent.X + 1000.0 || FMath::Abs(P.Y) > HalfExtent.Y + 1000.0);
                }
            TestTrue(TEXT("The landmark is visible geometry with a small mesh budget"),
                LandmarkPieces > 0 && LandmarkPieces <= 8);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBorodinoScenicTrackDressingTest, "RegimentBattle.Presentation.BorodinoScenicTrackDressing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBorodinoScenicTrackDressingTest::RunTest(const FString&)
{
    constexpr auto Terrain = battle::MarchTerrain::Borodino;
    for (const battle::MarchField Field : {battle::MarchField{560, 380}, {690, 460}, {240, 160}})
    {
        FRegimentFieldScenery Scenery;
        MakeTerrain(Terrain, Field, true, false, &Scenery);
        const auto Tracks = BuildRegimentBorodinoTracks(Field);
        const auto Hill = battle::MarchHill(Terrain, Field);
        int32 Decorated = 0;
        for (const FName Mesh : {FName(TEXT("HazelShrub")), FName(TEXT("FieldFlints")), FName(TEXT("FieldBoulder"))})
        {
            const auto* Instances = Scenery.Instances.Find(Mesh);
            if (!Instances)
                continue;
            for (const FTransform& Instance : *Instances)
            {
                const FVector P = Instance.GetLocation();
                const double Soil = Cm * battle::HillHeight(*Hill, {float(P.X / Cm), float(P.Y / Cm), 0.f});
                // Baseline cover props sit 1 cm below the analytic soil, while the added dressing sits 2 cm below.
                if (!FMath::IsNearlyEqual(P.Z, Soil - 2., .01))
                    continue;
                ++Decorated;
                const double Clearance = Mesh == TEXT("FieldBoulder") ? 200. : Mesh == TEXT("HazelShrub") ? 180. : 140.;
                if (!TestFalse(FString::Printf(TEXT("%s clears the painted cart track on the %d m field"),
                                   *Mesh.ToString(), Field.width_m),
                               RegimentNearScenicTrack(FVector2D(P), Tracks, Clearance)))
                    return false;
            }
        }
        TestTrue(TEXT("The surveyed layout still has substantial decorative cover along woodland edges"), Decorated >= 8);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentExteriorUnderstoryTest, "RegimentBattle.Presentation.ExteriorUnderstory",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentExteriorUnderstoryTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    const FVector2D Half(28000., 19000.);
    struct FCase
    {
        T Terrain;
        FName Shrub;
        FName Stone;
    };
    const FCase Cases[] = {
        {T::Waterloo, TEXT("HazelShrub"), TEXT("FieldBoulder")},
        {T::Cannae, TEXT("DryThorn"), TEXT("ShaleChips")},
        {T::Sekigahara, TEXT("HazelShrub"), TEXT("FieldBoulder")},
    };
    for (const FCase& Case : Cases)
    {
        const auto Areas = battle::MarchTerrainAreas(Case.Terrain, {560, 380});
        const auto Layout = MakeSurroundingLandscape(Case.Terrain, Half, nullptr, Areas, false, false, false, true);
        for (const FName Mesh : {Case.Shrub, Case.Stone})
        {
            const auto* Instances = Layout.Scenery.Instances.Find(Mesh);
            if (!TestTrue(FString::Printf(TEXT("Several %s instances dress the exterior groves on map %d"),
                              *Mesh.ToString(), int32(Case.Terrain)),
                          Instances && Instances->Num() >= 3 && Instances->Num() <= 16))
                continue;
            for (const auto& Instance : *Instances)
            {
                const FVector P = Instance.GetLocation();
                const double Beyond = FMath::Max(FMath::Abs(P.X) - Half.X, FMath::Abs(P.Y) - Half.Y);
                TestTrue(TEXT("Exterior detail stays in the near countryside"), Beyond >= 2200. && Beyond <= 14000.);
            }
        }
        if (Case.Terrain == T::Sekigahara)
            TestTrue(TEXT("The Japanese exterior dressing contributes no tactical cover"), Layout.Scenery.ScreenCover.empty());
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentExteriorConiferGrovesTest, "RegimentBattle.Presentation.ExteriorConiferGroves",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentExteriorConiferGrovesTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    const FVector2D Half(28000., 19000.);
    for (const T Terrain : {T::Peipus, T::Sekigahara})
    {
        const bool bLake = Terrain == T::Peipus;
        const auto Areas = battle::MarchTerrainAreas(Terrain, {560, 380});
        const auto Baseline = MakeSurroundingLandscape(Terrain, Half, nullptr, Areas, true, bLake);
        const auto Layout = MakeSurroundingLandscape(Terrain, Half, nullptr, Areas, true, bLake, false, true);
        const auto Count = [&](const FSurroundingLandscape& Landscape)
        {
            int32 Instances = 0;
            for (const auto& Batch : Landscape.Groves)
                if (Batch.Shape == EShape::Cone &&
                    (bLake ? Batch.Color == EBoardColor::WinterTrees : Batch.Color == EBoardColor::Pine))
                    Instances += Batch.Instances.Num();
            return Instances;
        };
        const int32 ExtraTrees = Count(Layout) - Count(Baseline);
        TestTrue(FString::Printf(TEXT("Map %d adds a bounded set of regional conifer silhouettes"), int32(Terrain)),
            ExtraTrees >= 8 && ExtraTrees <= 24);
        if (bLake)
            for (const auto& Batch : Layout.Groves)
                for (const auto& Tree : Batch.Instances)
                    TestTrue(TEXT("Winter grove silhouettes leave the frozen lake open"), Tree.GetLocation().Y <= .18 * Half.Y);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGaugamelaSceneryTest, "RegimentBattle.Presentation.GaugamelaScenery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentGaugamelaSceneryTest::RunTest(const FString&)
{
    constexpr auto Terrain = battle::MarchTerrain::Gaugamela;
    constexpr battle::MarchField Field{765, 510};
    const FVector2D Half(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
    const auto Areas = battle::MarchTerrainAreas(Terrain, Field);
    const auto Core = BuildRegimentGroundMesh(nullptr, Half.X, Half.Y, Areas, false, false, false);
    const auto Layout = MakeSurroundingLandscape(Terrain, Half, &Core, Areas, false, false, false, true);
    const int32 Water = Layout.Materials.IndexOfByKey(EBoardColor::DeepWater);
    if (!TestTrue(TEXT("River on the southern margin"), Water != INDEX_NONE))
        return false;
    double Surface = 0.;
    const auto& Mesh = Layout.Ground;
    for (const int32 Id : Mesh.TriangleIndicesItr())
    {
        if (Mesh.Attributes()->GetMaterialID()->GetValue(Id) != Water)
            continue;
        const auto Face = Mesh.GetTriangle(Id);
        const FVector A = Mesh.GetVertex(Face.A), B = Mesh.GetVertex(Face.B), C = Mesh.GetVertex(Face.C);
        if (!TestTrue(TEXT("Flat water outside the chariot lane"),
            FMath::Max3(A.Y, B.Y, C.Y) < -Half.Y && A.Z == -65. && B.Z == A.Z && C.Z == A.Z))
            return false;
        Surface += .5 * FMath::Abs(FVector::CrossProduct(B - A, C - A).Z);
    }
    const double Width = Surface / (2. * (Half.X + LandscapeReach));
    TestTrue(TEXT("Continuous 43 m wide water surface"), FMath::Abs(Width - 4300.) < .1);
    int32 Trees = 0, BankTrees = 0;
    for (const auto& Batch : Layout.Groves)
        for (const auto& Tree : Batch.Instances)
        {
            const FVector P = Tree.GetLocation();
            if (P.Y < -Half.Y - 6800. && P.Y > -Half.Y - 14500. && FMath::Abs(P.X) < Half.X)
                ++BankTrees;
            if (FMath::Max(FMath::Abs(P.X) - Half.X, FMath::Abs(P.Y) - Half.Y) > 25000.)
                ++Trees;
        }
    AddInfo(FString::Printf(TEXT("Gaugamela exterior: %d distant instances, %.1f m river"), Trees, Width / Cm));
    TestTrue(TEXT("Visible groves line the opposite bank"), BankTrees >= 100);
    TestTrue(TEXT("Several layers of distant groves"), Trees >= 400 && Trees < 1100);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHorizonForestTest, "RegimentBattle.Presentation.HorizonForest",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHorizonForestTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    auto* Basic = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (!TestNotNull(TEXT("Stock tree material"), Basic))
        return false;
    for (const bool bConifer : {false, true})
    {
        const auto* Mesh = MakeHorizonTreeMesh(*GetTransientPackage(), *Basic, bConifer);
        if (!TestNotNull(TEXT("The horizon tree mesh builds"), Mesh))
            return false;
        const auto& Lods = Mesh->GetRenderData()->LODResources;
        if (!TestEqual(TEXT("Each horizon tree has a single LOD"), Lods.Num(), 1))
            return false;
        const auto& Lod = Lods[0];
        TestTrue(TEXT("A whole horizon tree uses one mesh section and at most 26 triangles"),
            Lod.Sections.Num() == 1 && Lod.GetNumTriangles() > 0 && Lod.GetNumTriangles() <= 26);
    }

    constexpr battle::MarchField Field{560, 380};
    const FVector2D Half(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
    const auto BeyondField = [&](const FVector& Point)
    {
        return FMath::Max(FMath::Abs(Point.X) - Half.X, FMath::Abs(Point.Y) - Half.Y);
    };
    const auto GroundAt = [](const UE::Geometry::FDynamicMesh3& Ground, const FVector& P) -> TOptional<double>
    {
        const auto Cross = [](FVector2D A, FVector2D B) { return A.X * B.Y - A.Y * B.X; };
        for (const int32 Id : Ground.TriangleIndicesItr())
        {
            const auto Triangle = Ground.GetTriangle(Id);
            const FVector A = Ground.GetVertex(Triangle.A), B = Ground.GetVertex(Triangle.B), C = Ground.GetVertex(Triangle.C);
            const auto AB = FVector2D(B - A), AC = FVector2D(C - A), AP = FVector2D(P - A);
            const double Area = Cross(AB, AC);
            const double U = Cross(AP, AC) / Area, V = Cross(AB, AP) / Area;
            if (U >= 0. && V >= 0. && U + V <= 1.)
                return A.Z + U * (B.Z - A.Z) + V * (C.Z - A.Z);
        }
        return {};
    };
    for (const T Terrain : {T::Borodino, T::Peipus, T::Sekigahara, T::Palaepaphos, T::Thermopylae, T::River})
    {
        const auto Areas = battle::MarchTerrainAreas(Terrain, Field);
        const bool bFrozenLake = Terrain == T::Peipus;
        const auto Layout = MakeSurroundingLandscape(Terrain, Half, nullptr, Areas, false, bFrozenLake, false, true);
        int32 FarTrees = 0, FarBatches = 0;
        for (const auto& Batch : Layout.Groves)
        {
            bool bHorizon = false;
            for (const auto& Instance : Batch.Instances)
            {
                const FVector Point = Instance.GetLocation();
                if (BeyondField(Point) < 60000.)
                    continue;
                ++FarTrees;
                bHorizon = true;
                const auto Ground = GroundAt(Layout.Ground, Point);
                TestTrue(TEXT("Horizon silhouettes are rooted in the rendered terrain"),
                    Ground && FMath::Abs(Point.Z - *Ground) < 50.);
                if (bFrozenLake)
                    TestTrue(TEXT("The horizon forest leaves the frozen lake open"), Point.Y <= .18 * Half.Y);
                if (Terrain == T::River)
                    TestTrue(TEXT("The horizon forest leaves the river corridor open"),
                        FMath::Abs(Point.X) > RiverHalfWidth || FMath::Abs(Point.Y) < Half.Y);
                if (Terrain == T::Thermopylae)
                    TestTrue(TEXT("The horizon forest stays on the landward side of the coast"), Point.Y > -Half.Y);
            }
            if (bHorizon)
            {
                ++FarBatches;
                TestFalse(TEXT("Horizon silhouettes request no shadows"), Batch.bCastShadow);
            }
        }
        TestTrue(FString::Printf(TEXT("Map %d has a bounded population of distant tree silhouettes"), int32(Terrain)),
            FarTrees >= 30 && FarTrees <= 180);
        TestTrue(TEXT("Horizon trees share at most two instance batches"), FarBatches <= 2);
        TestFalse(TEXT("Horizon trees add no tactical cover"),
            std::ranges::any_of(Layout.Scenery.ScreenCover, [&](const battle::SceneryCover& Cover)
            {
                return BeyondField(FVector(Cover.center.x, Cover.center.y, Cover.center.z) * Cm) >= 60000.;
            }));
    }

    const auto Areas = battle::MarchTerrainAreas(T::Borodino, Field);
    const auto NonStock = MakeSurroundingLandscape(T::Borodino, Half, nullptr, Areas);
    for (const auto& Batch : NonStock.Groves)
        for (const auto& Instance : Batch.Instances)
            TestTrue(TEXT("Non-stock exteriors keep their original tree range"), BeyondField(Instance.GetLocation()) < 60000.);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentStockHorizonWoodsTest, "RegimentBattle.Presentation.StockHorizonWoods",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentStockHorizonWoodsTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    using F = battle::TerrainFeature;
    using S = ERegimentRingMapScenery;
    struct FSite
    {
        T Terrain;
        const TCHAR* Name;
        battle::MarchField Field;
        bool bJapanese = false;
        bool bRiver = false;
    };
    constexpr FSite Sites[] = {
        {T::Breitenfeld, TEXT("Breitenfeld"), {790, 510}},
        {T::Nordlingen, TEXT("Nordlingen"), {790, 510}},
        {T::Okehazama, TEXT("Okehazama"), {735, 480}, true},
        {T::Nagashino, TEXT("Nagashino"), {735, 480}, true, true},
        {T::Sekigahara, TEXT("Sekigahara"), {735, 510}, true},
    };
    const auto IsTree = [](const FShapeBatch& Batch)
    {
        return Batch.Shape == EShape::HorizonBroadleaf || Batch.Shape == EShape::HorizonConifer;
    };
    const auto CountTrees = [&](const FSurroundingLandscape& Landscape)
    {
        int32 Count = 0;
        for (const auto& Batch : Landscape.Groves)
            if (IsTree(Batch))
                Count += Batch.Instances.Num();
        return Count;
    };
    int32 TemperateCount = 0;
    for (const auto& Site : Sites)
    {
        const FString Name(Site.Name);
        const auto Areas = RegimentVisualTerrainAreas(Site.Terrain, Site.Field);
        const auto Hill = battle::MarchHill(Site.Terrain, Site.Field);
        const FVector2D Half(Cm * Site.Field.HalfWidth(), Cm * Site.Field.HalfHeight());
        const auto Core = BuildRegimentGroundMesh(Hill ? &*Hill : nullptr, Half.X, Half.Y, Areas,
            false, Site.Terrain == T::Nordlingen);
        const auto MakeLayout = [&](bool bStock, S RingSite = S::None, bool bUnpainted = true)
        {
            return MakeSurroundingLandscape(Site.Terrain, Half, &Core, Areas, true, false,
                Site.bRiver, bStock, RingSite, bUnpainted);
        };
        const auto Layout = MakeLayout(true);
        const auto Repeat = MakeLayout(true);
        const auto Painted = MakeLayout(true, S::None, false);
        const UE::Geometry::FDynamicMeshAABBTree3 Ground(&Layout.Ground, true);
        int32 Near[4] = {}, Middle[4] = {};
        int32 NearMiddleBatches = 0, Needles = 0, Total = 0;
        bool bRooted = true, bShadows = false, bRepeatable = Layout.Groves.Num() == Repeat.Groves.Num();
        for (int32 Index = 0; Index < Layout.Groves.Num(); ++Index)
        {
            const auto& Batch = Layout.Groves[Index];
            if (!IsTree(Batch))
                continue;
            const auto* Copy = Repeat.Groves.IsValidIndex(Index) ? &Repeat.Groves[Index] : nullptr;
            bRepeatable &= Copy && Copy->Shape == Batch.Shape && Copy->Color == Batch.Color &&
                Copy->Instances.Num() == Batch.Instances.Num();
            bool bNearMiddle = false;
            for (int32 Tree = 0; Tree < Batch.Instances.Num(); ++Tree)
            {
                const auto& Instance = Batch.Instances[Tree];
                bRepeatable &= Copy && Copy->Instances.IsValidIndex(Tree) && Instance.Equals(Copy->Instances[Tree]);
                const FVector P = Instance.GetLocation();
                const double X = FMath::Abs(P.X) - Half.X, Y = FMath::Abs(P.Y) - Half.Y;
                const double Beyond = FMath::Max(X, Y);
                const int32 Side = X > Y ? (P.X > 0. ? 0 : 1) : (P.Y > 0. ? 2 : 3);
                if (Beyond >= 5000. && Beyond <= 18000.)
                    ++Near[Side];
                else if (Beyond >= 19000. && Beyond <= 56000.)
                    ++Middle[Side];
                else
                    continue;
                bNearMiddle = true;
                ++Total;
                Needles += Batch.Shape == EShape::HorizonConifer;
                double Time = 0.;
                int32 Triangle = INDEX_NONE;
                bRooted &= Ground.FindNearestHitTriangle(FRay3d(P + 100. * FVector::UpVector, -FVector::UpVector),
                    Time, Triangle) && FMath::Abs(Time - 100.) < 50.;
            }
            if (bNearMiddle)
            {
                ++NearMiddleBatches;
                bShadows |= Batch.bCastShadow;
            }
        }
        for (int32 Side = 0; Side < 4; ++Side)
        {
            TestTrue(FString::Printf(TEXT("%s side %d has a substantial near wood (%d trees)"), *Name, Side, Near[Side]),
                Near[Side] >= 40);
            TestTrue(FString::Printf(TEXT("%s side %d has rolling woods behind the near stand (%d trees)"),
                *Name, Side, Middle[Side]), Middle[Side] >= 85);
        }
        const int32 Added = CountTrees(Layout) - CountTrees(Painted);
        AddInfo(FString::Printf(TEXT("%s adds %d trees"), *Name, Added));
        TestTrue(Name + TEXT(" adds substantial woodland within the instance budget"), Added >= 900 && Added <= 2400);
        TestTrue(Name + TEXT(" keeps grounded, deterministic woods in at most six shadowless batches"),
            bRooted && bRepeatable && !bShadows && NearMiddleBatches <= 6);
        TestTrue(Name + TEXT(" adds no tactical cover"), Layout.Scenery.ScreenCover.size() == Painted.Scenery.ScreenCover.size());
        TestTrue(Name + TEXT(" uses its regional tree mix"), Site.bJapanese ? Needles == Total : Needles > 0 && Needles < Total);
        if (Site.Terrain == T::Breitenfeld)
        {
            TemperateCount = Added;
            TestTrue(TEXT("Painted stock terrain leaves the original sparse horizon trees"), CountTrees(Painted) < 510);
            TestTrue(TEXT("A Ring site keeps the original sparse horizon trees"), CountTrees(MakeLayout(true, S::WatchHill)) < 510);
            TestEqual(TEXT("A non-stock layout keeps stock skyline meshes disabled"), CountTrees(MakeLayout(false)), 0);
        }
    }

    constexpr battle::MarchField Field{560, 380};
    const FVector2D Half(28000., 19000.);
    for (const T Terrain : {T::Cannae, T::Peipus, T::Thermopylae, T::Patay, T::Lutzen})
    {
        const bool bLake = Terrain == T::Peipus;
        auto Areas = battle::MarchTerrainAreas(Terrain, Field);
        if (Terrain == T::Patay)
            Areas.push_back({100.f, -190.f, 106.f, 190.f, false, F::Road});
        const auto Layout = MakeSurroundingLandscape(Terrain, Half, nullptr, Areas, true, bLake, false, true);
        const auto Painted = MakeSurroundingLandscape(Terrain, Half, nullptr, Areas, true, bLake, false, true, S::None, false);
        const int32 Added = CountTrees(Layout) - CountTrees(Painted);
        AddInfo(FString::Printf(TEXT("Map %d adds %d trees"), int32(Terrain), Added));
        if (Terrain == T::Lutzen)
            TestEqual(TEXT("A retired terrain receives no additional woods"), Added, 0);
        else if (Terrain == T::Cannae || Terrain == T::Thermopylae)
            TestTrue(TEXT("Dry terrain receives visibly sparser woods"), Added >= 250 && Added < TemperateCount);
        else
            TestTrue(TEXT("Water and road exclusions still leave room for substantial woods"), Added >= 450);
        bool bClear = true;
        for (const auto& Batch : Layout.Groves)
        {
            if (!IsTree(Batch))
                continue;
            for (const auto& Instance : Batch.Instances)
            {
                const FVector P = Instance.GetLocation();
                if (bLake)
                    bClear &= P.Y < .18 * Half.Y && Batch.Shape == EShape::HorizonConifer &&
                        Batch.Color == EBoardColor::WinterTrees;
                else if (Terrain == T::Thermopylae)
                    bClear &= P.Y >= -Half.Y;
                else if (Terrain == T::Patay)
                    bClear &= P.X <= 9700. || P.X >= 10900.;
            }
        }
        TestTrue(FString::Printf(TEXT("Map %d woodland leaves ice, coast and roads open"), int32(Terrain)), bClear);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSekigaharaValleyTest, "RegimentBattle.Presentation.SekigaharaValley",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSekigaharaValleyTest::RunTest(const FString&)
{
    constexpr auto Terrain = battle::MarchTerrain::Sekigahara;
    constexpr battle::MarchField Field{735, 510};
    const auto Areas = battle::MarchTerrainAreas(Terrain, Field);
    const auto Batches = MakeTerrain(Terrain, Field);
    TestTrue(TEXT("Native field zones remain available to the simulation"), std::ranges::any_of(Areas, [](const auto& Area)
    {
        return Area.feature == battle::TerrainFeature::PloughedField;
    }));
    TestFalse(TEXT("Terrain dressing does not cover the painted paddies with rectangular furrows"),
        Batches.ContainsByPredicate([](const auto& Batch)
        {
            return Batch.Color == EBoardColor::Harvest || Batch.Color == EBoardColor::Rut;
        }));

    const FVector2D Half(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
    const auto Hill = battle::MarchHill(Terrain, Field);
    const auto Core = BuildRegimentHillMesh(*Hill, Half.X, Half.Y, Areas);
    const auto Surroundings = MakeSurroundingLandscape(Terrain, Half, &Core, Areas, true);
    double NorthRidge = 0.0;
    double SouthRidge = 0.0;
    for (const int32 Id : Surroundings.Ground.VertexIndicesItr())
    {
        const FVector P = Surroundings.Ground.GetVertex(Id);
        if (FMath::Abs(P.X) > Half.X)
            continue;
        const double Beyond = FMath::Abs(P.Y) - Half.Y;
        if (FMath::IsNearlyZero(Beyond))
            TestTrue(TEXT("The foothills meet the actual battlefield edge"),
                FMath::IsNearlyEqual(P.Z, Cm * battle::HillHeight(*Hill, {float(P.X / Cm), float(P.Y / Cm), 0.f}), .01));
        if (Beyond >= 27000.0 && Beyond <= 90000.0)
        {
            auto& Ridge = P.Y > 0.0 ? NorthRidge : SouthRidge;
            Ridge = FMath::Max(Ridge, P.Z);
        }
    }
    TestTrue(TEXT("Both sides show substantial foothills in the long view"), NorthRidge > 8000.0 && SouthRidge > 8000.0);
    int32 GroveInstances = 0;
    for (const auto& Batch : Surroundings.Groves)
        GroveInstances += Batch.Instances.Num();
    TestTrue(TEXT("The slopes have tree cover within the original exterior instance budget"),
        GroveInstances > 0 && GroveInstances <= 140);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPracticeHorizonTest, "RegimentBattle.Tutorials.PracticeHorizon",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPracticeHorizonTest::RunTest(const FString&)
{
    for (bool bPractice : {false, true})
    {
        const auto Surroundings = MakeSurroundingLandscape(battle::MarchTerrain::OpenField, {12000., 4500.},
            nullptr, {}, false, false, false, true, ERegimentRingMapScenery::None, true, true, bPractice);
        for (const FName Mesh : {FName(TEXT("CliffLedge")), FName(TEXT("CliffCorner"))})
            TestEqual(TEXT("Only the ordinary map has the cliff assembly"),
                Surroundings.Scenery.Instances.Contains(Mesh), !bPractice);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSceneryKitTest, "RegimentBattle.Presentation.FieldScenery",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FRegimentSceneryKitTest::RunTest(const FString&)
{
    auto* Bridge =
        LoadObject<UStaticMesh>(nullptr, TEXT("/BattleScenery/Meshes/BridgeSpan.BridgeSpan"), nullptr, LOAD_NoWarn);
    if (!TestNotNull(TEXT("The battle bridge comes from the mounted field scenery kit"), Bridge))
        return false;
    using Map = battle::MarchTerrain;
    FRegimentFieldScenery Crossing;
    MakeTerrain(Map::StirlingBridge, {}, true, false, &Crossing, true);
    const auto* Deck = Crossing.Instances.Find(TEXT("BridgeSpan"));
    if (!TestNotNull(TEXT("The playable Stirling crossing uses the mesh deck"), Deck))
        return false;
    TestEqual(TEXT("One bridge spans the surveyed channel in three sections"), Deck->Num(), 3);
    const auto Openings = battle::MarchCrossingsFor(Map::StirlingBridge);
    for (const FName Detail : {FName(TEXT("BankWillow")), FName(TEXT("RiverPebbles"))})
    {
        const auto* Shore = Crossing.Instances.Find(Detail);
        if (!TestNotNull(TEXT("Stirling has small shoreline details"), Shore))
            return false;
        for (const FTransform& Instance : *Shore)
        {
            const FVector P = Instance.GetLocation();
            TestTrue(TEXT("Shore detail is on dry ground"), FMath::Abs(P.X) > RiverHalfWidth);
            for (const auto& Opening : Openings)
                TestTrue(TEXT("Shore detail clears the crossing"), FMath::Abs(P.Y - 100. * Opening.y) >
                                                                       100. * Opening.half_width + 100.);
        }
    }
    for (const auto& Transform : *Deck)
        TestEqual(TEXT("The visible deck follows the passable crossing"), Transform.GetLocation().Y,
                  double(Openings[0].y) * 100.);
    FRegimentFieldScenery Poltava;
    MakeTerrain(Map::Poltava, {560, 380}, true, false, &Poltava);
    TestTrue(TEXT("Poltava uses temperate shrubs and fieldstones"),
             Poltava.Instances.Contains(TEXT("HazelShrub")) && Poltava.Instances.Contains(TEXT("FieldFlints")));
    FRegimentFieldScenery DryWoods;
    MakeTerrain(Map::Thermopylae, {560, 380}, true, false, &DryWoods);
    TestTrue(TEXT("Thermopylae uses low thorn scrub and shale"),
             DryWoods.Instances.Contains(TEXT("DryThorn")) && DryWoods.Instances.Contains(TEXT("ShaleChips")));
    TestTrue(TEXT("Poltava's redoubts have timber revetments integrated into the soil"),
             Poltava.Instances.Contains(TEXT("TimberRail")));
    TestFalse(TEXT("Poltava uses the continuous terrain instead of repeated ditch or bank models"),
              Poltava.Instances.Contains(TEXT("Ditch")) || Poltava.Instances.Contains(TEXT("RedoubtStraight")));
    FRegimentFieldScenery Borodino;
    MakeTerrain(Map::Borodino, {560, 380}, true, false, &Borodino);
    const auto* Joints = Borodino.Instances.Find(TEXT("RedoubtCorner"));
    if (!TestNotNull(TEXT("The two real front-bank junctions have corner pieces"), Joints))
        return false;
    TestEqual(TEXT("No corner closes an entrance or an isolated shoulder"), Joints->Num(), 2);
    FRegimentFieldScenery Granicus;
    MakeTerrain(Map::Granicus, {560, 380}, true, false, &Granicus);
    TestTrue(TEXT("Fords on fallback terrain receive shallow liners"), Granicus.Instances.Contains(TEXT("Ford")));
    FRegimentFieldScenery PaintedGranicus;
    MakeTerrain(Map::Granicus, {560, 380}, true, false, &PaintedGranicus, true);
    TestFalse(TEXT("Painted fords do not draw a separate liner over the channel"),
        PaintedGranicus.Instances.Contains(TEXT("Ford")));
    FRegimentFieldScenery Waterloo;
    MakeTerrain(Map::Waterloo, {560, 380}, true, false, &Waterloo);
    TestTrue(TEXT("Waterloo places shelter-sized boulders"), Waterloo.Instances.Contains(TEXT("FieldBoulder")));
    FRegimentFieldScenery Props;
    for (FName Small : {FName(TEXT("FieldFlints")), FName(TEXT("RiverPebbles")), FName(TEXT("ShaleChips"))})
        Props.Place(Small, {0, 0, 0});
    TestTrue(TEXT("Small stones stay decorative"), Props.ScreenCover.empty());
    Props.Place(TEXT("FieldBoulder"), {100, 200, 0});
    Props.Place(TEXT("HazelShrub"), {300, 400, 0});
    Props.Place(TEXT("WoodEdgeSparse"), {600, 800, 0});
    TestEqual(TEXT("One boulder, one shrub and two individual tree trunks"), int32(Props.ScreenCover.size()), 4);
    if (!Props.ScreenCover.empty())
        TestTrue(TEXT("Board centimetres become simulation metres"), Props.ScreenCover[0].center == battle::Vec3{1, 2, 0});
    TestTrue(TEXT("The three farms have distinct assembled roofs"),
             Waterloo.Instances.Contains(TEXT("RoofTile")) && Waterloo.Instances.Contains(TEXT("RoofHipped")) &&
                 Waterloo.Instances.Contains(TEXT("RoofSlate")));
    const auto* Bases = Waterloo.Instances.Find(TEXT("FarmPlinth"));
    if (!TestNotNull(TEXT("Waterloo houses sit on fitted masonry"), Bases))
        return false;
    const auto Hill = battle::MarchHill(Map::Waterloo, {560, 380});
    for (const FTransform& Base : *Bases)
        for (const double X : {-305., 305.})
            for (const double Y : {-217., 217.})
            {
                const FVector Top = Base.TransformPosition(FVector(X, Y, 0.));
                const FVector Foot = Base.TransformPosition(FVector(X, Y, -100.));
                const double Z = Cm * battle::HillHeight(*Hill, {float(Top.X / Cm), float(Top.Y / Cm), 0.f});
                TestTrue(TEXT("Masonry spans the hillside at every corner"), Foot.Z <= Z && Top.Z >= Z);
            }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSceneryCatalogTest, "RegimentBattle.Presentation.FieldSceneryCatalog",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::EngineFilter)

bool FRegimentSceneryCatalogTest::RunTest(const FString&)
{
    TSet<FName> Used;
    for (int32 Id = 0; Id <= int32(battle::MarchTerrain::Okehazama); ++Id)
    {
        const auto Choice = static_cast<battle::MarchTerrain>(Id);
        const battle::MarchField Field{560, 380};
        FRegimentFieldScenery Layout;
        MakeTerrain(Choice, Field, true, Choice == battle::MarchTerrain::Peipus, &Layout);
        Layout.Horizon(
            Choice, {Field.HalfWidth() * Cm, Field.HalfHeight() * Cm}, [](const FVector2D&) { return 0.; },
            [](const FVector2D&) { return false; });
        for (const auto& Entry : Layout.Instances)
            if (!Entry.Value.IsEmpty())
                Used.Add(Entry.Key);
    }
    Used.Remove(TEXT("FarmPlinth"));
    TestEqual(TEXT("All field scenery meshes have gameplay placement rules"), Used.Num(), 45);
    for (const FName Detail : {FName(TEXT("HazelShrub")), FName(TEXT("DryThorn")), FName(TEXT("BankWillow")),
                               FName(TEXT("FieldFlints")), FName(TEXT("ShaleChips")), FName(TEXT("RiverPebbles"))})
        TestTrue(*Detail.ToString(), Used.Contains(Detail));
    for (const FName Key : Used)
    {
        const FString Name = Key.ToString();
        const FString Path = FString::Printf(TEXT("/BattleScenery/Meshes/%s.%s"), *Name, *Name);
        if (auto* Mesh = LoadObject<UStaticMesh>(nullptr, *Path))
        {
            for (const auto& Slot : Mesh->GetStaticMaterials())
                TestTrue(*Name, Slot.MaterialInterface && Slot.MaterialInterface->CheckMaterialUsage_Concurrent(
                                                              MATUSAGE_InstancedStaticMeshes));
        }
        else
            AddError(Path);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentWaterlooRoofTest, "RegimentBattle.Presentation.WaterlooRoofs",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentWaterlooRoofTest::RunTest(const FString&)
{
    const auto Batches = MakeTerrain(battle::MarchTerrain::Waterloo, {560, 380});
    const auto* Roofs = Batches.FindByPredicate([](const auto& Batch)
    {
        return Batch.Shape == EShape::Box && Batch.Color == EBoardColor::Orange;
    });
    if (!TestNotNull(TEXT("The three farms have roof panels"), Roofs) ||
        !TestEqual(TEXT("Waterloo has two panels per farm"), Roofs->Instances.Num(), 6))
        return false;

    for (int32 I = 0; I < Roofs->Instances.Num(); I += 2)
    {
        const auto& Left = Roofs->Instances[I];
        const auto& Right = Roofs->Instances[I + 1];
        const auto LeftRidge = Left.TransformPosition(FVector(0, 50, 0));
        const auto RightRidge = Right.TransformPosition(FVector(0, -50, 0));
        TestTrue(TEXT("Left panel rises toward the ridge"),
            LeftRidge.Z > Left.TransformPosition(FVector(0, -50, 0)).Z);
        TestTrue(TEXT("Right panel rises toward the ridge"),
            RightRidge.Z > Right.TransformPosition(FVector(0, 50, 0)).Z);
        TestTrue(TEXT("The two planes meet without a gap"), LeftRidge.Y >= RightRidge.Y);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBorodinoVillageTest, "RegimentBattle.Presentation.BorodinoVillage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBorodinoVillageTest::RunTest(const FString&)
{
    const FVector2D Field(41000.0, 26750.0);
    const auto Slope = [](FVector2D Point) { return .18 * Point.X + .06 * Point.Y; };
    FSurroundingLandscape Landscape;
    MakeScenicVillage(Landscape, battle::MarchTerrain::Borodino, Field, Slope);
    const auto* Foundations = Landscape.Village.FindByPredicate([](const FShapeBatch& Batch)
    {
        return Batch.Shape == EShape::Box && Batch.Color == EBoardColor::WallStone;
    });
    if (!TestNotNull(TEXT("The village has masonry footings"), Foundations))
        return false;
    TestEqual(TEXT("Ten dwellings, two service sheds, and the church have grounded foundations"),
        Foundations->Instances.Num(), 13);
    for (const auto& Foundation : Foundations->Instances)
        for (const double X : {-50.0, 50.0})
            for (const double Y : {-50.0, 50.0})
            {
                const auto Bottom = Foundation.TransformPosition({X, Y, -50.0});
                TestTrue(TEXT("Settlement footings stay outside playable terrain"), Bottom.Y < -Field.Y);
                TestTrue(TEXT("Every corner of a masonry footing is embedded in the slope"),
                    Bottom.Z < Slope(FVector2D(Bottom.X, Bottom.Y)));
            }
    TestTrue(TEXT("The village uses a bounded number of shape batches"), Landscape.Village.Num() <= 11);
    TestTrue(TEXT("Both lanes are baked into one exterior surface"), Landscape.VillageRoads.TriangleCount() > 100);
    for (const int32 Id : Landscape.VillageRoads.VertexIndicesItr())
    {
        const FVector Vertex = Landscape.VillageRoads.GetVertex(Id);
        TestTrue(TEXT("The exterior lane follows the same ground sample as the houses"),
            FMath::IsNearlyEqual(Vertex.Z - Slope(FVector2D(Vertex.X, Vertex.Y)), RegimentScenicRoadLiftCm, .51));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPatayExteriorRoadsTest, "RegimentBattle.Presentation.PatayExteriorRoads",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPatayExteriorRoadsTest::RunTest(const FString&)
{
    constexpr auto Terrain = battle::MarchTerrain::Patay;
    const battle::MarchField Field{765, 480};
    const FVector2D HalfExtent(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
    const auto Hill = battle::MarchHill(Terrain, Field);
    if (!TestTrue(TEXT("Patay has the dry swale relief"), Hill.has_value()))
        return false;
    const auto Areas = battle::MarchTerrainAreas(Terrain, Field);
    const auto Core = BuildRegimentGroundMesh(&*Hill, HalfExtent.X, HalfExtent.Y, Areas);
    const auto Landscape = MakeSurroundingLandscape(Terrain, HalfExtent, &Core, Areas);
    if (!TestTrue(TEXT("Patay roads continue onto the exterior"), Landscape.ExteriorRoads.TriangleCount() > 0))
        return false;

    const auto Bounds = Landscape.ExteriorRoads.GetBounds();
    TestTrue(TEXT("The west lane reaches the exterior"), Bounds.Min.X < -1.5 * HalfExtent.X);
    TestTrue(TEXT("The east lane ends inside the field"), Bounds.Max.X < HalfExtent.X);
    TestTrue(TEXT("Both cross-track ends reach the exterior"),
        Bounds.Min.Y < -1.5 * HalfExtent.Y && Bounds.Max.Y > 1.5 * HalfExtent.Y);
    for (const auto& Area : Areas)
    {
        if (Area.feature != battle::TerrainFeature::Road)
            continue;
        TestTrue(TEXT("Gameplay roads still end inside the field"),
            Cm * Area.min_x > -HalfExtent.X && Cm * Area.max_x < HalfExtent.X &&
            Cm * Area.min_y > -HalfExtent.Y && Cm * Area.max_y < HalfExtent.Y);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentStockVistaRoadsTest, "RegimentBattle.Presentation.StockVistas.Roads",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentStockVistaRoadsTest::RunTest(const FString&)
{
    using namespace UE::Geometry;
    using T = battle::MarchTerrain;
    using S = ERegimentRingMapScenery;
    using F = battle::TerrainFeature;
    struct FSite
    {
        T Terrain;
        battle::MarchField Field;
        // Authored cross-coordinate of each exit, as a fraction of that side's half length.
        // Zero denotes no road on that side.
        double West, East;
        double South = 0., North = 0.;
        bool bSurveyRiver = false;
    };
    constexpr FSite Sites[] = {
        {T::Breitenfeld, {790, 510}, .50, .50},
        {T::Sekigahara, {735, 510}, -.026, -.026},
        {T::Bosworth, {765, 480}, -.047, .021},
        {T::Crecy, {735, 480}, -.59, 0.},
        {T::Thermopylae, {735, 455}, -.001, -.001},
        {T::Okehazama, {735, 480}, .148, 0.},
        {T::Chaeronea, {560, 380}, .46, .46},
        {T::Poltava, {765, 495}, -.077, 0.},
        {T::Austerlitz, {790, 510}, .330, .479, 0., 0., true},
        {T::Borodino, {820, 535}, .280, 0., 0., 0., true},
        {T::Marengo, {790, 510}, -.020, -.020},
        {T::Waterloo, {790, 535}, -.0445, -.0445},
        {T::Wachau, {820, 535}, 0., .076, -.385, -.330},
    };
    for (const auto& Site : Sites)
    {
        const FString Name(RegimentMissionPresets::TerrainKey(Site.Terrain));
        const FVector2D Half(Cm * Site.Field.HalfWidth(), Cm * Site.Field.HalfHeight());
        const auto Areas = RegimentVisualTerrainAreas(Site.Terrain, Site.Field);
        const auto Hill = battle::MarchHill(Site.Terrain, Site.Field);
        const auto Core = BuildRegimentGroundMesh(Hill ? &*Hill : nullptr, Half.X, Half.Y, Areas, false,
            Site.Terrain == T::Poltava);
        const auto MakeLayout = [&](bool bStock, S RingSite = S::None, bool bUnpainted = true)
        {
            return MakeSurroundingLandscape(Site.Terrain, Half, &Core, Areas,
                true, false, Site.bSurveyRiver || Site.Terrain == T::Chaeronea, true, RingSite, bUnpainted, bStock);
        };
        const auto Layout = MakeLayout(true);
        const auto& Road = Layout.ExteriorRoads;
        if (!TestTrue(Name + TEXT(" has an exterior lane"), Road.TriangleCount() > 0))
            continue;

        const double Centers[] = {Site.West, Site.East, Site.South, Site.North};
        const auto AlongY = [&](FVector V) { return FMath::Abs(V.Y) >= Half.Y - .01; };
        int32 Exits[4] = {};
        double Reach[4] = {};
        bool bOnlyExits = true;
        bool bSeamUV = true;
        bool bGrounded = true;
        int32 MatchedInnerVertices = 0, MissingGround = 0, BadLift = 0, BadNormal = 0, BadWinding = 0;
        double MinVertexLift = 2000., MaxVertexLift = -2000.;
        const auto& Interior = Layout.InteriorRoads;
        const auto* InnerUVs = Interior.Attributes()->PrimaryUV();
        const FDynamicMeshAABBTree3 Ground(&Layout.Ground, true);
        const auto* UVs = Road.Attributes()->PrimaryUV();
        const auto* Normals = Road.Attributes()->PrimaryNormals();
        const double RayZ = Layout.Ground.GetBounds().Max.Z + 100.;
        for (const int32 Id : Road.VertexIndicesItr())
        {
            const FVector V = Road.GetVertex(Id);
            const bool bAlongY = AlongY(V);
            const double Along = bAlongY ? V.Y : V.X;
            const double Across = bAlongY ? V.X : V.Y;
            const double CrossLimit = bAlongY ? Half.X : Half.Y;
            const int32 Side = (bAlongY ? 2 : 0) + (Along < 0. ? 0 : 1);
            const double Center = Centers[Side];
            const double Depth = FMath::Abs(Along) - (bAlongY ? Half.Y : Half.X);
            bOnlyExits &= Center != 0. && Depth >= -.01 && FMath::Abs(Across) < CrossLimit;
            Reach[Side] = FMath::Max(Reach[Side], Depth);
            if (Depth < .01)
            {
                ++Exits[Side];
                bSeamUV &= FMath::Abs(Across - Center * CrossLimit) < 730.;
                for (const int32 InnerId : Interior.VertexIndicesItr())
                    if (V.Equals(Interior.GetVertex(InnerId), .05) &&
                        UVs->GetElement(Id).Equals(InnerUVs->GetElement(InnerId), .001f))
                    {
                        ++MatchedInnerVertices;
                        break;
                    }
            }
            double Time = 0.;
            int32 Triangle = INDEX_NONE;
            FVector Sample(V.X, V.Y, RayZ);
            bool bHit = Ground.FindNearestHitTriangle(FRay3d(Sample, -FVector::UpVector), Time, Triangle);
            if (!bHit && Depth < .01)
            {
                // A vertical ray through an open mesh boundary can miss an otherwise exact seam vertex.
                // Sample 0.05 cm outward while the position and UV above still require an exact join.
                Sample[bAlongY ? 1 : 0] += FMath::Sign(Along) * .05;
                bHit = Ground.FindNearestHitTriangle(FRay3d(Sample, -FVector::UpVector), Time, Triangle);
                if (bHit)
                    AddInfo(Name + FString::Printf(TEXT(" verified ground just outside seam (%.2f, %.2f)"), V.X, V.Y));
            }
            const double Lift = V.Z - (RayZ - Time);
            MissingGround += !bHit;
            if (bHit)
            {
                MinVertexLift = FMath::Min(MinVertexLift, Lift);
                MaxVertexLift = FMath::Max(MaxVertexLift, Lift);
                BadLift += Lift < 4. || Lift > 28.;
            }
        }
        double MinFaceLift = 28., MaxFaceLift = 0.;
        for (const int32 Triangle : Road.TriangleIndicesItr())
        {
            const auto IDs = Road.GetTriangle(Triangle);
            const FVector A = Road.GetVertex(IDs.A), B = Road.GetVertex(IDs.B), C = Road.GetVertex(IDs.C);
            BadWinding += FVector::CrossProduct(C - A, B - A).Z <= 0.;
            const FVector P = (A + B + C) / 3.;
            double Time = 0.;
            int32 GroundTriangle = INDEX_NONE;
            bGrounded &= Ground.FindNearestHitTriangle(FRay3d({P.X, P.Y, RayZ}, -FVector::UpVector), Time, GroundTriangle);
            const double Lift = P.Z - (RayZ - Time);
            MinFaceLift = FMath::Min(MinFaceLift, Lift);
            MaxFaceLift = FMath::Max(MaxFaceLift, Lift);

            const auto UVIds = UVs->GetTriangle(Triangle);
            const auto NormalIds = Normals->GetTriangle(Triangle);
            for (int32 Corner = 0; Corner < 3; ++Corner)
            {
                const FVector V = Road.GetVertex(IDs[Corner]);
                const bool bAlongY = AlongY(V);
                const double Along = bAlongY ? V.Y : V.X;
                if (FMath::Abs(FMath::Abs(Along) - (bAlongY ? Half.Y : Half.X)) < .01)
                    bSeamUV &= FMath::IsNearlyEqual(double(UVs->GetElement(UVIds[Corner]).Y), Along / 1000., .001);
                const FVector3f Normal = Normals->GetElement(NormalIds[Corner]);
                BadNormal += Normal.Z <= .40f || !FMath::IsNearlyEqual(Normal.SizeSquared(), 1.f, .01f);
            }
        }
        TestTrue(Name + TEXT(" continues only authored exits at the board edge"), bOnlyExits && bSeamUV);
        TestEqual(Name + TEXT(" joins the true interior surface with matching position and UV"),
            MatchedInnerVertices, Exits[0] + Exits[1] + Exits[2] + Exits[3]);
        TestTrue(Name + FString::Printf(TEXT(" triangles remain above the grade (%.2f to %.2f cm)"), MinFaceLift, MaxFaceLift),
            MinFaceLift > 1. && MaxFaceLift < 36.);
        for (int32 Side = 0; Side < UE_ARRAY_COUNT(Exits); ++Side)
            TestTrue(Name + FString::Printf(TEXT(" has the expected reach and seam on side %d"), Side),
                Centers[Side] == 0. ? Exits[Side] == 0 : Exits[Side] >= 9 && Reach[Side] >= 18000. && Reach[Side] <= 35000.);
        TestTrue(Name + FString::Printf(
            TEXT(" has a low road profile and upward normals (lift %.2f to %.2f, %d misses, %d lifts, %d normals, %d reversed faces)"),
            MinVertexLift, MaxVertexLift, MissingGround, BadLift, BadNormal, BadWinding),
            bGrounded && MissingGround == 0 && BadLift == 0 && BadNormal == 0 && BadWinding == 0);

        if (Site.Terrain == T::Chaeronea)
        {
            TestTrue(TEXT("Chaeronea gameplay still stops short of both exits"), std::ranges::any_of(Areas, [&](const auto& Area)
            {
                return Area.feature == F::Road && Cm * Area.min_x > -.93 * Half.X && Cm * Area.max_x < .97 * Half.X;
            }));
        }
        if (Site.Terrain == T::Poltava)
        {
            TestTrue(TEXT("The visible track ends at the original east end, beside the unfinished works"),
                FMath::IsNearlyEqual(Interior.GetBounds().Max.X, -.27 * Half.X, 1.));
            TestTrue(TEXT("Poltava's gameplay road still spans its original west and east ends"),
                std::ranges::any_of(Areas, [&](const auto& Area)
                {
                    return Area.feature == F::Road && FMath::IsNearlyEqual(Cm * Area.min_x, -.83 * Half.X, 1.) &&
                        FMath::IsNearlyEqual(Cm * Area.max_x, -.27 * Half.X, 1.);
                }));
        }
        if (Site.Terrain == T::Poltava || HasNapoleonicVistas(Site.Terrain))
        {
            // Compare in plan view so tall tree centres and buried trunks cannot miss the road by height alone.
            FDynamicMesh3 Footprint(Road);
            for (const int32 Id : Footprint.VertexIndicesItr())
            {
                const FVector P = Footprint.GetVertex(Id);
                Footprint.SetVertex(Id, {P.X, P.Y, 0.});
            }
            const FDynamicMeshAABBTree3 RoadFootprint(&Footprint, true);
            const auto LacksClearance = [&](const FTransform& Tree)
            {
                const FVector P = Tree.GetLocation();
                double DistanceSquared = 0.;
                return RoadFootprint.FindNearestTriangle({P.X, P.Y, 0.}, DistanceSquared) == INDEX_NONE ||
                    DistanceSquared <= FMath::Square(400.);
            };
            for (const auto& Batch : Layout.Groves)
                TestTrue(Name + TEXT(" grove shapes leave the rendered route clear"), !Batch.Instances.ContainsByPredicate(LacksClearance));
            for (const auto& Entry : Layout.Scenery.Instances)
                if (Entry.Key == TEXT("WoodEdgeSparse") || Entry.Key == TEXT("WoodEdgeDense") || Entry.Key == TEXT("WoodEdgeOpening"))
                    TestTrue(Name + TEXT(" compound wood edges leave the rendered route clear"), !Entry.Value.ContainsByPredicate(LacksClearance));
        }
        if (Site.Terrain == T::Borodino)
        {
            TestTrue(TEXT("Borodino extends only the west approach and keeps the original east end"),
                FMath::IsNearlyEqual(Interior.GetBounds().Min.X, -Half.X, .01) &&
                FMath::IsNearlyEqual(Interior.GetBounds().Max.X, .73 * Half.X, 1.) &&
                std::ranges::any_of(Areas, [&](const auto& Area)
                {
                    return Area.feature == F::Road && FMath::IsNearlyEqual(Cm * Area.min_x, -.88 * Half.X, 1.);
                }));
        }
        if (Site.Terrain == T::Wachau)
        {
            const auto* Footings = Layout.Village.FindByPredicate([](const FShapeBatch& Batch)
            {
                return Batch.Shape == EShape::Box && Batch.Color == EBoardColor::WallStone;
            });
            if (TestNotNull(TEXT("Wachau has masonry footings"), Footings))
            {
                int32 Intersections = 0;
                for (const auto& Footing : Footings->Instances)
                {
                    // Test the generated road triangles in the oriented footing's local plane.
                    const FAxisAlignedBox2d Box(FVector2D(-50., -50.), FVector2D(50., 50.));
                    const auto Project = [&](int32 Id)
                    {
                        return FVector2D(Footing.InverseTransformPosition(Road.GetVertex(Id)));
                    };
                    for (const int32 Id : Road.TriangleIndicesItr())
                    {
                        const auto V = Road.GetTriangle(Id);
                        const FTriangle2d Projected(Project(V.A), Project(V.B), Project(V.C));
                        Intersections += FIntrTriangle2AxisAlignedBox2d(Projected, Box, false).Test();
                    }
                }
                TestEqual(TEXT("Wachau's ridge road clears every masonry footing in plan view"), Intersections, 0);
            }
            const FDynamicMeshAABBTree3 VillageLane(&Layout.VillageRoads, true);
            const FDynamicMeshAABBTree3 RidgeRoad(&Road, true);
            const FVector2D Junction(-.33 * Half.X - 375., Half.Y + 2840.);
            const auto RoadHeight = [&](const FDynamicMeshAABBTree3& Tree, FVector2D P) -> TOptional<double>
            {
                double Time = 0.;
                int32 Triangle = INDEX_NONE;
                if (Tree.FindNearestHitTriangle(FRay3d({P.X, P.Y, RayZ}, -FVector::UpVector), Time, Triangle))
                    return RayZ - Time;
                return {};
            };
            TestTrue(TEXT("Wachau's ridge road passes through the village lane junction without an overlapping strip"),
                RoadHeight(RidgeRoad, Junction - FVector2D(0., 245.)).IsSet() &&
                RoadHeight(RidgeRoad, Junction + FVector2D(0., 245.)).IsSet() &&
                !RoadHeight(RidgeRoad, Junction).IsSet() && RoadHeight(VillageLane, Junction).IsSet() &&
                !RoadHeight(VillageLane, Junction - FVector2D(0., 245.)).IsSet());
            for (const double Side : {-1., 1.})
            {
                const auto LaneZ = RoadHeight(VillageLane, Junction + FVector2D(0., Side * 185.));
                const auto RidgeZ = RoadHeight(RidgeRoad, Junction + FVector2D(0., Side * 215.));
                TestTrue(TEXT("The ridge and village lanes seat on the same grade at the junction"),
                    LaneZ && RidgeZ && FMath::Abs(*LaneZ - *RidgeZ) < 9.);
            }
        }
        if (Site.Terrain == T::Chaeronea || Site.Terrain == T::Poltava || Site.Terrain == T::Wachau)
        {
            TestEqual(TEXT("Painted terrain keeps its exterior road layout"), MakeLayout(true, S::None, false).ExteriorRoads.TriangleCount(), 0);
            TestEqual(TEXT("Ring terrain keeps its exterior road layout"), MakeLayout(true, S::WatchHill).ExteriorRoads.TriangleCount(), 0);
            TestEqual(TEXT("Custom maps keep their exterior road layout"), MakeLayout(false).ExteriorRoads.TriangleCount(), 0);
        }
    }

    constexpr battle::MarchField Field{560, 380};
    const FVector2D Half(28000., 19000.);
    for (const T Terrain : {T::Alesia, T::Granicus, T::Palaepaphos, T::Nordlingen, T::Lesnaya, T::Narva, T::Jena, T::Lutzen})
    {
        const auto Areas = RegimentVisualTerrainAreas(Terrain, Field);
        const auto Layout = MakeSurroundingLandscape(Terrain, Half, nullptr, Areas, true, false, true, true);
        TestEqual(FString(RegimentMissionPresets::TerrainKey(Terrain)) + TEXT(" adds no exterior road"),
            Layout.ExteriorRoads.TriangleCount(), 0);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentStockVistaOutcropsTest, "RegimentBattle.Presentation.StockVistas.Outcrops",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentStockVistaOutcropsTest::RunTest(const FString&)
{
    using namespace UE::Geometry;
    using T = battle::MarchTerrain;
    using S = ERegimentRingMapScenery;
    struct FSite
    {
        T Terrain;
        battle::MarchField Field;
        bool bSurveyRiver = false;
        bool bStockVistas = true;
    };
    constexpr FSite Sites[] = {
        {T::Alesia, {560, 380}}, {T::Cannae, {560, 380}}, {T::Chaeronea, {560, 380}, true},
        {T::Gaugamela, {560, 380}}, {T::Granicus, {560, 380}, true}, {T::Hydaspes, {560, 380}, true},
        {T::Thermopylae, {735, 455}}, {T::Palaepaphos, {560, 380}}, {T::Dorylaeum, {735, 480}, true},
        {T::Hastings, {560, 380}}, {T::Kalka, {765, 480}, true}, {T::Peipus, {560, 380}},
        {T::Agincourt, {765, 480}}, {T::Bosworth, {765, 480}}, {T::Castillon, {765, 480}, true},
        {T::Crecy, {735, 480}}, {T::Grunwald, {765, 480}}, {T::Patay, {765, 480}},
        {T::Breitenfeld, {790, 510}}, {T::Nordlingen, {790, 510}}, {T::Nagashino, {735, 480}, true},
        {T::Okehazama, {735, 480}}, {T::Sekigahara, {735, 510}},
        {T::Waterloo, {790, 535}}, {T::Lutzen, {790, 510}, false, false},
        {T::Austerlitz, {790, 510}, true}, {T::Borodino, {820, 535}, true},
        {T::Marengo, {790, 510}},
        {T::Lesnaya, {790, 510}, true}, {T::Narva, {790, 510}, true}, {T::Poltava, {765, 495}},
        {T::Wachau, {820, 535}}, {T::Jena, {790, 510}, false, false}, {T::Mikatagahara, {735, 480}, false, false},
    };
    int32 Plains = 0, Valley = 0;
    for (const auto& Site : Sites)
    {
        const auto Terrain = Site.Terrain;
        const auto Field = Site.Field;
        const FVector2D Half(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
        const FString Name(RegimentMissionPresets::TerrainKey(Terrain));
        const auto Areas = RegimentVisualTerrainAreas(Terrain, Field);
        const auto Hill = battle::MarchHill(Terrain, Field);
        const auto Core = BuildRegimentGroundMesh(Hill ? &*Hill : nullptr, Half.X, Half.Y, Areas, false,
            Terrain == T::Narva || Terrain == T::Poltava);
        const auto MakeLayout = [&](bool bUnpainted, S RingSite = S::None, bool bStock = true)
        {
            return MakeSurroundingLandscape(Terrain, Half, &Core, Areas, true,
                Terrain == T::Peipus, Site.bSurveyRiver, true, RingSite, bUnpainted, bStock);
        };
        const auto Layout = MakeLayout(true);
        const auto Painted = MakeLayout(false);
        TestTrue(Name + TEXT(" has no vista outcrops on painted terrain"), Painted.VistaBoulders.IsEmpty());
        const FDynamicMeshAABBTree3 Ground(&Layout.Ground, true);
        const FDynamicMeshAABBTree3 Roads(&Layout.ExteriorRoads, Layout.ExteriorRoads.TriangleCount() > 0);
        const double RayZ = Layout.Ground.GetBounds().Max.Z + 2000.;
        const int32 Added = Layout.VistaBoulders.Num();
        int32 TiltedMasses = 0;
        bool bGrounded = true;
        bool bClear = true;
        for (const FTransform& Rock : Layout.VistaBoulders)
        {
            const auto Rotation = Rock.Rotator();
            TiltedMasses += (FMath::Abs(Rotation.Pitch) > 5. || FMath::Abs(Rotation.Roll) > 5.) && Rock.GetScale3D().X > 2.;
            const FVector P = Rock.GetLocation();
            const double Beyond = FMath::Max(FMath::Abs(P.X) - Half.X, FMath::Abs(P.Y) - Half.Y);
            const FRay3d Ray({P.X, P.Y, RayZ}, -FVector::UpVector);
            double Time = 0.;
            int32 Triangle = INDEX_NONE;
            const bool bHit = Ground.FindNearestHitTriangle(Ray, Time, Triangle);
            const double Burial = RayZ - Time - P.Z;
            if (Terrain == T::Narva && bHit)
                bClear &= Layout.Materials[Layout.Ground.Attributes()->GetMaterialID()->GetValue(Triangle)] !=
                    EBoardColor::DeepWater;
            bGrounded &= bHit && Burial >= 5. && Burial <= 550. && Beyond >= 2700. && Beyond <= 58000.;
            bClear &= (Layout.ExteriorRoads.TriangleCount() == 0 || !Roads.FindNearestHitTriangle(Ray, Time, Triangle)) &&
                (Terrain != T::Peipus || P.Y < .18 * Half.Y) &&
                (Terrain != T::Chaeronea || P.Y > -.74 * Half.Y || P.Y < -1.02 * Half.Y) &&
                (Terrain != T::Castillon || FMath::Abs(P.X) > Half.X + 29000. ||
                    P.Y > -.83 * Half.Y || P.Y < -1.02 * Half.Y);
        }
        if (!Site.bStockVistas)
            TestEqual(Name + TEXT(" keeps its older exterior rock layout"), Added, 0);
        else
        {
            TestTrue(Name + FString::Printf(TEXT(" gets a few groups of slanted boulders and fragments (%d, %d tilted)"), Added, TiltedMasses),
                TiltedMasses >= 2 && Added > TiltedMasses && Added <= 75);
            TestTrue(Name + TEXT(" anchors the new groups below the exterior surface, clear of routes and water"),
                bGrounded && bClear);
            if (HasNapoleonicVistas(Terrain))
            {
                // Road clearings may move decorative exterior groves. These never feed the playable cover list.
                TestTrue(Name + TEXT(" adds no exterior cover on the playable field"),
                    std::ranges::none_of(Layout.Scenery.ScreenCover, [&](const auto& Cover)
                    {
                        return FMath::Abs(Cm * Cover.center.x) < Half.X && FMath::Abs(Cm * Cover.center.y) < Half.Y;
                    }));
            }
            else
                TestEqual(Name + TEXT(" changes no cover"), Layout.Scenery.ScreenCover.size(), Painted.Scenery.ScreenCover.size());
        }
        if (Terrain == T::Narva)
        {
            TestTrue(TEXT("A custom Narva mission excludes the outcrops"), MakeLayout(true, S::None, false).VistaBoulders.IsEmpty());
            TestTrue(TEXT("A Ring site excludes Narva outcrops"), MakeLayout(true, S::WatchHill).VistaBoulders.IsEmpty());
        }
        if (Terrain == T::Breitenfeld)
        {
            Plains = Added;
            const auto Ring = MakeLayout(true, S::WatchHill);
            TestTrue(TEXT("Ring battlefields exclude the new rock groups"), Ring.VistaBoulders.IsEmpty());
        }
        if (Terrain == T::Sekigahara)
            Valley = Added;
    }
    TestTrue(TEXT("The rugged valley has more outcrops than the plain"), Valley > Plains);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentStockVistaHazeTest, "RegimentBattle.Presentation.StockVistas.Haze",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentStockVistaHazeTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    UPackage* Package = CreatePackage(TEXT("/Game/Battle/Maps/UEDPIE_154_RegimentField"));
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("VistaHazeWorld"), Package);
    World->StreamingLevelsPrefix = TEXT("UEDPIE_154_");
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    AActor* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector);
        TActorIterator<AExponentialHeightFog> FogActor(World);
        if (TestTrue(TEXT("The stock board creates a height fog"), IsStockBattleMap(*World) && bool(FogActor)))
        {
            const auto* Fog = FogActor->GetComponent();
            constexpr battle::MarchField Field{790, 510};
            const battle::Obstacle Paint[] = {{14.f, 19.f, 32.f, 22.f, false, battle::TerrainFeature::Road}};
            Board.SetTerrain(T::Breitenfeld, Field);
            const float Start = Fog->StartDistance;
            const float Density = Fog->FogDensity;
            const float Opacity = Fog->FogMaxOpacity;
            TestTrue(TEXT("Stock haze reaches distant terrain while the tactical foreground stays clear"),
                Start >= 22000.f && Start < 48000.f && Density >= .018f &&
                Opacity >= .38f && Opacity <= .65f && !Fog->bEnableVolumetricFog);
            Board.SetTerrain(T::Thermopylae, Field);
            TestTrue(TEXT("The dry coast uses a different fog profile"), Fog->FogDensity != Density &&
                Fog->FogInscatteringLuminance.R > Fog->FogInscatteringLuminance.B);
            Board.SetTerrain(T::Breitenfeld, Field, {}, Paint);
            TestTrue(TEXT("Painting the same battlefield restores its original haze"),
                FMath::IsNearlyEqual(Fog->StartDistance, 65175.f, .1f) &&
                FMath::IsNearlyEqual(Fog->FogDensity, .006f) && FMath::IsNearlyEqual(Fog->FogMaxOpacity, .24f));
            Board.SetTerrain(T::Breitenfeld, Field);
            TestTrue(TEXT("Reloading the stock battlefield restores its distance haze"),
                Fog->StartDistance == Start && Fog->FogDensity == Density && Fog->FogMaxOpacity == Opacity);
            Board.SetTerrain(T::Breitenfeld, Field, FGuid(0x788422DD, 0x9AB54474, 0xA6FB874D, 0x54BD6622));
            TestTrue(TEXT("An unpainted custom mission on historical terrain retains the original haze"),
                FMath::IsNearlyEqual(Fog->StartDistance, 65175.f, .1f) &&
                FMath::IsNearlyEqual(Fog->FogDensity, .006f) && FMath::IsNearlyEqual(Fog->FogMaxOpacity, .24f));
            FGuid CrecyCampaign;
            FGuid::Parse(TEXT("B60CD12CBABE4FF6894C48ECB4F96421"), CrecyCampaign);
            Board.SetTerrain(T::Crecy, {735, 480}, CrecyCampaign);
            TestTrue(TEXT("The stock campaign stage uses distance haze"), Fog->FogDensity >= .018f);
            FMissionPreset Draft;
            if (TestTrue(TEXT("The catalogue supplies the campaign stage"), RegimentMissionPresets::LoadBuiltIn(CrecyCampaign, Draft)))
            {
                Draft.PaintedTerrain.Append(Paint, UE_ARRAY_COUNT(Paint));
                Board.SetTerrain(Draft, ERegimentBoardTerrainContext::SetupPreview);
                TestTrue(TEXT("A painted historical draft uses the original preview haze"),
                    FMath::IsNearlyEqual(Fog->FogDensity, .006f));
                Draft.PaintedTerrain.Reset();
                Board.SetTerrain(Draft, ERegimentBoardTerrainContext::SetupPreview);
                TestTrue(TEXT("An unpainted catalogue draft uses distance haze"), Fog->FogDensity >= .018f);
                Board.SetTerrain(Draft, ERegimentBoardTerrainContext::Battle);
                TestTrue(TEXT("The catalogue campaign carries its distance haze into battle"), Fog->FogDensity >= .018f);
                Draft.EditableCopyId = FGuid(0x788422DD, 0x9AB54474, 0xA6FB874D, 0x54BD6622);
                Draft.Id.Invalidate();
                Draft.HistoricalIdentity.Invalidate();
                Board.SetTerrain(Draft, ERegimentBoardTerrainContext::SetupPreview);
                TestTrue(TEXT("An unpainted editable copy uses the original preview haze"),
                    FMath::IsNearlyEqual(Fog->FogDensity, .006f));
                Board.SetTerrain(Draft, ERegimentBoardTerrainContext::Battle);
                TestTrue(TEXT("The same editable copy uses the original battle haze"),
                    FMath::IsNearlyEqual(Fog->FogDensity, .006f));
            }
            Board.SetTerrain(T::Hill, Field, MissionLargeHillEncounterId);
            TestTrue(TEXT("Switching to a Ring site restores its original haze"),
                FMath::IsNearlyEqual(Fog->StartDistance, 65175.f, .1f) &&
                FMath::IsNearlyEqual(Fog->FogDensity, .006f) && FMath::IsNearlyEqual(Fog->FogMaxOpacity, .24f));
            for (const auto& [Terrain, SiteField] : {std::pair{T::Lesnaya, Field},
                std::pair{T::Narva, Field}, std::pair{T::Poltava, battle::MarchField{765, 495}}})
            {
                Board.SetTerrain(Terrain, SiteField);
                TestTrue(FString(RegimentMissionPresets::TerrainKey(Terrain)) + TEXT(" applies its stock distance haze"),
                    Fog->StartDistance >= 23000.f && Fog->StartDistance <= 44000.f &&
                    Fog->FogDensity >= .018f && Fog->FogMaxOpacity >= .38f && !Fog->bEnableVolumetricFog);
                if (Terrain == T::Narva)
                    TestTrue(TEXT("Narva's winter haze retains its cool tone"),
                        Fog->FogInscatteringLuminance.B > Fog->FogInscatteringLuminance.R);
            }
            for (const auto& [Terrain, SiteField] : {std::pair{T::Austerlitz, Field}, std::pair{T::Marengo, Field},
                std::pair{T::Borodino, battle::MarchField{820, 535}}, std::pair{T::Wachau, battle::MarchField{820, 535}},
                std::pair{T::Waterloo, battle::MarchField{790, 535}}})
            {
                Board.SetTerrain(Terrain, SiteField);
                TestTrue(FString(RegimentMissionPresets::TerrainKey(Terrain)) + TEXT(" applies its stock distance haze"),
                    Fog->StartDistance >= 23000.f && Fog->StartDistance <= 44000.f &&
                    Fog->FogDensity >= .018f && Fog->FogMaxOpacity >= .38f && !Fog->bEnableVolumetricFog);
            }
            Board.SetTerrain(T::Jena, Field);
            TestTrue(TEXT("The delisted battlefield retains its original haze"),
                FMath::IsNearlyEqual(Fog->StartDistance, 65175.f, .1f) &&
                FMath::IsNearlyEqual(Fog->FogDensity, .006f) && FMath::IsNearlyEqual(Fog->FogMaxOpacity, .24f));
        }
    }
    World->DestroyWorld(false);
    GEngine->DestroyWorldContext(World);
    return !HasAnyErrors();
}

#endif
