#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentPerfCapture.h"
#include "battle/Combat.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPerfWindowsTest, "RegimentBattle.Presentation.PerformanceWindows",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPerfWindowsTest::RunTest(const FString& Parameters)
{
    FRegimentPerfCapture Capture(145, {}, false, true);
    Capture.ObserveCameraMotion(119);
    Capture.ObserveCameraMotion(123);
    Capture.ObserveCameraMotion(123);
    Capture.ObserveCameraMotion(126);
    Capture.ObserveCameraMotion(180);
    for (uint64 Tick = 1; Tick <= 145; ++Tick)
    {
        battle::BattleEvent Event;
        if (Tick == 45)
        {
            Event.kind = battle::EventKind::AttackLaunched;
            Event.reason = battle::FieldGunRoundShotReason;
        }
        else if (Tick == 55)
        {
            Event.kind = battle::EventKind::Hit;
            Event.reason = battle::FieldGunRoundShotReason;
            Event.projectile = true;
        }
        else if (Tick == 63)
        {
            Event.kind = battle::EventKind::Hit;
            Event.projectile = true;
        }
        else if (Tick == 80)
            Event.kind = battle::EventKind::Hit;
        else
            Event.kind = battle::EventKind::DecisionTrace;
        Capture.ObserveCombat(Tick, {&Event, 1});
        Capture.RecordStep(false, Tick == 45 ? 91.0 : Tick == 80 ? 41.0 : 1.0, {}, Tick);
        FRegimentPresentationProfile Presentation;
        Presentation.FallenMs = .125;
        Capture.RecordFrame(false, 1.0, {5000, 4700, 0, 4700, 0, 12, 300, 300, true}, Tick, Presentation);
        Capture.RecordGameFrame(false, double(Tick) * .01, Tick);
    }

    const FString Report = Capture.Finish(145, uint64(0x1234));
    TestTrue(TEXT("The camera-only run publishes a deterministic final fingerprint"),
        Report.Contains(TEXT("state_hash=0000000000001234")));
    TestTrue(TEXT("The first real hand-to-hand hit ignores earlier ranged hits"),
        Report.Contains(TEXT("first_melee_tick=80")));
    TestTrue(TEXT("Artillery timings capture launch and impact with their following ticks"),
        Report.Contains(TEXT("name=artillery mode=overview steps=6")) &&
        Report.Contains(TEXT("step_p99_ms=91.000")));
    TestTrue(TEXT("The orbit window records only its elapsed simulation ticks"),
        Report.Contains(TEXT("name=quick_orbit mode=overview steps=26")));
    TestTrue(TEXT("The report counts unique observed camera motions in the orbit window"),
        Report.Contains(TEXT("orbit_camera_ticks=2")));
    TestTrue(TEXT("Ten millisecond frames report 100 FPS and the exact frame and step maxima"),
        Report.Contains(TEXT("frame_avg_ms=10.000 fps_avg=100.000")) &&
        Report.Contains(TEXT("frame_max_ms=10.000")) && Report.Contains(TEXT("step_max_ms=91.000")));
    FRegimentPerfCapture ZeroTime(1, {}, false, false);
    ZeroTime.RecordStep(false, 0.0, {}, 1);
    ZeroTime.RecordGameFrame(true, 1.0, 1);
    ZeroTime.RecordGameFrame(true, 1.0, 1);
    const FString ZeroReport = ZeroTime.Finish(1);
    FString EmptyFrameMode, ZeroFrameMode;
    TestTrue(TEXT("An empty frame series and a zero-duration frame both report zero FPS"),
        ZeroReport.Split(TEXT("\n"), &EmptyFrameMode, &ZeroFrameMode) &&
        EmptyFrameMode.Contains(TEXT("frame_avg_ms=0.000 fps_avg=0.000")) &&
        ZeroFrameMode.Contains(TEXT("frame_avg_ms=0.000 fps_avg=0.000")));
    TestTrue(TEXT("The benchmark exposes the retention mode, deaths, and visual overhead"),
        Report.Contains(TEXT("keep_fallen=1 fallen_archived=300 fallen_drawn=300 fallen_avg_ms=0.125")));
    return !HasAnyErrors();
}
#endif
