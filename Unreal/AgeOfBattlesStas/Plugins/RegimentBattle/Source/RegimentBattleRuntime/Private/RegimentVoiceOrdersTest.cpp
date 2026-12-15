#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "RegimentLocalVoice.h"
#include "RegimentVoiceOrderSupport.h"
#include "RegimentVoiceOrdersPresentation.h"
#include "battle/Simulation.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentVoiceOrdersShortcutsTest, "RegimentBattle.VoiceOrders.Shortcuts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentVoiceOrdersShortcutsTest::RunTest(const FString&)
{
    using namespace RegimentVoiceOrders;
    using A = battle::OfficerOrderAction;
    const A Orders[] = {A::FollowMe, A::HoldFormation, A::Advance, A::CloseRanks, A::RallyToStandard, A::Volley, A::StandFast};
    for (int32 Digit = 1; Digit <= UE_ARRAY_COUNT(Orders); ++Digit)
    {
        TestTrue(TEXT("Left Alt and a top-row digit select one distinct voice order"),
            VoiceDigit(Digit, true, true, false) == Orders[Digit - 1]);
        TestTrue(TEXT("A plain digit stays on the legacy route"), VoiceDigit(Digit, false, true, false) == A::None);
        TestTrue(TEXT("Ctrl and a digit stay on the officer assignment route"), VoiceDigit(Digit, true, true, true) == A::None);
    }
    TestTrue(TEXT("There is no voice shortcut without a controlled officer"), VoiceDigit(2, true, false, false) == A::None);
    TestTrue(TEXT("Alt+8 is outside the voice order bindings"), VoiceDigit(8, true, true, false) == A::None);
    TestEqual(TEXT("One final tick never displays zero time before expiry"), RemainingTenths(100, 101), battle::Tick{1});
    TestEqual(TEXT("A spent deadline displays zero"), RemainingTenths(101, 100), battle::Tick{0});
    TestEqual(TEXT("A simulated second is ten tenths"), RemainingTenths(100, 120), battle::Tick{10});
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentVoiceOrdersDigitOwnershipTest, "RegimentBattle.VoiceOrders.DigitOwnership",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentVoiceOrdersDigitOwnershipTest::RunTest(const FString&)
{
    using namespace RegimentVoiceOrders;
    using A = battle::OfficerOrderAction;
    struct FModifiers { bool bAlt; bool bCtrl; };
    const FModifiers LegacyRoutes[] = {{false, false}, {false, true}, {true, true}};
    for (const int32 Digit : {6, 9})
    {
        for (const auto& Modifiers : LegacyRoutes)
        {
            FDigitLatch Keys;
            std::array<FDigitKey, 10> Press{};
            Press[4] = {true, true};
            TestTrue(TEXT("Alt+4 claims the original voice digit"),
                Keys.Sample(Press, true, true, false, false) == A::CloseRanks && Keys.Consumes(4));
            Press[Digit] = {true, true};
            const auto Order = Keys.Sample(Press, Modifiers.bAlt, true, Modifiers.bCtrl, false);
            TestTrue(FString::Printf(TEXT("Digit %d remains available to legacy input with Alt=%d Ctrl=%d"),
                Digit, int32(Modifiers.bAlt), int32(Modifiers.bCtrl)), Order == A::None && !Keys.Consumes(Digit));
            TestTrue(TEXT("The original repeated digit is still reserved until release"), Keys.Consumes(4));
        }
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentVoiceOrdersAcceptedEventRelayTest, "RegimentBattle.VoiceOrders.AcceptedEventRelay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentVoiceOrdersAcceptedEventRelayTest::RunTest(const FString&)
{
    using namespace battle;
    using namespace RegimentVoiceOrders;
    Scenario Scenario;
    Scenario.rules.local_player_signals = true;
    Scenario.rules.regiment_tactics = true;
    for (uint64 Team = 0; Team < 2; ++Team)
    {
        RegimentSpec Regiment;
        Regiment.id = {Team + 1};
        Regiment.team = int32(Team);
        Regiment.pose = {{Team ? 55.f : -55.f, 0.f, 0.f}, Team ? Pi : 0.f};
        Regiment.formation.columns = 4;
        Regiment.rally_point = {Team ? 100.f : -100.f, 0.f, 0.f};
        Scenario.regiments.push_back(Regiment);
        for (uint64 Slot = 0; Slot < 4; ++Slot)
        {
            UnitSpec Soldier;
            Soldier.id = {Team * 4 + Slot + 1};
            Soldier.regiment = Regiment.id;
            Soldier.pose = Regiment.pose;
            Soldier.health = 100.f;
            Scenario.units.push_back(Soldier);
        }
    }
    Scenario.officers = {{{1}, {1}, 2, .8f, .8f, .8f, 18.f}, {{2}, {2}, 1}, {{3}, {3}, 1}};
    auto Created = CreateWorld(Scenario, 41);
    if (!TestTrue(TEXT("Voice fixture creates a valid battle"), bool(Created)))
        return false;
    auto& World = Created.value;
    if (!TestTrue(TEXT("The player can issue orders from the fixture officer"), AcquireControl(World, {1}) == Status::Ok))
        return false;
    const FlatNavigationService Navigation;
    Command Voice;
    Voice.kind = CommandKind::OfficerOrder;
    Voice.unit = {1};
    Voice.regiment = {1};
    Voice.officer_order = OfficerOrderAction::HoldFormation;
    const CommandEnvelope Orders[] = {{World.tick, 1, Voice}, {World.tick, 2, Voice}};
    if (!TestTrue(TEXT("The simulation processes both the valid and duplicate request"), bool(Step(World, Orders, {}, Navigation))))
        return false;
    const auto Accepted = std::ranges::find_if(World.events, IsVoiceAcceptance);
    const auto Rejected = std::ranges::find_if(World.events, [](const BattleEvent& Event)
    {
        return Event.kind == EventKind::CommandRejected && Event.officer_order == OfficerOrderAction::HoldFormation;
    });
    if (!TestTrue(TEXT("The simulation emits an acceptance and a typed rejection"),
        Accepted != World.events.end() && Rejected != World.events.end()))
        return false;
    TestTrue(TEXT("The committed event retains issuer, chosen regiment and junior"),
        Accepted->source == UnitId{1} && Accepted->regiment == RegimentId{1} && Accepted->target == UnitId{2});
    TestFalse(TEXT("A typed rejection cannot feed the spoken cue"), IsVoiceAcceptance(*Rejected));
    TestFalse(TEXT("The typed rejection has a Russian reason"), Rejection(Rejected->reason).IsEmpty());
    auto* Junior = FindUnit(World, Accepted->target);
    if (!TestNotNull(TEXT("The designated junior exists in this battle"), Junior))
        return false;
    Junior->pose.position.y += 1.f;
    const auto* Speaker = RelaySpeaker(World, *Accepted, {1});
    TestTrue(TEXT("The response resolves the designated speaker at the junior's current position"), Speaker == Junior);
    Junior->pose.position.x += 120.f;
    TestNull(TEXT("A junior outside earshot does not speak"), RelaySpeaker(World, *Accepted, {1}));
    Junior->alive = false;
    TestNull(TEXT("A fallen junior is never replaced by a second candidate"), RelaySpeaker(World, *Accepted, {1}));
    auto WithoutJunior = *Accepted;
    WithoutJunior.target = {};
    TestNull(TEXT("A command with no junior has no relay"), RelaySpeaker(World, WithoutJunior, {1}));
    World.controlled = {3};
    TestNull(TEXT("Switching possession cancels a stale response"), RelaySpeaker(World, *Accepted, {1}));
    return !HasAnyErrors();
}

namespace
{
class FWaitForOfficerVoicePcm final : public IAutomationLatentCommand
{
public:
    explicit FWaitForOfficerVoicePcm(FAutomationTestBase& InTest)
        : Test(InTest), Deadline(FPlatformTime::Seconds() + 6.) {}

    bool Update() override
    {
        using namespace RegimentVoiceOrders;
        const auto Status = LocalVoiceStatus();
        if (Status == ELocalVoiceStatus::Preparing)
        {
            if (FPlatformTime::Seconds() < Deadline)
                return false;
            Test.AddError(TEXT("Background voice preparation timed out"));
            return true;
        }
        if (Status == ELocalVoiceStatus::Unavailable)
        {
            Test.AddInfo(TEXT("No installed local Russian synthesizer. The existing command cue is available as fallback."));
            return true;
        }
        const FClip* Previous = nullptr;
        for (int32 Order = 1; Order <= int32(battle::OfficerOrderCount); ++Order)
        {
            const auto* Clip = FindClip(battle::OfficerOrderAction(Order));
            if (!Test.TestNotNull(FString::Printf(TEXT("Order %d has cached PCM"), Order), Clip))
                continue;
            Test.TestTrue(TEXT("PCM keeps the synthesizer sample rate and active speech"),
                Clip->SampleRate >= 8000 && Clip->SampleRate <= 48000 && Clip->Samples.ContainsByPredicate(
                    [](int16 Sample) { return Sample > 500 || Sample < -500; }));
            Test.TestTrue(TEXT("The duration is a bounded short phrase"),
                Clip->Samples.Num() >= Clip->SampleRate / 5 && Clip->Samples.Num() <= Clip->SampleRate * 4);
            if (Previous)
                Test.TestTrue(TEXT("Adjacent commands have different speech"), Clip->Samples != Previous->Samples);
            Previous = Clip;
        }
        return true;
    }

private:
    FAutomationTestBase& Test;
    double Deadline;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentVoiceOrdersOfflinePcmTest, "RegimentBattle.VoiceOrders.OfflinePcm",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentVoiceOrdersOfflinePcmTest::RunTest(const FString&)
{
    RegimentVoiceOrders::Prewarm();
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForOfficerVoicePcm(*this));
    return true;
}
#endif
