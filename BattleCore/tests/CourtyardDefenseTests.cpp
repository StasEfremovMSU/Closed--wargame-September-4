#include "TestSupport.h"
#include "battle/Control.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario CourtPenetration(MarchTerrain terrain, Vec3 reserve, Vec3 attacker_anchor) {
    auto scenario = test::Duel();
    constexpr MarchField field{360, 260};
    scenario.fortress = MarchFortressLayout(field, terrain);
    scenario.fortress->defending_team = 0;
    scenario.obstacles = MarchObstacles(terrain, field);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.rules.regiment_tactics = scenario.rules.local_melee = true;
    scenario.regiments[0].pose = {reserve, 0.f};
    scenario.regiments[1].pose = {attacker_anchor, Pi};
    for (size_t i = 0; i < scenario.units.size(); ++i) {
        scenario.regiments[i].formation = {1, .7f, .23f};
        scenario.units[i].pose = scenario.regiments[i].pose;
        scenario.units[i].speed = i ? 0.f : 3.f;
        scenario.units[i].weapon.range = 1.05f;
    }
    return scenario;
}

const Order *ReserveOrder(const World &world) {
    const auto order = std::ranges::find(world.pending_orders, RegimentId{1}, &Order::recipient);
    return order == world.pending_orders.end() ? nullptr : &*order;
}
}

TEST_CASE("fortress.courtyard a rear penetration draws the nearest free Palaepaphos reserve") {
    const auto fort = MarchFortressLayout({360, 260}, MarchTerrain::Palaepaphos);
    const auto reserve = fort.center + Vec3{0.f, -8.f, 0.f};
    const auto invader = reserve + Vec3{8.f, 0.f, 0.f};
    auto scenario = CourtPenetration(MarchTerrain::Palaepaphos, reserve,
                                    reserve + Vec3{fort.half_width + 5.f, 0.f, 0.f});
    auto further = scenario.regiments[0];
    further.id = {3};
    further.pose.position.x -= 8.f;
    scenario.regiments.push_back(further);
    auto further_man = scenario.units[0];
    further_man.id = {3};
    further_man.regiment = further.id;
    further_man.pose = further.pose;
    scenario.units.push_back(further_man);

    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    FindUnit(world, {2})->pose.position = invader;
    SUBCASE("a formation soldier reaches the court") {}
    SUBCASE("a player-controlled soldier reaches the court alone") {
        REQUIRE(AcquireControl(world, {2}) == Status::Ok);
    }
    const GridNavigationService nav(world.scenario.obstacles, .5f, 721, 521, {-180.f, -130.f, 0.f});
    PlanFortressAssault(world, nav);
    REQUIRE(ReserveOrder(world));
    const auto points = SiegePotentialDebug(world, SiegePotentialLayer::Defense);
    CHECK(std::ranges::any_of(points, [&](const auto &point) {
        return point.kind == SiegePotentialKind::Intruder && point.position == invader && point.value == 90.f;
    }));
    CHECK(ReserveOrder(world)->target_unit == UnitId{2});
    CHECK(Distance(ReserveOrder(world)->point, invader) < 2.f);
    CHECK(std::ranges::find(world.pending_orders, further.id, &Order::recipient) == world.pending_orders.end());
}

TEST_CASE("fortress.courtyard reserve infantry moves to intercept a Daykan lower town penetration") {
    const Vec3 reserve{-36.f, -20.f, 0.f}, invader{-27.f, -20.f, 0.f};
    auto scenario = CourtPenetration(MarchTerrain::EasternDaykan, reserve, {-60.f, -20.f, 0.f});
    scenario.regiments[0].formation.columns = 4;
    const auto leading_defender = scenario.units.front();
    for (uint64_t id = 3; id <= 28; ++id) {
        auto defender = leading_defender;
        defender.id = {id};
        scenario.units.push_back(defender);
    }
    auto built = CreateWorld(scenario, 85);
    REQUIRE(built);
    auto &world = built.value;
    auto &intruder = *FindUnit(world, {2});
    intruder.pose.position = invader;
    intruder.slot.position = invader;
    // Keep the attacker in the court while its company anchor stays outside.
    FindRegiment(world, {2})->order = Order{.recipient = {2}, .type = OrderType::Hold,
        .priority = PlayerOrderPriority, .point = {-60.f, -20.f, 0.f}, .status = OrderStatus::Active};
    const GridNavigationService nav(world.scenario.obstacles, .5f, 721, 521, {-180.f, -130.f, 0.f});
    const auto &company = *FindRegiment(world, {1});
    bool reached = false;
    for (unsigned tick = 0; tick < 200 && !reached; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        reached = std::ranges::any_of(company.units, [&](UnitId id) {
            const auto &defender = *FindUnit(world, id);
            return Distance(defender.pose.position, invader) <= defender.weapon.range;
        });
    }
    CHECK(company.pose.position.x > reserve.x + 2.f);
    CHECK(reached);
}

