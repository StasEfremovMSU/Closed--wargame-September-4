#pragma once

#include "CoreTypes.h"
#include "Internationalization/Text.h"

enum class ERegimentCommanderTraitIcon : uint8
{
    None, Sturdy, Swift, Inspiring, Decisive, QuickOrders, Support, Survey
};

struct FRegimentCommanderTrait
{
    ERegimentCommanderTraitIcon Icon = ERegimentCommanderTraitIcon::None;
    FText Name;
    FText Effect;
};
