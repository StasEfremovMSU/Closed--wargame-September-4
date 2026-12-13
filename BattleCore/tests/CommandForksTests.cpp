#include "BattleTrace.h"
#include "CommandForkObjective.h"
#include "CommandForks.h"
#include "JsonBindings.h"
#include "TestSupport.h"
#include "battle/Control.h"
#include "battle/Snapshot.h"
#include "doctest.h"

using namespace battle;
namespace c = battle::command;
using Json = nlohmann::json;

namespace {
struct ForkRecording {
    test::TempDir temp;
    std::filesystem::path trace_dir = temp.path / "trace";
    std::vector<uint64_t> hashes;

    void Record(bool controlled, bool use_grid = true, float defense_radius = 0.f, bool block_stations = false) {
        auto scenario = test::Duel(3);
        scenario.rules.regiment_tactics = scenario.rules.local_melee = true;
        scenario.rules.meeting_engagement = true;
        auto &setup = scenario.command_setup.emplace();
        for (unsigned side = 0; side < 2; ++side) {
            auto &regiment = scenario.regiments[side];
            regiment.pose.position.x = side ? 65.f : -25.f;
            for (unsigned layer = 0; layer < 3; ++layer) {
                const uint64_t id = 3 * side + layer + 1;
                auto &unit = scenario.units[id - 1];
                unit.pose = regiment.pose;
                unit.health = 100;
                unit.weapon.damage = 0;
                scenario.officers.push_back({{id}, unit.id, 2});
                c::CommandNode node;
                node.id = {id};
                node.commander = {id};
                node.team = int32_t(side);
                node.level = layer == 0 ? c::Level::Army : layer == 1 ? c::Level::Group : c::Level::Regiment;
                if (layer)
                    node.parent = {id - 1};
                if (layer < 2)
                    node.children = {{id + 1}};
                else
                    node.regiment = regiment.id;
                setup.hierarchy.nodes.push_back(node);
                c::OfficerProfile profile;
                profile.officer = {id};
                profile.command_radius_m = 30.f;
                setup.hierarchy.officers.push_back(profile);
            }
        }
        c::CommandTask attack;
        attack.recipient = {1};
        attack.action = c::TaskKind::Attack;
        attack.authority.initiative = c::InitiativePolicy::WithinIntent;
        attack.authority.may_change_target = attack.authority.may_pursue = true;
        c::CommandTask defend;
        defend.recipient = {4};
        defend.action = c::TaskKind::Defend;
        defend.intent.objective_position = {65, 0, 0};
        defend.intent.objective_radius_m = defense_radius;
        defend.authority.initiative = c::InitiativePolicy::WithinIntent;
        setup.missions = {attack, defend};
        if (block_stations) {
            scenario.obstacles.push_back({70.f, -3.f, 76.f, 3.f, true});
            scenario.obstacles.push_back({62.f, -11.f, 68.f, -5.f, true});
            scenario.obstacles.push_back({62.f, 5.f, 68.f, 11.f, true});
        }
        auto created = CreateWorld(scenario, 42);
        REQUIRE(created);
        auto &world = created.value;
        if (controlled)
            REQUIRE(AcquireControl(world, {3}) == Status::Ok);
        const GridNavigationService grid(world.scenario.obstacles, 2.f, 96, 48, {-64, -48, 0});
        io::BattleTraceWriter trace;
        const io::BattleTraceConfig config{use_grid ? std::optional(grid.Geometry()) : std::nullopt, {}, true};
        REQUIRE(trace.Begin(trace_dir, world, config));
        hashes.push_back(StateHash(world));
        for (unsigned i = 0; i < 100; ++i) {
            REQUIRE(Step(world, {}, {50, 1, nullptr, true}, grid));
            REQUIRE(trace.Record({}, world));
            hashes.push_back(StateHash(world));
        }
        REQUIRE(trace.Finish(world));
    }
};
} // namespace

