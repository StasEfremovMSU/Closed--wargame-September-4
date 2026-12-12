#include "battle/Formation.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Navigation.h"
#include "battle/Simulation.h"
#include "battle/Terrain.h"
#include "doctest.h"

namespace {
using namespace battle;
constexpr MarchField Field{360, 260};
constexpr auto Terrain = MarchTerrain::EasternDaykan;

GridNavigationService CastleNavigation(const std::vector<Obstacle> &areas) {
    return GridNavigationService(areas, 1.f, 361, 261, {-180.f, -130.f, 0.f});
}

struct CountedNavigation : NavigationService {
    explicit CountedNavigation(const World &world) : grid(CastleNavigation(world.scenario.obstacles)) {}
    PathResult FindPath(const PathRequest &request) const override {
        ++searches;
        return grid.FindPath(request);
    }
    GridNavigationService grid;
    mutable unsigned searches{};
};

Scenario SiegeApproach(Pose pose, Pose sentry_pose, bool testudo) {
    Scenario scenario;
    scenario.fortress = MarchFortressLayout(Field, Terrain);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(Terrain, Field);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    RegimentSpec attackers;
    attackers.id = {1};
    attackers.team = 1;
    attackers.pose = pose;
    attackers.formation = {2, 1.1f, .23f};
    attackers.siege_testudo = testudo;
    scenario.regiments.push_back(attackers);
    RegimentSpec defenders;
    defenders.id = {2};
    defenders.pose = sentry_pose;
    defenders.wall_detachment = sentry_pose.position.z > 0;
    scenario.regiments.push_back(defenders);
    UnitSpec sentry;
    sentry.id = {1};
    sentry.regiment = defenders.id;
    sentry.pose = sentry_pose;
    sentry.archer = true;
    sentry.ranged_weapon = RangedWeapon::Bow;
    sentry.ammunition = 5;
    scenario.units.push_back(sentry);
    for (const auto slot : BuildFormationSlots(attackers.formation, pose, 6)) {
        UnitSpec legionary;
        legionary.id = {scenario.units.size() + 1};
        legionary.regiment = attackers.id;
        legionary.pose = slot;
        scenario.units.push_back(legionary);
    }
    return scenario;
}
}

TEST_CASE("navigation.daykan a closed curtain rejects a ground route without a grid search") {
    auto created = CreateWorld(SiegeApproach({{-30, 75, 0}, -.5f * Pi}, {{5, -38, 0}, 0}, false), 42);
    REQUIRE(created);
    auto &world = created.value;
    const auto &company = *FindRegiment(world, {1});
    const Pose town{{-30, 57, 0}, -.5f * Pi};
    CountedNavigation closed(world);
    CHECK(FindFormationRoute(closed, world, company, town).status == Status::NoPath);
    CHECK(closed.searches == 0);
    CHECK(FindFormationRoute(closed, world, company, {{-30, 70, 0}, -.5f * Pi}).status == Status::Ok);
    CHECK(closed.searches > 0);

    // Stock architecture alone is insufficient to identify a scenario's terrain.
    auto custom = world;
    const auto north = SiegeSegmentAt(world, {-30, 65, 0});
    REQUIRE(north != 0);
    REQUIRE(std::erase(custom.scenario.obstacles, custom.scenario.siege_segments[north - 1].bounds) == 1);
    CountedNavigation custom_navigation(custom);
    CHECK(FindFormationRoute(custom_navigation, custom, *FindRegiment(custom, {1}), town).status == Status::Ok);
    CHECK(custom_navigation.searches > 0);

    // The north gate is an alternate to the still-closed west gate.
    REQUIRE(DamageSiegeSegment(world, north, {2}, SiegeGateHits));
    CHECK(SiegeSegmentIntact(world, FortressOuterGateSegment(world)));
    CountedNavigation alternative(world);
    CHECK(FindFormationRoute(alternative, world, company, town).status == Status::Ok);
    CHECK(alternative.searches > 0);
}

