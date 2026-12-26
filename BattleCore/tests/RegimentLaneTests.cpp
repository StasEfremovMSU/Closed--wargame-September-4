#include "JsonBindings.h"
#include "TestSupport.h"
#include "battle/Formation.h"
#include "doctest.h"

using namespace battle;

TEST_CASE("navigation.an_ordered_ground_march_passes_through_allied_ranks") {
    auto scenario = test::Duel(9);
    scenario.rules.regiment_tactics = true;
    scenario.rules.local_melee = true;
    scenario.field_bounds = TerrainFieldBounds{24.f, 12.f};
    scenario.regiments[0].pose.position.x = -8.f;
    scenario.regiments[1].pose = {};
    for (auto &regiment : scenario.regiments)
        regiment.formation = {3, 1.f, .25f};

    bool passes = true;
    Vec3 goal{8.f, 0.f, 0.f};
    bool explicit_facing = true;
    SUBCASE("passes an ally on a route with a prescribed facing") { scenario.regiments[1].team = 0; }
    SUBCASE("passes an ally on a march without a prescribed facing") {
        scenario.regiments[1].team = 0;
        explicit_facing = false;
    }
    SUBCASE("the rear ranks rejoin after a diagonal passage") {
        scenario.regiments[1].team = 0;
        scenario.regiments[0].pose.position.y = -8.f;
        goal.y = 8.f;
    }
    SUBCASE("the ally keeps its post when the march ends there") {
        scenario.regiments[1].team = 0;
        goal = {};
        passes = false;
    }
    SUBCASE("a hostile regiment still blocks the route") { passes = false; }
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;

    auto created = CreateWorld(scenario, 18);
    REQUIRE(created);
    auto &world = created.value;
    const FlatNavigationService navigation;
    const auto &mover = world.regiments.front();
    const auto &holder = world.regiments.back();
    Order hold;
    hold.recipient = holder.id;
    hold.type = OrderType::Hold;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    Order march;
    march.recipient = mover.id;
    march.type = OrderType::MoveTo;
    march.point = goal;
    march.player_direct = true;
    if (explicit_facing)
        march.facing = 0.f;
    REQUIRE(SubmitOrder(world, march) == Status::Ok);

    bool anchors_intersected = false;
    for (int tick = 0; tick < 320; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        CHECK(holder.pose.position == Vec3{});
        anchors_intersected |= RectanglesOverlap(mover.pose, Footprint(mover), holder.pose, Footprint(holder));
        if (passes) {
            for (const auto first_id : mover.units)
                for (const auto second_id : holder.units) {
                    const auto *first = FindUnit(world, first_id);
                    const auto *second = FindUnit(world, second_id);
                    REQUIRE(Distance(first->pose.position, second->pose.position) >= .499f);
                }
        }
    }
    REQUIRE(mover.order);
    CHECK(anchors_intersected == passes);
    if (passes) {
        CHECK(mover.order->status == OrderStatus::Completed);
        CHECK(Distance(mover.pose.position, goal) < .01f);
        for (const auto id : mover.units) {
            const auto *unit = FindUnit(world, id);
            CHECK(Distance(unit->pose.position, unit->slot.position) < .05f);
        }
        for (const auto id : holder.units) {
            const auto *unit = FindUnit(world, id);
            CHECK(Distance(unit->pose.position, unit->slot.position) < .05f);
        }
    } else {
        CHECK(mover.pose.position.x < 0.f);
        CHECK(mover.order->status != OrderStatus::Completed);
    }
}

TEST_CASE("navigation.a_wide_marching_line_rejoins_after_passing_deep_allied_ranks") {
    auto scenario = test::Duel(249);
    scenario.rules.regiment_tactics = scenario.rules.local_melee = scenario.rules.sustained_melee = true;
    scenario.field_bounds = TerrainFieldBounds{140.f, 90.f};
    scenario.regiments[0].pose.position.x = -73.f;
    scenario.regiments[0].formation = {64, 1.1f, .25f};
    scenario.regiments[0].speed = 3.7f;
    scenario.regiments[1].pose = {{0.f, 14.f, 0.f}, 0.f};
    scenario.regiments[1].team = 0;
    scenario.regiments[1].formation = {24, 1.1f, .25f};
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.ranged_weapon = RangedWeapon::Musket;
        unit.archer = true;
        unit.speed = 4.f;
    }
    auto created = CreateWorld(scenario, 18);
    REQUIRE(created);
    auto &world = created.value;
    const auto &mover = world.regiments.front();
    const auto &holder = world.regiments.back();
    Order hold;
    hold.recipient = holder.id;
    hold.type = OrderType::Hold;
    hold.player_direct = true;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    Order march;
    march.recipient = mover.id;
    march.type = OrderType::MoveTo;
    march.point = {43.f, 0.f, 0.f};
    march.facing = 0.f;
    march.player_direct = true;
    REQUIRE(SubmitOrder(world, march) == Status::Ok);

    const GridNavigationService nav(scenario.obstacles, 1.f, 281, 181, {-140.f, -90.f, 0.f});
    REQUIRE(Step(world, {}, {}, nav));
    bool diagonal = false;
    float route_length = 0.f;
    auto from = scenario.regiments[0].pose;
    const std::array occupied{FormationBlock{holder.pose, Footprint(holder)}};
    for (const auto point : mover.route) {
        const auto step = point.position - from.position;
        diagonal |= std::abs(step.x) > .01f && std::abs(step.y) > .01f;
        route_length += Length(step);
        CHECK(point.yaw == 0.f);
        CHECK(nav.CanTraverse(from, point, Footprint(mover), occupied));
        from = point;
    }
    CHECK(diagonal);
    CHECK(route_length < 150.f);
    for (int tick = 1; tick < 1600; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(mover.order);
    CHECK(mover.order->status == OrderStatus::Completed);
    CHECK(Distance(mover.pose.position, march.point) < .01f);
    CHECK(holder.pose.position == scenario.regiments[1].pose.position);
    for (const auto id : mover.units) {
        const auto &unit = *FindUnit(world, id);
        CHECK(Distance(unit.pose.position, unit.slot.position) < .06f);
    }
}