TEST_CASE("replay.command_forks_tracks_objective_execution_only_during_its_parent_assignment") {
    c::NodeRuntime actor{.node = {4}};
    c::CommandTask defend;
    defend.id = {10};
    defend.recipient = actor.node;
    defend.action = c::TaskKind::Defend;
    defend.status = c::TaskStatus::Active;
    defend.received_tick = 5;
    defend.expiry_tick = 8;
    actor.orders.push_back(defend);
    actor.memory.active_task = defend.id;
    RegimentState regiment;
    regiment.units = {{1}};
    Order order{.type = OrderType::MoveTo, .status = OrderStatus::Completed};
    Json objective{{"parent_task", defend.id.value}, {"activated_tick", 5}};
    const auto uncontested = [](Vec3, float, int32_t) { return false; };
    io::command_fork::ObserveObjective(objective, 6, regiment, order, actor, uncontested);
    REQUIRE(objective.contains("objective_observed_ticks"));
    CHECK(objective.at("objective_observed_ticks") == 1);
    io::command_fork::ObserveObjective(objective, 8, regiment, order, actor, uncontested);
    CHECK(objective.at("objective_observed_ticks") == 1);
    actor.orders.front().expiry_tick.reset();
    actor.orders.front().recipient = {99};
    io::command_fork::ObserveObjective(objective, 9, regiment, order, actor, uncontested);
    CHECK(objective.at("objective_observed_ticks") == 1);
    actor.orders.front().recipient = actor.node;
    actor.orders.front().status = c::TaskStatus::Cancelled;
    io::command_fork::ObserveObjective(objective, 9, regiment, order, actor, uncontested);
    CHECK(objective.at("objective_observed_ticks") == 1);
    auto replacement = defend;
    replacement.id = {11};
    replacement.action = c::TaskKind::Withdraw;
    replacement.expiry_tick.reset();
    actor.orders.push_back(replacement);
    actor.memory.active_task = replacement.id;
    regiment.melee_engaged = true;
    io::command_fork::ObserveObjective(objective, 10, regiment, order, actor, uncontested);
    CHECK(objective.at("objective_execution") == 1.);
}

TEST_CASE("replay.command_forks_tracks_a_standalone_hold_before_retasking") {
    c::NodeRuntime actor{.node = {4}};
    RegimentState regiment;
    regiment.units = {{1}};
    const Order order{.type = OrderType::Hold, .status = OrderStatus::Active};
    Json objective{{"parent_task", 0}, {"activated_tick", 5}};
    const auto uncontested = [](Vec3, float, int32_t) { return false; };
    io::command_fork::ObserveObjective(objective, 6, regiment, order, actor, uncontested);
    REQUIRE(objective.contains("objective_observed_ticks"));
    CHECK(objective.at("objective_observed_ticks") == 1);
    c::CommandTask defend;
    defend.id = {10};
    defend.recipient = actor.node;
    defend.action = c::TaskKind::Defend;
    defend.status = c::TaskStatus::Active;
    defend.received_tick = 7;
    actor.orders.push_back(defend);
    actor.memory.active_task = defend.id;
    io::command_fork::ObserveObjective(objective, 7, regiment, order, actor, uncontested);
    CHECK(objective.at("objective_observed_ticks") == 1);
}

TEST_CASE("replay.command_forks_measures_area_attainment_and_disputes_targeted_control") {
    c::NodeRuntime actor{.node = {4}};
    c::CommandTask task;
    task.id = {10};
    task.recipient = actor.node;
    task.status = c::TaskStatus::Active;
    task.received_tick = 5;
    task.intent.objective_radius_m = 2.;
    actor.orders.push_back(task);
    actor.memory.active_task = task.id;
    RegimentState regiment;
    regiment.units = {{1}};
    Order order{.type = OrderType::MoveTo, .status = OrderStatus::Active};
    Json execution{{"parent_task", task.id.value}, {"activated_tick", 5}};
    const auto uncontested = [](Vec3, float, int32_t) { return false; };
    const auto contested = [](Vec3, float, int32_t) { return true; };
    SUBCASE("movement requires reaching the area") {
        actor.orders.front().action = c::TaskKind::MoveToArea;
        regiment.pose.position = {3, 0, 0};
        io::command_fork::ObserveObjective(execution, 6, regiment, order, actor, uncontested);
        CHECK(execution.value("objective_execution", -1.) == 0.);
        regiment.pose.position = {};
        io::command_fork::ObserveObjective(execution, 7, regiment, order, actor, uncontested);
        CHECK(execution.value("objective_execution", -1.) == 1.);
    }
    SUBCASE("attack must control the area") {
        actor.orders.front().action = c::TaskKind::Attack;
        io::command_fork::ObserveObjective(execution, 6, regiment, order, actor, contested);
        CHECK(execution.value("objective_execution", -1.) == 0.);
    }
    SUBCASE("an attack with no area leaves progress to the existing order scoring") {
        actor.orders.front().action = c::TaskKind::Attack;
        actor.orders.front().intent.objective_radius_m = 0;
        order.type = OrderType::Attack;
        io::command_fork::ObserveObjective(execution, 6, regiment, order, actor, uncontested);
        CHECK_FALSE(execution.contains("objective_execution"));
    }
}

