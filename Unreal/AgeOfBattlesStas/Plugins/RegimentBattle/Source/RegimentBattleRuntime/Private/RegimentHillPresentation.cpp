#include "RegimentHillPresentation.h"
#include "RegimentPalaepaphosEarthworks.h"

#include "DynamicMesh/DynamicMeshAttributeSet.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Scenario.h"
THIRD_PARTY_INCLUDES_END

namespace
{
using TFeature = battle::TerrainFeature;
using G = ERegimentGroundMaterial;

struct FEarthworkKnot
{
    double Along;
    double RaisedCm;
};

constexpr FEarthworkKnot RampProfile[] = {
    {0.0, 0.0}, {.17, -38.0}, {.35, -38.0}, {.49, -10.0}, {.76, 52.0}, {1.0, 0.0}
};
constexpr FEarthworkKnot BankProfile[] = {
    {0.0, 0.0}, {.28, 155.0}, {.42, 172.0}, {.58, 172.0}, {.73, 150.0}, {1.0, 0.0}
};
constexpr FEarthworkKnot FrontBankProfile[] = {
    {0.0, 0.0}, {.19, 102.0}, {.38, 189.0}, {.55, 184.0}, {.72, 117.0}, {1.0, 0.0}
};

TConstArrayView<FEarthworkKnot> EarthworkProfile(TFeature Feature)
{
    if (Feature == TFeature::RedoubtRamp)
        return RampProfile;
    if (Feature == TFeature::RedoubtFrontBank)
        return FrontBankProfile;
    return BankProfile;
}

bool EarthworkProfileAlongX(const battle::Obstacle& Area)
{
    // The shoulders of a redoubt run along X. A free-standing rampart can run along either axis.
    return Area.feature != TFeature::RedoubtBank ||
        Area.max_x - Area.min_x < Area.max_y - Area.min_y;
}

double ProfileHeight(TConstArrayView<FEarthworkKnot> Profile, double Along)
{
    for (int32 Index = 1; Index < Profile.Num(); ++Index)
        if (Along <= Profile[Index].Along)
        {
            const auto& A = Profile[Index - 1];
            const auto& B = Profile[Index];
            return FMath::Lerp(A.RaisedCm, B.RaisedCm, (Along - A.Along) / (B.Along - A.Along));
        }
    return 0.0;
}

bool IsEarthwork(const battle::Obstacle& Area)
{
    return Area.feature == TFeature::RedoubtRamp || Area.feature == TFeature::RedoubtBank ||
        Area.feature == TFeature::RedoubtFrontBank;
}

double HillHeightCm(const battle::TerrainHill* Hill, double Xcm, double Ycm)
{
    return Hill ? 100.0 * battle::HillHeight(*Hill, {float(Xcm / 100.0), float(Ycm / 100.0), 0.f}) : 0.0;
}

double EarthworkCapFraction(const battle::Obstacle& Area)
{
    const double Width = Area.max_x - Area.min_x, Depth = Area.max_y - Area.min_y;
    return FMath::Clamp(.53 * (EarthworkProfileAlongX(Area) ? Width / Depth : Depth / Width), .035, .24);
}

double EarthworkHeightCm(const battle::Obstacle& Area, double Xcm, double Ycm)
{
    const double MinX = 100.0 * Area.min_x, MaxX = 100.0 * Area.max_x;
    const double MinY = 100.0 * Area.min_y, MaxY = 100.0 * Area.max_y;
    if (Xcm <= MinX || Xcm >= MaxX || Ycm <= MinY || Ycm >= MaxY)
        return 0.0;
    const double X = (Xcm - MinX) / (MaxX - MinX), Y = (Ycm - MinY) / (MaxY - MinY);
    const bool bAlongX = EarthworkProfileAlongX(Area);
    const double Along = bAlongX ? X : Y;
    const double End = bAlongX ? Y : X;
    const double Cap = EarthworkCapFraction(Area);
    const double FromTip = FMath::Clamp(FMath::Min(End, 1.0 - End) / Cap, 0.0, 1.0);
    const double CapWidth = FMath::Sqrt(FromTip * (2.0 - FromTip));
    const double Taper = FMath::SmoothStep(0.0, 1.0, FromTip);
    const double Across = FMath::Clamp(.5 + (Along - .5) / FMath::Max(.001, CapWidth), 0.0, 1.0);
    const double Height = Area.feature == TFeature::RedoubtBank && bAlongX ? 1.30 : 1.0;
    return ProfileHeight(EarthworkProfile(Area.feature), Across) * Taper * Height;
}
TArray<double> TerrainAxis(double HalfExtent, double HillRadius, double SampleSpacingCm,
    std::span<const battle::Obstacle> Areas, bool bUseX, bool bRoundBanks, bool bJoinEarthworks, bool bMarcelloEarthworks)
{
    const double SampleExtent = FMath::Min(HalfExtent, HillRadius);
    const int32 HalfCells = FMath::Max(1, FMath::CeilToInt(SampleExtent / SampleSpacingCm));
    TArray<double> Coordinates;
    Coordinates.Reserve(2 * HalfCells + 3);
    if (HalfExtent > SampleExtent)
        Coordinates.Add(-HalfExtent);
    for (int32 Index = -HalfCells; Index <= HalfCells; ++Index)
        Coordinates.Add(SampleExtent * (double(Index) / HalfCells));
    if (HalfExtent > SampleExtent)
        Coordinates.Add(HalfExtent);
    for (const auto& Area : Areas)
    {
        const double Low = FMath::Clamp((bUseX ? Area.min_x : Area.min_y) * 100.0, -HalfExtent, HalfExtent);
        const double High = FMath::Clamp((bUseX ? Area.max_x : Area.max_y) * 100.0, -HalfExtent, HalfExtent);
        Coordinates.Add(Low);
        Coordinates.Add(High);
        if (bRoundBanks && Area.feature == TFeature::River)
        {
            // Supply enough shore vertices for the bend while keeping the navigable areas rectangular.
            const double CornerSpan = FMath::Clamp(.16 * FMath::Min(100.0 * (Area.max_x - Area.min_x),
                100.0 * (Area.max_y - Area.min_y)), 140.0, 950.0);
            for (const double Offset : {.5 * CornerSpan, CornerSpan})
                if (High - Low > 2.0 * Offset)
                {
                    Coordinates.Add(Low + Offset);
                    Coordinates.Add(High - Offset);
                }
        }
        if (IsEarthwork(Area))
        {
            if (bMarcelloEarthworks)
            {
                const int32 Count = FMath::Clamp(FMath::CeilToInt((High - Low) / 83.0), 9, 55);
                for (int32 Index = 1; Index < Count; ++Index)
                    Coordinates.Add(FMath::Lerp(Low, High, double(Index) / Count));
            }
            else if (bUseX == EarthworkProfileAlongX(Area))
                for (const auto& Step : EarthworkProfile(Area.feature))
                    Coordinates.Add(FMath::Lerp(Low, High, Step.Along));
            else
            {
                const double Cap = EarthworkCapFraction(Area);
                for (const double T : {.25, .6, 1.})
                {
                    Coordinates.Add(FMath::Lerp(Low, High, T * Cap));
                    Coordinates.Add(FMath::Lerp(High, Low, T * Cap));
                }
                if (bJoinEarthworks)
                {
                    const int32 Count = FMath::CeilToInt((High - Low) / 275.0);
                    for (int32 Index = 1; Index < Count; ++Index)
                        Coordinates.Add(FMath::Lerp(Low, High, double(Index) / Count));
                }
            }
        }
    }
    Coordinates.Sort();
    for (int32 Index = Coordinates.Num() - 1; Index > 0; --Index)
        if (FMath::IsNearlyEqual(Coordinates[Index], Coordinates[Index - 1], .01))
            Coordinates.RemoveAt(Index, 1, EAllowShrinking::No);
    return Coordinates;
}

FVector2D BendWaterBanks(FVector2D Point, FVector2D HalfExtent,
    TConstArrayView<const battle::Obstacle*> Rivers)
{
    FVector2D Bends = FVector2D::ZeroVector;
    for (const auto* River : Rivers)
    {
        const FVector2D Low(100.0 * River->min_x, 100.0 * River->min_y);
        const FVector2D High(100.0 * River->max_x, 100.0 * River->max_y);
        const FVector2D HalfSize = (High - Low) * .5;
        const FVector2D FromCenter = Point - (High + Low) * .5;
        const FVector2D Edge(FMath::Abs(FromCenter.X) - HalfSize.X, FMath::Abs(FromCenter.Y) - HalfSize.Y);
        const double Span = FMath::Clamp(.32 * FMath::Min(HalfSize.X, HalfSize.Y), 140.0, 950.0);
        if (Edge.X > 2.0 * Span || Edge.Y > 2.0 * Span)
            continue;
        const double EndX = 1.0 - FMath::SmoothStep(0.0, 1.75 * Span, FMath::Abs(Edge.X));
        const double EndY = 1.0 - FMath::SmoothStep(0.0, 1.75 * Span, FMath::Abs(Edge.Y));
        const double Corner = -.26 * Span * EndX * EndY;
        const double BankX = .13 * Span * EndX * (1.0 - FMath::SmoothStep(0.0, Span, Edge.Y)) *
            FMath::Sin(Point.Y / 1820.0 + Point.X / 3490.0);
        const double BankY = .13 * Span * EndY * (1.0 - FMath::SmoothStep(0.0, Span, Edge.X)) *
            FMath::Sin(Point.X / 2190.0 - Point.Y / 5210.0);
        Bends.X += FMath::Sign(FromCenter.X) * (BankX + Corner);
        Bends.Y += FMath::Sign(FromCenter.Y) * (BankY + Corner);
    }
    // The surrounding landscape stitches to these exact positions at the board perimeter.
    const double Rim = FMath::Min(HalfExtent.X - FMath::Abs(Point.X), HalfExtent.Y - FMath::Abs(Point.Y));
    return Point + Bends * FMath::SmoothStep(0.0, 2300.0, Rim);
}

int32 TerrainMaterial(double Xcm, double Ycm, std::span<const battle::Obstacle> Areas, bool bMarcelloEarthworks)
{
    const double X = Xcm / 100.0, Y = Ycm / 100.0;
    for (const auto& Area : Areas)
    {
        if (X < Area.min_x || X > Area.max_x || Y < Area.min_y || Y > Area.max_y)
            continue;
        if (bMarcelloEarthworks && IsEarthwork(Area))
            return int32(RegimentPalaepaphosEarthworkAt(Area, {Xcm, Ycm}).Material);
        switch (Area.feature)
        {
        case TFeature::RedoubtRamp:
            return int32(X < FMath::Lerp(Area.min_x, Area.max_x, .49f) ? G::Ditch : G::EarthBank);
        case TFeature::RedoubtFrontBank:
        {
            const double Across = (X - Area.min_x) / (Area.max_x - Area.min_x);
            return int32(Across >= .38 && Across <= .55 ? G::BankTurf : G::EarthBank);
        }
        case TFeature::RedoubtBank:
        {
            const double Across = EarthworkProfileAlongX(Area) ?
                (X - Area.min_x) / (Area.max_x - Area.min_x) : (Y - Area.min_y) / (Area.max_y - Area.min_y);
            return int32(Across > .28 && Across < .72 ? G::BankTurf : G::EarthBank);
        }
        case battle::TerrainFeature::PloughedField: return int32(ERegimentGroundMaterial::Field);
        case battle::TerrainFeature::RedoubtInterior: return int32(ERegimentGroundMaterial::Meadow);
        case battle::TerrainFeature::Forest: return int32(ERegimentGroundMaterial::Wood);
        case battle::TerrainFeature::River: return int32(ERegimentGroundMaterial::Water);
        case battle::TerrainFeature::Ford: return int32(ERegimentGroundMaterial::Ford);
        case battle::TerrainFeature::Marsh: return int32(ERegimentGroundMaterial::Marsh);
        default: break;
        }
    }
    return int32(G::Meadow);
}
}