TEST_CASE("fortress.daykan the same move waits at an occupied gateway and resumes when the files open") {
    const Pose approach{{-61.f, -20.f, 0.f}, 0.f};
    const Pose destination{{-41.f, -20.f, 0.f}, 0.f};
    auto scenario = SiegeApproach(approach, {{-45.f, -20.f, 0.f}, 0.f}, false);
    scenario.regiments[0].formation.columns = 1;
    scenario.regiments[1].team = 1;
    scenario.units.resize(2);
    scenario.units[1].pose = approach;
    for (unsigned i = 0; i < 3; ++i) {
        auto blocker = scenario.units.front();
        blocker.id = {scenario.units.size() + 1};
        blocker.pose.position.x += float(i + 1);
        scenario.units.push_back(blocker);
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    const auto gate = FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, gate, {2}, SiegeGateHits));
    const auto blockers = std::array{UnitId{1}, UnitId{3}, UnitId{4}, UnitId{5}};
    const auto block_passage = [&] {
        for (size_t i = 0; i < blockers.size(); ++i) {
            auto &unit = *FindUnit(world, blockers[i]);
            unit.pose.position = {-50.f, -21.14f + .76f * float(i), 0.f};
            unit.control = ControlMode::PlayerControlled;
        }
    };
    auto &company = *FindRegiment(world, {1});
    company.order = Order{.id = {19}, .recipient = company.id, .type = OrderType::MoveTo,
        .priority = PlayerOrderPriority, .point = destination.position,
        .status = OrderStatus::Active, .facing = destination.yaw};
    auto navigation = CastleNavigation(world.scenario.obstacles);
    const auto &soldier = *FindUnit(world, {2});
    SUBCASE("the passage is occupied when the order arrives") {
        block_passage();
        REQUIRE(UpdateFortressTransit(world, company, &navigation));
    }
    SUBCASE("the passage becomes occupied during the same order") {
        REQUIRE(UpdateFortressTransit(world, company, &navigation));
        for (unsigned i = 0; i < 15; ++i) {
            ++world.tick;
            AdvanceFormations(world, .05f);
        }
        block_passage();
    }
    for (unsigned i = 0; i < 500; ++i) {
        ++world.tick;
        AdvanceFormations(world, .05f);
    }
    CHECK(soldier.pose.position.x > -52.f);
    CHECK(soldier.pose.position.x < -50.f);
    CHECK(company.order->status == OrderStatus::Active);
    REQUIRE(company.fortress_transit);

    // An offset living ally, a corpse and a figure on the roof leave a usable file.
    FindUnit(world, blockers[0])->pose.position.y = -21.3f;
    FindUnit(world, blockers[1])->alive = false;
    FindUnit(world, blockers[2])->pose.position.z = 7.2f;
    FindUnit(world, blockers[3])->pose.position.x = -44.f;
    for (unsigned i = 0; i < 500 && company.fortress_transit; ++i) {
        ++world.tick;
        AdvanceFormations(world, .05f);
    }
    CHECK(company.order->id == OrderId{19});
    CHECK_FALSE(company.fortress_transit);
    CHECK(Distance(soldier.pose.position, destination.position) <= .15f);
    CHECK(company.pose == destination);
}

