#include "TestSupport.h"
#include "../src/FrontPlanInternal.h"
#include "battle/Control.h"
#include "battle/FieldPotential.h"
#include "battle/command/FrontPlan.h"
#include "doctest.h"

using namespace battle;
namespace c = battle::command;

namespace {
Scenario ReserveFront(bool four_reserves = false) {
    auto scenario = test::Duel(4);
    scenario.rules.tactical_command = true;
    scenario.rules.calm_ticks = 1000;
    scenario.regiments[0].pose.position = {-11, -7, 0};
    scenario.regiments[1].pose.position = {45, 0, 0};
    scenario.regiments[1].speed = 0.f;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        if (unit.regiment == RegimentId{2})
            unit.speed = 0.f;
    }
    const auto add = [&](uint64_t id, Vec3 point) {
        auto regiment = scenario.regiments.front();
        regiment.id = {id};
        regiment.pose.position = point;
        regiment.formation.columns = 1;
        scenario.regiments.push_back(regiment);
        auto unit = scenario.units.front();
        unit.id = {id + 6};
        unit.regiment = regiment.id;
        unit.pose = regiment.pose;
        scenario.units.push_back(unit);
    };
    add(3, {-11, 7, 0});
    add(4, four_reserves ? Vec3{-17, 7, 0} : Vec3{-20, -7, 0});
    add(5, four_reserves ? Vec3{-17, 9, 0} : Vec3{-20, 7, 0});
    scenario.officers = {{{1},{1},2}, {{2},{2},1}, {{3},{3},1}, {{4},{4},2}, {{9},{9},2},
                         {{10},{10},2}, {{11},{11},2}};
    auto &setup = scenario.command_setup.emplace();
    setup.hierarchy.nodes = {{
        .id={20}, .level=c::Level::Army, .commander={1}, .children={{21},{22}}},
        {.id={21}, .parent={20}, .level=c::Level::Group, .commander={2}, .children={{23},{25}}},
        {.id={22}, .parent={20}, .level=c::Level::Group, .commander={3}, .children={{24},{26}}},
        {.id={23}, .parent={21}, .level=c::Level::Regiment, .commander={4}, .regiment={1}},
        {.id={24}, .parent={22}, .level=c::Level::Regiment, .commander={9}, .regiment={3}},
        {.id={25}, .parent={21}, .level=c::Level::Regiment, .sector_role=c::SectorRole::Reserve,
            .commander={10}, .regiment={4}},
        {.id={26}, .parent={22}, .level=c::Level::Regiment, .sector_role=c::SectorRole::Reserve,
            .commander={11}, .regiment={5}},
    };
    if (four_reserves) {
        scenario.field_bounds = TerrainFieldBounds{50.f, 24.f};
        scenario.obstacles.push_back({-16.f, -24.f, -15.f, 24.f});
        add(6, {-17, 5, 0});
        add(7, {3, 10, 0});
        scenario.officers.push_back({{12}, {12}, 2});
        scenario.officers.push_back({{13}, {13}, 2});
        setup.hierarchy.nodes[1].children.push_back({27});
        setup.hierarchy.nodes[2].children.push_back({28});
        setup.hierarchy.nodes.push_back({.id={27}, .parent={21}, .level=c::Level::Regiment,
            .sector_role=c::SectorRole::Reserve, .commander={12}, .regiment={6}});
        setup.hierarchy.nodes.push_back({.id={28}, .parent={22}, .level=c::Level::Regiment,
            .sector_role=c::SectorRole::Reserve, .commander={13}, .regiment={7}});
    }
    for (const auto &node : setup.hierarchy.nodes)
        setup.hierarchy.officers.push_back({.officer=node.commander, .command_radius_m=80});
    return scenario;
}
} // namespace

