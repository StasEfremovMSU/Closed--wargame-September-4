#include "RegimentMergon.h"

#include "Algo/Find.h"
#include "Containers/Map.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "RegimentEraCatalog.h"

#include <algorithm>
#include <array>

FMergonRavineSection FMergonRavine::Profile(float Along) const
{
    if (Along <= Sections[0].Along)
        return {Along, Sections[0].NearCrest, Sections[0].FarCrest, 0.f};
    if (Along >= Sections.Last().Along)
        return {Along, Sections.Last().NearCrest, Sections.Last().FarCrest, 0.f};
    const int32 Right = Sections.IndexOfByPredicate([Along](const FMergonRavineSection& Section)
    {
        return Section.Along > Along;
    });
    const auto& A = Sections[Right - 1];
    const auto& B = Sections[Right];
    const float T = (Along - A.Along) / (B.Along - A.Along);
    return {Along, FMath::Lerp(A.NearCrest, B.NearCrest, T), FMath::Lerp(A.FarCrest, B.FarCrest, T),
        FMath::Lerp(A.Depth, B.Depth, T)};
}

FVector2f FMergonRavine::Point(float Along, float Across) const
{
    return bAlongX ? FVector2f(Along, Across) : FVector2f(Across, Along);
}

float FMergonRavine::Height(FVector2f At) const
{
    const float Along = bAlongX ? At.X : At.Y;
    const float Across = bAlongX ? At.Y : At.X;
    const auto Section = Profile(Along);
    if (Section.Depth <= 0.f || Across <= Section.NearCrest || Across >= Section.FarCrest)
        return 0.f;
    const float T = (Across - Section.NearCrest) / (Section.FarCrest - Section.NearCrest);
    const float SectionDepth = FMath::SmoothStep(0.f, .26f, T) * (1.f - FMath::SmoothStep(.81f, 1.f, T));
    const float Fracture = FMath::PerlinNoise2D(FVector2D(At) * .68) + .43f * FMath::PerlinNoise2D(FVector2D(At) * 1.56);
    return -Section.Depth * SectionDepth * (1.f + .10f * Fracture);
}

double FMergonFortress::GroundHeightCm(FVector2D At) const
{
    double Height = RiverHeightCm(At);
    for (const auto& Ravine : Ravines)
        Height = FMath::Min(Height, 100. * Ravine.Height(FVector2f(At / 100.)));
    return Height;
}

namespace
{
FIntPoint RiverCell(FVector2D At)
{
    constexpr double CellM = 4.;
    return {FMath::FloorToInt32(At.X / CellM), FMath::FloorToInt32(At.Y / CellM)};
}
}

void FMergonFortress::SetRiverCourse(TConstArrayView<FMergonRiverSection> Stations)
{
    const auto Tangent = [&](int32 Index)
    {
        return (Stations[FMath::Min(Index + 1, Stations.Num() - 1)].Center -
            Stations[FMath::Max(Index - 1, 0)].Center).GetSafeNormal();
    };
    const auto Add = [&](const FMergonRiverSection& Section)
    {
        River.Add(Section);
        const FVector2D Bank(FMath::Max(Section.RightBank, Section.LeftBank));
        RiverBounds += 100. * (Section.Center - Bank);
        RiverBounds += 100. * (Section.Center + Bank);
    };
    for (int32 Index = 1; Index < Stations.Num(); ++Index)
    {
        const auto& A = Stations[Index - 1];
        const auto& B = Stations[Index];
        const double Length = FVector2D::Distance(A.Center, B.Center);
        const FVector2D Start = Length * Tangent(Index - 1), End = Length * Tangent(Index);
        const int32 Steps = FMath::CeilToInt(Length / .85);
        for (int32 Step = 0; Step < Steps; ++Step)
        {
            const double T = double(Step) / Steps;
            Add({FMath::CubicInterp(A.Center, Start, B.Center, End, T),
                FMath::Lerp(A.RightBank, B.RightBank, T),
                FMath::Lerp(A.LeftBank, B.LeftBank, T),
                FMath::Lerp(A.BedWidth, B.BedWidth, T), FMath::Lerp(A.Depth, B.Depth, T)});
        }
    }
    Add(Stations.Last());
    // The survey atlas takes millions of samples. Index only the reaches that
    // can affect each cell instead of searching the whole river for each pixel.
    for (int32 Index = 1; Index < River.Num(); ++Index)
    {
        const auto& A = River[Index - 1];
        const auto& B = River[Index];
        const FVector2D Width(std::max({A.RightBank, A.LeftBank, B.RightBank, B.LeftBank}));
        const FIntPoint Min = RiverCell(FVector2D::Min(A.Center, B.Center) - Width);
        const FIntPoint Max = RiverCell(FVector2D::Max(A.Center, B.Center) + Width);
        for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
            for (int32 X = Min.X; X <= Max.X; ++X)
                RiverReachIndex.FindOrAdd(FIntPoint(X, Y)).Add(Index);
    }
}

FVector2D FMergonFortress::RiverDirection(int32 Section) const
{
    return (River[FMath::Min(Section + 1, River.Num() - 1)].Center -
        River[FMath::Max(0, Section - 1)].Center).GetSafeNormal();
}

double FMergonFortress::RiverHeightCm(FVector2D At, FVector2D* Direction) const
{
    if (!RiverBounds.IsInsideOrOn(At))
        return 0.;
    const FVector2D Position = At / 100.;
    const auto* Reaches = RiverReachIndex.Find(RiverCell(Position));
    if (!Reaches)
        return 0.;
    double Nearest = TNumericLimits<double>::Max();
    double Height = 0.;
    for (int32 Index : *Reaches)
    {
        const auto& A = River[Index - 1];
        const auto& B = River[Index];
        const FVector2D Offset = Position - A.Center;
        const double Reach = 1. + FMath::Max(A.RightBank, A.LeftBank);
        if (FMath::Abs(Offset.X) > Reach || FMath::Abs(Offset.Y) > Reach)
            continue;
        const FVector2D Delta = B.Center - A.Center;
        const double T = FMath::Clamp(FVector2D::DotProduct(Offset, Delta) / Delta.SizeSquared(), 0., 1.);
        const FVector2D Radial = Offset - T * Delta;
        const double Distance = Radial.SizeSquared();
        if (Distance >= Nearest)
            continue;
        Nearest = Distance;
        const auto Downstream = Delta.GetSafeNormal();
        const bool bRightBank = FVector2D::CrossProduct(Downstream, Radial) > 0.;
        const double Bank = bRightBank ? FMath::Lerp(A.RightBank, B.RightBank, T) :
            FMath::Lerp(A.LeftBank, B.LeftBank, T);
        const double Bed = FMath::Lerp(A.BedWidth, B.BedWidth, T);
        const double BankSlope = FMath::SmoothStep(Bed, Bank, FMath::Sqrt(Distance));
        Height = -100. * FMath::Lerp(A.Depth, B.Depth, T) * (1. - BankSlope);
        if (Direction)
            *Direction = Downstream;
    }
    return Height == 0. ? 0. : Height * (1. + .04 * FMath::PerlinNoise2D(Position * .81));
}

double FMergonFortress::WalkingHeightCm(FVector2D At) const
{
    const FVector2D Site = At / 100.;
    const double GateX = WestGatehouse.X;
    constexpr double DeckStart = BattlefieldX(BridgeStart);
    if (Site.X >= DeckStart && Site.X <= GateX + GateFace * Scale &&
        FMath::Abs(Site.Y - WestGate.Y) <= .5 * BridgeWidth * Scale)
    {
        return DeckCm * Scale * FMath::Clamp((Site.X - DeckStart) / (1.2 * Scale), 0., 1.);
    }
    if (Site.X >= LowerGate.X - (DrawbridgeTip + .06) * Scale && Site.X <= LowerGate.X + GateFace * Scale &&
        FMath::Abs(Site.Y - LowerGate.Y) <= .5 * GateClearWidth * Scale)
        return DeckCm * Scale;

    for (const auto& Band : Paving)
    {
        const double Along = Band.bAlongX ? Site.X : Site.Y;
        const double Across = Band.bAlongX ? Site.Y : Site.X;
        if (Along < Band.Start || Along > Band.End)
            continue;
        const double T = (Along - Band.Start) / (Band.End - Band.Start);
        const auto Edges = FMath::Lerp(Band.EdgesAtStart, Band.EdgesAtEnd, T);
        if (Across >= Edges.X && Across <= Edges.Y)
            return FMath::Lerp(Band.StartCm, Band.EndCm, T);
    }
    return GroundHeightCm(At);
}

TArray<FMergonWallSection, TInlineAllocator<4>> FMergonFortress::WallSections(const FMergonFortModule& Wall) const
{
    const FVector2D Center = 100. * FVector2D(Wall.Center);
    const double SpanCm = 100. * Wall.Length;
    const int32 Count = FMath::Max(1, FMath::RoundToInt(SpanCm / (100. * Cell * Scale)));
    const double Step = SpanCm / Count;
    const FVector2D Along = FVector2D(1., 0.).GetRotated(Wall.Yaw);
    TArray<FMergonWallSection, TInlineAllocator<4>> Sections;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const FVector2D At = Center + ((Index + .5) * Step - .5 * SpanCm) * Along;
        double Base = Wall.BaseCm;
        if (Base < 0.)
        {
            FVector2D Inside = At;
            if (At.Y < -310. * Scale)
                Inside.Y += 90. * Scale;
            else if (At.Y > 100. * RampTop * Scale && At.Y < 2810. * Scale)
                Inside.X = FMath::Clamp(At.X, 100. * BattlefieldX(RampWest + .1), 100. * BattlefieldX(RampEast - .1));
            Base = FMath::Max(0., WalkingHeightCm(Inside));
        }
        Sections.Add({FVector(At, Base), Step});
    }
    return Sections;
}

namespace
{
// The cooked stone textures use a 3.2-metre repeat like the original masonry kit.
class FMergonSurfaceMesh
{
public:
    FMergonSurfaceMesh() { Mesh.EnableAttributes(); }

    void Face(TConstArrayView<FVector> Vertices, bool bVertical = false, int32 Material = INDEX_NONE)
    {
        if (Vertices.Num() < 3)
            return;
        const FVector Normal = FVector::CrossProduct(Vertices[2] - Vertices[0], Vertices[1] - Vertices[0]).GetSafeNormal();
        if (Normal.IsNearlyZero())
            return;
        auto* Normals = Mesh.Attributes()->PrimaryNormals();
        auto* UVs = Mesh.Attributes()->PrimaryUV();
        TArray<int32, TInlineAllocator<4>> Points, NormalIds, UVIds;
        const FVector Axis = FVector::CrossProduct(FVector::UpVector, Normal).GetSafeNormal();
        for (const FVector& P : Vertices)
        {
            Points.Add(Mesh.AppendVertex(P));
            NormalIds.Add(Normals->AppendElement(FVector3f(Normal)));
            UVIds.Add(UVs->AppendElement(FVector2f(bVertical ? FVector::DotProduct(Axis, P) / 320. : P.X / 320.,
                bVertical ? -P.Z / 320. : -P.Y / 320.)));
        }
        for (int32 I = 1; I + 1 < Points.Num(); ++I)
        {
            const int32 T = Mesh.AppendTriangle(Points[0], Points[I], Points[I + 1]);
            Normals->SetTriangle(T, {NormalIds[0], NormalIds[I], NormalIds[I + 1]});
            UVs->SetTriangle(T, {UVIds[0], UVIds[I], UVIds[I + 1]});
            if (Material != INDEX_NONE)
                Mesh.Attributes()->GetMaterialID()->SetValue(T, Material);
        }
    }

