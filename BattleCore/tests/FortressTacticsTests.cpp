#include "TestSupport.h"
#include "../src/Fortress.h"
#include "JsonBindings.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Officers.h"
#include "battle/Snapshot.h"
#include "doctest.h"
#include <set>

using namespace battle;

namespace {
void AddCompany(Scenario &scenario, uint64_t id, int team, Vec3 point, bool bows = false) {
    auto company = scenario.regiments.front();
    company.id = {id};
    company.team = team;
    company.pose = {point, team ? 0.f : Pi};
    company.formation.columns = 2;
    company.rally_point = {-100.f, -90.f, 0.f};
    scenario.regiments.push_back(company);
    for (unsigned index = 0; index < 4; ++index) {
        auto unit = scenario.units.front();
        unit.id = {1000 + 10 * id + index};
        unit.regiment = company.id;
        unit.pose = company.pose;
        unit.archer = bows;
        unit.ranged_weapon = bows ? RangedWeapon::Bow : RangedWeapon::None;
        unit.weapon.range = 28.f;
        unit.ammunition = bows ? 10 : 0;
        scenario.units.push_back(unit);
    }
}

Scenario FortressTactics(bool daykan) {
    auto scenario = test::Duel(2);
    const MarchField field{360, 260};
    const auto terrain = daykan ? MarchTerrain::EasternDaykan : MarchTerrain::AntiqueFortress;
    scenario.fortress = MarchFortressLayout(field, terrain);
    scenario.obstacles = MarchObstacles(terrain, field);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.field_bounds = TerrainFieldBounds{field.HalfWidth(), field.HalfHeight()};
    scenario.rules.regiment_tactics = scenario.rules.individual_rout = true;
    scenario.regiments[0].pose = {{-125.f, 90.f, 0.f}, 0.f};
    scenario.regiments[1].pose = {{-125.f, -90.f, 0.f}, 0.f};
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.speed = 3.f;
    }
    return scenario;
}
}

TEST_CASE("fortress.routed Daykan defenders stay in their own enclosure without a rally order") {
    auto scenario = FortressTactics(true);
    AddCompany(scenario, 31, 0, {3.f, -13.f, 0.f});
    AddCompany(scenario, 48, 0, {-35.f, -20.f, 0.f});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    for (auto id : {RegimentId{31}, RegimentId{48}}) {
        auto &company = *FindRegiment(world, id);
        company.panic = true;
        company.morale = 0.f;
    }
    GridNavigationService nav(world.scenario.obstacles, 1.f, 360, 260, {-180.f, -130.f, 0.f});
    UpdateOfficers(world, nav);
    for (auto id : {RegimentId{31}, RegimentId{48}}) {
        const auto &company = *FindRegiment(world, id);
        CHECK(company.rout_to_rally);
        CHECK(company.panic);
        CHECK_FALSE(company.order.has_value());
        REQUIRE_FALSE(company.route.empty());
        const auto goal = company.route.back().position;
        CHECK(InDaykanOuterCurtain(*world.scenario.fortress, goal, 0.f));
        const auto local = goal - world.scenario.fortress->center;
        const bool inner = std::abs(local.x) < world.scenario.fortress->half_width &&
                           std::abs(local.y) < world.scenario.fortress->half_height;
        CHECK(inner == (id.value == 31));
    }
}

TEST_CASE("fortress.an active rally keeps the previous assembly point") {
    auto scenario = FortressTactics(true);
    AddCompany(scenario, 31, 0, {3.f, -13.f, 0.f});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto &company = *FindRegiment(world, {31});
    company.panic = company.individual_routing = true;
    company.morale = 0.f;
    const Vec3 ordered_point{3.f, -9.f, 0.f};
    company.rally_point = ordered_point;
    Order rally;
    rally.recipient = company.id;
    rally.type = OrderType::Rally;
    rally.status = OrderStatus::Active;
    rally.player_direct = true;
    rally.point = ordered_point;
    company.order = rally;

    const GridNavigationService nav(world.scenario.obstacles, 1.f, 360, 260, {-180.f, -130.f, 0.f});
    UpdateOfficers(world, nav);
    CHECK(company.rally_point == ordered_point);
    REQUIRE_FALSE(company.route.empty());
    CHECK(company.route.back().position == ordered_point);
}

