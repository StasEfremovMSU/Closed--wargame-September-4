#include "SRegimentBattleHud.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "RegimentAudioSettings.h"
#include "RegimentBattleCrisisPresentation.h"
#include "RegimentBattleField.h"
#include "RegimentCommandStyle.h"
#include "RegimentStaffOrders.h"
#include "RegimentTacticalOrders.h"
#include "RegimentTacticalPresentation.h"
#include "RegimentUiText.h"
#include "RegimentDirectPossession.h"
#include "RegimentBattleNotices.h"
#include "RegimentBattlePlayback.h"
#include "RegimentOfficerSettings.h"
#include "RegimentOfficerOrders.h"
#include "RegimentVoiceOrdersPresentation.h"
#include "SRegimentOfficerPicker.h"
#include "SRegimentOfficerDisplay.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "SRegimentCommandPanel.h"
#include "SRegimentCommanderAvatar.h"
#include "SRegimentCommanderTraits.h"
#include "SRegimentFieldOverlay.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SInputKeySelector.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "battle/Magic.h"
#include "battle/Terrain.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Layout/ArrangedChildren.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#endif

#define LOCTEXT_NAMESPACE "RegimentBattleHud"

namespace
{
using RegimentAudioSettings::EMenuSound;
using RegimentAudioSettings::PlayMenuSound;

const auto& Ink = RegimentCommandStyle::Paper;
const auto& Muted = RegimentCommandStyle::Subdued;
const auto& Brass = RegimentCommandStyle::Gold;
const auto& ControlTint = RegimentCommandStyle::Slate;
const auto& SelectedTint = RegimentCommandStyle::Highlight;
const auto& OfficerEdge = RegimentCommandStyle::Rule;
const auto& Panel = RegimentCommandStyle::Panel;
const auto& OfficerSection = RegimentCommandStyle::Section;
const auto& OfficerSelect = RegimentCommandStyle::OfficerSelect;
const FLinearColor Blue = FLinearColor(FColor::FromHex(TEXT("9CC9E9")));
const FLinearColor Orange = FLinearColor(FColor::FromHex(TEXT("FDB589")));
const FLinearColor Edge = FLinearColor(FColor::FromHex(TEXT("3A4B63")));
const FSlateRoundedBoxBrush OfficerPortraitFrame(FLinearColor(FColor::FromHex(TEXT("141D25"))), 3.f, OfficerEdge, 1.f);
const FSlateRoundedBoxBrush MagicPanel(FLinearColor(FColor::FromHex(TEXT("211A2DF8"))), 7.f,
    FLinearColor(FColor::FromHex(TEXT("816993"))), 1.f);
const FLinearColor MagicInk = FLinearColor(FColor::FromHex(TEXT("E9C9FF")));
const FLinearColor MagicControlTint(0.35f, 0.21f, 0.43f);
const FLinearColor TimeAccent(FColor::FromHex(TEXT("86DFD0")));
const FLinearColor TimeControl(FColor::FromHex(TEXT("204044")));
const FLinearColor TimeNotice(FColor::FromHex(TEXT("D8B87C")));
const FSlateRoundedBoxBrush TimePanel(FLinearColor(FColor::FromHex(TEXT("101F27FA"))), 6.f,
    FLinearColor(FColor::FromHex(TEXT("447C77"))), 1.f);
const FSlateRoundedBoxBrush TimeSection(FLinearColor(FColor::FromHex(TEXT("1C333AFB"))), 4.f);
const FSlateRoundedBoxBrush Track(FLinearColor(FColor::FromHex(TEXT("3A4C64"))), 2.f);
const FSlateRoundedBoxBrush Fill(FLinearColor::White, 2.f);
const FSlateRoundedBoxBrush KeyBackground(FLinearColor(FColor::FromHex(TEXT("16191D"))), 1.f);
const FSlateRoundedBoxBrush NoticePin(FLinearColor::White, 3.f, FLinearColor::Black, 1.f);
const FSlateRoundedBoxBrush AimLine(Ink, 1.f, FLinearColor(0.f, 0.f, 0.f, .8f), .65f);
const FSlateRoundedBoxBrush ActionMessage(FLinearColor(FColor::FromHex(TEXT("111A27FA"))), 6.f, Brass, 1.f);
constexpr float TacticalDockWidth = RegimentCommandStyle::DockWidth;
constexpr float BottomControlsHeight = 82.f;
constexpr float CrisisCardTop = 56.f;

TSharedRef<SWidget> MakeBattleRegimentRoster(TWeakObjectPtr<ARegimentBattleField> Field, bool bOfficerMode);

FLinearColor NoticeTeamColor(int32 Team)
{
    return Team == 0 ? Blue : Team == 1 ? Orange : Ink;
}

FText NoticeHeading(const FRegimentBattleNotice& Notice)
{
    const bool bOurs = Notice.Actor.Team == 0;
    switch (Notice.Kind)
    {
        case ERegimentBattleNotice::SpellCasting:
            return bOurs ? LOCTEXT("NoticeFriendlyCasting", "Союзник готовит")
                         : LOCTEXT("NoticeEnemyCasting", "Враг готовит");
        case ERegimentBattleNotice::SpellFlight:
            return bOurs ? LOCTEXT("NoticeFriendlySpellFlight", "Союзник")
                         : LOCTEXT("NoticeEnemySpellFlight", "Враг");
        case ERegimentBattleNotice::Flank:
            return bOurs ? LOCTEXT("NoticeFlankSuccess", "Фланговый удар удался")
                         : LOCTEXT("NoticeFlankReceived", "Удар по нашему флангу");
        case ERegimentBattleNotice::Rear:
            return bOurs ? LOCTEXT("NoticeRearSuccess", "Удар в тыл удался")
                         : LOCTEXT("NoticeRearReceived", "Наш полк атакован с тыла");
        case ERegimentBattleNotice::OfficerLost:
            return bOurs ? LOCTEXT("NoticeOwnOfficerLost", "Наш офицер выбыл")
                         : LOCTEXT("NoticeEnemyOfficerLost", "Офицер противника выбыл");
        case ERegimentBattleNotice::StandardLost:
            return bOurs ? LOCTEXT("NoticeOwnStandardLost", "Наш знаменосец выбыл")
                         : LOCTEXT("NoticeEnemyStandardLost", "Знаменосец противника выбыл");
        case ERegimentBattleNotice::StandardDropped:
            return LOCTEXT("NoticeStandardDropped", "Знамя упало");
        case ERegimentBattleNotice::StandardCaptured:
            return LOCTEXT("NoticeStandardCaptured", "Знамя захвачено");
        case ERegimentBattleNotice::StandardRecovered:
            return LOCTEXT("NoticeStandardRecovered", "Знамя возвращено");
        case ERegimentBattleNotice::Handover:
            return Notice.TransferTicks == 0 ? LOCTEXT("NoticeImmediateHandover", "Офицер выбыл · смена сразу")
                : FText::Format(LOCTEXT("NoticeHandoverDelay", "Офицер выбыл · смена через {0} с"),
                    FText::AsNumber(double(Notice.TransferTicks) * FRegimentBattlePlayback::StepSeconds));
        case ERegimentBattleNotice::Vacant:
            return bOurs ? LOCTEXT("NoticeOwnVacant", "Наш офицер выбыл · замены нет")
                         : LOCTEXT("NoticeEnemyVacant", "Офицер противника выбыл · замены нет");
        case ERegimentBattleNotice::Charge:
            if (Notice.Aspect == battle::AttackAspect::Rear)
                return bOurs ? LOCTEXT("NoticeOwnRearCharge", "Наш натиск с тыла")
                             : LOCTEXT("NoticeEnemyRearCharge", "Натиск противника с тыла");
            if (Notice.Aspect == battle::AttackAspect::Flank)
                return bOurs ? LOCTEXT("NoticeOwnFlankCharge", "Наш натиск во фланг")
                             : LOCTEXT("NoticeEnemyFlankCharge", "Натиск противника во фланг");
            return bOurs ? LOCTEXT("NoticeOwnCharge", "Наш натиск") : LOCTEXT("NoticeEnemyCharge", "Натиск противника");
        case ERegimentBattleNotice::Retreat:
            return bOurs ? LOCTEXT("NoticeRetreatOwn", "Наш полк отступает")
                         : LOCTEXT("NoticeRetreatEnemy", "Противник отступает");
        case ERegimentBattleNotice::Rout:
            return bOurs ? LOCTEXT("NoticeRoutOwn", "Наш полк бежит")
                         : LOCTEXT("NoticeRoutEnemy", "Противник бежит");
        case ERegimentBattleNotice::Rally:
            return bOurs ? LOCTEXT("NoticeRallyOwn", "Наш полк собирается")
                         : LOCTEXT("NoticeRallyEnemy", "Противник собирает полк");
        case ERegimentBattleNotice::Rallied:
            return bOurs ? LOCTEXT("NoticeRalliedOwn", "Наш полк собрался")
                         : LOCTEXT("NoticeRalliedEnemy", "Полк противника собрался");
    }
    return FText::GetEmpty();
}

FString FitNoticeName(const FText& Text, const FSlateFontMeasure& Measure, const FSlateFontInfo& Font, double Width)
{
    if (Measure.Measure(Text, Font).X <= Width)
        return Text.ToString();

    const FString Ellipsis = TEXT("…");
    const double EllipsisWidth = Measure.Measure(FStringView(Ellipsis), Font).X;
    const int32 LastCharacter = Measure.FindLastWholeCharacterIndexBeforeOffset(Text, Font,
        FMath::FloorToInt(Width - EllipsisWidth));
    return Text.ToString().Left(FMath::Max(0, LastCharacter + 1)) + Ellipsis;
}

class SRegimentNoticeLayer final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SRegimentNoticeLayer) {}
        SLATE_ARGUMENT(ARegimentBattleField*, Field)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Field = Args._Field;
        SetVisibility(EVisibility::HitTestInvisible);
        ForceVolatile(true);
    }

    FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
        FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& WidgetStyle, bool) const override
    {
        const auto* Battle = Field.Get();
        if (!Battle || Battle->IsSiegePotentialMapOpen() || Battle->GetBattleNotices().IsEmpty())
            return Layer;
        const auto* World = Battle->GetWorld();
        const auto* Controller = World ? World->GetFirstPlayerController() : nullptr;
        int32 ViewWidth = 0, ViewHeight = 0;
        if (Controller)
            Controller->GetViewportSize(ViewWidth, ViewHeight);
        if (ViewWidth <= 0 || ViewHeight <= 0)
            return Layer;

        const FVector2D Size = Geometry.GetLocalSize();
        const FVector2D ToLocal = Size / FVector2D(ViewWidth, ViewHeight);
        const auto Font = FCoreStyle::GetDefaultFontStyle("Bold", 15);
        const auto NameFont = FCoreStyle::GetDefaultFontStyle("Regular", 13);
        const auto FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
        const FLinearColor PanelTint = Panel.GetTint(WidgetStyle);
        const double Bottom = Size.Y - (Battle->OfficerCommandsOpen() ? 230.0 :
            Battle->GetOfficerControlState().bActive ? 98.0 : 66.0);
        const uint64 Tick = Battle->GetBattleNoticeTick();
        TArray<FBox2D, TInlineAllocator<8>> Placed;
        const auto Notices = Battle->GetBattleNotices();
        const auto SpellFont = FCoreStyle::GetDefaultFontStyle("Bold", 11);
        int32 SpellCount = 0;
        // Reserve room for casualties and standards before placing short-lived spell cues.
        for (int32 Pass = 0; Pass < 2; ++Pass)
        for (int32 Index = Notices.Num() - 1; Index >= 0 && Placed.Num() < 8; --Index)
        {
            const auto& Notice = Notices[Index];
            const bool bSpell = Notice.Kind == ERegimentBattleNotice::SpellCasting ||
                Notice.Kind == ERegimentBattleNotice::SpellFlight;
            if (bSpell != (Pass == 1) || (bSpell && SpellCount >= 3)) continue;
            const double Age = double(Tick - Notice.Tick) / (FRegimentBattleNotices::LifetimeTicks * (bSpell ? .52 : 1.));
            if (Age >= 1.0)
                continue;
            FVector2D Pixels;
            if (!Controller->ProjectWorldLocationToScreen(Notice.Location + FVector(0, 0, 105), Pixels, true))
                continue;
            const FVector2D Anchor = Pixels * ToLocal;
            if (Anchor.X < 8 || Anchor.X > Size.X - 8 || Anchor.Y < 84 || Anchor.Y > Bottom)
                continue;

            if (bSpell)
            {
                const FString Text = NoticeHeading(Notice).ToString() + TEXT(" · ") +
                    FitNoticeName(Notice.Actor.Name, *FontMeasure, SpellFont, 148.);
                const auto TextSize = FontMeasure->Measure(Text, SpellFont);
                const FVector2D Extent = TextSize + FVector2D(14, 6);
                if (Extent.X > Size.X - 16.) continue;
                const FVector2D At(FMath::Clamp(Anchor.X - Extent.X * .5, 8., Size.X - Extent.X - 8.),
                    Anchor.Y - Extent.Y - 12. - 12. * Age);
                const FBox2D Rect(At, At + Extent);
                if (At.Y < 77. || Overlaps(Placed, Rect)) continue;
                Placed.Add(Rect);
                ++SpellCount;
                const float Alpha = float(1. - FMath::SmoothStep(.55, 1., Age));
                FSlateDrawElement::MakeBox(Elements, Layer+1,
                    Geometry.ToPaintGeometry(Extent, FSlateLayoutTransform(At)), &Panel,
                    ESlateDrawEffect::None, PanelTint * FLinearColor(1,1,1,.56f*Alpha));
                FSlateDrawElement::MakeText(Elements, Layer+2,
                    Geometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(At + FVector2D(7,3))),
                    Text, SpellFont, ESlateDrawEffect::None, NoticeTeamColor(Notice.Actor.Team) * FLinearColor(1,1,1,.88f*Alpha));
                continue;
            }
            const FText Heading = NoticeHeading(Notice);
            const FVector2D HeadingSize = FontMeasure->Measure(Heading, Font);
            const bool bHasTarget = !Notice.Target.Name.IsEmpty();
            const FString Arrow = bHasTarget ? TEXT("  →  ") : TEXT("");
            const double ArrowWidth = FontMeasure->Measure(FStringView(Arrow), NameFont).X;
            const double TextWidth = Size.X - 40;
            const double NameWidth = FMath::Min(bHasTarget ? 132. : 208., (TextWidth - ArrowWidth) / (bHasTarget ? 2 : 1));
            if (HeadingSize.X > TextWidth || NameWidth < 26.0)
                continue;
            const FString ActorName = FitNoticeName(CompactFieldName(Notice.Actor.Name), *FontMeasure, NameFont, NameWidth);
            const FString TargetName = bHasTarget ? FitNoticeName(CompactFieldName(Notice.Target.Name), *FontMeasure, NameFont, NameWidth) : FString();
            const FVector2D ActorSize = FontMeasure->Measure(FStringView(ActorName), NameFont);
            const FVector2D TargetSize = FontMeasure->Measure(FStringView(TargetName), NameFont);
            const double RowWidth = ActorSize.X + ArrowWidth + TargetSize.X;
            const FVector2D CardSize(FMath::Max(HeadingSize.X, RowWidth) + 24,
                HeadingSize.Y + FMath::Max(ActorSize.Y, TargetSize.Y) + 15);
            FVector2D Position(FMath::Clamp(Anchor.X - CardSize.X * .5, 8.0, Size.X - CardSize.X - 8.0),
                Anchor.Y - CardSize.Y - 22.0 - 18.0 * Age);
            FBox2D Bounds(Position, Position + CardSize);
            for (int32 Attempt = 0; Attempt < 3 && Overlaps(Placed, Bounds); ++Attempt)
            {
                Position.Y -= CardSize.Y + 5.0;
                Bounds = FBox2D(Position, Position + CardSize);
            }
            if (Position.Y < 77.0 || Overlaps(Placed, Bounds))
                continue;
            Placed.Add(Bounds);

            const float Opacity = float(1.0 - FMath::SmoothStep(.68, 1.0, Age));
            const FLinearColor Fade(1.f, 1.f, 1.f, Opacity);
            const FLinearColor ActorTint = NoticeTeamColor(Notice.Actor.Team) * Fade;
            const FLinearColor TargetTint = bHasTarget ? NoticeTeamColor(Notice.Target.Team) * Fade : ActorTint;
            const FVector2D Tail(FMath::Clamp(Anchor.X, Bounds.Min.X + 8.0, Bounds.Max.X - 8.0), Bounds.Max.Y);
            FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(),
                TArray<FVector2D>{Tail, Anchor}, ESlateDrawEffect::None, TargetTint, true, 1.5f);
            FSlateDrawElement::MakeBox(Elements, Layer + 1,
                Geometry.ToPaintGeometry(FVector2D(6, 6), FSlateLayoutTransform(Anchor - FVector2D(3, 3))),
                &NoticePin, ESlateDrawEffect::None, TargetTint);
            FSlateDrawElement::MakeBox(Elements, Layer + 1,
                Geometry.ToPaintGeometry(CardSize, FSlateLayoutTransform(Position)), &Panel,
                ESlateDrawEffect::None, PanelTint * Fade);
            FSlateDrawElement::MakeText(Elements, Layer + 2,
                Geometry.ToPaintGeometry(HeadingSize, FSlateLayoutTransform(Position + FVector2D(12, 6))),
                Heading, Font, ESlateDrawEffect::None, ActorTint);
            const FVector2D NamePosition = Position + FVector2D(12, 8 + HeadingSize.Y);
            FSlateDrawElement::MakeText(Elements, Layer + 2,
                Geometry.ToPaintGeometry(ActorSize, FSlateLayoutTransform(NamePosition)),
                ActorName, NameFont, ESlateDrawEffect::None, ActorTint);
            if (bHasTarget)
            {
                FSlateDrawElement::MakeText(Elements, Layer + 2,
                    Geometry.ToPaintGeometry(FVector2D(ArrowWidth, ActorSize.Y),
                        FSlateLayoutTransform(NamePosition + FVector2D(ActorSize.X, 0))),
                    Arrow, NameFont, ESlateDrawEffect::None, Muted * Fade);
                FSlateDrawElement::MakeText(Elements, Layer + 2,
                    Geometry.ToPaintGeometry(TargetSize,
                        FSlateLayoutTransform(NamePosition + FVector2D(ActorSize.X + ArrowWidth, 0))),
                    TargetName, NameFont, ESlateDrawEffect::None, TargetTint);
            }
        }
        return Layer + 2;
    }

private:
    static bool Overlaps(const TArray<FBox2D, TInlineAllocator<8>>& Placed, const FBox2D& Bounds)
    {
        const FBox2D Gap(Bounds.Min - FVector2D(4, 2), Bounds.Max + FVector2D(4, 2));
        return Placed.ContainsByPredicate([&Gap](const FBox2D& Card) { return Gap.Intersect(Card); });
    }

    TWeakObjectPtr<ARegimentBattleField> Field;
};

const FProgressBarStyle& StrengthStyle()
{
    static const FProgressBarStyle Style = FProgressBarStyle()
        .SetBackgroundImage(Track)
        .SetFillImage(Fill);
    return Style;
}

const FButtonStyle& ControlStyle()
{
    return RegimentCommandStyle::Button();
}

FText StatusText(const ARegimentBattleField* Field)
{
    if (!Field)
        return FText::GetEmpty();

    switch (Field->GetHudState().Status)
    {
        case ERegimentBattleStatus::FormingUp:
            return Field->IsBattlePaused() ? LOCTEXT("Paused", "Пауза")
                                           : LOCTEXT("FormingUp", "Перестроение");
        case ERegimentBattleStatus::Running:
            return Field->IsBattlePaused() ? LOCTEXT("Paused", "Пауза") : LOCTEXT("Running", "Бой идёт");
        case ERegimentBattleStatus::BlueWon:
            return Field->GetHudState().BlueFaction.IsEmpty() ? LOCTEXT("BlueWon", "Победа синих")
                : FText::Format(LOCTEXT("FactionWon", "Победитель — {0}"), Field->GetHudState().BlueFaction);
        case ERegimentBattleStatus::OrangeWon:
            return Field->GetHudState().OrangeFaction.IsEmpty() ? LOCTEXT("OrangeWon", "Победа оранжевых")
                : FText::Format(LOCTEXT("FactionWon", "Победитель — {0}"), Field->GetHudState().OrangeFaction);
        case ERegimentBattleStatus::Draw:
            return LOCTEXT("Draw", "Ничья");
        case ERegimentBattleStatus::Failed:
            return LOCTEXT("Failed", "Ошибка боя");
        default:
            return LOCTEXT("Preparing", "Подготовка");
    }
}

FText StrengthText(int32 Living, int32 Starting)
{
    const auto* CompactNumber = &FNumberFormattingOptions::DefaultNoGrouping();
    return FText::Format(LOCTEXT("StrengthCount", "{0} / {1}"),
        FText::AsNumber(Living, CompactNumber), FText::AsNumber(Starting, CompactNumber));
}

FText ShortFriendlyRegimentName(TWeakObjectPtr<ARegimentBattleField> Field, const FText& FullName)
{
    const auto* Battle = Field.Get();
    if (!Battle || Battle->GetHudState().BlueFaction.IsEmpty())
        return FullName;
    FString ShortName = FullName.ToString();
    const FString Prefix = Battle->GetHudState().BlueFaction.ToString() + TEXT(" · ");
    if (ShortName.RemoveFromStart(Prefix, ESearchCase::CaseSensitive) && !ShortName.IsEmpty())
        return CompactFieldName(FText::AsCultureInvariant(MoveTemp(ShortName)));
    return FullName;
}

TSharedRef<SWidget> MakeRegimentPanel(TWeakObjectPtr<ARegimentBattleField> Field, bool bBlue)
{
    const FLinearColor Accent = bBlue ? Blue : Orange;
    const FText Name = bBlue ? LOCTEXT("BlueSide", "Синие") : LOCTEXT("OrangeSide", "Оранжевые");
    return SNew(SBox)
        .WidthOverride(176.f)
        .Visibility(EVisibility::HitTestInvisible)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
            [
                SNew(STextBlock)
                .ColorAndOpacity(Accent)
                .Font(RegimentOfficerDisplay::Heading(17))
                .Text_Lambda([Field, bBlue, Name]
                {
                    if (const auto* Battle = Field.Get())
                    {
                        const auto& State = Battle->GetHudState();
                        const FText& Faction = bBlue ? State.BlueFaction : State.OrangeFaction;
                        if (!Faction.IsEmpty())
                            return Faction;
                    }
                    return Name;
                })
                .WrapTextAt(176.f).Justification(ETextJustify::Center)
            ]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 2, 0, 5)
            [
                SNew(SScaleBox).Stretch(EStretch::ScaleToFitX).StretchDirection(EStretchDirection::DownOnly)
                [
                    SNew(STextBlock)
                    .ColorAndOpacity(Ink)
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 17))
                    .Text_Lambda([Field, bBlue]
                    {
                        if (const auto* Battle = Field.Get())
                        {
                            const auto& State = Battle->GetHudState();
                            return StrengthText(bBlue ? State.BlueAlive : State.OrangeAlive,
                                bBlue ? State.BlueStarting : State.OrangeStarting);
                        }
                        return FText::GetEmpty();
                    })
                ]
            ]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(SBox).HeightOverride(4.f)
                [
                    SNew(SProgressBar)
                    .Style(&StrengthStyle())
                    .BorderPadding(FVector2D::ZeroVector)
                    .BarFillType(bBlue ? EProgressBarFillType::LeftToRight : EProgressBarFillType::RightToLeft)
                    .FillColorAndOpacity(Accent)
                    .Percent_Lambda([Field, bBlue]() -> TOptional<float>
                    {
                        const auto* Battle = Field.Get();
                        if (!Battle)
                            return 0.f;
                        const auto& State = Battle->GetHudState();
                        const int32 Initial = bBlue ? State.BlueStarting : State.OrangeStarting;
                        return Initial > 0 ? float(bBlue ? State.BlueAlive : State.OrangeAlive) / Initial : 0.f;
                    })
                ]
            ]
        ];
}

TSharedRef<SWidget> MakeControl(TAttribute<FText> Label, TAttribute<FText> Tooltip, float Width,
    TAttribute<FSlateColor> Tint, FOnClicked OnClick, TAttribute<bool> Enabled = true)
{
    return SNew(SBox)
        .WidthOverride(Width)
        .HeightOverride(40.f)
        [
            SNew(SButton)
            .ButtonStyle(&ControlStyle())
            .IsFocusable(false)
            .ButtonColorAndOpacity(Tint)
            .ContentPadding(FMargin(6, 3))
            .IsEnabled(Enabled)
            .HAlign(HAlign_Center)
            .VAlign(VAlign_Center)
            .ToolTipText(Tooltip)
            .OnClicked(OnClick)
            [
                SNew(STextBlock)
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
                .ColorAndOpacity(Ink)
                .Text(Label)
            ]
        ];
}

TSharedRef<SWidget> MakeSpeedControl(TWeakObjectPtr<ARegimentBattleField> Field,
    ERegimentBattleSpeed Speed, FText Label, FText Tooltip)
{
    return MakeControl(Label, Tooltip, 64.f, TAttribute<FSlateColor>::CreateLambda([Field, Speed]() -> FSlateColor
    {
        const auto* Battle = Field.Get();
        return Battle && Battle->GetBattleSpeed() == Speed
            ? FLinearColor(FColor(125, 91, 42)) : ControlTint;
    }), FOnClicked::CreateLambda([Field, Speed]
    {
        if (auto* Battle = Field.Get())
        {
            Battle->SetBattleSpeed(Speed);
            PlayMenuSound(Battle->GetWorld(), EMenuSound::Click);
        }
        return FReply::Handled();
    }));
}

const FRegimentOfficerHudState& OfficerState(TWeakObjectPtr<ARegimentBattleField> Field)
{
    static const FRegimentOfficerHudState Empty;
    const auto* Battle = Field.Get();
    return Battle ? Battle->GetOfficerControlState() : Empty;
}

class SOfficerPresenceEmblem final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SOfficerPresenceEmblem) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&) {}

    FVector2D ComputeDesiredSize(float) const override { return {19.f, 16.f}; }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
        FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool bParentEnabled) const override
    {
        const auto Effect = ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
        const auto Stroke = [&](TArray<FVector2f> Points)
        {
            FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), MoveTemp(Points),
                Effect, Brass, true, 1.4f);
        };
        Stroke({{2.f, 3.f}, {14.f, 3.f}, {13.f, 9.5f}, {8.f, 14.f}, {3.f, 9.5f}, {2.f, 3.f}});
        Stroke({{5.f, 8.5f}, {8.f, 6.f}, {11.f, 8.5f}});
        return Layer;
    }
};

TSharedRef<SWidget> MakeOfficerPresenceEmblem(TWeakObjectPtr<ARegimentBattleField> Field, bool bInteractive)
{
    return SNew(SOfficerPresenceEmblem)
        .Visibility_Lambda([Field, bInteractive]
        {
            if (OfficerState(Field).PresenceSummary.IsEmpty())
                return EVisibility::Collapsed;
            return bInteractive ? EVisibility::Visible : EVisibility::HitTestInvisible;
        })
        .ToolTipText_Lambda([Field, bInteractive]
        {
            return bInteractive ? OfficerState(Field).PresenceDetails : FText::GetEmpty();
        });
}

TSharedRef<SWidget> MakeOfficerPresenceSummary(TWeakObjectPtr<ARegimentBattleField> Field, bool bInteractive)
{
    return SNew(SBox)
        .Padding(FMargin(0.f, 3.f, 0.f, bInteractive ? 6.f : 0.f))
        .Visibility_Lambda([Field, bInteractive]
        {
            if (OfficerState(Field).PresenceSummary.IsEmpty())
                return EVisibility::Collapsed;
            return bInteractive ? EVisibility::SelfHitTestInvisible : EVisibility::HitTestInvisible;
        })
        [
            SNew(STextBlock)
            .Text_Lambda([Field] { return OfficerState(Field).PresenceSummary; })
            .ToolTipText_Lambda([Field, bInteractive]
            {
                return bInteractive ? OfficerState(Field).PresenceDetails : FText::GetEmpty();
            })
            .AutoWrapText(true)
            .ColorAndOpacity(Brass)
            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
        ];
}

const FRegimentDecisionHudEntry* PendingOfficer(TWeakObjectPtr<ARegimentBattleField> Field)
{
    const auto* Battle = Field.Get();
    return Battle ? Battle->GetPendingOfficerPreview() : nullptr;
}

FText DirectPossessionLabel(RegimentDirectPossession::EKind Kind)
{
    using EKind = RegimentDirectPossession::EKind;
    return Kind == EKind::Monster ? LOCTEXT("PossessMonster", "Вселиться в монстра")
        : LOCTEXT("PossessHero", "Вселиться в героя");
}

const FRegimentFieldCard* SelectedDirectPossessionCard(const ARegimentBattleField* Field)
{
    if (!Field)
        return nullptr;
    const auto Selected = Field->GetSelectedRegimentCard();
    return Field->GetRegimentCards().FindByPredicate([Selected](const auto& Card)
    {
        return Card.Id == Selected && Card.bCanEnterOfficer &&
            RegimentDirectPossession::Kind(Card.Command) != RegimentDirectPossession::EKind::None;
    });
}

TSharedRef<SWidget> MakePossessionEntry(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return SNew(SVerticalBox)
        .Visibility_Lambda([Field]
        {
            return OfficerState(Field).bActive ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;
        })
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
        [
            SNew(SBox)
            .Visibility_Lambda([Field]
            {
                return SelectedDirectPossessionCard(Field.Get()) || OfficerState(Field).bCanPossess
                    ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
            })
            [
                MakeControl(TAttribute<FText>::CreateLambda([Field]
                {
                    if (const auto* Card = SelectedDirectPossessionCard(Field.Get()))
                        return FText::Format(LOCTEXT("DirectHotkey", "H · {0}"), DirectPossessionLabel(RegimentDirectPossession::Kind(Card->Command)));
                    return LOCTEXT("PossessOfficer", "G · Выбрать офицера");
                }), TAttribute<FText>::CreateLambda([Field]
                {
                    if (SelectedDirectPossessionCard(Field.Get()))
                        return LOCTEXT("PossessDirectHelp", "H — взять управление выбранным персонажем.");
                    return LOCTEXT("PossessOfficerHelp",
                        "G — выбрать офицера на карте. Клавиша 1 по умолчанию выбирает командующего армией.");
                }), 294.f, FSlateColor(OfficerSelect), FOnClicked::CreateLambda([Field]
                {
                    if (auto* Battle = Field.Get())
                    {
                        if (const auto* Card = SelectedDirectPossessionCard(Battle))
                            Battle->EnterRegimentCardOfficer(Card->Id);
                        else
                            Battle->OpenOfficerPicker();
                    }
                    return FReply::Handled();
                }), TAttribute<bool>::CreateLambda([Field]
                {
                    const auto* Battle = Field.Get();
                    const auto* Card = SelectedDirectPossessionCard(Battle);
                    return !Card || !Battle->IsCardOfficerQueued(Card->Id);
                }))
            ]
        ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
        [
            SNew(SBorder)
            .BorderImage(&Panel)
            .Padding(FMargin(12, 8))
            .Visibility_Lambda([Field]
            {
                return OfficerState(Field).Notice.IsEmpty() || PendingOfficer(Field)
                    ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
            })
            [
                SNew(STextBlock)
                .ColorAndOpacity(Brass)
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))
                .WrapTextAt(320.f)
                .Text_Lambda([Field] { return OfficerState(Field).Notice; })
            ]
        ];
}

