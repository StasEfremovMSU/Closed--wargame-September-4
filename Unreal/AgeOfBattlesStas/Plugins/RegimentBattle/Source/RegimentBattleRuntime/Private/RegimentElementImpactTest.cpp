#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentMagicEffects.h"
#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentElementImpactTest, "RegimentBattle.Effects.ElementImpact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentElementImpactTest::RunTest(const FString&)
{
    using namespace RegimentMagicEffects;
    using battle::SpellKind;
    const FVector Origin(1800., 300., 40.);
    const auto Check = [&](SpellKind Spell, double Height, double Radius)
    {
        TArray<FTransform> Early, Later, End;
        AppendElementImpact(Early, Spell, Origin, .42);
        AppendElementImpact(Later, Spell, Origin, .62);
        AppendElementImpact(End, Spell, Origin, 1.);
        TestTrue(TEXT("Impact has a visible elevated silhouette"), Algo::AnyOf(Early, [&](const FTransform& Part)
            { return Part.GetLocation().Z - Origin.Z > Height; }));
        TestTrue(TEXT("Impact fits its target footprint"), Algo::AllOf(Early, [&](const FTransform& Part)
            { return Part.IsValid() && FVector::Dist2D(Part.GetLocation(), Origin) < Radius; }));
        TestTrue(TEXT("Impact geometry moves and expires"),
            !Early.IsEmpty() && !Later.IsEmpty() && !Early[0].Equals(Later[0], .01) && End.IsEmpty());
    };
    Check(SpellKind::BookFirePillar, 220., 125.);
    Check(SpellKind::BookAirTornado, 230., 380.);
    return !HasAnyErrors();
}
#endif
