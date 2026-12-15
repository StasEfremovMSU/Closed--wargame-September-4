#include "JsonBindings.h"
#include "ReplayIo.h"
#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/OfficerOrders.h"
#include "battle/Snapshot.h"
#include "../src/RegimentDiscipline.h"
#include "doctest.h"

using namespace battle;

namespace {
constexpr UnitId Officer{1}, Lieutenant{2}, Standard{3}, FirstTrooper{4};
constexpr RegimentId Recipient{1};
using enum OfficerOrderAction;
constexpr auto OfficerOrderEvent = EventKind::OfficerOrder;

Command Voice(OfficerOrderAction action, UnitId officer = Officer, RegimentId recipient = Recipient) {
    return {.kind = CommandKind::OfficerOrder, .regiment = recipient, .unit = officer, .officer_order = action};
}

Scenario OrderScenario(bool fantasy = false, bool shooters = false) {
    auto scenario = test::Duel(9);
    scenario.rules.regiment_tactics = true;
    scenario.rules.local_player_signals = true;
    scenario.rules.rally_safe_radius_m = 10.f;
    scenario.officers.push_back({{1}, Officer, fantasy ? 1u : 2u, .8f, .8f, .8f, 18.f});
    scenario.officers.push_back({{2}, Lieutenant, fantasy ? 2u : 1u, .6f, .6f, .6f, 18.f});
    scenario.officers.push_back({{3}, Standard, 3});
    for (auto &regiment : scenario.regiments) {
        regiment.formation = {3, 1.f, .3f};
        regiment.speed = 4.f;
    }
    for (auto &unit : scenario.units) {
        unit.health = 100.f;
        unit.speed = 4.f;
        if (fantasy)
            unit.d20 = D20Profile{2, 12};
        if (shooters && unit.id.value >= 4 && unit.id.value <= 6) {
            unit.archer = true;
            unit.ranged_weapon = RangedWeapon::Bow;
            unit.ammunition = 5;
            unit.weapon = {8.f, 30.f, 50, 1, 50.f, .8f};
        }
    }
    return scenario;
}

struct OrderBattle {
    explicit OrderBattle(Scenario scenario = OrderScenario(), uint64_t seed = 41) {
        auto created = CreateWorld(scenario, seed);
        REQUIRE(created);
        world = std::move(created.value);
        REQUIRE(AcquireControl(world, Officer) == Status::Ok);
    }

    void Send(std::initializer_list<Command> cmds = {}) {
        std::vector<CommandEnvelope> packets;
        for (auto command : cmds)
            packets.push_back({world.tick, sequence++, command});
        REQUIRE(Step(world, packets, {}, FlatNavigationService{}));
    }

    void To(Tick until) {
        while (world.tick < until)
            Send();
    }

    const BattleEvent *Event(EventKind kind) const {
        const auto event = std::ranges::find(world.events, kind, &BattleEvent::kind);
        return event == world.events.end() ? nullptr : &*event;
    }

    RegimentState &Regiment() { return *FindRegiment(world, Recipient); }
    UnitState &Unit(UnitId id) { return *FindUnit(world, id); }
    OfficerOrdersStatus Availability(UnitId officer = Officer, RegimentId recipient = Recipient) const {
        return InspectOfficerOrders(world, officer, recipient);
    }

    World world;
    uint64_t sequence{1};
};

void HitRegiment(OrderBattle &battle) {
    auto &world = battle.world;
    world.events.clear();
    BattleEvent hit{{world.next_event_id++}, world.tick + 1, EventKind::Hit,
                    {10}, FirstTrooper, Recipient, 50.f, "ranged attack"};
    hit.projectile = true;
    world.events.push_back(hit);
    battle.Regiment().last_damage_tick = world.tick + 1;
    UpdateRegimentDiscipline(world);
}
} // namespace

TEST_CASE("officer_orders.legal_signal_emits_the_actual_junior_officer") {
    for (bool fantasy : {false, true}) {
        OrderBattle battle(OrderScenario(fantasy));
        battle.Send({Voice(HoldFormation)});
        const auto *event = battle.Event(OfficerOrderEvent);
        REQUIRE(event);
        CHECK(event->source == Officer);
        CHECK(event->regiment == Recipient);
        CHECK(event->target == Lieutenant);
        CHECK(event->officer_order == HoldFormation);
    }
}

