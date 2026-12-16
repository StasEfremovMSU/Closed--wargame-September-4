#include "TestSupport.h"
#include "ReplayIo.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "../src/LocalMelee.h"
#include "../src/RegimentDiscipline.h"
#include "doctest.h"

using namespace battle;

namespace {
World GunFixture(float distance, unsigned troops, unsigned columns = 0,
                 UnitTroop troop = UnitTroop::Infantry, float health = 10.f,
                 FieldGunClass gun_class = FieldGunClass::Heavy) {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    scenario.rules.local_melee = true;
    scenario.regiments[0].pose = {{0, 0, 0}, 0};
    scenario.regiments[1].pose = {{distance, 0, 0}, Pi};
    scenario.regiments[1].formation = {columns ? columns : troops, 1.4f, .3f};
    auto &gun = scenario.units[0];
    gun.platform = BattlePlatform::FieldGun;
    gun.field_gun_class = gun_class;
    gun.archer = true;
    gun.weapon = {26.f, 210.f, 160, 1, 84.f, 1.f};
    gun.pose = scenario.regiments[0].pose;
    scenario.units[1].health = health;
    scenario.units[1].troop = troop;
    scenario.units[1].pose = scenario.regiments[1].pose;
    for (unsigned i = 1; i < troops; ++i) {
        UnitSpec unit = scenario.units[1];
        unit.id = {i + 2u};
        scenario.units.push_back(unit);
    }
    auto result = CreateWorld(scenario, 31);
    REQUIRE(result);
    return std::move(result.value);
}
BattleEvent LaunchGun(World &world) {
    std::vector<BattleEvent> launches;
    BuildCombatEvents(world, launches);
    REQUIRE(launches.size() == 1);
    REQUIRE(launches.front().source == UnitId{1});
    CommitCombatEvents(world, launches);
    return launches.front();
}

void ResolveGun(World &world, const BattleEvent &shot) {
    world.tick = shot.due_tick - 1;
    world.events.clear();
    CommitCombatEvents(world, {});
}

int HitCount(const World &world, EventId shot) {
    return int(std::ranges::count_if(world.events, [shot](const auto &event) {
        return event.kind == EventKind::Hit && event.cause == shot;
    }));
}
} // namespace

TEST_CASE("combat.a_caisson_delivers_field_gun_ammunition_only_if_it_survives") {
    bool destroy_cart = false;
    bool round_shot = false;
    bool blocked_rear = false;
    bool standard_rules = false;
    SUBCASE("a complete delivery") {}
    SUBCASE("round shot hits the cart in transit") { destroy_cart = round_shot = true; }
    SUBCASE("a detached raider reaches the cart") { destroy_cart = true; }
    SUBCASE("blocked rear calls for an unload point on the shoulder") { blocked_rear = true; }
    SUBCASE("field gun without regiment tactics") { standard_rules = true; }
    auto scenario = GunFixture(240.f, 1, 1, UnitTroop::Infantry, 1000.f).scenario;
    if (blocked_rear)
        scenario.obstacles.push_back({-4.f, -.8f, -2.8f, .8f, true});
    if (standard_rules)
        scenario.rules.regiment_tactics = false;
    if (round_shot) {
        scenario.regiments[1].pose = {{-90.f, 0.f, 0.f}, 0.f};
        auto &enemy = scenario.units[1];
        enemy.pose = scenario.regiments[1].pose;
        enemy.archer = true;
        enemy.platform = BattlePlatform::FieldGun;
    }
    auto made = CreateWorld(scenario, 31);
    REQUIRE(made);
    auto &world = made.value;
    auto &gun = *FindUnit(world, {1});
    gun.ammunition_remaining = 0;
    FindUnit(world, {2})->ready_tick = 10000;
    const auto trace = [&](std::string_view reason) {
        return std::ranges::any_of(world.events, [&](const auto &event) { return event.reason == reason; });
    };
    FlatNavigationService nav;
    bool departed = false;
    for (int tick = 0; tick < 25 && !departed; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        departed = trace("artillery supply dispatched");
    }
    REQUIRE(departed);
    CHECK(gun.ammunition_remaining == 0);
    auto &battery = *FindRegiment(world, {1});
    REQUIRE(battery.artillery_supply);
    CHECK(battery.artillery_supply->status == ArtillerySupplyStatus::EnRoute);
    CHECK(battery.artillery_supply->pose.position.x < battery.pose.position.x - 6.f);
    const Tick dispatch_tick = world.tick;
    test::TempDir directory;
    auto path = directory.path / "caisson.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    auto loaded = io::LoadSnapshot(path);
    REQUIRE(loaded);
    CHECK(StateHash(loaded.value.state) == StateHash(world));
    if (round_shot) {
        const auto id = EventId{world.next_event_id++};
        world.last_launch_id = id.value;
        PendingAttack hit{id, {2}, {1}, world.tick + 1, 26.f, true, 210.f, true};
        hit.round_shot = RoundShotTrajectory{FindUnit(world, {2})->pose.position, gun.pose.position};
        world.attacks.push_back(hit);
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(trace("artillery supply destroyed"));
    } else if (destroy_cart) {
        FindUnit(world, {2})->pose.position = battery.artillery_supply->pose.position + Vec3{0.f, 1.f, 0.f};
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(trace("artillery supply destroyed"));
    }
    bool arrived = false;
    for (unsigned tick = 0; tick < 650 && !arrived; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        CHECK_FALSE(trace("artillery supply dispatched"));
        arrived = trace("artillery supply delivered");
    }
    CHECK(arrived == !destroy_cart);
    CHECK(gun.ammunition_remaining == (destroy_cart ? 0u : gun.ammunition));
    if (destroy_cart) {
        CHECK(battery.artillery_supply->status == ArtillerySupplyStatus::Destroyed);
    } else {
        CHECK(world.tick - dispatch_tick > 100);
        CHECK(battery.artillery_supply->status == ArtillerySupplyStatus::Delivered);
        gun.ammunition_remaining = 0;
        bool departed_again = false;
        for (int tick = 0; tick < 25 && !departed_again; ++tick) {
            REQUIRE(Step(world, {}, {}, nav));
            departed_again = trace(ArtillerySupplyDispatched);
        }
        CHECK(departed_again);
    }
}