bool IsOfficerOrderEnabled(TWeakObjectPtr<ARegimentBattleField> Field, ERegimentPlayerOrder Order)
{
    const auto& State = OfficerState(Field);
    if (!State.bActive)
        return false;
    if (Order == ERegimentPlayerOrder::Release)
        return true;
    if (Order == ERegimentPlayerOrder::Follow &&
        (State.Order.FollowMode == ERegimentFollowMode::JoinInfantry ||
         State.Order.FollowMode == ERegimentFollowMode::LeaveInfantry))
        return true;
    if (Order == ERegimentPlayerOrder::NextRegiment)
        return State.bAdditionalRegiments;
    if (Order == ERegimentPlayerOrder::NextWallPost)
        return State.bNearbyWallPost;
    if (Order == ERegimentPlayerOrder::ReinforceWall)
        return State.bCanReinforceWall;
    if (Order == ERegimentPlayerOrder::AscendFortress)
        return State.bCanAscendFortress;
    if (Order == ERegimentPlayerOrder::DescendFortress)
        return State.bCanDescendFortress;
    if (Order == ERegimentPlayerOrder::ClaimSiegeLadder)
        return State.bCanClaimLadder;
    if (Order == ERegimentPlayerOrder::RaiseSiegeLadder)
        return State.bCanRaiseLadder;
    if (Order == ERegimentPlayerOrder::ClaimSiegeRam)
        return State.bCanClaimRam;
    if (Order == ERegimentPlayerOrder::StrikeSiegeGate)
        return State.bCanStrikeGate;
    using O = ERegimentPlayerOrder;
    if (RegimentTacticalOrders::IsTacticalOrder(Order))
        return Field.IsValid() && Field->IsOfficerOrderVisible(Order);
    if (Order == O::GeneralReinforce)
        return State.bCanReinforceSector;
    if (Order == O::NextArmyGroup)
        return Field.IsValid() && Field->IsOfficerOrderVisible(Order);
    if (State.CommandTier == 3 && RegimentStaffOrders::IsStaffOrder(Order))
        return State.SelectedArmyGroup != 0 || Order == O::CommandHold || Order == O::CommandAttackNearest ||
            Order == O::GeneralAllAdvance;
    if (RegimentStaffOrders::IsStaffOrder(Order))
        return State.bCanCommand || Order == O::CommandHold || Order == O::CommandAttackNearest ||
            Order == O::GeneralAllAdvance || Order == O::StaffRetry;
    if (!State.bCanCommand || State.SignalWarning.IsEmpty() || Order == O::Pace || Order == O::FireSector)
        return State.bCanCommand;
    // The active follow mode can still be cancelled outside signal range.
    return (Order == O::Follow && State.Order.FollowMode == ERegimentFollowMode::OfficerInFront) ||
        (Order == O::FollowRearRank && State.Order.FollowMode == ERegimentFollowMode::OfficerAtRear);
}

TSharedRef<SWidget> MakeOfficerOrder(TWeakObjectPtr<ARegimentBattleField> Field, ERegimentPlayerOrder Order,
    const FText& Key, const FText& Label, const FText& Help)
{
    using O = ERegimentPlayerOrder;
    const bool bPrimary = Order == O::GeneralMainAttack;
    const auto Shortcut = [Field, Key, Order]
    {
        if (Field.IsValid() && Field->UsesTacticalCommand() &&
            (Order == O::Maneuver || Order == O::Hold || Order == O::MeleeAssault ||
                Order == O::Withdraw || Order == O::Follow || Order == O::FollowRearRank))
            return FText::GetEmpty();
        return Key;
    };
    return SNew(SBox).MinDesiredHeight_Lambda([Field, bPrimary]
    {
        return FOptionalSize(OfficerState(Field).CommandTier == 3 ? 26.f : bPrimary ? 38.f : 33.f);
    })
        .Visibility_Lambda([Field, Order]
        {
            const auto* Battle = Field.Get();
            if (Order == ERegimentPlayerOrder::StaffRetry && !OfficerState(Field).bCanRetryDispatch)
                return EVisibility::Collapsed;
            if (OfficerState(Field).DragonTorsoLimit && Order != ERegimentPlayerOrder::Release)
                return EVisibility::Collapsed;
            return Battle && Battle->IsOfficerOrderVisible(Order)
                ? EVisibility::Visible : EVisibility::Collapsed;
        })
        .ToolTipText_Lambda([Field, Order, Help]
        {
            const auto& State = OfficerState(Field);
            if (Order == ERegimentPlayerOrder::Follow)
            {
                if (State.Order.FollowMode == ERegimentFollowMode::JoinInfantry)
                    return LOCTEXT("BerserkerJoinInfantryHelp", "Подойдите к союзной пехоте, чтобы присоединиться.");
                if (State.Order.FollowMode == ERegimentFollowMode::LeaveInfantry)
                    return LOCTEXT("BerserkerLeaveInfantryHelp", "Отделиться от полка и продолжить самостоятельно.");
            }
            if (IsOfficerOrderEnabled(Field, Order))
            {
                return Order == ERegimentPlayerOrder::Attack
                    ? FText::Format(LOCTEXT("FireTargetTabHelp", "{0}\nВ панели Tab клавиша 0 отдаёт приказ «Огонь по цели»."), Help)
                    : Help;
            }
            using O = ERegimentPlayerOrder;
            if (Order == O::GeneralReinforce)
                return RegimentStaffOrders::NoReserveAvailable();
            if (Order == O::NextWallPost)
                return LOCTEXT("NoWallPostInRange", "В радиусе сигнала нет другого поста.");
            if (Order == O::ReinforceWall)
                return LOCTEXT("NoWallReinforcement", "Нужны свободные места на стене и совместимые бойцы во дворе.");
            if (Order == O::AscendFortress || Order == O::DescendFortress ||
                Order == O::ClaimSiegeLadder || Order == O::RaiseSiegeLadder ||
                Order == O::ClaimSiegeRam || Order == O::StrikeSiegeGate)
                return Help;
            if (State.CommandTier == 3)
                return LOCTEXT("NoArmyRecipient", "Нет доступной группы");
            return !State.SignalWarning.IsEmpty() ? State.SignalWarning :
                LOCTEXT("OrderNoCommandableRegiment", "Выберите доступный полк.");
        })
        [
            SNew(SButton)
            .ButtonStyle(&ControlStyle())
            .IsFocusable(false)
            .ButtonColorAndOpacity_Lambda([Field, Order, bPrimary]() -> FSlateColor
            {
                const auto& State = OfficerState(Field);
                const bool bActiveFollow = (Order == ERegimentPlayerOrder::Follow &&
                    (State.Order.FollowMode == ERegimentFollowMode::OfficerInFront ||
                     State.Order.FollowMode == ERegimentFollowMode::LeaveInfantry)) ||
                    (Order == ERegimentPlayerOrder::FollowRearRank &&
                    State.Order.FollowMode == ERegimentFollowMode::OfficerAtRear);
                const bool bActiveRank = IsRegimentRankOrder(Order) && State.Order.RankOrder == Order;
                const bool bActiveFireMode = (Order == ERegimentPlayerOrder::FireAtWill ||
                    Order == ERegimentPlayerOrder::ConserveFire || Order == ERegimentPlayerOrder::CeaseFire) &&
                    State.FireMode == Order;
                const bool bActiveBatteryMode = Order == (State.bBatteryLimbered
                    ? ERegimentPlayerOrder::LimberBattery : ERegimentPlayerOrder::DeployBattery);
                const bool bActiveFlightMode = State.bFlightCapable && Order == State.FlightOrder;
                return bPrimary || bActiveFollow || bActiveRank || bActiveFireMode || bActiveBatteryMode || bActiveFlightMode ||
                    (RegimentSpecialFormationBit(Order) & State.ActiveSpecialFormation)
                    ? SelectedTint : ControlTint;
            })
            .HAlign(HAlign_Fill)
            .ContentPadding(FMargin(9, 4))
            .VAlign(VAlign_Center)
            .IsEnabled_Lambda([Field, Order] { return IsOfficerOrderEnabled(Field, Order); })
            .OnClicked_Lambda([Field, Order]
            {
                if (auto* Battle = Field.Get())
                    Battle->IssueOfficerOrder(Order);
                return FReply::Handled();
            })
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, Key.IsEmpty() ? 0.f : 7.f, 0)
                [
                    SNew(SBorder)
                    .BorderImage(&KeyBackground)
                    .Visibility_Lambda([Shortcut] { return Shortcut().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
                    .HAlign(HAlign_Center)
                    .Padding(FMargin(5, 2))
                    [
                        SNew(STextBlock)
                        .Text_Lambda(Shortcut)
                        .ColorAndOpacity(Brass)
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                    ]
                ]
                + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                [
                    SNew(STextBlock)
                    .Text_Lambda([Field, Order, Label]
                    {
                        const auto& State = OfficerState(Field);
                        if (Order == ERegimentPlayerOrder::Follow)
                        {
                            if (State.Order.FollowMode == ERegimentFollowMode::JoinInfantry)
                                return LOCTEXT("BerserkerJoinInfantryButton", "Присоединиться к пехоте");
                            if (State.Order.FollowMode == ERegimentFollowMode::LeaveInfantry)
                                return LOCTEXT("BerserkerLeaveInfantryButton", "Отделиться от полка");
                        }
                        if ((Order == ERegimentPlayerOrder::Follow && State.Order.FollowMode == ERegimentFollowMode::OfficerInFront) ||
                            (Order == ERegimentPlayerOrder::FollowRearRank && State.Order.FollowMode == ERegimentFollowMode::OfficerAtRear))
                            return LOCTEXT("StopFollowing", "Остановить следование");
                        return Order == ERegimentPlayerOrder::Pace ? FText::Format(LOCTEXT("MarchPace", "Темп · {0}"), State.Pace) : Label;
                    })
                    .ColorAndOpacity(Ink)
                    .Font(FCoreStyle::GetDefaultFontStyle(bPrimary ? "Bold" : "Regular", 14))
                    .AutoWrapText(true)
                ]
            ]
        ];
}

const FButtonStyle& OfficerControlStyle()
{
    static const FButtonStyle Style = FButtonStyle(ControlStyle())
        .SetNormal(FSlateRoundedBoxBrush(ControlTint, 4.f))
        .SetHovered(FSlateRoundedBoxBrush(FLinearColor(FColor::FromHex(TEXT("4B6273"))), 4.f))
        .SetPressed(FSlateRoundedBoxBrush(FLinearColor(FColor::FromHex(TEXT("263944"))), 4.f));
    return Style;
}

class SRegimentPersonalKeySelector final : public SInputKeySelector
{
public:
    FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
    {
        if (!GetIsSelectingKey() && Event.GetEffectingButton() == EKeys::RightMouseButton)
            return FReply::Handled();
        return SInputKeySelector::OnMouseButtonDown(Geometry, Event);
    }
};

TSharedRef<SWidget> MakeOfficerControlMenu(TWeakObjectPtr<ARegimentBattleField> Field)
{
    using Action = ERegimentOfficerInputAction;
    auto Notice = MakeShared<FText>();
    auto Rows = SNew(SVerticalBox);
    for (int32 Index = 0; Index < FRegimentOfficerSettings::ActionCount; ++Index)
    {
        const auto Item = Action(Index);
        Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 3)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
            [
                SNew(STextBlock)
                .Text(FRegimentOfficerSettings::ActionLabel(Item))
                .ColorAndOpacity(Ink)
            ]
            + SHorizontalBox::Slot().AutoWidth()
            [
                SNew(SBox).WidthOverride(135.f)
                [
                    SNew(SRegimentPersonalKeySelector)
                    .ButtonStyle(&OfficerControlStyle())
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))
                    .Margin(FMargin(6, 4))
                    .AllowModifierKeys(false)
                    .KeySelectionText(LOCTEXT("PressPersonalKey", "Нажмите клавишу"))
                    .SelectedKey_Lambda([Item] { return FInputChord(RegimentOfficerSettings().Key(Item)); })
                    .OnKeySelected_Lambda([Item, Notice](const FInputChord& Chord)
                    {
                        if (RegimentOfficerSettings().Bind(Item, Chord.Key))
                        {
                            *Notice = FText::GetEmpty();
                            SaveRegimentOfficerSettings();
                        }
                        else
                            *Notice = LOCTEXT("OccupiedPersonalKey", "Эта клавиша занята. Выберите другую.");
                    })
                ]
            ]
        ];
    }

    return SNew(SBorder)
        .BorderImage(&Panel)
        .Padding(15.f)
        [
            SNew(SBox).WidthOverride(330.f).MaxDesiredHeight(505.f)
            [
                SNew(SScrollBox)
                + SScrollBox::Slot().Padding(0, 0, 0, 10)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f)
                    [
                        SNew(STextBlock)
                        .Text(LOCTEXT("OfficerControlsTitle", "Клавиши офицера"))
                        .ColorAndOpacity(Ink)
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 17))
                    ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(SButton)
                        .ButtonStyle(&OfficerControlStyle())
                        .Text(LOCTEXT("ResetPersonalControls", "Сбросить"))
                        .OnClicked_Lambda([Notice, Field]
                        {
                            auto& Settings = RegimentOfficerSettings();
                            const bool bManualPower = Settings.ManualPowerRing();
                            const bool bDeathApproach = Settings.DeathRingApproach();
                            Settings = FRegimentOfficerSettings{};
                            Settings.SetMagicCircleAutomation(bManualPower, bDeathApproach);
                            if (auto* Battle = Field.Get())
                                Battle->SetStationaryThreatFacing(true);
                            else
                                SaveRegimentOfficerSettings();
                            *Notice = FText::GetEmpty();
                            return FReply::Handled();
                        })
                    ]
                ]
                + SScrollBox::Slot()[Rows]
                + SScrollBox::Slot().Padding(0, 8, 0, 0)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f)
                    [
                        SNew(STextBlock)
                        .Text(LOCTEXT("OfficerMouseSensitivity", "Чувствительность мыши"))
                        .ColorAndOpacity(Ink)
                    ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(STextBlock)
                        .MinDesiredWidth(46.0f)
                        .ColorAndOpacity(Brass)
                        .Text_Lambda([] { return FText::AsPercent(RegimentOfficerSettings().Mouse()); })
                    ]
                ]
                + SScrollBox::Slot().Padding(0, 5, 0, 0)
                [
                    SNew(SSlider)
                    .MinValue(FRegimentOfficerSettings::MinMouse)
                    .MaxValue(FRegimentOfficerSettings::MaxMouse)
                    .StepSize(.05f)
                    .Value_Lambda([] { return RegimentOfficerSettings().Mouse(); })
                    .OnValueChanged_Lambda([](float Value) { RegimentOfficerSettings().SetMouse(Value); })
                    .OnMouseCaptureEnd_Static(&SaveRegimentOfficerSettings)
                    .OnControllerCaptureEnd_Static(&SaveRegimentOfficerSettings)
                ]
                + SScrollBox::Slot().Padding(0, 7, 0, 0)
                [
                    SNew(STextBlock)
                    .Text_Lambda([Notice] { return *Notice; })
                    .Visibility_Lambda([Notice] { return Notice->IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
                    .ColorAndOpacity(Brass)
                    .AutoWrapText(true)
                ]
            ]
        ];
}

TSharedRef<SWidget> MakeOfficerCommandGroup(FText Heading, const TSharedRef<SVerticalBox>& Buttons)
{
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 5)
        [
            SNew(STextBlock)
            .Text(Heading)
            .ColorAndOpacity(Brass)
            .Font(RegimentOfficerDisplay::Heading(18))
        ]
        + SVerticalBox::Slot().AutoHeight()
        [
            Buttons
        ];
}

FText OfficerDeliveryPhase(const FRegimentOrderPresentation& Order)
{
    switch (Order.Delivery)
    {
        case ERegimentOrderDelivery::Paused: return LOCTEXT("OrderPaused", "Ждёт продолжения боя");
        case ERegimentOrderDelivery::Queued: return LOCTEXT("OrderQueued", "В очереди");
        case ERegimentOrderDelivery::InTransit: return Order.bCourier ? LOCTEXT("CourierInTransit", "Адъютант в пути")
            : LOCTEXT("OrderInTransit", "Передаётся полку");
        case ERegimentOrderDelivery::AwaitingCourier: return LOCTEXT("CourierAwaiting", "Ждёт свободного адъютанта");
        case ERegimentOrderDelivery::Delivered: return LOCTEXT("CourierDelivered", "Доставлен командиру группы");
        case ERegimentOrderDelivery::Executing: return LOCTEXT("OrderExecuting", "Выполняется");
        case ERegimentOrderDelivery::Complete: return LOCTEXT("OrderComplete", "Выполнен");
        case ERegimentOrderDelivery::Blocked: return LOCTEXT("OrderBlocked", "Временно приостановлен");
        case ERegimentOrderDelivery::Unapplied: return Order.bCourier ? LOCTEXT("CourierUnapplied", "Не доставлен")
            : LOCTEXT("OrderUnapplied", "Исполнение не подтверждено");
        default: return FText::GetEmpty();
    }
}

FText OfficerDeliveryText(TWeakObjectPtr<ARegimentBattleField> Field)
{
    const auto& State = OfficerState(Field);
    const auto& Order = State.Order;
    if (Order.Delivery == ERegimentOrderDelivery::None)
        return Order.Follow == ERegimentFollowStatus::Off ? FText::GetEmpty()
            : FText::Format(LOCTEXT("FollowSummary", "{0} · {1}"),
                ShortFriendlyRegimentName(Field, State.Regiment), Order.Activity);
    const auto Recipient = Order.bCourier ? Order.Recipient : ShortFriendlyRegimentName(Field, Order.Recipient);
    const auto Phase = OfficerDeliveryPhase(Order);
    return Order.OrderDetail.IsEmpty()
        ? FText::Format(LOCTEXT("OrderSummary", "{0} · {1}\n{2}"), Recipient, Order.Action, Phase)
        : FText::Format(LOCTEXT("OrderSummaryWithDetail", "{0} · {1}\n{2} · {3}"),
            Recipient, Order.Action, Phase, Order.OrderDetail);
}

bool UsesCentralMissionCard(TWeakObjectPtr<ARegimentBattleField> Field)
{
    const auto& State = OfficerState(Field);
    return State.bActive && (State.bMage || State.DragonTorsoLimit ||
        RegimentOfficerDisplay::GetMode(Field.Get()) != RegimentOfficerLayout::Mode::Hidden);
}

TSharedRef<SWidget> MakeIncomingOrder(TWeakObjectPtr<ARegimentBattleField> Field, bool bCentral = false)
{
    return SNew(SBox).MaxDesiredWidth(390.f)
        .Visibility_Lambda([Field, bCentral]
        {
            const auto& State = OfficerState(Field);
            return State.bActive && !State.IncomingOrderAction.IsEmpty() && UsesCentralMissionCard(Field) == bCentral
                ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SBorder).BorderImage(&Panel).Padding(FMargin(14, 9))
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text(LOCTEXT("IncomingOrderTitle", "Получен приказ"))
                    .ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 1, 0, 3)
                [
                    SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).IncomingOrderAction; })
                    .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 19)).AutoWrapText(true)
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).IncomingOrderSender; })
                    .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).AutoWrapText(true)
                ]
            ]
        ];
}

FText CenterOrderMessage(TWeakObjectPtr<ARegimentBattleField> Field)
{
    const auto* Battle = Field.Get();
    const auto& State = OfficerState(Field);
    if (!Battle)
        return FText::GetEmpty();
    if (State.bActive)
    {
        if (State.bPlanning)
        {
            const auto& Preview = State.Notice.IsEmpty() ? State.TargetPreview : State.Notice;
            return Preview.IsEmpty() ? State.TargetInstruction
                : FText::Format(LOCTEXT("TargetPickerMessage", "{0}\n{1}"), State.TargetInstruction, Preview);
        }
        // The dragon panel owns these notices so they do not cover the target or battle alerts.
        if (State.DragonTorsoLimit)
            return FText::GetEmpty();
        if (!State.Notice.IsEmpty())
            return State.Notice;
        if (!State.SignalWarning.IsEmpty() && RegimentOfficerDisplay::GetMode(Battle) == RegimentOfficerLayout::Mode::Hidden)
            return State.SignalWarning;
        if (State.Order.Delivery == ERegimentOrderDelivery::Blocked || State.Order.Delivery == ERegimentOrderDelivery::Unapplied)
            return OfficerDeliveryText(Field);
        return FText::GetEmpty();
    }
    const uint64 Selection = Battle->GetSelectedRegimentCard();
    for (const auto& Card : Battle->GetRegimentCards())
        if (Card.Id == Selection && !Card.OrderWarning.IsEmpty())
            return FText::Format(LOCTEXT("SelectedRegimentOrderWarning", "{0}\n{1}"),
                ShortFriendlyRegimentName(Field, Card.Name), Card.OrderWarning);
    return FText::GetEmpty();
}

TSharedRef<SWidget> MakeCenterOrderMessage(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return SNew(SBox).WidthOverride(420.f)
        .Visibility_Lambda([Field]
        {
            return CenterOrderMessage(Field).IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
        })
        [
            SNew(SBorder).BorderImage(&ActionMessage).Padding(FMargin(16, 10))
            [
                SNew(STextBlock).Text_Lambda([Field] { return CenterOrderMessage(Field); })
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 16)).ColorAndOpacity(Ink)
                .Justification(ETextJustify::Center).AutoWrapText(true)
            ]
        ];
}

TSharedRef<SWidget> MakeOfficerOrderFeedback(TWeakObjectPtr<ARegimentBattleField> Field, bool bInCommandSheet)
{
    const auto ReadFeedback = [Field, bInCommandSheet]
    {
        const auto& State = OfficerState(Field);
        if (!Field.IsValid() || Field->OfficerCommandsOpen() != bInCommandSheet)
            return FText::GetEmpty();
        TArray<FText> Lines;
        if (State.Order.Delivery != ERegimentOrderDelivery::Blocked &&
            State.Order.Delivery != ERegimentOrderDelivery::Unapplied)
        {
            const auto Order = OfficerDeliveryText(Field);
            if (!Order.IsEmpty())
                Lines.Add(Order);
        }
        if (!State.FireActivity.IsEmpty())
            Lines.Add(State.FireActivity);
        if (!State.BatteryActivity.IsEmpty())
            Lines.Add(State.BatteryActivity);
        if (!bInCommandSheet && !State.StaffOrderStatus.IsEmpty())
            Lines.Add(State.StaffOrderStatus);
        return Lines.IsEmpty() ? FText::GetEmpty() : FText::Join(FText::FromString(TEXT("\n")), Lines);
    };
    return SNew(SBorder)
        .BorderImage(bInCommandSheet ? FCoreStyle::Get().GetBrush("NoBorder") : &Panel)
        .Padding(bInCommandSheet ? FMargin(0) : FMargin(12, 6))
        .Visibility_Lambda([Field, bInCommandSheet]
        {
            if (!Field.IsValid() || Field->OfficerCommandsOpen() != bInCommandSheet)
                return EVisibility::Collapsed;
            const auto& State = OfficerState(Field);
            if (!bInCommandSheet && State.bPlanning)
                return EVisibility::Collapsed;
            const auto Delivery = State.Order.Delivery;
            const bool bOrder = Delivery == ERegimentOrderDelivery::None
                ? State.Order.Follow != ERegimentFollowStatus::Off
                : Delivery != ERegimentOrderDelivery::Blocked && Delivery != ERegimentOrderDelivery::Unapplied;
            return bOrder || !State.FireActivity.IsEmpty() || !State.BatteryActivity.IsEmpty() ||
                (!bInCommandSheet && !State.StaffOrderStatus.IsEmpty())
                ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(STextBlock).Text_Lambda(ReadFeedback)
            .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
            .AutoWrapText(true)
        ];
}

FText TacticalCommandStatus(TWeakObjectPtr<ARegimentBattleField> Field)
{
    using namespace RegimentTacticalPresentation;
    const auto* World = Field.IsValid() ? Field->GetTacticalWorld() : nullptr;
    if (!World || !World->command_state)
        return FText::GetEmpty();
    const auto Scope = ControlledNode(*World);
    const auto& Nodes = World->command_state->hierarchy.nodes;
    const auto Node = std::ranges::find(Nodes, Scope, &battle::command::CommandNode::id);
    if (Node == Nodes.end())
        return FText::GetEmpty();
    if (Node->regiment)
        return Describe(*World, Scope);

    TArray<FText> Lines;
    for (const auto& Child : Nodes)
        if (Child.parent == Scope && Child.team == 0)
        {
            const auto Status = Describe(*World, Child.id);
            if (!Status.IsEmpty())
                Lines.Add(FText::Format(LOCTEXT("TacticalRecipientStatus", "{0} · {1}"),
                    FText::FromString(UTF8_TO_TCHAR(Child.name.c_str())), Status));
        }
    return FText::Join(FText::FromString(TEXT("\n")), Lines);
}

TSharedRef<SWidget> MakeTacticalCommandStatus(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return SNew(STextBlock)
        .Visibility_Lambda([Field] { return TacticalCommandStatus(Field).IsEmpty()
            ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
        .Text_Lambda([Field] { return TacticalCommandStatus(Field); })
        .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
        .AutoWrapText(true);
}

TSharedRef<SWidget> MakeTacticalDraftActions(TWeakObjectPtr<ARegimentBattleField> Field)
{
    using RegimentUiText::ForLanguage;
    const auto Bar = SNew(SHorizontalBox).Visibility_Lambda([Field]
    {
        return Field.IsValid() && Field->HasTacticalDraft()
            ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
    });
    const auto Add = [&](const FText& Label, void (ARegimentBattleField::*Action)(), bool bStaff = false)
    {
        Bar->AddSlot().AutoWidth().Padding(2, 0)
        [
            SNew(SButton).ButtonStyle(&ControlStyle()).IsFocusable(false).ContentPadding(FMargin(8, 4))
            .Visibility_Lambda([Field, bStaff]
            { return !bStaff || OfficerState(Field).CommandTier >= 2 ? EVisibility::Visible : EVisibility::Collapsed; })
            .OnClicked_Lambda([Field, Action]
            {
                if (auto* Battle = Field.Get())
                    (Battle->*Action)();
                return FReply::Handled();
            })
            [SNew(STextBlock).Text(Label).ColorAndOpacity(Ink)]
        ];
    };
    Add(ForLanguage(LOCTEXT("TacticalConfirm", "Enter · Подтвердить"), LOCTEXT("TacticalConfirmEn", "Enter · Confirm")),
        &ARegimentBattleField::ConfirmTacticalDraft);
    Add(ForLanguage(LOCTEXT("TacticalCancel", "Esc · Отмена"), LOCTEXT("TacticalCancelEn", "Esc · Cancel")),
        &ARegimentBattleField::CancelTacticalDraft);
    Add(ForLanguage(LOCTEXT("TacticalFacing", "Развернуть фронт"), LOCTEXT("TacticalFacingEn", "Flip front")),
        &ARegimentBattleField::FlipTacticalFront, true);
    for (const bool bReserve : {false, true})
        Bar->AddSlot().AutoWidth().Padding(2, 0)
        [
            SNew(SButton).ButtonStyle(&ControlStyle()).IsFocusable(false).ContentPadding(FMargin(8, 4))
            .Visibility_Lambda([Field] { return OfficerState(Field).CommandTier >= 2
                ? EVisibility::Visible : EVisibility::Collapsed; })
            .OnClicked_Lambda([Field, bReserve]
            {
                if (auto* Battle = Field.Get())
                    Battle->SetTacticalReserveMode(bReserve);
                return FReply::Handled();
            })
            [
                SNew(STextBlock).ColorAndOpacity(Ink).Text(bReserve
                    ? ForLanguage(LOCTEXT("TacticalReserveMode", "Резерв"), LOCTEXT("TacticalReserveModeEn", "Reserve"))
                    : ForLanguage(LOCTEXT("TacticalLineMode", "Рубеж"), LOCTEXT("TacticalLineModeEn", "Line")))
            ]
        ];
    return Bar;
}

TSharedRef<SWidget> MakeStaffOrderReceipt(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return SNew(STextBlock)
        .Visibility_Lambda([Field]
        {
            return OfficerState(Field).StaffOrderStatus.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
        })
        .Text_Lambda([Field] { return OfficerState(Field).StaffOrderStatus; })
        .ToolTipText_Lambda([Field] { return OfficerState(Field).StaffOrderStatus; })
        .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
        .AutoWrapText(true);
}

bool IsArmyOfficer(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return OfficerState(Field).CommandTier == 3;
}

TSharedRef<SWidget> MakeVoiceOrderCue(TWeakObjectPtr<ARegimentBattleField> Field, bool bInSheet)
{
    return SNew(SBorder).BorderImage(bInSheet ? &OfficerSection : &Panel).Padding(FMargin(7, 4))
        .Visibility_Lambda([Field, bInSheet]
        {
            const auto* Battle = Field.Get();
            return Battle && Battle->OfficerCommandsOpen() == bInSheet && !Battle->GetVoiceOrderCue().IsEmpty()
                ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(STextBlock)
            .Text_Lambda([Field] { return Field.IsValid() ? Field->GetVoiceOrderCue() : FText::GetEmpty(); })
            .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
            .AutoWrapText(true)
        ];
}

TSharedRef<SWidget> MakeVoiceOrderPanel(TWeakObjectPtr<ARegimentBattleField> Field)
{
    auto Rows = SNew(SVerticalBox);
    Rows->AddSlot().AutoHeight().Padding(2, 0, 2, 3)
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1.f)
        [
            SNew(STextBlock).Text(LOCTEXT("VoiceOrderHeading", "Голосовые приказы"))
            .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
        ]
        + SHorizontalBox::Slot().AutoWidth()
        [
            SNew(STextBlock)
            .Text_Lambda([Field] { return Field.IsValid() ? Field->GetVoiceOrderRange() : FText::GetEmpty(); })
            .ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
        ]
    ];
    Rows->AddSlot().AutoHeight().Padding(2, 0, 2, 3)
    [
        SNew(STextBlock).Text(LOCTEXT("VoiceOrderAltBinding", "Левый Alt занят. Выберите приказ кнопкой."))
        .Visibility_Lambda([]
        {
            return RegimentOfficerSettings().HasBinding(EKeys::LeftAlt) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
        })
        .ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
        .AutoWrapText(true)
    ];
    for (int32 Digit = 1; Digit <= int32(battle::OfficerOrderCount); ++Digit)
    {
        const auto Action = battle::OfficerOrderAction(Digit);
        const auto Read = [Field, Action] { return Field.IsValid() ? Field->GetVoiceOrderRow(Action) : FRegimentVoiceOrderRow{}; };
        Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 2)
        [
            SNew(SButton).ButtonStyle(&ControlStyle()).IsFocusable(false)
            .ContentPadding(FMargin(6, 5))
            .ButtonColorAndOpacity_Lambda([Read] { return FSlateColor(Read().bActive ? SelectedTint : ControlTint); })
            .ToolTipText_Lambda([Read, Action]
            {
                return FText::Format(LOCTEXT("VoiceOrderTooltip", "{0}\n{1}"), RegimentVoiceOrders::Effect(Action), Read().Status);
            })
            .OnClicked_Lambda([Field, Action]
            {
                if (auto* Battle = Field.Get())
                    Battle->IssueVoiceOrder(Action);
                return FReply::Handled();
            })
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0)
                [
                    SNew(STextBlock).Text(FText::Format(LOCTEXT("VoiceOrderKey", "Alt+{0}"), FText::AsNumber(Digit)))
                    .Visibility_Lambda([]
                    {
                        return RegimentOfficerSettings().HasBinding(EKeys::LeftAlt) ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
                    })
                    .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                ]
                + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0, 0, 4, 0)
                [
                    SNew(STextBlock).Text(RegimentVoiceOrders::Phrase(Action))
                    .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                    .AutoWrapText(true)
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    SNew(SBox).MaxDesiredWidth(112.f)
                    [
                        SNew(STextBlock).Text_Lambda([Read] { return Read().Status; })
                        .ColorAndOpacity_Lambda([Read]() -> FSlateColor
                        {
                            const auto Row = Read();
                            return Row.bActive ? Brass : Row.bReady ? Blue : Muted;
                        })
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                        .AutoWrapText(true)
                    ]
                ]
            ]
        ];
    }
    return SNew(SBorder).BorderImage(&OfficerSection).Padding(FMargin(5, 4))[Rows];
}

class SArmyGroupRoster final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SArmyGroupRoster) {}
        SLATE_ARGUMENT(TWeakObjectPtr<ARegimentBattleField>, Field)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Field = Args._Field;
        ChildSlot[SAssignNew(Rows, SVerticalBox)];
        Refresh();
    }

    void Tick(const FGeometry& Geometry, double Time, float Delta) override
    {
        SCompoundWidget::Tick(Geometry, Time, Delta);
        Refresh();
    }

