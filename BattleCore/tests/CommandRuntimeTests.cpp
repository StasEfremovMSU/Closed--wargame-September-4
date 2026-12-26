#include "battle/command/CommandAudit.h"
#include "battle/command/GroupPolicy.h"
#include "CommandSupport.h"
#include "../src/CommandBrainCommon.h"
#include "ReplayIo.h"
#include "battle/Snapshot.h"
#include "battle/Control.h"
#include "battle/Officers.h"
#include "battle/Formation.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/command/Services.h"
#include "doctest.h"
#include <array>
using namespace battle;
namespace c = battle::command;

namespace {
Scenario CommandDuel(bool with_mission = true) {
    auto scenario = test::Duel(4);
    for (unsigned i = 0; i < 4; ++i)
        scenario.officers.push_back({{i + 1}, {i + 1}, i ? 1u : 2u});
    c::CommandSetup setup;
    for (unsigned i = 0; i < 4; ++i) {
        c::CommandNode node;
        node.id = {i + 1};
        node.level = c::Level(i);
        node.parent = {i};
        node.team = 0;
        node.commander = {4 - i};
        if (i < 3)
            node.children.push_back({i + 2});
        else
            node.regiment = {1};
        setup.hierarchy.nodes.push_back(node);
        c::OfficerProfile profile;
        profile.officer = node.commander;
        profile.tactical_skill = .7f;
        profile.initiative = .7f;
        profile.discipline = .8f;
        profile.aggression = .8f;
        if (node.level == c::Level::Regiment)
            profile.initiative = 0;
        profile.command_radius_m = 60;
        setup.hierarchy.officers.push_back(profile);
    }
    if (with_mission) {
        c::CommandTask mission;
        mission.id = {1};
        mission.recipient = {1};
        mission.action = c::TaskKind::Attack;
        mission.intent.target_regiment = {2};
        mission.intent.objective_position = {10, 0, 0};
        mission.status = c::TaskStatus::Active;
        setup.missions.push_back(mission);
    }
    scenario.command_setup = std::move(setup);
    return scenario;
}

Scenario TwoRegimentGroup() {
    auto scenario = CommandDuel(false);
    auto &hierarchy = scenario.command_setup->hierarchy;
    hierarchy.nodes.erase(hierarchy.nodes.begin(), hierarchy.nodes.begin() + 2);
    hierarchy.officers.erase(hierarchy.officers.begin(), hierarchy.officers.begin() + 2);
    auto &group = hierarchy.nodes.front();
    group.parent = {};
    group.children.push_back({5});
    auto regiment = scenario.regiments.front();
    regiment.id = {3};
    regiment.pose.position = {-24, 0, 0};
    regiment.formation.columns = 1;
    scenario.regiments.push_back(regiment);
    auto unit = scenario.units.front();
    unit.id = {9};
    unit.regiment = regiment.id;
    unit.pose = regiment.pose;
    scenario.units.push_back(unit);
    scenario.officers.push_back({{9}, unit.id, 2});
    auto leaf = hierarchy.nodes.back();
    leaf.id = {5};
    leaf.regiment = regiment.id;
    leaf.commander = {9};
    hierarchy.nodes.push_back(leaf);
    auto profile = hierarchy.officers.back();
    profile.officer = leaf.commander;
    hierarchy.officers.push_back(profile);
    return scenario;
}

struct NoPathNavigation final : NavigationService {
    PathResult FindPath(const PathRequest &) const override {
        return {Status::NoPath, {}};
    }
};
} // namespace

TEST_CASE("runtime.army_contact_probe_leaves_field_guns_at_their_firing_post") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.adaptive_battle = scenario.rules.regiment_tactics = scenario.rules.local_melee = true;
    auto &setup = *scenario.command_setup;
    auto &group = setup.hierarchy.nodes.front();
    group.parent = {1};
    group.sector_role = c::SectorRole::Center;
    c::CommandNode army;
    army.id = {1};
    army.level = c::Level::Army;
    army.commander = {4};
    army.children = {group.id};
    setup.hierarchy.nodes.insert(setup.hierarchy.nodes.begin(), army);
    auto general = setup.hierarchy.officers.front();
    general.officer = army.commander;
    setup.hierarchy.officers.push_back(general);
    c::CommandTask mission;
    mission.id = {1};
    mission.recipient = army.id;
    mission.action = c::TaskKind::Attack;
    mission.status = c::TaskStatus::Active;
    mission.intent.objective_position = {24.f, 0.f, 0.f};
    mission.authority.initiative = c::InitiativePolicy::WithinIntent;
    mission.authority.may_change_target = mission.authority.may_pursue = true;
    setup.missions.push_back(mission);
    scenario.regiments[0].pose.position = {-65.f, -6.f, 0.f};
    scenario.regiments[1].pose.position = {49.f, 0.f, 0.f};
    scenario.regiments[1].speed = 0.f;
    scenario.regiments[2].pose.position = {-58.f, 3.f, 0.f};
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        if (unit.regiment == RegimentId{2})
            unit.speed = 0.f;
    }
    auto &gun = scenario.units.back();
    gun.platform = BattlePlatform::FieldGun;
    gun.archer = true;
    gun.weapon.range = 210.f;
    gun.ammunition = 20;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const GridNavigationService nav({}, 2.f, 121, 71, {-120.f, -70.f, 0.f});
    const auto &battery = *FindRegiment(world, {3});
    const auto opening = battery.pose.position;
    for (unsigned tick = 0; tick < 100; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    const auto &infantry = *FindRegiment(world, {1});
    REQUIRE(infantry.order);
    CHECK(infantry.order->type == OrderType::MoveTo);
    CHECK(infantry.pose.position.x > -61.f);
    REQUIRE(battery.order);
    CHECK(battery.order->type == OrderType::Hold);
    CHECK(battery.pose.position == opening);

    Order move;
    move.recipient = battery.id;
    move.type = OrderType::MoveTo;
    move.point = opening + Vec3{5.f, 0.f, 0.f};
    move.facing = 0.f;
    move.priority = PlayerOrderPriority;
    move.player_direct = true;
    REQUIRE(SubmitOrder(world, move) == Status::Ok);
    for (unsigned tick = 0; tick < 230 && (!battery.order || !battery.order->player_direct ||
            battery.order->status == OrderStatus::Active); ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(battery.order);
    CHECK(battery.order->player_direct);
    CHECK(battery.order->status == OrderStatus::Completed);
    CHECK(Distance(battery.pose.position, move.point) < .05f);
}

TEST_CASE("runtime.defense_station_uses_the_recipient_formation_facing") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.local_melee = true;
    scenario.field_bounds = TerrainFieldBounds{50.f, 50.f};
    auto &wing = scenario.regiments.back();
    wing.pose.yaw = Pi / 2.f;
    wing.formation.columns = 5;
    wing.formation.spacing_m = 5.f;
    const auto member = scenario.units.back();
    for (uint64_t id = 10; id < 14; ++id) {
        auto added = member;
        added.id = {id};
        scenario.units.push_back(added);
    }
    auto &setup = *scenario.command_setup;
    c::CommandTask mission;
    mission.id = {1};
    mission.recipient = {3};
    mission.action = c::TaskKind::Defend;
    mission.status = c::TaskStatus::Active;
    mission.intent.objective_position = {45.f, -10.f, 0.f};
    mission.intent.objective_radius_m = 2.f;
    setup.missions.push_back(mission);

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(world.command_state);
    const auto *recipient = FindRegiment(world, {3});
    REQUIRE(recipient);
    REQUIRE(Footprint(*recipient).width_m > 10.f);
    const auto post = recipient->pose.position;
    const GridNavigationService nav({}, 2.f, 51, 51, {-50.f, -50.f, 0.f});
    REQUIRE(c::UpdateCommand(world, nav).status == c::StubStatus::Ready);
    const auto group = std::ranges::find(world.command_state->nodes, c::NodeId{3}, &c::NodeRuntime::node);
    REQUIRE(group != world.command_state->nodes.end());
    const auto wing_order = std::ranges::find(group->sent_tasks, c::NodeId{5}, &c::CommandTask::recipient);
    REQUIRE(wing_order != group->sent_tasks.end());
    CHECK(wing_order->action == c::TaskKind::HoldArea);
    CHECK(wing_order->intent.objective_position == post);
}

TEST_CASE("runtime.siege_advance_fits_the_gate_approach_at_each_command_level") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.local_melee = true;
    scenario.field_bounds = TerrainFieldBounds{180.f, 130.f};
    scenario.fortress = MarchFortressLayout({360, 260}, MarchTerrain::EasternDaykan);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(MarchTerrain::EasternDaykan, {360, 260});
    auto &setup = *scenario.command_setup;
    c::CommandTask mission;
    mission.recipient = {3};
    mission.action = c::TaskKind::MoveToArea;
    mission.intent.objective_position = {-53.85f, -20.f, 0.f};
    mission.intent.objective_radius_m = 4.f;
    mission.authority.initiative = c::InitiativePolicy::WithinIntent;
    mission.authority.may_change_target = true;
    scenario.regiments[0].pose.position = {-120.f, -20.f, 0.f};
    scenario.regiments[2].pose.position = {-150.f, 80.f, 0.f};
    unsigned columns = 16;
    SUBCASE("a broad army sends its left flank toward the gate inside the field") {
        columns = 56;
        auto &nodes = setup.hierarchy.nodes;
        auto &left = nodes.front();
        left.parent = {1};
        left.sector_role = c::SectorRole::LeftFlank;
        left.children = {{4}};
        auto center = left;
        center.id = {2};
        center.commander = {3};
        center.sector_role = c::SectorRole::Center;
        center.children = {{5}};
        nodes.back().parent = center.id;
        nodes.push_back(center);
        c::CommandNode army;
        army.id = {1};
        army.level = c::Level::Army;
        army.commander = {4};
        army.children = {{3}, {2}};
        nodes.push_back(army);
        for (auto officer : {center.commander, army.commander}) {
            auto profile = setup.hierarchy.officers.front();
            profile.officer = officer;
            setup.hierarchy.officers.push_back(profile);
        }
        mission.recipient = army.id;
        scenario.regiments[2].pose.position.y = -20.f;
    }
    SUBCASE("the group keeps an already valid approach even beside the closed wall") {}
    SUBCASE("the group fits a regiment whose center would leave the field") {
        mission.intent.objective_position.y = 105.f;
    }
    SUBCASE("the group fits a regiment whose outer files would leave the field") {
        mission.intent.objective_position.y = 93.f;
    }
    SUBCASE("a crowded approach cannot displace the lead or exceed the assignment") {
        mission.intent.objective_position.y = 114.f;
    }
    SUBCASE("a wing forced to hold already occupies the lead's gate approach") {
        mission.intent.objective_position.y = 114.f;
        scenario.regiments[2].pose.position = mission.intent.objective_position;
    }
    SUBCASE("a fortress defense keeps its assigned sector") {
        mission.action = c::TaskKind::Defend;
        mission.intent.objective_position.y = 93.f;
    }
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    for (unsigned index : {0u, 2u}) {
        auto &regiment = scenario.regiments[index];
        regiment.formation.columns = columns;
        auto member = index ? scenario.units[8] : scenario.units[0];
        for (unsigned i = index ? 1 : 4; i < columns; ++i) {
            member.id = {scenario.units.size() + 1};
            scenario.units.push_back(member);
        }
    }
    setup.missions.push_back(mission);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const NoPathNavigation nav;
    REQUIRE(c::UpdateCommand(world, nav).status == c::StubStatus::Ready);
    const auto &nodes = world.command_state->nodes;
    const auto parent = std::ranges::find(nodes, mission.recipient, &c::NodeRuntime::node);
    REQUIRE(parent != nodes.end());
    const auto &orders = parent->sent_tasks;
    REQUIRE(orders.size() == 2);
    const auto goal = mission.intent.objective_position;
    CHECK(parent->memory.goal == goal);
    const auto a = orders[0].intent.objective_position;
    const auto b = orders[1].intent.objective_position;
    if (scenario.regiments[2].pose.position == goal) {
        CHECK(orders[0].action == c::TaskKind::HoldArea);
        CHECK(a == scenario.regiments[0].pose.position);
        CHECK(orders[1].action == c::TaskKind::HoldArea);
        CHECK(b == goal);
        CHECK_FALSE(RectanglesOverlap({a, 0.f}, {30.6f, .6f}, {b, 0.f}, {30.6f, .6f}));
        return;
    }
    CHECK(orders[0].action == mission.action);
    if (mission.recipient == c::NodeId{1}) {
        CHECK(orders[1].action == c::TaskKind::MoveToArea);
        CHECK(a == goal);
        CHECK(b.y < goal.y);
        CHECK(b.x > -120.f);
        CHECK(std::abs(b.y) + 55.3f <= 130.f);
        CHECK_FALSE(RectanglesOverlap({a, 0.f}, {110.6f, .6f}, {b, 0.f}, {110.6f, .6f}));
    } else {
        CHECK(a == goal);
        if (mission.action == c::TaskKind::Defend || goal.y == -20.f) {
            CHECK(orders[1].action == mission.action);
            CHECK(b.x == goal.x);
            CHECK(b.y == doctest::Approx(goal.y + 32.6f));
        } else if (goal.y == 114.f) {
            CHECK(orders[1].action == c::TaskKind::HoldArea);
            CHECK(b == scenario.regiments[2].pose.position);
        } else {
            CHECK(orders[1].action == c::TaskKind::MoveToArea);
            CHECK(b.y > goal.y);
            CHECK(b.y + 15.3f <= 130.f);
            CHECK(Distance(b, goal) <= 32.61f);
            CHECK_FALSE(RectanglesOverlap({a, 0.f}, {30.6f, .6f}, {b, 0.f}, {30.6f, .6f}));
        }
    }
}

