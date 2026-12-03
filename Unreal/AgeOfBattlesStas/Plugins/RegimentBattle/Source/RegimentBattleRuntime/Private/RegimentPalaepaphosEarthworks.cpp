#include "RegimentPalaepaphosEarthworks.h"

#include "DynamicMesh/DynamicMeshAttributeSet.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Scenario.h"
THIRD_PARTY_INCLUDES_END

namespace
{
using EFeature = battle::TerrainFeature;
using EGroundSlot = ERegimentGroundMaterial;
using EMasonrySlot = ERegimentPalaepaphosMasonryMaterial;

struct FFootprint
{
    FVector2D Min;
    FVector2D Size;

    explicit FFootprint(const battle::Obstacle& Area)
        : Min(100.0 * Area.min_x, 100.0 * Area.min_y)
        , Size(FVector2D(100.0 * Area.max_x, 100.0 * Area.max_y) - Min)
    {}
};

double SoilNoise(FVector2D Point)
{
    return FMath::PerlinNoise2D(Point / 265.0) + .38 * FMath::PerlinNoise2D(Point / 102.0);
}

EMasonrySlot StoneTone(FRandomStream& Random)
{
    const float Roll = Random.GetFraction();
    return Roll < .24f ? EMasonrySlot::Weathered : Roll < .86f ? EMasonrySlot::Limestone : EMasonrySlot::Chalk;
}

struct FMasonry
{
    explicit FMasonry(const battle::TerrainHill* InHill) : Hill(InHill)
    {
        Mesh.EnableAttributes();
        Mesh.Attributes()->EnableMaterialID();
    }

    UE::Geometry::FDynamicMesh3 Mesh;
    FRandomStream Random{70517};
    const battle::TerrainHill* Hill;

    void Face(int32 A, int32 B, int32 C, EMasonrySlot Material)
    {
        const int32 Id = Mesh.AppendTriangle(A, C, B);
        if (Id < 0)
            return;
        const FVector P = Mesh.GetVertex(A);
        const FVector D1 = Mesh.GetVertex(B) - P, D2 = Mesh.GetVertex(C) - P;
        const FVector3f Normal(FVector::CrossProduct(D1, D2).GetSafeNormal());
        auto* Normals = Mesh.Attributes()->PrimaryNormals();
        Normals->SetTriangle(Id, {Normals->AppendElement(Normal),
            Normals->AppendElement(Normal), Normals->AppendElement(Normal)});
        Mesh.Attributes()->PrimaryUV()->SetTriangle(Id, {A, C, B});
        Mesh.Attributes()->GetMaterialID()->SetValue(Id, int32(Material));
    }

    void Stone(FVector2D Center, FVector2D Along, double HalfLength, double HalfWidth, double Base,
        double Height, EMasonrySlot Tone, const battle::Obstacle* Earthwork = nullptr)
    {
        const FVector2D Across(-Along.Y, Along.X);
        const double Cut = Random.FRandRange(.59f, .83f);
        const FVector2D Profile[] = {{-Cut, -1.0}, {Cut, -1.0}, {1.0, -Cut}, {1.0, Cut},
            {Cut, 1.0}, {-Cut, 1.0}, {-1.0, Cut}, {-1.0, -Cut}};
        constexpr int32 Sides = UE_ARRAY_COUNT(Profile);
        constexpr double Elevations[] = {0.0, .25, .79, 1.0};
        constexpr double Radii[] = {.88, 1.0, .94, .78};
        const int32 First = Mesh.VertexCount();
        for (int32 Ring = 0; Ring < UE_ARRAY_COUNT(Elevations); ++Ring)
            for (const FVector2D Rim : Profile)
            {
                const double Drift = Radii[Ring] * Random.FRandRange(.89f, 1.0f);
                const FVector2D P = Center + Drift * (HalfLength * Rim.X * Along + HalfWidth * Rim.Y * Across);
                const double Ground = Hill ? 100.0 * battle::HillHeight(*Hill, {float(P.X / 100.0),
                    float(P.Y / 100.0), 0.f}) : 0.0;
                const double Bedding = Earthwork ? RegimentPalaepaphosEarthworkAt(*Earthwork, P).HeightCm : 0.0;
                const double Z = Ground + Bedding + Base + Height * (Elevations[Ring] + Random.FRandRange(-.07f, .07f));
                Mesh.AppendVertex(FVector(P, Z));
                Mesh.Attributes()->PrimaryUV()->AppendElement({float(P.X / 280.0), float((P.Y + Z) / 280.0)});
            }
        for (int32 Ring = 0; Ring + 1 < UE_ARRAY_COUNT(Elevations); ++Ring)
            for (int32 Side = 0; Side < Sides; ++Side)
            {
                const int32 Low = First + Ring * Sides;
                const int32 Next = (Side + 1) % Sides;
                Face(Low + Side, Low + Next, Low + Sides + Next, Tone);
                Face(Low + Side, Low + Sides + Next, Low + Sides + Side, Tone);
            }
        const int32 Top = First + (UE_ARRAY_COUNT(Elevations) - 1) * Sides;
        for (int32 Side = 1; Side + 1 < Sides; ++Side)
            Face(Top, Top + Side, Top + Side + 1, Tone);
    }

