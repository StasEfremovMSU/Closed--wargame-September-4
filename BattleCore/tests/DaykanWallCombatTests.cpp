#include "ReplayIo.h"
#include "TestSupport.h"
#include "../src/Fortress.h"
#include "../src/LocalMelee.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/Magic.h"
#include "battle/MarchMission.h"
#include "battle/Navigation.h"
#include "battle/Snapshot.h"
#include "battle/Terrain.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario DaykanWall(Vec3 defender, MarchTerrain terrain = MarchTerrain::EasternDaykan) {
    auto scenario = test::Duel();
    const MarchField field{360, 260};
    scenario.fortress = MarchFortressLayout(field, terrain);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(terrain, field);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.regiments[0].pose = {defender, Pi};
    scenario.regiments[0].wall_detachment = defender.z > 0.f;
    scenario.regiments[1].pose = {{-70.f, -35.f, 0.f}, 0.f};
    for (size_t i = 0; i < scenario.units.size(); ++i) {
        scenario.regiments[i].speed = 0.f;
        auto &unit = scenario.units[i];
        unit.pose = scenario.regiments[i].pose;
        unit.health = 100.f;
        unit.speed = 4.f;
        unit.weapon = {.damage = 1.f, .range = 1.1f, .base_accuracy = 1.f};
    }
    return scenario;
}

bool Launched(const World &world, UnitId source, UnitId target, bool projectile) {
    return std::ranges::any_of(world.events, [&](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == source &&
            event.target == target && event.projectile == projectile;
    });
}
}

TEST_CASE("fortress.Daykan high-arc batteries breach the citadel independently of the ram") {
    auto scenario = DaykanWall({-50.f, -35.f, 4.8f});
    auto &gun = scenario.units.back();
    gun.platform = BattlePlatform::Catapult;
    gun.archer = true;
    gun.weapon = {.damage = 8.f, .range = CastleTownCatapultRange, .cooldown_ticks = 90, .projectile_speed_mps = 17.f,
                  .base_accuracy = .5f};
    gun.ammunition = 12;
    scenario.regiments.back().pose.position = gun.pose.position = {-123.f, -43.f, 0.f};
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const auto outer = FortressOuterGateSegment(world);
    const auto inner = FortressGateSegment(world);
    bool ram_opened = false;
    SUBCASE("outer gate intact") {}
    SUBCASE("interactive pace shortens flight without changing load time or ammunition") {
        world.paced_playback = true;
        CHECK(world.MeleeTicks(20) == 13);
        CHECK(world.MeleeTicks(0) == 0);
        CHECK(world.ShotSpeed(world.units.front(), 17.f) == 17.f);
    }
    SUBCASE("ram already opened the outer gate") {
        REQUIRE(DamageSiegeSegment(world, outer, gun.id, world.siege_segments[outer - 1].remaining_hits));
        ram_opened = true;
    }
    unsigned launches = 0;
    uint32_t breach = 0;
    for (; world.tick < 1400; ++world.tick) {
        std::vector<BattleEvent> events;
        BuildCombatEvents(world, events);
        for (const auto &event : events)
            if (event.kind == EventKind::AttackLaunched && event.source == gun.id) {
                ++launches;
                if (world.paced_playback && launches == 1)
                    CHECK(event.due_tick - world.tick <= 64);
                CHECK(event.high_arc);
                if (!breach)
                    CHECK(event.siege_segment != 0);
                CHECK(event.siege_segment != outer);
                CHECK(event.siege_segment != inner);
            }
        world.events.clear();
        CommitCombatEvents(world, events);
        for (const auto &event : world.events)
            if (event.kind == EventKind::SiegeBreached && event.source == gun.id)
                breach = event.siege_segment;
    }
    REQUIRE(breach);
    CHECK(SiegeWallSectionCollapsed(world, breach));
    CHECK(SiegeSegmentIntact(world, outer) == !ram_opened);
    CHECK(SiegeSegmentIntact(world, inner));
    CHECK(launches == gun.ammunition);
    CHECK_FALSE(HasProjectileAmmunition(world, *FindUnit(world, gun.id)));
    CHECK(std::ranges::find(world.scenario.obstacles, scenario.siege_segments[breach - 1].bounds) ==
          world.scenario.obstacles.end());
}

TEST_CASE("fortress.Daykan automatic infantry waits for an occupied stair landing to clear") {
    auto scenario = DaykanWall({-50.f, -35.f, 4.8f});
    const Vec3 foot{-39.4f, -40.f, 0.f};
    scenario.units.back().pose.position = foot;
    for (float x : {-50.25f, -49.7f}) {
        for (float y : {-41.05f, -40.52f, -40.f, -39.48f, -38.95f}) {
            auto blocker = scenario.units.back();
            blocker.id = {scenario.units.size() + 1};
            blocker.pose.position = {x, y, 4.8f};
            scenario.units.push_back(blocker);
        }
    }
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = foot;
    const auto &regiment = *FindRegiment(world, {2});
    constexpr UnitId file{2};
    AdvanceIncomingCourtyardFiles(world, regiment, std::span(&file, 1), .05f, nullptr);
    CHECK(attacker.pose.position.z == 0.f);

    for (auto &unit : world.units)
        if (unit.id.value > file.value)
            unit.pose.position.y -= 12.f;
    attacker.pose.position = foot;
    AdvanceIncomingCourtyardFiles(world, regiment, std::span(&file, 1), .05f, nullptr);
    CHECK(attacker.pose.position.z > 0.f);
}

TEST_CASE("fortress.Daykan curtain infantry takes the neighboring target when the near approach is full") {
    auto scenario = DaykanWall({-50.f, -52.f, 4.8f});
    scenario.units.front().speed = 0.f;
    constexpr Vec3 start{-50.f, -56.f, 4.8f};
    scenario.units.back().pose.position = start;
    auto defender = scenario.units.front();
    defender.id = {3};
    defender.pose.position.y = -61.f;
    scenario.units.push_back(defender);
    bool blocked = false;
    SUBCASE("clear near approach") {}
    SUBCASE("full near approach") {
        blocked = true;
        for (float x : {-50.65f, -50.f, -49.35f}) {
            for (float y : {-52.975f, -53.625f}) {
                auto body = scenario.units[1];
                body.id = {scenario.units.size() + 1};
                body.speed = 0.f;
                body.pose.position = {x, y, 4.8f};
                scenario.units.push_back(body);
            }
        }
    }
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = start;
    REQUIRE(FortressDeckMeleePath(world, start, scenario.units[0].pose.position));
    REQUIRE(FortressDeckMeleePath(world, start, defender.pose.position));
    AdvanceCourtyardAssault(world, .05f, nullptr);
    CHECK(attacker.pose.position.z == start.z);
    if (blocked)
        CHECK(attacker.pose.position.y < start.y);
    else
        CHECK(attacker.pose.position.y > start.y);
}

TEST_CASE("fortress.Daykan destroys a cached stair landing together with its wall section") {
    auto scenario = DaykanWall({-5.f, -31.f, 7.2f});
    scenario.fortress->ladder_feet.front().y = -30.25f;
    scenario.fortress->ladder_tops.front().y = -30.25f;
    const auto foot = scenario.fortress->ladder_feet.front();
    const auto top = scenario.fortress->ladder_tops.front();
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    const auto &regiment = *FindRegiment(world, {2});
    constexpr UnitId file{2};
    const auto approach = [&] {
        attacker.pose.position = foot;
        AdvanceIncomingCourtyardFiles(world, regiment, std::span(&file, 1), .05f, nullptr);
    };
    const auto segment = SiegeSegmentAt(world, top);
    REQUIRE(segment);
    REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), file, 100));
    REQUIRE(FortressDeckMeleePath(world, top, top));
    approach();
    REQUIRE(attacker.pose.position.z > 0.f);

    REQUIRE(DamageSiegeSegment(world, segment, file, 100));
    REQUIRE(SiegeWallSectionCollapsed(world, segment));
    REQUIRE_FALSE(FortressDeckMeleePath(world, top, top));
    approach();
    CHECK(attacker.pose.position.z == 0.f);
}

