#include "TestSupport.h"
#include "JsonBindings.h"
#include "battle/AirClearance.h"
#include "battle/Combat.h"
#include "doctest.h"
#include "../src/LocalMelee.h"
#include "../src/MagicRules.h"

using namespace battle;

namespace {
Scenario PegasusDuel() {
    auto scenario = test::Duel();
    scenario.regiments[0].flight_capable = true;
    scenario.units[0].troop = UnitTroop::Mounted;
    return scenario;
}

void SetAltitude(World &world, FlightAltitude altitude, const NavigationService &nav, RegimentId regiment = {1}) {
    Command order;
    order.kind = CommandKind::SetFlightAltitude;
    order.regiment = regiment;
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

TEST_CASE("formation.solo dragon takes high flight and approaches to breathe from low flight") {
    auto scenario = test::Duel();
    scenario.regiments[0].flight_capable = true;
    scenario.regiments[0].disallow_temporary_command = true;
    scenario.regiments[0].autonomous_single_figure = true;
    scenario.regiments[0].pose.position.x = scenario.units[0].pose.position.x = -28.f;
    scenario.regiments[1].pose.position.x = scenario.units[1].pose.position.x = 26.f;
    scenario.field_bounds = TerrainFieldBounds{36.f, 12.f};
    scenario.obstacles.push_back({-2, -12, 2, 12, false, TerrainFeature::River});
    scenario.units[0].ranged_weapon = RangedWeapon::Arcane;
    scenario.units[0].weapon.range = 4.f;
    scenario.units[0].ranged_attack = WeaponSpec{.range = 18.f};
    scenario.units[0].ammunition = 6;
    scenario.units[1].health = 100.f;
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto &world = built.value;
    const GridNavigationService nav(scenario.obstacles, 1.f, 72, 24, {-36, -12, 0});
    bool flew_high = false;
    bool breathed_low = false;
    for (int tick = 0; tick != 700 && !breathed_low; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        const auto *dragon = FindUnit(world, {1});
        flew_high = flew_high || dragon->pose.position.z == FlightHeight(FlightAltitude::High);
        if (dragon->pose.position.z == FlightHeight(FlightAltitude::Low))
            breathed_low = std::ranges::any_of(world.events, [](const auto &event) {
                return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} && event.projectile;
            });
    }
    CHECK(flew_high);
    CHECK(breathed_low);
    auto *dragon = FindUnit(world, {1});
    CHECK(dragon->pose.position.x > 2.f);
    dragon->ammunition_remaining = 0;
    bool struck_grounded = false;
    for (int tick = 0; tick != 400 && !struck_grounded; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        if (dragon->pose.position.z == FlightHeight(FlightAltitude::Ground))
            struck_grounded = std::ranges::any_of(world.events, [](const auto &event) {
                return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} && !event.projectile;
            });
    }
    CHECK(struck_grounded);
}

TEST_CASE("formation.pegasus cavalry approaches the back of a ranged line while airborne") {
    auto scenario = PegasusDuel();
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;
    scenario.field_bounds = TerrainFieldBounds{45.f, 18.f};
    scenario.regiments[0].pose.position.x = scenario.units[0].pose.position.x = -20.f;
    scenario.regiments[1].pose.position.x = scenario.units[1].pose.position.x = 6.f;
    scenario.units[0].cavalry = CavalryClass::Heavy;
    scenario.units[0].weapon.range = 2.4f;
    scenario.units[1].archer = true;
    scenario.units[1].ranged_weapon = RangedWeapon::Bow;
    scenario.units[1].weapon = {.damage = .01f, .range = 22.f};
    scenario.units[0].health = scenario.units[1].health = 100.f;
    scenario.officers.push_back({{1}, {1}, 2, .8f, .8f, .8f, 18.f});
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto &world = built.value;
    const FlatNavigationService nav;
    bool reached_rear = false;
    bool landed_rear = false;
    bool attacked = false;
    for (int tick = 0; tick != 850 && !attacked; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        const auto *riders = FindRegiment(world, {1});
        if (riders->pose.position.z > 0.f)
            CHECK(riders->charge_runup_m == 0.f);
        if (riders->pose.position.x > 8.f && riders->pose.position.z >= 5.f)
            reached_rear = true;
        if (reached_rear && riders->pose.position.x > 7.f && riders->pose.position.z == 0.f)
            landed_rear = true;
        if (landed_rear)
            attacked = std::ranges::any_of(world.events, [](const auto &event) {
                return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} && !event.projectile;
            });
    }
    CHECK(reached_rear);
    CHECK(landed_rear);
    CHECK(attacked);
}

