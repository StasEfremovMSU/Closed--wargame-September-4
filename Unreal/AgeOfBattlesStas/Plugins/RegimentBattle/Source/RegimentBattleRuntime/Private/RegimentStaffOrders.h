#pragma once

#include "RegimentOfficerOrders.h"

namespace RegimentStaffOrders
{
bool IsStaffOrder(ERegimentPlayerOrder);
FText NoReserveAvailable();
FText Action(battle::command::StaffDirective);
FBox2D OccupiedOrderTarget(const battle::World&, const battle::RegimentState&);
struct FMainAttackTarget
{
    battle::RegimentId Regiment;
    FText Blocker;
};
FMainAttackTarget PointedMainAttack(const battle::World&, battle::RegimentId selected, battle::Vec3 point,
    double cursorMargin = 0., std::span<const battle::RegimentId> excluded = {});
std::vector<battle::RegimentId> PreviewRecipients(const battle::World&, ERegimentPlayerOrder, battle::RegimentId);
FText Describe(const battle::World&, ERegimentPlayerOrder, battle::RegimentId selected,
    std::optional<battle::Vec3> point, battle::RegimentId enemy);
FText Latest(const battle::World&, battle::RegimentId selected, std::span<const battle::CommandEnvelope> pending = {});
FText Queue(const battle::World&, const battle::NavigationService&, ERegimentPlayerOrder,
    battle::RegimentId selected, std::optional<battle::Vec3> point, battle::RegimentId enemy,
    std::vector<battle::CommandEnvelope>& pending, uint64& sequence, std::span<const battle::RegimentId> excluded = {});
}