TEST_CASE("fortress.Daykan assault infantry finds a reachable wall defender after disembarking") {
    auto scenario = DaykanWall({-50.f, -40.f, 4.8f});
    scenario.units.front().speed = 0.f;
    auto unreachable = scenario.units.front();
    unreachable.id = {3};
    unreachable.regiment = {3};
    unreachable.pose.position = {-50.f, -45.f, 7.58f};
    scenario.units.push_back(unreachable);
    auto tower = scenario.regiments.front();
    tower.id = unreachable.regiment;
    tower.pose = unreachable.pose;
    scenario.regiments.push_back(tower);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = {-50.f, -35.f, 4.8f};
    REQUIRE(CanStandOnFortressDeck(world, attacker.pose.position));
    FlatNavigationService nav;
    bool attacks = false;
    for (unsigned tick = 0; tick < 100 && !attacks; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        attacks = Launched(world, {2}, {1}, false);
    }
    CHECK(attacks);
}

TEST_CASE("fortress.Daykan landing infantry descends toward defenders inside the outer curtain") {
    auto scenario = DaykanWall({-37.f, -40.f, 0.f});
    scenario.units.front().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = {-50.f, -35.f, 4.8f};
    REQUIRE(CanStandOnFortressDeck(world, attacker.pose.position));
    FlatNavigationService nav;
    bool attacks = false;
    for (unsigned tick = 0; tick < 160 && !attacks; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        attacks = Launched(world, {2}, {1}, false);
    }
    CHECK(attacker.pose.position.z == doctest::Approx(0.f));
    CHECK(attacker.pose.position.x > -39.f);
    CHECK(attacks);
}

TEST_CASE("fortress.Daykan landed infantry pursues a ward defender around an authored house") {
    constexpr Vec3 defender{-39.4f, -30.f, 0.f};
    auto scenario = DaykanWall(defender);
    scenario.units.front().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    const auto [foot, top] = FortressGroundStairs(*scenario.fortress).front();
    attacker.pose.position = top;
    const float radius = FindRegiment(world, {2})->formation.body_radius_m;
    REQUIRE(UnitTerrainLimit(world, foot, defender, radius) < 1.f);
    REQUIRE(UnitTerrainLimit(world, defender, defender, radius) == 1.f);
    const FlatNavigationService nav;
    bool attacks = false;
    for (unsigned tick = 0; tick < 240 && !attacks; ++tick) {
        const auto previous = attacker.pose.position;
        REQUIRE(Step(world, {}, {}, nav));
        if (previous.z == 0.f && attacker.pose.position.z == 0.f)
            CHECK(Distance(previous, attacker.pose.position) <= .21f);
        attacks = Launched(world, {2}, {1}, false);
    }
    CHECK(attacker.pose.position.z == 0.f);
    CHECK(attacks);
}

TEST_CASE("fortress.Daykan retries an alternate ladder without searching every approach in one tick") {
    class ScreenedLadderNavigation final : public NavigationService {
    public:
        explicit ScreenedLadderNavigation(std::vector<Obstacle> obstacles)
            : open_grid(obstacles, 1.f, 361, 261, {-180.f, -130.f, 0.f}),
              blocked_grid([&] {
                obstacles.push_back({-67.2f, -130.f, -66.8f, 130.f});
                return obstacles;
            }(), 1.f, 361, 261, {-180.f, -130.f, 0.f}) {}

        mutable unsigned requests{};
        mutable unsigned clear_edges{};
        mutable size_t accepted_waypoints{};
        PathResult FindPath(const PathRequest &request) const override {
            ++requests;
            auto screened = request;
            screened.segment_clear = [&](Pose from, Pose to) {
                if (request.segment_clear && !request.segment_clear(from, to))
                    return false;
                ++clear_edges;
                return true;
            };
            const auto &grid = request.goal.y < -28.f ? blocked_grid : open_grid;
            auto path = grid.FindPath(screened);
            if (path.status == Status::Ok)
                accepted_waypoints = path.waypoints.size();
            return path;
        }

    private:
        GridNavigationService open_grid;
        GridNavigationService blocked_grid;
    };

    auto scenario = DaykanWall({-36.f, -35.f, 0.f});
    scenario.regiments.back().speed = 4.f;
    scenario.obstacles.push_back({-64.f, -43.f, -63.f, -18.f});
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_towers.clear();
    world.siege_equipment.clear();
    for (float lane : {-35.f, -25.f}) {
        world.siege_equipment.push_back({
            .phase = SiegeEquipmentPhase::Emplaced,
            .pose = {{-55.f, lane, 0.f}, 0.f},
            .outer_landing = Vec3{-50.f, lane, 4.8f}
        });
    }

    const ScreenedLadderNavigation nav(world.scenario.obstacles);
    bool submitted = false;
    for (world.tick = 10; world.tick <= 230 && !submitted; ++world.tick) {
        nav.requests = 0;
        nav.clear_edges = 0;
        PlanFortressAssault(world, nav);
        CAPTURE(world.tick);
        CHECK(nav.requests <= 1);
        CHECK(nav.clear_edges <= 2048);
        submitted = std::ranges::any_of(world.pending_orders, [](const auto &order) {
            return order.recipient == RegimentId{2} && order.priority == SiegeAssaultPriority &&
                order.type == OrderType::MoveTo && order.point.y > -28.f;
        });
    }
    CHECK(submitted);
    CHECK(nav.accepted_waypoints > 2);
}

TEST_CASE("fortress.Daykan infantry uses a practicable open gate while queued at a ladder") {
    auto scenario = DaykanWall({-36.f, -35.f, 0.f});
    scenario.regiments.back().speed = 4.f;
    constexpr Vec3 start{-57.5f, -25.f, 0.f};
    scenario.regiments.back().pose.position = start;
    scenario.units.back().pose.position = start;
    // A ground barrier screens the ladder foot without blocking the gate road.
    // The test figure is still waiting, rather than already committed to a climb.
    scenario.obstacles.push_back({-55.8f, -25.9f, -55.4f, -24.1f});
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    const auto gate = FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, gate, {2}, 100));
    world.siege_towers.clear();
    world.siege_equipment = {{
        .phase = SiegeEquipmentPhase::Emplaced,
        .pose = {{-54.f, -25.f, 0.f}, 0.f},
        .outer_landing = Vec3{-50.f, -25.f, 4.8f}
    }};

    auto &company = *FindRegiment(world, {2});
    world.tick = 100;
    company.siege_assault_release = 1;
    auto status = OrderStatus::Completed;
    SUBCASE("already at the ladder post") {}
    SUBCASE("still marching toward the ladder post") { status = OrderStatus::Active; }
    company.order = Order{.id = {world.next_order_id++}, .recipient = company.id, .type = OrderType::MoveTo,
        .priority = SiegeAssaultPriority, .point = {-56.5f, -25.f, 0.f},
        .status = status, .pace = MovementPace::Run, .facing = 0.f};
    const FlatNavigationService nav;
    bool through_gate = false;
    auto &file = *FindUnit(world, {2});
    for (unsigned tick = 0; tick < 160 && !through_gate; ++tick) {
        const auto previous = file.pose.position;
        REQUIRE(Step(world, {}, {}, nav));
        if (previous.x <= -50.f && file.pose.position.x > -50.f)
            through_gate = file.pose.position.z == 0.f && std::abs(file.pose.position.y + 20.f) < 1.f;
    }
    CHECK(through_gate);
}

TEST_CASE("fortress.Daykan the west gate queue yields to the moving reserve ram and then resumes") {
    auto scenario = DaykanWall({8.f, -11.f, 0.f});
    auto &attack = scenario.regiments.back();
    attack.formation = {1, 1.1f, .25f};
    attack.speed = 4.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_towers.clear();
    const auto outer = FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, outer, {2}, SiegeGateHits));
    world.siege_equipment = {{.kind = SiegeEquipmentKind::Ram, .phase = SiegeEquipmentPhase::Carrying,
        .pose = {{-51.5f, -20.f, 0.f}, 0.f}, .siege_segment = FortressGateSegment(world)}};
    auto &company = *FindRegiment(world, {2});
    company.fortress_transit = FortressTransit{.segment = outer, .entry = {-52.76f, -20.f, 0.f},
        .exit = {-47.24f, -20.f, 0.f}, .destination = {{-42.f, -20.f, 0.f}, 0.f}};
    auto &soldier = *FindUnit(world, {2});
    soldier.pose.position = {-52.78f, -20.59f, 0.f};
    for (unsigned tick = 0; tick < 15; ++tick)
        AdvanceFormations(world, .05f);
    CHECK(soldier.pose.position.y < -21.5f);
    REQUIRE(company.fortress_transit);
    world.siege_equipment.clear();
    for (unsigned tick = 0; tick < 150 && company.fortress_transit; ++tick)
        AdvanceFormations(world, .05f);
    CHECK_FALSE(company.fortress_transit);
    CHECK(soldier.pose.position.x > -48.f);
}