TEST_CASE("combat.light_field_gun_moves_faster_and_must_deploy_before_firing") {
    auto heavy = GunFixture(130.f, 1);
    auto light = GunFixture(130.f, 1, 1, UnitTroop::Infantry, 1000.f, FieldGunClass::Light);
    auto &battery = light.regiments.front();
    const auto *gun = FindUnit(light, {1});
    REQUIRE(gun);
    CHECK(FormationTravelSpeed(light, battery) > FormationTravelSpeed(heavy, heavy.regiments.front()) * 1.5f);
    CHECK(FieldGunCanFireWhenStationary(light, *gun));
    Order move;
    move.recipient = battery.id;
    move.type = OrderType::MoveTo;
    move.point = {.5f, 0, 0};
    REQUIRE(SubmitOrder(light, move) == Status::Ok);
    const FlatNavigationService nav;
    for (int tick = 0; tick < 18; ++tick) {
        REQUIRE(Step(light, {}, {}, nav));
        CHECK(std::ranges::none_of(light.events, [](const auto& event) {
            return event.kind == EventKind::AttackLaunched && event.source == UnitId{1};
        }));
    }
    REQUIRE(gun->pose.position.x > .4f);
    CHECK_FALSE(FieldGunCanFireWhenStationary(light, *gun));
    CHECK(gun->field_gun_deploy_until > light.tick);
    test::TempDir directory;
    const auto path = directory.path / "light-field-gun.json";
    const auto saved = io::SaveSnapshot(path, Capture(light));
    INFO((saved.diagnostics.empty() ? std::string{} : saved.diagnostics.front().message));
    REQUIRE(saved);
    const auto loaded = io::LoadSnapshot(path);
    REQUIRE(loaded);
    CHECK(StateHash(light) == StateHash(loaded.value.state));
    const auto* restored_gun = FindUnit(loaded.value.state, gun->id);
    REQUIRE(restored_gun);
    CHECK(restored_gun->field_gun_class == FieldGunClass::Light);
    CHECK(restored_gun->field_gun_deploy_until == gun->field_gun_deploy_until);
    const auto deadline = gun->field_gun_deploy_until;
    while (light.tick <= deadline)
        REQUIRE(Step(light, {}, {}, nav));
    CHECK(FieldGunCanFireWhenStationary(light, *gun));
    CHECK(std::ranges::any_of(light.events, [](const auto& event) {
        return event.kind == EventKind::AttackLaunched && event.source == UnitId{1};
    }));
}

TEST_CASE("formation.artillery_keeps_all_guns_on_one_frontage") {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].formation = {2, 3.8f, 1.7f};
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.units[0].platform = BattlePlatform::FieldGun;
    scenario.units[0].archer = true;
    scenario.units[0].weapon.range = 210.f;
    for (uint64_t i = 3; i <= 6; ++i) {
        UnitSpec unit = scenario.units[0];
        unit.id = {i};
        unit.pose.position.x -= 4.f;
        if (i == 6) {
            unit.platform = BattlePlatform::None;
            unit.archer = false;
        }
        scenario.units.push_back(unit);
    }
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    const auto *battery = FindRegiment(world, {1});
    REQUIRE(battery);
    CHECK(battery->formation.columns == 5);
    for (auto id : battery->units)
        CHECK(FindUnit(world, id)->pose.position.x == doctest::Approx(battery->pose.position.x));
    REQUIRE(ReformRegiment(world, battery->id, {1, 3.8f, 1.7f}) == Status::Ok);
    CHECK(battery->formation.columns == 5);
    for (const auto &slot : battery->slots)
        CHECK(slot.position.x == doctest::Approx(battery->pose.position.x));
}