private:
    void Refresh()
    {
        const auto& Groups = OfficerState(Field).ArmyGroups;
        if (Nodes.Num() == Groups.Num())
        {
            int32 Index = 0;
            while (Index < Nodes.Num() && Nodes[Index] == Groups[Index].Node)
                ++Index;
            if (Index == Groups.Num())
                return;
        }
        Nodes.Reset();
        Rows->ClearChildren();
        for (const auto& Group : Groups)
        {
            const uint64 Node = Group.Node;
            Nodes.Add(Node);
            const auto Read = [this, Node] { return OfficerState(Field).FindArmyGroup(Node); };
            const auto Selected = [this, Node] { return OfficerState(Field).SelectedArmyGroup == Node; };
            Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 5)
            [
                SNew(SButton).ButtonStyle(&ControlStyle()).IsFocusable(false)
                .Tag(FName(*FString::Printf(TEXT("ArmyGroup_%llu"), Node)))
                .ClickMethod(EButtonClickMethod::PreciseClick)
                .ContentPadding(FMargin(7, 4))
                .ToolTipText_Lambda([Read] { return Read() ? Read()->Sector : FText::GetEmpty(); })
                .IsEnabled_Lambda([Read] { return Read() && Read()->bAvailable; })
                .ButtonColorAndOpacity_Lambda([Selected]() -> FSlateColor { return Selected() ? SelectedTint : ControlTint; })
                .OnClicked_Lambda([this, Node]
                {
                    if (auto* Battle = Field.Get())
                        Battle->SelectArmyGroup(Node);
                    return FReply::Handled();
                })
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).ColorAndOpacity(Brass)
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 11)).AutoWrapText(true)
                        .Text_Lambda([Read] { return Read() ? Read()->Sector : FText::GetEmpty(); })
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Font(RegimentOfficerDisplay::Heading(16)).ColorAndOpacity(Ink)
                        .AutoWrapText(true)
                        .Text_Lambda([Read, Selected]
                        {
                            const auto* Row = Read();
                            return !Row ? FText::GetEmpty() : Selected()
                                ? FText::Format(LOCTEXT("ArmySelected", "«{0}»"), Row->Name) : Row->Name;
                        })
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
                        .ColorAndOpacity(Ink).AutoWrapText(true)
                        .Text_Lambda([Read] { return Read() ? Read()->Strength : FText::GetEmpty(); })
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
                        .ColorAndOpacity_Lambda([Read]() -> FSlateColor
                        {
                            const auto* Row = Read();
                            return Row && Row->bAvailable && Row->Morale >= 40 ? Brass : Orange;
                        })
                        .AutoWrapText(true)
                        .Text_Lambda([Read]
                        {
                            const auto* Row = Read();
                            return Row ? FText::Format(LOCTEXT("ArmyGroupStatus", "Дух {0}% · {1}"),
                                Row->Morale, Row->Status) : FText::GetEmpty();
                        })
                    ]
                ]
            ];
        }
    }

    TWeakObjectPtr<ARegimentBattleField> Field;
    TSharedPtr<SVerticalBox> Rows;
    TArray<uint64> Nodes;
};

// A page owns its scroll offset. Opening voice orders never moves the combat buttons.
TSharedRef<SWidget> MakeOfficerPages(TWeakObjectPtr<ARegimentBattleField> Field, const TSharedRef<SScrollBox>& Orders,
    const TSharedRef<SScrollBox>& Tactics, const TSharedRef<SScrollBox>& Profile)
{
    auto Tabs = SNew(SHorizontalBox);
    auto Pages = SNew(SWidgetSwitcher);
    const auto AddPage = [Tabs, Pages](FName Tag, FText Title, FText Hint, const TSharedRef<SWidget>& Body)
    {
        const int32 Index = Pages->GetNumWidgets();
        Pages->AddSlot()[Body];
        Tabs->AddSlot().FillWidth(1.f).Padding(1, 0)
        [
            SNew(SButton).Tag(Tag).IsFocusable(false).ButtonStyle(&ControlStyle())
            .ClickMethod(EButtonClickMethod::PreciseClick)
            .HAlign(HAlign_Center).ContentPadding(FMargin(2, 6)).ToolTipText(Hint)
            .ButtonColorAndOpacity_Lambda([Pages, Index]() -> FSlateColor
            {
                return Pages->GetActiveWidgetIndex() == Index ? SelectedTint : ControlTint;
            })
            .OnClicked_Lambda([Pages, Index]
            {
                Pages->SetActiveWidgetIndex(Index);
                return FReply::Handled();
            })
            [
                SNew(STextBlock).Text(Title).ColorAndOpacity(Ink)
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
            ]
        ];
    };
    AddPage(TEXT("RegimentOrdersPage"), LOCTEXT("RegimentPage", "Полк"),
        LOCTEXT("RegimentPageHelp", "Движение, атака и удержание выбранного полка."), Orders);
    AddPage(TEXT("RegimentTacticsPage"), LOCTEXT("TacticsPage", "Тактика"),
        LOCTEXT("TacticsPageHelp", "Строй, шеренги, огонь, укрытия и крепость."), Tactics);
    AddPage(TEXT("RegimentVoicePage"), LOCTEXT("VoicePage", "Голос"),
        LOCTEXT("VoicePageHelp", "Короткие команды выбранному полку. Наведите на приказ, чтобы узнать его действие."),
        SNew(SScrollBox).AllowOverscroll(EAllowOverscroll::No).ConsumeMouseWheel(EConsumeMouseWheel::Always)
        + SScrollBox::Slot()[MakeVoiceOrderPanel(Field)]);
    AddPage(TEXT("RegimentOfficerPage"), LOCTEXT("OfficerPage", "Офицер"),
        LOCTEXT("OfficerPageHelp", "Сменить офицера, вернуться к обзору, изменить клавиши и посмотреть навыки."), Profile);
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[Tabs]
        + SVerticalBox::Slot().FillHeight(1.f)[Pages];
}

TSharedRef<SWidget> MakeOfficerCommandSheet(TWeakObjectPtr<ARegimentBattleField> Field, bool bArmy)
{
    using O = ERegimentPlayerOrder;
    using RegimentUiText::ForLanguage;
    const auto MakeTacticalOrders = [Field, bArmy](int32 Tier)
    {
        auto Tactical = SNew(SVerticalBox).Visibility_Lambda([Field, bArmy, Tier]
        {
            return Field.IsValid() && (bArmy ? OfficerState(Field).CommandTier == 3 : OfficerState(Field).CommandTier == Tier) &&
                Field->IsOfficerOrderVisible(O::TacticalPlan)
                ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        });
        const auto Add = [Field, Tactical](O Order, const FText& Key, const FText& Label, const FText& Help)
        {
            Tactical->AddSlot().AutoHeight().Padding(0, 0, 0, 3)[MakeOfficerOrder(Field, Order, Key, Label, Help)];
        };
        const auto TacticalPlanLabel = bArmy
            ? ForLanguage(LOCTEXT("TacticalArmyPlan", "Начертить фронт армии"), LOCTEXT("TacticalArmyPlanEn", "Draw an army front"))
            : Tier == 2 ? ForLanguage(LOCTEXT("TacticalGroupPlan", "Расставить полки"), LOCTEXT("TacticalGroupPlanEn", "Place regiments"))
            : ForLanguage(LOCTEXT("TacticalLocalPlan", "Проложить путь и развернуться"), LOCTEXT("TacticalLocalPlanEn", "Plot route and deploy"));
        Add(O::TacticalPlan, FText::FromString(TEXT("M")), TacticalPlanLabel,
            ForLanguage(LOCTEXT("TacticalPlanHelp", "Выберите рубеж и подтвердите приказ."),
                LOCTEXT("TacticalPlanHelpEn", "Choose a line on the map and confirm the order.")));
        Add(O::TacticalHold, FText::FromString(TEXT("3")),
            ForLanguage(LOCTEXT("TacticalHold", "Удерживать"), LOCTEXT("TacticalHoldEn", "Hold")),
            ForLanguage(LOCTEXT("TacticalHoldHelp", "Занять и удерживать рубеж."),
                LOCTEXT("TacticalHoldHelpEn", "Take and hold the line.")));
        const auto TacticalAttackLabel = bArmy
            ? ForLanguage(LOCTEXT("TacticalArmyAttack", "Нанести главный удар"), LOCTEXT("TacticalArmyAttackEn", "Plan the main attack"))
            : Tier == 2 ? ForLanguage(LOCTEXT("TacticalGroupAttack", "Назначить удар и поддержку"), LOCTEXT("TacticalGroupAttackEn", "Assign attack and support"))
            : ForLanguage(LOCTEXT("TacticalAttack", "Атаковать"), LOCTEXT("TacticalAttackEn", "Attack"));
        Add(O::TacticalAttack, FText::FromString(TEXT("4")), TacticalAttackLabel,
            ForLanguage(LOCTEXT("TacticalAttackHelp", "Задайте направление или цель атаки."),
                LOCTEXT("TacticalAttackHelpEn", "Set an attack direction or choose a target.")));
        Add(O::TacticalWithdraw, FText::FromString(TEXT("5")),
            ForLanguage(LOCTEXT("TacticalWithdraw", "Отойти"), LOCTEXT("TacticalWithdrawEn", "Withdraw")),
            ForLanguage(LOCTEXT("TacticalWithdrawHelp", "Выберите рубеж отхода."),
                LOCTEXT("TacticalWithdrawHelpEn", "Choose a line to fall back to.")));
        Add(O::TacticalLeadFront, FText::FromString(TEXT("F")),
            ForLanguage(LOCTEXT("TacticalLeadFront", "Вести из первой шеренги"), LOCTEXT("TacticalLeadFrontEn", "Lead from the front")),
            ForLanguage(LOCTEXT("TacticalLeadFrontHelp", "Возглавьте первую шеренгу."),
                LOCTEXT("TacticalLeadFrontHelpEn", "Take command at the front rank.")));
        Add(O::TacticalLeadRear, FText::FromString(TEXT("Shift+F")),
            ForLanguage(LOCTEXT("TacticalLeadRear", "Вести из задней шеренги"), LOCTEXT("TacticalLeadRearEn", "Lead from the rear")),
            ForLanguage(LOCTEXT("TacticalLeadRearHelp", "Управляйте строем с задней шеренги."),
                LOCTEXT("TacticalLeadRearHelpEn", "Lead the regiment from its rear rank.")));
        return Tactical;
    };
    const auto Tactical = MakeTacticalOrders(2);
    auto Regiment = SNew(SVerticalBox);
    auto Fortress = SNew(SVerticalBox);
    auto Higher = SNew(SVerticalBox);
    auto Assault = SNew(SVerticalBox);
    auto Reserve = SNew(SVerticalBox);
    auto MainAttack = SNew(SVerticalBox);
    auto Army = SNew(SVerticalBox);
    auto GeneralGroups = SNew(SVerticalBox);
    auto QuickGroup = SNew(SVerticalBox);
    auto ArmyManoeuvres = SNew(SVerticalBox);
    auto StaffShortcuts = SNew(SVerticalBox);
    auto Support = SNew(SVerticalBox);
    auto Formation = SNew(SVerticalBox);
    auto Engagement = SNew(SVerticalBox);
    auto Fire = SNew(SVerticalBox);
    auto Battery = SNew(SVerticalBox);
    auto Advanced = SNew(SVerticalBox);
    auto Navigation = SNew(SVerticalBox);
    auto Selection = SNew(SVerticalBox);
    const auto AddOrder = [Field](const TSharedRef<SVerticalBox>& Group, ERegimentPlayerOrder Order,
        const FText& Key, const FText& Label, const FText& Help)
    {
        Group->AddSlot().AutoHeight().Padding(0, 0, 0, 3)
        [
            MakeOfficerOrder(Field, Order, Key, Label, Help)
        ];
    };

    AddOrder(Fortress, O::AscendFortress, FText::FromString(TEXT("L")),
        LOCTEXT("AscendFortressLabel", "Подняться выше"),
        LOCTEXT("AscendFortressHelp", "Пеший офицер поднимается по ближайшей лестнице за 2 секунды боя."));
    AddOrder(Fortress, O::DescendFortress, FText::FromString(TEXT("Shift+L")),
        LOCTEXT("DescendFortressLabel", "Спуститься ниже"),
        LOCTEXT("DescendFortressHelp", "Подойдите к верхней площадке лестницы."));
    AddOrder(Fortress, O::NextWallPost, FText::GetEmpty(),
        LOCTEXT("FortressNextPostLabel", "Выбрать пост на стене"),
        LOCTEXT("FortressNextPostHelp", "Переключает между постами в радиусе сигнала. Знаменосец и музыкант увеличивают радиус."));
    AddOrder(Fortress, O::ReinforceWall, FText::GetEmpty(),
        LOCTEXT("ReinforceWallLabel", "Пополнить гарнизон"),
        LOCTEXT("ReinforceWallHelp", "Совместимые бойцы выбранного пехотного полка во дворе займут свободные места на ближайших стенах."));
    AddOrder(Fortress, O::ClaimSiegeLadder, FText::GetEmpty(),
        LOCTEXT("SiegeClaimLadder", "Взять лестницу"),
        LOCTEXT("SiegeClaimLadderHelp", "Прикажите выбранному пехотному полку забрать лестницу. Полк подойдёт к ней, и два бойца понесут её вместе с полком."));
    AddOrder(Fortress, O::RaiseSiegeLadder, FText::GetEmpty(),
        LOCTEXT("SiegeRaiseLadder", "Приставить лестницу"),
        LOCTEXT("SiegeRaiseLadderHelp", "Подведите полк с лестницей к целому участку крепостной стены."));
    AddOrder(Fortress, O::ClaimSiegeRam, FText::GetEmpty(),
        LOCTEXT("SiegeClaimRam", "Взять таран"),
        LOCTEXT("SiegeClaimRamHelp", "Прикажите выбранному пехотному полку забрать таран. Полк подойдёт к нему, и четыре бойца поведут таран вместе с полком."));
    AddOrder(Fortress, O::StrikeSiegeGate, FText::GetEmpty(),
        LOCTEXT("SiegeStrikeGate", "Бить ворота тараном"),
        LOCTEXT("SiegeStrikeGateHelp", "Подведите таран к воротам. Расчёт будет бить, пока держатся ворота."));
    AddOrder(Fortress, O::AttackSiegeSegment, FText::GetEmpty(),
        LOCTEXT("SiegeBombard", "Обстрелять стену или ворота"),
        LOCTEXT("SiegeBombardHelp", "Укажите ворота или участок стены. Наведите указатель, чтобы проверить дальность. "
            "Клавиша M перемещает батарею, 0 назначает вражеский полк новой целью."));
    Fortress->AddSlot().AutoHeight().Padding(0, 3, 0, 0)
    [
        SNew(STextBlock)
        .Text_Lambda([Field] { return OfficerState(Field).FortressStatus; })
        .AutoWrapText(true)
        .ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
        .Visibility_Lambda([Field]
        {
            return OfficerState(Field).FortressStatus.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
        })
    ];

    AddOrder(Regiment, O::Maneuver, LOCTEXT("ManeuverKey", "M"),
        LOCTEXT("MoveButton", "Переместить полк · ЛКМ"), LOCTEXT("MoveHelp", "Щёлкните по местности. Перетаскивание задаёт ширину и направление фронта."));
    AddOrder(Regiment, O::Hold, LOCTEXT("HoldKey", "3"),
        LOCTEXT("HoldOrder", "Удерживать позицию"), LOCTEXT("HoldHelp", "Остановить перемещение на текущей позиции."));
    AddOrder(Engagement, O::Attack, LOCTEXT("FireTargetKey", "0"),
        LOCTEXT("TacticalAttackOrder", "Огонь по цели · ЛКМ по врагу"), LOCTEXT("TacticalAttackHelp", "Выберите вражеский полк. Подразделение остановится и будет стрелять с места, когда откроется линия огня."));
    AddOrder(Engagement, O::MeleeAssault, LOCTEXT("MeleeAssaultKey", "4"),
        LOCTEXT("MeleeAssaultOrder", "Рукопашная · ЛКМ по врагу"), LOCTEXT("MeleeAssaultHelp", "Выберите вражеский полк для сближения и рукопашной."));
    auto Following = SNew(SVerticalBox);
    AddOrder(Following, O::Follow, LOCTEXT("FollowKey", "F"),
        LOCTEXT("FollowOrder", "Следовать за офицером"), LOCTEXT("FollowHelp", "У переднего ряда офицер и свита встают в первую шеренгу. Ведите полк клавишей движения вперёд. Издали полк следует за офицером. Повторный приказ останавливает следование."));
    AddOrder(Following, O::FollowRearRank, LOCTEXT("FollowRearKey", "Shift+F"),
        LOCTEXT("FollowRearOrder", "Вести из задней шеренги"),
        LOCTEXT("FollowRearHelp", "Офицер и свита занимают середину задней шеренги. Клавиша движения вперёд ведёт полк. Повторный приказ прекращает следование."));
    AddOrder(Engagement, O::Withdraw, LOCTEXT("WithdrawKey", "5"),
        LOCTEXT("WithdrawOrder", "Отвести полк"), LOCTEXT("WithdrawHelp", "Выйти из боя и восстановить силы. Вне контакта можно задать точку отхода."));

    AddOrder(Fire, O::MoveToFirePosition, FText::GetEmpty(),
        LOCTEXT("MoveToFiringPosition", "Занять огневую позицию"), LOCTEXT("MoveToFiringPositionHelp", "Задайте место и направление фронта. После подхода полк остановится на указанной позиции."));
    AddOrder(Fire, O::FireScreen, FText::GetEmpty(),
        LOCTEXT("FireScreenLabel", "Огонь по застрельщикам"), LOCTEXT("FireScreenHelp", "Укажите отряд, отделившийся от видимого вражеского полка."));
    AddOrder(Fire, O::FireAtWill, FText::GetEmpty(),
        LOCTEXT("FireAtWillLabel", "Огонь по готовности"), LOCTEXT("FireAtWillHelp", "Разрешить стрельбу при открытой линии огня."));
    AddOrder(Fire, O::ConserveFire, FText::GetEmpty(),
        LOCTEXT("ConserveFireLabel", "Беречь боеприпасы"), LOCTEXT("ConserveFireHelp", "Стрелять по близким целям с чистой линией огня."));
    AddOrder(Fire, O::CeaseFire, FText::GetEmpty(),
        LOCTEXT("CeaseFireLabel", "Прекратить огонь"), LOCTEXT("CeaseFireHelp", "Удерживать огонь до нового приказа."));
    AddOrder(Fire, O::ClearFireTarget, FText::GetEmpty(),
        LOCTEXT("ClearFireTargetLabel", "Снять назначение цели"), LOCTEXT("ClearFireTargetHelp", "Убрать выбранную цель, сохранив режим огня."));
    AddOrder(Fire, O::FireSector, LOCTEXT("FireSectorKey", "Y"),
        LOCTEXT("FireSectorButton", "Показать сектор огня"),
        LOCTEXT("FireSectorHelp", "Показать, где стрелкам мешают свои войска, рельеф и рукопашная."));
    AddOrder(Battery, O::FireArea, FText::GetEmpty(),
        LOCTEXT("FireAreaLabel", "Обстрелять точку"), LOCTEXT("FireAreaHelp", "Выберите точку местности для батарейного огня."));
    AddOrder(Battery, O::DeployBattery, FText::GetEmpty(),
        LOCTEXT("DeployBatteryLabel", "Развернуть батарею"), LOCTEXT("DeployBatteryHelp", "Остановить батарею и подготовить орудия к стрельбе."));
    AddOrder(Battery, O::LimberBattery, FText::GetEmpty(),
        LOCTEXT("LimberBatteryLabel", "Свернуть батарею"), LOCTEXT("LimberBatteryHelp", "Перевести орудия в походное положение."));

    AddOrder(StaffShortcuts, O::GroupManeuver, LOCTEXT("GroupManeuverKey", "H"),
        LOCTEXT("GroupMoveButton", "Переместить группу строем"), LOCTEXT("GroupMoveHelp", "Все полки должны быть в радиусе сигнала. ЛКМ задаёт точку, перетаскивание — направление фронта."));
    AddOrder(Higher, O::GroupLine, FText::GetEmpty(),
        LOCTEXT("GroupLineLabel", "Развернуть рубеж группы"), LOCTEXT("GroupLineHelp", "Укажите центр рубежа. Полки займут отдельные участки."));
    AddOrder(Higher, O::GroupFocusFire, FText::GetEmpty(),
        LOCTEXT("GroupFocusFireLabel", "Сосредоточить огонь"), LOCTEXT("GroupFocusFireHelp", "Укажите вражеский полк. Стрелковые полки сосредоточат на нём огонь."));
    AddOrder(Assault, O::GroupAssault, FText::GetEmpty(),
        LOCTEXT("GroupAssaultLabel", "Атака · огневая поддержка"), LOCTEXT("GroupAssaultHelp", "Выбранный полк ведёт атаку, соседний прикрывает его, остальные остаются в резерве."));
    AddOrder(Assault, O::GroupAssaultAdvance, FText::GetEmpty(),
        LOCTEXT("GroupAssaultAdvanceLabel", "Атака · совместное выдвижение"),
        LOCTEXT("GroupAssaultAdvanceHelp", "Выбранный полк ведёт атаку, соседний выдвигается на смежный участок."));
    AddOrder(Assault, O::GroupAssaultWait, FText::GetEmpty(),
        LOCTEXT("GroupAssaultWaitLabel", "Атака · резерв ждёт"),
        LOCTEXT("GroupAssaultWaitHelp", "Выбранный полк ведёт атаку, соседний ждёт приказа на текущей позиции."));
    AddOrder(Assault, O::GroupFlankLeft, FText::GetEmpty(),
        LOCTEXT("GroupFlankLeftLabel", "Обойти слева"), LOCTEXT("GroupFlankLeftHelp", "Выберите противника для обхода левым флангом с прикрытием."));
    AddOrder(Assault, O::GroupFlankRight, FText::GetEmpty(),
        LOCTEXT("GroupFlankRightLabel", "Обойти справа"), LOCTEXT("GroupFlankRightHelp", "Выберите противника для обхода правым флангом с прикрытием."));
    AddOrder(Reserve, O::GroupReserve, FText::GetEmpty(),
        LOCTEXT("GroupReserveLabel", "Назначить полк резервом"), LOCTEXT("GroupReserveHelp", "Выбранный полк удерживает позицию как резерв группы."));
    AddOrder(Reserve, O::GroupCommitReserve, FText::GetEmpty(),
        LOCTEXT("GroupCommitReserveLabel", "Ввести резерв группы"), LOCTEXT("GroupCommitReserveHelp", "Назначенный резерв приступит к атаке доступной цели."));
    AddOrder(Higher, O::GroupWithdraw, FText::GetEmpty(),
        LOCTEXT("GroupWithdrawLabel", "Отвести группу"), LOCTEXT("GroupWithdrawHelp", "Укажите рубеж организованного отхода группы."));
    AddOrder(Higher, O::GroupAttackNearest, FText::GetEmpty(),
        LOCTEXT("GroupAttackNearestLabel", "Атаковать ближайшего"), LOCTEXT("GroupAttackNearestHelp", "Быстрый приказ группе атаковать ближайшего известного противника."));

    AddOrder(QuickGroup, O::ArmyGroupHold, FText::FromString(TEXT("Shift+K")),
        LOCTEXT("ArmyGroupHold", "Группе держать позиции"), LOCTEXT("ArmyGroupHoldHelp", "Удерживать текущие позиции выбранной группы."));
    AddOrder(QuickGroup, O::ArmyGroupAttackNearest, FText::GetEmpty(),
        LOCTEXT("ArmyGroupAttack", "Группе атаковать ближайшего"),
        LOCTEXT("ArmyGroupAttackHelp", "Выбранная группа получит приказ атаковать ближайшего известного противника."));
    AddOrder(MainAttack, O::GeneralMainAttack, FText::GetEmpty(),
        LOCTEXT("GeneralMainAttackLabel", "Назначить главный удар"),
        LOCTEXT("GeneralMainAttackHelp", "Поручите выбранной группе главный удар. Укажите видимый вражеский полк на карте."));
    AddOrder(ArmyManoeuvres, O::GeneralAdvanceLine, LOCTEXT("GeneralAdvanceLineKey", "H"),
        LOCTEXT("GeneralAdvanceLineLabel", "Группе выйти на рубеж"), LOCTEXT("GeneralAdvanceLineHelp", "Укажите рубеж выдвижения выбранной группы."));
    AddOrder(GeneralGroups, O::GeneralDefend, FText::GetEmpty(),
        LOCTEXT("GeneralDefendLabel", "Группе оборонять сектор"), LOCTEXT("GeneralDefendHelp", "Выберите группу и укажите центр её обороняемого сектора."));
    AddOrder(GeneralGroups, O::GeneralWithdraw, FText::GetEmpty(),
        LOCTEXT("GeneralWithdrawLabel", "Группе отойти"), LOCTEXT("GeneralWithdrawHelp", "Выберите группу и укажите рубеж её отхода."));
    AddOrder(Army, O::GeneralAllAdvance, FText::GetEmpty(),
        LOCTEXT("GeneralAllAdvanceLabel", "Всем группам выдвинуться"), LOCTEXT("GeneralAllAdvanceHelp", "Задайте общий рубеж наступления для подчинённых групп."));

    AddOrder(Army, O::CommandHold, LOCTEXT("CommandHoldKey", "J"),
        LOCTEXT("CommandHoldLabel", "Всем удерживать позиции"), LOCTEXT("CommandHoldHelp", "Приказ получают все подчинённые части."));
    AddOrder(Army, O::GeneralReinforce, FText::GetEmpty(),
        LOCTEXT("GeneralReinforceLabel", "Усилить участок резервом"),
        LOCTEXT("GeneralReinforceHelp", "Укажите участок. Штаб направит туда ближайший доступный резерв армии."));
    if (bArmy)
    {
        Army->AddSlot().AutoHeight().HAlign(HAlign_Center)
        [
            SNew(STextBlock).Text(RegimentStaffOrders::NoReserveAvailable())
            .Visibility_Lambda([Field]
            {
                const auto* Battle = Field.Get();
                return Battle && Battle->IsOfficerOrderVisible(O::GeneralReinforce) &&
                    !OfficerState(Field).bCanReinforceSector ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
            })
            .ColorAndOpacity(Orange).Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
        ];
        AddOrder(Army, O::CommandAttackNearest, FText::FromString(TEXT("Shift+J")),
            LOCTEXT("ArmyAttackNearest", "Всем атаковать ближайшего"),
            LOCTEXT("ArmyAttackNearestHelp", "Группы и драконы атакуют ближайших известных противников."));
    }
    AddOrder(ArmyManoeuvres, O::WingHold, LOCTEXT("WingHoldKey", "K"),
        LOCTEXT("WingHoldLabel", "Флангу удерживать позиции"), LOCTEXT("WingHoldHelp", "Приказ получат все группы того же соединения. Для самостоятельной группы он действует только на неё."));
    AddOrder(Support, O::StaffRetry, FText::GetEmpty(),
        LOCTEXT("StaffRetryLabel", "Повторить отправку"), LOCTEXT("StaffRetryHelp", "Повторно отправить приказ, доставка которого сорвалась."));
    AddOrder(Support, O::StaffRelease, FText::GetEmpty(),
        LOCTEXT("StaffReleaseLabel", "Передать задачу командиру"), LOCTEXT("StaffReleaseHelp", "Вернуть инициативу подчинённому командиру."));

    AddOrder(Formation, ERegimentPlayerOrder::Line, LOCTEXT("LineKey", "1"),
        LOCTEXT("LineOrder", "Развернуть в линию"), LOCTEXT("LineHelp", "Расширить фронт полка."));
    AddOrder(Formation, ERegimentPlayerOrder::Column, LOCTEXT("ColumnKey", "2"),
        LOCTEXT("ColumnOrder", "Свернуть в колонну"), LOCTEXT("ColumnHelp", "Сузить фронт для движения и переправ."));
    AddOrder(Formation, ERegimentPlayerOrder::NarrowFrontage, FText::GetEmpty(),
        LOCTEXT("NarrowFrontageOrder", "Сузить фронт"), LOCTEXT("NarrowFrontageHelp", "Уменьшить ширину текущего строя на одного бойца."));
    AddOrder(Formation, ERegimentPlayerOrder::WidenFrontage, FText::GetEmpty(),
        LOCTEXT("WidenFrontageOrder", "Расширить фронт"), LOCTEXT("WidenFrontageHelp", "Увеличить ширину текущего строя на одного бойца."));
    AddOrder(Formation, ERegimentPlayerOrder::Wedge, FText::GetEmpty(),
        LOCTEXT("WedgeOrder", "Клин"), LOCTEXT("WedgeHelp", "Тяжёлая конница строится остриём вперёд."));
    AddOrder(Formation, ERegimentPlayerOrder::Square, FText::GetEmpty(),
        LOCTEXT("SquareOrder", "Каре"), LOCTEXT("SquareHelp", "Пехота разворачивается наружу, чтобы встретить конницу."));
    AddOrder(Formation, ERegimentPlayerOrder::Testudo, FText::GetEmpty(),
        LOCTEXT("TestudoOrder", "Черепаха"), LOCTEXT("TestudoHelp", "Легионеры поднимают щиты и медленнее идут под обстрелом."));
    AddOrder(Formation, ERegimentPlayerOrder::Circle, FText::GetEmpty(),
        LOCTEXT("CircleOrder", "Круг"), LOCTEXT("CircleHelp", "Копейщики разворачиваются наружу по всей окружности."));
    AddOrder(Formation, ERegimentPlayerOrder::OpenOrder, FText::GetEmpty(),
        LOCTEXT("OpenOrder", "Рассыпной строй"),
        LOCTEXT("OpenOrderHelp", "Стрелки увеличивают интервалы. Каждая шеренга может стрелять через свободные промежутки."));
    AddOrder(Formation, ERegimentPlayerOrder::Avalanche, FText::GetEmpty(),
        LOCTEXT("AvalancheOrder", "Лавина"),
        LOCTEXT("AvalancheHelp", "Орки разворачиваются широкими шеренгами и оставляют промежутки между бойцами."));
    Formation->AddSlot().AutoHeight().Padding(0, 5, 0, 4)
    [
        SNew(STextBlock)
        .Visibility_Lambda([Field]
        {
            return OfficerState(Field).Order.bCanSetRanks ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
        })
        .Text_Lambda([Field] { return OfficerState(Field).Order.RankActivity; })
        .ColorAndOpacity(Muted)
        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
    ];
    AddOrder(Formation, ERegimentPlayerOrder::RankRanged, FText::GetEmpty(),
        LOCTEXT("RankRanged", "Стрелков вперёд"),
        LOCTEXT("RankRangedHelp", "Стрелки займут передние шеренги, когда полк сможет перестроиться."));
    AddOrder(Formation, ERegimentPlayerOrder::RankMelee, FText::GetEmpty(),
        LOCTEXT("RankMelee", "Прикрыть стрелков"),
        LOCTEXT("RankMeleeHelp", "Вывести мечников и копейщиков вперёд. Лучники сзади смогут стрелять навесом."));
    AddOrder(Formation, ERegimentPlayerOrder::RankAuto, FText::GetEmpty(),
        LOCTEXT("RankAuto", "Шеренги по обстановке"),
        LOCTEXT("RankAutoHelp", "Офицер сам решает, когда выводить стрелков вперёд и когда прикрывать их."));
    AddOrder(Formation, ERegimentPlayerOrder::Skirmishers, LOCTEXT("SkirmishersKey", "6"),
        LOCTEXT("SkirmishersOrder", "Выслать или отозвать застрельщиков"),
        LOCTEXT("SkirmishersHelp", "Развернуть застрельщиков перед полком или вернуть их в строй."));
    AddOrder(Advanced, O::HoldLine, LOCTEXT("GuardKey", "7"),
        LOCTEXT("GuardButton", "Держать фронт"), LOCTEXT("GuardHelp", "Удерживать участок, оставаться в строю и встречать противника лицом."));
    AddOrder(Advanced, O::Rally, FText::GetEmpty(),
        LOCTEXT("RallyButton", "Собрать полк"), LOCTEXT("RallyHelp", "Привести полк в порядок и вернуть бойцов в строй."));
    AddOrder(Advanced, O::ResumeInitiative, FText::GetEmpty(),
        LOCTEXT("ResumeInitiativeButton", "Вернуть инициативу полку"), LOCTEXT("ResumeInitiativeHelp", "Передать тактические решения офицеру полка."));
    AddOrder(Advanced, O::FlightGround, FText::GetEmpty(),
        LOCTEXT("FlightGroundButton", "Пегасы · на землю"), LOCTEXT("FlightGroundHelp", "Сесть на свободную площадку для ближнего боя."));
    AddOrder(Advanced, O::FlightLow, FText::GetEmpty(),
        LOCTEXT("FlightLowButton", "Пегасы · малая высота (1 м)"), LOCTEXT("FlightLowHelp", "Лететь низко с обычными ограничениями местности."));
    AddOrder(Advanced, O::FlightHigh, FText::GetEmpty(),
        LOCTEXT("FlightHighButton", "Пегасы · большая высота (6 м)"), LOCTEXT("FlightHighHelp", "Перелетать над полками и низкими препятствиями."));
    AddOrder(Advanced, ERegimentPlayerOrder::Brace, LOCTEXT("BraceKey", "8"),
        LOCTEXT("BraceButton", "Приготовиться к атаке конницы"), LOCTEXT("BraceHelp", "Пехота останавливается и встречает конницу строем."));
    AddOrder(Advanced, ERegimentPlayerOrder::Pursue, LOCTEXT("PursueKey", "9"),
        LOCTEXT("PursueButton", "Преследовать бегущих"), LOCTEXT("PursueHelp", "Продолжить бой с отступающим противником."));
    AddOrder(Advanced, ERegimentPlayerOrder::Cover, LOCTEXT("CoverKey", "B"),
        LOCTEXT("CoverButton", "Занять укрытие"), LOCTEXT("CoverHelp", "Выберите свободную позицию в редуте или укрытие у стены или изгороди. Линия покажет, где встанет полк."));
    AddOrder(Following, ERegimentPlayerOrder::Pace, LOCTEXT("PaceKey", "T"), FText::GetEmpty(),
        LOCTEXT("PaceHelp", "Переключить шаг, марш или бег."));

    AddOrder(Selection, ERegimentPlayerOrder::NextRegiment, LOCTEXT("NextRegimentKey", "R"),
        LOCTEXT("NextRegimentOrder", "Сменить"),
        LOCTEXT("NextRegimentHelp", "Выбрать подчинённый полк или дружественный полк без офицера."));
    Navigation->AddSlot().AutoHeight().Padding(0, 0, 0, 3)
    [
        MakeControl(LOCTEXT("ChooseOtherOfficer", "Сменить офицера"),
            LOCTEXT("ChooseOtherHelp", "Приостановить бой и выбрать другого командира."),
            210.f, FSlateColor(OfficerSelect), FOnClicked::CreateLambda([Field]
            {
                if (auto* Battle = Field.Get()) Battle->OpenOfficerPicker();
                return FReply::Handled();
            }))
    ];
    AddOrder(Navigation, ERegimentPlayerOrder::Release, LOCTEXT("ReleaseKey", "G"),
        LOCTEXT("ReleaseOrder", "Вернуться к обзору"),
        LOCTEXT("ReleaseHelp", "Перейти к обзору поля и передать управление офицером ИИ."));

    Support->AddSlot().AutoHeight().Padding(0, 5, 0, 0)
    [
        SNew(SVerticalBox)
        .Visibility_Lambda([Field]
        {
            return OfficerState(Field).AdjutantStatus.IsEmpty()
                ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;
        })
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
        [
            SNew(STextBlock).Text(LOCTEXT("AdjutantHeading", "Адъютанты"))
            .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
        [
            SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).AdjutantStatus; })
            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
            .ColorAndOpacity(Ink).AutoWrapText(true)
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
        [
            SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).AdjutantDonor; })
            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
            .ColorAndOpacity(Muted).AutoWrapText(true)
        ]
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SButton).ButtonStyle(&ControlStyle()).IsFocusable(false)
            .ButtonColorAndOpacity(FSlateColor(ControlTint))
            .ContentPadding(FMargin(9, 6))
            .IsEnabled_Lambda([Field] { return OfficerState(Field).bCanRequestAdjutant; })
            .ToolTipText(LOCTEXT("RequestAdjutantHelp",
                "Один всадник покинет ближайший доступный полк и доберётся до штаба. Он ездит медленнее штатного адъютанта."))
            .OnClicked_Lambda([Field]
            {
                if (auto* Battle = Field.Get())
                    Battle->RequestArmyAdjutant();
                return FReply::Handled();
            })
            [
                SNew(STextBlock).Text(LOCTEXT("RequestAdjutant", "Запросить адъютанта")).ColorAndOpacity(Ink)
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
            ]
        ]
    ];

    const auto OptionalGroup = [](FText Title, const TSharedRef<SWidget>& Content)
    {
        return SNew(SExpandableArea)
            .InitiallyCollapsed(true)
            .AllowAnimatedTransition(false)
            .AreaTitle(Title)
            .AreaTitleFont(FCoreStyle::GetDefaultFontStyle("Bold", 15))
            .BorderImage(&OfficerSection)
            .HeaderPadding(FMargin(7, 6))
            .Padding(FMargin(5, 4))
            .BodyContent()[Content];
    };

    if (bArmy)
    {
        const auto SelectedGroup = [Field]
        {
            const auto& State = OfficerState(Field);
            return State.FindArmyGroup(State.SelectedArmyGroup);
        };
        return SNew(SBox).Tag(FName(TEXT("ArmyCommandDesk"))).WidthOverride(486.f).MaxDesiredHeight(472.f)
            .Visibility_Lambda([Field]
            {
                return Field.IsValid() && Field->OfficerCommandsOpen() && OfficerState(Field).bActive && IsArmyOfficer(Field)
                    ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
            })
            [
                SNew(SBorder).BorderImage(&Panel).Padding(FMargin(10, 8)).Clipping(EWidgetClipping::ClipToBounds)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 5)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1.f)
                        [
                            SNew(SVerticalBox)
                            + SVerticalBox::Slot().AutoHeight()
                            [
                                SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).CommandTitle; })
                                .ColorAndOpacity(Ink).Font(RegimentOfficerDisplay::Heading(23))
                            ]
                            + SVerticalBox::Slot().AutoHeight()
                            [
                                SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).CommandScope; })
                                .AutoWrapText(true).ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                            ]
                        ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
                        [
                            SNew(SButton).ButtonStyle(&ControlStyle()).IsFocusable(false).ContentPadding(FMargin(7, 5))
                            .OnClicked_Lambda([Field]
                            {
                                if (auto* Battle = Field.Get()) Battle->ToggleOfficerCommands();
                                return FReply::Handled();
                            })
                            [
                                SNew(STextBlock).Text(LOCTEXT("CloseOfficerOrders", "Tab · Закрыть"))
                                .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                            ]
                        ]
                    ]
                    + SVerticalBox::Slot().FillHeight(1.f)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(.39f).Padding(0, 0, 7, 0)
                        [
                            SNew(SVerticalBox)
                            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                            [
                                SNew(STextBlock).Text(LOCTEXT("ArmyRosterTitle", "Фланги и группы"))
                                .ColorAndOpacity(Brass).Font(RegimentOfficerDisplay::Heading(17))
                            ]
                            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                            [
                                MakeOfficerOrder(Field, O::NextArmyGroup, FText::FromString(TEXT("R")),
                                    LOCTEXT("NextArmyGroup", "Следующая группа"),
                                    LOCTEXT("NextArmyGroupHelp", "Выбрать следующую доступную группу."))
                            ]
                            + SVerticalBox::Slot().FillHeight(1.f)
                            [
                                SNew(SScrollBox).AllowOverscroll(EAllowOverscroll::No)
                                .ScrollBarThickness(FVector2D(5, 5)).ConsumeMouseWheel(EConsumeMouseWheel::Always)
                                + SScrollBox::Slot().Padding(0, 0, 4, 0)[SNew(SArmyGroupRoster).Field(Field)]
                            ]
                        ]
                        + SHorizontalBox::Slot().FillWidth(.61f)
                        [
                            SNew(SScrollBox).AllowOverscroll(EAllowOverscroll::No)
                                .ScrollBarThickness(FVector2D(5, 5)).ConsumeMouseWheel(EConsumeMouseWheel::Always)
                            + SScrollBox::Slot().Padding(0, 0, 4, 2)
                            [
                                SNew(STextBlock).Text(LOCTEXT("ArmyWideOrders", "Вся армия"))
                                .ColorAndOpacity(Brass).Font(RegimentOfficerDisplay::Heading(17))
                            ]
                            + SScrollBox::Slot().Padding(0, 0, 4, 4)[Tactical]
                            + SScrollBox::Slot().Padding(0, 0, 4, 5)[Army]
                            + SScrollBox::Slot().Padding(0, 0, 4, 2)
                            [
                                SNew(STextBlock)
                                .Text_Lambda([SelectedGroup]
                                {
                                    const auto* Group = SelectedGroup();
                                    return Group ? FText::Format(LOCTEXT("ArmyNamedRecipient", "Группа · {0}"), Group->Name)
                                        : LOCTEXT("NoArmyRecipient", "Нет доступной группы");
                                })
                                .AutoWrapText(true).ColorAndOpacity(Brass).Font(RegimentOfficerDisplay::Heading(17))
                            ]
                            + SScrollBox::Slot().Padding(0, 0, 4, 2)[QuickGroup]
                            + SScrollBox::Slot().Padding(0, 0, 4, 1)[MainAttack]
                            + SScrollBox::Slot().Padding(0, 0, 4, 1)[ArmyManoeuvres]
                            + SScrollBox::Slot().Padding(0, 0, 4, 4)[GeneralGroups]
                            + SScrollBox::Slot().Padding(0, 0, 4, 3)
                            [
                                OptionalGroup(LOCTEXT("DispatchOrders", "Доставка приказов"),
                                    SNew(SVerticalBox)
                                    + SVerticalBox::Slot().AutoHeight()
                                    [
                                        SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).StaffLink; })
                                        .ToolTipText_Lambda([Field] { return OfficerState(Field).StaffLinkDetails; })
                                        .AutoWrapText(true).ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                                    ]
                                    + SVerticalBox::Slot().AutoHeight()[Support])
                            ]
                            + SScrollBox::Slot().Padding(0, 0, 4, 3)[Fortress]
                            + SScrollBox::Slot().Padding(0, 0, 4, 2)[Navigation]
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
                    [
                        SNew(SBorder).Tag(FName(TEXT("ArmyDispatchReceipt"))).BorderImage(&OfficerSection).Padding(FMargin(6, 4))
                        [
                            SNew(SBox).MaxDesiredHeight(63.f)
                            [
                                SNew(SScrollBox).AllowOverscroll(EAllowOverscroll::No)
                                .ScrollBarThickness(FVector2D(5, 5)).ConsumeMouseWheel(EConsumeMouseWheel::Always)
                                + SScrollBox::Slot().Padding(0, 0, 4, 0)[MakeTacticalCommandStatus(Field)]
                                + SScrollBox::Slot().Padding(0, 0, 4, 0)
                                [
                                    SNew(STextBlock).Text_Lambda([Field]
                                    {
                                        const auto& Receipt = OfficerState(Field).StaffOrderStatus;
                                        return Receipt.IsEmpty() ? LOCTEXT("ArmyNoDispatch", "Штаб ожидает приказа") : Receipt;
                                    })
                                    .AutoWrapText(true).ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                                ]
                            ]
                        ]
                    ]
                ]
            ];
    }

    const auto HasStaff = [Field]
    {
        return !OfficerState(Field).StaffLink.IsEmpty();
    };
    const auto Staff = SNew(SScrollBox)
        .Visibility_Lambda([HasStaff]
        {
            return HasStaff() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        })
        .AllowOverscroll(EAllowOverscroll::No).ScrollBarThickness(FVector2D(6, 6))
        .ConsumeMouseWheel(EConsumeMouseWheel::Always)
        + SScrollBox::Slot().Padding(0, 0, 5, 6)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 2)
            [
                SNew(STextBlock).Visibility(EVisibility::HitTestInvisible)
                .Text(LOCTEXT("GroupPennants", "Бирюзовые флажки · ваши полки"))
                .ColorAndOpacity(FLinearColor(FColor(125, 225, 203))).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
            ]
            + SVerticalBox::Slot().AutoHeight()
            [
                MakeOfficerCommandGroup(LOCTEXT("GroupWideOrders", "Всем полкам группы"), Army)
            ]
        ]
        + SScrollBox::Slot().Padding(0, 0, 5, 5)
        [
            SNew(STextBlock).ColorAndOpacity(Brass).Font(RegimentOfficerDisplay::Heading(18))
            .Text(LOCTEXT("SelectedStaffShortcuts", "Манёвр всей группы"))
            .AutoWrapText(true)
        ]
        + SScrollBox::Slot().Padding(0, 0, 5, 0)[Tactical]
        + SScrollBox::Slot().Padding(0, 0, 5, 4)[MakeTacticalCommandStatus(Field)]
        + SScrollBox::Slot().Padding(0, 0, 5, 0)[StaffShortcuts]
        + SScrollBox::Slot().Padding(0, 0, 5, 4)[MakeStaffOrderReceipt(Field)]
        + SScrollBox::Slot().Padding(0, 0, 5, 5)
        [
            SNew(SBox).Visibility_Lambda([Field]
            {
                return OfficerState(Field).StaffLinkDetails.IsEmpty()
                    ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;
            })
            [
                OptionalGroup(LOCTEXT("SignalRecipients", "Кто слышит сигнал"),
                    SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).StaffLinkDetails; })
                    .AutoWrapText(true).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)))
            ]
        ]
        + SScrollBox::Slot().Padding(0, 0, 5, 6)[Higher]
        + SScrollBox::Slot().Padding(0, 0, 5, 4)
        [
            OptionalGroup(LOCTEXT("AssaultGroup", "Атака · выбранный полк ведёт"), Assault)
        ]
        + SScrollBox::Slot().Padding(0, 0, 5, 4)
        [
            OptionalGroup(LOCTEXT("ReserveGroup", "Резерв группы"), Reserve)
        ]
        + SScrollBox::Slot().Padding(0, 0, 5, 4)
        [
            MakeOfficerCommandGroup(LOCTEXT("DispatchOrders", "Доставка приказов"), Support)
        ];

    const auto NewPage = []
    {
        return SNew(SScrollBox)
            .AllowOverscroll(EAllowOverscroll::No).ScrollBarThickness(FVector2D(6, 6))
            .ConsumeMouseWheel(EConsumeMouseWheel::Always);
    };
    const auto Orders = NewPage();
    const auto Tactics = NewPage();
    const auto Profile = NewPage();
    auto Recipient = SNew(SVerticalBox);
    {
        Recipient->AddSlot().AutoHeight().Padding(0, 0, 0, 2)
        [
            SNew(SHorizontalBox).Visibility(EVisibility::SelfHitTestInvisible)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                MakeOfficerPresenceEmblem(Field, true)
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
            [
                SNew(STextBlock)
                .Text_Lambda([Field]
                {
                    const auto& State = OfficerState(Field);
                    return FText::Format(State.bTemporaryCommand
                        ? LOCTEXT("TemporaryRecipient", "{0} · без офицера")
                        : LOCTEXT("SelectedRecipient", "{0}"),
                        CompactFieldName(State.Regiment));
                })
                .ToolTipText_Lambda([Field] { return OfficerState(Field).Regiment; })
                .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
                .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Selection]
        ];
        Recipient->AddSlot().AutoHeight().Padding(0, 0, 4, 5)
        [
            SNew(STextBlock)
            .Visibility_Lambda([Field]
            {
                return OfficerState(Field).SignalStatus.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
            })
            .Text_Lambda([Field]
            {
                const auto& State = OfficerState(Field);
                if (State.SignalWarning.IsEmpty() || State.SignalWarning.EqualTo(State.SignalStatus))
                    return State.SignalStatus;
                return FText::Format(LOCTEXT("SignalBlocked", "{0}\nПодойдите ближе к полку."), State.SignalStatus);
            })
            .ToolTipText_Lambda([Field]
            {
                const auto& SignalBoost = OfficerState(Field).SignalSupport;
                const auto Hint = LOCTEXT("CommandSignalBrief", "Для прямого приказа в радиусе сигнала нужен хотя бы один боец полка.");
                return SignalBoost.IsEmpty() ? Hint : FText::Format(LOCTEXT("SignalWithSupport", "{0}\n{1}"), Hint, SignalBoost);
            })
            .AutoWrapText(true)
            .ColorAndOpacity_Lambda([Field]() -> FSlateColor
            {
                return OfficerState(Field).SignalWarning.IsEmpty() ? Brass : Orange;
            })
            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
        ];
        Orders->AddSlot().Padding(0, 0, 4, 7)
        [
            SNew(STextBlock)
            .Visibility_Lambda([Field]
            {
                const auto& Order = OfficerState(Field).Order;
                return Order.Delivery != ERegimentOrderDelivery::None || Order.Follow != ERegimentFollowStatus::Off
                    ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
            })
            .Text_Lambda([Field]
            {
                const auto& State = OfficerState(Field);
                const auto Activity = State.Order.Activity.IsEmpty()
                    ? LOCTEXT("OfficerNoOrder", "Ожидает приказа") : State.Order.Activity;
                return State.Formation.IsEmpty() ? Activity
                    : FText::Format(LOCTEXT("OfficerActivityAndFormation", "{0} · {1}"), State.Formation, Activity);
            })
            .ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
            .AutoWrapText(true)
        ];
        Orders->AddSlot().Padding(0, 0, 4, 6)
        [
            MakeOfficerOrderFeedback(Field, true)
        ];
        Orders->AddSlot().Padding(0, 0, 4, 6)
        [
            MakeBattleRegimentRoster(Field, true)
        ];
        Orders->AddSlot().Padding(0, 0, 4, 3)[MakeTacticalCommandStatus(Field)];
        Orders->AddSlot().Padding(0, 0, 4, 3)[MakeTacticalOrders(1)];
        Orders->AddSlot().Padding(0, 0, 4, 0)[Regiment];
        Orders->AddSlot().Padding(0, 0, 4, 4)[Engagement];
        Orders->AddSlot().Padding(0, 0, 4, 4)[Following];
        Tactics->AddSlot().Padding(0, 0, 4, 5)
        [
            SNew(SBox)
            .Visibility_Lambda([Field]
            {
                return OfficerState(Field).bRangedRegiment ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
            })
            [
                OptionalGroup(LOCTEXT("FireOrders", "Огневая позиция и режим огня"), Fire)
            ]
        ];
        Tactics->AddSlot().Padding(0, 0, 4, 5)
        [
            SNew(SBox)
            .Visibility_Lambda([Field]
            {
                return OfficerState(Field).bFieldBattery ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
            })
            [
                OptionalGroup(LOCTEXT("BatteryOrders", "Управление батареей"), Battery)
            ]
        ];
        Tactics->AddSlot().Padding(0, 0, 4, 5)
        [
            MakeOfficerCommandGroup(LOCTEXT("FormationOrders", "Строй и шеренги"), Formation)
        ];
        Tactics->AddSlot().Padding(0, 0, 4, 5)
        [
            MakeOfficerCommandGroup(LOCTEXT("AdvancedOrders", "Боевые приёмы"), Advanced)
        ];
    }
    Tactics->AddSlot().Padding(0, 0, 4, 8)
    [
        SNew(SBox)
        .Visibility_Lambda([Field]
        {
            return OfficerState(Field).bFortress
                ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        })
        [MakeOfficerCommandGroup(LOCTEXT("FortressOrders", "Крепость"), Fortress)]
    ];
    Profile->AddSlot().Padding(0, 0, 4, 7)[Navigation];
    Profile->AddSlot().Padding(0, 0, 4, 0)
    [
        MakeOfficerPresenceSummary(Field, true)
    ];
    Profile->AddSlot().Padding(0, 0, 4, 5)
    [
        SNew(SBox)
        .Visibility_Lambda([Field] { return RegimentOfficerDisplay::GetMode(Field.Get()) == RegimentOfficerLayout::Mode::Headquarters &&
            (!OfficerState(Field).Traits.IsEmpty() || !OfficerState(Field).TacticalSkill.IsEmpty())
            ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
        [
            OptionalGroup(LOCTEXT("OfficerProfile", "Навыки офицера"),
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).TacticalSkill; })
                    .AutoWrapText(true).ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    MakeRegimentCommanderTraits(FRegimentCommanderTraitsAttribute::CreateLambda([Field]
                    {
                        return &OfficerState(Field).Traits;
                    }), 13, Brass, Ink)
                ]
            )
        ]
    ];
    Profile->AddSlot().Padding(0, 0, 4, 6)
    [
        SNew(STextBlock)
        .Visibility(EVisibility::HitTestInvisible)
        .Text_Lambda([Field] { return Field.IsValid() ? Field->GetHeroEraTip() : FText::GetEmpty(); })
        .AutoWrapText(true).ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
    ];
    Profile->AddSlot().Padding(0, 0, 4, 8)
    [
        SNew(STextBlock).Text(LOCTEXT("OfficerHotkeyTip", "Ctrl + цифра закрепляет офицера. Вне панели цифра выбирает офицера, в панели — отдаёт приказ."))
        .ColorAndOpacity(Muted).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
    ];
    Profile->AddSlot().HAlign(HAlign_Left).Padding(0, 0, 4, 0)
    [
        SNew(SComboButton)
        .ButtonStyle(&OfficerControlStyle())
        .ContentPadding(FMargin(9, 4))
        .MenuPlacement(MenuPlacement_AboveAnchor)
        .OnGetMenuContent_Lambda([Field] { return MakeOfficerControlMenu(Field); })
        .ButtonContent()
        [
            SNew(STextBlock)
            .Text(LOCTEXT("OfficerControlsButton", "Настроить клавиши"))
            .ColorAndOpacity(Ink)
            .Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
        ]
    ];
    const auto Controls = MakeOfficerPages(Field, Orders, Tactics, Profile);
    return SNew(SBox)
        .WidthOverride_Lambda([HasStaff] { return FOptionalSize(HasStaff() ? 732.f : 430.f); })
        .MaxDesiredHeight(730.f)
        .Visibility_Lambda([Field]
        {
            return Field.IsValid() && Field->OfficerCommandsOpen() && OfficerState(Field).bActive && !IsArmyOfficer(Field)
                ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SBorder)
            .BorderImage(&Panel)
            .Padding(FMargin(12, 10))
            .Clipping(EWidgetClipping::ClipToBounds)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 7)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0, 0, 8, 0)
                    [
                        SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).CommandTitle; })
                        .ColorAndOpacity(Ink).Font(RegimentOfficerDisplay::Heading(23))
                        .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                    ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(SButton)
                        .ButtonStyle(&ControlStyle()).IsFocusable(false)
                        .ButtonColorAndOpacity(FSlateColor(ControlTint))
                        .ContentPadding(FMargin(8, 6))
                        .ToolTipText(LOCTEXT("OfficerMotionHelp", "Tab — вернуться к управлению офицером"))
                        .OnClicked_Lambda([Field]
                        {
                            if (auto* Battle = Field.Get())
                                Battle->ToggleOfficerCommands();
                            return FReply::Handled();
                        })
                        [
                            SNew(STextBlock).Text(LOCTEXT("CloseOfficerOrders", "Tab · Закрыть"))
                            .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                        ]
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 5)
                [
                    SNew(STextBlock)
                    .Visibility_Lambda([HasStaff] { return HasStaff() ? EVisibility::Visible : EVisibility::Collapsed; })
                    .Text_Lambda([Field]
                    {
                        const auto& State = OfficerState(Field);
                        if (State.StaffLinkDetails.IsEmpty())
                            return State.StaffLink;
                        return FText::Format(LOCTEXT("StaffSignalScope", "{0}   ·   Каждый полк принимает сигнал отдельно."), State.StaffLink);
                    })
                    .ToolTipText_Lambda([Field] { return OfficerState(Field).StaffLinkDetails; })
                    .AutoWrapText(true).ColorAndOpacity_Lambda([Field]() -> FSlateColor
                    {
                        return OfficerState(Field).bStaffLinkLimited ? Orange : Brass;
                    })
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 3)
                [
                    MakeVoiceOrderCue(Field, true)
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
                [
                    SNew(SSeparator).Thickness(1.f).ColorAndOpacity(OfficerEdge)
                ]
                + SVerticalBox::Slot().FillHeight(1.f)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f)[Staff]
                    + SHorizontalBox::Slot().AutoWidth().Padding(7, 0)
                    [
                        SNew(SSeparator).Orientation(Orient_Vertical).Thickness(1.f).ColorAndOpacity(OfficerEdge)
                        .Visibility_Lambda([HasStaff] { return HasStaff() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
                    ]
                    + SHorizontalBox::Slot().FillWidth(1.f)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight()[Recipient]
                        + SVerticalBox::Slot().FillHeight(1.f)[Controls]
                    ]
                ]
            ]
        ];
}