TEST_CASE("formation.solo siege lizard alone can throw a rock beyond artillery range") {
    auto scenario = test::Duel();
    scenario.regiments[0].pose.position.x = scenario.units[0].pose.position.x = -24.f;
    scenario.regiments[1].pose.position.x = scenario.units[1].pose.position.x = 24.f;
    scenario.regiments[0].autonomous_single_figure = true;
    auto &lizard = scenario.units[0];
    lizard.platform = BattlePlatform::Catapult;
    lizard.archer = true;
    lizard.weapon.range = 55.f;
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    CHECK(FindUnit(built.value, {1})->weapon.range == 55.f);
    const FlatNavigationService nav;
    const auto launchedByLizard = [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} && event.projectile;
    };
    constexpr Tick lift_ticks = 8;
    for (Tick tick = 0; tick < lift_ticks; ++tick) {
        REQUIRE(Step(built.value, {}, {}, nav));
        REQUIRE(std::ranges::none_of(built.value.events, launchedByLizard));
        CHECK(built.value.attacks.empty());
    }
    auto restored = Restore(nlohmann::json(Capture(built.value)).get<Snapshot>());
    REQUIRE(restored);
    REQUIRE(Step(restored.value, {}, {}, nav));
    REQUIRE(Step(built.value, {}, {}, nav));
    CHECK(StateHash(built.value) == StateHash(restored.value));
    const auto release = std::ranges::find_if(built.value.events, launchedByLizard);
    REQUIRE(release != built.value.events.end());
    CHECK(release->tick == lift_ticks);
    REQUIRE(built.value.attacks.size() == 1);
    CHECK(built.value.attacks.front().due_tick == release->due_tick);

    scenario.regiments[0].pose.position.x = lizard.pose.position.x = 12.f;
    auto close_lizard = CreateWorld(scenario, 2);
    REQUIRE(close_lizard);
    REQUIRE(Step(close_lizard.value, {}, {}, nav));
    CHECK(std::ranges::none_of(close_lizard.value.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} && event.projectile;
    }));

    scenario.regiments[0].autonomous_single_figure = false;
    auto ordinary = CreateWorld(scenario, 2);
    REQUIRE(ordinary);
    CHECK(FindUnit(ordinary.value, {1})->weapon.range == 40.f);
    REQUIRE(Step(ordinary.value, {}, {}, nav));
    CHECK(std::ranges::any_of(ordinary.value.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} && event.projectile;
    }));
}

