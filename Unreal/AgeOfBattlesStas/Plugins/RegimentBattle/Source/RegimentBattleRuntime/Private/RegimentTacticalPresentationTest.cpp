#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "RegimentTacticalPresentation.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTacticalOrderStatusTest, "RegimentBattle.Hud.TacticalOrderStatus",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTacticalOrderStatusTest::RunTest(const FString&)
{
    using namespace battle;
    using namespace battle::command;
    using namespace RegimentTacticalPresentation;
    World WorldState;
    WorldState.scenario.rules.tactical_command = true;
    auto& State = WorldState.command_state.emplace();
    State.hierarchy.nodes = {
        {.id = {1}, .level = Level::Army},
        {.id = {2}, .parent = {1}, .level = Level::Group, .commander = {21}},
        {.id = {3}, .parent = {2}, .level = Level::Regiment, .regiment = {3}},
        {.id = {4}, .parent = {1}, .level = Level::Group},
        {.id = {5}, .parent = {4}, .level = Level::Regiment, .regiment = {5}},
        {.id = {6}, .level = Level::Army, .team = 1},
    };
    WorldState.officers.push_back({});
    WorldState.officers.back().id = {21};
    WorldState.officers.back().unit = {101};
    WorldState.controlled = {101};
    State.nodes.push_back({.node = {2}});
    auto& Recipient = State.nodes.emplace_back();
    Recipient.node = {3};

    WorldState.regiments.emplace_back().id = {3};
    auto& Regiment = WorldState.regiments.back();
    auto& Message = State.communications.messages.emplace_back();
    Message.id = {1};
    Message.sender = {2};
    Message.recipient = {3};
    CommandTask Task;
    Task.id = {2};
    Task.issuer = Message.sender;
    Task.recipient = Message.recipient;
    Task.player_revision = IssueRevision{10, 4};
    Message.payload = Task;
    Message.status = DeliveryStatus::InTransit;
    TestTrue(TEXT("A dispatched command remains in transit"), Phase(WorldState, {3}) == EPhase::Sent);
    TestTrue(TEXT("A group sees only recipients in its own command"), Phase(WorldState, {5}) == EPhase::None);
    TestTrue(TEXT("Enemy command state is suppressed"), Phase(WorldState, {6}) == EPhase::None);

    Message.status = DeliveryStatus::Delivered;
    Recipient.orders.push_back(Task);
    Recipient.orders.back().received_tick = 12;
    Recipient.orders.back().status = TaskStatus::Active;
    TestTrue(TEXT("A delivered order with no execution is received"), Phase(WorldState, {3}) == EPhase::Received);

    Recipient.memory.active_task = Task.id;
    Recipient.memory.task_status = TaskStatus::Active;
    Recipient.last_order_id = {9};
    Regiment.order.emplace().id = {9};
    Regiment.order->status = OrderStatus::Active;
    TestTrue(TEXT("The matching active execution is in progress"), Phase(WorldState, {3}) == EPhase::Executing);

    WorldState.gate_jams.push_back({.waiting = {3}, .marked_tick = 13});
    TestTrue(TEXT("An open gate blockage reports passage wait"), Phase(WorldState, {3}) == EPhase::Passage);
    WorldState.gate_jams.back().cleared_tick = 14;
    TestTrue(TEXT("Clearing the gate restores execution"), Phase(WorldState, {3}) == EPhase::Executing);

    State.nodes.front().reports.push_back({.kind = ReportKind::NeedSupport, .sender = {3},
        .recipient = {2}, .about_task = Task.id, .created_tick = 15});
    TestTrue(TEXT("A support report applies to the matching order"), Phase(WorldState, {3}) == EPhase::Help);
    Recipient.memory.task_status = TaskStatus::Completed;
    TestTrue(TEXT("Completion supersedes an earlier call for help"), Phase(WorldState, {3}) == EPhase::Complete);

    WorldState.scenario.rules.tactical_command = false;
    TestTrue(TEXT("The tactical status is disabled for legacy play"), Phase(WorldState, {3}) == EPhase::None);
    return true;
}

#endif