TEST_CASE("officer_orders.follow_moves_the_regiment_faster_than_regular_follow") {
    OrderBattle baseline, led;
    auto post = led.Unit(Officer).pose;
    post.position.x += 5.f;
    for (auto *battle : {&baseline, &led})
        REQUIRE(SetExternalPose(battle->world, Officer, post, battle->world.tick) == Status::Ok);
    baseline.Send({{.kind = CommandKind::SetRegimentFollowing, .regiment = Recipient,
                    .unit = Officer, .follow_enabled = true}});
    led.Send({Voice(FollowMe)});
    REQUIRE(led.Event(OfficerOrderEvent));
    CHECK(led.Regiment().pose.position.x > baseline.Regiment().pose.position.x);
    CHECK(led.Regiment().following_officer == Officer);
}

TEST_CASE("officer_orders.hold_formation_reduces_pressure_on_morale_and_cohesion") {
    OrderBattle baseline, led;
    baseline.Send();
    led.Send({Voice(HoldFormation)});
    REQUIRE(led.Event(OfficerOrderEvent));
    HitRegiment(baseline);
    HitRegiment(led);
    CHECK(led.Regiment().morale > baseline.Regiment().morale);
    CHECK(led.Regiment().cohesion > baseline.Regiment().cohesion);
}

TEST_CASE("officer_orders.advance_moves_forward_and_yields_to_a_regular_player_order") {
    OrderBattle battle;
    const auto from = battle.Regiment().pose.position;
    battle.Send({Voice(Advance)});
    REQUIRE(battle.Event(OfficerOrderEvent));
    CHECK(battle.Regiment().pose.position.x > from.x);
    Command hold{.kind = CommandKind::IssueOrder, .unit = Officer};
    hold.order.recipient = Recipient;
    hold.order.issuer = {1};
    hold.order.priority = PlayerOrderPriority;
    hold.order.type = OrderType::Hold;
    hold.order.point = battle.Regiment().pose.position;
    hold.order.created_tick = hold.order.delivery_tick = battle.world.tick;
    battle.Send({hold});
    REQUIRE(battle.Regiment().order);
    CHECK(battle.Regiment().order->type == OrderType::Hold);
    CHECK(battle.Regiment().pose.position.x == hold.order.point.x);
}

TEST_CASE("officer_orders.due_routine_orders_do_not_orphan_an_accepted_voice_maneuver") {
    OrderBattle battle;
    Order routine;
    routine.recipient = Recipient;
    routine.type = OrderType::Hold;
    routine.priority = 1;
    REQUIRE(SubmitOrder(battle.world, routine) == Status::Ok);
    battle.Send({Voice(Advance)});
    REQUIRE(battle.Event(OfficerOrderEvent));
    CHECK(battle.Availability().active == Advance);
    REQUIRE(battle.Regiment().order);
    CHECK(battle.Regiment().order->expiry_tick == battle.Availability().active_until);
    REQUIRE(ReleaseControl(battle.world, Officer) == Status::Ok);
    CHECK_FALSE(battle.Regiment().order);
    CHECK(battle.Regiment().route.empty());
}

TEST_CASE("officer_orders.close_ranks_moves_survivors_into_their_slots_faster") {
    OrderBattle baseline, led;
    for (auto *battle : {&baseline, &led}) {
        Command hold{.kind = CommandKind::IssueOrder, .unit = Officer};
        hold.order = {.issuer = {1}, .recipient = Recipient, .type = OrderType::Hold,
                      .priority = PlayerOrderPriority, .point = battle->Regiment().pose.position};
        battle->Send({hold});
        battle->Unit(FirstTrooper).pose.position.y += 2.f;
    }
    baseline.Send();
    led.Send({Voice(CloseRanks)});
    REQUIRE(led.Event(OfficerOrderEvent));
    const auto distance = [](OrderBattle &battle) {
        const auto &unit = battle.Unit(FirstTrooper);
        return Distance(unit.pose.position, unit.slot.position);
    };
    CHECK(distance(led) < distance(baseline));
}