TEST_CASE("runtime.siege_attack_without_local_contact_requests_support") {
    bool tracked = false;
    SUBCASE("a command task receives a support request") { tracked = true; }
    SUBCASE("an autonomous attack has no active command task") {}
    auto scenario = TwoRegimentGroup();
    scenario.rules.tactical_command = true;
    scenario.rules.regiment_tactics = scenario.rules.local_melee = true;
    scenario.field_bounds = TerrainFieldBounds{180.f, 130.f};
    scenario.fortress = MarchFortressLayout({360, 260}, MarchTerrain::EasternDaykan);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(MarchTerrain::EasternDaykan, {360, 260});
    scenario.regiments[0].pose.position = {-128.f, 26.9f, 0.f};
    scenario.regiments[1].pose.position = {-50.f, 5.f, 7.58f};
    scenario.regiments[1].wall_detachment = true;
    scenario.regiments[2].pose.position = {-125.f, 39.f, 0.f};
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;

    auto created = CreateWorld(scenario, 52);
    REQUIRE(created);
    auto &world = created.value;
    auto &state = *world.command_state;
    const auto child = std::ranges::find(state.nodes, c::NodeId{4}, &c::NodeRuntime::node);
    REQUIRE(child != state.nodes.end());
    const auto reported = scenario.regiments[1].pose.position;
    c::CommandTask attack{.id={900}, .issuer={3}, .recipient={4}, .action=c::TaskKind::Attack};
    attack.intent.target_regiment = {2};
    attack.intent.objective_position = reported;
    attack.authority.may_pursue = true;
    attack.status = c::TaskStatus::Active;
    if (tracked) {
        child->orders.push_back(attack);
        child->memory.active_task = attack.id;
        child->memory.task_status = attack.status;
        child->memory.state = c::FsmState::Attacking;
    }

    const Order order{.id={900}, .issuer={1}, .recipient={1}, .type=OrderType::Attack,
                      .point=reported, .target_regiment={2}};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    if (tracked)
        child->last_order_id = order.id;
    const GridNavigationService navigation(scenario.obstacles, 1.f, 361, 261, {-180.f, -130.f, 0.f});
    UpdateOfficers(world, navigation);
    const auto *own = FindRegiment(world, {1});
    REQUIRE((own->order && own->order->id == order.id));
    CHECK(own->order->status != OrderStatus::Active);
    for (int tick = 0; tick < 40; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        CHECK_FALSE((own->order && own->order->status == OrderStatus::Active &&
            own->order->type == OrderType::Attack && own->order->target_regiment == RegimentId{2}));
    }
    if (tracked)
        CHECK(std::ranges::any_of(state.communications.messages, [&](const auto &message) {
            const auto *report = std::get_if<c::SituationReport>(&message.payload);
            return report && report->kind == c::ReportKind::NeedSupport && report->about_task == attack.id;
        }));
}

TEST_CASE("runtime.siege_routine_attack_holds_until_local_contact_or_staging") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.tactical_command = true;
    scenario.rules.adaptive_battle = scenario.rules.regiment_tactics = true;
    scenario.fortress = MarchFortressLayout({360, 260}, MarchTerrain::EasternDaykan);
    scenario.regiments[0].pose.position = {-128.f, 26.9f, 0.f};
    scenario.regiments[1].pose.position = {-50.f, 5.f, 7.58f};
    scenario.regiments[1].wall_detachment = true;
    scenario.regiments[2].pose.position = {-125.f, 39.f, 0.f};
    std::erase_if(scenario.units, [](const auto &unit) {
        return unit.regiment == RegimentId{2} && unit.id != UnitId{5};
    });
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto &profile = *std::ranges::find(scenario.command_setup->hierarchy.officers, OfficerId{1}, &c::OfficerProfile::officer);
    profile.command_radius_m = 100.f;
    profile.initiative = profile.aggression = 1.f;
    profile.caution = 0.f;
    profile.reevaluation_ticks = 5;

    auto created = CreateWorld(scenario, 52);
    REQUIRE(created);
    auto &world = created.value;
    auto &state = *world.command_state;
    // Keep higher command quiet while testing repeated local initiative.
    for (auto &runtime : state.nodes)
        if (runtime.node != c::NodeId{4})
            runtime.schedule.next_think_tick = 100;
    const auto situation = c::BuildSituation(world, state.hierarchy, {4}, world.tick);
    REQUIRE(situation.value);
    const auto contact = std::ranges::find(situation.value->contacts, RegimentId{2}, &c::KnownContact::regiment);
    REQUIRE(contact != situation.value->contacts.end());
    CHECK(contact->source == c::ObservationSource::Direct);
    auto &own = *FindRegiment(world, {1});
    REQUIRE(ObserveRegiment(world, own).enemies.empty());
    const FlatNavigationService nav;
    const auto step_commands = [&] {
        REQUIRE(c::UpdateCommand(world, nav).status == c::StubStatus::Ready);
        UpdateOfficers(world, nav);
        state.communications.messages.clear();
        ++world.tick;
    };
    for (int tick = 0; tick < 40; ++tick)
        step_commands();
    CHECK(std::ranges::count_if(world.events, [&](const auto &event) {
        return event.regiment == own.id && event.kind == EventKind::OrderChanged && event.reason == "order delivered";
    }) == 1);
    REQUIRE(own.order);
    CHECK(own.order->type == OrderType::Hold);
    CHECK(own.order->status == OrderStatus::Active);

    SUBCASE("a higher priority siege move takes effect immediately") {
        const Order stage{.id={900}, .recipient={1}, .type=OrderType::MoveTo,
                          .priority=PlayerOrderPriority - 1, .point=own.pose.position + Vec3{0.f, 3.f, 0.f}};
        REQUIRE(SubmitOrder(world, stage) == Status::Ok);
        step_commands();
        REQUIRE(own.order);
        CHECK(own.order->id == stage.id);
        CHECK(own.order->status == OrderStatus::Active);
        CHECK_FALSE(own.route.empty());
    }
    SUBCASE("the routine attack starts once the target can be observed locally") {
        own.pose.position.x += 32.f;
        for (const auto id : own.units)
            FindUnit(world, id)->pose.position.x += 32.f;
        REQUIRE_FALSE(ObserveRegiment(world, own).enemies.empty());
        for (int tick = 0; tick < 20; ++tick)
            step_commands();
        REQUIRE(own.order);
        CHECK(own.order->type == OrderType::Attack);
        CHECK(own.order->status == OrderStatus::Active);
        CHECK(own.ai_target == RegimentId{2});
    }
}

TEST_CASE("runtime.siege_hold_blocks_advances_into_each_newly_occupied_post") {
    std::array<c::CommandTask, 3> tasks{};
    std::array<c::ChildStatus, 3> statuses{};
    const TerrainFieldBounds bounds{180.f, 130.f};
    const Pose gate{{-53.85f, 114.f, 0.f}, 0.f};
    const Vec3 start[]{{-120.f, 81.4f, 0.f}, {-53.85f, 81.4f, 0.f}, gate.position};
    // The last regiment must hold at the gate. That blocks the second,
    // whose current position in turn blocks the first.
    for (unsigned i = 0; i < tasks.size(); ++i) {
        statuses[i].node = {i + 1};
        statuses[i].pose.position = start[i];
        tasks[i].recipient = statuses[i].node;
        tasks[i].action = c::TaskKind::MoveToArea;
        tasks[i].intent.objective_position = {-53.85f, 81.4f + 32.6f * float(i), 0.f};
    }
    const auto footprint = [](c::NodeId) { return FormationFootprint{30.6f, .6f}; };
    c::detail::FitAdvanceStations(tasks, gate, statuses, {}, footprint, &bounds, c::Level::Group);
    for (unsigned i = 0; i < tasks.size(); ++i) {
        CHECK(tasks[i].action == c::TaskKind::HoldArea);
        CHECK(tasks[i].intent.objective_position == start[i]);
    }
}

TEST_CASE("runtime.hill_crest_occludes_officer_observation") {
    auto scenario = CommandDuel(false);
    const c::NodeId regiment_node{4};
    scenario.regiments[0].pose.position.x = -28.f;
    scenario.regiments[1].pose.position.x = 28.f;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto created = CreateWorld(scenario, 13);
    REQUIRE(created);
    auto &world = created.value;
    const auto &hierarchy = world.command_state->hierarchy;
    const auto sees_enemy = [&] {
        const auto result = c::BuildSituation(world, hierarchy, regiment_node, world.tick);
        REQUIRE(result.value);
        return std::ranges::any_of(result.value->contacts, [](const auto &contact) {
            return contact.regiment == RegimentId{2};
        });
    };
    CHECK(sees_enemy());
    world.scenario.hill = TerrainHill{};
    CHECK_FALSE(sees_enemy());
    FindUnit(world, {1})->pose.position = {10.f, 0.f, 0.f};
    CHECK(sees_enemy());
}

TEST_CASE("runtime.adaptive_command_schedules_stagger_uninterrupted_brains") {
    auto scenario = CommandDuel(false);
    scenario.rules.adaptive_battle = true;
    auto created = CreateWorld(scenario, 13);
    REQUIRE(created);
    const auto &nodes = created.value.command_state->nodes;
    REQUIRE(nodes.size() == 4);
    CHECK(nodes[0].schedule.interval_ticks == 100);
    CHECK(nodes[1].schedule.interval_ticks == 60);
    CHECK(nodes[2].schedule.interval_ticks == 40);
    CHECK(nodes[3].schedule.interval_ticks == 20);
    CHECK(nodes[0].schedule.next_think_tick != nodes[2].schedule.next_think_tick);
    CHECK(nodes[2].schedule.next_think_tick != nodes[3].schedule.next_think_tick);
    for (const auto &node : nodes)
        CHECK(node.schedule.next_think_tick < node.schedule.interval_ticks);
}

TEST_CASE("runtime.communication_order_expiry_and_dedup") {
    c::CommunicationsState state;
    c::MessageEnvelope signal;
    signal.id = {1};
    signal.sender = {10};
    signal.recipient = {11};
    signal.channel = c::DeliveryChannel::Signal;
    signal.created_tick = 0;
    signal.delivery_tick = 2;
    signal.expiry_tick = 4;
    signal.status = c::DeliveryStatus::InTransit;
    c::CommandTask payload;
    payload.id = {3};
    payload.issuer = signal.sender;
    payload.recipient = signal.recipient;
    payload.created_tick = 0;
    payload.action = c::TaskKind::HoldArea;
    signal.payload = payload;
    state.messages.push_back(signal);
    c::MessageEnvelope expired = signal;
    expired.id = {2};
    expired.delivery_tick = 3;
    expired.expiry_tick = 2;
    state.messages.push_back(expired);

    auto early = c::AdvanceCommunications(state, 1);
    REQUIRE(early.status == c::StubStatus::Ready);
    REQUIRE(early.value);
    CHECK(early.value->delivered.empty());
    CHECK(early.value->next.messages[0].status == c::DeliveryStatus::InTransit);

    auto due = c::AdvanceCommunications(early.value->next, 2);
    REQUIRE(due.status == c::StubStatus::Ready);
    REQUIRE(due.value);
    REQUIRE(due.value->delivered.size() == 1);
    CHECK(due.value->delivered[0].id.value == 1);
    CHECK(due.value->next.messages[0].status == c::DeliveryStatus::Delivered);
    CHECK(due.value->next.messages[1].status == c::DeliveryStatus::Expired);
    auto repeated = c::AdvanceCommunications(due.value->next, 2);
    REQUIRE(repeated.value);
    CHECK(repeated.value->delivered.empty());
}

TEST_CASE("runtime.regiment_task_translation") {
    c::CommandTask task;
    task.id = {5};
    task.issuer = {2};
    task.recipient = {3};
    task.author = {9};
    task.action = c::TaskKind::Attack;
    task.intent.target_regiment = {7};
    task.intent.objective_position = {15, 2, 0};
    task.created_tick = 3;
    task.duration_ticks = 10;
    task.duration_origin = c::DurationOrigin::Created;
    task.status = c::TaskStatus::Active;
    auto translated = c::TranslateRegimentTask(task, {42}, {}, 5);
    REQUIRE(translated.status == c::StubStatus::Ready);
    REQUIRE(translated.value);
    CHECK(translated.value->order.recipient.value == 42);
    CHECK(translated.value->order.issuer.value == 9);
    CHECK(translated.value->order.type == OrderType::Attack);
    CHECK(translated.value->order.target_regiment.value == 7);
    CHECK(translated.value->order.expiry_tick == 13);

    task.action = c::TaskKind::Reform;
    CHECK(c::TranslateRegimentTask(task, {42}, {}, 5).status == c::StubStatus::InvalidInput);
    task.formation_columns = 3;
    task.formation_spacing_m = 1.5f;
    translated = c::TranslateRegimentTask(task, {42}, {}, 5);
    REQUIRE(translated.value);
    REQUIRE(translated.value->formation);
    CHECK(translated.value->formation->columns == 3);
    CHECK(translated.value->formation->spacing_m == doctest::Approx(1.5f));
}