TEST_CASE("navigation.opposing_allied_marches_leave_a_single_occupied_bridge") {
    auto scenario = test::Duel(4);
    scenario.rules.regiment_tactics = true;
    SUBCASE("with swept body contact") { scenario.rules.local_melee = true; }
    SUBCASE("with formation movement only") {}
    SUBCASE("with tactical command and swept body contact") {
        scenario.rules.local_melee = scenario.rules.tactical_command = true;
    }
    scenario.field_bounds = TerrainFieldBounds{24.f, 12.f};
    scenario.obstacles = {{-4.f, -12.f, 4.f, -1.25f}, {-4.f, 1.25f, 4.f, 12.f},
                          {-4.f, -1.25f, 4.f, 1.25f, false, TerrainFeature::Bridge}};
    scenario.regiments[0].pose = {{6.f, 0.f, 0.f}, 0.f};
    scenario.regiments[1].pose = {};
    for (auto &regiment : scenario.regiments) {
        regiment.team = 0;
        regiment.formation = {2, 1.f, .25f};
    }
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const FlatNavigationService navigation;
    for (const auto &regiment : world.regiments) {
        Order march;
        march.type = OrderType::MoveTo;
        march.recipient = regiment.id;
        march.point = {regiment.id.value == 1 ? -12.f : 12.f, 0.f, 0.f};
        REQUIRE(SubmitOrder(world, march) == Status::Ok);
    }
    const auto &entrant = world.regiments[0];
    const auto &occupant = world.regiments[1];
    bool gave_way = false;
    std::optional<World> restored;
    for (int tick = 0; tick < 700; ++tick) {
        const auto previous = entrant.pose.position;
        REQUIRE(Step(world, {}, {}, navigation));
        if (restored) {
            REQUIRE(Step(*restored, {}, {}, navigation));
            REQUIRE(StateHash(*restored) == StateHash(world));
        } else if (std::abs(entrant.pose.position.y) > 1.f) {
            auto snapshot = nlohmann::json(Capture(world)).get<Snapshot>();
            auto loaded = Restore(snapshot);
            REQUIRE(loaded);
            restored = std::move(loaded.value);
        }
        REQUIRE(Distance(previous, entrant.pose.position) <= entrant.speed * .05f + .001f);
        REQUIRE_FALSE(RectanglesOverlap(entrant.pose, Footprint(entrant), occupant.pose, Footprint(occupant)));
        for (const auto &regiment : world.regiments) {
            const auto p = regiment.pose.position;
            REQUIRE((std::abs(p.x) >= 4.749f || std::abs(p.y) <= .501f));
        }
        gave_way |= std::abs(entrant.pose.position.y) > 1.f;
    }
    CAPTURE(entrant.pose.position.x);
    CAPTURE(occupant.pose.position.x);
    CHECK(gave_way);
    for (const auto &regiment : world.regiments) {
        REQUIRE(regiment.order);
        CHECK(regiment.order->status == OrderStatus::Completed);
        CHECK(Distance(regiment.pose.position, regiment.order->point) < .01f);
    }
}

TEST_CASE("navigation.overlapping_allies_can_march_apart") {
    auto scenario = test::Duel(4);
    for (auto &regiment : scenario.regiments) {
        regiment.team = 0;
        regiment.formation = {2, 1.f, .25f};
        regiment.pose = {{regiment.id.value == 1 ? -.25f : .25f, 0.f, 0.f}, 0.f};
    }
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto created = CreateWorld(scenario, 16);
    REQUIRE(created);
    auto &world = created.value;
    const FlatNavigationService navigation;
    for (const auto &regiment : world.regiments) {
        Order march;
        march.type = OrderType::MoveTo;
        march.recipient = regiment.id;
        march.point = {regiment.id.value == 1 ? -5.f : 5.f, 0.f, 0.f};
        REQUIRE(SubmitOrder(world, march) == Status::Ok);
    }
    const auto &left = world.regiments[0];
    const auto &right = world.regiments[1];
    float separation = .5f;
    REQUIRE(RectanglesOverlap(left.pose, Footprint(left), right.pose, Footprint(right)));
    for (int tick = 0; tick < 160; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        const float next = right.pose.position.x - left.pose.position.x;
        REQUIRE(next >= separation);
        separation = next;
    }
    CHECK(left.pose.position.x == doctest::Approx(-5.f));
    CHECK(right.pose.position.x == doctest::Approx(5.f));
}

TEST_CASE("navigation.overlap_recovery_respects_the_other_footprints") {
    auto scenario = test::Duel(4);
    for (auto &regiment : scenario.regiments) {
        regiment.team = 0;
        regiment.formation = {2, 1.f, .25f};
        regiment.pose = {{regiment.id.value == 1 ? 0.f : .5f, 0.f, 0.f}, 0.f};
    }
    float destination = -5.f;
    SUBCASE("an advance deeper into the same ally remains blocked") { destination = 5.f; }
    SUBCASE("separating from an ally cannot enter a third formation") {
        auto third = scenario.regiments[1];
        third.id = {3};
        third.pose.position.x = -1.5f;
        scenario.regiments.push_back(third);
        for (int i = 0; i < 4; ++i) {
            auto unit = scenario.units[i];
            unit.regiment = third.id;
            unit.id = {scenario.units.size() + 1};
            scenario.units.push_back(unit);
        }
    }
    SUBCASE("enemy contact continues to block ordinary marching") { scenario.regiments[1].team = 1; }
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto created = CreateWorld(scenario, 16);
    REQUIRE(created);
    auto &world = created.value;
    auto &marching = world.regiments[0];
    Order move;
    move.id = {1};
    move.recipient = marching.id;
    move.type = OrderType::MoveTo;
    move.status = OrderStatus::Active;
    move.point = {destination, 0.f, 0.f};
    marching.order = move;
    marching.ai_action = move.type;
    marching.route = {{move.point, 0.f}};
    AdvanceFormations(world, .05f);
    CHECK(marching.pose.position.x == 0.f);
    CHECK(world.regiments[1].pose.position.x == .5f);
}

