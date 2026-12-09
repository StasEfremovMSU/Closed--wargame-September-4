#include "JsonBindings.h"
#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/MarchMission.h"
#include "doctest.h"

using namespace battle;

TEST_CASE("fortress.mantlet intercepts hostile arrows crossing its plank face") {
    auto scenario = test::Duel();
    scenario.fortress = MarchFortressLayout(MarchField{160, 108});
    scenario.fortress->defending_team = 1;
    scenario.units[1].archer = true;
    scenario.units[1].ranged_weapon = RangedWeapon::Bow;
    scenario.units[1].weapon.range = 50.f;
    nlohmann::json input = scenario;
    input["siege_mantlets"] = std::vector<Pose>{{{0.f, 0.f, 0.f}, 0.f}};

    const auto fire = [&](Vec3 from, Vec3 to, bool high_arc, bool shielded) {
        auto made = CreateWorld(input.get<Scenario>(), 7);
        REQUIRE(made);
        auto &world = made.value;
        world.units[0].pose.position = to;
        world.units[1].pose.position = from;
        const float initial_health = world.units[0].health;
        BattleEvent shot;
        shot.kind = EventKind::AttackLaunched;
        shot.id = {world.next_event_id};
        shot.source = world.units[1].id;
        shot.target = world.units[0].id;
        shot.hit = shot.projectile = true;
        shot.high_arc = high_arc;
        shot.amount = initial_health * .5f;
        shot.due_tick = world.tick + 5;
        CommitCombatEvents(world, std::span(&shot, 1));
        REQUIRE(world.events.size() == 1);
        CHECK(world.events.front().aim_point.has_value() == shielded);
        if (world.events.front().aim_point)
            CHECK(world.events.front().aim_point->x == doctest::Approx(0.f));
        world.tick = shot.due_tick;
        CommitCombatEvents(world, {});
        CHECK(world.units[0].health == doctest::Approx(shielded ? initial_health : initial_health * .5f));
    };

    fire({10.f, 0.f, 0.f}, {-2.f, 0.f, 0.f}, false, true);
    fire({10.f, 3.f, 0.f}, {-2.f, 3.f, 0.f}, false, false);
    fire({-10.f, 0.f, 0.f}, {2.f, 0.f, 0.f}, false, false);
    fire({10.f, 0.f, 0.f}, {-5.f, 0.f, 0.f}, true, false);
    fire({10.f, 0.f, 0.f}, {-10.f, 0.f, 0.f}, false, false);
}
