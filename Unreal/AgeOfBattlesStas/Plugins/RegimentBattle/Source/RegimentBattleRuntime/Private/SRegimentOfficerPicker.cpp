#include "SRegimentOfficerPicker.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "RegimentBattleField.h"
#include "SRegimentCommanderAvatar.h"
#include "SRegimentCommanderTraits.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RegimentOfficerPicker"

namespace
{
const FLinearColor PickerGold(FColor::FromHex(TEXT("E7BF82")));
const FLinearColor PickerInk(FColor::FromHex(TEXT("F6F0E3")));
const FLinearColor PickerMuted(FColor::FromHex(TEXT("B9C9D3")));
const FLinearColor PickerSteel(FColor::FromHex(TEXT("253544")));
const FLinearColor PickerSelected(FColor::FromHex(TEXT("4C4230")));
const FLinearColor PickerDarkInk(FColor::FromHex(TEXT("211810")));
const FLinearColor PickerEdge(FColor::FromHex(TEXT("806A49")));
const FSlateRoundedBoxBrush PickerPanel(FLinearColor(FColor::FromHex(TEXT("111B25FA"))), 4.f, PickerEdge, 1.f);
const FSlateRoundedBoxBrush PickerPortrait(FLinearColor(FColor::FromHex(TEXT("141D25"))), 3.f, PickerEdge, 1.f);
const FSlateRoundedBoxBrush PickerShade(FLinearColor(.015f, .024f, .036f, .26f), 0.f);

const FButtonStyle& PickerButtonStyle()
{
    static const FButtonStyle Style = FButtonStyle(FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button"))
        .SetNormal(FSlateRoundedBoxBrush(FLinearColor::White, 3.f))
        .SetHovered(FSlateRoundedBoxBrush(FLinearColor::White, 3.f, PickerGold, 1.f))
        .SetPressed(FSlateRoundedBoxBrush(FLinearColor::White, 3.f, PickerInk, 1.f))
        .SetDisabled(FSlateRoundedBoxBrush(FLinearColor(.3f, .3f, .3f), 3.f));
    return Style;
}

FText PickerTierName(int32 Tier)
{
    switch (Tier)
    {
        case 4: return LOCTEXT("PickerDragons", "Драконы");
        case 3: return LOCTEXT("PickerArmy", "Командование армией");
        case 2: return LOCTEXT("PickerGroups", "Командование группами");
        default: return LOCTEXT("PickerRegiments", "Полки и отдельные отряды");
    }
}
constexpr float BubbleWidth = 225.f;
constexpr float BubbleHeight = 42.f;
}

void SRegimentOfficerPicker::Construct(const FArguments& Args)
{
    Field = Args._Field;
    SetVisibility(TAttribute<EVisibility>::CreateLambda([this]
    {
        return Field.IsValid() && Field->IsChoosingOfficer() ? EVisibility::Visible : EVisibility::Collapsed;
    }));
    ChildSlot
    [
        SNew(SOverlay)
        + SOverlay::Slot()[SNew(SBorder).BorderImage(&PickerShade)]
        + SOverlay::Slot()[SAssignNew(Bubbles, SConstraintCanvas)]
        + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(12, 8)
        [
            SNew(SBox).WidthOverride(439.f).MaxDesiredHeight(680.f)
            [
                SNew(SBorder).BorderImage(&PickerPanel).Padding(FMargin(16, 13))
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                    [
                        SNew(STextBlock).Text(LOCTEXT("ChooseOfficer", "Выберите офицера"))
                        .ColorAndOpacity(PickerGold).Font(FCoreStyle::GetDefaultFontStyle("Bold", 23))
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 10, 0)
                        [
                            SNew(SBorder).BorderImage(&PickerPortrait).Padding(2.f)
                            [
                                SNew(SRegimentCommanderAvatar).Size(96.f)
                                .Portrait_Lambda([this]
                                {
                                    const auto* Entry = SelectedEntry();
                                    return Entry ? Entry->Portrait : TWeakObjectPtr<UTexture2D>{};
                                })
                                .Rank_Lambda([this]
                                {
                                    const auto* Entry = SelectedEntry();
                                    return Entry ? FText::FromString(Entry->RankIcon) : FText::GetEmpty();
                                })
                            ]
                        ]
                        + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                        [
                            SNew(SVerticalBox)
                            + SVerticalBox::Slot().AutoHeight()
                            [
                                SNew(STextBlock).Text_Lambda([this]
                                {
                                    const auto* Entry = SelectedEntry();
                                    return Entry ? Entry->CommanderName : FText::GetEmpty();
                                }).AutoWrapText(true)
                                .ColorAndOpacity(PickerInk).Font(FCoreStyle::GetDefaultFontStyle("Bold", 20))
                            ]
                            + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                            [
                                SNew(STextBlock).Text_Lambda([this]
                                {
                                    const auto* Entry = SelectedEntry();
                                    return Entry ? FText::Format(LOCTEXT("CommanderDuty", "{0} · {1}"),
                                        Entry->Duty, Entry->Name) : FText::GetEmpty();
                                }).AutoWrapText(true)
                                .ColorAndOpacity(PickerMuted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))
                            ]
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 2)
                    [
                        SNew(STextBlock).Text_Lambda([this]
                        {
                            const auto* Entry = SelectedEntry();
                            return Entry ? Entry->TacticalSkill : FText::GetEmpty();
                        }).ColorAndOpacity(PickerGold).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 10)
                    [
                        MakeRegimentCommanderTraits(FRegimentCommanderTraitsAttribute::CreateLambda([this]
                        {
                            const auto* Entry = SelectedEntry();
                            return Entry ? &Entry->Traits : nullptr;
                        }), 14, PickerGold, PickerInk)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                    [
                        SNew(SButton).ButtonStyle(&PickerButtonStyle()).HAlign(HAlign_Center).ContentPadding(FMargin(8, 8))
                        .ButtonColorAndOpacity(PickerGold)
                        .IsEnabled_Lambda([this] { return SelectedEntry() != nullptr; })
                        .OnClicked_Lambda([this]
                        {
                            if (auto* Battle = Field.Get())
                                Battle->ChooseOfficer(SelectedNode);
                            return FReply::Handled();
                        })
                        [
                            SNew(STextBlock).Text_Lambda([this]
                            {
                                const auto* Entry = SelectedEntry();
                                return Entry && Entry->CommandTier == 4
                                    ? LOCTEXT("PossessDragon", "Управлять драконом")
                                    : LOCTEXT("Possess", "Взять управление");
                            })
                            .ColorAndOpacity(PickerDarkInk).Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
                        ]
                    ]
                    + SVerticalBox::Slot().FillHeight(1.f)
                    [
                        SAssignNew(Roster, SScrollBox).AllowOverscroll(EAllowOverscroll::No)
                        .ScrollBarThickness(FVector2D(5, 5))
                        .ConsumeMouseWheel(EConsumeMouseWheel::Always)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
                    [
                        SNew(SButton).ButtonStyle(&PickerButtonStyle()).ButtonColorAndOpacity(PickerSteel)
                        .ContentPadding(FMargin(8, 5)).IsFocusable(false).HAlign(HAlign_Center)
                        .OnClicked_Lambda([this]
                        {
                            if (auto* Battle = Field.Get()) Battle->CloseOfficerPicker();
                            return FReply::Handled();
                        })
                        [SNew(STextBlock).Text(LOCTEXT("Cancel", "Esc · Отмена")).ColorAndOpacity(PickerInk)]
                    ]
                ]
            ]
        ]
    ];
}

TSharedRef<SWidget> SRegimentOfficerPicker::Choice(const FRegimentDecisionHudEntry& Entry, bool bCompact)
{
    const uint64 Node = Entry.Node;
    auto Row = SNew(SHorizontalBox);
    Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 7, 0)
    [
        SNew(SRegimentCommanderAvatar).Size(bCompact ? 26.f : 39.f)
        .Portrait(Entry.Portrait).Rank(FText::FromString(Entry.RankIcon))
    ];
    auto Text = SNew(SVerticalBox);
    Text->AddSlot().AutoHeight()
    [
        SNew(STextBlock).Text(Entry.CommanderName).ColorAndOpacity(PickerInk)
        .Font(FCoreStyle::GetDefaultFontStyle("Bold", bCompact ? 11 : 14))
        .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
    ];
    Text->AddSlot().AutoHeight()
    [
        SNew(STextBlock).Text(Entry.Duty).ColorAndOpacity(PickerMuted)
        .Font(FCoreStyle::GetDefaultFontStyle("Regular", bCompact ? 10 : 12))
        .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
    ];
    Row->AddSlot().FillWidth(1.f).VAlign(VAlign_Center)[Text];
    return SNew(SButton).ButtonStyle(&PickerButtonStyle()).IsFocusable(false)
        .HAlign(HAlign_Fill).ContentPadding(FMargin(6, 3))
        .ToolTipText(Entry.Name)
        .ButtonColorAndOpacity_Lambda([this, Node]
        {
            return SelectedNode == Node ? PickerSelected : PickerSteel;
        })
        .OnClicked_Lambda([this, Node]
        {
            SelectedNode = Node;
            return FReply::Handled();
        })[Row];
}

