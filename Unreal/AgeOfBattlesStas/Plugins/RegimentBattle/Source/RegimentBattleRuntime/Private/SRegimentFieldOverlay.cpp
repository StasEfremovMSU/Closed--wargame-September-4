#include "SRegimentFieldOverlay.h"
#include "RegimentCommandStyle.h"

#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "SceneView.h"
#include "GameFramework/PlayerController.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/Events.h"
#include "RegimentSpellStatuses.h"
#include "RegimentBattleNotices.h"
#include "RegimentBattleCrisisPresentation.h"
#include "RegimentSiegePotential.h"
#include "SRegimentOfficerDisplay.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "RegimentFieldOverlay"

namespace
{
const FSlateRoundedBoxBrush MarkerFlag(FLinearColor(.018f, .024f, .022f, .92f), 4.f,
    FLinearColor(.35f, .38f, .34f), 1.f);
const FSlateRoundedBoxBrush SelectedFlag(FLinearColor(FColor(22, 25, 29, 249)), 1.f,
    RegimentCommandStyle::Gold, 1.5f);
const FSlateRoundedBoxBrush SpellStatusBox(FLinearColor(FColor::FromHex(TEXT("211A2D91"))), 4.f,
    FLinearColor(FColor::FromHex(TEXT("9F82B670"))), 1.f);
const FLinearColor SpellStatusInk(FColor::FromHex(TEXT("F4DEFFDB")));

int32 PaintSiegePotential(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer,
    const RegimentSiegePotential::FView& View, double Bottom, TArray<FBox2D, TInlineAllocator<12>>& Used,
    TFunctionRef<bool(FVector, FVector2D&)> Project)
{
    using namespace RegimentSiegePotential;
    static const FSlateRoundedBoxBrush Surface(FLinearColor(.018f, .026f, .038f, .94f), 5.f,
        FLinearColor(.29f, .38f, .46f, .86f), 1.f);
    const auto Font = FCoreStyle::GetDefaultFontStyle("Regular", 11);
    const auto Bold = FCoreStyle::GetDefaultFontStyle("Bold", 12);
    const auto Renderer = FSlateApplication::Get().GetRenderer();
    const auto Measure = Renderer->GetFontMeasureService();
    const auto* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
    const double Width = Geometry.GetLocalSize().X;
    constexpr double LegendTop = 16.0;
    constexpr double MarkerTop = 74.0;
    const bool bWalls = View.Mode == EMode::Walls;
    const bool bMotion = View.Mode == EMode::Motion;
    const FText Title = bMotion ? LOCTEXT("MotionFieldTitle", "ДВИЖЕНИЕ")
        : bWalls ? LOCTEXT("SiegeWallTitle", "ОСАДА · СТЕНЫ")
        : View.Mode == EMode::Attack ? LOCTEXT("SiegeAttackTitle", "ОСАДА · АТАКА")
        : LOCTEXT("SiegeDefenseTitle", "ОСАДА · ОБОРОНА");
    const FText Shortcut = bMotion ? LOCTEXT("MotionFieldShortcut", "Ctrl+F7") : LOCTEXT("SiegePotentialShortcut", "Ctrl+F8");
    const FText ScaleText = bMotion ? LOCTEXT("MotionFieldScale", "Стоят · идут · быстро")
        : bWalls ? LOCTEXT("SiegeWallScale", "Ранг 1 — высший · 6 — низший")
        : LOCTEXT("SiegeGroundScale", "0 — низкий · 100 — высокий");
    const FVector2D TitleSize = Measure->Measure(Title, Bold);
    const FVector2D ScaleSize = Measure->Measure(ScaleText, Font);
    const FVector2D KeySize = Measure->Measure(Shortcut, Font);
    const FVector2D PanelSize(
        FMath::Max(TitleSize.X + KeySize.X + 44.0, ScaleSize.X + 80.0), TitleSize.Y + ScaleSize.Y + 19.0);
    const FVector2D PanelAt(FMath::Max(8.0, Width * .43 - PanelSize.X * .5), LegendTop);
    const FBox2D Legend(PanelAt, PanelAt + PanelSize);
    const bool bLegendFits = PanelSize.X + 16.0 <= Width && Legend.Max.Y <= Bottom;
    if (bLegendFits)
        Used.Add(Legend);

    static const FSlateRoundedBoxBrush JamBox(FLinearColor(FColor(59, 24, 42, 248)), 4.f,
        FLinearColor(FColor(255, 142, 175)), 1.f);
    static const FSlateRoundedBoxBrush ClearBox(FLinearColor(FColor(16, 50, 42, 248)), 4.f,
        FLinearColor(FColor(133, 239, 191)), 1.f);
    static const FSlateRoundedBoxBrush ImmobilizedBox(FLinearColor(FColor(29, 34, 66, 248)), 4.f,
        FLinearColor(FColor(166, 181, 255)), 1.f);
    const FLinearColor JamInk(FColor(255, 184, 209));
    const FLinearColor ClearInk(FColor(164, 248, 211));
    const FLinearColor ImmobilizedInk(FColor(187, 200, 255));
    const FBox2D JamLabelArea(FVector2D(6., MarkerTop), FVector2D(Width - 6., Bottom));
    for (const auto& Jam : View.JamMarkers)
    {
        FVector2D At;
        if (!Project(Jam.Location, At) || At.X < 6. || At.X > Width - 6. || At.Y < MarkerTop || At.Y > Bottom)
            continue;
        const auto& AnchorInk = Jam.Blocked || Jam.Climb ? JamInk : Jam.Immobilized ? ImmobilizedInk : ClearInk;
        FSlateDrawElement::MakeLines(Elements, Layer + 2, Geometry.ToPaintGeometry(),
            {At + FVector2D(0., -5.), At + FVector2D(5., 0.), At + FVector2D(0., 5.),
             At + FVector2D(-5., 0.), At + FVector2D(0., -5.)}, ESlateDrawEffect::None, AnchorInk, true, 2.f);
        const auto PaintLabel = [&](const FString& Label, const FSlateRoundedBoxBrush& Box, FLinearColor Ink)
        {
            const FVector2D TextSize = Measure->Measure(Label, Bold);
            const FVector2D LabelSize = TextSize + FVector2D(14., 7.);
            FBox2D Bounds;
            if (!PlaceCourtLabel(At, LabelSize, JamLabelArea, Used, Bounds))
                return;
            Used.Add(Bounds);
            const FVector2D Tail(FMath::Clamp(At.X, Bounds.Min.X + 4., Bounds.Max.X - 4.),
                At.Y > Bounds.Max.Y ? Bounds.Max.Y : Bounds.Min.Y);
            FSlateDrawElement::MakeLines(Elements, Layer + 2, Geometry.ToPaintGeometry(), {Tail, At},
                ESlateDrawEffect::None, Ink, true, 1.f);
            FSlateDrawElement::MakeBox(Elements, Layer + 3,
                Geometry.ToPaintGeometry(LabelSize, FSlateLayoutTransform(Bounds.Min)),
                &Box, ESlateDrawEffect::None, Box.GetTint(FWidgetStyle()));
            FSlateDrawElement::MakeText(Elements, Layer + 4,
                Geometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(Bounds.Min + FVector2D(7., 3.))),
                Label, Bold, ESlateDrawEffect::None, Ink);
        };
        if (Jam.Blocked)
            PaintLabel(FString::Printf(TEXT("Затор · %d"), Jam.Blocked), JamBox, JamInk);
        if (Jam.Immobilized)
            PaintLabel(FString::Printf(TEXT("Обездвижены · %d"), Jam.Immobilized), ImmobilizedBox, ImmobilizedInk);
        if (Jam.Cleared)
            PaintLabel(FString::Printf(TEXT("Сдвинуто · %d"), Jam.Cleared), ClearBox, ClearInk);
        if (Jam.Climb)
            PaintLabel(Jam.Climb->Label(), JamBox, JamInk);
    }

