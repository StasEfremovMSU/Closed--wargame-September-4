#pragma once

#include "RegimentBattleField.h"
#include "RegimentOfficerLayout.h"
#include "Widgets/SLeafWidget.h"

namespace RegimentOfficerDisplay
{
RegimentOfficerLayout::Mode GetMode(const ARegimentBattleField* Field);
float Height(const ARegimentBattleField* Field);
FSlateFontInfo Heading(float Size);
}

class SRegimentOfficerDisplay final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SRegimentOfficerDisplay) {}
        SLATE_ARGUMENT(TWeakObjectPtr<ARegimentBattleField>, Field)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    FVector2D ComputeDesiredSize(float) const override;
    int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&,
        int32, const FWidgetStyle&, bool) const override;

private:
    TWeakObjectPtr<ARegimentBattleField> Field;
};