TEST_CASE("fortress.Daykan passage staging preflights a reachable post with bounded work") {
    class StagingNavigation final : public NavigationService {
    public:
        mutable std::vector<Vec3> goals;
        mutable unsigned edges{};

        PathResult FindPath(const PathRequest &request) const override {
            goals.push_back(request.goal);
            const Pose destination{request.goal, request.arrival_yaw.value_or(request.start.yaw)};
            for (unsigned attempt = 0; attempt < 10000; ++attempt) {
                if (request.segment_clear && !request.segment_clear(request.start, destination))
                    break;
                ++edges;
            }
            return {Status::NoPath, {}};
        }
    };

    auto built = CreateWorld(FortressTactics(true), 42);
    REQUIRE(built);
    auto &world = built.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    const auto &attacker = *FindRegiment(world, {2});
    const auto gate = FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, gate, attacker.units.front(), 100));
    const auto staging_order = [&](const Order &order) {
        return order.recipient == attacker.id && order.type == OrderType::MoveTo;
    };

    StagingNavigation nav;
    world.scenario.obstacles.push_back({-175.f, -62.f, -53.f, -61.f});
    world.tick = 20;
    PlanFortressAssault(world, nav);
    REQUIRE(nav.goals.size() == 1);
    CHECK(nav.edges > 0);
    CHECK(nav.edges <= 2048);
    CHECK(std::ranges::none_of(world.pending_orders, staging_order));

    const auto blocked_post = nav.goals.front();
    nav.goals.clear();
    world.scenario.obstacles.pop_back();
    world.tick = 30;
    PlanFortressAssault(world, nav);
    CHECK(nav.goals.empty());
    const auto order = std::ranges::find_if(world.pending_orders, staging_order);
    REQUIRE(order != world.pending_orders.end());
    CHECK(order->point != blocked_post);
}

TEST_CASE("fortress.deploying a ladder commits distinct infantry waves") {
    auto scenario = FortressTactics(false);
    const auto gate = scenario.fortress->center.x - scenario.fortress->half_width;
    for (unsigned index = 0; index < 6; ++index)
        AddCompany(scenario, 11 + 3 * index, 1, {gate - 20.f, -16.f + 6.f * float(index), 0.f});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto ladder = std::ranges::find(world.siege_equipment, SiegeEquipmentKind::Ladder, &SiegeEquipmentState::kind);
    REQUIRE(ladder != world.siege_equipment.end());
    const auto wall = std::ranges::find(world.scenario.siege_segments, SiegeSegmentKind::Wall, &SiegeSegmentSpec::kind);
    REQUIRE(wall != world.scenario.siege_segments.end());
    ladder->siege_segment = uint32_t(wall - world.scenario.siege_segments.begin() + 1);
    ladder->pose = {{gate - 3.f, -8.f, 0.f}, 0.f};
    ladder->phase = SiegeEquipmentPhase::Emplaced;
    FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    std::set<Tick> waves;
    for (const auto &regiment : world.regiments)
        if (regiment.id.value >= 11 && regiment.siege_assault_release)
            waves.insert(*regiment.siege_assault_release);
    CHECK(waves.size() == 3);
    CHECK(std::ranges::any_of(world.pending_orders, [&](const Order &order) {
        return order.recipient.value >= 11 && order.pace == MovementPace::Run;
    }));
    CHECK(std::ranges::none_of(world.pending_orders, [&](const Order &order) {
        const auto *regiment = FindRegiment(world, order.recipient);
        return order.pace == MovementPace::Run && regiment && regiment->siege_assault_release &&
            *regiment->siege_assault_release > world.tick;
    }));
}

TEST_CASE("fortress.a parked ladder draws a reachable company while manual orders retain control") {
    auto scenario = FortressTactics(false);
    const auto &fort = *scenario.fortress;
    const float west = fort.center.x - fort.half_width;
    const RegimentId autonomous{11}, manual{21};
    AddCompany(scenario, autonomous.value, 1, {west - 58.f, -4.f, 0.f});
    AddCompany(scenario, manual.value, 1, {west - 58.f, -16.f, 0.f});
    const auto manual_goal = Vec3{west - 65.f, -16.f, 0.f};
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    const auto start = FindRegiment(world, autonomous)->pose.position;
    world.siege_equipment.clear();
    auto &ladder = world.siege_equipment.emplace_back();
    ladder.kind = SiegeEquipmentKind::Ladder;
    ladder.pose = {{west - 20.f, -10.f, 0.f}, 0.f};
    REQUIRE(SubmitOrder(world, Order{.recipient = manual, .type = OrderType::MoveTo,
                                    .priority = PlayerOrderPriority, .point = manual_goal,
                                    .player_direct = true}) == Status::Ok);
    world.tick = 21;

    bool reachable = true;
    SUBCASE("the detour is outside the battlefield") {
        reachable = false;
        world.scenario.obstacles.push_back({west - 40.f, -130.f, west - 39.f, 130.f});
    }

    const FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    const auto is_pickup_approach = [&](const Order &order) {
        return order.recipient == autonomous && order.type == OrderType::MoveTo &&
            order.point.x < ladder.pose.position.x && Distance(order.point, ladder.pose.position) < 10.f;
    };
    const auto approach = std::ranges::find_if(world.pending_orders, is_pickup_approach);
    CHECK((approach != world.pending_orders.end()) == reachable);
    if (approach != world.pending_orders.end())
        CHECK(Distance(approach->point, ladder.pose.position) < Distance(start, ladder.pose.position));
    REQUIRE(std::ranges::count(world.pending_orders, manual, &Order::recipient) == 1);
    CHECK(std::ranges::find(world.pending_orders, manual, &Order::recipient)->point == manual_goal);
    CHECK(ladder.phase == SiegeEquipmentPhase::Parked);
}

