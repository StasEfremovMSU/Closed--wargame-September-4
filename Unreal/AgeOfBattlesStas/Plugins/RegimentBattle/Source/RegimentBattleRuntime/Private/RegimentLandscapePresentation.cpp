#include "RegimentLandscapePresentation.h"

#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace
{
constexpr double Cm = 100.0;

void AddCartTrack(TArray<FRegimentScenicTrack>& Tracks, battle::MarchField Field,
    TConstArrayView<FVector2D> Knots, double HalfWidthCm)
{
    auto& Track = Tracks.Add_GetRef({{}, HalfWidthCm});
    const FVector2D HalfExtent(Cm * Field.HalfWidth(), Cm * Field.HalfHeight());
    const auto At = [&](int32 Index)
    {
        const auto Knot = Knots[FMath::Clamp(Index, 0, Knots.Num() - 1)];
        return FVector2D(Knot.X * HalfExtent.X, Knot.Y * HalfExtent.Y);
    };
    for (int32 Index = 0; Index + 1 < Knots.Num(); ++Index)
    {
        const FVector2D A = At(Index), B = At(Index + 1);
        const FVector2D StartTangent = (B - At(Index - 1)) * .5;
        const FVector2D EndTangent = (At(Index + 2) - A) * .5;
        const int32 Steps = FMath::Clamp(FMath::CeilToInt(FVector2D::Distance(A, B) / 490.0), 3, 68);
        for (int32 Step = 0; Step < Steps; ++Step)
            Track.Stations.Add(FMath::CubicInterp(A, StartTangent, B, EndTangent, double(Step) / Steps));
    }
    Track.Stations.Add(At(Knots.Num() - 1));
}

double SurfaceZ(const battle::TerrainHill* Hill, FVector2D Point)
{
    return Hill ? Cm * battle::HillHeight(*Hill, {float(Point.X / Cm), float(Point.Y / Cm), 0.f}) : 0.;
}
}

std::vector<battle::Obstacle> RegimentVisualTerrainAreas(battle::MarchTerrain Terrain, battle::MarchField Field)
{
    auto Areas = battle::MarchTerrainAreas(Terrain, Field);
    using F = battle::TerrainFeature;
    const auto Plot = [&](float MinX, float MinY, float MaxX, float MaxY, F Feature)
    {
        Areas.push_back({MinX * Field.HalfWidth(), MinY * Field.HalfHeight(),
            MaxX * Field.HalfWidth(), MaxY * Field.HalfHeight(), false, Feature});
    };
    if (Terrain == battle::MarchTerrain::Alesia)
    {
        // The game treats the ditch as difficult ground. Render its cut through the soil.
        for (auto& Area : Areas)
            if (Area.feature == F::Marsh)
                Area.feature = F::RedoubtRamp;
        Plot(.48f, -.97f, .74f, -.79f, F::Forest);
        Plot(.62f, .84f, .96f, .99f, F::Forest);
        Plot(.80f, -.39f, .99f, -.18f, F::Forest);
        Plot(-.91f, .70f, -.62f, .89f, F::Forest);
        return Areas;
    }
    if (Terrain == battle::MarchTerrain::Wachau)
    {
        Plot(-.96f, -.69f, -.79f, -.41f, F::Forest);
        Plot(.72f, -.94f, .94f, -.77f, F::Forest);
        Plot(.62f, .79f, .90f, .97f, F::Forest);
        return Areas;
    }
    if (Terrain != battle::MarchTerrain::Borodino)
        return Areas;
    Plot(-.94f, -.27f, -.67f, -.045f, F::PloughedField);
    Plot(-.57f, .38f, -.30f, .64f, F::PloughedField);
    Plot(.30f, -.21f, .47f, .09f, F::PloughedField);
    Plot(.59f, .35f, .86f, .56f, F::PloughedField);
    Plot(-.135f, -.230f, -.065f, -.165f, F::PloughedField);
    Plot(-.05f, .190f, .22f, .258f, F::PloughedField);
    Plot(.155f, -.121f, .289f, -.037f, F::PloughedField);
    Plot(-.86f, -.43f, -.72f, -.36f, F::Forest);
    Plot(-.91f, .59f, -.78f, .70f, F::Forest);
    Plot(.64f, -.52f, .88f, -.37f, F::Forest);
    Plot(.126f, -.146f, .140f, -.114f, F::Forest);
    Plot(.116f, .136f, .147f, .185f, F::Forest);
    return Areas;
}