TEST_CASE("navigation.a_reached_waypoint_does_not_interrupt_an_allied_traffic_recovery") {
    auto scenario = test::Duel(6);
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].pose = {};
    scenario.regiments[1].pose = {{1.f, 0.f, 0.f}, 0.f};
    scenario.regiments[1].team = 0;
    for (auto &regiment : scenario.regiments)
        regiment.formation = {2, 1.f, .25f};
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    auto &marching = world.regiments.front();
    auto &intersecting = world.regiments.back();
    REQUIRE(RectanglesOverlap(marching.pose, Footprint(marching), intersecting.pose, Footprint(intersecting)));
    const auto start = marching.pose;
    const Pose finish{{10.f, 0.f, 0.f}, 0.f};
    marching.ai_action = OrderType::MoveTo;
    marching.route = {start, finish};
    AdvanceFormations(world, .05f);
    CHECK(marching.waypoint == 1u);
    CHECK(marching.pose == start);
    REQUIRE(marching.march_lane);
    CHECK(marching.march_lane->stalled_seconds > 0.f);

    intersecting.pose.position.y = 12.f;
    for (unsigned tick = 0; tick < 210; ++tick)
        AdvanceFormations(world, .05f);
    CHECK(marching.pose == finish);
    CHECK(marching.waypoint == marching.route.size());
}

TEST_CASE("navigation.a_local_allied_detour_rejoins_diagonally_when_there_is_room") {
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    scenario.regiments[0].pose = {{-3.f, 0.f, 0.f}, 0.f};
    scenario.regiments[1].pose = {};
    scenario.regiments[1].team = 0;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    auto &marching = world.regiments.front();
    const auto &ally = world.regiments.back();
    const Pose finish{{10.f, 0.f, 0.f}, 0.f};
    marching.ai_action = OrderType::MoveTo;
    marching.route = {finish};

    bool diagonal_rejoin = false;
    for (unsigned tick = 0; tick < 240 && marching.waypoint < marching.route.size(); ++tick) {
        AdvanceFormations(world, .05f);
        CHECK_FALSE(RectanglesOverlap(marching.pose, Footprint(marching), ally.pose, Footprint(ally)));
        if (const auto &lane = marching.march_lane; lane && lane->detour.size() == 3) {
            const auto leg = lane->detour.back() - lane->detour[1];
            diagonal_rejoin |= leg.x > .1f && std::abs(leg.y) > .1f;
        }
    }
    CHECK(marching.pose == finish);
    CHECK(marching.waypoint == marching.route.size());
    CHECK(diagonal_rejoin);
}

TEST_CASE("navigation.a_cut_off_soldier_rejoins_around_an_allied_column") {
    bool walled = false;
    SUBCASE("the soldier can rejoin") {}
    SUBCASE("a continuous wall still blocks the soldier") { walled = true; }
    auto scenario = test::Duel(3);
    scenario.rules.regiment_tactics = true;
    scenario.rules.local_melee = true;
    scenario.rules.adaptive_battle = true;
    scenario.field_bounds = TerrainFieldBounds{12.f, 8.f};
    auto &column = scenario.regiments.front();
    column.pose = {{-4.f, 0.f, 0.f}, 0.f};
    column.formation = {3, 1.2f, .25f};
    column.speed = 1.6f;
    auto &home = scenario.regiments.back();
    home.team = column.team;
    home.pose = {{8.f, 0.f, 0.f}, 0.f};
    home.formation = {1, 1.2f, .25f};
    scenario.units.resize(4);
    for (size_t i = 0; i < 3; ++i)
        scenario.units[i].pose = column.pose;
    auto &lost = scenario.units.back();
    lost.pose = {{-4.6f, 0.f, 0.f}, 0.f};
    lost.speed = 4.f;
    if (walled)
        scenario.obstacles.push_back({6.25f, -8.f, 6.5f, 8.f, true});

    auto created = CreateWorld(scenario, 21);
    REQUIRE(created);
    auto &world = created.value;
    const FlatNavigationService nav;
    const auto &marching = world.regiments.front();
    const auto *straggler = FindUnit(world, lost.id);
    REQUIRE(straggler);
    Order move;
    move.recipient = marching.id;
    move.type = OrderType::MoveTo;
    move.point = {5.f, 0.f, 0.f};
    move.player_direct = true;
    REQUIRE(SubmitOrder(world, move) == Status::Ok);
    bool sidestepped = false;
    for (int i = 0; i < 300; ++i) {
        const auto before = straggler->pose.position;
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(Distance(before, straggler->pose.position) < .205f);
        for (auto id : marching.units)
            CHECK(Distance(FindUnit(world, id)->pose.position, straggler->pose.position) >= .499f);
        CHECK_FALSE(RectanglesOverlap(marching.pose, Footprint(marching),
                                     world.regiments.back().pose, Footprint(world.regiments.back())));
        sidestepped |= std::abs(straggler->pose.position.y) > .25f;
        if (walled)
            CHECK(straggler->pose.position.x <= 6.001f);
    }
    REQUIRE(marching.order);
    CHECK(marching.order->status == OrderStatus::Completed);
    CHECK(Distance(marching.pose.position, move.point) < .01f);
    CHECK(sidestepped);
    if (!walled)
        CHECK(Distance(straggler->pose.position, straggler->slot.position) < .06f);
}