TEST_CASE("runtime.four_level_delivery_and_no_order_spam") {
    auto made = CreateWorld(CommandDuel(), 41);
    REQUIRE(made.status == Status::Ok);
    World world = std::move(made.value);
    REQUIRE(world.command_state);
    FlatNavigationService nav;
    auto *regiment = FindRegiment(world, {1});
    REQUIRE(regiment);
    const float starting_x = regiment->pose.position.x;
    for (int i = 0; i < 100 && (!regiment->order || regiment->order->type != OrderType::Attack);
         ++i)
        REQUIRE(Step(world, {}, {}, nav).status == Status::Ok);
    REQUIRE(regiment->order);
    CHECK(regiment->order->type == OrderType::Attack);
    CHECK(regiment->order->target_regiment.value == 2);
    CHECK(regiment->pose.position.x > starting_x);
    const auto id = regiment->order->id;
    for (int i = 0; i < 4; ++i)
        REQUIRE(Step(world, {}, {}, nav).status == Status::Ok);
    CHECK(regiment->order->id == id);
    bool hit = false;
    for (int i = 0; i < 160 && !hit; ++i) {
        auto step = Step(world, {}, {}, nav);
        REQUIRE(step.status == Status::Ok);
        hit = std::any_of(step.value.events.begin(), step.value.events.end(),
                          [](const auto &event) { return event.kind == EventKind::Hit; });
    }
    CHECK(hit);
}

TEST_CASE("runtime.external_order_precedes_fsm_and_issue_task_is_live") {
    auto made = CreateWorld(CommandDuel(), 42);
    REQUIRE(made.status == Status::Ok);
    World world = std::move(made.value);
    CommandEnvelope external;
    external.tick = 0;
    external.sequence = 1;
    external.command.kind = CommandKind::IssueOrder;
    external.command.order.id = {50};
    external.command.order.recipient = {1};
    external.command.order.type = OrderType::MoveTo;
    external.command.order.point = {-20, 0, 0};
    external.command.order.priority = 50;
    FlatNavigationService nav;
    for (int i = 0; i < 8; ++i) {
        std::array<CommandEnvelope, 1> input{external};
        REQUIRE(Step(world,
                     i == 0 ? std::span<const CommandEnvelope>(input)
                            : std::span<const CommandEnvelope>{},
                     {}, nav)
                    .status == Status::Ok);
    }
    REQUIRE(FindRegiment(world, {1})->order);
    CHECK(FindRegiment(world, {1})->order->id.value == 50);
    CHECK(FindRegiment(world, {1})->order->type == OrderType::MoveTo);

    auto no_mission = CreateWorld(CommandDuel(false), 43);
    REQUIRE(no_mission.status == Status::Ok);
    Command request;
    request.kind = CommandKind::IssueCommandTask;
    request.command_task.recipient = {1};
    request.command_task.action = c::TaskKind::HoldArea;
    CommandEnvelope envelope{0, 1, request};
    REQUIRE(
        Step(no_mission.value, std::span<const CommandEnvelope>(&envelope, 1), {}, nav).status ==
        Status::Ok);
    REQUIRE(no_mission.value.command_state);
    CHECK(no_mission.value.command_state->nodes[0].memory.active_task);
}

TEST_CASE("runtime.player_handoff") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.tactical_command = true;
    bool hold = false;
    bool officer_lost = false;
    bool retry = false;
    bool screen = false;
    SUBCASE("a march finishes and hands back control") {}
    SUBCASE("a march hands back control while its screen stays detached") { screen = true; }
    SUBCASE("a hold waits for a new addressed staff order") { hold = true; }
    SUBCASE("a march survives the officer's death and a lost dispatch") { officer_lost = true; }
    SUBCASE("a retry cannot grant an earlier dispatch fresh authority") { hold = retry = true; }
    const UnitId skirmisher{4};
    if (screen) {
        scenario.rules.local_melee = true;
        scenario.regiments.front().formation = {2, .8f, .25f};
        scenario.regiments.front().skirmisher_count = 1;
        scenario.regiments[1].pose.position.x = 100.f;
        for (auto &unit : scenario.units)
            if (unit.regiment == RegimentId{2})
                unit.pose = scenario.regiments[1].pose;
        scenario.units[3].archer = true;
    }
    auto made = CreateWorld(scenario, 52);
    REQUIRE(made);
    auto &world = made.value;
    const UnitId regiment_officer{1}, group_officer{2};
    const RegimentId regiment{1};
    FlatNavigationService nav;
    uint64_t sequence = 0;
    auto step = [&](std::optional<Command> command = {}) {
        const CommandEnvelope input{world.tick, command ? ++sequence : 0, command.value_or(Command{})};
        REQUIRE(Step(world, command ? std::span{&input, 1u} : std::span<const CommandEnvelope>{}, {}, nav));
    };
    auto staff_reserve = [&] {
        auto packets = c::PlanStaffOrders(world, group_officer, c::StaffDirective::GroupReserve, regiment, {}, {});
        REQUIRE(packets.size() == 1);
        step(packets.front());
    };
    const auto *own = FindRegiment(world, regiment);
    REQUIRE(own);
    const auto outside_ranks = [&] {
        const auto *unit = FindUnit(world, skirmisher);
        return unit->skirmisher &&
            Distance(unit->pose.position, unit->slot.position) > std::max(1.5f, own->formation.spacing_m * 2.f);
    };
    if (screen) {
        for (int tick = 0; tick < 100 && !outside_ranks(); ++tick)
            step();
        const auto *unit = FindUnit(world, skirmisher);
        CAPTURE(unit->skirmisher);
        CAPTURE(Distance(unit->pose.position, unit->slot.position));
        REQUIRE(outside_ranks());
    }
    const auto destination = own->pose.position + (screen ? Vec3{12.f, 0.f, 0.f} : Vec3{0.f, 3.f, 0.f});

    step(Command{.kind = CommandKind::AcquireControl, .unit = group_officer});
    staff_reserve();
    auto &messages = world.command_state->communications.messages;
    auto old = std::ranges::find_if(messages, [](const auto &message) {
        const auto *task = std::get_if<c::CommandTask>(&message.payload);
        return task && task->staff_directive == c::StaffDirective::GroupReserve;
    });
    REQUIRE(old != messages.end());
    const auto delayed_task = std::get<c::CommandTask>(old->payload);
    REQUIRE(delayed_task.player_revision);
    old->delivery_tick = world.tick + 8;
    old->status = (officer_lost || retry) ? c::DeliveryStatus::Lost : c::DeliveryStatus::InTransit;

    step(Command{.kind = CommandKind::AcquireControl, .unit = regiment_officer});
    Command direct;
    direct.kind = CommandKind::IssueOrder;
    direct.unit = regiment_officer;
    direct.order = {.id = {50}, .issuer = {1}, .recipient = regiment,
                    .type = hold ? OrderType::HoldLine : OrderType::MoveTo,
                    .priority = PlayerOrderPriority, .point = hold ? own->pose.position : destination};
    step(direct);
    REQUIRE(own->order);
    REQUIRE(own->order->player_direct);
    step(Command{.kind = CommandKind::AcquireControl, .unit = group_officer});
    if (!officer_lost) {
        test::TempDir temp;
        const auto path = temp.path / "before-staff-delivery.json";
        REQUIRE(io::SaveSnapshot(path, Capture(world)));
        const auto loaded = io::LoadSnapshot(path);
        REQUIRE(loaded);
        CHECK(StateHash(loaded.value.state) == StateHash(world));
    }
    if (officer_lost) {
        auto *fallen = FindUnit(world, regiment_officer);
        fallen->alive = false;
        fallen->health = 0;
        fallen->control = ControlMode::Dead;
        std::erase(FindRegiment(world, regiment)->units, fallen->id);
    }

    int returns = 0;
    std::optional<Vec3> handoff_position;
    bool screen_outside_ranks = false;
    auto wait = [&](int ticks) {
        while (ticks-- > 0) {
            step();
            const auto returned = std::ranges::find_if(world.events, [&](const auto &event) {
                return event.tick + 1 == world.tick && event.regiment == regiment &&
                    event.reason == "personal order returned to group";
            });
            if (returned != world.events.end()) {
                ++returns;
                handoff_position = own->pose.position;
                if (screen) {
                    screen_outside_ranks = outside_ranks();
                    for (const auto id : own->units) {
                        const auto *member = FindUnit(world, id);
                        if (!member->skirmisher && id != world.controlled)
                            CHECK(Distance(member->pose.position, member->slot.position) <=
                                  std::max(1.5f, own->formation.spacing_m * 2.f));
                    }
                }
            }
        }
    };
    wait(20);
    REQUIRE(own->order);
    CHECK(own->order->id.value == 50);
    CHECK(own->order->player_direct);
    if (!officer_lost) {
        test::TempDir temp;
        const auto path = temp.path / "after-staff-delivery.json";
        REQUIRE(io::SaveSnapshot(path, Capture(world)));
        auto loaded = io::LoadSnapshot(path);
        REQUIRE(loaded);
        for (int tick = 0; tick < 25; ++tick) {
            wait(1);
            REQUIRE(Step(loaded.value.state, {}, {}, nav));
            CHECK(StateHash(loaded.value.state) == StateHash(world));
        }
    }
    wait(160);
    if (hold) {
        CHECK(own->order->id.value == 50);
        CHECK(own->order->player_direct);
        CHECK(returns == 0);
        if (retry) {
            const auto retry_packets = c::PlanStaffOrders(world, group_officer, c::StaffDirective::Retry,
                                                          regiment, {}, {});
            REQUIRE(retry_packets.size() == 1);
            step(retry_packets.front());
            wait(55);
            REQUIRE(own->order);
            CHECK(own->order->id.value == 50);
            CHECK(own->order->player_direct);
            CHECK(std::ranges::any_of(messages, [&](const auto &message) {
                const auto *received = std::get_if<c::CommandTask>(&message.payload);
                return received && received->id != delayed_task.id &&
                    received->staff_directive == c::StaffDirective::GroupReserve &&
                    received->player_revision == delayed_task.player_revision &&
                    message.status == c::DeliveryStatus::Delivered;
            }));
        }
        staff_reserve();
        wait(55);
        CHECK(own->order->id.value != 50);
        CHECK_FALSE(own->order->player_direct);
        REQUIRE(own->personal_order);
        CHECK(own->personal_order->end == PersonalOrderEnd::Replaced);
    } else {
        if (screen && !handoff_position) {
            REQUIRE(own->order);
            CHECK(own->order->status == OrderStatus::Completed);
            CHECK(outside_ranks());
        }
        REQUIRE(handoff_position);
        if (screen)
            CHECK(screen_outside_ranks);
        CHECK(Distance(*handoff_position, destination) < .75f);
        CHECK_FALSE((own->order && own->order->player_direct));
        CHECK(returns == 1);
    }
}

TEST_CASE("runtime.tactical_handoff_matches_batched_and_streamed_input") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.tactical_command = true;
    auto batched = CreateWorld(scenario, 52);
    auto streamed = CreateWorld(scenario, 52);
    REQUIRE(batched);
    REQUIRE(streamed);
    Command direct;
    direct.kind = CommandKind::IssueOrder;
    direct.unit = {1};
    direct.order = {.issuer = {1}, .recipient = {1}, .type = OrderType::MoveTo,
                    .priority = PlayerOrderPriority, .point = {-10.f, 3.f, 0.f}};
    const std::array input{
        CommandEnvelope{0, 1, Command{.kind = CommandKind::AcquireControl, .unit = {1}}},
        CommandEnvelope{3, 2, direct},
        CommandEnvelope{7, 3, Command{.kind = CommandKind::AcquireControl, .unit = {2}}}
    };
    FlatNavigationService nav;
    for (Tick tick = 0; tick < 160; ++tick) {
        REQUIRE(Step(batched.value, tick ? std::span<const CommandEnvelope>{} : std::span{input}, {}, nav));
        const auto due = std::ranges::find(input, tick, &CommandEnvelope::tick);
        REQUIRE(Step(streamed.value, due == input.end() ? std::span<const CommandEnvelope>{} :
                    std::span<const CommandEnvelope>{&*due, 1}, {}, nav));
    }
    CHECK(StateHash(batched.value) == StateHash(streamed.value));
    const auto *own = FindRegiment(streamed.value, {1});
    REQUIRE(own->personal_order);
    CHECK(own->personal_order->end == PersonalOrderEnd::Completed);
}