void ApplyRegimentBorodinoGroundPattern(UE::Geometry::FDynamicMesh3& Mesh,
    std::span<const battle::Obstacle> Areas)
{
    using M = ERegimentGroundMaterial;
    using F = battle::TerrainFeature;
    constexpr int32 Shade = RegimentBorodinoFirstGroundTone;
    constexpr int32 Dry = Shade + 1;
    constexpr int32 Stubble = Shade + 2;
    constexpr int32 Crop = Shade + 3;
    auto* Materials = Mesh.Attributes()->GetMaterialID();
    for (const int32 Id : Mesh.TriangleIndicesItr())
    {
        const int32 Material = Materials->GetValue(Id);
        if (Material != int32(M::Meadow) && Material != int32(M::Field))
            continue;
        const auto Triangle = Mesh.GetTriangle(Id);
        const FVector Center = (Mesh.GetVertex(Triangle.A) + Mesh.GetVertex(Triangle.B) +
            Mesh.GetVertex(Triangle.C)) / 3.0;
        if (Material == int32(M::Meadow))
        {
            const FVector2D P(Center.X / 5300., Center.Y / 3200.);
            const double Light = FMath::PerlinNoise2D(P + FVector2D(.71, .29)) +
                .32 * FMath::PerlinNoise2D(P * 2.0 + FVector2D(.5, 4.));
            if (Light < -.13)
                Materials->SetValue(Id, Shade);
            else if (Light > .18)
                Materials->SetValue(Id, Dry);
            continue;
        }
        for (const auto& Area : Areas)
        {
            if (Area.feature != F::PloughedField || Center.X < Area.min_x * Cm || Center.X > Area.max_x * Cm ||
                Center.Y < Area.min_y * Cm || Center.Y > Area.max_y * Cm)
                continue;
            const bool bWide = Area.max_x - Area.min_x > Area.max_y - Area.min_y;
            const double Across = bWide ? Center.Y - Area.min_y * Cm : Center.X - Area.min_x * Cm;
            const int32 Row = FMath::FloorToInt(Across / 480.);
            Materials->SetValue(Id, Row % 3 == 0 ? Stubble : Crop);
            break;
        }
    }
}

TArray<FRegimentScenicTrack> BuildRegimentBorodinoTracks(battle::MarchField Field)
{
    const FVector2D FieldTrack[] = {{-.98, -.38}, {-.76, -.35}, {-.64, -.40},
        {-.43, -.48}, {-.12, -.48}, {.16, -.29}, {.43, -.34}};
    const FVector2D HedgerowTrack[] = {{-.97, .76}, {-.77, .72}, {-.62, .64},
        {-.49, .61}, {-.34, .54}, {-.23, .43}};
    TArray<FRegimentScenicTrack> Tracks;
    AddCartTrack(Tracks, Field, FieldTrack, 123.);
    AddCartTrack(Tracks, Field, HedgerowTrack, 97.);
    return Tracks;
}

bool RegimentNearScenicTrack(FVector2D PointCm, TConstArrayView<FRegimentScenicTrack> Tracks, double MarginCm)
{
    for (const auto& Track : Tracks)
    {
        const double Clearance = Track.HalfWidthCm + MarginCm;
        const double Limit = FMath::Square(Clearance);
        for (int32 Index = 0; Index + 1 < Track.Stations.Num(); ++Index)
        {
            const FVector2D Start = Track.Stations[Index];
            const FVector2D End = Track.Stations[Index + 1];
            const FVector2D Step = End - Start;
            const FVector2D Offset = PointCm - Start;
            if (FMath::Abs(Offset.X) > FMath::Abs(Step.X) + Clearance ||
                FMath::Abs(Offset.Y) > FMath::Abs(Step.Y) + Clearance)
                continue;
            const double Along = FMath::Clamp(FVector2D::DotProduct(Offset, Step) /
                FMath::Max(Step.SizeSquared(), 1.), 0., 1.);
            if ((Offset - Step * Along).SizeSquared() < Limit)
                return true;
        }
    }
    return false;
}