FText OfficerKeyHint(const FKey& Key)
{
    if (Key == EKeys::LeftMouseButton)
        return LOCTEXT("LeftMouseShort", "ЛКМ");
    if (Key == EKeys::RightMouseButton)
        return LOCTEXT("RightMouseShort", "ПКМ");
    if (Key == EKeys::SpaceBar)
        return LOCTEXT("SpaceShort", "Пробел");
    if (Key == EKeys::LeftShift || Key == EKeys::RightShift)
        return LOCTEXT("ShiftShort", "Shift");
    return Key.GetDisplayName(false);
}

FText OfficerKeyHint(ERegimentOfficerInputAction Item)
{
    return OfficerKeyHint(RegimentOfficerSettings().Key(Item));
}

TSharedRef<SWidget> MakeStandardPickup(TWeakObjectPtr<ARegimentBattleField> Field)
{
    const auto Offer = [Field]
    {
        return Field.IsValid() ? Field->GetStandardPickupOffer() : FRegimentStandardPickupOffer{};
    };
    const auto Text = [Offer]
    {
        const auto Current = Offer().Label;
        return Current.IsEmpty() ? Current : FText::Format(LOCTEXT("StandardPickupKey", "{0}  [{1}]"),
            Current, OfficerKeyHint(ERegimentOfficerInputAction::PickUpStandard));
    };
    const auto Pressed = MakeShared<FRegimentStandardPickupOffer>();
    return SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
        + SOverlay::Slot()
        [
            SNew(SButton)
            .Tag(TEXT("RegimentStandardPickup"))
            .IsFocusable(false)
            .ClickMethod(EButtonClickMethod::PreciseClick)
            .ButtonStyle(&ControlStyle())
            .ContentPadding(FMargin(12, 6))
            .Visibility_Lambda([Field, Offer]
            {
                return Field.IsValid() && Field->IsStandardPickupCursorVisible() && Offer().Bearer
                    ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .OnPressed_Lambda([Pressed, Offer] { *Pressed = Offer(); })
            .OnClicked_Lambda([Field, Pressed]
            {
                if (auto* Battle = Field.Get())
                    Battle->ClickStandardPickup(Pressed->Actor, Pressed->Bearer);
                return FReply::Handled();
            })
            [
                SNew(STextBlock).Text_Lambda(Text).ColorAndOpacity(Ink)
            ]
        ]
        + SOverlay::Slot()
        [
            SNew(SBorder)
            .BorderImage(&Panel)
            .Padding(FMargin(12, 6))
            .Visibility_Lambda([Field, Offer]
            {
                return Field.IsValid() && !Field->IsStandardPickupCursorVisible() && Offer().Bearer
                    ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
            })
            [
                SNew(STextBlock).Text_Lambda(Text).ColorAndOpacity(Ink)
            ]
        ];
}

FText PersonalControlHints(bool bFirstPerson)
{
    using Action = ERegimentOfficerInputAction;
    const auto& Keys = RegimentOfficerSettings();
    const FText Walk = Keys.Key(Action::Forward) == EKeys::W && Keys.Key(Action::Left) == EKeys::A &&
        Keys.Key(Action::Backward) == EKeys::S && Keys.Key(Action::Right) == EKeys::D
        ? LOCTEXT("DefaultWalkKeys", "WASD")
        : FText::Format(LOCTEXT("CustomWalkKeys", "{0}/{1}/{2}/{3}"),
            OfficerKeyHint(Action::Forward), OfficerKeyHint(Action::Left), OfficerKeyHint(Action::Backward), OfficerKeyHint(Action::Right));
    return FText::Format(bFirstPerson ? LOCTEXT("FirstPersonMotionHints", "{0} — шаг  ·  {1} — бег  ·  {2} — прыжок")
        : LOCTEXT("ShoulderMotionHints", "{0} — шаг  ·  {1} — бег  ·  {2} — прыжок\nКолесо — дистанция"),
        Walk, OfficerKeyHint(Action::Run), OfficerKeyHint(Action::Jump));
}

TSharedRef<SWidget> MakePendingOfficerHud(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return SNew(SBox).WidthOverride(308.f)
        .Visibility_Lambda([Field]
        {
            return PendingOfficer(Field) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SBorder).BorderImage(&Panel).Padding(FMargin(12, 9))
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
                [
                    SNew(SBorder).BorderImage(&OfficerPortraitFrame).Padding(2.f)
                    [
                        SNew(SRegimentCommanderAvatar).Size(64.f)
                        .Portrait_Lambda([Field]
                        {
                            const auto* Entry = PendingOfficer(Field);
                            return Entry ? Entry->Portrait : TWeakObjectPtr<UTexture2D>{};
                        })
                        .Rank_Lambda([Field]
                        {
                            const auto* Entry = PendingOfficer(Field);
                            return Entry ? FText::FromString(Entry->RankIcon) : FText::GetEmpty();
                        })
                    ]
                ]
                + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Text_Lambda([Field]
                        {
                            const auto* Entry = PendingOfficer(Field);
                            return Entry ? Entry->CommanderName : FText::GetEmpty();
                        })
                        .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 17)).AutoWrapText(true)
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Text_Lambda([Field]
                        {
                            const auto* Entry = PendingOfficer(Field);
                            return Entry ? Entry->Duty : FText::GetEmpty();
                        })
                        .ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).AutoWrapText(true)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                    [
                        SNew(STextBlock).Text_Lambda([Field]
                        {
                            return Field.IsValid() && Field->IsBattlePaused()
                                ? LOCTEXT("PendingPaused", "Управление после снятия паузы")
                                : LOCTEXT("PendingAcquisition", "Передача управления…");
                        })
                        .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).AutoWrapText(true)
                    ]
                ]
            ]
        ];
}

TSharedRef<SWidget> MakeMagicControl(TAttribute<FText> Label, TAttribute<FText> Tooltip, FOnClicked OnClicked)
{
    return SNew(SButton).ButtonStyle(&ControlStyle()).ButtonColorAndOpacity(MagicControlTint)
        .IsFocusable(false).ContentPadding(FMargin(9, 4)).HAlign(HAlign_Center)
        .ToolTipText(Tooltip).OnClicked(MoveTemp(OnClicked))
        [
            SNew(STextBlock).Text(Label)
            .ColorAndOpacity(MagicInk).Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
        ];
}

