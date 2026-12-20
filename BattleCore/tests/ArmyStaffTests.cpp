#include "TestSupport.h"
#include "JsonBindings.h"
#include "../src/ArmyStaff.h"
#include "battle/Control.h"
#include "battle/Snapshot.h"
#include "doctest.h"

using namespace battle;
namespace c = battle::command;

namespace {
Scenario StaffBattle(bool with_staff = true, bool with_part = false, bool with_guard = false) {
    auto scenario = test::Duel();
    constexpr c::NodeId army{1}, left{2}, right{3}, part{6};
    constexpr UnitId general{20}, adjutant{23};

    auto second = scenario.regiments.front();
    second.id = {3};
    second.pose.position.y = 7.f;
    scenario.regiments.push_back(second);
    auto soldier = scenario.units.front();
    soldier.id = {3};
    soldier.regiment = second.id;
    soldier.pose = second.pose;
    scenario.units.push_back(soldier);
    for (auto &unit : scenario.units) {
        unit.health = 100.f;
        unit.weapon.damage = 0.f;
    }

    auto &hierarchy = scenario.command_setup.emplace().hierarchy;
    const auto add_officer = [&](UnitId id, Vec3 position, bool staff) {
        UnitSpec unit;
        unit.id = id;
        unit.pose.position = position;
        unit.troop = UnitTroop::Mounted;
        unit.speed = staff ? 12.f : .001f;
        unit.health = 15.f;
        unit.weapon.damage = 0.f;
        scenario.units.push_back(unit);
        scenario.officers.push_back({{id.value}, id, staff ? 5u : 1u});
        if (!staff) {
            c::OfficerProfile profile;
            profile.officer = {id.value};
            profile.reevaluation_ticks = 10000;
            hierarchy.officers.push_back(profile);
        }
    };
    add_officer(general, {-19.f, 0.f, 0.f}, false);
    add_officer({21}, {-4.f, -3.f, 0.f}, false);
    add_officer({22}, {-4.f, 6.f, 0.f}, false);
    if (with_staff) {
        add_officer(adjutant, {-21.5f, -1.2f, 0.f}, true);
        hierarchy.support.push_back({{adjutant.value}, army, c::SupportDuty::Adjutant});
    }
    if (with_guard) {
        add_officer({24}, {-17.4f, -1.3f, 0.f}, true);
        hierarchy.support.push_back({{24}, army, c::SupportDuty::Bodyguard});
        scenario.units[1].archer = true;
        scenario.units[1].ranged_weapon = RangedWeapon::Musket;
    }
    const auto parent = with_part ? part : army;
    const auto add_node = [&](c::NodeId id, c::Level level, c::NodeId parent_id, OfficerId officer,
                              std::vector<c::NodeId> children, RegimentId regiment = {}) {
        c::CommandNode node;
        node.id = id;
        node.level = level;
        node.parent = parent_id;
        node.commander = officer;
        node.children = std::move(children);
        node.regiment = regiment;
        hierarchy.nodes.push_back(std::move(node));
    };
    add_node(army, c::Level::Army, {}, {general.value}, with_part ? std::vector{part} : std::vector{left, right});
    add_node(left, c::Level::Group, parent, {21}, {{4}});
    add_node(right, c::Level::Group, parent, {22}, {{5}});
    add_node({4}, c::Level::Regiment, left, {}, {}, {1});
    add_node({5}, c::Level::Regiment, right, {}, {}, {3});
    if (with_part)
        add_node(part, c::Level::Part, army, {}, {left, right});
    return scenario;
}

Scenario StaffBattleWithRegimentOfficers() {
    auto scenario = StaffBattle();
    auto &hierarchy = scenario.command_setup->hierarchy;
    for (auto &node : hierarchy.nodes)
        if (node.level == c::Level::Regiment) {
            const UnitId officer{node.regiment.value};
            scenario.officers.push_back({{officer.value}, officer, 2});
            c::OfficerProfile profile;
            profile.officer = {officer.value};
            hierarchy.officers.push_back(profile);
            node.commander = profile.officer;
        }
    return scenario;
}

CommandEnvelope PlayerGroupOrder(const World &world, c::NodeId recipient, uint64_t sequence) {
    Command command;
    command.kind = CommandKind::IssueCommandTask;
    command.unit = {20};
    auto &task = command.command_task;
    task.issuer = {1};
    task.author = {20};
    task.recipient = recipient;
    task.priority = PlayerOrderPriority;
    task.action = c::TaskKind::HoldArea;
    task.intent.objective_position = {-5.f, 0.f, 0.f};
    return {world.tick, sequence, command};
}

const c::MessageEnvelope *PlayerDispatch(const World &world, c::NodeId id) {
    const auto &messages = world.command_state->communications.messages;
    const auto found = std::ranges::find_if(messages, [&](const auto &message) {
        const auto *task = std::get_if<c::CommandTask>(&message.payload);
        return message.recipient == id && task && task->priority == PlayerOrderPriority;
    });
    return found == messages.end() ? nullptr : &*found;
}

const c::NodeRuntime &OrdersFor(const World &world, c::NodeId node) {
    const auto &nodes = world.command_state->nodes;
    const auto found = std::ranges::find(nodes, node, &c::NodeRuntime::node);
    REQUIRE(found != nodes.end());
    return *found;
}

bool ReceivedPlayerOrder(const World &world, c::NodeId node) {
    return std::ranges::any_of(OrdersFor(world, node).orders, [](const auto &task) {
        return task.priority == PlayerOrderPriority && task.received_tick.has_value();
    });
}
} // namespace