    void Wall(FVector A, FVector B, double LowA, double LowB)
    {
        const FVector Points[] = {A, B, FVector(B.X, B.Y, LowB), FVector(A.X, A.Y, LowA)};
        Face(Points, true);
    }

    UE::Geometry::FDynamicMesh3 Mesh;
};

std::array<FVector, 4> FoundationCorners(FVector Center, FVector2D Half, double Yaw)
{
    const auto Corner = [&](double X, double Y)
    {
        return Center + FVector(FVector2D(X, Y).GetRotated(Yaw), 0.);
    };
    return {Corner(-Half.X, -Half.Y), Corner(Half.X, -Half.Y),
        Corner(Half.X, Half.Y), Corner(-Half.X, Half.Y)};
}

FVector TerraceCorner(const FMergonTerraceBand& Band, double T, bool bFarEdge)
{
    const auto Edges = FMath::Lerp(Band.EdgesAtStart, Band.EdgesAtEnd, T);
    const double Along = 100. * FMath::Lerp(Band.Start, Band.End, T);
    const double Across = 100. * (bFarEdge ? Edges.Y : Edges.X);
    return {Band.bAlongX ? Along : Across, Band.bAlongX ? Across : Along, FMath::Lerp(Band.StartCm, Band.EndCm, T)};
}

int32 TreadCount(const FMergonTerraceBand& Band)
{
    const double Rise = FMath::Abs(Band.EndCm - Band.StartCm);
    return FMath::Max(1, FMath::CeilToInt((Rise - UE_SMALL_NUMBER) / (20. * FMergonFortress::Scale)));
}

double TreadHeight(const FMergonTerraceBand& Band, int32 Tread, int32 Count)
{
    // The continuous walking surface tracks the middle of each tread.
    return FMath::Lerp(Band.StartCm, Band.EndCm, (Tread + .5) / Count);
}

bool HasCoping(const FMergonTerraceBand& Band)
{
    using Kit = FMergonFortress;
    return Band.bAlongX ? Band.Start < Kit::BattlefieldX(39.3) : Band.End <= Kit::RampFoot * Kit::Scale;
}

double CopingLift(const FMergonTerraceBand& Band, double T)
{
    using Kit = FMergonFortress;
    constexpr double Height = 42. * Kit::Scale;
    if (Band.bAlongX && Band.StartCm == Kit::DeckCm * Kit::Scale)
        return Height * T;
    if (!Band.bAlongX && Band.End == Kit::RampFoot * Kit::Scale)
        return Height * (1. - T);
    return Height;
}

FVector CopingCorner(const FMergonTerraceBand& Band, double T, bool bFarEdge, bool bOutside)
{
    FVector Point = TerraceCorner(Band, T, bFarEdge);
    const double Offset = (bOutside ? 26. : -5.) * (bFarEdge ? 1. : -1.) * FMergonFortress::Scale;
    (Band.bAlongX ? Point.Y : Point.X) += Offset;
    Point.Z += CopingLift(Band, T);
    return Point;
}

void TerraceFace(FMergonSurfaceMesh& Mesh, bool bAlongX, FVector A, FVector B, FVector C, FVector D)
{
    const FVector Points[] = {A, bAlongX ? D : B, C, bAlongX ? B : D};
    Mesh.Face(Points);
}
}

UE::Geometry::FDynamicMesh3 FMergonFortress::BuildPaving() const
{
    FMergonSurfaceMesh Surface;
    for (const auto& Band : Paving)
    {
        const int32 Count = TreadCount(Band);
        for (int32 I = 0; I < Count; ++I)
        {
            const double From = double(I) / Count, To = double(I + 1) / Count;
            FVector A = TerraceCorner(Band, From, false), B = TerraceCorner(Band, To, false);
            FVector C = TerraceCorner(Band, To, true), D = TerraceCorner(Band, From, true);
            A.Z = B.Z = C.Z = D.Z = TreadHeight(Band, I, Count);
            TerraceFace(Surface, Band.bAlongX, A, B, C, D);
        }
        if (HasCoping(Band))
            for (const bool bFar : {false, true})
                TerraceFace(Surface, Band.bAlongX, CopingCorner(Band, 0., bFar, !bFar),
                    CopingCorner(Band, 1., bFar, !bFar), CopingCorner(Band, 1., bFar, bFar),
                    CopingCorner(Band, 0., bFar, bFar));
    }
    for (const auto& Module : Modules)
    {
        if (Module.Kind == EMergonFortModule::Platform)
        {
            const double Half = 50. * Module.Length;
            const auto Corners = FoundationCorners(FVector(100. * FVector2D(Module.Center), Module.BaseCm),
                {Half, Half}, Module.Yaw);
            const FVector Roof[] = {Corners[0], Corners[3], Corners[2], Corners[1]};
            Surface.Face(Roof);
        }
    }
    return MoveTemp(Surface.Mesh);
}

UE::Geometry::FDynamicMesh3 FMergonFortress::BuildMasonry() const
{
    FMergonSurfaceMesh Stone;
    const auto Soil = [&](const FVector& At)
    {
        return FMath::Min(-16., GroundHeightCm(FVector2D(At.X, At.Y)) - 40.);
    };
    for (const auto& Band : Paving)
    {
        const int32 Count = TreadCount(Band);
        if (Count > 1)
            for (int32 I = 0; I <= Count; ++I)
            {
                const double Previous = I == 0 ? Band.StartCm : TreadHeight(Band, I - 1, Count);
                const double Next = I == Count ? Band.EndCm : TreadHeight(Band, I, Count);
                const double T = double(I) / Count;
                FVector A = TerraceCorner(Band, T, false), B = TerraceCorner(Band, T, true);
                A.Z = B.Z = FMath::Max(Previous, Next);
                const double Foot = FMath::Min(Previous, Next);
                const bool bReverse = (Band.EndCm > Band.StartCm) == Band.bAlongX;
                Stone.Wall(bReverse ? B : A, bReverse ? A : B, Foot, Foot);
            }
        if (!HasCoping(Band))
            continue;
        for (const bool bFar : {false, true})
        {
            const auto InnerA = CopingCorner(Band, 0., bFar, false), InnerB = CopingCorner(Band, 1., bFar, false);
            const double LowA = Band.StartCm - 12. * Scale, LowB = Band.EndCm - 12. * Scale;
            if (bFar == Band.bAlongX)
                Stone.Wall(InnerA, InnerB, LowA, LowB);
            else
                Stone.Wall(InnerB, InnerA, LowB, LowA);
            if (Band.bAlongX)
            {
                const auto A = CopingCorner(Band, 0., bFar, true), B = CopingCorner(Band, 1., bFar, true);
                if (bFar)
                    Stone.Wall(B, A, Soil(B), Soil(A));
                else
                    Stone.Wall(A, B, Soil(A), Soil(B));
            }
        }
    }
    const auto FoundationSide = [&](FVector A, FVector B)
    {
        // Bury each side past the lowest terrain along it while retaining one uninterrupted stone face.
        const int32 Samples = FMath::Max(1, FMath::CeilToInt(FVector::Dist(A, B) / 45.));
        double Foot = FMath::Min(Soil(A), A.Z - 2.);
        for (int32 I = 1; I <= Samples; ++I)
            Foot = FMath::Min(Foot, Soil(FMath::Lerp(A, B, double(I) / Samples)));
        Stone.Wall(A, B, Foot, Foot);
    };
    const auto WallFooting = [&](FVector A, FVector B, const FMergonRiverCrossing* Arch)
    {
        if (!Arch)
        {
            FoundationSide(A, B);
            return;
        }
        const double First = 100. * Arch->FirstY(), Last = 100. * Arch->LastY();
        TArray<double, TInlineAllocator<4>> Stops{0., 1.};
        if (!FMath::IsNearlyEqual(A.Y, B.Y))
            for (double Edge : {First, Last})
            {
                const double T = (Edge - A.Y) / (B.Y - A.Y);
                if (T > 0. && T < 1.)
                    Stops.Add(T);
            }
        Stops.Sort();
        for (int32 I = 1; I < Stops.Num(); ++I)
        {
            const auto Start = FMath::Lerp(A, B, Stops[I - 1]);
            const auto End = FMath::Lerp(A, B, Stops[I]);
            if (FMath::IsWithinInclusive(.5 * (Start.Y + End.Y), First, Last))
                Stone.Wall(Start, End, Arch->StoneJoinCm(), Arch->StoneJoinCm());
            else
                FoundationSide(Start, End);
        }
    };
    const auto CoverFoundation = [&](const std::array<FVector, 4>& Corners)
    {
        const FVector Top[] = {Corners[0], Corners[3], Corners[2], Corners[1]};
        Stone.Face(Top);
    };
    const auto RectangularFoundation = [&](FVector Top, FVector2D Half, double Yaw, bool bOpenTop)
    {
        const auto Corners = FoundationCorners(Top, Half, Yaw);
        for (int32 I = 0; I < 4; ++I)
            FoundationSide(Corners[I], Corners[(I + 1) % 4]);
        if (!bOpenTop)
            CoverFoundation(Corners);
    };
    for (const auto& Module : Modules)
    {
        using Kind = EMergonFortModule;
        const FVector Center(100. * FVector2D(Module.Center), Module.BaseCm);
        // Sink the lowest decorated course of the stock square and wall pieces inside the ashlar.
        constexpr double PlinthCover = 22. * Scale;
        constexpr double FaceOverlap = .5 * Scale;
        switch (Module.Kind)
        {
        case Kind::Platform:
        {
            const double Half = 50. * Module.Length;
            RectangularFoundation(Center, {Half, Half}, Module.Yaw, true);
            break;
        }
        case Kind::Tower:
        case Kind::TowerEnd:
        case Kind::TowerStraight:
        case Kind::TowerTee:
        {
            const double Half = 50. * Module.Length + FaceOverlap;
            RectangularFoundation(Center + FVector(0., 0., PlinthCover), {Half, Half}, Module.Yaw, false);
            break;
        }
        case Kind::Wall:
        {
            const auto Sections = WallSections(Module);
            const auto* RiverArch = RiverCrossings.IsValidIndex(Module.RiverCrossing) ?
                &RiverCrossings[Module.RiverCrossing] : nullptr;
            for (int32 Index = 0; Index < Sections.Num(); ++Index)
            {
                const auto& Section = Sections[Index];
                const auto Corners = FoundationCorners(Section.Center + FVector(0., 0., PlinthCover),
                    {.5 * Section.LengthCm, 50. * WallWidth * Scale + FaceOverlap}, Module.Yaw);
                WallFooting(Corners[0], Corners[1], RiverArch);
                WallFooting(Corners[2], Corners[3], RiverArch);
                const auto CloseEnd = [&](int32 Neighbor, FVector A, FVector B)
                {
                    if (Sections.IsValidIndex(Neighbor) && Sections[Neighbor].Center.Z >= Section.Center.Z)
                        return;
                    // Recess the middle of the return so its face clears the stock wall end.
                    const FVector Inward = FVector::CrossProduct(FVector::UpVector, B - A).GetSafeNormal();
                    const FVector Middle = .5 * (A + B) + FaceOverlap * Inward;
                    if (Sections.IsValidIndex(Neighbor))
                    {
                        const double Foot = Sections[Neighbor].Center.Z + PlinthCover;
                        Stone.Wall(A, Middle, Foot, Foot);
                        Stone.Wall(Middle, B, Foot, Foot);
                    }
                    else
                    {
                        WallFooting(A, Middle, RiverArch);
                        WallFooting(Middle, B, RiverArch);
                    }
                };
                CloseEnd(Index - 1, Corners[3], Corners[0]);
                CloseEnd(Index + 1, Corners[1], Corners[2]);
                CoverFoundation(Corners);
            }
            break;
        }
        case Kind::GateTower:
        case Kind::LowerGateTower:
            RectangularFoundation(FVector(FVector2D(Center.X, Center.Y), 100. * GateFloor * Scale),
                {50. * Module.Length * GateWidthScale, 100. * GateFace * Scale}, Module.Yaw, false);
            break;
        case Kind::RoundTower:
        {
            constexpr int32 Faces = 32;
            const auto Rim = [&](int32 I)
            {
                const double Angle = 2. * UE_PI * (I % Faces) / Faces;
                return Center + Scale * FVector(100. * RoundRadius * FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)), 2.);
            };
            for (int32 I = 0; I < Faces; ++I)
                FoundationSide(Rim(I), Rim(I + 1));
            break;
        }
        case Kind::Arch:
        case Kind::WoodenBridge:
            break;
        }
    }
    // Two masonry arcades carry the rising deck. The progressively taller spans expose
    // the ground below the bridge; end abutments disappear into the two landings.
    const auto& StairArch = RiverCrossings[StairRiverCrossing];
    const double Stations[] = {RampTop * Scale, StairArch.FirstY(), StairArch.LastY(),
        24.65 * Scale, 27.3 * Scale, RampFoot * Scale};
    constexpr double RampLeft = BattlefieldX(RampWest), RampRight = BattlefieldX(RampEast);
    for (double Edge : {RampLeft, RampRight})
    {
        const double Side = Edge == RampLeft ? -1. : 1.;
        const auto Point = [&](double Y)
        {
            return FVector(100. * Edge + Side * 26. * Scale, 100. * Y, WalkingHeightCm({100. * Edge, 100. * Y}));
        };
        for (int32 Span = 1; Span < UE_ARRAY_COUNT(Stations); ++Span)
        {
            const double First = Stations[Span - 1], Last = Stations[Span];
            const double Opening = (Last - First) * .68;
            const double Axis = (First + Last) * .5;
            const double Spring = FMath::Max(0., Point(Last).Z - 245. * Scale);
            const double Rise = FMath::Min(134. * Scale, Opening * 42.);
            struct FSection { double Y; double Bottom; };
            const auto WallSection = [&](FSection From, FSection To)
            {
                // Split the face at each landing so the arched sides meet the coping on the exact grade.
                for (const auto& Band : Paving)
                {
                    if (Band.bAlongX || !HasCoping(Band))
                        continue;
                    const double Start = FMath::Max(From.Y, Band.Start), End = FMath::Min(To.Y, Band.End);
                    if (Start >= End)
                        continue;
                    const auto A = CopingCorner(Band, (Start - Band.Start) / (Band.End - Band.Start), Side > 0., true);
                    const auto B = CopingCorner(Band, (End - Band.Start) / (Band.End - Band.Start), Side > 0., true);
                    const double BottomA = FMath::Lerp(From.Bottom, To.Bottom, (Start - From.Y) / (To.Y - From.Y));
                    const double BottomB = FMath::Lerp(From.Bottom, To.Bottom, (End - From.Y) / (To.Y - From.Y));
                    if (Side < 0.)
                        Stone.Wall(B, A, BottomB, BottomA);
                    else
                        Stone.Wall(A, B, BottomA, BottomB);
                }
            };
            if (First == StairArch.FirstY())
            {
                WallSection({First, StairArch.StoneJoinCm()}, {Last, StairArch.StoneJoinCm()});
                continue;
            }
            const auto Foot = [&](double At) { return FMath::Min(-78. * Scale, Soil(Point(At))); };
            if (Spring < 25. * Scale)
            {
                WallSection({First, Foot(First)}, {Last, Foot(Last)});
                continue;
            }
            const double Left = Axis - .5 * Opening, Right = Axis + .5 * Opening;
            WallSection({First, Foot(First)}, {Left, Foot(Left)});
            WallSection({Right, Foot(Right)}, {Last, Foot(Last)});
            constexpr int32 ArchFaces = 12;
            for (int32 I = 0; I < ArchFaces; ++I)
            {
                const auto Profile = [&](int32 J)
                {
                    const double Angle = UE_PI * J / ArchFaces;
                    return FSection{Axis - .5 * Opening * FMath::Cos(Angle), Spring + Rise * FMath::Sin(Angle)};
                };
                const auto A = Profile(I), B = Profile(I + 1);
                WallSection(A, B);
                const FVector OuterA(100. * Edge + Side * 26. * Scale, 100. * A.Y, A.Bottom);
                const FVector OuterB(100. * Edge + Side * 26. * Scale, 100. * B.Y, B.Bottom);
                const FVector Recess(-Side * 38. * Scale, 0., 0.);
                const FVector Points[] = {OuterA, OuterB, OuterB + Recess, OuterA + Recess};
                Stone.Face(Points, true);
            }
        }
    }
    return MoveTemp(Stone.Mesh);
}

