#include "RegimentTacticalOrders.h"

namespace RegimentTacticalOrders
{
using O = ERegimentPlayerOrder;
namespace
{
float DistanceSquaredXY(battle::Vec3 A, battle::Vec3 B)
{
    return FMath::Square(A.x - B.x) + FMath::Square(A.y - B.y);
}
}

TOptional<O> Shortcut(const FKey& Key, bool bShift)
{
    if (Key == EKeys::M) return O::TacticalPlan;
    if (Key == EKeys::Three) return O::TacticalHold;
    if (Key == EKeys::Four) return O::TacticalAttack;
    if (Key == EKeys::Five) return O::TacticalWithdraw;
    if (Key == EKeys::F) return bShift ? O::TacticalLeadRear : O::TacticalLeadFront;
    return {};
}

bool IsTacticalOrder(O Order)
{
    return Order >= O::TacticalPlan && Order <= O::TacticalLeadRear;
}

bool IsStaffDraft(int32 Tier, O Order)
{
    return Tier >= 2 && Order >= O::TacticalPlan && Order <= O::TacticalWithdraw;
}

bool AllowsRankLead(int32 Tier)
{
    return Tier == 1;
}

O LocalOrder(O Order)
{
    switch (Order)
    {
    case O::TacticalPlan: return O::Maneuver;
    case O::TacticalHold: return O::HoldLine;
    case O::TacticalAttack: return O::MeleeAssault;
    case O::TacticalWithdraw: return O::Withdraw;
    case O::TacticalLeadRear: return O::FollowRearRank;
    default: return Order;
    }
}

bool AddVertex(battle::command::FrontOrder& Front, battle::Vec3 Point)
{
    constexpr size_t MaxVertices = 16;
    constexpr float MinimumSegmentM = 2.f;
    if (!battle::Finite(Point) || Front.vertices.size() >= MaxVertices ||
        (!Front.vertices.empty() && DistanceSquaredXY(Point, Front.vertices.back()) < FMath::Square(MinimumSegmentM)))
        return false;
    Front.vertices.push_back(Point);
    return true;
}

TOptional<FSectionPosition> ClosestSection(const battle::command::FrontOrder& Order, battle::Vec3 Point)
{
    TOptional<FSectionPosition> Best;
    for (uint32 Index = 1; Index < Order.vertices.size(); ++Index)
    {
        const auto A = Order.vertices[Index - 1];
        const auto V = Order.vertices[Index] - A;
        const auto Q = Point - A;
        const float Length = V.x * V.x + V.y * V.y;
        if (Length <= 0.f)
            continue;
        const float Fraction = FMath::Clamp((Q.x * V.x + Q.y * V.y) / Length, 0.f, 1.f);
        const float Distance = DistanceSquaredXY(Point, A + V * Fraction);
        if (!Best || Distance < Best->DistanceSquared)
            Best = FSectionPosition{Index - 1, Fraction, Distance};
    }
    return Best;
}

battle::command::FrontSide SideToward(const battle::command::FrontOrder& Order, uint32 Segment, battle::Vec3 Point)
{
    const auto A = Order.vertices[Segment];
    const auto V = Order.vertices[Segment + 1] - A;
    const auto Q = Point - A;
    return V.x * Q.y - V.y * Q.x >= 0.f
        ? battle::command::FrontSide::Left : battle::command::FrontSide::Right;
}
}
