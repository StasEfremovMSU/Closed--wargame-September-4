#include "RegimentMireLandscape.h"

#include "Async/ParallelFor.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "RegimentGeneratedGround.h"
#include "RegimentMergon.h"

namespace RegimentMireLandscape
{
namespace
{
constexpr double Cm = 100.;

FBox2D AreaBounds(const battle::Obstacle& Area)
{
    return {{Cm * Area.min_x, Cm * Area.min_y}, {Cm * Area.max_x, Cm * Area.max_y}};
}

double EdgeDistance(const FBox2D& Box, FVector2D P)
{
    const auto Gap = FVector2D::Max(Box.Min - P, P - Box.Max);
    return FMath::Max(Gap.X, Gap.Y);
}

double Noise(FVector2D P, double Scale, FVector2D Offset)
{
    return FMath::PerlinNoise2D(P / Scale + Offset);
}

double WetPattern(FVector2D P)
{
    const FVector2D Stretch(.81 * P.X + .59 * P.Y, -.59 * P.X + .81 * P.Y);
    return Noise(Stretch * FVector2D(.38, 1.), 760., {7.7, 2.4}) +
        .37 * Noise(P, 1950., {-2.6, 14.4});
}

class FMireMesh
{
public:
    explicit FMireMesh(UE::Geometry::FDynamicMesh3& InMesh) : Mesh(InMesh)
    {
        Mesh.EnableAttributes();
        Mesh.Attributes()->EnableMaterialID();
    }

    void Triangle(FVector A, FVector B, FVector C, int32 Material)
    {
        const auto Area = FVector::CrossProduct(B - A, C - A);
        if (Area.SizeSquared() < UE_SMALL_NUMBER)
            return;
        const FVector3f Normal(Area.GetSafeNormal());
        const int32 V[] = {Mesh.AppendVertex(A), Mesh.AppendVertex(C), Mesh.AppendVertex(B)};
        const auto Face = Mesh.AppendTriangle(V[0], V[1], V[2]);
        auto* Normals = Mesh.Attributes()->PrimaryNormals();
        const int32 N[] = {Normals->AppendElement(Normal), Normals->AppendElement(Normal), Normals->AppendElement(Normal)};
        Normals->SetTriangle(Face, {N[0], N[1], N[2]});
        auto* UVs = Mesh.Attributes()->PrimaryUV();
        UVs->SetTriangle(Face, {UVs->AppendElement(FVector2f(FVector2D(A) * .01)),
            UVs->AppendElement(FVector2f(FVector2D(C) * .01)), UVs->AppendElement(FVector2f(FVector2D(B) * .01))});
        Mesh.Attributes()->GetMaterialID()->SetValue(Face, Material);
    }

    void Leaf(FVector Root, FVector2D Reach, double Height, double Width, int32 Tone)
    {
        const FVector2D Side = FVector2D(-Reach.Y, Reach.X).GetSafeNormal() * Width;
        const FVector Turn = Root + FVector(.44 * Reach, .67 * Height);
        const FVector Tip = Root + FVector(Reach, Height);
        const FVector Outer = Turn + FVector(Side, 0.);
        const FVector Inner = Turn - FVector(Side, 0.);
        Triangle(Root, Inner, Outer, Tone);
        Triangle(Root, Outer, Inner, Tone);
        Triangle(Outer, Inner, Tip, Tone + 1);
        Triangle(Tip, Inner, Outer, Tone + 1);
    }