TEST_CASE("fortress.Daykan a full infantry company enters the ward beside the gate axis") {
    auto scenario = DaykanWall({8.f, -11.f, 0.f});
    auto &attacker = scenario.regiments.back();
    attacker.pose = {{-71.f, -35.f, 0.f}, 0.f};
    attacker.formation = {14, 1.1f, .25f};
    attacker.speed = 4.f;
    constexpr unsigned CompanySize = 253;
    const auto footman = scenario.units.back();
    scenario.units.pop_back();
    for (const auto slot : BuildFormationSlots(attacker.formation, attacker.pose, CompanySize)) {
        auto unit = footman;
        unit.id = {scenario.units.size() + 1};
        unit.pose = slot;
        scenario.units.push_back(unit);
    }

    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    const auto gate = FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, gate, {2}, 100));
    auto &company = *FindRegiment(world, {2});
    const auto size = Footprint(company);
    for (const float extra : {2.f, 4.f, 7.f, 11.f})
        REQUIRE_FALSE(FormationTerrainFits(world, {{-50.f + .5f * size.depth_m + extra, -20.f, 0.f}, 0.f}, size));

    const FlatNavigationService nav;
    std::set<UnitId> crossed;
    bool transited = false;
    for (unsigned tick = 0; tick < 240 && crossed.size() < 8; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        transited |= company.fortress_transit && company.fortress_transit->segment == gate;
        for (const auto id : company.units) {
            const auto point = FindUnit(world, id)->pose.position;
            if (point.x > -49.f && std::abs(point.y + 20.f) < 1.2f && point.z == 0.f)
                crossed.insert(id);
        }
    }
    CHECK(transited);
    CHECK(crossed.size() >= 8);
}

TEST_CASE("fortress.Daykan a deployed tower feeder uses the open outer gate when its files have room") {
    auto scenario = DaykanWall({8.f, -11.f, 0.f});
    constexpr Vec3 post{-60.f, -27.f, 0.f};
    scenario.regiments.back().speed = 4.f;
    scenario.regiments.back().pose.position = post;
    scenario.units.back().pose.position = post;
    bool blocked = false;
    SUBCASE("clear gate") {}
    SUBCASE("defenders fill the gate mouth") {
        blocked = true;
        for (const float y : {-21.f, -20.5f, -20.f, -19.5f, -19.f}) {
            auto defender = scenario.units.front();
            defender.id = {scenario.units.size() + 1};
            defender.pose.position = {-50.f, y, 0.f};
            defender.speed = 0.f;
            scenario.units.push_back(defender);
        }
    }

    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers = {{.pose = {{-54.f, -29.f, 0.f}, 0.f}, .landing = {-50.f, -29.f, 4.8f},
                           .regiment = {2}, .phase = SiegeTowerPhase::Deployed, .remaining_hits = 5}};
    const auto gate = FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, gate, {2}, 100));
    world.tick = 100;
    auto &company = *FindRegiment(world, {2});
    company.order = Order{.id = {world.next_order_id++}, .recipient = company.id, .type = OrderType::MoveTo,
        .priority = SiegeAssaultPriority, .point = post, .target_regiment = company.id,
        .status = OrderStatus::Completed, .facing = 0.f};
    REQUIRE(AssignedToSiegeTower(world, company));

    const FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    if (blocked) {
        CHECK(AssignedToSiegeTower(world, company));
        CHECK_FALSE(company.fortress_transit);
        return;
    }
    REQUIRE(company.fortress_transit);
    CHECK(company.fortress_transit->segment == gate);
    bool through_gate = false;
    for (unsigned tick = 0; tick < 160 && !through_gate; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        const auto point = FindUnit(world, {2})->pose.position;
        through_gate = point.x > -49.f && std::abs(point.y + 20.f) < 1.f && point.z == 0.f;
    }
    CHECK(through_gate);
}

TEST_CASE("fortress.Daykan landing infantry descends when the nearest wall enemy is seven sections away") {
    auto scenario = DaykanWall({-50.f, -25.f, 4.8f});
    scenario.units.front().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = {-50.f, -60.f, 4.8f};
    REQUIRE(FortressDeckMeleePath(world, attacker.pose.position, scenario.units.front().pose.position));
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(attacker.fortress_descending);
    auto resumed = Restore(Capture(world));
    REQUIRE(resumed);
    CHECK(StateHash(resumed.value) == StateHash(world));
    for (unsigned tick = 0; tick < 240 && attacker.pose.position.z > 0.f; ++tick)
    {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(Step(resumed.value, {}, {}, nav));
    }
    CHECK(StateHash(resumed.value) == StateHash(world));
    CHECK(attacker.pose.position.z == doctest::Approx(0.f));
    CHECK_FALSE(attacker.fortress_descending);
    CHECK(attacker.pose.position.x > -45.f);
    CHECK(attacker.pose.position.y == doctest::Approx(-40.f).epsilon(.02));
}

