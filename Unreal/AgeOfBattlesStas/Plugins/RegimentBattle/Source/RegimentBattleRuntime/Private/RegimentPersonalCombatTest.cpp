#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentOfficerView.h"
#include "RegimentPersonalCombat.h"
#include "battle/PersonalCombat.h"
#include "battle/Simulation.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPersonalImpactTest, "RegimentBattle.Presentation.PersonalCombat.ContactFeedback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPersonalImpactTest::RunTest(const FString&)
{
    using Kind = battle::EventKind;
    using Result = battle::PersonalCombatResult;
    RegimentOfficerView::FParryContact Contact;
    battle::BattleEvent Event;
    Event.id = {25};
    Event.kind = Kind::Parried;
    Event.source = {7}; // The defender is the source of the authoritative parry event.
    Event.target = {8};
    Event.personal_result = Result::Parry;
    const FVector Away(-.8, .6, 0.);
    TestFalse(TEXT("The attacker does not inherit the defender's shield deflection"),
        Contact.Observe(Event, {8}, Away, 1.));
    TestTrue(TEXT("A successful ordinary parry triggers contact feedback"),
        Contact.Observe(Event, {7}, Away, 1.));
    const FVector Deflected = Contact.Deflection({7}, 1.04);
    TestTrue(TEXT("The guard yields back and sideways away from the contact"),
        Deflected.X < -.3 && Deflected.Y > .2 && Deflected.Size() <= 1.);
    TestTrue(TEXT("The deflection settles between attacks"), Contact.Deflection({7}, 1.24).IsNearlyZero());
    TestTrue(TEXT("Another possessed officer has no residual deflection"), Contact.Deflection({8}, 1.04).IsNearlyZero());
    TestFalse(TEXT("A published event cannot restart the recoil"), Contact.Observe(Event, {7}, Away, 1.20));
    Contact.Clear();
    TestTrue(TEXT("Suspending possession removes transient shield recoil"), Contact.Deflection({7}, 1.04).IsNearlyZero());

    Event.kind = Kind::Hit;
    Event.personal_result = Result::None;
    Event.amount = 2.f;
    TestEqual(TEXT("An ordinary AI melee wound gives the possessed recipient subtle camera feedback"),
        RegimentOfficerView::HitKick(Event, false, true), .68);
    TestEqual(TEXT("An unrelated hit never kicks the camera"), RegimentOfficerView::HitKick(Event, false, false), 0.);
    Event.personal_result = Result::LightStrike;
    TestEqual(TEXT("An incoming light personal strike retains its full camera kick"),
        RegimentOfficerView::HitKick(Event, false, true), 1.);
    Event.personal_result = Result::CounterStrike;
    TestEqual(TEXT("An incoming counter retains its full camera kick"),
        RegimentOfficerView::HitKick(Event, false, true), 1.);
    Event.personal_result = Result::HeavyStrike;
    TestEqual(TEXT("An incoming heavy personal strike retains its full camera kick"),
        RegimentOfficerView::HitKick(Event, false, true), 1.);
    Event.personal_result = Result::None;
    Event.amount = 0.f;
    TestEqual(TEXT("Armour contact does not cause a wound kick"), RegimentOfficerView::HitKick(Event, false, true), 0.);
    Event.kind = Kind::Miss;
    Event.amount = 2.f;
    TestEqual(TEXT("A miss does not move the camera"), RegimentOfficerView::HitKick(Event, false, true), 0.);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHeldGuardTest, "RegimentBattle.Presentation.PersonalCombat.HeldGuard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHeldGuardTest::RunTest(const FString&)
{
    using Action = battle::PersonalCombatAction;
    using Key = RegimentPersonalCombat::EKey;
    RegimentPersonalCombat::FInput Input;
    RegimentPersonalCombat::FFrame Frame;
    Frame.Officer = {7};
    Input.Sample(Frame);
    const auto SampleGuard = [&](RegimentPersonalCombat::FKeyEdges Edge, float Yaw)
    {
        Frame.Keys[Key::Guard] = Edge;
        Frame.AimYaw = Yaw;
        Input.Sample(Frame);
    };
    const battle::PersonalCombatStatus Ready{.eligible = true, .can_parry = true};
    const battle::PersonalCombatStatus Active{.eligible = true, .parry_until = 107, .parry_ready_tick = 113,
        .perfect_parry_until = 103};
    SampleGuard({true, true, false}, .2f);
    const auto Press = Input.TakeStep(Frame.Officer, false, 100, Ready);
    TestTrue(TEXT("A guard edge queues one directional parry"), Press.size() == 1 &&
        Press.front().Command.personal_action == Action::Parry && Press.front().Command.pose.yaw == .2f);
    SampleGuard({true, false, false}, -.7f);
    for (battle::Tick Tick : {101u, 102u, 103u, 104u, 105u})
    {
        const auto Step = Input.TakeStep(Frame.Officer, false, Tick, Active);
        TestTrue(TEXT("Each catch-up step continues an accepted guard with aim and no fresh parry"),
            Step.size() == 1 && Step.front().Command.personal_action == Action::MaintainGuard &&
            Step.front().Command.pose.yaw == -.7f && Step.front().Command.unit == Frame.Officer);
    }

    Frame.Keys[Key::Primary] = {false, true, true};
    Input.Sample(Frame);
    auto Extended = Active;
    Extended.can_attack = true;
    for (battle::Tick Tick : {106u, 107u, 108u})
    {
        Extended.parry_until = Tick + 1;
        const auto Step = Input.TakeStep(Frame.Officer, false, Tick, Extended, -.9f);
        TestTrue(TEXT("A held guard continues past six steps without opening a strike at the renewal boundary"),
            Step.size() == 1 && Step.front().Command.personal_action == Action::MaintainGuard &&
            Step.front().Command.pose.yaw == -.9f);
    }

    battle::PersonalCombatStatus Spent = Active;
    Spent.parry_until = 0;
    Spent.perfect_parry_until = 0;
    Spent.counter_target = {9};
    Spent.counter_until = 117;
    TestTrue(TEXT("The HUD requests a new press as soon as the guard is spent"), Input.NeedsGuardRepress(109, Spent));
    Frame.Keys[Key::Primary] = {false, true, true};
    Input.Sample(Frame);
    const auto Counter = Input.TakeStep(Frame.Officer, false, 109, Spent);
    TestTrue(TEXT("A spent hold leaves the counter click available"),
        Counter.size() == 2 && Counter.front().Command.personal_action == Action::BeginStrike &&
        Counter.back().Command.personal_action == Action::ReleaseStrike);
    Frame.Keys[Key::Primary] = {};
    SampleGuard({true, false, false}, -.7f);
    TestTrue(TEXT("Cooldown elapsing while held never reopens guard"), Input.TakeStep(Frame.Officer, false, 113, Ready).empty());
    SampleGuard({false, false, true}, 0.f);
    TestFalse(TEXT("Releasing clears the reset hint"), Input.NeedsGuardRepress(113, Ready));
    SampleGuard({false, true, true}, 0.f);
    const auto Tap = Input.TakeStep(Frame.Officer, false, 113, Ready);
    TestTrue(TEXT("A complete tap still sends one parry"), Tap.size() == 1 && Tap.front().Command.personal_action == Action::Parry);
    TestTrue(TEXT("A released tap never maintains the guard"), Input.TakeStep(Frame.Officer, false, 114, Active).empty());

    SampleGuard({true, true, false}, 0.f);
    Input.TakeStep(Frame.Officer, false, 114, Spent);
    TestTrue(TEXT("A rejected press cannot later adopt another active guard"),
        Input.TakeStep(Frame.Officer, false, 115, Active).empty());
    Input.Suspend();
    SampleGuard({true, true, false}, 0.f);
    TestTrue(TEXT("A key already held on rebind or reopening cannot parry"), Input.TakeStep(Frame.Officer, false, 116, Ready).empty());
    Frame.Officer = {10};
    SampleGuard({true, false, false}, 0.f);
    TestTrue(TEXT("Possessing a new officer cannot continue the previous hold"), Input.TakeStep(Frame.Officer, false, 117, Active).empty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHeldGuardSimulationTest, "RegimentBattle.Presentation.PersonalCombat.HeldGuardSimulation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHeldGuardSimulationTest::RunTest(const FString&)
{
    using namespace battle;
    constexpr UnitId Officer{1}, Opponent{2};
    Scenario Duel;
    for (uint32 Side : {0u, 1u})
    {
        RegimentSpec Regiment;
        Regiment.id = {Side + 1};
        Regiment.team = int32(Side);
        Regiment.pose = {{Side ? 1.1f : 0.f, 0.f, 0.f}, Side ? Pi : 0.f};
        Regiment.formation.columns = 1;
        Regiment.speed = .01f;
        Regiment.rally_point = {Side ? 100.f : -100.f, 0.f, 0.f};
        Duel.regiments.push_back(Regiment);
        UnitSpec Unit;
        Unit.id = {Side + 1};
        Unit.regiment = Regiment.id;
        Unit.pose = Regiment.pose;
        Unit.health = 100.f;
        Unit.speed = .01f;
        Unit.weapon.damage = 10.f;
        Duel.units.push_back(Unit);
    }
    Duel.officers.push_back({{1}, Officer, 2});
    auto Created = CreateWorld(Duel, 42);
    if (!TestTrue(TEXT("The duel fixture creates a BattleCore world"), bool(Created)))
        return false;
    auto& World = Created.value;
    FindUnit(World, Opponent)->ready_tick = 400;
    FlatNavigationService Navigation;
    uint64 Sequence = 1;
    const auto Submit = [&](const std::vector<RegimentPersonalCombat::FIntent>& Intents)
    {
        std::vector<CommandEnvelope> Commands;
        for (const auto& Intent : Intents)
            Commands.push_back({World.tick, Sequence++, Intent.Command});
        return TestTrue(TEXT("BattleCore steps the real queued input"), bool(Step(World, Commands, {}, Navigation)));
    };
    if (!Submit({{{.kind = CommandKind::AcquireControl, .unit = Officer}}}))
        return false;

    RegimentPersonalCombat::FInput Input;
    RegimentPersonalCombat::FFrame Frame;
    using Key = RegimentPersonalCombat::EKey;
    Frame.Officer = Officer;
    Input.Sample(Frame);
    Frame.Keys[Key::Guard] = {true, true, false};
    Frame.AimYaw = Pi;
    Input.Sample(Frame);
    const auto Intents = [&]
    {
        return Input.TakeStep(Officer, false, World.tick, InspectPersonalCombat(World, Officer));
    };
    if (!Submit(Intents()))
        return false;
    const Tick PerfectUntil = InspectPersonalCombat(World, Officer).perfect_parry_until;
    Frame.Keys[Key::Guard] = {true, false, false};
    Frame.AimYaw = 0.f;
    Input.Sample(Frame);
    while (World.tick < 20)
        if (!Submit(Intents()))
            return false;
    const auto Held = InspectPersonalCombat(World, Officer);
    TestTrue(TEXT("Real state holds its original perfect deadline with a live regular guard"),
        Held.parry_until == World.tick + 1 && Held.perfect_parry_until == PerfectUntil && PerfectUntil > 0);

    FindUnit(World, Opponent)->ready_tick = World.tick;
    if (!Submit(Intents()) || !TestTrue(TEXT("The opponent launches a real attack"), World.attacks.size() == 1))
        return false;
    const Tick Contact = World.attacks.front().due_tick;
    while (World.tick < Contact)
        if (!Submit(Intents()))
            return false;
    const auto Spent = InspectPersonalCombat(World, Officer);
    TestTrue(TEXT("The aim change deflects the frontal hit without damage or a new perfect window"),
        FindUnit(World, Officer)->health == 100.f && std::ranges::any_of(World.events, [](const BattleEvent& Event)
        {
            return Event.kind == EventKind::Parried && Event.personal_result == PersonalCombatResult::Parry;
        }));
    TestTrue(TEXT("BattleCore consumes guard and the input prompts for a new press"),
        !Spent.parry_until && Input.NeedsGuardRepress(World.tick, Spent));
    TestTrue(TEXT("The late deflection keeps the original cooldown floor and requires one tick before a new parry"),
        !Spent.can_parry && Spent.parry_ready_tick == Contact + 1);
    Frame.Keys[Key::Primary] = {false, true, true};
    Input.Sample(Frame);
    if (!Submit(Intents()))
        return false;
    TestTrue(TEXT("LMB launches the authoritative counter while RMB is still down"),
        std::ranges::any_of(World.events, [](const BattleEvent& Event)
        {
            return Event.kind == EventKind::AttackLaunched && Event.personal_result == PersonalCombatResult::CounterStrike;
        }));
    Frame.Keys[Key::Primary] = {};
    Frame.Keys[Key::Guard] = {false, false, true};
    Input.Sample(Frame);
    Frame.Keys[Key::Guard] = {true, true, false};
    Input.Sample(Frame);
    TestEqual(TEXT("The guard is re-pressed at its earliest ready tick"), World.tick, Spent.parry_ready_tick);
    if (!Submit(Intents()))
        return false;
    TestTrue(TEXT("A real release and re-press at readiness opens a fresh six-tick window"),
        InspectPersonalCombat(World, Officer).parry_until == World.tick + 6);
    return !HasAnyErrors();
}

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