TEST_CASE("navigation.a_wide_battalion_can_wheel_before_a_following_battalion") {
    auto scenario = test::Duel(60);
    scenario.rules.regiment_tactics = true;
    const Pose front{};
    const Pose rear{{-6.f, 0.f, 0.f}, 0.f};
    const Pose gentle_turn{front.position, .10f};
    const Pose crossing_turn{front.position, .45f};
    const FormationFootprint footprint{29.5f, 1.5f};
    CHECK(SweepLimit(front, gentle_turn, footprint, rear, footprint) == 1.f);
    CHECK(SweepLimit(front, crossing_turn, footprint, rear, footprint) == 0.f);

    scenario.regiments[0].pose = front;
    scenario.regiments[1].pose = rear;
    scenario.regiments[1].team = 0;
    for (auto &regiment : scenario.regiments) {
        regiment.formation = {30, 1.f, .25f};
        regiment.speed = 3.f;
    }
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto created = CreateWorld(scenario, 4);
    REQUIRE(created);
    auto &world = created.value;
    const FlatNavigationService navigation;
    for (const auto id : {RegimentId{1}, RegimentId{2}}) {
        Order march;
        march.recipient = id;
        march.type = OrderType::MoveTo;
        march.point = id.value == 1 ? Vec3{18.f, 1.8f, 0.f} : Vec3{10.f, 0.f, 0.f};
        if (id.value == 1)
            march.facing = gentle_turn.yaw;
        march.player_direct = true;
        REQUIRE(SubmitOrder(world, march) == Status::Ok);
    }
    for (int tick = 0; tick < 400; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        const auto &lead = world.regiments.front();
        const auto &following = world.regiments.back();
        REQUIRE_FALSE(RectanglesOverlap(lead.pose, Footprint(lead), following.pose, Footprint(following)));
    }
    for (const auto &regiment : world.regiments) {
        REQUIRE(regiment.order);
        CHECK(regiment.order->status == OrderStatus::Completed);
        CHECK(Distance(regiment.pose.position, regiment.order->point) < .01f);
    }
}

TEST_CASE("navigation.two_formations_clear_a_pass_and_rejoin_after_a_blocked_exit") {
    Scenario scenario;
    scenario.rules.local_melee = true;
    scenario.obstacles = {{-1, -30, 1, -1.4f}, {-1, 1.4f, 1, 30}};
    for (unsigned i = 0; i < 2; ++i) {
        RegimentSpec regiment;
        regiment.id = {i + 1};
        regiment.pose.position.x = i == 0 ? -6.f : -13.f;
        regiment.formation = {2, 1.f, .25f};
        regiment.speed = 2.f;
        scenario.regiments.push_back(regiment);
        for (const auto slot : BuildFormationSlots(regiment.formation, regiment.pose, 6)) {
            UnitSpec unit;
            unit.id = {scenario.units.size() + 1};
            unit.regiment = regiment.id;
            unit.pose = slot;
            unit.speed = 3.f;
            scenario.units.push_back(unit);
        }
    }
    const GridNavigationService nav(scenario.obstacles, 1.f, 61, 61, {-30, -30, 0});
    for (const float lead_goal : {6.5f, 23.f}) {
        auto created = CreateWorld(scenario, 16);
        REQUIRE(created);
        auto &world = created.value;
        const Vec3 goals[]{{lead_goal, 0, 0}, {16, 0, 0}};
        for (size_t i = 0; i < world.regiments.size(); ++i) {
            Order move;
            move.recipient = world.regiments[i].id;
            move.type = OrderType::MoveTo;
            move.point = goals[i];
            REQUIRE(SubmitOrder(world, move) == Status::Ok);
        }
        std::optional<World> restored;
        float max_lateral = 0.f;
        float max_slot_gap = 0.f;
        int arrival = -1;
        for (int tick = 0; tick < 410; ++tick) {
            REQUIRE(Step(world, {}, {}, nav));
            if (restored) {
                REQUIRE(Step(*restored, {}, {}, nav));
                CHECK(StateHash(*restored) == StateHash(world));
            }
            const auto &leader = world.regiments[0];
            const auto &follower = world.regiments[1];
            if (!restored && std::abs(follower.pose.position.y) > .4f) {
                const auto saved = nlohmann::json(Capture(world)).dump();
                auto snapshot = nlohmann::json::parse(saved).get<Snapshot>();
                auto loaded = Restore(snapshot);
                REQUIRE(loaded);
                CHECK(StateHash(loaded.value) == StateHash(world));
                restored = std::move(loaded.value);
                auto &lane = snapshot.state.regiments[1].march_lane;
                REQUIRE(lane);
                lane->next = lane->detour.size();
                CHECK_FALSE(Restore(snapshot));
            }
            CHECK_FALSE(RectanglesOverlap(leader.pose, Footprint(leader), follower.pose, Footprint(follower)));
            max_lateral = std::max(max_lateral, std::abs(follower.pose.position.y));
            for (const auto &unit : world.units) {
                const auto position = unit.pose.position;
                CHECK((std::abs(position.x) >= 1.f || std::abs(position.y) < 1.4f));
                max_slot_gap = std::max(max_slot_gap, Distance(position, unit.slot.position));
            }
            if (arrival == -1 && Distance(follower.pose.position, goals[1]) < .01f)
                arrival = tick;
        }
        CAPTURE(lead_goal);
        CAPTURE(max_lateral);
        CAPTURE(max_slot_gap);
        CAPTURE(arrival);
        CAPTURE(world.regiments[1].pose.position.x);
        CHECK(Distance(world.regiments[0].pose.position, goals[0]) < .01f);
        CHECK(arrival >= 0);
        CHECK(max_slot_gap < .45f);
        CHECK(max_lateral < 2.5f);
        REQUIRE(world.regiments[1].order);
        CHECK(world.regiments[1].order->status == OrderStatus::Completed);
        if (lead_goal == 23.f) {
            CHECK(max_lateral < .01f);
            CHECK(arrival <= 325);
        } else {
            CHECK(max_lateral > 1.f);
            CHECK(restored.has_value());
        }
        for (const auto &unit : world.units)
            CHECK(Distance(unit.pose.position, unit.slot.position) < .01f);
    }
}

