#pragma once

#include "CoreMinimal.h"
#include "battle/OfficerOrders.h"

namespace RegimentVoiceOrders
{
FText Phrase(battle::OfficerOrderAction Action);
FText Effect(battle::OfficerOrderAction Action);
FText Reason(battle::OfficerOrderStatus Status);
FText Rejection(std::string_view EventReason);
FText Seconds(battle::Tick Now, battle::Tick Deadline);

// Recheck the accepted event's speaker at response time without electing a substitute.
const battle::UnitState* RelaySpeaker(const battle::World& World, const battle::BattleEvent& Accepted,
    battle::RegimentId OriginalJuniorRegiment);
}
