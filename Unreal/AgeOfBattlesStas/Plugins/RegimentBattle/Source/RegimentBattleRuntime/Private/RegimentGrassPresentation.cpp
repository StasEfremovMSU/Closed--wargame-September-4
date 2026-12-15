#include "RegimentGrassPresentation.h"

#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace
{
constexpr int32 MaxClumps = 12000;
constexpr double MinSpacingCm = 240.0;
constexpr double EdgeClearanceCm = 130.0;
constexpr int32 MaxSeedHeads = 720;
constexpr int32 MaxButterflies = 48;

bool ClearOfFieldFeatures(double X, double Y, std::span<const battle::Obstacle> Areas, bool bAllowForest = true)
{
    for (const auto& Area : Areas)
    {
        if (bAllowForest && Area.feature == battle::TerrainFeature::Forest)
            continue;
        if (X >= 100.0 * Area.min_x - EdgeClearanceCm && X <= 100.0 * Area.max_x + EdgeClearanceCm &&
            Y >= 100.0 * Area.min_y - EdgeClearanceCm && Y <= 100.0 * Area.max_y + EdgeClearanceCm)
            return false;
    }
    return true;
}

bool IsWinterMeadow(battle::MarchTerrain Terrain)
{
    using T = battle::MarchTerrain;
    return Terrain == T::Peipus || Terrain == T::Narva || Terrain == T::Fraustadt;
}

bool HasButterflies(battle::MarchTerrain Terrain)
{
    using T = battle::MarchTerrain;
    switch (Terrain)
    {
    case T::River: case T::OpenField: case T::StoneWalls: case T::Hill:
    case T::Waterloo: case T::Cannae: case T::Chaeronea: case T::Bouvines:
    case T::Marengo: case T::Alesia: case T::Thermopylae: case T::Zama:
        return true;
    default:
        return false;
    }
}

class FMeadowMeshBuilder
{
public:
    explicit FMeadowMeshBuilder(const UMaterialInterface& Material)
        : FacesPerTriangle(Material.IsTwoSided() ? 1 : 2)
    {
        FStaticMeshAttributes Attributes(Description);
        Attributes.Register();
        Attributes.GetVertexInstanceUVs().SetNumChannels(1);
        Group = Description.CreatePolygonGroup();
        Attributes.GetPolygonGroupMaterialSlotNames()[Group] = FName(TEXT("Meadow"));
    }

    void AddFace(FVector3f A, FVector3f B, FVector3f C, FVector2f UvA, FVector2f UvB, FVector2f UvC)
    {
        const FVector3f Points[] = {A, B, C};
        const FVector2f Uvs[] = {UvA, UvB, UvC};
        FStaticMeshAttributes Attributes(Description);
        auto Positions = Attributes.GetVertexPositions();
        auto Normals = Attributes.GetVertexInstanceNormals();
        auto Tangents = Attributes.GetVertexInstanceTangents();
        auto Signs = Attributes.GetVertexInstanceBinormalSigns();
        auto Texcoords = Attributes.GetVertexInstanceUVs();
        FVertexID Vertices[3];
        for (int32 Index = 0; Index < 3; ++Index)
        {
            Vertices[Index] = Description.CreateVertex();
            Positions[Vertices[Index]] = Points[Index];
        }
        const FVector3f Base = B - A;
        const FVector3f Tangent = FVector3f(Base.X, Base.Y, 0).GetSafeNormal();
        for (int32 Face = 0; Face < FacesPerTriangle; ++Face)
        {
            const int32 Order[] = {Face, 1 - Face, 2};
            FVertexInstanceID Corners[3];
            for (int32 Corner = 0; Corner < 3; ++Corner)
            {
                const int32 Index = Order[Corner];
                const FVertexInstanceID Instance = Description.CreateVertexInstance(Vertices[Index]);
                Corners[Corner] = Instance;
                Normals[Instance] = FVector3f::UpVector;
                Tangents[Instance] = Tangent;
                Signs[Instance] = 1.f;
                Texcoords.Set(Instance, 0, Uvs[Index]);
            }
            Description.CreateTriangle(Group, Corners);
        }
    }

    UStaticMesh* Build(UObject& Owner, UMaterialInterface& Material, FVector MotionBounds = FVector(7.0))
    {
        auto* Mesh = NewObject<UStaticMesh>(&Owner, NAME_None, RF_Transient);
        Mesh->bSupportRayTracing = false;
        Mesh->SetPositiveBoundsExtension(MotionBounds);
        Mesh->SetNegativeBoundsExtension(MotionBounds);
        Mesh->GetStaticMaterials().Emplace(&Material, FName(TEXT("Meadow")));
        UStaticMesh::FBuildMeshDescriptionsParams Params;
        Params.bFastBuild = true;
        Params.bCommitMeshDescription = false;
        Params.bMarkPackageDirty = false;
        return Mesh->BuildFromMeshDescriptions({&Description}, Params) ? Mesh : nullptr;
    }

private:
    FMeshDescription Description;
    FPolygonGroupID Group;
    const int32 FacesPerTriangle;
};
}