TEST_CASE("formation.pegasus and a nearby ground fighter exchange blows only within elevation reach") {
    auto scenario = PegasusDuel();
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;
    scenario.units[0].cavalry = CavalryClass::Heavy;
    for (auto &unit : scenario.units) {
        unit.health = 100.f;
        unit.weapon = {.damage = 4.f, .range = .9f, .cooldown_ticks = 3, .windup_ticks = 1};
    }
    const FlatNavigationService nav;
    const auto striking = [&](FlightAltitude altitude) {
        auto built = CreateWorld(scenario, 2);
        REQUIRE(built);
        auto &world = built.value;
        SetAltitude(world, altitude, nav);
        const auto station = FindRegiment(world, {1})->pose.position.x;
        auto &other = *FindRegiment(world, {2});
        auto &fighter = *FindUnit(world, {2});
        other.pose.position.x = fighter.pose.position.x = station + .8f;
        other.slots.front().position.x = fighter.slot.position.x = station + .8f;
        std::array<float, 2> amounts{};
        for (int tick = 0; tick != 6; ++tick) {
            REQUIRE(Step(world, {}, {}, nav));
            for (const auto &event : world.events)
                if (event.kind == EventKind::Hit && !event.projectile)
                    amounts[event.source.value - 1] = event.amount;
        }
        return amounts;
    };
    const auto low = striking(FlightAltitude::Low);
    CHECK(low[0] == doctest::Approx(4.6f).epsilon(.02));
    CHECK(low[1] == doctest::Approx(3.4f).epsilon(.02));
    const auto high = striking(FlightAltitude::High);
    CHECK(high[0] == 0.f);
    CHECK(high[1] == 0.f);
}

TEST_CASE("formation.elven bow line stops its approach near maximum firing range") {
    auto scenario = test::Duel();
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].pose.position.x = scenario.units[0].pose.position.x = -40.f;
    scenario.regiments[1].pose.position.x = scenario.units[1].pose.position.x = 8.f;
    scenario.regiments[0].loose_skirmish = true;
    scenario.regiments[0].long_range_skirmish = true;
    scenario.units[0].archer = true;
    scenario.units[0].ranged_weapon = RangedWeapon::Bow;
    scenario.units[0].weapon = {.damage = .01f, .range = 28.f};
    scenario.units[1].health = 100.f;
    scenario.officers.push_back({{1}, {1}, 2, .8f, .8f, .8f, 18.f});
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto &world = built.value;
    const FlatNavigationService nav;
    bool fired = false;
    for (int tick = 0; tick != 400; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        fired = fired || std::ranges::any_of(world.events, [](const auto &event) {
            return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} && event.projectile;
        });
    }
    const auto *line = FindRegiment(world, {1});
    CHECK(fired);
    const auto *archer = FindUnit(world, {1});
    const float stand_off = .9f * ProjectileRange(world, *archer, FindUnit(world, {2})->pose.position);
    CHECK(line->pose.position.x > scenario.regiments[0].pose.position.x + 1.f);
    CHECK((8.f - line->pose.position.x) == doctest::Approx(stand_off).epsilon(.035));

    Order assault;
    assault.recipient = {2};
    assault.type = OrderType::MeleeAssault;
    assault.target_regiment = {1};
    assault.created_tick = assault.delivery_tick = world.tick;
    assault.expiry_tick = world.tick + 600;
    REQUIRE(SubmitOrder(world, assault) == Status::Ok);
    const float opening_pos = line->pose.position.x;
    bool fired_while_backing_up = false;
    for (int tick = 0; tick != 150; ++tick) {
        const float before = line->pose.position.x;
        REQUIRE(Step(world, {}, {}, nav));
        if (line->pose.position.x < before)
            fired_while_backing_up |= std::ranges::any_of(world.events, [](const auto &event) {
                return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} && event.projectile;
            });
    }
    CHECK(line->pose.position.x < opening_pos - 1.f);
    CHECK(fired_while_backing_up);
    CHECK((FindRegiment(world, {2})->pose.position.x - line->pose.position.x) >= .7f * stand_off);

    Order hold;
    hold.recipient = {1};
    hold.type = OrderType::HoldLine;
    hold.point = line->pose.position;
    hold.created_tick = hold.delivery_tick = world.tick;
    hold.expiry_tick = world.tick + 100;
    hold.player_direct = true;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    const float hold_pos = line->pose.position.x;
    for (int tick = 0; tick != 40; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(line->pose.position.x == doctest::Approx(hold_pos));
}