TEST_CASE("replay.command_forks_replays_an_unmodified_army_control_and_delivers_both_plans") {
    ForkRecording fixture;
    fixture.Record(false);
    const auto out = fixture.temp.path / "out";
    const auto result = io::CollectCommandForks(fixture.trace_dir, out, {0, 60, 35, 1, "fixture", "army"});
    REQUIRE(result);
    REQUIRE(result.value == 1);
    std::ifstream input(out / "command-forks.jsonl");
    std::string line;
    REQUIRE(std::getline(input, line));
    const auto pair = Json::parse(line);
    const auto final_tick = pair.at("horizon_tick").get<Tick>();
    CHECK(pair.at("level") == "army");
    CHECK(pair.at("team") == 0);
    CHECK(pair.at("baseline").at("state_hash") == fixture.hashes.at(final_tick));
    CHECK(pair.at("alternative").at("candidate") != pair.at("baseline").at("candidate"));
    CHECK(pair.at("alternative").at("committed") != pair.at("baseline").at("committed"));
    for (const auto *name : {"baseline", "alternative"}) {
        const auto &branch = pair.at(name);
        REQUIRE(!branch.at("follow_through").empty());
        REQUIRE(branch.at("outcomes").size() == 2);
        for (const auto &outcome : branch.at("outcomes")) {
            CHECK(outcome.at("start_readiness").template get<double>() > 0.);
            CHECK(outcome.at("end_readiness").template get<double>() <= 1.);
            CHECK(outcome.at("routing_living") == 0);
        }
        CHECK(std::ranges::any_of(branch.at("deliveries"), [&](const auto &delivery) {
            if (!delivery.at("root").template get<bool>() || !delivery.contains("received_tick"))
                return false;
            return delivery.at("received_tick").template get<Tick>() > pair.at("decision_tick").get<Tick>();
        }));
    }
}

TEST_CASE("replay.command_forks_does_not_replace_a_player_controlled_subordinate_plan") {
    ForkRecording fixture;
    fixture.Record(true);
    const auto out = fixture.temp.path / "out";
    const auto result = io::CollectCommandForks(fixture.trace_dir, out, {0, 60, 35, 1, "fixture", "army"});
    REQUIRE(result);
    CHECK(result.value == 0);
}

TEST_CASE("replay.command_forks_rejects_a_corrupted_checkpoint_without_output") {
    ForkRecording fixture;
    fixture.Record(false);
    const auto path = fixture.trace_dir / "ticks.jsonl";
    const auto expected = std::to_string(fixture.hashes.at(20));
    std::ifstream file(path);
    std::string rows((std::istreambuf_iterator<char>(file)), {});
    file.close();
    const auto first_hash = rows.find(expected);
    REQUIRE(first_hash != std::string::npos);
    rows.replace(first_hash, expected.size(), "0");
    test::Write(path, rows);
    const auto out = fixture.temp.path / "out";
    const auto result = io::CollectCommandForks(fixture.trace_dir, out, {20, 60, 20, 1});
    REQUIRE_FALSE(result);
    CHECK_FALSE(std::filesystem::exists(out));
    REQUIRE(result.diagnostics.size() == 1);
    CHECK(result.diagnostics.front().message.find("state mismatch at tick 20") != std::string::npos);
}