    void RetainingWall(const FFootprint& Bounds, double CrestLimit)
    {
        const bool bAlongX = Bounds.Size.X >= Bounds.Size.Y;
        const FVector2D Along = bAlongX ? FVector2D(1.0, 0.0) : FVector2D(0.0, 1.0);
        const FVector2D Across(-Along.Y, Along.X);
        const double Length = FMath::Max(Bounds.Size.X, Bounds.Size.Y);
        const double Width = FMath::Min(Bounds.Size.X, Bounds.Size.Y);
        const double Scale = FMath::Min(1.0, Width / 100.0);
        const FVector2D Start = Bounds.Min + Bounds.Size * .5 - Along * (.5 * Length);
        constexpr double CourseBase[] = {-23.0, 19.0, 61.0, 101.0};
        constexpr double CourseHeight[] = {48.0, 47.0, 46.0, 44.0};
        constexpr double CourseWidths[] = {.46, .43, .38, .32};
        for (int32 Course = 0; Course < UE_ARRAY_COUNT(CourseBase); ++Course)
        {
            double Offset = 0.0;
            while (Offset < Length)
            {
                const double Remaining = Length - Offset;
                const double Target = Scale * (Offset == 0.0 && Course % 2 == 1
                    ? Random.FRandRange(38.f, 55.f) : Random.FRandRange(56.f, 103.f));
                const double Span = Remaining - Target > 34.0 * Scale ? Target : Remaining;
                const double At = Offset + .5 * Span;
                const double Crest = Scale * (8.5 * FMath::Sin(At / 165.0) + 4.0 * FMath::Sin(At / 53.0));
                const FVector2D Center = Start + Along * At + Across *
                    (.035 * Width * FMath::Sin(At / 235.0 + Course * .28));
                // Stagger the joints between courses, with buried footings and a broken crest.
                const double Base = Scale * CourseBase[Course] + Crest;
                const double Height = Scale * CourseHeight[Course] * Random.FRandRange(.84f, 1.09f) +
                    (Course == 3 && Random.RandRange(0, 6) == 0 ? -19.0 * Scale : 0.0);
                Stone(Center, Along, .50 * Span, Width * CourseWidths[Course] * Random.FRandRange(.89f, 1.f),
                    Base, FMath::Min(Height, (CrestLimit - Base) / 1.07), StoneTone(Random));
                Offset += Span;
            }
        }
    }

