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

Mode GetMode(const ARegimentBattleField* Field)
{
    if (!Field)
        return Mode::Hidden;
    const auto& State = Field->GetOfficerControlState();
    return RegimentOfficerLayout::ModeFor(State.bActive, Field->OfficerCommandsOpen(),
        State.bMage || State.bTimeSpellBook || State.DragonTorsoLimit || Field->GetPendingOfficerPreview() != nullptr);
}

float Height(const ARegimentBattleField* Field)
{
    switch (GetMode(Field))
    {
    case Mode::Headquarters: return 136.f;
    case Mode::Field: return 112.f;
    default: return 0.f;
    }
}

FSlateFontInfo Heading(float Size)
{
    static const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Battle/UI/OldStandard-Bold.ttf"));
    static const TSharedPtr<const FCompositeFont> Font = FPaths::FileExists(Path)
        ? MakeShared<FCompositeFont>(FName(TEXT("Bold")), Path, EFontHinting::Default, EFontLoadingPolicy::LazyLoad)
        : TSharedPtr<const FCompositeFont>();
    return Font ? FSlateFontInfo(Font, Size, FName(TEXT("Bold"))) : FCoreStyle::GetDefaultFontStyle("Bold", Size);
}
}

namespace
{
const FLinearColor Ivory(FColor(247,238,213)), Gold(FColor(217,180,118)), Quiet(FColor(194,188,171));
const FLinearColor Ink(FColor(22,25,29,245)), Line(FColor(129,109,76)), Red(FColor(193,62,54));
const FLinearColor Green(FColor(132,173,140)), Amber(FColor(240,156,83));

struct StaffPainter
{
    const FGeometry& Geometry;
    FSlateWindowElementList& Elements;
    int32 Layer;
    const FSlateFontMeasure& Measure;

    void Box(double X, double Y, double W, double H, FLinearColor Color) const
    {
        if (W <= 0 || H <= 0) return;
        FSlateDrawElement::MakeBox(Elements, Layer, Geometry.ToPaintGeometry(FVector2D(W,H), FSlateLayoutTransform(FVector2D(X,Y))),
            FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")), ESlateDrawEffect::None, Color);
    }
    void Stroke(TArray<FVector2D> Points, FLinearColor Color, float Thickness = 1.f) const
    {
        FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), MoveTemp(Points), ESlateDrawEffect::None, Color, true, Thickness);
    }
    void Text(double X, double Y, double Width, const FString& Value, const FSlateFontInfo& Font, FLinearColor Color) const
    {
        if (Value.IsEmpty() || Width < 12.) return;
        FString Display = Value;
        if (Measure.Measure(Display, Font).X > Width)
        {
            int32 Low = 0, High = Display.Len();
            while (Low < High)
            {
                const int32 Mid = (Low + High + 1) / 2;
                if (Measure.Measure(Display.Left(Mid) + TEXT("…"), Font).X <= Width) Low = Mid;
                else High = Mid - 1;
            }
            Display = Display.Left(Low) + TEXT("…");
        }
        FSlateDrawElement::MakeText(Elements, Layer, Geometry.ToPaintGeometry(FVector2D(Width,36), FSlateLayoutTransform(FVector2D(X,Y))),
            Display, Font, ESlateDrawEffect::None, Color);
    }
    void Bar(double X, double Y, double W, double H, double Fraction, FLinearColor Color) const
    {
        Box(X,Y,W,H,Line);
        Box(X+1,Y+1,W-2,H-2,FLinearColor(FColor(45,43,41)));
        Box(X+1,Y+1,(W-2)*FMath::Clamp(Fraction,0.,1.),H-2,Color);
    }
};

FString StaffName(const ARegimentBattleField& Field, const FText& Name)
{
    FString Value = Name.ToString();
    const auto& Faction = Field.GetHudState().BlueFaction;
    if (!Faction.IsEmpty()) Value.RemoveFromStart(Faction.ToString() + TEXT(" · "));
    return Value;
}

