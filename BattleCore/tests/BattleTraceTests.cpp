#include "BattleTrace.h"
#include "JsonBindings.h"
#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Snapshot.h"
#include "doctest.h"
#include <array>

using namespace battle;

namespace {
auto TraceRow(const std::filesystem::path &directory, Tick tick) {
    std::ifstream input(directory / "ticks.jsonl");
    for (std::string line; std::getline(input, line);) {
        const auto row = nlohmann::json::parse(line);
        if (row.contains("tick") && row.at("tick") == tick)
            return row;
    }
    return nlohmann::json{};
}
}

TEST_CASE("replay.battle_trace_replays_actual_command_batches_from_a_snapshot") {
    const test::TempDir temp;
    auto created = CreateWorld(test::Duel(), 315);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService nav({}, 2.f, 128, 80, {-128, -80, 0});
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);

    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, world, {nav.Geometry(), {}, true, {{1}}}));
    for (unsigned i = 0; i < 32; ++i) {
        std::vector<CommandEnvelope> commands;
        if (i == 3 || i == 20) {
            Command move;
            move.kind = CommandKind::MoveControlledUnit;
            move.unit = {1};
            move.velocity = i == 3 ? Vec3{1.f, 0, 0} : Vec3{};
            commands.push_back({world.tick, i + 1, move});
        }
        {
            const auto observer = trace.Observer();
            const command::ScopedExecutionObserver capture(observer.get());
            REQUIRE(Step(world, commands, {50, 1, nullptr, true}, nav));
        }
        if (i == 31) {
            world.outcome = BattleOutcome::Victory;
            world.winner_team = 0;
            REQUIRE(trace.Record(commands, world, {}, io::BattleTraceOutcome{world.outcome, world.winner_team}));
        } else {
            REQUIRE(trace.Record(commands, world));
        }
    }
    Order final_host_order;
    final_host_order.id = {world.next_order_id};
    final_host_order.recipient = {1};
    final_host_order.type = OrderType::Rally;
    REQUIRE(SubmitOrder(world, final_host_order) == Status::Ok);
    REQUIRE(trace.Finish(world, std::span(&final_host_order, 1)));
    const auto replay = io::ReplayBattleTrace(temp.path);
    REQUIRE(replay);
    CHECK(replay.value.complete);
    CHECK(replay.value.tick == world.tick);
    CHECK(replay.value.hash == StateHash(world));
    const auto row = TraceRow(temp.path, 7);
    REQUIRE(row.contains("execution"));
    const auto &events = row.at("execution");
    const auto movement = std::ranges::find_if(events, [](const auto &event) {
        return event.at("source") == "controlled_movement";
    });
    REQUIRE(movement != events.end());
    CHECK(movement->at("after").at("figures_moved") == 1);
    CHECK(movement->at("after").at("max_figure_step_m").get<float>() > 0.f);
    CHECK(movement->at("after").at("center_step_m") == 0.f);
}

TEST_CASE("replay.battle_trace_reports_a_stationary_regiment_with_an_active_march") {
    const test::TempDir temp;
    auto scenario = test::Duel();
    scenario.units[0].speed = .01f;
    auto created = CreateWorld(scenario, 178);
    REQUIRE(created);
    auto &world = created.value;
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, world, {}));

    Command move;
    move.kind = CommandKind::IssueOrder;
    move.order = {.recipient = {1}, .type = OrderType::MoveTo, .point = {-2, 0, 0}};
    const auto input = std::array{CommandEnvelope{world.tick, 1, move}};
    FlatNavigationService nav;
    for (unsigned i = 0; i < 62; ++i) {
        const auto commands = i == 0 ? std::span<const CommandEnvelope>(input)
                                     : std::span<const CommandEnvelope>{};
        REQUIRE(Step(world, commands, {}, nav));
        REQUIRE(trace.Record(commands, world));
    }

    const auto partial = io::ReplayBattleTrace(temp.path);
    REQUIRE(partial);
    CHECK_FALSE(partial.value.complete);
    CHECK(partial.value.stall_samples > 0);
    REQUIRE(trace.Finish(world));
}

