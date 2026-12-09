#pragma once

#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
#include "battle/World.h"
THIRD_PARTY_INCLUDES_END

namespace RegimentSpellStatuses
{
struct FTarget
{
    battle::UnitId Unit;
    battle::RegimentId Regiment;
    battle::Vec3 Position;
    TArray<FText, TInlineAllocator<2>> Names;
};

void Collect(const battle::World& World, TArray<FTarget>& Out);
bool PlaceLabel(FVector2D Anchor, FVector2D Size, double ViewWidth, double Top, double Bottom,
    TConstArrayView<FBox2D> Used, FBox2D& Bounds);
}
