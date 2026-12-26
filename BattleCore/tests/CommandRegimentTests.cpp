#include "CommandSupport.h"
#include "battle/command/Runtime.h"
#include "doctest.h"
using namespace battle;
namespace c = battle::command;
namespace {
struct BrainFixture : test::CommandFixture {
    c::LocalSituation situation;
    c::BrainMemory memory;
    std::vector<c::CommandTask> tasks;
    BrainFixture() {
        situation = *c::BuildSituation(world, hierarchy, {4}, 0).value;
        c::CommandTask task;
        task.id = {1};
        task.issuer = {3};
        task.recipient = {4};
        task.status = c::TaskStatus::Active;
        task.action = c::TaskKind::HoldArea;
        task.intent.objective_position = situation.own.pose.position;
        tasks.push_back(task);
    }
    c::BrainContext Context(Tick tick = 0) {
        situation.tick = tick;
        c::BrainContext context;
        context.tick = tick;
        context.node = &hierarchy.nodes.back();
        context.profile = &hierarchy.officers.back();
        context.situation = &situation;
        context.memory = &memory;
        context.orders = tasks;
        context.current_formation = world.regiments[0].formation;
        context.tactical_command = world.scenario.rules.tactical_command;
        return context;
    }
    c::DecisionProposal Think(Tick tick = 0) {
        auto result = c::RegimentBrain{}.Think(Context(tick));
        REQUIRE(result.status == c::StubStatus::Ready);
        REQUIRE(result.value);
        REQUIRE(result.value->next_memory);
        memory = *result.value->next_memory;
        return *result.value;
    }
};
} // namespace
TEST_CASE("regiment_fsm.hold_move_completion_and_reports") {
    BrainFixture f;
    auto hold = f.Think();
    REQUIRE(hold.execution_order);
    CHECK(hold.execution_order->type == OrderType::Hold);
    CHECK(f.memory.state == c::FsmState::Holding);
    f.tasks[0].id = {2};
    f.tasks[0].action = c::TaskKind::MoveToArea;
    f.tasks[0].intent.objective_position = {-5, 0, 0};
    auto move = f.Think(1);
    REQUIRE(move.execution_order);
    CHECK(move.execution_order->type == OrderType::MoveTo);
    f.situation.own.pose.position = {-5, 0, 0};
    auto complete = f.Think(2);
    CHECK(f.memory.state == c::FsmState::Complete);
    CHECK(f.memory.task_status == c::TaskStatus::Completed);
    CHECK(std::any_of(complete.reports.begin(), complete.reports.end(),
                      [](auto &r) { return r.kind == c::ReportKind::TaskCompleted; }));
    auto repeat = f.Think(3);
    CHECK(repeat.reports.empty());
}
TEST_CASE("regiment_fsm.attack_loss_panic_and_authority") {
    BrainFixture f;
    f.tasks[0].action = c::TaskKind::Attack;
    f.tasks[0].intent.target_regiment = {2};
    auto attack = f.Think();
    REQUIRE(attack.execution_order);
    CHECK(attack.execution_order->type == OrderType::Attack);
    CHECK(attack.execution_order->target_regiment.value == 2);
    f.situation.contacts.clear();
    auto lost = f.Think(1);
    CHECK(f.memory.state == c::FsmState::Failed);
    REQUIRE(lost.execution_order);
    CHECK(lost.execution_order->type == OrderType::Hold);
    f.situation.own.panic = true;
    auto panic = f.Think(2);
    CHECK(f.memory.state == c::FsmState::Withdrawing);
    REQUIRE(panic.execution_order);
    CHECK(panic.execution_order->type == OrderType::Withdraw);
    CHECK(panic.execution_order->point == f.situation.rally_point);
    BrainFixture strict;
    strict.hierarchy.officers.back().aggression = 1;
    strict.hierarchy.officers.back().initiative = 1;
    auto defence = strict.Think();
    CHECK(defence.execution_order->type == OrderType::Hold);
}
TEST_CASE("regiment_fsm.priority_time_and_new_order_interrupt") {
    BrainFixture f;
    f.hierarchy.officers.back().minimum_commitment_ticks = 100;
    f.Think();
    auto task = f.tasks[0];
    task.id = {2};
    task.priority = 10;
    task.action = c::TaskKind::MoveToArea;
    task.intent.objective_position = {0, 5, 0};
    task.not_before_tick = 5;
    f.tasks.push_back(task);
    CHECK(f.Think(4).execution_order->type == OrderType::Hold);
    CHECK(f.Think(5).execution_order->type == OrderType::MoveTo);
    f.tasks[1].expiry_tick = 6;
    f.Think(6);
    CHECK(f.memory.active_task.value == 1); // Lower still-active order resumes.
    f.tasks.resize(1);
    f.tasks[0].expiry_tick = 7;
    f.Think(7);
    CHECK(f.memory.task_status == c::TaskStatus::Cancelled);
}
TEST_CASE("regiment_fsm.flank_and_reform") {
    BrainFixture f;
    f.tasks[0].action = c::TaskKind::Flank;
    f.tasks[0].intent.target_regiment = {2};
    auto flank = f.Think();
    REQUIRE(flank.execution_order);
    CHECK(flank.execution_order->type == OrderType::MoveTo);
    CHECK(flank.execution_order->point.y != 0);
    f.situation.own.pose.position = flank.execution_order->point;
    auto attack = f.Think(1);
    CHECK(attack.execution_order->type == OrderType::Attack);
    BrainFixture reform;
    reform.tasks[0].action = c::TaskKind::Reform;
    reform.Think();
    CHECK(reform.memory.state == c::FsmState::Failed);
    reform.tasks[0].id = {2};
    reform.tasks[0].formation_columns = 2;
    auto proposal = reform.Think(1);
    REQUIRE(proposal.regiment_directives);
    REQUIRE(proposal.regiment_directives->formation);
    CHECK(proposal.regiment_directives->formation->columns == 2);
}
TEST_CASE("regiment_fsm.rejects_bad_context_and_scores_legal_options") {
    CHECK(c::RegimentBrain{}.Think({}).status == c::StubStatus::InvalidInput);
    BrainFixture f;
    auto context = f.Context();
    context.node = &f.hierarchy.nodes[0];
    CHECK(c::RegimentBrain{}.Think(context).status == c::StubStatus::InvalidInput);
    c::TacticalOption option;
    option.action = c::TaskKind::Attack;
    std::vector<c::TacticalOption> options{option};
    const std::vector<float> features{4, 2, 10};
    c::EvaluationRequest request;
    request.feature_schema = 1;
    request.features = features;
    request.options = options;
    auto scores = c::RulesEvaluatorStub{}.Evaluate(request);
    REQUIRE(scores.status == c::StubStatus::Ready);
    REQUIRE(scores.value);
    REQUIRE(scores.value->size() == 1);
    CHECK((*scores.value)[0].option_index == 0);
    CHECK(std::isfinite((*scores.value)[0].utility));
}