TEST_CASE("runtime.tactical_deliveries_commit_only_the_winning_order") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.tactical_command = true;
    auto made = CreateWorld(scenario, 52);
    REQUIRE(made);
    auto &world = made.value;
    const RegimentId regiment{1};
    const auto *own = FindRegiment(world, regiment);
    REQUIRE(own);
    Order first{.recipient = regiment, .type = OrderType::MoveTo, .point = own->pose.position + Vec3{0.f, 3.f, 0.f}};
    Order winner = first;
    winner.priority = PlayerOrderPriority;
    winner.point = winner.point + Vec3{3.f, 0.f, 0.f};
    REQUIRE(SubmitOrder(world, first) == Status::Ok);
    REQUIRE(SubmitOrder(world, winner) == Status::Ok);
    const auto winning_id = world.pending_orders.back().id;
    auto legacy = world;
    legacy.scenario.rules.tactical_command = false;
    REQUIRE(Step(legacy, {}, {}, FlatNavigationService{}));
    REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    REQUIRE(own->order);
    CHECK(own->order->id == winning_id);
    auto delivered = [&](const auto &event) {
        return event.regiment == regiment && event.kind == EventKind::OrderChanged && event.reason == "order delivered";
    };
    CHECK(std::ranges::count_if(legacy.events, delivered) == 2);
    CHECK(std::ranges::count_if(world.events, delivered) == 1);
}

TEST_CASE("runtime.equivalent_tactical_delivery_preserves_the_march") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.tactical_command = true;
    auto made = CreateWorld(scenario, 52);
    REQUIRE(made);
    auto &world = made.value;
    const auto *own = FindRegiment(world, {1});
    FlatNavigationService nav;
    Order march{.recipient = {1}, .type = OrderType::MoveTo, .priority = 5,
                .point = own->pose.position + Vec3{0.f, 15.f, 0.f}};
    REQUIRE(SubmitOrder(world, march) == Status::Ok);
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(own->order);
    const auto first = own->order->id;
    march.priority = 6;
    march.created_tick = march.delivery_tick = world.tick;
    REQUIRE(SubmitOrder(world, march) == Status::Ok);
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(own->order->id == first);
    CHECK(own->order->priority == 6);
    CHECK(std::ranges::none_of(world.events, [](const auto &event) {
        return event.regiment == RegimentId{1} && event.kind == EventKind::OrderChanged &&
            event.reason == "order delivered";
    }));
}

TEST_CASE("runtime.tactical_station_switch_survives_save_between_reconsiderations") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.tactical_command = true;
    auto made = CreateWorld(scenario, 52);
    REQUIRE(made);
    auto &world = made.value;
    auto &leaf = world.command_state->nodes.back();
    const auto *own = FindRegiment(world, {3});
    FlatNavigationService nav;
    c::CommandTask parent;
    parent.recipient = {3};
    parent.not_before_tick = 500;
    const auto accepted_parent = c::SubmitTask(world, parent);
    REQUIRE(accepted_parent.value);

    c::CommandTask station;
    station.parent_task = *accepted_parent.value;
    station.issuer = {3};
    station.recipient = {5};
    station.action = c::TaskKind::MoveToArea;
    station.priority = 5;
    station.intent.objective_position = own->pose.position + Vec3{-18.f, 0.f, 0.f};
    const auto first = c::SubmitTask(world, station);
    REQUIRE(first.value);
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(own->order);
    REQUIRE(leaf.memory.active_task == *first.value);
    const auto march = own->order->id;

    station.intent.objective_position = station.intent.objective_position + Vec3{6.f, 2.f, 0.f};
    const auto moved = c::SubmitTask(world, station);
    REQUIRE(moved.value);
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(own->order->id == march);
    CHECK(leaf.memory.active_task == *first.value);

    test::TempDir temp;
    const auto path = temp.path / "during-reconsideration.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    auto loaded = io::LoadSnapshot(path);
    REQUIRE(loaded);
    REQUIRE(StateHash(loaded.value.state) == StateHash(world));
    const Tick next = leaf.schedule.next_think_tick;
    while (world.tick <= next) {
        REQUIRE(Step(loaded.value.state, {}, {}, nav));
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(StateHash(loaded.value.state) == StateHash(world));
    }
    CHECK(leaf.memory.active_task == *moved.value);
    CHECK(own->order->id != march);
    CHECK(own->order->point == station.intent.objective_position);
}

TEST_CASE("runtime.personal_attack_searches_the_last_observed_position") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.tactical_command = scenario.rules.adaptive_battle = true;
    auto created = CreateWorld(scenario, 52);
    REQUIRE(created);
    auto &world = created.value;
    auto &company = *FindRegiment(world, {1});
    auto &enemy = *FindRegiment(world, {2});
    const auto reported = enemy.pose.position;
    const UnitId captain{1};
    Command attack;
    attack.kind = CommandKind::IssueOrder;
    attack.unit = captain;
    attack.order = {.issuer = {1}, .recipient = company.id, .type = OrderType::Attack,
                    .priority = PlayerOrderPriority, .point = reported};
    SUBCASE("regiment destroyed while out of sight") { attack.order.target_regiment = enemy.id; }
    SUBCASE("figure destroyed while out of sight") { attack.order.target_unit = enemy.units.front(); }
    const CommandEnvelope input[]{
        {world.tick, 1, {.kind = CommandKind::AcquireControl, .unit = captain}},
        {world.tick, 2, attack}
    };
    FlatNavigationService nav;
    REQUIRE(Step(world, input, {}, nav));
    REQUIRE(company.order);
    REQUIRE(company.order->status == OrderStatus::Active);
    REQUIRE(HasPersonalOrder(company));
    const auto last_observed_position = company.order->point;
    REQUIRE(ReleaseControl(world, captain) == Status::Ok);
    for (const auto id : enemy.units) {
        auto *unit = FindUnit(world, id);
        unit->pose.position.x += 120.f;
        unit->alive = false;
        unit->health = 0.f;
        unit->control = ControlMode::Dead;
    }
    enemy.pose.position.x += 120.f;
    enemy.units.clear();
    for (unsigned tick = 0; tick < 25; ++tick) {
        REQUIRE(c::UpdateCommand(world, nav).status == c::StubStatus::Ready);
        UpdateOfficers(world, nav);
        ++world.tick;
    }
    CHECK(HasPersonalOrder(company));
    REQUIRE(company.order);
    CHECK(company.order->status == OrderStatus::Active);
    CHECK(company.order->point == last_observed_position);
    CHECK(company.ai_action == OrderType::MoveTo);
    REQUIRE_FALSE(company.route.empty());
    CHECK(company.route.back().position == last_observed_position);
}

TEST_CASE("runtime.positional_personal_attack_finishes_on_the_designated_line") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.tactical_command = scenario.rules.adaptive_battle = true;
    auto created = CreateWorld(scenario, 52);
    REQUIRE(created);
    auto &world = created.value;
    const auto &company = *FindRegiment(world, {1});
    const Vec3 line{-10.f, 3.f, 0.f};
    Command attack;
    attack.kind = CommandKind::IssueOrder;
    attack.unit = {1};
    attack.order = {.issuer = {1}, .recipient = company.id, .type = OrderType::Attack,
                    .priority = PlayerOrderPriority, .point = line};
    const CommandEnvelope input[]{
        {0, 1, {.kind = CommandKind::AcquireControl, .unit = {1}}},
        {0, 2, attack},
        {1, 3, {.kind = CommandKind::AcquireControl, .unit = {2}}}
    };
    FlatNavigationService nav;
    REQUIRE(Step(world, input, {}, nav));
    REQUIRE(HasPersonalOrder(company));
    CHECK(company.order->status == OrderStatus::Active);
    for (unsigned tick = 0; tick < 140 && HasPersonalOrder(company); ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(company.personal_order);
    CHECK(company.personal_order->end == PersonalOrderEnd::Completed);
    CHECK(Distance(company.pose.position, line) < .75f);
}

TEST_CASE("runtime.personal_attack_reports_an_unreachable_search_area") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.tactical_command = scenario.rules.adaptive_battle = true;
    Vec3 line{-10.f, 7.f, 0.f};
    bool temporary = false;
    bool waiting_for_gate = false;
    const auto install_gate = [&] {
        scenario.fortress = MarchFortress{{25.f, 7.f, 0.f}, 12.f, 10.f, .8f, 4.8f};
        const auto gate = MarchFortressGatehouse(*scenario.fortress);
        scenario.obstacles.push_back(gate);
        scenario.siege_segments.push_back({gate, SiegeSegmentKind::Gate});
        return Vec3{.5f * (gate.min_x + gate.max_x), .5f * (gate.min_y + gate.max_y), 0.f};
    };
    SUBCASE("the objective lies inside a solid wall") {
        scenario.obstacles.push_back({-12.f, 5.f, -8.f, 9.f, false});
    }
    SUBCASE("the solid wall is separate from an intact fortress gate") {
        install_gate();
        scenario.obstacles.push_back({-12.f, 5.f, -8.f, 9.f, false});
    }
    SUBCASE("the objective lies inside the gate while it is still closed") {
        line = install_gate();
        waiting_for_gate = true;
    }
    SUBCASE("the objective is on the other side of a continuous solid wall") {
        scenario.obstacles.push_back({-35.f, 2.f, 20.f, 4.f, false});
    }
    SUBCASE("the objective is temporarily occupied by a friendly regiment") {
        temporary = true;
        std::ranges::find(scenario.regiments, RegimentId{3}, &RegimentSpec::id)->pose.position = line;
        std::ranges::find(scenario.units, UnitId{9}, &UnitSpec::id)->pose.position = line;
    }
    auto created = CreateWorld(scenario, 52);
    REQUIRE(created);
    auto &world = created.value;
    const auto &company = *FindRegiment(world, {1});
    if (temporary) {
        REQUIRE(SubmitOrder(world, {.recipient = {3}, .type = OrderType::HoldLine,
            .priority = PlayerOrderPriority, .point = line, .player_direct = true}) == Status::Ok);
    }
    Command attack;
    attack.kind = CommandKind::IssueOrder;
    attack.unit = {1};
    attack.order = {.issuer = {1}, .recipient = company.id, .type = OrderType::Attack,
                    .priority = PlayerOrderPriority, .point = line};
    const CommandEnvelope input[]{
        {0, 1, {.kind = CommandKind::AcquireControl, .unit = {1}}},
        {0, 2, attack},
        {1, 3, {.kind = CommandKind::AcquireControl, .unit = {2}}}
    };
    const GridNavigationService nav(scenario.obstacles, .5f, 90, 90, {-30.f, -20.f, 0.f});
    REQUIRE(Step(world, input, {}, nav));
    for (unsigned tick = 0; tick < 25; ++tick)
        REQUIRE(Step(world, {}, {}, nav));

    REQUIRE(company.personal_order);
    if (waiting_for_gate) {
        CHECK(SiegeSegmentIntact(world, 1));
        CHECK(HasPersonalOrder(company));
        CHECK(company.route.empty());
        const auto initial_distance = Distance(company.pose.position, line);
        REQUIRE(DamageSiegeSegment(world, 1, {5}, SiegeGateHits));
        const GridNavigationService breached_nav(world.scenario.obstacles, .5f, 90, 90, {-30.f, -20.f, 0.f});
        for (unsigned tick = 0; tick < 40; ++tick)
            REQUIRE(Step(world, {}, {}, breached_nav));
        CHECK(HasPersonalOrder(company));
        CHECK(Distance(company.pose.position, line) < initial_distance - 1.f);
    } else if (temporary) {
        CHECK(HasPersonalOrder(company));
        CHECK(company.route.empty());
        const Vec3 clear{-24.f, 0.f, 0.f};
        FindRegiment(world, {3})->pose.position = clear;
        FindUnit(world, {9})->pose.position = clear;
        for (unsigned tick = 0; tick < 240 && HasPersonalOrder(company); ++tick)
            REQUIRE(Step(world, {}, {}, nav));
        CHECK(company.personal_order->end == PersonalOrderEnd::Completed);
        CHECK(Distance(company.pose.position, line) < .75f);
    } else {
        CHECK(company.personal_order->end == PersonalOrderEnd::Unreachable);
        CHECK(std::ranges::any_of(world.command_state->communications.messages, [](const auto &message) {
            const auto *report = std::get_if<c::SituationReport>(&message.payload);
            return report && report->sender == c::NodeId{4} && report->recipient == c::NodeId{3} &&
                report->kind == c::ReportKind::NeedSupport && !report->about_task;
        }));
    }
}

TEST_CASE("runtime.courier_route_and_death_are_checked") {
    auto made = CreateWorld(CommandDuel(false), 44);
    REQUIRE(made.status == Status::Ok);
    World world = std::move(made.value);
    REQUIRE(world.command_state);
    c::MessageEnvelope message;
    message.id = {10};
    message.sender = {1};
    message.recipient = {2};
    message.channel = c::DeliveryChannel::Courier;
    message.courier = {1};
    message.created_tick = 0;
    message.delivery_tick = 100;
    message.status = c::DeliveryStatus::InTransit;
    c::CommandTask payload;
    payload.id = {10};
    payload.issuer = message.sender;
    payload.recipient = message.recipient;
    payload.action = c::TaskKind::HoldArea;
    message.payload = payload;
    world.command_state->communications.messages.push_back(message);
    world.command_state->next_message_id = {11};
    NoPathNavigation no_path;
    auto updated = c::UpdateCommand(world, no_path);
    REQUIRE(updated.status == c::StubStatus::Ready);
    CHECK(world.command_state->communications.messages[0].status == c::DeliveryStatus::Lost);

    world.command_state->communications.messages[0].status = c::DeliveryStatus::InTransit;
    FindUnit(world, {1})->alive = false;
    updated = c::UpdateCommand(world, no_path);
    INFO(updated.reason);
    REQUIRE(updated.status == c::StubStatus::Ready);
    CHECK(world.command_state->communications.messages[0].status == c::DeliveryStatus::Lost);
}