TEST_CASE("fortress.daykan an occupied west gate allows a clear north detour") {
    const Pose approach{{-61.f, -20.f, 0.f}, 0.f};
    const Pose destination{{-41.f, -20.f, 0.f}, 0.f};
    auto scenario = SiegeApproach(approach, {{-45.f, -20.f, 0.f}, 0.f}, false);
    scenario.regiments[0].formation.columns = 1;
    scenario.regiments[1].team = 1;
    scenario.units.resize(2);
    scenario.units[1].pose = approach;
    for (unsigned i = 0; i < 7; ++i) {
        auto blocker = scenario.units.front();
        blocker.id = {scenario.units.size() + 1};
        blocker.pose.position = {-45.f, -17.f + float(i), 0.f};
        scenario.units.push_back(blocker);
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    const auto west = FortressOuterGateSegment(world);
    const auto north = SiegeSegmentAt(world, {-30.f, 65.f, 0.f});
    REQUIRE(DamageSiegeSegment(world, west, {2}, SiegeGateHits));
    REQUIRE(DamageSiegeSegment(world, north, {2}, SiegeGateHits));
    const auto ids = std::array{UnitId{1}, UnitId{3}, UnitId{4}, UnitId{5},
                                UnitId{6}, UnitId{7}, UnitId{8}, UnitId{9}};
    for (size_t i = 0; i < 4; ++i)
        FindUnit(world, ids[i])->pose.position = {-50.f, -21.14f + .76f * float(i), 0.f};
    auto &company = *FindRegiment(world, {1});
    company.order = Order{.id = {19}, .recipient = company.id, .type = OrderType::MoveTo,
        .priority = PlayerOrderPriority, .point = destination.position,
        .status = OrderStatus::Active, .facing = destination.yaw};
    CountedNavigation navigation(world);
    SUBCASE("the north gateway is open to traffic") {
        CHECK_FALSE(UpdateFortressTransit(world, company, &navigation));
        CHECK(navigation.searches > 0);
        REQUIRE_FALSE(company.route.empty());
        CHECK(company.route.back() == destination);
        CHECK(std::ranges::any_of(company.route, [](Pose waypoint) { return waypoint.position.y > 64.65f; }));
    }
    SUBCASE("both gateways are occupied") {
        for (size_t i = 0; i < 4; ++i)
            FindUnit(world, ids[i + 4])->pose.position = {-31.14f + .76f * float(i), 65.f, 0.f};
        CHECK(UpdateFortressTransit(world, company, &navigation));
        CHECK(navigation.searches == 0);
        REQUIRE(company.fortress_transit);
        CHECK(company.fortress_transit->segment == west);
    }
}

TEST_CASE("fortress.daykan north-only breach opens the northern infantry route and unlocks the inner stage") {
    auto created = CreateWorld(SiegeApproach({{-30, 75, 0}, -.5f * Pi}, {{5, -38, 0}, 0}, false), 42);
    for (const auto &diagnostic : created.diagnostics)
        MESSAGE(diagnostic.source, ": ", diagnostic.message);
    REQUIRE(created);
    auto &world = created.value;
    const auto west = FortressOuterGateSegment(world);
    const auto north = SiegeSegmentAt(world, {-30, 65, 0});
    const auto inner = FortressGateSegment(world);
    REQUIRE(north != 0);
    CHECK_FALSE(DamageSiegeSegment(world, inner, {2}, SiegeGateHits));
    REQUIRE(DamageSiegeSegment(world, north, {2}, SiegeGateHits));
    CHECK(SiegeSegmentIntact(world, west));
    CHECK(FortressAssaultGateSegment(world) == inner);
    auto nav = CastleNavigation(world.scenario.obstacles);
    const auto &company = *FindRegiment(world, {1});
    const auto route = FindFortressTransitRoute(world, company, {{-30, 57, 0}, -.5f * Pi});
    REQUIRE(route.status == Status::Ok);
    REQUIRE(route.waypoints.size() >= 2);
    CHECK(route.waypoints[0].position.y > 65.f);
    CHECK(route.waypoints[1].position.y < 65.f);
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(company.fortress_transit);
    CHECK(company.fortress_transit->segment == north);
}

TEST_CASE("fortress.daykan trained Legion infantry shields at the defended outer approach") {
    auto created = CreateWorld(SiegeApproach({{-62, -20, 0}, 0}, {{-50, -20, 7.2f}, Pi}, true), 42);
    for (const auto &diagnostic : created.diagnostics)
        MESSAGE(diagnostic.source, ": ", diagnostic.message);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    auto nav = CastleNavigation(world.scenario.obstacles);
    PlanFortressAssault(world, nav);
    CHECK(FindRegiment(world, {1})->formation.shape == FormationShape::Testudo);
}

TEST_CASE("navigation.daykan each exterior gateway requires its own breach before admitting columns") {
    auto areas = MarchObstacles(Terrain, Field);
    auto grid = CastleNavigation(areas);
    const auto can_walk = [&](Vec3 from, Vec3 to, float yaw = 0.f) {
        return grid.CanTraverse({from, yaw}, {to, yaw}, {1.f, 3.f});
    };
    CHECK_FALSE(can_walk({-59, -20, 0}, {-41, -20, 0}));
    CHECK_FALSE(can_walk({-30, 75, 0}, {-30, 52, 0}, -.5f * Pi));
    const auto sections = MarchFortressSegments(MarchFortressLayout(Field, Terrain));
    for (const Vec3 p : {Vec3{-50, -20, 0}, {-30, 65, 0}}) {
        const auto gate = std::ranges::find_if(sections, [p](const auto &part) {
            return p.x > part.bounds.min_x && p.x < part.bounds.max_x &&
                   p.y > part.bounds.min_y && p.y < part.bounds.max_y;
        });
        REQUIRE(gate != sections.end());
        CHECK(std::erase(areas, gate->bounds) == 1);
    }
    grid = CastleNavigation(areas);
    CHECK(can_walk({-59, -20, 0}, {-41, -20, 0}));
    CHECK_FALSE(can_walk({-59, -25, 0}, {-41, -25, 0}));
    CHECK(can_walk({-30, 75, 0}, {-30, 52, 0}, -.5f * Pi));
    CHECK_FALSE(can_walk({-25, 75, 0}, {-25, 53, 0}, -.5f * Pi));
    CHECK(can_walk({-30, 52, 0}, {-30, 27, 0}, -.5f * Pi));
    CHECK(can_walk({30, 22, 0}, {45, 28, 0})); // Beyond the re-entrant corner.
}

TEST_CASE("navigation.daykan the keep and landmarks obstruct movement at the authored locations") {
    const auto areas = MarchObstacles(Terrain, Field);
    const auto grid = CastleNavigation(areas);
    for (const Vec3 p : {Vec3{15, -28, 0}, {-19, -36, 0}, {-54, 91, 0},
                         {-39, -48, 0}, {-34, -12, 0}, {-50, -65, 0}})
        CHECK_FALSE(grid.CanTraverse({p, 0}, {p, 0}, {1.f, 1.f}));
}

TEST_CASE("navigation.daykan only the offset inner gate has to fall to enter the courtyard") {
    const auto fort = MarchFortressLayout(Field, Terrain);
    CHECK(fort.walk_height == doctest::Approx(7.2f));
    CHECK_FALSE(MarchPalaepaphosCourt(fort));
    const auto segments = MarchFortressSegments(fort);
    const auto gate = std::ranges::find(segments, SiegeSegmentKind::Gate, &SiegeSegmentSpec::kind);
    REQUIRE(gate != segments.end());
    CHECK(std::ranges::count(segments, SiegeSegmentKind::Gate, &SiegeSegmentSpec::kind) == 1);
    CHECK(.5f * (gate->bounds.min_x + gate->bounds.max_x) == doctest::Approx(-5.f));
    CHECK(.5f * (gate->bounds.min_y + gate->bounds.max_y) == doctest::Approx(-20.f));
    auto obstacles = MarchObstacles(Terrain, Field);
    const Pose outside{{-17, -20, 0}, 0}, courtyard{{5, -20, 0}, 0};
    CHECK_FALSE(CastleNavigation(obstacles).CanTraverse(outside, courtyard, {2.f, 1.f}));
    CHECK(std::erase(obstacles, gate->bounds) == 1);
    CHECK(CastleNavigation(obstacles).CanTraverse(outside, courtyard, {2.f, 1.f}));
}

TEST_CASE("navigation.daykan eastern relief can approach the besiegers while the citadel gate is intact") {
    const auto areas = MarchObstacles(Terrain, Field);
    const auto grid = CastleNavigation(areas);
    const auto hill = MarchHill(Terrain, Field);
    REQUIRE(hill);
    const PathRequest flank{
        .start = {{166.f, -61.f, 0.f}, Pi}, .goal = {-66.f, -20.f, 0.f}, .footprint = {17.f, 10.f},
        .segment_clear = [&](Pose from, Pose to) {
            return HillSegmentPassable(*hill, from.position, to.position, UnitTroop::Mounted);
        }};
    CHECK(grid.FindPath(flank).status == Status::Ok);
}

TEST_CASE("terrain.daykan terrain follows the imported ground elevations on the two approaches") {
    const auto hill = MarchHill(Terrain, Field);
    REQUIRE(hill);
    CHECK(HillHeight(*hill, {-20.f, -20.f, 0.f}) == 0.f);
    CHECK(HillHeight(*hill, {-100.f, -20.f, 0.f}) == doctest::Approx(1.52264f));
    CHECK(HillHeight(*hill, {164.f, 0.f, 0.f}) == doctest::Approx(8.47790f));
    CHECK_FALSE(HillObjectiveCrest(*hill));
}

TEST_CASE("fortress.daykan deck routes stay inside round tower roofs and reach the outer curtain") {
    auto created = CreateWorld(SiegeApproach({{-62, -20, 0}, 0}, {{5, -38, 0}, 0}, false), 42);
    REQUIRE(created);
    const auto &world = created.value;
    CHECK(FortressDeckMeleePath(world, {-4, -44, 10.84f}, {-6, -46, 10.84f}));
    CHECK_FALSE(FortressDeckMeleePath(world, {-2.9f, -42.9f, 10.84f}, {-5, -45, 10.84f}));
    CHECK(FortressDeckMeleePath(world, {-50, -42.2f, 4.8f}, {-50, -40, 4.8f}));
    const Vec3 rampart{-50, -35, 4.8f}, field{-59, -35, 0.f};
    CHECK_FALSE(EvaluateTerrainShot(rampart, field, world.scenario.obstacles).blocked);
    CHECK(FortressAllowsShot(world, rampart, field));
    CHECK_FALSE(FortressAllowsShot(world, {-59, -35, 0.f}, {-41, -35, 0.f}));
}

TEST_CASE("fortress.daykan infantry can traverse between an inner round roof and the adjacent curtain") {
    bool ascend = false;
    SUBCASE("descend to the wall walk") {}
    SUBCASE("ascend to the round gallery") { ascend = true; }
    const Vec3 gallery{30, 0, 10.84f}, walk{30, -5, 7.2f};
    const auto start = ascend ? walk : gallery;
    const auto target = ascend ? gallery : walk;
    auto scenario = SiegeApproach({start, 0}, {target, 0}, false);
    scenario.units.resize(2);
    scenario.units[1].health = 100.f;
    scenario.units[1].pose.position = start;
    scenario.units[0].speed = 0.f;
    scenario.units[0].weapon.damage = 0.f;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto nav = CastleNavigation(world.scenario.obstacles);
    for (unsigned tick = 0; tick < 140 && FindUnit(world, {2})->pose.position.z != target.z; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindUnit(world, {2})->pose.position.z == doctest::Approx(target.z));
}

TEST_CASE("fortress.daykan a collapse drops the garrison and existing casualties from the broken bay") {
    auto scenario = SiegeApproach({{-62, -20, 0}, 0}, {{30, -6.5f, 7.2f}, 0}, false);
    auto second = scenario.units.front();
    second.id = {100};
    second.pose.position.y -= .5f;
    scenario.units.push_back(second);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &body = *FindUnit(world, second.id);
    body.alive = false;
    body.health = 0.f;
    body.control = ControlMode::Dead;
    std::erase(FindRegiment(world, {2})->units, body.id);
    const auto bay = SiegeSegmentAt(world, second.pose.position);
    REQUIRE(bay != 0);
    REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), {2}, SiegeGateHits));
    REQUIRE(DamageSiegeSegment(world, bay, {2}, world.siege_segments[bay - 1].remaining_hits));
    CHECK_FALSE(FindUnit(world, {1})->alive);
    CHECK(FindUnit(world, {1})->pose.position.z == 0.f);
    CHECK(body.pose.position.z == 0.f);
}