TEST_CASE("officer_orders.rally_routes_recoverable_survivors_toward_the_live_standard") {
    OrderBattle battle;
    battle.Regiment().panic = true;
    battle.Unit(Standard).pose.position.y += 5.f;
    const float from = battle.Regiment().pose.position.y;
    battle.Send({Voice(RallyToStandard)});
    REQUIRE(battle.Event(OfficerOrderEvent));
    REQUIRE(battle.Regiment().order);
    CHECK(battle.Regiment().order->type == OrderType::Rally);
    battle.To(25);
    CHECK(battle.Regiment().pose.position.y > from + .5f);
    CHECK(battle.Regiment().rally_point.x == -100.f);
}

TEST_CASE("officer_orders.rally_inspection_and_issuance_agree_when_the_standard_is_blocked") {
    auto scenario = OrderScenario();
    scenario.obstacles.push_back({-7.5f, -12.f, -7.f, 12.f, true});
    OrderBattle battle(scenario);
    battle.Unit(Standard).pose.position.x += 5.f;
    const auto index = size_t(RallyToStandard) - 1;
    CHECK(battle.Availability().actions[index].status == OfficerOrderStatus::NoPath);
    battle.Send({Voice(RallyToStandard)});
    CHECK_FALSE(battle.Event(OfficerOrderEvent));
    const auto *event = battle.Event(EventKind::CommandRejected);
    REQUIRE(event);
    CHECK(event->reason == OfficerOrderRejectionReason(OfficerOrderStatus::NoPath));
    CHECK(battle.Availability().actions[index].ready_tick == 0);
}

TEST_CASE("officer_orders.rally_can_navigate_around_short_cover_with_grid_routing") {
    auto scenario = OrderScenario();
    scenario.rules.individual_rout = true;
    scenario.obstacles.push_back({-7.5f, -1.2f, -7.f, 1.2f, true});
    bool broken = false;
    SUBCASE("a formed regiment uses the formation's grid route") {}
    SUBCASE("broken ranks use the grid route of individual runners") { broken = true; }
    OrderBattle battle(scenario);
    battle.Unit(Standard).pose.position.x += 6.f;
    battle.Regiment().panic = battle.Regiment().individual_routing = broken;
    const GridNavigationService grid(scenario.obstacles, .5f, 80, 80, {-20.f, -20.f, 0.f});
    const auto status = InspectOfficerOrders(battle.world, Officer, Recipient, grid);
    CHECK(status.actions[size_t(RallyToStandard) - 1].status == OfficerOrderStatus::Ready);
    const CommandEnvelope packet{battle.world.tick, 1, Voice(RallyToStandard)};
    REQUIRE(Step(battle.world, {&packet, 1}, {}, grid));
    REQUIRE(battle.Event(OfficerOrderEvent));
    CHECK(std::ranges::any_of(battle.Regiment().route, [](Pose knot) {
        return std::abs(knot.position.y) > 1.2f;
    }));
    CHECK(battle.Regiment().individual_routing == broken);
}

TEST_CASE("officer_orders.new_panic_cancels_a_healthy_regiments_rally_maneuver") {
    OrderBattle battle;
    battle.Unit(Standard).pose.position.y += 4.f;
    battle.Send({Voice(RallyToStandard)});
    REQUIRE(battle.Event(OfficerOrderEvent));
    REQUIRE(battle.Regiment().order);
    REQUIRE(battle.Regiment().order->type == OrderType::MoveTo);
    battle.Regiment().morale = .1f;
    battle.Send();
    CHECK(battle.Regiment().panic);
    CHECK(battle.Availability().active == None);
    CHECK(battle.Availability().actions[size_t(RallyToStandard) - 1].ready_tick > 0);
}