TEST_CASE("regiment_fsm.holds_a_planned_support_position_through_friendly_contact_changes") {
    BrainFixture f;
    auto &task = f.tasks[0];
    task.action = c::TaskKind::Support;
    task.intent.target_command = {3};
    task.intent.target_regiment = {20};
    task.intent.objective_position = {5, 2, 0};
    c::KnownContact lead;
    lead.regiment = {20};
    lead.allegiance = c::Allegiance::Friendly;
    lead.confidence = 1;
    lead.estimated_pose.position = {2, 0, 0};
    f.situation.contacts.push_back(lead);

    const auto move = f.Think();
    REQUIRE(move.execution_order);
    CHECK(move.execution_order->type == OrderType::MoveTo);
    CHECK(move.execution_order->point == task.intent.objective_position);

    f.situation.own.pose.position = task.intent.objective_position;
    f.situation.contacts.clear();
    const auto hold = f.Think(1);
    REQUIRE(hold.execution_order);
    CHECK(hold.execution_order->type == OrderType::Hold);
    CHECK(f.memory.state == c::FsmState::Supporting);
    CHECK(f.memory.task_status == c::TaskStatus::Active);
}

TEST_CASE("regiment_fsm.uses_a_planned_flank_outside_its_own_sight") {
    BrainFixture f;
    auto &task = f.tasks[0];
    task.action = c::TaskKind::Flank;
    task.intent.target_regiment = {2};
    task.intent.flank_waypoint = Pose{{1, 5, 0}, 0};
    task.authority.may_pursue = true;
    auto target = f.situation.contacts.front();
    f.situation.contacts.clear();

    const auto move = f.Think();
    REQUIRE(move.execution_order);
    CHECK(move.execution_order->type == OrderType::MoveTo);
    CHECK(move.execution_order->point == task.intent.flank_waypoint->position);

    f.situation.own.pose = *task.intent.flank_waypoint;
    const auto at_waypoint = f.Think(1);
    REQUIRE(at_waypoint.execution_order);
    CHECK(at_waypoint.execution_order->type == OrderType::Hold);

    f.situation.contacts.push_back(target);
    const auto visible = f.Think(2);
    REQUIRE(visible.execution_order);
    CHECK(visible.execution_order->type == OrderType::Attack);
    f.situation.own.pose.position.x += 3.f;
    f.situation.contacts.clear();
    f.Think(3);
    f.situation.contacts.push_back(target);
    const auto reacquired = f.Think(4);
    REQUIRE(reacquired.execution_order);
    CHECK(reacquired.execution_order->type == OrderType::Attack);
}