    struct FPlacedLabel
    {
        FVector2D Anchor;
        const FString* Text;
    };
    constexpr int32 MaxLabels = 18;
    TArray<FPlacedLabel, TInlineAllocator<MaxLabels>> PlacedLabels;
    for (const auto& Point : View.Points)
    {
        if (PlacedLabels.Num() >= MaxLabels)
            break;
        FVector2D At;
        if (!Project(Point.Location, At) || At.X < 0. || At.X > Width ||
            At.Y < 0. || At.Y > Geometry.GetLocalSize().Y)
            continue;
        const FLinearColor Color = SiegeHeatColor(Point.Heat);
        const FVector2D TextSize = Measure->Measure(Point.Label, Font);
        const FVector2D LabelSize = TextSize + FVector2D(14., 7.);
        FBox2D Bounds;
        if (Point.bCourt)
        {
            const FBox2D LabelArea(FVector2D(6., MarkerTop), FVector2D(Width - 6., Bottom));
            if (!PlaceCourtLabel(At, LabelSize, LabelArea, Used, Bounds))
                continue;
        }
        else
        {
            if (At.X < 8. || At.X > Width - 8. || At.Y < MarkerTop || At.Y > Bottom ||
                (bLegendFits && Legend.IsInside(At)))
                continue;
            constexpr double RepeatDistance = 150.0;
            if (PlacedLabels.ContainsByPredicate([&](const FPlacedLabel& Prior)
            {
                const FVector2D Delta = Prior.Anchor - At;
                return (FMath::Abs(Delta.X) < 52.0 && FMath::Abs(Delta.Y) < 25.0) ||
                    (Delta.SizeSquared() < FMath::Square(RepeatDistance) && *Prior.Text == Point.Label);
            }))
                continue;
            if (!RegimentSpellStatuses::PlaceLabel(At, LabelSize, Width, MarkerTop, Bottom, Used, Bounds) ||
                FMath::Abs(Bounds.GetCenter().Y - At.Y) > 48.0)
                continue;
        }
        PlacedLabels.Add({At, &Point.Label});
        Used.Add(Bounds);
        const FVector2D Tail(FMath::Clamp(At.X, Bounds.Min.X + 4.0, Bounds.Max.X - 4.0),
            At.Y > Bounds.Max.Y ? Bounds.Max.Y : Bounds.Min.Y);
        FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(), {Tail, At},
            ESlateDrawEffect::None, Color.CopyWithNewOpacity(.8f), true, 1.f);
        FSlateDrawElement::MakeBox(Elements, Layer + 3, Geometry.ToPaintGeometry(LabelSize, FSlateLayoutTransform(Bounds.Min)),
            &Surface, ESlateDrawEffect::None, Surface.GetTint(FWidgetStyle()));
        FSlateDrawElement::MakeText(Elements, Layer + 4,
            Geometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(Bounds.Min + FVector2D(7., 3.))),
            Point.Label, Font, ESlateDrawEffect::None, FLinearColor(FColor(245, 240, 218)));
    }

    TSet<FIntPoint> ArrowCells;
    for (const auto& Patch : View.Patches)
    {
        if (Patch.Direction.IsZero())
            continue;
        FVector2D At, Tip;
        if (!Project(Patch.Center, At) || !Project(Patch.Center + Patch.Direction, Tip) ||
            At.X < 10. || At.X > Width - 10. || At.Y < MarkerTop || At.Y > Bottom ||
            Used.ContainsByPredicate([&](const FBox2D& Bounds) { return Bounds.ExpandBy(7.).IsInside(At); }))
            continue;
        const FVector2D Delta = Tip - At;
        if (Delta.SizeSquared() < FMath::Square(7.))
            continue;
        bool bOccupied = false;
        ArrowCells.Add(FIntPoint(FMath::FloorToInt(At.X / 39.), FMath::FloorToInt(At.Y / 39.)), &bOccupied);
        if (bOccupied)
            continue;
        const FVector2D Direction = Delta.GetSafeNormal();
        const FVector2D Side(-Direction.Y, Direction.X);
        Tip = At + Direction * FMath::Min(25., Delta.Size());
        const FVector2D Wings = Tip - Direction * 5.;
        const FLinearColor Ink = FMath::Lerp(Patch.Color, FLinearColor::White, .55f).CopyWithNewOpacity(.82f);
        FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(), {At, Tip},
            ESlateDrawEffect::None, Ink, true, 1.4f);
        FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(), {Wings + Side * 3., Tip, Wings - Side * 3.},
            ESlateDrawEffect::None, Ink, true, 1.4f);
    }

    if (!bLegendFits)
        return Layer + 4;

    FSlateDrawElement::MakeBox(Elements, Layer + 6, Geometry.ToPaintGeometry(PanelSize, FSlateLayoutTransform(PanelAt)),
        &Surface, ESlateDrawEffect::None, Surface.GetTint(FWidgetStyle()));
    FSlateDrawElement::MakeText(Elements, Layer + 7,
        Geometry.ToPaintGeometry(TitleSize, FSlateLayoutTransform(PanelAt + FVector2D(10., 6.))),
        Title, Bold, ESlateDrawEffect::None, FLinearColor(FColor(245, 240, 218)));
    FSlateDrawElement::MakeText(Elements, Layer + 7, Geometry.ToPaintGeometry(KeySize,
        FSlateLayoutTransform(PanelAt + FVector2D(PanelSize.X - KeySize.X - 10., 7.))),
        Shortcut, Font, ESlateDrawEffect::None, FLinearColor(FColor(160, 202, 232)));
    const FVector2D ScaleAt = PanelAt + FVector2D(10., TitleSize.Y + 10.);
    const int32 Swatches = bWalls ? 6 : 5;
    const double SwatchWidth = 50. / Swatches;
    for (int32 Index = 0; Index < Swatches; ++Index)
    {
        const float Heat = float(Index) / (Swatches - 1);
        FSlateDrawElement::MakeBox(Elements, Layer + 7, Geometry.ToPaintGeometry(FVector2D(SwatchWidth, 5.),
            FSlateLayoutTransform(ScaleAt + FVector2D(Index * SwatchWidth, ScaleSize.Y * .5 - 2.5))),
            White, ESlateDrawEffect::None, bMotion ? MotionColor(Index) : SiegeHeatColor(bWalls ? 1.f - Heat : Heat));
    }
    FSlateDrawElement::MakeText(Elements, Layer + 7,
        Geometry.ToPaintGeometry(ScaleSize, FSlateLayoutTransform(ScaleAt + FVector2D(59., 0.))),
        ScaleText, Font, ESlateDrawEffect::None, FLinearColor(FColor(214, 225, 233)));
    return Layer + 7;
}