TEST_CASE("officer_orders.a_completed_rally_does_not_redirect_regimental_initiative") {
    auto scenario = OrderScenario();
    scenario.rules.calm_ticks = 1;
    OrderBattle battle(scenario);
    auto &regiment = battle.Regiment();
    regiment.panic = true;
    battle.Unit(Standard).pose.position = regiment.pose.position;
    battle.Send({Voice(RallyToStandard)});
    REQUIRE(battle.Event(OfficerOrderEvent));
    while (regiment.panic && battle.world.tick < 20)
        battle.Send();
    REQUIRE_FALSE(regiment.panic);
    REQUIRE(regiment.order);
    REQUIRE(regiment.order->status == OrderStatus::Completed);
    constexpr float enemy_is_ahead = -10.f;
    REQUIRE(regiment.rally_point.x < enemy_is_ahead);
    regiment.decision_tick = 0;
    battle.Send();
    REQUIRE_FALSE(regiment.route.empty());
    CHECK(regiment.route.back().position.x > enemy_is_ahead);
}

TEST_CASE("officer_orders.volley_waits_then_launches_one_group_of_ready_shooters") {
    auto scenario = OrderScenario(false, true);
    scenario.rules.ranged_cohorts = 8;
    OrderBattle battle(scenario);
    battle.Unit({6}).ready_tick = 60;
    battle.Send({Voice(Volley)});
    REQUIRE(battle.Event(OfficerOrderEvent));
    CHECK(battle.Unit({4}).ammunition_remaining == 5);
    CHECK(battle.Unit({5}).ammunition_remaining == 5);
    battle.To(12);
    CHECK(battle.Unit({4}).ammunition_remaining == 5);
    CHECK(battle.Unit({5}).ammunition_remaining == 5);
    battle.Send();
    CHECK(battle.Unit({4}).ammunition_remaining == 4);
    CHECK(battle.Unit({5}).ammunition_remaining == 4);
    CHECK(battle.Unit({6}).ammunition_remaining == 5);
    battle.To(21);
    CHECK(battle.Unit({4}).ammunition_remaining == 4);
    CHECK(battle.Unit({5}).ammunition_remaining == 4);
}

TEST_CASE("officer_orders.stand_fast_resists_panic_with_fatigue_without_removing_mandatory_rout") {
    OrderBattle baseline, led, lost;
    baseline.Send();
    led.Send({Voice(StandFast)});
    lost.Send({Voice(StandFast)});
    REQUIRE(led.Event(OfficerOrderEvent));
    baseline.Regiment().morale = led.Regiment().morale = .20f;
    lost.Regiment().ranged_losses = 5;
    baseline.Send();
    led.Send();
    lost.Send();
    CHECK(baseline.Regiment().panic);
    CHECK_FALSE(led.Regiment().panic);
    CHECK(led.Regiment().fatigue > baseline.Regiment().fatigue);
    CHECK(lost.Regiment().panic);
}

TEST_CASE("officer_orders.snapshot_restores_active_order_and_cooldowns_deterministically") {
    OrderBattle live;
    live.Send({Voice(HoldFormation)});
    REQUIRE(live.Event(OfficerOrderEvent));
    CHECK(live.Availability().active == HoldFormation);
    CHECK(live.Availability().active_until == 100);
    const test::TempDir temporary;
    const auto file = temporary.path / "voice-order.json";
    REQUIRE(io::SaveSnapshot(file, Capture(live.world)));
    auto saved = io::LoadSnapshot(file);
    REQUIRE(saved);
    auto restored = Restore(saved.value);
    REQUIRE(restored);
    OrderBattle resumed;
    resumed.world = std::move(restored.value);
    resumed.sequence = live.sequence;
    CHECK(StateHash(live.world) == StateHash(resumed.world));
    for (auto *battle : {&live, &resumed}) {
        battle->To(100);
        CHECK(battle->Availability().active == None);
        battle->Send({Voice(HoldFormation)});
        CHECK(battle->Event(EventKind::CommandRejected));
        battle->To(240);
        battle->Send({Voice(HoldFormation)});
        CHECK(battle->Event(OfficerOrderEvent));
    }
    CHECK(StateHash(live.world) == StateHash(resumed.world));
}

