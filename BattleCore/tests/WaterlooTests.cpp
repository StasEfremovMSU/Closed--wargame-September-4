#include "TestSupport.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/OfficerOrders.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario ThinLine(bool cavalry, float bearing = 0.f) {
    auto s = test::Duel(24);
    s.rules.regiment_tactics = s.rules.local_melee = s.rules.adaptive_battle = s.rules.sustained_melee = true;
    s.regiments.front().pose = {Forward(bearing) * -16.f + Right(bearing) * 8.f, bearing};
    s.regiments.front().speed = 5.f;
    s.regiments.front().formation = {4, 1.3f, .30f};
    s.regiments.back().pose = {{}, Pi + bearing};
    s.regiments.back().formation = {24, 1.f, .23f};
    std::erase_if(s.units, [](const auto &u) { return u.id.value > 8 && u.id.value <= 24; });
    for (auto &u : s.units) {
        u.pose = s.regiments[u.regiment.value - 1].pose;
        u.health = 100.f;
        u.weapon = {0.f, 1.f, 24, 1};
        if (u.regiment == RegimentId{1}) {
            u.speed = 6.f;
            u.weapon = {12.f, 1.55f, 24, 1};
            if (cavalry) {
                u.troop = UnitTroop::Mounted;
                u.cavalry = CavalryClass::Heavy;
            }
        }
    }
    return s;
}

void Assault(World &world) {
    Order order;
    order.recipient = {1};
    order.type = OrderType::MeleeAssault;
    order.target_regiment = {2};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    order.recipient = {2};
    order.type = OrderType::HoldLine;
    order.target_regiment = {};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
}
} // namespace

TEST_CASE("navigation.assault_keeps_the_approach_lane_across_a_broad_single_rank") {
    for (bool cavalry : {false, true}) {
        for (float yaw : {0.f, .64f}) {
            CAPTURE(cavalry);
            CAPTURE(yaw);
            auto created = CreateWorld(ThinLine(cavalry, yaw), 7);
            REQUIRE(created);
            auto &world = created.value;
            const auto &moving = world.regiments.front();
            const auto &target = world.regiments.back();
            const GridNavigationService nav({}, 1.f, 81, 81, {-40.f, -40.f, 0.f});
            const auto route = FindAttackRoute(nav, world, moving, target.pose, target.id);
            REQUIRE(route.status == Status::Ok);
            REQUIRE_FALSE(route.waypoints.empty());
            const auto end = route.waypoints.back();
            CHECK(Dot(end.position, Forward(yaw)) == doctest::Approx(-1.58f).epsilon(.001f));
            CHECK(Dot(end.position, Right(yaw)) == doctest::Approx(8.f));
            CHECK(std::abs(std::remainder(end.yaw - yaw, 2.f * Pi)) < .001f);
            Assault(world);
            float deviation = 0.f;
            for (int tick = 0; tick < 140 && !moving.melee_engaged; ++tick) {
                REQUIRE(Step(world, {}, {}, nav));
                deviation = std::max(deviation, std::abs(Dot(moving.pose.position, Right(yaw)) - 8.f));
            }
            CHECK(moving.melee_engaged);
            CHECK(deviation < .01f);
        }
    }
}