TEST_CASE("combat.surviving_field_guns_fire_on_schedule_from_their_original_posts") {
    auto scenario = GunFixture(100.f, 1, 1, UnitTroop::Infantry, 1000.f, FieldGunClass::Light).scenario;
    scenario.regiments[0].formation.spacing_m = 4.f;
    for (uint64_t id : {3u, 4u}) {
        auto gun = scenario.units.front();
        gun.id = {id};
        scenario.units.push_back(gun);
    }

    Tick ready = 1;
    bool leaving_melee = false;
    SUBCASE("legacy casualty closure") { scenario.rules.regiment_tactics = false; }
    SUBCASE("tactical battery leaving melee") { leaving_melee = true; }
    SUBCASE("delayed gap closure after a battery crew casualty") {
        scenario.rules.close_ranged_casualty_gaps = true;
        auto &crew = scenario.units[2];
        crew.platform = BattlePlatform::None;
        crew.field_gun_class = FieldGunClass::Heavy;
        ready = 33;
    }
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    auto &battery = world.regiments.front();
    const auto posts = battery.slots;
    REQUIRE(posts.size() == 3);
    const auto missing = battery.units[1];
    const std::vector<UnitId> survivors{battery.units.front(), battery.units.back()};
    REQUIRE(FindUnit(world, missing)->slot_index == 1);
    battery.melee_engaged = leaving_melee;
    for (auto id : battery.units)
        FindUnit(world, id)->ready_tick = ready;
    world.attacks.push_back({{world.next_event_id++}, {2}, missing, 1, 1000.f, true, 200.f, true});

    const FlatNavigationService navigation;
    REQUIRE(Step(world, {}, {}, navigation));
    REQUIRE_FALSE(FindUnit(world, missing)->alive);
    REQUIRE(battery.units.size() == 2);
    std::vector<std::pair<UnitId, Tick>> launches;
    while (world.tick < ready + 16) {
        REQUIRE(Step(world, {}, {}, navigation));
        for (const auto &event : world.events)
            if (event.kind == EventKind::AttackLaunched && event.regiment == battery.id)
                launches.emplace_back(event.source, event.tick);
    }
    // This battery's surviving slots fire at phases 5 and 15 of the 16-tick cycle.
    const std::vector<std::pair<UnitId, Tick>> expected{
        {survivors[1], ready + 4}, {survivors[0], ready + 14},
    };
    CHECK(launches == expected);
    CHECK(battery.slots == posts);
    CHECK(battery.units == survivors);
    for (size_t flank = 0; flank < survivors.size(); ++flank) {
        const auto &gun = *FindUnit(world, survivors[flank]);
        CHECK(gun.slot_index == flank * 2);
        CHECK(gun.pose == posts[flank * 2]);
    }
}

TEST_CASE("combat.field_gun_can_hit_an_exposed_ranged_target_on_a_large_battlefield") {
    auto world = GunFixture(160.f, 1);
    world.scenario.rules.adaptive_battle = true;
    const auto *gun = FindUnit(world, {1});
    REQUIRE(gun);
    CHECK(gun->weapon.range == 210.f);
    const FlatNavigationService navigation;
    EventId shot{};
    unsigned hits = 0, casualties = 0;
    for (int i = 0; i < 60 && world.outcome == BattleOutcome::Running; ++i) {
        REQUIRE(Step(world, {}, {}, navigation));
        for (const auto &event : world.events) {
            if (event.source != gun->id)
                continue;
            if (event.kind == EventKind::AttackLaunched) {
                shot = event.id;
                CHECK(event.reason == "field gun round shot");
            }
            hits += event.kind == EventKind::Hit && event.cause == shot;
            casualties += event.kind == EventKind::Died && event.cause == shot;
        }
    }
    CHECK(shot);
    CHECK(hits == 1);
    CHECK(casualties == 1);
}

TEST_CASE("combat.field_gun_canister_uses_one_shot_for_a_small_spread_of_enemies") {
    auto world = GunFixture(18.f, 7);
    const FlatNavigationService navigation;
    REQUIRE(Step(world, {}, {}, navigation));

    const auto shot = std::ranges::find_if(world.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == UnitId{1};
    });
    REQUIRE(shot != world.events.end());
    CHECK(shot->reason == "field gun canister");
    const auto hits = std::ranges::count_if(world.events, [&](const auto &event) {
        return event.kind == EventKind::Hit && event.cause == shot->id &&
               event.reason == "field gun canister";
    });
    const auto casualties = std::ranges::count_if(world.events, [&](const auto &event) {
        return event.kind == EventKind::Died && event.cause == shot->id;
    });
    CHECK(hits == 7);
    CHECK(casualties == 7);
    CHECK(FindUnit(world, {1})->ammunition_remaining == 9);
    CHECK(FindUnit(world, {1})->ready_tick == 160);
}

