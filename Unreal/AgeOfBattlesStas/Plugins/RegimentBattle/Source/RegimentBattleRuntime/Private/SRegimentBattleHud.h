#pragma once

#include "Widgets/SCompoundWidget.h"

class ARegimentBattleField;

class SRegimentBattleHud final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SRegimentBattleHud) {}
        SLATE_ARGUMENT(ARegimentBattleField*, Field)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs);
    bool IsPointerOverBattleCrisis() const;
    bool IsPointerOverTacticalDraftActions() const;

private:
    TSharedPtr<SWidget> CrisisCard;
    TSharedPtr<SWidget> TacticalDraftActions;
};
