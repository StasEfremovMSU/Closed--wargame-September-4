#pragma once

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"

namespace RegimentCommandStyle
{
inline const FLinearColor Paper(FColor(247, 238, 213));
inline const FLinearColor Subdued(FColor(211, 204, 187));
inline const FLinearColor Gold(FColor(230, 191, 129));
inline const FLinearColor Rule(FColor(129, 109, 76));
inline const FLinearColor Slate(FColor(42, 48, 53));
inline const FLinearColor OfficerSelect(FColor(21, 100, 91));
inline const FLinearColor Highlight(FColor(90, 71, 44));
inline const FSlateRoundedBoxBrush Panel(FLinearColor(FColor(22, 25, 29, 249)), 2.f, Rule, 1.f);
inline const FSlateRoundedBoxBrush Section(FLinearColor(FColor(33, 37, 41)), 1.f);
inline constexpr float DockWidth = 448.f;

inline const FButtonStyle& Button()
{
    static const FButtonStyle Style = FButtonStyle(FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button"))
        .SetNormal(FSlateRoundedBoxBrush(FLinearColor::White, 1.f))
        .SetHovered(FSlateRoundedBoxBrush(FLinearColor::White, 1.f, Gold, 1.f))
        .SetPressed(FSlateRoundedBoxBrush(FLinearColor::White, 1.f, Paper, 1.f))
        .SetNormalPadding(FMargin(0))
        .SetPressedPadding(FMargin(0, 1, 0, 0));
    return Style;
}
}