    void ScatterRubble(const battle::Obstacle& Area, const FFootprint& Bounds)
    {
        // A thin scatter follows the cut banks and exposed fill. Leave the low center and the
        // approach tracks open, and ground every fragment to the same profile the troops traverse.
        const int32 Count = FMath::Clamp(FMath::RoundToInt(Bounds.Size.X * Bounds.Size.Y / 6300.0), 0, 740);
        const double Scale = FMath::Min(1.0, FMath::Min(Bounds.Size.X, Bounds.Size.Y) / 800.0);
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const FVector2D Site = Bounds.Min + Bounds.Size *
                FVector2D(Random.FRandRange(.06f, .94f), Random.FRandRange(.06f, .94f));
            const auto Ground = RegimentPalaepaphosEarthworkAt(Area, Site);
            const bool bRocky = Ground.Material == EGroundSlot::Scree || Ground.Material == EGroundSlot::Limestone;
            if (!bRocky && (Ground.Material != EGroundSlot::EarthBank || Random.RandRange(0, 4) != 0))
                continue;
            const double Width = Scale * Random.FRandRange(4.f, bRocky ? 21.f : 14.f);
            const double Azimuth = Random.FRandRange(0.f, 2.f * UE_PI);
            Stone(Site, {FMath::Cos(Azimuth), FMath::Sin(Azimuth)}, Width,
                Width * Random.FRandRange(.48f, .87f), -Width * .42, Width * Random.FRandRange(.54f, .96f),
                StoneTone(Random), &Area);
        }
    }
};
}

FRegimentPalaepaphosEarthworkSample RegimentPalaepaphosEarthworkAt(const battle::Obstacle& Area, FVector2D Point)
{
    const FFootprint Bounds(Area);
    if (Bounds.Size.X <= 0.0 || Bounds.Size.Y <= 0.0)
        return {};
    const FVector2D T = (Point - Bounds.Min) / Bounds.Size;
    if (T.X <= 0.0 || T.X >= 1.0 || T.Y <= 0.0 || T.Y >= 1.0)
        return {};

    const double Grain = SoilNoise(Point);
    const double Scale = FMath::Min(1.0, FMath::Min(Bounds.Size.X / 800.0, Bounds.Size.Y / 1000.0));
    if (Area.feature == EFeature::RedoubtRamp)
    {
        // Wright plate 83 shows a curving fosse and a rounded spoil mound. Keep their relief
        // within the existing approach bounds, with the height climbing towards the fortress.
        const double End = FMath::Min(T.Y, 1.0 - T.Y);
        const double Taper = FMath::SmoothStep(.015, .27, End);
        const double FosseCenter = .25 + .065 * FMath::Sin(5.6 * T.Y + .5) + .019 * FMath::Sin(19.0 * T.Y);
        const double CutDistance = FMath::Abs(T.X - FosseCenter) / (.10 + .09 * Taper);
        const double Cut = (1.0 - FMath::SmoothStep(.13, 1.0, CutDistance)) * Taper;
        const double FillY = (T.Y - .46 + .08 * (T.X - .65)) / .49;
        const double FillX = (T.X - .70 - .042 * FMath::Sin(5.0 * T.Y)) / .30;
        const double Fill = 1.0 - FMath::SmoothStep(.10, 1.0, FillX * FillX + FillY * FillY);
        const double Envelope = FMath::SmoothStep(0.0, .11, FMath::Min(T.X, 1.0 - T.X));
        const double Shoulder = Taper * (1.0 - FMath::SmoothStep(.32, .85, FMath::Abs(CutDistance - .61)));
        const double Exposure = FMath::Max(Shoulder * .71, FMath::Max(Cut, Fill));
        const double Erosion = FMath::PerlinNoise2D({Point.X / 122.0 + Point.Y / 290.0, Point.Y / 560.0});
        FRegimentPalaepaphosEarthworkSample Sample;
        Sample.HeightCm = Envelope * Scale * (86.0 * Fill - 111.0 * Cut +
            19.0 * Grain * FMath::Max(Fill, Cut) + 10.0 * Erosion * Shoulder);
        Sample.ExposedSoil = Envelope * FMath::SmoothStep(.08, .73, Exposure + .13 * Grain * Exposure);
        Sample.FosseFloor = Envelope * FMath::Square(Cut);
        Sample.Scree = Envelope * Shoulder * FMath::SmoothStep(-.16, .55, Grain + .26 * Erosion);
        if (Exposure >= .10)
        {
            if (Exposure + .30 * Grain < .31)
                Sample.Material = EGroundSlot::BankTurf;
            else if (Shoulder > .57 && CutDistance > .56 && Grain > .23)
                Sample.Material = EGroundSlot::Limestone;
            else if (Shoulder > .46 && Grain + .23 * Fill > .005 && CutDistance > .49)
                Sample.Material = EGroundSlot::Scree;
            else
                Sample.Material = Cut + .20 * Grain > .53 ? EGroundSlot::Ditch : EGroundSlot::EarthBank;
        }
        return Sample;
    }
    if (Area.feature == EFeature::RedoubtBank)
    {
        const double X = (T.X - .49 - .073 * FMath::Sin(5.9 * T.Y)) / .49;
        const double Y = (T.Y - .50 - .035 * FMath::Sin(7.5 * T.X)) / .52;
        const double Bank = 1.0 - FMath::SmoothStep(.07, 1.0, FMath::Square(X * X) + FMath::Square(Y * Y));
        const double Edge = FMath::Min(FMath::Min(T.X, 1.0 - T.X), FMath::Min(T.Y, 1.0 - T.Y));
        const double Envelope = FMath::SmoothStep(0.0, .125, Edge);
        // Loose spoil leads from the solid mound out to the bank's gameplay footprint.
        const double Apron = Envelope + .37 * Grain;
        FRegimentPalaepaphosEarthworkSample Sample;
        Sample.HeightCm = Envelope * Scale * (Bank * (108.0 + 24.0 * Grain) + (1.0 - Bank) * (8.0 + 5.0 * Grain));
        Sample.ExposedSoil = Envelope * (.23 + .66 * Bank) *
            FMath::SmoothStep(-.25, .48, .54 * Bank + .39 * Grain);
        Sample.Scree = Envelope * (.35 + .65 * Bank) * FMath::SmoothStep(-.025, .49, Grain);
        if (Bank >= .31 || Apron >= .17)
        {
            if (Bank + .22 * Grain > .42 && Grain > .30)
                Sample.Material = EGroundSlot::Limestone;
            else if ((Apron > .32 && Bank < .31 && Grain > .015) || (Bank + .22 * Grain > .37 && Grain > .05))
                Sample.Material = EGroundSlot::Scree;
            else
                Sample.Material = Bank + .16 * Grain > .66 ? EGroundSlot::EarthBank : EGroundSlot::BankTurf;
        }
        return Sample;
    }
    return {};
}