TEST_CASE("group_fsm.reserve_seam") {
    auto created = CreateWorld(ReserveFront(), 52);
    REQUIRE(created);
    auto &world = created.value;
    const FlatNavigationService nav;
    const auto issue = [&](uint64_t sequence, Command input) {
        const CommandEnvelope envelope{world.tick, sequence, input};
        REQUIRE(Step(world, {&envelope, 1}, {}, nav));
    };
    const auto wait = [&](unsigned count) {
        for (unsigned i = 0; i < count; ++i)
            REQUIRE(Step(world, {}, {}, nav));
    };
    issue(1, Command{.kind=CommandKind::AcquireControl, .unit={1}});
    const c::FrontOrder order{.vertices={{-10,-15,0},{-10,15,0}}, .enemy_side=c::FrontSide::Right};
    const auto preview = c::PreviewFrontOrder(world, {1}, order);
    REQUIRE(preview.accepted);
    CHECK(std::ranges::count(preview.assignments, true, &c::FrontAssignment::reserve) == 2);
    const auto gap = std::ranges::find(preview.assignments, RegimentId{3}, &c::FrontAssignment::regiment);
    REQUIRE(gap != preview.assignments.end());
    auto dispatch = c::MakeFrontOrder(world, {1}, order);
    REQUIRE(dispatch);
    issue(2, *dispatch);
    wait(120);
    const auto called = [&] {
        std::vector<RegimentId> sent;
        for (const auto &runtime : world.command_state->nodes)
            for (const auto &task : runtime.sent_tasks) {
                if (task.recipient != c::NodeId{25} && task.recipient != c::NodeId{26})
                    continue;
                if (task.action != c::TaskKind::Reserve &&
                    Distance(task.intent.objective_position, gap->post.position) < 1.f)
                    sent.push_back(task.recipient == c::NodeId{25} ? RegimentId{4} : RegimentId{5});
            }
        return sent;
    };
    CHECK(called().empty());
    auto *withdrawn = FindRegiment(world, {3});
    withdrawn->panic = true;
    withdrawn->pose.position.x = -28.f;
    for (auto id : withdrawn->units)
        FindUnit(world, id)->pose.position.x = -28.f;
    c::WakeCommandForPanicChange(world, withdrawn->id);
    wait(25);
    CHECK(called().empty());

    auto *enemy = FindRegiment(world, {2});
    const Vec3 advance{1, gap->post.position.y, 0};
    const auto delta = advance - enemy->pose.position;
    enemy->pose.position = advance;
    for (auto id : enemy->units) {
        auto *unit = FindUnit(world, id);
        unit->pose.position = unit->pose.position + delta;
    }
    wait(85);
    const auto committed = called();
    REQUIRE(committed == std::vector<RegimentId>{{5}});
    wait(100);
    CHECK(called() == committed);
    const auto *relief = FindRegiment(world, committed.front());
    REQUIRE(relief);
    CHECK(Distance(relief->pose.position, gap->post.position) < 4.f);
    SUBCASE("a covered seam keeps the original reserve") {}
    SUBCASE("a secured front recalls relief after contact is gone") {
        enemy->pose.position = {120.f, 0.f, 0.f};
        for (auto id : enemy->units)
            FindUnit(world, id)->pose.position = enemy->pose.position;
        wait(125);
        CHECK(called().empty());
    }
    SUBCASE("a newer staff assignment vacates the relief post") {
        issue(3, Command{.kind=CommandKind::AcquireControl, .unit={3}});
        c::FrontOrder withdraw{.vertices={{-30,4,0},{-30,14,0}}, .enemy_side=c::FrontSide::Right};
        withdraw.placements.push_back({{5}, 0, .5f});
        withdraw.withdraw = true;
        const auto replacement = c::MakeFrontOrder(world, {3}, withdraw);
        REQUIRE(replacement);
        issue(4, *replacement);
        wait(290);
        CHECK(called() == std::vector<RegimentId>{{4}});
    }
}

TEST_CASE("group_fsm.reserve_seam_checks_the_fourth_reachable_reserve") {
    const auto scenario = ReserveFront(true);
    auto created = CreateWorld(scenario, 52);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    const GridNavigationService nav(scenario.obstacles, .5f, 201, 97, {-50.f, -24.f, 0.f});
    auto &withdrawn = *FindRegiment(world, {3});
    withdrawn.panic = true;
    withdrawn.pose.position.x = -26.f;
    for (const auto id : withdrawn.units)
        FindUnit(world, id)->pose.position.x = -26.f;
    const Pose seam{{-10.f, 7.f, 0.f}, 0.f};

    c::LocalSituation situation;
    situation.contacts.push_back({.regiment={2}, .allegiance=c::Allegiance::Enemy,
        .team=1, .estimated_pose={{2.f, 2.f, 0.f}, Pi}, .confidence=1.f});
    c::BrainContext context{.node=&world.command_state->hierarchy.nodes.front(), .situation=&situation};
    c::CommandTask task{.id={1}, .recipient={20}, .action=c::TaskKind::HoldArea};
    task.player_revision = c::IssueRevision{world.tick, 1};
    task.front_assignments.push_back({.regiment={3}, .post=seam});
    const auto *fourth = FindRegiment(world, {7});
    for (const auto id : {RegimentId{4}, RegimentId{5}, RegimentId{6}, RegimentId{7}}) {
        const auto &reserve = *FindRegiment(world, id);
        task.front_assignments.push_back({.regiment=id, .post=reserve.pose, .reserve=true});
        const float estimate = Distance(reserve.pose.position, seam.position) / reserve.speed;
        if (id != fourth->id)
            CHECK(estimate < Distance(fourth->pose.position, seam.position) / fourth->speed);
        CHECK(estimate < 22.f);
        REQUIRE(CanStageObservedFieldSupport(world, nav, id, seam.position, situation.contacts) == (id == fourth->id));
    }

    const auto relief = c::detail::ReinforceFront(world, nav, context, task);
    REQUIRE_FALSE(relief.unfilled);
    const auto selected = std::ranges::find(relief.assignments, RegimentId{3}, &c::FrontAssignment::relieves);
    REQUIRE(selected != relief.assignments.end());
    CHECK(selected->regiment == RegimentId{7});
    CHECK(selected->post == seam);
    CHECK_FALSE(selected->reserve);
}
