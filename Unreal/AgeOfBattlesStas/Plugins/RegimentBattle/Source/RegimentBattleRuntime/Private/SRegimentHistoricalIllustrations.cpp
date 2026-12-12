#include "SRegimentHistoricalIllustrations.h"

#include "RegimentMissionAuthoring.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/Clipping.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

#include <initializer_list>

namespace
{
constexpr float Width = FHistoricalPlate::Width;
constexpr float Height = FHistoricalPlate::Height;
constexpr FColor Brass(201, 168, 117);
constexpr FColor Edge(111, 93, 73);
constexpr FColor Ink(18, 30, 40);
constexpr FColor Shade(26, 42, 52);
constexpr FColor Blue(146, 202, 228);
constexpr FColor Russet(227, 151, 106);

FColor Blend(FColor A, FColor B, float T)
{
    T = FMath::Clamp(T, 0.f, 1.f);
    return FColor(uint8(FMath::Lerp(float(A.R), float(B.R), T)),
                  uint8(FMath::Lerp(float(A.G), float(B.G), T)),
                  uint8(FMath::Lerp(float(A.B), float(B.B), T)));
}

class FEngraving
{
public:
    void Shape(std::initializer_list<FVector2f> Points, FColor Color)
    {
        const uint32 First = uint32(Plate.Vertices.Num());
        for (const FVector2f P : Points)
            Plate.Vertices.Add({P, Color});
        for (uint32 B = First + 1; B + 1 < uint32(Plate.Vertices.Num()); ++B)
            Plate.Triangles.Append({First, B, B + 1});
    }

    void Box(FVector2f A, FVector2f B, FColor Color)
    {
        Shape({A, {B.X, A.Y}, B, {A.X, B.Y}}, Color);
    }

    void Line(FVector2f A, FVector2f B, FColor Color, float Weight = .9f)
    {
        const FVector2f Radius = FVector2f(A.Y - B.Y, B.X - A.X).GetSafeNormal() * (Weight * .5f);
        Shape({A - Radius, B - Radius, B + Radius, A + Radius}, Color);
    }

    void Frame()
    {
        Line({4.f, 4.f}, {Width - 4.f, 4.f}, Edge);
        Line({4.f, Height - 4.f}, {Width - 4.f, Height - 4.f}, Edge);
        Line({4.f, 4.f}, {4.f, Height - 4.f}, Edge);
        Line({Width - 4.f, 4.f}, {Width - 4.f, Height - 4.f}, Edge);
        for (const float Y : {4.f, Height - 4.f})
            for (const float X : {4.f, Width - 4.f})
                Shape({{X - 2.5f, Y}, {X, Y - 2.5f}, {X + 2.5f, Y}, {X, Y + 2.5f}}, Brass);
    }

    FHistoricalPlate Plate;
};

FColor TerrainInk(battle::TerrainFeature Feature)
{
    using enum battle::TerrainFeature;
    switch (Feature)
    {
    case River: return FColor(56, 103, 128);
    case Ford: case Bridge: return FColor(141, 146, 130);
    case Forest: return FColor(43, 76, 72);
    case Marsh: return FColor(70, 97, 91);
    case Road: return FColor(169, 140, 99);
    case PloughedField: return FColor(126, 112, 82);
    case RedoubtRamp: case RedoubtInterior: return FColor(149, 116, 79);
    case RedoubtBank: case RedoubtFrontBank: return FColor(196, 152, 100);
    case Hedge: return FColor(69, 92, 81);
    default: return FColor(161, 133, 104);
    }
}

FColor RegimentInk(const FMissionAuthoringSpawn& Spawn)
{
    const int32 Team = Spawn.IndividualSlot == INDEX_NONE ? MissionTeam(Spawn.Slot) : Spawn.Team;
    return Team == 0 ? Blue : Russet;
}

struct FRelief
{
    const FMissionAuthoringPreview& Preview;
    FVector2f Half;

    explicit FRelief(const FMissionAuthoringPreview& InPreview)
        : Preview(InPreview), Half(FMath::Max(1.f, Preview.Field.HalfWidth()), FMath::Max(1.f, Preview.Field.HalfHeight()))
    {
    }

