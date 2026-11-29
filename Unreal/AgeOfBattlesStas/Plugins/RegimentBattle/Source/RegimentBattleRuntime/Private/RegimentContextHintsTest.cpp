#include "RegimentContextHints.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentContextHintsTest,
    "RegimentBattle.Presentation.ContextHints", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentContextHintsTest::RunTest(const FString&)
{
    FRegimentHintMotion Motion;
    TestFalse(TEXT("Acquiring a regiment starts a fresh timer"), Motion.IsStationary(3, {0, 0}, 25.0));
    TestFalse(TEXT("No prompt before ten battle seconds"), Motion.IsStationary(3, {0.4, 0}, 34.0));
    TestTrue(TEXT("Small formation adjustments do not interrupt inactivity"), Motion.IsStationary(3, {0.6, 0}, 35.0));
    TestFalse(TEXT("Moving a metre clears the idle prompt"), Motion.IsStationary(3, {1.0, 0}, 36.0));
    TestFalse(TEXT("Switching regiments clears the timer"), Motion.IsStationary(4, {1.0, 0}, 46.0));
    Motion.Reset();
    TestFalse(TEXT("Epoch changes or releasing possession clear inactivity"), Motion.IsStationary(4, {1.0, 0}, 60.0));
    return true;
}
#endif
