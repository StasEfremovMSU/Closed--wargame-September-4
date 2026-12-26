#pragma once

#include "RegimentBattleField.h"
#include "RegimentOfficerOrders.h"
THIRD_PARTY_INCLUDES_START
#include "battle/command/FrontPlan.h"
THIRD_PARTY_INCLUDES_END

namespace RegimentTacticalOrders
{
TOptional<ERegimentPlayerOrder> Shortcut(const FKey&, bool bShift);
bool IsTacticalOrder(ERegimentPlayerOrder);
bool IsStaffDraft(int32 Tier, ERegimentPlayerOrder);
bool AllowsRankLead(int32 Tier);
ERegimentPlayerOrder LocalOrder(ERegimentPlayerOrder);

struct FSectionPosition
{
    uint32 Segment = 0;
    float Fraction = 0.f;
    float DistanceSquared = 0.f;
};

bool AddVertex(battle::command::FrontOrder&, battle::Vec3);
TOptional<FSectionPosition> ClosestSection(const battle::command::FrontOrder&, battle::Vec3);
battle::command::FrontSide SideToward(const battle::command::FrontOrder&, uint32 Segment, battle::Vec3);

struct FLocalAttack
{
    battle::RegimentId Regiment;
    battle::UnitId Unit;
};

struct FDraft
{
    ERegimentPlayerOrder Order = ERegimentPlayerOrder::TacticalPlan;
    battle::UnitId Officer;
    battle::RegimentId Regiment;
    int32 Tier = 1;
    bool bReturnToCommands = false;
    bool bReserveMode = false;
    battle::command::FrontOrder Front;
    TOptional<battle::Vec3> MouseOrigin;
    battle::RegimentId DragRegiment;
    TOptional<RegimentOfficerOrders::FManeuverRoute> LocalRoute;
    TOptional<FLocalAttack> LocalAttack;
    bool IsStaff() const { return Tier >= 2; }
};
}