TEST_CASE("runtime.staff_general_recruits_a_real_rider_from_the_closest_owned_cavalry") {
    auto scenario = StaffBattle();
    for (auto &u : scenario.units)
        if (u.regiment == RegimentId{1} || u.regiment == RegimentId{3}) {
            u.troop = UnitTroop::Mounted;
            u.speed = 7.5f;
        }
    for (const auto id : {RegimentId{1}, RegimentId{3}}) {
        auto u = *std::ranges::find(scenario.units, id, &UnitSpec::regiment);
        u.id = {id.value + 10};
        scenario.units.push_back(u);
    }
    auto made = CreateWorld(scenario, 17);
    REQUIRE(made);
    auto &world = made.value;
    Command acquire;
    acquire.kind = CommandKind::AcquireControl;
    acquire.unit = {20};
    REQUIRE(ApplyControlCommand(world, acquire) == Status::Ok);
    CHECK_FALSE(c::InspectArmyAdjutants(world, {21}).has_value());
    const auto initial_staff = c::InspectArmyAdjutants(world, {20});
    REQUIRE(initial_staff);
    CHECK(initial_staff->ready == 1);
    CHECK(initial_staff->donor == RegimentId{1});

    Command recruit;
    recruit.kind = CommandKind::RecruitArmyAdjutant;
    recruit.unit = {20};
    const CommandEnvelope request{world.tick, 1, recruit};
    FlatNavigationService nav;
    REQUIRE(Step(world, {&request, 1}, {}, nav));
    const auto &roster = world.command_state->hierarchy.support;
    REQUIRE(roster.size() == 2);
    const auto &new_assignment = roster.back();
    CHECK(new_assignment.command == c::NodeId{1});
    CHECK(new_assignment.duty == c::SupportDuty::Adjutant);
    const auto &record = world.officers.back();
    CHECK(record.id == new_assignment.officer);
    CHECK(record.role == c::ArmyStaffOfficerRole);
    CHECK((record.unit == UnitId{1} || record.unit == UnitId{11}));
    const auto *rider = FindUnit(world, record.unit);
    REQUIRE(rider);
    CHECK_FALSE(bool(rider->regiment));
    CHECK(rider->speed < FindUnit(world, {23})->speed);
    CHECK(world.regiments[0].units.size() == 1);
    CHECK(world.regiments[0].initial_count == 1);
    CHECK(FindRegiment(world, {3})->units.size() == 2);
    const auto joined_staff = c::InspectArmyAdjutants(world, {20});
    REQUIRE(joined_staff);
    CHECK(joined_staff->recruited == 1);
    CHECK(joined_staff->coming_to_staff == 1);
    CHECK(joined_staff->donor == RegimentId{3});
    CHECK_FALSE(std::ranges::any_of(world.events, [](auto &e) { return e.kind == EventKind::Died; }));
    auto restored = Restore(nlohmann::json::parse(nlohmann::json(Capture(world)).dump()).get<Snapshot>());
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
    const auto previous = rider->pose.position;
    for (int tick = 0; tick < 15; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(Distance(rider->pose.position, FindUnit(world, {20})->pose.position) <
          Distance(previous, FindUnit(world, {20})->pose.position));
    auto *original = FindUnit(world, {23});
    original->alive = false;
    original->health = 0.f;
    original->control = ControlMode::Dead;
    const auto dispatch = PlayerGroupOrder(world, {2}, 2);
    REQUIRE(Step(world, {&dispatch, 1}, {}, nav));
    for (int tick = 0; tick < 200 && !ReceivedPlayerOrder(world, {2}); ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    const auto *message = PlayerDispatch(world, {2});
    REQUIRE(message);
    CHECK(message->courier == rider->id);
    CHECK(message->status == c::DeliveryStatus::Delivered);
}

TEST_CASE("runtime.staff_ai_general_follows_the_army_from_behind") {
    auto scenario = StaffBattle();
    scenario.rules.regiment_tactics = scenario.rules.local_melee = true;
    for (auto &unit : scenario.units)
        if (unit.id == UnitId{20})
            unit.speed = 6.f;
    scenario.regiments[1].pose.position.x = 54.f;
    scenario.units[1].pose = scenario.regiments[1].pose;
    auto created = CreateWorld(scenario, 9);
    REQUIRE(created);
    auto &world = created.value;
    const auto &general = *FindUnit(world, {20});
    auto march = Order{};
    march.recipient = {1};
    march.type = OrderType::MoveTo;
    march.point = {20.f, 0.f, 0.f};
    march.player_direct = true;
    march.priority = PlayerOrderPriority;
    REQUIRE(SubmitOrder(world, march) == Status::Ok);
    march.recipient = {3};
    march.point.y = 7.f;
    REQUIRE(SubmitOrder(world, march) == Status::Ok);
    Order hold;
    hold.recipient = {2};
    hold.type = OrderType::HoldLine;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    FlatNavigationService nav;
    for (int tick = 0; tick < 360; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(world.regiments.front().pose.position.x > 18.f);
    CHECK(general.pose.position.x > 0.f);
    CHECK(general.pose.position.x < world.regiments.front().pose.position.x - 7.f);
}

TEST_CASE("runtime.staff_standard_rides_with_headquarters") {
    auto scenario = StaffBattle(false);
    UnitSpec standard = scenario.units[3];
    standard.id = {23};
    standard.speed = 7.f;
    standard.pose.position = {-21.f, 2.f, 0.f};
    scenario.units.push_back(standard);
    scenario.officers.push_back({{23}, {23}, c::ArmyStaffOfficerRole});
    scenario.command_setup->hierarchy.support.push_back({{23}, {1}, c::SupportDuty::StandardBearer});
    auto created = CreateWorld(scenario, 9);
    REQUIRE(created);
    auto &world = created.value;
    auto &general = *FindUnit(world, {20});
    general.pose.position.x -= 5.f;
    FlatNavigationService nav;
    for (int tick = 0; tick < 40; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    const auto &bearer = *FindUnit(world, {23});
    CHECK(Distance(bearer.pose.position, general.pose.position) < 4.f);
    CHECK(bearer.pose.position.x < -23.f);
}

TEST_CASE("runtime.staff_orders_reach_only_the_selected_group_when_the_rider_arrives") {
    auto created = CreateWorld(StaffBattle(), 17);
    REQUIRE(created.status == Status::Ok);
    auto &world = created.value;
    const auto start = FindUnit(world, {23})->pose.position;
    const auto request = PlayerGroupOrder(world, {2}, 1);
    FlatNavigationService navigation;

    REQUIRE(Step(world, std::span(&request, 1), {}, navigation));
    const auto *dispatch = PlayerDispatch(world, {2});
    REQUIRE(dispatch);
    CHECK(dispatch->channel == c::DeliveryChannel::Courier);
    CHECK(dispatch->status == c::DeliveryStatus::InTransit);
    CHECK(dispatch->courier == UnitId{23});
    CHECK_FALSE(ReceivedPlayerOrder(world, {2}));
    CHECK(Distance(FindUnit(world, {23})->pose.position, start) > .01f);
    auto saved = Restore(Capture(world));
    REQUIRE(saved);
    CHECK(StateHash(saved.value) == StateHash(world));

    for (int i = 0; i < 75 && !ReceivedPlayerOrder(world, {2}); ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    REQUIRE(ReceivedPlayerOrder(world, {2}));
    REQUIRE(PlayerDispatch(world, {2}));
    CHECK(PlayerDispatch(world, {2})->status == c::DeliveryStatus::Delivered);
    CHECK_FALSE(ReceivedPlayerOrder(world, {3}));
    CHECK(Distance(FindUnit(world, {23})->pose.position, FindUnit(world, {21})->pose.position) < 3.f);
}

TEST_CASE("runtime.scoped_attack_dispatches_army_groups_through_their_staff_courier") {
    bool hold_first = true;
    bool completed_maneuver = false;
    SUBCASE("earlier direct hold at the same tick") {}
    SUBCASE("later direct hold at the same tick") { hold_first = false; }
    SUBCASE("earlier completed direct maneuver") { completed_maneuver = true; }
    auto created = CreateWorld(StaffBattleWithRegimentOfficers(), 17);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {20}) == Status::Ok);
    FlatNavigationService navigation;
    REQUIRE(Step(world, {}, {}, navigation));
    Order old_hold;
    old_hold.issuer = {20};
    old_hold.recipient = {1};
    old_hold.priority = PlayerOrderPriority;
    old_hold.type = completed_maneuver ? OrderType::MoveTo : OrderType::Hold;
    old_hold.point = world.regiments[0].pose.position;
    old_hold.created_tick = old_hold.delivery_tick = world.tick;
    Command hold;
    hold.kind = CommandKind::IssueOrder;
    hold.unit = {20};
    hold.order = old_hold;
    const auto plan = c::PlanScopedAttacks(world, navigation, {20});
    REQUIRE(plan.size() == 2);
    std::vector<CommandEnvelope> commands;
    if (hold_first)
        commands.push_back({world.tick, 1, hold});
    for (const auto &packet : plan) {
        CHECK(packet.kind == CommandKind::IssueCommandTask);
        CHECK(packet.command_task.action == c::TaskKind::Attack);
        CHECK(packet.command_task.intent.target_regiment == RegimentId{2});
        commands.push_back({world.tick, commands.size() + 1, packet});
    }
    if (!hold_first)
        commands.push_back({world.tick, commands.size() + 1, hold});
    REQUIRE(Step(world, commands, {}, navigation));
    REQUIRE(world.regiments[0].order);
    const auto prior_id = world.regiments[0].order->id;
    REQUIRE(world.regiments[0].order->player_direct);
    if (completed_maneuver)
        REQUIRE(world.regiments[0].order->status == OrderStatus::Completed);
    for (const auto group : {c::NodeId{2}, c::NodeId{3}}) {
        const auto *dispatch = PlayerDispatch(world, group);
        REQUIRE(dispatch);
        CHECK(dispatch->channel == c::DeliveryChannel::Courier);
        CHECK_FALSE(ReceivedPlayerOrder(world, group));
    }
    auto restored = Restore(nlohmann::json::parse(nlohmann::json(Capture(world)).dump()).get<Snapshot>());
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
    for (int i = 0; i < 160 && !ReceivedPlayerOrder(world, {2}); ++i) {
        REQUIRE(Step(world, {}, {}, navigation));
        REQUIRE(Step(restored.value, {}, {}, navigation));
    }
    CHECK(StateHash(restored.value) == StateHash(world));
    REQUIRE(ReceivedPlayerOrder(world, {2}));
    const bool earlier_order_survived = world.regiments[0].order->id == prior_id &&
        (world.regiments[0].order->status == OrderStatus::Active ||
         world.regiments[0].order->status == OrderStatus::Completed);
    CHECK(earlier_order_survived != hold_first);
}

TEST_CASE("runtime.scoped_courier_attack_supersedes_an_earlier_courier_hold") {
    bool new_direct = false;
    bool overtakes_hold = false;
    SUBCASE("attack replaces the courier hold") {}
    SUBCASE("a still newer direct order is preserved") { new_direct = true; }
    SUBCASE("a fast attack courier overtakes the slow hold courier") { overtakes_hold = true; }
    auto scenario = StaffBattleWithRegimentOfficers();
    if (overtakes_hold) {
        auto rider = scenario.units.back();
        scenario.units.back().speed = 2.f;
        rider.id = {24};
        rider.pose.position.y = 1.2f;
        scenario.units.push_back(rider);
        scenario.officers.push_back({{24}, {24}, 5});
        scenario.command_setup->hierarchy.support.push_back({{24}, {1}, c::SupportDuty::Adjutant});
    }
    auto created = CreateWorld(scenario, 17);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {20}) == Status::Ok);
    FlatNavigationService navigation;
    const c::NodeId group{2};
    const auto hold = PlayerGroupOrder(world, group, 1);
    REQUIRE(Step(world, std::span(&hold, 1), {}, navigation));
    REQUIRE(PlayerDispatch(world, group));
    CHECK_FALSE(ReceivedPlayerOrder(world, group));

    const auto plan = c::PlanScopedAttacks(world, navigation, {20});
    const auto attack = std::ranges::find_if(plan, [&](const auto &command) {
        return command.kind == CommandKind::IssueCommandTask && command.command_task.recipient == group;
    });
    REQUIRE(attack != plan.end());
    std::vector<CommandEnvelope> commands{{world.tick, 2, *attack}};
    if (new_direct) {
        Command latest;
        latest.kind = CommandKind::IssueOrder;
        latest.unit = {20};
        latest.order.issuer = {20};
        latest.order.recipient = {1};
        latest.order.type = OrderType::HoldLine;
        latest.order.point = world.regiments[0].pose.position;
        latest.order.priority = PlayerOrderPriority;
        latest.order.created_tick = latest.order.delivery_tick = world.tick;
        commands.push_back({world.tick, 3, latest});
    }
    REQUIRE(Step(world, commands, {}, navigation));
    const auto received = [&](c::TaskKind action) -> const c::CommandTask * {
        const auto &orders = OrdersFor(world, group).orders;
        const auto found = std::ranges::find_if(orders, [&](const auto &task) {
            return task.action == action && task.priority == PlayerOrderPriority && task.received_tick;
        });
        return found != orders.end() ? &*found : nullptr;
    };
    auto restored = Restore(nlohmann::json::parse(nlohmann::json(Capture(world)).dump()).get<Snapshot>());
    REQUIRE(restored);
    bool courier_hold = false;
    for (int i = 0; i < 500 && (!received(c::TaskKind::HoldArea) || !received(c::TaskKind::Attack)); ++i) {
        REQUIRE(Step(world, {}, {}, navigation));
        REQUIRE(Step(restored.value, {}, {}, navigation));
        const auto &order = world.regiments[0].order;
        courier_hold |= order && order->type == OrderType::Hold && order->player_direct &&
            order->status == OrderStatus::Active;
    }
    CHECK(StateHash(restored.value) == StateHash(world));
    const auto* sent_attack = received(c::TaskKind::Attack);
    const auto* sent_hold = received(c::TaskKind::HoldArea);
    REQUIRE(sent_attack);
    REQUIRE(sent_hold);
    CHECK((*sent_attack->received_tick < *sent_hold->received_tick) == overtakes_hold);
    const auto &current = world.regiments[0].order;
    if (new_direct) {
        REQUIRE(current);
        CHECK(current->type == OrderType::HoldLine);
        CHECK(current->status == OrderStatus::Active);
    } else {
        CHECK(courier_hold != overtakes_hold);
        CHECK_FALSE((current && current->player_direct && current->status == OrderStatus::Active));
    }
}

TEST_CASE("runtime.staff_queues_the_second_group_until_an_adjutant_returns") {
    auto created = CreateWorld(StaffBattle(), 17);
    REQUIRE(created);
    auto &world = created.value;
    const CommandEnvelope requests[] = {PlayerGroupOrder(world, {2}, 1), PlayerGroupOrder(world, {3}, 2)};
    FlatNavigationService navigation;
    REQUIRE(Step(world, requests, {}, navigation));
    REQUIRE(PlayerDispatch(world, {3}));
    CHECK(PlayerDispatch(world, {3})->status == c::DeliveryStatus::Queued);
    REQUIRE(Restore(Capture(world)));

    for (int i = 0; i < 75 && !ReceivedPlayerOrder(world, {2}); ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    REQUIRE(ReceivedPlayerOrder(world, {2}));
    REQUIRE(PlayerDispatch(world, {3}));
    CHECK(PlayerDispatch(world, {3})->status == c::DeliveryStatus::Queued);

    for (int i = 0; i < 95 && !ReceivedPlayerOrder(world, {3}); ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(ReceivedPlayerOrder(world, {3}));
}

TEST_CASE("runtime.staff_group_hold_stops_following_at_the_post_reached_on_delivery") {
    auto created = CreateWorld(StaffBattle(), 17);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {20}) == Status::Ok);
    Command follow;
    follow.kind = CommandKind::SetRegimentFollowing;
    follow.unit = {20};
    follow.regiment = {1};
    follow.follow_enabled = true;
    REQUIRE(ApplyControlCommand(world, follow) == Status::Ok);
    const auto request = PlayerGroupOrder(world, {2}, 1);
    auto *regiment = FindRegiment(world, {1});
    FlatNavigationService navigation;
    REQUIRE(Step(world, std::span(&request, 1), {}, navigation));
    CHECK(regiment->following_officer == UnitId{20});
    Vec3 post{};
    for (int i = 0; i < 75 && !ReceivedPlayerOrder(world, {2}); ++i) {
        post = regiment->pose.position;
        REQUIRE(Step(world, {}, {}, navigation));
    }
    REQUIRE(ReceivedPlayerOrder(world, {2}));
    CHECK_FALSE(regiment->following_officer);
    REQUIRE(regiment->order);
    CHECK(regiment->order->type == OrderType::Hold);
    CHECK(regiment->order->point == post);
    CHECK(regiment->order->player_direct);
}

TEST_CASE("runtime.staff_loses_a_dispatch_when_its_adjutant_is_killed") {
    auto created = CreateWorld(StaffBattle(), 17);
    REQUIRE(created);
    auto &world = created.value;
    const auto request = PlayerGroupOrder(world, {2}, 1);
    FlatNavigationService navigation;
    REQUIRE(Step(world, std::span(&request, 1), {}, navigation));
    REQUIRE(PlayerDispatch(world, {2}));
    REQUIRE(PlayerDispatch(world, {2})->status == c::DeliveryStatus::InTransit);

    world.attacks.push_back({{world.next_event_id++}, {2}, {23}, world.tick + 1, 30.f, true, 20.f, true});
    REQUIRE(Step(world, {}, {}, navigation));
    REQUIRE_FALSE(FindUnit(world, {23})->alive);
    REQUIRE(Step(world, {}, {}, navigation));
    CHECK(PlayerDispatch(world, {2})->status == c::DeliveryStatus::Lost);
    CHECK_FALSE(ReceivedPlayerOrder(world, {2}));
}

TEST_CASE("runtime.staff_can_be_dispatched_when_the_general_is_against_the_field_boundary") {
    auto scenario = StaffBattle();
    scenario.field_bounds = TerrainFieldBounds{19.f, 15.f};
    auto created = CreateWorld(scenario, 17);
    REQUIRE(created);
    auto &world = created.value;
    FindUnit(world, {23})->pose.position.x = -18.7f;
    const auto request = PlayerGroupOrder(world, {2}, 1);
    FlatNavigationService navigation;
    REQUIRE(Step(world, std::span(&request, 1), {}, navigation));
    REQUIRE(PlayerDispatch(world, {2}));
    CHECK(PlayerDispatch(world, {2})->status == c::DeliveryStatus::InTransit);
}

TEST_CASE("runtime.staff_army_ai_uses_couriers_for_group_tasks") {
    auto created = CreateWorld(StaffBattle(), 17);
    REQUIRE(created);
    auto &world = created.value;
    c::CommandTask mission;
    mission.recipient = {1};
    mission.action = c::TaskKind::MoveToArea;
    mission.intent.objective_position = {4.f, 0.f, 0.f};
    REQUIRE(c::SubmitTask(world, mission).value);
    FlatNavigationService navigation;
    REQUIRE(Step(world, {}, {}, navigation));
    const auto &messages = world.command_state->communications.messages;
    const auto dispatch = std::ranges::find_if(messages, [](const auto &message) {
        return message.sender == c::NodeId{1} && std::holds_alternative<c::CommandTask>(message.payload);
    });
    REQUIRE(dispatch != messages.end());
    CHECK(dispatch->channel == c::DeliveryChannel::Courier);
    CHECK_FALSE(dispatch->status == c::DeliveryStatus::Delivered);
}

TEST_CASE("runtime.staff_opening_assignments_follow_the_prebattle_briefing") {
    auto scenario = StaffBattle();
    c::CommandTask briefing;
    briefing.recipient = {1};
    briefing.action = c::TaskKind::MoveToArea;
    briefing.intent.objective_position = {4.f, 0.f, 0.f};
    scenario.command_setup->missions.push_back(briefing);
    auto created = CreateWorld(scenario, 17);
    REQUIRE(created);
    auto &world = created.value;
    FlatNavigationService navigation;
    REQUIRE(Step(world, {}, {}, navigation));
    const auto &messages = world.command_state->communications.messages;
    const auto dispatch = std::ranges::find_if(messages, [](const auto &message) {
        return message.sender == c::NodeId{1} && std::holds_alternative<c::CommandTask>(message.payload);
    });
    REQUIRE(dispatch != messages.end());
    CHECK(dispatch->channel == c::DeliveryChannel::Signal);
    REQUIRE(Step(world, {}, {}, navigation));
    CHECK(std::ranges::any_of(OrdersFor(world, {2}).orders, [](const auto &task) {
        return task.issuer == c::NodeId{1} && task.received_tick.has_value();
    }));
}

TEST_CASE("runtime.staff_authored_attack_can_act_on_first_contact_during_briefing") {
    Tick contact_tick = 4;
    auto expected_channel = c::DeliveryChannel::Signal;
    SUBCASE("Contact arrives during the opening reports") {}
    SUBCASE("Contact arrives after the opening reports") {
        contact_tick = 15;
        expected_channel = c::DeliveryChannel::Courier;
    }
    auto scenario = StaffBattle();
    scenario.regiments[1].pose.position.x = 100.f;
    scenario.units[1].pose = scenario.regiments[1].pose;
    auto &setup = *scenario.command_setup;
    setup.hierarchy.officers.front().reevaluation_ticks = 1;
    c::CommandTask briefing;
    briefing.recipient = {1};
    briefing.action = c::TaskKind::Attack;
    briefing.intent.target_regiment = {2};
    briefing.intent.objective_position = {10.f, 0.f, 0.f};
    briefing.authority.initiative = c::InitiativePolicy::WithinIntent;
    briefing.authority.may_change_target = briefing.authority.may_pursue = true;
    setup.missions.push_back(briefing);

    auto created = CreateWorld(scenario, 17);
    REQUIRE(created);
    auto &world = created.value;
    FlatNavigationService navigation;
    while (world.tick < contact_tick)
        REQUIRE(Step(world, {}, {}, navigation));
    auto *enemy = FindRegiment(world, {2});
    enemy->pose.position.x = 10.f;
    auto *scout = FindUnit(world, {2});
    scout->pose = scout->slot = enemy->pose;
    REQUIRE(Step(world, {}, {}, navigation));

    const auto &messages = world.command_state->communications.messages;
    const auto attack = std::ranges::find_if(messages, [&](const auto &message) {
        const auto *task = std::get_if<c::CommandTask>(&message.payload);
        return message.created_tick == contact_tick && message.sender == c::NodeId{1} &&
               task && task->action == c::TaskKind::Attack && task->intent.target_regiment == RegimentId{2};
    });
    REQUIRE(attack != messages.end());
    CHECK(attack->channel == expected_channel);
}

TEST_CASE("runtime.staff_leaves_legacy_and_intermediate_command_links_immediate") {
    bool with_part = false;
    SUBCASE("No staff assigned") {}
    SUBCASE("Army has staff but sends to its intermediate command") { with_part = true; }

    auto created = CreateWorld(StaffBattle(with_part, with_part), 17);
    REQUIRE(created);
    auto &world = created.value;
    const c::NodeId recipient{with_part ? 6u : 2u};
    const auto request = PlayerGroupOrder(world, recipient, 1);
    FlatNavigationService navigation;
    REQUIRE(Step(world, std::span(&request, 1), {}, navigation));
    CHECK(ReceivedPlayerOrder(world, recipient));
    CHECK_FALSE(PlayerDispatch(world, recipient));
}

TEST_CASE("runtime.staff_guard_follows_the_general") {
    auto created = CreateWorld(StaffBattle(true, false, true), 17);
    REQUIRE(created);
    auto &world = created.value;
    const auto start = FindUnit(world, {24})->pose.position;
    auto *general = FindUnit(world, {20});
    general->pose.position = {-26.f, 7.f, 0.f};
    FlatNavigationService navigation;
    for (int i = 0; i < 45; ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(Distance(FindUnit(world, {24})->pose.position, start) > 5.f);
    CHECK(Distance(FindUnit(world, {24})->pose.position, general->pose.position) < 3.f);
}

TEST_CASE("runtime.staff_bodyguards_screen_the_nearest_visible_threat_without_moving_the_standard_or_aides") {
    auto scenario = StaffBattle(true, false, true);
    for (uint64_t id = 25; id <= 28; ++id) {
        auto staff = scenario.units.back();
        staff.id = {id};
        const auto duty = id == 28 ? c::SupportDuty::StandardBearer : c::SupportDuty::Bodyguard;
        scenario.units.push_back(staff);
        scenario.officers.push_back({{id}, {id}, c::ArmyStaffOfficerRole});
        scenario.command_setup->hierarchy.support.push_back({{id}, {1}, duty});
    }
    auto enemy = scenario.units[1];
    enemy.id = {29};
    scenario.units.push_back(enemy);
    auto created = CreateWorld(scenario, 17);
    REQUIRE(created);
    auto &world = created.value;
    auto &general = *FindUnit(world, {20});
    auto &nearby = *FindUnit(world, enemy.id);
    nearby.pose.position = general.pose.position + Vec3{0.f, 8.f, 0.f};
    const FlatNavigationService nav;
    const auto ride = [&](int ticks) {
        for (int tick = 0; tick < ticks; ++tick) {
            ++world.tick;
            c::AdvanceArmyStaff(world, nav);
        }
    };
    const auto check_screen = [&](Vec3 direction, uint64_t first = 24) {
        for (uint64_t i = first; i <= 27; ++i) {
            const auto pose = FindUnit(world, {i})->pose;
            CHECK(Dot(pose.position - general.pose.position, direction) > .5f);
            CHECK(Distance(pose.position, general.pose.position) < 3.f);
            CHECK(Dot(Forward(pose.yaw), direction) > .95f);
            for (auto j = first; j < i; ++j)
                CHECK(Distance(pose.position, FindUnit(world, {j})->pose.position) > .75f);
        }
        CHECK(Distance(FindUnit(world, {23})->pose.position, general.pose.position + Vec3{-2.5f,-1.2f,0.f}) < .1f);
        CHECK(Distance(FindUnit(world, {28})->pose.position, general.pose.position + Vec3{-1.3f,2.1f,0.f}) < .1f);
    };
    ride(40);
    check_screen({0.f, 1.f, 0.f});
    const auto still = FindUnit(world, {24})->pose;
    ride(5);
    CHECK(FindUnit(world, {24})->pose == still);
    SUBCASE("a flank change and losses leave the remaining guards in front") {
        auto &lost = *FindUnit(world, {24});
        lost.alive = false;
        lost.control = ControlMode::Dead;
        auto &detached = *FindUnit(world, {25});
        detached.control = ControlMode::PlayerControlled;
        const auto held = detached.pose;
        nearby.pose.position = general.pose.position - Vec3{8.f, 0.f, 0.f};
        const auto before = FindUnit(world, {26})->pose;
        ride(1);
        const auto after = FindUnit(world, {26})->pose;
        CHECK(Distance(after.position, before.position) <= .601f);
        CHECK(std::abs(after.yaw - before.yaw) <= .201f);
        for (int i = 0; i < 40; ++i) {
            general.pose.position.x -= .05f;
            ride(1);
        }
        CHECK(detached.pose == held);
        check_screen({-1.f, 0.f, 0.f}, 26);
    }
    SUBCASE("smoke hides the closest rider and a barrier hides the other") {
        world.smoke.push_back({general.pose.position + Vec3{0.f, 5.f, 0.f}, 1.f, world.tick + 100});
        ride(40);
        check_screen({1.f, 0.f, 0.f});
        world.scenario.obstacles.push_back({-6.f, -1.f, -4.f, 1.f});
        ride(40);
        CHECK(FindUnit(world, {26})->pose.position.x < general.pose.position.x);
    }
    SUBCASE("the screen relaxes when the enemy routs and reforms when it rallies") {
        auto &opponent = *FindRegiment(world, {2});
        opponent.panic = true;
        ride(40);
        CHECK(FindUnit(world, {26})->pose.position.x < general.pose.position.x);
        opponent.panic = false;
        ride(40);
        check_screen({0.f, 1.f, 0.f});
    }
}

TEST_CASE("runtime.staff_six_guards_keep_separate_posts_on_the_threat_side") {
    auto scenario = StaffBattle(true, false, true);
    for (uint64_t id = 25; id <= 29; ++id) {
        auto guard = scenario.units.back();
        guard.id = {id};
        scenario.units.push_back(guard);
        scenario.officers.push_back({{id}, {id}, c::ArmyStaffOfficerRole});
        scenario.command_setup->hierarchy.support.push_back({{id}, {1}, c::SupportDuty::Bodyguard});
    }
    auto created = CreateWorld(scenario, 17);
    REQUIRE(created);
    auto &world = created.value;
    const auto origin = FindUnit(world, {20})->pose.position;
    FindUnit(world, {2})->pose.position = origin + Vec3{0.f, -8.f, 0.f};
    const FlatNavigationService nav;
    for (int tick = 0; tick < 40; ++tick) {
        ++world.tick;
        c::AdvanceArmyStaff(world, nav);
    }
    for (uint64_t i = 24; i <= 29; ++i) {
        const auto position = FindUnit(world, {i})->pose.position;
        CAPTURE(i);
        CHECK(origin.y - position.y > .5f);
        CHECK(Distance(position, origin) < 3.f);
        for (auto j = 24u; j < i; ++j)
            CHECK(Distance(position, FindUnit(world, {j})->pose.position) > .9f);
    }
}

TEST_CASE("runtime.staff_guard_can_die_from_ordinary_ball_damage_without_immunizing_the_general") {
    auto created = CreateWorld(StaffBattle(true, false, true), 17);
    REQUIRE(created);
    auto &world = created.value;
    auto *general = FindUnit(world, {20});
    auto *guard = FindUnit(world, {24});
    general->health = 100.f;
    for (int i = 0; i < 50; ++i)
        world.attacks.push_back({{world.next_event_id++}, {2}, {20}, 1, 2.f, true, 80.f, true});
    FlatNavigationService navigation;
    REQUIRE(Step(world, {}, {}, navigation));
    CHECK_FALSE(guard->alive);
    CHECK(general->alive);
    CHECK(general->health < 100.f);
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::Died && event.target == UnitId{24};
    }));
    world.attacks.push_back({{world.next_event_id++}, {2}, {20}, 2, 100.f, true, 80.f, true});
    REQUIRE(Step(world, {}, {}, navigation));
    CHECK_FALSE(general->alive);
}