TEST_CASE("replay.battle_trace_rejects_a_missing_tick") {
    const test::TempDir temp;
    const auto created = CreateWorld(test::Duel(), 315);
    REQUIRE(created);
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, created.value, {}));
    REQUIRE(trace.Finish(created.value));
    const auto ticks = temp.path / "ticks.jsonl";
    std::ifstream input(ticks);
    std::string header;
    REQUIRE(std::getline(input, header));
    input.close();
    test::Write(ticks, header + "\n{\"tick\":2,\"commands\":[]}\n");
    const auto replay = io::ReplayBattleTrace(temp.path);
    REQUIRE_FALSE(replay);
    REQUIRE(replay.diagnostics.size() == 1);
    CHECK(replay.diagnostics.front().message == "missing or out-of-order recorded tick");
}

TEST_CASE("replay.battle_trace_distinguishes_a_segment_obstructed_by_stone") {
    const test::TempDir temp;
    auto scenario = test::Duel();
    scenario.obstacles.push_back({-8.f, -2.f, -7.f, 2.f, true});
    auto created = CreateWorld(scenario, 315);
    REQUIRE(created);
    auto &world = created.value;
    world.regiments.front().route = {{{-5.f, 0.f, 0.f}, 0.f}};
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, world, {}));
    for (unsigned i = 0; i < 40; ++i) {
        ++world.tick;
        REQUIRE(trace.Record({}, world));
    }
    REQUIRE(trace.Finish(world));
    std::ifstream rows(temp.path / "ticks.jsonl");
    const std::string contents((std::istreambuf_iterator<char>(rows)), {});
    CHECK(contents.find("blocked_route_segment") != std::string::npos);
    CHECK(contents.find("stationary_on_clear_route") == std::string::npos);
}

TEST_CASE("replay.intent_stall_reports_empty_attack_and_recovers_on_a_new_route") {
    const test::TempDir temp;
    auto created = CreateWorld(test::Duel(), 315);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, world, {}));
    regiment.order = Order{.id = {1}, .recipient = {1}, .type = OrderType::Attack,
                           .target_regiment = {2}, .status = OrderStatus::Active};
    for (unsigned i = 0; i < 60; ++i) {
        ++world.tick;
        if (world.tick == 41) {
            regiment.route = {{{-5.f, 0.f, 0.f}, 0.f}};
            regiment.pose.position.x += .5f;
        }
        REQUIRE(trace.Record({}, world));
    }
    REQUIRE(trace.Finish(world));
    const auto stopped = TraceRow(temp.path, 40);
    REQUIRE(stopped.contains("stalls"));
    CHECK(stopped.at("stalls").at(0).at("reason") == "active_order_without_route");
    CHECK(stopped.at("stalls").at(0).at("first_tick") == 1);
    const auto recovered = TraceRow(temp.path, 41);
    REQUIRE(recovered.contains("stall_recoveries"));
    CHECK(recovered.at("stall_recoveries").at(0).at("tick") == 41);
}

TEST_CASE("replay.intent_stall_gate_crossing_progresses_with_a_stationary_center") {
    const test::TempDir temp;
    auto created = CreateWorld(test::Duel(2), 315);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, world, {}));
    regiment.order = Order{.id = {1}, .recipient = {1}, .type = OrderType::MoveTo,
                           .point = {-2.f, 0.f, 0.f}, .status = OrderStatus::Active};
    regiment.route = {{{-2.f, 0.f, 0.f}, 0.f}};
    regiment.fortress_transit = FortressTransit{.segment = 1, .order = {1},
        .entry = {-6.f, 0.f, 0.f}, .exit = {-5.f, 0.f, 0.f},
        .destination = regiment.route.front()};
    for (unsigned i = 0; i < 40; ++i) {
        ++world.tick;
        if (world.tick == 37)
            FindUnit(world, {1})->pose.position = {-4.f, 0.f, 0.f};
        REQUIRE(trace.Record({}, world));
    }
    REQUIRE(trace.Finish(world));
    const auto window = TraceRow(temp.path, 40);
    CHECK_FALSE(window.contains("stalls"));
    REQUIRE(window.contains("intent_summary"));
    const auto &summary = window.at("intent_summary").at(0);
    CHECK(summary.at("regiment") == 1);
    CHECK(summary.at("phase") == "passage_progress");
    CHECK(summary.at("passed") == 1);
    CHECK(summary.at("queue") == 1);
}