int32 PaintFieldPotential(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer,
    const RegimentSiegePotential::FView& View, double Bottom, TArray<FBox2D, TInlineAllocator<12>>& Used,
    TFunctionRef<bool(FVector, FVector2D&)> Project)
{
    using namespace RegimentSiegePotential;
    static const FSlateRoundedBoxBrush Surface(FLinearColor(.018f, .026f, .038f, .95f), 5.f,
        FLinearColor(.29f, .38f, .46f, .9f), 1.f);
    const auto Font = FCoreStyle::GetDefaultFontStyle("Regular", 11);
    const auto Bold = FCoreStyle::GetDefaultFontStyle("Bold", 12);
    const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    const auto* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
    const FLinearColor Ink(FColor(245, 240, 218));
    const FLinearColor RouteInk(FColor(255, 242, 180));
    const double Width = Geometry.GetLocalSize().X;
    const auto Text = [&](const FText& Value, const FSlateFontInfo& Style, FVector2D At, FLinearColor Color)
    {
        FSlateDrawElement::MakeText(Elements, Layer + 7, Geometry.ToPaintGeometry(Measure->Measure(Value, Style),
            FSlateLayoutTransform(At)), Value, Style, ESlateDrawEffect::None, Color);
    };

    const FText Title = LOCTEXT("FieldPotentialTitle", "ПОЛЕ · ВОЗМОЖНОСТИ");
    const FText Key = LOCTEXT("FieldPotentialShortcut", "Ctrl+F8");
    const FText Scale[] = {LOCTEXT("FieldHot", "Высокий"), LOCTEXT("FieldCool", "Низкий"), LOCTEXT("FieldRejected", "Закрыт")};
    const FLinearColor Swatch[] = {FieldHeatColor(1.f), FieldHeatColor(0.f), FieldRejectedColor()};
    const double TitleHeight = Measure->Measure(Title, Bold).Y;
    const double FontHeight = Measure->Measure(Key, Font).Y;
    const double KeyWidth = Measure->Measure(Key, Font).X;
    double ScaleWidth = 0.;
    for (const FText& Entry : Scale)
        ScaleWidth += Measure->Measure(Entry, Font).X + 27.;
    const FVector2D PanelSize(20. + FMath::Max3<double>(ScaleWidth, Measure->Measure(View.FieldStatus, Font).X,
        Measure->Measure(Title, Bold).X + KeyWidth + 18.), TitleHeight + FontHeight * 2. + 24.);
    const FVector2D PanelAt(FMath::Max(8., Width * .43 - PanelSize.X * .5), 16.);
    double MarkerTop = 16.;
    if (PanelAt.X + PanelSize.X <= Width - 8. && PanelAt.Y + PanelSize.Y <= Bottom)
    {
        Used.Emplace(PanelAt, PanelAt + PanelSize);
        FSlateDrawElement::MakeBox(Elements, Layer + 6, Geometry.ToPaintGeometry(PanelSize, FSlateLayoutTransform(PanelAt)),
            &Surface, ESlateDrawEffect::None, Surface.GetTint(FWidgetStyle()));
        Text(Title, Bold, PanelAt + FVector2D(10., 6.), Ink);
        Text(Key, Font, PanelAt + FVector2D(PanelSize.X - KeyWidth - 10., 7.), FLinearColor(FColor(160, 202, 232)));
        FVector2D At = PanelAt + FVector2D(10., TitleHeight + 10.);
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Scale); ++Index)
        {
            FSlateDrawElement::MakeBox(Elements, Layer + 7, Geometry.ToPaintGeometry(FVector2D(9., 7.),
                FSlateLayoutTransform(At + FVector2D(0., (FontHeight - 7.) * .5))),
                White, ESlateDrawEffect::None, Swatch[Index]);
            Text(Scale[Index], Font, At + FVector2D(14., 0.), Ink);
            At.X += Measure->Measure(Scale[Index], Font).X + 27.;
        }
        Text(View.FieldStatus, Font, PanelAt + FVector2D(10., TitleHeight + FontHeight + 15.), RouteInk);
        MarkerTop = PanelAt.Y + PanelSize.Y + 4.;
    }

    const FBox2D LabelArea(FVector2D(6., MarkerTop), FVector2D(Width - 6., Bottom));
    for (int32 Priority = 0; Priority < 3; ++Priority)
        for (const auto& Marker : View.FieldMarkers)
        {
            const int32 MarkerPriority = Marker.bPreferred ? 0 : Marker.bRejected ? 1 : 2;
            if (MarkerPriority != Priority)
                continue;
            FVector2D At;
            if (!Project(Marker.Location, At) || !LabelArea.IsInside(At))
                continue;
            const auto& Style = Marker.bPreferred ? Bold : Font;
            const FText Label = Marker.bRejected
                ? FText::Format(LOCTEXT("FieldMarkerReason", "{0} · {1}"), Marker.Sector, Marker.Reason) : Marker.Sector;
            const auto Size = FVector2D(Measure->Measure(Label, Style)) + FVector2D(14., 7.);
            FBox2D Bounds;
            if (!PlaceCourtLabel(At, Size, LabelArea, Used, Bounds) || (Bounds.GetCenter() - At).SizeSquared() > FMath::Square(115.))
                continue;
            Used.Add(Bounds);
            const auto Tint = Marker.bPreferred ? RouteInk : Marker.Color;
            const FVector2D Tail(FMath::Clamp(At.X, Bounds.Min.X + 4., Bounds.Max.X - 4.),
                At.Y > Bounds.Max.Y ? Bounds.Max.Y : Bounds.Min.Y);
            FSlateDrawElement::MakeLines(Elements, Layer + 5, Geometry.ToPaintGeometry(),
                {At, Tail}, ESlateDrawEffect::None, Tint, true, Marker.bPreferred ? 1.8f : 1.f);
            FSlateDrawElement::MakeBox(Elements, Layer + 6, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Bounds.Min)),
                Marker.bPreferred ? &SelectedFlag : &Surface, ESlateDrawEffect::None, FLinearColor::White);
            Text(Label, Style, Bounds.Min + FVector2D(7., 3.), Tint);
        }
    return Layer + 7;
}

FLinearColor LineColor(ERegimentFieldLineKind Kind)
{
    switch (Kind)
    {
    case ERegimentFieldLineKind::Blocked:
    case ERegimentFieldLineKind::BlockedFront:
    case ERegimentFieldLineKind::BlockedHeading:
    case ERegimentFieldLineKind::Conflict: return FLinearColor(FColor::FromHex(TEXT("FF9579")));
    case ERegimentFieldLineKind::Front:
    case ERegimentFieldLineKind::Heading: return FLinearColor(FColor::FromHex(TEXT("FFDA8F")));
    case ERegimentFieldLineKind::OrderRecipient: return FLinearColor(FColor::FromHex(TEXT("79CAFF")));
    case ERegimentFieldLineKind::OrderTarget: return FLinearColor(FColor::FromHex(TEXT("FFDA8F")));
    case ERegimentFieldLineKind::Pending: return FLinearColor(FColor::FromHex(TEXT("BDD3EE")));
    case ERegimentFieldLineKind::Fire: return FLinearColor(FColor::FromHex(TEXT("F6D698")));
    case ERegimentFieldLineKind::FireFriendly: return FLinearColor(FColor::FromHex(TEXT("52B6FF")));
    case ERegimentFieldLineKind::FireMelee: return FLinearColor(FColor::FromHex(TEXT("D493FF")));
    case ERegimentFieldLineKind::FireRisk: return FLinearColor(FColor::FromHex(TEXT("FFAA59")));
    case ERegimentFieldLineKind::FireBlocked: return FLinearColor(FColor::FromHex(TEXT("CA7771")));
    case ERegimentFieldLineKind::ArtillerySector: return FLinearColor(.97f, .70f, .28f, .62f);
    case ERegimentFieldLineKind::ArtilleryForecast: return FLinearColor(1.f, .82f, .43f);
    default: return FLinearColor(FColor::FromHex(TEXT("7AE5D6")));
    }
}

bool ClipFieldLine(FVector2D Start, FVector2D End, FVector2D Size, double& Begin, double& Finish)
{
    const FVector2D Delta = End - Start;
    for (int32 Axis = 0; Axis < 2; ++Axis)
    {
        const double At = Axis == 0 ? Start.X : Start.Y;
        const double Change = Axis == 0 ? Delta.X : Delta.Y;
        const double Extent = Axis == 0 ? Size.X : Size.Y;
        if (FMath::IsNearlyZero(Change))
        {
            if (At < 0.0 || At > Extent)
                return false;
            continue;
        }
        const double Near = -At / Change;
        const double Far = (Extent - At) / Change;
        Begin = FMath::Max(Begin, FMath::Min(Near, Far));
        Finish = FMath::Min(Finish, FMath::Max(Near, Far));
        if (Begin >= Finish)
            return false;
    }
    return true;
}