TEST_CASE("regiment_fsm.keeps_the_attack_order_point_for_the_same_moving_target") {
    BrainFixture f;
    f.tasks[0].action = c::TaskKind::Attack;
    f.tasks[0].intent.target_regiment = {2};
    const auto original = f.Think();
    REQUIRE(original.execution_order);
    REQUIRE(f.situation.contacts.size() == 1);
    f.situation.contacts.front().estimated_pose.position.x += 3.f;
    const auto repeat = f.Think(1);
    REQUIRE(repeat.execution_order);
    CHECK(repeat.execution_order->type == OrderType::Attack);
    CHECK(repeat.execution_order->point == original.execution_order->point);
}

TEST_CASE("regiment_fsm.an_idle_regiment_takes_a_viable_visible_opportunity") {
    BrainFixture f;
    f.tasks.clear();
    auto &profile = f.hierarchy.officers.back();
    profile.initiative = 1.f;
    profile.aggression = 1.f;
    f.situation.contacts.clear();
    c::KnownContact enemy;
    enemy.regiment = {2};
    enemy.allegiance = c::Allegiance::Enemy;
    enemy.team = 1;
    enemy.confidence = 1.f;
    enemy.estimated_strength = 40.f;
    enemy.estimated_pose.position = {1, 0, 0};
    f.situation.contacts.push_back(enemy);
    enemy.regiment = {3};
    enemy.estimated_strength = 2.f;
    enemy.estimated_pose.position = {7, 0, 0};
    f.situation.contacts.push_back(enemy);

    const auto attack = f.Think();
    REQUIRE(attack.execution_order);
    CHECK(attack.execution_order->type == OrderType::Attack);
    CHECK(attack.execution_order->target_regiment == RegimentId{3});

    enemy.regiment = {4};
    enemy.estimated_strength = 1.f;
    enemy.estimated_pose.position = {3, 0, 0};
    f.situation.contacts.push_back(enemy);
    std::reverse(f.situation.contacts.begin(), f.situation.contacts.end());
    const auto stays_engaged = f.Think(1);
    REQUIRE(stays_engaged.execution_order);
    CHECK(stays_engaged.execution_order->target_regiment == RegimentId{3});
    CHECK(stays_engaged.execution_order->point == attack.execution_order->point);

    auto unseen = std::ranges::find(f.situation.contacts, RegimentId{3}, &c::KnownContact::regiment);
    REQUIRE(unseen != f.situation.contacts.end());
    unseen->source = c::ObservationSource::Memory;
    const auto visible = f.Think(2);
    REQUIRE(visible.execution_order);
    CHECK(visible.execution_order->target_regiment == RegimentId{4});

    c::CommandTask order;
    order.id = {1};
    order.recipient = {4};
    order.priority = PlayerOrderPriority;
    order.action = c::TaskKind::HoldArea;
    order.intent.objective_position = f.situation.own.pose.position;
    f.tasks.push_back(order);
    const auto holds = f.Think(3);
    REQUIRE(holds.execution_order);
    CHECK(holds.execution_order->type == OrderType::Hold);
    CHECK(holds.execution_order->priority == PlayerOrderPriority);
}

