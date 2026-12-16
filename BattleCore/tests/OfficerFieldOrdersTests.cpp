#include "TestSupport.h"
#include "battle/Control.h"
#include "battle/OfficerOrders.h"
#include "doctest.h"

using namespace battle;

TEST_CASE("officer_orders.field_shortcuts_match_full_readiness_without_inspecting_staff_actions") {
    auto scenario = test::Duel(9);
    scenario.rules.local_player_signals = true;
    scenario.rules.regiment_tactics = true;
    scenario.officers.push_back({{1}, {1}, 2, .8f, .8f, .8f, 18.f});
    scenario.officers.push_back({{2}, {3}, 3});
    auto made = CreateWorld(scenario, 41);
    REQUIRE(made);
    auto& world = made.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    auto& regiment = *FindRegiment(world, {1});
    SUBCASE("all three field actions are ready") {}
    SUBCASE("one field action is unsuitable") { world.scenario.rules.regiment_tactics = false; }
    SUBCASE("scenario has disabled signals") { world.scenario.rules.local_player_signals = false; }
    SUBCASE("receiver is outside signal range") { FindUnit(world,{1})->pose.position.x += 120.f; }
    SUBCASE("field action is cooling down") { regiment.officer_order.ready_ticks[0] = 15; }
    SUBCASE("a full-sheet action is active") {
        regiment.officer_order.action = OfficerOrderAction::Volley;
        regiment.officer_order.active_until = 30;
        regiment.officer_order.started_tick = 1;
    }
    const auto full = InspectOfficerOrders(world, {1}, {1});
    const auto field = InspectFieldOfficerOrders(world, {1}, {1});
    CHECK(field.signal.status == full.signal.status);
    CHECK(field.signal.distance_m == full.signal.distance_m);
    CHECK(field.active == full.active);
    CHECK(field.active_until == full.active_until);
    CHECK(field.volley_tick == full.volley_tick);
    for (const auto action : {OfficerOrderAction::FollowMe, OfficerOrderAction::HoldFormation, OfficerOrderAction::CloseRanks}) {
        const auto i = size_t(action) - 1;
        CHECK(field.actions[i].status == full.actions[i].status);
        CHECK(field.actions[i].ready_tick == full.actions[i].ready_tick);
    }
    for (const auto action : {OfficerOrderAction::Advance, OfficerOrderAction::RallyToStandard,
                              OfficerOrderAction::Volley, OfficerOrderAction::StandFast}) {
        const auto i = size_t(action) - 1;
        CHECK(field.actions[i].status == OfficerOrderStatus::Disabled);
        CHECK(field.actions[i].ready_tick == 0);
    }
}