TEST_CASE("terrain.daykan a smaller field keeps the original modules and scales the approaches") {
    const MarchField small{180, 130};
    const auto fort = MarchFortressLayout(small, Terrain);
    const auto segments = MarchFortressSegments(fort);
    for (const auto &part : segments) {
        if (part.kind == SiegeSegmentKind::Wall)
            CHECK(std::max(part.bounds.max_x - part.bounds.min_x,
                           part.bounds.max_y - part.bounds.min_y) == doctest::Approx(2.5f));
    }
    const auto hill = MarchHill(Terrain, small);
    REQUIRE(hill);
    CHECK(HillHeight(*hill, {82.f, 0.f, 0.f}) == doctest::Approx(4.23895f));
}

TEST_CASE("fortress.daykan soldiers pushed back inside a breached outer gate still finish transit") {
    Scenario scenario;
    scenario.fortress = MarchFortressLayout(Field, Terrain);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(Terrain, Field);
    RegimentSpec attack;
    attack.id = {1};
    attack.team = 1;
    attack.pose = {{-57.f, -20.f, 0.f}, 0.f};
    scenario.regiments.push_back(attack);
    UnitSpec infantry;
    infantry.id = {1};
    infantry.regiment = attack.id;
    infantry.pose = attack.pose;
    scenario.units.push_back(infantry);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const auto gate = FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, gate, infantry.id, SiegeGateHits));
    auto &regiment = *FindRegiment(world, attack.id);
    const Pose town{{-42.f, -22.f, 0.f}, 0.f};
    regiment.fortress_transit = FortressTransit{.segment = gate, .entry = {-52.76f, -20.f, 0.f},
        .exit = {-47.24f, -20.f, 0.f}, .destination = town};
    auto &soldier = *FindUnit(world, infantry.id);
    soldier.slot = BuildFormationSlots(regiment.formation, town, 1).front();
    soldier.pose.position = {-46.9f, -20.7f, 0.f};

    AdvanceFormations(world, .05f);

    CHECK_FALSE(regiment.fortress_transit);
    CHECK(regiment.pose == town);
}

