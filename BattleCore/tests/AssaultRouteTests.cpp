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

TEST_CASE("combat.edge_contact") {
    float rotation = 0.f;
    SUBCASE("seventeen degrees") { rotation = 17.f * Pi / 180.f; }
    SUBCASE("forty-five degrees") { rotation = Pi / 4.f; }
    SUBCASE("ninety degrees") { rotation = Pi / 2.f; }
    const auto along = Forward(rotation);
    const auto across = Right(rotation);
    auto scenario = test::Duel(20);
    scenario.rules.tactical_command = true;
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.sustained_melee = true;
    scenario.regiments[0].pose = {along * -9.f + across * 9.8f, rotation + Pi / 6.f};
    scenario.regiments[0].formation = {4, 1.f, .25f};
    scenario.regiments[1].pose = {{}, rotation + Pi};
    scenario.regiments[1].formation = {20, 1.f, .25f};
    scenario.units.erase(scenario.units.begin() + 4, scenario.units.begin() + 20);
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.health = 100.f;
        unit.weapon.range = unit.regiment == RegimentId{1} ? .85f : 1.9f;
        unit.weapon.damage = 1.f;
    }
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    const auto &attacker = world.regiments.front();
    Order hold;
    hold.recipient = {2};
    hold.type = OrderType::HoldLine;
    hold.facing = rotation + Pi;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    Order attack;
    attack.recipient = attacker.id;
    attack.type = OrderType::MeleeAssault;
    attack.target_regiment = {2};
    REQUIRE(SubmitOrder(world, attack) == Status::Ok);

    const GridNavigationService navigation({}, 1.f, 97, 97, {-48.f, -48.f, 0.f});
    Tick started = 0;
    Tick resolved = 0;
    float largest_lateral_change = 0.f;
    float largest_backstep = 0.f;
    for (int tick = 0; tick < 200 && !resolved; ++tick) {
        const auto result = Step(world, {}, {}, navigation);
        REQUIRE(result);
        largest_lateral_change = std::max(largest_lateral_change,
            std::abs(Dot(attacker.pose.position, across) - 9.8f));
        largest_backstep = std::max(largest_backstep, -9.f - Dot(attacker.pose.position, along));
        for (const auto &event : result.value.events) {
            if (event.source.value < 1u || event.source.value > 4u || event.projectile)
                continue;
            if (!started && event.kind == EventKind::AttackLaunched)
                started = world.tick;
            if (event.kind == EventKind::Hit || event.kind == EventKind::Miss || event.kind == EventKind::Parried)
                resolved = world.tick;
        }
    }
    CHECK(largest_backstep < .25f);
    CHECK(largest_lateral_change < 2.25f);
    CHECK(started > 0);
    CHECK(resolved > started);
}

TEST_CASE("combat.tactical_riders_strike_an_offset_formation") {
    bool mounted_attacker = true;
    SUBCASE("riders meet riders on the near wing") {}
    SUBCASE("short infantry front meets the broad mounted line") { mounted_attacker = false; }

    auto scenario = test::Duel(12);
    scenario.rules.tactical_command = true;
    scenario.rules.local_melee = scenario.rules.regiment_tactics = scenario.rules.adaptive_battle = true;
    scenario.rules.sustained_melee = true;
    const float yaw = 17.f * Pi / 180.f;
    const auto along = Forward(yaw);
    const auto across = Right(yaw);
    const float lateral = 9.2f;
    scenario.regiments[0].pose = {along * -9.f + across * lateral, yaw + .42f};
    scenario.regiments[0].formation = {4, 1.65f, .4f};
    scenario.regiments[1].pose = {{}, yaw + Pi};
    scenario.regiments[1].formation = {12, 1.65f, .4f};
    scenario.units.erase(scenario.units.begin() + 4, scenario.units.begin() + 12);
    for (auto &unit : scenario.units) {
        const bool attacker = unit.regiment == RegimentId{1};
        unit.pose = scenario.regiments[attacker ? 0 : 1].pose;
        unit.health = 100.f;
        if (!attacker || mounted_attacker) {
            unit.troop = UnitTroop::Mounted;
            unit.cavalry = CavalryClass::Heavy;
            unit.speed = 4.f;
        }
        unit.weapon.range = attacker ? 1.25f : 1.9f;
    }
    auto created = CreateWorld(scenario, 45);
    REQUIRE(created);
    auto &world = created.value;
    Order hold;
    hold.recipient = {2};
    hold.type = OrderType::HoldLine;
    hold.facing = yaw + Pi;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    Order attack;
    attack.recipient = {1};
    attack.type = OrderType::MeleeAssault;
    attack.target_regiment = {2};
    REQUIRE(SubmitOrder(world, attack) == Status::Ok);

    const GridNavigationService navigation({}, 1.f, 97, 97, {-48.f, -48.f, 0.f});
    bool began = false;
    bool struck = false;
    for (int tick = 0; tick < 240 && !struck; ++tick) {
        const auto result = Step(world, {}, {}, navigation);
        REQUIRE(result);
        for (const auto &event : result.value.events) {
            if (event.source.value < 1u || event.source.value > 4u || event.projectile)
                continue;
            began |= event.kind == EventKind::AttackLaunched;
            struck |= event.kind == EventKind::Hit || event.kind == EventKind::Miss ||
                      event.kind == EventKind::Parried;
        }
    }
    CHECK(began);
    CHECK(struck);
    CHECK(std::abs(Dot(world.regiments.front().pose.position, across) - lateral) < 2.25f);
}
