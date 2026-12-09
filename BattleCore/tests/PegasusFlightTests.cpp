#include "TestSupport.h"
#include "JsonBindings.h"
#include "battle/Combat.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario PegasusDuel() {
    auto scenario = test::Duel();
    scenario.regiments[0].flight_capable = true;
    scenario.units[0].troop = UnitTroop::Mounted;
    return scenario;
}

void SetAltitude(World &world, FlightAltitude altitude, const NavigationService &nav) {
    Command order;
    order.kind = CommandKind::SetFlightAltitude;
    order.regiment = {1};
    order.flight_altitude = altitude;
    const CommandEnvelope input{world.tick, world.tick + 1, order};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    for (int tick = 0; tick != 40; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
}
}

TEST_CASE("formation.pegasus commands produce real ground, low and high elevations") {
    auto built = CreateWorld(PegasusDuel(), 2);
    REQUIRE(built);
    auto &world = built.value;
    FlatNavigationService nav;
    for (const auto altitude : {FlightAltitude::Low, FlightAltitude::High, FlightAltitude::Ground}) {
        SetAltitude(world, altitude, nav);
        CHECK(FindRegiment(world, {1})->pose.position.z == FlightHeight(altitude));
        CHECK(FindUnit(world, {1})->pose.position.z == FlightHeight(altitude));
        const nlohmann::json saved = Capture(world);
        const auto restored = Restore(saved.get<Snapshot>());
        REQUIRE(restored);
        CHECK(StateHash(restored.value) == StateHash(world));
    }
}

TEST_CASE("formation.pegasus high flight crosses river and regiment, with landing clearance") {
    auto scenario = PegasusDuel();
    scenario.field_bounds = TerrainFieldBounds{30, 12};
    scenario.obstacles.push_back({-2, -12, 2, 12, false, TerrainFeature::River});
    scenario.rules.adaptive_battle = true;
    scenario.rules.local_melee = true;
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto &world = built.value;
    GridNavigationService nav(scenario.obstacles, 1.f, 60, 24, {-30, -12, 0});
    const Pose across{{15, 0, 0}, 0};
    SetAltitude(world, FlightAltitude::Low, nav);
    CHECK(FindFormationRoute(nav, world, *FindRegiment(world, {1}), across).status == Status::NoPath);
    SetAltitude(world, FlightAltitude::High, nav);
    CHECK(FindFormationRoute(nav, world, *FindRegiment(world, {1}), across).status == Status::Ok);

    Order move;
    move.recipient = {1};
    move.type = OrderType::MoveTo;
    move.point = across.position;
    move.facing = across.yaw;
    move.created_tick = move.delivery_tick = world.tick;
    move.expiry_tick = world.tick + 600;
    move.player_direct = true;
    REQUIRE(SubmitOrder(world, move) == Status::Ok);
    for (int tick = 0; tick != 350; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindRegiment(world, {1})->pose.position.x == doctest::Approx(15.f));
    CHECK(FindUnit(world, {1})->pose.position.z == 6.f);
    CHECK(FindRegiment(world, {1})->order->status == OrderStatus::Completed);

    auto &regiment = *FindRegiment(world, {1});
    regiment.pose.position.x = FindRegiment(world, {2})->pose.position.x;
    FindUnit(world, {1})->pose.position.x = regiment.pose.position.x;
    SetAltitude(world, FlightAltitude::Ground, nav);
    CHECK(regiment.pose.position.z == 6.f);
}

TEST_CASE("formation.pegasus AI climbs on approach and airborne targets take projectile fire") {
    auto scenario = PegasusDuel();
    scenario.regiments[1].pose.position.x = scenario.units[1].pose.position.x = 40.f;
    scenario.units[0].health = 20.f;
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto &world = built.value;
    FlatNavigationService nav;
    for (int tick = 0; tick != 40; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(FindUnit(world, {1})->pose.position.z == 6.f);

    auto &enemy = *FindUnit(world, {2});
    enemy.pose.position.x = FindUnit(world, {1})->pose.position.x + 2.f;
    enemy.weapon.range = 5.f;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(std::ranges::none_of(world.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched;
    }));
    enemy.archer = true;
    enemy.ranged_weapon = RangedWeapon::Bow;
    enemy.weapon.range = 34.f;
    enemy.weapon.damage = .01f;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.target == UnitId{1} && event.projectile;
    }));

    FindRegiment(world, {2})->pose.position.x = enemy.pose.position.x;
    for (int tick = 0; tick != 40; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindUnit(world, {1})->pose.position.z == 0.f);
}

TEST_CASE("formation.pegasus casualty lands and emits its visual fall from the actual altitude") {
    auto built = CreateWorld(PegasusDuel(), 2);
    REQUIRE(built);
    auto &world = built.value;
    FlatNavigationService nav;
    SetAltitude(world, FlightAltitude::High, nav);
    auto &rider = *FindUnit(world, {1});
    const auto xy = rider.pose.position;
    world.attacks.push_back({.id = {world.next_event_id++}, .source = {2}, .target = {1},
        .due_tick = world.tick, .damage = 20.f, .hit = true, .projectile = true});
    CommitCombatEvents(world, {});
    REQUIRE_FALSE(rider.alive);
    CHECK((rider.pose.position == Vec3{xy.x, xy.y, 0.f}));
    const auto fall = std::ranges::find(world.events, EventKind::CorpseDropped, &BattleEvent::kind);
    REQUIRE(fall != world.events.end());
    CHECK(fall->target == rider.id);
    CHECK(fall->amount == 6.f);
}