TEST_CASE("fortress.daykan the full storming company finds a landing between the opened gate and keep") {
    const Pose approach{{-13.f, -20.f, 0.f}, 0.f};
    auto scenario = SiegeApproach(approach, {{5.f, -38.f, 0.f}, 0.f}, false);
    auto &company = scenario.regiments.front();
    company.formation.columns = 7;
    scenario.units.resize(1);
    for (const auto post : BuildFormationSlots(company.formation, approach, 67)) {
        UnitSpec infantry;
        infantry.id = {scenario.units.size() + 1};
        infantry.regiment = company.id;
        infantry.pose = post;
        scenario.units.push_back(infantry);
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), {2}, SiegeGateHits));
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    auto navigation = CastleNavigation(world.scenario.obstacles);

    PlanFortressAssault(world, navigation);

    const auto movement = std::ranges::find_if(world.pending_orders, [&](const auto &order) {
        return order.recipient == company.id && order.type == OrderType::MoveTo && order.point.x > 0.f;
    });
    REQUIRE(movement != world.pending_orders.end());
    const auto &active = *FindRegiment(world, company.id);
    const Pose landing{movement->point, movement->facing.value_or(0.f)};
    CHECK(FormationTerrainFits(world, landing, Footprint(active)));
    CHECK(FindFortressTransitRoute(world, active, landing).status == Status::Ok);
}

