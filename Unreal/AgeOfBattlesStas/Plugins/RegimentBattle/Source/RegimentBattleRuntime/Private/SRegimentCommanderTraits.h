#pragma once

#include "RegimentCommanderTraits.h"
#include "Widgets/SWidget.h"

using FRegimentCommanderTraitsAttribute = TAttribute<const TArray<FRegimentCommanderTrait>*>;

TSharedRef<SWidget> MakeRegimentCommanderTraits(FRegimentCommanderTraitsAttribute Traits, int32 TextSize,
    const FLinearColor& Accent, const FLinearColor& Body);