double RegimentEarthworkHeightCm(const battle::Obstacle& Area, double Xcm, double Ycm)
{
    return EarthworkHeightCm(Area, Xcm, Ycm);
}

UE::Geometry::FDynamicMesh3 BuildRegimentHillMesh(const battle::TerrainHill& Hill, double HalfWidthCm,
    double HalfDepthCm, std::span<const battle::Obstacle> Areas)
{
    return BuildRegimentGroundMesh(&Hill, HalfWidthCm, HalfDepthCm, Areas);
}

UE::Geometry::FDynamicMesh3 BuildRegimentGroundMesh(const battle::TerrainHill* Hill, double HalfWidthCm,
    double HalfDepthCm, std::span<const battle::Obstacle> Areas, bool bCoastalEscarpment, bool bJoinEarthworks,
    bool bMarcelloEarthworks)
{
    using namespace UE::Geometry;
    FDynamicMesh3 Mesh;
    Mesh.EnableAttributes();
    Mesh.Attributes()->EnableMaterialID();
    if ((Hill && !battle::ValidHill(*Hill)) || HalfWidthCm <= 0.0 || HalfDepthCm <= 0.0)
        return Mesh;

    const double RadiusX = Hill ? Hill->radius_x_m * 100.0 : HalfWidthCm;
    const double RadiusY = Hill ? Hill->radius_y_m * 100.0 : HalfDepthCm;
    const double MinimumSpacing = Hill && Hill->relief == battle::TerrainRelief::CentralHill ? 90.0 : 380.0;
    const double Spacing = Hill ? FMath::Max(MinimumSpacing, FMath::Max(RadiusX, RadiusY) / 65.0) : 3000.0;
    const TArray<double> X = TerrainAxis(HalfWidthCm, RadiusX, Spacing, Areas, true, !bCoastalEscarpment,
        bJoinEarthworks, bMarcelloEarthworks);
    const TArray<double> Y = TerrainAxis(HalfDepthCm, RadiusY, Spacing, Areas, false, !bCoastalEscarpment,
        bJoinEarthworks, bMarcelloEarthworks);
    auto* UVs = Mesh.Attributes()->PrimaryUV();
    auto* Normals = Mesh.Attributes()->PrimaryNormals();
    TArray<int32> VertexUvs;
    TArray<int32> VertexNormals;
    TArray<const battle::Obstacle*> Earthworks;
    TArray<const battle::Obstacle*> Rivers;
    for (const auto& Area : Areas)
    {
        if (IsEarthwork(Area))
            Earthworks.Add(&Area);
        if (Area.feature == TFeature::River && !bCoastalEscarpment)
            Rivers.Add(&Area);
    }
    struct FJoinedBankCorner
    {
        FVector2D Center;
        FVector2D Radius;
    };
    TArray<FJoinedBankCorner> Corners;
    if (bJoinEarthworks && !bMarcelloEarthworks)
    {
        for (const auto* Front : Earthworks)
        {
            if (Front->feature == TFeature::RedoubtRamp || !EarthworkProfileAlongX(*Front))
                continue;
            for (const auto* Side : Earthworks)
            {
                if (Side->feature != TFeature::RedoubtBank || EarthworkProfileAlongX(*Side) ||
                    Side->max_x < Front->min_x - .01f || Side->min_x > Front->max_x + .01f ||
                    Side->max_y < Front->min_y || Side->min_y > Front->max_y)
                    continue;
                // The center of a short return should meet the crest of the long face.
                const float CornerX = FMath::Clamp(.5f * (Front->min_x + Front->max_x), Side->min_x, Side->max_x);
                const float CornerY = FMath::Clamp(.5f * (Side->min_y + Side->max_y), Front->min_y, Front->max_y);
                Corners.Add({{100. * CornerX, 100. * CornerY}, {59. * (Front->max_x - Front->min_x),
                    76. * (Side->max_y - Side->min_y)}});
            }
        }
    }
    const auto Height = [&](double Xcm, double Ycm)
    {
        double HeightCm = HillHeightCm(Hill, Xcm, Ycm);
        double Crest = 0.0, Ditch = 0.0;
        for (const auto* Area : Earthworks)
        {
            const double Height = bMarcelloEarthworks
                ? RegimentPalaepaphosEarthworkAt(*Area, {Xcm, Ycm}).HeightCm
                : EarthworkHeightCm(*Area, Xcm, Ycm);
            if (bJoinEarthworks)
            {
                // Both banks share the same crown at a corner. Stacking the
                // profiles would create a tall block above the joined rampart.
                Crest = FMath::Max(Crest, Height);
                Ditch = FMath::Min(Ditch, Height);
            }
            else
                HeightCm += Height;
        }
        for (const auto& Corner : Corners)
        {
            const FVector2D Away = (FVector2D(Xcm, Ycm) - Corner.Center) / Corner.Radius;
            Crest = FMath::Max(Crest, 153. * (1. - FMath::SmoothStep(.04, 1., Away.SizeSquared())));
        }
        return HeightCm + Crest + Ditch;
    };
    const auto AddVertex = [&](double Xcm, double Ycm, double SurfaceOffset = 0.0)
    {
        constexpr double DeltaCm = 20.0;
        const double DzDx = (Height(Xcm + DeltaCm, Ycm) - Height(Xcm - DeltaCm, Ycm)) / (2 * DeltaCm);
        const double DzDy = (Height(Xcm, Ycm + DeltaCm) - Height(Xcm, Ycm - DeltaCm)) / (2 * DeltaCm);
        VertexUvs.Add(UVs->AppendElement(FVector2f(float(Xcm / 1000.0), float(Ycm / 1000.0))));
        VertexNormals.Add(Normals->AppendElement(FVector3f(FVector3d(-DzDx, -DzDy, 1.0).GetSafeNormal())));
        return Mesh.AppendVertex(FVector3d(Xcm, Ycm, Height(Xcm, Ycm) + SurfaceOffset));
    };
    const auto AddTriangle = [&](int32 A, int32 B, int32 C, int32 Material = 0)
    {
        const int32 Triangle = Mesh.AppendTriangle(A, C, B);
        if (Triangle >= 0)
        {
            Mesh.Attributes()->GetMaterialID()->SetValue(Triangle, Material);
            UVs->SetTriangle(Triangle, FIndex3i(VertexUvs[A], VertexUvs[C], VertexUvs[B]));
            Normals->SetTriangle(Triangle, FIndex3i(VertexNormals[A], VertexNormals[C], VertexNormals[B]));
        }
    };
    for (const double Ycm : Y)
        for (const double Xcm : X)
        {
            const FVector2D Site = BendWaterBanks({Xcm, Ycm}, {HalfWidthCm, HalfDepthCm}, Rivers);
            AddVertex(Site.X, Site.Y);
        }
    for (int32 Row = 0; Row + 1 < Y.Num(); ++Row)
        for (int32 Column = 0; Column + 1 < X.Num(); ++Column)
        {
            const int32 LowerLeft = Row * X.Num() + Column;
            const int32 UpperLeft = LowerLeft + X.Num();
            const double CenterX = .5 * (X[Column] + X[Column + 1]);
            const double CenterY = .5 * (Y[Row] + Y[Row + 1]);
            if (bMarcelloEarthworks)
            {
                // Sample the two faces independently so exposed soil follows the curved excavation.
                const double DeltaX = (X[Column + 1] - X[Column]) / 6.0;
                const double DeltaY = (Y[Row + 1] - Y[Row]) / 6.0;
                AddTriangle(LowerLeft, LowerLeft + 1, UpperLeft + 1,
                    TerrainMaterial(CenterX + DeltaX, CenterY - DeltaY, Areas, true));
                AddTriangle(LowerLeft, UpperLeft + 1, UpperLeft,
                    TerrainMaterial(CenterX - DeltaX, CenterY + DeltaY, Areas, true));
                continue;
            }
            int32 Material = TerrainMaterial(CenterX, CenterY, Areas, false);
            if (bCoastalEscarpment && Hill && CenterY > HalfDepthCm * .30 &&
                (Material == int32(G::Meadow) || Material == int32(G::Wood)))
            {
                const double H = Height(CenterX, CenterY);
                const double Grade = FMath::Abs(Height(CenterX, Y[Row + 1]) - Height(CenterX, Y[Row])) /
                    (Y[Row + 1] - Y[Row]);
                const double Fracture = FMath::PerlinNoise2D(FVector2D(CenterX / 1900.0, CenterY / 830.0));
                if (H > 295.0 && Grade + .13 * Fracture > .12)
                    Material = int32(Grade + .09 * Fracture < .22 ? G::Scree : G::Limestone);
            }
            AddTriangle(LowerLeft, LowerLeft + 1, UpperLeft + 1, Material);
            AddTriangle(LowerLeft, UpperLeft + 1, UpperLeft, Material);
        }

    // Mark the objective independently of the ground tessellation. The surface
    // underneath stays continuous and the outline follows the gameplay ellipse.
    constexpr double TrimHalfWidthCm = 21.0;
    constexpr double TrimOffsetCm = 5.0;
    constexpr int32 Segments = 128;
    if (!Hill)
        return Mesh;
    const auto Crest = battle::HillObjectiveCrest(*Hill);
    if (Crest && Crest->radius_x_m * 100.0 > TrimHalfWidthCm &&
        Crest->radius_y_m * 100.0 > TrimHalfWidthCm &&
        (FMath::Abs(Crest->center.x) + Crest->radius_x_m) * 100.0 + TrimHalfWidthCm <= HalfWidthCm &&
        (FMath::Abs(Crest->center.y) + Crest->radius_y_m) * 100.0 + TrimHalfWidthCm <= HalfDepthCm)
    {
        const int32 First = Mesh.VertexCount();
        for (int32 Index = 0; Index < Segments; ++Index)
        {
            const double Angle = 2.0 * UE_DOUBLE_PI * Index / Segments;
            const double CenterX = 100.0 * Crest->center.x, CenterY = 100.0 * Crest->center.y;
            const double Rx = 100.0 * Crest->radius_x_m, Ry = 100.0 * Crest->radius_y_m;
            const double Cos = FMath::Cos(Angle), Sin = FMath::Sin(Angle);
            AddVertex(CenterX + (Rx - TrimHalfWidthCm) * Cos,
                CenterY + (Ry - TrimHalfWidthCm) * Sin, TrimOffsetCm);
            AddVertex(CenterX + (Rx + TrimHalfWidthCm) * Cos,
                CenterY + (Ry + TrimHalfWidthCm) * Sin, TrimOffsetCm);
        }
        for (int32 Index = 0; Index < Segments; ++Index)
        {
            const int32 Here = First + 2 * Index;
            const int32 Next = First + 2 * ((Index + 1) % Segments);
            AddTriangle(Here, Here + 1, Next + 1, int32(ERegimentGroundMaterial::Crest));
            AddTriangle(Here, Next + 1, Next, int32(ERegimentGroundMaterial::Crest));
        }
    }
    return Mesh;
}

