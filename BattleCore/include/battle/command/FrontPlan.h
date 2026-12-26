#pragma once
#include "battle/Orders.h"

namespace battle::command {
struct FrontInterval {
    uint32_t segment{};
    Vec3 begin{}, end{};
    bool available{};
    std::string reason;
};
struct FrontPlan {
    bool accepted{};
    std::string reason;
    std::vector<FrontInterval> intervals;
    std::vector<FrontAssignment> assignments;
    float uncovered_m{};
};

// Preview is read only. The command carries geometry, and the simulation validates
// authority and resolves the accepted formation posts again when the input executes.
FrontPlan PreviewFrontOrder(const World &, UnitId officer, const FrontOrder &);
std::optional<Command> MakeFrontOrder(const World &, UnitId officer, const FrontOrder &);
} // namespace battle::command