TEST_CASE("runtime.unreachable_regiment_reports_support_request") {
    auto made = CreateWorld(CommandDuel(), 45);
    REQUIRE(made.status == Status::Ok);
    World world = std::move(made.value);
    NoPathNavigation no_path;
    for (int i = 0; i < 12; ++i)
        REQUIRE(Step(world, {}, {}, no_path).status == Status::Ok);
    REQUIRE(world.command_state);
    CHECK(std::any_of(world.command_state->communications.messages.begin(),
                      world.command_state->communications.messages.end(), [](const auto &message) {
                          const auto *report = std::get_if<c::SituationReport>(&message.payload);
                          return report && report->kind == c::ReportKind::NeedSupport;
                      }));
}

TEST_CASE("runtime.commander_loss_report_retains_a_valid_observation") {
    auto made = CreateWorld(CommandDuel(false), 47);
    REQUIRE(made);
    World world = std::move(made.value);
    auto *fallen = FindUnit(world, {1});
    REQUIRE(fallen);
    fallen->alive = false;
    fallen->health = 0;
    fallen->control = ControlMode::Dead;
    auto *regiment = FindRegiment(world, {1});
    REQUIRE(regiment);
    std::erase(regiment->units, UnitId{1});

    FlatNavigationService nav;
    auto updated = command::UpdateCommand(world, nav);
    REQUIRE(updated.status == command::StubStatus::Ready);
    REQUIRE(world.command_state);
    auto lost = std::find_if(world.command_state->communications.messages.begin(),
                             world.command_state->communications.messages.end(), [](const auto &m) {
                                 const auto *report = std::get_if<command::SituationReport>(&m.payload);
                                 return report && report->kind == command::ReportKind::CommanderLost;
                             });
    REQUIRE(lost != world.command_state->communications.messages.end());
    const auto &report = std::get<command::SituationReport>(lost->payload);
    CHECK(report.situation.observer == report.sender);
    CHECK(report.situation.tick == report.created_tick);
    CHECK(Restore(Capture(world)));
}

TEST_CASE("runtime.command_loss_names_a_real_successor_or_leaves_the_post_vacant") {
    for (const bool reserve : {false, true}) {
        auto scenario = CommandDuel(false);
        scenario.rules.regiment_tactics = true;
        if (reserve) {
            auto deputy = scenario.units.front();
            deputy.id = {9};
            scenario.units.push_back(deputy);
            scenario.officers.push_back({{9}, deputy.id, 2});
            auto &hierarchy = scenario.command_setup->hierarchy;
            auto profile = hierarchy.officers.back();
            profile.officer = {9};
            hierarchy.officers.push_back(profile);
            hierarchy.nodes.back().succession.push_back({9});
        }
        auto created = CreateWorld(scenario, 2);
        REQUIRE(created);
        auto &world = created.value;
        auto &fallen = world.units.front();
        fallen.alive = false;
        fallen.health = 0;
        fallen.control = ControlMode::Dead;
        std::erase(world.regiments.front().units, fallen.id);
        world.tick = 20;
        FlatNavigationService nav;
        REQUIRE(c::UpdateCommand(world, nav).status == c::StubStatus::Ready);
        const auto expected = reserve ? EventKind::OfficerSucceeded : EventKind::CommandVacant;
        const auto event = std::ranges::find(world.events, expected, &BattleEvent::kind);
        REQUIRE(event != world.events.end());
        CHECK(event->source == (reserve ? UnitId{9} : UnitId{}));
        CHECK(event->target == fallen.id);
        CHECK(event->regiment == fallen.regiment);
        CHECK(event->tick == world.tick);
        world.events.clear();
        REQUIRE(c::UpdateCommand(world, nav).status == c::StubStatus::Ready);
        CHECK(std::ranges::find(world.events, expected, &BattleEvent::kind) == world.events.end());
    }
}

TEST_CASE("runtime.future_dated_initial_mission_is_rejected") {
    auto scenario = CommandDuel(false);
    c::CommandTask mission;
    mission.id = {1};
    mission.recipient = {1};
    mission.action = c::TaskKind::HoldArea;
    mission.created_tick = 1;
    mission.status = c::TaskStatus::Active;
    scenario.command_setup->missions.push_back(mission);
    CHECK(CreateWorld(scenario, 48).status == Status::InvalidInput);
}

TEST_CASE("runtime.task_submission_checks_authority_side_and_ids") {
    auto made = CreateWorld(CommandDuel(false), 46);
    REQUIRE(made.status == Status::Ok);
    World world = std::move(made.value);
    c::CommandTask task;
    task.recipient = {1};
    task.action = c::TaskKind::Attack;
    task.intent.target_regiment = {1}; // Friendly to the Army.
    CHECK(c::SubmitTask(world, task).status == c::StubStatus::InvalidInput);
    task.intent.target_regiment = {2};
    task.issuer = {2}; // Army tasks may only be submitted externally to the root.
    CHECK(c::SubmitTask(world, task).status == c::StubStatus::InvalidInput);
    task.issuer = {};
    auto accepted = c::SubmitTask(world, task);
    REQUIRE(accepted.status == c::StubStatus::Ready);
    REQUIRE(accepted.value);
    CHECK(accepted.value->value != 0);
}

TEST_CASE("runtime.group_does_not_assign_a_player_held_regiment_to_lead_its_assault") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.local_melee = true;
    scenario.regiments[0].pose.position = {0, 0, 0};
    scenario.regiments[1].pose.position = {8, 0, 0};
    scenario.regiments[2].pose.position = {0, 6, 0};
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    c::CommandTask mission;
    mission.id = {1};
    mission.recipient = {3};
    mission.action = c::TaskKind::Attack;
    mission.intent.target_regiment = {2};
    mission.intent.objective_position = {8, 0, 0};
    mission.authority.initiative = c::InitiativePolicy::WithinIntent;
    mission.authority.may_pursue = true;
    scenario.command_setup->missions.push_back(mission);

    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    Order hold;
    hold.recipient = {1};
    hold.point = world.regiments.front().pose.position;
    hold.type = OrderType::HoldLine;
    hold.player_direct = true;
    hold.priority = PlayerOrderPriority;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);

    const FlatNavigationService nav;
    for (int tick = 0; tick < 5; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    const auto &tasks = world.command_state->nodes.front().sent_tasks;
    const auto attack = std::ranges::find(tasks, c::TaskKind::Attack, &c::CommandTask::action);
    REQUIRE(attack != tasks.end());
    CHECK(attack->recipient == c::NodeId{5});
    CHECK(world.regiments.front().order->player_direct);
    CHECK(world.regiments.front().order->type == OrderType::HoldLine);
}

TEST_CASE("runtime.group_commitment_keeps_one_message_across_due_decisions") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.local_melee = true;
    auto &primary = scenario.regiments[1];
    primary.pose.position.x = 2.f;
    for (auto &unit : scenario.units) {
        if (unit.regiment == primary.id)
            unit.pose = primary.pose;
        unit.weapon.damage = 0;
    }
    auto alternate = primary;
    alternate.id = {4};
    alternate.formation.columns = 1;
    alternate.pose.position.y = 9.f;
    scenario.regiments.push_back(alternate);
    auto unit = scenario.units[4];
    unit.id = {10};
    unit.regiment = alternate.id;
    unit.pose = alternate.pose;
    scenario.units.push_back(unit);

    c::CommandTask mission;
    mission.id = {1};
    mission.recipient = {3};
    mission.action = c::TaskKind::Attack;
    mission.intent.target_regiment = {2};
    mission.intent.objective_position = {2, 0, 0};
    mission.authority.initiative = c::InitiativePolicy::WithinIntent;
    mission.authority.may_pursue = true;
    mission.authority.may_change_target = true;
    scenario.command_setup->missions.push_back(mission);

    struct PreferAction final : c::ITacticalEvaluator {
        c::TaskKind action{c::TaskKind::Support};
        mutable unsigned calls{};
        c::StubResult<std::vector<c::ActionScore>> Evaluate(const c::EvaluationRequest &request) const override {
            ++calls;
            std::vector<c::ActionScore> scores;
            for (uint32_t i = 0; i < request.options.size(); ++i)
                scores.push_back({i, request.options[i].action == action ? 1.f : 0.f, {}});
            return {c::StubStatus::Ready, std::move(scores), {}};
        }
    } evaluator;

    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    FlatNavigationService navigation;
    const auto assignment = [&] {
        const auto &tasks = world.command_state->nodes.front().sent_tasks;
        const auto found = std::ranges::find(tasks, c::NodeId{5}, &c::CommandTask::recipient);
        return found == tasks.end() ? c::CommandTask{} : *found;
    };
    const SimulationOptions options{50, 1, &evaluator, true};
    for (int i = 0; i < 40 && evaluator.calls == 0; ++i)
        REQUIRE(Step(world, {}, options, navigation));
    REQUIRE(evaluator.calls == 1);
    const auto original = assignment();
    REQUIRE(original.id);
    REQUIRE(original.action == c::TaskKind::Support);
    evaluator.action = c::TaskKind::Attack;
    for (int i = 0; i < 8; ++i) {
        world.command_state->nodes.front().schedule.next_think_tick = world.tick;
        REQUIRE(Step(world, {}, options, navigation));
        CHECK(assignment() == original);
        CHECK(evaluator.calls == 1);
    }
    const auto &messages = world.command_state->communications.messages;
    CHECK(std::ranges::count_if(messages, [](const auto &message) {
        const auto *task = std::get_if<c::CommandTask>(&message.payload);
        return task && task->recipient == c::NodeId{5} && task->action == c::TaskKind::Support;
    }) == 1);
}

