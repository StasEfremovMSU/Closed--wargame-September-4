#pragma once

#include "CoreTypes.h"
#include "Math/UnrealMathUtility.h"

enum class ERegimentBattleSpeed : uint8
{
    Half, Normal, Double
};

class FRegimentBattlePlayback
{
public:
    static constexpr double StepSeconds = 0.05;
    static constexpr uint64 StepsPerSecond = 20;

    // Keep simulation ticks, scenario time limits and replays unchanged.
    static constexpr double BattleSeconds(double WallSeconds) { return WallSeconds * .65; }
    double SpeedMultiplier() const
    {
        return Speed == ERegimentBattleSpeed::Half ? .5 : Speed == ERegimentBattleSpeed::Double ? 2. : 1.;
    }

    void AddTime(double DeltaSeconds, int32 MaxBacklogSteps = 0)
    {
        if (IsPaused())
            return;
        Accumulator += SpeedMultiplier() * DeltaSeconds;
        const double MaxBacklog = MaxBacklogSteps * StepSeconds;
        if (MaxBacklogSteps > 0 && Accumulator > MaxBacklog)
            Accumulator = MaxBacklog;
    }

    bool TakeStep()
    {
        if (IsPaused() || Accumulator + 1.e-10 < StepSeconds)
            return false;
        Accumulator = FMath::Max(0., Accumulator - StepSeconds);
        return true;
    }

    double RenderAlpha() const { return FMath::Clamp(Accumulator / StepSeconds, 0.0, 1.0); }

    bool IsPaused() const { return bPaused || bOfficerSelection; }
    bool IsSelectingOfficer() const { return bOfficerSelection; }
    void SetOfficerSelection(bool bSelecting) { bOfficerSelection = bSelecting; }
    void SetPaused(bool bInPaused) { bPaused = bInPaused; }
    ERegimentBattleSpeed GetSpeed() const { return Speed; }
    void SetSpeed(ERegimentBattleSpeed InSpeed) { Speed = InSpeed; }
    void ResetClock() { Accumulator = 0.0; }
    void TrimBacklogForFocus() { Accumulator = FMath::Min(Accumulator, .5 * StepSeconds); }

private:
    double Accumulator = 0.0;
    ERegimentBattleSpeed Speed = ERegimentBattleSpeed::Normal;
    bool bPaused = false;
    bool bOfficerSelection = false;
};
