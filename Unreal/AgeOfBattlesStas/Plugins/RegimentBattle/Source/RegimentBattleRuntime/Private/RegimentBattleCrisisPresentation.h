#pragma once

#include "CoreMinimal.h"
#include "RegimentBattleCrisis.h"

struct FRegimentBattleCrisisCard
{
    FText Title;
    FText Regiment;
    FText Detail;
    FText Guidance;
    FVector Position = FVector::ZeroVector;
    RegimentBattleCrisis::State State = RegimentBattleCrisis::State::Active;
    uint64 Revision = 0;
    uint64 Officer = 0;
};

namespace RegimentBattleCrisisPresentation
{
FRegimentBattleCrisisCard Describe(const RegimentBattleCrisis::Result& Situation);
FText Destination(FVector Position, FVector ViewPoint, double ViewYaw);
}