    float Elevation(FVector2f Point) const
    {
        return Preview.Hill ? FMath::Clamp(battle::HillHeight(*Preview.Hill, {Point.X, Point.Y, 0.f}) /
            Preview.Hill->height_m, -.9f, 1.4f) : 0.f;
    }
};

void DrawContours(FEngraving& Art, const FVector2f (&Corners)[4], const float (&Elevations)[4])
{
    for (const float Level : {-.60f, -.40f, -.20f, .08f, .24f, .40f, .56f, .72f, .88f, 1.04f, 1.20f})
    {
        FVector2f Intersections[4];
        int32 Count = 0;
        for (int32 A = 0; A < 4; ++A)
        {
            const int32 B = (A + 1) % 4;
            if ((Elevations[A] > Level) == (Elevations[B] > Level))
                continue;
            const float Fraction = (Level - Elevations[A]) / (Elevations[B] - Elevations[A]);
            Intersections[Count++] = FMath::Lerp(Corners[A], Corners[B], Fraction);
        }
        // In a saddle, connect the corners on the same side of the centre height.
        const bool bConnectAcross = Count == 4 &&
            ((Elevations[0] > Level) == ((Elevations[0] + Elevations[1] + Elevations[2] + Elevations[3]) * .25f > Level));
        for (int32 I = 0; I + 1 < Count; I += 2)
            Art.Line(Intersections[(I + int32(bConnectAcross)) % Count],
                     Intersections[(I + 1 + int32(bConnectAcross)) % Count], FColor(143, 133, 103), .62f);
    }
}

FHistoricalPlate DrawPlan(const FRelief& Relief)
{
    FEngraving Art;
    Art.Box({}, {Width, Height}, Ink);
    const auto& Data = Relief.Preview;
    const float Scale = FMath::Min(138.f / Relief.Half.X, 74.f / Relief.Half.Y);
    const auto Project = [&](FVector2f P)
    {
        return FVector2f(Width / 2.f, Height / 2.f) + FVector2f(P.X, -P.Y) * Scale;
    };
    constexpr int32 Columns = 38, Rows = 28;
    float Elevations[Rows + 1][Columns + 1];
    const auto At = [&](int32 X, int32 Y)
    {
        return FVector2f(X * 2.f / Columns - 1.f, 1.f - Y * 2.f / Rows) * Relief.Half;
    };
    for (int32 Y = 0; Y <= Rows; ++Y)
        for (int32 X = 0; X <= Columns; ++X)
            Elevations[Y][X] = Relief.Elevation(At(X, Y));

    FEngraving Contours;
    for (int32 Y = 0; Y < Rows; ++Y)
        for (int32 X = 0; X < Columns; ++X)
        {
            const FVector2f Corners[] = {Project(At(X, Y)), Project(At(X + 1, Y)),
                Project(At(X + 1, Y + 1)), Project(At(X, Y + 1))};
            const float Heights[] = {Elevations[Y][X], Elevations[Y][X + 1],
                Elevations[Y + 1][X + 1], Elevations[Y + 1][X]};
            const float Average = (Heights[0] + Heights[1] + Heights[2] + Heights[3]) * .25f;
            Art.Box(Corners[0], Corners[2], Blend(FColor(33, 54, 65), FColor(126, 106, 74),
                .28f + Average * .58f));
            DrawContours(Contours, Corners, Heights);
        }

    for (const auto& Area : Data.Terrain)
    {
        const FVector2f A = Project({FMath::Max(Area.min_x, -Relief.Half.X), FMath::Min(Area.max_y, Relief.Half.Y)});
        const FVector2f B = Project({FMath::Min(Area.max_x, Relief.Half.X), FMath::Max(Area.min_y, -Relief.Half.Y)});
        if (B.X <= A.X || B.Y <= A.Y)
            continue;
        const auto Color = TerrainInk(Area.feature);
        Art.Box(A, B, Blend(Color, Ink, .26f));
        Art.Line(A, {B.X, A.Y}, Color, .75f);
        Art.Line({A.X, B.Y}, B, Color, .75f);
        if (Area.feature == battle::TerrainFeature::Forest || Area.feature == battle::TerrainFeature::Marsh ||
            Area.feature == battle::TerrainFeature::PloughedField)
        {
            const FColor Hatch = Blend(Color, Brass, .33f);
            for (float Y = A.Y + 2.f; Y < B.Y - 1.f; Y += 4.f)
                for (float X = A.X + 2.f; X < B.X - 2.f; X += 4.5f)
                    Art.Line({X, Y}, {X + 1.6f, Y - 1.f}, Hatch, .66f);
        }
    }

    const uint32 Offset = uint32(Art.Plate.Vertices.Num());
    Art.Plate.Vertices.Append(MoveTemp(Contours.Plate.Vertices));
    for (const uint32 Index : Contours.Plate.Triangles)
        Art.Plate.Triangles.Add(Offset + Index);

    if (Data.Crest || Data.Objective)
    {
        const auto Center = Data.Crest ? Data.Crest->center : Data.Objective->center;
        const FVector2f Radius = Data.Crest ? FVector2f(Data.Crest->radius_x_m, Data.Crest->radius_y_m) :
            FVector2f(Data.Objective->radius_m, Data.Objective->radius_m);
        FVector2f Previous = Project({Center.x + Radius.X, Center.y});
        for (int32 I = 1; I <= 32; ++I)
        {
            const float Angle = UE_TWO_PI * I / 32.f;
            const FVector2f Next = Project(FVector2f(Center.x, Center.y) +
                FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
            if (I % 2)
                Art.Line(Previous, Next, Brass, 1.1f);
            Previous = Next;
        }
    }

    for (const auto& Spawn : Data.Spawns)
    {
        const auto& Pose = Spawn.Actual;
        const FVector2f Center = Project({Pose.position.x, Pose.position.y});
        const FVector2f Facing(FMath::Cos(Pose.yaw), -FMath::Sin(Pose.yaw));
        const FVector2f Across(-Facing.Y, Facing.X);
        const FVector2f Front = Facing * FMath::Max(Spawn.Size.depth_m * Scale * .5f, 1.1f);
        const FVector2f Side = Across * FMath::Max(Spawn.Size.width_m * Scale * .5f, 1.7f);
        const FColor Color = RegimentInk(Spawn);
        Art.Shape({Center + Front + Side, Center + Front - Side,
            Center - Front - Side, Center - Front + Side}, Blend(Color, Ink, .36f));
        Art.Line(Center + Front + Side, Center + Front - Side, Color, 1.1f);
        Art.Line(Center + Front, Center + Front + Facing * 2.4f, Color, .8f);
    }

    const FVector2f A = Project({-Relief.Half.X, Relief.Half.Y});
    const FVector2f B = Project({Relief.Half.X, -Relief.Half.Y});
    Art.Line(A, {B.X, A.Y}, Edge);
    Art.Line({B.X, A.Y}, B, Edge);
    Art.Line(B, {A.X, B.Y}, Edge);
    Art.Line({A.X, B.Y}, A, Edge);
    // The north arrow shares the plan's +Y orientation.
    Art.Shape({{25.f, 133.f}, {20.f, 147.f}, {25.f, 144.f}}, Brass);
    Art.Shape({{25.f, 133.f}, {25.f, 144.f}, {30.f, 147.f}}, Edge);
    Art.Line({25.f, 143.f}, {25.f, 155.f}, Brass);
    Art.Line({20.f, 151.f}, {30.f, 151.f}, Edge);
    Art.Frame();
    return MoveTemp(Art.Plate);
}

struct FPanorama
{
    const FRelief& Relief;
    FEngraving Art;

    float Depth(float Y) const
    {
        return FMath::Clamp((1.f - Y / Relief.Half.Y) * .5f, 0.f, 1.f);
    }

    FVector2f Project(FVector2f P) const
    {
        const float Near = Depth(P.Y);
        const float Span = FMath::Lerp(107.f, 192.f, Near);
        const float Elevation = Relief.Elevation(P);
        return {Width / 2.f + P.X / Relief.Half.X * Span + 14.f * (Near - .5f),
            64.f + 116.f * Near - Elevation * FMath::Lerp(14.f, 25.f, Near)};
    }

    void Drape(float X0, float X1, float Y0, float Y1, FColor Color)
    {
        Art.Shape({Project({X0, Y0}), Project({X1, Y0}), Project({X1, Y1}), Project({X0, Y1})}, Color);
    }

    void Tree(FVector2f P, float Size)
    {
        const FVector2f Base = Project(P);
        Art.Line(Base, Base - FVector2f(0.f, 4.f * Size), Ink, Size);
        const FVector2f Tip = Base + FVector2f(-.7f, -8.f) * Size;
        Art.Shape({Tip, Base + FVector2f(-3.3f, -1.7f) * Size, Base + FVector2f(3.2f, -2.2f) * Size}, Ink);
        Art.Line(Tip, Base + FVector2f(-2.2f, -2.f) * Size, FColor(101, 125, 111), .75f);
    }

    void Structure(FVector2f P, float Size)
    {
        const FVector2f Base = Project(P);
        Art.Shape({Base + FVector2f(-3.f, -4.f) * Size, Base + FVector2f(4.f, -4.f) * Size,
            Base + FVector2f(4.f, -1.f) * Size, Base + FVector2f(-3.f, 0.f) * Size}, FColor(170, 142, 106));
        Art.Shape({Base + FVector2f(-4.f, -4.f) * Size, Base + FVector2f(-.6f, -6.8f) * Size,
            Base + FVector2f(4.8f, -4.1f) * Size}, Ink);
    }

    void Regiment(const FMissionAuthoringSpawn& Spawn)
    {
        const auto& Pose = Spawn.Actual;
        const FVector2f P(Pose.position.x, Pose.position.y);
        const FVector2f Forward(FMath::Cos(Pose.yaw), FMath::Sin(Pose.yaw));
        const FVector2f Across(-Forward.Y, Forward.X);
        const FColor Color = RegimentInk(Spawn);
        const float Size = FMath::Lerp(.66f, 1.2f, Depth(P.Y));
        const bool bSingle = Spawn.IndividualSlot != INDEX_NONE;
        const int32 Files = bSingle ? 1 : FMath::Clamp(FMath::RoundToInt(Spawn.Size.width_m / 10.f), 3, 10);
        const int32 Ranks = bSingle ? 1 : 2;
        for (int32 Rank = 0; Rank < Ranks; ++Rank)
            for (int32 File = 0; File < Files; ++File)
            {
                const float Column = Files == 1 ? 0.f : float(File) / (Files - 1) - .5f;
                const float Row = Ranks == 1 ? 0.f : Rank - .5f;
                const FVector2f Feet = Project(P + Across * (Column * Spawn.Size.width_m) +
                    Forward * (Row * Spawn.Size.depth_m));
                Art.Line(Feet + FVector2f(-1.f, 0.f) * Size, Feet + FVector2f(2.f, .2f) * Size, Ink);
                Art.Line(Feet, Feet + FVector2f(0.f, -3.4f) * Size, Ink, 2.f * Size);
                Art.Line(Feet + FVector2f(-.8f, -2.f) * Size, Feet + FVector2f(.9f, -2.5f) * Size, Color, Size);
                Art.Box(Feet + FVector2f(-.6f, -4.6f) * Size, Feet + FVector2f(.65f, -3.5f) * Size, Color);
            }

        if (!bSingle)
        {
            const FVector2f Feet = Project(P);
            const FVector2f Mast = Feet + FVector2f(0.f, -11.5f) * Size;
            const float Facing = Forward.X < -.15f ? -1.f : 1.f;
            Art.Line(Feet, Mast, Brass, .95f);
            Art.Shape({Mast, Mast + FVector2f(7.f * Facing, 1.4f) * Size,
                Mast + FVector2f(5.5f * Facing, 4.3f) * Size, Mast + FVector2f(0.f, 3.2f) * Size}, Color);
        }
    }

    void Draw()
    {
        const auto& Data = Relief.Preview;
        const FVector2f Half = Relief.Half;
        for (int32 I = 0; I < 30; ++I)
            Art.Box({0.f, Height * I / 30.f}, {Width, Height * (I + 1) / 30.f},
                Blend(Ink, FColor(132, 122, 97), .68f * I / 29.f));
        Art.Line({21.f, 43.f}, {102.f, 43.f}, FColor(61, 69, 70), .74f);
        Art.Line({244.f, 38.f}, {332.f, 38.f}, FColor(61, 69, 70), .74f);
        Art.Line({273.f, 44.f}, {306.f, 44.f}, FColor(69, 77, 74), .64f);

        TArray<const FMissionAuthoringSpawn*> Spawns;
        for (const auto& Spawn : Data.Spawns)
            Spawns.Add(&Spawn);
        Spawns.StableSort([](const FMissionAuthoringSpawn& A, const FMissionAuthoringSpawn& B)
            { return A.Actual.position.y > B.Actual.position.y; });

        constexpr int32 DepthBands = 26;
        int32 NextSpawn = 0;
        for (int32 Band = 0; Band < DepthBands; ++Band)
        {
            const float Y0 = Half.Y * (1.f - 2.f * Band / DepthBands);
            const float Y1 = Half.Y * (1.f - 2.f * (Band + 1) / DepthBands);
            const float MidY = (Y0 + Y1) * .5f;
            for (int32 I = 0; I < 36; ++I)
            {
                // Extend the skyline through the frame, while all mapped features stay on the playable field.
                const float X0 = Half.X * (-2.f + 4.f * I / 36.f);
                const float X1 = Half.X * (-2.f + 4.f * (I + 1) / 36.f);
                const float MidX = (X0 + X1) * .5f;
                const float Rise = Relief.Elevation({MidX, MidY});
                const float Light = Relief.Elevation({X1, Y0}) - Relief.Elevation({X0, Y1});
                const FColor Ground = Blend(FColor(43, 65, 68), FColor(153, 125, 84),
                    .30f + Rise * .26f + Light * .58f + .20f * Depth(MidY));
                Drape(X0, X1, Y0, Y1, Ground);
            }
            for (const auto& Area : Data.Terrain)
            {
                const float Upper = FMath::Min(Y0, Area.max_y);
                const float Lower = FMath::Max(Y1, Area.min_y);
                if (Upper <= Lower)
                    continue;
                const float Left = FMath::Max(-Half.X, Area.min_x);
                const float Right = FMath::Min(Half.X, Area.max_x);
                if (Right <= Left)
                    continue;
                const float FeatureY = (Upper + Lower) * .5f;
                const FColor Color = Blend(TerrainInk(Area.feature), Shade, .18f);
                const int32 Slices = FMath::Clamp(FMath::CeilToInt((Right - Left) / Half.X * 8.f), 1, 16);
                for (int32 I = 0; I < Slices; ++I)
                {
                    const float X0 = FMath::Lerp(Left, Right, float(I) / Slices);
                    const float X1 = FMath::Lerp(Left, Right, float(I + 1) / Slices);
                    Drape(X0, X1, Upper, Lower, Color);
                    if (Area.feature == battle::TerrainFeature::River || Area.feature == battle::TerrainFeature::PloughedField)
                        Art.Line(Project({FMath::Lerp(X0, X1, .16f), FeatureY}),
                            Project({FMath::Lerp(X0, X1, .7f), FeatureY}), Blend(Color, Brass, .36f), .62f);
                }
                const float Detail = FMath::Lerp(.54f, 1.05f, Depth(FeatureY));
                if (Area.feature == battle::TerrainFeature::Forest && Band % 2 == 0)
                    for (int32 I = 0; I < Slices * 2; ++I)
                        Tree({FMath::Lerp(Left, Right, (I + .35f) / (Slices * 2)), FeatureY}, Detail);
                if ((Area.feature == battle::TerrainFeature::Barrier || Area.feature == battle::TerrainFeature::StoneWall) &&
                    Y1 <= (Area.min_y + Area.max_y) * .5f && Y0 > (Area.min_y + Area.max_y) * .5f)
                    Structure({(Left + Right) * .5f, FeatureY}, Detail);
            }

            while (Spawns.IsValidIndex(NextSpawn) && Spawns[NextSpawn]->Actual.position.y >= Y1)
                Regiment(*Spawns[NextSpawn++]);
        }
        Art.Frame();
    }
};

class SHistoricalPlate : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SHistoricalPlate) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&, FHistoricalPlate InArt)
    {
        Art = MoveTemp(InArt);
        SetClipping(EWidgetClipping::ClipToBounds);
    }

    FVector2D ComputeDesiredSize(float) const override { return {Width, Height}; }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
        FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const override
    {
        const auto Area = Geometry.GetLocalSize();
        const float Scale = float(FMath::Min(Area.X / Width, Area.Y / Height));
        if (Scale <= 0.f || Art.Vertices.IsEmpty() || uint32(Art.Vertices.Num() - 1) > TNumericLimits<SlateIndex>::Max())
            return Layer;

        const auto Canvas = Geometry.MakeChild(FVector2D(Width, Height),
            FSlateLayoutTransform(Scale, (Area - FVector2D(Width, Height) * Scale) * .5));
        const auto Transform = Canvas.GetAccumulatedRenderTransform();
        TArray<FSlateVertex> Vertices;
        Vertices.Reserve(Art.Vertices.Num());
        for (const auto& Vertex : Art.Vertices)
            Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Vertex.Position,
                FVector2f(.5f, .5f), FVector2f::ZeroVector, Vertex.Ink));
        TArray<SlateIndex> Indices;
        Indices.Reserve(Art.Triangles.Num());
        for (const uint32 Index : Art.Triangles)
            Indices.Add(SlateIndex(Index));

        const auto* Brush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
        const auto Resource = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*Brush);
        Elements.PushClip(FSlateClippingZone(Canvas));
        FSlateDrawElement::MakeCustomVerts(Elements, Layer, Resource, Vertices, Indices, nullptr, 0, 0);
        Elements.PopClip();
        return Layer;
    }

private:
    FHistoricalPlate Art;
};
}

FHistoricalBriefingIllustrations DrawHistoricalBriefing(const FMissionAuthoringPreview& Preview)
{
    const FRelief Relief(Preview);
    FPanorama Landscape{Relief, {}};
    Landscape.Draw();
    return {DrawPlan(Relief), MoveTemp(Landscape.Art.Plate)};
}

TSharedRef<SWidget> MakeHistoricalPlate(FHistoricalPlate Plate)
{
    return SNew(SHistoricalPlate, MoveTemp(Plate));
}