class SRegimentMagicPicker final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SRegimentMagicPicker) {}
        SLATE_ARGUMENT(TWeakObjectPtr<ARegimentBattleField>, Field)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Field = Args._Field;
        ChildSlot
        [
            SNew(SBox).WidthOverride(352.f)
            [
                SNew(SBorder).BorderImage(&MagicPanel).Padding(FMargin(12, 10))
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                        [
                            SNew(STextBlock).Text_Lambda([WeakField = Field]
                            {
                                return OfficerState(WeakField).MagicPickerTitle;
                            })
                            .AutoWrapText(true).ColorAndOpacity(MagicInk)
                            .Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
                        ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(6, 0, 0, 0)
                        [
                            SNew(SBox).Visibility_Lambda([WeakField = Field]
                            {
                                return OfficerState(WeakField).bMagicPickerCanGoBack
                                    ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
                            })
                            [
                                MakeMagicControl(LOCTEXT("MagicPickerBack", "Назад"),
                                    LOCTEXT("MagicPickerBackHelp", "К списку школ магии"),
                                    FOnClicked::CreateLambda([WeakField = Field]
                                    {
                                        if (auto* Battle = WeakField.Get())
                                            Battle->BackMagicPicker();
                                        return FReply::Handled();
                                    }))
                            ]
                        ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(6, 0, 0, 0)
                        [
                            MakeMagicControl(LOCTEXT("MagicPickerClose", "Закрыть"),
                                LOCTEXT("MagicPickerCloseHelp", "Закрыть меню · Esc"),
                                FOnClicked::CreateLambda([WeakField = Field]
                                {
                                    if (auto* Battle = WeakField.Get())
                                        Battle->CloseMagicPicker();
                                    return FReply::Handled();
                                }))
                        ]
                    ]
                    + SVerticalBox::Slot().FillHeight(1.f)
                    [
                        SNew(SBox).MaxDesiredHeight(248.f)
                        [
                            SAssignNew(Rows, SScrollBox).AllowOverscroll(EAllowOverscroll::No)
                            .ScrollBarThickness(FVector2D(7.f, 7.f)).ScrollBarPadding(FMargin(6, 0, 0, 0))
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 7, 0, 0)
                    [
                        SNew(STextBlock).Text_Lambda([WeakField = Field]
                        {
                            return OfficerState(WeakField).MagicPicker == ERegimentMagicPicker::Schools
                                ? LOCTEXT("MagicPickerSchoolHint", "Esc — закрыть")
                                : LOCTEXT("MagicPickerAimHint", "Выберите заклинание, наведитесь и нажмите ЛКМ · Esc — отмена");
                        })
                        .AutoWrapText(true).ColorAndOpacity(MagicInk)
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
                    ]
                ]
            ]
        ];
        RefreshRows();
    }

    void Tick(const FGeometry& Geometry, double CurrentTime, float DeltaTime) override
    {
        SCompoundWidget::Tick(Geometry, CurrentTime, DeltaTime);
        RefreshRows();
    }

private:
    void RefreshRows()
    {
        const auto& State = OfficerState(Field);
        if (State.MagicPicker == ERegimentMagicPicker::Closed ||
            (Revision.IsSet() && Revision.GetValue() == State.MagicPickerRevision))
            return;

        Revision = State.MagicPickerRevision;
        Rows->ClearChildren();
        Rows->ScrollToStart();
        if (State.MagicPickerEntries.IsEmpty())
        {
            Rows->AddSlot().Padding(6, 7)
            [
                SNew(STextBlock).Text(State.MagicPicker == ERegimentMagicPicker::Recent
                    ? LOCTEXT("MagicPickerRecentEmpty", "Здесь появятся применённые заклинания")
                    : LOCTEXT("MagicPickerEmpty", "Нет доступных заклинаний"))
                .AutoWrapText(true).ColorAndOpacity(MagicInk)
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
            ];
            return;
        }

        for (int32 Index = 0; Index < State.MagicPickerEntries.Num(); ++Index)
        {
            const auto& Entry = State.MagicPickerEntries[Index];
            Rows->AddSlot().Padding(0, 0, 0, 3)
            [
                SNew(SButton).ButtonStyle(&ControlStyle()).ButtonColorAndOpacity(MagicControlTint)
                .IsFocusable(false).IsEnabled(Entry.bEnabled).ContentPadding(FMargin(9, 5)).HAlign(HAlign_Left)
                .OnClicked_Lambda([WeakField = Field, Index, CurrentRevision = State.MagicPickerRevision]
                {
                    if (auto* Battle = WeakField.Get(); Battle &&
                        OfficerState(WeakField).MagicPickerRevision == CurrentRevision)
                        Battle->ChooseMagicPickerEntry(Index);
                    return FReply::Handled();
                })
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Text(Entry.Name).AutoWrapText(true)
                        .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Text(Entry.Detail).AutoWrapText(true)
                        .Visibility(Entry.Detail.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible)
                        .ColorAndOpacity(MagicInk).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                    ]
                ]
            ];
        }
    }

    TWeakObjectPtr<ARegimentBattleField> Field;
    TSharedPtr<SScrollBox> Rows;
    TOptional<uint32> Revision;
};

TSharedRef<SWidget> MakeMagicCastResult(TWeakObjectPtr<ARegimentBattleField> Field, bool bCentral = false)
{
    const auto Read = [Field]
    {
        return Field.IsValid() ? Field->GetMagicCastResult() : FRegimentMagicCastResult{};
    };
    return SNew(SBorder).BorderImage(&MagicPanel).Padding(FMargin(18, 10))
        .Visibility_Lambda([Field, Read, bCentral]
        {
            return UsesCentralMissionCard(Field) == bCentral && !Read().Title.IsEmpty()
                ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
            [
                SNew(STextBlock).Text_Lambda([Read] { return Read().Title; })
                .ColorAndOpacity_Lambda([Read]() -> FSlateColor
                {
                    return Read().bSucceeded ? FLinearColor(.58f, .93f, .75f) : Orange;
                })
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 25))
            ]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 3, 0, 0)
            [
                SNew(STextBlock).Text_Lambda([Read] { return Read().Roll; })
                .Visibility_Lambda([Read]
                {
                    return Read().Roll.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
                })
                .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
            ]
        ];
}

class SRegimentMagicCooldownOverlay final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SRegimentMagicCooldownOverlay) {}
        SLATE_ARGUMENT(TWeakObjectPtr<ARegimentBattleField>, Field)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Field = Args._Field;
        SetVisibility(EVisibility::HitTestInvisible);
        ForceVolatile(true);
    }

    FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
        FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const override
    {
        const auto* Battle = Field.Get();
        const auto* World = Battle ? Battle->GetWorld() : nullptr;
        const auto* Controller = World ? World->GetFirstPlayerController() : nullptr;
        if (!Controller)
            return Layer;
        TArray<FRegimentMagicCooldown, TInlineAllocator<16>> Cooldowns;
        Battle->GatherMagicCooldowns(Cooldowns);
        if (Cooldowns.IsEmpty())
            return Layer;
        int32 Width = 0, Height = 0;
        Controller->GetViewportSize(Width, Height);
        if (Width <= 0 || Height <= 0)
            return Layer;
        const FVector2D Size = Geometry.GetLocalSize();
        const FVector2D Scale = Size / FVector2D(Width, Height);
        constexpr double BarWidth = 34.;
        for (const auto& Cooldown : Cooldowns)
        {
            FVector2D Screen;
            if (!Controller->ProjectWorldLocationToScreen(Cooldown.Location, Screen, true) || Screen.ContainsNaN())
                continue;
            Screen *= Scale;
            if (Screen.X < BarWidth || Screen.X > Size.X - BarWidth || Screen.Y < 8. || Screen.Y > Size.Y)
                continue;
            const FVector2D At = Screen - FVector2D(BarWidth / 2., 5.);
            FSlateDrawElement::MakeBox(Elements, Layer,
                Geometry.ToPaintGeometry(FVector2D(BarWidth, 5.), FSlateLayoutTransform(At)),
                &Track, ESlateDrawEffect::None, FLinearColor(.05f, .1f, .18f, .95f));
            if (Cooldown.Progress > 0.f)
                FSlateDrawElement::MakeBox(Elements, Layer + 1,
                    Geometry.ToPaintGeometry(FVector2D((BarWidth - 2.) * Cooldown.Progress, 3.),
                        FSlateLayoutTransform(At + FVector2D(1., 1.))),
                    &Fill, ESlateDrawEffect::None, Blue);
        }
        return Layer + 1;
    }

private:
    TWeakObjectPtr<ARegimentBattleField> Field;
};

FText LanternReserveText(int32 Mana, int32 Capacity)
{
    if (Capacity <= 0)
        return FText::GetEmpty();
    return FText::Format(Capacity == 1 ? LOCTEXT("SoulLanternReserve", "Фонарь душ {0}/{1}")
        : LOCTEXT("SoulLanternsReserve", "Фонари душ {0}/{1}"), FText::AsNumber(Mana), FText::AsNumber(Capacity));
}

FText ShamanManaText(int32 Mana)
{
    return FText::Format(LOCTEXT("ShamanPersonalMana", "Личная мана {0}"), FText::AsNumber(Mana));
}

FText ManaReserveText(const FRegimentFieldCard& Card)
{
    if (Card.bShaman)
        return ShamanManaText(Card.Mana);
    const auto Total = FText::Format(LOCTEXT("MagicManaReserve", "Мана {0}/{1}"),
        FText::AsNumber(Card.Mana), FText::AsNumber(Card.ManaCap));
    const auto Lanterns = LanternReserveText(Card.LanternMana, Card.LanternManaCap);
    return Lanterns.IsEmpty() ? Total : FText::Format(LOCTEXT("ManaAndLanterns", "{0} · {1}"), Total, Lanterns);
}

TSharedRef<SWidget> MakeMagicManaPool(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return SNew(SBorder).BorderImage(&MagicPanel).Padding(FMargin(12, 8))
        .Visibility_Lambda([Field]
        {
            const auto& State = OfficerState(Field);
            return State.bActive && State.bMage && !State.bTimeSpellBook && State.ManaCap > 0 && !PendingOfficer(Field)
                ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(STextBlock).Text_Lambda([Field]
                {
                    const auto& State = OfficerState(Field);
                    return State.ManaCycleSeconds ? ShamanManaText(State.Mana) : State.ManaPoolName;
                })
                .ColorAndOpacity(MagicInk).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 1)
            [
                SNew(STextBlock).Text_Lambda([Field]
                {
                    const auto& State = OfficerState(Field);
                    if (State.ManaCycleSeconds)
                        return FText::Format(LOCTEXT("ShamanManaCycle", "До следующего цикла · {0} с"),
                            FText::AsNumber(*State.ManaCycleSeconds));
                    return FText::Format(LOCTEXT("MagicManaFraction", "{0}/{1}"),
                        FText::AsNumber(State.Mana), FText::AsNumber(State.ManaCap));
                }).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 21))
            ]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(STextBlock).Text_Lambda([Field]
                {
                    const auto& State = OfficerState(Field);
                    return LanternReserveText(State.LanternMana, State.LanternManaCap);
                }).ColorAndOpacity(MagicInk).Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
                .Visibility_Lambda([Field]
                {
                    return OfficerState(Field).LanternManaCap > 0 ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                })
            ]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(STextBlock).Text_Lambda([Field]
                {
                    return OfficerState(Field).MagicCircleStatus;
                }).ColorAndOpacity(MagicInk).Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
                .Visibility_Lambda([Field]
                {
                    return OfficerState(Field).MagicCircleStatus.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
                })
            ]
        ];
}

TSharedRef<SWidget> MakeMagicBoostControl(TWeakObjectPtr<ARegimentBattleField> Field, battle::SpellBoost Boost)
{
    using battle::SpellBoost;
    const bool bArea = Boost == SpellBoost::AreaLength || Boost == SpellBoost::AreaWidth;
    return SNew(SButton).ButtonStyle(&ControlStyle()).ButtonColorAndOpacity(MagicControlTint)
        .IsFocusable(false).ContentPadding(FMargin(6, 3))
        .ToolTipText(Boost == SpellBoost::Power ? LOCTEXT("PreparedBoostPowerHelp", "Усилить проверку заклинания")
            : Boost == SpellBoost::Range ? LOCTEXT("PreparedBoostRangeHelp", "Увеличить дальность выбора цели")
            : bArea ? LOCTEXT("PreparedBoostAreaHelp", "Перстень воплощения увеличивает площадь стазиса")
                    : LOCTEXT("PreparedBoostResetHelp", "Вернуть базовую стоимость"))
        .Visibility_Lambda([Field, Boost, bArea]
        {
            const auto& State = OfficerState(Field);
            const bool bAvailable = Boost == SpellBoost::Power ? State.PreparedPowerMana > 0
                : Boost == SpellBoost::Range ? State.PreparedRangeMana > 0
                : bArea ? State.PreparedAreaMana > 0 : State.PreparedExtraMana > 0;
            return bAvailable && !State.bChoosingMagicDestination ? EVisibility::Visible : EVisibility::Collapsed;
        })
        .IsEnabled_Lambda([Field, Boost]
        {
            const auto& State = OfficerState(Field);
            switch (Boost)
            {
            case SpellBoost::Power: return State.bCanBoostPower;
            case SpellBoost::Range: return State.bCanBoostRange;
            case SpellBoost::AreaLength: return State.bCanBoostLength;
            case SpellBoost::AreaWidth: return State.bCanBoostWidth;
            default: return true;
            }
        })
        .OnClicked_Lambda([Field, Boost]
        {
            if (auto* Battle = Field.Get())
                Battle->AdjustPreparedMagicBoost(Boost);
            return FReply::Handled();
        })
        [
            SNew(STextBlock).Text_Lambda([Field, Boost]
            {
                const auto& State = OfficerState(Field);
                if (Boost == SpellBoost::None)
                    return LOCTEXT("PreparedBoostReset", "Сброс");
                if (Boost == SpellBoost::AreaLength || Boost == SpellBoost::AreaWidth)
                    return FText::Format(Boost == SpellBoost::AreaLength
                        ? LOCTEXT("PreparedBoostLength", "Длина +6 м · {0} маны")
                        : LOCTEXT("PreparedBoostWidth", "Ширина +2 м · {0} маны"),
                        FText::AsNumber(State.PreparedAreaMana));
                return FText::Format(Boost == SpellBoost::Power
                    ? LOCTEXT("PreparedBoostPower", "Сила + · {0} маны")
                    : LOCTEXT("PreparedBoostRange", "Дальность + · {0} маны"),
                    FText::AsNumber(Boost == SpellBoost::Power ? State.PreparedPowerMana : State.PreparedRangeMana));
            }).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
        ];
}

TSharedRef<SWidget> MakeTimeSpellOptions(TWeakObjectPtr<ARegimentBattleField> Field)
{
    using S = battle::SpellKind;
    using O = battle::SpellOption;
    const auto Options = SNew(SHorizontalBox);
    const auto Add = [&](S Spell, O Option, const FText& Label)
    {
        Options->AddSlot().AutoWidth().Padding(0, 0, 4.f, 0)
        [
            SNew(SButton).ButtonStyle(&ControlStyle())
            .IsFocusable(false).ContentPadding(FMargin(6, 3))
            .Visibility_Lambda([Field, Spell]
            {
                return OfficerState(Field).PreparedSpellKind == Spell ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .ButtonColorAndOpacity_Lambda([Field, Option]() -> FSlateColor
            {
                return OfficerState(Field).PreparedOption == Option ? SelectedTint : MagicControlTint;
            })
            .OnClicked_Lambda([Field, Option]
            {
                if (auto* Battle = Field.Get())
                    Battle->ChoosePreparedTimeOption(Option);
                return FReply::Handled();
            })
            [SNew(STextBlock).Text(Label).ColorAndOpacity(MagicInk)]
        ];
    };
    Add(S::BookTimeLoop, O::TimeLoopMove, LOCTEXT("TimeLoopMoveOption", "Движение"));
    Add(S::BookTimeLoop, O::TimeLoopRanged, LOCTEXT("TimeLoopRangedOption", "Выстрел"));
    Add(S::BookTimeLoop, O::TimeLoopMelee, LOCTEXT("TimeLoopMeleeOption", "Удар"));
    Add(S::BookTimeWinds, O::Default, LOCTEXT("TimeWindsMeleeOption", "Ослабить рукопашную"));
    Add(S::BookTimeWinds, O::TimeWindsRanged, LOCTEXT("TimeWindsRangedOption", "Ослабить стрельбу"));
    return Options;
}

TSharedRef<SWidget> MakeMagicAimOverlay(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
        + SVerticalBox::Slot().FillHeight(1.f).VAlign(VAlign_Bottom).HAlign(HAlign_Center).Padding(10, 10, 10, 48)
        [
            SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
            + SOverlay::Slot()
            [
                SNew(SRegimentMagicPicker).Field(Field)
                .Visibility_Lambda([Field]
                {
                    return OfficerState(Field).MagicPicker == ERegimentMagicPicker::Closed
                        ? EVisibility::Collapsed : EVisibility::Visible;
                })
            ]
            + SOverlay::Slot()
            [
                SNew(SBorder).BorderImage(&MagicPanel).Padding(FMargin(10, 5))
                .OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent& Event)
                {
                    return Event.GetEffectingButton() == EKeys::LeftMouseButton
                        ? FReply::Handled() : FReply::Unhandled();
                })
                .Visibility_Lambda([Field]
                {
                    const auto& State = OfficerState(Field);
                    return State.MagicPicker == ERegimentMagicPicker::Closed && !State.PreparedMagic.IsEmpty()
                        ? EVisibility::Visible : EVisibility::Collapsed;
                })
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Text_Lambda([Field]
                        {
                            const auto& State = OfficerState(Field);
                            if (State.bChoosingMagicDirection)
                                return FText::Format(LOCTEXT("PreparedMagicDirectionArrows", "{0} · ЛКМ — направление портала · стрелки — обзор · колесо — масштаб · Esc / ПКМ — отмена"),
                                    State.PreparedMagic);
                            return FText::Format(State.bChoosingMagicDestination
                                ? LOCTEXT("PreparedMagicDestinationArrows", "{0} · ЛКМ — место назначения · стрелки — обзор · колесо — масштаб · Esc / ПКМ — отмена")
                                : LOCTEXT("PreparedMagicMapArrows", "{0} · ЛКМ — выбрать цель · стрелки — обзор · колесо — масштаб · Esc / ПКМ — отмена"),
                                State.PreparedMagic);
                        })
                        .AutoWrapText(true).ColorAndOpacity(MagicInk)
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 1)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 7, 0)
                        [
                            SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).PreparedMagicDetails; })
                            .ColorAndOpacity(MagicInk).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 3, 0)
                        [MakeMagicBoostControl(Field, battle::SpellBoost::Power)]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 3, 0)
                        [MakeMagicBoostControl(Field, battle::SpellBoost::Range)]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 3, 0)
                        [MakeMagicBoostControl(Field, battle::SpellBoost::AreaLength)]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 3, 0)
                        [MakeMagicBoostControl(Field, battle::SpellBoost::AreaWidth)]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 3, 0)
                        [MakeMagicBoostControl(Field, battle::SpellBoost::None)]
                        + SHorizontalBox::Slot().AutoWidth()
                        [
                            SNew(SBox).Visibility_Lambda([Field]
                            {
                                return OfficerState(Field).bCanCastOnSelf ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
                            })
                            [
                                MakeMagicControl(LOCTEXT("CastPreparedMagicOnSelf", "На себя"),
                                    LOCTEXT("CastPreparedMagicOnSelfHint", "Выбрать мага этой школы целью"),
                                    FOnClicked::CreateLambda([Field]
                                    {
                                        if (auto* Battle = Field.Get())
                                            Battle->CastPreparedMagicOnSelf();
                                        return FReply::Handled();
                                    }))
                            ]
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [MakeTimeSpellOptions(Field)]
                ]
            ]
        ]
        + SVerticalBox::Slot().FillHeight(1.f)[SNew(SSpacer)];
}

TSharedRef<SWidget> MakeSkiffAltitudeControls(TWeakObjectPtr<ARegimentBattleField> Field, bool bTimePanel = false)
{
    const auto SkiffAltitude = [Field, bTimePanel](ERegimentPlayerOrder Order, FText Label)
    {
        return SNew(SButton).ButtonStyle(&ControlStyle()).IsFocusable(false)
            .ContentPadding(FMargin(6, 3))
            .ButtonColorAndOpacity_Lambda([Field, Order, bTimePanel]() -> FSlateColor
            {
                return OfficerState(Field).FlightOrder == Order ? SelectedTint : bTimePanel ? TimeControl : MagicControlTint;
            })
            .ToolTipText(LOCTEXT("SkiffAltitudeControlsHelp", "Пробел — выше, Ctrl — ниже. Tab — курсор. Смена высоты временно снижает подвижность ладьи с 16 до 8."))
            .OnClicked_Lambda([Field, Order]
            {
                if (auto* Battle = Field.Get())
                    Battle->IssueOfficerOrder(Order);
                return FReply::Handled();
            })
            [SNew(STextBlock).Text(Label).ColorAndOpacity(MagicInk).Justification(ETextJustify::Center)];
    };
    return SNew(SHorizontalBox)
        .Visibility_Lambda([Field, bTimePanel]
        {
            const auto& State = OfficerState(Field);
            return State.bActive && State.bTimeSkiff && State.bTimeSpellBook == bTimePanel && !PendingOfficer(Field)
                ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        })
        + SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4.f, 0)
        [SkiffAltitude(ERegimentPlayerOrder::FlightLow, bTimePanel
            ? LOCTEXT("TimeSkiffLow", "Ctrl · 1 м") : LOCTEXT("SkiffLowAltitudeHotkey", "Низко · 1 м\nCtrl"))]
        + SHorizontalBox::Slot().FillWidth(1.f)
        [SkiffAltitude(ERegimentPlayerOrder::FlightHigh, bTimePanel
            ? LOCTEXT("TimeSkiffHigh", "Пробел · 6 м") : LOCTEXT("SkiffHighAltitudeHotkey", "Высоко · 6 м\nПробел"))];
}

TSharedRef<SWidget> MakeTimeMageHud(TWeakObjectPtr<ARegimentBattleField> Field)
{
    const auto OpenBook = [Field](bool bRecent, FText Label, FText Tip)
    {
        return SNew(SButton).ButtonStyle(&ControlStyle()).ButtonColorAndOpacity(TimeControl)
            .IsFocusable(false).ContentPadding(FMargin(8, 4)).HAlign(HAlign_Center)
            .ToolTipText(Tip).OnClicked_Lambda([Field, bRecent]
            {
                if (auto* Battle = Field.Get())
                    Battle->ToggleMagicPicker(bRecent);
                return FReply::Handled();
            })
            [
                SNew(STextBlock).Text(Label).ColorAndOpacity(TimeAccent)
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
            ];
    };
    const auto FullVisibility = [Field]
    {
        const auto& State = OfficerState(Field);
        return State.MagicPicker == ERegimentMagicPicker::Closed && State.PreparedMagic.IsEmpty()
            ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
    };
    const auto Cards = SNew(SVerticalBox).Visibility_Lambda(FullVisibility);
    for (int32 Row = 0; Row < 4; ++Row)
    {
        const auto Pair = SNew(SHorizontalBox);
        for (int32 Column = 0; Column < 2; ++Column)
        {
            const int32 Index = Row * 2 + Column;
            const auto Read = [Field, Index]() -> const FRegimentMagicHudSpell*
            {
                const auto& Spells = OfficerState(Field).MagicSpells;
                return Spells.IsValidIndex(Index) ? &Spells[Index] : nullptr;
            };
            Pair->AddSlot().FillWidth(1.f).Padding(Column ? FMargin(3, 0, 0, 0) : FMargin(0, 0, 3, 0))
            [
                SNew(SButton).ButtonStyle(&ControlStyle()).ButtonColorAndOpacity(TimeControl)
                .IsFocusable(false).ContentPadding(FMargin(6, 5))
                .ToolTipText_Lambda([Field, Index, Read]
                {
                    if (const auto* Battle = Field.Get(); Battle && Read())
                        return FText::Format(LOCTEXT("TimeSpellTooltip", "{0}\n{1}"),
                            Read()->Details, Battle->GetOfficerSpellTargetPreview(Index));
                    return FText::GetEmpty();
                })
                .OnClicked_Lambda([Field, Index]
                {
                    if (auto* Battle = Field.Get())
                        Battle->CastOfficerSpell(Index);
                    return FReply::Handled();
                })
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 5, 0)
                    [
                        SNew(SBorder).BorderImage(&KeyBackground).Padding(FMargin(4, 2))
                        [
                            SNew(STextBlock).Text_Lambda([Index]
                            {
                                const auto Key = ARegimentBattleField::OfficerSpellShortcut(Index);
                                if (Key == EKeys::Comma) return FText::FromString(TEXT(","));
                                if (Key == EKeys::Period) return FText::FromString(TEXT("."));
                                if (Key == EKeys::Slash) return FText::FromString(TEXT("/"));
                                if (Key == EKeys::Semicolon) return FText::FromString(TEXT(";"));
                                return Key.IsValid() ? Key.GetDisplayName(false) : FText::GetEmpty();
                            })
                            .ColorAndOpacity(TimeAccent).Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
                        ]
                    ]
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                    [
                        SNew(STextBlock).Text_Lambda([Read] { return Read() ? Read()->Name : FText::GetEmpty(); })
                        .ColorAndOpacity(Ink).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0, 0, 0)
                    [
                        SNew(STextBlock).Text_Lambda([Read]
                        {
                            return Read() ? FText::AsNumber(Read()->ManaCost) : FText::GetEmpty();
                        })
                        .ColorAndOpacity_Lambda([Read]() -> FSlateColor
                        {
                            return Read() && Read()->bHasMana ? TimeAccent : Orange;
                        })
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                    ]
                ]
            ];
        }
        Cards->AddSlot().AutoHeight().Padding(0, 0, 0, 4)[Pair];
    }
    return SNew(SBox).WidthOverride(354.f)
        .Visibility_Lambda([Field]
        {
            const auto& State = OfficerState(Field);
            return State.bActive && State.bMage && State.bTimeSpellBook && !PendingOfficer(Field)
                ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SBorder).BorderImage(&TimePanel).Padding(FMargin(12, 10))
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text(LOCTEXT("TimeSorceressTitle", "Волшебница времени"))
                    .ColorAndOpacity(TimeAccent).Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 7, 0, 0)
                [
                    SNew(SBorder).BorderImage(&TimeSection).Padding(FMargin(8, 5))
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1.f)
                        [
                            SNew(STextBlock).Text_Lambda([Field]
                            {
                                const auto& State = OfficerState(Field);
                                return FText::Format(LOCTEXT("TimeCrystalCount", "Кристаллы  {0}/{1}"),
                                    FText::AsNumber(State.Mana), FText::AsNumber(State.ManaCap));
                            })
                            .ColorAndOpacity(TimeAccent).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                        ]
                        + SHorizontalBox::Slot().AutoWidth()
                        [
                            SNew(STextBlock).Text_Lambda([Field]
                            {
                                const auto& Health = OfficerState(Field).HealthFraction;
                                return Health ? FText::Format(LOCTEXT("TimeMageHealth", "Здоровье  {0}"),
                                    FText::AsPercent(*Health)) : FText::GetEmpty();
                            })
                            .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                        ]
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 7, 0, 0)
                [
                    SNew(STextBlock).Text_Lambda([Field]
                    {
                        const auto& State = OfficerState(Field);
                        if (!State.PreparedMagic.IsEmpty())
                        {
                            if (State.bChoosingMagicDirection)
                                return LOCTEXT("TimeAimDirectionStatus", "Выберите направление");
                            if (State.bChoosingMagicDestination)
                                return LOCTEXT("TimeAimDestinationStatus", "Выберите место назначения");
                            return LOCTEXT("TimeAimTargetStatus", "Выберите цель на поле");
                        }
                        return State.MagicActivity;
                    })
                    .ColorAndOpacity(TimeNotice).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).MagicTarget; })
                    .Visibility_Lambda([Field]
                    {
                        return OfficerState(Field).MagicTarget.IsEmpty() || !OfficerState(Field).PreparedMagic.IsEmpty()
                            ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
                    })
                    .AutoWrapText(true).ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
                [
                    SNew(SVerticalBox).Visibility_Lambda(FullVisibility)
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 7)
                    [
                        SNew(SHorizontalBox)
                        .Visibility_Lambda([Field] { return OfficerState(Field).bTimeSkiff
                            ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 9, 0)
                        [
                            SNew(STextBlock).Text(LOCTEXT("TimeSkiffName", "Ладья"))
                            .ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
                        ]
                        + SHorizontalBox::Slot().FillWidth(1.f)[MakeSkiffAltitudeControls(Field, true)]
                    ]
                    + SVerticalBox::Slot().AutoHeight()[Cards]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 3, 0)
                        [OpenBook(false, LOCTEXT("TimeBook", "СКМ · Книга"),
                            LOCTEXT("TimeBookTip", "Открыть книгу времени"))]
                        + SHorizontalBox::Slot().FillWidth(1.f).Padding(3, 0, 0, 0)
                        [OpenBook(true, LOCTEXT("TimeRecent", "U · Недавние"),
                            LOCTEXT("TimeRecentTip", "Открыть недавно применённые заклинания"))]
                    ]
                ]
            ]
        ];
}

TSharedRef<SWidget> MakeMageHud(TWeakObjectPtr<ARegimentBattleField> Field)
{
    const auto TogglePicker = [Field](bool bRecent)
    {
        return MakeMagicControl(TAttribute<FText>::CreateLambda([Field, bRecent]
            {
                if (bRecent)
                    return LOCTEXT("MagicRecentAction", "U · Недавние");
                return OfficerState(Field).bTimeSpellBook ? LOCTEXT("TimeSpellsAction", "СКМ · Заклинания")
                    : LOCTEXT("MagicSchoolsAction", "СКМ · Книга");
            }),
            TAttribute<FText>::CreateLambda([Field, bRecent]
            {
                if (bRecent)
                    return LOCTEXT("MagicRecentHelp", "Недавно применённые заклинания · U");
                return OfficerState(Field).bTimeSpellBook
                    ? LOCTEXT("TimeSpellsHelp", "Заклинания Времени · средняя кнопка мыши")
                    : LOCTEXT("MagicSchoolsHelp", "Открыть книгу заклинаний · средняя кнопка мыши");
            }),
            FOnClicked::CreateLambda([Field, bRecent]
            {
                if (auto* Battle = Field.Get())
                    Battle->ToggleMagicPicker(bRecent);
                return FReply::Handled();
            }));
    };
    const auto SpellButton = [Field](int32 SpellIndex)
    {
        const auto FindSpell = [Field, SpellIndex]() -> const FRegimentMagicHudSpell*
        {
            const auto& State = OfficerState(Field);
            const int32 Index = State.MagicPage * FRegimentOfficerHudState::SpellsPerPage + SpellIndex;
            return State.MagicSpells.IsValidIndex(Index) ? &State.MagicSpells[Index] : nullptr;
        };
        return SNew(SButton)
            .ButtonStyle(&ControlStyle()).ButtonColorAndOpacity(MagicControlTint)
            .IsFocusable(false).ContentPadding(FMargin(7, 3)).HAlign(HAlign_Left)
            .Visibility_Lambda([FindSpell]
            {
                return FindSpell() ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .ToolTipText_Lambda([FindSpell, Field, SpellIndex]
            {
                const auto* Spell = FindSpell();
                if (const auto* Battle = Field.Get(); Battle && Spell)
                    return FText::Format(LOCTEXT("MagicTargetPreview", "{0}\n{1}"),
                        Spell->Details, Battle->GetOfficerSpellTargetPreview(SpellIndex));
                return FText::GetEmpty();
            })
            .OnClicked_Lambda([Field, SpellIndex]
            {
                if (auto* Battle = Field.Get())
                    Battle->CastOfficerSpell(SpellIndex);
                return FReply::Handled();
            })
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([FindSpell, SpellIndex]
                    {
                        const auto* Spell = FindSpell();
                        if (!Spell)
                            return FText::GetEmpty();
                        const FKey Shortcut = ARegimentBattleField::OfficerSpellShortcut(SpellIndex);
                        return Shortcut.IsValid()
                            ? FText::Format(LOCTEXT("MagicSpellAction", "{0} · {1}"), Shortcut.GetDisplayName(), Spell->Name)
                            : Spell->Name;
                    })
                    .AutoWrapText(true).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([FindSpell]
                    {
                        const auto* Spell = FindSpell();
                        if (!Spell)
                            return FText::GetEmpty();
                        const auto Cost = FText::Format(LOCTEXT("MagicSpellCost", "Мана {0} · {1}"),
                            FText::AsNumber(Spell->ManaCost), Spell->Range);
                        if (Spell->bNeedsCircle)
                            return FText::Format(LOCTEXT("MagicNeedCircle", "{0} · нужен круг"), Cost);
                        return Spell->bHasMana ? Cost : FText::Format(LOCTEXT("MagicNeedMana", "{0} · не хватает"), Cost);
                    })
                    .ColorAndOpacity_Lambda([FindSpell]() -> FSlateColor
                    {
                        const auto* Spell = FindSpell();
                        return Spell && !Spell->bHasMana ? Orange : MagicInk;
                    })
                    .AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([FindSpell]
                    {
                        const auto* Spell = FindSpell();
                        return Spell ? Spell->Effect : FText::GetEmpty();
                    })
                    .Visibility_Lambda([FindSpell]
                    {
                        const auto* Spell = FindSpell();
                        return Spell && !Spell->Effect.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                    })
                    .AutoWrapText(true).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                ]
            ];
    };
    const auto TurnPage = [Field](int32 Delta)
    {
        return SNew(SButton).ButtonStyle(&ControlStyle()).IsFocusable(false)
            .Text(Delta < 0 ? LOCTEXT("MagicPrevArrow", "‹") : LOCTEXT("MagicNextArrow", "›"))
            .ToolTipText_Lambda([Field, Delta]
            {
                if (OfficerState(Field).bTimeSkiff)
                    return Delta < 0 ? LOCTEXT("SkiffMagicPrevPage", "Предыдущая страница")
                                     : LOCTEXT("SkiffMagicNextPage", "Следующая страница");
                return Delta < 0 ? LOCTEXT("MagicPrevPage", "Предыдущая страница · Page Up")
                                 : LOCTEXT("MagicNextPage", "Следующая страница · Page Down");
            })
            .IsEnabled_Lambda([Field, Delta]
            {
                const auto& State = OfficerState(Field);
                const int32 Page = State.MagicPage + Delta;
                return Page >= 0 && Page < State.MagicPageCount;
            })
            .OnClicked_Lambda([Field, Delta]
            {
                if (auto* Battle = Field.Get())
                    Battle->ChangeOfficerSpellPage(Delta);
                return FReply::Handled();
            });
    };
    return SNew(SBox).WidthOverride(308.f)
        .Visibility_Lambda([Field]
        {
            return OfficerState(Field).bActive && OfficerState(Field).bMage && !OfficerState(Field).bTimeSpellBook && !PendingOfficer(Field)
                ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SBorder).BorderImage(&MagicPanel).Padding(FMargin(11, 8))
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f)
                    [
                        SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).MagicSchoolName; })
                        .AutoWrapText(true).ColorAndOpacity(MagicInk).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
                    [
                        SNew(STextBlock).Text_Lambda([Field]
                        {
                            return OfficerState(Field).MagicSchoolStatus;
                        })
                        .ColorAndOpacity(MagicInk).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).MagicCircleStatus; })
                    .Visibility_Lambda([Field]
                    {
                        return OfficerState(Field).MagicCircleStatus.IsEmpty()
                            ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
                    })
                    .AutoWrapText(true).ColorAndOpacity(MagicInk)
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 6)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)[TogglePicker(false)]
                    + SHorizontalBox::Slot().FillWidth(1.f).Padding(4, 0, 0, 0)[TogglePicker(true)]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                [
                    SNew(SHorizontalBox)
                    .Visibility_Lambda([Field] { return OfficerState(Field).MagicPageCount > 1
                        ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
                    + SHorizontalBox::Slot().AutoWidth()[TurnPage(-1)]
                    + SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
                    [
                        SNew(STextBlock).ColorAndOpacity(Ink).Text_Lambda([Field]
                        {
                            const auto& State = OfficerState(Field);
                            return FText::Format(LOCTEXT("MagicPageCounter", "Страница {0} из {1}"),
                                FText::AsNumber(State.MagicPage + 1), FText::AsNumber(State.MagicPageCount));
                        })
                    ]
                    + SHorizontalBox::Slot().AutoWidth()[TurnPage(1)]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 3)[SpellButton(0)]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 3)[SpellButton(1)]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 3)[SpellButton(2)]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).MagicTarget; })
                    .AutoWrapText(true).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).MagicActivity; })
                    .AutoWrapText(true).ColorAndOpacity(MagicInk).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).MagicRoll; })
                    .Visibility_Lambda([Field]
                    {
                        return OfficerState(Field).MagicRoll.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
                    })
                    .AutoWrapText(true).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                ]
            ]
        ];
}

