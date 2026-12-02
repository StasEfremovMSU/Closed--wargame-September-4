#pragma once

THIRD_PARTY_INCLUDES_START
#include "battle/command/GroupPolicy.h"
THIRD_PARTY_INCLUDES_END

namespace RegimentGroupPolicy
{
inline const TCHAR* WeightsForEra(const FString& EraId, bool bExperimentalAI, bool bPromotedFirearmsAvailable,
    bool bTrainedCandidate = false)
{
    if (bTrainedCandidate)
        return EraId == TEXT("napoleonic") ? TEXT("Candidates/NapoleonicV3.bmlp") : TEXT("Candidates/ExperimentalV3.bmlp");
    if (EraId == TEXT("napoleonic") && !bPromotedFirearmsAvailable)
        return TEXT("NapoleonicV3.bmlp");
    if (EraId == TEXT("great_northern_war") || EraId == TEXT("napoleonic"))
        return TEXT("FirearmsV3.bmlp");
    return bExperimentalAI ? TEXT("ExperimentalV3.bmlp") : nullptr;
}

inline battle::SimulationOptions SimulationOptions(const battle::command::GroupPolicy* Policy)
{
    battle::SimulationOptions Options;
    Options.group_policy = Policy;
    Options.group_order_commitment = Policy &&
        Policy->FeatureSchema() == battle::command::GroupPolicyCommitmentFeatureSchema;
    return Options;
}
}