TEST_CASE("fortress.courtyard reserve stays put for ineligible intrusions or when the player directs it") {
    const Vec3 reserve{-36.f, -20.f, 0.f};
    auto scenario = CourtPenetration(MarchTerrain::EasternDaykan, reserve, {62.f, -20.f, 0.f});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto &intruder = *FindUnit(world, {2});
    SUBCASE("exterior intruder") { intruder.pose.position = {-54.f, -20.f, 0.f}; }
    SUBCASE("intruder on a wall deck") { intruder.pose.position = {-50.f, -20.f, 4.8f}; }
    SUBCASE("intruder in the separated citadel") { intruder.pose.position = {3.f, -20.f, 0.f}; }
    SUBCASE("queued player hold") {
        intruder.pose.position = {-27.f, -20.f, 0.f};
        world.pending_orders.push_back(Order{.recipient = {1}, .type = OrderType::Hold,
                                             .priority = PlayerOrderPriority, .point = reserve});
    }
    FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    CHECK(std::ranges::none_of(world.pending_orders, [](const Order &order) {
        return order.recipient == RegimentId{1} && order.type == OrderType::MoveTo;
    }));
}

TEST_CASE("fortress.potential a quiet reserve reinforces a threatened intact curtain from the inside") {
    const auto fort = MarchFortressLayout({360, 260}, MarchTerrain::Palaepaphos);
    const Vec3 reserve = fort.center + Vec3{1.f, -9.f, 0.f};
    const Vec3 enemy = fort.center + Vec3{fort.half_width + 3.f, -9.f, 0.f};
    auto built = CreateWorld(CourtPenetration(MarchTerrain::Palaepaphos, reserve, enemy), 42);
    REQUIRE(built);
    auto &world = built.value;
    const auto points = SiegePotentialDebug(world, SiegePotentialLayer::Defense);
    const auto threat = std::ranges::find(points, SiegePotentialKind::Threat, &SiegePotentialPoint::kind);
    REQUIRE(threat != points.end());
    CHECK(threat->position.x < fort.center.x + fort.half_width);
    CHECK(threat->value > 40.f);
    CHECK(world.pending_orders.empty());
    FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    REQUIRE(ReserveOrder(world));
    CHECK(ReserveOrder(world)->type == OrderType::MoveTo);
    CHECK(Distance(ReserveOrder(world)->point, threat->position) < 4.f);
}