TEST_CASE("replay.command_forks_requires_the_recorded_grid_without_output") {
    ForkRecording fixture;
    fixture.Record(false, false);
    const auto out = fixture.temp.path / "out";
    const auto result = io::CollectCommandForks(fixture.trace_dir, out, {0, 60});
    REQUIRE_FALSE(result);
    CHECK_FALSE(std::filesystem::exists(out));
    REQUIRE(result.diagnostics.size() == 1);
    CHECK(result.diagnostics.front().message.find("recorded navigation grid") != std::string::npos);
}
TEST_CASE("replay.command_forks_repositions_a_defender_inside_its_assigned_area") {
    ForkRecording fixture;
    fixture.Record(false, true, 18.f);
    const auto out = fixture.temp.path / "out";
    const auto result = io::CollectCommandForks(fixture.trace_dir, out, {20, 50, 25, 2, "fixture", "regiment"});
    REQUIRE(result);
    REQUIRE(result.value > 0);
    std::ifstream input(out / "command-forks.jsonl");
    std::string line;
    bool reaches_defensive_station = false;
    while (std::getline(input, line)) {
        const auto row = Json::parse(line);
        if (row.at("team") != 1)
            continue;
        const auto proposed = row.at("alternative").at("candidate").at("order").get<Order>();
        CHECK(proposed.type == OrderType::MoveTo);
        CHECK(Distance(proposed.point, {65, 0, 0}) <= 18.f);
        for (const auto &execution : row.at("alternative").at("follow_through")) {
            if (!execution.at("direct").get<bool>() || !execution.contains("activated_tick"))
                continue;
            reaches_defensive_station |= execution.at("displacement_m").get<float>() > .1f;
            CHECK(execution.at("objective_observed_ticks").get<unsigned>() > 0);
            CHECK(execution.at("objective_execution").get<double>() == doctest::Approx(1.));
        }
    }
    CHECK(reaches_defensive_station);
}
TEST_CASE("replay.command_forks_delivers_a_reachable_defensive_station_through_group_command") {
    ForkRecording fixture;
    fixture.Record(false, true, 18.f);
    const auto out = fixture.temp.path / "out";
    const auto result = io::CollectCommandForks(fixture.trace_dir, out, {20, 50, 20, 2, "fixture", "group"});
    REQUIRE(result);
    std::ifstream input(out / "command-forks.jsonl");
    std::string line;
    bool defender_received = false;
    while (std::getline(input, line)) {
        const auto row = Json::parse(line);
        if (row.at("team") != 1)
            continue;
        CHECK(row.at("baseline").at("state_hash") == fixture.hashes.at(row.at("horizon_tick").get<Tick>()));
        const auto &alternate = row.at("alternative");
        for (const auto &delivery : alternate.at("deliveries")) {
            if (!delivery.at("root").get<bool>() || !delivery.contains("received_tick"))
                continue;
            const auto task = delivery.at("task").get<c::CommandTask>();
            CHECK(task.action == c::TaskKind::Defend);
            CHECK(Distance(task.intent.objective_position, {65, 0, 0}) <= 18.f);
            CHECK(Distance(task.intent.objective_position, {65, 0, 0}) > 1.f);
            CHECK(delivery.at("received_tick").get<Tick>() > row.at("decision_tick").get<Tick>());
            defender_received = true;
        }
    }
    CHECK(defender_received);
}

TEST_CASE("replay.command_forks_does_not_propose_a_blocked_defensive_station") {
    ForkRecording fixture;
    fixture.Record(false, true, 18.f, true);
    for (const std::string level : {"regiment", "group"}) {
        const auto out = fixture.temp.path / ("out-" + level);
        const auto result = io::CollectCommandForks(fixture.trace_dir, out, {20, 50, 20, 2, "fixture", level});
        REQUIRE(result);
        std::ifstream input(out / "command-forks.jsonl");
        std::string line;
        while (std::getline(input, line))
            CHECK(Json::parse(line).at("team") != 1);
    }
}