TEST_CASE("fortress.Daykan landing infantry takes a clear stair when a nearer foot is occupied") {
    auto scenario = DaykanWall({-39.4f, -40.f, 0.f});
    scenario.units.front().speed = 0.f;
    scenario.fortress->ladder_tops.front() = {-50.f, -42.f, 4.8f};
    scenario.fortress->ladder_feet.front() = {-39.4f, -42.f, 0.f};
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = {-49.7f, -40.f, 4.8f};
    const FlatNavigationService nav;
    for (unsigned tick = 0; tick < 160 && attacker.pose.position.z > 0.f; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(attacker.pose.position.z == doctest::Approx(0.f));
    CHECK(attacker.pose.position.y == doctest::Approx(-42.f));
}

TEST_CASE("fortress.Daykan posted infantry intercepts a same-deck attacker and returns to its post") {
    auto scenario = DaykanWall({-50.f, -40.f, 4.8f});
    scenario.units.back().speed = 0.f;
    scenario.units.back().weapon.range = .5f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &defender = *FindUnit(world, {1});
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = {-50.f, -37.5f, 4.8f};
    FlatNavigationService nav;
    bool attacks = false;
    for (unsigned tick = 0; tick < 40 && !attacks; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        attacks = Launched(world, {1}, {2}, false);
    }
    CHECK(attacks);
    CHECK(defender.pose.position.y > -39.5f);
    CHECK(Restore(Capture(world)));
    attacker.pose.position = {-70.f, -35.f, 0.f};
    for (unsigned tick = 0; tick < 40; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(defender.pose == scenario.units.front().pose);
}

TEST_CASE("fortress.Daykan tower infantry walks the rampart to reinforce an intact gatehouse") {
    constexpr Vec3 tower{-51.56f, -45.f, 7.58f};
    constexpr Vec3 roof{-50.f, -20.f, 7.75f};
    auto scenario = DaykanWall(tower);
    scenario.units.back().speed = 0.f;
    bool player_hold = false, full_gatehouse = false;
    SUBCASE("idle infantry") {}
    SUBCASE("idle bowman with arrows") {
        auto &bow = scenario.units.front();
        bow.archer = true;
        bow.ranged_weapon = RangedWeapon::Bow;
        bow.ammunition = 5;
        bow.weapon.range = 5.f;
    }
    SUBCASE("infantry under a player hold order") { player_hold = true; }
    SUBCASE("gatehouse already garrisoned") {
        full_gatehouse = true;
        auto garrison = scenario.regiments.front();
        garrison.id = {3};
        garrison.pose.position = roof;
        scenario.regiments.push_back(garrison);
        for (const Vec3 point : {Vec3{-51.6f, -21.f, 7.75f}, Vec3{-51.6f, -19.f, 7.75f},
                                 Vec3{-48.4f, -21.f, 7.75f}, Vec3{-48.4f, -19.f, 7.75f}}) {
            auto guard = scenario.units.front();
            guard.id = {scenario.units.size() + 1};
            guard.regiment = garrison.id;
            guard.pose.position = point;
            guard.speed = 0.f;
            scenario.units.push_back(guard);
        }
    }
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    const auto gate = FortressOuterGateSegment(world);
    const auto gatehouse = FortressGatehouseRoof(world, gate);
    REQUIRE(gatehouse);
    REQUIRE(gatehouse->center == roof);
    REQUIRE(CanStandOnFortressDeck(world, tower));
    REQUIRE(SiegeSegmentIntact(world, gate));
    if (full_gatehouse)
        REQUIRE(std::ranges::count_if(world.units, [&](const UnitState &unit) {
            return OnGatehouseRoof(*gatehouse, unit.pose.position, .02f);
        }) == FortressGateGuardCount);
    if (player_hold) {
        auto &post = *FindRegiment(world, {1});
        post.order = Order{.id = {world.next_order_id++}, .recipient = post.id,
            .type = OrderType::HoldLine, .priority = PlayerOrderPriority, .point = tower,
            .status = OrderStatus::Active, .player_direct = true};
    }

    FlatNavigationService nav;
    bool crossed_curtain = false;
    for (unsigned tick = 0; tick < 240 && (full_gatehouse ||
         !OnGatehouseRoof(*gatehouse, FindUnit(world, {1})->pose.position, .02f)); ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        const auto point = FindUnit(world, {1})->pose.position;
        crossed_curtain |= std::abs(point.z - 4.8f) < .02f && point.y > -42.f && point.y < -25.f;
        REQUIRE(point.z > 0.f);
        if (tick == 30 && !player_hold && !full_gatehouse) {
            auto restored = Restore(Capture(world));
            CAPTURE(point.x);
            CAPTURE(point.y);
            CAPTURE(point.z);
            const auto diagnostic = restored.diagnostics.empty() ? "" : restored.diagnostics.front().message;
            INFO(diagnostic);
            REQUIRE(restored);
            world = std::move(restored.value);
        }
    }
    const auto point = FindUnit(world, {1})->pose.position;
    CAPTURE(point.x);
    CAPTURE(point.y);
    CAPTURE(point.z);
    if (player_hold)
        CHECK(point == tower);
    else if (full_gatehouse)
        CHECK_FALSE(OnGatehouseRoof(*gatehouse, point, .02f));
    else {
        CHECK(crossed_curtain);
        CHECK(OnGatehouseRoof(*gatehouse, point, .02f));
    }
    CHECK(SiegeSegmentIntact(world, gate));
}

TEST_CASE("fortress.Daykan rear infantry reinforces a deployed assault crossing") {
    constexpr Vec3 tower{-51.56f, -45.f, 7.58f};
    constexpr Vec3 landing{-50.f, -31.f, 4.8f};
    auto scenario = DaykanWall(tower);
    scenario.units.back().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    bool use_ladder = false;
    SUBCASE("siege tower") {
        world.siege_towers = {{.pose = {{-54.f, -31.f, 0.f}, 0.f}, .landing = landing,
            .regiment = {2}, .phase = SiegeTowerPhase::Deployed, .remaining_hits = 5}};
    }
    SUBCASE("ladder") {
        use_ladder = true;
        world.siege_equipment = {{.kind = SiegeEquipmentKind::Ladder, .phase = SiegeEquipmentPhase::Emplaced,
            .pose = {{-52.45f, -31.f, 0.f}, 0.f},
            .outer_landing = landing}};
    }
    const auto &defender = *FindUnit(world, {1});
    for (unsigned tick = 0; tick < 240; ++tick) {
        if (use_ladder)
            REQUIRE(world.siege_equipment.front().phase == SiegeEquipmentPhase::Emplaced);
        AdvanceCourtyardAssault(world, .05f, nullptr);
    }
    CHECK(defender.pose.position.z == doctest::Approx(landing.z));
    CHECK(Distance(defender.pose.position, landing) < 3.5f);
}

TEST_CASE("fortress.Daykan posted archers aim along their own deck without abandoning the post") {
    auto scenario = DaykanWall({-50.f, -40.f, 4.8f});
    auto &bowman = scenario.units.front();
    bowman.archer = true;
    bowman.ranged_weapon = RangedWeapon::Bow;
    bowman.ammunition = 5;
    bowman.weapon.range = 24.f;
    scenario.units.back().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    FindUnit(world, {2})->pose.position = {-50.f, -35.f, 4.8f};
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(Launched(world, {1}, {2}, true));
    const auto &defender = *FindUnit(world, {1});
    CHECK(defender.pose.position == bowman.pose.position);
    CHECK(defender.pose.yaw == doctest::Approx(Pi * .5f));
    CHECK(Restore(Capture(world)));
}

TEST_CASE("fortress.Daykan a visible enemy behind a tower's firing arc does not pin its bowman") {
    constexpr Vec3 tower{-51.56f, -45.f, 7.58f};
    constexpr Vec3 enemy{-65.f, -45.f, 0.f};
    auto scenario = DaykanWall(tower);
    std::erase_if(scenario.obstacles, [](const Obstacle &area) { return area.feature != TerrainFeature::Barrier; });
    scenario.regiments.front().pose.yaw = 0.f;
    auto &bowman = scenario.units.front();
    bowman.pose.yaw = 0.f;
    bowman.archer = true;
    bowman.ranged_weapon = RangedWeapon::Bow;
    bowman.ammunition = 5;
    bowman.weapon.range = 24.f;
    scenario.regiments.back().pose.position = scenario.units.back().pose.position = enemy;
    scenario.units.back().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(FortressAllowsShot(world, tower, enemy));
    REQUIRE(ProjectileDistance(tower, enemy) < ProjectileRange(world, *FindUnit(world, {1}), enemy));
    REQUIRE_FALSE(FortressDeckMeleePath(world, tower, enemy));
    std::vector<BattleEvent> attacks;
    BuildCombatEvents(world, attacks);
    REQUIRE(std::ranges::none_of(attacks, [](const BattleEvent &event) {
        return event.kind == EventKind::AttackLaunched && event.source == UnitId{1};
    }));

    AdvanceCourtyardAssault(world, .05f, nullptr);
    CHECK(FindUnit(world, {1})->pose.position != tower);
}

TEST_CASE("fortress.Daykan a wall defender on a damaged ladder can restore and climb to the roof") {
    constexpr Vec3 home{-4.3f, -20.7f, 7.75f};
    auto created = CreateWorld(DaykanWall(home), 8513);
    REQUIRE(created);
    auto &world = created.value;
    const auto roof = FortressGatehouseRoof(world, FortressGateSegment(world));
    REQUIRE(roof);
    const auto ladders = FortressRoofLadderPaths(*world.scenario.fortress);
    const auto flight = std::ranges::find_if(ladders, [&](const FortressRoofLadder &ladder) {
        return OnGatehouseRoof(*roof, ladder.upper, .02f) && ladder.lower.y < roof->center.y;
    });
    REQUIRE(flight != ladders.end());
    auto &guard = *FindUnit(world, {1});
    guard.pose.position = (flight->lower + flight->upper) * .5f;
    REQUIRE(Restore(Capture(world)));

    const auto segment = SiegeSegmentAt(world, flight->lower);
    REQUIRE(segment);
    REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), {2}, 100));
    REQUIRE(DamageSiegeSegment(world, segment, {2}, 100));
    REQUIRE(SiegeWallSectionCollapsed(world, segment));
    REQUIRE_FALSE(FortressDeckMeleePath(world, flight->lower, flight->lower));

    auto restored = Restore(Capture(world));
    const auto diagnostic = restored.diagnostics.empty() ? "" : restored.diagnostics.front().message;
    INFO(diagnostic);
    REQUIRE(restored);
    for (unsigned tick = 0; tick < 40; ++tick)
        AdvanceCourtyardAssault(restored.value, .05f, nullptr);
    CHECK(OnGatehouseRoof(*roof, FindUnit(restored.value, {1})->pose.position, .02f));
}