TEST_CASE("navigation.a_temporarily_blocked_turn_keeps_the_ordered_lane") {
    bool persistent = false;
    SUBCASE("the ally clears before a recovery is necessary") {}
    SUBCASE("a persistently blocked turn finds a second approach after waiting") {
        persistent = true;
    }
    auto scenario = test::Duel(6);
    scenario.units.resize(7);
    scenario.regiments[0].pose = {};
    scenario.regiments[0].formation = {2, 1.f, .25f};
    scenario.regiments[1].pose = {{6, 0, 0}, 0};
    scenario.regiments[1].formation = {1, 1.f, .25f};
    scenario.regiments[1].team = 0;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto created = CreateWorld(scenario, 1);
    REQUIRE(created);
    auto &world = created.value;
    auto &marching = world.regiments.front();
    const GridNavigationService navigation({}, 1.f, 33, 33, {-16, -16, 0});
    Order move;
    move.recipient = marching.id;
    move.type = OrderType::MoveTo;
    move.point = {0, 4, 0};
    move.facing = Pi / 2;
    REQUIRE(SubmitOrder(world, move) == Status::Ok);
    REQUIRE(Step(world, {}, {}, navigation));
    const auto route = marching.route;
    REQUIRE(route.size() == 2);
    const auto turning = marching.pose;
    CHECK(turning.yaw > 0.f);
    auto place_ally = [&](float x) {
        world.regiments[1].pose.position.x = x;
        world.units.back().pose.position.x = x;
    };

    const auto size = Footprint(marching);
    const float just_outside = .5f * (size.depth_m * std::abs(std::cos(turning.yaw)) +
        size.width_m * std::abs(std::sin(turning.yaw)) + Footprint(world.regiments[1]).depth_m);
    place_ally(just_outside + .002f);
    for (int tick = 0; tick < 13; ++tick)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(marching.route == route);
    CHECK(marching.pose == turning);
    REQUIRE(marching.order);
    CHECK(marching.order->status == OrderStatus::Active);

    if (!persistent)
        place_ally(6.f);
    for (int tick = 0; tick < 150; ++tick)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(Distance(marching.pose.position, move.point) < .01f);
    CHECK(marching.pose.yaw == doctest::Approx(*move.facing));
    CHECK(marching.order->status == OrderStatus::Completed);
}

TEST_CASE("navigation.a_stalled_wheel_reaches_its_goal_after_stepping_into_a_turn_pocket") {
    bool occupied_goal = false;
    SUBCASE("there is space to recover and finish the march") {}
    SUBCASE("an occupied goal keeps the original route and command") { occupied_goal = true; }
    auto scenario = test::Duel(249);
    scenario.rules.regiment_tactics = true;
    scenario.field_bounds = TerrainFieldBounds{160.f, 160.f};
    scenario.regiments[0].pose = {{0.f, 0.f, 0.f}, 2.9815974f};
    scenario.regiments[1].pose = {{5.583565f, -24.f, 0.f}, Pi};
    scenario.regiments[1].team = scenario.regiments[0].team;
    for (auto &regiment : scenario.regiments)
        regiment.formation = {64, 1.1f, .25f};
    const Pose ordered_goal{{.65f, -107.3f, 0.f}, Pi / 2.f};
    if (occupied_goal) {
        RegimentSpec blocker;
        blocker.id = {3};
        blocker.pose = ordered_goal;
        scenario.regiments.push_back(blocker);
        UnitSpec unit;
        unit.id = {scenario.units.size() + 1};
        unit.name = "occupying ally";
        unit.regiment = blocker.id;
        scenario.units.push_back(unit);
    }
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto created = CreateWorld(scenario, 21);
    REQUIRE(created);
    auto &world = created.value;
    auto &line = world.regiments.front();
    const auto &ally = world.regiments.back();
    const Pose blocked_wheel{line.pose.position, ordered_goal.yaw};
    const auto start = line.pose;
    const GridNavigationService nav({}, 3.f, 101, 101, {-150.f, -150.f, 0.f});
    REQUIRE_FALSE(RectanglesOverlap(line.pose, Footprint(line), ally.pose, Footprint(ally)));
    REQUIRE_FALSE(FormationRouteSegmentClear(world, line, blocked_wheel));

    Order order;
    order.id = {1};
    order.recipient = line.id;
    order.type = OrderType::MoveTo;
    order.status = OrderStatus::Active;
    order.point = ordered_goal.position;
    line.order = order;
    line.ai_action = OrderType::MoveTo;
    line.route = {blocked_wheel, ordered_goal};
    line.march_lane = MarchLane{.waypoint = blocked_wheel, .goal = ordered_goal, .order = order.id,
        .stalled_seconds = MarchLane::StallSeconds, .detour = {},
        .recovery_attempts = MarchLane::MaxAttempts};

    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(line.order->status == OrderStatus::Active);
    REQUIRE(line.route.size() >= 2);
    if (occupied_goal) {
        CHECK(line.route.front() == blocked_wheel);
        CHECK(line.route.back() == ordered_goal);
        CHECK(line.decision_tick >= world.tick + 50);
        for (int i = 0; i < 80; ++i)
            REQUIRE(Step(world, {}, {}, nav));
        CHECK(line.pose == start);
        CHECK(line.order->status == OrderStatus::Active);
        CHECK(line.order->id == order.id);
        return;
    }
    CHECK(line.route.front().position != start.position);
    CHECK(line.route.front().yaw == start.yaw);
    CHECK(line.route.back() == ordered_goal);
    // Several wheels of a nearly 70 m line run at the pace of the outer file.
    for (int i = 4800; i > 0 && line.order->status == OrderStatus::Active; --i) {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE_FALSE(RectanglesOverlap(line.pose, Footprint(line), ally.pose, Footprint(ally)));
    }
    CHECK(line.order->status == OrderStatus::Completed);
    CHECK(Distance(line.pose.position, ordered_goal.position) < .01f);
    CHECK(line.order->point == order.point);
    CHECK(line.order->facing == order.facing);
}