TArray<FTransform> BuildRegimentGrassTransforms(battle::MarchTerrain Terrain, battle::MarchField Field,
    const battle::TerrainHill* Hill, std::span<const battle::Obstacle> Areas,
    TConstArrayView<FRegimentScenicTrack> ScenicTracks, const UE::Geometry::FDynamicMesh3* RenderedGround)
{
    using T = battle::MarchTerrain;
    using G = ERegimentGroundMaterial;
    if (IsWinterMeadow(Terrain))
        return {};

    const double HalfWidth = 100.0 * Field.HalfWidth() - EdgeClearanceCm;
    const double HalfDepth = 100.0 * Field.HalfHeight() - EdgeClearanceCm;
    if (HalfWidth <= 0.0 || HalfDepth <= 0.0)
        return {};

    const bool bBorodino = Terrain == T::Borodino;
    const bool bPalaepaphos = Terrain == T::Palaepaphos;
    const auto Fort = bPalaepaphos ? battle::MarchFortressLayout(Field, Terrain) : battle::MarchFortress{};
    // Sparse Borodino meadow uses its own candidate grid and keeps denser cover in the patches.
    const int32 Budget = bBorodino ? 4400 : MaxClumps;
    const double MinimumSpacing = bBorodino ? 285.0 : MinSpacingCm;
    const double Spacing = FMath::Max(MinimumSpacing, FMath::Sqrt(4.0 * HalfWidth * HalfDepth / Budget));
    const int32 Columns = FMath::Clamp(FMath::FloorToInt(2.0 * HalfWidth / Spacing), 1, Budget);
    const int32 Rows = FMath::Clamp(FMath::FloorToInt(2.0 * HalfDepth / Spacing), 1, Budget / Columns);
    const double CellWidth = 2.0 * HalfWidth / Columns;
    const double CellDepth = 2.0 * HalfDepth / Rows;
    const bool bSampleGround = RenderedGround && RenderedGround->TriangleCount() > 0;
    const UE::Geometry::FDynamicMeshAABBTree3 SurfaceTree(RenderedGround, bSampleGround);
    const auto* Materials = bSampleGround && RenderedGround->HasAttributes()
        ? RenderedGround->Attributes()->GetMaterialID() : nullptr;
    const double RayHeight = bSampleGround ? RenderedGround->GetBounds().Max.Z + 50.0 : 0.0;
    FRandomStream Random(354682);
    TArray<FTransform> Instances;
    Instances.Reserve(Columns * Rows);
    for (int32 Row = 0; Row < Rows; ++Row)
    {
        for (int32 Column = 0; Column < Columns; ++Column)
        {
            const double X = -HalfWidth + (Column + Random.FRandRange(.08f, .92f)) * CellWidth;
            const double Y = -HalfDepth + (Row + Random.FRandRange(.08f, .92f)) * CellDepth;
            const FRotator Turn(0, Random.FRandRange(0.f, 360.f), 0);
            const FVector2D Site(X, Y);
            const double Patch = FMath::PerlinNoise2D(Site / 2450.0) +
                .39 * FMath::PerlinNoise2D(Site / 1080.0 + FVector2D(8.7, -3.2));
            const double Growth = FMath::SmoothStep(-.29, .26, Patch);
            const double Chance = bPalaepaphos ? FMath::Lerp(.03, .83, Growth * Growth)
                : FMath::Lerp(bBorodino ? .27 : .49, .99, Growth);
            const double Spread = FMath::Lerp(.82, 1.12, Growth) * Random.FRandRange(.86f, 1.12f);
            const double Height = (bPalaepaphos ? FMath::Lerp(.38, .82, Growth)
                : bBorodino ? FMath::Lerp(.46, 1.23, Growth) : FMath::Lerp(.74, 1.18, Growth)) *
                Random.FRandRange(.88f, 1.10f);
            const bool bCyprusCourt = bPalaepaphos && FMath::Abs(X - 100. * Fort.center.x) < 100. * Fort.half_width
                && FMath::Abs(Y - 100. * Fort.center.y) < 100. * Fort.half_height;
            if (Random.FRand() > Chance || bCyprusCourt || !ClearOfFieldFeatures(X, Y, Areas) ||
                (!ScenicTracks.IsEmpty() && RegimentNearScenicTrack(FVector2D(X, Y), ScenicTracks, EdgeClearanceCm)))
                continue;

            double Ground = Hill ? 100.0 * battle::HillHeight(*Hill, {float(X / 100), float(Y / 100), 0.f}) : 0.0;
            if (bSampleGround)
            {
                double Distance = 0.0;
                int32 Face = INDEX_NONE;
                if (!SurfaceTree.FindNearestHitTriangle(FRay3d(FVector(X, Y, RayHeight), -FVector::UpVector),
                        Distance, Face))
                    continue;
                if (Materials)
                {
                    const auto Surface = G(Materials->GetValue(Face));
                    if (Surface == G::Water || Surface == G::Ford || Surface == G::Marsh)
                        continue;
                }
                Ground = RayHeight - Distance;
            }
            Instances.Emplace(Turn, FVector(X, Y, Ground - 4.0), FVector(Spread, Spread, Height));
        }
    }
    return Instances;
}