namespace {
Scenario DragonWoundDuel() {
    auto scenario = test::Duel();
    scenario.regiments[0].flight_capable = true;
    scenario.regiments[0].autonomous_single_figure = true;
    auto &dragon = scenario.units[0];
    dragon.dragon_body_wound_limit = 4;
    dragon.health = 100.f;
    return scenario;
}

void WoundDragon(World &world, int32_t zone_roll, bool hit = true) {
    constexpr uint64_t WoundSalt = 0x445241474F4Eull;
    while (DeterministicD20(world.seed, world.tick, {1}, WoundSalt ^ world.next_event_id) != zone_roll)
        ++world.next_event_id;
    world.attacks.push_back({.id = {world.next_event_id++}, .source = {2}, .target = {1},
        .due_tick = world.tick, .damage = .01f, .hit = hit, .projectile = true});
    CommitCombatEvents(world, {});
    ++world.tick;
}
}

TEST_CASE("formation.ground infantry can strike an enlarged dragon from outside its body") {
    auto scenario = DragonWoundDuel();
    scenario.rules.local_melee = true;
    scenario.regiments[0].formation = {1, 6.4f, 3.2f};
    scenario.regiments[0].pose.position.x = scenario.units[0].pose.position.x = 0.f;
    scenario.regiments[1].pose.position.x = scenario.units[1].pose.position.x = 3.65f;
    scenario.units[0].weapon.range = 5.f;
    scenario.units[1].weapon.range = .9f;
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto &world = built.value;
    auto &dragon = *FindUnit(world, {1});
    auto &infantry = *FindUnit(world, {2});
    const LocalMelee contact(world, .05f);
    CHECK(contact.StrikeTarget(infantry, 1) == &dragon);
    CHECK(contact.MeleeReach(dragon, infantry, dragon.weapon.range) == 5.f);
}

TEST_CASE("formation.dragon body wound limits and unusable locations survive replay snapshots") {
    auto built = CreateWorld(DragonWoundDuel(), 2);
    REQUIRE(built);
    auto &world = built.value;
    auto &dragon = *FindUnit(world, {1});
    WoundDragon(world, 1, false);
    CHECK((dragon.dragon_wounds == DragonWounds{}));
    WoundDragon(world, 19);
    WoundDragon(world, 20);
    WoundDragon(world, 11);
    CHECK(DragonGroundSpeedScale(dragon) == .5f);
    WoundDragon(world, 12);
    WoundDragon(world, 13);
    CHECK(dragon.alive);
    CHECK(dragon.dragon_wounds.tail == 1);
    CHECK(dragon.dragon_wounds.torso == 2);
    CHECK(dragon.dragon_wounds.forelegs == 2);
    CHECK(DragonGroundSpeedScale(dragon) == 0.f);
    const auto wounded_hash = StateHash(world);
    auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == wounded_hash);
    CHECK(FindUnit(restored.value, {1})->dragon_wounds == dragon.dragon_wounds);
    FindUnit(restored.value, {1})->dragon_wounds = {};
    CHECK(StateHash(restored.value) != wounded_hash);
    WoundDragon(world, 2);
    CHECK(dragon.alive);
    WoundDragon(world, 10);
    CHECK_FALSE(dragon.alive);
}

TEST_CASE("formation.dragon head injury is fatal and losing both wings in the air causes a fall") {
    auto built = CreateWorld(DragonWoundDuel(), 2);
    REQUIRE(built);
    auto &world = built.value;
    auto &dragon = *FindUnit(world, {1});
    const FlatNavigationService nav;
    SetAltitude(world, FlightAltitude::High, nav);
    REQUIRE(dragon.pose.position.z == FlightHeight(FlightAltitude::High));
    WoundDragon(world, 14);
    CHECK(dragon.alive);
    CHECK(DragonFlightSpeedScale(dragon) == .5f);
    WoundDragon(world, 18);
    CHECK_FALSE(dragon.alive);
    CHECK(dragon.dragon_wounds.wings == 2);
    CHECK(dragon.pose.position.z == 0.f);
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::CorpseDropped && event.target == UnitId{1};
    }));

    auto grounded = CreateWorld(DragonWoundDuel(), 2);
    REQUIRE(grounded);
    auto &landed = *FindUnit(grounded.value, {1});
    WoundDragon(grounded.value, 14);
    WoundDragon(grounded.value, 18);
    CHECK(landed.alive);
    CHECK(DragonFlightSpeedScale(landed) == 0.f);
    SetAltitude(grounded.value, FlightAltitude::High, nav);
    CHECK(landed.pose.position.z == 0.f);
    WoundDragon(grounded.value, 1);
    CHECK_FALSE(landed.alive);
    CHECK(landed.dragon_wounds.head == 1);
}

