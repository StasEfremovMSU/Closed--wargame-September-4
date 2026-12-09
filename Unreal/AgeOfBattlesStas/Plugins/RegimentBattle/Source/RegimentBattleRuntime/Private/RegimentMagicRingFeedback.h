#pragma once

#include "RegimentMagicRingEffects.h"

class FRegimentMagicRingFeedback
{
public:
    static constexpr float FullStrengthCm = 600.f;
    static constexpr float FarLimitCm = 2400.f;

    bool Update(const FRegimentMagicRingCue& Cue, bool bPaused);
    bool HasRelease() const { return bReleaseLive; }
    double PitchDegrees(const FVector& ViewLocation) const;

private:
    FRegimentMagicRingCue Current;
    TSet<TPair<uint64, uint64>> ObservedReleases;
    bool bReleaseLive = false;
};
