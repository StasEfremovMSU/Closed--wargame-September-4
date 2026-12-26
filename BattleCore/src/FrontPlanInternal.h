#pragma once
#include "battle/command/FrontPlan.h"
#include "battle/command/Runtime.h"

namespace battle::command::detail {
bool ValidFrontOrder(const FrontOrder &);
FrontPlan BuildFrontPlan(const World &, const CommandNode &, const FrontOrder &);
void ShapeAutonomousFront(const World &, const BrainContext &, DecisionProposal &);
std::optional<DecisionProposal> ThinkFront(const World &, const BrainContext &);
} // namespace battle::command::detail