TEST_CASE("combat.field_gun_cannot_fire_through_a_wall") {
    auto world = GunFixture(18.f, 5);
    world.scenario.obstacles.push_back({5, -6, 6, 6, true});
    std::vector<BattleEvent> launches;
    BuildCombatEvents(world, launches);
    CHECK(launches.empty());
    CHECK(FindUnit(world, {1})->ammunition_remaining == 10);
}

TEST_CASE("combat.possessed_battery_fires_one_round_only_on_the_officer_command") {
    auto scenario = GunFixture(120.f, 6, 2).scenario;
    UnitSpec officer;
    officer.id = {90};
    officer.regiment = {1};
    officer.name = "battery officer";
    scenario.units.push_back(officer);
    OfficerSpec profile;
    profile.id = {1};
    profile.unit = officer.id;
    scenario.officers.push_back(profile);
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, officer.id) == Status::Ok);
    const FlatNavigationService navigation;
    REQUIRE(Step(world, {}, {}, navigation));
    CHECK(FindUnit(world, {1})->ammunition_remaining == 10);

    Command fire;
    fire.kind = CommandKind::FireFieldGun;
    fire.unit = officer.id;
    fire.target = {2};
    const auto forecast = AssessManualFieldGun(world, officer.id, fire.target);
    REQUIRE(forecast.status == ManualFieldGunStatus::Ready);
    CHECK(forecast.gun == UnitId{1});
    CHECK(forecast.target == fire.target);
    CHECK(forecast.point == FindUnit(world, fire.target)->pose.position);
    CHECK_FALSE(forecast.canister);
    CHECK(forecast.travel_ticks == 29);
    const CommandEnvelope packet{world.tick, 120, fire};
    REQUIRE(Step(world, std::span{&packet, 1u}, {}, navigation));
    CHECK(FindUnit(world, {1})->ammunition_remaining == 9);
    CHECK(AssessManualFieldGun(world, officer.id, fire.target).status == ManualFieldGunStatus::Reloading);
    const auto shot = std::ranges::find_if(world.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == UnitId{1};
    });
    REQUIRE(shot != world.events.end());
    CHECK(shot->reason == FieldGunRoundShotReason);
    CHECK(shot->target == fire.target);
    CHECK(shot->due_tick - shot->tick == forecast.travel_ticks);

    const CommandEnvelope during_reload{world.tick, 121, fire};
    REQUIRE(Step(world, std::span{&during_reload, 1u}, {}, navigation));
    CHECK(FindUnit(world, {1})->ammunition_remaining == 9);
    CHECK(std::ranges::none_of(world.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == UnitId{1};
    }));
}

TEST_CASE("combat.manual_station_keeps_the_selected_unit_during_reload") {
    auto scenario = GunFixture(120.f, 4).scenario;
    auto second = scenario.units.front();
    second.id = {80};
    scenario.regiments.front().formation = {3, 3.8f, 1.7f};
    scenario.units.push_back(second);
    UnitSpec officer;
    officer.id = {90};
    officer.regiment = {1};
    scenario.units.push_back(officer);
    scenario.officers.push_back({{1}, officer.id, 2});
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, officer.id) == Status::Ok);
    const auto *selected = FindUnit(world, {1});
    const auto *other = FindUnit(world, second.id);
    REQUIRE(AssessManualFieldGun(world, officer.id, {2}).gun == other->id);
    Command fire;
    fire.kind = CommandKind::FireFieldGun;
    fire.unit = officer.id;
    fire.target = {2};
    fire.order.target_unit = selected->id;
    const auto aim = [&] { return AssessManualFieldGun(world, officer.id, fire.target, selected->id); };
    REQUIRE(aim().gun == selected->id);
    REQUIRE(aim().status == ManualFieldGunStatus::Ready);
    CHECK_FALSE(AssessManualFieldGun(world, officer.id, fire.target, fire.target).gun);
    const FlatNavigationService navigation;
    for (uint64_t sequence = 1; sequence <= 2; ++sequence) {
        const CommandEnvelope packet{world.tick, sequence, fire};
        REQUIRE(Step(world, std::span{&packet, 1u}, {}, navigation));
        CHECK(selected->ammunition_remaining == 9);
        CHECK(other->ammunition_remaining == 10);
        CHECK(aim().status == ManualFieldGunStatus::Reloading);
    }
}