TEST_CASE("regiment_fsm.commitment_cannot_keep_an_attack_after_contact_is_lost") {
    BrainFixture f;
    auto &task = f.tasks[0];
    task.action = c::TaskKind::Attack;
    task.intent.target_regiment = {2};
    task.authority.may_pursue = true;
    f.hierarchy.officers.back().minimum_commitment_ticks = 100;
    REQUIRE(f.Think().execution_order->type == OrderType::Attack);

    f.situation.contacts.clear();
    const auto lost = f.Think(1);
    REQUIRE(lost.execution_order);
    CHECK(lost.execution_order->type == OrderType::Hold);
    CHECK_FALSE(lost.execution_order->target_regiment);
    CHECK(f.memory.state == c::FsmState::Regrouping);
}

TEST_CASE("regiment_fsm.stable_assignment") {
    BrainFixture f;
    f.world.scenario.rules.tactical_command = true;
    f.tasks.clear();
    auto &profile = f.hierarchy.officers.back();
    profile.initiative = profile.aggression = 1.f;
    profile.minimum_commitment_ticks = 0;
    auto enemy = f.situation.contacts.front();
    enemy.source = c::ObservationSource::Direct;
    enemy.estimated_strength = 2.f;
    enemy.estimated_pose.position = f.situation.own.pose.position + Vec3{5.f, 0.f, 0.f};
    auto challenger = enemy;
    challenger.regiment = {3};
    f.situation.contacts = {enemy, challenger};
    const auto original = f.Think();
    REQUIRE(original.execution_order);
    CHECK(original.execution_order->target_regiment == RegimentId{2});

    auto &other = f.situation.contacts[1];
    other.estimated_strength = 1.99f;
    CHECK(f.Think(10).execution_order->target_regiment == RegimentId{2});
    CHECK(f.Think(20).execution_order->target_regiment == RegimentId{2});
    other.estimated_strength = 1.f;
    CHECK(f.Think(30).execution_order->target_regiment == RegimentId{2});
    other.estimated_strength = 2.01f;
    CHECK(f.Think(40).execution_order->target_regiment == RegimentId{2});
    other.estimated_strength = 1.f;
    CHECK(f.Think(50).execution_order->target_regiment == RegimentId{2});
    CHECK(f.Think(60).execution_order->target_regiment == RegimentId{3});

    f.situation.contacts.pop_back();
    const auto lost = f.Think(61);
    CHECK(lost.execution_order->target_regiment == RegimentId{2});
    CHECK(lost.explanation != original.explanation);
    f.situation.own.panic = true;
    const auto panic = f.Think(62);
    CHECK(panic.execution_order->type == OrderType::Withdraw);
    CHECK(panic.explanation != lost.explanation);
}