TEST_CASE("runtime.staff_is_exposed_to_live_musket_fire_only_in_a_staffed_battle") {
    bool staffed = true;
    bool tactics = true;
    SUBCASE("Tactical firearm aiming") {}
    SUBCASE("Local combat without tactical aiming") { tactics = false; }
    SUBCASE("Legacy independent commander") { staffed = false; }

    auto scenario = StaffBattle(staffed, false, staffed);
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = tactics;
    scenario.regiments[1].pose = {{-12.f, 0.f, 0.f}, Pi};
    scenario.units[1].pose = scenario.regiments[1].pose;
    scenario.units[1].archer = true;
    scenario.units[1].ranged_weapon = RangedWeapon::Musket;
    auto &weapon = scenario.units[1].weapon;
    weapon.range = 40.f;
    weapon.damage = 20.f;
    weapon.projectile_speed_mps = 300.f;
    weapon.cooldown_ticks = 1;
    weapon.base_accuracy = 1.f;
    for (auto &regiment : scenario.regiments)
        if (regiment.team == 0) {
            regiment.pose.position.x -= 35.f;
            for (auto &unit : scenario.units)
                if (unit.regiment == regiment.id)
                    unit.pose = regiment.pose;
        }
    auto created = CreateWorld(scenario, 17);
    REQUIRE(created);
    auto &world = created.value;
    auto *general = FindUnit(world, {20});
    general->health = 1000.f;
    REQUIRE(AcquireControl(world, {2}) == Status::Ok);
    Command aim;
    aim.kind = CommandKind::AttackControlledUnit;
    aim.unit = {2};
    aim.target = {20};
    REQUIRE(ApplyControlCommand(world, aim) == Status::Ok);
    FlatNavigationService navigation;
    bool launched = false, escort_loss = false;
    for (int i = 0; i < 100 && (!escort_loss || general->health == 1000.f); ++i) {
        REQUIRE(Step(world, {}, {}, navigation));
        for (const auto &event : world.events) {
            launched |= event.kind == EventKind::AttackLaunched && event.source == UnitId{2} &&
                        event.target == UnitId{20} && event.projectile;
            escort_loss |= event.kind == EventKind::Died && event.source == UnitId{2} &&
                           event.target == UnitId{24};
        }
    }
    CHECK(launched == staffed);
    CHECK(escort_loss == staffed);
    CHECK((general->health < 1000.f) == staffed);
}