TEST_CASE("fortress.daykan distant infantry stages outside the open north gate before entering") {
    const Pose outside{{-30.f, 106.f, 0.f}, -.5f * Pi};
    auto created = CreateWorld(SiegeApproach(outside, {{5.f, -38.f, 0.f}, 0.f}, false), 42);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    const auto north = SiegeSegmentAt(world, {-30.f, 65.f, 0.f});
    REQUIRE(DamageSiegeSegment(world, north, {2}, SiegeGateHits));
    auto nav = CountedNavigation(world);
    auto &company = *FindRegiment(world, {1});

    PlanFortressAssault(world, nav);

    const auto movement = std::ranges::find_if(world.pending_orders, [&](const auto &order) {
        return order.recipient == company.id && order.type == OrderType::MoveTo;
    });
    REQUIRE(movement != world.pending_orders.end());
    CHECK(movement->point.y > 65.f);
    CHECK(movement->point.y < outside.position.y);
    CHECK_FALSE(company.fortress_transit);
    CHECK(nav.searches == 0);
    for (unsigned i = 0; i < 500 && company.pose.position.y >= 63.f; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(company.pose.position.y < 63.f);
}

TEST_CASE("fortress.daykan an occupied north gate stages a queue that advances when it clears") {
    const Pose front{{-30.f, 82.f, 0.f}, -.5f * Pi};
    const Pose rear{{-30.f, 92.f, 0.f}, -.5f * Pi};
    auto scenario = SiegeApproach(front, {{-37.f, 51.f, 0.f}, 0.f}, false);
    scenario.regiments[1].team = 1;
    auto reserve = scenario.regiments.front();
    reserve.id = {3};
    reserve.pose = rear;
    scenario.regiments.push_back(reserve);
    for (const auto post : BuildFormationSlots(reserve.formation, rear, 6)) {
        UnitSpec infantry;
        infantry.id = {scenario.units.size() + 1};
        infantry.regiment = reserve.id;
        infantry.pose = post;
        scenario.units.push_back(infantry);
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    world.controlled = {1};
    world.siege_equipment.clear();
    const auto north = SiegeSegmentAt(world, {-30.f, 65.f, 0.f});
    REQUIRE(DamageSiegeSegment(world, north, {2}, SiegeGateHits));
    auto nav = CastleNavigation(world.scenario.obstacles);
    auto &departing = *FindRegiment(world, {2});
    const auto &lead = *FindRegiment(world, {1});
    const auto &following = *FindRegiment(world, reserve.id);
    departing.fortress_transit = FortressTransit{.segment = north};
    world.tick = 10;

    PlanFortressAssault(world, nav);

    const auto waiting = std::ranges::find_if(world.pending_orders, [&](const Order &order) {
        return order.recipient == lead.id;
    });
    REQUIRE(waiting != world.pending_orders.end());
    CHECK(waiting->point.y > 65.f);
    CHECK(waiting->priority == PlayerOrderPriority - 2);

    departing.fortress_transit.reset();
    for (unsigned i = 0; i < 900 && following.pose.position.y >= 63.f; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(lead.pose.position.y < 63.f);
    CHECK(following.pose.position.y < 63.f);
}

TEST_CASE("fortress.daykan a failed staging order gives another outer opening a turn") {
    const Pose outside{{-95.f, 100.f, 0.f}, -.5f * Pi};
    auto created = CreateWorld(SiegeApproach(outside, {{5.f, -38.f, 0.f}, 0.f}, false), 42);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    const auto north = SiegeSegmentAt(world, {-30.f, 65.f, 0.f});
    REQUIRE(DamageSiegeSegment(world, north, {2}, SiegeGateHits));
    REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), {2}, SiegeGateHits));
    auto nav = CastleNavigation(world.scenario.obstacles);
    auto &company = *FindRegiment(world, {1});
    company.order = Order{.recipient = company.id, .type = OrderType::MoveTo, .priority = PlayerOrderPriority - 2,
                          .point = {-30.f, 72.5f, 0.f}, .status = OrderStatus::Failed};

    bool staged_north = false;
    bool staged_west = false;
    for (Tick tick : {1, 21}) {
        world.tick = tick;
        PlanFortressAssault(world, nav);
        const auto move = std::ranges::find_if(world.pending_orders, [&](const Order &order) {
            return order.recipient == company.id && order.type == OrderType::MoveTo;
        });
        REQUIRE(move != world.pending_orders.end());
        staged_north |= move->point.y > 65.f;
        staged_west |= move->point.x < -50.f;
        world.pending_orders.clear();
    }
    CHECK(staged_north);
    CHECK(staged_west);
}