TEST_CASE("navigation.assault_checks_the_swept_front_against_an_angled_line_and_obstructions") {
    auto s = ThinLine(true);
    s.regiments.back().pose.yaw += .4f;
    for (auto &u : s.units)
        if (u.regiment == RegimentId{2})
            u.pose = s.regiments.back().pose;
    bool blocked = false;
    SUBCASE("approach stops at the near edge of the overlap") {}
    SUBCASE("mounts cannot charge through a wall") {
        blocked = true;
        s.obstacles.push_back({-10.f, 5.f, -9.f, 11.f});
    }
    SUBCASE("an unrelated defending regiment blocks the lane") {
        blocked = true;
        auto blocker = s.regiments.back();
        blocker.id = {3};
        blocker.pose = {{-10.f, 8.f, 0.f}, Pi};
        blocker.formation.columns = 1;
        s.regiments.push_back(blocker);
        auto guard = s.units.back();
        guard.id = {49};
        guard.regiment = blocker.id;
        guard.pose = blocker.pose;
        s.units.push_back(guard);
    }
    const auto created = CreateWorld(s, 7);
    REQUIRE(created);
    const auto &world = created.value;
    const auto &moving = world.regiments.front();
    const auto &target = world.regiments[1];
    const GridNavigationService nav(s.obstacles, .5f, 161, 161, {-40.f, -40.f, 0.f});
    const auto route = FindAttackRoute(nav, world, moving, target.pose, target.id);
    if (blocked && route.status == Status::NoPath)
        return;
    REQUIRE(route.status == Status::Ok);
    REQUIRE_FALSE(route.waypoints.empty());
    Pose from = moving.pose;
    for (const auto point : route.waypoints) {
        CHECK(nav.CanTraverse(from, point, Footprint(moving)));
        if (world.regiments.size() == 3)
            CHECK(SweepLimit(from, point, Footprint(moving), world.regiments.back().pose,
                             Footprint(world.regiments.back())) >= .99999f);
        from = point;
    }
    if (!blocked) {
        CHECK(from.position.y == doctest::Approx(8.f));
        CHECK_FALSE(RectanglesOverlap(from, Footprint(moving), target.pose, Footprint(target)));
        from.position.x += .45f;
        CHECK(RectanglesOverlap(from, Footprint(moving), target.pose, Footprint(target)));
    }
}

TEST_CASE("combat.heavy_horses_charge_a_single_rank_then_slow_in_contact") {
    auto created = CreateWorld(ThinLine(true), 7);
    REQUIRE(created);
    auto &world = created.value;
    Assault(world);
    const auto &moving = world.regiments.front();
    const auto &rider = world.units.front();
    int contact_ticks = 0, impacts = 0;
    float runup = 0.f, travel = 0.f, shove = 0.f;
    std::array<float, 24> previous_x{};
    for (int tick = 0; tick < 220 && contact_ticks < 120; ++tick) {
        const auto previous = rider.pose.position;
        for (auto id : world.regiments.back().units)
            previous_x[id.value - 25] = FindUnit(world, id)->pose.position.x;
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
        runup = std::max(runup, moving.charge_runup_m);
        for (const auto &event : world.events)
            if (event.kind == EventKind::CavalryImpact) {
                ++impacts;
                REQUIRE(event.regiment == RegimentId{2});
                shove = std::max(shove, FindUnit(world, event.target)->pose.position.x - previous_x.at(event.target.value - 25));
            }
        if (moving.melee_engaged || contact_ticks) {
            if (contact_ticks++)
                travel += Distance(previous, rider.pose.position);
        }
    }
    CHECK(runup >= 5.5f);
    CHECK(impacts >= 1);
    CHECK(impacts <= 4);
    CHECK(shove > .1f);
    CHECK(contact_ticks == 120);
    CHECK(travel > 1.f);
    CHECK(travel < 9.f);
}