UStaticMesh* MakeRegimentGrassMesh(UObject& Owner, UMaterialInterface& Material)
{
    struct FTuft
    {
        FVector2f Offset;
        float Phase;
        float Height;
    };
    const FTuft Tufts[] = {
        {{-51, -29}, .63f, .98f},
        {{-11, 34}, 1.87f, .78f},
        {{35, 29}, 3.19f, 1.08f},
        {{43, -30}, 4.52f, .87f},
    };
    FMeadowMeshBuilder Mesh(Material);
    FRandomStream ShapeRandom(73639);
    for (const FTuft& Tuft : Tufts)
    {
        for (int32 Index = 0; Index < 5; ++Index)
        {
            const float Angle = Tuft.Phase + Index * (2.f * UE_PI / 5.f) + ShapeRandom.FRandRange(-.21f, .21f);
            const FVector3f Out(FMath::Cos(Angle), FMath::Sin(Angle), 0);
            const FVector3f Across(-Out.Y, Out.X, 0);
            const FVector3f Root = FVector3f(Tuft.Offset.X, Tuft.Offset.Y, 0) +
                Out * ShapeRandom.FRandRange(3.f, 14.f);
            const float HalfWidth = ShapeRandom.FRandRange(2.2f, 4.f);
            const float Lean = ShapeRandom.FRandRange(13.f, 24.f);
            const float Tone = ShapeRandom.FRandRange(.04f, .49f);
            const bool bCurved = Index == 4;
            const float Height = Tuft.Height * (bCurved ? ShapeRandom.FRandRange(55.f, 64.f)
                                                      : ShapeRandom.FRandRange(27.f, 50.f));
            const FVector3f Left = Root - Across * HalfWidth;
            const FVector3f Right = Root + Across * HalfWidth;
            const FVector3f Tip = Root + Out * Lean + FVector3f(0, 0, Height);
            if (bCurved)
            {
                const FVector3f Bend = Root + Out * (Lean * .23f) + FVector3f(0, 0, Height * .67f);
                const FVector3f BendLeft = Bend - Across * (HalfWidth * .66f);
                const FVector3f BendRight = Bend + Across * (HalfWidth * .66f);
                Mesh.AddFace(Left, Right, BendRight, {Tone, 0}, {Tone, 0}, {Tone, .63f});
                Mesh.AddFace(Left, BendRight, BendLeft, {Tone, 0}, {Tone, .63f}, {Tone, .63f});
                Mesh.AddFace(BendLeft, BendRight, Tip, {Tone, .63f}, {Tone, .63f}, {Tone, 1});
            }
            else
                Mesh.AddFace(Left, Right, Tip, {Tone, 0}, {Tone, 0}, {Tone, .85f});
        }
    }
    return Mesh.Build(Owner, Material);
}