TEST_CASE("replay.intent_stall_classifies_holding_courier_magic_and_melee") {
    const test::TempDir temp;
    auto created = CreateWorld(test::Duel(), 315);
    REQUIRE(created);
    auto &world = created.value;
    auto &regiment = world.regiments.front();
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, world, {}));
    const Order order{.id = {1}, .recipient = {1}, .type = OrderType::Hold,
                      .status = OrderStatus::Active};
    regiment.order = order;
    auto &state = world.command_state.emplace();
    state.hierarchy.nodes.push_back({.id = {1}, .regiment = {1}});
    for (unsigned i = 0; i < 80; ++i) {
        ++world.tick;
        if (world.tick == 21) {
            regiment.order.reset();
            state.communications.messages.push_back({.recipient = {1},
                .channel = command::DeliveryChannel::Courier, .delivery_tick = 41,
                .status = command::DeliveryStatus::InTransit, .payload = command::CommandTask{}});
        } else if (world.tick == 41) {
            auto &attack = regiment.order.emplace(order);
            attack.type = OrderType::Attack;
            attack.target_regiment = {2};
            state.communications.messages.clear();
            world.magic_effects.push_back({.target = {1}, .spell = SpellKind::BookTimeSlow,
                                           .expires_tick = 61, .result = 100});
        } else if (world.tick == 61) {
            world.magic_effects.clear();
            regiment.melee_engaged = true;
        }
        REQUIRE(trace.Record({}, world));
    }
    REQUIRE(trace.Finish(world));
    const auto expected = std::array{"holding", "awaiting_courier", "magic_immobilized", "active_combat"};
    for (size_t i = 0; i < expected.size(); ++i) {
        const auto row = TraceRow(temp.path, 20 * (i + 1));
        CHECK_FALSE(row.contains("stalls"));
        REQUIRE(row.contains("intent_summary"));
        CHECK(row.at("intent_summary").at(0).at("phase") == expected[i]);
    }
}

TEST_CASE("replay.intent_stall_phase_observer_is_filtered_and_preserves_every_state_hash") {
    const test::TempDir temp;
    auto created = CreateWorld(test::Duel(), 315);
    REQUIRE(created);
    auto &observed = created.value;
    auto unobserved = observed;
    io::BattleTraceConfig config;
    config.detailed_regiments = {{1}};
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, observed, config));
    Command advance;
    advance.kind = CommandKind::IssueOrder;
    advance.order = {.recipient = {1}, .type = OrderType::MoveTo, .point = {-2, 0, 0}};
    const std::array input{CommandEnvelope{0, 1, advance}};
    const FlatNavigationService nav;
    for (unsigned i = 0; i < 21; ++i) {
        const auto batch = i ? std::span<const CommandEnvelope>{} : std::span<const CommandEnvelope>{input};
        REQUIRE(Step(unobserved, batch, {}, nav));
        {
            const auto observer = trace.Observer();
            const command::ScopedExecutionObserver capture(observer.get());
            REQUIRE(Step(observed, batch, {}, nav));
        }
        REQUIRE(trace.Record(batch, observed));
        CHECK(StateHash(observed) == StateHash(unobserved));
    }
    REQUIRE(trace.Finish(observed));
    for (const auto tick : {1u, 20u}) {
        const auto row = TraceRow(temp.path, tick);
        REQUIRE(row.contains("execution"));
        CHECK(std::ranges::all_of(row.at("execution"), [=](const auto &event) {
            return event.at("regiment") == 1 && event.at("tick") == tick;
        }));
        const auto formation = std::ranges::find_if(row.at("execution"), [](const auto &event) {
            return event.at("source") == "formation_movement";
        });
        REQUIRE(formation != row.at("execution").end());
        CHECK(formation->at("before").contains("remaining_route_m"));
        CHECK(formation->at("after").at("available_step_m").get<float>() > 0.f);
        CHECK(formation->at("after").at("blocking_regiment").is_null());
        CHECK(formation->at("after").contains("reachable_targets"));
        CHECK(formation->at("after").at("center_step_m").get<float>() > 0.f);
    }
    const auto periodic = TraceRow(temp.path, 20).at("execution");
    for (const auto *source : {"infantry_attachment", "controlled_movement", "magic_support",
                               "shoves", "fire_wall_constraint"}) {
        const auto phase = std::ranges::find_if(periodic, [=](const auto &event) {
            return event.at("source") == source;
        });
        REQUIRE(phase != periodic.end());
        CHECK(phase->at("after").at("available_step_m").is_null());
        CHECK(phase->at("after").at("figures_moved").is_number());
    }
    const auto replay = io::ReplayBattleTrace(temp.path);
    REQUIRE(replay);
    CHECK(replay.value.hash == StateHash(unobserved));
}

