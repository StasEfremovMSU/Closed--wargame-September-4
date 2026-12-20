#include "SRegimentOfficerDisplay.h"

#include "Fonts/CompositeFont.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/Paths.h"
#include "RegimentOfficerSettings.h"
#include "RegimentVoiceOrdersPresentation.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "battle/Scenario.h"

#define LOCTEXT_NAMESPACE "RegimentOfficerDisplay"

namespace RegimentOfficerDisplay
{
using Mode = RegimentOfficerLayout::Mode;

Mode GetMode(const ARegimentBattleField *Field)
{
    if (!Field || !Field->GetOfficerControlState().bActive)
        return Mode::Hidden;
    const auto &State = Field->GetOfficerControlState();
    if (State.Order.FollowMode == ERegimentFollowMode::JoinInfantry || State.Order.FollowMode == ERegimentFollowMode::LeaveInfantry)
        return Mode::Hidden;
    return RegimentOfficerLayout::ModeFor(State.bActive, Field->OfficerCommandsOpen(),
                                          State.bMage || State.bTimeSpellBook || State.DragonTorsoLimit ||
                                              Field->GetPendingOfficerPreview() != nullptr);
}

float Height(const ARegimentBattleField *Field)
{
    switch (GetMode(Field))
    {
    case Mode::Headquarters:
        return 164.f;
    case Mode::Field:
        return 148.f;
    default:
        return 0.f;
    }
}

FSlateFontInfo Heading(float Size)
{
    static const FString Path =
        FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Battle/UI/OldStandard-Bold.ttf"));
    static const TSharedPtr<const FCompositeFont> Font =
        FPaths::FileExists(Path)
            ? MakeShared<FCompositeFont>(FName(TEXT("Bold")), Path, EFontHinting::Default, EFontLoadingPolicy::LazyLoad)
            : TSharedPtr<const FCompositeFont>();
    return Font ? FSlateFontInfo(Font, Size, FName(TEXT("Bold"))) : FCoreStyle::GetDefaultFontStyle("Bold", Size);
}
} // namespace RegimentOfficerDisplay

namespace OfficerStaffArt
{
const FLinearColor Ivory(FColor(247, 238, 213)), Gold(FColor(217, 180, 118)), Quiet(FColor(194, 188, 171));
const FLinearColor Ink(FColor(22, 25, 29, 245)), Line(FColor(129, 109, 76)), Red(FColor(193, 62, 54));
const FLinearColor Green(FColor(132, 173, 140)), Amber(FColor(240, 156, 83));

struct StaffPainter
{
    const FGeometry &Geometry;
    FSlateWindowElementList &Elements;
    int32 Layer;
    const FSlateFontMeasure &Measure;

    void Box(double X, double Y, double W, double H, FLinearColor Color) const
    {
        if (W <= 0 || H <= 0)
            return;
        FSlateDrawElement::MakeBox(Elements, Layer,
                                   Geometry.ToPaintGeometry(FVector2D(W, H), FSlateLayoutTransform(FVector2D(X, Y))),
                                   FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")), ESlateDrawEffect::None, Color);
    }
    void Stroke(TArray<FVector2D> Points, FLinearColor Color, float Thickness = 1.f) const
    {
        FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), MoveTemp(Points), ESlateDrawEffect::None, Color,
                                     true, Thickness);
    }
    void Text(double X, double Y, double Width, const FString &Value, const FSlateFontInfo &Font, FLinearColor Color) const
    {
        if (Value.IsEmpty() || Width < 12.)
            return;
        FString Display = Value;
        if (Measure.Measure(Display, Font).X > Width)
        {
            int32 Low = 0, High = Display.Len();
            while (Low < High)
            {
                const int32 Mid = (Low + High + 1) / 2;
                if (Measure.Measure(Display.Left(Mid) + TEXT("…"), Font).X <= Width)
                    Low = Mid;
                else
                    High = Mid - 1;
            }
            Display = Display.Left(Low) + TEXT("…");
        }
        FullText(X, Y, Width, Display, Font, Color);
    }
    void FullText(double X, double Y, double Width, const FString &Value, const FSlateFontInfo &Font, FLinearColor Color) const
    {
        FSlateDrawElement::MakeText(Elements, Layer,
                                    Geometry.ToPaintGeometry(FVector2D(Width, 40), FSlateLayoutTransform(FVector2D(X, Y))),
                                    Value, Font, ESlateDrawEffect::None, Color);
    }
    void Bar(double X, double Y, double W, double H, double Fraction, FLinearColor Color) const
    {
        Box(X, Y, W, H, Line);
        Box(X + 1, Y + 1, W - 2, H - 2, FLinearColor(FColor(45, 43, 41)));
        Box(X + 1, Y + 1, (W - 2) * FMath::Clamp(Fraction, 0., 1.), H - 2, Color);
    }
};

