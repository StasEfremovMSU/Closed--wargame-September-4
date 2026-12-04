#include "SRegimentCommanderTraits.h"

#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
class SRegimentCommanderTraitIcon final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SRegimentCommanderTraitIcon) {}
        SLATE_ATTRIBUTE(ERegimentCommanderTraitIcon, Icon)
        SLATE_ARGUMENT(FLinearColor, Tint)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Icon = Args._Icon;
        Tint = Args._Tint;
    }

private:
    FVector2D ComputeDesiredSize(float) const override { return FVector2D(19, 19); }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
        FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool) const override
    {
        const FLinearColor Color = Tint * Style.GetColorAndOpacityTint();
        const auto Stroke = [&](std::initializer_list<FVector2D> Points)
        {
            FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(),
                TArray<FVector2D>(Points), ESlateDrawEffect::None, Color, true, 1.4f);
        };
        switch (Icon.Get(ERegimentCommanderTraitIcon::None))
        {
        case ERegimentCommanderTraitIcon::Sturdy:
            Stroke({{9, 2}, {15, 4}, {15, 9}, {13, 13}, {9, 16}, {5, 13}, {3, 9}, {3, 4}, {9, 2}});
            Stroke({{6, 9}, {8, 11}, {12, 6}});
            break;
        case ERegimentCommanderTraitIcon::Swift:
            Stroke({{3, 16}, {11, 6}});
            Stroke({{5, 13}, {4, 9}, {8, 4}, {15, 2}, {14, 8}, {10, 12}, {5, 13}});
            Stroke({{7, 11}, {11, 10}});
            break;
        case ERegimentCommanderTraitIcon::Inspiring:
            Stroke({{4, 16}, {4, 3}, {15, 3}, {12, 6}, {15, 9}, {4, 9}});
            Stroke({{1, 16}, {7, 16}});
            break;
        case ERegimentCommanderTraitIcon::Decisive:
            Stroke({{4, 15}, {14, 5}, {15, 2}, {12, 3}, {2, 13}});
            Stroke({{1, 12}, {7, 18}});
            break;
        case ERegimentCommanderTraitIcon::QuickOrders:
            Stroke({{3, 4}, {8, 9}, {3, 14}});
            Stroke({{9, 4}, {14, 9}, {9, 14}});
            break;
        case ERegimentCommanderTraitIcon::Support:
            Stroke({{3, 16}, {3, 5}, {6, 5}, {6, 8}, {8, 8}, {8, 5}, {11, 5},
                {11, 8}, {13, 8}, {13, 5}, {16, 5}, {16, 16}, {3, 16}});
            Stroke({{8, 16}, {8, 12}, {11, 12}, {11, 16}});
            break;
        case ERegimentCommanderTraitIcon::Survey:
            Stroke({{1, 9}, {5, 5}, {9, 4}, {13, 5}, {17, 9}, {13, 13}, {9, 14}, {5, 13}, {1, 9}});
            Stroke({{9, 7}, {11, 9}, {9, 11}, {7, 9}, {9, 7}});
            break;
        case ERegimentCommanderTraitIcon::None:
            break;
        }
        return Layer;
    }

    TAttribute<ERegimentCommanderTraitIcon> Icon;
    FLinearColor Tint;
};
}

TSharedRef<SWidget> MakeRegimentCommanderTraits(FRegimentCommanderTraitsAttribute Traits, int32 TextSize,
    const FLinearColor& Accent, const FLinearColor& Body)
{
    auto Rows = SNew(SVerticalBox);
    for (int32 Index = 0; Index < 3; ++Index)
    {
        const auto GetTrait = [Traits, Index]() -> const FRegimentCommanderTrait*
        {
            const auto* Values = Traits.Get(nullptr);
            return Values && Values->IsValidIndex(Index) ? &(*Values)[Index] : nullptr;
        };
        Rows->AddSlot().AutoHeight().Padding(0, 0, 0, Index < 2 ? 5.f : 0.f)
        [
            SNew(SHorizontalBox)
            .Visibility_Lambda([GetTrait] { return GetTrait() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 1, 7, 0)
            [
                SNew(SRegimentCommanderTraitIcon).Tint(Accent).Icon_Lambda([GetTrait]
                {
                    const auto* Trait = GetTrait();
                    return Trait ? Trait->Icon : ERegimentCommanderTraitIcon::None;
                })
            ]
            + SHorizontalBox::Slot().FillWidth(1.f)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Accent)
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", TextSize))
                    .Text_Lambda([GetTrait]
                    {
                        const auto* Trait = GetTrait();
                        return Trait ? Trait->Name : FText::GetEmpty();
                    })
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Body)
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", TextSize))
                    .Text_Lambda([GetTrait]
                    {
                        const auto* Trait = GetTrait();
                        return Trait ? Trait->Effect : FText::GetEmpty();
                    })
                ]
            ]
        ];
    }
    return Rows;
}