UE::Geometry::FDynamicMesh3 FMergonFortress::BuildRiver(const UE::Geometry::FDynamicMesh3& Ground) const
{
    FMergonSurfaceMesh Water;
    Water.Mesh.Attributes()->EnableMaterialID();
    for (int32 Face : Ground.TriangleIndicesItr())
    {
        FVector A, B, C;
        Ground.GetTriVertices(Face, A, B, C);
        if (FMath::Min3(A.Z, B.Z, C.Z) >= RiverCm)
            continue;
        const FVector Triangle[] = {A, B, C};
        // Clip the water to the river bed even where a dry ditch cuts across it.
        const double Bed[] = {RiverHeightCm(FVector2D(A.X, A.Y)), RiverHeightCm(FVector2D(B.X, B.Y)),
            RiverHeightCm(FVector2D(C.X, C.Y))};
        TArray<FVector, TInlineAllocator<4>> Points;
        for (int32 I = 0; I < 3; ++I)
        {
            const int32 J = (I + 1) % 3;
            A = Triangle[I];
            B = Triangle[J];
            const bool bWetA = Bed[I] < RiverCm;
            const bool bWetB = Bed[J] < RiverCm;
            if (bWetA)
                Points.Emplace(A.X, A.Y, RiverCm);
            if (bWetA != bWetB)
            {
                const auto Shore = FMath::Lerp(A, B, (RiverCm - Bed[I]) / (Bed[J] - Bed[I]));
                Points.Emplace(Shore.X, Shore.Y, RiverCm);
            }
        }
        if (Points.Num() >= 3)
        {
            FVector2D Center = FVector2D::ZeroVector, Flow(0., 1.);
            for (const auto& Point : Points)
                Center += FVector2D(Point.X, Point.Y);
            RiverHeightCm(Center / Points.Num(), &Flow);
            constexpr double Straight = .92388;
            Water.Face(Points, false, Flow.Y > Straight ? 0 : Flow.X > Straight ? 2 : 1);
        }
    }
    return MoveTemp(Water.Mesh);
}

UE::Geometry::FDynamicMesh3 FMergonFortress::BuildGround(FVector2D HalfExtent) const
{
    using namespace UE::Geometry;
    FDynamicMesh3 Mesh;
    Mesh.EnableAttributes();
    Mesh.Attributes()->EnableMaterialID();
    auto* Materials = Mesh.Attributes()->GetMaterialID();
    auto* Normals = Mesh.Attributes()->PrimaryNormals();
    auto* UVs = Mesh.Attributes()->PrimaryUV();
    FBox2D ReliefBounds = RiverBounds;
    for (const auto& Ravine : Ravines)
        for (const auto& Section : Ravine.Sections)
        {
            ReliefBounds += 100. * FVector2D(Ravine.Point(Section.Along, Section.NearCrest));
            ReliefBounds += 100. * FVector2D(Ravine.Point(Section.Along, Section.FarCrest));
        }
    const auto Axis = [&](double Half, double Min, double Max)
    {
        TArray<double> Positions{-Half};
        const auto SampleTo = [&](double End, double Pitch)
        {
            const double Start = Positions.Last();
            const int32 Steps = FMath::CeilToInt((End - Start) / Pitch);
            for (int32 I = 1; I <= Steps; ++I)
                Positions.Add(FMath::Lerp(Start, End, double(I) / Steps));
        };
        SampleTo(FMath::Clamp(Min - 180., -Half, Half), 380.);
        SampleTo(FMath::Clamp(Max + 180., -Half, Half), 57.);
        SampleTo(Half, 380.);
        return Positions;
    };
    const auto X = Axis(HalfExtent.X, ReliefBounds.Min.X, ReliefBounds.Max.X);
    const auto Y = Axis(HalfExtent.Y, ReliefBounds.Min.Y, ReliefBounds.Max.Y);
    const auto Height = [this](double X, double Y) { return GroundHeightCm({X, Y}); };
    for (double Py : Y)
        for (double Px : X)
        {
            const double Z = Height(Px, Py);
            const double SlopeX = (Height(Px + 25., Py) - Height(Px - 25., Py)) / 50.;
            const double SlopeY = (Height(Px, Py + 25.) - Height(Px, Py - 25.)) / 50.;
            Mesh.AppendVertex({Px, Py, Z});
            Normals->AppendElement(FVector3f(FVector(-SlopeX, -SlopeY, 1.).GetSafeNormal()));
            UVs->AppendElement(FVector2f(Px / 1000., Py / 1000.));
        }
    const auto AddTriangle = [&](int32 A, int32 B, int32 C)
    {
        using G = EMergonFortGround;
        const int32 Face = Mesh.AppendTriangle(A, C, B);
        const FVector P = Mesh.GetVertex(A), Q = Mesh.GetVertex(B), R = Mesh.GetVertex(C);
        const FVector Center = (P + Q + R) / 3.;
        const float Trace = FMath::PerlinNoise2D(FVector2D(Center.X, Center.Y) / 215.);
        const double Vein = FMath::Sin(Center.Z / 66. + Center.X / 422. - Center.Y / 531. + 1.2 * Trace);
        const double Up = FVector::CrossProduct(Q - P, R - P).GetSafeNormal().Z;
        G Tone = G::Meadow;
        if (Center.Z < -30. || Up < .85)
            Tone = Center.Z > -107. && Up > .62 ? G::Turf :
                Up > .91 ? G::Scree : Vein < -.43 ? G::Shale : G::Limestone;
        Materials->SetValue(Face, int32(Tone));
        Normals->SetTriangle(Face, {A, C, B});
        UVs->SetTriangle(Face, {A, C, B});
    };
    for (int32 Row = 0; Row + 1 < Y.Num(); ++Row)
        for (int32 Column = 0; Column + 1 < X.Num(); ++Column)
        {
            const int32 A = Row * X.Num() + Column;
            const int32 C = A + X.Num();
            if ((Row + Column) % 2 == 0)
            {
                AddTriangle(A, A + 1, C + 1);
                AddTriangle(A, C + 1, C);
            }
            else
            {
                AddTriangle(A, A + 1, C);
                AddTriangle(A + 1, C + 1, C);
            }
        }
    return Mesh;
}