TEST_CASE("fortress.Daykan curtain, tower and ground use the same archer's appropriate arrow supply") {
    Vec3 post{-50.f, -40.f, 4.8f};
    bool tower = false;
    SUBCASE("curtain") {}
    SUBCASE("square tower") { post = {-50.f, -45.f, 7.58f}; tower = true; }
    SUBCASE("round tower") { post = {-50.f, -65.f, 8.44f}; tower = true; }
    SUBCASE("ground") { post = {-55.f, -40.f, 0.f}; }
    auto scenario = DaykanWall(post);
    scenario.regiments[1].pose.position = {-64.f, post.y, 0.f};
    scenario.units[1].pose = scenario.regiments[1].pose;
    auto &bowman = scenario.units.front();
    bowman.archer = true;
    bowman.ranged_weapon = RangedWeapon::Bow;
    bowman.ammunition = 2;
    bowman.weapon.range = 24.f;
    bowman.weapon.cooldown_ticks = 8;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &archer = *FindUnit(world, {1});
    FlatNavigationService nav;
    unsigned launched = 0;
    for (unsigned tick = 0; tick < 40; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        launched += Launched(world, {1}, {2}, true);
    }
    if (tower) {
        CHECK(launched > 2);
        CHECK(archer.ammunition_remaining == 2);
        archer.ammunition_remaining = 0;
        REQUIRE(HasProjectileAmmunition(world, archer));
        archer.pose.position = {-50.f, -40.f, 4.8f};
        CHECK_FALSE(HasProjectileAmmunition(world, archer));
        archer.pose.position = {-55.f, -40.f, 0.f};
        CHECK_FALSE(HasProjectileAmmunition(world, archer));
        archer.pose.position = post;
    } else {
        CHECK(launched == 2);
        CHECK(archer.ammunition_remaining == 0);
    }
    CHECK(Restore(Capture(world)));
}

TEST_CASE("fortress.Daykan a legacy wall bow starts with a finite quiver in new worlds and restored battles") {
    auto scenario = DaykanWall({-50.f, -40.f, 4.8f});
    scenario.regiments[1].pose.position = {-64.f, -40.f, 0.f};
    scenario.units[1].pose = scenario.regiments[1].pose;
    auto &bowman = scenario.units.front();
    bowman.archer = true;
    bowman.ranged_weapon = RangedWeapon::Bow;
    bowman.weapon.range = 24.f;
    bowman.weapon.cooldown_ticks = 8;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto legacy = Capture(created.value);
    legacy.state.scenario.units.front().ammunition = 0;
    legacy.state.units.front().ammunition = 0;
    legacy.state.units.front().ammunition_remaining = 0;
    auto restored = Restore(legacy);
    REQUIRE(restored);
    for (auto *world : {&created.value, &restored.value}) {
        FlatNavigationService nav;
        unsigned launched = 0;
        for (unsigned tick = 0; tick < 120; ++tick) {
            REQUIRE(Step(*world, {}, {}, nav));
            launched += Launched(*world, {1}, {2}, true);
        }
        CHECK(launched == 10);
        CHECK_FALSE(HasProjectileAmmunition(*world, *FindUnit(*world, {1})));
        CHECK(Restore(Capture(*world)));
    }
}

TEST_CASE("fortress.Daykan assault infantry traverses the outer square tower in both directions") {
    bool ascend = true;
    Vec3 center{-50.f, -45.f, 0.f}, wall_axis{0.f, 1.f, 0.f}, outward{-1.f, 0.f, 0.f};
    SUBCASE("western tower") {
        SUBCASE("up from the curtain") {}
        SUBCASE("back down onto the curtain") { ascend = false; }
    }
    SUBCASE("intermediate tower on the north-facing curtain") {
        center = {20.f, 15.f, 0.f};
        wall_axis = {1.f, 0.f, 0.f};
        outward = {0.f, 1.f, 0.f};
        SUBCASE("up from the curtain") {}
        SUBCASE("back down onto the curtain") { ascend = false; }
    }
    const Vec3 roof = center + outward * 1.56f + Vec3{0.f, 0.f, 7.58f};
    const Vec3 walk = center + wall_axis * 5.f + Vec3{0.f, 0.f, 4.8f};
    const Vec3 start = ascend ? walk : roof;
    const Vec3 target = ascend ? roof : walk;
    auto scenario = DaykanWall(target);
    scenario.units.front().speed = 0.f;
    auto file = scenario.units.back();
    file.id = {3};
    file.speed = 0.f;
    file.pose.position = center + wall_axis * (ascend ? 1.15f : 2.43f) + Vec3{0.f, 0.f, ascend ? 7.58f : 4.8f};
    scenario.units.push_back(file);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    FindUnit(world, {2})->pose.position = start;
    REQUIRE(CanStandOnFortressDeck(world, start));
    REQUIRE(CanStandOnFortressDeck(world, target));
    CHECK_FALSE(FortressMeleePath(world, start, target));
    CHECK_FALSE(FortressAllowsShot(world, center + outward * 6.f, center - outward * 6.f));
    FlatNavigationService nav;
    bool attacks = false, crossed_lip = false, through_solid_crown = false;
    for (unsigned tick = 0; tick < 100 && !attacks; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        const auto point = FindUnit(world, {2})->pose.position;
        const float side = std::abs(Dot(point - center, wall_axis));
        // The FortTowerStraight mesh has a solid upper stone course and paving.
        // At that height the ladder must still be outside its 5.86 m projecting crown.
        through_solid_crown |= point.z > 7.24f && point.z < 7.57f && side < 2.93f;
        if (!crossed_lip && point.z > 8.60f && side > 2.38f && side < 2.93f) {
            crossed_lip = true;
            auto saved = Restore(Capture(world));
            REQUIRE(saved);
            world = std::move(saved.value);
        }
        attacks = Launched(world, {2}, {1}, false);
    }
    const auto &attacker = *FindUnit(world, {2});
    CAPTURE(attacker.pose.position.x);
    CAPTURE(attacker.pose.position.y);
    CAPTURE(attacker.pose.position.z);
    CHECK(attacker.pose.position.z == doctest::Approx(target.z));
    CHECK(attacks);
    CHECK(crossed_lip);
    CHECK_FALSE(through_solid_crown);
}

TEST_CASE("fortress.Daykan a narrow roof ladder admits only one direction") {
    constexpr Vec3 roof{-51.56f, -45.f, 7.58f};
    constexpr Vec3 curtain{-50.f, -35.f, 4.8f};
    bool ascent_first = true;
    SUBCASE("from the curtain first") {}
    SUBCASE("from the roof first") { ascent_first = false; }
    auto scenario = DaykanWall(roof);
    const auto ladders = FortressRoofLadderPaths(*scenario.fortress);
    const auto flight = std::ranges::find_if(ladders, [&](const auto &ladder) {
        return ladder.roof_lip && Distance(ladder.upper, roof) < 3.5f && ladder.lower.y > roof.y;
    });
    REQUIRE(flight != ladders.end());
    scenario.units.front().speed = 0.f;
    auto wall_target = scenario.units.front();
    wall_target.id = {3};
    wall_target.regiment = {4};
    wall_target.pose.position = curtain;
    scenario.units.push_back(wall_target);
    auto wall_post = scenario.regiments.front();
    wall_post.id = wall_target.regiment;
    wall_post.pose = wall_target.pose;
    scenario.regiments.push_back(wall_post);
    auto down = scenario.units[1];
    down.id = {4};
    down.regiment = {ascent_first ? 3u : 2u};
    down.pose.position = flight->upper;
    auto company = scenario.regiments[1];
    company.id = {3};
    company.pose = down.pose;
    scenario.regiments.push_back(company);
    if (!ascent_first)
        scenario.units[1].regiment = {3};
    scenario.units.push_back(down);
    auto created = CreateWorld(scenario, 8513);
    const auto diagnostic = created.diagnostics.empty() ? "" : created.diagnostics.front().message;
    INFO(diagnostic);
    REQUIRE(created);
    auto &world = created.value;
    auto &ascending = *FindUnit(world, {2});
    auto &descending = *FindUnit(world, {4});
    ascending.pose.position = flight->lower;
    descending.pose.position = flight->upper;
    const auto attack = [&](RegimentId regiment, UnitId target) {
        auto &owner = *FindRegiment(world, regiment);
        owner.order = Order{.id = {world.next_order_id++}, .recipient = owner.id, .type = OrderType::MeleeAssault,
            .priority = PlayerOrderPriority, .target_unit = target, .status = OrderStatus::Active,
            .player_direct = true};
    };
    attack(ascending.regiment, {1});
    attack(descending.regiment, {3});
    AdvanceCourtyardAssault(world, .05f, nullptr);
    const bool climbs = ascending.pose.position.z > flight->lower.z;
    const bool descends = descending.pose.position.z > flight->upper.z;
    CHECK(climbs != descends);
}

