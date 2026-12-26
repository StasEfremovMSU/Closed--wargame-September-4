#pragma once
#include "battle/command/FrontPlan.h"
#include "battle/command/Runtime.h"

namespace battle::command::detail {
bool ValidFrontOrder(const FrontOrder &);
FrontPlan BuildFrontPlan(const World &, const CommandNode &, const FrontOrder &);
void ShapeAutonomousFront(const World &, const BrainContext &, DecisionProposal &);
struct FrontReinforcement {
    std::vector<FrontAssignment> assignments;
    bool unfilled{};
};
FrontReinforcement ReinforceFront(const World &, const NavigationService &, const BrainContext &,
                                  const CommandTask &);
std::optional<DecisionProposal> ThinkFront(const World &, const NavigationService &, const BrainContext &);
} // namespace battle::command::detail