FString StaffName(const ARegimentBattleField &Field, const FText &Name)
{
    FString Value = Name.ToString();
    const auto &Faction = Field.GetHudState().BlueFaction;
    if (!Faction.IsEmpty())
        Value.RemoveFromStart(Faction.ToString() + TEXT(" · "));
    return Value;
}

void PaintStaffMap(const StaffPainter &P, const ARegimentBattleField &Field, TConstArrayView<FRegimentFieldCard> Cards, double X,
                   double Y, double W, double H)
{
    const auto Map = Field.GetOfficerMap();
    if (!Map || W < 40. || H < 30. || Map->HalfExtentMeters.GetMin() <= 0.)
        return;
    const double Legend = W >= 230. ? FMath::Min(127., W * .32) : 0.;
    const bool NorthRight = Map->HalfExtentMeters.X > Map->HalfExtentMeters.Y;
    const double HalfWidth = NorthRight ? Map->HalfExtentMeters.X : Map->HalfExtentMeters.Y;
    const double HalfHeight = NorthRight ? Map->HalfExtentMeters.Y : Map->HalfExtentMeters.X;
    const double Scale = FMath::Min((W - Legend - 12.) / (2. * HalfWidth), (H - 12.) / (2. * HalfHeight));
    if (Scale <= 0.)
        return;
    const FVector2D Center(X + Legend + (W - Legend) * .5, Y + H * .5);
    const auto Point = [&](double East, double North) {
        const double E = FMath::Clamp(East, -Map->HalfExtentMeters.Y, Map->HalfExtentMeters.Y);
        const double N = FMath::Clamp(North, -Map->HalfExtentMeters.X, Map->HalfExtentMeters.X);
        return Center + (NorthRight ? FVector2D(N, E) : FVector2D(E, -N)) * Scale;
    };
    const auto WorldPoint = [&](const FVector &Pos) {
        return Point((Pos.Y - Map->Origin.Y) * .01, (Pos.X - Map->Origin.X) * .01);
    };
    const FVector2D HalfSize(HalfWidth * Scale, HalfHeight * Scale);
    const auto Corner = Center - HalfSize, Far = Center + HalfSize;
    P.Box(Corner.X - 2, Corner.Y - 2, 2 * HalfSize.X + 4, 2 * HalfSize.Y + 4, Line);
    P.Box(Corner.X, Corner.Y, 2 * HalfSize.X, 2 * HalfSize.Y, FLinearColor(FColor(209, 191, 151)));
    if (Legend)
    {
        const auto Small = FCoreStyle::GetDefaultFontStyle("Regular", 14);
        P.Text(X + 4, Y + 3, Legend - 6, LOCTEXT("MapTitle", "Карта").ToString(), RegimentOfficerDisplay::Heading(18), Ivory);
        const FVector2D Base(X + 16, Y + 46);
        const FVector2D Tip = NorthRight ? Base + FVector2D(12, 0) : Base + FVector2D(0, -12);
        const FVector2D Head = NorthRight ? FVector2D(-4, -3) : FVector2D(-3, 4);
        const FVector2D OtherHead = NorthRight ? FVector2D(-4, 3) : FVector2D(3, 4);
        P.Stroke({Base, Tip, Tip + Head, Tip, Tip + OtherHead}, Ivory, 2.f);
        P.Text(X + 35, Y + 31, Legend - 38, LOCTEXT("North", "Север").ToString(), Small, Quiet);
        P.Box(X + 4, Y + 66, 12, 7, Ivory);
        P.Box(X + 5, Y + 67, 10, 5, FLinearColor(FColor(32, 89, 139)));
        P.Text(X + 22, Y + 58, Legend - 22, LOCTEXT("Allies", "Свои").ToString(), Small, Quiet);
        P.Box(X + 7, Y + 88, 6, 6, Ivory);
        P.Text(X + 22, Y + 80, Legend - 22, LOCTEXT("MapOfficer", "Офицер").ToString(), Small, Quiet);
        double Meters = 1.;
        while (Meters * 10. * Scale < Legend - 12.)
            Meters *= 10.;
        if (Meters * 5. * Scale < Legend - 12.)
            Meters *= 5.;
        else if (Meters * 2. * Scale < Legend - 12.)
            Meters *= 2.;
        P.Text(X + 4, Y + H - 30, Legend - 6, FText::Format(LOCTEXT("MapScale", "{0} м"), FText::AsNumber(Meters)).ToString(),
               Small, Gold);
        P.Box(X + 4, Y + H - 7, Meters * Scale, 2, Gold);
    }
    const FLinearColor Grid(FColor(152, 134, 103));
    for (int32 I = 0; I <= 4; ++I)
    {
        const auto At = FMath::Lerp(Corner, Far, I * .25);
        P.Stroke({{At.X, Corner.Y}, {At.X, Far.Y}}, Grid);
        P.Stroke({{Corner.X, At.Y}, {Far.X, At.Y}}, Grid);
    }
    for (const auto &Feature : Map->Terrain)
    {
        using Kind = battle::TerrainFeature;
        const auto A = Point(Feature.min_y, Feature.max_x), B = Point(Feature.max_y, Feature.min_x);
        const auto Color = Feature.feature == Kind::River || Feature.feature == Kind::Ford     ? FColor(99, 137, 148)
                           : Feature.feature == Kind::Forest || Feature.feature == Kind::Hedge ? FColor(117, 134, 98)
                                                                                               : FColor(156, 133, 98);
        P.Box(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y), FMath::Max(1., FMath::Abs(B.X - A.X)),
              FMath::Max(1., FMath::Abs(B.Y - A.Y)), FLinearColor(Color));
    }
    if (Map->Hill)
        if (const auto Crest = battle::HillObjectiveCrest(*Map->Hill))
        {
            TArray<FVector2D> Outline;
            for (int32 I = 0; I <= 24; ++I)
            {
                const double Angle = I * (2. * PI / 24.);
                Outline.Add(Point(Crest->center.y + Crest->radius_y_m * FMath::Sin(Angle),
                                  Crest->center.x + Crest->radius_x_m * FMath::Cos(Angle)));
            }
            P.Stroke(MoveTemp(Outline), FLinearColor(FColor(127, 110, 78)));
        }
    const auto Crisis = Field.GetActiveCrisisRegiment();
    // Thin overlapping map marks at native display scale. The incident is drawn last.
    TSet<FIntPoint> Occupied;
    TOptional<FVector2D> Incident;
    for (const auto &Card : Cards)
    {
        if (Card.Living <= 0 || Card.Location.ContainsNaN())
            continue;
        const auto At = WorldPoint(Card.Location);
        if (Card.Id == Crisis)
        {
            Incident = At;
            continue;
        }
        const FIntPoint Cell(FMath::FloorToInt(At.X / 6.), FMath::FloorToInt(At.Y / 4.));
        bool bAlreadyPresent = false;
        Occupied.Add(Cell, &bAlreadyPresent);
        if (bAlreadyPresent)
            continue;
        P.Box(At.X - 5, At.Y - 3, 10, 6, FLinearColor(FColor(233, 223, 190)));
        P.Box(At.X - 4, At.Y - 2, 8, 4, FLinearColor(FColor(28, 73, 123)));
    }
    if (Incident)
    {
        P.Box(Incident->X - 5, Incident->Y - 3, 10, 6, FLinearColor(FColor(80, 48, 31)));
        P.Box(Incident->X - 4, Incident->Y - 2, 8, 4, Amber);
    }
    FVector Objective;
    TArray<FVector> Outline;
    FLinearColor Tint;
    if (Field.GetMissionMarker(Objective, Outline, Tint))
    {
        const auto At = WorldPoint(Objective);
        P.Stroke(
            {At + FVector2D(0, -4), At + FVector2D(4, 0), At + FVector2D(0, 4), At + FVector2D(-4, 0), At + FVector2D(0, -4)},
            FLinearColor(FColor(97, 68, 31)), 1.6f);
    }
    const auto At = WorldPoint(Map->OfficerLocation);
    const TArray<FVector2D> Officer = {At + FVector2D(0.,-5.), At + FVector2D(5.,0.), At + FVector2D(0.,5.),
        At + FVector2D(-5.,0.), At + FVector2D(0.,-5.)};
    P.Stroke(Officer, FLinearColor(FColor(54, 41, 28)), 3.2f);
    P.Stroke(Officer, Ivory, 1.6f);
}
} // namespace OfficerStaffArt

