#pragma once
#include "Navigation.h"
#include "World.h"
namespace battle {
struct StepProfile {
    double orders_ms{}, movement_ms{}, targeting_ms{}, commit_ms{};
    uint64_t front_rank_aim_requests{}, front_rank_aim_searches{};
};
Result<TickResult> Step(World &, std::span<const CommandEnvelope>, const SimulationOptions &,
                        const NavigationService &, StepProfile *profile = nullptr);
} // namespace battle