TEST_CASE("regiment_fsm.generated_station_change_requires_two_consistent_decisions") {
    BrainFixture f;
    f.world.scenario.rules.tactical_command = true;
    const auto own = f.situation.own.pose.position;
    auto &first = f.tasks.front();
    first.parent_task = {20};
    first.action = c::TaskKind::MoveToArea;
    first.intent.objective_position = own + Vec3{10.f, 0.f, 0.f};
    REQUIRE(f.Think().source_task == c::TaskId{1});

    auto replacement = first;
    replacement.id = {2};
    replacement.intent.objective_position = own + Vec3{10.f, .2f, 0.f};
    f.tasks.push_back(replacement);
    CHECK(f.Think(10).source_task == c::TaskId{1});
    CHECK(f.Think(20).source_task == c::TaskId{1});
    replacement.id = {3};
    replacement.intent.objective_position = own + Vec3{10.f, 5.f, 0.f};
    f.tasks.push_back(replacement);
    CHECK(f.Think(30).source_task == c::TaskId{1});
    CHECK(f.Think(40).source_task == c::TaskId{1});

    replacement.id = {4};
    replacement.intent.objective_position = own + Vec3{9.5f, 1.3f, 0.f};
    f.tasks.push_back(replacement);
    CHECK(f.Think(50).source_task == c::TaskId{1});
    CHECK(f.Think(60).source_task == c::TaskId{1});

    replacement.id = {5};
    replacement.intent.objective_position = own + Vec3{6.f, 1.f, 0.f};
    f.tasks.push_back(replacement);
    CHECK(f.Think(70).source_task == c::TaskId{1});
    f.situation.own.pose.position = own + Vec3{7.9f, 0.f, 0.f};
    CHECK(f.Think(80).source_task == c::TaskId{1});
    f.situation.own.pose.position = own;
    CHECK(f.Think(90).source_task == c::TaskId{1});
    CHECK(f.Think(100).source_task == c::TaskId{5});

    auto explicit_order = replacement;
    explicit_order.id = {6};
    explicit_order.priority = PlayerOrderPriority;
    explicit_order.intent.objective_position = own + Vec3{5.f, -5.f, 0.f};
    f.tasks.push_back(explicit_order);
    CHECK(f.Think(101).source_task == c::TaskId{6});
}

TEST_CASE("regiment_fsm.front_assignment_honors_facing_and_relief_at_the_same_post") {
    BrainFixture f;
    f.world.scenario.rules.tactical_command = true;
    const auto own = f.situation.own.pose.position;
    auto &first = f.tasks.front();
    first.parent_task = {20};
    first.action = c::TaskKind::Defend;
    first.intent.objective_position = own + Vec3{5.f, 0.f, 0.f};
    first.front_assignments.push_back({.regiment = {1}, .post = {first.intent.objective_position, 0.f}});
    REQUIRE(f.Think().source_task == c::TaskId{1});

    auto turned = first;
    turned.id = {2};
    turned.front_assignments.front().post.yaw = Pi / 2.f;
    f.tasks.push_back(turned);
    CHECK(f.Think(10).source_task == c::TaskId{2});

    auto relief = turned;
    relief.id = {3};
    relief.front_assignments.front().relieves = {3};
    f.tasks.push_back(relief);
    CHECK(f.Think(20).source_task == c::TaskId{3});
}

TEST_CASE("regiment_fsm.generated_front_post_change_must_improve_twice") {
    BrainFixture f;
    f.world.scenario.rules.tactical_command = true;
    const auto own = f.situation.own.pose.position;
    auto &first = f.tasks.front();
    first.parent_task = {20};
    first.action = c::TaskKind::Defend;
    first.intent.objective_position = own + Vec3{10.f, 0.f, 0.f};
    first.front_assignments.push_back({.regiment = {1}, .segment = 2,
                                       .post = {first.intent.objective_position, Pi / 4.f}});
    auto candidate = first;
    REQUIRE(f.Think().source_task == c::TaskId{1});

    const auto issue_post = [&](c::TaskId id, Vec3 offset) {
        candidate.id = id;
        // Generated leaf tasks carry their station in both the intent and frontage slot.
        candidate.intent.objective_position = candidate.front_assignments.front().post.position = own + offset;
        f.tasks.push_back(candidate);
    };
    issue_post({2}, {10.f, 5.f, 0.f});
    CHECK(f.Think(10).source_task == c::TaskId{1});
    CHECK(f.Think(20).source_task == c::TaskId{1});

    issue_post({3}, {9.5f, 1.3f, 0.f});
    CHECK(f.Think(30).source_task == c::TaskId{1});
    CHECK(f.Think(40).source_task == c::TaskId{1});

    issue_post({4}, {6.f, 1.f, 0.f});
    CHECK(f.Think(50).source_task == c::TaskId{1});
    issue_post({5}, {6.f, 1.5f, 0.f});
    const auto better = f.Think(60);
    CHECK(better.source_task == c::TaskId{5});
    CHECK(better.execution_order->point == (own + Vec3{6.f, 1.5f, 0.f}));
}