TEST_CASE("runtime.staff_directive_reaches_only_the_selected_group_after_courier_delivery") {
    auto made = CreateWorld(StaffBattleWithRegimentOfficers(), 17);
    REQUIRE(made);
    auto &world = made.value;
    Command acquire;
    acquire.kind = CommandKind::AcquireControl;
    acquire.unit = {20};
    REQUIRE(ApplyControlCommand(world, acquire) == Status::Ok);
    const auto plan = c::PlanStaffOrders(world, {20}, c::StaffDirective::GeneralDefend,
                                         {1}, Vec3{-8, -4, 0}, {});
    REQUIRE(plan.size() == 1);
    CHECK(plan.front().command_task.recipient == c::NodeId{2});
    const CommandEnvelope envelope{world.tick, 1, plan.front()};
    FlatNavigationService nav;
    REQUIRE(Step(world, {&envelope, 1}, {}, nav));
    CHECK_FALSE(ReceivedPlayerOrder(world, {2}));
    for (int tick = 0; tick < 200 && !ReceivedPlayerOrder(world, {4}); ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(ReceivedPlayerOrder(world, {2}));
    CHECK(ReceivedPlayerOrder(world, {4}));
    CHECK_FALSE(ReceivedPlayerOrder(world, {3}));
    CHECK_FALSE(ReceivedPlayerOrder(world, {5}));
    const auto restored = Restore(nlohmann::json::parse(nlohmann::json(Capture(world)).dump()).get<Snapshot>());
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
}

namespace {
Scenario TwoRegimentStaffGroup(bool local_signals = false) {
    auto scenario = StaffBattleWithRegimentOfficers();
    scenario.rules.local_player_signals = local_signals;
    auto &nodes = scenario.command_setup->hierarchy.nodes;
    std::ranges::find(nodes, c::NodeId{1}, &c::CommandNode::id)->children = {{2}};
    std::ranges::find(nodes, c::NodeId{2}, &c::CommandNode::id)->children = {{4}, {5}};
    std::ranges::find(nodes, c::NodeId{5}, &c::CommandNode::id)->parent = {2};
    std::erase_if(nodes, [](const auto &node) { return node.id == c::NodeId{3}; });
    const auto second = std::ranges::find(scenario.units, UnitId{3}, &UnitSpec::id);
    second->archer = true;
    second->ranged_weapon = RangedWeapon::Musket;
    second->weapon.range = 60;
    const auto first = std::ranges::find(scenario.units, UnitId{1}, &UnitSpec::id);
    first->pose.position = {-5, -4, 0};
    second->pose.position = {-5, 6, 0};
    std::ranges::find(scenario.regiments, RegimentId{1}, &RegimentSpec::id)->pose = first->pose;
    std::ranges::find(scenario.regiments, RegimentId{3}, &RegimentSpec::id)->pose = second->pose;
    return scenario;
}

void DispatchStaff(World &world, const NavigationService &nav, c::StaffDirective directive, uint64_t sequence,
                   RegimentId selected = {1}, std::optional<Vec3> point = {}, RegimentId enemy = {}) {
    const auto packets = c::PlanStaffOrders(world, world.controlled, directive, selected, point, enemy);
    REQUIRE(packets.size() == 1);
    const CommandEnvelope envelope{world.tick, sequence, packets.front()};
    REQUIRE(Step(world, {&envelope, 1}, {}, nav));
}

void StepStaff(World &world, const NavigationService &nav, int ticks = 50) {
    for (int tick = 0; tick < ticks; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
}

void ControlStaff(World &world, UnitId id) {
    Command acquire;
    acquire.kind = CommandKind::AcquireControl;
    acquire.unit = id;
    REQUIRE(ApplyControlCommand(world, acquire) == Status::Ok);
}
} // namespace

TEST_CASE("runtime.staff_assault_assigns_the_second_regiment_its_explicit_role") {
    auto directive = c::StaffDirective::GroupAssault;
    auto expected_role = c::StaffDirective::RegimentFocus;
    auto expected_task = c::TaskKind::HoldArea;
    SUBCASE("covering fire") {}
    SUBCASE("advance in support") {
        directive = c::StaffDirective::GroupAssaultAdvance;
        expected_role = c::StaffDirective::RegimentAssignment;
        expected_task = c::TaskKind::Support;
    }
    SUBCASE("wait at the reserve post") {
        directive = c::StaffDirective::GroupAssaultWait;
        expected_role = c::StaffDirective::RegimentReserve;
        expected_task = c::TaskKind::Reserve;
    }
    auto made = CreateWorld(TwoRegimentStaffGroup(), 17);
    REQUIRE(made);
    auto &world = made.value;
    ControlStaff(world, {21});
    FlatNavigationService nav;
    DispatchStaff(world, nav, directive, 1, {1}, {}, {2});
    StepStaff(world, nav);
    const auto &tasks = OrdersFor(world, {2}).sent_tasks;
    REQUIRE(tasks.size() == 2);
    const auto lead = std::ranges::find(tasks, c::NodeId{4}, &c::CommandTask::recipient);
    const auto second = std::ranges::find(tasks, c::NodeId{5}, &c::CommandTask::recipient);
    REQUIRE(lead != tasks.end());
    REQUIRE(second != tasks.end());
    CHECK(lead->staff_directive == c::StaffDirective::RegimentAssault);
    CHECK(lead->intent.target_regiment == RegimentId{2});
    CHECK(second->staff_directive == expected_role);
    CHECK(second->action == expected_task);
    CHECK(ReceivedPlayerOrder(world, {4}));
    CHECK(ReceivedPlayerOrder(world, {5}));
    const auto *support = FindRegiment(world, {3});
    REQUIRE(support);
    if (expected_role == c::StaffDirective::RegimentFocus)
        CHECK(support->staff_fire_target == RegimentId{2});
    else
        CHECK_FALSE(bool(support->staff_fire_target));
}

TEST_CASE("runtime.staff_release_returns_initiative_after_receipt") {
    auto made = CreateWorld(TwoRegimentStaffGroup(), 17);
    REQUIRE(made);
    auto &world = made.value;
    ControlStaff(world, {21});
    FlatNavigationService nav;
    DispatchStaff(world, nav, c::StaffDirective::GroupFocusFire, 1, {3}, {}, {2});
    StepStaff(world, nav);
    auto *regiment = FindRegiment(world, {3});
    REQUIRE(regiment);
    REQUIRE(regiment->staff_fire_target == RegimentId{2});
    DispatchStaff(world, nav, c::StaffDirective::Release, 2, {3});
    CHECK(regiment->staff_fire_target == RegimentId{2});
    StepStaff(world, nav, 95);
    CHECK_FALSE(bool(regiment->staff_fire_target));
    CHECK(std::ranges::none_of(OrdersFor(world, {5}).orders, [](const auto &task) {
        return task.status == c::TaskStatus::Active && task.priority == PlayerOrderPriority;
    }));
    CHECK((!regiment->order || regiment->order->status != OrderStatus::Active ||
           regiment->order->priority < PlayerOrderPriority));
}

TEST_CASE("runtime.staff_failed_signal_can_retry_after_the_sender_comes_within_range") {
    auto scenario = TwoRegimentStaffGroup(true);
    for (auto &officer : scenario.officers)
        if (officer.unit == UnitId{21})
            officer.lead_dist = 2.f;
    for (auto &unit : scenario.units)
        if (unit.id == UnitId{21})
            unit.pose.position = {-30, -30, 0};
    auto made = CreateWorld(scenario, 17);
    REQUIRE(made);
    auto &world = made.value;
    ControlStaff(world, {21});
    FlatNavigationService nav;
    DispatchStaff(world, nav, c::StaffDirective::GroupReserve, 1, {1});
    StepStaff(world, nav);
    CHECK_FALSE(bool(c::StaffReserveRegiment(*world.command_state, {2})));
    auto *speaker = FindUnit(world, {21});
    const auto *receiver = FindUnit(world, {1});
    REQUIRE(speaker);
    REQUIRE(receiver);
    speaker->pose.position = receiver->pose.position + Vec3{1, 0, 0};
    DispatchStaff(world, nav, c::StaffDirective::Retry, 2, {1});
    StepStaff(world, nav);
    CHECK(c::StaffReserveRegiment(*world.command_state, {2}) == c::NodeId{4});
    CHECK_FALSE(ReceivedPlayerOrder(world, {5}));
}

TEST_CASE("runtime.staff_general_reinforces_a_requested_sector_from_the_declared_reserve") {
    auto scenario = StaffBattleWithRegimentOfficers();
    auto &nodes = scenario.command_setup->hierarchy.nodes;
    std::ranges::find(nodes, c::NodeId{3}, &c::CommandNode::id)->sector_role = c::SectorRole::Reserve;
    auto made = CreateWorld(scenario, 17);
    REQUIRE(made);
    auto &world = made.value;
    ControlStaff(world, {20});
    const Vec3 sector{-9, -6, 0};
    FlatNavigationService nav;
    DispatchStaff(world, nav, c::StaffDirective::GeneralReinforce, 1, {1}, sector);
    for (int tick = 0; tick < 200 && !ReceivedPlayerOrder(world, {5}); ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(ReceivedPlayerOrder(world, {2}));
    CHECK_FALSE(ReceivedPlayerOrder(world, {4}));
    REQUIRE(ReceivedPlayerOrder(world, {5}));
    const auto &orders = OrdersFor(world, {5}).orders;
    const auto task = std::ranges::find(orders, c::StaffDirective::RegimentAssignment, &c::CommandTask::staff_directive);
    REQUIRE(task != orders.end());
    CHECK(task->intent.objective_position == sector);
    CHECK(task->action == c::TaskKind::Defend);
}

TEST_CASE("runtime.staff_general_reinforcement_pins_one_regiment_and_uses_the_exact_sector") {
    auto scenario = TwoRegimentStaffGroup();
    auto &nodes = scenario.command_setup->hierarchy.nodes;
    std::ranges::find(nodes, c::NodeId{2}, &c::CommandNode::id)->sector_role = c::SectorRole::Reserve;
    auto made = CreateWorld(scenario, 17);
    REQUIRE(made);
    auto &world = made.value;
    ControlStaff(world, {20});
    const Vec3 sector{-9, -6, 0};
    const auto packets = c::PlanStaffOrders(world, {20}, c::StaffDirective::GeneralReinforce, {1}, sector, {});
    REQUIRE(packets.size() == 1);
    const auto leaf = packets.front().command_task.intent.target_command;
    REQUIRE(leaf);
    FlatNavigationService nav;
    const CommandEnvelope envelope{world.tick, 1, packets.front()};
    REQUIRE(Step(world, {&envelope, 1}, {}, nav));
    StepStaff(world, nav, 120);
    const auto &orders = OrdersFor(world, leaf).orders;
    const auto task = std::ranges::find(orders, c::StaffDirective::RegimentAssignment,
                                        &c::CommandTask::staff_directive);
    REQUIRE(task != orders.end());
    CHECK(task->intent.objective_position == sector);
    CHECK_FALSE(ReceivedPlayerOrder(world, leaf == c::NodeId{4} ? c::NodeId{5} : c::NodeId{4}));
}

TEST_CASE("runtime.staff_wait_role_protects_the_reserve_from_the_next_line_order") {
    auto made = CreateWorld(TwoRegimentStaffGroup(), 17);
    REQUIRE(made);
    auto &world = made.value;
    ControlStaff(world, {21});
    FlatNavigationService nav;
    DispatchStaff(world, nav, c::StaffDirective::GroupAssaultWait, 1, {1}, {}, {2});
    StepStaff(world, nav);
    REQUIRE(c::StaffReserveRegiment(*world.command_state, {2}) == c::NodeId{5});
    const Vec3 line{-20, -4, 0};
    DispatchStaff(world, nav, c::StaffDirective::GroupLine, 2, {1}, line);
    StepStaff(world, nav);
    const auto &tasks = OrdersFor(world, {2}).sent_tasks;
    REQUIRE(tasks.size() == 1);
    CHECK(tasks.front().recipient == c::NodeId{4});
    CHECK(tasks.front().intent.objective_position == line);
    CHECK(c::StaffReserveRegiment(*world.command_state, {2}) == c::NodeId{5});
}

TEST_CASE("runtime.staff_holding_shortcuts_address_groups_under_an_intermediate_wing") {
    auto made = CreateWorld(StaffBattle(true, true), 17);
    REQUIRE(made);
    auto &world = made.value;
    ControlStaff(world, {20});
    for (const auto kind : {c::StaffDirective::HoldScope, c::StaffDirective::HoldWing,
                            c::StaffDirective::AttackScope}) {
        const auto plan = c::PlanStaffOrders(world, {20}, kind, {1}, {}, {});
        REQUIRE(plan.size() == 2);
        for (const auto &packet : plan) {
            CHECK(c::StaffTaskAddress(world.command_state->hierarchy, packet.command_task));
            CHECK(c::UsesStaffCourier(world, packet.command_task.issuer, packet.command_task.recipient));
        }
    }
}

TEST_CASE("runtime.staff_withdrawal_executes_the_assigned_point_instead_of_the_rally_post") {
    auto made = CreateWorld(StaffBattleWithRegimentOfficers(), 17);
    REQUIRE(made);
    auto &world = made.value;
    ControlStaff(world, {21});
    FlatNavigationService nav;
    const Vec3 point{-18, -2, 0};
    DispatchStaff(world, nav, c::StaffDirective::GroupWithdraw, 1, {1}, point);
    StepStaff(world, nav, 45);
    const auto *regiment = FindRegiment(world, {1});
    REQUIRE(regiment);
    REQUIRE(regiment->order);
    CHECK(regiment->order->type == OrderType::FallBack);
    CHECK(regiment->order->point == point);
}

TEST_CASE("runtime.staff_focus_completes_immediately_when_the_assigned_enemy_routes") {
    auto scenario = TwoRegimentStaffGroup();
    scenario.rules.adaptive_battle = true;
    auto reserve_enemy = scenario.regiments[1];
    reserve_enemy.id = {6};
    reserve_enemy.pose.position.y = 14.f;
    scenario.regiments.push_back(reserve_enemy);
    auto soldier = scenario.units[1];
    soldier.id = {6};
    soldier.regiment = reserve_enemy.id;
    soldier.pose = reserve_enemy.pose;
    scenario.units.push_back(soldier);
    auto made = CreateWorld(scenario, 17);
    REQUIRE(made);
    auto &world = made.value;
    ControlStaff(world, {21});
    FlatNavigationService nav;
    DispatchStaff(world, nav, c::StaffDirective::GroupFocusFire, 1, {3}, {}, {2});
    StepStaff(world, nav);
    auto *firers = FindRegiment(world, {3});
    auto *enemy = FindRegiment(world, {2});
    REQUIRE(firers);
    REQUIRE(enemy);
    REQUIRE(firers->staff_fire_target == RegimentId{2});

    for (auto &runtime : world.command_state->nodes)
        if (runtime.node == c::NodeId{2} || runtime.node == c::NodeId{5})
            runtime.schedule.next_think_tick = world.tick + 30;
    enemy->panic = true;
    enemy->calm_counter = 0;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(bool(firers->staff_fire_target));
    const auto first_assignment_completed = [&] {
        for (const auto node : {c::NodeId{2}, c::NodeId{5}}) {
            const auto &orders = OrdersFor(world, node).orders;
            const auto task = std::ranges::find(orders, RegimentId{2}, [](const auto &order) {
                return order.intent.target_regiment;
            });
            REQUIRE(task != orders.end());
            CHECK(task->status == c::TaskStatus::Completed);
        }
    };
    first_assignment_completed();
    StepStaff(world, nav, 25);
    first_assignment_completed();
    CHECK_FALSE(bool(firers->staff_fire_target));

    DispatchStaff(world, nav, c::StaffDirective::GroupFocusFire, 2, {3}, {}, {6});
    StepStaff(world, nav);
    CHECK(firers->staff_fire_target == RegimentId{6});
}