TEST_CASE("combat.field_gun_forecast_distinguishes_invalid_lanes_and_nearby_charge") {
    auto scenario = GunFixture(85.f, 1).scenario;
    UnitSpec officer;
    officer.id = {90};
    officer.regiment = {1};
    scenario.units.push_back(officer);
    scenario.officers.push_back({{1}, officer.id, 2});
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, officer.id) == Status::Ok);
    REQUIRE(SetExternalPose(world, officer.id, {{0, -4.f, 0}, 0}, world.tick) == Status::Ok);
    using Aim = ManualFieldGunStatus;
    CHECK(AssessManualFieldGun(world, officer.id).status == Aim::NoTarget);
    const auto *gun = FindUnit(world, {1});
    REQUIRE(gun);
    auto *target = FindUnit(world, {2});
    REQUIRE(target);
    auto inspect = [&] { return AssessManualFieldGun(world, officer.id, target->id); };
    target->pose.position = gun->pose.position + Vec3{0, 50.f, 0};
    CHECK(inspect().status == Aim::OutsideSector);
    target->pose.position = gun->pose.position + Vec3{240.f, 0, 0};
    CHECK(inspect().status == Aim::Ready);
    target->pose.position = gun->pose.position + Vec3{316.f, 0, 0};
    CHECK(inspect().status == Aim::OutOfRange);
    target->pose.position = gun->pose.position + Vec3{18.f, 0, 0};
    world.scenario.obstacles.push_back({5.f, -6.f, 6.f, 6.f, true});
    CHECK(inspect().status == Aim::Blocked);
    world.scenario.obstacles.clear();
    const auto canister = inspect();
    CHECK(canister.status == Aim::Ready);
    CHECK(canister.canister);
    CHECK(canister.travel_ticks == 1);
    auto *mobile = FindUnit(world, {1});
    mobile->field_gun_class = FieldGunClass::Light;
    mobile->field_gun_deploy_until = world.tick + 20;
    CHECK(inspect().status == Aim::Deploying);
    mobile->ammunition_remaining = 0;
    CHECK(inspect().status == Aim::Empty);
    REQUIRE(SetExternalPose(world, officer.id, {{-30, -4.f, 0}, 0}, world.tick) == Status::Ok);
    CHECK(inspect().status == Aim::Distant);
}

TEST_CASE("combat.field_gun_canister_cannot_hit_secondary_targets_behind_cover") {
    auto world = GunFixture(18.f, 7);
    world.scenario.obstacles.push_back({8, .25f, 9, 5, true});
    const FlatNavigationService navigation;
    REQUIRE(Step(world, {}, {}, navigation));

    const auto shot = std::ranges::find_if(world.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == UnitId{1};
    });
    REQUIRE(shot != world.events.end());
    CHECK(shot->reason == FieldGunCanisterReason);
    const auto hits = std::ranges::count_if(world.events, [&](const auto &event) {
        return event.kind == EventKind::Hit && event.cause == shot->id;
    });
    CHECK(hits == 4);
    for (const auto &unit : world.units)
        if (unit.regiment == RegimentId{2} && unit.pose.position.y > 0.f)
            CHECK(unit.alive);
}

TEST_CASE("combat.field_gun_round_shot_penetrates_a_column_but_not_a_line_or_loose_screen") {
    auto line = GunFixture(100.f, 9, 9);
    auto column = GunFixture(100.f, 9, 1);
    auto screen = GunFixture(100.f, 9, 1);
    auto cavalry = GunFixture(100.f, 9, 1, UnitTroop::Mounted);
    for (auto &unit : screen.units)
        if (unit.regiment == RegimentId{2})
            unit.skirmisher = true;

    for (auto *world : {&line, &column, &screen, &cavalry}) {
        const auto shot = LaunchGun(*world);
        CHECK(shot.hit);
        ResolveGun(*world, shot);
        CHECK(FindUnit(*world, {1})->ammunition_remaining == 9);
        CHECK(FindUnit(*world, {1})->ready_tick == 160);
    }
    const auto survivors = [](const World &world) { return world.regiments[1].units.size(); };
    CHECK(survivors(line) == 8);
    CHECK(survivors(column) == 5);
    CHECK(survivors(screen) == 8);
    CHECK(survivors(cavalry) == 6);
}

TEST_CASE("combat.field_gun_round_shot_keeps_its_launch_lane_and_stops_at_cover") {
    auto world = GunFixture(100.f, 7, 1);
    const auto shot = LaunchGun(world);
    REQUIRE(shot.hit);
    auto *aim = FindUnit(world, shot.target);
    const float impact_x = aim->pose.position.x;
    aim->pose.position.y += 4.f;
    // The first figure on the original lane is now a rank behind the aiming point.
    world.scenario.obstacles.push_back({impact_x + 2.f, -1.f, impact_x + 2.2f, 1.f, true});
    ResolveGun(world, shot);

    CHECK(aim->alive);
    CHECK(HitCount(world, shot.id) == 1);
    for (const auto &event : world.events)
        if (event.kind == EventKind::Hit && event.cause == shot.id)
            CHECK(FindUnit(world, event.target)->pose.position.x < impact_x + 2.f);
}