void PaintPotentialSurface(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer,
    const RegimentSiegePotential::FView& View, TFunctionRef<bool(FVector, FVector2D&)> Project,
    const FVector& Eye, const FVector& ViewDirection, double NearDepth)
{
    if (View.SurfaceTriangles.IsEmpty())
        return;

    const auto* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
    const auto Resource = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*White);
    const auto Transform = Geometry.GetAccumulatedRenderTransform();
    const auto Size = Geometry.GetLocalSize();
    const FBox2D ViewBounds(FVector2D::ZeroVector, Size);
    TArray<FSlateVertex> Vertices;
    TArray<SlateIndex> Indices;
    TArray<FVector2D> Projected;
    TBitArray<> Visible;
    Vertices.Reserve(View.SurfaceVertices.Num());
    Indices.Reserve(View.SurfaceTriangles.Num() * 3);
    Projected.SetNumUninitialized(View.SurfaceVertices.Num());
    Visible.Init(false, View.SurfaceVertices.Num());
    for (int32 Index = 0; Index < View.SurfaceVertices.Num(); ++Index)
    {
        const auto& Vertex = View.SurfaceVertices[Index];
        FVector2D Pixel = FVector2D::ZeroVector;
        Visible[Index] = FVector::DotProduct(Vertex.Location - Eye, ViewDirection) >= NearDepth &&
            Project(Vertex.Location, Pixel);
        Projected[Index] = Pixel;
        Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, FVector2f(Pixel),
            FVector2f(.5f, .5f), FVector2f::ZeroVector, Vertex.Color));
    }
    for (const auto& Triangle : View.SurfaceTriangles)
    {
        if (!Visible[Triangle.X] || !Visible[Triangle.Y] || !Visible[Triangle.Z])
            continue;
        FBox2D Bounds(Projected[Triangle.X], Projected[Triangle.X]);
        Bounds += Projected[Triangle.Y];
        Bounds += Projected[Triangle.Z];
        if (ViewBounds.Intersect(Bounds))
            Indices.Append({SlateIndex(Triangle.X), SlateIndex(Triangle.Y), SlateIndex(Triangle.Z)});
    }
    // The core caps the grid below 8,000 vertices. Only faces on enclosure boundaries add vertices.
    if (!Indices.IsEmpty())
        FSlateDrawElement::MakeCustomVerts(Elements, Layer, Resource, Vertices, Indices, nullptr, 0, 0);
}

void PaintFieldPatches(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer,
    const RegimentSiegePotential::FView& View, TFunctionRef<bool(FVector, FVector2D&)> Project,
    const FVector& Eye, const FVector& ViewDirection, double NearDepth)
{
    using namespace RegimentSiegePotential;
    const auto* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
    const auto Resource = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*White);
    const auto Transform = Geometry.GetAccumulatedRenderTransform();
    const auto Size = Geometry.GetLocalSize();
    const FBox2D ViewBounds(FVector2D::ZeroVector, Size);
    constexpr int32 VerticesPerPatch = 1 + 2 * PatchSides;
    TArray<FSlateVertex> Vertices;
    TArray<SlateIndex> Indices;
    const auto Flush = [&]
    {
        if (Indices.IsEmpty())
            return;
        FSlateDrawElement::MakeCustomVerts(Elements, Layer, Resource, Vertices, Indices, nullptr, 0, 0);
        Vertices.Reset();
        Indices.Reset();
    };

    for (const auto& Patch : View.Patches)
    {
        FVector2D Center;
        if (!Project(Patch.Center, Center))
            continue;
        FBox2D Bounds(Center, Center);
        FVector2D Rim[PatchSides];
        bool bComplete = true;
        for (int32 Side = 0; Side < PatchSides; ++Side)
        {
            if (!Project(Patch.Rim[Side], Rim[Side]))
            {
                bComplete = false;
                break;
            }
            Bounds += Rim[Side];
        }
        if (!bComplete || !ViewBounds.Intersect(Bounds))
            continue;
        if (int64(Vertices.Num()) + VerticesPerPatch > int64(TNumericLimits<SlateIndex>::Max()))
            Flush();
        const SlateIndex First = SlateIndex(Vertices.Num());
        const auto Vertex = [&](FVector2D At, float Opacity)
        {
            Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, FVector2f(At),
                FVector2f(.5f, .5f), FVector2f::ZeroVector,
                Patch.Color.CopyWithNewOpacity(Patch.Color.A * Opacity).ToFColor(true)));
        };
        Vertex(Center, 1.f);
        for (const FVector2D& At : Rim)
            Vertex(FMath::Lerp(Center, At, .56), .58f);
        for (const FVector2D& At : Rim)
            Vertex(At, 0.f);

        for (int32 Side = 0; Side < PatchSides; ++Side)
        {
            const SlateIndex In = SlateIndex(First + 1 + Side);
            const SlateIndex NextIn = SlateIndex(First + 1 + (Side + 1) % PatchSides);
            const SlateIndex Out = SlateIndex(In + PatchSides);
            const SlateIndex NextOut = SlateIndex(NextIn + PatchSides);
            Indices.Append({First, In, NextIn, In, Out, NextOut, In, NextOut, NextIn});
        }
    }
    Flush();

    const bool bField = View.Mode == EMode::Field;
    const FLinearColor RouteInk(bField ? FColor(255, 242, 180) : FColor(166, 244, 241, 150));
    for (const auto& Route : View.Routes)
    {
        double SinceArrow = 0.;
        for (int32 Index = 1; Index < Route.Num(); ++Index)
        {
            FVector FromWorld = Route[Index - 1];
            FVector ToWorld = Route[Index];
            const double FromDepth = FVector::DotProduct(FromWorld - Eye, ViewDirection);
            const double ToDepth = FVector::DotProduct(ToWorld - Eye, ViewDirection);
            if (FromDepth < NearDepth && ToDepth < NearDepth)
                continue;
            if (FromDepth < NearDepth)
                FromWorld = FMath::Lerp(FromWorld, ToWorld, (NearDepth - FromDepth) / (ToDepth - FromDepth));
            else if (ToDepth < NearDepth)
                ToWorld = FMath::Lerp(ToWorld, FromWorld, (NearDepth - ToDepth) / (FromDepth - ToDepth));
            FVector2D From, To;
            double Begin = 0., Finish = 1.;
            if (!Project(FromWorld, From) || !Project(ToWorld, To) || !ClipFieldLine(From, To, Size, Begin, Finish))
                continue;
            const FVector2D Start = FMath::Lerp(From, To, Begin);
            const FVector2D End = FMath::Lerp(From, To, Finish);
            if (Start.Equals(End, .05))
                continue;
            if (bField)
                FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(), {Start, End},
                    ESlateDrawEffect::None, FLinearColor(.06f, .05f, .03f, .87f), true, 4.6f);
            FSlateDrawElement::MakeLines(Elements, Layer + (bField ? 2 : 1), Geometry.ToPaintGeometry(), {Start, End},
                ESlateDrawEffect::None, RouteInk, true, bField ? 2.6f : 1.55f);
            SinceArrow += (End - Start).Size();
            if (bField && SinceArrow >= 8. && (SinceArrow > 62. || (Index == Route.Num() - 1 && Finish == 1.)))
            {
                const auto Direction = (End - Start).GetSafeNormal();
                const FVector2D Side(-Direction.Y, Direction.X);
                const FVector2D Base = End - Direction * 8.;
                FSlateDrawElement::MakeLines(Elements, Layer + 2, Geometry.ToPaintGeometry(),
                    {Base + Side * 4., End, Base - Side * 4.}, ESlateDrawEffect::None, RouteInk, true, 2.4f);
                SinceArrow = 0.;
            }
        }
    }
}
}

bool RegimentSpellStatuses::PlaceLabel(FVector2D Anchor, FVector2D Size, double ViewWidth, double Top, double Bottom,
    TConstArrayView<FBox2D> Used, FBox2D& Bounds)
{
    constexpr double Margin = 6.0;
    constexpr double Leader = 12.0;
    if (Anchor.X < 0.0 || Anchor.X > ViewWidth || Anchor.Y < Top || Anchor.Y > Bottom ||
        Size.X + 2.0 * Margin > ViewWidth)
        return false;

    const double X = FMath::Clamp(Anchor.X - Size.X * .5, Margin, ViewWidth - Size.X - Margin);
    for (bool bAbove : {true, false})
    {
        double Y = bAbove ? Anchor.Y - Size.Y - Leader : Anchor.Y + Leader;
        while (Y >= Top && Y + Size.Y <= Bottom)
        {
            const FBox2D Candidate(FVector2D(X, Y), FVector2D(X, Y) + Size);
            const auto* Overlap = Used.FindByPredicate([&Candidate](const auto& Other)
            {
                return Other.Intersect(Candidate);
            });
            if (!Overlap)
            {
                Bounds = Candidate;
                return true;
            }
            Y = bAbove ? Overlap->Min.Y - Size.Y - 4.0 : Overlap->Max.Y + 4.0;
        }
    }
    return false;
}