TEST_CASE("navigation.a_broken_line_does_not_reserve_its_rectangle_for_a_ground_march") {
    auto s = test::Duel(3);
    s.rules.regiment_tactics = s.rules.local_melee = true;
    auto created = CreateWorld(s, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &other = world.regiments.back();
    const auto &moving = world.regiments.front();
    const Pose goal{{18.f, 0.f, 0.f}, 0.f};
    bool clear = true;
    SUBCASE("broken enemy") { other.panic = other.individual_routing = true; }
    SUBCASE("panicking ally") { other.panic = true; other.team = moving.team; }
    SUBCASE("a panicking regiment still occupies a fortress breach") {
        clear = false;
        other.panic = true;
        world.scenario.fortress = MarchFortress{{20.f, 0.f, 0.f}, 10.f, 12.f, .8f, 4.8f};
        world.scenario.obstacles = {{9.2f, -12.f, 10.8f, -2.5f}, {9.2f, 2.5f, 10.8f, 12.f}};
    }
    SUBCASE("disengaged withdrawal vacating the lane") {
        other.ai_action = OrderType::Withdraw;
        other.route = {{{10.f, 10.f, 0.f}, Pi}};
    }
    SUBCASE("an engaged withdrawal holds the lane") {
        clear = false;
        other.ai_action = OrderType::Withdraw;
        other.melee_engaged = true;
        other.route = {{{10.f, 10.f, 0.f}, Pi}};
    }
    SUBCASE("an orderly withdrawal ending inside the lane") {
        clear = false;
        other.ai_action = OrderType::Withdraw;
        other.route = {{{10.f, .2f, 0.f}, Pi}};
    }
    SUBCASE("formed enemy") { clear = false; }
    const FlatNavigationService nav;
    CHECK((FindGroundMarchRoute(nav, world, moving, goal.position, goal.yaw).status == Status::Ok) == clear);
    CHECK((FindFormationRoute(nav, world, moving, goal).status == Status::Ok) == clear);
    CHECK(FormationRouteSegmentClear(world, moving, goal) == clear);
    CHECK(CanContinueFormationMarch(world, moving, goal) == clear);
    CHECK(FormationMarchArrivalClear(world, moving, other.pose) == clear);
    world.scenario.obstacles.push_back({-2.f, -3.f, -1.f, 3.f});
    CHECK_FALSE(CanContinueFormationMarch(world, moving, goal));
    CHECK(FindGroundMarchRoute(nav, world, moving, goal.position, goal.yaw).status == Status::NoPath);
}

TEST_CASE("navigation.a_plotted_march_may_disengage_from_allied_ranks_clearing_its_station") {
    auto s = test::Duel(12);
    s.rules.regiment_tactics = s.rules.local_melee = true;
    s.field_bounds = TerrainFieldBounds{100.f, 100.f};
    s.regiments.back().team = 0;
    s.regiments.front().formation = {3, 1.f, .25f};
    s.regiments.back().formation = {12, 1.f, .25f};
    auto created = CreateWorld(s, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &moving = world.regiments.front();
    auto &other = world.regiments.back();
    moving.pose = {{-8.f, 0.f, 0.f}, 0.f};
    other.pose = {{-7.f, 0.f, 0.f}, 0.f};
    const Pose goal{{-8.f, 5.f, 0.f}, 0.f};
    moving.order = Order{.type = OrderType::MoveTo, .point = goal.position};
    moving.order->player_direct = true;
    moving.order->status = OrderStatus::Active;
    moving.order->facing = goal.yaw;
    other.order = Order{.type = OrderType::MoveTo, .point = {-7.f, -20.f, 0.f}};
    other.order->status = OrderStatus::Active;
    other.ai_action = OrderType::MoveTo;
    bool passage = false;
    SUBCASE("ranks already intersect and the ally is leaving") { passage = true; }
    SUBCASE("ally halts across the station") { other.order->type = OrderType::Hold; }
    SUBCASE("ally marches back toward the destination") { other.order->point.y = 20.f; }
    SUBCASE("ally stops before clearing the previous ranks") { other.order->point.y = -2.f; }
    SUBCASE("a distant march cannot target an occupied station") { moving.pose.position.y = -12.f; }
    other.route = {{other.order->point, 0.f}};
    CHECK_FALSE(FormationMarchArrivalClear(world, moving, goal));
    const auto plan = FindGroundMarchRoute(FlatNavigationService{}, world, moving, goal.position, goal.yaw);
    CHECK((plan.status == Status::Ok) == passage);
}

TEST_CASE("control.attached_foot_officer_can_cross_another_friendly_line_in_either_direction") {
    for (const float direction : {-1.f, 1.f}) {
        CAPTURE(direction);
        auto s = test::Duel(9);
        s.rules.local_melee = s.rules.adaptive_battle = true;
        s.regiments.front().formation = {3, 1.1f, .25f};
        auto &home = s.regiments.back();
        home.team = 0;
        home.pose.position.x = -10.f - direction * 2.5f;
        home.formation.columns = 1;
        s.units.resize(10);
        s.units.back().pose = home.pose;
        for (auto &u : s.units)
            u.speed = 4.f;
        const UnitId id{10};
        s.officers.push_back({{1}, id, 2});
        bool clear = true;
        SUBCASE("friendly line") {}
        SUBCASE("hostile line") { s.regiments.front().team = 1; clear = false; }
        SUBCASE("wall") { s.obstacles.push_back({-10.25f, -3.f, -9.75f, 3.f}); clear = false; }
        auto created = CreateWorld(s, 42);
        REQUIRE(created);
        auto &world = created.value;
        REQUIRE(AcquireControl(world, id) == Status::Ok);
        const auto &officer = *FindUnit(world, id);
        const auto &line = world.regiments.front();
        const auto posts = line.slots;
        const auto start = officer.pose.position;
        Command move{.kind = CommandKind::MoveControlledUnit, .unit = id};
        move.velocity = {direction * 4.f, 0.f, 0.f};
        const CommandEnvelope walk{world.tick, 1, move};
        const FlatNavigationService nav;
        REQUIRE(Step(world, std::span{&walk, 1}, {}, nav));
        float separation = 10.f;
        for (int i = 0; i < 45; ++i) {
            REQUIRE(Step(world, {}, {}, nav));
            for (const auto member : line.units)
                separation = std::min(separation, Distance(FindUnit(world, member)->pose.position, officer.pose.position));
        }
        CHECK(separation >= .499f);
        const float advance = direction * (officer.pose.position.x - start.x);
        if (!clear) {
            CHECK(advance < 2.5f);
            continue;
        }
        CHECK(advance > 6.f);
        CHECK(line.slots == posts);
        for (const auto member : line.units) {
            const auto &u = *FindUnit(world, member);
            CHECK(u.pose == posts[u.slot_index]);
        }
    }
}

TEST_CASE("control.voice_advance_allows_a_longer_mounted_rush_without_assault_momentum") {
    bool mounted = true;
    float distance = 15.f;
    SUBCASE("open ground") {}
    SUBCASE("fallback before a wall") { distance = 7.5f; }
    SUBCASE("foot remain on the short rush") { mounted = false; distance = 5.f; }
    auto s = ThinLine(mounted);
    if (distance == 7.5f)
        s.obstacles.push_back({-7.f, 4.f, -6.f, 12.f});
    s.regiments.back().pose.position.x = 15.f;
    for (auto &u : s.units)
        if (u.regiment == RegimentId{2})
            u.pose = s.regiments.back().pose;
    s.rules.local_player_signals = true;
    s.officers.push_back({{1}, {1}, 2u, .8f, .8f, .8f, 18.f});
    auto created = CreateWorld(s, 7);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    const auto &r = world.regiments.front();
    const auto start = r.pose.position;
    const Command voice{.kind = CommandKind::OfficerOrder, .regiment = {1}, .unit = {1},
                        .officer_order = OfficerOrderAction::Advance};
    const CommandEnvelope rush{world.tick, 1, voice};
    const FlatNavigationService nav;
    REQUIRE(Step(world, std::span{&rush, 1}, {}, nav));
    REQUIRE(r.order);
    CHECK(r.order->type == OrderType::MoveTo);
    CHECK(r.order->pace == MovementPace::Run);
    for (int tick = 0; tick < 54; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(r.charge_runup_m == 0.f);
        CHECK(std::ranges::none_of(world.events, [](const auto &e) { return e.kind == EventKind::CavalryImpact; }));
    }
    CHECK(r.pose.position.x == doctest::Approx(start.x + distance).epsilon(.01f));
    CHECK(r.pose.position.y == doctest::Approx(start.y));
}

TEST_CASE("navigation.march_and_assault_cross_vacated_ranks_but_stop_at_formed_guards") {
    auto s = test::Duel(2);
    s.rules.regiment_tactics = s.rules.local_melee = s.rules.individual_rout = true;
    s.regiments.front().speed = 4.f;
    for (auto &u : s.units) {
        u.speed = 4.f;
        u.weapon.damage = 0.f;
    }
    auto guards = s.regiments.back();
    guards.id = {3};
    guards.pose.position = {};
    s.regiments.push_back(guards);
    for (const UnitId id : {UnitId{5}, UnitId{6}}) {
        auto u = s.units.back();
        u.regiment = guards.id;
        u.id = id;
        u.pose = guards.pose;
        u.speed = .25f;
        s.units.push_back(u);
    }
    bool scattered = true;
    bool assault = false;
    SUBCASE("march past routed guards") {}
    SUBCASE("march blocked by formed guards") { scattered = false; }
    SUBCASE("assault past routed guards") { assault = true; }
    SUBCASE("assault blocked by formed guards") { assault = true; scattered = false; }
    auto created = CreateWorld(s, 42);
    REQUIRE(created);
    auto &world = created.value;
    const auto &moving = world.regiments.front();
    auto &other = world.regiments.back();
    if (scattered) {
        other.panic = other.individual_routing = other.cannot_rally = true;
        FindUnit(world, {5})->pose.position.y = -12.f;
        FindUnit(world, {6})->pose.position.y = 12.f;
    } else {
        Order hold;
        hold.recipient = guards.id;
        hold.type = OrderType::HoldLine;
        REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    }
    const FlatNavigationService nav;
    const Pose goal{{5.f, 0.f, 0.f}, 0.f};
    if (assault) {
        const auto plan = FindAttackRoute(nav, world, moving, world.regiments[1].pose, {2});
        if (scattered)
            REQUIRE(plan.status == Status::Ok);
        Assault(world);
    } else {
        const auto plan = FindGroundMarchRoute(nav, world, moving, goal.position, goal.yaw);
        CHECK((plan.status == Status::Ok) == scattered);
        Order march;
        march.type = OrderType::MoveTo;
        march.recipient = moving.id;
        march.point = goal.position;
        march.facing = goal.yaw;
        march.player_direct = true;
        REQUIRE(SubmitOrder(world, march) == Status::Ok);
    }
    bool passed_guards = false;
    for (int tick = 0; tick < 150 && !moving.melee_engaged; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        passed_guards |= RectanglesOverlap(moving.pose, Footprint(moving), other.pose, Footprint(other));
    }
    CHECK(passed_guards == scattered);
    if (scattered && assault)
        CHECK(moving.melee_opponent == RegimentId{2});
    if (scattered && !assault)
        CHECK(Distance(moving.pose.position, goal.position) < .05f);
}

TEST_CASE("navigation.a_fresh_assault_replaces_an_old_detour_when_the_lane_is_clear") {
    auto created = CreateWorld(ThinLine(true), 7);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    regiment.ai_action = OrderType::MeleeAssault;
    regiment.ai_target = {2};
    regiment.route = {{{-16.f, 0.f, 0.f}, 0.f}, {{-1.58f, 0.f, 0.f}, 0.f}};
    Assault(world);
    for (int i = 0; i < 10; ++i)
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    CHECK(regiment.pose.position.x > -15.f);
    CHECK(regiment.pose.position.y == doctest::Approx(8.f));
}

TEST_CASE("navigation.a_narrow_offset_target_inside_the_front_does_not_require_recentering") {
    auto s = ThinLine(false);
    s.regiments.back().formation.columns = 1;
    s.regiments.back().pose.position.y = 6.f;
    s.units.resize(9);
    s.units.back().pose = s.regiments.back().pose;
    auto created = CreateWorld(s, 7);
    REQUIRE(created);
    auto &world = created.value;
    const auto &moving = world.regiments.front();
    const auto &target = world.regiments.back();
    const auto route = FindAttackRoute(FlatNavigationService{}, world, moving, target.pose, target.id);
    REQUIRE(route.status == Status::Ok);
    REQUIRE_FALSE(route.waypoints.empty());
    CHECK(route.waypoints.back().position.y == doctest::Approx(8.f));
}