    void Taper(FVector A, FVector B, double Base, double Tip, int32 Material, int32 Sides)
    {
        const FVector Axis = (B - A).GetSafeNormal();
        const FVector Side = FVector::CrossProduct(Axis, FVector::RightVector).GetSafeNormal();
        const FVector Other = FVector::CrossProduct(Axis, Side);
        const auto Ring = [&](int32 I)
        {
            const double Angle = 2. * UE_DOUBLE_PI * I / Sides;
            return Side * FMath::Cos(Angle) + Other * FMath::Sin(Angle);
        };
        for (int32 I = 0; I < Sides; ++I)
        {
            const FVector U = Ring(I), V = Ring(I + 1);
            Triangle(A + Base * U, A + Base * V, B + Tip * V, Material);
            Triangle(A + Base * U, B + Tip * V, B + Tip * U, Material);
        }
    }

private:
    UE::Geometry::FDynamicMesh3& Mesh;
};

void GrowSedge(FMireMesh& Mesh, FRandomStream& Random, FVector Root, double Scale, double Clearance, bool bCattail)
{
    const int32 Tone = 2 * Random.RandRange(0, 2);
    const int32 LeafCount = Random.RandRange(4, 6);
    for (int32 I = 0; I < LeafCount; ++I)
    {
        const double Angle = Random.FRandRange(-UE_PI, UE_PI);
        const FVector2D Direction(FMath::Cos(Angle), FMath::Sin(Angle));
        const double Length = Random.FRandRange(34.f, 77.f) * Scale;
        const FVector2D Reach = Length * Direction + FVector2D(4., -12.) * Scale;
        const double Height = Random.FRandRange(43.f, 101.f) * Scale;
        const double Width = Random.FRandRange(2.2f, 5.3f) * Scale;
        const double Fit = FMath::Min(1., (Clearance - 4. * Scale) / (Reach.Size() + Width));
        Mesh.Leaf(Root + FVector(Direction * 4. * Scale, 0.), Reach * Fit, Height, Width * Fit, Tone);
    }
    if (!bCattail)
        return;

    const FVector Neck = Root + FVector(5., -9., Random.FRandRange(85.f, 162.f)) * Scale;
    const FVector Crown = Neck + FVector(6., -8., Random.FRandRange(24.f, 44.f)) * Scale;
    const FVector Axis = (Crown - Neck).GetSafeNormal();
    Mesh.Taper(Root, Crown + 4. * Scale * Axis, 1.65 * Scale, .6 * Scale, 2, 4);
    Mesh.Taper(Neck, Neck + 5. * Scale * Axis, 2. * Scale, 4.4 * Scale, 6, 6);
    Mesh.Taper(Neck + 5. * Scale * Axis, Crown - 4. * Scale * Axis, 4.4 * Scale, 4.1 * Scale, 6, 6);
    Mesh.Taper(Crown - 4. * Scale * Axis, Crown, 4.1 * Scale, 1.5 * Scale, 7, 6);
}

void GrowDeadTree(FMireMesh& Mesh, FRandomStream& Random, FVector Base, double Height)
{
    const double Lean = Random.FRandRange(-.16f, .20f);
    const FVector Knot = Base + Height * FVector(.05, Lean, .36);
    const FVector Crown = Base + Height * FVector(-.065, .60 * Lean, .69);
    const FVector Snag = Base + Height * FVector(.04, .30 * Lean, 1.);
    const double Radius = .034 * Height;
    Mesh.Taper(Base, Knot, Radius, .68 * Radius, 0, 8);
    Mesh.Taper(Knot, Crown, .68 * Radius, .41 * Radius, 1, 8);
    Mesh.Taper(Crown, Snag, .41 * Radius, .09 * Radius, 1, 7);
    const double Turn = Random.FRandRange(-UE_PI, UE_PI);
    for (int32 I = 0; I < 6; ++I)
    {
        const double Angle = Turn + 2.39996 * I;
        const FVector Side(FMath::Cos(Angle), FMath::Sin(Angle), 0.);
        const double T = .11 + .16 * I;
        const FVector Start = T < .5 ? FMath::Lerp(Knot, Crown, 2. * T) : FMath::Lerp(Crown, Snag, 2. * T - 1.);
        const double Length = Height * (1. - T) * Random.FRandRange(.26f, .52f);
        const double Branch = FMath::Lerp(.46, .10, T) * Radius;
        const FVector Joint = Start + .53 * Length * Side + FVector(0., 0., .19 * Length);
        const FVector End = Joint + .47 * Length * Side + FVector(0., 0., .49 * Length);
        const FVector Fork = Joint + .09 * Length * Side.RotateAngleAxis(36., FVector::UpVector) +
            FVector(0., 0., .47 * Length);
        Mesh.Taper(Start, Joint, Branch, .62 * Branch, 0, 6);
        Mesh.Taper(Joint, End, .62 * Branch, .08 * Branch, 1, 5);
        Mesh.Taper(Joint, Fork, .44 * Branch, .07 * Branch, 2, 5);
        const FVector Root = Base + .12 * Height * Side;
        Mesh.Taper(Base + FVector(0., 0., .115 * Height), Root, .64 * Radius, .10 * Radius, 0, 5);
    }
}
}

UTexture2D* BuildSoilAtlas(const FMergonFortress& Fort, FVector2D SurveySize, std::span<const battle::Obstacle> Areas)
{
    constexpr int32 Width = 2048, Height = 1024;
    TArray<FColor> Colors;
    Colors.SetNumUninitialized(Width * Height);
    TArray<FBox2D, TInlineAllocator<8>> Roads;
    for (const auto& Area : Areas)
        if (Area.feature == battle::TerrainFeature::Road)
            Roads.Add(AreaBounds(Area));
    const auto* Gate = Fort.Modules.FindByPredicate([](const FMergonFortModule& Module)
    {
        return Module.Kind == EMergonFortModule::GateTower;
    });
    check(Gate);
    const FVector2D GateAt = Cm * FVector2D(Gate->Center);
    const FBox2D Sill(GateAt + FMergonFortress::Scale * FVector2D(-194., -136.),
        GateAt + FMergonFortress::Scale * FVector2D(210., 136.));
    const auto Byte = [](double Value) { return uint8(FMath::Clamp(FMath::RoundToInt(Value), 0, 255)); };
    ParallelFor(Height, [&](int32 Row)
    {
        for (int32 Column = 0; Column < Width; ++Column)
        {
            const FVector2D At = FVector2D((Column + .5) / Width - .5, (Row + .5) / Height - .5) * SurveySize;
            const double Broad = Noise(At, 2400., {5.1, 7.6});
            const double Fold = Noise(At, 570., {12.1, -3.2});
            const double Wet = WetPattern(At);
            const double Grain = Noise(At, 42., {1.7, 5.2});
            const double Clods = Noise(At, 97., {28.9, 3.4}) + .4 * Grain;
            const double Rut = Noise(At * FVector2D(.43, 1.85), 245., {4.7, 8.5});
            const double Saturation = FMath::SmoothStep(-.56, .38, .53 * Broad + .61 * Wet + .28 * Fold);
            FVector Color = FMath::Lerp(FVector(37., 24., 20.), FVector(92., 59., 37.), Saturation);
            const double Peat = FMath::SmoothStep(.04, .50, .72 * Fold + .48 * Clods);
            Color = FMath::Lerp(Color, FVector(43., 27., 21.), .48 * Peat);
            const double Cracks = 1. - FMath::SmoothStep(.015, .068, FMath::Abs(FMath::Abs(Clods) - .11 + .2 * Rut));
            // The dead thatch remains legible beyond the range of individual stems.
            const double Thatch = FMath::SmoothStep(.04, .50, Wet + .27 * Fold);
            Color = FMath::Lerp(Color, FVector(123., 63., 29.), .63 * Thatch);
            Color *= 1. + .22 * Fold + .24 * Grain + .43 * Clods - .12 * Cracks;

            const double Depth = -Fort.GroundHeightCm(At);
            if (Depth > 0.)
            {
                const double BrokenBed = Noise(At * FVector2D(1., .38), 90., {21., -6.});
                const double Strata = FMath::Sin((Depth + .038 * At.X - .024 * At.Y + 47. * Fold) / 32.);
                const double Crevice = FMath::SmoothStep(.38, .90, .77 * Strata + .35 * BrokenBed);
                const double Talus = FMath::SmoothStep(270., 515., Depth + 35. * Wet);
                const double StoneTone = FMath::Clamp(.66 - .46 * Crevice + .31 * BrokenBed + .16 * Grain, 0., 1.);
                FVector Stone = FMath::Lerp(FVector(38., 25., 19.), FVector(99., 67., 47.), StoneTone);
                Stone = FMath::Lerp(Stone, FVector(69., 40., 25.) * (1. + .22 * Grain + .35 * BrokenBed), .59 * Talus);
                Color = FMath::Lerp(Color, Stone, FMath::SmoothStep(12., 121., Depth + 25. * BrokenBed));
            }

            if (Depth < 42.)
            {
                double Road = 0.;
                for (const auto& Bounds : Roads)
                    Road = FMath::Max(Road, 1. - FMath::SmoothStep(-29., 80., EdgeDistance(Bounds, At) + 32. * Fold));
                const FVector Gravel = FVector(103., 72., 51.) * (1. + .18 * Rut + .26 * Clods + .19 * Grain);
                Color = FMath::Lerp(Color, Gravel, Road * .92);
                const double Paving = 1. - FMath::SmoothStep(-10., 4., EdgeDistance(Sill, At));
                if (Paving > 0.)
                {
                    const double RowOfStone = (At.Y - Sill.Min.Y) / 55.;
                    const double Stagger = FMath::FloorToInt(RowOfStone) % 2 == 0 ? 0. : .5;
                    const double ColumnOfStone = (At.X - Sill.Min.X) / 73. + Stagger;
                    const double Joint = FMath::Min(FMath::Abs(RowOfStone - FMath::RoundToDouble(RowOfStone)),
                        FMath::Abs(ColumnOfStone - FMath::RoundToDouble(ColumnOfStone)));
                    const FVector Pavers = FVector(140., 138., 127.) *
                        (.78 + .22 * FMath::SmoothStep(.025, .09, Joint) + .12 * Grain);
                    Color = FMath::Lerp(Color, Pavers, Paving);
                }
            }
            Colors[Row * Width + Column] = FColor(Byte(Color.X), Byte(Color.Y), Byte(Color.Z));
        }
    });
    return MakeRegimentGroundAtlas(Width, Height, Colors);
}

UTexture2D* BuildMudDetail()
{
    constexpr int32 Size = 256;
    const auto TileNoise = [](FVector2D UV, double Frequency)
    {
        const auto Sample = [&](double X, double Y)
        {
            return FMath::PerlinNoise2D(Frequency * (UV - FVector2D(X, Y)) + FVector2D(19.2, 5.7));
        };
        const double X = FMath::SmoothStep(0., 1., UV.X);
        const double Y = FMath::SmoothStep(0., 1., UV.Y);
        return FMath::Lerp(FMath::Lerp(Sample(0., 0.), Sample(1., 0.), X),
            FMath::Lerp(Sample(0., 1.), Sample(1., 1.), X), Y);
    };
    TArray<FColor> Colors;
    Colors.SetNumUninitialized(Size * Size);
    ParallelFor(Size, [&](int32 Row)
    {
        for (int32 Column = 0; Column < Size; ++Column)
        {
            const FVector2D UV((Column + .5) / Size, (Row + .5) / Size);
            const double Lumps = TileNoise(UV, 11.) + .42 * TileNoise(UV, 24.);
            const double Sand = TileNoise(UV, 71.);
            const double Cracks = 1. - FMath::SmoothStep(.026, .094, FMath::Abs(Lumps + .12 * Sand));
            const double LitRidges = FMath::SmoothStep(.07, .39, Lumps);
            const uint8 Gray = uint8(FMath::Clamp(FMath::RoundToInt(137. + 59. * Lumps + 33. * LitRidges
                - 23. * Cracks + 18. * Sand), 0, 255));
            Colors[Row * Size + Column] = FColor(Gray, Gray, Gray);
        }
    });
    return MakeRegimentGroundAtlas(Size, Size, Colors);
}

double ExteriorHeight(FVector2D P, double Distance, double RimHeight)
{
    const double Sills = 108. * WetPattern(P) + 30. * Noise(P, 890., {-4.1, 2.7});
    const double Broad = Noise(P, 32800., {3.7, 5.8}) + .27 * Noise(P, 11800., {19.1, -4.5});
    const double Angle = FMath::Atan2(P.Y, P.X);
    const double NearFold = 31200. + 6500. * FMath::Sin(3. * Angle) + 3600. * FMath::Cos(6. * Angle);
    const double FarFold = 83400. + 10700. * FMath::Cos(2. * Angle + .71);
    const double NearRidge = (1480. + 730. * FMath::Cos(5. * Angle + .82)) *
        FMath::Exp(-FMath::Square((Distance - NearFold) / 14100.));
    const double FarRidge = (2190. + 1070. * Broad + 620. * FMath::Sin(6. * Angle)) *
        FMath::Exp(-FMath::Square((Distance - FarFold) / 28100.));
    return RimHeight * (1. - FMath::SmoothStep(0., 850., Distance)) +
        FMath::SmoothStep(0., 1750., Distance) * Sills * (1. - FMath::SmoothStep(13000., 30000., Distance)) +
        FMath::SmoothStep(9400., 28000., Distance) * (NearRidge + FarRidge);
}

FDetails BuildDetails(const FMergonFortress& Fort, FVector2D HalfExtent, std::span<const battle::Obstacle> Areas,
    const UE::Geometry::FDynamicMesh3& Ground, const UE::Geometry::FDynamicMesh3* Exterior)
{
    using namespace UE::Geometry;
    FDetails Details;
    FMireMesh Sedge(Details.Sedge), DistantSedge(Details.DistantSedge), Deadwood(Details.Deadwood), Pools(Details.Pools);
    const FDynamicMeshAABBTree3 PlayableTree(&Ground, true);
    const FDynamicMeshAABBTree3 ExteriorTree(Exterior, Exterior != nullptr);
    // Model the two stepped envelopes separately. The bridge projects well beyond the western wall.
    constexpr double FortressScale = FMergonFortress::Scale;
    const double LowerCourt = Cm * Fort.LowerGate.Y - 770. * FortressScale;
    const FVector2D East = Cm * FVector2D(Fort.Bounds.Max) + FVector2D(115. * FortressScale);
    TArray<FBox2D, TInlineAllocator<8>> Clearances;
    Clearances.Emplace(FVector2D(Cm * Fort.WestGatehouse.X - 215. * FortressScale,
        Cm * Fort.Bounds.Min.Y - 110. * FortressScale),
        FVector2D(East.X, LowerCourt));
    Clearances.Emplace(FVector2D(Cm * Fort.LowerGate.X - 550. * FortressScale, LowerCourt), East);
    for (const auto& Area : Areas)
        if (Area.feature == battle::TerrainFeature::Bridge || Area.feature == battle::TerrainFeature::Road)
            Clearances.Add(AreaBounds(Area));
    const auto Beyond = [&](FVector2D P)
    {
        return FMath::Max(FMath::Abs(P.X) - HalfExtent.X, FMath::Abs(P.Y) - HalfExtent.Y);
    };
    const auto ClearanceAt = [&](FVector2D P)
    {
        double Clearance = TNumericLimits<double>::Max();
        for (const FBox2D& Block : Clearances)
            Clearance = FMath::Min(Clearance, EdgeDistance(Block, P));
        return Clearance;
    };
    const auto Clear = [&](FVector2D P, double Margin) { return ClearanceAt(P) > Margin; };
    const auto GroundAt = [&](FVector2D P) -> TOptional<double>
    {
        const bool bOutside = Beyond(P) > 0.;
        if ((bOutside && !Exterior) || Fort.RiverHeightCm(P) < -420.)
            return {};
        const auto& Tree = bOutside ? ExteriorTree : PlayableTree;
        constexpr double RayHeight = 6000.;
        double Distance = 0.;
        int32 Face = INDEX_NONE;
        if (!Tree.FindNearestHitTriangle(FRay3d({P.X, P.Y, RayHeight}, -FVector::UpVector), Distance, Face))
            return {};
        return RayHeight - Distance;
    };

    FRandomStream Random(1862705);
    const auto Patch = [&](FVector2D Site, FVector2D Spread, int32 Density, double Scale, bool bCattails)
    {
        if (!Clear(Site, 55.))
            return;
        for (int32 I = 0; I < Density; ++I)
        {
            const double A = Random.FRandRange(-UE_PI, UE_PI);
            const FVector2D Radial(FMath::Cos(A), FMath::Sin(A));
            const FVector2D P = Site + Spread * Radial * FMath::Sqrt(Random.FRand());
            const double Clearance = ClearanceAt(P);
            if (Clearance <= 72.)
                continue;
            const auto GroundZ = GroundAt(P);
            if (!GroundZ || *GroundZ < -125.)
                continue;
            const double Stem = Scale * Random.FRandRange(.69f, 1.23f);
            auto& Layer = Beyond(P) > 1350. ? DistantSedge : Sedge;
            GrowSedge(Layer, Random, FVector(P, *GroundZ - 1.5), Stem, Clearance - 28.,
                bCattails && Random.FRand() < .28f);
        }
    };
    const auto Pool = [&](FVector2D P, FVector2D Radii, double Rotation)
    {
        constexpr double OuterReach = 1. + .16 + .10 + .065;
        if (!Clear(P, OuterReach * Radii.GetMax() + 55.))
            return false;
        const auto Center = GroundAt(P);
        if (!Center || *Center < -82.)
            return false;
        constexpr int32 Steps = 24;
        FVector Rim[Steps], Inner[Steps];
        const double Phase = Random.FRandRange(-UE_PI, UE_PI);
        for (int32 I = 0; I < Steps; ++I)
        {
            const double A = 2. * UE_DOUBLE_PI * I / Steps;
            const double Irregular = 1. + .16 * FMath::Sin(3. * A + Phase) + .10 * FMath::Cos(5. * A - Phase) +
                .065 * FMath::Sin(8. * A + 2. * Phase);
            const auto Offset = (Irregular * Radii * FVector2D(FMath::Cos(A), FMath::Sin(A))).GetRotated(Rotation);
            const auto Edge = GroundAt(P + Offset);
            const auto Bank = GroundAt(P + .84 * Offset);
            if (!Edge || !Bank || FMath::Abs(*Center - *Edge) > 36. || FMath::Abs(*Center - *Bank) > 36.)
                return false;
            Rim[I] = FVector(P + Offset, *Edge + 1.7);
            Inner[I] = FVector(P + .84 * Offset, *Bank + 2.6);
        }
        for (int32 I = 0; I < Steps; ++I)
        {
            const int32 Next = (I + 1) % Steps;
            Pools.Triangle(FVector(P, *Center + 2.8), Inner[I], Inner[Next], 0);
            Pools.Triangle(Inner[I], Rim[I], Rim[Next], 1);
            Pools.Triangle(Inner[I], Rim[Next], Inner[Next], 1);
        }
        return true;
    };

    for (int32 I = 5; I < Fort.River.Num() - 3; I += 7)
    {
        const auto& Reach = Fort.River[I];
        const FVector2D Flow = Fort.RiverDirection(I);
        const FVector2D Normal(-Flow.Y, Flow.X);
        for (const double Side : {-1., 1.})
        {
            const double Width = Side > 0. ? Reach.RightBank : Reach.LeftBank;
            Patch(Cm * (Reach.Center + Side * (Width + .55) * Normal), {222., 126.}, 27, 1.12, true);
        }
    }

    for (const FVector2D Site : {FVector2D(-2950., 4460.), FVector2D(-1820., 4490.), FVector2D(-510., 3870.),
        FVector2D(1470., 4070.), FVector2D(2850., 4190.), FVector2D(5090., 4410.), FVector2D(6680., 3120.),
        FVector2D(7000., -1080.), FVector2D(5730., -1950.), FVector2D(2420., -2200.), FVector2D(-1250., -1610.)})
    {
        Pool(Site, {290., 167.}, Random.FRandRange(-35.f, 35.f));
        Patch(Site + FVector2D(-140., 235.), {235., 127.}, 47, 1.38, true);
        Patch(Site + FVector2D(260., -115.), {161., 108.}, 24, 1.19, true);
    }

    // Continuous belts of reeds lead the eye along each side of the two cleared approaches.
    for (const FVector2D P : {FVector2D(-1720., 3570.), FVector2D(-970., 3710.), FVector2D(-370., 3360.),
        FVector2D(290., 3850.), FVector2D(710., 3440.), FVector2D(1180., 3540.), FVector2D(1740., 3520.),
        FVector2D(2210., 3390.), FVector2D(2580., 3540.), FVector2D(1040., 2640.), FVector2D(1830., 2730.),
        FVector2D(2860., 2750.), FVector2D(-1280., 510.), FVector2D(-740., -460.), FVector2D(-490., 490.),
        FVector2D(210., 430.), FVector2D(605., -490.)})
        Patch(P, {232., 123.}, 45, 1.25, true);

    for (double Y = -HalfExtent.Y + 390.; Y < HalfExtent.Y; Y += 485.)
        for (double X = -HalfExtent.X + 215.; X < HalfExtent.X; X += 505.)
        {
            const FVector2D P(X + Random.FRandRange(-188.f, 188.f), Y + Random.FRandRange(-215.f, 215.f));
            const double Wet = WetPattern(P);
            const bool bPool = (Wet > .20 && Random.FRand() < .28f) &&
                Pool(P, {Random.FRandRange(155.f, 380.f), Random.FRandRange(73.f, 151.f)},
                    Random.FRandRange(-53.f, 55.f));
            if (Wet > -.29 && Random.FRand() < .66f)
                Patch(P + FVector2D(bPool ? 210. : 0., 125.), {227., 146.}, Random.RandRange(13, 30), 1.13, bPool);
        }

    for (const FVector2D P : {FVector2D(550., -1900.), FVector2D(2690., -2230.), FVector2D(-2900., -3710.),
        FVector2D(6660., 3260.), FVector2D(6820., -1800.), FVector2D(4580., -5100.), FVector2D(-7130., 3880.)})
        if (const auto Height = GroundAt(P); Height && Clear(P, 130.))
            GrowDeadTree(Deadwood, Random, FVector(P, *Height - 8.), Random.FRandRange(330.f, 530.f));

    if (Exterior)
    {
        // Shallow side channels follow the low peat shelf outside the playable river network.
        const auto Runnel = [&](FVector2D Start, double Heading, double Length, double Phase)
        {
            const FVector2D Axis = FVector2D(1., 0.).GetRotated(Heading);
            const FVector2D Bank(-Axis.Y, Axis.X);
            TArray<FVector, TInlineAllocator<4>> Previous;
            for (double Run = 0.; Run < Length; Run += 190.)
            {
                const double Drift = 1100. * (FMath::Sin(Run / 2400. + Phase) - FMath::Sin(Phase)) +
                    510. * FMath::Sin(Run / 4900.);
                const FVector2D P = Start + Run * Axis + Drift * Bank;
                const double Mouth = FMath::SmoothStep(0., 2700., Run) *
                    (1. - FMath::SmoothStep(Length * .79, Length, Run));
                const double Width = 27. + Mouth * (165. + 59. * FMath::Cos(Run / 1300.));
                TArray<FVector, TInlineAllocator<4>> Section;
                for (const double Fraction : {-1., -.81, .81, 1.})
                {
                    const FVector2D Rim = P + Fraction * Width * Bank;
                    if (const auto Z = GroundAt(Rim); Z && Beyond(Rim) > 400.)
                        Section.Emplace(Rim, *Z + 3.8);
                }
                if (Previous.Num() == 4 && Section.Num() == 4)
                    for (int32 I = 0; I < 3; ++I)
                    {
                        const int32 Slot = I == 1 ? 0 : 1;
                        Pools.Triangle(Previous[I], Section[I], Section[I + 1], Slot);
                        Pools.Triangle(Previous[I], Section[I + 1], Previous[I + 1], Slot);
                    }
                Previous = MoveTemp(Section);
            }
        };
        Runnel({HalfExtent.X + 860., -HalfExtent.Y - 920.}, -24., 31600., .4);
        Runnel({HalfExtent.X + 1520., HalfExtent.Y + 1180.}, 25., 29700., 1.6);
        Runnel({-HalfExtent.X - 1120., -HalfExtent.Y - 640.}, -149., 28800., 2.8);
        Runnel({-HalfExtent.X - 880., HalfExtent.Y + 1730.}, 153., 31400., -.5);
        for (double Y = -HalfExtent.Y - 20000.; Y < HalfExtent.Y + 20000.; Y += 865.)
            for (double X = -HalfExtent.X - 20000.; X < HalfExtent.X + 20000.; X += 985.)
            {
                const FVector2D P(X + Random.FRandRange(-352.f, 352.f), Y + Random.FRandRange(-352.f, 352.f));
                const double Distance = Beyond(P);
                if (Distance <= 0. || WetPattern(P) < -.24 || Random.FRand() < .21)
                    continue;
                const double Scale = FMath::Lerp(1.25, 2.5, FMath::SmoothStep(1900., 20000., Distance));
                if (Random.FRand() < .25)
                    Pool(P, {Random.FRandRange(220.f, 580.f) * Scale, Random.FRandRange(82.f, 185.f) * Scale},
                        Random.FRandRange(-65.f, 58.f));
                else
                    Patch(P, {232. * Scale, 145. * Scale}, Distance < 7100. ? 14 : 5, Scale, false);
            }
        for (int32 I = 0; I < 41; ++I)
        {
            const double Angle = 2.39996 * I;
            const FVector2D Direction(FMath::Cos(Angle), FMath::Sin(Angle));
            const FVector2D P = Direction * (HalfExtent * 1.19 + FVector2D(Random.FRandRange(2450.f, 23500.f)));
            if (const auto Height = GroundAt(P); Height && *Height > -170. && Clear(P, 160.))
                GrowDeadTree(Deadwood, Random, FVector(P, *Height - 9.), Random.FRandRange(415.f, 845.f));
        }
    }
    return Details;
}
}