TEST_CASE("navigation.a_player_march_reaches_the_enemy_that_enters_its_destination") {
    auto scenario = test::Duel(6);
    scenario.rules.regiment_tactics = true;
    scenario.rules.adaptive_battle = true;
    scenario.regiments[0].pose = {{-14.f, 0.f, 0.f}, 0.f};
    scenario.regiments[1].pose = {{12.f, 6.f, 0.f}, -Pi / 2.f};
    for (auto &regiment : scenario.regiments) {
        regiment.formation = {3, 1.f, .25f};
        regiment.speed = 3.f;
    }
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.health = 1000.f;
    }

    auto created = CreateWorld(scenario, 1);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService navigation({}, 1.f, 65, 65, {-32, -32, 0});
    const auto &marching = world.regiments.front();
    const auto &blocker = world.regiments.back();
    Order march;
    march.recipient = marching.id;
    march.type = OrderType::MoveTo;
    march.point = {12.f, 0.f, 0.f};
    march.facing = 0.f;
    march.player_direct = true;
    march.priority = PlayerOrderPriority;
    REQUIRE(SubmitOrder(world, march) == Status::Ok);
    REQUIRE(Step(world, {}, {}, navigation));
    REQUIRE_FALSE(marching.route.empty());

    Order intercept;
    intercept.recipient = blocker.id;
    intercept.type = OrderType::MoveTo;
    intercept.point = march.point;
    REQUIRE(SubmitOrder(world, intercept) == Status::Ok);
    for (int tick = 0; tick < 300; ++tick)
        REQUIRE(Step(world, {}, {}, navigation));

    REQUIRE(marching.order);
    CAPTURE(marching.pose.position.x);
    CHECK(Distance(blocker.pose.position, march.point) < .01f);
    CHECK(marching.pose.position.x > 9.f);
    CHECK(marching.order->status == OrderStatus::Active);
    CHECK_FALSE(RectanglesOverlap(marching.pose, Footprint(marching), blocker.pose, Footprint(blocker)));

    intercept.point.y = -6.f;
    REQUIRE(SubmitOrder(world, intercept) == Status::Ok);
    unsigned passing_shocks = 0;
    for (int tick = 0; tick < 140; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        passing_shocks += unsigned(std::ranges::count_if(world.events, [&](const BattleEvent &event) {
            return event.kind == EventKind::DirectionalMeleeShock && event.regiment == marching.id;
        }));
    }
    CHECK(passing_shocks == 0);
    CHECK(Distance(marching.pose.position, march.point) < .01f);
    CHECK(marching.order->status == OrderStatus::Completed);
}

TEST_CASE("navigation.field_march_resolves_a_lane_blocked_by_a_wide_formation") {
    auto scenario = test::Duel(18);
    scenario.rules.regiment_tactics = true;
    scenario.rules.adaptive_battle = true;
    scenario.field_bounds = TerrainFieldBounds{32.f, 32.f};
    scenario.regiments[0].pose.position = {-12.f, 0.f, 0.f};
    scenario.regiments[0].formation = {6, 1.f, .25f};
    scenario.regiments[1].pose = {};
    scenario.regiments[1].formation = {18, 1.f, .25f};
    scenario.regiments[1].team = 0;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;

    bool passage_available = true;
    SUBCASE("there is room outside the local detour") {}
    SUBCASE("passage is closed by the ally and both walls") {
        passage_available = false;
        scenario.obstacles = {{-32.f, -32.f, 32.f, -9.f}, {-32.f, 9.f, 32.f, 32.f}};
    }

    auto created = CreateWorld(scenario, 2);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService navigation(scenario.obstacles, 1.f, 65, 65, {-32, -32, 0});
    const auto &marching = world.regiments.front();
    const auto &blocking = world.regiments.back();
    Order march;
    march.recipient = marching.id;
    march.type = OrderType::MoveTo;
    march.point = {12.f, 0.f, 0.f};
    REQUIRE(SubmitOrder(world, march) == Status::Ok);

    bool diagnosed_block = false;
    float max_lateral_position = 0.f;
    for (int tick = 0; tick < 900; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        CHECK_FALSE(RectanglesOverlap(marching.pose, Footprint(marching), blocking.pose, Footprint(blocking)));
        max_lateral_position = std::max(max_lateral_position, std::abs(marching.pose.position.y));
        for (const auto &event : world.events)
            diagnosed_block |= event.regiment == marching.id && event.kind == EventKind::DecisionTrace &&
                event.reason == "assigned movement route blocked by formations";
        if (marching.order && (marching.order->status == OrderStatus::Completed ||
                              marching.order->status == OrderStatus::Failed))
            break;
    }

    REQUIRE(marching.order);
    CAPTURE(max_lateral_position);
    CAPTURE(marching.pose.position.x);
    if (passage_available) {
        CHECK(max_lateral_position > 8.f);
        CHECK(Distance(marching.pose.position, march.point) < .01f);
        CHECK(marching.order->status == OrderStatus::Completed);
    } else {
        CHECK(marching.pose.position.x < 0.f);
        CHECK(marching.order->status == OrderStatus::Failed);
        CHECK(diagnosed_block);
    }
}