const FRegimentDecisionHudEntry* SRegimentOfficerPicker::SelectedEntry() const
{
    const auto* Battle = Field.Get();
    if (!Battle || !SelectedNode)
        return nullptr;
    for (const auto& Entry : Battle->GetDecisionEntries())
        if (Entry.Node == SelectedNode && Entry.Commander)
            return &Entry;
    return nullptr;
}

void SRegimentOfficerPicker::Rebuild(ARegimentBattleField& Battle)
{
    Bubbles->ClearChildren();
    Roster->ClearChildren();
    const uint64 Preferred = Battle.GetPreferredOfficerNode();
    SelectedNode = 0;
    for (int32 Tier = 4; Tier >= 1; --Tier)
    {
        bool bHasHeading = false;
        for (const auto& Entry : Battle.GetDecisionEntries())
        {
            if (Entry.CommandTier != Tier || !Entry.Commander || !Battle.CanPossessOfficer(Entry.Node))
                continue;
            if (!bHasHeading)
            {
                bHasHeading = true;
                Roster->AddSlot().Padding(0, 6, 4, 3)
                [
                    SNew(STextBlock).Text(PickerTierName(Tier))
                    .ColorAndOpacity(PickerGold).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                ];
            }
            const uint64 Node = Entry.Node;
            if (!SelectedNode || Node == Preferred)
                SelectedNode = Node;
            Roster->AddSlot().Padding(0, 1, 4, 1)[Choice(Entry, false)];
            Bubbles->AddSlot().Alignment(FVector2D(.5, 1))
            .Offset_Lambda([this, Node]
            {
                const auto* Pos = Positions.Find(Node);
                return Pos ? FMargin(Pos->X, Pos->Y, BubbleWidth, BubbleHeight)
                    : FMargin(-1000, -1000, BubbleWidth, BubbleHeight);
            })
            [Choice(Entry, true)];
        }
    }
    if (!SelectedNode)
    {
        Roster->AddSlot().Padding(0, 6)
        [
            SNew(STextBlock).Text(LOCTEXT("NoOfficers", "На поле нет доступных офицеров."))
            .ColorAndOpacity(PickerMuted).AutoWrapText(true)
        ];
    }
    Roster->ScrollToStart();
}