UE::Geometry::FDynamicMesh3 BuildRegimentRoadMesh(const battle::TerrainHill* Hill, double HalfWidthCm,
    double HalfDepthCm, std::span<const battle::Obstacle> Areas)
{
    using namespace UE::Geometry;
    FDynamicMesh3 Mesh;
    Mesh.EnableAttributes();
    Mesh.Attributes()->EnableMaterialID();
    auto* Normals = Mesh.Attributes()->PrimaryNormals();
    auto* UVs = Mesh.Attributes()->PrimaryUV();
    struct FRoadSegment
    {
        double Start;
        double End;
        double Center;
        double HalfWidth;
        bool bAlongX;
    };
    struct FRoadProfilePoint
    {
        double Across;
        double Lift;
    };
    constexpr FRoadProfilePoint Profile[] = {
        {-1.0, -7.0}, {-.72, 0.0}, {-.44, -3.1}, {-.22, 1.0},
        {0.0, 3.0},
        {.22, 1.0}, {.44, -3.1}, {.72, 0.0}, {1.0, -7.0}
    };
    constexpr int32 ProfilePoints = UE_ARRAY_COUNT(Profile);
    TArray<FRoadSegment> Segments;
    for (const auto& Road : Areas)
    {
        if (Road.feature != TFeature::Road)
            continue;
        const FVector2D Min(FMath::Max(-HalfWidthCm, 100.0 * Road.min_x),
            FMath::Max(-HalfDepthCm, 100.0 * Road.min_y));
        const FVector2D Max(FMath::Min(HalfWidthCm, 100.0 * Road.max_x),
            FMath::Min(HalfDepthCm, 100.0 * Road.max_y));
        const FVector2D Size = Max - Min;
        if (Size.X <= 0.0 || Size.Y <= 0.0)
            continue;
        const bool bAlongX = Size.X >= Size.Y;
        Segments.Add({bAlongX ? Min.X : Min.Y, bAlongX ? Max.X : Max.Y,
            bAlongX ? (Min.Y + Max.Y) * .5 : (Min.X + Max.X) * .5,
            (bAlongX ? Size.Y : Size.X) * .5, bAlongX});
    }
    Segments.Sort([](const FRoadSegment& A, const FRoadSegment& B) { return A.Start < B.Start; });
    const auto AddVertex = [&](double X, double Y, double Lift, float AcrossLane, double AlongLane)
    {
        const double DzDx = (HillHeightCm(Hill, X + 20.0, Y) - HillHeightCm(Hill, X - 20.0, Y)) / 40.0;
        const double DzDy = (HillHeightCm(Hill, X, Y + 20.0) - HillHeightCm(Hill, X, Y - 20.0)) / 40.0;
        UVs->AppendElement(FVector2f(AcrossLane, float(AlongLane / 1000.0)));
        Normals->AppendElement(FVector3f(FVector(-DzDx, -DzDy, 1.0).GetSafeNormal()));
        return Mesh.AppendVertex(FVector(X, Y, HillHeightCm(Hill, X, Y) + Lift));
    };
    const auto AddFace = [&](int32 A, int32 B, int32 C, bool bAlongX)
    {
        if (bAlongX)
            Swap(B, C);
        const int32 Id = Mesh.AppendTriangle(A, B, C);
        Mesh.Attributes()->GetMaterialID()->SetValue(Id, 0);
        Normals->SetTriangle(Id, {A, B, C});
        UVs->SetTriangle(Id, {A, B, C});
    };
    while (!Segments.IsEmpty())
    {
        TArray<FRoadSegment, TInlineAllocator<6>> Route{Segments[0]};
        Segments.RemoveAt(0, 1, EAllowShrinking::No);
        while (true)
        {
            const auto& Current = Route.Last();
            const int32 Next = Segments.IndexOfByPredicate([&Current](const FRoadSegment& Candidate)
            {
                return Candidate.bAlongX == Current.bAlongX &&
                    FMath::IsNearlyEqual(Candidate.Start, Current.End, 2.0) &&
                    FMath::Abs(Candidate.Center - Current.Center) <= Candidate.HalfWidth + Current.HalfWidth + 2.0;
            });
            if (Next == INDEX_NONE)
                break;
            Route.Add(Segments[Next]);
            Segments.RemoveAt(Next, 1, EAllowShrinking::No);
        }
        const bool bAlongX = Route[0].bAlongX;
        const double Start = Route[0].Start, End = Route.Last().End;
        const int32 Sections = FMath::Clamp(FMath::CeilToInt((End - Start) / 220.0), 2, 480);
        const double CrossLimit = bAlongX ? HalfDepthCm : HalfWidthCm;
        const double AlongLimit = bAlongX ? HalfWidthCm : HalfDepthCm;
        const double Lift = bAlongX ? 19.0 : 14.0;
        int32 Part = 0;
        for (int32 Section = 0; Section <= Sections; ++Section)
        {
            const double Along = FMath::Lerp(Start, End, double(Section) / Sections);
            const auto JoinBlend = [](const FRoadSegment& A, const FRoadSegment& B)
            {
                return FMath::Min(4600.0, .33 * FMath::Min(A.End - A.Start, B.End - B.Start));
            };
            while (Part + 1 < Route.Num() && Along > Route[Part].End + JoinBlend(Route[Part], Route[Part + 1]))
                ++Part;
            const auto& Here = Route[Part];
            double Center = Here.Center;
            double HalfWidth = Here.HalfWidth;
            if (Part + 1 < Route.Num())
            {
                const auto& Next = Route[Part + 1];
                const double Blend = JoinBlend(Here, Next);
                const double T = FMath::SmoothStep(Here.End - Blend, Here.End + Blend, Along);
                Center = FMath::Lerp(Center, Next.Center, T);
                HalfWidth = FMath::Lerp(HalfWidth, Next.HalfWidth, T);
            }
            // Footprints encode the navigation benefit. The visible dirt is a single narrower lane.
            const double Width = FMath::Min(HalfWidth * .80, 295.0);
            const double Drift = FMath::Min(300.0, .86 * (HalfWidth - Width));
            const double Meander = Drift * (.72 * FMath::Sin(Along / 3550.0) + .28 * FMath::Sin(Along / 1770.0));
            const double StartBlend = Start <= -AlongLimit + 1.0 ? 1.0 : FMath::SmoothStep(0.0, 1100.0, Along - Start);
            const double EndBlend = End >= AlongLimit - 1.0 ? 1.0 : FMath::SmoothStep(0.0, 1100.0, End - Along);
            const double Cap = .18 + .82 * FMath::Min(StartBlend, EndBlend);
            const double Edge = Width * (.94 + .05 * FMath::Sin(Along / 1210.0)) * Cap;
            const int32 First = Mesh.VertexCount();
            for (const auto& Band : Profile)
            {
                const double BrokenVerge = FMath::Square(Band.Across) * Width * .14 * Cap *
                    FMath::PerlinNoise1D(float(Along / 310.0 + 1.7 * Band.Across));
                const double Across = FMath::Clamp(Center + Meander + Band.Across * Edge + BrokenVerge,
                    -CrossLimit, CrossLimit);
                AddVertex(bAlongX ? Along : Across, bAlongX ? Across : Along,
                    Lift + Cap * Band.Lift, float(.5 * (Band.Across + 1.0)), Along);
            }
            if (Section > 0)
            {
                for (int32 Band = 0; Band + 1 < ProfilePoints; ++Band)
                {
                    const int32 CurrentVertex = First + Band;
                    const int32 PreviousVertex = CurrentVertex - ProfilePoints;
                    AddFace(PreviousVertex, CurrentVertex, CurrentVertex + 1, bAlongX);
                    AddFace(PreviousVertex, CurrentVertex + 1, PreviousVertex + 1, bAlongX);
                }
            }
        }
    }
    return Mesh;
}