void SRegimentFieldOverlay::Construct(const FArguments& Args)
{
    Owner = Args._Owner;
    Lines = Args._Lines;
    Cards = Args._Cards;
    SetVisibility(TAttribute<EVisibility>::CreateLambda([Weak = Owner]
    {
        const auto* Battle = Cast<ARegimentBattleField>(Weak.Get());
        return Battle && Battle->CanSelectBattleMarker() && !Battle->IsSiegePotentialMapOpen()
            ? EVisibility::Visible : EVisibility::HitTestInvisible;
    }));
    ForceVolatile(true);
}

FReply SRegimentFieldOverlay::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
    return SelectMarker(Geometry, Event, false);
}

FReply SRegimentFieldOverlay::OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event)
{
    return SelectMarker(Geometry, Event, true);
}

FReply SRegimentFieldOverlay::SelectMarker(const FGeometry& Geometry, const FPointerEvent& Event, bool bFollowCamera)
{
    auto* Battle = Cast<ARegimentBattleField>(Owner.Get());
    if (!Battle || !Battle->CanSelectBattleMarker() || Battle->IsSiegePotentialMapOpen() ||
        Event.GetEffectingButton() != EKeys::LeftMouseButton)
        return FReply::Unhandled();
    const auto Point = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
    const auto* Hit = MarkerHits.FindByPredicate([Point](const auto& Marker) { return Marker.Bounds.IsInside(Point); });
    if (!Hit)
    {
        Battle->SelectRegimentCard(0, false);
        return FReply::Unhandled();
    }
    Battle->SelectRegimentCard(Hit->Id, bFollowCamera);
    return FReply::Handled();
}

