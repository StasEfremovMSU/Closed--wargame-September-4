#pragma once

#include "RegimentArtilleryCameraKick.h"
#include "RegimentMagicRingFeedback.h"
#include "RegimentMagicRingCamera.generated.h"

UCLASS()
class URegimentMagicRingCamera final : public UCameraModifier
{
    GENERATED_BODY()

public:
    void SetSpellTargeting(bool bActive) { bSpellTargeting = bActive; }

    void SetFeedback(const TSharedRef<FRegimentMagicRingFeedback>& InFeedback, URegimentArtilleryCameraKick* InArtillery)
    {
        Feedback = InFeedback;
        Artillery = InArtillery;
    }

    bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override
    {
        const auto* Kick = Artillery.Get();
        const auto State = Feedback.Pin();
        if (!bSpellTargeting && State && !FMath::IsNearlyEqual(FMath::Abs(InOutPOV.Rotation.Pitch), 90.) &&
            (!Kick || !Kick->IsKickActive()))
        {
            const double Pitch = State->PitchDegrees(InOutPOV.Location);
            if (Pitch != 0.)
                InOutPOV.Rotation.Pitch = FRotator::NormalizeAxis(InOutPOV.Rotation.Pitch + Pitch);
        }
        return false;
    }

private:
    TWeakPtr<FRegimentMagicRingFeedback> Feedback;
    TWeakObjectPtr<URegimentArtilleryCameraKick> Artillery;
    bool bSpellTargeting = false;
};
