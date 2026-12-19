#include "SRegimentOfficerPicker.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "RegimentBattleField.h"
#include "RegimentCommandStyle.h"
#include "SRegimentOfficerDisplay.h"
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
constexpr float PickerWidth = 532.f;
const FLinearColor PickerDarkInk(FColor::FromHex(TEXT("211810")));
const FSlateRoundedBoxBrush PickerPortrait(FLinearColor(FColor::FromHex(TEXT("141D25"))), 2.f, RegimentCommandStyle::Rule, 1.f);
const FSlateRoundedBoxBrush PickerShade(FLinearColor(.015f, .024f, .036f, .26f), 0.f);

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
constexpr float BubbleWidth = 252.f;
constexpr float BubbleHeight = 52.f;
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
            SNew(SBox).WidthOverride(PickerWidth).MaxDesiredHeight(970.f)
            [
                SNew(SBorder).BorderImage(&RegimentCommandStyle::Panel).Padding(FMargin(16, 13))
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                    [
                        SNew(STextBlock).Text(LOCTEXT("ChooseOfficer", "Выберите офицера"))
                        .ColorAndOpacity(RegimentCommandStyle::Gold).Font(RegimentOfficerDisplay::Heading(26))
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SAssignNew(ArmyCommand, SVerticalBox)
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SHorizontalBox)
                        .Visibility_Lambda([this]
                        {
                            const auto* Entry = SelectedEntry();
                            return Entry && Entry->bGeneral ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;
                        })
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
                                .ColorAndOpacity(RegimentCommandStyle::Paper).Font(RegimentOfficerDisplay::Heading(22))
                            ]
                            + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                            [
                                SNew(STextBlock).Text_Lambda([this]
                                {
                                    const auto* Entry = SelectedEntry();
                                    return Entry ? FText::Format(LOCTEXT("CommanderDuty", "{0} · {1}"),
                                        Entry->Duty, Entry->Name) : FText::GetEmpty();
                                }).AutoWrapText(true)
                                .ColorAndOpacity(RegimentCommandStyle::Subdued).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))
                            ]
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 2)
                    [
                        SNew(STextBlock).Text_Lambda([this]
                        {
                            const auto* Entry = SelectedEntry();
                            return Entry ? Entry->TacticalSkill : FText::GetEmpty();
                        }).ColorAndOpacity(RegimentCommandStyle::Gold).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 10)
                    [
                        MakeRegimentCommanderTraits(FRegimentCommanderTraitsAttribute::CreateLambda([this]
                        {
                            const auto* Entry = SelectedEntry();
                            return Entry ? &Entry->Traits : nullptr;
                        }), 14, RegimentCommandStyle::Gold, RegimentCommandStyle::Paper)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                    [
                        SNew(SButton).ButtonStyle(&RegimentCommandStyle::Button()).HAlign(HAlign_Center).ContentPadding(FMargin(8, 8))
                        .IsFocusable(false).ButtonColorAndOpacity(RegimentCommandStyle::Slate)
                        .Visibility_Lambda([this]
                        {
                            const auto* Entry = SelectedEntry();
                            return Entry && Entry->bGeneral ? EVisibility::Collapsed : EVisibility::Visible;
                        })
                        .IsEnabled_Lambda([this] { return SelectedEntry() && Field->CanPossessOfficer(SelectedNode); })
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
                            .ColorAndOpacity(RegimentCommandStyle::Paper).Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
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
                        SNew(SButton).ButtonStyle(&RegimentCommandStyle::Button()).ButtonColorAndOpacity(RegimentCommandStyle::Slate)
                        .ContentPadding(FMargin(8, 5)).IsFocusable(false).HAlign(HAlign_Center)
                        .OnClicked_Lambda([this]
                        {
                            if (auto* Battle = Field.Get()) Battle->CloseOfficerPicker();
                            return FReply::Handled();
                        })
                        [SNew(STextBlock).Text(LOCTEXT("Cancel", "Esc · Отмена")).Font(FCoreStyle::GetDefaultFontStyle("Bold", 15)).ColorAndOpacity(RegimentCommandStyle::Paper)]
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
        SNew(SRegimentCommanderAvatar).Size(bCompact ? 35.f : 46.f)
        .Portrait(Entry.Portrait).Rank(FText::FromString(Entry.RankIcon))
    ];
    auto Text = SNew(SVerticalBox);
    Text->AddSlot().AutoHeight()
    [
        SNew(STextBlock).Text(Entry.CommanderName).ColorAndOpacity(RegimentCommandStyle::Paper)
        .Font(FCoreStyle::GetDefaultFontStyle("Bold", bCompact ? 14 : 16))
        .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
    ];
    FText Assignment = Entry.Duty;
    if (!bCompact && Entry.Regiment)
    {
        FString Name = Entry.Name.ToString();
        if (const auto* Battle = Field.Get(); Battle && !Battle->GetHudState().BlueFaction.IsEmpty())
            Name.RemoveFromStart(Battle->GetHudState().BlueFaction.ToString() + TEXT(" · "));
        Assignment = FText::AsCultureInvariant(MoveTemp(Name));
    }
    else if (!bCompact)
        Assignment = FText::Format(LOCTEXT("PickerAssignment", "{0} · {1}"), Entry.Duty, Entry.Name);
    Text->AddSlot().AutoHeight()
    [
        SNew(STextBlock).Text(Assignment).ColorAndOpacity(RegimentCommandStyle::Subdued)
        .Font(FCoreStyle::GetDefaultFontStyle("Regular", bCompact ? 12 : 15))
        .AutoWrapText(!bCompact).OverflowPolicy(bCompact ? ETextOverflowPolicy::Ellipsis : ETextOverflowPolicy::Clip)
    ];
    Row->AddSlot().FillWidth(1.f).VAlign(VAlign_Center)[Text];
    return SNew(SButton).ButtonStyle(&RegimentCommandStyle::Button()).IsFocusable(false)
        .HAlign(HAlign_Fill).ContentPadding(FMargin(6, 3))
        .ToolTipText(Entry.Name)
        .ButtonColorAndOpacity_Lambda([this, Node]
        {
            return SelectedNode == Node ? RegimentCommandStyle::Highlight : RegimentCommandStyle::Slate;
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
    ArmyCommand->ClearChildren();
    const uint64 Preferred = Battle.GetPreferredOfficerNode();
    SelectedNode = 0;
    for (int32 Tier = 4; Tier >= 1; --Tier)
    {
        bool bHasHeading = false;
        for (const auto& Entry : Battle.GetDecisionEntries())
        {
            if (Entry.CommandTier != Tier || !Entry.Commander || !Battle.CanPossessOfficer(Entry.Node))
                continue;
            const uint64 Node = Entry.Node;
            const bool bArmy = Entry.bGeneral && Tier == 3;
            if (bArmy)
            {
                ArmyCommand->AddSlot().AutoHeight().Padding(0, 0, 0, 12)
                [
                    SNew(SButton).Tag(FName(TEXT("PossessArmyCommander")))
                    .ButtonStyle(&RegimentCommandStyle::Button()).IsFocusable(false)
                    .ClickMethod(EButtonClickMethod::PreciseClick)
                    .ButtonColorAndOpacity(RegimentCommandStyle::Gold)
                    .ContentPadding(FMargin(10, 7)).HAlign(HAlign_Fill)
                    .ToolTipText(LOCTEXT("TakeArmyHelp", "Сразу принять командование армией. Tab открывает штаб."))
                    .IsEnabled_Lambda([this, Node] { return Field.IsValid() && Field->CanPossessOfficer(Node); })
                    .OnClicked_Lambda([this, Node]
                    {
                        if (auto* Active = Field.Get()) Active->ChooseOfficer(Node);
                        return FReply::Handled();
                    })
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
                        [
                            SNew(SRegimentCommanderAvatar).Size(83.f).Portrait(Entry.Portrait)
                            .Rank(FText::FromString(Entry.RankIcon))
                        ]
                        + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                        [
                            SNew(SVerticalBox)
                            + SVerticalBox::Slot().AutoHeight()
                            [
                                SNew(STextBlock).Text(LOCTEXT("ArmyCommander", "Главнокомандующий"))
                                .ColorAndOpacity(PickerDarkInk).Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
                            ]
                            + SVerticalBox::Slot().AutoHeight()
                            [
                                SNew(STextBlock).Text(Entry.CommanderName).AutoWrapText(true)
                                .ColorAndOpacity(PickerDarkInk).Font(RegimentOfficerDisplay::Heading(21))
                            ]
                            + SVerticalBox::Slot().AutoHeight()
                            [
                                SNew(STextBlock).Text(Entry.Name).AutoWrapText(true)
                                .ColorAndOpacity(PickerDarkInk).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))
                            ]
                        ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(15, 0, 0, 0)
                        [
                            SNew(STextBlock).Text(LOCTEXT("TakeArmy", "Возглавить\nармию"))
                            .ColorAndOpacity(PickerDarkInk).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                        ]
                    ]
                ];
                ArmyCommand->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SButton).ButtonStyle(&RegimentCommandStyle::Button()).IsFocusable(false)
                    .ButtonColorAndOpacity(RegimentCommandStyle::Slate).HAlign(HAlign_Center)
                    .ContentPadding(FMargin(6, 4))
                    .Visibility_Lambda([this, Node] { return SelectedNode == Node ? EVisibility::Collapsed : EVisibility::Visible; })
                    .OnClicked_Lambda([this, Node] { SelectedNode = Node; return FReply::Handled(); })
                    [
                        SNew(STextBlock).Text(LOCTEXT("ViewGeneral", "Показать досье главнокомандующего"))
                        .ColorAndOpacity(RegimentCommandStyle::Paper).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))
                    ]
                ];
            }
            if (!bArmy && !bHasHeading)
            {
                bHasHeading = true;
                Roster->AddSlot().Padding(0, 6, 4, 3)
                [
                    SNew(STextBlock).Text(PickerTierName(Tier))
                    .ColorAndOpacity(RegimentCommandStyle::Gold).Font(RegimentOfficerDisplay::Heading(18))
                ];
            }
            if (!SelectedNode || Node == Preferred)
                SelectedNode = Node;
            if (!bArmy)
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
            .ColorAndOpacity(RegimentCommandStyle::Subdued).AutoWrapText(true)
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
        if (!Entry.Commander || !Battle->CanPossessOfficer(Entry.Node) || !Battle->ProjectCommander(Entry.Commander, Normalized))
            continue;
        FVector2D Position = Normalized * FVector2D(Size);
        if (Position.X < PickerWidth + 24 + BubbleWidth / 2 || Position.Y > Size.Y ||
            Position.X > Size.X - BubbleWidth / 2)
            continue;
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