#define LOCTEXT_NAMESPACE "RegimentMergon"

namespace
{
using Feature = battle::TerrainFeature;
using Kind = EMissionIndividualKind;
using Structure = EMergonStructure;

const FGuid TimeCup(0xEAA66B67, 0xD97D4A56, 0x82CEB349, 0x6E834E6F);
const FGuid GoldenLion(0x18627BCD, 0x68974E3C, 0xA25685F0, 0x263244F1);
const FGuid MageCouncil(0x32F313E6, 0x763B4F84, 0xB9AA7FE7, 0xFD806F59);
const FGuid BloodScorpion(0xB853FB46, 0x360E4562, 0x8B0CD063, 0xD14642CB);

constexpr battle::Vec3 CupClearing{68.f, -40.f, 0.f};
constexpr battle::Vec3 ReliefPoint{74.f, 34.f, 0.f};
constexpr battle::Vec3 LegionCamp{68.f, 2.f, 0.f};
constexpr battle::MarchField UmbrelstadtField{158, 104};

FMergonTerrainPiece Patch(Feature Type, float X0, float Y0, float X1, float Y1)
{
    return {{X0, Y0, X1, Y1, false, Type}};
}

FMergonTerrainPiece Barrier(Structure Type, float X0, float Y0, float X1, float Y1)
{
    return {{X0, Y0, X1, Y1, true, Feature::Barrier}, Type};
}

void BlockRavines(FMergonLayout& Layout, const FMergonFortress& Fort)
{
    using Kit = FMergonFortress;
    const auto BlockRun = [&](const FMergonRavine& Ravine, float Start, float End)
    {
        const int32 Count = FMath::CeilToInt((End - Start) / 1.15f);
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const auto A = Ravine.Profile(FMath::Lerp(Start, End, float(Index) / Count));
            const auto B = Ravine.Profile(FMath::Lerp(Start, End, float(Index + 1) / Count));
            if (FMath::Max(A.Depth, B.Depth) < .32f)
                continue;
            // The crest is ragged. Keep each blocker within a step of the actual drop.
            const auto Min = Ravine.Point(A.Along, FMath::Min(A.NearCrest, B.NearCrest) + .13f);
            const auto Max = Ravine.Point(B.Along, FMath::Max(A.FarCrest, B.FarCrest) - .13f);
            Layout.Pieces.Add(Patch(Feature::Barrier, Min.X, Min.Y, Max.X, Max.Y));
        }
    };
    for (int32 Index = 0; Index < Fort.Ravines.Num(); ++Index)
    {
        const auto& Ravine = Fort.Ravines[Index];
        const float Start = Ravine.Sections[0].Along;
        const float End = Ravine.Sections.Last().Along;
        if (Index == 1)
        {
            const float GateY = Fort.LowerGate.Y;
            const float HalfDeck = .5 * Kit::GateClearWidth * Kit::Scale;
            BlockRun(Ravine, Start, GateY - HalfDeck);
            BlockRun(Ravine, GateY + HalfDeck, End);
        }
        else
            BlockRun(Ravine, Start, End);
    }

    const FVector2D Half(UmbrelstadtField.HalfWidth(), UmbrelstadtField.HalfHeight());
    const auto Write = [&](Feature Type, FVector2D Min, FVector2D Max)
    {
        Min = FVector2D::Max(Min, -Half);
        Max = FVector2D::Min(Max, Half);
        if (Min.X + .001 < Max.X && Min.Y + .001 < Max.Y)
            Layout.Pieces.Add(Patch(Type, Min.X, Min.Y, Max.X, Max.Y));
    };
    const auto RiverStrip = [&](Feature Type, const FBox2D& Strip)
    {
        // The channel meets the west bridge on its north–south reach and the
        // stair deck on its west–east reach. Only the decks are walkable here.
        constexpr double HalfBridge = .5 * Kit::BridgeWidth * Kit::Scale;
        constexpr double RampWest = Kit::BattlefieldX(Kit::RampWest), RampEast = Kit::BattlefieldX(Kit::RampEast);
        if (Strip.Max.X < Fort.WestGatehouse.X + Kit::GateFace * Kit::Scale &&
            Strip.Min.Y < HalfBridge && Strip.Max.Y > -HalfBridge)
        {
            Write(Type, Strip.Min, {Strip.Max.X, -HalfBridge});
            Write(Type, {Strip.Min.X, HalfBridge}, Strip.Max);
        }
        else if (Strip.Max.X > RampWest && Strip.Min.X < RampEast)
        {
            Write(Type, Strip.Min, {RampWest, Strip.Max.Y});
            Write(Type, {RampEast, Strip.Min.Y}, Strip.Max);
        }
        else
            Write(Type, Strip.Min, Strip.Max);
    };
    for (int32 Index = 1; Index < Fort.River.Num(); ++Index)
    {
        FBox2D Banks(ForceInit), Water(ForceInit);
        for (int32 End : {Index - 1, Index})
        {
            const auto& Section = Fort.River[End];
            const auto Flow = Fort.RiverDirection(End);
            const FVector2D Normal(Flow.Y, -Flow.X);
            Banks += Section.Center - (Section.RightBank - .13) * Normal;
            Banks += Section.Center + (Section.LeftBank - .13) * Normal;
            Water += Section.Center - FMath::Lerp(Section.BedWidth, Section.RightBank, .28) * Normal;
            Water += Section.Center + FMath::Lerp(Section.BedWidth, Section.LeftBank, .28) * Normal;
        }
        RiverStrip(Feature::Barrier, Banks);
        RiverStrip(Feature::River, Water);
    }
}

void ScaleFortressPlan(FMergonLayout& Layout, FMergonFortress& Fort)
{
    using Kit = FMergonFortress;
    const auto Position = [](FVector2D At) { return FVector2D(Kit::BattlefieldX(At.X), At.Y * Kit::Scale); };
    for (auto& Module : Fort.Modules)
    {
        Module.Center = FVector2f(Position(FVector2D(Module.Center)));
        Module.Length *= Kit::Scale;
        if (Module.BaseCm >= 0.) // Below-zero walls derive their base from the walking surface.
            Module.BaseCm *= Kit::Scale;
    }
    for (auto& Piece : Layout.Pieces)
    {
        auto& Area = Piece.Area;
        Area.min_x = Kit::BattlefieldX(Area.min_x);
        Area.max_x = Kit::BattlefieldX(Area.max_x);
        Area.min_y *= Kit::Scale;
        Area.max_y *= Kit::Scale;
    }
    for (auto& Arch : Fort.RiverCrossings)
    {
        Arch.Center = Position(Arch.Center);
        Arch.Span *= Kit::Scale;
        Arch.Depth *= Kit::Scale;
        Arch.BaseCm *= Kit::Scale;
        Arch.TopCm *= Kit::Scale;
    }
    for (auto& Band : Fort.Paving)
    {
        Band.Start = Kit::BattlefieldAxis(Band.Start, Band.bAlongX);
        Band.End = Kit::BattlefieldAxis(Band.End, Band.bAlongX);
        const auto Across = [&](FVector2D Edges)
        {
            return FVector2D(Kit::BattlefieldAxis(Edges.X, !Band.bAlongX), Kit::BattlefieldAxis(Edges.Y, !Band.bAlongX));
        };
        Band.EdgesAtStart = Across(Band.EdgesAtStart);
        Band.EdgesAtEnd = Across(Band.EdgesAtEnd);
        Band.StartCm *= Kit::Scale;
        Band.EndCm *= Kit::Scale;
    }
    for (auto& Ravine : Fort.Ravines)
        for (auto& Section : Ravine.Sections)
        {
            Section.Along = Kit::BattlefieldAxis(Section.Along, Ravine.bAlongX);
            Section.NearCrest = Kit::BattlefieldAxis(Section.NearCrest, !Ravine.bAlongX);
            Section.FarCrest = Kit::BattlefieldAxis(Section.FarCrest, !Ravine.bAlongX);
        }
    Fort.LowerGate = FVector2f(Position(FVector2D(Fort.LowerGate)));
    Fort.Bounds = FBox2f(FVector2f(Position(FVector2D(Fort.Bounds.Min))), FVector2f(Position(FVector2D(Fort.Bounds.Max))));
}