int32 SRegimentFieldOverlay::OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
    FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const
{
    MarkerHits.Reset();
    const auto* World = Owner.IsValid() ? Owner->GetWorld() : nullptr;
    const auto* Controller = World ? World->GetFirstPlayerController() : nullptr;
    if (!Controller)
        return Layer;
    const auto Segments = Lines ? Lines() : TConstArrayView<FRegimentFieldLine>();
    const auto* Field = Cast<ARegimentBattleField>(Owner.Get());
    const auto Artillery = Field ? Field->GetArtilleryLines() : TConstArrayView<FRegimentFieldLine>();
    const auto Units = Cards ? Cards() : TConstArrayView<FRegimentFieldCard>();
    const auto SpellStatuses = Field ? Field->GetSpellStatuses() : TConstArrayView<FRegimentSpellStatus>();
    const auto* SiegePotential = Field ? Field->GetSiegePotentialView() : nullptr;
    if (Segments.IsEmpty() && Artillery.IsEmpty() && Units.IsEmpty() && SpellStatuses.IsEmpty() && !SiegePotential)
        return Layer;
    int32 Width = 0, Height = 0;
    Controller->GetViewportSize(Width, Height);
    if (Width <= 0 || Height <= 0)
        return Layer;
    const FVector2D Size = Geometry.GetLocalSize();
    const FVector2D Scale = Size / FVector2D(Width, Height);
    FVector Eye;
    FRotator ViewRotation;
    Controller->GetPlayerViewPoint(Eye, ViewRotation);
    const FVector ViewDirection = ViewRotation.Vector();
    constexpr double NearDepth = 12.0;
    FSceneViewProjectionData Projection;
    const auto* Player = SiegePotential ? Controller->GetLocalPlayer() : nullptr;
    const bool bCachedProjection = Player && Player->ViewportClient &&
        Player->GetProjectionData(Player->ViewportClient->Viewport, Projection);
    const auto ViewMatrix = bCachedProjection ? Projection.ComputeViewProjectionMatrix() : FMatrix::Identity;
    const FIntRect ViewRect = bCachedProjection ? Projection.GetConstrainedViewRect() : FIntRect();
    const auto Project = [&](FVector Location, FVector2D& Point)
    {
        if (bCachedProjection)
        {
            if (!FSceneView::ProjectWorldToScreen(Location, ViewRect, ViewMatrix, Point))
                return false;
            Point -= FVector2D(ViewRect.Min.X, ViewRect.Min.Y);
        }
        else if (!Controller->ProjectWorldLocationToScreen(Location, Point, true))
            return false;
        Point *= Scale;
        return !Point.ContainsNaN();
    };
    if (SiegePotential)
    {
        PaintPotentialSurface(Geometry, Elements, Layer, *SiegePotential, Project, Eye, ViewDirection, NearDepth);
        PaintFieldPatches(Geometry, Elements, Layer, *SiegePotential, Project, Eye, ViewDirection, NearDepth);
    }
    const auto Sector = Field ? Field->GetArtillerySector() : TConstArrayView<FVector>();
    if (Sector.Num() >= 3)
    {
        TArray<FSlateVertex> Vertices;
        TArray<SlateIndex> Indices;
        Vertices.Reserve(4 * (Sector.Num() - 2));
        Indices.Reserve(6 * (Sector.Num() - 2));
        const auto Depth = [&](const FVector& Point) { return FVector::DotProduct(Point - Eye, ViewDirection) - NearDepth; };
        const auto Transform = Geometry.GetAccumulatedRenderTransform();
        for (int32 Index = 2; Index < Sector.Num(); ++Index)
        {
            const FVector Triangle[] = {Sector[0], Sector[Index - 1], Sector[Index]};
            TArray<FVector, TInlineAllocator<4>> Clipped;
            FVector Previous = Triangle[2];
            double PrevDepth = Depth(Previous);
            for (const FVector& Point : Triangle)
            {
                const double CurrentDepth = Depth(Point);
                if ((PrevDepth < 0.0) != (CurrentDepth < 0.0))
                    Clipped.Add(FMath::Lerp(Previous, Point, PrevDepth / (PrevDepth - CurrentDepth)));
                if (CurrentDepth >= 0.0)
                    Clipped.Add(Point);
                Previous = Point;
                PrevDepth = CurrentDepth;
            }
            if (Clipped.Num() < 3)
                continue;
            TArray<FVector2D, TInlineAllocator<4>> Projected;
            for (const auto& Point : Clipped)
            {
                FVector2D Pixel;
                if (Controller->ProjectWorldLocationToScreen(Point, Pixel, true) && !Pixel.ContainsNaN())
                    Projected.Add(Pixel * Scale);
            }
            if (Projected.Num() != Clipped.Num())
                continue;
            const SlateIndex First = SlateIndex(Vertices.Num());
            for (const FVector2D& Pixel : Projected)
                Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, FVector2f(Pixel),
                    FVector2f(.5f, .5f), FVector2f::ZeroVector, FColor(247, 180, 68, 44)));
            for (int32 Corner = 2; Corner < Projected.Num(); ++Corner)
            {
                Indices.Add(First);
                Indices.Add(SlateIndex(First + Corner - 1));
                Indices.Add(SlateIndex(First + Corner));
            }
        }
        if (!Indices.IsEmpty())
        {
            const auto* Brush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
            const auto Resource = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*Brush);
            FSlateDrawElement::MakeCustomVerts(Elements, Layer, Resource, Vertices, Indices, nullptr, 0, 0);
        }
    }
    const auto Stroke = [&](const TArray<FVector2D>& Points, const FLinearColor& Tint, float Thickness)
    {
        FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), Points,
            ESlateDrawEffect::None, FLinearColor(.008f, .017f, .022f, .84f), true, Thickness + 2.5f);
        FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(), Points,
            ESlateDrawEffect::None, Tint, true, Thickness);
    };

    for (int32 Index = 0; Index < Segments.Num() + Artillery.Num(); ++Index)
    {
        const auto& Segment = Index < Segments.Num() ? Segments[Index] : Artillery[Index - Segments.Num()];
        FVector FromWorld = Segment.From;
        FVector ToWorld = Segment.To;
        const double FromDepth = FVector::DotProduct(FromWorld - Eye, ViewDirection);
        const double ToDepth = FVector::DotProduct(ToWorld - Eye, ViewDirection);
        if (FromDepth < NearDepth && ToDepth < NearDepth)
            continue;
        if (FromDepth < NearDepth)
            FromWorld = FMath::Lerp(FromWorld, ToWorld, (NearDepth - FromDepth) / (ToDepth - FromDepth));
        else if (ToDepth < NearDepth)
            ToWorld = FMath::Lerp(ToWorld, FromWorld, (NearDepth - ToDepth) / (FromDepth - ToDepth));
        FVector2D From, To;
        if (!Controller->ProjectWorldLocationToScreen(FromWorld, From, true) ||
            !Controller->ProjectWorldLocationToScreen(ToWorld, To, true))
            continue;
        From *= Scale;
        To *= Scale;
        // A route can start on its first waypoint. Slate's antialiased batch needs a visible segment.
        if (From.ContainsNaN() || To.ContainsNaN() || From.Equals(To, .05))
            continue;
        double Begin = 0.0;
        double Finish = 1.0;
        if (!ClipFieldLine(From, To, Size, Begin, Finish))
            continue;
        const auto Delta = To - From;
        const double Length = Delta.Size();
        const FVector2D Direction = Delta / Length;
        const FVector2D Normal(-Direction.Y, Direction.X);
        const auto VisibleFrom = From + Delta * Begin;
        const auto VisibleTo = From + Delta * Finish;
        if (VisibleFrom.Equals(VisibleTo, .05))
            continue;
        const auto Kind = Segment.Kind;
        const auto Tint = LineColor(Kind);
        using Line = ERegimentFieldLineKind;
        if (Kind == Line::ArtillerySector || Kind == Line::ArtilleryForecast)
        {
            const auto Trace = [&](FVector2D Start, FVector2D End, float Width)
            {
                FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(), {Start, End},
                    ESlateDrawEffect::None, Tint, true, Width);
            };
            if (Kind == Line::ArtillerySector)
                Trace(VisibleFrom, VisibleTo, 1.15f);
            else
            {
                const double First = Begin * Length;
                const double Last = Finish * Length;
                const double Period = FMath::Max(7.0, (Last - First) / 45.0);
                for (double Offset = FMath::CeilToDouble(First / Period) * Period; Offset < Last; Offset += Period)
                {
                    const double End = FMath::Min(Last, Offset + 3.0);
                    if (End - Offset >= .7)
                        Trace(From + Direction * Offset, From + Direction * End, 1.55f);
                }
            }
            continue;
        }
        if (Kind == Line::Blocked || Kind == Line::Pending)
        {
            const double First = Begin * Length;
            const double Last = Finish * Length;
            const double Period = FMath::Max(17.0, (Last - First) / 28.0);
            const double Dash = Period * (Kind == Line::Blocked ? .46 : .65);
            for (double Offset = FMath::FloorToDouble(First / Period) * Period; Offset < Last; Offset += Period)
            {
                const double Start = FMath::Max(First, Offset);
                const double End = FMath::Min(Last, Offset + Dash);
                if (End - Start >= 1.0)
                    Stroke({From + Direction * Start, From + Direction * End}, Tint, 2.f);
            }
            continue;
        }

        const bool bFront = Kind == Line::Front || Kind == Line::BlockedFront;
        const bool bHeading = Kind == Line::Heading || Kind == Line::BlockedHeading;
        Stroke({VisibleFrom, VisibleTo}, Tint, bFront ? 3.5f : bHeading || Kind == Line::Conflict ? 2.8f : 2.2f);
        if (bFront && Length > 8.0)
        {
            const auto Cap = Normal * FMath::Min(6.5, Length * .3);
            if (Begin == 0.0 && FromDepth >= NearDepth)
                Stroke({From - Cap, From + Cap}, Tint, 2.8f);
            if (Finish == 1.0 && ToDepth >= NearDepth)
                Stroke({To - Cap, To + Cap}, Tint, 2.8f);
        }
        else if (bHeading && Finish == 1.0 && ToDepth >= NearDepth && Length >= 7.0)
        {
            const double Wing = FMath::Min(13.0, Length * .48);
            const auto Root = To - Direction * Wing;
            Stroke({Root + Normal * (Wing * .65), To, Root - Normal * (Wing * .65)}, Tint, 2.8f);
        }
        else if (Kind == Line::Route && (VisibleTo - VisibleFrom).SizeSquared() > FMath::Square(88.0))
        {
            const auto Tip = FMath::Lerp(VisibleFrom, VisibleTo, .58);
            const auto Root = Tip - Direction * 8.0;
            Stroke({Root + Normal * 4.0, Tip, Root - Normal * 4.0}, Tint, 1.8f);
        }
    }
    if (!SiegePotential && Units.IsEmpty() && SpellStatuses.IsEmpty())
        return Layer + 3;
    constexpr double Top = 78.0;
    const double Bottom = Size.Y - (Field && Field->OfficerCommandsOpen() ? 230.0 :
        Field && Field->GetOfficerControlState().bActive ? 98.0 : 66.0);
    if (SiegePotential && RegimentSiegePotential::IsMapMode(SiegePotential->Mode))
    {
        TArray<FBox2D, TInlineAllocator<12>> Used;
        return PaintSiegePotential(Geometry, Elements, Layer, *SiegePotential, Bottom, Used, Project);
    }

    auto Used = PaintRegimentMarkers(Geometry, Elements, Layer, Units, Field ? Field->GetSelectedRegimentCard() : 0,
        Field && Field->CanSelectBattleMarker(), Project);
    const bool bFieldPotential = SiegePotential && SiegePotential->Mode == RegimentSiegePotential::EMode::Field;
    const int32 FieldLayer = bFieldPotential
        ? PaintFieldPotential(Geometry, Elements, Layer, *SiegePotential, Bottom, Used, Project) : Layer + 3;
    if (SpellStatuses.IsEmpty())
        return SiegePotential && !bFieldPotential
            ? PaintSiegePotential(Geometry, Elements, Layer, *SiegePotential, Bottom, Used, Project) : FieldLayer;

    const auto Font = FCoreStyle::GetDefaultFontStyle("Regular", 11);
    const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    for (const auto& Status : SpellStatuses)
    {
        FVector2D Anchor;
        if (!Controller->ProjectWorldLocationToScreen(Status.Location, Anchor, true) || Anchor.ContainsNaN())
            continue;
        Anchor *= Scale;
        if (Anchor.X < 0.0 || Anchor.X > Size.X || Anchor.Y < Top || Anchor.Y > Bottom)
            continue;

        TArray<FVector2D, TInlineAllocator<2>> TextSizes;
        FVector2D PanelSize(0.0, 6.0);
        for (const FText& Name : Status.Names)
        {
            const FVector2D TextSize = Measure->Measure(Name, Font);
            TextSizes.Add(TextSize);
            PanelSize.X = FMath::Max(PanelSize.X, TextSize.X + 10.0);
            PanelSize.Y += TextSize.Y + 1.0;
        }
        FBox2D Bounds;
        if (!RegimentSpellStatuses::PlaceLabel(Anchor, PanelSize, Size.X, Top, Bottom, Used, Bounds))
            continue;
        Used.Add(Bounds);

        const FVector2D At = Bounds.Min;
        const double TailY = Anchor.Y > Bounds.Max.Y ? Bounds.Max.Y : Bounds.Min.Y;
        const FVector2D Tail(FMath::Clamp(Anchor.X, Bounds.Min.X + 4.0, Bounds.Max.X - 4.0), TailY);
        FSlateDrawElement::MakeLines(Elements, Layer + 2, Geometry.ToPaintGeometry(),
            TArray<FVector2D>{Tail, Anchor}, ESlateDrawEffect::None, SpellStatusInk, true, 1.f);
        FSlateDrawElement::MakeBox(Elements, Layer + 4, Geometry.ToPaintGeometry(PanelSize, FSlateLayoutTransform(At)),
            &SpellStatusBox, ESlateDrawEffect::None, SpellStatusBox.GetTint(FWidgetStyle()));
        double TextY = At.Y + 3.0;
        for (int32 Index = 0; Index < TextSizes.Num(); ++Index)
        {
            const FVector2D TextSize = TextSizes[Index];
            const FVector2D TextAt(At.X + (PanelSize.X - TextSize.X) * .5, TextY);
            FSlateDrawElement::MakeText(Elements, Layer + 5, Geometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(TextAt)),
                Status.Names[Index], Font, ESlateDrawEffect::None, SpellStatusInk);
            TextY += TextSize.Y + 1.0;
        }
    }
    return SiegePotential && !bFieldPotential ? FMath::Max(Layer + 5,
        PaintSiegePotential(Geometry, Elements, Layer, *SiegePotential, Bottom, Used, Project)) : FMath::Max(FieldLayer, Layer + 5);
}