TEST_CASE("fortress.daykan an offset column uses both clear gate lanes") {
    Vec3 center{-50.f, -20.f, 0.f};
    float yaw = 0.f;
    SUBCASE("west entrance") {}
    SUBCASE("north entrance") {
        center = {-30.f, 65.f, 0.f};
        yaw = -.5f * Pi;
    }
    const auto axis = Forward(yaw), lateral = Right(yaw);
    const Pose approach{center - axis * 7.f + lateral * .12f, yaw};
    const Pose destination{center + axis * 10.f, yaw};
    auto scenario = SiegeApproach(approach, {{5.f, -38.f, 0.f}, 0.f}, false);
    auto &spec = scenario.regiments.front();
    spec.formation.columns = 1;
    const auto posts = BuildFormationSlots(spec.formation, approach, 6);
    for (size_t i = 0; i < posts.size(); ++i)
        scenario.units[i + 1].pose = posts[i];
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    const auto gate = SiegeSegmentAt(world, center);
    REQUIRE(DamageSiegeSegment(world, gate, {2}, SiegeGateHits));
    auto &company = *FindRegiment(world, {1});
    company.order = Order{.id = {19}, .recipient = company.id, .type = OrderType::MoveTo,
        .priority = PlayerOrderPriority, .point = destination.position,
        .status = OrderStatus::Active, .facing = destination.yaw};
    auto nav = CastleNavigation(world.scenario.obstacles);
    REQUIRE(UpdateFortressTransit(world, company, &nav));

    bool both_lanes_used = false;
    for (unsigned tick = 0; tick < 250 && company.fortress_transit; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        bool left = false, right = false;
        for (const auto id : company.units) {
            const auto offset = FindUnit(world, id)->pose.position - center;
            if (std::abs(Dot(offset, axis)) < 1.f) {
                left |= Dot(offset, lateral) < -.2f;
                right |= Dot(offset, lateral) > .2f;
            }
        }
        both_lanes_used |= left && right;
    }
    CHECK(both_lanes_used);
    CHECK_FALSE(company.fortress_transit);
}