FMergonLayout Umbrelstadt()
{
    using Module = EMergonFortModule;
    using Kit = FMergonFortress;
    FMergonLayout Layout;
    auto& Fort = Layout.Fortress.Emplace();
    // The supplied plan has X right and Y down. Coordinates below are battlefield metres.
    const FVector2f WestNorth(24.f, -5.f), WestSouth(24.f, 5.f);
    const FVector2f RoundWest(40.f, -3.6f), RoundEast(51.f, -3.6f);
    const FVector2f MiddleWest(40.f, 13.5f), MiddleEast(51.f, 13.5f);
    const FVector2f LowerNorth(37.5f, 25.5f), LowerSouth(39.f, 35.5f);
    const FVector2f PlatformWest(28.75f, 12.5f), PlatformEast(50.f, 33.f);
    Fort.WestGate = {WestNorth.X - 1.75f, 0.f};
    // Keep the opening deployment tied to the original axis. The larger gatehouse
    // sits forward of the square towers so their masonry and crowns remain distinct.
    const FVector2f Gate(Kit::WestGatehouseX, Fort.WestGate.Y);
    Fort.WestGatehouse = Gate;
    Fort.LowerGate = {LowerSouth.X, .5f * (LowerSouth.Y + LowerNorth.Y)};
    Layout.Landmark = battle::Vec3{Gate.X, Gate.Y, 0.f};

    const auto Block = [&](FVector2f Center, FVector2f Half)
    {
        const auto Min = Center - Half;
        const auto Max = Center + Half;
        Layout.Pieces.Add(Barrier(Structure::None, Min.X, Min.Y, Max.X, Max.Y));
        Fort.Bounds += Min;
        Fort.Bounds += Max;
    };
    const auto AddSquare = [&](Module Kind, FVector2f Center, double Base, float Yaw = 0.f)
    {
        Fort.Modules.Add({Kind, Center, Kit::Cell, Yaw, Base});
        Block(Center, FVector2f(.5f * Kit::Cell));
    };
    const auto AddPlatform = [&](FVector2f Center, double Deck)
    {
        Fort.Modules.Add({Module::Platform, Center, 2.f * Kit::Cell, 0.f, Deck});
        // Keep the four original blocking cells for the battle's navigation plan.
        for (float Y : {-1.f, 1.f})
            for (float X : {-1.f, 1.f})
                Block(Center + .5f * Kit::Cell * FVector2f(X, Y), FVector2f(.5f * Kit::Cell));
    };
    const auto AddRound = [&](FVector2f Center, double Base)
    {
        Fort.Modules.Add({Module::RoundTower, Center, Kit::Cell, 0.f, Base});
        // BattleCore takes rectangles. Short strips inscribe the round drum instead of blocking its corners.
        constexpr int32 Strips = 9;
        constexpr float HalfStrip = Kit::RoundRadius / Strips;
        for (int32 Index = -Strips / 2; Index <= Strips / 2; ++Index)
        {
            const float Y = 2.f * Index * HalfStrip;
            const float EdgeY = FMath::Abs(Y) + .75f * HalfStrip;
            const float X = FMath::Sqrt(FMath::Square(Kit::RoundRadius) - FMath::Square(EdgeY));
            Block(Center + FVector2f(0.f, Y), FVector2f(X, HalfStrip));
        }
    };
    const auto AddWall = [&](FVector2f From, FVector2f To, double Base = -1., int32 RiverCrossing = INDEX_NONE)
    {
        const auto Run = To - From;
        const float Length = Run.Size();
        Fort.Modules.Add({Module::Wall, .5f * (From + To), Length,
            FMath::RadiansToDegrees(FMath::Atan2(Run.Y, Run.X)), Base, RiverCrossing});
        // Only the northwestern run is diagonal. Subdivide it to keep its blocking boundary fitted.
        const int32 Count = (Run.X == 0.f || Run.Y == 0.f) ? 1 : FMath::CeilToInt(Length / 1.5f);
        const auto Step = Run / float(Count);
        const auto Normal = FVector2f(-Run.Y, Run.X) * (.5f * Kit::WallWidth / Length);
        const FVector2f Half(.5f * FMath::Abs(Step.X) + FMath::Abs(Normal.X),
            .5f * FMath::Abs(Step.Y) + FMath::Abs(Normal.Y));
        for (int32 Index = 0; Index < Count; ++Index)
            Block(From + (Index + .5f) * Step, Half);
    };
    const auto Road = [&](FVector2f Min, FVector2f Max)
    {
        Layout.Pieces.Add(Patch(Feature::Road, Min.X, Min.Y, Max.X, Max.Y));
    };
    const auto AddArch = [&](FVector2f Center, float Span, bool bAlongX)
    {
        Fort.Modules.Add({Module::Arch, Center, Span, bAlongX ? 0.f : 90.f, Kit::UpperCourtCm});
        const float Clear = .5f * Kit::ArchClearWidth * Span / Kit::Cell;
        const float PierHalf = .5f * (.5f * Span - Clear);
        const auto Along = bAlongX ? FVector2f(1.f, 0.f) : FVector2f(0.f, 1.f);
        const FVector2f Across(Along.Y, Along.X);
        const auto Pier = PierHalf * Along + .5f * Kit::ArchDepth * Across;
        Block(Center - (Clear + PierHalf) * Along, Pier);
        Block(Center + (Clear + PierHalf) * Along, Pier);
        const auto RoadHalf = Clear * Along + .5f * Kit::ArchDepth * Across;
        Road(Center - RoadHalf, Center + RoadHalf);
    };

    AddSquare(Module::TowerEnd, WestNorth, 550.);
    AddSquare(Module::Tower, WestSouth, 550.);
    AddSquare(Module::TowerTee, MiddleWest, Kit::UpperCourtCm);
    AddSquare(Module::TowerStraight, MiddleEast, Kit::UpperCourtCm, 90.f);
    AddSquare(Module::Tower, LowerNorth, 370.);
    AddSquare(Module::TowerEnd, LowerSouth, 240.);
    AddPlatform(PlatformWest, 1363.);
    AddPlatform(PlatformEast, 1130.);
    AddRound(RoundWest, Kit::UpperCourtCm);
    AddRound(RoundEast, Kit::UpperCourtCm + 75.);

    // From/To also orient the outward crenels (+Y in the imported wall mesh).
    constexpr float Seam = .08f;
    constexpr float HalfCell = .5f * Kit::Cell;
    const auto NorthWestAxis = (RoundWest - WestNorth).GetSafeNormal();
    AddWall(RoundWest - (Kit::RoundRadius - Seam) * NorthWestAxis,
        WestNorth + (HalfCell - Seam) * NorthWestAxis);
    AddWall({RoundEast.X - Kit::RoundRadius + Seam, RoundEast.Y},
        {RoundWest.X + Kit::RoundRadius - Seam, RoundWest.Y});
    AddWall({MiddleEast.X, MiddleEast.Y - HalfCell + Seam},
        {RoundEast.X, RoundEast.Y + Kit::RoundRadius - Seam});
    AddWall({MiddleWest.X - HalfCell + Seam, MiddleWest.Y},
        {PlatformWest.X + Kit::Cell - Seam, MiddleWest.Y});

    const FVector2f InnerWest(MiddleWest.X, 5.25f), InnerEast(.5f * (MiddleWest.X + MiddleEast.X), MiddleWest.Y);
    constexpr float InnerWestSpan = 5.f, InnerEastSpan = 5.f;
    AddWall({RoundWest.X, RoundWest.Y + Kit::RoundRadius - Seam},
        {InnerWest.X, InnerWest.Y - .5f * InnerWestSpan + Seam});
    AddWall({InnerWest.X, InnerWest.Y + .5f * InnerWestSpan - Seam},
        {MiddleWest.X, MiddleWest.Y - HalfCell + Seam});
    AddWall({MiddleWest.X + HalfCell - Seam, MiddleWest.Y},
        {InnerEast.X - .5f * InnerEastSpan + Seam, InnerEast.Y});
    AddWall({InnerEast.X + .5f * InnerEastSpan - Seam, InnerEast.Y},
        {MiddleEast.X - HalfCell + Seam, MiddleEast.Y});

    const float LowerWallX = .5f * (MiddleWest.X + LowerNorth.X);
    constexpr double WaterlineY = 20.0;
    constexpr double RiverSpan = 5.8;
    constexpr double ArchBase = -765.;
    constexpr double ArchCrown = 182.;
    const int32 WestRiverArch = Fort.RiverCrossings.Add({{LowerWallX, WaterlineY}, RiverSpan, 1.94, ArchBase, ArchCrown});
    const int32 EastRiverArch = Fort.RiverCrossings.Add({{MiddleEast.X, WaterlineY}, RiverSpan, 1.94, ArchBase, ArchCrown});
    Fort.StairRiverCrossing = Fort.RiverCrossings.Add({{.5 * (Kit::RampWest + Kit::RampEast), WaterlineY},
        RiverSpan, Kit::RampEast - Kit::RampWest + .65, ArchBase, ArchCrown});
    AddWall({LowerWallX, MiddleWest.Y + HalfCell - Seam},
        {LowerWallX, LowerNorth.Y - HalfCell + Seam}, -1., WestRiverArch);
    AddWall({MiddleEast.X, PlatformEast.Y - Kit::Cell + Seam},
        {MiddleEast.X, MiddleEast.Y + HalfCell - Seam}, -1., EastRiverArch);
    AddWall({LowerSouth.X + HalfCell - Seam, LowerSouth.Y},
        {PlatformEast.X - Kit::Cell + Seam, LowerSouth.Y});

    AddArch(InnerWest, InnerWestSpan, false);
    AddArch(InnerEast, InnerEastSpan, true);
    Fort.Modules.Add({Module::GateTower, Gate, Kit::Cell, 90.f});
    Fort.Modules.Add({Module::LowerGateTower, Fort.LowerGate, Kit::Cell, 90.f});
    const float HalfClear = .5f * Kit::GateClearWidth;
    const float HalfGate = HalfCell * Kit::GateWidthScale;
    for (float Side : {-1.f, 1.f})
    {
        Block(Gate + FVector2f(0.f, Side * .5f * (HalfClear + HalfGate)),
            {Kit::GateFace, .5f * (HalfGate - HalfClear)});
        Block(Fort.LowerGate + FVector2f(0.f, Side * .5f * (HalfClear + HalfGate)),
            {Kit::GateFace, .5f * (HalfGate - HalfClear)});
        AddWall({Gate.X + 1.05f, Gate.Y + Side * (HalfGate - .22f)},
            {WestNorth.X - HalfCell + Seam, Gate.Y + Side * 3.45f}, 0.);
    }

    const float BridgeEnd = Gate.X - Kit::GateFace;
    const float HalfBridge = .5f * Kit::BridgeWidth;
    const float FixedBridgeEnd = Gate.X - Kit::DrawbridgeTip;
    const float FixedLength = FixedBridgeEnd - Kit::BridgeStart;
    Fort.Modules.Add({Module::WoodenBridge, {.5f * (Kit::BridgeStart + FixedBridgeEnd), Gate.Y}, FixedLength});
    Fort.Bounds += FVector2f(Kit::BridgeStart, Gate.Y);
    Road({Kit::BridgeStart - 66.f, Gate.Y - HalfBridge}, {Kit::BridgeStart, Gate.Y + HalfBridge});
    Road({BridgeEnd, Gate.Y - HalfClear}, {Fort.WestGate.X + 1.f, Gate.Y + HalfClear});
    Layout.Pieces.Add(Patch(Feature::Bridge, Kit::BridgeStart, Gate.Y - HalfBridge, BridgeEnd, Gate.Y + HalfBridge));
    const float LowerBridgeStart = Fort.LowerGate.X - Kit::DrawbridgeTip;
    const float LowerBridgeEnd = Fort.LowerGate.X - Kit::GateFace;
    const auto Lower = Fort.LowerGate;
    Road({-8.5f, Lower.Y - 1.2f}, {LowerBridgeStart, Lower.Y + 1.2f});
    Road({LowerBridgeEnd, Lower.Y - HalfClear}, {Lower.X + Kit::GateFace, Lower.Y + HalfClear});
    Layout.Pieces.Add(Patch(Feature::Bridge, LowerBridgeStart, Lower.Y - HalfClear, LowerBridgeEnd, Lower.Y + HalfClear));

    // Keep the 2.4-metre route through both arches. The sides of the raised southern
    // bridge are retaining edges while its 9.2-metre deck is open to manoeuvre.
    Block({39.55f, 21.75f}, {1.15f, 7.4f});
    Block({50.35f, 21.75f}, {.45f, 7.4f});
    const double WestInside = Gate.X + Kit::GateFace;
    const double LowInside = Lower.X - Kit::GateFace;
    constexpr double WestBendCm = 915.;
    constexpr double SouthUpperLandingCm = 690.;
    constexpr double SouthLowerLandingCm = 270.;
    Fort.Paving = {
        {true, WestInside, 27.2, {-1.35, 1.35}, {-5.6, 7.5}, Kit::DeckCm, Kit::IntermediateCourtCm},
        {true, 27.2, 29.8, {-5.6, 7.5}, {-5.4, 7.5}, Kit::IntermediateCourtCm, Kit::IntermediateCourtCm},
        {true, 29.8, 33.75, {-5.4, 7.5}, {-5.1, 7.5}, Kit::IntermediateCourtCm, WestBendCm},
        {true, 33.75, 39.05, {-5.1, 13.65}, {-4.6, 13.65}, WestBendCm, Kit::UpperCourtCm},
        {true, 39.05, 39.3, {-4.6, 13.65}, {-4.4, 13.65}, Kit::UpperCourtCm, Kit::UpperCourtCm},
        {true, 39.3, 51.8, {-4.4, Kit::RampTop}, {-4.4, Kit::RampTop}, Kit::UpperCourtCm, Kit::UpperCourtCm},
        {false, Kit::RampTop, 19.35, {Kit::RampWest, Kit::RampEast}, {Kit::RampWest, Kit::RampEast}, Kit::UpperCourtCm, SouthUpperLandingCm},
        {false, 19.35, 20., {Kit::RampWest, Kit::RampEast}, {Kit::RampWest, Kit::RampEast}, SouthUpperLandingCm, SouthUpperLandingCm},
        {false, 20., 24.8, {Kit::RampWest, Kit::RampEast}, {Kit::RampWest, Kit::RampEast}, SouthUpperLandingCm, SouthLowerLandingCm},
        {false, 24.8, 25.5, {Kit::RampWest, Kit::RampEast}, {Kit::RampWest, Kit::RampEast}, SouthLowerLandingCm, SouthLowerLandingCm},
        {false, 25.5, Kit::RampFoot, {Kit::RampWest, Kit::RampEast}, {Kit::RampWest, Kit::RampEast}, SouthLowerLandingCm, Kit::DeckCm},
        {false, Kit::RampFoot, 35.6, {LowInside, 50.0}, {38.85, 50.0}, Kit::DeckCm, Kit::DeckCm}
    };

    // The west gorge turns south of the composite tower and follows the same
    // axis through all three stone spans before bending towards the east edge.
    FMergonRiverSection Course[] = {
        {{8.5, -112.}, 4.2, 4.4, 1.55, 6.90}, {{11., -85.}, 4.7, 4.4, 1.60, 6.90},
        {{15., -63.}, 4.1, 4.9, 1.55, 6.90}, {{16., -51.5}, 4.5, 4.9, 1.65, 6.85},
        {{15.9, -31.}, 4.7, 5.4, 1.70, 6.80}, {{16.4, -17.}, 5.2, 4.25, 1.70, 6.90},
        {{15.7, -9.}, 5.1, 5.9, 1.65, 6.80}, {{14.15, 0.}, 6.50, BridgeEnd - .36 - 14.15, 1.50, 6.75},
        {{14.3, 4.}, 5.25, 3.15, 1.60, 6.90}, {{15.7, 9.}, 5.15, 5.30, 1.82, 6.86},
        {{21., 16.}, 4.9, 4.30, 1.82, 7.00}, {{29.5, 19.3}, 4.5, 4.10, 1.70, 6.95},
        {{35.6, WaterlineY}, 3.55, 3.55, 1.35, 7.00}, {{38.75, WaterlineY}, 3.10, 2.95, 1.34, 7.08},
        {{53.1, WaterlineY}, 3.25, 3.20, 1.38, 7.05}, {{58., 20.35}, 3.85, 3.98, 1.80, 7.05},
        {{65., 21.75}, 4.15, 4.25, 1.75, 6.90}, {{72., 24.15}, 4.50, 4.32, 1.85, 6.90},
        {{79., 27.3}, 4.25, 4.55, 1.80, 6.90}, {{93., 34.45}, 4.55, 4.95, 1.90, 6.95},
        {{113., 48.}, 5.30, 4.90, 2.10, 7.12}, {{143., 70.}, 5.8, 5.7, 2.4, 7.18}
    };
    // The lower gate crosses a separate ditch that bends around the outer walls.
    Fort.Ravines = {
        {true, {{15.f, -14.5f, -11.5f, 0.f}, {19.f, -16.2f, -9.4f, 3.8f},
            {24.f, -15.8f, -7.95f, 5.f}, {29.f, -14.3f, -7.5f, 4.6f},
            {34.f, -15.6f, -7.35f, 4.8f}, {40.f, -14.9f, -6.8f, 4.7f}, {46.f, -14.8f, -6.95f, 4.9f},
            {51.f, -15.2f, -6.9f, 4.1f}, {56.f, -13.75f, -7.6f, 2.1f}, {60.f, -11.4f, -9.f, 0.f}}},
        {false, {{18.5f, 33.2f, 37.5f, 0.f}, {22.0f, 32.3f, 36.3f, 3.5f},
            {26.5f, 32.2f, 36.7f, 5.4f}, {28.9f, LowerBridgeStart + .02f, LowerBridgeEnd - .08f, 5.15f},
            {32.1f, LowerBridgeStart + .02f, LowerBridgeEnd - .08f, 5.15f},
            {34.4f, 32.6f, 36.65f, 5.4f}, {37.3f, 33.55f, 37.85f, 5.15f},
            {41.0f, 35.1f, 40.1f, 4.0f}, {44.3f, 38.f, 41.f, 0.f}}},
        {true, {{34.1f, 37.f, 41.5f, 0.f}, {38.f, 37.2f, 43.1f, 5.0f},
            {43.f, 37.75f, 42.8f, 5.45f}, {50.f, 38.3f, 43.8f, 5.8f},
            {55.f, 37.0f, 43.6f, 5.2f}, {60.f, 39.f, 42.0f, 0.f}}},
        {false, {{12.f, 54.2f, 58.2f, 0.f}, {17.f, 54.7f, 59.4f, 4.1f},
            {22.f, 54.6f, 59.6f, 5.25f}, {28.f, 55.0f, 60.1f, 5.0f},
            {34.f, 55.1f, 60.5f, 5.7f}, {39.f, 54.5f, 59.6f, 5.15f},
            {43.7f, 55.f, 58.f, 0.f}}}
    };
    ScaleFortressPlan(Layout, Fort);
    for (auto& Section : Course)
    {
        // Fit the approaches to the bridges and blend back into the outer field's river course.
        const FVector2D At = Section.Center;
        const double OuterReach = FMath::Max(FMath::SmoothStep(58., 79., At.X), FMath::SmoothStep(17., 63., -At.Y));
        const double WidthScale = FMath::Lerp(Kit::Scale, 1., OuterReach);
        Section.Center = FMath::Lerp(FVector2D(Kit::BattlefieldX(At.X), At.Y * Kit::Scale), At, OuterReach);
        Section.LeftBank *= WidthScale;
        Section.RightBank *= WidthScale;
        Section.BedWidth *= WidthScale;
    }
    Fort.SetRiverCourse(Course);
    BlockRavines(Layout, Fort);
    return Layout;
}