TEST_CASE("fortress.Daykan a straight tower ladder reaches a clear shoulder beside its occupied exit") {
    constexpr Vec3 roof{-49.f, -65.f, 8.44f};
    auto scenario = DaykanWall(roof);
    auto blocker = scenario.units.back();
    blocker.id = {3};
    scenario.units.push_back(blocker);
    scenario.units.front().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    const auto ladders = FortressRoofLadderPaths(*scenario.fortress);
    const auto flight = std::ranges::find_if(ladders, [&](const auto &ladder) {
        return !ladder.roof_lip && Distance(ladder.upper, roof) < 2.f &&
            FortressDeckMeleePath(world, ladder.lower, ladder.lower);
    });
    REQUIRE(flight != ladders.end());
    auto &climber = *FindUnit(world, {2});
    auto &controlled = *FindUnit(world, {3});
    climber.pose.position = flight->lower;
    controlled.pose.position = flight->upper;
    controlled.control = ControlMode::PlayerControlled;
    world.controlled = controlled.id;
    CHECK_FALSE(FortressLadderDestination(world, controlled.id, false));
    for (; world.tick < 80 && climber.pose.position.z != flight->upper.z; ++world.tick)
        AdvanceCourtyardAssault(world, .05f, nullptr);
    CHECK(climber.pose.position.z == doctest::Approx(flight->upper.z));
    CHECK(FortressDeckMeleePath(world, climber.pose.position, flight->upper));
    CHECK(climber.pose.position != flight->upper);
    CHECK(controlled.pose.position == flight->upper);
}

TEST_CASE("fortress.Daykan an obstructed climber is observed before being returned to a safe deck") {
    constexpr Vec3 roof{-51.56f, -45.f, 7.58f};
    auto scenario = DaykanWall(roof);
    const auto ladders = FortressRoofLadderPaths(*scenario.fortress);
    const auto flight = std::ranges::find_if(ladders, [&](const auto &ladder) {
        return ladder.roof_lip && Distance(ladder.upper, roof) < 3.5f && ladder.lower.y > roof.y;
    });
    REQUIRE(flight != ladders.end());
    scenario.units.front().speed = 0.f;
    auto blocking_player = scenario.units.back();
    blocking_player.id = {3};
    scenario.units.push_back(blocking_player);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    const auto rail = flight->roof_lip->front() - flight->lower;
    const auto trapped = flight->lower + rail * .36f;
    const auto blocker = flight->lower + rail * .46f;
    FindUnit(world, {2})->pose.position = trapped;
    FindUnit(world, {3})->pose.position = blocker;
    FindUnit(world, {3})->control = ControlMode::PlayerControlled;
    world.controlled = {3};

    for (; world.tick < 40; ++world.tick)
        AdvanceCourtyardAssault(world, .05f, nullptr);
    CHECK(SiegeClimbJamsDebug(world).empty());
    AdvanceCourtyardAssault(world, .05f, nullptr);
    const auto jams = SiegeClimbJamsDebug(world);
    REQUIRE(jams.size() == 1);
    CHECK(jams[0].unit == UnitId{2});
    CHECK(jams[0].stalled_ticks == 40);
    CHECK(jams[0].going_up);
    CHECK(FindUnit(world, {2})->pose.position == trapped);

    const test::TempDir temp;
    const auto path = temp.path / "stalled-climber.json";
    const auto saved = io::SaveSnapshot(path, Capture(world));
    const auto diagnostic = saved.diagnostics.empty() ? "" : saved.diagnostics.front().message;
    INFO(diagnostic);
    REQUIRE(saved);
    auto loaded = io::LoadSnapshot(path);
    REQUIRE(loaded);
    auto &restored = loaded.value.state;
    CHECK(StateHash(restored) == StateHash(world));
    for (; world.tick < 80; ++world.tick) {
        restored.tick = world.tick;
        AdvanceCourtyardAssault(world, .05f, nullptr);
        AdvanceCourtyardAssault(restored, .05f, nullptr);
    }
    CHECK(FindUnit(world, {2})->pose.position == trapped);
    restored.tick = world.tick;
    AdvanceCourtyardAssault(world, .05f, nullptr);
    AdvanceCourtyardAssault(restored, .05f, nullptr);
    const auto cleared = FindUnit(world, {2})->pose.position;
    CHECK(cleared.z == doctest::Approx(flight->lower.z));
    CHECK(FortressDeckMeleePath(world, cleared, flight->lower));
    CHECK(FindUnit(world, {3})->pose.position == blocker);
    CHECK(SiegeClimbJamsDebug(world).empty());
    CHECK(StateHash(restored) == StateHash(world));
}

TEST_CASE("fortress.Daykan restores a climber saved on the former square tower route") {
    auto scenario = DaykanWall({-51.56f, -45.f, 7.58f});
    scenario.units.front().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    const Vec3 old_lower{-50.f, -42.57f, 4.8f}, old_upper{-50.f, -43.85f, 7.58f};
    float climb = .25f;
    SUBCASE("near the lower opening") {}
    SUBCASE("in the upper masonry") { climb = .75f; }
    const auto trapped = old_lower + (old_upper - old_lower) * climb;
    FindUnit(created.value, {2})->pose.position = trapped;
    auto restored = Restore(Capture(created.value));
    REQUIRE(restored);
    auto &world = restored.value;
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    const auto moved = FindUnit(world, {2})->pose.position - trapped;
    const float transverse = std::hypot(moved.x, moved.y);
    CHECK(transverse > .1f);
    CHECK(transverse <= 1.5f);
    bool attacks = false;
    for (unsigned tick = 0; tick < 90 && !attacks; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        attacks = Launched(world, {2}, {1}, false);
    }
    CHECK(attacks);
}