void SRegimentOfficerPicker::Tick(const FGeometry& Geometry, double Now, float Delta)
{
    SCompoundWidget::Tick(Geometry, Now, Delta);
    auto* Battle = Field.Get();
    if (!Battle || !Battle->IsChoosingOfficer()) return;
    if (Revision != Battle->GetOfficerPickerRevision())
    {
        Rebuild(*Battle);
        Revision = Battle->GetOfficerPickerRevision();
    }
    Positions.Reset();
    const auto Size = Geometry.GetLocalSize();
    for (const auto& Entry : Battle->GetDecisionEntries())
    {
        FVector2D Normalized;
        if (!Entry.Commander || !Battle->ProjectCommander(Entry.Commander, Normalized))
            continue;
        FVector2D Position = Normalized * FVector2D(Size);
        Position.X = FMath::Clamp(Position.X, double(BubbleWidth / 2), FMath::Max(double(BubbleWidth / 2), double(Size.X - BubbleWidth / 2)));
        // Stack nearby labels above their officers. The roster remains available for offscreen figures.
        bool bMoved;
        do
        {
            bMoved = false;
            for (const auto& Prior : Positions)
            {
                if (FMath::Abs(Prior.Value.X - Position.X) < BubbleWidth + 2 &&
                    FMath::Abs(Prior.Value.Y - Position.Y) < BubbleHeight + 2)
                {
                    Position.Y = Prior.Value.Y - BubbleHeight - 3;
                    bMoved = true;
                    break;
                }
            }
        } while (bMoved);
        if (Position.Y >= BubbleHeight)
            Positions.Add(Entry.Node, Position);
    }
}

#undef LOCTEXT_NAMESPACE
