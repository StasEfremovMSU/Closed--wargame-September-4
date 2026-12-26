#include "TestSupport.h"
#include "ReplayIo.h"
#include "doctest.h"
#include "battle/command/FrontPlan.h"
#include "battle/Formation.h"

using namespace battle;
namespace c = battle::command;

namespace {
Scenario FrontScenario(bool with_part = false) {
    auto scenario = test::Duel(4);
    scenario.rules.tactical_command = true;
    scenario.regiments[0].pose.position = {-25, -5, 0};
    scenario.regiments[1].pose.position = {35, 0, 0};
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto reg = scenario.regiments[0];
    reg.id = {3};
    reg.pose.position.y = 5.f;
    scenario.regiments.push_back(reg);
    auto unit = scenario.units.front();
    unit.id = {9};
    unit.regiment = reg.id;
    unit.pose = reg.pose;
    scenario.units.push_back(unit);
    scenario.officers = {{{1}, {1}, 2}, {{2}, {2}, 1}, {{3}, {3}, 1}, {{4}, {4}, 2}, {{9}, {9}, 2}};
    auto &setup = scenario.command_setup.emplace();
    setup.hierarchy.nodes = {{
        .id={10}, .level=c::Level::Army, .commander={1}, .children={with_part ? c::NodeId{11} : c::NodeId{12}}},
        {.id={12}, .parent={with_part ? 11u : 10u}, .level=c::Level::Group, .commander={2}, .children={{13}, {14}}},
        {.id={13}, .parent={12}, .level=c::Level::Regiment, .commander={4}, .regiment={1}},
        {.id={14}, .parent={12}, .level=c::Level::Regiment, .commander={9}, .regiment={3}},
    };
    if (with_part)
        setup.hierarchy.nodes.insert(setup.hierarchy.nodes.begin() + 1,
            {.id={11}, .parent={10}, .level=c::Level::Part, .commander={3}, .children={{12}}});
    for (const auto &node : setup.hierarchy.nodes)
        setup.hierarchy.officers.push_back({.officer=node.commander, .command_radius_m=80});
    return scenario;
}

void FrontStep(World &world, const NavigationService &nav, uint64_t sequence, Command input) {
    const CommandEnvelope envelope{world.tick, sequence, input};
    REQUIRE(Step(world, {&envelope, 1}, {}, nav));
}
} // namespace

