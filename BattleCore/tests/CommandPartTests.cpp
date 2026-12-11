#include "CommandSupport.h"
#include "doctest.h"
using namespace battle;
namespace c = battle::command;
TEST_CASE("part_fsm.frontage_reserve_and_threat") {
    test::UpperBrainFixture f(c::Level::Part);
    auto result = c::PartBrain{}.Think(f.Context());
    REQUIRE(result.status == c::StubStatus::Ready);
    REQUIRE(result.value);
    REQUIRE(result.value->subordinate_tasks.size() == 3);
    CHECK(result.value->subordinate_tasks[0].intent.objective_position !=
          result.value->subordinate_tasks[1].intent.objective_position);
    CHECK(result.value->subordinate_tasks[2].action == c::TaskKind::Reserve);
    f.memory = *result.value->next_memory;
    f.statuses[0].panic = true;
    result = c::PartBrain{}.Think(f.Context(20));
    REQUIRE(result.value);
    CHECK(result.value->next_memory->state == c::FsmState::Supporting);
    CHECK(result.value->subordinate_tasks[2].action == c::TaskKind::Support);
    CHECK(std::any_of(result.value->reports.begin(), result.value->reports.end(),
                      [](auto &r) { return r.kind == c::ReportKind::NeedSupport; }));
}
TEST_CASE("part_fsm.expiry_loss_and_withdrawal") {
    test::UpperBrainFixture f(c::Level::Part);
    f.tasks[0].action = c::TaskKind::Withdraw;
    auto result = c::PartBrain{}.Think(f.Context());
    REQUIRE(result.value);
    for (auto &t : result.value->subordinate_tasks)
        CHECK(t.action == c::TaskKind::Withdraw);
    f.tasks[0].expiry_tick = 1;
    result = c::PartBrain{}.Think(f.Context(1));
    REQUIRE(result.value);
    CHECK(result.value->next_memory->task_status == c::TaskStatus::Cancelled);
    for (auto &t : result.value->subordinate_tasks)
        CHECK(t.action == c::TaskKind::HoldArea);
    for (auto &s : f.statuses)
        s.living = 0;
    result = c::PartBrain{}.Think(f.Context(2));
    REQUIRE(result.value);
    CHECK(result.value->subordinate_tasks.empty());
    CHECK(c::PartBrain{}.Think({}).status == c::StubStatus::InvalidInput);
}

TEST_CASE("part_fsm.answers_a_live_group_request_then_recalls_the_reserve") {
    test::UpperBrainFixture f(c::Level::Part);
    const auto requesting_group = f.children[1].id;
    const auto reserve = f.children[2].id;
    c::SituationReport report;
    report.kind = c::ReportKind::NeedSupport;
    report.sender = requesting_group;
    report.recipient = f.node.id;
    report.observed_tick = 10;
    report.created_tick = 10;
    const auto think = [&](Tick tick, std::span<const c::CommandTask> previous = {}) {
        auto context = f.Context(tick);
        context.reports = std::span{&report, 1};
        context.previous_subordinate_tasks = previous;
        return c::PartBrain{}.Think(context);
    };
    const auto first = think(11);
    REQUIRE(first.value);
    const auto assigned = std::ranges::find(first.value->subordinate_tasks, reserve, &c::CommandTask::recipient);
    REQUIRE(assigned != first.value->subordinate_tasks.end());
    CHECK(assigned->action == c::TaskKind::Support);
    CHECK(assigned->intent.target_command == requesting_group);
    CHECK(assigned->intent.objective_position == f.statuses[1].pose.position);
    CHECK(first.value->subordinate_tasks[0].intent.target_regiment == RegimentId{2});

    f.statuses[1].pose.position.x += 8.f;
    f.memory = *first.value->next_memory;
    const auto active = think(12, first.value->subordinate_tasks);
    REQUIRE(active.value);
    const auto kept = std::ranges::find(active.value->subordinate_tasks, reserve, &c::CommandTask::recipient);
    REQUIRE(kept != active.value->subordinate_tasks.end());
    CHECK(kept->intent == assigned->intent);

    f.memory = *active.value->next_memory;
    const auto recalled = think(211, active.value->subordinate_tasks);
    REQUIRE(recalled.value);
    const auto rested = std::ranges::find(recalled.value->subordinate_tasks, reserve, &c::CommandTask::recipient);
    REQUIRE(rested != recalled.value->subordinate_tasks.end());
    CHECK(rested->action == c::TaskKind::Reserve);
    CHECK_FALSE(rested->intent.target_command);
}

TEST_CASE("part_fsm.forwards_the_ordered_support_recipient") {
    test::UpperBrainFixture f(c::Level::Part);
    auto &task = f.tasks[0];
    task.action = c::TaskKind::Support;
    task.intent.target_command = {50};
    task.intent.target_regiment = {4};
    task.intent.objective_position = {9, 0, 0};
    const auto support = c::PartBrain{}.Think(f.Context());
    REQUIRE(support.value);
    REQUIRE(support.value->subordinate_tasks.size() == 3);
    for (const auto &group : support.value->subordinate_tasks) {
        if (group.recipient == f.children[2].id)
            continue;
        CHECK(group.action == c::TaskKind::Support);
        CHECK(group.intent.target_command == c::NodeId{50});
        CHECK(group.intent.target_regiment == RegimentId{4});
    }
}
