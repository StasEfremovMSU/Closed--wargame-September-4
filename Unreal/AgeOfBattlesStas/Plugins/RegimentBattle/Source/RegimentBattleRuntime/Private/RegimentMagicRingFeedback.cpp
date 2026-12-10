#include "RegimentMagicRingFeedback.h"

namespace
{
double SmoothUnit(double Value)
{
    const double Alpha = FMath::Clamp(Value, 0., 1.);
    return Alpha * Alpha * (3. - 2. * Alpha);
}
}

bool FRegimentMagicRingFeedback::Update(const FRegimentMagicRingCue& Cue, bool bPaused)
{
    const bool bInRelease = Cue.bActive && Cue.bReleased && Cue.Phase >= 0.f &&
        Cue.Phase < float(RegimentMagicRing::ReleaseSeconds);
    const bool bSameCast = Current.Caster == Cue.Caster && Current.DueTick == Cue.DueTick;
    bool bNewRelease = false;
    if (bInRelease && (!bSameCast || !bReleaseLive))
    {
        bool bAlreadyObserved = false;
        ObservedReleases.Add({Cue.Caster.value, Cue.DueTick}, &bAlreadyObserved);
        bNewRelease = !bAlreadyObserved;
    }

    bReleaseLive = !bPaused && bInRelease && (bNewRelease || (bSameCast && bReleaseLive));
    Current = bPaused ? FRegimentMagicRingCue{} : Cue;
    return bNewRelease && bReleaseLive;
}

double FRegimentMagicRingFeedback::PitchDegrees(const FVector& ViewLocation) const
{
    if (!Current.bActive || Current.bGrave)
        return 0.;

    const double Distance = FVector::Dist(ViewLocation, Current.Center);
    const double Proximity = SmoothUnit((FarLimitCm - Distance) / (FarLimitCm - FullStrengthCm));
    if (Current.bReleased && Current.Phase >= 0.f)
    {
        constexpr double RiseSeconds = .035 * RegimentMagicEffects::AnimationTimeScale;
        constexpr double EndSeconds = .25 * RegimentMagicEffects::AnimationTimeScale;
        const double Attack = SmoothUnit(Current.Phase / RiseSeconds);
        const double Decay = SmoothUnit((EndSeconds - Current.Phase) / (EndSeconds - RiseSeconds));
        return bReleaseLive ? .70 * Proximity * Attack * Decay : 0.;
    }

    const double Phase = RegimentMagicRing::GrowthPhase(Current);
    return .25 * Proximity * SmoothUnit(Phase) * FMath::Sin(2. * UE_DOUBLE_PI * 10. * Phase);
}