TEST_CASE("fortress.a wide Daykan breach distributes its staging orders across both halves") {
    auto scenario = FortressTactics(true);
    const auto &fort = *scenario.fortress;
    const float west = fort.center.x - fort.half_width;
    const float sample = fort.center.y - 10.f;
    const RegimentId south{11}, north{21};
    AddCompany(scenario, south.value, 1, {west - 36.f, sample - 4.f, 0.f});
    AddCompany(scenario, north.value, 1, {west - 36.f, sample + 4.f, 0.f});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    const auto wall = SiegeSegmentAt(world, {west, sample, fort.walk_height});
    REQUIRE(wall);
    REQUIRE(world.scenario.siege_segments[wall - 1].kind == SiegeSegmentKind::Wall);
    REQUIRE(DamageSiegeSegment(world, wall, FindRegiment(world, south)->units.front(), 100));
    const auto center = SiegeSegmentAimPoint(world, wall);
    auto &opening = world.scenario.siege_segments[wall - 1].bounds;
    opening.min_y = center.y - 3.f;
    opening.max_y = center.y + 3.f;
    // Isolate the open approach from the town's houses.
    world.scenario.obstacles.clear();
    for (const auto id : {north, south})
        FindRegiment(world, id)->siege_assault_release = 0;
    world.tick = 20;

    const FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    const auto lower = std::ranges::find(world.pending_orders, south, &Order::recipient);
    const auto upper = std::ranges::find(world.pending_orders, north, &Order::recipient);
    REQUIRE(lower != world.pending_orders.end());
    REQUIRE(upper != world.pending_orders.end());
    CHECK(lower->type == OrderType::MoveTo);
    CHECK(upper->type == OrderType::MoveTo);
    CHECK(lower->point.y < center.y);
    CHECK(upper->point.y > center.y);
    CHECK(lower->point.x > FindRegiment(world, south)->pose.position.x);
    CHECK(upper->point.x > FindRegiment(world, north)->pose.position.x);
}

TEST_CASE("fortress.infantry approaches the only ladder around an exterior corner") {
    auto scenario = FortressTactics(false);
    const auto &fort = *scenario.fortress;
    const auto west = fort.center.x - fort.half_width;
    const RegimentId company_id{11};
    AddCompany(scenario, company_id.value, 1, {fort.center.x, fort.center.y + fort.half_height + 12.f, 0.f});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto &ladder = world.siege_equipment.emplace_back();
    ladder.kind = SiegeEquipmentKind::Ladder;
    const auto wall = std::ranges::find(world.scenario.siege_segments, SiegeSegmentKind::Wall, &SiegeSegmentSpec::kind);
    REQUIRE(wall != world.scenario.siege_segments.end());
    ladder.siege_segment = uint32_t(wall - world.scenario.siege_segments.begin() + 1);
    ladder.pose = {{west - 3.f, -8.f, 0.f}, 0.f};
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    const GridNavigationService nav(world.scenario.obstacles, 1.f, 361, 261, {-180.f, -130.f, 0.f});
    PlanFortressAssault(world, nav);
    const auto order = std::ranges::find(world.pending_orders, company_id, &Order::recipient);
    REQUIRE(order != world.pending_orders.end());
    CHECK(order->type == OrderType::MoveTo);
    CHECK(order->pace == MovementPace::Run);
    CHECK(order->point.x < ladder.pose.position.x);
}

