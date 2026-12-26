#pragma once
#include "battle/command/FrontPlan.h"
#include "battle/command/Runtime.h"

namespace battle::command::detail {
bool ValidFrontOrder(const FrontOrder &);
const NodeRuntime *FrontRuntime(const World &, NodeId);
const CommandTask *EffectiveFrontTask(const World &, NodeId);
bool FrontDeliveryPending(const World &, TaskId);
FrontPlan BuildFrontPlan(const World &, const CommandNode &, const FrontOrder &,
                         std::string_view *rejection = nullptr);
void ShapeAutonomousFront(const World &, const BrainContext &, DecisionProposal &);
struct FrontReinforcement {
    std::vector<FrontAssignment> assignments;
    bool unfilled{};
};
FrontReinforcement ReinforceFront(const World &, const NavigationService &, const BrainContext &,
                                  const CommandTask &);
std::optional<DecisionProposal> ThinkFront(const World &, const NavigationService &, const BrainContext &);
} // namespace battle::command::detail
