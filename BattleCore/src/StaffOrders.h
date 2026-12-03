#pragma once
#include "battle/command/Runtime.h"

namespace battle::command::detail {
std::optional<DecisionProposal> ThinkStaffGroup(const World &, const NavigationService &,
                                                 const BrainContext &);
bool StaffGroupDirective(StaffDirective);
bool StaffLeafDirective(StaffDirective);
}