TSharedRef<SWidget> MakeDragonHud(TWeakObjectPtr<ARegimentBattleField> Field)
{
    using O = ERegimentPlayerOrder;
    const auto Wound = [Field](FText Label, int32 Zone, int32 Limit)
    {
        return SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f)
            [SNew(STextBlock).Text(Label).ColorAndOpacity(Ink)]
            + SHorizontalBox::Slot().AutoWidth().Padding(12, 0, 0, 0)
            [
                SNew(STextBlock).Text_Lambda([Field, Zone, Limit]
                {
                    const auto& State = OfficerState(Field);
                    return FText::Format(LOCTEXT("DragonWoundCount", "{0} / {1}"),
                        State.DragonWoundCounts[Zone], Limit > 0 ? Limit : State.DragonTorsoLimit);
                })
                .ColorAndOpacity_Lambda([Field, Zone]() -> FSlateColor
                {
                    return OfficerState(Field).DragonWoundCounts[Zone] > 0 ? Orange : Ink;
                })
            ];
    };
    const auto Altitude = [Field](O Order, FText Label)
    {
        return SNew(SButton).ButtonStyle(&ControlStyle()).IsFocusable(false)
            .Text(Label).ToolTipText(LOCTEXT("DragonAltitudeHelp", "Пробел — выше, Ctrl — ниже. Tab — курсор."))
            .IsEnabled_Lambda([Field, Order]
            {
                const auto* Battle = Field.Get();
                return Battle && Battle->IsOfficerOrderVisible(Order);
            })
            .ButtonColorAndOpacity_Lambda([Field, Order]() -> FSlateColor
            {
                return OfficerState(Field).FlightOrder == Order ? SelectedTint : MagicControlTint;
            })
            .OnClicked_Lambda([Field, Order]
            {
                if (auto* Battle = Field.Get())
                    Battle->IssueOfficerOrder(Order);
                return FReply::Handled();
            });
    };
    return SNew(SBox).WidthOverride(308.f)
        .Visibility_Lambda([Field]
        {
            const auto& State = OfficerState(Field);
            return State.bActive && State.DragonTorsoLimit && !PendingOfficer(Field)
                ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SBorder).BorderImage(&Panel).Padding(FMargin(12, 9))
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                [
                    SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).Officer; })
                    .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 17))
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text(LOCTEXT("DragonWounds", "Раны по частям тела")).ColorAndOpacity(Muted)
                ]
                + SVerticalBox::Slot().AutoHeight()[Wound(LOCTEXT("DragonHead", "Голова"), 0, 1)]
                + SVerticalBox::Slot().AutoHeight()[Wound(LOCTEXT("DragonTorso", "Туловище"), 1, 0)]
                + SVerticalBox::Slot().AutoHeight()[Wound(LOCTEXT("DragonForelegs", "Передние лапы"), 2, 2)]
                + SVerticalBox::Slot().AutoHeight()[Wound(LOCTEXT("DragonWings", "Крылья"), 3, 2)]
                + SVerticalBox::Slot().AutoHeight()[Wound(LOCTEXT("DragonTail", "Хвост"), 4, 1)]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 4)
                [
                    SNew(STextBlock).Text_Lambda([Field]
                    {
                        const auto& State = OfficerState(Field);
                        return FText::Format(LOCTEXT("DragonFlightAndBreath", "Высота {0} м · Дыхание {1} / {2}"),
                            FText::AsNumber(FMath::RoundToFloat(State.DragonHeight * 10.f) / 10.f),
                            State.DragonBreaths, State.DragonBreathCapacity);
                    }).ColorAndOpacity(Ink)
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
                    [Altitude(O::FlightGround, LOCTEXT("DragonLand", "Земля"))]
                    + SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
                    [Altitude(O::FlightLow, LOCTEXT("DragonLow", "Низко"))]
                    + SHorizontalBox::Slot().FillWidth(1.f)
                    [Altitude(O::FlightHigh, LOCTEXT("DragonHigh", "Высоко"))]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                [
                    SNew(STextBlock).Text(LOCTEXT("DragonAltitudeKeys", "Пробел — выше · Ctrl — ниже. Сядьте в 4 м от пехоты, чтобы сбить врагов с ног."))
                    .AutoWrapText(true).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
                [
                    SNew(STextBlock).Text_Lambda([]
                    {
                        return FText::Format(LOCTEXT("DragonAttackControls",
                            "Удерживайте {0} для повторных атак. До 5 м — когти, дальше — выдох. Для одного выдоха наведитесь на цель дальше 5 м и нажмите {1}."),
                            OfficerKeyHint(ERegimentOfficerInputAction::Attack),
                            OfficerKeyHint(ERegimentOfficerInputAction::Parry));
                    }).AutoWrapText(true).ColorAndOpacity(Ink)
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
                [
                    SNew(STextBlock).Text_Lambda([Field]
                    {
                        const auto& State = OfficerState(Field);
                        if (State.DragonHeight > battle::FlightHeight(battle::FlightAltitude::Low) + .05f)
                            return LOCTEXT("DragonHudTooHigh", "Снизьтесь для атаки · Ctrl");
                        if (!State.DragonBreathState.IsEmpty())
                            return State.DragonBreathState;
                        if (!State.Notice.IsEmpty())
                            return State.Notice;
                        if (!State.bAttackReady)
                            return LOCTEXT("DragonHudRecovery", "Восстановление после атаки");
                        if (State.AimPoint)
                            return LOCTEXT("DragonHudTargetReady", "Цель в пределах досягаемости");
                        return LOCTEXT("DragonHudAim", "Наведитесь на цель · дыхание за пределами удара когтями");
                    }).AutoWrapText(true).ColorAndOpacity(Brass)
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                ]
            ]
        ];
}

TSharedRef<SWidget> MakeArmyFieldOrders(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return SNew(SBox).Tag(FName(TEXT("ArmyFieldOrders"))).WidthOverride(345.f)
        .Visibility_Lambda([Field]
        {
            const auto& State = OfficerState(Field);
            return Field.IsValid() && State.bActive && State.bFirstPerson && IsArmyOfficer(Field) &&
                !Field->OfficerCommandsOpen() && !State.bPlanning
                ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SBorder).BorderImage(&Panel).Padding(FMargin(9, 6))
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([Field]
                    {
                        const auto& State = OfficerState(Field);
                        const auto* Group = State.FindArmyGroup(State.SelectedArmyGroup);
                        return Group ? FText::Format(LOCTEXT("ArmyFieldRecipient", "{0} · {1}"), Group->Sector, Group->Name)
                            : LOCTEXT("NoArmyRecipient", "Нет доступной группы");
                    })
                    .AutoWrapText(true).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                [
                    SNew(STextBlock).Text(LOCTEXT("ArmyFieldShortcuts",
                        "Tab · штаб    R · группа    K · держать фланг\nShift+K · держать группой    J · держать армией"))
                    .AutoWrapText(true).ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
                ]
            ]
        ];
}

TSharedRef<SWidget> MakeCompactOfficerHud(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return SNew(SBox).WidthOverride(308.f)
        .Visibility_Lambda([Field]
        {
            return Field.IsValid() && RegimentOfficerDisplay::GetMode(Field.Get()) == RegimentOfficerLayout::Mode::Hidden &&
                OfficerState(Field).bActive && !OfficerState(Field).DragonTorsoLimit &&
                !OfficerState(Field).bTimeSpellBook && !PendingOfficer(Field)
                ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SBorder).BorderImage(&Panel).Padding(FMargin(12, 9))
            .Clipping(EWidgetClipping::ClipToBounds)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
                    [
                        SNew(SBorder).BorderImage(&OfficerPortraitFrame).Padding(2.f)
                        [
                            SNew(SRegimentCommanderAvatar).Size(60.f)
                            .Portrait_Lambda([Field] { return OfficerState(Field).Portrait; })
                            .Rank_Lambda([Field] { return OfficerState(Field).RankIcon; })
                        ]
                    ]
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).Officer; })
                            .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 17))
                            .AutoWrapText(true)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                            [
                                MakeOfficerPresenceEmblem(Field, false)
                            ]
                            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                            [
                                SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).Regiment; })
                                .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                                .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                            ]
                        ]
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    MakeOfficerPresenceSummary(Field, false)
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
                [
                    SNew(SHorizontalBox)
                    .Visibility_Lambda([Field]
                    {
                        return OfficerState(Field).HealthFraction.IsSet()
                            ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                    })
                    + SHorizontalBox::Slot().FillWidth(1.f)
                    [
                        SNew(STextBlock).Text(LOCTEXT("OfficerHealth", "Здоровье"))
                        .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                    ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(STextBlock)
                        .Text_Lambda([Field] { return FText::AsPercent(OfficerState(Field).HealthFraction.Get(0.f)); })
                        .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 6)
                [
                    SNew(SBox).HeightOverride(4.f)
                    .Visibility_Lambda([Field]
                    {
                        return OfficerState(Field).HealthFraction.IsSet()
                            ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                    })
                    [
                        SNew(SProgressBar)
                        .Style(&StrengthStyle())
                        .BorderPadding(FVector2D::ZeroVector)
                        .FillColorAndOpacity(Brass)
                        .Percent_Lambda([Field] { return OfficerState(Field).HealthFraction; })
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock)
                    .Visibility_Lambda([Field] { return OfficerState(Field).RegimentCondition.IsEmpty()
                        ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
                    .Text_Lambda([Field] { return OfficerState(Field).RegimentCondition; })
                    .ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                    .AutoWrapText(true)
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 7, 0, 0)
                [
                    SNew(SVerticalBox)
                    .Visibility_Lambda([Field]
                    {
                        const auto* Battle = Field.Get();
                        return Battle && Battle->OfficerCommandsOpen() && !OfficerState(Field).Traits.IsEmpty()
                            ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                    })
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).TacticalSkill; })
                        .AutoWrapText(true).ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
                    [
                        MakeRegimentCommanderTraits(FRegimentCommanderTraitsAttribute::CreateLambda([Field]
                        {
                            return &OfficerState(Field).Traits;
                        }), 13, Brass, Ink)
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 7, 0, 0)
                [
                    SNew(STextBlock)
                    .Text_Lambda([Field]
                    {
                        const auto& State = OfficerState(Field);
                        return State.bPlanning ? State.TargetInstruction : PersonalControlHints(State.bFirstPerson);
                    })
                    .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
                    .AutoWrapText(true)
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
                [
                    MakeOfficerOrderFeedback(Field, false)
                ]
            ]
        ];
}

EVisibility OfficerCombatVisibility(TWeakObjectPtr<ARegimentBattleField> Field)
{
    const auto* Battle = Field.Get();
    return Battle && OfficerState(Field).bActive && !OfficerState(Field).bPlanning &&
        !OfficerState(Field).bTimeSpellBook && OfficerState(Field).PreparedMagic.IsEmpty() && !Battle->IsBattlePaused() && !Battle->OfficerCommandsOpen()
        ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

FLinearColor OfficerCombatTint(const FRegimentOfficerHudState& State)
{
    switch (State.CombatCue)
    {
    case ERegimentOfficerCombatCue::Hit:
    case ERegimentOfficerCombatCue::Shove:
        return FLinearColor(1.f, .79f, .28f);
    case ERegimentOfficerCombatCue::Parried:
    case ERegimentOfficerCombatCue::PerfectParry:
    case ERegimentOfficerCombatCue::ArrowDodged:
        return Blue;
    case ERegimentOfficerCombatCue::Wounded:
        return FLinearColor(1.f, .31f, .27f);
    case ERegimentOfficerCombatCue::Blocked:
    case ERegimentOfficerCombatCue::Armour:
        return FLinearColor(1.f, .61f, .32f);
    case ERegimentOfficerCombatCue::Miss:
        return Muted;
    default:
        if (State.bOperatingFieldGun)
            return State.bAttackReady ? Brass : Orange;
        return State.AimPoint ? Brass : Ink;
    }
}

class SRegimentOfficerContactMarker final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SRegimentOfficerContactMarker) {}
        SLATE_ARGUMENT(TWeakObjectPtr<ARegimentBattleField>, Field)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Field = Args._Field;
        SetVisibility(EVisibility::HitTestInvisible);
        ForceVolatile(true);
    }

    FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
        FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const override
    {
        if (OfficerCombatVisibility(Field) == EVisibility::Collapsed)
            return Layer;
        const auto& State = OfficerState(Field);
        const bool bImpact = State.ImpactPoint.IsSet();
        const auto& Point = bImpact ? State.ImpactPoint :
            State.bOperatingFieldGun ? State.FieldGunAimPoint : State.AimPoint;
        const auto* Battle = Field.Get();
        const auto* World = Battle ? Battle->GetWorld() : nullptr;
        const auto* Controller = World ? World->GetFirstPlayerController() : nullptr;
        FVector2D Pixel;
        int32 Width = 0, Height = 0;
        if (!Point || !Controller || !Controller->ProjectWorldLocationToScreen(*Point, Pixel, true) || Pixel.ContainsNaN())
            return Layer;
        Controller->GetViewportSize(Width, Height);
        if (Width <= 0 || Height <= 0)
            return Layer;

        const FVector2D Size = Geometry.GetLocalSize();
        const FVector2D Anchor = Pixel * Size / FVector2D(Width, Height);
        if (Anchor.X < 18 || Anchor.Y < 18 || Anchor.X > Size.X - 18 || Anchor.Y > Size.Y - 18 ||
            FVector2D::DistSquared(Anchor, Size * .5) < FMath::Square(15.0))
            return Layer;
        const FLinearColor Tint = bImpact || State.bOperatingFieldGun ? OfficerCombatTint(State) : Brass;
        const double Radius = bImpact ? 10.0 : 6.0;
        const TArray<FVector2D> Points{Anchor + FVector2D(0, -Radius), Anchor + FVector2D(Radius, 0),
            Anchor + FVector2D(0, Radius), Anchor + FVector2D(-Radius, 0), Anchor + FVector2D(0, -Radius)};
        FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), Points,
            ESlateDrawEffect::None, FLinearColor(0, 0, 0, .8f), true, 3.5f);
        FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(), Points,
            ESlateDrawEffect::None, Tint, true, 1.5f);
        return Layer + 1;
    }

private:
    TWeakObjectPtr<ARegimentBattleField> Field;
};

TSharedRef<SWidget> MakeOfficerCombatReticle(TWeakObjectPtr<ARegimentBattleField> Field)
{
    const auto Tint = [Field] { return FSlateColor(OfficerCombatTint(OfficerState(Field))); };
    return SNew(SVerticalBox)
        .Visibility_Lambda([Field] { return OfficerCombatVisibility(Field); })
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
        [
            SNew(SBox).HeightOverride(38.f).VAlign(VAlign_Top)
            [
                SNew(SBorder).BorderImage(&Panel).Padding(FMargin(8, 4))
                .Visibility_Lambda([Field] { return OfficerState(Field).bIncomingArrow
                    ? EVisibility::HitTestInvisible : EVisibility::Hidden; })
                [
                    SNew(STextBlock).Text(LOCTEXT("OfficerArrowWarning", "Стрела летит в вас · уйдите в сторону"))
                    .ColorAndOpacity(FLinearColor(1.f, .66f, .34f)).Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
                    .Justification(ETextJustify::Center)
                ]
            ]
        ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
        [
            SNew(SBox).WidthOverride(14.f).HeightOverride(14.f)
            [
                SNew(SOverlay)
                + SOverlay::Slot().VAlign(VAlign_Center)
                [
                    SNew(SBox).HeightOverride(2.f)
                    [SNew(SBorder).BorderImage(&AimLine).BorderBackgroundColor_Lambda(Tint).Padding(0)]
                ]
                + SOverlay::Slot().HAlign(HAlign_Center)
                [
                    SNew(SBox).WidthOverride(2.f)
                    [SNew(SBorder).BorderImage(&AimLine).BorderBackgroundColor_Lambda(Tint).Padding(0)]
                ]
            ]
        ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
        [
            SNew(SBox).HeightOverride(38.f).VAlign(VAlign_Bottom)
            [
                SNew(SBorder).BorderImage(&Panel).Padding(FMargin(8, 4))
                .Visibility_Lambda([Field]
                {
                    const auto& State = OfficerState(Field);
                    return State.CombatText.IsEmpty() && State.FieldGunStatus.IsEmpty()
                        ? EVisibility::Hidden : EVisibility::HitTestInvisible;
                })
                [
                    SNew(STextBlock).Text_Lambda([Field]
                    {
                        const auto& State = OfficerState(Field);
                        if (!State.CombatText.IsEmpty())
                            return State.CombatText;
                        return State.bOperatingFieldGun && State.bAttackReady
                            ? FText::Format(LOCTEXT("ArtilleryReadyPrompt", "{0} · {1} — огонь из орудия"),
                                State.FieldGunStatus, OfficerKeyHint(RegimentOfficerSettings().StationPrimary()))
                            : State.FieldGunStatus;
                    })
                    .ColorAndOpacity_Lambda(Tint)
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 16)).Justification(ETextJustify::Center)
                ]
            ]
        ];
}

FText CombatSeconds(float Seconds)
{
    FNumberFormattingOptions Format;
    Format.SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
    return FText::AsNumber(FMath::CeilToFloat(Seconds * 10.f) / 10.f, &Format);
}

FText CombatWait(FText Label, float Seconds)
{
    return Seconds > 0.f
        ? FText::Format(LOCTEXT("CombatTimeLeft", "{0} · {1} с"), Label, CombatSeconds(Seconds))
        : Label;
}

TSharedRef<SWidget> MakePersonalCombatActions(TWeakObjectPtr<ARegimentBattleField> Field)
{
    using Action = ERegimentOfficerInputAction;
    return SNew(SBorder).BorderImage(&Panel).Padding(FMargin(8, 6))
        .Visibility_Lambda([Field]
        {
            const auto& State = OfficerState(Field);
            return State.PersonalCombat.bEligible && !State.bOperatingFieldGun ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(STextBlock).Text_Lambda([Field]
                {
                    const auto& Combat = OfficerState(Field).PersonalCombat;
                    return FText::Format(LOCTEXT("OfficerDodgeKeys", "{0}/{1}/{2}/{3} ×2 · {4}"),
                        OfficerKeyHint(Action::Forward), OfficerKeyHint(Action::Backward),
                        OfficerKeyHint(Action::Left), OfficerKeyHint(Action::Right),
                        CombatWait(LOCTEXT("PersonalDodge", "Уклонение"), Combat.DodgeWait));
                }).ColorAndOpacity_Lambda([Field]() -> FSlateColor
                {
                    return OfficerState(Field).PersonalCombat.bDodgeReady ? Ink : Muted;
                }).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
            [
                SNew(STextBlock).Text_Lambda([Field]
                {
                    const auto& Combat = OfficerState(Field).PersonalCombat;
                    return FText::Format(LOCTEXT("OfficerShoveKey", "{0} · {1}"), OfficerKeyHint(Action::Shove),
                        CombatWait(LOCTEXT("PersonalShove", "Толчок"), Combat.ShoveWait));
                }).ColorAndOpacity_Lambda([Field]() -> FSlateColor
                {
                    return OfficerState(Field).PersonalCombat.bShoveReady ? Ink : Muted;
                }).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
            [
                SNew(STextBlock).Text_Lambda([Field]
                {
                    const auto& Combat = OfficerState(Field).PersonalCombat;
                    const FText Cry = Combat.CryActive > 0.f
                        ? CombatWait(LOCTEXT("PersonalCryActive", "Клич действует"), Combat.CryActive)
                        : CombatWait(LOCTEXT("PersonalCryHint", "Боевой клич"), Combat.CryWait);
                    return FText::Format(LOCTEXT("OfficerCryKey", "{0} · {1}"), OfficerKeyHint(Action::BattleCry), Cry);
                }).ColorAndOpacity_Lambda([Field]() -> FSlateColor
                {
                    const auto& Combat = OfficerState(Field).PersonalCombat;
                    return Combat.CryActive > 0.f ? Brass : Combat.bCryReady ? Ink : Muted;
                }).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
            ]
        ];
}

TSharedRef<SWidget> MakeOfficerCombatHints(TWeakObjectPtr<ARegimentBattleField> Field)
{
    using Action = ERegimentOfficerInputAction;
    const auto ActionPrompt = [Field](Action Item)
    {
        return SNew(SBorder).BorderImage(&Panel).Padding(FMargin(8, 6))
            .Visibility_Lambda([Field, Item]
            {
                const auto& State = OfficerState(Field);
                return (State.DragonTorsoLimit && Item != Action::Attack) || State.bOperatingFieldGun ||
                    (Item == Action::Attack && !State.PreparedMagic.IsEmpty())
                    ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
            })
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0)
                [
                    SNew(SBorder).BorderImage(&KeyBackground).Padding(FMargin(4, 1))
                    [
                        SNew(STextBlock).Text_Lambda([Item] { return OfficerKeyHint(Item); })
                        .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
                    ]
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    SNew(STextBlock).Text_Lambda([Field, Item]
                    {
                        const auto& State = OfficerState(Field);
                        const auto& Combat = State.PersonalCombat;
                        if (Item == Action::Attack)
                        {
                            if (State.DragonTorsoLimit)
                                return LOCTEXT("DragonAttackHint", "Когти / дыхание");
                            if (Combat.Counter > 0.f && (State.bAttackReady || Combat.bCharging))
                                return CombatWait(Combat.bCharging ? LOCTEXT("PersonalCounterRelease", "Отпустите для ответа")
                                    : LOCTEXT("PersonalCounterHint", "Ответьте ударом"), Combat.Counter);
                            if (Combat.bHeavyReady)
                                return LOCTEXT("PersonalHeavyReady", "Отпустите для тяжёлого удара");
                            if (Combat.bCharging)
                                return FText::Format(LOCTEXT("PersonalChargeHint", "Замах · {0}"), FText::AsPercent(Combat.Charge));
                            return CombatWait(Combat.bEligible ? LOCTEXT("PersonalHoldAttackHint", "Удерживайте для замаха")
                                : LOCTEXT("PersonalAttackHint", "Личный удар"), Combat.StrikeWait);
                        }
                        if (Combat.bPerfectGuard)
                            return LOCTEXT("PersonalGuardPerfectWindow", "Окно точного парирования");
                        if (State.bParryActive)
                            return LOCTEXT("PersonalGuardActive", "В защите");
                        if (Combat.bGuardRepress)
                            return CombatWait(LOCTEXT("PersonalGuardRepress", "Отпустите и нажмите снова"), Combat.ParryWait);
                        return CombatWait(Combat.bEligible ? LOCTEXT("PersonalGuardHoldHint", "Удерживайте для защиты")
                            : LOCTEXT("PersonalGuardHint", "Парирование"), Combat.ParryWait);
                    })
                    .ColorAndOpacity_Lambda([Field, Item]() -> FSlateColor
                    {
                        const auto& State = OfficerState(Field);
                        const auto& Combat = State.PersonalCombat;
                        if (Item == Action::Parry && State.bParryActive)
                            return Combat.bPerfectGuard ? Brass : Blue;
                        if (Item == Action::Attack && (Combat.bHeavyReady ||
                            (Combat.Counter > 0.f && (State.bAttackReady || Combat.bCharging))))
                            return Brass;
                        const bool bReady = Item == Action::Attack ? State.bAttackReady : State.bParryReady;
                        return bReady ? Ink : Muted;
                    })
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                ]
            ];
    };
    const auto PrimaryActions = SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)[ActionPrompt(Action::Attack)]
        + SHorizontalBox::Slot().AutoWidth()[ActionPrompt(Action::Parry)]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(8, 0, 0, 0)
        [
            SNew(SBorder).BorderImage(&ActionMessage).Padding(FMargin(14, 9))
            .Visibility_Lambda([Field] { return OfficerState(Field).FieldGunDetails.IsEmpty()
                ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).FieldGunName; })
                        .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 17))
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                    [
                        SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).FieldGunDetails; })
                        .ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                    ]
                ]
                + SHorizontalBox::Slot().AutoWidth().Padding(12, 0)
                [
                    SNew(SSeparator).Orientation(Orient_Vertical).Thickness(1.f).ColorAndOpacity(OfficerEdge)
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0)
                [
                    SNew(SBorder).BorderImage(&KeyBackground).Padding(FMargin(6, 2))
                    [
                        SNew(STextBlock).Text(LOCTEXT("BatteryKey", "0"))
                        .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                    ]
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    SNew(STextBlock).Text(LOCTEXT("FieldGunBatteryHint", "Выбрать цель батареи"))
                    .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))
                ]
            ]
        ];
    return SNew(SVerticalBox)
        .Visibility_Lambda([Field] { return OfficerCombatVisibility(Field); })
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 0, 0, 4)
        [
            MakePersonalCombatActions(Field)
        ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
        [
            PrimaryActions
        ];
}

class SRegimentRoleIcon final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SRegimentRoleIcon) {}
        SLATE_ARGUMENT(bool, Artillery)
        SLATE_ARGUMENT(bool, Mounted)
        SLATE_ATTRIBUTE(FSlateColor, Tint)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        bArtillery = Args._Artillery;
        bMounted = Args._Mounted;
        Tint = Args._Tint;
        SetVisibility(EVisibility::HitTestInvisible);
    }

    FVector2D ComputeDesiredSize(float) const override { return {36.f, 33.f}; }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Elements,
        int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override
    {
        const auto Effect = ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
        const FLinearColor Color = Tint.Get().GetColor(Style);
        const auto Stroke = [&](TArray<FVector2f> Points, float Width = 1.45f)
        {
            for (auto& Point : Points)
                Point *= 1.28f;
            FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), MoveTemp(Points),
                Effect, Color, true, Width * 1.14f);
        };
        if (bArtillery)
        {
            Stroke({{2.f, 17.f}, {10.f, 14.5f}, {24.f, 7.f}}, 3.f);
            Stroke({{11.5f, 12.5f}, {15.5f, 13.5f}, {17.f, 17.f}, {15.5f, 21.f}, {11.5f, 22.f},
                {7.5f, 21.f}, {6.f, 17.f}, {7.5f, 13.5f}, {11.5f, 12.5f}});
            Stroke({{11.5f, 13.f}, {11.5f, 21.f}});
            Stroke({{7.f, 17.f}, {16.f, 17.f}});
        }
        else if (bMounted)
        {
            Stroke({{5.f, 11.f}, {3.f, 14.5f}, {5.f, 19.f}, {9.f, 22.5f}, {17.f, 22.5f},
                {21.f, 19.f}, {23.f, 14.5f}, {21.f, 11.f}}, 2.75f);
            Stroke({{11.f, 17.f}, {11.f, 9.f}, {17.f, 4.f}, {18.f, 7.f}, {22.f, 10.f}, {19.f, 12.f}, {16.f, 11.f}});
        }
        else
        {
            Stroke({{4.f, 21.f}, {19.f, 6.f}, {24.f, 3.f}, {21.f, 8.f}, {6.f, 23.f}, {4.f, 21.f}});
            Stroke({{7.f, 19.f}, {10.f, 22.f}}, 2.f);
            Stroke({{8.f, 6.f}, {21.f, 21.f}, {19.f, 23.f}, {14.f, 18.f}});
        }
        return Layer;
    }

private:
    TAttribute<FSlateColor> Tint;
    bool bArtillery = false;
    bool bMounted = false;
};

