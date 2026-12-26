#include "TestSupport.h"
#include "battle/command/FrontPlan.h"
#include "doctest.h"

using namespace battle;
namespace c = battle::command;

namespace {
Scenario ReserveFront() {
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
    add(4, {-20, -7, 0});
    add(5, {-20, 7, 0});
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