void PaintStaffMap(const StaffPainter& P, const ARegimentBattleField& Field, TConstArrayView<FRegimentFieldCard> Cards,
    double X, double Y, double W, double H)
{
    const auto Map = Field.GetOfficerMap();
    if (!Map || W < 40. || H < 30. || Map->HalfExtentMeters.GetMin() <= 0.) return;
    P.Box(X,Y,W,H,Line);
    P.Box(X+1,Y+1,W-2,H-2,FLinearColor(FColor(209,191,151)));
    const double Scale = FMath::Min((W-10.)/(2.*Map->HalfExtentMeters.Y), (H-10.)/(2.*Map->HalfExtentMeters.X));
    const FVector2D Center(X + W*.5, Y + H*.5);
    const auto Point = [&](double East, double North)
    {
        return Center + FVector2D(FMath::Clamp(East, -Map->HalfExtentMeters.Y, Map->HalfExtentMeters.Y),
            -FMath::Clamp(North, -Map->HalfExtentMeters.X, Map->HalfExtentMeters.X)) * Scale;
    };
    const auto WorldPoint = [&](const FVector& Pos) { return Point((Pos.Y-Map->Origin.Y)*.01,(Pos.X-Map->Origin.X)*.01); };
    const auto Corner = Point(-Map->HalfExtentMeters.Y, Map->HalfExtentMeters.X);
    const auto Far = Point(Map->HalfExtentMeters.Y, -Map->HalfExtentMeters.X);
    const FLinearColor Grid(FColor(152,134,103));
    for (int32 I=0; I<=4; ++I)
    {
        const auto At = FMath::Lerp(Corner, Far, I*.25);
        P.Stroke({{At.X,Corner.Y},{At.X,Far.Y}},Grid);
        P.Stroke({{Corner.X,At.Y},{Far.X,At.Y}},Grid);
    }
    for (const auto& Feature : Map->Terrain)
    {
        using Kind = battle::TerrainFeature;
        const auto A = Point(Feature.min_y,Feature.max_x), B = Point(Feature.max_y,Feature.min_x);
        const auto Color = Feature.feature == Kind::River || Feature.feature == Kind::Ford ? FColor(99,137,148) :
            Feature.feature == Kind::Forest || Feature.feature == Kind::Hedge ? FColor(117,134,98) : FColor(156,133,98);
        P.Box(A.X,A.Y,FMath::Max(1.,B.X-A.X),FMath::Max(1.,B.Y-A.Y),FLinearColor(Color));
    }
    if (Map->Hill)
        if (const auto Crest = battle::HillObjectiveCrest(*Map->Hill))
        {
            TArray<FVector2D> Outline;
            for (int32 I=0; I<=24; ++I)
            {
                const double Angle = I*(2.*PI/24.);
                Outline.Add(Point(Crest->center.y + Crest->radius_y_m*FMath::Sin(Angle),
                    Crest->center.x + Crest->radius_x_m*FMath::Cos(Angle)));
            }
            P.Stroke(MoveTemp(Outline), FLinearColor(FColor(127,110,78)));
        }
    const auto Crisis = Field.GetActiveCrisisRegiment();
    for (const auto& Card : Cards)
    {
        if (Card.Living <= 0 || Card.Location.ContainsNaN()) continue;
        const auto At = WorldPoint(Card.Location);
        P.Box(At.X-4,At.Y-2,8,4,FLinearColor(FColor(42,49,53)));
        P.Box(At.X-3,At.Y-1,6,2,Card.Id == Crisis ? Amber : FLinearColor(FColor(79,142,180)));
    }
    FVector Objective;
    TArray<FVector> Outline;
    FLinearColor Tint;
    if (Field.GetMissionMarker(Objective,Outline,Tint))
    {
        const auto At = WorldPoint(Objective);
        P.Stroke({At+FVector2D(0,-4),At+FVector2D(4,0),At+FVector2D(0,4),At+FVector2D(-4,0),At+FVector2D(0,-4)},FLinearColor(FColor(97,68,31)),1.6f);
    }
    const auto At = WorldPoint(Map->OfficerLocation);
    P.Box(At.X-2.5,At.Y-2.5,5,5,FLinearColor(FColor(55,40,28)));
    P.Box(At.X-1.5,At.Y-1.5,3,3,Ivory);
}
}