class SRegimentRoster final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SRegimentRoster) {}
        SLATE_ARGUMENT(TWeakObjectPtr<ARegimentBattleField>, Field)
        SLATE_ARGUMENT(bool, OfficerMode)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs)
    {
        Field = InArgs._Field;
        bOfficerMode = InArgs._OfficerMode;
        SetVisibility(EVisibility::SelfHitTestInvisible);
        if (bOfficerMode)
        {
            ChildSlot
            [
                SNew(SExpandableArea).InitiallyCollapsed(true).AllowAnimatedTransition(false)
                .HeaderContent()
                [
                    SNew(STextBlock).Text(LOCTEXT("OfficerBattleRegiments", "Выбрать полк из списка"))
                    .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                ]
                .BodyContent()
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()[MakeEmptyState()]
                    + SVerticalBox::Slot().AutoHeight()[SAssignNew(OfficerCards, SVerticalBox)]
                ]
            ];
        }
        else
        {
            ChildSlot
            [
                SNew(SBox).WidthOverride(TacticalDockWidth).Clipping(EWidgetClipping::ClipToBounds)
                [
                    SNew(SBorder).BorderImage(&Panel).Padding(FMargin(14, 16, 12, 12))
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight().Padding(8, 0, 8, 16)[MakeOverviewDetails()]
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(SSeparator).Thickness(1.f).ColorAndOpacity(OfficerEdge)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(8, 12, 8, 10)
                        [
                            SNew(STextBlock).Text_Lambda([this]
                            {
                                return FText::Format(LOCTEXT("OverviewBattleRegiments", "Полки · {0}"), Ids.Num());
                            }).ColorAndOpacity(Brass).Font(RegimentOfficerDisplay::Heading(21))
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(8, 0, 8, 0)[MakeEmptyState()]
                        + SVerticalBox::Slot().FillHeight(1.f)
                        [
                            SAssignNew(OverviewCards, SScrollBox)
                            .Orientation(Orient_Vertical).AllowOverscroll(EAllowOverscroll::No)
                            .ConsumeMouseWheel(EConsumeMouseWheel::Always)
                            .ScrollBarThickness(FVector2D(9, 9)).ScrollBarPadding(FMargin(7, 2, 1, 2))
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(8, 10, 8, 0)
                        [
                            SNew(STextBlock).Text_Lambda([this]
                            {
                                const auto* Card = FindCard(OverviewSelection());
                                if (Card && Card->bMagic)
                                    return ManaReserveText(*Card);
                                if (Card && Card->bCanEnterOfficer &&
                                    RegimentDirectPossession::Kind(Card->Command) != RegimentDirectPossession::EKind::None)
                                    return LOCTEXT("PossessDirectHelp", "H — взять управление выбранным персонажем.");
                                return LOCTEXT("RegimentMapHelp", "Двойной щелчок по маркеру ведёт к полку");
                            }).ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))
                            .AutoWrapText(true)
                        ]
                    ]
                ]
            ];
        }
        RefreshCards();
    }

    virtual void Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime) override
    {
        SCompoundWidget::Tick(Geometry, CurrentTime, DeltaTime);
        RefreshCards();
    }

private:
    uint64 OverviewSelection() const
    {
        const auto* Battle = Field.Get();
        return Battle ? Battle->GetSelectedRegimentCard() : 0;
    }

    TConstArrayView<FRegimentFieldCard> ReadCards() const
    {
        const auto* Battle = Field.Get();
        return Battle ? Battle->GetRegimentCards() : TConstArrayView<FRegimentFieldCard>();
    }

    const FRegimentFieldCard* FindCard(uint64 Id) const
    {
        return ReadCards().FindByPredicate([Id](const auto& Card) { return Card.Id == Id; });
    }

    TSharedRef<SWidget> MakeOverviewDetails()
    {
        return SNew(SBox)
            .Visibility_Lambda([this]
            {
                return FindCard(OverviewSelection()) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
            })
            [
                SNew(SBorder)
                .BorderImage(FCoreStyle::Get().GetBrush("NoBorder"))
                .Padding(0)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock)
                        .Text_Lambda([this]
                        {
                            const auto* Card = FindCard(OverviewSelection());
                            return Card ? ShortFriendlyRegimentName(Field, Card->Name) : FText::GetEmpty();
                        })
                        .ColorAndOpacity(Ink).Font(RegimentOfficerDisplay::Heading(24))
                        .AutoWrapText(true)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
                    [
                        SNew(STextBlock).Text_Lambda([this]
                        {
                            const auto* Card = FindCard(OverviewSelection());
                            return Card ? Card->Activity : FText::GetEmpty();
                        })
                        .ColorAndOpacity_Lambda([this] { return ActivityColor(FindCard(OverviewSelection()), Brass); })
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 17)).AutoWrapText(true)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 14)
                    [
                        MakeOverviewMetrics()
                    ]
                    + SVerticalBox::Slot().AutoHeight()[MakeOfficerTransfer(0)]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1.f)
                        [
                            SNew(SButton)
                            .ButtonStyle(&ControlStyle()).IsFocusable(false)
                            .ButtonColorAndOpacity(ControlTint)
                            .HAlign(HAlign_Center).ContentPadding(FMargin(10, 7))
                            .IsEnabled_Lambda([this]
                            {
                                const auto* Card = FindCard(OverviewSelection());
                                return Card && Card->Living > 0;
                            })
                            .OnClicked_Lambda([this]
                            {
                                if (auto* Battle = Field.Get())
                                {
                                    const uint64 Selected = OverviewSelection();
                                    if (Battle->GetCameraRegiment() == Selected)
                                        Battle->StopFollowingRegiment();
                                    else
                                        Battle->SelectRegimentCard(Selected, true);
                                }
                                return FReply::Handled();
                            })
                            [
                                SNew(STextBlock)
                                .Text_Lambda([this]
                                {
                                    const auto* Battle = Field.Get();
                                    const uint64 Selection = OverviewSelection();
                                    if (Battle && Battle->GetCameraRegiment() == Selection)
                                        return LOCTEXT("ReleaseRegimentView", "Свободная камера");
                                    const auto* Card = FindCard(Selection);
                                    return Card && Card->bMagic ? LOCTEXT("FollowMagicView", "Камера к магам")
                                        : LOCTEXT("FollowRegimentView", "Камера к полку");
                                })
                                .ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
                            ]
                        ]
                    ]
                ]
            ];
    }

    static FSlateColor ActivityColor(const FRegimentFieldCard* Card, FLinearColor Normal)
    {
        if (!Card || !Card->Living)
            return Muted;
        if (Card->bWithdrawing)
            return FLinearColor(FColor(255, 155, 118));
        return Card->bDisordered ? Orange : Normal;
    }

    TSharedRef<SWidget> MakeOverviewMetrics()
    {
        const auto Read = [this] { return FindCard(OverviewSelection()); };
        const auto Meter = [Read](const FText& Label, int32 FRegimentFieldCard::*Value, FLinearColor Tint)
        {
            return SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                    [
                        SNew(STextBlock).Text(Label).ColorAndOpacity(Muted)
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
                    ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(STextBlock).Text_Lambda([Read, Value]
                        {
                            const auto* Card = Read();
                            return Card ? FText::Format(LOCTEXT("RosterPercent", "{0}%"), Card->*Value) : FText::GetEmpty();
                        }).ColorAndOpacity(Ink).Font(RegimentOfficerDisplay::Heading(18))
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SBox).HeightOverride(4.f)
                    [
                        SNew(SProgressBar).Style(&StrengthStyle()).BorderPadding(FVector2D::ZeroVector)
                        .FillColorAndOpacity(Tint)
                        .Percent_Lambda([Read, Value]() -> TOptional<float>
                        {
                            const auto* Card = Read();
                            return Card ? FMath::Clamp(float(Card->*Value) / 100.f, 0.f, 1.f) : 0.f;
                        })
                    ]
                ];
        };
        return SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1.f)
                [
                    SNew(STextBlock).Text_Lambda([Read]
                    {
                        const auto* Card = Read();
                        if (!Card)
                            return FText::GetEmpty();
                        using EKind = RegimentDirectPossession::EKind;
                        const auto Kind = RegimentDirectPossession::Kind(Card->Command);
                        const auto Role = Card->bMagic ? LOCTEXT("RosterMagic", "В строю")
                            : Kind == EKind::Monster ? LOCTEXT("RosterMonster", "Монстр")
                            : Kind == EKind::Hero ? LOCTEXT("RosterHero", "Герой")
                            : Card->bArtillery ? LOCTEXT("RosterArtillery", "Артиллерия")
                            : Card->bMounted ? LOCTEXT("RosterCavalry", "Кавалерия") : LOCTEXT("RosterInfantry", "Пехота");
                        return FText::Format(LOCTEXT("RosterStrength", "{0}  {1}"), Role, StrengthText(Card->Living, Card->Starting));
                    }).AutoWrapText(true).ColorAndOpacity(Ink).Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
                ]
                + SHorizontalBox::Slot().AutoWidth().Padding(6, 0, 0, 0)
                [
                    SNew(STextBlock).Text_Lambda([Read]
                    {
                        const auto* Card = Read();
                        return Card && Card->bFiniteAmmo
                            ? FText::Format(LOCTEXT("RosterAmmo", "Боезапас  {0}"), Card->Ammo) : FText::GetEmpty();
                    }).ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
                ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
            [
                SNew(SHorizontalBox).Visibility_Lambda([Read]
                {
                    const auto* Card = Read();
                    return Card && Card->Cohesion.IsSet() && Card->Living > 0
                        ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                })
                + SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 9, 0)
                [
                    Meter(LOCTEXT("RosterMorale", "Боевой дух"), &FRegimentFieldCard::Morale, FLinearColor(FColor(132, 173, 140)))
                ]
                + SHorizontalBox::Slot().FillWidth(1.f).Padding(9, 0, 0, 0)
                [
                    Meter(LOCTEXT("RosterFatigue", "Усталость"), &FRegimentFieldCard::Fatigue, Brass)
                ]
            ];
    }

    TSharedRef<SWidget> MakeEmptyState()
    {
        return SNew(STextBlock).Text(LOCTEXT("BattleRosterEmpty", "Нет полков для выбора"))
            .Visibility_Lambda([this] { return Ids.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
            .ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13));
    }

    TSharedRef<SWidget> MakeOfficerTransfer(uint64 Id, bool bDirectOnly = false)
    {
        const auto ReadTarget = [this, Id] { return Id ? Id : OverviewSelection(); };
        return SNew(SButton)
            .ButtonStyle(&ControlStyle()).IsFocusable(false)
            .ButtonColorAndOpacity(OfficerSelect)
            .HAlign(HAlign_Center).ContentPadding(bOfficerMode || bDirectOnly ? FMargin(7, 5) : FMargin(12, 10))
            .Visibility_Lambda([this, ReadTarget, bDirectOnly]
            {
                const auto* Card = FindCard(ReadTarget());
                return !bDirectOnly || (Card &&
                    RegimentDirectPossession::Kind(Card->Command) != RegimentDirectPossession::EKind::None)
                    ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .IsEnabled_Lambda([this, ReadTarget]
            {
                const auto* Battle = Field.Get();
                const auto* Card = FindCard(ReadTarget());
                return Battle && Card && Card->bCanEnterOfficer && !Battle->IsCardOfficerQueued(Card->Id);
            })
            .ToolTipText_Lambda([this, ReadTarget]
            {
                const auto* Card = FindCard(ReadTarget());
                if (Card && RegimentDirectPossession::Kind(Card->Command) != RegimentDirectPossession::EKind::None)
                    return bOfficerMode ? LOCTEXT("CardDirectTransferTip", "Взять управление персонажем.")
                        : LOCTEXT("PossessDirectHelp", "H — взять управление выбранным персонажем.");
                if (Card && RegimentOfficerOrders::IsDragonPickerNode(Card->Command))
                    return LOCTEXT("CardDragonOfficerTip", "Взять управление живым союзным драконом.");
                return Card && Card->bMagic ? LOCTEXT("CardMageOfficerTip", "Перейти к управлению магом или кольцом.")
                    : LOCTEXT("CardOfficerTip", "Приостановить бой и открыть выбор с выделением командира этого полка.");
            })
            .OnClicked_Lambda([this, ReadTarget]
            {
                if (auto* Battle = Field.Get())
                    Battle->EnterRegimentCardOfficer(ReadTarget());
                return FReply::Handled();
            })
            [
                SNew(STextBlock).Text_Lambda([this, ReadTarget]
                {
                    const auto* Battle = Field.Get();
                    const auto* Card = FindCard(ReadTarget());
                    if (Battle && Battle->IsCardOfficerQueued(ReadTarget()))
                        return LOCTEXT("CardOfficerQueued", "Выбран");
                    if (Card)
                        if (const auto Kind = RegimentDirectPossession::Kind(Card->Command);
                            Kind != RegimentDirectPossession::EKind::None)
                            return DirectPossessionLabel(Kind);
                    if (Card && RegimentOfficerOrders::IsDragonPickerNode(Card->Command))
                        return LOCTEXT("CardDragonOfficerButton", "Управлять драконом");
                    return LOCTEXT("CardOfficerButton", "К офицеру");
                }).ColorAndOpacity(Ink)
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", bOfficerMode || bDirectOnly ? 13 : 18))
            ];
    }

    TSharedRef<SWidget> MakeCard(uint64 Id)
    {
        const auto Read = [this, Id] { return FindCard(Id); };
        const auto Selected = [this, Id] { return OverviewSelection() == Id; };
        const auto* Entry = Read();
        static const FButtonStyle TileStyle = FButtonStyle(ControlStyle())
            .SetNormal(FSlateRoundedBoxBrush(FLinearColor::White, 1.f))
            .SetHovered(FSlateRoundedBoxBrush(FLinearColor::White, 1.f, Brass, 1.f))
            .SetPressed(FSlateRoundedBoxBrush(FLinearColor(.83f, .89f, .98f), 1.f));
        return SNew(SButton)
            .ButtonStyle(&TileStyle).IsFocusable(false)
            .HAlign(HAlign_Fill).ContentPadding(bOfficerMode ? FMargin(9, 6) : FMargin(10, 7))
            .IsEnabled_Lambda([this, Read]
            {
                const auto* Card = Read();
                return Card && Card->Living > 0 && (!bOfficerMode || Card->bInCommand);
            })
            .ToolTipText_Lambda([this, Read]
            {
                const auto* Card = Read();
                if (!Card)
                    return FText::GetEmpty();
                return bOfficerMode && Card->bTemporaryCommand ?
                    FText::Format(LOCTEXT("VacantRegimentTooltip", "{0}\nБез офицера. Выберите полк и подойдите для передачи приказов."),
                        Card->Name) : Card->Name;
            })
            .ButtonColorAndOpacity_Lambda([this, Selected]() -> FSlateColor
            {
                if (Selected())
                    return SelectedTint;
                return ControlTint;
            })
            .OnClicked_Lambda([this, Id]
            {
                const auto* Card = FindCard(Id);
                if (auto* Battle = Field.Get(); Battle && Card)
                    Battle->SelectRegimentCard(Id, !bOfficerMode && Card->bMagic);
                return FReply::Handled();
            })
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
                [
                    Entry && Entry->bMagic
                        ? StaticCastSharedRef<SWidget>(SNew(STextBlock).Text(LOCTEXT("RosterMagicIcon", "✦"))
                            .ColorAndOpacity(MagicInk).Font(FCoreStyle::GetDefaultFontStyle("Bold", 17)))
                        : StaticCastSharedRef<SWidget>(SNew(SRegimentRoleIcon)
                            .Artillery(Entry && Entry->bArtillery).Mounted(Entry && Entry->bMounted).Tint(Brass))
                ]
                + SHorizontalBox::Slot().FillWidth(1.f)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock)
                        .Text_Lambda([this, Read]
                        {
                            const auto* Card = Read();
                            if (!Card)
                                return FText::GetEmpty();
                            const auto Name = ShortFriendlyRegimentName(Field, Card->Name);
                            return bOfficerMode && Card->bTemporaryCommand ?
                                FText::Format(LOCTEXT("VacantRegimentCard", "{0}\nБез офицера"), Name) : Name;
                        })
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold", bOfficerMode ? 14 : 17))
                        .ColorAndOpacity_Lambda([Read]() -> FSlateColor
                        {
                            const auto* Card = Read();
                            return Card && Card->Living ? Ink : Muted;
                        })
                        .AutoWrapText(true)
                        .WrapTextAt(bOfficerMode ? 205.f : 323.f)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 3)
                    [
                        SNew(STextBlock)
                        .Text_Lambda([Read]
                        {
                            const auto* Card = Read();
                            if (!Card)
                                return FText::GetEmpty();
                            return FText::Format(LOCTEXT("FieldRosterActivity", "{0}  ·  {1}"),
                                Card->Activity, StrengthText(Card->Living, Card->Starting));
                        })
                        .ColorAndOpacity_Lambda([Read] { return ActivityColor(Read(), Muted); })
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", bOfficerMode ? 13 : 15))
                        .AutoWrapText(true)
                    ]
                ]
            ];
    }

    void RefreshCards()
    {
        const auto Cards = ReadCards();
        if (Ids.Num() == Cards.Num())
        {
            int32 Index = 0;
            while (Index < Cards.Num() && Ids[Index] == Cards[Index].Id)
                ++Index;
            if (Index == Cards.Num())
                return;
        }

        Ids.Reset(Cards.Num());
        if (bOfficerMode)
            OfficerCards->ClearChildren();
        else
            OverviewCards->ClearChildren();
        for (const auto& Card : Cards)
        {
            Ids.Add(Card.Id);
            if (bOfficerMode)
            {
                OfficerCards->AddSlot().AutoHeight().Padding(0, 2, 0, 2)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f)[MakeCard(Card.Id)]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0, 0, 0)
                    [
                        MakeOfficerTransfer(Card.Id)
                    ]
                ];
            }
            else
            {
                OverviewCards->AddSlot().Padding(0, 0, 0, 3)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SBox).MinDesiredHeight(44.f)[MakeCard(Card.Id)]
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
                    [
                        MakeOfficerTransfer(Card.Id, true)
                    ]
                ];
            }
        }
    }

    TWeakObjectPtr<ARegimentBattleField> Field;
    TSharedPtr<SScrollBox> OverviewCards;
    TSharedPtr<SVerticalBox> OfficerCards;
    TArray<uint64> Ids;
    bool bOfficerMode = false;
};

TSharedRef<SWidget> MakeBattleRegimentRoster(TWeakObjectPtr<ARegimentBattleField> Field, bool bOfficerMode)
{
    return SNew(SRegimentRoster).Field(Field).OfficerMode(bOfficerMode);
}

bool ShowPlaybackControls(TWeakObjectPtr<ARegimentBattleField> Field)
{
    const auto* Battle = Field.Get();
    return Battle && (!OfficerState(Field).bActive || Battle->OfficerCommandsOpen() || Battle->IsBattlePaused());
}

TSharedRef<SWidget> MakeDefeatConfirmation(TWeakObjectPtr<ARegimentBattleField> Field,
    TSharedPtr<SButton>& CancelButton)
{
    static const FTextBlockStyle ButtonText = FTextBlockStyle(FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
        .SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 17)).SetColorAndOpacity(Ink);
    return SNew(SBorder)
        .Visibility_Lambda([Field] { return Field.IsValid() && Field->IsConfirmingDefeat()
            ? EVisibility::Visible : EVisibility::Collapsed; })
        .BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
        .BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, .62f))
        .HAlign(HAlign_Center).VAlign(VAlign_Center)
        [
            SNew(SBorder).BorderImage(&Panel).Padding(FMargin(30, 26))
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text(LOCTEXT("EndBattleTitle", "Завершить бой?"))
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 22)).ColorAndOpacity(Ink)
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 22)
                [
                    SNew(STextBlock).Text(LOCTEXT("EndBattleConsequence", "Победа достанется противнику.\nОткроются итоги боя."))
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", 17)).ColorAndOpacity(Muted)
                ]
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
                    [
                        SAssignNew(CancelButton, SButton).ButtonStyle(&ControlStyle()).ButtonColorAndOpacity(ControlTint)
                        .TextStyle(&ButtonText).ContentPadding(FMargin(18, 12)).Text(LOCTEXT("CancelDefeat", "Отмена"))
                        .OnClicked_Lambda([Field]
                        {
                            if (auto* Battle = Field.Get()) Battle->CancelDefeat();
                            FSlateApplication::Get().SetAllUserFocusToGameViewport();
                            return FReply::Handled();
                        })
                    ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(SButton).ButtonStyle(&ControlStyle()).ButtonColorAndOpacity(SelectedTint)
                        .TextStyle(&ButtonText).ContentPadding(FMargin(18, 12)).Text(LOCTEXT("ConfirmDefeat", "Признать поражение"))
                        .OnClicked_Lambda([Field]
                        {
                            if (auto* Battle = Field.Get()) Battle->ConfirmDefeat();
                            return FReply::Handled();
                        })
                    ]
                ]
            ]
        ];
}

bool ShowTacticalDock(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return Field.IsValid() && !OfficerState(Field).bActive && !PendingOfficer(Field);
}

const FRegimentBattleCrisisCard* ReadBattleCrisis(TWeakObjectPtr<ARegimentBattleField> Field)
{
    const auto* Battle = Field.Get();
    return Battle ? Battle->GetBattleCrisisCard() : nullptr;
}

TSharedRef<SWidget> MakeBattleCrisisCard(TWeakObjectPtr<ARegimentBattleField> Field, TSharedPtr<SWidget>& PointerSurface)
{
    using RegimentBattleCrisis::State;
    static const FSlateRoundedBoxBrush Surface(FLinearColor(FColor::FromHex(TEXT("241E1AFC"))), 2.f,
        FLinearColor(FColor::FromHex(TEXT("AC7852"))), 1.f);
    static const FLinearColor Pressure(FColor::FromHex(TEXT("FFD3A4")));
    static const FLinearColor Relieved(FColor::FromHex(TEXT("A2DAC7")));
    static const FLinearColor Loss(FColor::FromHex(TEXT("FFB0A4")));
    const auto Accent = [Field]() -> FSlateColor
    {
        const auto* Card = ReadBattleCrisis(Field);
        if (Card)
            switch (Card->State)
            {
                case State::Active: return Pressure;
                case State::Relieved: return Relieved;
                case State::Lost: return Loss;
                case State::Ended: return Muted;
            }
        return Pressure;
    };
    const auto Text = [Field](FText FRegimentBattleCrisisCard::*Member)
    {
        return TAttribute<FText>::CreateLambda([Field, Member]
        {
            const auto* Card = ReadBattleCrisis(Field);
            return Card ? Card->*Member : FText::GetEmpty();
        });
    };
    const auto Consume = [](const FGeometry&, const FPointerEvent& Event)
    {
        return Event.GetEffectingButton() == EKeys::LeftMouseButton || Event.GetEffectingButton() == EKeys::RightMouseButton
            ? FReply::Handled() : FReply::Unhandled();
    };
    const auto Pressed = MakeShared<TOptional<TPair<uint64, uint64>>>();
    auto Border = SNew(SBorder)
        .BorderImage(&Surface)
        .Padding(FMargin(11, 6, 9, 7))
        .Visibility_Lambda([Field]
        {
            const auto* Battle = Field.Get();
            if (!ReadBattleCrisis(Field))
                return EVisibility::Collapsed;
            return Battle->HasBattleCrisisCursor() ? EVisibility::Visible : EVisibility::HitTestInvisible;
        })
        .OnMouseButtonDown_Lambda(Consume)
        .OnMouseButtonUp_Lambda(Consume)
        [
            SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(STextBlock).Text(Text(&FRegimentBattleCrisisCard::Title))
                .Font(RegimentOfficerDisplay::Heading(21))
                .ColorAndOpacity_Lambda(Accent)
                .Visibility(EVisibility::HitTestInvisible)
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 2)
            [
                SNew(STextBlock).Tag(FName(TEXT("BattleCrisisRegiment")))
                .Text(Text(&FRegimentBattleCrisisCard::Regiment)).ColorAndOpacity(Ink)
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
                .WrapTextAt(328.f).Visibility(EVisibility::HitTestInvisible)
            ]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(STextBlock).Tag(FName(TEXT("BattleCrisisDetail")))
                .Text(Text(&FRegimentBattleCrisisCard::Detail)).ColorAndOpacity(Ink)
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 16))
                .WrapTextAt(328.f).Visibility(EVisibility::HitTestInvisible)
            ]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(STextBlock).Text(Text(&FRegimentBattleCrisisCard::Guidance)).ColorAndOpacity(Muted)
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15)).WrapTextAt(328.f)
                .Visibility_Lambda([Field]
                {
                    const auto* Card = ReadBattleCrisis(Field);
                    return Card && !Card->Guidance.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                })
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
            [
                SNew(SHorizontalBox)
                .Visibility_Lambda([Field]
                {
                    const auto* Card = ReadBattleCrisis(Field);
                    return Card && Card->State == State::Active ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
                })
                + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0, 0, 4, 0)
                [
                    SNew(STextBlock).Tag(FName(TEXT("BattleCrisisDestination")))
                    .Text_Lambda([Field]
                    {
                        const auto* Battle = Field.Get();
                        return Battle ? Battle->GetBattleCrisisDestination() : FText::GetEmpty();
                    })
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", 14)).ColorAndOpacity_Lambda(Accent)
                    .Visibility(EVisibility::HitTestInvisible)
                ]
                + SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SButton).Tag(FName(TEXT("BattleCrisisPossession")))
                    .ButtonStyle(&ControlStyle()).ButtonColorAndOpacity(FSlateColor(FLinearColor(.35f, .22f, .14f)))
                    .ContentPadding(FMargin(7, 3)).IsFocusable(false)
                    .ClickMethod(EButtonClickMethod::PreciseClick)
                    .Visibility_Lambda([Field]
                    {
                        const auto* Battle = Field.Get();
                        return Battle && Battle->CanUseBattleCrisisAction() ? EVisibility::Visible : EVisibility::Collapsed;
                    })
                    .ToolTipText(LOCTEXT("CrisisOfficerTip", "Взять управление ближайшим доступным офицером."))
                    .OnPressed_Lambda([Field, Pressed]
                    {
                        Pressed->Reset();
                        const auto* Battle = Field.Get();
                        const auto* Card = Battle ? Battle->GetBattleCrisisCard() : nullptr;
                        if (Card && Battle->CanUseBattleCrisisAction())
                            Pressed->Emplace(Card->Revision, Card->Officer);
                    })
                    .OnClicked_Lambda([Field, Pressed]
                    {
                        if (auto* Battle = Field.Get(); Battle && Pressed->IsSet())
                            Battle->AcceptBattleCrisis(Pressed->GetValue().Key, Pressed->GetValue().Value);
                        Pressed->Reset();
                        return FReply::Handled();
                    })
                    [
                        SNew(STextBlock).Text(LOCTEXT("CrisisOfficerButton", "К офицеру")).ColorAndOpacity(Pressure)
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                    ]
                ]
            ]
        ];
    PointerSurface = Border;
    return SNew(SBox).Tag(FName(TEXT("BattleCrisisCard"))).WidthOverride(352.f)
        .Visibility_Lambda([Field] { return ReadBattleCrisis(Field) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
        [
            SNew(SScaleBox).Stretch(EStretch::ScaleToFitX).StretchDirection(EStretchDirection::DownOnly)
            .Visibility(EVisibility::SelfHitTestInvisible)
            [Border]
        ];
}

TSharedRef<SWidget> MakeOfficerCommandHint(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return SNew(SHorizontalBox)
        .Visibility_Lambda([Field]
        {
            return Field.IsValid() && OfficerState(Field).bActive && !OfficerState(Field).bPlanning
                ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        })
        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)
        [
            SNew(SBox).Visibility_Lambda([Field]
            {
                return OfficerState(Field).bOperatingFieldGun ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;
            })
            [
                MakeControl(TAttribute<FText>::CreateLambda([]
                {
                    return FText::Format(LOCTEXT("ToggleOfficerCamera", "{0} · Камера"),
                        OfficerKeyHint(ERegimentOfficerInputAction::Camera));
                }), LOCTEXT("SwitchOfficerView", "Переключить вид от первого лица и вид от плеча. В виде от плеча колесо отдаляет камеру до общего плана."),
                    162.f, FSlateColor(ControlTint), FOnClicked::CreateLambda([Field]
                    {
                        if (auto* Battle = Field.Get())
                            Battle->ToggleOfficerView();
                        return FReply::Handled();
                    }))
            ]
        ]
        + SHorizontalBox::Slot().AutoWidth()
        [
            SNew(SBox).Visibility_Lambda([Field]
            {
                return Field.IsValid() && !Field->OfficerCommandsOpen() &&
                    RegimentOfficerDisplay::GetMode(Field.Get()) != RegimentOfficerLayout::Mode::Field
                    ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
            })
            [
                MakeControl(LOCTEXT("OfficerCommandsPrompt", "Tab · Приказы"),
                    LOCTEXT("OfficerCommandsPromptHelp", "В панели Tab цифры отдают приказы. Вне панели цифра выбирает назначенного офицера. Ctrl + цифра назначает текущего."),
                    156.f, FSlateColor(ControlTint), FOnClicked::CreateLambda([Field]
                    {
                        if (auto* Battle = Field.Get())
                            Battle->ToggleOfficerCommands();
                        return FReply::Handled();
                    }))
            ]
        ];
}

TSharedRef<SWidget> MakeContextHint(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return SNew(SBox).WidthOverride(248.f)
        .Visibility_Lambda([Field]
        {
            return Field.IsValid() && RegimentOfficerSettings().ShowContextHints() &&
                !(IsArmyOfficer(Field) && Field->OfficerCommandsOpen()) &&
                !OfficerState(Field).bPlanning && OfficerState(Field).ContextHint != ERegimentContextHint::None
                ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SBorder).BorderImage(&Panel).Padding(FMargin(12, 10))
            .Visibility(EVisibility::SelfHitTestInvisible)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text(LOCTEXT("ContextHintTitle", "ПОДСКАЗКА")).ColorAndOpacity(Brass)
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 10)).Visibility(EVisibility::HitTestInvisible)
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 8)
                [
                    SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Ink)
                    .Text_Lambda([Field]
                    {
                        const auto& Officer = OfficerState(Field);
                        switch (Officer.ContextHint)
                        {
                        case ERegimentContextHint::Maneuver:
                            return LOCTEXT("ContextHintManeuver", "Полк стоит. Нажмите M, затем укажите новую позицию на земле.");
                        case ERegimentContextHint::Enemy:
                            return LOCTEXT("ContextHintEnemy", "Впереди противник. В панели приказов (Tab) нажмите 4 и щёлкните по полку противника.");
                        case ERegimentContextHint::OutsideSignal:
                            return Officer.SignalWarning;
                        default:
                            return FText::GetEmpty();
                        }
                    })
                ]
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
                [
                    MakeControl(LOCTEXT("DismissContextHints", "Больше не показывать"),
                        LOCTEXT("DismissContextHintsHelp", "Подсказки можно вернуть в настройках."), 188.f,
                        FSlateColor(ControlTint), FOnClicked::CreateLambda([]
                        {
                            RegimentOfficerSettings().SetShowContextHints(false);
                            SaveRegimentOfficerSettings();
                            return FReply::Handled();
                        }))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
                [
                    SNew(STextBlock).Text(LOCTEXT("ContextHintCursor", "Tab открывает курсор"))
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", 11)).ColorAndOpacity(Muted)
                    .Visibility_Lambda([Field]
                    {
                        return Field.IsValid() && !Field->OfficerCommandsOpen()
                            ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                    })
                ]
            ]
        ];
}

class SRegimentMissionMarker final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SRegimentMissionMarker) {}
        SLATE_ARGUMENT(TWeakObjectPtr<ARegimentBattleField>, Field)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Field = Args._Field;
        SetVisibility(EVisibility::HitTestInvisible);
        ForceVolatile(true);
    }

    FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Elements,
        int32 Layer, const FWidgetStyle&, bool) const override
    {
        FVector Center;
        TArray<FVector> Outline;
        FLinearColor Tint;
        const auto* Battle = Field.Get();
        if (!Battle || !Battle->GetMissionMarker(Center, Outline, Tint))
            return Layer;
        const auto* World = Battle->GetWorld();
        const auto* Controller = World ? World->GetFirstPlayerController() : nullptr;
        if (!Controller)
            return Layer;
        int32 Width = 0, Height = 0;
        Controller->GetViewportSize(Width, Height);
        if (Width <= 0 || Height <= 0)
            return Layer;

        const FVector2D Scale = Geometry.GetLocalSize() / FVector2D(Width, Height);
        const auto Project = [&](FVector Point, FVector2D& Projected)
        {
            if (!Controller->ProjectWorldLocationToScreen(Point, Projected, true) || Projected.ContainsNaN())
                return false;
            Projected *= Scale;
            return true;
        };
        const auto Stroke = [&](const TArray<FVector2D>& Points, float Weight)
        {
            FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), Points,
                ESlateDrawEffect::None, FLinearColor(.04f, .027f, .013f, .9f), true, Weight + 2.f);
            FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(), Points,
                ESlateDrawEffect::None, Tint, true, Weight);
        };

        TArray<FVector2D> Ring;
        Ring.Reserve(Outline.Num());
        for (const auto& Point : Outline)
        {
            FVector2D Projected;
            if (Project(Point, Projected))
                Ring.Add(Projected);
            else
            {
                if (Ring.Num() > 1)
                    Stroke(Ring, 2.f);
                Ring.Reset();
            }
        }
        if (Ring.Num() > 1)
            Stroke(Ring, 2.f);

        FVector2D Pin;
        if (Project(Center + FVector(0, 0, 180), Pin))
        {
            constexpr double R = 7.0;
            Stroke({ Pin + FVector2D(0, -R), Pin + FVector2D(R, 0), Pin + FVector2D(0, R),
                Pin + FVector2D(-R, 0), Pin + FVector2D(0, -R) }, 2.f);
        }
        return Layer + 1;
    }