FRegimentMeadowDetails BuildRegimentMeadowDetails(battle::MarchTerrain Terrain,
    TConstArrayView<FTransform> Grass, std::span<const battle::Obstacle> Areas)
{
    FRegimentMeadowDetails Details;
    if (IsWinterMeadow(Terrain))
        return Details;

    FRandomStream Random(721631);
    const bool bButterflies = HasButterflies(Terrain);
    const double SeedChance = FMath::Min(.19, double(MaxSeedHeads - 32) / FMath::Max(Grass.Num(), 1));
    const double ButterflyChance = FMath::Min(.015, double(MaxButterflies - 8) / FMath::Max(Grass.Num(), 1));
    for (const auto& Tuft : Grass)
    {
        const FVector Location = Tuft.GetLocation();
        if (!ClearOfFieldFeatures(Location.X, Location.Y, Areas, false))
            continue;
        const double Patch = FMath::PerlinNoise2D(FVector2D(Location.X / 520, Location.Y / 690));
        if (Details.SeedHeads.Num() < MaxSeedHeads && Random.FRand() < SeedChance * FMath::Clamp(.81 + Patch, .27, 1.25))
        {
            const float Scale = Random.FRandRange(.65f, 1.22f);
            Details.SeedHeads.Emplace(Tuft.GetRotation(), Location, FVector(Scale));
        }
        if (bButterflies && Details.Butterflies.Num() < MaxButterflies && Random.FRand() < ButterflyChance)
        {
            const float Scale = Random.FRandRange(.68f, .98f);
            Details.Butterflies.Emplace(Tuft.GetRotation(),
                Location + FVector(0, 0, Random.FRandRange(68.f, 122.f)), FVector(Scale));
        }
    }
    return Details;
}

UStaticMesh* MakeRegimentMeadowMesh(UObject& Owner, UMaterialInterface& Material, bool bButterfly)
{
    FMeadowMeshBuilder Mesh(Material);
    if (bButterfly)
    {
        for (const float Side : {-1.f, 1.f})
        {
            const FVector3f Hinge(1.0f, 0, 0), Front(8.f, Side * 6.f, 1.0f);
            const FVector3f Tip(3.f, Side * 10.f, 1.8f), Tail(-9.f, Side * 5.f, .7f);
            Mesh.AddFace(Hinge, Front, Tip, {.5f, 0}, {1, 1}, {1, 1});
            Mesh.AddFace(Hinge, Tip, Tail, {.5f, 0}, {1, 1}, {1, 0});
        }
        Mesh.AddFace({5, 0, 0}, {-6, 1.0f, 0}, {-6, -1.0f, 0}, {.5f, 0}, {.5f, 0}, {.5f, 0});
    }
    else
    {
        const FVector3f Heads[] = {{-13, -10, 32}, {6, 4, 45}, {16, -9, 36}};
        for (const FVector3f Head : Heads)
        {
            Mesh.AddFace({Head.X - 5, Head.Y + 1, 0}, {Head.X - 3, Head.Y + 1, 0}, Head,
                {0, 0}, {0, 0}, {0, .8f});
            Mesh.AddFace(Head, Head + FVector3f(-4.3f, -1.4f, 5), Head + FVector3f(.7f, 0, 8),
                {1, .8f}, {1, .93f}, {1, 1});
            Mesh.AddFace(Head, Head + FVector3f(2.4f, 4.1f, 4), Head + FVector3f(.7f, 0, 8),
                {1, .8f}, {1, .9f}, {1, 1});
        }
    }
    return Mesh.Build(Owner, Material, bButterfly ? FVector(57.0, 45.0, 37.0) : FVector(7.0));
}