TEST_CASE("officer_orders.conducts_only_authorized_local_signals_and_rejection_costs_nothing") {
    using Reason = OfficerOrderStatus;
    OrderBattle battle;
    UnitId issuer = Officer;
    RegimentId target = Recipient;
    Reason reason = Reason::Ready;
    SUBCASE("a recipient on the enemy team") {
        target = {2};
        reason = Reason::EnemyRegiment;
    }
    SUBCASE("a distant friendly recipient") {
        auto far = battle.Unit(Officer).pose;
        far.position.y += 30.f;
        REQUIRE(SetExternalPose(battle.world, Officer, far, battle.world.tick) == Status::Ok);
        reason = Reason::OutOfRange;
    }
    SUBCASE("a wrong issuer") {
        issuer = Lieutenant;
        reason = Reason::NoOfficer;
    }
    SUBCASE("a staff role in possession") {
        REQUIRE(AcquireControl(battle.world, Standard) == Status::Ok);
        issuer = Standard;
        reason = Reason::NoOfficer;
    }
    SUBCASE("a regiment unable to rally") {
        battle.Regiment().panic = battle.Regiment().cannot_rally = true;
        reason = Reason::Routed;
    }
    if (reason == Reason::Ready)
        return;
    constexpr size_t rally_index = size_t(RallyToStandard) - 1;
    const auto attempt = battle.Availability(issuer, target).actions[rally_index];
    CHECK(attempt.status == reason);
    CHECK(attempt.ready_tick == 0);
    battle.Send({Voice(RallyToStandard, issuer, target)});
    const auto *event = battle.Event(EventKind::CommandRejected);
    REQUIRE(event);
    CHECK(event->officer_order == RallyToStandard);
    CHECK_FALSE(battle.Event(OfficerOrderEvent));
    CHECK(battle.Availability(issuer, target).actions[rally_index].ready_tick == 0);
}

TEST_CASE("officer_orders.possession_change_cancels_the_effect_without_resetting_its_cooldown") {
    OrderBattle battle;
    battle.Send({Voice(FollowMe)});
    REQUIRE(battle.Event(OfficerOrderEvent));
    CHECK(battle.Regiment().following_officer == Officer);
    battle.Send({{.kind = CommandKind::AcquireControl, .unit = Lieutenant}, Voice(FollowMe, Lieutenant)});
    CHECK_FALSE(battle.Regiment().following_officer);
    const auto availability = battle.Availability(Lieutenant);
    CHECK(availability.active == None);
    CHECK(availability.actions[size_t(FollowMe) - 1].status == OfficerOrderStatus::Cooldown);
    CHECK(availability.actions[size_t(HoldFormation) - 1].status == OfficerOrderStatus::Ready);
    CHECK(battle.Event(EventKind::CommandRejected));
}

TEST_CASE("officer_orders.never_relay_from_an_ordinary_soldier_or_standard_bearer") {
    auto scenario = OrderScenario();
    scenario.officers.erase(scenario.officers.begin() + 1);
    OrderBattle battle(scenario);
    battle.Send({Voice(HoldFormation)});
    const auto *event = battle.Event(OfficerOrderEvent);
    REQUIRE(event);
    CHECK_FALSE(event->target);
}

TEST_CASE("officer_orders.junior_relay_respects_regiment_leaf_and_succession") {
    for (bool successive : {false, true}) {
        auto scenario = OrderScenario();
        scenario.officers.push_back({{4}, FirstTrooper, 2, .5f, .5f, .5f, 18.f});
        using namespace command;
        scenario.command_setup.emplace();
        auto &hierarchy = scenario.command_setup->hierarchy;
        hierarchy.officers.push_back({.officer = {1}});
        hierarchy.officers.push_back({.officer = {2}});
        hierarchy.officers.push_back({.officer = {4}});
        hierarchy.nodes.push_back({.id = {1}, .level = Level::Group, .commander = {1}, .children = {{2}}});
        hierarchy.nodes.push_back({.id = {2}, .parent = {1}, .level = Level::Regiment,
                                   .commander = {2}, .succession = {{4}}, .regiment = Recipient});
        OrderBattle battle(scenario);
        if (successive) {
            const BattleEvent fatal{{battle.world.next_event_id}, battle.world.tick, EventKind::AttackLaunched,
                                     {10}, Lieutenant, {2}, 500.f, "ranged attack",
                                     battle.world.tick + 1, true, true};
            CommitCombatEvents(battle.world, {&fatal, 1});
            REQUIRE_FALSE(battle.Unit(Lieutenant).alive);
        }
        battle.Send({Voice(HoldFormation)});
        const auto *event = battle.Event(OfficerOrderEvent);
        REQUIRE(event);
        CHECK(event->target == (successive ? FirstTrooper : Lieutenant));
    }
}