TEST_CASE("front_plan.preview_dispatch_and_legacy") {
    bool with_part = false;
    SUBCASE("army to group") {}
    SUBCASE("army to part to group") { with_part = true; }
    auto created = CreateWorld(FrontScenario(with_part), 52);
    REQUIRE(created);
    auto &world = created.value;
    const FlatNavigationService nav;
    FrontStep(world, nav, 1, Command{.kind=CommandKind::AcquireControl, .unit={1}});
    const c::FrontOrder front{.vertices={{-9,-14,0}, {-9,0,0}, {-7,14,0}}, .enemy_side=c::FrontSide::Right};
    const auto unchanged = StateHash(world);
    const auto plan = c::PreviewFrontOrder(world, {1}, front);
    CHECK(StateHash(world) == unchanged);
    REQUIRE(plan.accepted);
    REQUIRE(plan.assignments.size() == 2);
    CHECK(plan.assignments[0].post.position.y < plan.assignments[1].post.position.y);
    CHECK(Forward(plan.assignments[0].post.yaw).x > 0.9f);
    CHECK(plan.uncovered_m > 12.f);
    auto opposite = front;
    opposite.enemy_side = c::FrontSide::Left;
    const auto flipped = c::PreviewFrontOrder(world, {1}, opposite);
    REQUIRE(flipped.accepted);
    CHECK(Forward(flipped.assignments[0].post.yaw).x < -.9f);
    CHECK_FALSE(c::MakeFrontOrder(world, {2}, front));
    auto command = c::MakeFrontOrder(world, {1}, front);
    REQUIRE(command);
    FrontStep(world, nav, 2, *command);
    test::TempDir temp;
    const auto snapshot_path = temp.path / "front.json";
    REQUIRE(io::SaveSnapshot(snapshot_path, Capture(world)));
    const auto saved = io::LoadSnapshot(snapshot_path);
    REQUIRE(saved);
    const auto restored = Restore(saved.value);
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
    auto mismatched = Capture(world);
    mismatched.schema_version = 3;
    CHECK_FALSE(Restore(mismatched));
    for (unsigned i = 0; i < 145; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    for (const auto &assignment : plan.assignments) {
        const auto *own = FindRegiment(world, assignment.regiment);
        REQUIRE(own);
        REQUIRE(own->order);
        CHECK(Distance(own->order->point, assignment.post.position) < 3.1f);
        const auto node = std::ranges::find(world.command_state->hierarchy.nodes, own->id, &c::CommandNode::regiment);
        REQUIRE(node != world.command_state->hierarchy.nodes.end());
        const auto runtime = std::ranges::find(world.command_state->nodes, node->id, &c::NodeRuntime::node);
        REQUIRE(runtime != world.command_state->nodes.end());
        const auto active = std::ranges::find(runtime->orders, runtime->memory.active_task, &c::CommandTask::id);
        REQUIRE(active != runtime->orders.end());
        REQUIRE(active->player_revision);
        CHECK(active->player_revision->sequence == 2);
    }
    auto legacy_scenario = FrontScenario(with_part);
    legacy_scenario.rules.tactical_command = false;
    auto legacy_world = CreateWorld(legacy_scenario, 52);
    REQUIRE(legacy_world);
    FrontStep(legacy_world.value, nav, 1, Command{.kind=CommandKind::AcquireControl, .unit={1}});
    CHECK_FALSE(c::MakeFrontOrder(legacy_world.value, {1}, front));
    REQUIRE(io::SaveSnapshot(snapshot_path, Capture(legacy_world.value)));
    const auto legacy = io::LoadSnapshot(snapshot_path);
    REQUIRE(legacy);
    CHECK(StateHash(legacy.value.state) == StateHash(legacy_world.value));
}

TEST_CASE("front_plan.reports_blocked_intervals_and_rejects_bad_geometry") {
    auto scenario = FrontScenario();
    scenario.obstacles.push_back({-10, -2, -8, 2});
    auto made = CreateWorld(scenario, 52);
    REQUIRE(made);
    auto &world = made.value;
    FrontStep(world, FlatNavigationService{}, 1, Command{.kind=CommandKind::AcquireControl, .unit={1}});
    const c::FrontOrder front{.vertices={{-9,-14,0}, {-9,14,0}}, .enemy_side=c::FrontSide::Right};
    const auto plan = c::PreviewFrontOrder(world, {1}, front);
    REQUIRE(plan.accepted);
    CHECK(std::ranges::any_of(plan.intervals, [](const auto &interval) {
        return !interval.available && !interval.reason.empty();
    }));
    CHECK(c::PreviewFrontOrder(world, {1}, {.vertices={{-9,0,0}}}).accepted);
    for (const auto &vertices : std::vector<std::vector<Vec3>>{
             {{-9,-14,0}, {-9,-13,0}},
             {{-12,-8,0}, {-8,8,0}, {-12,8,0}, {-8,-8,0}},
             std::vector<Vec3>(17, {-9,0,0})})
        CHECK_FALSE(c::PreviewFrontOrder(world, {1}, {.vertices=vertices}).accepted);
}

TEST_CASE("front_plan.autonomous_defense_dispatches_an_observed_line") {
    auto scenario = FrontScenario(true);
    for (auto &profile : scenario.command_setup->hierarchy.officers)
        profile.command_radius_m = 20.f;
    c::CommandTask defend;
    defend.recipient = {10};
    defend.action = c::TaskKind::Defend;
    defend.intent.objective_position = {-14, 0, 0};
    defend.intent.objective_radius_m = 2.f;
    scenario.command_setup->missions.push_back(defend);
    auto created = CreateWorld(scenario, 52);
    REQUIRE(created);
    auto &world = created.value;
    auto unseen = world;
    auto *unseen_red = FindRegiment(unseen, {2});
    const Vec3 shift{0, 45, 0};
    unseen_red->pose.position = unseen_red->pose.position + shift;
    for (auto soldier : unseen_red->units) {
        auto *unit = FindUnit(unseen, soldier);
        unit->pose.position = unit->pose.position + shift;
    }
    const FlatNavigationService nav;
    for (unsigned i = 0; i < 120; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(Step(unseen, {}, {}, nav));
    }
    const auto &orders = world.command_state->nodes.front().sent_tasks;
    REQUIRE(orders.size() == 1);
    REQUIRE(orders.front().front_assignments.size() == 2);
    CHECK(orders.front().front_assignments == unseen.command_state->nodes.front().sent_tasks.front().front_assignments);
    CHECK(orders.front().front_assignments[0].post.position.y < orders.front().front_assignments[1].post.position.y);
    for (const auto &slot : orders.front().front_assignments) {
        const auto *own = FindRegiment(world, slot.regiment);
        REQUIRE(own);
        REQUIRE(own->order);
        CHECK(Distance(own->order->point, slot.post.position) < 3.1f);
    }
}

TEST_CASE("front_plan.arrow_advances_after_deployment_under_the_same_revision") {
    auto made = CreateWorld(FrontScenario(), 52);
    REQUIRE(made);
    auto &world = made.value;
    const FlatNavigationService nav;
    FrontStep(world, nav, 1, Command{.kind=CommandKind::AcquireControl, .unit={1}});
    c::FrontOrder order;
    order.vertices = {{-16,-14,0}, {-16,14,0}};
    order.enemy_side = c::FrontSide::Right;
    order.arrows.push_back({0, {-8,0,0}});
    const auto plan = c::PreviewFrontOrder(world, {1}, order);
    REQUIRE(plan.accepted);
    REQUIRE(plan.assignments.size() == 2);
    REQUIRE(plan.assignments[0].advance_goal);
    REQUIRE(plan.assignments[1].advance_goal);
    const auto packet = c::MakeFrontOrder(world, {1}, order);
    REQUIRE(packet);
    FrontStep(world, nav, 2, *packet);
    for (unsigned i = 0; i < 245; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    for (const auto &slot : plan.assignments) {
        const auto *own = FindRegiment(world, slot.regiment);
        REQUIRE(own);
        CHECK(Distance(own->pose.position, *slot.advance_goal) < 3.2f);
    }
}

TEST_CASE("front_plan.explicit_placement_delivers_a_coordinated_fallback") {
    auto made = CreateWorld(FrontScenario(), 52);
    REQUIRE(made);
    auto &world = made.value;
    const FlatNavigationService nav;
    uint64_t sequence = 0;
    bool from_personal_order = false;
    SUBCASE("a regiment without a personal order") {}
    SUBCASE("a regiment with an earlier personal hold") { from_personal_order = true; }
    if (from_personal_order) {
        FrontStep(world, nav, ++sequence, Command{.kind=CommandKind::AcquireControl, .unit={4}});
        Command hold{.kind=CommandKind::IssueOrder, .unit={4}};
        hold.order = {.id={50}, .issuer={4}, .recipient={1}, .type=OrderType::HoldLine,
                      .priority=PlayerOrderPriority, .point=FindRegiment(world, {1})->pose.position};
        FrontStep(world, nav, ++sequence, hold);
        REQUIRE(HasPersonalOrder(*FindRegiment(world, {1})));
    }
    FrontStep(world, nav, ++sequence, Command{.kind=CommandKind::AcquireControl, .unit={2}});
    c::FrontOrder order;
    order.vertices = {{-32,-14,0}, {-32,0,0}, {-32,14,0}};
    order.enemy_side = c::FrontSide::Right;
    order.withdraw = true;
    if (from_personal_order) {
        const auto automatic = c::PreviewFrontOrder(world, {2}, order);
        CHECK(std::ranges::find(automatic.assignments, RegimentId{1}, &c::FrontAssignment::regiment) ==
              automatic.assignments.end());
    }
    order.placements.push_back({{1}, 1, .6f});
    const auto draft = c::PreviewFrontOrder(world, {2}, order);
    INFO(draft.reason);
    REQUIRE(draft.accepted);
    const auto chosen = std::ranges::find(draft.assignments, RegimentId{1}, &c::FrontAssignment::regiment);
    REQUIRE(chosen != draft.assignments.end());
    CHECK(chosen->segment == 1);
    CHECK(chosen->post.position.y == doctest::Approx(8.4f));
    auto invalid = order;
    invalid.placements.front().regiment = {2};
    CHECK_FALSE(c::MakeFrontOrder(world, {2}, invalid));
    const auto packet = c::MakeFrontOrder(world, {2}, order);
    REQUIRE(packet);
    FrontStep(world, nav, ++sequence, *packet);
    bool falling_back = false;
    for (unsigned i = 0; i < 180; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        const auto *own = FindRegiment(world, {1});
        if (own->order && own->order->type == OrderType::FallBack) {
            falling_back = true;
            CHECK(own->order->point == chosen->post.position);
        }
    }
    CHECK(falling_back);
}

TEST_CASE("front_plan.reserves_can_wait_at_an_authored_area") {
    auto made = CreateWorld(FrontScenario(), 52);
    REQUIRE(made);
    auto &world = made.value;
    FrontStep(world, FlatNavigationService{}, 1, Command{.kind=CommandKind::AcquireControl, .unit={2}});
    c::FrontOrder order;
    order.vertices = {{-12,-11,0}, {-12,11,0}};
    order.enemy_side = c::FrontSide::Right;
    order.reserve_area = Vec3{-20,8,0};
    order.reserve_regiments = {{3}};
    const auto draft = c::PreviewFrontOrder(world, {2}, order);
    REQUIRE(draft.accepted);
    REQUIRE(draft.assignments.size() == 2);
    CHECK(draft.assignments[1].reserve);
    CHECK(draft.assignments[1].post.position == *order.reserve_area);
    order.reserve_regiments.push_back({2});
    CHECK_FALSE(c::MakeFrontOrder(world, {2}, order));
}

TEST_CASE("front_plan.a_shared_segment_waits_for_the_adjacent_group") {
    auto scenario = FrontScenario();
    auto &nodes = scenario.command_setup->hierarchy.nodes;
    nodes[0].children.push_back({15});
    nodes[1].children.pop_back();
    nodes[3].parent = {15};
    nodes.push_back({.id={15}, .parent={10}, .level=c::Level::Group, .commander={3}, .children={{14}}});
    scenario.command_setup->hierarchy.officers.push_back({.officer={3}, .command_radius_m=80.f});
    scenario.regiments.back().pose.position.x = -43.f;
    scenario.units.back().pose.position.x = -43.f;
    auto made = CreateWorld(scenario, 52);
    REQUIRE(made);
    auto &world = made.value;
    const FlatNavigationService nav;
    FrontStep(world, nav, 1, Command{.kind=CommandKind::AcquireControl, .unit={1}});
    c::FrontOrder order{.vertices={{-18,-14,0}, {-18,14,0}}, .enemy_side=c::FrontSide::Right};
    order.arrows.push_back({0, {-7,0,0}});
    const auto plan = c::PreviewFrontOrder(world, {1}, order);
    REQUIRE(plan.accepted);
    REQUIRE(plan.assignments.size() == 2);
    const auto packet = c::MakeFrontOrder(world, {1}, order);
    REQUIRE(packet);
    FrontStep(world, nav, 2, *packet);
    const auto &first = plan.assignments.front();
    REQUIRE(first.advance_goal);
    bool released_early = false;
    for (unsigned i = 0; i < 500; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        if (Distance(FindRegiment(world, {3})->pose.position, plan.assignments.back().post.position) <= 3.f)
            break;
        const auto group = std::ranges::find(world.command_state->nodes, c::NodeId{12}, &c::NodeRuntime::node);
        REQUIRE(group != world.command_state->nodes.end());
        released_early |= std::ranges::any_of(group->sent_tasks, [&](const auto &task) {
            return task.intent.objective_position == *first.advance_goal;
        });
    }
    CHECK_FALSE(released_early);
    for (unsigned i = 0; i < 255; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    for (const auto &slot : plan.assignments) {
        REQUIRE(slot.advance_goal);
        CHECK(Distance(FindRegiment(world, slot.regiment)->pose.position, *slot.advance_goal) < 3.2f);
    }
}

TEST_CASE("front_plan.a_departed_regiment_releases_its_adjacent_dependency") {
    auto scenario = FrontScenario();
    scenario.rules.calm_ticks = 1000;
    auto made = CreateWorld(scenario, 52);
    REQUIRE(made);
    auto &world = made.value;
    const FlatNavigationService nav;
    FrontStep(world, nav, 1, Command{.kind=CommandKind::AcquireControl, .unit={1}});
    c::FrontOrder order{.vertices={{-18,-14,0}, {-18,14,0}}, .enemy_side=c::FrontSide::Right};
    order.arrows.push_back({0, {-7,0,0}});
    const auto packet = c::MakeFrontOrder(world, {1}, order);
    REQUIRE(packet);
    FrontStep(world, nav, 2, *packet);
    bool routed = false;
    SUBCASE("routed neighbor") { routed = true; }
    SUBCASE("new personal hold away from the segment") {}
    if (routed) {
        auto *own = FindRegiment(world, {3});
        own->panic = true;
        own->pose.position.x = -38.f;
        for (auto id : own->units)
            FindUnit(world, id)->pose.position.x = -38.f;
    } else {
        FrontStep(world, nav, 3, Command{.kind=CommandKind::AcquireControl, .unit={9}});
        Command hold{.kind=CommandKind::IssueOrder, .unit={9}};
        hold.order = {.id={80}, .issuer={9}, .recipient={3}, .type=OrderType::HoldLine,
                      .priority=PlayerOrderPriority, .point=FindRegiment(world, {3})->pose.position};
        FrontStep(world, nav, 4, hold);
        REQUIRE(HasPersonalOrder(*FindRegiment(world, {3})));
    }
    for (unsigned i = 0; i < 285; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindRegiment(world, {1})->pose.position.x > -11.f);
}

TEST_CASE("front_plan.a_disconnected_bank_cannot_receive_a_line_or_push") {
    auto scenario = FrontScenario();
    scenario.field_bounds = TerrainFieldBounds{60.f, 24.f};
    scenario.obstacles.push_back({-16.f, -26.f, -12.f, 26.f, true, TerrainFeature::River});
    auto made = CreateWorld(scenario, 52);
    REQUIRE(made);
    auto &world = made.value;
    FrontStep(world, FlatNavigationService{}, 1, Command{.kind=CommandKind::AcquireControl, .unit={1}});
    c::FrontOrder order{.vertices={{-7,-14,0}, {-7,14,0}}, .enemy_side=c::FrontSide::Right};
    const auto plan = c::PreviewFrontOrder(world, {1}, order);
    CHECK_FALSE(plan.accepted);
    REQUIRE_FALSE(plan.intervals.empty());
    CHECK(std::ranges::none_of(plan.intervals, &c::FrontInterval::available));
    CHECK_FALSE(c::MakeFrontOrder(world, {1}, order));
    order.vertices = {{-21,-14,0}, {-21,14,0}};
    order.arrows.push_back({0, {-7,0,0}});
    const auto near_bank = c::PreviewFrontOrder(world, {1}, order);
    REQUIRE(near_bank.accepted);
    CHECK(std::ranges::none_of(near_bank.assignments, [](const auto &slot) { return bool(slot.advance_goal); }));
    auto packet = c::MakeFrontOrder(world, {1}, order);
    REQUIRE(packet);
    packet->command_task.front->vertices = {{-7,-14,0}, {-7,14,0}};
    packet->command_task.front->arrows.clear();
    const auto rejected = c::SubmitTask(world, packet->command_task, c::IssueRevision{world.tick, 2});
    CHECK(rejected.status == c::StubStatus::InvalidInput);
    CHECK(rejected.reason == plan.reason);
}

TEST_CASE("front_plan.a_group_executes_its_arrow_with_one_reserve_waiting") {
    bool muskets = false;
    bool autonomous_march = false;
    SUBCASE("authorised arrow with a melee line") {}
    SUBCASE("authorised arrow with muskets in firing range") { muskets = true; }
    SUBCASE("ordinary order retains a discretionary halt to fire") { muskets = autonomous_march = true; }
    auto scenario = FrontScenario();
    scenario.rules.linear_infantry = muskets;
    scenario.rules.adaptive_battle = scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.meeting_engagement = true;
    scenario.field_bounds = TerrainFieldBounds{66.f, 48.f};
    scenario.regiments[0].pose.position = {-24,-5,0};
    scenario.regiments[1].pose.position = {37,0,0};
    scenario.regiments[1].speed = 0.f;
    scenario.regiments[2].pose.position = {-24,9,0};
    for (auto &unit : scenario.units) {
        const auto regiment = std::ranges::find(scenario.regiments, unit.regiment, &RegimentSpec::id);
        unit.pose = regiment->pose;
        if (unit.regiment == RegimentId{2})
            unit.speed = 0.f;
    }
    for (const auto &regiment : scenario.regiments) {
        const auto template_unit = *std::ranges::find(scenario.units, regiment.id, &UnitSpec::regiment);
        const auto count = std::ranges::count(scenario.units, regiment.id, &UnitSpec::regiment);
        for (auto i = count; i < (regiment.team ? 16 : 11); ++i) {
            auto recruit = template_unit;
            recruit.id = {regiment.id.value * 100 + uint64_t(i)};
            scenario.units.push_back(recruit);
        }
    }
    if (muskets) {
        scenario.regiments.front().formation.columns = 11;
        for (auto &unit : scenario.units) {
            if (unit.regiment == RegimentId{1}) {
                unit.ranged_weapon = RangedWeapon::Musket;
                unit.ranged_attack = WeaponSpec{1.f, 80.f, 20, 1, 200.f};
                unit.ammunition = 100;
            } else if (unit.regiment == RegimentId{2}) {
                unit.health = 1000.f;
            }
        }
    }
    auto made = CreateWorld(scenario, 42);
    REQUIRE(made);
    auto &world = made.value;
    const GridNavigationService nav({}, 2.f, 67, 49, {-66.f,-48.f,0.f});
    FrontStep(world, nav, 1, Command{.kind=CommandKind::AcquireControl, .unit={2}});
    for (unsigned i = 0; i < 70; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    c::FrontOrder order{.vertices={{-13,-11,0},{-13,11,0}}, .enemy_side=c::FrontSide::Right};
    order.arrows.push_back({0, {3,0,0}});
    order.reserve_regiments.push_back({3});
    order.reserve_area = Vec3{-26,11,0};
    const auto plan = c::PreviewFrontOrder(world, {2}, order);
    INFO(plan.reason);
    REQUIRE(plan.accepted);
    REQUIRE(plan.assignments.size() == 2);
    REQUIRE(plan.assignments[0].advance_goal);
    REQUIRE(plan.assignments[1].reserve);
    if (autonomous_march) {
        const auto regiment = FindRegiment(world, {1});
        Order march;
        march.recipient = regiment->id;
        march.issuer = {4};
        march.type = OrderType::MoveTo;
        march.point = *plan.assignments[0].advance_goal;
        march.priority = PlayerOrderPriority - 1;
        REQUIRE(SubmitOrder(world, march) == Status::Ok);
        bool fired_from_line = false;
        for (unsigned i = 0; i < 400 && !fired_from_line; ++i) {
            REQUIRE(Step(world, {}, {}, nav));
            fired_from_line = regiment->ai_action == OrderType::HoldLine &&
                std::ranges::any_of(world.events, [](const auto &event) {
                    return event.regiment == RegimentId{1} && event.kind == EventKind::AttackLaunched && event.projectile;
                });
        }
        CHECK(fired_from_line);
        CHECK(Distance(regiment->pose.position, march.point) > 3.f);
        return;
    }
    auto packet = c::MakeFrontOrder(world, {2}, order);
    REQUIRE(packet);
    FrontStep(world, nav, 2, *packet);
    const auto executed = [&](const c::FrontAssignment &slot) {
        const auto &state = *world.command_state;
        const auto leaf = std::ranges::find(state.hierarchy.nodes, slot.regiment, &c::CommandNode::regiment);
        const auto runtime = std::ranges::find(state.nodes, leaf->id, &c::NodeRuntime::node);
        const auto task = std::ranges::find(runtime->orders, runtime->memory.active_task, &c::CommandTask::id);
        const auto *own = FindRegiment(world, slot.regiment);
        const Vec3 goal = slot.advance_goal.value_or(slot.post.position);
        return own->order && own->order->id == runtime->last_order_id && task != runtime->orders.end() &&
            task->player_revision && task->player_revision->sequence == 2 &&
            task->intent.objective_position == goal && Distance(own->pose.position, goal) <= 3.f;
    };
    for (unsigned i = 0; i < 800 && !std::ranges::all_of(plan.assignments, executed); ++i)
        REQUIRE(Step(world, {}, {}, nav));
    for (const auto &slot : plan.assignments) {
        const auto *own = FindRegiment(world, slot.regiment);
        INFO("regiment ", slot.regiment.value, " position ", own->pose.position.x, ", ", own->pose.position.y,
             " post ", slot.post.position.x, ", ", slot.post.position.y,
             " action ", int(own->ai_action), " route ", own->waypoint, "/", own->route.size(),
             " target ", own->order ? own->order->point.x : 0.f, " type ", own->order ? int(own->order->type) : -1,
             " status ", own->order ? int(own->order->status) : -1);
        CHECK(executed(slot));
    }
}

TEST_CASE("front_plan.explicit_placement_considers_a_detour_beyond_nearer_isolated_regiments") {
    auto scenario = FrontScenario();
    scenario.field_bounds = TerrainFieldBounds{60.f, 24.f};
    scenario.obstacles = {
        {-16.f, -26.f, -12.f, 26.f, true, TerrainFeature::River},
        {5.f, -4.f, 9.f, 4.f, true, TerrainFeature::Barrier},
    };
    auto &hierarchy = scenario.command_setup->hierarchy;
    for (unsigned index = 0; index < 3; ++index) {
        const RegimentId regiment{4 + index};
        const UnitId soldier{10 + index};
        const OfficerId officer{soldier.value};
        const c::NodeId node{15 + index};
        const Vec3 position = index == 2 ? Vec3{27.f, 0.f, 0.f} : Vec3{-23.f, index ? 1.f : -2.f, 0.f};
        auto setup = scenario.regiments.front();
        setup.id = regiment;
        setup.pose.position = position;
        setup.formation.columns = 1;
        scenario.regiments.push_back(setup);
        auto unit = scenario.units.front();
        unit.id = soldier;
        unit.regiment = regiment;
        unit.pose = setup.pose;
        scenario.units.push_back(unit);
        scenario.officers.push_back({officer, soldier, 2});
        hierarchy.nodes.push_back({.id=node, .parent={12}, .level=c::Level::Regiment,
                                   .commander=officer, .regiment=regiment});
        hierarchy.nodes[1].children.push_back(node);
        hierarchy.officers.push_back({.officer=officer, .command_radius_m=80.f});
    }
    auto created = CreateWorld(scenario, 52);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService nav(scenario.obstacles, 2.f, 61, 25, {-60.f,-24.f,0.f});
    FrontStep(world, nav, 1, Command{.kind=CommandKind::AcquireControl, .unit={1}});
    const auto *selected = FindRegiment(world, {6});
    REQUIRE(selected);
    const Pose post{{-7.f, 0.f, 0.f}, 0.f};
    const auto footprint = Footprint(*selected);
    CHECK_FALSE(nav.CanTraverse(selected->pose, post, footprint));
    REQUIRE(nav.FindPath({.start=selected->pose, .goal=post.position, .footprint=footprint,
                          .arrival_yaw=post.yaw, .prefer_direct=true, .face_travel=true}).status == Status::Ok);

    c::FrontOrder order{.vertices={{-7,-11,0},{-7,11,0}}, .enemy_side=c::FrontSide::Right};
    order.placements.push_back({selected->id, 0, .5f});
    const auto preview = c::PreviewFrontOrder(world, {1}, order);
    INFO(preview.reason);
    REQUIRE(preview.accepted);
    const auto assigned = std::ranges::find(preview.assignments, selected->id, &c::FrontAssignment::regiment);
    REQUIRE(assigned != preview.assignments.end());
    CHECK(assigned->explicit_address);
    CHECK(assigned->post.position == post.position);
    const auto packet = c::MakeFrontOrder(world, {1}, order);
    REQUIRE(packet);
    const auto submitted = c::SubmitTask(world, packet->command_task, c::IssueRevision{world.tick, 2});
    CHECK(submitted.status == c::StubStatus::Ready);
}
