#pragma once

#include "RegimentOfficerOrders.h"

namespace battle::command { struct FrontPlan; }

namespace RegimentStaffOrders
{
const battle::command::CommandNode* PlayerArmy(const battle::World&);
const battle::command::CommandNode* TacticalScope(const battle::World&);
bool ArmyOwnsGroup(const battle::command::CommandHierarchy&, const battle::command::CommandNode& army,
    const battle::command::CommandNode& group);
battle::RegimentId ArmyMember(const battle::World&, uint64 group, std::span<const battle::RegimentId> excluded);
bool IsStaffOrder(ERegimentPlayerOrder);
FText NoReserveAvailable();
struct FOrderLink
{
    FText Summary;
    FText Details;
    bool bLimited = false;
};
FOrderLink DescribeLink(const battle::World&, uint64 group);
FText Action(battle::command::StaffDirective);
FText TacticalFrontRejection(const battle::command::FrontPlan&);
FBox2D OccupiedOrderTarget(const battle::World&, const battle::RegimentState&);
struct FMainAttackTarget
{
    battle::RegimentId Regiment;
    FText Blocker;
};
FMainAttackTarget PointedMainAttack(const battle::World&, battle::RegimentId selected, battle::Vec3 point,
    double cursorMargin = 0., std::span<const battle::RegimentId> excluded = {});
std::vector<battle::RegimentId> PreviewRecipients(const battle::World&, ERegimentPlayerOrder, battle::RegimentId,
    std::span<const battle::RegimentId> excluded = {}, std::optional<battle::Vec3> point = {});
FText Describe(const battle::World&, ERegimentPlayerOrder, battle::RegimentId selected,
    std::optional<battle::Vec3> point, battle::RegimentId enemy, std::span<const battle::RegimentId> excluded = {});
FText Latest(const battle::World&, battle::RegimentId selected, std::span<const battle::CommandEnvelope> pending = {});
FText Queue(const battle::World&, const battle::NavigationService&, ERegimentPlayerOrder,
    battle::RegimentId selected, std::optional<battle::Vec3> point, battle::RegimentId enemy,
    std::vector<battle::CommandEnvelope>& pending, uint64& sequence, std::span<const battle::RegimentId> excluded = {});
}