TEST_CASE("officer_orders.fantasy_group_deputy_relays_when_in_range_and_in_the_issuing_chain") {
    auto scenario = OrderScenario(true);
    auto &sender = scenario.units[0];
    sender.regiment = {};
    sender.independent_team = 0;
    auto &deputy = scenario.units[1];
    deputy.regiment = {};
    deputy.independent_team = 0;
    deputy.pose.position.y += 3.f;
    scenario.officers[1].role = 1;
    bool expect_deputy = true;
    bool own_group = true;
    SUBCASE("detached group successor beside the issuing officer") {}
    SUBCASE("detached group successor out of earshot") {
        deputy.pose.position.y += 30.f;
        expect_deputy = false;
    }
    SUBCASE("deputy attached to a different group") {
        own_group = false;
        expect_deputy = false;
    }
    using namespace command;
    scenario.command_setup.emplace();
    auto &hierarchy = scenario.command_setup->hierarchy;
    hierarchy.officers.push_back({.officer = {1}});
    hierarchy.officers.push_back({.officer = {2}});
    hierarchy.nodes.push_back({.id = {1}, .level = Level::Group, .commander = {1}, .children = {{2}}});
    hierarchy.nodes.push_back({.id = {2}, .parent = {1}, .level = Level::Regiment, .regiment = Recipient});
    if (own_group)
        hierarchy.nodes.front().succession = {{2}};
    else
        hierarchy.nodes.push_back({.id = {3}, .level = Level::Group, .succession = {{2}}});
    OrderBattle battle(scenario);
    battle.Send({Voice(HoldFormation)});
    const auto *event = battle.Event(OfficerOrderEvent);
    REQUIRE(event);
    CHECK(event->target == (expect_deputy ? Lieutenant : UnitId{}));
}

TEST_CASE("officer_orders.volley_without_legal_targets_or_ammunition_leaves_cooldown_ready") {
    auto scenario = OrderScenario(false, true);
    auto reason = OfficerOrderStatus::NoTarget;
    SUBCASE("target across projectile cover") {
        for (auto &unit : std::span(scenario.units).subspan(3, 3))
            unit.ranged_weapon = RangedWeapon::Musket;
        scenario.obstacles.push_back({-1.f, -15.f, 1.f, 15.f, true});
    }
    SUBCASE("target beyond range") {
        scenario.regiments[1].pose.position.x += 50.f;
        for (auto &unit : std::span(scenario.units).subspan(9))
            unit.pose = scenario.regiments[1].pose;
    }
    SUBCASE("all shooters reloading") { reason = OfficerOrderStatus::NoShooters; }
    SUBCASE("explicit cease fire") { reason = OfficerOrderStatus::FireCeased; }
    OrderBattle battle(scenario);
    if (reason == OfficerOrderStatus::NoShooters)
        for (const UnitId shooter : {UnitId{4}, UnitId{5}, UnitId{6}})
            battle.Unit(shooter).ready_tick = 60;
    if (reason == OfficerOrderStatus::FireCeased) {
        battle.Regiment().fire_discipline = FireDiscipline::Cease;
        battle.Regiment().manual_fire_control = true;
    }
    constexpr auto volley_index = size_t(Volley) - 1;
    CHECK(battle.Availability().actions[volley_index].status == reason);
    battle.Send({Voice(Volley)});
    CHECK(battle.Event(EventKind::CommandRejected));
    CHECK_FALSE(battle.Event(OfficerOrderEvent));
    CHECK(battle.Availability().actions[volley_index].ready_tick == 0);
}