TEST_CASE("fortress.Daykan clearing a gatehouse opens its own lower gate without damaging the tower") {
    auto terrain = MarchTerrain::EasternDaykan;
    Vec3 roof{-50.f, -20.f, 7.75f}, outside{-54.f, -20.f, 0.f}, inside{-45.f, -20.f, 0.f};
    SUBCASE("western outer gate") {}
    SUBCASE("northern outer gate") {
        roof = {-30.f, 65.f, 7.75f};
        outside = {-30.f, 69.f, 0.f};
        inside = {-30.f, 60.f, 0.f};
    }
    SUBCASE("inner gate") {
        roof = {-5.f, -20.f, 7.75f};
        outside = {-9.f, -20.f, 0.f};
        inside = {-.8f, -20.f, 0.f};
    }
    SUBCASE("square gatehouse on the antique fortress") {
        terrain = MarchTerrain::AntiqueFortress;
        const auto fort = MarchFortressLayout({360, 260}, terrain);
        roof = {fort.center.x - fort.half_width, fort.center.y, MarchFortressGateWalkHeight(fort)};
        outside = {roof.x - 4.f, roof.y, 0.f};
        inside = {roof.x + 4.f, roof.y, 0.f};
    }
    auto scenario = DaykanWall(roof + Vec3{.7f, -.7f, 0.f}, terrain);
    scenario.units.front().speed = 0.f;
    scenario.units.back().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    const auto gate = SiegeSegmentAt(world, roof);
    REQUIRE(gate);
    REQUIRE(CanStandOnFortressDeck(world, roof));
    const auto navigable = [&] {
        const GridNavigationService nav(world.scenario.obstacles, .5f, 721, 521, {-180.f, -130.f, 0.f});
        return nav.CanTraverse({outside, 0.f}, {inside, 0.f}, {.5f, .5f});
    };
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = roof;
    FlatNavigationService nav;
    for (unsigned tick = 0; tick < 50 && SiegeSegmentIntact(world, gate); ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(SiegeSegmentIntact(world, gate));
    CHECK_FALSE(navigable());

    auto &defender = *FindUnit(world, {1});
    defender.alive = false;
    defender.health = 0.f;
    defender.control = ControlMode::Dead;
    FindRegiment(world, {1})->units.clear();
    for (unsigned tick = 0; tick < 50 && SiegeSegmentIntact(world, gate); ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(SiegeSegmentIntact(world, gate));
    CHECK(navigable());
    CHECK(CanStandOnFortressDeck(world, roof));
    for (uint32_t other = 1; other <= world.siege_segments.size(); ++other)
        if (other != gate && world.scenario.siege_segments[other - 1].kind != SiegeSegmentKind::Wall)
            CHECK(SiegeSegmentIntact(world, other));
    CHECK(std::ranges::any_of(world.events, [&](const auto &event) {
        return event.source == attacker.id && event.siege_segment == gate && event.kind == EventKind::SiegeGateOpened;
    }));
    CHECK(std::ranges::none_of(world.events, [](const auto &event) {
        return event.kind == EventKind::SiegeDamaged || event.kind == EventKind::SiegeBreached;
    }));
    CHECK(Restore(Capture(world)));
}

TEST_CASE("fortress.Daykan a visit leaves an undefended gate closed until attackers secure the roof") {
    auto created = CreateWorld(DaykanWall({-78.f, -20.f, 0.f}), 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &visitor = *FindUnit(world, {2});
    visitor.pose.position = {-50.f, -20.f, 7.75f};
    visitor.speed = 0.f;
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    const auto gate = FortressOuterGateSegment(world);
    CHECK(SiegeSegmentIntact(world, gate));
    visitor.pose.position = {-55.f, -20.f, 0.f};
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(SiegeSegmentIntact(world, gate));
    visitor.pose.position = {-50.f, -25.f, 4.8f};
    visitor.speed = 4.f;
    for (unsigned tick = 0; tick < 140 && SiegeSegmentIntact(world, gate); ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(SiegeSegmentIntact(world, gate));
    CHECK(visitor.pose.position.z == doctest::Approx(7.75f));
}

TEST_CASE("fortress.Daykan the second gatehouse guard fights on the next tower and then descends") {
    auto scenario = DaykanWall({-49.4f, -45.f, 7.58f});
    scenario.units.front().speed = 0.f;
    scenario.units.front().health = 2.f;
    scenario.units.back().weapon.damage = 10.f;
    auto reinforcement = scenario.units.back();
    reinforcement.id = {3};
    scenario.units.push_back(reinforcement);
    auto reserve = scenario.units.front();
    reserve.id = {4};
    reserve.pose.position = {-28.f, -35.f, 0.f};
    reserve.health = 100.f;
    reserve.regiment = {3};
    auto ground_post = scenario.regiments.front();
    ground_post.id = reserve.regiment;
    ground_post.wall_detachment = false;
    ground_post.pose = reserve.pose;
    scenario.regiments.push_back(ground_post);
    scenario.units.push_back(reserve);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    const auto gate = FortressOuterGateSegment(world);
    const auto roof = FortressGatehouseRoof(world, gate);
    REQUIRE(roof);
    const auto posts = GatehouseGuardPosts(world, gate, *roof);
    auto &guard = *FindUnit(world, {2});
    guard.pose.position = guard.slot.position = posts[0];
    auto &attacker = *FindUnit(world, {3});
    attacker.pose.position = attacker.slot.position = posts[1];
    FlatNavigationService nav;
    bool attacked = false;
    for (unsigned tick = 0; tick < 540 && (!attacked || attacker.pose.position.z > 0.f); ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        attacked |= Launched(world, attacker.id, {1}, false);
    }
    CAPTURE(attacker.pose.position.x);
    CAPTURE(attacker.pose.position.y);
    CAPTURE(attacker.pose.position.z);
    CAPTURE(attacker.fortress_descending);
    CHECK_FALSE(SiegeSegmentIntact(world, gate));
    CHECK(attacked);
    CHECK_FALSE(FindUnit(world, {1})->alive);
    CHECK(attacker.pose.position.z == doctest::Approx(0.f));
    CHECK(InDaykanOuterCurtain(*world.scenario.fortress, attacker.pose.position));
    CHECK(guard.pose.position == posts[0]);
}

TEST_CASE("fortress.Daykan a storming file reaches the gatehouse with defenders still in the ward") {
    auto scenario = DaykanWall({-36.f, -35.f, 0.f});
    scenario.units.front().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = {-50.f, -25.f, 4.8f};
    const auto gate = FortressOuterGateSegment(world);
    FlatNavigationService nav;
    for (unsigned tick = 0; tick < 140 && SiegeSegmentIntact(world, gate); ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(SiegeSegmentIntact(world, gate));
    CHECK(attacker.pose.position.z == doctest::Approx(7.75f));
}

TEST_CASE("fortress.Daykan a storming file bypasses a gatehouse with all guard posts reserved") {
    auto scenario = DaykanWall({-78.f, -20.f, 0.f});
    scenario.units.front().speed = 0.f;
    for (unsigned i = 0; i < FortressGateGuardCount; ++i) {
        auto guard = scenario.units.back();
        guard.id = {scenario.units.size() + 1};
        guard.speed = 0.f;
        scenario.units.push_back(guard);
    }
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    const auto gate = FortressOuterGateSegment(world);
    const auto roof = FortressGatehouseRoof(world, gate);
    REQUIRE(roof);
    const auto posts = GatehouseGuardPosts(world, gate, *roof);
    for (unsigned i = 0; i < FortressGateGuardCount; ++i)
        FindUnit(world, {i + 3})->pose.position = posts[i * 2];
    AdvanceFortressGateCapture(world);
    for (unsigned i = 0; i < FortressGateGuardCount; ++i)
        REQUIRE(HasReservedGateGuardPost(world, *FindUnit(world, {i + 3})));

    auto &attacker = *FindUnit(world, {2});
    const Vec3 start{-50.f, -25.5f, 4.8f};
    attacker.pose.position = start;
    for (unsigned tick = 0; tick < 30; ++tick) {
        AdvanceCourtyardAssault(world, .05f, nullptr);
        REQUIRE(attacker.pose.position.z <= start.z);
    }
    CHECK(attacker.pose.position.y < start.y);
    CHECK(SiegeSegmentIntact(world, gate));
}

TEST_CASE("fortress.Daykan four storming figures stay to guard a captured roof") {
    auto scenario = DaykanWall({-78.f, -20.f, 0.f});
    scenario.units.front().speed = 0.f;
    for (unsigned i = 0; i < 4; ++i) {
        auto attacker = scenario.units.back();
        attacker.id = {scenario.units.size() + 1};
        scenario.units.push_back(attacker);
    }
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    constexpr std::array<Vec3, 5> roof_positions{{
        {-49.f, -21.f, 7.75f}, {-51.f, -21.f, 7.75f}, {-49.f, -19.f, 7.75f},
        {-51.8f, -19.8f, 7.75f}, {-51.15f, -19.057f, 7.75f},
    }};
    const auto gate = FortressOuterGateSegment(world);
    FlatNavigationService nav;
    // The highest IDs arrive first. The newcomer reaches the center before the
    // gate opens, where a nearest-post selection could displace an early arrival.
    for (size_t i = 0; i < roof_positions.size(); ++i) {
        FindUnit(world, {6 - i})->pose.position = roof_positions[i];
        REQUIRE(Step(world, {}, {}, nav));
        if (i == 3) {
            auto saved = Restore(Capture(world));
            REQUIRE(saved);
            world = std::move(saved.value);
            auto formation = FindRegiment(world, {2})->formation;
            formation.columns = 2;
            REQUIRE(ReformRegiment(world, {2}, formation) == Status::Ok);
        }
    }
    for (unsigned tick = 0; tick < 140; ++tick)
        REQUIRE(Step(world, {}, {}, nav));

    CHECK_FALSE(SiegeSegmentIntact(world, gate));
    REQUIRE(Restore(Capture(world)));
    unsigned roof_guards = 0;
    for (size_t i = 0; i < roof_positions.size(); ++i) {
        const auto point = FindUnit(world, {i + 2})->pose.position;
        if (std::abs(point.z - 7.75f) <= .02f) {
            CHECK(std::abs(point.x + 50.f) > .6f);
            CHECK(i != 0);
            ++roof_guards;
        }
    }
    CHECK(roof_guards == 4);

    const auto *survivor = FindUnit(world, {4});
    const auto post = survivor->slot;
    auto &casualty = *FindUnit(world, {6});
    casualty.alive = false;
    casualty.health = 0.f;
    casualty.control = ControlMode::Dead;
    auto &company = *FindRegiment(world, {2});
    std::erase(company.units, casualty.id);
    REQUIRE(ReformRegiment(world, company.id, company.formation) == Status::Ok);
    auto &relief = *FindUnit(world, {2});
    relief.pose.position = {-50.f, -20.f, 7.75f};
    for (unsigned tick = 0; tick < 50; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(SiegeSegmentIntact(world, gate));
    CHECK(survivor->slot.position == post.position);
    CHECK(relief.pose.position.z == doctest::Approx(7.75f));
    CHECK(std::abs(relief.pose.position.x + 50.f) > .6f);
}

TEST_CASE("fortress.Daykan a captured gate closes on loss of its guard after the doorway clears") {
    auto scenario = DaykanWall({-78.f, -20.f, 0.f});
    scenario.units.front().speed = 0.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    Vec3 threshold{-50.f, -20.f, 0.f};
    Vec3 inside{-44.f, -20.f, 0.f};
    SUBCASE("western gate") {}
    SUBCASE("northern gate") {
        threshold = {-30.f, 65.f, 0.f};
        inside = {-30.f, 60.f, 0.f};
    }
    SUBCASE("inner gate after the outer assault") {
        REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), {2}, SiegeGateHits));
        threshold = {-5.f, -20.f, 0.f};
        inside = {-.8f, -20.f, 0.f};
    }
    const auto gate = SiegeSegmentAt(world, threshold);
    REQUIRE(gate);
    REQUIRE(DamageSiegeSegment(world, gate, {2}, 2));
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = threshold + Vec3{0.f, 0.f, 7.75f};
    for (unsigned tick = 0; tick < FortressGateCaptureTicks; ++tick)
        AdvanceFortressGateCapture(world);
    REQUIRE_FALSE(SiegeSegmentIntact(world, gate));
    auto &defender = *FindUnit(world, {1});
    const auto &door = world.scenario.siege_segments[gate - 1].bounds;
    defender.pose.position = threshold;
    auto &company = *FindRegiment(world, {2});
    company.order = Order{.id = {world.next_order_id++}, .recipient = company.id,
                          .type = OrderType::MoveTo, .priority = PlayerOrderPriority,
                          .point = inside, .status = OrderStatus::Active, .player_direct = true};
    AdvanceFortressGateCapture(world);
    CHECK_FALSE(SiegeSegmentIntact(world, gate));
    CHECK(defender.pose.position == threshold);
    defender.pose.position = inside;
    AdvanceFortressGateCapture(world);
    CHECK(SiegeSegmentIntact(world, gate));
    CHECK(std::ranges::count(world.scenario.obstacles, door) == 1);
    CHECK(world.siege_segments[gate - 1].remaining_hits == 3);
    company.order.reset();
    CHECK(Restore(Capture(world)));

    for (unsigned tick = 0; tick < FortressGateCaptureTicks; ++tick)
        AdvanceFortressGateCapture(world);
    REQUIRE_FALSE(SiegeSegmentIntact(world, gate));
    CHECK(std::ranges::count(world.scenario.obstacles, door) == 0);
    CHECK(Restore(Capture(world)));

    company.following_officer = {1};
    AdvanceFortressGateCapture(world);
    REQUIRE(DamageSiegeSegment(world, gate, attacker.id, 3));
    AdvanceFortressGateCapture(world);
    CHECK_FALSE(SiegeSegmentIntact(world, gate));
    CHECK(std::ranges::count(world.scenario.obstacles, door) == 0);
}

TEST_CASE("fortress.Daykan a gate guard uses cover against the citadel") {
    auto scenario = DaykanWall({-78.f, -20.f, 0.f});
    // Keep the fortress geometry and isolate one asymmetric terrain screen.
    std::erase_if(scenario.obstacles, [](const Obstacle &area) { return area.feature != TerrainFeature::Barrier; });
    scenario.obstacles.push_back({-48.5f, -24.f, -48.f, -21.4f, true, TerrainFeature::Forest});
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto &soldier = *FindUnit(world, {2});
    soldier.pose.position = {-50.f, -18.2f, 7.75f};
    const auto &fort = *world.scenario.fortress;
    const auto citadel = MarchFortressTowers(fort)[0] + Vec3{0.f, 0.f, MarchFortressTowerWalkHeight(fort)};
    const auto clear = [&](Vec3 post) {
        return !EvaluateTerrainShot(citadel, post, world.scenario.obstacles).blocked;
    };
    REQUIRE(clear(soldier.pose.position));
    AdvanceFortressGateCapture(world);
    CHECK(soldier.slot.position.y < -20.f);
    CHECK_FALSE(clear(soldier.slot.position));
}

TEST_CASE("fortress.Daykan a reclosed outer gate lets an earlier wave fight at the inner gate") {
    auto created = CreateWorld(DaykanWall({-78.f, -20.f, 0.f}), 8513);
    REQUIRE(created);
    auto &world = created.value;
    const auto outer = FortressOuterGateSegment(world);
    const auto inner = FortressGateSegment(world);
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = {-50.f, -20.f, 7.75f};
    for (unsigned tick = 0; tick < FortressGateCaptureTicks; ++tick)
        AdvanceFortressGateCapture(world);
    REQUIRE_FALSE(SiegeSegmentIntact(world, outer));

    attacker.pose.position = {-9.f, -20.f, 0.f};
    AdvanceFortressGateCapture(world);
    REQUIRE(SiegeSegmentIntact(world, outer));
    CHECK(DamageSiegeSegment(world, inner, attacker.id, 1));
    attacker.pose.position = {-55.f, -20.f, 0.f};
    CHECK_FALSE(DamageSiegeSegment(world, inner, attacker.id, 1));
}

TEST_CASE("fortress.opposing_climbs a suspended climber keeps the flight without raising a physical jam") {
    constexpr Vec3 roof{-51.56f, -45.f, 7.58f};
    auto scenario = DaykanWall(roof);
    scenario.rules.tactical_command = true;
    const auto ladders = FortressRoofLadderPaths(*scenario.fortress);
    const auto flight = std::ranges::find_if(ladders, [&](const auto &ladder) {
        return ladder.roof_lip && Distance(ladder.upper, roof) < 3.5f && ladder.lower.y > roof.y;
    });
    REQUIRE(flight != ladders.end());
    scenario.units.front().speed = 0.f;
    auto made = CreateWorld(scenario, 8513);
    REQUIRE(made);
    auto &world = made.value;
    auto &climber = *FindUnit(world, {2});
    const auto rail = flight->roof_lip->front() - flight->lower;
    climber.pose.position = flight->lower + rail * .36f;
    AdvanceCourtyardAssault(world, .05f, nullptr);
    REQUIRE_FALSE(world.fortress_climbs.empty());
    const auto frozen = climber.pose.position;
    world.magic_effects.push_back({.spell = SpellKind::BookTimeStasis, .expires_tick = 500,
                                  .location = frozen, .time_length_m = 20.f, .time_width_m = 8.f});
    REQUIRE(IsTimeSuspended(world, climber.regiment, climber.id));
    for (; world.tick < 123; ++world.tick)
        AdvanceCourtyardAssault(world, .05f, nullptr);
    CHECK(climber.pose.position == frozen);
    CHECK(SiegeClimbJamsDebug(world).empty());
    REQUIRE_FALSE(world.fortress_climbs.empty());
    CHECK(world.fortress_climbs.front().underway);

    world.magic_effects.clear();
    auto restored = Restore(Capture(world));
    REQUIRE(restored);
    auto &replay = restored.value;
    for (; world.tick < 190 && climber.pose.position.z != flight->upper.z; ++world.tick) {
        replay.tick = world.tick;
        AdvanceCourtyardAssault(world, .05f, nullptr);
        AdvanceCourtyardAssault(replay, .05f, nullptr);
        REQUIRE(StateHash(replay) == StateHash(world));
    }
    CHECK(climber.pose.position.z == doctest::Approx(flight->upper.z));
}
