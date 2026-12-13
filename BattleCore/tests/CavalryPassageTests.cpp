#include "TestSupport.h"
#include "battle/Formation.h"
#include "doctest.h"

using namespace battle;

TEST_CASE("navigation.cavalry_recovers_its_files_beyond_dense_musket_infantry") {
    auto scenario = test::Duel(48);
    scenario.rules.regiment_tactics = scenario.rules.local_melee = scenario.rules.sustained_melee = true;
    scenario.field_bounds = TerrainFieldBounds{35.f, 25.f};
    scenario.regiments[0].pose = {{-13.f, 0.f, 0.f}, 0.f};
    scenario.regiments[0].formation = {12, 1.65f, .52f};
    scenario.regiments[0].speed = 5.f;
    scenario.regiments[1].pose = {{0.f, 0.f, 0.f}, 0.f};
    scenario.regiments[1].formation = {16, 1.1f, .25f};
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        if (unit.regiment == RegimentId{1}) {
            unit.troop = UnitTroop::Mounted;
            unit.cavalry = CavalryClass::Heavy;
            unit.speed = 6.1f;
        } else {
            unit.ranged_weapon = RangedWeapon::Musket;
            unit.archer = true;
            unit.ammunition = 0;
        }
    }
    bool allied = true;
    SUBCASE("allied musket line") { scenario.regiments[1].team = scenario.regiments[0].team; }
    SUBCASE("hostile musket line") { allied = false; }

    auto created = CreateWorld(scenario, 18);
    REQUIRE(created);
    auto &world = created.value;
    const auto &riders = world.regiments.front();
    const auto &foot = world.regiments.back();
    const GridNavigationService nav(scenario.obstacles, 1.f, 71, 51, {-35.f, -25.f, 0.f});
    Order hold;
    hold.recipient = foot.id;
    hold.type = OrderType::Hold;
    hold.player_direct = true;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    Order march;
    march.recipient = riders.id;
    march.type = OrderType::MoveTo;
    march.point = {13.f, 0.f, 0.f};
    march.facing = 0.f;
    march.player_direct = true;
    REQUIRE(SubmitOrder(world, march) == Status::Ok);

    float min_clearance = 100.f;
    bool crossed_infantry = false;
    for (int tick = 0; tick < 800; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        crossed_infantry |= RectanglesOverlap(riders.pose, Footprint(riders), foot.pose, Footprint(foot));
        for (const auto rider : riders.units)
            for (const auto soldier : foot.units)
                min_clearance = std::min(min_clearance, Distance(FindUnit(world, rider)->pose.position,
                                                               FindUnit(world, soldier)->pose.position));
    }
    CHECK(min_clearance >= .768f);
    CHECK(crossed_infantry == allied);
    REQUIRE(riders.order);
    if (allied) {
        CHECK(foot.pose.position == Vec3{});
        CHECK(riders.order->status == OrderStatus::Completed);
        CHECK(Distance(riders.pose.position, march.point) < .01f);
        float max_lag = 0.f;
        for (const auto id : riders.units) {
            const auto &rider = *FindUnit(world, id);
            max_lag = std::max(max_lag, Distance(rider.pose.position, rider.slot.position));
        }
        CHECK(max_lag < .08f);
    }
}
