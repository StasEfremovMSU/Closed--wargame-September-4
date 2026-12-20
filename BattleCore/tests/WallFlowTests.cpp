#include "TestSupport.h"
#include "../src/Fortress.h"
#include "battle/Control.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Navigation.h"
#include "battle/Terrain.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario WallFlow(MarchTerrain terrain, Vec3 attacker, Vec3 defender) {
    auto scenario = test::Duel();
    constexpr MarchField field{360, 260};
    scenario.fortress = MarchFortressLayout(field, terrain);
    scenario.fortress->defending_team = 0;
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(terrain, field);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.regiments[0].wall_detachment = defender.z > 0.f;
    scenario.regiments[0].pose = {defender, Pi};
    scenario.regiments[1].pose = {attacker, 0.f};
    for (size_t i = 0; i < scenario.units.size(); ++i) {
        scenario.regiments[i].formation = {1, .7f, .23f};
        scenario.regiments[i].speed = 0.f;
        scenario.units[i].pose = scenario.regiments[i].pose;
        scenario.units[i].speed = i ? 4.f : 0.f;
        scenario.units[i].health = 100.f;
        scenario.units[i].weapon = {.damage = 0.f, .range = 1.05f, .base_accuracy = 1.f};
    }
    return scenario;
}

SiegeEquipmentState EmplacedAt(const World &world, Vec3 top, float yaw) {
    SiegeEquipmentState ladder;
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.pose = {top - Forward(yaw) * SiegeExteriorLadderRunM - Vec3{0.f, 0.f, top.z}, yaw};
    ladder.siege_segment = SiegeSegmentAt(world, top);
    ladder.crew_regiment = {2};
    return ladder;
}
}

TEST_CASE("fortress.wall_flow Palaepaphos infantry goes round an obstruction beside a planted ladder") {
    constexpr MarchTerrain terrain = MarchTerrain::Palaepaphos;
    const auto fort = MarchFortressLayout({360, 260}, terrain);
    Vec3 top{fort.center.x + 5.f, -26.f, 4.8f};
    float yaw = .5f * Pi;
    SUBCASE("south-facing curtain") {}
    SUBCASE("west-facing curtain") {
        top = {fort.center.x - 18.f, -8.f, 4.8f};
        yaw = 0.f;
    }
    const auto toward_wall = Forward(yaw);
    const auto start = top - toward_wall * 5.5f - Vec3{0.f, 0.f, top.z};
    auto scenario = WallFlow(terrain, start, fort.center);
    // A low return interrupts the straight approach while leaving room on either side.
    const auto center = start + toward_wall * 1.4f;
    const auto low = center - toward_wall * .3f - Right(yaw) * .9f;
    const auto high = center + toward_wall * .3f + Right(yaw) * .9f;
    scenario.obstacles.push_back({std::min(low.x, high.x), std::min(low.y, high.y),
                                  std::max(low.x, high.x), std::max(low.y, high.y),
                                  true, TerrainFeature::StoneWall});
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment = {EmplacedAt(world, top, yaw)};
    world.siege_towers.clear();
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = start;
    REQUIRE(world.siege_equipment.front().siege_segment);
    REQUIRE(CanStandOnFortressDeck(world, top));
    FlatNavigationService nav;
    bool climbed = false;
    for (unsigned tick = 0; tick < 140 && !climbed; ++tick) {
        PlanFortressLadder(world, nav, {});
        AdvanceFortressEquipment(world);
        climbed = attacker.pose.position.z == top.z;
    }
    CHECK(climbed);
}

TEST_CASE("fortress.wall_flow a ladder with a live defender at its mouth admits one file to fight") {
    constexpr MarchTerrain terrain = MarchTerrain::Palaepaphos;
    const auto fort = MarchFortressLayout({360, 260}, terrain);
    const Vec3 top{fort.center.x - 18.f, -8.f, 4.8f};
    const Vec3 start = top - Vec3{SiegeExteriorLadderRunM + .5f, .38f, top.z};
    Vec3 defender = top;
    SUBCASE("a guard in the middle") {}
    SUBCASE("a guard ahead of one lane") { defender.y -= .35f; }
    auto scenario = WallFlow(terrain, start, defender);
    scenario.units.back().weapon.damage = 1.f;
    auto follower = scenario.units.back();
    follower.id = {3};
    follower.pose.position.y += .76f;
    scenario.units.push_back(follower);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment = {EmplacedAt(world, top, 0.f)};
    world.siege_towers.clear();
    FindUnit(world, {1})->pose.position = defender;
    FindUnit(world, {2})->pose.position = start;
    FindUnit(world, {3})->pose.position = follower.pose.position;
    REQUIRE(world.siege_equipment.front().siege_segment);
    REQUIRE(CanStandOnFortressDeck(world, top));
    FlatNavigationService nav;
    for (unsigned tick = 0; tick < 100; ++tick) {
        PlanFortressLadder(world, nav, {});
        AdvanceFortressEquipment(world);
    }
    unsigned on_deck = 0;
    for (const auto id : {UnitId{2}, UnitId{3}}) {
        const auto point = FindUnit(world, id)->pose.position;
        if (point.z == top.z) {
            ++on_deck;
            CHECK(Distance(point, defender) <= 1.05f);
            CHECK(Dot(point - defender, defender - top) <= .002f);
        }
    }
    REQUIRE(on_deck == 1);
    for (unsigned tick = 0; tick < 40 && FindUnit(world, {1})->health == 100.f; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindUnit(world, {1})->health < 100.f);
    CHECK(std::ranges::count_if(world.units, [&](const UnitState &unit) {
        return unit.regiment == RegimentId{2} && unit.pose.position.z == top.z;
    }) == 1);
}

