#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentBookMagicVisuals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBookMagicVisualsTest, "RegimentBattle.Effects.BookMagicSilhouettes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBookMagicVisualsTest::RunTest(const FString& Parameters)
{
    using namespace RegimentBookMagic;
    const FVector Target(1200., -450., 85.);
    const FVector Source(230., -110., 130.);
    const auto SamePose = [](const TArray<FTransform>& A, const TArray<FTransform>& B)
    {
        if (A.Num() != B.Num())
            return false;
        for (int32 I = 0; I < A.Num(); ++I)
            if (!A[I].Equals(B[I], .001))
                return false;
        return true;
    };
    TArray<TArray<FTransform>> Poses;
    for (uint8 Shape = 0; Shape <= static_cast<uint8>(EShape::Echo); ++Shape)
    {
        const FSpellVisual Visual{EGesture::Point, static_cast<EShape>(Shape), 120.f, 100.f, 12};
        TArray<FTransform> Pulse;
        AppendPulse(Pulse, Visual, Source, Target, .41, true);
        const FString Label = FString::Printf(TEXT("Shape %d"), int32(Shape));
        TestTrue(Label + TEXT(" has visible geometry within 24 instances"), Pulse.Num() > 0 && Pulse.Num() <= 24);
        for (const FTransform& Instance : Pulse)
            TestTrue(Label + TEXT(" has finite geometry at target"), Instance.IsValid()
                && Instance.GetScale3D().GetMin() > 0. && FVector::Dist(Instance.GetLocation(), Target) < 280.);
        for (const TArray<FTransform>& Earlier : Poses)
            TestFalse(Label + TEXT(" has its own silhouette at equal size and count"), SamePose(Earlier, Pulse));
        Poses.Add(Pulse);

        TArray<FTransform> Later;
        AppendPulse(Later, Visual, Source, Target, .89, true);
        TestFalse(Label + TEXT(" changes over time"), SamePose(Pulse, Later));
        TArray<FTransform> Miss;
        AppendPulse(Miss, Visual, Source, Target, .41, false);
        TestEqual(Label + TEXT(" fails as three deflected fragments"), Miss.Num(), 3);
        TestFalse(Label + TEXT(" distinguishes resistance from a hit"), SamePose(Miss, Pulse));
        TArray<FTransform> Ended;
        Ended.Add(FTransform::Identity);
        AppendWindup(Ended, Visual, Target, Target, 1.);
        AppendPulse(Ended, Visual, Target, Target, 1., true);
        TestTrue(Label + TEXT(" releases its instances at the end"), Ended.Num() == 1 && Ended[0].Equals(FTransform::Identity));
        TArray<FTransform> TargetedFlight;
        AppendWindup(TargetedFlight, Visual, Source, Target, .83);
        TestTrue(Label + TEXT(" has a directed trail between caster and target"), TargetedFlight.Num() > 6 &&
            FVector::Dist(FlightCenter(Visual, Source, Target, .83), Target) < FVector::Dist(Source, Target));
        TArray<FTransform> SelfCast;
        AppendWindup(SelfCast, Visual, Target, Target, .65);
        TestTrue(Label + TEXT(" can gather even on a self-cast"), SelfCast.Num() > 0 && SelfCast.Num() <= 6);
    }
    TArray<FVector> Releases;
    for (uint8 I = 0; I <= static_cast<uint8>(EGesture::Lower); ++I)
    {
        const EGesture Gesture = static_cast<EGesture>(I);
        const FVector Release = CastingHand(Gesture, .67);
        for (const FVector& Pose : Releases)
            TestTrue(TEXT("Gesture release reads differently"), FVector::Dist(Pose, Release) > 10.);
        Releases.Add(Release);
        TestTrue(TEXT("Gesture returns to rest"), CastingHand(Gesture, 0.).Equals(CastingHand(Gesture, 1.)));
    }
    return true;
}
#endif