void SRegimentOfficerDisplay::Construct(const FArguments& Args)
{
    Field = Args._Field;
    SetVisibility(EVisibility::HitTestInvisible);
    SetClipping(EWidgetClipping::ClipToBounds);
    ForceVolatile(true);
}

FVector2D SRegimentOfficerDisplay::ComputeDesiredSize(float) const
{
    return FVector2D(0.,RegimentOfficerDisplay::Height(Field.Get()));
}

int32 SRegimentOfficerDisplay::OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
    FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const
{
    const auto* Battle = Field.Get();
    const auto Mode = RegimentOfficerDisplay::GetMode(Battle);
    if (Mode == RegimentOfficerLayout::Mode::Hidden) return Layer;
    const bool HQ = Mode == RegimentOfficerLayout::Mode::Headquarters;
    const auto Size = Geometry.GetLocalSize();
    const bool Wide = Size.X >= 1080.;
    const double W = Size.X, H = Size.Y;
    const double A = W*(HQ ? .31 : .34), B = W*(HQ ? .55 : .70), C = W*.76;
    const auto& State = Battle->GetOfficerControlState();
    const uint64 Selected = Battle->GetSelectedRegimentCard();
    const auto Cards = Battle->GetRegimentCards();
    const auto* Unit = Cards.FindByPredicate([Selected](const auto& Card) { return Card.Id == Selected && Card.Living > 0; });
    const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    const StaffPainter P{Geometry,Elements,Layer+1,*Measure};
    const auto Title = RegimentOfficerDisplay::Heading(Wide ? 20.f : 17.f);
    const auto Value = RegimentOfficerDisplay::Heading(Wide ? 24.f : 20.f);
    const auto Small = FCoreStyle::GetDefaultFontStyle("Regular", Wide ? 12 : 11);
    const auto Key = FCoreStyle::GetDefaultFontStyle("Bold", 11);
    P.Box(0,0,W,H,Ink);
    P.Box(0,0,W,2,Gold);
    P.Box(0,4,W,1,Line);
    P.Box(A,13,1,H-23,Line);
    P.Box(B,13,1,H-23,Line);
    if (HQ) P.Box(C,13,1,H-23,Line);
    const double IdentityX = Wide ? 81. : 69.;
    const double Available = A - IdentityX - 10.;
    P.Text(IdentityX,10,Available,State.Officer.ToString(),Title,Ivory);
    if (State.HealthFraction.IsSet())
    {
        P.Text(IdentityX,38,Available,FText::Format(LOCTEXT("Health","Здоровье  {0}"),FText::AsPercent(State.HealthFraction.GetValue())).ToString(),Small,Ivory);
        P.Bar(IdentityX,59,Available,10,State.HealthFraction.GetValue(),Red);
    }
    P.Text(IdentityX,75,Available,State.PresenceSummary.ToString(),Small,Gold);
    if (HQ) P.Text(IdentityX,99,Available,State.CommandTitle.ToString(),Small,Quiet);
    const double U = A + 14., UW = B-U-13.;
    if (Unit)
    {
        const FString Count = FString::Printf(TEXT("%d / %d"),Unit->Living,Unit->Starting);
        const double CountWidth = Measure->Measure(Count,Small).X + 4.;
        P.Text(U,10,UW-CountWidth-6.,StaffName(*Battle,Unit->Name),Title,Ivory);
        P.Text(B-12.-CountWidth,16,CountWidth,Count,Small,Gold);
        if (Unit->Cohesion.IsSet())
        {
            const FText Labels[] = {LOCTEXT("Morale","Боевой дух"),LOCTEXT("Cohesion","Сплочённость"),LOCTEXT("Fatigue","Усталость")};
            const int32 Values[] = {Unit->Morale,Unit->Cohesion.GetValue(),Unit->Fatigue};
            for (int32 I=0; I<3; ++I)
            {
                const auto Percent = FString::Printf(TEXT("%d%%"),Values[I]);
                if (HQ)
                {
                    const double Y = 40. + 28.*I;
                    P.Text(U,Y,UW-43.,Labels[I].ToString(),Small,Quiet);
                    P.Text(B-54,Y,42,Percent,Key,Ivory);
                    P.Bar(U,Y+18,UW,5,Values[I]*.01,I==2 ? Gold : Green);
                }
                else
                {
                    const double Cell = UW/3., X = U + I*Cell;
                    P.Text(X,39,Cell-4.,Percent,Value,Ivory);
                    P.Text(X,71,Cell-4.,Labels[I].ToString(),Small,Quiet);
                    P.Bar(X,93,Cell-10.,4,Values[I]*.01,I==2 ? Gold : Green);
                }
            }
        }
        else P.Text(U,49,UW,Unit->Activity.ToString(),Small,Quiet);
    }
    else P.Text(U,14,UW,State.CommandScope.ToString(),Title,Quiet);
    if (HQ)
    {
        const double X = B+13, Width = C-X-10.;
        P.Text(X,11,Width,LOCTEXT("Army","Состояние армии").ToString(),Title,Ivory);
        const uint64 Crisis = Battle->GetActiveCrisisRegiment();
        int32 Row = 0;
        for (int32 Pass=0; Pass<2 && Row<3; ++Pass)
            for (const auto& Card : Cards)
            {
                if (Row==3) break;
                if (Card.Living<=0 || Card.Id==Selected || (Card.Id==Crisis)!=(Pass==0)) continue;
                const double Y=43.+27.*Row++;
                P.Box(X,Y+3,3,13,Card.Id==Crisis ? Amber : Green);
                const FString Status = Card.Id==Crisis ? LOCTEXT("InDanger","Под угрозой").ToString() :
                    Card.bDisordered ? LOCTEXT("Disorder","Строй нарушен").ToString() :
                    Card.bContact ? LOCTEXT("Contact","Контакт").ToString() : FString::FromInt(Card.Living);
                const double StatusWidth = FMath::Min(Width*.54,Measure->Measure(Status,Small).X+3.);
                P.Text(X+7,Y,Width-StatusWidth-11.,StaffName(*Battle,Card.Name),Small,Ivory);
                P.Text(X+Width-StatusWidth,Y,StatusWidth,Status,Small,Card.Id==Crisis ? Amber : Gold);
            }
        if (!Row) P.Text(X,44,Width,LOCTEXT("NoOthers","Других частей нет").ToString(),Small,Quiet);
        PaintStaffMap(P,*Battle,Cards,C+9,10,W-C-18,H-18);
    }
    else
    {
        const double X = B+14., Width=W-X-12.;
        const bool ShowVoice = !RegimentOfficerSettings().HasBinding(EKeys::LeftAlt) && Unit && !State.bPlanning;
        int32 Row = 0;
        if (ShowVoice)
            for (const auto Action : {battle::OfficerOrderAction::FollowMe,battle::OfficerOrderAction::HoldFormation,battle::OfficerOrderAction::CloseRanks})
            {
                const double Y=11.+22.*Row++;
                P.Box(X,Y,49,18,FLinearColor(FColor(83,73,55)));
                P.Text(X+4,Y,45,FString::Printf(TEXT("Alt+%d"),int32(Action)),Key,Ivory);
                P.Text(X+56,Y,Width-56.,RegimentVoiceOrders::Phrase(Action).ToString(),Small,Ivory);
            }
        const double Y=11.+22.*Row;
        P.Box(X,Y,49,18,FLinearColor(FColor(83,73,55)));
        P.Text(X+4,Y,45,TEXT("Tab"),Key,Ivory);
        P.Text(X+56,Y,Width-56.,LOCTEXT("AllOrders","Все приказы").ToString(),Small,Gold);
    }
    return Layer+1;
}

#undef LOCTEXT_NAMESPACE