TEST_CASE("officer_orders.historical_muskets_release_after_the_kneeling_windup") {
    auto scenario = OrderScenario(false, true);
    scenario.rules.linear_infantry = true;
    scenario.rules.ranged_cohorts = 8;
    scenario.regiments.front().formation.columns = 9;
    for (auto &unit : std::span(scenario.units).subspan(3, 3)) {
        unit.ranged_weapon = RangedWeapon::Musket;
        unit.kneeling_fire = true;
    }
    OrderBattle battle(scenario);
    auto post = battle.Unit(Officer).pose;
    post.position.x -= 2.f;
    REQUIRE(SetExternalPose(battle.world, Officer, post, battle.world.tick) == Status::Ok);
    battle.Send({Voice(Volley)});
    REQUIRE(battle.Event(OfficerOrderEvent));
    CHECK(battle.Unit({4}).kneeling_fire_tick == 12);
    CHECK(battle.Unit({5}).kneeling_fire_tick == 12);
    SUBCASE("keep the normal firing posture throughout a live volley") {
        battle.To(12);
        CHECK(battle.Unit({4}).ammunition_remaining == 5);
        CHECK(battle.Unit({5}).ammunition_remaining == 5);
        CHECK(battle.Unit({4}).kneeling_fire_tick == 12);
        battle.Send();
        CHECK(battle.Unit({4}).ammunition_remaining == 4);
        CHECK(battle.Unit({5}).ammunition_remaining == 4);
        CHECK(battle.Unit({4}).kneeling_fire_tick == 12);
    }
    SUBCASE("cease fire supersedes the voice and releases the kneeling lock") {
        battle.To(5);
        battle.Send({{.kind = CommandKind::SetRegimentFireDirective, .regiment = Recipient,
                      .unit = Officer, .fire_directive = {RegimentFireMode::Cease}}});
        CHECK(battle.Unit({4}).kneeling_fire_tick == 0);
        CHECK(battle.Unit({5}).kneeling_fire_tick == 0);
        battle.To(13);
        CHECK(battle.Unit({4}).ammunition_remaining == 5);
        CHECK(battle.Unit({5}).ammunition_remaining == 5);
    }
}

TEST_CASE("officer_orders.replay_round_trips_the_command_without_changing_the_simulation") {
    const auto scenario = OrderScenario(true);
    const CommandEnvelope stream[]{{0, 1, {.kind = CommandKind::AcquireControl, .unit = Officer}},
                                  {0, 2, Voice(Advance)}, {60, 3, Voice(CloseRanks)}};
    const test::TempDir temporary;
    const auto file = temporary.path / "officer-replay.json";
    REQUIRE(io::WriteReplay(file, scenario, 41, stream));
    auto replay = io::LoadReplay(file);
    REQUIRE(replay);
    REQUIRE(replay.value.commands.size() == 3);
    CHECK(replay.value.commands.back().command.officer_order == CloseRanks);
    auto live = CreateWorld(scenario, 41);
    auto restored = CreateWorld(replay.value.scenario, replay.value.seed);
    REQUIRE(live);
    REQUIRE(restored);
    REQUIRE(Step(live.value, stream, {}, FlatNavigationService{}));
    REQUIRE(Step(restored.value, replay.value.commands, {}, FlatNavigationService{}));
    CHECK(StateHash(live.value) == StateHash(restored.value));
    for (int i = 0; i < 80; ++i) {
        REQUIRE(Step(live.value, {}, {}, FlatNavigationService{}));
        REQUIRE(Step(restored.value, {}, {}, FlatNavigationService{}));
        REQUIRE(StateHash(live.value) == StateHash(restored.value));
    }
}