TEST_CASE("replay.intent_stall_does_not_inherit_the_replaced_orders_decision") {
    const test::TempDir temp;
    auto created = CreateWorld(test::Duel(), 315);
    REQUIRE(created);
    auto &world = created.value;
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, world, {}));
    auto &regiment = world.regiments.front();
    regiment.order = Order{.id = {1}, .recipient = {1}, .type = OrderType::Attack,
                           .target_regiment = {2}, .status = OrderStatus::Active};
    for (unsigned i = 1; i <= 80; ++i) {
        world.tick = i;
        world.events.clear();
        if (i == 2)
            world.events.push_back({{1}, 1, EventKind::DecisionTrace, {}, {}, {1}, 0, "old attack reasoning"});
        if (i == 41)
            regiment.order->id = {2};
        REQUIRE(trace.Record({}, world));
    }
    REQUIRE(trace.Finish(world));
    const auto previous = TraceRow(temp.path, 40);
    REQUIRE(previous.contains("stalls"));
    CHECK(previous.at("stalls").at(0).at("last_decision") == "old attack reasoning");
    const auto row = TraceRow(temp.path, 80);
    REQUIRE(row.contains("stalls"));
    CHECK(row.at("stalls").at(0).at("revision") == 2);
    CHECK_FALSE(row.at("stalls").at(0).contains("last_decision"));
}

TEST_CASE("replay.intent_stall_combat_reports_reach_during_cooldown") {
    const test::TempDir temp;
    auto scenario = test::Duel();
    bool ranged = false, dagger = false, secondary = false;
    SUBCASE("local melee") {}
    SUBCASE("tactical ranged") { ranged = true; }
    SUBCASE("archer in dagger contact") { dagger = true; }
    SUBCASE("secondary-weapon figure with melee contact") { secondary = true; }
    scenario.rules.local_melee = !ranged;
    scenario.rules.regiment_tactics = ranged || dagger || secondary;
    scenario.regiments[0].pose.position.x = ranged ? -4.f : -.45f;
    scenario.regiments[1].pose.position.x = ranged ? 4.f : .45f;
    for (size_t i = 0; i < scenario.units.size(); ++i) {
        scenario.units[i].pose = scenario.regiments[i].pose;
        scenario.units[i].speed = 0.f;
        scenario.units[i].archer = ranged || dagger;
        scenario.units[i].weapon.range = ranged || dagger ? 24.f : 2.f;
        if (secondary) {
            scenario.units[i].ranged_weapon = RangedWeapon::Javelin;
            scenario.units[i].ranged_attack = WeaponSpec{.range = 24.f};
            scenario.units[i].ammunition = 5;
        }
    }
    auto created = CreateWorld(scenario, 315);
    REQUIRE(created);
    auto &world = created.value;
    std::vector<BattleEvent> attacks;
    BuildCombatEvents(world, attacks);
    const auto ready_attack = std::ranges::find(attacks, UnitId{1}, &BattleEvent::source);
    REQUIRE(ready_attack != attacks.end());
    CHECK(ready_attack->target == UnitId{2});
    CHECK(ready_attack->projectile == ranged);
    FindUnit(world, {1})->ready_tick = 60;
    FindUnit(world, {2})->ready_tick = 60;
    for (auto &unit : world.units) {
        if (unit.archer)
            unit.dagger_ready_tick = 60;
        if (unit.ranged_attack)
            unit.ranged_ready_tick = 60;
    }
    io::BattleTraceConfig config;
    config.detailed_regiments = {{1}};
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, world, config));
    const FlatNavigationService nav;
    auto unobserved = world;
    const auto observer = trace.Observer();
    {
        const command::ScopedExecutionObserver capture(observer.get());
        REQUIRE(Step(world, {}, {}, nav));
    }
    REQUIRE(Step(unobserved, {}, {}, nav));
    CHECK(StateHash(world) == StateHash(unobserved));
    REQUIRE(trace.Record({}, world));
    REQUIRE(trace.Finish(world));
    const auto row = TraceRow(temp.path, 1);
    REQUIRE(row.contains("execution"));
    const auto &events = row.at("execution");
    const auto combat = std::ranges::find_if(events, [](const auto &event) {
        return event.at("source") == "combat";
    });
    REQUIRE(combat != events.end());
    CHECK(combat->at("after").at("reachable_targets") == nlohmann::json::array({2}));
    CHECK(combat->at("after").at("launched_targets").empty());
}

