#include "SRegimentFieldOverlay.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/Events.h"
#include "RegimentSpellStatuses.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "RegimentFieldOverlay"

namespace
{
const FSlateRoundedBoxBrush MarkerFlag(FLinearColor(.018f, .024f, .022f, .92f), 4.f,
    FLinearColor(.35f, .38f, .34f), 1.f);
const FSlateRoundedBoxBrush SelectedFlag(FLinearColor(.019f, .031f, .051f, .97f), 5.f,
    FLinearColor(FColor::FromHex(TEXT("EAC483"))), 1.5f);
const FSlateRoundedBoxBrush SpellStatusBox(FLinearColor(FColor::FromHex(TEXT("211A2DF8"))), 4.f,
    FLinearColor(FColor::FromHex(TEXT("816993"))), 1.f);
const FLinearColor SpellStatusInk(FColor::FromHex(TEXT("E9C9FF")));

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
        return Battle && Battle->CanSelectBattleMarker() ? EVisibility::Visible : EVisibility::HitTestInvisible;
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
    if (!Battle || !Battle->CanSelectBattleMarker() || Event.GetEffectingButton() != EKeys::LeftMouseButton)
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
    if (Segments.IsEmpty() && Artillery.IsEmpty() && Units.IsEmpty() && SpellStatuses.IsEmpty())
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
    auto Used = PaintRegimentMarkers(Geometry, Elements, Layer, Units, Field ? Field->GetSelectedRegimentCard() : 0,
        Field && Field->CanSelectBattleMarker(), [Controller, Scale](FVector Location, FVector2D& Point)
    {
        if (!Controller->ProjectWorldLocationToScreen(Location, Point, true))
            return false;
        Point *= Scale;
        return true;
    });
    if (SpellStatuses.IsEmpty())
        return Layer + 3;

    const auto Font = FCoreStyle::GetDefaultFontStyle("Bold", 13);
    const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    constexpr double Top = 78.0;
    const double Bottom = Size.Y - (Field->OfficerCommandsOpen() ? 230.0 :
        Field->GetOfficerControlState().bActive ? 98.0 : 66.0);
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
            PanelSize.X = FMath::Max(PanelSize.X, TextSize.X + 16.0);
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
    return Layer + 5;
}

TArray<FBox2D, TInlineAllocator<12>> SRegimentFieldOverlay::PaintRegimentMarkers(
    const FGeometry& Geometry, FSlateWindowElementList& Elements,
    int32 Layer, TConstArrayView<FRegimentFieldCard> Units, uint64 Focus, bool bCanSelect,
    TFunctionRef<bool(FVector, FVector2D&)> Project) const
{
    MarkerHits.Reset();
    const FVector2D Size = Geometry.GetLocalSize();
    const auto Font = FCoreStyle::GetDefaultFontStyle("Bold", 13);
    const auto StatusFont = FCoreStyle::GetDefaultFontStyle("Regular", 12);
    const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    TArray<FBox2D, TInlineAllocator<12>> Used;
    const auto* Followed = Units.FindByPredicate([Focus](const auto& Card) { return Card.Id == Focus; });
    for (int32 Index = Followed ? -1 : 0; Index < Units.Num(); ++Index)
    {
        const auto& Card = Index < 0 ? *Followed : Units[Index];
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
        const auto Symbol = bFocused || Card.bMagic ? Card.Name
            : FText::Format(LOCTEXT("FlagRegiment", "{0} · {1}"), Card.Id, State);
        const FText Detail = !Card.Activity.IsEmpty() ? Card.Activity : State;
        const FVector2D TextSize = Measure->Measure(Symbol, Font);
        const FVector2D DetailSize = bFocused ? Measure->Measure(Detail, StatusFont) : FVector2D::ZeroVector;
        const FVector2D FlagSize(FMath::Max(TextSize.X, DetailSize.X) + 16, TextSize.Y + DetailSize.Y + (bFocused ? 11 : 8));
        const FVector2D At(FMath::Clamp(Point.X - FlagSize.X * .5, 3.0, FMath::Max(3.0, Size.X - FlagSize.X - 3.0)),
            Point.Y - FlagSize.Y - 12);
        const FBox2D Bounds(At - FVector2D(3, 3), At + FlagSize + FVector2D(3, 3));
        if (Used.ContainsByPredicate([&Bounds](const auto& Other) { return Other.Intersect(Bounds); }))
            continue;
        Used.Add(Bounds);
        if (bCanSelect)
            MarkerHits.Add({Card.Id, Bounds});
        const FLinearColor Tint = bFocused ? FLinearColor(FColor::FromHex(TEXT("EEF4FF"))) :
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
                Detail, StatusFont, ESlateDrawEffect::None, FLinearColor(FColor::FromHex(TEXT("BCD1E8"))));
    }
    return Used;
}

#undef LOCTEXT_NAMESPACE
