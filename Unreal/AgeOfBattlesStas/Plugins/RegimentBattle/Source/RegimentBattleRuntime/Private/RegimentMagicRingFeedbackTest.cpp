#include "RegimentMagicRingFeedback.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicRingFeedbackEnvelopeTest, "RegimentBattle.Effects.MagicRing.Feedback.Envelope",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicRingFeedbackEnvelopeTest::RunTest(const FString& Parameters)
{
    FRegimentMagicRingFeedback Feedback;
    FRegimentMagicRingCue Cue;
    Cue.Caster = battle::UnitId{1};
    Cue.DueTick = 42;
    Cue.bActive = true;
    const FVector Near(600., 0., 0.);
    const FVector Mid(1500., 0., 0.);
    const FVector Far(2400., 0., 0.);

    Feedback.Update(Cue, false);
    TestEqual(TEXT("Windup begins at rest"), Feedback.PitchDegrees(Near), 0.);
    Cue.Phase = .925f;
    TestFalse(TEXT("Windup cannot start the wind"), Feedback.Update(Cue, false));
    const double Windup = FMath::Abs(Feedback.PitchDegrees(Near));
    TestTrue(TEXT("Close windup has a small pitch tremor"), Windup > .15 && Windup <= .25);
    TestTrue(TEXT("The tremor fades over distance"), FMath::Abs(Feedback.PitchDegrees(Mid)) < Windup);
    TestEqual(TEXT("Far camera is steady"), Feedback.PitchDegrees(Far), 0.);

    Cue.bReleased = true;
    Cue.Phase = -.1125f;
    TestFalse(TEXT("The extended windup cannot start the wind"), Feedback.Update(Cue, false));
    TestTrue(TEXT("The extended windup retains its camera tremor"),
        FMath::IsNearlyEqual(FMath::Abs(Feedback.PitchDegrees(Near)), Windup, .001));
    Cue.Phase = 0.f;
    TestTrue(TEXT("Release starts the wind once"), Feedback.Update(Cue, false));
    TestEqual(TEXT("The release eases in from rest"), Feedback.PitchDegrees(Near), 0.);
    Cue.Phase = .0525f;
    TestFalse(TEXT("Sampling the release again cannot replay sound"), Feedback.Update(Cue, false));
    const double Peak = Feedback.PitchDegrees(Near);
    TestTrue(TEXT("Release pitch peaks near 0.7 degrees"), Peak > .65 && Peak <= .70);
    Cue.Phase = .27f;
    Feedback.Update(Cue, false);
    TestTrue(TEXT("Release pitch falls smoothly"), Feedback.PitchDegrees(Near) > 0. && Feedback.PitchDegrees(Near) < Peak);
    Cue.Phase = .375f;
    Feedback.Update(Cue, false);
    TestEqual(TEXT("Release pitch ends before the sound tail"), Feedback.PitchDegrees(Near), 0.);
    TestTrue(TEXT("Sound remains live during the tail"), Feedback.HasRelease());
    Cue.Phase = float(RegimentMagicRing::ReleaseSeconds);
    Feedback.Update(Cue, false);
    TestFalse(TEXT("Wind stops when the release tail expires"), Feedback.HasRelease());

    Cue.DueTick++;
    Cue.Phase = .035f;
    Cue.bGrave = true;
    TestTrue(TEXT("Grave still makes a wind sound"), Feedback.Update(Cue, false));
    TestEqual(TEXT("Grave camera remains steady"), Feedback.PitchDegrees(Near), 0.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicRingFeedbackLifecycleTest, "RegimentBattle.Effects.MagicRing.Feedback.Lifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicRingFeedbackLifecycleTest::RunTest(const FString& Parameters)
{
    FRegimentMagicRingFeedback Feedback;
    FRegimentMagicRingCue Cue;
    Cue.Caster = battle::UnitId{1};
    Cue.DueTick = 42;
    Cue.bActive = true;
    Cue.bReleased = true;
    Cue.Phase = .035f;
    TestTrue(TEXT("First release starts"), Feedback.Update(Cue, false));
    TestFalse(TEXT("Pause cannot start a wind sound"), Feedback.Update(Cue, true));
    TestEqual(TEXT("Pause clears pitch"), Feedback.PitchDegrees(FVector::ZeroVector), 0.);
    TestFalse(TEXT("Pause clears the playing tail"), Feedback.HasRelease());
    TestFalse(TEXT("Unpausing cannot replay a consumed cast"), Feedback.Update(Cue, false));
    TestEqual(TEXT("Unpausing cannot replay the pitch impulse"), Feedback.PitchDegrees(FVector::ZeroVector), 0.);

    Cue.Caster = battle::UnitId{2};
    TestTrue(TEXT("Second caster at the same tick starts independently"), Feedback.Update(Cue, false));
    Feedback.Update({}, false);
    TestFalse(TEXT("Cancellation clears the tail"), Feedback.HasRelease());
    TestEqual(TEXT("Cancellation clears pitch"), Feedback.PitchDegrees(FVector::ZeroVector), 0.);
    TestFalse(TEXT("Restoring a canceled cue cannot replay it"), Feedback.Update(Cue, false));

    Cue.DueTick++;
    TestTrue(TEXT("A later cast starts independently"), Feedback.Update(Cue, false));
    Cue.bReleased = false;
    Cue.DueTick++;
    Cue.Phase = .925f;
    Feedback.Update(Cue, false);
    TestFalse(TEXT("Replacement windup clears the old tail"), Feedback.HasRelease());
    TestTrue(TEXT("Replacement uses the windup tremor"), FMath::Abs(Feedback.PitchDegrees(FVector::ZeroVector)) > .15);
    Feedback.Update(Cue, true);
    TestEqual(TEXT("Pause also clears windup pitch"), Feedback.PitchDegrees(FVector::ZeroVector), 0.);
    return true;
}

#endif