void Place(FMissionPreset& Preset, int32 Team, int32 Slot, FMissionRosterEntry Entry,
    float X, float Y, int32 Group, int32 Files = 0)
{
    Entry.Group = Group;
    Entry.FormationFiles = Files;
    Entry.StartX = X;
    Entry.StartY = Y;
    Preset.Roster[MissionRosterIndex(Team, Slot)] = MoveTemp(Entry);
}

void SetIndividual(FMissionPreset& Preset, int32 Team, int32 Slot, Kind Role, float X, float Y)
{
    Preset.Individuals[Team][Slot] = {Role, false, X, Y};
}

void SetBreakthrough(FMissionPreset& Preset, battle::Vec3 Target, float Radius, int32 Group, int32 Required)
{
    Preset.Objective.Goal = EMissionGoal::Breakthrough;
    Preset.Objective.RequiredRegiments = Required;
    Preset.Objective.Breakthrough = FMissionBreakthrough{Target.x, Target.y, Radius, Group};
}

FMissionRosterEntry Infantry(FMissionRosterEntry Entry, const TCHAR* Profile)
{
    Entry.InfantryProfile = Profile;
    return Entry;
}

FMissionRosterEntry Cavalry(int32 Mounted, const TCHAR* Profile)
{
    FMissionRosterEntry Entry{0, 0};
    Entry.bCavalry = true;
    Entry.Mounted = Mounted;
    Entry.MountedProfile = Profile;
    return Entry;
}

void MakeFirstEncounter(FMissionPreset& Preset)
{
    Preset.HistoricalIdentity.Invalidate();
    Preset.Era.OrangeFaction = TEXT("elves");
    Preset.Field = {144, 106};
    Preset.Objective.TimeLimitSeconds = 270;

    // A four-file column on the road, with an escort on either shoulder.
    const auto March = [&](int32 Slot, FMissionRosterEntry Entry, float X, float Y, int32 Group)
    {
        Place(Preset, 0, Slot, MoveTemp(Entry), X, Y, Group, 4);
    };
    March(0, {20, 0, 14}, -12.f, 0.f, 2);
    March(1, {0, 22}, -27.f, 0.f, 2);
    March(2, {24, 0, 8}, -42.f, 0.f, 2);
    March(3, {12, 0, 20}, -57.f, 0.f, 2);
    for (int32 Wing = 0; Wing < 2; ++Wing)
    {
        const int32 Slot = 4 + 3 * Wing;
        const int32 Group = Wing == 0 ? 1 : 3;
        const float Y = Wing == 0 ? -10.f : 10.f;
        March(Slot, {13, 0, 19}, -12.f, Y, Group);
        March(Slot + 1, {0, 23}, -31.f, Y, Group);
        March(Slot + 2, {21, 0, 10}, -50.f, Y, Group);
    }

    // Scouts pin the vanguard. The flanks close successively from front to rear.
    const auto Ambush = [&](int32 Slot, FMissionRosterEntry Entry, float X, float Y, int32 Group, int32 Arrival)
    {
        Entry.ArrivalSeconds = Arrival;
        Place(Preset, 1, Slot, MoveTemp(Entry), X, Y, Group);
    };
    Ambush(0, {0, 16, 22}, 14.f, -31.f, 1, 11);
    Ambush(1, {23, 0, 18}, 57.f, 0.f, 2, 12);
    Ambush(2, {0, 17, 21}, 14.f, 31.f, 3, 13);
    Ambush(3, {0, 24}, 24.f, 0.f, 2, 0);
    Ambush(4, {19, 0, 20}, 41.f, -11.f, 2, 0);
    Ambush(5, {19, 0, 20}, 41.f, 11.f, 2, 0);
    for (int32 Rank = 0; Rank < 3; ++Rank)
    {
        const float X = 2.f - 12.f * Rank;
        Ambush(6 + 2 * Rank, {0, 18, 19}, X, -31.f, 1, 15 + 3 * Rank);
        Ambush(7 + 2 * Rank, {0, 19, 18}, X, 31.f, 3, 16 + 3 * Rank);
    }

    SetIndividual(Preset, 0, 0, Kind::Hero, -63.f, 4.f);
    SetIndividual(Preset, 1, 0, Kind::Hero, 30.f, 8.f);
}

void MakeTimeCup(FMissionPreset& Preset)
{
    Preset.Field = {246, 170};
    Preset.Era.OrangeFaction = TEXT("orcs");
    Preset.Objective.TimeLimitSeconds = 210;
    SetBreakthrough(Preset, CupClearing, 12.f, 1, 1);
    FMissionRosterEntry Escort{0, 27, 6};
    Escort.FactionOverride = TEXT("elves");
    Place(Preset, 0, 0, {24, 0, 18}, -45.f, 0.f, 1, 7);
    Place(Preset, 0, 1, Escort, -59.f, 15.f, 2, 8);
    Place(Preset, 0, 2, {0, 24}, -63.f, -10.f, 3, 7);
    Place(Preset, 0, 3, {0, 0, 42}, -53.f, -30.f, 1, 7);
    Place(Preset, 0, 4, {32, 0, 9}, -73.f, 24.f, 2, 7);
    Place(Preset, 0, 5, Escort, -78.f, -29.f, 3, 7);
    Place(Preset, 0, 6, {34, 0, 8}, -77.f, 1.f, 1, 7);
    Place(Preset, 0, 7, {0, 27}, -89.f, 42.f, 2, 8);
    Place(Preset, 0, 8, Cavalry(20, TEXT("human_light_lances")), -98.f, -15.f, 3, 6);
    Place(Preset, 0, 9, {28, 0, 10}, -105.f, 17.f, 2, 7);

    // Hold the wooded approaches and the flanks without occupying the Cup itself.
    Place(Preset, 1, 0, {37, 0}, 42.f, -24.f, 2, 7);
    Place(Preset, 1, 1, {0, 27}, 61.f, -58.f, 1, 8);
    Place(Preset, 1, 2, {36, 0}, 76.f, -19.f, 3, 7);
    Place(Preset, 1, 3, Cavalry(22, TEXT("orc_cavalry")), 92.f, -58.f, 1, 5);
    Place(Preset, 1, 4, Infantry({45, 0}, TEXT("orc_veteran_swords")), 90.f, -34.f, 1, 8);
    Place(Preset, 1, 5, {0, 31}, 83.f, 13.f, 3, 8);
    Place(Preset, 1, 6, {36, 0}, 37.f, 14.f, 2, 7);
    Place(Preset, 1, 7, {0, 25}, 75.f, 43.f, 3, 8);
    Place(Preset, 1, 8, {38, 0}, 59.f, 8.f, 3, 8);
    Place(Preset, 1, 9, {0, 24}, 26.f, 1.f, 2, 7);
    SetIndividual(Preset, 0, 0, Kind::Hero, -53.f, -7.f);
    SetIndividual(Preset, 1, 0, Kind::Hero, 94.f, -18.f);
    SetIndividual(Preset, 1, 1, Kind::Troll, 51.f, -17.f);
}