TEST_CASE("regiment_fsm.front_assignment_executes_the_authorized_advance") {
    BrainFixture f;
    f.world.scenario.rules.tactical_command = true;
    const auto own = f.situation.own.pose.position;
    auto &first = f.tasks.front();
    first.parent_task = {20};
    first.action = c::TaskKind::Defend;
    first.intent.objective_position = own;
    first.front_assignments.push_back({.regiment = {1}, .post = {own, 0.f},
                                       .advance_goal = own + Vec3{8.f, 0.f, 0.f}});
    REQUIRE(f.Think().execution_order->type == OrderType::Hold);

    auto advance = first;
    advance.id = {2};
    advance.intent.objective_position = *advance.front_assignments.front().advance_goal;
    SUBCASE("the same deployment post") {}
    SUBCASE("the issuer updated the deployment post before releasing the push") {
        advance.front_assignments.front().post.position = own + Vec3{0.f, .5f, 0.f};
    }
    f.tasks.push_back(advance);
    const auto order = f.Think(10);
    CHECK(order.source_task == c::TaskId{2});
    CHECK(order.execution_order->type == OrderType::MoveTo);
    CHECK(order.execution_order->point == advance.intent.objective_position);
}

TEST_CASE("regiment_fsm.approaches_a_new_group_attack_assignment_until_contact") {
    BrainFixture f;
    auto enemy = f.situation.contacts.front();
    enemy.estimated_pose.position = {60, 0, 0};
    f.situation.contacts.clear();
    auto &task = f.tasks.front();
    task.action = c::TaskKind::Attack;
    task.parent_task = {10};
    task.created_tick = 20;
    task.intent.target_regiment = enemy.regiment;
    task.intent.objective_position = {60, 0, 0};
    task.intent.objective_radius_m = 4;
    task.authority.initiative = c::InitiativePolicy::WithinIntent;
    task.authority.may_pursue = true;
    task.authority.pursuit_limit_m = 30;

    bool route_available = true;
    const auto think = [&](Tick tick) {
        auto context = f.Context(tick);
        context.parent_level = c::Level::Group;
        context.can_stage = [&](c::NodeId, Vec3) { return route_available; };
        const auto result = c::RegimentBrain{}.Think(context);
        REQUIRE(result.value);
        REQUIRE(result.value->next_memory);
        REQUIRE(result.value->execution_order);
        f.memory = *result.value->next_memory;
        return *result.value->execution_order;
    };

    SUBCASE("a fresh assignment authorizes movement before local sight") {
        const auto approach = think(22);
        CHECK(approach.type == OrderType::MoveTo);
        CHECK(Distance(approach.point, Vec3{60, 0, 0}) <= 4.f);
        CHECK_FALSE(approach.target_regiment);

        f.situation.own.pose.position = {24, 0, 0};
        const auto en_route = think(220);
        CHECK(en_route.type == OrderType::MoveTo);
        CHECK(en_route.point == approach.point);

        f.situation.contacts.push_back(enemy);
        const auto attack = think(260);
        CHECK(attack.type == OrderType::Attack);
        CHECK(attack.target_regiment == enemy.regiment);
    }
    SUBCASE("arrival without contact does not start a search") {
        REQUIRE(think(22).type == OrderType::MoveTo);
        f.situation.own.pose.position = {57, 0, 0};
        const auto arrived = think(300);
        CHECK(arrived.type == OrderType::Hold);
        CHECK_FALSE(arrived.target_regiment);
        CHECK(f.memory.task_status == c::TaskStatus::Active);
    }
    SUBCASE("an old assignment does not initiate a new approach") {
        CHECK(think(220).type == OrderType::Hold);
    }
    SUBCASE("an unreachable approach leaves the regiment in place") {
        route_available = false;
        CHECK(think(22).type == OrderType::Hold);
    }
    SUBCASE("a temporary blockage can clear while the report is still fresh") {
        f.hierarchy.officers.back().reevaluation_ticks = 40;
        route_available = false;
        REQUIRE(think(22).type == OrderType::Hold);
        route_available = true;
        CHECK(think(23).type == OrderType::Hold);
        CHECK(think(40).type == OrderType::MoveTo);
    }
    SUBCASE("a narrow pursuit grant bounds the approach point") {
        task.authority.pursuit_limit_m = 2.f;
        const auto approach = think(22);
        REQUIRE(approach.type == OrderType::MoveTo);
        CHECK(Distance(approach.point, Vec3{60, 0, 0}) <= 2.f);
    }
    SUBCASE("pursuit limits still exclude an enemy seen outside the assignment") {
        enemy.estimated_pose.position = {100, 0, 0};
        f.situation.contacts.push_back(enemy);
        CHECK(think(22).type == OrderType::Hold);
    }
    SUBCASE("pursuit authority remains required") {
        task.authority.may_pursue = false;
        CHECK(think(22).type == OrderType::Hold);
    }
    SUBCASE("awaiting orders does not extend an attack beyond sight") {
        task.authority.initiative = c::InitiativePolicy::AwaitOrders;
        CHECK(think(22).type == OrderType::Hold);
    }
    SUBCASE("a player assignment keeps its existing behavior") {
        task.priority = PlayerOrderPriority;
        CHECK(think(22).type == OrderType::Hold);
    }
}