TEST_CASE("fortress.assault waves use a free ladder when the closer ladder already has a company") {
    auto scenario = FortressTactics(false);
    const auto &fort = *scenario.fortress;
    const float west = fort.center.x - fort.half_width;
    const RegimentId leader{11}, following{22};
    AddCompany(scenario, leader.value, 1, {west - 17.f, -7.f, 0.f});
    AddCompany(scenario, following.value, 1, {west - 20.f, -8.f, 0.f});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    world.siege_equipment.clear();
    for (const float y : {-7.f, -15.f}) {
        auto &ladder = world.siege_equipment.emplace_back();
        ladder.kind = SiegeEquipmentKind::Ladder;
        ladder.phase = SiegeEquipmentPhase::Emplaced;
        ladder.pose = {{west - 3.f, y, 0.f}, 0.f};
        ladder.siege_segment = SiegeSegmentAt(world, {west, y, fort.walk_height});
        REQUIRE(SiegeSegmentIntact(world, ladder.siege_segment));
    }
    auto &front = *FindRegiment(world, leader);
    front.siege_assault_release = 0;
    FindRegiment(world, following)->siege_assault_release = 0;
    world.tick = 100;
    const Vec3 reserved = {west - 7.f, -7.f, 0.f};
    front.order = Order{.recipient = leader, .type = OrderType::MoveTo, .priority = SiegeAssaultPriority,
        .point = reserved, .status = OrderStatus::Active, .pace = MovementPace::Run, .facing = 0.f};
    SUBCASE("the lead company is still on its way") {}
    SUBCASE("the lead company is already waiting to board") {
        front.order->status = OrderStatus::Completed;
        front.pose.position = reserved;
        for (const auto id : front.units)
            FindUnit(world, id)->pose.position = reserved;
    }

    const GridNavigationService nav(world.scenario.obstacles, 1.f, 361, 261, {-180.f, -130.f, 0.f});
    PlanFortressAssault(world, nav);
    const auto order = std::ranges::find(world.pending_orders, following, &Order::recipient);
    REQUIRE(order != world.pending_orders.end());
    CHECK(order->type == OrderType::MoveTo);
    CHECK(order->pace == MovementPace::Run);
    CHECK(order->point.y < -12.f);
    CHECK(front.order->point == reserved);
    CHECK(std::ranges::find(world.pending_orders, leader, &Order::recipient) == world.pending_orders.end());
}

TEST_CASE("fortress.a_company_at_a_generic_tower_post_can_move_to_an_open_ladder") {
    auto scenario = FortressTactics(true);
    const auto &fort = *scenario.fortress;
    const float scale = fort.wall_half_thickness / .8f;
    const float west = -50.f * scale;
    const RegimentId company_id{11};
    const Vec3 old_post{west - 8.f, -28.f * scale, 0.f};
    AddCompany(scenario, company_id.value, 1, old_post);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto &company = *FindRegiment(world, company_id);
    company.siege_assault_release = 0;
    company.order = Order{.recipient = company_id, .type = OrderType::MoveTo, .priority = SiegeAssaultPriority,
        .point = old_post, .status = OrderStatus::Completed, .pace = MovementPace::Run, .facing = 0.f};
    auto &tower = world.siege_towers.emplace_back();
    tower.phase = SiegeTowerPhase::Deployed;
    tower.pose = {{west - 2.f, old_post.y, 0.f}, 0.f};
    tower.remaining_hits = 10;
    auto &ladder = world.siege_equipment.emplace_back();
    ladder.kind = SiegeEquipmentKind::Ladder;
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.pose = {{west - 3.f, -36.f * scale, 0.f}, 0.f};
    ladder.outer_landing = Vec3{west, ladder.pose.position.y, fort.walk_height};
    world.tick = 100;

    const GridNavigationService nav(world.scenario.obstacles, 1.f, 361, 261, {-180.f, -130.f, 0.f});
    PlanFortressAssault(world, nav);
    UpdateOfficers(world, nav);
    REQUIRE(company.order);
    CHECK(company.order->type == OrderType::MoveTo);
    CHECK(company.order->pace == MovementPace::Run);
    CHECK(company.order->point.y < old_post.y - 3.f);
}

TEST_CASE("fortress.spent archers yield a firing post to supplied bowmen") {
    auto scenario = FortressTactics(false);
    const auto gate = scenario.fortress->center.x - scenario.fortress->half_width;
    AddCompany(scenario, 13, 1, {gate - 14.f, -7.f, 0.f}, true);
    AddCompany(scenario, 23, 1, {gate - 35.f, -7.f, 0.f}, true);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto &spent = *FindRegiment(world, RegimentId{13});
    for (auto id : spent.units)
        FindUnit(world, id)->ammunition_remaining = 0;
    FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    const auto retire = std::ranges::find(world.pending_orders, spent.id, &Order::recipient);
    REQUIRE(retire != world.pending_orders.end());
    CHECK(retire->point.x < spent.pose.position.x - 3.f);
    const auto firing_position = spent.pose.position;
    const auto withdrawal = retire->point;
    spent.order = *retire;
    spent.order->status = OrderStatus::Completed;
    world.pending_orders.clear();
    spent.pose.position = withdrawal;
    for (const auto id : spent.units)
        FindUnit(world, id)->pose.position = withdrawal;
    world.tick = 20;
    PlanFortressAssault(world, nav);
    const auto replacement = std::ranges::find(world.pending_orders, RegimentId{23}, &Order::recipient);
    REQUIRE(replacement != world.pending_orders.end());
    CHECK(replacement->point == firing_position);
    const auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
}