TEST_CASE("formation.time skiff keeps altitude and climb speed through a replay snapshot") {
    auto scenario = test::Duel();
    scenario.field_bounds = TerrainFieldBounds{30, 12};
    scenario.obstacles.push_back({-2, -12, 2, 12, false, TerrainFeature::River});
    const UnitId pilot{3};
    UnitSpec sorceress;
    sorceress.id = pilot;
    sorceress.pose.position = {-3.f, -4.f, 1.f};
    sorceress.speed = 16.f;
    sorceress.time_skiff = true;
    scenario.units.push_back(sorceress);
    scenario.officers.push_back({.id = {1}, .unit = pilot, .magic_school = MagicSchool::Time});
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto &world = built.value;
    FlatNavigationService nav;
    const auto queue = [&](Command command) {
        command.unit = pilot;
        const CommandEnvelope input{world.tick, world.tick + 1, command};
        REQUIRE(Step(world, {&input, 1}, {}, nav));
    };
    queue({.kind = CommandKind::AcquireControl});
    REQUIRE(world.controlled == pilot);
    queue({.kind = CommandKind::SetFlightAltitude, .flight_altitude = FlightAltitude::High});
    auto &flyer = *FindUnit(world, pilot);
    REQUIRE(flyer.pose.position.z == 6.f);
    REQUIRE(flyer.time_skiff_climb_until > world.tick);
    const auto save = nlohmann::json(Capture(world));
    const auto restored = Restore(save.get<Snapshot>());
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
    CHECK(FindUnit(restored.value, pilot)->pose.position.z == 6.f);
    queue({.kind = CommandKind::SetFlightAltitude, .flight_altitude = FlightAltitude::Ground});
    CHECK(flyer.pose.position.z == 6.f);
    queue({.kind = CommandKind::SetFlightAltitude, .flight_altitude = FlightAltitude::Low});
    REQUIRE(flyer.pose.position.z == 1.f);
    const float x = flyer.pose.position.x;
    queue({.kind = CommandKind::MoveControlledUnit, .velocity = {16.f, 0.f, 0.f}});
    CHECK(flyer.pose.position.x - x == doctest::Approx(.4f));
    for (int tick = 0; tick != 18; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(flyer.pose.position.x > 2.f);
    CHECK(flyer.pose.position.z == 1.f);
}

TEST_CASE("formation.pegasus artillery cannot aim or hit while the rider is airborne") {
    auto scenario = PegasusDuel();
    auto &gun = scenario.units[1];
    gun.platform = BattlePlatform::FieldGun;
    gun.archer = true;
    gun.weapon.range = 90.f;
    for (const auto altitude : {FlightAltitude::Ground, FlightAltitude::Low, FlightAltitude::High}) {
        CAPTURE(altitude);
        auto built = CreateWorld(scenario, 2);
        REQUIRE(built);
        auto &world = built.value;
        auto &rider = *FindUnit(world, {1});
        rider.pose.position.z = FindRegiment(world, {1})->pose.position.z = FlightHeight(altitude);
        std::vector<BattleEvent> shots;
        BuildCombatEvents(world, shots);
        const bool aimed = std::ranges::any_of(shots, [](const BattleEvent &shot) {
            return shot.source == UnitId{2} && shot.target == UnitId{1};
        });
        CHECK(aimed == (altitude == FlightAltitude::Ground));
        world.attacks.push_back({.id = {world.next_event_id++}, .source = {2}, .target = {1},
            .due_tick = world.tick, .damage = 20.f, .hit = true, .projectile = true});
        CommitCombatEvents(world, {});
        CHECK(rider.alive == (altitude != FlightAltitude::Ground));
    }
}

TEST_CASE("formation.pegasus airborne protection subtracts two from ranged D20 attacks") {
    auto scenario = PegasusDuel();
    scenario.units[0].d20 = D20Profile{};
    scenario.units[1].d20 = D20Profile{};
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto &world = built.value;
    auto &rider = *FindUnit(world, {1});
    auto &archer = *FindUnit(world, {2});
    constexpr uint64_t attack_salt = 0x443230415454414bull;
    while (DeterministicD20(world.seed, world.tick, archer.id, attack_salt) != 11)
        ++world.tick;
    CHECK(PassesD20Attack(world, archer, rider, true));
    for (const auto altitude : {FlightAltitude::Low, FlightAltitude::High}) {
        rider.pose.position.z = FlightHeight(altitude);
        CHECK_FALSE(PassesD20Attack(world, archer, rider, true));
        ++archer.d20->attack_bonus;
        CHECK(PassesD20Attack(world, archer, rider, true));
        --archer.d20->attack_bonus;
        CHECK(PassesD20Attack(world, archer, rider, false));
    }
}

TEST_CASE("formation.manually controlled dragon can take off, fly, breathe, and land to strike") {
    auto scenario = DragonWoundDuel();
    scenario.rules.local_melee = true;
    scenario.regiments[0].pose.position.x = scenario.units[0].pose.position.x = 0.f;
    scenario.units[0].speed = 4.f;
    scenario.units[0].weapon.range = 4.f;
    scenario.units[0].ranged_weapon = RangedWeapon::Arcane;
    scenario.units[0].ranged_attack = WeaponSpec{.range = 16.f};
    scenario.units[0].ammunition = 6;
    scenario.units[1].health = 100.f;
    scenario.units[1].speed = scenario.regiments[1].speed = 0.f;
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto &world = built.value;
    FlatNavigationService nav;
    const auto command = [&](Command order) {
        order.unit = {1};
        const CommandEnvelope input{world.tick, world.tick + 1, order};
        REQUIRE(Step(world, {&input, 1}, {}, nav));
    };
    const auto await_attack = [&](bool projectile) {
        for (int tick = 0; tick != 45; ++tick) {
            if (std::ranges::any_of(world.events, [&](const BattleEvent &event) {
                    return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} &&
                           event.target == UnitId{2} && event.projectile == projectile;
                }))
                return true;
            REQUIRE(Step(world, {}, {}, nav));
        }
        return false;
    };
    command({.kind = CommandKind::AcquireControl});
    REQUIRE(world.controlled == UnitId{1});
    command({.kind = CommandKind::SetFlightAltitude, .regiment = {1}, .flight_altitude = FlightAltitude::Low});
    auto &dragon = *FindUnit(world, {1});
    for (int tick = 0; tick != 10; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(dragon.pose.position.z == FlightHeight(FlightAltitude::Low));
    command({.kind = CommandKind::AttackControlledUnit, .target = {2}});
    CHECK(await_attack(true));
    command({.kind = CommandKind::MoveControlledUnit, .velocity = {4.f, 0.f, 0.f}});
    for (int tick = 0; tick != 34; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(dragon.pose.position.x > 6.f);
    command({.kind = CommandKind::MoveControlledUnit});
    command({.kind = CommandKind::SetFlightAltitude, .regiment = {1}, .flight_altitude = FlightAltitude::Ground});
    for (int tick = 0; tick != 10; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(dragon.pose.position.z == 0.f);
    CHECK(await_attack(false));
}

TEST_CASE("formation.high flight clears allied and opposing flyers on an out-and-back course") {
    auto scenario = DragonWoundDuel();
    scenario.rules.local_melee = true;
    scenario.field_bounds = TerrainFieldBounds{25.f, 3.f};
    scenario.regiments[0].formation = scenario.regiments[1].formation = {1, 2.f, 1.f};
    scenario.regiments[1].flight_capable = true;
    scenario.regiments[1].autonomous_single_figure = true;
    scenario.units[1].dragon_body_wound_limit = 4;
    scenario.regiments.push_back({.id = {3}, .pose = {{0.f, 0.f, 0.f}, 0.f}, .flight_capable = true});
    scenario.units.push_back({.id = {3}, .regiment = {3}, .troop = UnitTroop::Mounted});
    for (auto &unit : scenario.units) {
        unit.health = 100.f;
        unit.weapon = {.damage = .01f, .range = .1f};
    }
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto &world = built.value;
    const FlatNavigationService nav;
    const auto order = [&](RegimentId regiment, OrderType type, float x, float yaw) {
        REQUIRE(SubmitOrder(world, {.recipient = regiment, .type = type, .point = {x, 0.f, 0.f},
            .created_tick = world.tick, .delivery_tick = world.tick,
            .expiry_tick = world.tick + 500, .player_direct = true, .facing = yaw}) == Status::Ok);
    };
    for (const auto id : {RegimentId{1}, RegimentId{2}, RegimentId{3}}) {
        const auto &r = *FindRegiment(world, id);
        order(id, OrderType::HoldLine, r.pose.position.x, r.pose.yaw);
        SetAltitude(world, FlightAltitude::High, nav, id);
    }
    const auto &west = *FindUnit(world, {1});
    const auto &east = *FindUnit(world, {2});
    for (const float direction : {1.f, -1.f}) {
        CAPTURE(direction);
        order({1}, OrderType::MoveTo, direction * 10.f, direction > 0.f ? 0.f : Pi);
        order({2}, OrderType::MoveTo, -direction * 10.f, direction > 0.f ? Pi : 0.f);
        bool passed_middle = false;
        for (int tick = 0; tick != 360; ++tick) {
            REQUIRE(Step(world, {}, {}, nav));
            if (!passed_middle && std::abs(west.pose.position.x) < .5f) {
                passed_middle = true;
                const auto restored = Restore(Capture(world));
                REQUIRE(restored);
                CHECK(StateHash(restored.value) == StateHash(world));
            }
        }
        CHECK(passed_middle);
        CHECK(west.pose.position.x == doctest::Approx(direction * 10.f));
        CHECK(east.pose.position.x == doctest::Approx(-direction * 10.f));
        CHECK(west.pose.position.z == FlightHeight(FlightAltitude::High));
        CHECK(east.pose.position.z == FlightHeight(FlightAltitude::High));
        CHECK(FindUnit(world, {3})->pose.position.x == doctest::Approx(0.f));
    }
}

TEST_CASE("formation.low flight still respects bodies at its own level") {
    auto scenario = PegasusDuel();
    scenario.regiments[1].flight_capable = true;
    const auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto world = built.value;
    auto &west = *FindUnit(world, {1});
    auto &east = *FindUnit(world, {2});
    west.pose.position = {-1.f, 0.f, 1.f};
    east.pose.position = {0.f, 0.f, 1.f};
    const LocalMelee contact(world, .05f);
    CHECK(contact.Constrain(west, {1.f, 0.f, 1.f}).x < 0.f);

    east.pose.position.z = 0.f;
    const LocalMelee near_ground(world, .05f);
    CHECK(near_ground.Constrain(west, {1.f, 0.f, 1.f}).x < 0.f);
}

TEST_CASE("formation.a manually piloted high skiff crosses a high opposing dragon") {
    auto scenario = DragonWoundDuel();
    scenario.rules.local_melee = true;
    scenario.regiments[0].pose.position.x = scenario.units[0].pose.position.x = 0.f;
    scenario.regiments[0].speed = scenario.units[0].speed = 0.f;
    scenario.units[0].weapon.damage = .01f;
    const UnitId pilot{3};
    scenario.units.push_back({.id = pilot, .pose = {{-4.f, 0.f, 1.f}, 0.f}, .health = 100.f, .speed = 12.f,
        .independent_team = 1, .time_skiff = true});
    scenario.officers.push_back({.id = {1}, .unit = pilot, .magic_school = MagicSchool::Time});
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto &world = built.value;
    const FlatNavigationService nav;
    SetAltitude(world, FlightAltitude::High, nav);
    const auto queue = [&](Command command) {
        command.unit = pilot;
        const CommandEnvelope input{world.tick, world.tick + 1, command};
        REQUIRE(Step(world, {&input, 1}, {}, nav));
    };
    queue({.kind = CommandKind::AcquireControl});
    REQUIRE(world.controlled == pilot);
    queue({.kind = CommandKind::SetFlightAltitude, .flight_altitude = FlightAltitude::High});
    queue({.kind = CommandKind::MoveControlledUnit, .velocity = {12.f, 0.f, 0.f}});
    for (int tick = 0; tick != 24; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindUnit(world, pilot)->pose.position.x > 4.f);
    CHECK(FindUnit(world, pilot)->pose.position.z == FlightHeight(FlightAltitude::High));
}

TEST_CASE("formation.air clearance separates three high flyers and fades as they draw away") {
    auto scenario = DragonWoundDuel();
    scenario.regiments[1].flight_capable = true;
    scenario.units[1].troop = UnitTroop::Mounted;
    const UnitId pilot{3};
    scenario.units.push_back({.id = pilot, .pose = {{0.f, 0.f, 1.f}, 0.f}, .time_skiff = true});
    scenario.officers.push_back({.id = {1}, .unit = pilot, .magic_school = MagicSchool::Time});
    auto built = CreateWorld(scenario, 2);
    REQUIRE(built);
    auto &world = built.value;
    auto &dragon = *FindUnit(world, {1});
    auto &pegasus = *FindUnit(world, {2});
    auto &skiff = *FindUnit(world, pilot);
    const auto place = [&](UnitState &unit, float x, FlightAltitude altitude) {
        unit.pose.position = {x, 0.f, FlightHeight(altitude)};
        if (auto *regiment = FindRegiment(world, unit.regiment))
            regiment->pose.position = unit.pose.position;
    };
    place(skiff, 0.f, FlightAltitude::High);
    place(dragon, -60.f, FlightAltitude::High);
    place(pegasus, 60.f, FlightAltitude::High);
    AirClearance picture;
    picture.Rebuild(world);
    CHECK(picture.OffsetM(dragon) == 0.);
    CHECK(picture.OffsetM(pegasus) == 0.);

    place(dragon, -17.f, FlightAltitude::High);
    picture.Rebuild(world);
    const double approach = picture.OffsetM(dragon);
    CHECK(approach > 0.);

    place(dragon, 0.f, FlightAltitude::High);
    place(pegasus, 0.f, FlightAltitude::High);
    const auto before = StateHash(world);
    picture.Rebuild(world);
    const double near = picture.OffsetM(dragon);
    CHECK(picture.OffsetM(skiff) == 0.);
    CHECK(near > approach);
    CHECK(near > 2.5);
    CHECK(picture.OffsetM(pegasus) - near > 2.5);
    CHECK(StateHash(world) == before);

    place(dragon, 17.f, FlightAltitude::High);
    place(pegasus, 60.f, FlightAltitude::High);
    picture.Rebuild(world);
    CHECK(picture.OffsetM(dragon) == doctest::Approx(approach));
    place(dragon, 60.f, FlightAltitude::High);
    picture.Rebuild(world);
    CHECK(picture.OffsetM(dragon) == 0.);

    place(pegasus, 0.f, FlightAltitude::Low);
    picture.Rebuild(world);
    CHECK(picture.OffsetM(pegasus) == 0.);
}