TEST_CASE("runtime.a_reported_attack_uses_march_passage_and_does_not_repeat_a_failed_approach") {
    test::CommandFixture fixture;
    auto scenario = fixture.world.scenario;
    scenario.rules.adaptive_battle = scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.regiments.back().pose.position.x = 40.f;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto hierarchy = fixture.hierarchy;
    hierarchy.nodes.erase(hierarchy.nodes.begin(), hierarchy.nodes.begin() + 2);
    hierarchy.nodes.front().parent = {};
    hierarchy.officers.erase(hierarchy.officers.begin(), hierarchy.officers.begin() + 2);
    hierarchy.officers.back().command_radius_m = 6.f;
    hierarchy.officers.back().minimum_commitment_ticks = 0;
    hierarchy.officers.back().reevaluation_ticks = 5;
    c::CommandTask mission;
    mission.id = {10};
    mission.recipient = {3};
    mission.action = c::TaskKind::HoldArea;
    mission.intent.objective_position = scenario.regiments.front().pose.position;
    scenario.command_setup = c::CommandSetup{std::move(hierarchy), {mission}};

    bool ally_on_route = false;
    SUBCASE("the assigned march can pass a friendly formation") { ally_on_route = true; }
    SUBCASE("a physically rejected march is not automatically repeated") {}
    if (ally_on_route) {
        auto ally = scenario.regiments.front();
        ally.id = {3};
        ally.pose.position = {0, 0, 0};
        scenario.regiments.push_back(ally);
        auto soldier = scenario.units.front();
        soldier.id = {9};
        soldier.regiment = ally.id;
        soldier.pose = ally.pose;
        scenario.units.push_back(soldier);
    }

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = *FindRegiment(world, {1});
    FlatNavigationService navigation;
    c::CommandTask attack;
    attack.recipient = {4};
    attack.issuer = {3};
    attack.parent_task = mission.id;
    attack.action = c::TaskKind::Attack;
    attack.priority = 10;
    attack.intent.target_regiment = {2};
    attack.intent.objective_position = {40, 0, 0};
    attack.intent.objective_radius_m = 4;
    attack.authority.initiative = c::InitiativePolicy::WithinIntent;
    attack.authority.may_pursue = true;
    REQUIRE(c::SubmitTask(world, attack).value);
    REQUIRE(Step(world, {}, {}, navigation));
    REQUIRE(regiment.order);
    REQUIRE(regiment.order->type == OrderType::MoveTo);
    REQUIRE(regiment.order->status == OrderStatus::Active);
    REQUIRE_FALSE(regiment.route.empty());
    if (ally_on_route)
        return;

    // Present the result of a movement rejection to the next command tick.
    regiment.order->status = OrderStatus::Failed;
    regiment.route.clear();
    regiment.waypoint = 0;
    for (int i = 0; i < 10; ++i) {
        REQUIRE(Step(world, {}, {}, navigation));
        REQUIRE(regiment.order);
        CHECK(regiment.order->type == OrderType::Hold);
    }
}