TArray<FBox2D, TInlineAllocator<12>> SRegimentFieldOverlay::PaintRegimentMarkers(
    const FGeometry& Geometry, FSlateWindowElementList& Elements,
    int32 Layer, TConstArrayView<FRegimentFieldCard> Units, uint64 Focus, bool bCanSelect,
    TFunctionRef<bool(FVector, FVector2D&)> Project) const
{
    MarkerHits.Reset();
    const FVector2D Size = Geometry.GetLocalSize();
    const auto Font = FCoreStyle::GetDefaultFontStyle("Bold", 15);
    const auto StatusFont = FCoreStyle::GetDefaultFontStyle("Regular", 14);
    const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    TArray<FBox2D, TInlineAllocator<12>> Used;
    const auto* Battle = Cast<ARegimentBattleField>(Owner.Get());
    const auto Mode = RegimentOfficerDisplay::GetMode(Battle);
    const int32 Tier = Battle ? Battle->GetOfficerControlState().CommandTier : 0;
    const auto OwnGroup = [Tier](const FRegimentFieldCard& Card)
    {
        return RegimentOfficerLayout::OwnGroup(Tier, Card.bInCommand, Card.bTemporaryCommand);
    };
    const FLinearColor GroupInk(FColor(91, 253, 217));
    const auto Pennant = [&](FVector2D Point)
    {
        if (Point.X < 12 || Point.X > Size.X-20 || Point.Y < 104 || Point.Y > Size.Y-182) return;
        const FVector2D Tip = Point - FVector2D(0, 29);
        FSlateDrawElement::MakeLines(Elements, Layer+2, Geometry.ToPaintGeometry(),
            TArray<FVector2D>{Point, Tip, Tip+FVector2D(14,4), Tip+FVector2D(0,9)}, ESlateDrawEffect::None,
            FLinearColor(FColor(8,41,43)), true, 4.f);
        FSlateDrawElement::MakeLines(Elements, Layer+3, Geometry.ToPaintGeometry(),
            TArray<FVector2D>{Point, Tip, Tip+FVector2D(14,4), Tip+FVector2D(0,9)}, ESlateDrawEffect::None,
            GroupInk, true, 2.f);
    };
    if (Mode == RegimentOfficerLayout::Mode::Headquarters)
    {
        for (const auto& Card : Units)
        {
            FVector2D Point;
            if (Card.Living > 0 && OwnGroup(Card) && Project(Card.Location,Point) && !Point.ContainsNaN())
                Pennant(Point);
        }
        return Used;
    }
    if (Mode == RegimentOfficerLayout::Mode::Field)
    {
        const auto Crisis = Battle->GetActiveCrisisRegiment();
        const auto* Incident = Battle->GetBattleCrisisCard();
        const auto Heading = RegimentOfficerDisplay::Heading(17.f);
        const auto Small = FCoreStyle::GetDefaultFontStyle("Regular", 13);
        const FLinearColor Gold(FColor(219,184,121)), Ivory(FColor(248,239,216)), Alarm(FColor(252,164,92));
        const auto* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
        const double Width = Size.X >= 1080. ? 256. : 216.;
        RegimentOfficerLayout::Placement Layout;
        const auto Box = [&](FVector2D At, FVector2D Extent, FLinearColor Color)
        {
            FSlateDrawElement::MakeBox(Elements, Layer+3, Geometry.ToPaintGeometry(Extent,FSlateLayoutTransform(At)),
                White, ESlateDrawEffect::None, Color);
        };
        const auto Stroke = [&](TArray<FVector2D> Points, FLinearColor Color, float Thickness)
        {
            FSlateDrawElement::MakeLines(Elements, Layer+3, Geometry.ToPaintGeometry(), MoveTemp(Points),
                ESlateDrawEffect::None, Color, true, Thickness);
        };
        const auto Label = [&](FVector2D At, double Space, FString Text, const FSlateFontInfo& Style, FLinearColor Color)
        {
            if (Space < 10.) return;
            if (Measure->Measure(Text,Style).X > Space)
            {
                int32 Low = 0, High = Text.Len();
                while (Low < High)
                {
                    const int32 Mid = (Low+High+1)/2;
                    if (Measure->Measure(Text.Left(Mid)+TEXT("…"),Style).X <= Space) Low=Mid;
                    else High=Mid-1;
                }
                Text = Text.Left(Low)+TEXT("…");
            }
            FSlateDrawElement::MakeText(Elements, Layer+3, Geometry.ToPaintGeometry(FVector2D(Space,23.),FSlateLayoutTransform(At)),
                Text, Style, ESlateDrawEffect::None, Color);
        };
        for (int32 Priority=0; Priority<4; ++Priority)
            for (const auto& Card : Units)
            {
                const bool bGroup = OwnGroup(Card);
                const int32 Rank = RegimentOfficerLayout::Priority(Card.Id,Focus,Crisis);
                if (Card.Living<=0 || (Card.bMagic && Card.Id != Focus) ||
                    (Rank < 2 ? Rank : bGroup ? 2 : 3) != Priority) continue;
                if (Layout.Full() && !bGroup) continue;
                FVector2D Anchor;
                if (!Project(Card.Location,Anchor) || Anchor.ContainsNaN()) continue;
                const bool bUnderReceipt = !Battle->GetOfficerControlState().IncomingOrderAction.IsEmpty() &&
                    FMath::Abs(Anchor.X - Size.X*.54) < Width*.5 + 205.;
                const double Top = Incident && Anchor.X > Size.X-340.-Width*.5 ? 280. : bUnderReceipt ? 255. : 108.;
                RegimentOfficerLayout::Rect Rect;
                if (!Layout.Place(Anchor.X,Anchor.Y,Width,58.,Size.X,Top,Size.Y-216.,Rect))
                {
                    if (bGroup) Pennant(Anchor);
                    continue;
                }
                const FVector2D At(Rect.x,Rect.y), Extent(Rect.w,Rect.h);
                Used.Add(FBox2D(At,At+Extent));
                const auto Accent = Priority==0 ? Alarm : bGroup ? GroupInk : Gold;
                const double Tail = Anchor.Y < At.Y ? At.Y : At.Y+Rect.h;
                Stroke({{FMath::Clamp(Anchor.X,At.X+5,At.X+Width-5),Tail},Anchor},Accent,1.f);
                Stroke({Anchor+FVector2D(0,-3),Anchor+FVector2D(3,0),Anchor+FVector2D(0,3),
                    Anchor+FVector2D(-3,0),Anchor+FVector2D(0,-3)},Accent,1.3f);
                Box(At,Extent,bGroup ? FLinearColor(FColor(9,53,55,248)) : FLinearColor(FColor(22,25,29,235)));
                Box(At,{Width,Priority==1 || bGroup ? 2. : 1.},Accent);
                if (bGroup)
                {
                    Box(At,{3,58},GroupInk);
                    Stroke({At+FVector2D(7,42),At+FVector2D(14,47),At+FVector2D(21,42)},GroupInk,2.f);
                }
                Box(At+FVector2D(4,4),{19,31},bGroup ? FLinearColor(FColor(6,123,111)) :
                    Priority==0 ? FLinearColor(FColor(133,65,41)) : FLinearColor(FColor(56,83,109)));
                Stroke({At+FVector2D(4,39),At+FVector2D(4,4),At+FVector2D(23,4)},Accent,1.5f);
                Stroke({At+FVector2D(7,32),At+FVector2D(14,29),At+FVector2D(21,32)},Accent,1.1f);
                if (Priority==1)
                    Stroke({At+FVector2D(1,2),At+FVector2D(-3,-3),At+FVector2D(1,-8),At+FVector2D(5,-3),At+FVector2D(1,2)},Ivory,1.7f);
                Stroke({At+FVector2D(10,18),At+FVector2D(14,13),At+FVector2D(18,18),At+FVector2D(14,23),At+FVector2D(10,18)},Ivory,1.f);
                FString Name = Card.bMagic ? TEXT("Маг") : CompactFieldName(Card.Name).ToString();
                const auto& Faction = Battle->GetHudState().BlueFaction;
                if (!Faction.IsEmpty()) Name.RemoveFromStart(Faction.ToString()+TEXT(" · "));
                const FString Count = FString::Printf(TEXT("%d/%d"),Card.Living,Card.Starting);
                const double CountWidth = Measure->Measure(Count,Small).X + 2.;
                const double NameWidth = Width-35.;
                // Retain the unit type and its distinguishing ordinal when the full roster name is too long.
                while (Measure->Measure(Name,Heading).X > NameWidth)
                {
                    int32 Space = INDEX_NONE;
                    if (!Name.FindChar(TEXT(' '),Space)) break;
                    const FString Shorter = Name.Mid(Space+1).TrimStart();
                    if (Shorter.IsNumeric()) break;
                    Name = Shorter;
                }
                if (Measure->Measure(Name,Heading).X > NameWidth)
                {
                    int32 Space = INDEX_NONE;
                    if (Name.FindLastChar(TEXT(' '),Space) && Name.Mid(Space+1).IsNumeric())
                        Name = Name.Mid(Space+1)+TEXT(" · ")+Name.Left(Space);
                }
                Name = FText::FromString(Name.Left(1)).ToUpper().ToString() + Name.Mid(1);
                Label(At+FVector2D(30,2),NameWidth,Name,Heading,bGroup ? GroupInk : Ivory);
                Label(At+FVector2D(Width-CountWidth-6,28),CountWidth,Count,Small,Ivory);
                const FText Status = Priority==0 && Incident ? Incident->Title : !Card.FlagState.IsEmpty() ? Card.FlagState :
                    Card.bDisordered ? LOCTEXT("FlagBroken","Строй нарушен") : Card.bContact ? LOCTEXT("FlagContact","Контакт") :
                    Priority==1 ? LOCTEXT("OfficerSelected","Выбран") : LOCTEXT("FlagReady","В строю");
                Label(At+FVector2D(30,28),Width-CountWidth-50.,Status.ToString(),Small,Priority==0 ? Alarm : Ivory);
                if (Card.Starting>0)
                {
                    const double Meter = Width-39.;
                    Box(At+FVector2D(30,50),{Meter,3},FLinearColor(FColor(84,84,78)));
                    Box(At+FVector2D(30,50),{Meter*FMath::Clamp(double(Card.Living)/Card.Starting,0.,1.),3},
                        Priority==0 ? Alarm : bGroup ? GroupInk : FLinearColor(FColor(134,180,158)));
                }
            }
        return Used;
    }
    const auto* Followed = Units.FindByPredicate([Focus](const auto& Card) { return Card.Id == Focus; });
    for (int32 Index = Followed ? -1 : 0; Index < Units.Num(); ++Index)
    {
        const auto& Card = Index < 0 ? *Followed : Units[Index];
        if (Card.bInCommand && Battle && Battle->GetOfficerControlState().DragonTorsoLimit)
            continue;
        if (Card.Living <= 0 || (Index >= 0 && Card.Id == Focus))
            continue;
        FVector2D Point;
        if (!Project(Card.Location, Point))
            continue;
        if (Point.X < 60 || Point.X > Size.X - 60 || Point.Y < 106 || Point.Y > Size.Y - 190)
            continue;
        const auto State = !Card.FlagState.IsEmpty() ? Card.FlagState
            : Card.bDisordered ? LOCTEXT("FlagBroken", "Строй нарушен")
            : Card.bContact ? LOCTEXT("FlagContact", "Контакт") : LOCTEXT("FlagReady", "В строю");
        const bool bFocused = Card.Id == Focus;
        // Preserve the single-caster pick target without a permanent nameplate.
        const auto Symbol = Card.bMagic ? LOCTEXT("CasterGlyph", "✦") : bFocused ? CompactFieldName(Card.Name)
            : FText::Format(LOCTEXT("FlagRegiment", "{0} · {1}"), Card.Id, State);
        const FText Detail = Card.bMagic ? LOCTEXT("ActiveMage", "Маг") : State;
        const FVector2D TextSize = Measure->Measure(Symbol, Font);
        const FVector2D DetailSize = bFocused ? Measure->Measure(Detail, StatusFont) : FVector2D::ZeroVector;
        const FVector2D FlagSize(FMath::Max(TextSize.X, DetailSize.X) + (bFocused ? 32 : 16), TextSize.Y + DetailSize.Y + (bFocused ? 11 : 8));
        const FVector2D At(FMath::Clamp(Point.X - FlagSize.X * .5, 3.0, FMath::Max(3.0, Size.X - FlagSize.X - 3.0)),
            Point.Y - FlagSize.Y - 12);
        const FBox2D Bounds(At - FVector2D(3, 3), At + FlagSize + FVector2D(3, 3));
        if (bCanSelect && Battle && Bounds.Max.X > Size.X - RegimentCommandStyle::DockWidth - 18.)
            continue;
        if (Used.ContainsByPredicate([&Bounds](const auto& Other) { return Other.Intersect(Bounds); }))
            continue;
        Used.Add(Bounds);
        if (bCanSelect)
            MarkerHits.Add({Card.Id, Bounds});
        const FLinearColor Tint = bFocused ? RegimentCommandStyle::Paper :
            Card.bDisordered ? FLinearColor(FColor::FromHex(TEXT("FFAF92"))) :
            Card.bContact ? FLinearColor(FColor::FromHex(TEXT("F4D49A"))) :
            FLinearColor(FColor::FromHex(TEXT("84CDFA")));
        FSlateDrawElement::MakeLines(Elements, Layer + 2, Geometry.ToPaintGeometry(),
            TArray<FVector2D>{At + FVector2D(4, FlagSize.Y), At + FVector2D(4, FlagSize.Y + 12)},
            ESlateDrawEffect::None, Tint, true, 1.f);
        const auto& Brush = bFocused ? SelectedFlag : MarkerFlag;
        FSlateDrawElement::MakeBox(Elements, Layer + 2, Geometry.ToPaintGeometry(FlagSize, FSlateLayoutTransform(At)),
            &Brush, ESlateDrawEffect::None, Brush.GetTint(FWidgetStyle()));
        FSlateDrawElement::MakeText(Elements, Layer + 3,
            Geometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(At + FVector2D(8, 4))),
            Symbol, Font, ESlateDrawEffect::None, Tint);
        if (bFocused)
            FSlateDrawElement::MakeText(Elements, Layer + 3,
                Geometry.ToPaintGeometry(DetailSize, FSlateLayoutTransform(At + FVector2D(8, 6 + TextSize.Y))),
                Detail, StatusFont, ESlateDrawEffect::None, RegimentCommandStyle::Subdued);
    }
    return Used;
}

#undef LOCTEXT_NAMESPACE