TEST_CASE("officer_orders.rejects_malformed_command_and_inconsistent_snapshot") {
    const auto command = Voice(HoldFormation);
    nlohmann::json wire = command;
    for (const nlohmann::json bad : {nlohmann::json(-1), nlohmann::json(0), nlohmann::json(8),
                                     nlohmann::json(2.5), nlohmann::json("hold")}) {
        wire["officer_order"] = bad;
        CHECK_THROWS(wire.get<Command>());
    }
    wire.erase("officer_order");
    CHECK_THROWS(wire.get<Command>());
    OrderBattle battle;
    auto malformed = command;
    malformed.officer_order = OfficerOrderAction::Count;
    const CommandEnvelope packet{battle.world.tick, 1, malformed};
    const auto before = StateHash(battle.world);
    CHECK(Step(battle.world, {&packet, 1}, {}, FlatNavigationService{}).status == Status::InvalidInput);
    CHECK(StateHash(battle.world) == before);
    battle.Send({command});
    REQUIRE(battle.Event(OfficerOrderEvent));
    auto snapshot = Capture(battle.world);
    const nlohmann::json valid = snapshot;
    const test::TempDir temporary;
    const auto file = temporary.path / "invalid-order-state.json";
    for (const auto key : {"started_tick", "active_until", "ready_ticks"}) {
        auto wire_snapshot = valid;
        auto &order = wire_snapshot["state"]["regiments"][0]["officer_order"];
        if (std::string_view(key) == "ready_ticks")
            order[key][1] = 240.5;
        else
            order[key] = order[key].get<double>() + .5;
        CHECK_THROWS(wire_snapshot.get<Snapshot>());
        test::Write(file, wire_snapshot.dump());
        CHECK_FALSE(io::LoadSnapshot(file));
    }
    snapshot.state.regiments.front().officer_order.active_until += 50;
    CHECK_FALSE(Restore(snapshot));
}

TEST_CASE("heroism.northern_advance_needs_a_released_volley_and_movement") {
    for (bool fired : {false, true}) {
        auto scenario = OrderScenario(false, true);
        scenario.rules.hero_era = HeroEra::NorthernWar;
        scenario.rules.linear_infantry = true;
        scenario.rules.ranged_cohorts = 8;
        for (auto &unit : std::span(scenario.units).subspan(3, 3))
            unit.kneeling_fire = true;
        scenario.regiments.front().formation.columns = 9;
        for (auto &unit : std::span(scenario.units).subspan(3, 3))
            unit.ranged_weapon = RangedWeapon::Musket;
        OrderBattle battle(scenario);
        if (fired) {
            auto post = battle.Unit(Officer).pose;
            post.position.x -= 2.f;
            REQUIRE(SetExternalPose(battle.world, Officer, post, battle.world.tick) == Status::Ok);
            battle.Send({Voice(Volley)});
            REQUIRE(battle.Event(OfficerOrderEvent));
            battle.To(13);
            REQUIRE(battle.Event(EventKind::AttackLaunched));
        }
        auto start = battle.Regiment().pose.position;
        battle.Send({Voice(Advance)});
        REQUIRE(battle.Event(OfficerOrderEvent));
        for (unsigned i = 0; i < 10 && !battle.Event(EventKind::HeroicDeed); ++i)
            battle.Send();
        CHECK(Distance(start, battle.Regiment().pose.position) > 0.f);
        CHECK((battle.Regiment().hero.march_until > battle.world.tick) == fired);
        if (fired) {
            REQUIRE(battle.Event(EventKind::HeroicDeed));
            CHECK(battle.Event(EventKind::HeroicDeed)->deed == HeroicDeed::VolleyAdvance);
        }
    }
}

TEST_CASE("heroism.only_recovered_flight_earns_rally") {
    for (bool routed : {false, true}) {
        auto scenario = OrderScenario();
        scenario.rules.hero_era = HeroEra::Ancient;
        scenario.rules.calm_ticks = 4;
        OrderBattle battle(scenario);
        battle.Regiment().panic = routed;
        battle.Send({Voice(RallyToStandard)});
        REQUIRE(battle.Event(OfficerOrderEvent));
        for (int i = 0; i < 50 && !battle.Event(EventKind::HeroicDeed); ++i)
            battle.Send();
        CHECK_FALSE(battle.Regiment().panic);
        CHECK(bool(battle.Event(EventKind::HeroicDeed)) == routed);
    }
}
