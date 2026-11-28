#include "SRegimentFieldOverlay.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "RegimentFieldOverlay"

namespace
{
const FSlateRoundedBoxBrush Flag(FLinearColor(.018f, .024f, .022f, .92f), 4.f,
    FLinearColor(.35f, .38f, .34f), 1.f);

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
    case ERegimentFieldLineKind::Pending: return FLinearColor(FColor::FromHex(TEXT("BDD3EE")));
    case ERegimentFieldLineKind::Fire: return FLinearColor(FColor::FromHex(TEXT("F6D698")));
    case ERegimentFieldLineKind::FireFriendly: return FLinearColor(FColor::FromHex(TEXT("52B6FF")));
    case ERegimentFieldLineKind::FireMelee: return FLinearColor(FColor::FromHex(TEXT("D493FF")));
    case ERegimentFieldLineKind::FireRisk: return FLinearColor(FColor::FromHex(TEXT("FFAA59")));
    case ERegimentFieldLineKind::FireBlocked: return FLinearColor(FColor::FromHex(TEXT("CA7771")));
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

void SRegimentFieldOverlay::Construct(const FArguments& Args)
{
    Owner = Args._Owner;
    Lines = Args._Lines;
    Cards = Args._Cards;
    SetVisibility(EVisibility::HitTestInvisible);
    ForceVolatile(true);
}

int32 SRegimentFieldOverlay::OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
    FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const
{
    const auto* World = Owner.IsValid() ? Owner->GetWorld() : nullptr;
    const auto* Controller = World ? World->GetFirstPlayerController() : nullptr;
    if (!Controller)
        return Layer;
    const auto Segments = Lines ? Lines() : TConstArrayView<FRegimentFieldLine>();
    const auto Units = Cards ? Cards() : TConstArrayView<FRegimentFieldCard>();
    if (Segments.IsEmpty() && Units.IsEmpty())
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
    const auto Stroke = [&](const TArray<FVector2D>& Points, const FLinearColor& Tint, float Thickness)
    {
        FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), Points,
            ESlateDrawEffect::None, FLinearColor(.008f, .017f, .022f, .84f), true, Thickness + 2.5f);
        FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(), Points,
            ESlateDrawEffect::None, Tint, true, Thickness);
    };

    for (const auto& Segment : Segments)
    {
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
    const auto Font = FCoreStyle::GetDefaultFontStyle("Bold", 13);
    const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    TArray<FBox2D, TInlineAllocator<12>> Used;
    const auto* Battle = Cast<ARegimentBattleField>(Owner.Get());
    const uint64 Focus = Battle ? Battle->GetCameraRegiment() : 0;
    const auto* Followed = Units.FindByPredicate([Focus](const auto& Card) { return Card.Id == Focus; });
    for (int32 Index = Followed ? -1 : 0; Index < Units.Num(); ++Index)
    {
        const auto& Card = Index < 0 ? *Followed : Units[Index];
        if (Card.Living <= 0 || (Index >= 0 && Card.Id == Focus))
            continue;
        FVector2D Point;
        if (!Controller->ProjectWorldLocationToScreen(Card.Location, Point, true))
            continue;
        Point *= Scale;
        if (Point.X < 60 || Point.X > Size.X - 60 || Point.Y < 106 || Point.Y > Size.Y - 190)
            continue;
        const auto State = !Card.FlagState.IsEmpty() ? Card.FlagState
            : Card.bDisordered ? LOCTEXT("FlagBroken", "Строй нарушен")
            : Card.bContact ? LOCTEXT("FlagContact", "Контакт") : LOCTEXT("FlagReady", "В строю");
        const bool bFocused = Card.Id == Focus;
        const auto Symbol = bFocused
            ? FText::Format(LOCTEXT("FocusedFlagRegiment", "{0} · {1}"), Card.Name, State)
            : FText::Format(LOCTEXT("FlagRegiment", "{0} · {1}"), Card.Id, State);
        const FVector2D TextSize = Measure->Measure(Symbol, Font);
        const FVector2D FlagSize = TextSize + FVector2D(16, 8);
        const FVector2D At = Point - FVector2D(FlagSize.X * .5, FlagSize.Y + 12);
        const FBox2D Bounds(At - FVector2D(3, 3), At + FlagSize + FVector2D(3, 3));
        if (Used.ContainsByPredicate([&Bounds](const auto& Other) { return Other.Intersect(Bounds); }))
            continue;
        Used.Add(Bounds);
        const FLinearColor Tint = bFocused ? FLinearColor(FColor::FromHex(TEXT("EEF4FF"))) :
            Card.bDisordered ? FLinearColor(FColor::FromHex(TEXT("FFAF92"))) :
            Card.bContact ? FLinearColor(FColor::FromHex(TEXT("F4D49A"))) :
            FLinearColor(FColor::FromHex(TEXT("84CDFA")));
        FSlateDrawElement::MakeLines(Elements, Layer + 2, Geometry.ToPaintGeometry(),
            TArray<FVector2D>{At + FVector2D(4, FlagSize.Y), At + FVector2D(4, FlagSize.Y + 12)},
            ESlateDrawEffect::None, Tint, true, 1.f);
        FSlateDrawElement::MakeBox(Elements, Layer + 2, Geometry.ToPaintGeometry(FlagSize, FSlateLayoutTransform(At)),
            &Flag, ESlateDrawEffect::None, Flag.GetTint(FWidgetStyle()));
        FSlateDrawElement::MakeText(Elements, Layer + 3,
            Geometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(At + FVector2D(8, 4))),
            Symbol, Font, ESlateDrawEffect::None, Tint);
    }
    return Layer + 3;
}

#undef LOCTEXT_NAMESPACE