void MakeGoldenLion(FMissionPreset& Preset)
{
    const auto& Fort = *RegimentMergon::FindLayout(Preset.Id)->Fortress;
    const float West = Fort.WestGate.X;
    const float Gate = Fort.WestGate.Y;
    Preset.Field = UmbrelstadtField;
    Preset.Objective.TimeLimitSeconds = 360;
    Place(Preset, 0, 0, {26, 0, 16}, West - 60.f, Gate, 2, 8);
    Place(Preset, 0, 1, {0, 23}, West - 70.f, Gate - 12.f, 1, 8);
    Place(Preset, 0, 2, {22, 8, 8}, West - 71.f, Gate + 13.f, 3, 8);
    Place(Preset, 0, 3, {19, 0, 13}, West - 83.f, Gate + 1.f, 2, 7);
    Place(Preset, 1, 0, {36, 0, 12}, West - 22.f, Gate, 2, 7);
    Place(Preset, 1, 1, {0, 0, 37}, West - 31.f, Gate - 12.f, 1, 7);
    Place(Preset, 1, 2, {0, 24}, West - 31.f, Gate + 13.f, 3, 7);
    Place(Preset, 1, 3, {32, 0, 8}, West - 39.f, Gate + 1.f, 2, 7);
    for (int32 Wing = 0; Wing < 2; ++Wing)
    {
        const int32 Slot = 4 + 3 * Wing;
        const int32 Group = Wing == 0 ? 1 : 3;
        const float Side = Wing == 0 ? -1.f : 1.f;
        Place(Preset, 0, Slot, {31, 0, 22}, West - 64.f, Gate + Side * 29.f, Group, 9);
        Place(Preset, 0, Slot + 1, {0, 32}, West - 77.f, Gate + Side * 42.f, Group, 9);
        Place(Preset, 0, Slot + 2, {19, 0, 31}, West - 89.f, Gate + Side * 28.f, Group, 9);
        Place(Preset, 1, Slot, {30, 0, 24}, West - 21.f, Gate + Side * 29.f, Group, 9);
        Place(Preset, 1, Slot + 1, {0, 33}, West - 34.f, Gate + Side * 42.f, Group, 9);
        Place(Preset, 1, Slot + 2, {39, 0, 14}, West - 45.f, Gate + Side * 29.f, Group, 9);
    }
    SetIndividual(Preset, 0, 0, Kind::Hero, West - 65.f, Gate + 7.f);
    SetIndividual(Preset, 1, 0, Kind::Grave, West - 26.f, Gate + 7.f);
}

void MakeMageCouncil(FMissionPreset& Preset)
{
    Preset.Field = {258, 182};
    Preset.Objective.TimeLimitSeconds = 240;
    SetBreakthrough(Preset, ReliefPoint, 15.f, 3, 2);
    Place(Preset, 0, 0, {32, 0, 12}, -53.f, 27.f, 3, 8);
    Place(Preset, 0, 1, {0, 12, 30}, -71.f, 43.f, 3, 8);
    // Keep the cut-off crossbows apart from the relief objective and the two advance regiments.
    Place(Preset, 0, 2, Infantry({0, 29}, TEXT("human_crossbows")), ReliefPoint.x + 18.f, ReliefPoint.y + 12.f, 2, 8);
    Place(Preset, 0, 3, Infantry({0, 28}, TEXT("human_crossbows")), -55.f, 5.f, 1, 8);
    Place(Preset, 0, 4, {38, 0, 5}, -68.f, -18.f, 1, 8);
    Place(Preset, 0, 5, {0, 0, 38}, -91.f, 16.f, 2, 8);
    Place(Preset, 0, 6, {33, 0, 8}, -87.f, 58.f, 2, 8);
    Place(Preset, 0, 7, Cavalry(24, TEXT("human_heavy_swords")), -100.f, -25.f, 1, 6);
    Place(Preset, 0, 8, {0, 25}, -88.f, 39.f, 2, 7);
    Place(Preset, 0, 9, {22, 0, 21}, -109.f, 2.f, 1, 8);
    Place(Preset, 0, 10, Cavalry(21, TEXT("human_light_lances")), -101.f, 70.f, 2, 6);
    Place(Preset, 0, 11, Infantry({1, 0}, TEXT("fire_dragon")), -102.f, -50.f, 1);

    Place(Preset, 1, 0, {32, 0, 12}, 21.f, 14.f, 1, 8);
    Place(Preset, 1, 1, {0, 29}, 48.f, 13.f, 2, 7);
    Place(Preset, 1, 2, {24, 0, 19}, 52.f, 54.f, 3, 8);
    Place(Preset, 1, 3, {0, 0, 38}, 94.f, 14.f, 2, 8);
    Place(Preset, 1, 4, {41, 0}, 27.f, -11.f, 1, 8);
    Place(Preset, 1, 5, {0, 26}, 55.f, -22.f, 1, 8);
    Place(Preset, 1, 6, {0, 0, 44}, 46.f, 74.f, 3, 8);
    Place(Preset, 1, 7, {30, 0, 11}, 82.f, 69.f, 3, 8);
    Place(Preset, 1, 8, {0, 27}, 104.f, 64.f, 3, 8);
    Place(Preset, 1, 9, {38, 0}, 72.f, -8.f, 2, 8);
    Place(Preset, 1, 10, Cavalry(22, TEXT("undead_cavalry")), 109.f, -16.f, 2, 6);
    SetIndividual(Preset, 0, 0, Kind::Air, -61.f, 18.f);
    SetIndividual(Preset, 0, 1, Kind::Water, ReliefPoint.x + 16.f, ReliefPoint.y + 8.f);
    SetIndividual(Preset, 0, 2, Kind::Hero, -62.f, 35.f);
    SetIndividual(Preset, 1, 0, Kind::Hero, 66.f, 61.f);
}

void MakeBloodScorpion(FMissionPreset& Preset)
{
    Preset.Field = {244, 172};
    Preset.Objective.TimeLimitSeconds = 180;
    SetBreakthrough(Preset, LegionCamp, 11.f, 2, 1);
    Place(Preset, 0, 0, Infantry({40, 0}, TEXT("human_veteran_swords")), -50.f, 3.f, 2, 7);
    Place(Preset, 0, 1, {0, 26}, -65.f, -12.f, 1, 7);
    Place(Preset, 0, 2, Infantry({1, 0}, TEXT("berserker_dual_axes")), -56.f, 15.f, 3);
    Place(Preset, 0, 3, {0, 0, 40}, -66.f, 9.f, 2, 7);
    Place(Preset, 0, 4, {32, 0, 11}, -80.f, -26.f, 1, 8);
    Place(Preset, 0, 5, {0, 29}, -42.f, 22.f, 3, 8);
    Place(Preset, 0, 6, {34, 0, 10}, -84.f, 1.f, 2, 7);
    Place(Preset, 0, 7, {0, 0, 37}, -82.f, 19.f, 3, 7);
    Place(Preset, 0, 8, {0, 25}, -65.f, 41.f, 3, 7);
    Place(Preset, 0, 9, Cavalry(21, TEXT("human_light_lances")), -99.f, -15.f, 1, 6);
    Place(Preset, 0, 10, {27, 0, 13}, -103.f, 18.f, 3, 8);

    // Protect the camp from both flanks, leaving room to march through its gate.
    Place(Preset, 1, 0, {25, 0, 16}, 34.f, 18.f, 2, 8);
    Place(Preset, 1, 1, {0, 28}, 49.f, -21.f, 1, 7);
    Place(Preset, 1, 2, {0, 0, 40}, 76.f, 22.f, 3, 8);
    Place(Preset, 1, 3, {35, 0, 9}, 64.f, -33.f, 1, 7);
    Place(Preset, 1, 4, {0, 0, 37}, 42.f, 43.f, 3, 8);
    Place(Preset, 1, 5, {0, 25}, 61.f, 38.f, 3, 8);
    Place(Preset, 1, 6, {36, 0, 7}, 89.f, -19.f, 2, 8);
    Place(Preset, 1, 7, {0, 24}, 106.f, 2.f, 2, 7);
    Place(Preset, 1, 8, Cavalry(20, TEXT("undead_cavalry")), 93.f, 36.f, 3, 6);
    Place(Preset, 1, 9, {33, 0, 10}, 41.f, -40.f, 1, 8);
    SetIndividual(Preset, 0, 0, Kind::Hero, -51.f, 10.f);
    SetIndividual(Preset, 1, 0, Kind::Grave, LegionCamp.x + 8.f, LegionCamp.y);
    SetIndividual(Preset, 1, 1, Kind::Hero, 79.f, -11.f);
}

void EnlargeSoLeyl(FMissionPreset& Preset)
{
    // Retain the original fording line and put the added defenders on the bank or in reserve.
    Place(Preset, 0, 5, Cavalry(22, TEXT("orc_cavalry")), -67.f, -38.f, 1, 5);
    Place(Preset, 0, 6, {38, 0}, -49.f, -43.f, 1, 8);
    Place(Preset, 0, 7, {0, 30}, -53.f, -22.f, 1, 8);
    Place(Preset, 0, 8, Infantry({44, 0}, TEXT("orc_veteran_swords")), -79.f, 0.f, 2, 8);
    Place(Preset, 0, 9, {0, 31}, -52.f, 56.f, 3, 8);
    Place(Preset, 0, 10, Cavalry(23, TEXT("orc_veteran_cavalry")), -75.f, 33.f, 3, 5);
    SetIndividual(Preset, 0, 3, Kind::Troll, -36.f, -8.f);

    Place(Preset, 1, 6, {34, 0, 9}, 27.f, -36.f, 1, 7);
    Place(Preset, 1, 7, {0, 29}, 45.f, 53.f, 3, 7);
    Place(Preset, 1, 8, {32, 0, 13}, 70.f, -14.f, 1, 7);
    Place(Preset, 1, 9, {0, 0, 43}, 73.f, 13.f, 2, 7);
    Place(Preset, 1, 10, {35, 0, 10}, 86.f, -4.f, 2, 7);
    Place(Preset, 1, 11, {0, 29}, 84.f, 43.f, 3, 7);
    SetIndividual(Preset, 1, 0, Kind::Hero, 47.f, 15.f);
    constexpr int32 ArrivalSeconds[] = {0, 0, 55, 55, 110, 110, 0, 0, 55, 55, 110, 110};
    for (int32 Slot = 0; Slot < UE_ARRAY_COUNT(ArrivalSeconds); ++Slot)
        Preset.Roster[MissionRosterIndex(1, Slot)].ArrivalSeconds = ArrivalSeconds[Slot];
}
}