private:
    TWeakObjectPtr<ARegimentBattleField> Field;
};

TSharedRef<SWidget> MakeMissionCard(TWeakObjectPtr<ARegimentBattleField> Field, bool bCentral = false)
{
    return SNew(SBox).WidthOverride_Lambda([Field,bCentral]
        {
            return FOptionalSize(bCentral && RegimentOfficerDisplay::GetMode(Field.Get()) != RegimentOfficerLayout::Mode::Hidden
                ? 510.f : bCentral ? 384.f : 500.f);
        })
        .Visibility_Lambda([Field, bCentral]
        {
            const auto* Battle = Field.Get();
            return Battle && UsesCentralMissionCard(Field) == bCentral &&
                (!Battle->GetMissionName().IsEmpty() || !Battle->GetMissionObjectiveText().IsEmpty())
                ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
        })
        [
            SNew(SBorder)
            .BorderImage(&Panel)
            .Padding(FMargin(11, 9))
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text_Lambda([Field]
                    {
                        const auto* Battle = Field.Get();
                        return Battle ? Battle->GetMissionName() : FText::GetEmpty();
                    })
                    .AutoWrapText(true).ColorAndOpacity(Brass)
                    .Font(RegimentOfficerDisplay::Heading(19))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
                [
                    SNew(STextBlock)
                    .Visibility_Lambda([Field]
                    {
                        return Field.IsValid() && !Field->GetMissionObjectiveText().IsEmpty()
                            ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                    })
                    .Text_Lambda([Field]
                    {
                        const auto* Battle = Field.Get();
                        return Battle ? Battle->GetMissionObjectiveText() : FText::GetEmpty();
                    })
                    .AutoWrapText(true).ColorAndOpacity(Ink)
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
                [
                    SNew(STextBlock)
                    .Visibility_Lambda([Field]
                    {
                        const auto* Battle = Field.Get();
                        return Battle && (!OfficerState(Field).bActive || Battle->OfficerCommandsOpen()) &&
                            !Battle->GetMissionReport().IsEmpty()
                            ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                    })
                    .Text_Lambda([Field]
                    {
                        const auto* Battle = Field.Get();
                        return Battle ? Battle->GetMissionReport() : FText::GetEmpty();
                    })
                    .AutoWrapText(true).ColorAndOpacity(Muted)
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
                ]
            ]
        ];
}

TSharedRef<SWidget> MakeBattleScore(TWeakObjectPtr<ARegimentBattleField> Field)
{
    return SNew(SBorder)
        .Visibility(EVisibility::HitTestInvisible)
        .BorderImage(&Panel)
        .Padding(FMargin(12, 8))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth()[MakeRegimentPanel(Field, true)]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                SNew(SBox).WidthOverride(124.f)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(STextBlock)
                        .ColorAndOpacity(Brass)
                        .Font(RegimentOfficerDisplay::Heading(25))
                        .Text_Lambda([Field]
                        {
                            const auto* Battle = Field.Get();
                            const uint64 Seconds = Battle ? Battle->GetHudState().ElapsedSeconds : 0;
                            return FText::AsCultureInvariant(FString::Printf(TEXT("%02llu:%02llu"),
                                static_cast<unsigned long long>(Seconds / 60),
                                static_cast<unsigned long long>(Seconds % 60)));
                        })
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 3, 0, 0)
                    [
                        SNew(STextBlock)
                        .ColorAndOpacity(Muted)
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
                        .Text_Lambda([Field] { return StatusText(Field.Get()); })
                        .AutoWrapText(true).Justification(ETextJustify::Center)
                    ]
                ]
            ]
            + SHorizontalBox::Slot().AutoWidth()[MakeRegimentPanel(Field, false)]
        ];
}

}

void SRegimentBattleHud::Construct(const FArguments& InArgs)
{
    const TWeakObjectPtr<ARegimentBattleField> Field(InArgs._Field);
    TacticalDraftActions = MakeTacticalDraftActions(Field);
    const TWeakObjectPtr<UWorld> World(Field.IsValid() ? Field->GetWorld() : nullptr);
    TSharedPtr<SButton> CancelDefeatButton;
    const auto DefeatConfirmation = MakeDefeatConfirmation(Field, CancelDefeatButton);
    SetVisibility(EVisibility::SelfHitTestInvisible);

    ChildSlot
    [
        SNew(SOverlay)
        .Visibility(EVisibility::SelfHitTestInvisible)
        + SOverlay::Slot()
        [
        SNew(SOverlay)
        .Visibility_Lambda([Field]
        {
            return Field.IsValid() && Field->IsChoosingOfficer() ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;
        })
        .IsEnabled_Lambda([Field] { return !Field.IsValid() || !Field->IsConfirmingDefeat(); })
        + SOverlay::Slot()
        [
            SNew(SRegimentFieldOverlay).Owner(InArgs._Field)
            .Lines([Field]
            {
                return Field.IsValid() ? Field->GetFieldLines() : TConstArrayView<FRegimentFieldLine>();
            })
            .Cards([Field]
            {
                return Field.IsValid() ? Field->GetRegimentCards() : TConstArrayView<FRegimentFieldCard>();
            })
        ]
        + SOverlay::Slot()
        [
            SNew(SRegimentMissionMarker).Field(Field)
        ]
        + SOverlay::Slot()
        [
            SNew(SRegimentNoticeLayer).Field(InArgs._Field)
        ]
        + SOverlay::Slot()
        [
            SNew(SRegimentCommandPanel).Field(InArgs._Field).RightInset(TacticalDockWidth + 30.f)
            .TopInset_Lambda([this, Field]
            {
                if (!ShowTacticalDock(Field) || !ReadBattleCrisis(Field))
                    return 60.f;
                const float CardHeight = CrisisCard ? float(CrisisCard->GetDesiredSize().Y) : 0.f;
                return CrisisCardTop + FMath::Max(150.f, CardHeight) + 8.f;
            })
        ]
        + SOverlay::Slot().VAlign(VAlign_Top).HAlign(HAlign_Center).Padding(TAttribute<FMargin>::CreateLambda([Field]
        {
            return FMargin(18, 24, ShowTacticalDock(Field) ? TacticalDockWidth + 18.f : 18.f, 0);
        }))
        [
            MakeIncomingOrder(Field)
        ]
        + SOverlay::Slot().VAlign(VAlign_Top).Padding(TAttribute<FMargin>::CreateLambda([Field]
        {
            return FMargin(18, 14, ShowTacticalDock(Field) ? TacticalDockWidth + 30.f : 18.f, 0);
        }))
        [
            SNew(SHorizontalBox).Visibility(EVisibility::SelfHitTestInvisible)
            + SHorizontalBox::Slot().FillWidth(.56f).HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(0, 0, 8, 0)
            [
                SNew(SScaleBox).Stretch(EStretch::ScaleToFitX).StretchDirection(EStretchDirection::DownOnly)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
                    [
                        SNew(SOverlay)
                        + SOverlay::Slot()
                        [
                            SNew(SBox).Visibility_Lambda([Field] { return RegimentOfficerDisplay::GetMode(Field.Get()) == RegimentOfficerLayout::Mode::Hidden
                                ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
                            [MakeBattleScore(Field)]
                        ]
                        + SOverlay::Slot()
                        [
                            SNew(SBorder).BorderImage(&Panel).Padding(FMargin(12,5))
                            .Visibility_Lambda([Field] { return RegimentOfficerDisplay::GetMode(Field.Get()) != RegimentOfficerLayout::Mode::Hidden
                                ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
                            [
                                SNew(STextBlock).Font(RegimentOfficerDisplay::Heading(16)).ColorAndOpacity(Ink)
                                .Text_Lambda([Field]
                                {
                                    if (!Field.IsValid()) return FText::GetEmpty();
                                    const auto& S = Field->GetHudState();
                                    const FText Time = FText::AsCultureInvariant(FString::Printf(TEXT("%02llu:%02llu"),
                                        static_cast<unsigned long long>(S.ElapsedSeconds / 60), static_cast<unsigned long long>(S.ElapsedSeconds % 60)));
                                    const auto ShortSide = [](const FText& Side, const FText& Fallback)
                                    {
                                        const FString Label = Side.ToString();
                                        return Label.IsEmpty() || Label.Len() > 13 ? Fallback : Side;
                                    };
                                    const auto BlueSide = ShortSide(S.BlueFaction, LOCTEXT("BlueSide","Синие"));
                                    const auto OrangeSide = ShortSide(S.OrangeFaction, LOCTEXT("OrangeSide","Оранжевые"));
                                    return FText::AsCultureInvariant(FString::Printf(TEXT("%s  |  %s %d  ·  %s %d"),
                                        *Time.ToString(), *BlueSide.ToString(), int32(S.BlueAlive),
                                        *OrangeSide.ToString(), int32(S.OrangeAlive)));
                                })
                            ]
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 7, 0, 0)
                    [
                        MakeMissionCard(Field)
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 8, 0, 0)
                    [
                        MakeTimeMageHud(Field)
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 8, 0, 0)
                    [
                        MakeDragonHud(Field)
                    ]
                ]
            ]
            + SHorizontalBox::Slot().FillWidth(.65f).HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(6, 0)
            [
                SNew(SScaleBox).Stretch(EStretch::ScaleToFitX).StretchDirection(EStretchDirection::DownOnly)
                .Visibility_Lambda([Field]
                {
                    return UsesCentralMissionCard(Field) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                })
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        MakeMissionCard(Field, true)
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 5, 0, 0)
                    [
                        MakeIncomingOrder(Field, true)
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 5, 0, 0)
                    [
                        MakeMagicCastResult(Field, true)
                    ]
                ]
            ]
            // Leave room for both columns of the staff sheet, including the dispatch below the mission.
            + SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([Field]
            {
                return Field.IsValid() && Field->OfficerCommandsOpen() && OfficerState(Field).CommandTier >= 2
                    ? .84f : .44f;
            })).HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(8, 0, 0, 0)
            [
                SNew(SScaleBox).Stretch(EStretch::ScaleToFitX).StretchDirection(EStretchDirection::DownOnly)
                .Visibility(EVisibility::SelfHitTestInvisible)
                [
                    SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
                    + SOverlay::Slot()[MakePossessionEntry(Field)]
                    + SOverlay::Slot()[MakeOfficerCommandHint(Field)]
                ]
            ]
        ]
        + SOverlay::Slot().VAlign(VAlign_Fill).HAlign(HAlign_Right).Padding(0, 10, 12, 10)
        [
            SNew(SBox)
            .Visibility_Lambda([Field]
            {
                return ShowTacticalDock(Field) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
            })
            [
                MakeBattleRegimentRoster(Field, false)
            ]
        ]
        + SOverlay::Slot().VAlign(VAlign_Center).HAlign(HAlign_Left).Padding(18, 0, 0, 0)
        [MakeContextHint(Field)]
        + SOverlay::Slot().Padding(TAttribute<FMargin>::CreateLambda([Field]
        {
            return FMargin(18, 0, ShowTacticalDock(Field) ? TacticalDockWidth + 24.f : 18.f, 0);
        }))
        [
            SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
            + SVerticalBox::Slot().FillHeight(.34f)[SNullWidget::NullWidget]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[MakeCenterOrderMessage(Field)]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 4, 0, 0)[TacticalDraftActions.ToSharedRef()]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
            [
                SNew(SBox).MaxDesiredWidth(440.f)[MakeVoiceOrderCue(Field, false)]
            ]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
            [
                SNew(SBox).MaxDesiredWidth(480.f)
                .Visibility_Lambda([Field]
                {
                    return Field.IsValid() && !Field->GetHeroNotice().IsEmpty()
                        ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                })
                [
                    SNew(SBorder).BorderImage(&Panel).Padding(FMargin(9, 5))
                    [
                        SNew(STextBlock)
                        .Text_Lambda([Field] { return Field.IsValid() ? Field->GetHeroNotice() : FText::GetEmpty(); })
                        .Justification(ETextJustify::Center).AutoWrapText(true)
                        .ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                    ]
                ]
            ]
            + SVerticalBox::Slot().FillHeight(.66f)[SNullWidget::NullWidget]
        ]
        + SOverlay::Slot().Padding(TAttribute<FMargin>::CreateLambda([Field]
        {
            return FMargin(18, ReadBattleCrisis(Field) ? CrisisCardTop : 82.f,
                ShowTacticalDock(Field) ? TacticalDockWidth + 24.f : 18.f,
                (ShowPlaybackControls(Field) ? BottomControlsHeight : 18.f) + RegimentOfficerDisplay::Height(Field.Get()));
        }))
        [
            SNew(SHorizontalBox)
            .Visibility(EVisibility::SelfHitTestInvisible)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(TAttribute<FMargin>::CreateLambda([Field]
            {
                const auto& State = OfficerState(Field);
                const float Top = State.bActive && State.bMage && !State.bTimeSpellBook ? 122.f : 82.f;
                return FMargin(0, Top - (ReadBattleCrisis(Field) ? CrisisCardTop : 82.f), 8.f, 0);
            }))
            [
                SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
                + SVerticalBox::Slot().FillHeight(1.f).HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(0, 0, 0, 6)
                [
                    MakeOfficerCommandSheet(Field, true)
                ]
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 0, 0, 4)[MakeArmyFieldOrders(Field)]
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 0, 0, 5)[MakeMageHud(Field)]
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 0, 0, 5)[MakeSkiffAltitudeControls(Field)]
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
                [
                    SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
                    + SOverlay::Slot()[MakeCompactOfficerHud(Field)]
                    + SOverlay::Slot()
                    [
                        SNew(SVerticalBox)
                        .Visibility_Lambda([Field] { return RegimentOfficerDisplay::GetMode(Field.Get()) == RegimentOfficerLayout::Mode::Field
                            ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
                        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
                        [
                            SNew(SBox).MaxDesiredWidth(420.f)
                            .Visibility_Lambda([Field]
                            {
                                const auto& State = OfficerState(Field);
                                return !State.bPlanning && !State.ChargeActivity.IsEmpty()
                                    ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                            })
                            [
                                SNew(SBorder).BorderImage(&ActionMessage).Padding(FMargin(13, 8))
                                [
                                    SNew(STextBlock).Text_Lambda([Field] { return OfficerState(Field).ChargeActivity; })
                                    .AutoWrapText(true).ColorAndOpacity(Brass).Font(FCoreStyle::GetDefaultFontStyle("Bold", 17))
                                ]
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 4, 0, 0)
                        [
                            SNew(SBox).MaxDesiredWidth(420.f)[MakeOfficerOrderFeedback(Field, false)]
                        ]
                    ]
                    + SOverlay::Slot()[MakePendingOfficerHud(Field)]
                ]
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(8, 0, 0, 0)
            [
                SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 0, 0, 4)
                [
                    MakeBattleCrisisCard(Field, CrisisCard)
                ]
                + SVerticalBox::Slot().FillHeight(1.f).HAlign(HAlign_Right).VAlign(VAlign_Top)
                [
                    MakeOfficerCommandSheet(Field, false)
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SScaleBox).Stretch(EStretch::ScaleToFitX).StretchDirection(EStretchDirection::DownOnly)
                    .HAlign(HAlign_Right).VAlign(VAlign_Bottom).Visibility(EVisibility::SelfHitTestInvisible)
                    [
                        SNew(SVerticalBox).Visibility(EVisibility::SelfHitTestInvisible)
                        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 0, 0, 6)[MakeMagicManaPool(Field)]
                        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)[MakeOfficerCombatHints(Field)]
                    ]
                ]
            ]
        ]
        + SOverlay::Slot()
        [
            SNew(SRegimentOfficerContactMarker).Field(Field)
        ]
        + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
        [
            MakeOfficerCombatReticle(Field)
        ]
        + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0, 100, 0, 0)
        [
            MakeStandardPickup(Field)
        ]
        + SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Bottom).Padding(TAttribute<FMargin>::CreateLambda([Field]
        {
            return FMargin(12, 0, ShowTacticalDock(Field) ? TacticalDockWidth + 24.f : 12.f, 14);
        }))
        [
            SNew(SVerticalBox)
            .Visibility(EVisibility::SelfHitTestInvisible)
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(SBox)
                .HeightOverride_Lambda([Field] { return FOptionalSize(RegimentOfficerDisplay::Height(Field.Get())); })
                .Visibility_Lambda([Field]
                {
                    return RegimentOfficerDisplay::GetMode(Field.Get()) == RegimentOfficerLayout::Mode::Hidden
                        ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;
                })
                [
                    SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
                    + SOverlay::Slot()[SNew(SRegimentOfficerDisplay).Field(Field)]
                    + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(6,0)
                    [
                        SNew(SRegimentCommanderAvatar).Size(58.f)
                        .Visibility_Lambda([Field] { return Field.IsValid() && Field->OfficerCommandsOpen()
                            ? EVisibility::Visible : EVisibility::HitTestInvisible; })
                        .ToolTipText_Lambda([Field] { return OfficerState(Field).PresenceDetails; })
                        .Portrait_Lambda([Field] { return OfficerState(Field).Portrait; })
                        .Rank_Lambda([Field] { return OfficerState(Field).RankIcon; })
                    ]
                    + SOverlay::Slot().VAlign(VAlign_Bottom)
                    [
                        SNew(SHorizontalBox)
                        .Visibility_Lambda([Field] { return RegimentOfficerDisplay::GetMode(Field.Get()) == RegimentOfficerLayout::Mode::Field &&
                            !OfficerState(Field).bPlanning ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
                        + SHorizontalBox::Slot().FillWidth(.7f)[SNullWidget::NullWidget]
                        + SHorizontalBox::Slot().FillWidth(.3f).HAlign(HAlign_Left).Padding(14,0,0,7)
                        [
                            MakeControl(LOCTEXT("StaffAllOrders", "Tab · Все приказы"),
                                LOCTEXT("StaffOrdersHelp", "Открыть штаб и отдать приказ"), 178.f,
                                FSlateColor(ControlTint), FOnClicked::CreateLambda([Field]
                                {
                                    if (Field.IsValid()) Field->ToggleOfficerCommands();
                                    return FReply::Handled();
                                }))
                        ]
                    ]
                ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
            [
                SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
                .Visibility_Lambda([Field]
                {
                    return ShowPlaybackControls(Field) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
                })
                [
                    SNew(SBorder)
                    .BorderImage(&Panel)
                    .Visibility(EVisibility::SelfHitTestInvisible)
                    .Padding(FMargin(8.f))
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 10, 0)
                        [
                            MakeControl(TAttribute<FText>::CreateLambda([Field]
                            {
                                const auto* Battle = Field.Get();
                                return Battle && Battle->IsBattlePaused()
                                    ? LOCTEXT("ResumeAction", "Продолжить") : LOCTEXT("PauseAction", "Пауза");
                            }), LOCTEXT("PauseHelp", "Остановить или продолжить бой"), 148.f, FSlateColor(SelectedTint),
                            FOnClicked::CreateLambda([Field]
                            {
                                if (auto* Battle = Field.Get())
                                {
                                    Battle->ToggleBattlePause();
                                    PlayMenuSound(Battle->GetWorld(), EMenuSound::Click);
                                }
                                return FReply::Handled();
                            }), TAttribute<bool>::CreateLambda([Field]
                            {
                                const auto* Battle = Field.Get();
                                return Battle && (Battle->GetHudState().Status == ERegimentBattleStatus::Running ||
                                                  Battle->GetHudState().Status == ERegimentBattleStatus::FormingUp);
                            }))
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(2, 0, 12, 0).VAlign(VAlign_Center)
                        [
                            SNew(STextBlock).Text(LOCTEXT("BattleSpeed", "Темп"))
                            .ColorAndOpacity(Brass).Font(RegimentOfficerDisplay::Heading(18))
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 3, 0)
                        [
                            MakeSpeedControl(Field, ERegimentBattleSpeed::Half, LOCTEXT("Half", "×0,5"),
                                LOCTEXT("HalfHelp", "Половинная скорость"))
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 3, 0)
                        [
                            MakeSpeedControl(Field, ERegimentBattleSpeed::Normal, LOCTEXT("Normal", "×1"),
                                LOCTEXT("NormalHelp", "Обычная скорость"))
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 10, 0)
                        [
                            MakeSpeedControl(Field, ERegimentBattleSpeed::Double, LOCTEXT("Double", "×2"),
                                LOCTEXT("DoubleHelp", "Двойная скорость"))
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 10, 0)
                        [
                            MakeControl(TAttribute<FText>::CreateLambda([]
                            {
                                return RegimentOfficerSettings().StationaryThreatFacing()
                                    ? LOCTEXT("ThreatFacingOn", "Автоповорот: вкл.")
                                    : LOCTEXT("ThreatFacingOff", "Автоповорот: выкл.");
                            }), LOCTEXT("ThreatFacingHelp", "Стоящие полки поворачиваются к близкой видимой угрозе."),
                                226.f, FSlateColor(ControlTint), FOnClicked::CreateLambda([Field]
                            {
                                if (auto* Battle = Field.Get())
                                {
                                    Battle->SetStationaryThreatFacing(!RegimentOfficerSettings().StationaryThreatFacing());
                                    PlayMenuSound(Battle->GetWorld(), EMenuSound::Click);
                                }
                                return FReply::Handled();
                            }))
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(4, 2, 14, 2)
                        [
                            SNew(SSeparator).Orientation(Orient_Vertical).Thickness(1.f).ColorAndOpacity(OfficerEdge)
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                        [
                            MakeControl(LOCTEXT("Restart", "Сначала"), LOCTEXT("RestartHelp", "Вернуть полки на исходные позиции боя"),
                                124.f, FSlateColor(ControlTint), FOnClicked::CreateLambda([Field]
                                {
                                    if (auto* Battle = Field.Get())
                                    {
                                        PlayMenuSound(Battle->GetWorld(), EMenuSound::Confirm);
                                        Battle->RequestBattleRestart();
                                    }
                                    return FReply::Handled();
                                }))
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                        [
                            SNew(SButton).ButtonStyle(&ControlStyle()).ButtonColorAndOpacity(FLinearColor(FColor(89, 49, 39)))
                            .ToolTipText(LOCTEXT("EndBattleTip", "Открыть подтверждение сдачи."))
                            .ContentPadding(FMargin(12, 4)).HAlign(HAlign_Center).VAlign(VAlign_Center)
                            .Visibility_Lambda([Field] { return Field.IsValid() && Field->CanRequestDefeat()
                                ? EVisibility::Visible : EVisibility::Collapsed; })
                            .OnClicked_Lambda([Field, CancelDefeatButton]
                            {
                                if (auto* Battle = Field.Get()) Battle->RequestDefeat();
                                return FReply::Handled().SetUserFocus(CancelDefeatButton.ToSharedRef());
                            })
                            [
                                SNew(STextBlock).Text(LOCTEXT("EndBattle", "Завершить бой"))
                                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 14)).ColorAndOpacity(Ink)
                            ]
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                        [
                            SNew(SBox)
                            .Visibility_Lambda([Field]
                            {
                                const auto* Battle = Field.Get();
                                return Battle && Battle->HasMissionReserve()
                                    ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
                            })
                            [
                                MakeControl(LOCTEXT("ReleaseReserve", "Ввести резерв"),
                                    LOCTEXT("ReleaseReserveHelp", "Отдать приказ второму полку на вступление в бой"),
                                    152.f, FSlateColor(SelectedTint), FOnClicked::CreateLambda([Field]
                                    {
                                        if (auto* Battle = Field.Get())
                                            Battle->IntroduceReserve();
                                        return FReply::Handled();
                                    }), TAttribute<bool>::CreateLambda([Field]
                                    {
                                        const auto* Battle = Field.Get();
                                        return Battle && Battle->CanIntroduceReserve();
                                    }))
                            ]
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                        [
                            SNew(SBox)
                            .Visibility_Lambda([Field]
                            {
                                const auto* Battle = Field.Get();
                                return Battle && Battle->CanReturnToMissionSetup()
                                    ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
                            })
                            [
                                MakeControl(LOCTEXT("MissionSetup", "К сценарию"),
                                    LOCTEXT("MissionSetupHelp", "Вернуться к выбору и настройке пресета"),
                                    136.f, FSlateColor(ControlTint), FOnClicked::CreateLambda([Field]
                                    {
                                        if (auto* Battle = Field.Get())
                                        {
                                            PlayMenuSound(Battle->GetWorld(), EMenuSound::Back);
                                            Battle->RequestMissionSetup();
                                        }
                                        return FReply::Handled();
                                    }))
                            ]
                        ]
                        + SHorizontalBox::Slot().AutoWidth()
                        [
                            SNew(SBox).HeightOverride(40.f)
                            [RegimentAudioSettings::MakeSettingsButton(World, &ControlStyle(), ControlTint, true, Field)]
                        ]
                    ]
                ]
            ]
        ]
        + SOverlay::Slot()[SNew(SRegimentMagicCooldownOverlay).Field(Field)]
        + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(12, 108, 12, 0)
        [
            MakeMagicCastResult(Field)
        ]
        + SOverlay::Slot()[MakeMagicAimOverlay(Field)]
        ]
        + SOverlay::Slot()[SNew(SRegimentOfficerPicker).Field(Field)]
        + SOverlay::Slot()[DefeatConfirmation]
    ];
}

bool SRegimentBattleHud::IsPointerOverTacticalDraftActions() const
{
    return TacticalDraftActions && FSlateApplication::IsInitialized() &&
        TacticalDraftActions->GetVisibility().IsVisible() &&
        TacticalDraftActions->GetCachedGeometry().IsUnderLocation(FSlateApplication::Get().GetCursorPos());
}

bool SRegimentBattleHud::IsPointerOverBattleCrisis() const
{
    return CrisisCard && FSlateApplication::IsInitialized() &&
        CrisisCard->GetVisibility() == EVisibility::Visible &&
        CrisisCard->GetCachedGeometry().IsUnderLocation(FSlateApplication::Get().GetCursorPos());
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBerserkerHudTest, "RegimentBattle.Presentation.PersonalCombat.BerserkerHud",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBerserkerHudTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("HUD fixture world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Field = World->SpawnActor<ARegimentBattleField>();
    if (!TestNotNull(TEXT("HUD fixture battlefield"), Field))
        return false;
    auto& State = const_cast<FRegimentOfficerHudState&>(Field->GetOfficerControlState());
    State.bActive = true;
    const auto Compact = MakeCompactOfficerHud(Field);
    const auto CheckHud = [&](ERegimentFollowMode Follow, bool bCompact)
    {
        State.Order.FollowMode = Follow;
        Compact->UpdateAllAttributes();
        TestEqual(TEXT("The F interaction HUD follows the current possession"), Compact->GetVisibility().IsVisible(), bCompact);
        TestEqual(TEXT("Only one lower HUD is visible"), RegimentOfficerDisplay::Height(Field) > 0.f, !bCompact);
    };
    CheckHud(ERegimentFollowMode::JoinInfantry, true);
    CheckHud(ERegimentFollowMode::LeaveInfantry, true);
    CheckHud(ERegimentFollowMode::OfficerInFront, false);
    CheckHud(ERegimentFollowMode::OfficerAtRear, false);
    CheckHud(ERegimentFollowMode::None, false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOfficerGuardHudTest, "RegimentBattle.Presentation.PersonalCombat.GuardHud",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOfficerGuardHudTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("HUD fixture world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Officer = World->SpawnActor<ARegimentBattleField>();
    if (!TestNotNull(TEXT("HUD fixture battlefield"), Officer))
        return false;
    auto& State = const_cast<FRegimentOfficerHudState&>(Officer->GetOfficerControlState());
    State.bActive = true;
    State.bAttackReady = true;
    State.PersonalCombat.bEligible = true;
    State.PersonalCombat.Counter = .5f;
    State.PersonalCombat.bGuardRepress = true;
    State.PersonalCombat.ParryWait = .2f;

    const FVector2D DockSize(640., 128.);
    const auto FindLabel = [&](const auto& Find, const FArrangedWidget& Widget, const FString& Caption) -> TOptional<FSlateRect>
    {
        if (Widget.Widget->GetType() == FName(TEXT("STextBlock")) &&
            StaticCastSharedRef<STextBlock>(Widget.Widget)->GetText().ToString().Contains(Caption, ESearchCase::CaseSensitive))
        {
            const auto Bounds = Widget.Geometry.GetLayoutBoundingRect();
            const auto Desired = Widget.Widget->GetDesiredSize();
            TestTrue(TEXT("The text is measured at full size and fits in the officer HUD dock"),
                Desired.X > 0. && Desired.Y > 0. && Bounds.Right - Bounds.Left >= Desired.X - .01 &&
                Bounds.Bottom - Bounds.Top >= Desired.Y - .01 && Bounds.Left >= 0. && Bounds.Right <= DockSize.X &&
                Bounds.Top >= 0. && Bounds.Bottom <= DockSize.Y);
            return Bounds;
        }
        FArrangedChildren Children(EVisibility::Visible);
        Widget.Widget->ArrangeChildren(Widget.Geometry, Children);
        for (int32 Index = 0; Index < Children.Num(); ++Index)
            if (const auto Found = Find(Find, Children[Index], Caption))
                return Found;
        return {};
    };
    const auto Arrange = [&]
    {
        const auto Hints = MakeOfficerCombatHints(Officer);
        Hints->SlatePrepass(1.f);
        TestTrue(TEXT("The active officer can see personal combat prompts"), Hints->GetVisibility().IsVisible());
        return FArrangedWidget(Hints, FGeometry::MakeRoot(DockSize, FSlateLayoutTransform()));
    };
    const auto Consumed = Arrange();
    const auto Counter = FindLabel(FindLabel, Consumed, LOCTEXT("PersonalCounterHint", "Ответьте ударом").ToString());
    const auto Repress = FindLabel(FindLabel, Consumed, LOCTEXT("PersonalGuardRepress", "Отпустите и нажмите снова").ToString());
    TestTrue(TEXT("Counter and new guard press prompts appear together on the same row without overlapping"),
        Counter && Repress && Counter->Right <= Repress->Left && Counter->Top < Repress->Bottom && Repress->Top < Counter->Bottom);

    State.bAttackReady = false;
    State.bParryActive = true;
    State.PersonalCombat = {};
    State.PersonalCombat.bEligible = true;
    TestTrue(TEXT("Regular protection is explicitly shown"),
        FindLabel(FindLabel, Arrange(), LOCTEXT("PersonalGuardActive", "В защите").ToString()).IsSet());
    State.PersonalCombat.bPerfectGuard = true;
    TestTrue(TEXT("The ideal parry window has its own visible prompt"),
        FindLabel(FindLabel, Arrange(), LOCTEXT("PersonalGuardPerfectWindow", "Окно точного парирования").ToString()).IsSet());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSoulLanternHudTest, "Regiment.Battle.Magic.SoulLanternHud",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSoulLanternHudTest::RunTest(const FString& Parameters)
{
    FRegimentFieldCard Card;
    Card.Mana = 20;
    Card.ManaCap = 35;
    Card.LanternMana = Card.LanternManaCap = 5;
    const auto Full = ManaReserveText(Card).ToString();
    TestTrue(TEXT("The map card shows the total and the five charged lanterns"),
        Full.Contains(TEXT("20/35")) && Full.Contains(TEXT("5/5")));
    Card.Mana = 15;
    Card.LanternMana = 0;
    TestTrue(TEXT("The map card retains the lantern row when all charges were spent"),
        ManaReserveText(Card).ToString().Contains(TEXT("0/5")));
    TestTrue(TEXT("A single member's mana panel shows one lantern"),
        LanternReserveText(1, 1).ToString().Contains(TEXT("1/1")));
    TestTrue(TEXT("Other schools have no lantern row"), LanternReserveText(0, 0).IsEmpty());
    Card.bShaman = true;
    Card.Mana = 6;
    const auto ShamanReserve = ManaReserveText(Card).ToString();
    TestTrue(TEXT("A totem shaman's card shows current personal mana without a capacity"),
        ShamanReserve.Contains(TEXT("6")) && !ShamanReserve.Contains(TEXT("/")));
    return true;
}
#endif

#undef LOCTEXT_NAMESPACE
