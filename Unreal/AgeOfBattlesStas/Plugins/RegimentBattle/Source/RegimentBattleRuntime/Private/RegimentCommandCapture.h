#pragma once

#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
#include "battle/RegimentShadow.h"
#include "battle/Simulation.h"
THIRD_PARTY_INCLUDES_END

namespace battle { struct PersonalContribution; }

class FRegimentCommandCapture
{
public:
    static TUniquePtr<FRegimentCommandCapture> Configure();

    // Called on the thread executing Step. Flush is called by the owning session
    // only after that step has committed or the worker has joined.
    bool Step(battle::World& World, std::span<const battle::CommandEnvelope> Commands,
        const battle::SimulationOptions& Options, const battle::NavigationService& Navigation,
        battle::StepProfile* Profile, battle::PersonalContribution* Contribution = nullptr);
    void Flush(battle::Tick Tick);
    void Checkpoint(battle::Tick Tick, bool bTerminal, bool bMeasuring);

private:
    battle::command::CommandAudit Audit;
    battle::command::GroupWingMode Mode = battle::command::GroupWingMode::Disabled;
    std::optional<battle::regiment_shadow::Capture> Shadow;
    std::optional<battle::Tick> LastReportTick;
    FString Output;
    bool bGroupApplySuppressed = false;
};