TEST_CASE("combat.field_gun_casualties_leave_holes_in_the_hit_file_until_reform") {
    auto world = GunFixture(100.f, 9, 3);
    const auto before = world.units;
    const auto original_slots = world.regiments[1].slots;
    const auto original_footprint = Footprint(world.regiments[1]);
    const auto shot = LaunchGun(world);
    REQUIRE(shot.hit);
    ResolveGun(world, shot);
    ++world.tick;

    CHECK(HitCount(world, shot.id) == 3);
    auto &regiment = world.regiments[1];
    CHECK(regiment.units.size() == 6);
    for (const auto &old : before) {
        if (old.regiment != regiment.id)
            continue;
        const auto &unit = *FindUnit(world, old.id);
        const bool hit_file = std::abs(old.pose.position.y) < .01f;
        CHECK(unit.alive == !hit_file);
        CHECK(unit.pose == old.pose);
        if (hit_file) {
            CHECK(std::ranges::any_of(world.events, [&](const auto &event) {
                return event.kind == EventKind::Died && event.target == old.id && event.cause == shot.id;
            }));
        } else {
            CHECK(unit.slot_index == old.slot_index);
            CHECK(unit.slot == old.slot);
        }
    }
    CHECK(regiment.slots == original_slots);
    CHECK(Footprint(regiment).width_m == original_footprint.width_m);
    CHECK(Footprint(regiment).depth_m == original_footprint.depth_m);
    CHECK_FALSE(IsLinearFiringLine(regiment));

    const LocalMelee contact(world, .05f);
    AdvanceFormations(world, .05f, &contact);
    CHECK(regiment.slots == original_slots);
    auto restored = Restore(Capture(world));
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));

    REQUIRE(ReformRegiment(world, regiment.id, regiment.formation) == Status::Ok);
    CHECK(regiment.slots.size() == regiment.units.size());
    CHECK(IsLinearFiringLine(regiment));
    for (const auto id : regiment.units)
        CHECK(FindUnit(world, id)->pose == before[id.value - 1].pose);
}

TEST_CASE("combat.field_gun_canister_weakens_at_the_edges_and_caps_the_number_hit") {
    auto world = GunFixture(24.f, 17, 17, UnitTroop::Infantry, 20.f);
    // Match the spacing of a battalion fielded in a large mission.
    for (auto &unit : world.units)
        if (unit.regiment == RegimentId{2})
            unit.pose.position.y *= .7f;
    const auto original_slots = world.regiments[1].slots;
    const auto shot = LaunchGun(world);

    CHECK(HitCount(world, shot.id) == 10);
    CHECK_FALSE(FindUnit(world, shot.target)->alive);
    CHECK(world.regiments[1].slots == original_slots);
    for (const auto id : world.regiments[1].units)
        CHECK(world.regiments[1].slots[FindUnit(world, id)->slot_index] ==
              original_slots[id.value - 2]);
    CHECK(std::ranges::any_of(world.units, [](const UnitState &unit) {
        return unit.regiment == RegimentId{2} && unit.alive && unit.health < 20.f;
    }));
}

TEST_CASE("combat.field_gun_fire_disrupts_ranks_by_shell_and_wears_off") {
    auto single = GunFixture(100.f, 100, 10);
    auto battery = single;
    const auto feed_hits = [](World &world, bool separate_shots) {
        for (uint64_t i = 0; i < 5; ++i) {
            BattleEvent event;
            event.id = {10 + i};
            event.kind = EventKind::Hit;
            event.source = {1};
            event.target = {2 + i};
            event.regiment = {2};
            event.cause = {separate_shots ? 100 + i : 100};
            event.projectile = true;
            event.amount = 2.f;
            world.events.push_back(event);
        }
        world.regiments[1].last_damage_tick = world.tick + 1;
        UpdateRegimentDiscipline(world);
    };
    const auto refill_distance = [](World &world) {
        auto &troop = *FindUnit(world, world.regiments[1].units.front());
        troop.pose.position.x = troop.slot.position.x - 1.f;
        const auto before = troop.pose.position;
        AdvanceFormations(world, .05f);
        return Distance(before, troop.pose.position);
    };
    auto quiet = single;
    const auto normal_refill = refill_distance(quiet);
    feed_hits(single, false);
    feed_hits(battery, true);

    CHECK(single.regiments[1].cohesion < 1.f);
    CHECK(battery.regiments[1].cohesion + .1f < single.regiments[1].cohesion);
    CHECK(refill_distance(battery) < refill_distance(single));
    CHECK_FALSE(battery.regiments[1].panic);

    battery.events.clear();
    for (int i = 0; i < 120; ++i) {
        ++battery.tick;
        UpdateRegimentDiscipline(battery);
    }
    CHECK(battery.regiments[1].cohesion == doctest::Approx(1.f));
    CHECK(refill_distance(battery) == doctest::Approx(normal_refill));
}