void SRegimentOfficerDisplay::Construct(const FArguments &Args)
{
    Field = Args._Field;
    SetVisibility(EVisibility::HitTestInvisible);
    SetClipping(EWidgetClipping::ClipToBounds);
    ForceVolatile(true);
}

FVector2D SRegimentOfficerDisplay::ComputeDesiredSize(float) const
{
    return FVector2D(0., RegimentOfficerDisplay::Height(Field.Get()));
}

int32 SRegimentOfficerDisplay::OnPaint(const FPaintArgs &, const FGeometry &Geometry, const FSlateRect &,
                                       FSlateWindowElementList &Elements, int32 Layer, const FWidgetStyle &, bool) const
{
    using namespace OfficerStaffArt;
    const auto *Battle = Field.Get();
    const auto Mode = RegimentOfficerDisplay::GetMode(Battle);
    if (Mode == RegimentOfficerLayout::Mode::Hidden)
        return Layer;
    const bool HQ = Mode == RegimentOfficerLayout::Mode::Headquarters;
    const auto Size = Geometry.GetLocalSize();
    const bool Wide = Size.X >= 1080.;
    const double W = Size.X, H = Size.Y;
    const double A = W * (HQ ? .31 : .34), B = W * (HQ ? .55 : .70), C = W * .76;
    const auto &State = Battle->GetOfficerControlState();
    const uint64 Selected = Battle->GetSelectedRegimentCard();
    const auto Cards = Battle->GetRegimentCards();
    const auto *Unit = Cards.FindByPredicate([Selected](const auto &Card) { return Card.Id == Selected && Card.Living > 0; });
    if (!Unit && State.CommandTier != 3)
        Unit =
            Cards.FindByPredicate([](const auto &Card) { return Card.bInCommand && Card.Living > 0 && Card.Cohesion.IsSet(); });
    if (!Unit && State.CommandTier != 3)
        Unit = Cards.FindByPredicate([](const auto &Card) { return Card.Living > 0 && Card.Cohesion.IsSet(); });
    const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    const StaffPainter P{Geometry, Elements, Layer + 1, *Measure};
    const auto Title = RegimentOfficerDisplay::Heading(Wide ? 22.f : 18.f);
    const auto Value = RegimentOfficerDisplay::Heading(Wide ? 27.f : 22.f);
    const auto HealthValue = RegimentOfficerDisplay::Heading(Wide ? 32.f : 27.f);
    const auto Small = FCoreStyle::GetDefaultFontStyle("Regular", Wide ? 15 : 13);
    const auto Key = FCoreStyle::GetDefaultFontStyle("Bold", Wide ? 14 : 12);
    if (HQ)
    {
        P.Box(0, 0, W, H, Ink);
        P.Box(0, 0, W, 2, Gold);
        P.Box(0, 4, W, 1, Line);
        for (const double Divider : {A, B, C})
            P.Box(Divider, 13, 1, H - 23, Line);
    }
    else
    {
        const FLinearColor Shade(FColor(14, 17, 22));
        TArray<FSlateGradientStop> Stops;
        Stops.Emplace(FVector2f(0, 0), Shade.CopyWithNewOpacity(.08f));
        Stops.Emplace(FVector2f(0, 16), Shade.CopyWithNewOpacity(.79f));
        Stops.Emplace(FVector2f(0, float(H)*.58f), Shade.CopyWithNewOpacity(.90f));
        Stops.Emplace(FVector2f(0, float(H)), Shade.CopyWithNewOpacity(.96f));
        FSlateDrawElement::MakeGradient(Elements, Layer, Geometry.ToPaintGeometry(), MoveTemp(Stops), Orient_Horizontal);
        const FLinearColor Engraving(FColor(169, 144, 98, 150));
        for (const double Divider : {A, B})
        {
            P.Box(Divider, 23, 1, H - 37, Engraving);
            const FVector2D Tip(Divider, 19);
            P.Stroke({Tip+FVector2D(-3,0), Tip+FVector2D(0,-3), Tip+FVector2D(3,0), Tip+FVector2D(0,3),
                Tip+FVector2D(-3,0)}, Engraving);
        }
    }
    const double IdentityX = Wide ? 81. : 69.;
    const double Available = A - IdentityX - 10.;
    const double HeadingY = HQ ? 5. : 12.;
    FString Identity = State.Officer.ToString();
    if (Measure->Measure(Identity, Title).X > Available)
    {
        FString Rank, Name;
        if (Identity.Split(TEXT(" · "), &Rank, &Name) && !Name.IsEmpty())
            Identity = Name;
    }
    P.Text(IdentityX, HeadingY, Available, Identity, Title, Ivory);
    if (State.HealthFraction.IsSet())
    {
        const FString Percent = FText::AsPercent(State.HealthFraction.GetValue()).ToString();
        const double PercentWidth = Measure->Measure(Percent, HealthValue).X + 8.;
        P.Text(IdentityX, 33, Available, Percent, HealthValue, Ivory);
        P.Text(IdentityX + PercentWidth, 48, Available - PercentWidth, LOCTEXT("Health", "Здоровье").ToString(), Small, Quiet);
        P.Bar(IdentityX, 79, Available, 12, State.HealthFraction.GetValue(), Red);
    }
    const double PresenceX = Wide ? IdentityX : 10.;
    const double PresenceWidth = A - PresenceX - 11.;
    if (!State.PresencePosition.IsEmpty())
    {
        P.Text(PresenceX, 96, PresenceWidth, State.PresencePosition.ToString(), Small, Gold);
        P.Text(PresenceX, 118, PresenceWidth, State.PresenceEffects.ToString(), Small, Ivory);
    }
    else
    {
        const auto &Info = HQ && !State.SignalStatus.IsEmpty() ? State.SignalStatus : State.CommandTitle;
        P.Text(PresenceX, 98, PresenceWidth, Info.ToString(), Small, Gold);
        if (HQ && !State.SignalWarning.IsEmpty() && !State.SignalStatus.EqualTo(State.SignalWarning))
            P.Text(PresenceX, 120, PresenceWidth, LOCTEXT("SignalBeyondRange", "Полк вне слышимости").ToString(), Small, Amber);
        else if (!State.TacticalSkill.IsEmpty())
            P.Text(PresenceX, 120, PresenceWidth, State.TacticalSkill.ToString(), Small, Quiet);
    }
    const double U = A + 14., UW = B - U - 13.;
    if (State.CommandTier == 3)
    {
        if (const auto* Group = State.FindArmyGroup(State.SelectedArmyGroup))
        {
            P.Text(U, HeadingY, UW, Group->Name.ToString(), Title, Ivory);
            P.Text(U, 46, UW, Group->Strength.ToString(), Small, Quiet);
            P.Text(U, 73, UW, Group->Status.ToString(), Key, Gold);
            P.Text(U, 100, UW, FText::Format(LOCTEXT("GroupMorale", "Боевой дух · {0}%"), Group->Morale).ToString(),
                Small, Ivory);
            P.Bar(U, 129, UW, 6, Group->Morale * .01, Green);
        }
        else
            P.Text(U, HeadingY, UW, LOCTEXT("NoArmyGroup", "Нет доступной группы").ToString(), Title, Quiet);
        const double X = B + 14., Width = (HQ ? C : W) - X - 12.;
        if (HQ)
        {
            P.Text(X, HeadingY, Width, LOCTEXT("Army", "Состояние армии").ToString(), Title, Ivory);
            int32 Row = 0;
            for (const auto& Group : State.ArmyGroups)
            {
                if (Row == 3)
                    break;
                const double Y = 45. + 35. * Row++;
                const FString Count = FString::FromInt(Group.Living);
                const double CountWidth = Measure->Measure(Count, Key).X + 4.;
                P.Box(X, Y + 4, 3, 14, Group.Node == State.SelectedArmyGroup ? Gold : Group.bAvailable ? Green : Red);
                P.Text(X + 9, Y, Width - CountWidth - 14, Group.Name.ToString(), Small, Ivory);
                P.Text(X + Width - CountWidth, Y, CountWidth, Count, Key, Gold);
            }
            PaintStaffMap(P, *Battle, Cards, C + 9, 10, W - C - 18, H - 18);
        }
        else
        {
            const auto Heading = Battle->IsOfficerOrderVisible(ERegimentPlayerOrder::NextArmyGroup)
                ? LOCTEXT("ArmyGroupCycle", "R · Сменить группу     H · На рубеж") : LOCTEXT("ArmyGroupAdvance", "H · Группе на рубеж");
            P.Text(X, HeadingY, Width, Heading.ToString(), Key, Gold);
            P.Text(X, 42, Width, LOCTEXT("ArmyShortcuts", "K · Держать фланг     J · Всем стоять").ToString(), Key, Ivory);
            P.Text(X, 71, Width, State.CommandScope.ToString(), Small, Quiet);
        }
        return Layer + 1;
    }
    if (Unit)
    {
        const FString Count = FString::Printf(TEXT("%d / %d"), Unit->Living, Unit->Starting);
        const double CountWidth = Measure->Measure(Count, Small).X + 4.;
        const double NameWidth = UW - CountWidth - 6.;
        FString Name = StaffName(*Battle, Unit->Name);
        const double Measured = Measure->Measure(Name, Title).X;
        const auto UnitTitle = Measured <= NameWidth ? Title :
            RegimentOfficerDisplay::Heading(FMath::Max(16.f, FMath::FloorToFloat(float(Title.Size * NameWidth / Measured))));
        // Preserve the identifying ordinal even when the name needs an ellipsis.
        if (Measure->Measure(Name, UnitTitle).X > NameWidth)
        {
            int32 Space;
            if (Name.FindLastChar(TEXT(' '), Space) && Name.Mid(Space + 1).IsNumeric())
                Name = Name.Mid(Space + 1) + TEXT(" · ") + Name.Left(Space);
        }
        P.Text(U, HeadingY, NameWidth, Name, UnitTitle, Ivory);
        P.Text(B - 12. - CountWidth, HeadingY + 6., CountWidth, Count, Small, Gold);
        if (Unit->Cohesion.IsSet())
        {
            const FText Labels[] = {LOCTEXT("Morale", "Боевой дух"), LOCTEXT("Cohesion", "Сплочённость"),
                                    LOCTEXT("Fatigue", "Усталость")};
            const int32 Values[] = {Unit->Morale, Unit->Cohesion.GetValue(), Unit->Fatigue};
            for (int32 I = 0; I < 3; ++I)
            {
                const auto Percent = FString::Printf(TEXT("%d%%"), Values[I]);
                if (HQ)
                {
                    const double Y = 42. + 36. * I;
                    const auto Row = RegimentOfficerLayout::ArrangeMetric(UW, Measure->Measure(Percent, Key).X);
                    P.Text(U, Y, Row.captionWidth, Labels[I].ToString(), Small, Quiet);
                    P.FullText(U + Row.valueX, Y, Row.valueWidth, Percent, Key, Ivory);
                    P.Bar(U, Y + 23, UW, 6, Values[I] * .01, I == 2 ? Gold : Green);
                }
                else
                {
                    const double Cell = UW / 3., X = U + I * Cell;
                    P.Text(X, 58, Cell - 4., Percent, Value, Ivory);
                    P.Text(X, 95, Cell - 4., Labels[I].ToString(), Small, Quiet);
                    P.Bar(X, 123, Cell - 10., 5, Values[I] * .01, I == 2 ? Gold : Green);
                }
            }
        }
        else
            P.Text(U, 49, UW, Unit->Activity.ToString(), Small, Quiet);
    }
    else
        P.Text(U, 14, UW, State.CommandScope.ToString(), Title, Quiet);
    if (HQ)
    {
        const double X = B + 13, Width = C - X - 10.;
        P.Text(X, 11, Width, LOCTEXT("Army", "Состояние армии").ToString(), Title, Ivory);
        const uint64 Crisis = Battle->GetActiveCrisisRegiment();
        int32 Row = 0;
        for (int32 Pass = 0; Pass < 2 && Row < 3; ++Pass)
            for (const auto &Card : Cards)
            {
                if (Row == 3)
                    break;
                if (Card.Living <= 0 || (Unit && Card.Id == Unit->Id) || (Card.Id == Crisis) != (Pass == 0))
                    continue;
                const double Y = 46. + 36. * Row++;
                P.Box(X, Y + 3, 3, 13, Card.Id == Crisis ? Amber : Green);
                const FString Status = Card.Id == Crisis  ? LOCTEXT("InDanger", "Под угрозой").ToString()
                                       : Card.bDisordered ? LOCTEXT("Disorder", "Строй нарушен").ToString()
                                       : Card.bContact    ? LOCTEXT("Contact", "Контакт").ToString()
                                                          : FString::FromInt(Card.Living);
                const double StatusWidth = FMath::Min(Width * .54, Measure->Measure(Status, Small).X + 3.);
                P.Text(X + 7, Y, Width - StatusWidth - 11., StaffName(*Battle, Card.Name), Small, Ivory);
                P.Text(X + Width - StatusWidth, Y, StatusWidth, Status, Small, Card.Id == Crisis ? Amber : Gold);
            }
        if (!Row)
            P.Text(X, 44, Width, LOCTEXT("NoOthers", "Других частей нет").ToString(), Small, Quiet);
        PaintStaffMap(P, *Battle, Cards, C + 9, 10, W - C - 18, H - 18);
    }
    else
    {
        const double X = B + 14., Width = W - X - 12.;
        if (State.CommandTier == 2 && !State.StaffLink.IsEmpty() && !State.bPlanning)
        {
            P.Text(X, HeadingY, Width, LOCTEXT("GroupHoldShortcut", "J · Всей группе стоять").ToString(), Key, Gold);
            if (Battle->IsOfficerOrderVisible(ERegimentPlayerOrder::GroupManeuver))
                P.Text(X, 42, Width, LOCTEXT("GroupMoveShortcut", "H · Вести группу    M · Вести полк").ToString(), Key, Ivory);
            else if (State.bCanCommand)
                P.Text(X, 42, Width, LOCTEXT("RegimentMoveShortcut", "M · Переместить полк").ToString(), Key, Ivory);
            P.Text(X, 71, Width, State.StaffLink.ToString(), Small, State.bStaffLinkLimited ? Amber : Quiet);
            return Layer + 1;
        }
        const bool ShowVoice = !Battle->IsBattlePaused() && State.SignalWarning.IsEmpty() &&
                               !RegimentOfficerSettings().HasBinding(EKeys::LeftAlt) && Unit && Unit->Id == Selected &&
                               !State.bPlanning;
        int32 Row = 0;
        if (ShowVoice)
            for (const auto Action : battle::FieldOfficerActions)
            {
                if (Row == 2)
                    break;
                if (!Battle->GetVoiceOrderRow(Action).bReady)
                    continue;
                const double Y = 40. + 28. * Row++;
                P.Box(X, Y, 54, 23, FLinearColor(FColor(83, 73, 55)));
                P.Text(X + 4, Y, 50, FString::Printf(TEXT("Alt+%d"), int32(Action)), Key, Ivory);
                P.Text(X + 62, Y, Width - 62., RegimentVoiceOrders::Phrase(Action).ToString(), Small, Ivory);
            }
        if (Row || (!ShowVoice && State.SignalWarning.IsEmpty() && State.bCanCommand && !State.bPlanning))
        {
            const auto Caption = State.bWallPost ? LOCTEXT("WallShortcuts", "Tab · Удержание и огонь")
                : State.bAdditionalRegiments ? LOCTEXT("RegimentSwitch", "M · Переместить    R · Сменить полк")
                : LOCTEXT("RegimentFollow", "M · Переместить    F · За мной");
            P.Text(X, HeadingY, Width, Caption.ToString(), Key, Gold);
        }
        else if (!State.SignalWarning.IsEmpty())
        {
            const bool OutOfRange = !State.SignalStatus.EqualTo(State.SignalWarning);
            const auto Heading = OutOfRange ? LOCTEXT("SignalBeyondRange", "Полк вне слышимости") : State.SignalWarning;
            P.Text(X, HeadingY, Width, Heading.ToString(), Title, Ivory);
            if (OutOfRange)
                P.Text(X, 52, Width, State.SignalStatus.ToString(), Small, Amber);
        }
        else if (!Row && ShowVoice)
        {
            const auto Status = Battle->GetVoiceOrderRow(battle::OfficerOrderAction::FollowMe).Status;
            P.Text(X, HeadingY, Width, LOCTEXT("VoiceOutOfRange", "Голосовые приказы").ToString(), Title, Ivory);
            P.Text(X, 52, Width, Status.ToString(), Small, Quiet);
        }
    }
    return Layer + 1;
}

#undef LOCTEXT_NAMESPACE
