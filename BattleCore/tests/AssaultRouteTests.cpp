#include "TestSupport.h"
#include "battle/MarchMission.h"
#include "doctest.h"

using namespace battle;

TEST_CASE("combat.nearby_bayonet_column_attacks_without_backing_away_to_stage") {
    auto scenario = test::Duel(12);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.adaptive_battle = scenario.rules.linear_infantry = true;
    scenario.regiments[0].formation = scenario.regiments[1].formation = {6, 1.f, .25f};
    scenario.regiments[1].pose.position.x = 0.f;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.health = 100.f;
    }

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = world.regiments.front();
    auto &defender = world.regiments.back();
    defender.manual_frontage = true;
    const GridNavigationService navigation({}, 1.f, 48, 48, {-24.f, -24.f, 0.f});

    Order hold;
    hold.recipient = defender.id;
    hold.type = OrderType::Hold;
    hold.point = defender.pose.position;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);

    Order march;
    march.recipient = attacker.id;
    march.type = OrderType::MoveTo;
    march.point = {-4.65f, 1.f, 0.f};
    march.facing = 0.f;
    march.player_direct = true;
    REQUIRE(SubmitOrder(world, march) == Status::Ok);
    for (int i = 0; i < 200 && (!attacker.order || attacker.order->status != OrderStatus::Completed); ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    REQUIRE(attacker.order);
    REQUIRE(attacker.order->status == OrderStatus::Completed);
    REQUIRE(attacker.formation.columns == 6u);
    const float arrival_x = attacker.pose.position.x;

    Order attack;
    attack.recipient = attacker.id;
    attack.type = OrderType::Attack;
    attack.target_regiment = defender.id;
    attack.point = defender.pose.position;
    REQUIRE(SubmitOrder(world, attack) == Status::Ok);

    bool engaged = false;
    float least_x = arrival_x;
    for (int i = 0; i < 180 && !engaged; ++i) {
        const auto result = Step(world, {}, {}, navigation);
        REQUIRE(result);
        least_x = std::min(least_x, attacker.pose.position.x);
        engaged = std::ranges::any_of(result.value.events, [&](const auto &event) {
            return event.kind == EventKind::AttackLaunched && !event.projectile && event.regiment == attacker.id;
        });
    }
    CHECK(attacker.formation.columns == 3u);
    CHECK(least_x >= arrival_x - .05f);
    CHECK(engaged);
}

TEST_CASE("navigation.sinena_bridge_carries_an_infantry_line_but_the_ilder_blocks_detours") {
    constexpr MarchField field{300, 160};
    const auto terrain = MarchTerrain::SinenaBridge;
    const auto areas = MarchTerrainAreas(terrain, field);
    const auto deck = std::ranges::find(areas, TerrainFeature::Bridge, &Obstacle::feature);
    REQUIRE(deck != areas.end());
    const float width = deck->max_y - deck->min_y;
    CHECK(width >= 24.f);
    CHECK((deck->max_x - deck->min_x) / width == doctest::Approx(4.f));

    const GridNavigationService navigation(areas, 1.f, 301, 161, {-150.f, -80.f, 0.f});
    const Pose south{{87.f, 0.f, 0.f}, Pi};
    const Pose north{{-87.f, 0.f, 0.f}, Pi};
    const auto route = navigation.FindPath({south, north.position, {8.f, 5.f}, Pi});
    REQUIRE(route.status == Status::Ok);
    REQUIRE_FALSE(route.waypoints.empty());
    CHECK(route.waypoints.back().position == north.position);
    CHECK_FALSE(navigation.CanTraverse({{75.f, 22.f, 0.f}, Pi}, {{-75.f, 22.f, 0.f}, Pi}, {1.f, 1.f}));
    CHECK_FALSE(navigation.CanTraverse({{63.f, -11.f, 0.f}, Pi}, {{51.f, -11.f, 0.f}, Pi}, {1.f, 1.f}));
    CHECK_FALSE(navigation.CanTraverse({{24.f, 11.f, 0.f}, Pi}, {{12.f, 11.f, 0.f}, Pi}, {1.f, 1.f}));
}