FString FMergonEpisode::MenuName() const
{
    const FText Number = ChapterNumber == 1 ? LOCTEXT("ChapterOne", "I") : LOCTEXT("ChapterTwo", "II");
    return FText::Format(LOCTEXT("EpisodeTitle", "{0}. {1} · {2}. {3}"),
        Number, Chapter, FText::AsNumber(EpisodeNumber), Title).ToString();
}

TConstArrayView<FMergonEpisode> RegimentMergon::Episodes()
{
    static const FText ChapterOne = LOCTEXT("ForgottenGrievances", "Забытые обиды");
    static const FText ChapterTwo = LOCTEXT("FallOfElagon", "Падение Элагона");
    static const FText Decker = LOCTEXT("Decker", "Деккер");
    static const FMergonEpisode Data[] = {
        {MissionFirstEncounterId, ChapterOne, LOCTEXT("FirstEncounter", "Первая встреча"),
            LOCTEXT("Lognir", "Логнир"), {}, LOCTEXT("Column", "Прикройте королевскую колонну"), 1, 1},
        {TimeCup, ChapterOne, LOCTEXT("TimeCup", "Чаша Времени"),
            {}, {}, LOCTEXT("CupClearing", "Поляна у Чаши Времени"), 1, 2, true},
        {GoldenLion, ChapterOne, LOCTEXT("GoldenLion", "Гибель Златоокого Льва"),
            LOCTEXT("Lion", "Златоокий Лев"), Decker, LOCTEXT("UmbralGate", "Ворота Умбрельштада"), 1, 3},
        {MissionLargeSoLeylId, ChapterOne, LOCTEXT("DeckerMercy", "Милосердие Деккера"),
            {}, Decker, LOCTEXT("SoLeylFord", "Центральный брод Со-Лейла"), 1, 4},
        {MissionSinenaBridgeId, ChapterTwo, LOCTEXT("LastBridge", "Последний мост"),
            LOCTEXT("Evian", "Эвиан"), {}, LOCTEXT("NorthBridgeExit", "Северный выход с моста"), 2, 1},
        {MageCouncil, ChapterTwo, LOCTEXT("MageCouncil", "Совет магов"),
            LOCTEXT("Tian", "Тиан"), {}, LOCTEXT("CutOffAllies", "Позиция отрезанного отряда"), 2, 2, true},
        {BloodScorpion, ChapterTwo, LOCTEXT("BloodScorpion", "Кровавый Скорпион"),
            LOCTEXT("Deldir", "Д’эльдир"), Decker, LOCTEXT("LegionHeadquarters", "Внешний штаб Легиона"), 2, 3, true},
    };
    return Data;
}

const FMergonEpisode* RegimentMergon::FindEpisode(FGuid Id)
{
    return Algo::FindBy(Episodes(), Id, &FMergonEpisode::Id);
}

const FMergonLayout* RegimentMergon::FindLayout(FGuid Id)
{
    static const TMap<FGuid, FMergonLayout> Layouts = {
        {MissionFirstEncounterId, {{
            Patch(Feature::Road, -96.f, -5.f, 90.f, 5.f),
            Patch(Feature::Forest, -67.f, -49.f, -31.f, -16.f),
            Patch(Feature::Forest, -67.f, 16.f, -31.f, 49.f),
            Patch(Feature::Forest, -25.f, -51.f, 21.f, -41.f),
            Patch(Feature::Forest, -25.f, 41.f, 21.f, 51.f),
            Patch(Feature::Forest, 26.f, -49.f, 64.f, -18.f),
            Patch(Feature::Forest, 26.f, 18.f, 64.f, 49.f)}}},
        {TimeCup, {{
            Patch(Feature::Road, -83.f, -7.f, 40.f, 7.f),
            Patch(Feature::Road, 31.f, -45.f, 43.f, 7.f),
            Patch(Feature::Road, 31.f, -45.f, 79.f, -35.f),
            Patch(Feature::Forest, -15.f, -63.f, 25.f, -12.f),
            Patch(Feature::Forest, -6.f, 25.f, 64.f, 62.f),
            Patch(Feature::Forest, 50.f, -27.f, 69.f, -11.f)}, {}, CupClearing, EMergonLandmark::Relic}},
        {GoldenLion, Umbrelstadt()},
        {MageCouncil, {{
            Patch(Feature::Road, -102.f, 25.f, 90.f, 34.f),
            Patch(Feature::PloughedField, -43.f, -61.f, -15.f, 14.f),
            Patch(Feature::PloughedField, 38.f, -47.f, 87.f, 5.f),
            Patch(Feature::Marsh, -1.f, -62.f, 13.f, 12.f),
            Patch(Feature::Hedge, 17.f, 44.f, 40.f, 48.f)}, {}, ReliefPoint, EMergonLandmark::Relief}},
        {BloodScorpion, {{
            Patch(Feature::Road, -92.f, -3.f, 82.f, 7.f),
            Patch(Feature::Forest, -25.f, 29.f, 8.f, 64.f),
            Barrier(Structure::CampPalisade, 23.f, -55.f, 26.f, -9.f),
            Barrier(Structure::CampPalisade, 23.f, 13.f, 26.f, 52.f),
            Barrier(Structure::CampPalisade, 26.f, -55.f, 72.f, -52.f),
            Barrier(Structure::CampPalisade, 26.f, 49.f, 72.f, 52.f)}, {}, LegionCamp, EMergonLandmark::Camp}},
    };
    return Layouts.Find(Id);
}

const FMergonFortress* RegimentMergon::FindFortress(FGuid Id)
{
    const auto* Layout = FindLayout(Id);
    return Layout && Layout->Fortress ? &*Layout->Fortress : nullptr;
}

void RegimentMergon::AppendTerrain(FGuid Id, std::vector<battle::Obstacle>& Areas, bool bBlockingOnly)
{
    if (const auto* Layout = FindLayout(Id))
        for (const auto& Piece : Layout->Pieces)
            if (!bBlockingOnly || battle::TerrainBlocksMovement(Piece.Area))
                Areas.push_back(Piece.Area);
}

bool RegimentMergon::IsHiddenAmbushArrival(FGuid Id, int32 Team, int32 ArrivalSeconds)
{
    return Id == MissionFirstEncounterId && Team == 1 && ArrivalSeconds > 0;
}

bool RegimentMergon::LoadStandalone(FGuid Id, const FRegimentEraDefinition& Era, FMissionPreset& OutPreset)
{
    struct FBuilder { FGuid Id; void (*Create)(FMissionPreset&); };
    const FBuilder Builders[] = {
        {MissionFirstEncounterId, MakeFirstEncounter}, {TimeCup, MakeTimeCup}, {GoldenLion, MakeGoldenLion},
        {MageCouncil, MakeMageCouncil}, {BloodScorpion, MakeBloodScorpion}
    };
    const auto Builder = std::ranges::find(Builders, Id, &FBuilder::Id);
    if (Builder == std::end(Builders))
        return false;

    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, Era);
    Preset.Id = Id;
    Preset.HistoricalIdentity = Id;
    Preset.bDirectDeployment = true;
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.Era.BlueFaction = TEXT("humans");
    Preset.Era.OrangeFaction = TEXT("undead");
    for (auto& Entry : Preset.Roster)
        Entry.bEnabled = false;
    Builder->Create(Preset);
    ApplyEpisode(Preset);
    OutPreset = MoveTemp(Preset);
    return true;
}

void RegimentMergon::ApplyEpisode(FMissionPreset& Preset)
{
    const auto* Episode = FindEpisode(Preset.Id);
    if (!Episode)
        return;

    Preset.Name = Episode->Title.ToString();
    Preset.bReadOnlyPreset = true;
    const FGuid Id = Preset.Id;
    if (Id == MissionFirstEncounterId)
        Preset.Briefing = LOCTEXT("FirstBrief",
            "Логнир ведёт десять полков королевской пехоты по лесной дороге. Передовой дозор заметил эльфов. "
            "Продвигайтесь по дороге, прикройте стрелков в центре колонны и сохраните строй. "
            "Разгромите неприятеля или к концу боя сохраните большую долю исходного войска в строю.").ToString();
    else if (Id == TimeCup)
        Preset.Briefing = LOCTEXT("CupBrief",
            "После столкновения у лесной дороги эльфийский дозор согласился провести королевское войско к Чаше Времени. "
            "Орки заняли подступы к поляне. Ведите пехоту синей группы 1 по дороге в обход чащи. "
            "Выведите на поляну хотя бы половину исходного состава её полка в строю. Эпизод — игровая адаптация.").ToString();
    else if (Id == GoldenLion)
        Preset.Briefing = LOCTEXT("LionBrief",
            "Поход приводит людей к Умбрельштадту. Златоокий Лев строит войско перед западными воротами. "
            "Деккер уже вывел Проклятый легион на поле перед деревянным мостом. Удержите подход и разгромите Легион "
            "или к концу боя сохраните большую долю исходного войска в строю. "
            "Под личным управлением Лев может пройти через ворота и подняться по лестницам. "
            "Развёрнутым полкам для манёвра нужно открытое поле.").ToString();
    else if (Id == MissionLargeSoLeylId)
    {
        Preset.Briefing = LOCTEXT("FordBrief",
            "После боя у Умбрельштадта войска Деккера идут через Сухое море. Три орочьих племени держат брод у Со-Лейла. "
            "Используйте тотемы Снежного Волка, Саблезубого Тигра и Каменного Тура. "
            "Одиннадцать ваших полков противостоят трём волнам Легиона по четыре полка в каждой. Разбейте их или продержитесь восемь минут. "
            "Легион побеждает, если уничтожит оборону или проведёт через центральный брод два полка, "
            "сохранивших не менее половины исходного состава.").ToString();
        EnlargeSoLeyl(Preset);
    }
    else if (Id == MissionSinenaBridgeId)
        Preset.Briefing = LOCTEXT("BridgeBrief",
            "Проклятый легион идёт на Элагон с юга. Эвиан держит мост Синены через Илдер. "
            "Между каменными стражами на обоих берегах стоят двое открытых ворот. "
            "Арбалетчики и иллюзионист держат южную пару башен. Задержите передовые отряды у первой баррикады. "
            "Отведите уцелевших ко второй баррикаде, где стоят пехота и берсеркеры. "
            "Удерживайте северный выход восемь минут. Легион побеждает, если разгромит оборону "
            "или проведёт через мост два полка, сохранивших не менее половины исходного состава. "
            "Численность отрядов уменьшена для игры.").ToString();
    else if (Id == MageCouncil)
        Preset.Briefing = LOCTEXT("CouncilBrief",
            "После боя за мост Тиан выводит полевой отряд на помощь арбалетчикам и магу воды, "
            "отрезанным на востоке. Прикройте выдвижение магией воздуха. "
            "К позиции союзников должны выйти оба пехотных полка синей группы 3, "
            "сохранившие не менее половины исходного состава в строю. Эпизод — игровая адаптация.").ToString();
    else if (Id == BloodScorpion)
        Preset.Briefing = LOCTEXT("ScorpionBrief",
            "Сведения спасённого отряда выводят Д’эльдира к внешнему лагерю Легиона. "
            "Стрелки и берсеркер прикрывают мечников. Пройдите через разрыв в частоколе к командной площадке Деккера. "
            "До неё должен дойти пехотный полк синей группы 2, сохранив не менее половины исходного состава в строю. "
            "Эпизод — игровая адаптация.").ToString();
}

#undef LOCTEXT_NAMESPACE