TEST_CASE("navigation.soldiers_from_the_same_formation_can_swap_posts") {
    auto scenario = test::Duel(2);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.regiments.front().formation = {2, 1.2f, .25f};
    auto created = CreateWorld(scenario, 5);
    REQUIRE(created);
    auto &world = created.value;
    auto &a = *FindUnit(world, {1});
    auto &b = *FindUnit(world, {2});
    std::swap(a.pose.position, b.pose.position);
    FlatNavigationService nav;
    for (int i = 0; i < 60; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(Distance(a.pose.position, b.pose.position) >= .498f);
    }
    CHECK(Distance(a.pose.position, a.slot.position) < .06f);
    CHECK(Distance(b.pose.position, b.slot.position) < .06f);
}

TEST_CASE("navigation.corridor_reform") {
    enum class Replacement { None, ArrivalWidth, ReformWidth, KeepWidth, EarlyKeepWidth, EarlyArrivalWidth,
                             ReformShape, Casualties };
    auto replacement = Replacement::None;
    bool zero_clearance = false;
    SUBCASE("the line assembles beyond the corridor") {}
    SUBCASE("touching ranks cannot automatically refile into a column") { zero_clearance = true; }
    SUBCASE("a new personal width assignment keeps the column") { replacement = Replacement::ArrivalWidth; }
    SUBCASE("an immediate width change keeps the selected formation") { replacement = Replacement::ReformWidth; }
    SUBCASE("an explicit command to keep the current width pins the column") { replacement = Replacement::KeepWidth; }
    SUBCASE("a current-width reform keeps the column gathering") { replacement = Replacement::EarlyKeepWidth; }
    SUBCASE("a current-width move keeps the column gathering") { replacement = Replacement::EarlyArrivalWidth; }
    SUBCASE("an immediate shape change leaves a valid snapshot") { replacement = Replacement::ReformShape; }
    SUBCASE("a casualty refill preserves the deploy frontage") { replacement = Replacement::Casualties; }

    const bool early_pin = replacement == Replacement::EarlyKeepWidth || replacement == Replacement::EarlyArrivalWidth;
    const bool pin_reform = replacement == Replacement::KeepWidth || replacement == Replacement::EarlyKeepWidth;
    const bool arrival_width = replacement == Replacement::ArrivalWidth || replacement == Replacement::EarlyArrivalWidth;

    auto scenario = test::Duel(12);
    scenario.rules.tactical_command = true;
    scenario.rules.regiment_tactics = scenario.rules.local_melee = true;
    scenario.field_bounds = TerrainFieldBounds{22.f, 8.f};
    scenario.regiments[0].pose = {{-13.f, -1.6f, 0.f}, 0.f};
    scenario.regiments[0].formation = {6, 1.f, zero_clearance ? .5f : .25f};
    scenario.regiments[1].pose = {{-15.f, 4.f, 0.f}, 0.f};
    scenario.regiments[1].formation = {2, .8f, .2f};
    scenario.regiments[1].team = scenario.regiments[0].team;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    scenario.obstacles = {{-2.f, -8.f, 2.f, -1.7f}, {-2.f, 1.7f, 2.f, 8.f}};
    auto created = CreateWorld(scenario, 2);
    REQUIRE(created);
    auto &world = created.value;
    auto &march = world.regiments.front();
    const GridNavigationService navigation(scenario.obstacles, .5f, 89, 33, {-22.f, -8.f, 0.f});
    if (zero_clearance) {
        const Vec3 destination{13.f, .8f, 0.f};
        REQUIRE(FindGroundMarchRoute(navigation, world, march, destination, 0.f).status == Status::NoPath);
        const auto preview = FindCorridorMarchRoute(navigation, world, march, destination, 0.f, true);
        CHECK(preview.status == Status::NoPath);
        CHECK(preview.corridor_columns == 0u);
        return;
    }
    Order hold;
    hold.recipient = world.regiments.back().id;
    hold.type = OrderType::Hold;
    hold.point = world.regiments.back().pose.position;
    hold.facing = 0.f;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    Order move;
    move.recipient = march.id;
    move.type = OrderType::MoveTo;
    move.point = {13.f, .8f, 0.f};
    move.facing = 0.f;
    move.player_direct = true;
    REQUIRE(SubmitOrder(world, move) == Status::Ok);

    bool saw_narrow = false;
    bool saw_wide_again = false;
    std::optional<World> replay;
    bool new_width = false;
    float minimum_clearance = 10.f;
    float previous_x = march.pose.position.x;
    for (int tick = 0; tick < 600 && (!march.order || march.order->status != OrderStatus::Completed); ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        CHECK(march.pose.position.x >= previous_x - .025f);
        previous_x = march.pose.position.x;
        if (replay) {
            REQUIRE(Step(*replay, {}, {}, navigation));
            REQUIRE(StateHash(*replay) == StateHash(world));
        }
        if (!saw_narrow && march.formation.columns < 6u) {
            saw_narrow = true;
            const auto saved = Capture(world);
            REQUIRE(saved.schema_version == 4);
            const nlohmann::json serialized = saved;
            auto reloaded = Restore(serialized.get<Snapshot>());
            REQUIRE(reloaded);
            REQUIRE(StateHash(reloaded.value) == StateHash(world));
            replay = std::move(reloaded.value);
        }
        if (saw_narrow && march.formation.columns == 6u)
            saw_wide_again = true;
        if (march.march_corridor && march.march_corridor->forming) {
            for (size_t i = 0; i < march.units.size(); ++i)
                for (size_t j = i + 1; j < march.units.size(); ++j)
                    minimum_clearance = std::min(minimum_clearance,
                        Distance(FindUnit(world, march.units[i])->pose.position,
                                 FindUnit(world, march.units[j])->pose.position));
        }
        if (replacement != Replacement::None && saw_narrow && !new_width &&
            (early_pin || march.pose.position.x > -8.f)) {
            REQUIRE(march.march_corridor);
            const auto gathering_pose = march.pose;
            if (early_pin) {
                REQUIRE(march.march_corridor->forming);
                REQUIRE(std::ranges::any_of(march.units, [&](UnitId id) {
                    return !IsAtFormationPost(march, *FindUnit(world, id));
                }));
            }
            if (replacement == Replacement::Casualties) {
                for (const auto id : std::span(march.units).subspan(2)) {
                    auto &unit = *FindUnit(world, id);
                    unit.alive = false;
                    unit.health = 0.f;
                    unit.control = ControlMode::Dead;
                }
                march.units.resize(2);
                CloseCasualtyGaps(world, march, true);
                CHECK(march.formation.columns == 2u);
                REQUIRE(march.march_corridor);
                CHECK(march.march_corridor->deploy_columns == 6u);
                CHECK(march.march_corridor->forming);
                const nlohmann::json snapshot = Capture(world);
                const auto restored = Restore(snapshot.get<Snapshot>());
                REQUIRE(restored);
                CHECK(StateHash(restored.value) == StateHash(world));
                return;
            }
            if (arrival_width) {
                auto adjusted = move;
                adjusted.move_columns = march.formation.columns;
                REQUIRE(SubmitOrder(world, adjusted) == Status::Ok);
                REQUIRE(SubmitOrder(*replay, adjusted) == Status::Ok);
                REQUIRE(Step(world, {}, {}, navigation));
                REQUIRE(Step(*replay, {}, {}, navigation));
                REQUIRE(StateHash(*replay) == StateHash(world));
                REQUIRE(march.order);
                CHECK(march.order->move_columns == adjusted.move_columns);
            } else {
                auto formation = march.formation;
                if (replacement == Replacement::ReformShape)
                    formation.shape = FormationShape::Square;
                else if (replacement == Replacement::ReformWidth)
                    formation.columns = 2;
                else
                    REQUIRE(formation.columns == 3u);
                Command command{CommandKind::ReformRegiment};
                command.regiment = march.id;
                command.formation = formation;
                const CommandEnvelope envelope{world.tick, 1, command};
                std::vector<uint32_t> previous_posts;
                if (pin_reform)
                    for (const auto id : march.units)
                        previous_posts.push_back(FindUnit(world, id)->slot_index);
                REQUIRE(Step(world, std::span{&envelope, 1u}, {}, navigation));
                CHECK(march.formation == formation);
                for (size_t i = 0; i < previous_posts.size(); ++i)
                    CHECK(FindUnit(world, march.units[i])->slot_index == previous_posts[i]);
                const nlohmann::json snapshot = Capture(world);
                auto restored = Restore(snapshot.get<Snapshot>());
                REQUIRE(restored);
                CHECK(StateHash(restored.value) == StateHash(world));
                if (!early_pin)
                    CHECK_FALSE(march.march_corridor);
                if (replacement == Replacement::ReformShape)
                    return;
                replay = std::move(restored.value);
            }
            if (early_pin) {
                REQUIRE(march.march_corridor);
                CHECK(march.march_corridor->forming);
                CHECK(march.march_corridor->deploy_columns == 3u);
                CHECK(march.pose == gathering_pose);
            }
            new_width = true;
        }
        for (const auto &unit : world.units) {
            if (unit.regiment != march.id)
                continue;
            const auto p = unit.pose.position;
            if (std::abs(p.x) < 2.2f)
                CHECK(std::abs(p.y) < 1.5f);
        }
    }
    REQUIRE(march.order);
    CAPTURE(march.pose.position.x);
    CAPTURE(march.pose.position.y);
    CAPTURE(march.pose.yaw);
    CAPTURE(march.waypoint);
    CAPTURE(march.route.size());
    CHECK(saw_narrow);
    CHECK(saw_wide_again == (replacement == Replacement::None));
    CHECK(new_width == (replacement != Replacement::None));
    CHECK(minimum_clearance >= .499f);
    CHECK(march.order->status == OrderStatus::Completed);
    CHECK(Distance(march.pose.position, move.point) < .02f);
    if (replacement != Replacement::None) {
        const auto frontage = arrival_width ? march.order->move_columns :
            std::optional{pin_reform ? 3u : 2u};
        REQUIRE(frontage);
        for (int tick = 0; tick < 90; ++tick)
            REQUIRE(Step(world, {}, {}, navigation));
        CHECK(march.formation.columns == *frontage);
        CHECK_FALSE(march.march_corridor);
    }
}