double RegimentPalaepaphosWallCrestCm(const battle::Obstacle& Area)
{
    const FFootprint Bounds(Area);
    return 152.0 * FMath::Clamp(FMath::Min(Bounds.Size.X, Bounds.Size.Y) / 100.0, 0.0, 1.0);
}

double RegimentPalaepaphosReliefCm(std::span<const battle::Obstacle> Areas, FVector2D Point)
{
    double Height = 0.0;
    for (const auto& Area : Areas)
        if (Area.feature == EFeature::RedoubtRamp || Area.feature == EFeature::RedoubtBank)
            Height += RegimentPalaepaphosEarthworkAt(Area, Point).HeightCm;
    return Height;
}

UE::Geometry::FDynamicMesh3 BuildRegimentPalaepaphosMasonry(const battle::TerrainHill* Hill,
    std::span<const battle::Obstacle> Areas)
{
    FMasonry Result(Hill);
    for (const auto& Area : Areas)
    {
        const FFootprint Bounds(Area);
        if (Bounds.Size.X <= 0.0 || Bounds.Size.Y <= 0.0)
            continue;
        if (Area.feature == EFeature::StoneWall)
            Result.RetainingWall(Bounds, RegimentPalaepaphosWallCrestCm(Area));
        else if (Area.feature == EFeature::RedoubtRamp || Area.feature == EFeature::RedoubtBank)
            Result.ScatterRubble(Area, Bounds);
    }
    return MoveTemp(Result.Mesh);
}