TEST_CASE("combat.field_gun_flight_and_artillery_pressure_survive_a_saved_battle") {
    auto world = GunFixture(100.f, 8, 1);
    const auto shot = LaunchGun(world);
    ++world.tick;
    REQUIRE(world.attacks.size() == 1);
    REQUIRE(world.attacks.front().round_shot);
    world.regiments[1].artillery_pressure = .4f;
    test::TempDir directory;
    const auto path = directory.path / "artillery.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    auto loaded = io::LoadSnapshot(path);
    REQUIRE(loaded);
    auto &restored = loaded.value.state;
    CHECK(StateHash(world) == StateHash(restored));
    REQUIRE(restored.attacks.front().round_shot);
    CHECK(restored.regiments[1].artillery_pressure == doctest::Approx(.4f));
    for (auto *battle : {&world, &restored}) {
        FindUnit(*battle, shot.target)->pose.position.y += 4.f;
        ResolveGun(*battle, shot);
        CHECK(FindUnit(*battle, shot.target)->alive);
        CHECK(HitCount(*battle, shot.id) == 4);
    }
    CHECK(StateHash(world) == StateHash(restored));
}

TEST_CASE("combat.field_gun_canister_stops_at_a_stonewall_adjacent_to_the_targets") {
    auto world = GunFixture(18.f, 7);
    world.scenario.obstacles.push_back({16.8f, -9.f, 17.f, 9.f, true, TerrainFeature::StoneWall});
    std::vector<BattleEvent> launches;
    BuildCombatEvents(world, launches);
    CHECK(launches.empty());
}

TEST_CASE("combat.field_gun_round_shot_uses_each_intersected_figures_own_armour") {
    auto world = GunFixture(100.f, 7, 1, UnitTroop::Infantry, 40.f);
    auto *armoured = FindUnit(world, {2});
    armoured->armour = 100.f;
    const auto shot = LaunchGun(world);
    REQUIRE(shot.target == armoured->id);
    CHECK(shot.amount == 0.f);
    armoured->pose.position.y += 4.f;
    ResolveGun(world, shot);

    CHECK(HitCount(world, shot.id) == 1);
    const auto *first = FindUnit(world, {3});
    CHECK(first->alive);
    CHECK(first->health == doctest::Approx(14.f));
}

TEST_CASE("combat.field_gun_aimed_at_a_back_rank_still_hits_the_front_rank_first") {
    auto world = GunFixture(100.f, 7, 1);
    auto *gun = FindUnit(world, {1});
    gun->control = ControlMode::PlayerControlled;
    gun->attack_target = {6};
    world.controlled = gun->id;
    const auto shot = LaunchGun(world);
    CHECK(shot.target == UnitId{6});
    ResolveGun(world, shot);

    CHECK(HitCount(world, shot.id) == 4);
    CHECK_FALSE(FindUnit(world, {2})->alive);
    CHECK(FindUnit(world, {6})->alive);
}

TEST_CASE("formation.infantry_closes_artillery_gaps_at_a_march_without_teleporting") {
    auto world = GunFixture(100.f, 35, 7);
    world.scenario.rules.close_ranged_casualty_gaps = true;
    auto &line = world.regiments[1];
    const auto saved_formation = line.formation;
    const auto shot = LaunchGun(world);
    ResolveGun(world, shot);
    ++world.tick;
    REQUIRE(HitCount(world, shot.id) == 4);
    REQUIRE(line.units.size() == 31);
    REQUIRE(line.slots.size() == 35);
    const auto missing_in_front = std::ranges::none_of(line.units, [&](UnitId id) {
        return FindUnit(world, id)->slot_index == 3;
    });
    REQUIRE(missing_in_front);

    line.ai_action = OrderType::MoveTo;
    line.route = {{{line.pose.position.x, line.pose.position.y + 40.f, 0}, Pi}};
    const auto destination = line.route.front();
    const auto advance = [&] {
        AdvanceFormations(world, .05f);
        ++world.tick;
    };
    for (int i = 0; i < 20; ++i)
        advance();
    CHECK(line.slots.size() == 35);

    bool closed = false;
    for (int i = 0; i < 50 && !closed; ++i) {
        std::vector<Vec3> positions;
        for (auto id : line.units)
            positions.push_back(FindUnit(world, id)->pose.position);
        advance();
        closed = line.slots.size() == line.units.size();
        if (closed)
            for (size_t j = 0; j < positions.size(); ++j)
                CHECK(Distance(positions[j], FindUnit(world, line.units[j])->pose.position) < .5f);
    }
    REQUIRE(closed);
    CHECK(line.formation == saved_formation);
    CHECK(line.ai_action == OrderType::MoveTo);
    REQUIRE(line.route.size() == 1);
    CHECK(line.route.front() == destination);
    std::vector<uint32_t> occupied;
    for (auto id : line.units)
        occupied.push_back(FindUnit(world, id)->slot_index);
    std::ranges::sort(occupied);
    for (size_t i = 0; i < occupied.size(); ++i)
        CHECK(occupied[i] == i);

    for (int i = 0; i < 100; ++i)
        advance();
    const auto lateral = Right(line.pose.yaw);
    for (auto id : line.units) {
        const auto &unit = *FindUnit(world, id);
        if (unit.slot_index < line.formation.columns)
            CHECK(std::abs(Dot(unit.pose.position - unit.slot.position, lateral)) <
                  line.formation.spacing_m * .5f);
    }
    for (int i = 0; i < 320; ++i)
        advance();
    for (auto id : line.units) {
        const auto &unit = *FindUnit(world, id);
        if (unit.slot_index < line.formation.columns)
            CHECK(Distance(unit.pose.position, unit.slot.position) < .5f);
    }
}