TEST_CASE("navigation.tactical_wheel_advances_during_a_clear_turn") {
    auto scenario = test::Duel(6);
    scenario.rules.tactical_command = scenario.rules.regiment_tactics = true;
    scenario.regiments[0].pose = {{-10.f, -6.f, 0.f}, 0.f};
    scenario.regiments[1].pose = {{-20.f, -19.f, 0.f}, 0.f};
    scenario.regiments[1].team = scenario.regiments[0].team;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto created = CreateWorld(scenario, 2);
    REQUIRE(created);
    auto &world = created.value;
    const auto &march = world.regiments.front();
    const GridNavigationService navigation({}, 1.f, 49, 49, {-24.f, -24.f, 0.f});
    Order move;
    move.recipient = march.id;
    move.type = OrderType::MoveTo;
    move.point = {3.f, 7.f, 0.f};
    move.facing = Pi / 4.f;
    move.player_direct = true;
    REQUIRE(SubmitOrder(world, move) == Status::Ok);

    int coupled_steps = 0;
    for (int tick = 0; tick < 300 && (!march.order || march.order->status != OrderStatus::Completed); ++tick) {
        const auto previous = march.pose;
        REQUIRE(Step(world, {}, {}, navigation));
        if (Distance(previous.position, march.pose.position) > .005f &&
            std::abs(previous.yaw - march.pose.yaw) > .001f)
            ++coupled_steps;
    }
    CHECK(coupled_steps >= 4);
    CHECK(Distance(march.pose.position, move.point) < .02f);
    CHECK(march.pose.yaw == doctest::Approx(*move.facing));
}