TEST_CASE("fortress.wall_flow an undefended ladder serves one file at a time even with two free shoulders") {
    constexpr MarchTerrain terrain = MarchTerrain::Palaepaphos;
    const auto fort = MarchFortressLayout({360, 260}, terrain);
    const Vec3 top{fort.center.x - 18.f, -8.f, 4.8f};
    const Vec3 start = top - Vec3{SiegeExteriorLadderRunM, .38f, top.z};
    auto scenario = WallFlow(terrain, start, top - Vec3{0.f, 5.f, 0.f});
    scenario.units.back().weapon.damage = 10.f;
    auto follower = scenario.units.back();
    follower.id = {3};
    follower.pose.position.y += .76f;
    scenario.units.push_back(follower);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment = {EmplacedAt(world, top, 0.f)};
    world.siege_towers.clear();
    auto &defender = *FindUnit(world, {1});
    auto &first = *FindUnit(world, {2});
    auto &second = *FindUnit(world, {3});
    first.pose.position = start;
    second.pose.position = follower.pose.position;
    REQUIRE(world.siege_equipment.front().siege_segment);
    FlatNavigationService nav;
    PlanFortressLadder(world, nav, {});
    REQUIRE(IsSiegeEquipmentCrew(world, first.id));
    REQUIRE_FALSE(IsSiegeEquipmentCrew(world, second.id));
    AdvanceFortressEquipment(world);
    REQUIRE(first.pose.position.z > 0.f);
    REQUIRE(second.pose.position.z == 0.f);
    defender.pose.position = top;

    for (unsigned tick = 0; tick < 60; ++tick)
        AdvanceFortressEquipment(world);
    const auto landed = [&] {
        return unsigned(first.pose.position.z == top.z) + unsigned(second.pose.position.z == top.z);
    };
    REQUIRE(landed() == 1);
    for (unsigned tick = 0; tick < 40 && defender.health == 100.f; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(defender.health < 100.f);
    REQUIRE(landed() == 1);
    const auto &waiting = first.pose.position.z == top.z ? second : first;
    defender.health = 1.f;
    for (unsigned tick = 0; tick < 120 && (defender.alive || waiting.pose.position.z != top.z); ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(defender.alive);
    CHECK(waiting.pose.position.z == top.z);
    CHECK_FALSE(IsSiegeEquipmentCrew(world, first.id));
    CHECK_FALSE(IsSiegeEquipmentCrew(world, second.id));
}

TEST_CASE("fortress.wall_flow Daykan follows the wall toward a distant defender when stairs are unavailable") {
    Vec3 start{-50.f, -9.f, 4.8f};
    Vec3 enemy{-50.f, 25.f, 4.8f};
    SUBCASE("north along the curtain") {}
    SUBCASE("south along the curtain") { std::swap(start, enemy); }
    auto scenario = WallFlow(MarchTerrain::EasternDaykan, start, enemy);
    // Keep the entire walk open but close all ground exits.
    const auto block = [&](Vec3 foot) {
        scenario.obstacles.push_back({foot.x - 1.f, foot.y - 1.f, foot.x + 1.f, foot.y + 1.f,
                                      true, TerrainFeature::StoneWall});
    };
    for (const auto foot : scenario.fortress->ladder_feet)
        block(foot);
    for (const auto &[foot, landing] : FortressGroundStairs(*scenario.fortress))
        block(foot);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    for (size_t i = 0; i < world.siege_segments.size(); ++i)
        if (world.scenario.siege_segments[i].kind != SiegeSegmentKind::Wall)
            world.siege_segments[i].remaining_hits = 0;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = start;
    FindUnit(world, {1})->pose.position = enemy;
    REQUIRE(FortressDeckMeleePath(world, start, enemy));
    for (unsigned tick = 0; tick < 200 && Distance(attacker.pose.position, enemy) > 2.f; ++tick)
        AdvanceCourtyardAssault(world, .05f, nullptr);
    CHECK(attacker.pose.position.z == doctest::Approx(start.z));
    CHECK(Distance(attacker.pose.position, enemy) <= 2.f);
}

TEST_CASE("fortress.wall_flow a connected gatehouse outranks garrison positions on either side") {
    const Vec3 start{-50.f, -26.f, 4.8f};
    const Vec3 defender{-50.f, -31.f, 4.8f};
    auto scenario = WallFlow(MarchTerrain::EasternDaykan, start, defender);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = start;
    FindUnit(world, {1})->pose.position = defender;
    REQUIRE(FortressDeckMeleePath(world, start, defender));
    AdvanceCourtyardAssault(world, .05f, nullptr);
    CHECK(attacker.pose.position.y > start.y);
}

TEST_CASE("fortress.wall_flow selects reachable archer positions ahead of ordinary wall infantry") {
    const Vec3 start{-50.f, -31.f, 4.8f};
    const Vec3 infantry{-50.f, -27.f, 4.8f};
    const Vec3 bow_post{-50.f, -39.f, 4.8f};
    auto scenario = WallFlow(MarchTerrain::EasternDaykan, start, infantry);
    auto archer = scenario.units.front();
    archer.id = {3};
    archer.pose.position = bow_post;
    archer.archer = true;
    archer.ranged_weapon = RangedWeapon::Bow;
    archer.ammunition = 10;
    scenario.units.push_back(archer);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    for (size_t i = 0; i < world.siege_segments.size(); ++i)
        if (world.scenario.siege_segments[i].kind != SiegeSegmentKind::Wall)
            world.siege_segments[i].remaining_hits = 0;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = start;
    FindUnit(world, {1})->pose.position = infantry;
    auto &bow = *FindUnit(world, {3});
    bow.pose.position = bow_post;
    REQUIRE(FortressDeckMeleePath(world, start, infantry));
    REQUIRE(FortressDeckMeleePath(world, start, bow_post));
    AdvanceCourtyardAssault(world, .05f, nullptr);
    CHECK(attacker.pose.position.y < start.y);
}


TEST_CASE("fortress.wall_flow a reachable ballista tower outranks a nearer archer tower") {
    const Vec3 start{-50.f, 20.f, 4.8f};
    const Vec3 bow_post{-49.4f, 5.f, 7.58f};
    const Vec3 battery_post{-49.4f, 40.f, 7.58f};
    auto scenario = WallFlow(MarchTerrain::EasternDaykan, start, bow_post);
    auto &bow = scenario.units.front();
    bow.archer = true;
    bow.ranged_weapon = RangedWeapon::Bow;
    bow.ammunition = 10;
    auto battery = bow;
    battery.id = {3};
    battery.pose.position = battery_post;
    battery.platform = BattlePlatform::Ballista;
    battery.ranged_weapon = RangedWeapon::None;
    scenario.units.push_back(battery);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    for (size_t i = 0; i < world.siege_segments.size(); ++i)
        if (world.scenario.siege_segments[i].kind != SiegeSegmentKind::Wall)
            world.siege_segments[i].remaining_hits = 0;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = start;
    FindUnit(world, {1})->pose.position = bow_post;
    FindUnit(world, {3})->pose.position = battery_post;
    REQUIRE(CanStandOnFortressDeck(world, bow_post));
    REQUIRE(CanStandOnFortressDeck(world, battery_post));
    AdvanceCourtyardAssault(world, .05f, nullptr);
    CHECK(attacker.pose.position.y > start.y);
}

TEST_CASE("fortress.potential ground debug points retain both goals of a broad breach") {
    const Vec3 defender{12.5f, -22.5f, 0.f};
    auto scenario = WallFlow(MarchTerrain::EasternDaykan, {-75.f, -26.f, 0.f}, defender);
    auto segment = std::ranges::find_if(scenario.siege_segments, [](const auto &part) {
        return part.kind == SiegeSegmentKind::Wall && part.bounds.max_y - part.bounds.min_y >= 4.5f;
    });
    REQUIRE(segment != scenario.siege_segments.end());
    const auto index = static_cast<size_t>(segment - scenario.siege_segments.begin());
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    world.siege_segments[index].remaining_hits = 0;
    FindUnit(world, {1})->pose.position = defender;

    const auto points = SiegePotentialDebug(world, false);
    std::vector<SiegePotentialPoint> breaches;
    std::ranges::copy_if(points, std::back_inserter(breaches), [](const auto &point) {
        return point.kind == SiegePotentialKind::Breach;
    });
    REQUIRE(breaches.size() == 2);
    CHECK(breaches[0].position != breaches[1].position);
    CHECK(breaches[0].position.z == scenario.fortress->center.z);
    CHECK(breaches[0].value >= 51.f * scenario.fortress->wall_half_thickness / .8f);
    CHECK(breaches[0].value == breaches[1].value);
    CHECK(std::ranges::any_of(points, [&](const auto &point) {
        return point.kind == SiegePotentialKind::Courtyard && point.position == defender;
    }));
}

TEST_CASE("fortress.potential rampart debug exposes target position and its priority") {
    const Vec3 bow_post{-49.4f, 5.f, 7.58f};
    const Vec3 battery_post{-49.4f, 40.f, 7.58f};
    auto scenario = WallFlow(MarchTerrain::EasternDaykan, {-50.f, 20.f, 4.8f}, bow_post);
    auto &bow = scenario.units.front();
    bow.archer = true;
    bow.ranged_weapon = RangedWeapon::Bow;
    bow.ammunition = 10;
    auto battery = bow;
    battery.id = {3};
    battery.pose.position = battery_post;
    battery.platform = BattlePlatform::Ballista;
    battery.ranged_weapon = RangedWeapon::None;
    scenario.units.push_back(battery);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    FindUnit(world, {1})->pose.position = bow_post;
    FindUnit(world, {3})->pose.position = battery_post;

    const auto points = SiegePotentialDebug(world, true);
    const auto ballista = std::ranges::find(points, SiegePotentialKind::BallistaTower, &SiegePotentialPoint::kind);
    const auto archer = std::ranges::find(points, SiegePotentialKind::ArcherTower, &SiegePotentialPoint::kind);
    REQUIRE(ballista != points.end());
    REQUIRE(archer != points.end());
    CHECK(ballista->position == battery_post);
    CHECK(archer->position == bow_post);
    CHECK(ballista->value < archer->value);
}

TEST_CASE("fortress.potential an empty Daykan citadel outranks the lower town and draws autonomous files") {
    const Vec3 start{12.f, -13.f, 0.f};
    auto built = CreateWorld(WallFlow(MarchTerrain::EasternDaykan, start, {-70.f, -20.f, 0.f}), 42);
    REQUIRE(built);
    auto &world = built.value;
    const auto points = SiegePotentialDebug(world, SiegePotentialLayer::Attack);
    const auto outer = std::ranges::find(points, SiegePotentialKind::OuterCourt, &SiegePotentialPoint::kind);
    const auto keep = std::ranges::find(points, SiegePotentialKind::CitadelCourt, &SiegePotentialPoint::kind);
    REQUIRE(outer != points.end());
    REQUIRE(keep != points.end());
    const auto inner = std::ranges::find(points, SiegePotentialKind::InnerCourt, &SiegePotentialPoint::kind);
    REQUIRE(inner != points.end());
    for (unsigned enclosure = 0; enclosure < 3; ++enclosure)
        CHECK(std::ranges::any_of(points, [&](const auto &p) {
            return p.kind == SiegePotentialKind::Terrain && p.enclosure == enclosure;
        }));
    CHECK(keep->value == 100.f);
    CHECK(keep->value > inner->value);
    CHECK(inner->value > outer->value);
    CHECK(outer->value == 55.f);
    CHECK(inner->value == 76.f);
    CHECK(std::ranges::all_of(points, [](const auto &p) { return p.value >= 0.f && p.value <= 100.f; }));
    CHECK(std::ranges::any_of(points, [](const auto &p) {
        return p.kind == SiegePotentialKind::Terrain && p.spacing >= 3.f && p.spacing <= 5.f;
    }));
    auto &company = *FindRegiment(world, {2});
    SUBCASE("a free company advances to occupy the empty parade ground") {
        company.speed = 3.f;
        world.siege_equipment.clear();
        world.siege_towers.clear();
        FlatNavigationService nav;
        PlanFortressAssault(world, nav);
        const auto order = std::ranges::find(world.pending_orders, company.id, &Order::recipient);
        REQUIRE(order != world.pending_orders.end());
        CHECK(order->type == OrderType::MoveTo);
        CHECK(order->point == keep->position);
        return;
    }
    SUBCASE("a file advances autonomously") {}
    company.order = Order{.recipient = {2}, .type = OrderType::HoldLine, .priority = SiegeAssaultPriority,
                          .point = start, .status = OrderStatus::Active};
    auto &file = *FindUnit(world, {2});
    file.pose.position = start;
    AdvanceCourtyardAssault(world, .05f, nullptr);
    CHECK(Distance(file.pose.position, keep->position) < Distance(start, keep->position));
    for (unsigned tick = 0; tick < 60; ++tick)
        AdvanceCourtyardAssault(world, .05f, nullptr);
    CHECK(Distance(file.pose.position, keep->position) <= .5f);
}