UE::Geometry::FDynamicMesh3 BuildRegimentScenicTrackMesh(const battle::TerrainHill* Hill,
    TConstArrayView<FRegimentScenicTrack> Tracks)
{
    using namespace UE::Geometry;
    FDynamicMesh3 Mesh;
    Mesh.EnableAttributes();
    Mesh.Attributes()->EnableMaterialID();
    auto* UVs = Mesh.Attributes()->PrimaryUV();
    auto* Normals = Mesh.Attributes()->PrimaryNormals();
    auto* Materials = Mesh.Attributes()->GetMaterialID();
    constexpr double Across[] = {-1., 0., 1.};
    constexpr int32 BandCount = UE_ARRAY_COUNT(Across);
    for (const auto& Track : Tracks)
    {
        const int32 First = Mesh.VertexCount();
        double Distance = 0.0;
        for (int32 Index = 0; Index < Track.Stations.Num(); ++Index)
        {
            const auto Center = Track.Stations[Index];
            const auto Before = Track.Stations[FMath::Max(Index - 1, 0)];
            const auto After = Track.Stations[FMath::Min(Index + 1, Track.Stations.Num() - 1)];
            const auto Tangent = (After - Before).GetSafeNormal();
            const FVector2D Side(-Tangent.Y, Tangent.X);
            const double Width = Track.HalfWidthCm * (.95 + .037 * FMath::Sin(double(Index) * .43));
            Distance += (Center - Before).Size();
            for (const double Band : Across)
            {
                const FVector2D Point = Center + Side * (Band * Width);
                const double Z = SurfaceZ(Hill, Point);
                Mesh.AppendVertex(FVector(Point.X, Point.Y, Z + RegimentScenicRoadLiftCm));
                UVs->AppendElement(FVector2f(float(.5 * (Band + 1.0)), float(Distance / 1000.0)));
                const double SlopeX = (SurfaceZ(Hill, Point + FVector2D(20, 0)) -
                    SurfaceZ(Hill, Point - FVector2D(20, 0))) / 40.0;
                const double SlopeY = (SurfaceZ(Hill, Point + FVector2D(0, 20)) -
                    SurfaceZ(Hill, Point - FVector2D(0, 20))) / 40.0;
                Normals->AppendElement(FVector3f(FVector(-SlopeX, -SlopeY, 1.0).GetSafeNormal()));
            }
        }
        const auto AddTriangle = [&](int32 A, int32 B, int32 C, int32 Material)
        {
            const int32 Face = Mesh.AppendTriangle(A, B, C);
            Materials->SetValue(Face, Material);
            Normals->SetTriangle(Face, FIndex3i(A, B, C));
            UVs->SetTriangle(Face, FIndex3i(A, B, C));
        };
        for (int32 Index = 0; Index + 1 < Track.Stations.Num(); ++Index)
            for (int32 Band = 0; Band + 1 < BandCount; ++Band)
            {
                const int32 A = First + Index * BandCount + Band;
                const int32 B = A + BandCount;
                AddTriangle(A, B + 1, B, 0);
                AddTriangle(A, A + 1, B + 1, 0);
            }
    }
    return Mesh;
}

UStaticMesh* MakeRegimentFacetedCanopy(UObject& Owner, UMaterialInterface& Material)
{
    FMeshDescription Description;
    FStaticMeshAttributes Attributes(Description);
    Attributes.Register();
    auto Positions = Attributes.GetVertexPositions();
    auto Normals = Attributes.GetVertexInstanceNormals();
    auto Tangents = Attributes.GetVertexInstanceTangents();
    auto Signs = Attributes.GetVertexInstanceBinormalSigns();
    Attributes.GetVertexInstanceUVs().SetNumChannels(1);
    const FPolygonGroupID Group = Description.CreatePolygonGroup();
    const FName Slot(TEXT("Crown"));
    Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Slot;

    constexpr int32 Sides = 6;
    const auto Point = [&](FVector3f Position)
    {
        const auto Index = Description.CreateVertex();
        Positions[Index] = Position;
        return Index;
    };
    const auto Bottom = Point({-5, -3, -49});
    const auto Top = Point({-5, 6, 50});
    FVertexID Low[Sides], High[Sides];
    constexpr float Radii[] = {48, 44, 46, 50, 44, 47};
    for (int32 Index = 0; Index < Sides; ++Index)
    {
        const float Angle = float(Index) * (2.0f * UE_PI / Sides);
        Low[Index] = Point({Radii[Index] * FMath::Cos(Angle), Radii[Index] * FMath::Sin(Angle),
            -21.f + 4.f * (Index % 3)});
        High[Index] = Point({Radii[Index] * .77f * FMath::Cos(Angle + .36f),
            Radii[Index] * .77f * FMath::Sin(Angle + .36f), 25.f - 5.f * (Index % 3)});
    }
    const auto Face = [&](FVertexID A, FVertexID B, FVertexID C)
    {
        const FVector3f Edge = Positions[B] - Positions[A];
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
    for (int32 Index = 0; Index < Sides; ++Index)
    {
        const int32 Next = (Index + 1) % Sides;
        Face(Bottom, Low[Index], Low[Next]);
        Face(Low[Index], High[Next], Low[Next]);
        Face(Low[Index], High[Index], High[Next]);
        Face(High[Index], Top, High[Next]);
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