TEST_CASE("formation.repeated_artillery_shots_coalesce_and_resume_after_panic") {
    auto world = GunFixture(100.f, 35, 7);
    world.scenario.rules.close_ranged_casualty_gaps = true;
    const auto first = LaunchGun(world);
    ResolveGun(world, first);
    ++world.tick;
    const auto first_gap = world.regiments[1].ranged_gap_since;
    REQUIRE(first_gap == world.tick);

    auto &gun = *FindUnit(world, {1});
    gun.pose.position.y = 1.4f;
    gun.ready_tick = world.tick;
    std::vector<BattleEvent> launches;
    BuildCombatEvents(world, launches);
    REQUIRE(launches.size() == 1);
    REQUIRE(launches.front().reason == FieldGunRoundShotReason);
    // Exercise repeated successful impacts independently of the accuracy roll.
    launches.front().hit = true;
    const auto second = launches.front();
    CommitCombatEvents(world, launches);
    ResolveGun(world, second);
    ++world.tick;
    REQUIRE(HitCount(world, second.id) == 4);
    auto &line = world.regiments[1];
    REQUIRE(line.units.size() == 27);
    REQUIRE(line.ranged_gap_since == first_gap);
    REQUIRE(line.slots.size() == 35);

    // The direct impact fixture skips the intermediate smoke-expiry steps.
    std::erase_if(world.smoke, [&](const auto &cloud) { return cloud.expires_tick < world.tick; });
    test::TempDir directory;
    const auto path = directory.path / "artillery-gaps.json";
    const auto saved = io::SaveSnapshot(path, Capture(world));
    INFO((saved.diagnostics.empty() ? std::string{} : saved.diagnostics.front().message));
    REQUIRE(saved);
    const auto loaded = io::LoadSnapshot(path);
    REQUIRE(loaded);
    auto restored = loaded.value.state;
    CHECK(StateHash(restored) == StateHash(world));
    REQUIRE(restored.regiments[1].ranged_gap_since == first_gap);

    for (auto *replay : {&world, &restored}) {
        auto &survivors = replay->regiments[1];
        survivors.panic = true;
        for (int i = 0; i < 40; ++i) {
            AdvanceFormations(*replay, .05f);
            ++replay->tick;
        }
        CHECK(survivors.slots.size() == 35);
        survivors.panic = false;
        for (int i = 0; i < 10; ++i) {
            AdvanceFormations(*replay, .05f);
            ++replay->tick;
        }
        CHECK(survivors.slots.size() == 27);
        CHECK(survivors.ranged_gap_since == 0);
    }
    CHECK(StateHash(restored) == StateHash(world));
}

TEST_CASE("heroism.targeted_canister_only_credits_the_intended_officer") {
    auto scenario = GunFixture(18.f, 7).scenario;
    scenario.rules.hero_era = HeroEra::Napoleonic;
    scenario.officers = {{{1}, {5}, 2}, {{2}, {6}, 1}};
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &w = created.value;
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    REQUIRE(ApplyControlCommand(w, {.kind = CommandKind::AttackControlledUnit, .unit = {1},
                                    .target = {5}}) == Status::Ok);
    const auto shot = LaunchGun(w);
    REQUIRE(shot.target == UnitId{5});
    REQUIRE_FALSE(FindUnit(w, {5})->alive);
    REQUIRE_FALSE(FindUnit(w, {6})->alive);
    REQUIRE(std::ranges::count(w.events, HeroicDeed::OfficerDefeated, &BattleEvent::deed) == 1);
    const auto &deed = *std::ranges::find(w.events, HeroicDeed::OfficerDefeated, &BattleEvent::deed);
    CHECK(deed.target == shot.target);
    CHECK(deed.cause == shot.id);
}