TEST_CASE("replay.intent_stall_combat_respects_forming_corridor_without_cooldown") {
    const test::TempDir temp;
    auto scenario = test::Duel();
    scenario.rules.regiment_tactics = true;
    scenario.units[0].archer = true;
    scenario.units[0].weapon.range = 40.f;
    auto created = CreateWorld(scenario, 315);
    REQUIRE(created);
    auto &world = created.value;
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, world, {.detailed_regiments = {{1}}}));
    std::vector<BattleEvent> attacks;
    BuildCombatEvents(world, attacks);
    REQUIRE(std::ranges::any_of(attacks, [](const auto &attack) { return attack.source == UnitId{1}; }));
    world.regiments.front().march_corridor.emplace().forming = true;
    const auto observer = trace.Observer();
    {
        const command::ScopedExecutionObserver capture(observer.get());
        command::ObserveExecutionPhase(world, command::ExecutionPhase::Combat, false);
        BuildCombatEvents(world, attacks);
        command::ObserveExecutionPhase(world, command::ExecutionPhase::Combat, true);
    }
    CHECK(std::ranges::none_of(attacks, [](const auto &attack) { return attack.source == UnitId{1}; }));
    ++world.tick;
    REQUIRE(trace.Record({}, world));
    REQUIRE(trace.Finish(world));
    const auto row = TraceRow(temp.path, 1);
    REQUIRE(row.contains("execution"));
    CHECK(row.at("execution").at(0).at("after").at("reachable_targets") == nlohmann::json::array());
}

TEST_CASE("replay.intent_stall_reports_the_officers_actual_no_approach_decision") {
    class ClosedNavigation final : public NavigationService {
        PathResult FindPath(const PathRequest &) const override { return {Status::NoPath, {}}; }
    };
    const test::TempDir temp;
    auto scenario = test::Duel(2);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.officers.push_back({{1}, {1}});
    scenario.obstacles.push_back({-1.f, -80.f, 1.f, 80.f, false});
    auto created = CreateWorld(scenario, 315);
    REQUIRE(created);
    auto &world = created.value;
    io::BattleTraceConfig config;
    config.detailed_regiments = {{1}};
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, world, config));
    Command attack;
    attack.kind = CommandKind::IssueOrder;
    attack.order = {.recipient = {1}, .type = OrderType::Attack, .target_regiment = {2}};
    const std::array input{CommandEnvelope{0, 1, attack}};
    const ClosedNavigation blocked;
    for (unsigned i = 0; i < 40; ++i) {
        const auto batch = i ? std::span<const CommandEnvelope>{} : std::span<const CommandEnvelope>{input};
        {
            const auto observer = trace.Observer();
            const command::ScopedExecutionObserver capture(observer.get());
            REQUIRE(Step(world, batch, {}, blocked));
        }
        REQUIRE(trace.Record(batch, world));
    }
    REQUIRE(trace.Finish(world));
    const auto &regiment = *FindRegiment(world, {1});
    REQUIRE(regiment.order);
    CHECK(regiment.order->status == OrderStatus::Active);
    const auto row = TraceRow(temp.path, 40);
    CAPTURE(regiment.ai_action);
    CAPTURE(regiment.route.size());
    CAPTURE(row.dump());
    CHECK(regiment.route.empty());
    REQUIRE(row.contains("stalls"));
    CHECK(row.at("stalls").at(0).at("regiment") == 1);
    CHECK(row.at("stalls").at(0).at("last_decision") == "wait for a clear approach to the enemy line");
    const auto first = TraceRow(temp.path, 1);
    REQUIRE(first.contains("execution"));
    const auto &events = first.at("execution");
    CHECK(std::ranges::any_of(events, [](const auto &event) {
        return event.at("source") == "officers" && event.contains("evaluated_decision") &&
            event.at("evaluated_decision") == "wait for a clear approach to the enemy line";
    }));
}

