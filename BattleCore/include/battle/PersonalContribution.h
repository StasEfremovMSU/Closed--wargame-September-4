#pragma once

#include "Simulation.h"
#include <vector>

namespace battle {
struct PersonalContribution {
    UnitId controlled{}; // Control after commands, before combat may remove the actor.
    std::vector<RegimentId> saved_regiments; // Unique regiments saved by this actor this tick.
};

// Clears the output on every call. Reporting is independent of the world and its events.
Result<TickResult> StepWithPersonalContribution(
    World &, std::span<const CommandEnvelope>, const SimulationOptions &, const NavigationService &,
    PersonalContribution &, StepProfile *profile = nullptr);
} // namespace battle
