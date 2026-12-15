#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentPersonalCombat.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPersonalGestureTest, "RegimentBattle.Presentation.PersonalCombat.PersonalGestures",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPersonalGestureTest::RunTest(const FString&)
{
    using Action = battle::PersonalCombatAction;
    using Side = battle::PersonalCombatSide;
    using Key = RegimentPersonalCombat::EKey;
    for (const double FrameSeconds : {1.0 / 240., 1.0 / 15.})
    {
        RegimentPersonalCombat::FInput Input;
        RegimentPersonalCombat::FFrame Frame;
        Frame.Officer = {7};
        Input.Sample(Frame);
        Frame.Keys[Key::Primary] = {true, true, false};
        Frame.AimYaw = 1.f;
        Input.Sample(Frame);
        Frame.Now += FrameSeconds;
        Frame.Keys[Key::Primary] = {false, false, true};
        Frame.HorizontalMouse = -9.f;
        Frame.AimYaw = -3.1f;
        Input.Sample(Frame);
        const auto Step = Input.TakeStep(Frame.Officer, false);
        TestTrue(TEXT("A click between steps supplies ordered begin and release with captured aim"),
            Step.size() == 2 && Step[0].Command.personal_action == Action::BeginStrike &&
            Step[1].Command.personal_action == Action::ReleaseStrike &&
            Step[1].Command.pose.yaw == -3.1f && Step[1].Command.personal_side == Side::Left);
        for (int CatchUp = 0; CatchUp < 8; ++CatchUp)
            TestTrue(TEXT("Extra steps do not repeat the strike"), Input.TakeStep(Frame.Officer, false).empty());
        Frame.HorizontalMouse = 0.f;
        Frame.Keys[Key::Primary] = {false, true, true};
        Input.Sample(Frame);
        const auto SameFrame = Input.TakeStep(Frame.Officer, false);
        TestTrue(TEXT("Both edges in one frame yield a single neutral slash"),
            SameFrame.size() == 2 && SameFrame.back().Command.personal_action == Action::ReleaseStrike &&
            SameFrame.back().Command.personal_side == Side::Center);

        Frame.Keys[Key::Primary] = {true, true, false};
        Input.Sample(Frame);
        const auto Begin = Input.TakeStep(Frame.Officer, false);
        TestTrue(TEXT("A held input starts the authoritative charge once"), Begin.size() == 1 &&
            Begin.front().Command.personal_action == Action::BeginStrike);
        for (int Held = 0; Held < 12; ++Held)
        {
            Frame.Now += FrameSeconds;
            Frame.Keys[Key::Primary] = {true, false, false};
            Input.Sample(Frame);
            TestTrue(TEXT("Holding leaves charge timing to the core"), Input.TakeStep(Frame.Officer, false).empty());
        }
        Input.Suspend();
        const auto Cancel = Input.TakeStep(Frame.Officer, false);
        TestTrue(TEXT("Menu or focus loss cancels the submitted charge without releasing it"),
            Cancel.size() == 1 && Cancel.front().Command.personal_action == Action::CancelStrike);
        Frame.Officer = {8};
        Input.Sample(Frame);
        Frame.Keys[Key::Primary] = {false, false, true};
        Input.Sample(Frame);
        TestTrue(TEXT("Held input released after transfer cannot strike with the new officer"),
            Input.TakeStep(Frame.Officer, false).empty());
        Frame.Keys[Key::Primary] = {true, true, false};
        Frame.Keys[Key::Guard] = {true, true, false};
        Input.Sample(Frame);
        const auto Parry = Input.TakeStep(Frame.Officer, false);
        TestTrue(TEXT("Guard takes precedence over a simultaneous primary press"),
            Parry.size() == 1 && Parry.front().Command.personal_action == Action::Parry);
    }
    RegimentPersonalCombat::FInput Input;
    RegimentPersonalCombat::FFrame Frame;
    Frame.Officer = {7};
    Input.Sample(Frame);
    Frame.Keys[Key::Primary] = {true, true, false};
    Input.Sample(Frame);
    Input.TakeStep(Frame.Officer, false);
    Frame.Keys[Key::Primary] = {true, true, true};
    Frame.HorizontalMouse = 9.f;
    Input.Sample(Frame);
    const auto Repress = Input.TakeStep(Frame.Officer, false);
    TestTrue(TEXT("A low-FPS release and renewed hold dispatch the old swipe before the new press"),
        Repress.size() == 2 && Repress[0].Command.personal_action == Action::ReleaseStrike &&
        Repress[0].Command.personal_side == Side::Right && Repress[1].Command.personal_action == Action::BeginStrike);
    Input.Suspend();
    Input.TakeStep(Frame.Officer, false);
    Frame.Keys = {};
    Input.Sample(Frame);
    Frame.Keys[Key::Primary] = {true, true, false};
    Frame.bGun = true;
    Input.Sample(Frame);
    const auto Gun = Input.TakeStep(Frame.Officer, true);
    TestTrue(TEXT("A gun-owned press is offered once to the ready or not-ready gun path"),
        Gun.size() == 1 && Gun.front().bGun);
    for (const bool bGuardFirst : {true, false})
    {
        RegimentPersonalCombat::FInput MixedInput;
        RegimentPersonalCombat::FFrame MixedFrame;
        MixedFrame.Officer = {7};
        MixedFrame.bGun = true;
        MixedInput.Sample(MixedFrame);
        MixedFrame.Keys[bGuardFirst ? Key::Guard : Key::Primary] = {false, true, true};
        MixedInput.Sample(MixedFrame);
        MixedFrame.Keys = {};
        MixedFrame.Keys[bGuardFirst ? Key::Primary : Key::Guard] = {false, true, true};
        MixedInput.Sample(MixedFrame);
        const auto Step = MixedInput.TakeStep(MixedFrame.Officer, true);
        TestTrue(TEXT("A guard and a gun press queued in either order before one step only parry"),
            Step.size() == 1 && !Step.front().bGun && Step.front().Command.personal_action == Action::Parry);
    }
    Frame.bGun = false;
    Frame.Keys[Key::Primary] = {false, false, true};
    Input.Sample(Frame);
    TestTrue(TEXT("Leaving gun aim while held never converts the release into melee"),
        Input.TakeStep(Frame.Officer, false).empty());
    Frame.Keys[Key::Primary] = {true, true, false};
    Input.Sample(Frame);
    TestTrue(TEXT("Entering gun aim before dispatch aborts a pending melee press"),
        Input.TakeStep(Frame.Officer, true).empty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPersonalDodgeTest, "RegimentBattle.Presentation.PersonalCombat.PersonalDodge",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPersonalDodgeTest::RunTest(const FString&)
{
    RegimentPersonalCombat::FInput Input;
    RegimentPersonalCombat::FFrame Frame;
    Frame.Officer = {10};
    Input.Sample(Frame);
    using Key = RegimentPersonalCombat::EKey;
    const auto Sample = [&](Key Direction, RegimentPersonalCombat::FKeyEdges Edges, double Seconds)
    {
        Frame.Now = Seconds;
        Frame.Keys = {};
        Frame.Keys[Direction] = Edges;
        Input.Sample(Frame);
        return Input.TakeStep(Frame.Officer, false);
    };
    TestTrue(TEXT("First movement press is ordinary movement"), Sample(Key::Right, {true, true, false}, 1.).empty());
    TestTrue(TEXT("Repeated press without release cannot dodge"), Sample(Key::Right, {true, true, false}, 1.1).empty());
    Sample(Key::Right, {false, false, true}, 1.12);
    const auto Dodge = Sample(Key::Right, {true, true, false}, 1.24);
    TestTrue(TEXT("Tap the configured strafe action twice to dodge to the right of aim"),
        Dodge.size() == 1 && Dodge.front().Command.personal_action == battle::PersonalCombatAction::Dodge &&
        Dodge.front().Command.velocity.y > .99f);
    Sample(Key::Right, {false, false, true}, 1.25);
    TestTrue(TEXT("A third press starts a new pair"), Sample(Key::Right, {true, true, false}, 1.26).empty());
    Sample(Key::Right, {false, false, true}, 1.27);
    TestTrue(TEXT("Switching direction cannot complete the pair"), Sample(Key::Left, {false, true, true}, 1.28).empty());
    TestTrue(TEXT("Returning to the first direction also starts a fresh pair"), Sample(Key::Right, {false, true, true}, 1.30).empty());
    TestTrue(TEXT("An older tap expires"), Sample(Key::Right, {false, true, true}, 1.70).empty());
    Input.Suspend();
    Frame.Keys = {};
    Input.Sample(Frame);
    TestTrue(TEXT("A context or binding change clears the old tap"), Sample(Key::Right, {false, true, true}, 1.75).empty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentParryFocusTest, "RegimentBattle.Presentation.PersonalCombat.PerfectParryFocus",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentParryFocusTest::RunTest(const FString&)
{
    using Result = battle::PersonalCombatResult;
    RegimentPersonalCombat::FFocus Focus;
    battle::BattleEvent Event;
    Event.id = {1};
    Event.source = {7};
    Event.target = {8};
    Event.kind = battle::EventKind::Parried;
    Event.personal_result = Result::Parry;
    TestFalse(TEXT("Normal parry does not slow play"), Focus.Observe(Event, {7}, true, 1.0));
    Event.id = {2};
    Event.personal_result = Result::PerfectParry;
    TestFalse(TEXT("An enemy parrying the controlled attacker does not slow play"), Focus.Observe(Event, {8}, true, 1.0));
    TestFalse(TEXT("Network play does not change pacing"), Focus.Observe(Event, {7}, false, 1.0));
    Event.id = {3};
    TestTrue(TEXT("Local perfect parry starts focus after the authoritative result"), Focus.Observe(Event, {7}, true, 1.0));
    TestFalse(TEXT("A published event cannot restart the envelope"), Focus.Observe(Event, {7}, true, 1.1));
    TestTrue(TEXT("Undilated time expires focus without reference to simulation ticks"), Focus.Weight(1.30) == 0.);
    TestTrue(TEXT("Focus immediately reduces elapsed playback time"), Focus.ScaleDelta(1.10, .10) < .055);
    TestTrue(TEXT("Long frames spanning the end scale only the overlapping part"),
        Focus.ScaleDelta(1.4, .4) > .2 && Focus.ScaleDelta(1.4, .4) < .34);
    TestTrue(TEXT("The normal rate resumes"), Focus.ScaleDelta(1.40, .05) == .05);
    Focus.Clear();
    TestTrue(TEXT("Menus and loss of focus clear the transient"), Focus.Weight(1.05) == 0.);
    return !HasAnyErrors();
}
#endif
