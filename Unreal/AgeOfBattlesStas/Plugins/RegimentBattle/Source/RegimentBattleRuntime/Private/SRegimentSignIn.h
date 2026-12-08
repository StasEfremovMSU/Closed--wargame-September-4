#pragma once

#include "Widgets/SCompoundWidget.h"

class SEditableTextBox;

class SRegimentSignIn : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SRegimentSignIn) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&);
    bool SupportsKeyboardFocus() const override { return true; }

private:
    FReply Submit();
    FText Status() const;
    EVisibility FormVisibility() const;
    bool CanSubmit() const;

    TSharedPtr<SEditableTextBox> Identifier;
    TSharedPtr<SEditableTextBox> Password;
    bool bRemember = false;
};