TEST_CASE("replay.intent_stall_reports_real_fortress_throughput") {
    const test::TempDir temp;
    auto scenario = test::Duel(6);
    const MarchFortress fort{{10.f, 0.f, 0.f}, 10.f, 12.f, .8f, 4.8f,
                             {}, {}, 1};
    scenario.fortress = fort;
    const auto walls = MarchFortressWalls(fort);
    const Obstacle gate_bounds{-2.93f, -1.46f, 2.93f, 1.46f, false};
    scenario.obstacles = {walls[0], walls[1], walls[3],
        {gate_bounds.min_x, walls[2].min_y, gate_bounds.max_x, gate_bounds.min_y, false},
        gate_bounds,
        {gate_bounds.min_x, gate_bounds.max_y, gate_bounds.max_x, walls[2].max_y, false}};
    scenario.siege_segments.push_back({gate_bounds, SiegeSegmentKind::Gate});
    scenario.regiments[1].pose.position = {30.f, 25.f, 0.f};
    for (auto &unit : std::span(scenario.units).subspan(6))
        unit.pose = scenario.regiments[1].pose;
    auto created = CreateWorld(scenario, 315);
    REQUIRE(created);
    auto &world = created.value;
    const auto gate = FortressGateSegment(world);
    REQUIRE(gate);
    REQUIRE(DamageSiegeSegment(world, gate, {1}, SiegeGateHits));
    const FlatNavigationService nav;
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, world, {}));
    Command advance;
    advance.kind = CommandKind::IssueOrder;
    advance.order = {.recipient = {1}, .type = OrderType::MoveTo,
                     .priority = PlayerOrderPriority, .point = {8.f, 0.f, 0.f}};
    const auto &company = *FindRegiment(world, {1});
    const Pose goal{advance.order.point, 0.f};
    REQUIRE(FindFortressTransitRoute(world, company, goal).status == Status::Ok);
    REQUIRE(FindFormationRoute(nav, world, company, goal).status == Status::NoPath);
    const std::array input{CommandEnvelope{0, 1, advance}};
    bool transited = false;
    for (unsigned i = 0; i < 400; ++i) {
        const auto batch = i ? std::span<const CommandEnvelope>{} : std::span<const CommandEnvelope>{input};
        REQUIRE(Step(world, batch, {}, nav));
        REQUIRE(trace.Record(batch, world));
        transited |= bool(FindRegiment(world, {1})->fortress_transit);
    }
    REQUIRE(trace.Finish(world));
    REQUIRE(transited);
    bool progressed = false;
    Vec3 previous{};
    for (Tick tick = 20; tick <= world.tick; tick += 20) {
        const auto row = TraceRow(temp.path, tick);
        const auto &sample = row.at("intent_summary").at(0);
        if (sample.at("phase") == "passage_progress" && sample.at("passed_in_window").get<size_t>() > 0) {
            progressed |= previous == sample.at("position").get<Vec3>();
            if (row.contains("stalls"))
                CHECK(std::ranges::none_of(row.at("stalls"), [](const auto &stall) {
                    return stall.at("regiment") == 1;
                }));
        }
        previous = sample.at("position").get<Vec3>();
    }
    CHECK(progressed);
}

TEST_CASE("replay.battle_trace_replays_paced_melee_from_disk") {
    const test::TempDir temp;
    auto scenario = test::Duel();
    scenario.regiments[0].pose.position.x = 0.f;
    scenario.regiments[1].pose.position.x = 1.f;
    for (size_t i = 0; i < scenario.units.size(); ++i) {
        auto &unit = scenario.units[i];
        unit.pose = scenario.regiments[i].pose;
        unit.health = 100.f;
        unit.weapon.range = 2.f;
        unit.weapon.windup_ticks = 6;
        unit.weapon.cooldown_ticks = 20;
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    world.paced_playback = true;
    const FlatNavigationService nav;
    io::BattleTraceWriter trace;
    REQUIRE(trace.Begin(temp.path, world, {}));
    REQUIRE(Step(world, {}, {}, nav));
    const auto strike = std::ranges::find_if(world.events, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && !event.projectile;
    });
    REQUIRE(strike != world.events.end());
    CHECK(strike->due_tick == strike->tick + 4);
    REQUIRE(trace.Record({}, world));
    REQUIRE(trace.Finish(world));

    const auto replay = io::ReplayBattleTrace(temp.path);
    INFO((replay.diagnostics.empty() ? "" : replay.diagnostics.front().message));
    REQUIRE(replay);
    CHECK(replay.value.complete);
    CHECK(replay.value.hash == StateHash(world));
}
