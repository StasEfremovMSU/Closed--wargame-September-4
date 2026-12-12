#include "TestSupport.h"
#include "battle/Officers.h"
#include "doctest.h"

using namespace battle;

TEST_CASE("combat.undead_never_rout_and_disintegrate_when_all_leadership_is_lost") {
    auto scenario = test::Duel(4);
    SUBCASE("classic combat") { scenario.rules.regiment_tactics = false; }
    SUBCASE("formed combat") { scenario.rules.regiment_tactics = true; }
    scenario.regiments[0].requires_undead_leadership = true;
    scenario.officers.push_back({{1}, {1}, 2, .8f, .7f, .6f, 4.f});
    scenario.officers.push_back({{2}, {2}, 1, .6f, .5f, .4f, 4.f});
    scenario.officers.push_back({{3}, {3}, 3, 1.f, 0.f, 0.f, 20.f});
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = *FindRegiment(world, {1});
    regiment.morale = 0.f;
    regiment.cohesion = .1f;
    regiment.ranged_losses = 3;
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(regiment.morale == 1.f);
    CHECK_FALSE(regiment.panic);
    CHECK(regiment.units.size() == 4);

    FindUnit(world, {1})->pose.position.x += 8.f;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(regiment.units.size() == 4);
    CHECK_FALSE(regiment.panic);

    FindUnit(world, {1})->alive = false;
    FindUnit(world, {1})->health = 0.f;
    FindUnit(world, {1})->control = ControlMode::Dead;
    std::erase(regiment.units, UnitId{1});
    FindUnit(world, {2})->pose.position.x += 8.f;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(regiment.units.empty());
    CHECK_FALSE(regiment.panic);
    CHECK_FALSE(FindUnit(world, {4})->alive);
    CHECK(std::ranges::any_of(world.events, [](const BattleEvent &event) {
        return event.regiment == RegimentId{1} && event.reason == "undead: disintegrated without leadership";
    }));
}

TEST_CASE("combat.undead ranks retain leadership from their captain in a deep formation") {
    constexpr unsigned figures = 240;
    auto scenario = test::Duel(figures);
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].requires_undead_leadership = true;
    scenario.regiments[0].center_command_ranks = true;
    scenario.regiments[0].formation = {7, 1.1f, .25f};
    scenario.regiments[0].pose.position.x = -100.f;
    scenario.regiments[1].pose.position.x = 100.f;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    scenario.officers.push_back({{1}, {1}, 2, .8f, .7f, .6f, 8.f});

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = *FindRegiment(world, {1});
    auto &captain = *FindUnit(world, {1});
    REQUIRE(Distance(captain.pose.position, regiment.pose.position) > 8.f);
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(regiment.units.size() == figures);

    captain.pose.position.x += 60.f;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(regiment.units.empty());
    CHECK(std::ranges::any_of(world.events, [](const BattleEvent &event) {
        return event.regiment == RegimentId{1} && event.reason == "undead: disintegrated without leadership";
    }));
}

TEST_CASE("combat.undead_captain_sustains_a_nearby_regiment_at_reduced_reach") {
    auto scenario = test::Duel(2);
    scenario.regiments[0].requires_undead_leadership = true;
    auto neighbour = scenario.regiments[0];
    neighbour.id = {3};
    neighbour.pose.position.x += 3.f;
    scenario.regiments.push_back(neighbour);
    auto figure = scenario.units.front();
    figure.id = {5};
    figure.regiment = neighbour.id;
    figure.pose = neighbour.pose;
    figure.raiseable_skeleton = true;
    scenario.units.push_back(figure);
    scenario.officers.push_back({{1}, {1}, 2, .8f, .7f, .6f, 10.f});
    scenario.units.front().raiseable_skeleton = true;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &captain = *FindUnit(world, {1});
    auto &borrower = *FindUnit(world, {5});
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(borrower.alive);

    captain.pose.position.x = borrower.pose.position.x - 7.f;
    const auto last_position = borrower.pose.position;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(captain.alive);
    CHECK_FALSE(borrower.alive);
    CHECK(borrower.pose.position == last_position);
    CHECK(borrower.fallen_magic_tick == world.tick);
    CHECK(std::ranges::any_of(world.events, [](const BattleEvent &event) {
        return event.kind == EventKind::Died && event.target == UnitId{5};
    }));
}