TEST_CASE("fortress.potential an open gate draws an idle reserve even before contact") {
    const auto fort = MarchFortressLayout({360, 260}, MarchTerrain::AntiqueFortress);
    auto built = CreateWorld(CourtPenetration(MarchTerrain::AntiqueFortress, fort.center, {-80.f, 0.f, 0.f}), 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    const auto points = SiegePotentialDebug(world, SiegePotentialLayer::Defense);
    const auto post = std::ranges::find(points, SiegePotentialKind::Gatehouse, &SiegePotentialPoint::kind);
    REQUIRE(post != points.end());
    CHECK(post->position.x > fort.center.x - fort.half_width);
    CHECK(post->value == 100.f);
    CHECK(std::ranges::none_of(points, [&](const auto &p) {
        return p.kind == SiegePotentialKind::Terrain && p.position.x < fort.center.x - fort.half_width &&
            p.value > 0.f;
    }));
    FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    REQUIRE(ReserveOrder(world));
    CHECK(ReserveOrder(world)->point == post->position);
}

TEST_CASE("fortress.potential bounded probes eventually reach a fourth free reserve") {
    struct Screen : NavigationService {
        mutable unsigned calls{};
        PathResult FindPath(const PathRequest &request) const override {
            ++calls;
            if (request.start.position.y < 5.f)
                return {Status::Conflict, {}};
            return {Status::Ok, {{request.goal, request.arrival_yaw.value_or(0.f)}}};
        }
    } nav;
    const auto fort = MarchFortressLayout({360, 260}, MarchTerrain::AntiqueFortress);
    // Beyond 25 m from the breached gate post, all four start at zero
    // defensive pressure. Travel distance then puts the northernmost file last.
    const auto rear = fort.center + Vec3{10.f, 0.f, 0.f};
    auto scenario = CourtPenetration(MarchTerrain::AntiqueFortress, rear, {-80.f, 0.f, 0.f});
    for (uint64_t id = 3; id <= 5; ++id) {
        auto reserve = scenario.regiments.front();
        reserve.id = {id};
        reserve.pose.position.y = float(id - 2) * 2.f;
        scenario.regiments.push_back(reserve);
        auto unit = scenario.units.front();
        unit.id = {id};
        unit.regiment = reserve.id;
        unit.pose = reserve.pose;
        scenario.units.push_back(unit);
    }
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    FindRegiment(world, {2})->order = Order{.recipient = {2}, .type = OrderType::Hold,
        .priority = PlayerOrderPriority, .status = OrderStatus::Active};
    world.tick = 0;
    PlanFortressAssault(world, nav);
    CHECK(nav.calls == 3);
    CHECK(std::ranges::find(world.pending_orders, RegimentId{5}, &Order::recipient) == world.pending_orders.end());
    nav.calls = 0;
    world.tick = 20;
    PlanFortressAssault(world, nav);
    CHECK(nav.calls == 3);
    CHECK(std::ranges::find(world.pending_orders, RegimentId{5}, &Order::recipient) != world.pending_orders.end());
}

TEST_CASE("fortress.potential an emplaced ladder draws an idle reserve to its landing sector") {
    const Vec3 landing{-50.f, -35.f, SiegeTowerBridgeHeightM};
    auto built = CreateWorld(CourtPenetration(MarchTerrain::EasternDaykan, {-34.f, -35.f, 0.f},
                                             {-95.f, -20.f, 0.f}), 42);
    REQUIRE(built);
    auto &world = built.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    SiegeEquipmentState ladder;
    ladder.kind = SiegeEquipmentKind::Ladder;
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.pose.position = landing - Vec3{SiegeExteriorLadderRunM, 0.f, landing.z};
    ladder.outer_landing = landing;
    world.siege_equipment.push_back(ladder);

    const auto points = SiegePotentialDebug(world, SiegePotentialLayer::Defense);
    const auto post = std::ranges::find_if(points, [&](const auto &point) {
        return point.kind == SiegePotentialKind::Threat && point.value >= 90.f &&
            point.position.x > landing.x && std::abs(point.position.y - landing.y) < 1.f;
    });
    REQUIRE(post != points.end());
    const GridNavigationService nav(world.scenario.obstacles, .5f, 721, 521, {-180.f, -130.f, 0.f});
    PlanFortressAssault(world, nav);
    REQUIRE(ReserveOrder(world));
    CAPTURE(post->position.x);
    CAPTURE(post->position.y);
    CAPTURE(ReserveOrder(world)->point.x);
    CAPTURE(ReserveOrder(world)->point.y);
    CHECK(ReserveOrder(world)->point == post->position);
}

TEST_CASE("fortress.courtyard a pending relief assignment already covers an open gate") {
    const auto fort = MarchFortressLayout({360, 260}, MarchTerrain::AntiqueFortress);
    auto scenario = CourtPenetration(MarchTerrain::AntiqueFortress, fort.center, {-80.f, 0.f, 0.f});
    scenario.rules.tactical_command = true;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(DamageSiegeSegment(world, FortressGateSegment(world), {2}, SiegeGateHits));
    FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    REQUIRE(ReserveOrder(world));
    const auto relief = ReserveOrder(world)->id;
    PlanFortressAssault(world, nav);
    CHECK(std::ranges::count(world.pending_orders, RegimentId{1}, &Order::recipient) == 1);
    CHECK(ReserveOrder(world)->id == relief);
}