TEST_CASE("runtime.three_command_levels_deliver_the_second_regiments_assignment_before_it_acts") {
    bool alternate_visible = true;
    bool manual_wing = false;
    bool lose_message = false;
    SUBCASE("a visible and reachable second enemy gets a separate attack") {}
    SUBCASE("the weaker wing stages in support and keeps that order when a new enemy appears") {
        alternate_visible = false;
    }
    SUBCASE("a manually held wing stays put") {
        manual_wing = true;
    }
    SUBCASE("a lost support dispatch is retried unchanged") {
        alternate_visible = false;
        lose_message = true;
    }
    SUBCASE("a lost alternate attack dispatch is retried unchanged") {
        lose_message = true;
    }

    auto scenario = TwoRegimentGroup();
    scenario.rules.local_melee = true;
    auto &setup = *scenario.command_setup;
    setup.hierarchy.nodes[0].parent = {1};
    setup.hierarchy.nodes[1].name = "Lead regiment";
    setup.hierarchy.nodes[2].name = "Wing regiment";
    c::CommandNode army;
    army.id = {1};
    army.level = c::Level::Army;
    army.commander = {4};
    army.children = {{3}};
    setup.hierarchy.nodes.insert(setup.hierarchy.nodes.begin(), army);
    c::OfficerProfile general;
    general.officer = army.commander;
    general.command_radius_m = 55.f;
    setup.hierarchy.officers.push_back(general);
    auto &primary = scenario.regiments[1];
    primary.pose.position.x = 2.f;
    for (auto &unit : scenario.units) {
        if (unit.regiment == primary.id)
            unit.pose = primary.pose;
        unit.weapon.damage = 0.f;
        unit.health = 100.f;
    }
    auto alternate = primary;
    alternate.id = {4};
    alternate.formation.columns = 1;
    alternate.pose.position = {1, alternate_visible ? 9.f : 90.f, 0};
    scenario.regiments.push_back(alternate);
    auto unit = scenario.units[4];
    unit.id = {10};
    unit.regiment = alternate.id;
    unit.pose = alternate.pose;
    scenario.units.push_back(unit);

    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    const auto wing_start = FindRegiment(world, {3})->pose.position;
    if (lose_message && !alternate_visible) {
        // Keep the original Support decision valid instead of turning it into a flank when the lead engages.
        Order hold_lead;
        hold_lead.recipient = {1};
        hold_lead.type = OrderType::HoldLine;
        hold_lead.priority = PlayerOrderPriority;
        hold_lead.point = FindRegiment(world, {1})->pose.position;
        REQUIRE(SubmitOrder(world, hold_lead) == Status::Ok);
    }
    if (manual_wing) {
        Order hold;
        hold.recipient = {3};
        hold.type = OrderType::HoldLine;
        hold.priority = PlayerOrderPriority;
        hold.point = wing_start;
        REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    }
    c::CommandTask mission;
    mission.recipient = {1};
    mission.action = c::TaskKind::Attack;
    mission.intent.objective_position = {2, 0, 0};
    mission.intent.target_regiment = {2};
    mission.authority.initiative = c::InitiativePolicy::WithinIntent;
    mission.authority.may_pursue = true;
    mission.authority.may_change_target = true;
    const auto submitted = c::SubmitTask(world, mission);
    REQUIRE(submitted.status == c::StubStatus::Ready);
    REQUIRE(submitted.value);

    const GridNavigationService navigation({}, 1.f, 81, 61, {-40, -30, 0});
    auto &nodes = world.command_state->nodes;
    c::TaskId assigned{};
    std::optional<c::CommandTask> lost_task;
    Vec3 stage{};
    Tick delivered{};
    bool in_transit = false, issued_move = false, progressed = false;
    bool loss_confirmed = false;
    for (int tick = 0; tick < 150 && !progressed; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        const auto &group = nodes[1];
        const auto &wing = nodes[3];
        const auto &regiment = *FindRegiment(world, {3});
        const auto &army_orders = nodes[0].sent_tasks;
        const auto assigned_group = std::ranges::find(army_orders, c::NodeId{3}, &c::CommandTask::recipient);
        const auto main = std::ranges::find(group.sent_tasks, c::NodeId{4}, &c::CommandTask::recipient);
        const auto second = std::ranges::find(group.sent_tasks, c::NodeId{5}, &c::CommandTask::recipient);
        if (!assigned && assigned_group != army_orders.end() && assigned_group->parent_task == *submitted.value &&
            assigned_group->id == group.memory.active_task && main != group.sent_tasks.end() &&
            main->action == c::TaskKind::Attack &&
            second != group.sent_tasks.end()) {
            CHECK(main->intent.target_regiment == RegimentId{2});
            CHECK(group.memory.active_task == main->parent_task);
            CHECK(second->parent_task == main->parent_task);
            assigned = second->id;
            if (!manual_wing) {
                CHECK(std::ranges::any_of(group.memory.recent_decisions, [](const auto &decision) {
                    return decision.explanation.find("Lead regiment leads") != std::string::npos;
                }));
                const auto situation = c::BuildSituation(world, world.command_state->hierarchy, {3}, world.tick);
                REQUIRE(situation.value);
                const auto observed = std::ranges::find(situation.value->contacts, RegimentId{4},
                                                       &c::KnownContact::regiment);
                CHECK((observed != situation.value->contacts.end()) == alternate_visible);
                if (alternate_visible && observed != situation.value->contacts.end())
                    CHECK(FindAttackRoute(navigation, world, regiment, observed->estimated_pose,
                                          observed->regiment).status == Status::Ok);
                const auto expected = alternate_visible ? c::TaskKind::Attack : c::TaskKind::Support;
                REQUIRE(second->action == expected);
                CHECK(second->intent.target_regiment == RegimentId{alternate_visible ? 4u : 1u});
                if (alternate_visible)
                    CHECK(second->intent.objective_position == alternate.pose.position);
                else
                    CHECK(Distance(second->intent.objective_position, wing_start) > 1.f);
            }
            stage = second->intent.objective_position;
            if (lose_message) {
                lost_task = *second;
                auto &messages = world.command_state->communications.messages;
                const auto dispatch = std::ranges::find_if(messages, [&](const auto &message) {
                    const auto *task = std::get_if<c::CommandTask>(&message.payload);
                    return task && task->id == assigned &&
                        (message.status == c::DeliveryStatus::Queued || message.status == c::DeliveryStatus::InTransit);
                });
                REQUIRE(dispatch != messages.end());
                dispatch->status = c::DeliveryStatus::InTransit;
                dispatch->channel = c::DeliveryChannel::Courier;
                dispatch->courier = {999999}; // The simulation discovers the missing courier.
            } else if (!alternate_visible) {
                auto *enemy = FindRegiment(world, {4});
                auto *soldier = FindUnit(world, {10});
                enemy->pose.position.y = soldier->pose.position.y = 9.f;
                enemy->slots.front().position.y = 9.f;
            }
        }
        if (!assigned)
            continue;
        if (lost_task && assigned == lost_task->id) {
            CHECK(wing.memory.active_task != lost_task->id);
            loss_confirmed |= std::ranges::any_of(world.command_state->communications.messages, [&](const auto &message) {
                const auto *task = std::get_if<c::CommandTask>(&message.payload);
                return task && task->id == assigned && message.status == c::DeliveryStatus::Lost;
            });
            if (second != group.sent_tasks.end() && second->id != lost_task->id) {
                CHECK(second->action == lost_task->action);
                CHECK(second->recipient == lost_task->recipient);
                CHECK(second->intent == lost_task->intent);
                assigned = second->id;
            }
        }
        const auto received = std::ranges::find(wing.orders, assigned, &c::CommandTask::id);
        if (received == wing.orders.end()) {
            in_transit = true;
            CHECK(wing.memory.active_task != assigned);
            // Give the group a decision while its message is in transit.
            nodes[1].schedule.next_think_tick = world.tick;
        } else if (received->received_tick) {
            delivered = *received->received_tick;
        }
        if (manual_wing) {
            REQUIRE(regiment.order);
            CHECK(regiment.order->priority == PlayerOrderPriority);
            CHECK(regiment.pose.position == wing_start);
        } else {
            if (second != group.sent_tasks.end())
                REQUIRE(second->id == assigned);
            if (wing.memory.active_task == assigned && regiment.order && regiment.order->id == wing.last_order_id) {
                CHECK(delivered != 0);
                issued_move |= alternate_visible
                    ? regiment.order->type == OrderType::Attack && regiment.order->target_regiment == RegimentId{4}
                    : regiment.order->type == OrderType::MoveTo && regiment.order->point == stage;
                progressed |= issued_move && Distance(regiment.pose.position, wing_start) > 1.f;
            }
        }
    }
    CHECK(assigned);
    if (lose_message) {
        REQUIRE(lost_task);
        CHECK(loss_confirmed);
        CHECK(assigned != lost_task->id);
    }
    CHECK(in_transit);
    CHECK(delivered != 0);
    if (!manual_wing) {
        CHECK(issued_move);
        CHECK(progressed);
    }
}

