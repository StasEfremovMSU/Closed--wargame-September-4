#pragma once

#include "RegimentOfficerOrders.h"

namespace RegimentStaffOrders
{
bool IsStaffOrder(ERegimentPlayerOrder);
FText Action(battle::command::StaffDirective);
std::vector<battle::RegimentId> PreviewRecipients(const battle::World&, ERegimentPlayerOrder, battle::RegimentId);
FText Describe(const battle::World&, ERegimentPlayerOrder, battle::RegimentId selected,
    std::optional<battle::Vec3> point, battle::RegimentId enemy);
FText Latest(const battle::World&, battle::RegimentId selected);
FText Queue(const battle::World&, const battle::NavigationService&, ERegimentPlayerOrder,
    battle::RegimentId selected, std::optional<battle::Vec3> point, battle::RegimentId enemy,
    std::vector<battle::CommandEnvelope>& pending, uint64& sequence, std::span<const battle::RegimentId> excluded = {});
}