TEST_CASE("runtime.independent_group_commander_leads_regiments_and_follows_their_movement") {
    auto scenario = CommandDuel(false);
    auto &setup = *scenario.command_setup;
    setup.hierarchy.nodes.erase(setup.hierarchy.nodes.begin(), setup.hierarchy.nodes.begin() + 2);
    setup.hierarchy.officers.erase(setup.hierarchy.officers.begin(), setup.hierarchy.officers.begin() + 2);
    auto &group = setup.hierarchy.nodes.front();
    group.parent = {};
    const UnitId commander_id{1000};
    scenario.officers[1].unit = commander_id;
    UnitSpec commander;
    commander.id = commander_id;
    commander.pose = {{-17, -3, 0}, 0};
    scenario.units.push_back(commander);
    c::CommandTask mission;
    mission.id = {1};
    mission.recipient = group.id;
    mission.action = c::TaskKind::Attack;
    mission.intent.target_regiment = {2};
    mission.intent.objective_position = {10, 0, 0};
    setup.missions.push_back(mission);

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(world.command_state);
    CHECK(world.regiments.front().units.size() == 4);
    CHECK_FALSE(FindUnit(world, commander_id)->regiment);
    FlatNavigationService navigation;
    for (int i = 0; i < 80; ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(Distance(FindUnit(world, commander_id)->pose.position, commander.pose.position) > 2.f);
    CHECK(world.command_state->hierarchy.nodes.front().commander == group.commander);
    CHECK_FALSE(world.command_state->nodes.front().memory.recent_decisions.empty());
    auto restored = Restore(Capture(world));
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
}


TEST_CASE("runtime.regiment_command_staff_effects_end_when_their_figures_are_lost") {
    auto scenario = CommandDuel(false);
    scenario.officers.front().charisma = 1.f;
    scenario.officers.front().lead_dist = 12.f;
    for (unsigned id = 9; id <= 10; ++id) {
        UnitSpec unit;
        unit.id = {id};
        unit.regiment = {1};
        unit.pose = scenario.regiments.front().pose;
        scenario.units.push_back(unit);
        scenario.officers.push_back({{id}, unit.id, id == 9 ? 3u : 4u, 1.f, 0.f, 1.f, 12.f});
    }
    auto &assignments = scenario.command_setup->hierarchy.support;
    assignments.push_back({{9}, {4}, c::SupportDuty::StandardBearer});
    assignments.push_back({{10}, {4}, c::SupportDuty::Musician});
    auto created = CreateWorld(scenario, 1);
    REQUIRE(created);
    auto &world = created.value;
    const auto &regiment = world.regiments.front();
    const auto effects = [&] { return GetStaffEffects(world, regiment); };
    CHECK(effects().panic_fraction == doctest::Approx(.36f));
    CHECK(effects().calm_ticks == 70);
    FindUnit(world, {9})->alive = false;
    CHECK(effects().panic_fraction == doctest::Approx(.44f));
    CHECK(effects().calm_ticks == 70);
    FindUnit(world, {10})->pose.position.x += 20.f;
    CHECK(effects().calm_ticks == 100);
    FindUnit(world, {1})->alive = false;
    CHECK(effects().panic_fraction == doctest::Approx(.5f));
}

TEST_CASE("runtime.group_support_follows_its_friendly_lead_and_can_be_restored") {
    auto scenario = TwoRegimentGroup();
    c::CommandTask mission;
    mission.recipient = {3};
    mission.action = c::TaskKind::Attack;
    mission.intent.target_regiment = {2};
    mission.intent.objective_position = {10, 0, 0};
    scenario.command_setup->missions.push_back(mission);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &state = *world.command_state;

    const auto perception = c::BuildSituation(world, state.hierarchy, {5}, world.tick);
    REQUIRE(perception.value);
    const auto &contacts = perception.value->contacts;
    CHECK(std::any_of(contacts.begin(), contacts.end(), [](const auto &contact) {
        return contact.regiment == RegimentId{1} && contact.allegiance == c::Allegiance::Friendly;
    }));
    CHECK(std::none_of(contacts.begin(), contacts.end(), [](const auto &contact) {
        return contact.regiment == RegimentId{3};
    }));
    CHECK(perception.value->threats.size() == 1);

    const auto &follower = state.nodes.back();
    FlatNavigationService navigation;
    for (int i = 0; i < 65 && follower.memory.state != c::FsmState::Supporting; ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(follower.memory.state == c::FsmState::Supporting);
    CHECK(Restore(Capture(world)));
}

TEST_CASE("runtime.support_requires_a_friendly_target_when_one_is_specified") {
    auto scenario = TwoRegimentGroup();
    c::CommandTask task;
    task.recipient = {3};
    task.action = c::TaskKind::Support;
    task.intent.target_regiment = {1};
    scenario.command_setup->missions.push_back(task);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    CHECK(c::SubmitTask(created.value, task).status == c::StubStatus::Ready);
    task.intent.target_regiment = {2};
    CHECK(c::SubmitTask(created.value, task).status == c::StubStatus::InvalidInput);
    task.action = c::TaskKind::Attack;
    task.intent.target_regiment = {1};
    CHECK(c::SubmitTask(created.value, task).status == c::StubStatus::InvalidInput);
}

TEST_CASE("runtime.completed_replacement_does_not_resume_same_parent_staging_order") {
    auto created = CreateWorld(TwoRegimentGroup(), 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &runtime = world.command_state->nodes.back();
    FlatNavigationService navigation;
    c::CommandTask task;
    task.issuer = {3};
    task.recipient = {5};
    task.action = c::TaskKind::MoveToArea;
    task.intent.objective_position = {-40, 0, 0};
    task.priority = 5;
    const auto staging = c::SubmitTask(world, task);
    REQUIRE(staging.value);
    REQUIRE(Step(world, {}, {}, navigation));
    REQUIRE(runtime.memory.active_task == *staging.value);

    task.intent.objective_position = FindRegiment(world, {3})->pose.position;
    const auto replacement = c::SubmitTask(world, task);
    REQUIRE(replacement.value);
    REQUIRE(Step(world, {}, {}, navigation));
    REQUIRE(runtime.memory.task_status == c::TaskStatus::Completed);
    for (int i = 0; i < 15; ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(runtime.memory.active_task != *staging.value);
    const auto old = std::find_if(runtime.orders.begin(), runtime.orders.end(),
                                 [&](const auto &entry) { return entry.id == *staging.value; });
    REQUIRE(old != runtime.orders.end());
    CHECK(old->status == c::TaskStatus::Cancelled);
}

TEST_CASE("runtime.lower_priority_assignment_keeps_the_current_order") {
    auto created = CreateWorld(TwoRegimentGroup(), 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &runtime = world.command_state->nodes.back();
    FlatNavigationService navigation;
    c::CommandTask task;
    task.issuer = {3};
    task.recipient = {5};
    task.action = c::TaskKind::MoveToArea;
    task.intent.objective_position = {-45, 0, 0};
    task.priority = 5;
    const auto preferred = c::SubmitTask(world, task);
    REQUIRE(preferred.value);
    REQUIRE(Step(world, {}, {}, navigation));

    task.intent.objective_position = {-35, 0, 0};
    task.priority = 4;
    REQUIRE(c::SubmitTask(world, task).value);
    REQUIRE(Step(world, {}, {}, navigation));
    CHECK(runtime.memory.active_task == *preferred.value);
    CHECK(runtime.memory.task_status == c::TaskStatus::Active);
}

TEST_CASE("runtime.field_group_adapts_a_failed_generated_station_within_its_objective") {
    auto scenario = CommandDuel(false);
    auto &setup = *scenario.command_setup;
    setup.hierarchy.nodes.erase(setup.hierarchy.nodes.begin(), setup.hierarchy.nodes.begin() + 2);
    setup.hierarchy.officers.erase(setup.hierarchy.officers.begin(), setup.hierarchy.officers.begin() + 2);
    setup.hierarchy.nodes.front().parent = {};
    scenario.rules.adaptive_battle = scenario.rules.regiment_tactics = scenario.rules.local_melee = true;
    scenario.regiments.back().pose.position.x = 45;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.weapon.damage = 0.f;
    }

    bool alternate_available = true;
    bool block_replacement = false;
    float objective_y = 0.f;
    SUBCASE("a reachable station exists next to the obstruction") {
        scenario.obstacles.push_back({9.f, -5.f, 11.f, 5.f});
        SUBCASE("the replacement remains available") {}
        SUBCASE("the first replacement becomes obstructed before delivery") {
            block_replacement = true;
        }
    }
    SUBCASE("all nearby stations are behind a solid barrier") {
        alternate_available = false;
        scenario.obstacles.push_back({0.f, -30.f, 20.f, 30.f});
    }
    SUBCASE("the navigation grid extends beyond the field edge") {
        objective_y = 7.f;
        scenario.regiments.front().pose.position.y = objective_y;
        for (auto &unit : scenario.units)
            if (unit.regiment == RegimentId{1})
                unit.pose.position.y = objective_y;
        scenario.field_bounds = TerrainFieldBounds{50.f, 11.f};
        scenario.obstacles.push_back({5.f, 2.5f, 11.f, 7.5f});
    }

    c::CommandTask mission;
    mission.recipient = {3};
    mission.action = c::TaskKind::HoldArea;
    mission.intent.objective_position = {10.f, objective_y, 0.f};
    mission.intent.objective_radius_m = 8.f;
    mission.authority.initiative = c::InitiativePolicy::WithinIntent;
    setup.missions.push_back(mission);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const auto &group = world.command_state->nodes.front();
    const auto &leaf = world.command_state->nodes.back();
    const auto &regiment = *FindRegiment(world, {1});
    const auto start = regiment.pose.position;
    GridNavigationService navigation(scenario.obstacles, 1.f, 81, 41, {-30, -20, 0});

    OrderId failed_order;
    c::TaskId failed_task;
    std::optional<Vec3> obstructed_replacement;
    unsigned failed_move_orders = 0;
    bool recorded_failure = false;
    for (int i = 0; i < 160; ++i) {
        REQUIRE(Step(world, {}, {}, navigation));
        if (regiment.order && regiment.order->type == OrderType::MoveTo &&
            regiment.order->status == OrderStatus::Failed && regiment.order->id != failed_order) {
            if (!failed_task)
                failed_task = leaf.memory.active_task;
            failed_order = regiment.order->id;
            ++failed_move_orders;
        }
        const auto failed = std::ranges::find(leaf.orders, failed_task, &c::CommandTask::id);
        recorded_failure |= failed != leaf.orders.end() && failed->status == c::TaskStatus::Failed;
        if (block_replacement && failed_task && !obstructed_replacement && !group.sent_tasks.empty() &&
            group.sent_tasks.front().id != failed_task) {
            const auto point = group.sent_tasks.front().intent.objective_position;
            obstructed_replacement = point;
            world.scenario.obstacles.push_back({point.x - .5f, point.y - .5f, point.x + .5f, point.y + .5f});
            navigation = GridNavigationService(world.scenario.obstacles, 1.f, 81, 41, {-30, -20, 0});
        }
    }
    REQUIRE(failed_task);
    CHECK(failed_move_orders == (block_replacement ? 2 : 1));
    CHECK(recorded_failure);
    REQUIRE(group.sent_tasks.size() == 1);

    if (alternate_available) {
        const auto &station = group.sent_tasks.front().intent.objective_position;
        CHECK(group.sent_tasks.front().action == mission.action);
        CHECK(group.sent_tasks.front().id != failed_task);
        CHECK(station != mission.intent.objective_position);
        if (block_replacement) {
            REQUIRE(obstructed_replacement);
            CHECK(station != *obstructed_replacement);
        }
        CHECK(Distance(station, mission.intent.objective_position) <= mission.intent.objective_radius_m);
        if (scenario.field_bounds) {
            const auto body = Footprint(regiment);
            const auto inset = TerrainFieldInset(*scenario.field_bounds, regiment.pose.yaw,
                                                .5f * body.depth_m, .5f * body.width_m);
            CHECK(std::abs(station.y) <= inset.y);
        }
        CHECK(Distance(regiment.pose.position, start) > 3.f);
        CHECK(Distance(regiment.pose.position, station) < 3.f);
    } else {
        CHECK(group.sent_tasks.front().id == failed_task);
        const auto previous = leaf.memory.active_task;
        mission.intent.objective_position = {-22, 0, 0};
        REQUIRE(c::SubmitTask(world, mission).value);
        for (int i = 0; i < 60; ++i)
            REQUIRE(Step(world, {}, {}, navigation));
        CHECK(leaf.memory.active_task != previous);
        CHECK(regiment.pose.position.x < start.x - 3.f);
    }
}

TEST_CASE("runtime.field_group_rechecks_bounded_advance_stations_before_reassigning") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.adaptive_battle = scenario.rules.regiment_tactics = scenario.rules.local_melee = true;
    scenario.field_bounds = TerrainFieldBounds{60.f, 30.f};
    scenario.regiments[0].pose.position = {20.f, 0.f, 0.f};
    scenario.regiments[1].pose.position = {52.f, 0.f, 0.f};
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.weapon.damage = 0.f;
    }
    c::CommandTask mission;
    mission.recipient = {3};
    mission.action = c::TaskKind::MoveToArea;
    mission.intent.objective_position = scenario.regiments.front().pose.position;
    mission.intent.objective_radius_m = 20.f;
    mission.authority.initiative = c::InitiativePolicy::WithinIntent;
    mission.authority.may_change_target = mission.authority.may_pursue = true;
    mission.authority.pursuit_limit_m = 20.f;
    scenario.command_setup->missions.push_back(mission);

    bool blocked_from_start = false;
    bool replace_mission = false;
    SUBCASE("a reachable shift does not restart the live march") {}
    SUBCASE("a new station is obstructed while the old march is progressing") {
        scenario.obstacles.push_back({4.f, 1.5f, 8.f, 10.f});
    }
    SUBCASE("a failed station stays blocked through replanning and later opens") {
        blocked_from_start = true;
        scenario.obstacles.push_back({0.f, -25.f, 12.f, 25.f});
    }
    SUBCASE("a new objective supersedes a failed station while the obstacle remains") {
        blocked_from_start = replace_mission = true;
        scenario.obstacles.push_back({0.f, -25.f, 12.f, 25.f});
    }

    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &group = world.command_state->nodes.front();
    auto &lead = *FindRegiment(world, {1});
    const auto &follower = *FindRegiment(world, {3});
    GridNavigationService navigation(scenario.obstacles, 1.f, 121, 61, {-60.f, -30.f, 0.f});
    const auto step = [&] {
        // A busy group is woken between its scheduled decisions by leaf reports.
        group.schedule.next_think_tick = world.tick;
        REQUIRE(Step(world, {}, {}, navigation));
    };
    for (int i = 0; i < 10; ++i)
        step();
    const auto opening = std::ranges::find(group.sent_tasks, c::NodeId{5}, &c::CommandTask::recipient);
    REQUIRE(opening != group.sent_tasks.end());
    REQUIRE(opening->intent.objective_position == Vec3{6.f, 0.f, 0.f});
    const auto first_task = opening->id;
    const auto start = follower.pose.position;
    OrderId first_order;
    if (!blocked_from_start) {
        REQUIRE(follower.order);
        REQUIRE(follower.order->type == OrderType::MoveTo);
        REQUIRE(follower.order->status == OrderStatus::Active);
        first_order = follower.order->id;

        const auto observed = c::BuildSituation(world, world.command_state->hierarchy, {5}, world.tick);
        REQUIRE(observed.value);
        c::SituationReport request;
        request.kind = c::ReportKind::NeedSupport;
        request.sender = {5};
        request.recipient = {3};
        request.about_task = first_task;
        request.created_tick = request.observed_tick = world.tick;
        request.situation = *observed.value;
        request.explanation = "Request support during the march.";
        group.reports.push_back(request);
        lead.pose.yaw = .2f;
        step();
        const auto still_active = std::ranges::find(group.sent_tasks, c::NodeId{5}, &c::CommandTask::recipient);
        REQUIRE(still_active != group.sent_tasks.end());
        CHECK(still_active->id == first_task);
        CHECK(still_active->status == c::TaskStatus::Active);
    }

    // The lead wheels while the army's objective stays fixed. Each angle
    // changes the nominal station, regardless of the follower's progress.
    for (int i = 0; i < 145; ++i) {
        lead.pose.yaw = .2f + .001f * float(i % 20);
        step();
    }
    const auto station = std::ranges::find(group.sent_tasks, c::NodeId{5}, &c::CommandTask::recipient);
    REQUIRE(station != group.sent_tasks.end());
    CHECK(station->id == first_task);
    if (blocked_from_start) {
        CHECK(station->status == c::TaskStatus::Failed);
        CHECK(follower.pose.position == start);
        if (replace_mission) {
            mission.intent.objective_position = {-38.f, 0.f, 0.f};
            const auto replacement = c::SubmitTask(world, mission);
            REQUIRE(replacement.value);
            step();
            const auto new_station = std::ranges::find(group.sent_tasks, c::NodeId{5}, &c::CommandTask::recipient);
            REQUIRE(new_station != group.sent_tasks.end());
            CHECK(new_station->parent_task == *replacement.value);
        } else {
            world.scenario.obstacles.clear();
            navigation = GridNavigationService({}, 1.f, 121, 61, {-60.f, -30.f, 0.f});
        }
        for (int i = 0; i < 125; ++i) {
            lead.pose.yaw = 0.f;
            step();
        }
        const auto reopened = std::ranges::find(group.sent_tasks, c::NodeId{5}, &c::CommandTask::recipient);
        REQUIRE(reopened != group.sent_tasks.end());
        CHECK(reopened->id != first_task);
        if (!replace_mission)
            CHECK(reopened->intent.objective_position == Vec3{6.f, 0.f, 0.f});
        CHECK(Distance(follower.pose.position, start) > 3.f);
    } else {
        REQUIRE(follower.order);
        CHECK(follower.order->id == first_order);
        CHECK(follower.order->status == OrderStatus::Active);
        CHECK(Distance(follower.pose.position, start) > 3.f);
    }
}

TEST_CASE("runtime.withdrawal_breaks_contact_when_formation_cannot_turn_in_place") {
    auto scenario = test::Duel(12);
    bool shoreline = false;
    SUBCASE("blocked by the facing regiment") {}
    SUBCASE("blocked by riverbank before grid planning can turn") {
        shoreline = true;
        scenario.obstacles.push_back({-1.45f, 2.15f, 3.f, 6.f});
    }
    scenario.rules.local_melee = true;
    auto &blue = scenario.regiments.front();
    blue.pose = {{-1.7f, 0, 0}, .16f};
    blue.rally_point = {-8, 4, 0};
    scenario.regiments.back().pose = {{1.7f, 0, 0}, Pi};
    for (auto &regiment : scenario.regiments)
        regiment.formation = {4, 1.1f, .25f};
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.weapon.damage = 0.f;
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    GridNavigationService navigation(scenario.obstacles, 1.f, 41, 41, {-20, -20, 0});
    if (shoreline) {
        CHECK(navigation.CanTraverse(blue.pose, blue.pose, Footprint(world.regiments.front())));
        CHECK(navigation.FindPath({blue.pose, blue.rally_point, Footprint(world.regiments.front())})
                  .status == Status::NoPath);
    }
    REQUIRE(Step(world, {}, {}, navigation));
    REQUIRE(world.regiments.front().melee_engaged);
    Order withdraw;
    withdraw.recipient = blue.id;
    withdraw.type = OrderType::Withdraw;
    withdraw.point = blue.rally_point;
    REQUIRE(SubmitOrder(world, withdraw) == Status::Ok);
    for (int i = 0; i < 60; ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(Distance(world.regiments.front().pose.position, blue.pose.position) > 2.f);
    CHECK_FALSE(world.regiments.front().melee_engaged);
}

namespace {
Scenario RecoveryGroup() {
    auto scenario = CommandDuel(false);
    auto &setup = *scenario.command_setup;
    setup.hierarchy.nodes.erase(setup.hierarchy.nodes.begin(), setup.hierarchy.nodes.begin() + 2);
    setup.hierarchy.officers.erase(setup.hierarchy.officers.begin(), setup.hierarchy.officers.begin() + 2);
    setup.hierarchy.nodes.front().parent = {};
    for (auto &profile : setup.hierarchy.officers)
        profile.command_radius_m = 12.f;
    scenario.rules.local_melee = true;
    for (auto &regiment : scenario.regiments) {
        regiment.pose.position.x = regiment.team ? 1.5f : -1.5f;
        regiment.formation = {2, 1.1f, .25f};
    }
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.health = 100.f;
        unit.weapon.damage = 0.f;
    }
    scenario.units[1].archer = true;
    scenario.units[1].weapon.range = 16.f;
    c::CommandTask mission;
    mission.id = {1};
    mission.recipient = {3};
    mission.action = c::TaskKind::Attack;
    mission.intent.target_regiment = {2};
    mission.intent.objective_position = scenario.regiments.back().pose.position;
    mission.authority.initiative = c::InitiativePolicy::WithinIntent;
    mission.authority.may_change_target = true;
    mission.authority.may_pursue = true;
    mission.authority.pursuit_limit_m = 20.f;
    setup.missions.push_back(mission);
    return scenario;
}

void MoveRegimentForObservation(World &world, RegimentId id, Vec3 position) {
    auto *regiment = FindRegiment(world, id);
    const auto delta = position - regiment->pose.position;
    regiment->pose.position = position;
    for (auto id : regiment->units)
        FindUnit(world, id)->pose.position = FindUnit(world, id)->pose.position + delta;
}
} // namespace

TEST_CASE("runtime.breaking_contact_retains_the_attack_and_reacquires_the_same_target") {
    auto created = CreateWorld(RecoveryGroup(), 42);
    REQUIRE(created);
    auto &world = created.value;
    FlatNavigationService navigation;
    for (int i = 0; i < 50; ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    REQUIRE(world.regiments.front().melee_engaged);
    REQUIRE(FindUnit(world, {2})->dagger_drawn);
    MoveRegimentForObservation(world, {2}, {19, 0, 0});
    for (int i = 0; i < 125; ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK_FALSE(world.regiments.front().melee_engaged);
    CHECK_FALSE(FindUnit(world, {2})->dagger_drawn);
    auto &group = world.command_state->nodes.front();
    CHECK(group.orders.front().status == c::TaskStatus::Active);
    CHECK(group.memory.state == c::FsmState::Regrouping);
    CHECK_FALSE(group.memory.target);
    MoveRegimentForObservation(world, {2}, {5, 0, 0});
    const auto before = world.regiments.front().pose.position;
    for (int i = 0; i < 75; ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    CHECK(group.memory.target == RegimentId{2});
    CHECK(group.orders.front().status == c::TaskStatus::Active);
    CHECK(world.regiments.front().ai_action == OrderType::Attack);
    CHECK(world.regiments.front().ai_target == RegimentId{2});
    CHECK(Distance(before, world.regiments.front().pose.position) > 1.f);
}

TEST_CASE("runtime.defeated_enemy_is_replaced_by_a_reachable_enemy_within_attack_intent") {
    auto scenario = RecoveryGroup();
    auto enemy = scenario.regiments.back();
    enemy.id = {3};
    enemy.pose.position = {8, 2, 0};
    scenario.regiments.push_back(enemy);
    auto soldier = scenario.units.back();
    soldier.id = {9};
    soldier.regiment = {3};
    soldier.pose = enemy.pose;
    scenario.units.push_back(soldier);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    FlatNavigationService navigation;
    for (int i = 0; i < 50; ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    REQUIRE(world.command_state->nodes.front().memory.target == RegimentId{2});
    for (auto &unit : world.units)
        if (unit.regiment == RegimentId{2}) {
            unit.alive = false;
            unit.health = 0.f;
            unit.control = ControlMode::Dead;
        }
    FindRegiment(world, {2})->units.clear();
    for (int i = 0; i < 14; ++i)
        REQUIRE(Step(world, {}, {}, navigation));
    auto &group = world.command_state->nodes.front();
    CHECK(group.memory.target == RegimentId{3});
    CHECK(group.orders.front().status == c::TaskStatus::Active);
    CHECK(world.regiments.front().ai_target == RegimentId{3});
}


TEST_CASE("runtime.straggler_melee_does_not_pin_two_separated_regiments") {
    auto scenario = test::Duel(5);
    scenario.rules.local_melee = true;
    auto &blue = scenario.units.front();
    auto &orange = scenario.units[5];
    blue.archer = true;
    blue.weapon.range = 16.f;
    blue.pose.position = {-.38f, 0, 0};
    orange.pose.position = {.38f, 0, 0};
    auto &watching_archer = scenario.units[6];
    watching_archer.archer = true;
    watching_archer.weapon.range = 16.f;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    FlatNavigationService navigation;
    REQUIRE(Step(world, {}, {}, navigation));
    CHECK_FALSE(world.regiments[0].melee_engaged);
    CHECK_FALSE(world.regiments[1].melee_engaged);
    CHECK(FindUnit(world, blue.id)->dagger_drawn);
    CHECK(FindUnit(world, blue.id)->pose.position.x < blue.pose.position.x);
    CHECK(std::none_of(world.events.begin(), world.events.end(), [&](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == watching_archer.id &&
               event.target == blue.id && event.projectile;
    }));
}

TEST_CASE("runtime.retreat_steps_out_of_column_when_the_reserve_is_behind_it") {
    auto scenario = test::Duel(12);
    scenario.rules.local_melee = true;
    float offset = 0;
    SUBCASE("between grid cells") {}
    SUBCASE("on a grid cell") { offset = -.35f; }
    scenario.regiments[0].pose = {{-1.65f + offset, 0, 0}, 0};
    scenario.regiments[0].rally_point = {-12.f, 7.f, 0};
    scenario.regiments[1].pose = {{1.65f + offset, 0, 0}, Pi};
    for (auto &regiment : scenario.regiments)
        regiment.formation = {4, 1.1f, .25f};
    auto reserve = scenario.regiments[0];
    reserve.id = {3};
    reserve.pose.position.x = -4.36f + offset;
    scenario.regiments.push_back(reserve);
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.weapon.damage = 0;
    }
    for (size_t i = 0; i < 12; ++i) {
        auto unit = scenario.units[i];
        unit.id = {25 + i};
        unit.regiment = reserve.id;
        unit.pose = reserve.pose;
        scenario.units.push_back(unit);
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    GridNavigationService grid({}, 1.f, 41, 41, {-20, -20, 0});
    REQUIRE(Step(world, {}, {}, grid));
    REQUIRE(world.regiments[0].melee_engaged);
    Order withdraw;
    withdraw.recipient = {1};
    withdraw.type = OrderType::Withdraw;
    withdraw.point = scenario.regiments[0].rally_point;
    REQUIRE(SubmitOrder(world, withdraw) == Status::Ok);
    Order relieve;
    relieve.recipient = {3};
    relieve.type = OrderType::Attack;
    relieve.target_regiment = {2};
    REQUIRE(SubmitOrder(world, relieve) == Status::Ok);
    float greatest_y = 0;
    bool reserve_attacked = false;
    bool saved_escape = false;
    for (int i = 0; i < 200; ++i) {
        REQUIRE(Step(world, {}, {}, grid));
        const auto &retreating = world.regiments[0];
        const auto &advancing = world.regiments[2];
        greatest_y = std::max(greatest_y, retreating.pose.position.y);
        if (!saved_escape && retreating.retreat_waypoint) {
            test::TempDir temp;
            const auto file = temp.path / "retreat.json";
            REQUIRE(io::SaveSnapshot(file, Capture(world)));
            const auto snapshot = io::LoadSnapshot(file);
            REQUIRE(snapshot);
            const auto restored = Restore(snapshot.value);
            REQUIRE(restored);
            CHECK(restored.value.regiments[0].retreat_waypoint == retreating.retreat_waypoint);
            CHECK(StateHash(restored.value) == StateHash(world));
            saved_escape = true;
        }
        for (const auto &event : world.events)
            reserve_attacked |= event.kind == EventKind::AttackLaunched && !event.projectile &&
                                event.source.value >= 25 && event.target.value >= 13 &&
                                event.target.value <= 24;
        CHECK_FALSE(RectanglesOverlap(retreating.pose, Footprint(retreating),
                                     advancing.pose, Footprint(advancing)));
    }
    CHECK(saved_escape);
    CHECK(greatest_y > 3.f);
    CHECK_FALSE(world.regiments[0].melee_engaged);
    CHECK(world.regiments[2].pose.position.x > reserve.pose.position.x + .25f);
    CHECK(reserve_attacked);
}

TEST_CASE("runtime.command_audit_counts_dispatch_delivery_and_external_order_blocks_without_changing_world") {
    auto control = CreateWorld(CommandDuel(), 42);
    auto observed = CreateWorld(CommandDuel(), 42);
    REQUIRE(control);
    REQUIRE(observed);
    FlatNavigationService nav;
    c::CommandAudit audit;
    for (int i = 0; i < 80; ++i) {
        REQUIRE(Step(control.value, {}, {}, nav));
        c::ScopedCommandAudit scoped(audit, c::GroupWingMode::Shadow);
        REQUIRE(Step(observed.value, {}, {}, nav));
        CHECK(StateHash(observed.value) == StateHash(control.value));
    }
    CHECK(audit.For(c::Level::Army).issued > 0);
    CHECK(audit.For(c::Level::Part).received > 0);
    CHECK(audit.For(c::Level::Group).received > 0);
    CHECK(audit.For(c::Level::Regiment).issued > 0);
    CHECK(audit.For(c::Level::Regiment).received > 0);

    Order player;
    player.recipient = {1};
    player.type = OrderType::Hold;
    player.player_direct = true;
    REQUIRE(SubmitOrder(observed.value, player) == Status::Ok);
    for (int i = 0; i < 80; ++i) {
        c::ScopedCommandAudit scoped(audit);
        REQUIRE(Step(observed.value, {}, {}, nav));
    }
    CHECK(audit.For(c::Level::Regiment).blocked > 0);
}


TEST_CASE("runtime.expanded_group_shadow_scores_around_player_orders_without_changing_the_world") {
    auto scenario = TwoRegimentGroup();
    scenario.rules.local_melee = true;
    scenario.regiments[0].pose.position = {0, 0, 0};
    scenario.regiments[1].pose.position = {8, 0, 0};
    scenario.regiments[2].pose.position = {0, 6, 0};
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.weapon.damage = 0.f;
    }
    const auto add_regiment = [&](size_t from, Vec3 point) {
        auto regiment = scenario.regiments[from];
        regiment.id = {scenario.regiments.size() + 1};
        regiment.formation.columns = 1;
        regiment.pose.position = point;
        scenario.regiments.push_back(regiment);
        auto unit = scenario.units[from == 0 ? 0 : 4];
        unit.id = {scenario.units.size() + 1};
        unit.regiment = regiment.id;
        unit.pose = regiment.pose;
        scenario.units.push_back(unit);
        return unit;
    };
    const auto guarded = add_regiment(0, {-5, -12, 0});
    add_regiment(1, {12, 9, 0});
    auto &setup = *scenario.command_setup;
    auto &hierarchy = setup.hierarchy;
    auto leaf = hierarchy.nodes.back();
    leaf.id = {6};
    leaf.regiment = guarded.regiment;
    leaf.commander = {guarded.id.value};
    scenario.officers.push_back({leaf.commander, guarded.id, 2});
    hierarchy.nodes.front().children.push_back(leaf.id);
    hierarchy.nodes.push_back(leaf);
    auto profile = hierarchy.officers.back();
    profile.officer = leaf.commander;
    hierarchy.officers.push_back(profile);

    c::CommandTask mission;
    mission.id = {1};
    mission.recipient = {3};
    mission.action = c::TaskKind::Attack;
    mission.intent.target_regiment = {2};
    mission.intent.objective_position = {8, 0, 0};
    mission.authority = {c::InitiativePolicy::WithinIntent, true, false, true, 30.f, {}};
    setup.missions.push_back(mission);

    struct PreferSupport final : c::ITacticalEvaluator {
        c::StubResult<std::vector<c::ActionScore>> Evaluate(const c::EvaluationRequest &request) const override {
            CHECK(request.feature_schema == c::GroupPolicyCommitmentFeatureSchema);
            std::vector<c::ActionScore> scores;
            for (uint32_t i = 0; i < request.options.size(); ++i) {
                CHECK(request.options[i].recipient == c::NodeId{5});
                scores.push_back({i, request.options[i].action == c::TaskKind::Support ? 1.f : 0.f, {}});
            }
            return {c::StubStatus::Ready, std::move(scores), {}};
        }
    } evaluator;
    auto control = CreateWorld(scenario, 23);
    auto shadow = CreateWorld(scenario, 23);
    REQUIRE(control);
    REQUIRE(shadow);
    Order hold;
    hold.recipient = guarded.regiment;
    hold.point = guarded.pose.position;
    hold.type = OrderType::HoldLine;
    hold.player_direct = true;
    hold.priority = PlayerOrderPriority;
    REQUIRE(SubmitOrder(control.value, hold) == Status::Ok);
    REQUIRE(SubmitOrder(shadow.value, hold) == Status::Ok);

    const FlatNavigationService nav;
    const SimulationOptions options{50, 1, &evaluator, true};
    c::CommandAudit audit;
    for (int tick = 0; tick < 40; ++tick) {
        REQUIRE(Step(control.value, {}, options, nav));
        c::ScopedCommandAudit scope(audit, c::GroupWingMode::Shadow);
        REQUIRE(Step(shadow.value, {}, options, nav));
        CHECK(StateHash(shadow.value) == StateHash(control.value));
    }
    const auto &summary = audit.For(c::Level::Group);
    CHECK(summary.shadow_evaluations > 0);
    CHECK(summary.shadow_overrides > 0);
    CHECK(summary.overrides == 0);
    CHECK(summary.wings_player_protected > 0);
    const auto *player = FindRegiment(shadow.value, guarded.regiment);
    REQUIRE(player->order);
    CHECK(player->order->player_direct);
    CHECK(player->order->type == OrderType::HoldLine);
}
