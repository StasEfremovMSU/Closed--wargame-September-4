#include "RegimentCampaignField.h"
#include "RegimentCampaignMetrics.h"
#include "RegimentCampaignRecovery.h"
#include "RegimentCampaignRout.h"
#include "TestSupport.h"
#include "battle/Simulation.h"
#include "doctest.h"

namespace {
using namespace battle;
using namespace campaign;

constexpr RegimentId Own{1}, Enemy{2}, Partner{3}, Other{4};
constexpr Vec3 Objective{10.f, 0.f, 0.f};
constexpr Tick TicksPerSecond = 20;
constexpr Tick LegacyHorizon = 180 * TicksPerSecond;

World Start(unsigned musketeers = 4) {
    auto scenario = test::Duel(4);
    for (const auto id : {Partner, Other}) {
        auto regiment = scenario.regiments.front();
        regiment.id = id;
        regiment.pose.position.y = id == Partner ? 6.f : -25.f;
        scenario.regiments.push_back(regiment);
        for (unsigned i = 1; i <= 4; ++i) {
            UnitSpec unit;
            unit.id = {id.value * 10 + i};
            unit.regiment = id;
            unit.pose = regiment.pose;
            scenario.units.push_back(unit);
        }
    }
    for (auto &unit : scenario.units) {
        if (unit.regiment == Own && unit.id.value <= musketeers) {
            unit.archer = true;
            unit.ranged_weapon = RangedWeapon::Musket;
            unit.ammunition = 5;
        }
    }
    auto result = CreateWorld(scenario, 42);
    REQUIRE(result);
    return std::move(result.value);
}

Metrics FinishAfterOneSecond(const World &start, World end, Mission mission) {
    end.tick = TicksPerSecond;
    Tracker tracker(start, Own, Partner, Enemy, mission, Objective, LegacyHorizon);
    tracker.Observe(end);
    return tracker.Finish(end);
}

World StalledAttack() {
    auto world = Start(0);
    world.scenario.rules.regiment_tactics = true;
    auto &own = *FindRegiment(world, Own);
    own.order = Order{.id = OrderId{1}, .recipient = Own, .type = OrderType::Attack,
                      .target_regiment = Enemy, .status = OrderStatus::Active};
    own.ai_action = OrderType::HoldLine;
    own.ai_target = Enemy;
    FindRegiment(world, Enemy)->panic = true;
    auto &partner = *FindRegiment(world, Partner);
    partner.pose.position.y = 25.f;
    for (const auto id : partner.units)
        FindUnit(world, id)->pose.position.y += 19.f;
    return world;
}
} // namespace

TEST_CASE("regiment_campaign.an_unapplied_alternative_rejects_all_three_branches") {
    struct Trial { bool applied; };
    const std::array choices{Trial{true}, Trial{false}, Trial{true}};
    CHECK_FALSE(field::EvaluateCompleteFork<Trial>(choices, [](Trial outcome) { return outcome; }));
    const std::array complete{Trial{true}, Trial{true}, Trial{true}};
    const auto accepted = field::EvaluateCompleteFork<Trial>(complete, [](Trial outcome) { return outcome; });
    REQUIRE(accepted);
    CHECK(accepted->size() == 3);
}

TEST_CASE("regiment_campaign.support_requires_an_unambiguous_friendly_regiment_in_the_group") {
    auto created = CreateWorld(field::MakeScenario(0, 50, 20, 0, command::TaskKind::Defend), 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(world.command_state);
    const auto &hierarchy = world.command_state->hierarchy;
    const auto *actor = command::FindNode(hierarchy, {field::Regiment(0, 0).value});
    REQUIRE(actor);
    const auto *group = command::FindNode(hierarchy, actor->parent);
    REQUIRE(group);
    command::CommandTask assignment;
    assignment.action = command::TaskKind::Support;
    assignment.intent.target_command = {field::Regiment(0, 1).value};
    const field::Chain chain{.leaf = actor, .group = group, .assignment = &assignment};
    CHECK(field::SupportTarget(world, chain) == field::Regiment(0, 1));
    assignment.intent.target_command = {};
    assignment.intent.target_regiment = field::Regiment(0, 1);
    CHECK(field::SupportTarget(world, chain) == field::Regiment(0, 1));
    assignment.intent.target_command = {field::Regiment(0, 1).value};
    assignment.intent.target_regiment = field::Regiment(0, 2);
    CHECK_FALSE(field::SupportTarget(world, chain));
    assignment.intent.target_command = {field::Regiment(0, 2).value};
    CHECK_FALSE(field::SupportTarget(world, chain));
    assignment.intent.target_regiment = {};
    assignment.intent.target_command = group->id;
    CHECK_FALSE(field::SupportTarget(world, chain));
}

TEST_CASE("regiment_campaign.support_geometry_uses_the_designated_regiment_without_changing_brigade_readiness") {
    const auto world = Start();
    const Tracker near(world, Own, Partner, Enemy, Mission::Support, Objective, LegacyHorizon, {},
                       FieldMetrics{10.f, Partner});
    const Tracker far(world, Own, Partner, Enemy, Mission::Support, Objective, LegacyHorizon, {},
                      FieldMetrics{10.f, Other});
    CHECK(near.Finish(world).support > far.Finish(world).support);
    CHECK(near.Finish(world).mission_score > far.Finish(world).mission_score);
    CHECK(near.Finish(world).brigade == far.Finish(world).brigade);
}

TEST_CASE("regiment_campaign.attack_recovery_prefers_visible_nearby_live_enemy") {
    auto world = StalledAttack();
    auto &own = *FindRegiment(world, Own);
    auto &nearest = *FindRegiment(world, Partner);
    nearest.team = 1;
    nearest.pose.position = {-6.f, 6.f, 0.f};
    auto &farther = *FindRegiment(world, Other);
    farther.team = 1;
    farther.pose.position = {2.f, 6.f, 0.f};
    RegimentId expected = Partner;
    SUBCASE("the closest enemy is visible") {}
    SUBCASE("the closest enemy is hidden by smoke") {
        world.smoke.push_back({{-8.f, 3.f, 0.f}, .8f, 20});
        expected = Other;
    }
    AttackRecovery recovery;
    CHECK(RecoverAttack(world, recovery) == 1);
    CHECK(own.order->id == OrderId{1});
    CHECK(own.order->target_regiment == expected);
    CHECK_FALSE(own.pursuit_target);
    CHECK(RecoverAttack(world, recovery) == 0);
}

TEST_CASE("regiment_campaign.attack_recovery_pursues_once_and_releases_at_loss_of_sight") {
    auto world = StalledAttack();
    auto &own = *FindRegiment(world, Own);
    AttackRecovery recovery;
    REQUIRE(RecoverAttack(world, recovery) == 1);
    REQUIRE(own.order->type == OrderType::Attack);
    REQUIRE(own.pursuit_target == Enemy);
    CHECK(RecoverAttack(world, recovery) == 0);
    own.ai_action = OrderType::Pursue;
    own.route.push_back(FindRegiment(world, Enemy)->pose);
    SUBCASE("the pursuit marker still exists") {}
    SUBCASE("engine discipline already removed the pursuit marker") { own.pursuit_target = {}; }
    world.smoke.push_back({{0.f, 0.f, 0.f}, 2.f, 20});
    CHECK(RecoverAttack(world, recovery) == 0);
    CHECK_FALSE(own.pursuit_target);
    CHECK(own.route.empty());
    CHECK(RecoverAttack(world, recovery) == 0);
}

TEST_CASE("regiment_campaign.attack_recovery_releases_its_pursuit_when_an_assignment_ends") {
    auto world = StalledAttack();
    auto &own = *FindRegiment(world, Own);
    AttackRecovery recovery;
    REQUIRE(RecoverAttack(world, recovery) == 1);
    own.order->status = OrderStatus::Completed;
    CHECK(RecoverAttack(world, recovery) == 0);
    CHECK_FALSE(own.pursuit_target);
    CHECK(own.order->status == OrderStatus::Completed);
}

TEST_CASE("regiment_campaign.attack_recovery_leaves_a_replacement_pursuit_alone") {
    auto world = StalledAttack();
    auto &own = *FindRegiment(world, Own);
    AttackRecovery recovery;
    REQUIRE(RecoverAttack(world, recovery) == 1);
    own.order->id = OrderId{2};
    own.order->type = OrderType::Pursue;
    own.order->player_direct = true;
    CHECK(RecoverAttack(world, recovery) == 0);
    CHECK(own.pursuit_target == Enemy);
}

TEST_CASE("regiment_campaign.attack_recovery_uses_the_engine_to_leave_the_halt") {
    auto world = StalledAttack();
    auto &own = *FindRegiment(world, Own);
    const auto start = own.pose.position;
    const FlatNavigationService navigation;
    auto expected = OrderType::Pursue;
    SUBCASE("pursue the rout") {}
    SUBCASE("resume attacking a live target") {
        auto &alternate = *FindRegiment(world, Partner);
        alternate.team = 1;
        alternate.pose.position = {3.f, 0.f, 0.f};
        for (const auto id : alternate.units)
            FindUnit(world, id)->pose.position = alternate.pose.position;
        expected = OrderType::Attack;
    }
    AttackRecovery recovery;
    REQUIRE(RecoverAttack(world, recovery) == 1);
    REQUIRE(Step(world, {}, {}, navigation));
    CHECK(own.ai_action == expected);
    for (unsigned tick = 1; tick < TicksPerSecond && own.pose.position == start; ++tick)
        REQUIRE(Step(world, {}, {}, navigation));
    INFO("expected action ", unsigned(expected), ", route size ", own.route.size(), ", waypoint ", own.waypoint,
         ", actual action ", unsigned(own.ai_action));
    CHECK(own.pose.position != start);
}

TEST_CASE("regiment_campaign.attack_recovery_leaves_player_nonattack_and_committed_orders_alone") {
    auto world = StalledAttack();
    auto &own = *FindRegiment(world, Own);
    AttackRecovery recovery;
    SUBCASE("direct player order") { own.order->player_direct = true; }
    SUBCASE("player priority order") { own.order->priority = PlayerOrderPriority; }
    SUBCASE("defend order") { own.order->type = OrderType::HoldLine; }
    SUBCASE("expired attack order") { world.tick = own.order->expiry_tick = 20; }
    SUBCASE("panicking formation") { own.panic = true; }
    SUBCASE("engaged with a different formation") {
        FindRegiment(world, Partner)->team = 1;
        own.melee_engaged = true;
        own.melee_opponent = Partner;
    }
    SUBCASE("rout is hidden") { world.smoke.push_back({{0.f, 0.f, 0.f}, 2.f, 20}); }
    CHECK(RecoverAttack(world, recovery) == 0);
    CHECK(own.order->target_regiment == Enemy);
    CHECK_FALSE(own.pursuit_target);
}

TEST_CASE("regiment_campaign.preservation_accounts_for_readiness_beyond_headcount") {
    const auto start = Start();
    auto depleted = start;
    auto &own = *FindRegiment(depleted, Own);
    own.morale = .3f;
    own.cohesion = .4f;
    own.fatigue = .75f;
    for (const auto member : own.units)
        FindUnit(depleted, member)->ammunition_remaining = 0;
    const auto intact = FinishAfterOneSecond(start, start, Mission::Reserve);
    const auto depleted_score = FinishAfterOneSecond(start, depleted, Mission::Reserve);
    CHECK(depleted_score.preserve < intact.preserve - .2);
    CHECK(depleted_score.preserve > 0);
    own.panic = true;
    CHECK(FinishAfterOneSecond(start, depleted, Mission::Reserve).preserve < depleted_score.preserve / 2);
}

TEST_CASE("regiment_campaign.attack_values_objective_and_enemy_deterioration") {
    const auto start = Start();
    auto secured = start;
    auto &enemy = *FindRegiment(secured, Enemy);
    enemy.panic = true;
    enemy.morale = .25f;
    FindRegiment(secured, Own)->pose.position = Objective;
    const auto idle = FinishAfterOneSecond(start, start, Mission::Attack);
    const auto success = FinishAfterOneSecond(start, secured, Mission::Attack);
    CHECK(success.mission_score > idle.mission_score);
    CHECK(success.speed > idle.speed);
    CHECK(success.combat > idle.combat);
    CHECK(success.rout > idle.rout);
}

TEST_CASE("regiment_campaign.field_combat_does_not_count_enemy_panic_as_attrition") {
    const auto start = Start();
    auto routed = start;
    FindRegiment(routed, Enemy)->panic = true;
    auto casualties = routed;
    const auto member = FindRegiment(casualties, Enemy)->units.back();
    FindUnit(casualties, member)->alive = false;
    FindRegiment(casualties, Enemy)->units.pop_back();
    const Tracker tracker(start, Own, Partner, Enemy, Mission::Attack, Objective, LegacyHorizon,
                          {}, FieldMetrics{6.f});
    CHECK(tracker.Finish(routed).combat == doctest::Approx(0.));
    CHECK(tracker.Finish(routed).rout == doctest::Approx(1.));
    CHECK(tracker.Finish(casualties).combat > tracker.Finish(routed).combat);
}

TEST_CASE("regiment_campaign.field_stationary_reserve_counts_as_ready_inside_the_assigned_area") {
    auto start = Start();
    start.officers.push_back({{1}, {1}, 2});
    FindRegiment(start, Own)->pose.position = {14.f, 0.f, 0.f};
    FindRegiment(start, Enemy)->pose.position = {40.f, 0.f, 0.f};
    Tracker on_post(start, Own, Partner, Enemy, Mission::Reserve, Objective, LegacyHorizon, {}, FieldMetrics{6.f});
    auto abandoned = start;
    FindRegiment(abandoned, Own)->pose.position = {-20.f, 0.f, 0.f};
    Tracker off_post(abandoned, Own, Partner, Enemy, Mission::Reserve, Objective, LegacyHorizon, {}, FieldMetrics{6.f});
    for (Tick tick = 20; tick <= LegacyHorizon; tick += 20) {
        start.tick = abandoned.tick = tick;
        on_post.Observe(start);
        off_post.Observe(abandoned);
    }
    CHECK(on_post.Finish(start).penalty == doctest::Approx(0.));
    CHECK(off_post.Finish(abandoned).penalty > .4);
    CHECK(on_post.Finish(start).mission_score > off_post.Finish(abandoned).mission_score + .3);
}

TEST_CASE("regiment_campaign.field_reserve_requires_a_live_commander") {
    auto world = Start();
    FindRegiment(world, Own)->pose.position = Objective;
    Tracker tracker(world, Own, Partner, Enemy, Mission::Reserve, Objective, LegacyHorizon, {}, FieldMetrics{2.f});
    CHECK_FALSE(tracker.TaskSucceeded(world));
    world.officers.push_back({{1}, {1}, 2});
    CHECK(tracker.TaskSucceeded(world));
    FindUnit(world, {1})->alive = false;
    CHECK_FALSE(tracker.TaskSucceeded(world));
}

TEST_CASE("regiment_campaign.field_does_not_replace_a_pending_or_completed_direct_order") {
    auto world = Start();
    auto &own = *FindRegiment(world, Own);
    auto &partner = *FindRegiment(world, Partner);
    CHECK_FALSE(field::ExternalOrder(world, own, {}));
    const Order order{.id = OrderId{17}, .recipient = Own, .type = OrderType::Hold,
                      .priority = PlayerOrderPriority, .point = own.pose.position, .player_direct = true};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    CHECK(field::ExternalOrder(world, own, order.id));
    CHECK_FALSE(field::ExternalOrder(world, partner, {}));
    world.pending_orders.clear();
    own.order = order;
    own.order->status = OrderStatus::Completed;
    CHECK(field::ExternalOrder(world, own, order.id));
    own.order->status = OrderStatus::Cancelled;
    CHECK_FALSE(field::ExternalOrder(world, own, order.id));
}

TEST_CASE("regiment_campaign.defence_loses_credit_for_abandoning_the_position") {
    auto start = Start();
    FindRegiment(start, Own)->pose.position = Objective;
    FindRegiment(start, Enemy)->pose.position = {35.f, 0.f, 0.f};
    auto abandoned = start;
    FindRegiment(abandoned, Own)->pose.position = {-30.f, 0.f, 0.f};
    const auto held = FinishAfterOneSecond(start, start, Mission::Defend);
    const auto lost = FinishAfterOneSecond(start, abandoned, Mission::Defend);
    CHECK(held.mission_score > lost.mission_score);
    CHECK(held.penalty < lost.penalty);
}

TEST_CASE("regiment_campaign.support_values_covering_the_partner") {
    const auto start = Start();
    auto covered = start;
    FindRegiment(covered, Own)->pose.position = {-6.f, 7.f, 0.f};
    auto isolated = start;
    FindRegiment(isolated, Own)->pose.position = {-36.f, -30.f, 0.f};
    const auto near = FinishAfterOneSecond(start, covered, Mission::Support);
    const auto far = FinishAfterOneSecond(start, isolated, Mission::Support);
    CHECK(near.support > far.support);
    CHECK(near.mission_score > far.mission_score);
}

TEST_CASE("regiment_campaign.withdrawal_requires_orderly_disengagement") {
    auto start = Start();
    FindRegiment(start, Own)->pose.position = {-10.f, 0.f, 0.f};
    auto withdrawn = start;
    const Vec3 rally{-35.f, 0.f, 0.f};
    FindRegiment(withdrawn, Own)->pose.position = rally;
    Tracker tracker(start, Own, Partner, Enemy, Mission::Withdraw, rally, LegacyHorizon);
    const auto success = tracker.Finish(withdrawn);
    CHECK(success.mission_score > tracker.Finish(start).mission_score);
    FindRegiment(withdrawn, Own)->panic = true;
    CHECK(success.mission_score > tracker.Finish(withdrawn).mission_score);
}

TEST_CASE("regiment_campaign.field_defense_and_withdrawal_require_execution") {
    auto start = Start();
    FindRegiment(start, Own)->pose.position = {7.f, 0.f, 0.f};
    const FieldMetrics field{2.f, {}};
    Tracker defend(start, Own, Partner, Enemy, Mission::Defend, Objective, LegacyHorizon, {}, field);
    Tracker withdraw(start, Own, Partner, Enemy, Mission::Withdraw, Objective, LegacyHorizon, {}, field);
    CHECK(defend.Finish(start).mission_score == 0.);
    auto arrived = start;
    auto &own = *FindRegiment(arrived, Own);
    own.pose.position = Objective;
    FindRegiment(arrived, Enemy)->pose.position = {18.f, 0.f, 0.f};
    CHECK(defend.Finish(arrived).mission_score > 0.);
    FindRegiment(arrived, Enemy)->pose.position = Objective;
    CHECK(defend.Finish(arrived).mission_score == 0.);
    FindRegiment(arrived, Enemy)->pose.position = {18.f, 0.f, 0.f};
    own.melee_engaged = true;
    CHECK(withdraw.Finish(arrived).mission_score == 0.);
    own.melee_engaged = false;
    CHECK(withdraw.Finish(arrived).mission_score > 0.);
    CHECK(withdraw.Finish(arrived).preserve == defend.Finish(arrived).preserve);
}

TEST_CASE("regiment_campaign.field_execution_follows_the_live_retask") {
    auto start = Start();
    const command::NodeId actor{41};
    auto &state = start.command_state.emplace();
    state.hierarchy.nodes.push_back({.id = actor, .level = command::Level::Regiment, .regiment = Own});
    state.nodes.push_back({.node = actor});
    FindRegiment(start, Own)->pose.position = {30.f, 0.f, 0.f};
    Tracker tracker(start, Own, Partner, Enemy, Mission::Defend, Objective, LegacyHorizon, {}, FieldMetrics{2.f});
    auto end = start;
    end.tick = 20;
    auto &runtime = end.command_state->nodes.front();
    runtime.memory.active_task = {44};
    command::CommandTask assignment;
    assignment.id = {44};
    assignment.recipient = actor;
    assignment.action = command::TaskKind::Withdraw;
    assignment.status = command::TaskStatus::Active;
    assignment.received_tick = 19;
    assignment.intent.objective_position = {30.f, 0.f, 0.f};
    assignment.intent.objective_radius_m = 2.f;
    runtime.orders.push_back(assignment);
    CHECK(tracker.Finish(end).mission_score > .5);
    runtime.orders.front().expiry_tick = 20;
    CHECK(tracker.Finish(end).mission_score == 0.);
}

TEST_CASE("regiment_campaign.fallback_command_support_still_requires_the_assigned_area") {
    auto world = Start();
    REQUIRE(Distance(FindRegiment(world, Own)->pose.position, FindRegiment(world, Partner)->pose.position) < 18.f);
    REQUIRE(Distance(FindRegiment(world, Own)->pose.position, Objective) > 2.f);
    Tracker tracker(world, Own, Partner, Enemy, Mission::Support, Objective, LegacyHorizon, {},
                    FieldMetrics{2.f, Partner, true});
    CHECK_FALSE(tracker.TaskSucceeded(world));
    FindRegiment(world, Own)->pose.position = Objective;
    FindRegiment(world, Partner)->pose.position = Objective;
    CHECK(tracker.TaskSucceeded(world));
}

TEST_CASE("regiment_campaign.penalizes_ignored_attack_and_rapid_order_reversal") {
    auto start = Start();
    Tracker quiet(start, Own, Partner, Enemy, Mission::Attack, Objective, LegacyHorizon);
    Tracker switching(start, Own, Partner, Enemy, Mission::Attack, Objective, LegacyHorizon);
    auto world = start;
    for (unsigned seconds = 1; seconds <= 180; ++seconds) {
        world.tick = seconds * TicksPerSecond;
        quiet.Observe(world);
        switching.Observe(world, seconds % 15 == 0);
    }
    CHECK(quiet.Finish(world).penalty > .25);
    CHECK(switching.Finish(world).penalty > quiet.Finish(world).penalty);
}

TEST_CASE("regiment_campaign.brigade_and_army_measure_distinct_forces") {
    const auto start = Start();
    const auto baseline = FinishAfterOneSecond(start, start, Mission::Reserve);
    auto lost_other = start;
    FindRegiment(lost_other, Other)->panic = true;
    const auto other_loss = FinishAfterOneSecond(start, lost_other, Mission::Reserve);
    CHECK(other_loss.brigade == doctest::Approx(baseline.brigade));
    CHECK(other_loss.army < baseline.army);
    FindRegiment(lost_other, Partner)->panic = true;
    CHECK(FinishAfterOneSecond(start, lost_other, Mission::Reserve).brigade < other_loss.brigade);
    lost_other.outcome = BattleOutcome::Victory;
    lost_other.winner_team = 0;
    CHECK(FinishAfterOneSecond(start, lost_other, Mission::Reserve).army > baseline.army);
}

TEST_CASE("regiment_campaign.early_progress_counts_when_final_positions_match") {
    const auto start = Start();
    Tracker early(start, Own, Partner, Enemy, Mission::Attack, Objective, LegacyHorizon);
    Tracker late(start, Own, Partner, Enemy, Mission::Attack, Objective, LegacyHorizon);
    auto reached = start;
    FindRegiment(reached, Own)->pose.position = Objective;
    auto stationary = start;
    for (unsigned seconds = 1; seconds <= 180; ++seconds) {
        reached.tick = stationary.tick = seconds * TicksPerSecond;
        early.Observe(reached);
        late.Observe(seconds < 180 ? stationary : reached);
    }
    CHECK(early.Finish(reached).mission_score > late.Finish(reached).mission_score);
    CHECK(early.Finish(reached).speed > late.Finish(reached).speed);
}

TEST_CASE("regiment_campaign.speed_discount_uses_the_configured_horizon") {
    auto start = Start();
    start.tick = 20 * TicksPerSecond;
    auto end = start;
    end.tick += 180 * TicksPerSecond;
    FindRegiment(end, Own)->pose.position = Objective;
    const Tracker tracker(start, Own, Partner, Enemy, Mission::Attack, Objective, 600 * TicksPerSecond);
    const auto metrics = tracker.Finish(end);
    CHECK(metrics.mission_score > 0.);
    CHECK(metrics.speed / metrics.mission_score == doctest::Approx(.852));
}

TEST_CASE("regiment_campaign.deadline_penalty_starts_at_the_configured_horizon") {
    auto start = Start();
    start.tick = 20 * TicksPerSecond;
    const Tracker tracker(start, Own, Partner, Enemy, Mission::Attack, Objective, 600 * TicksPerSecond);
    auto end = start;
    end.tick += 600 * TicksPerSecond - 1;
    CHECK(tracker.Finish(end).penalty == doctest::Approx(0.));
    ++end.tick;
    CHECK(tracker.Finish(end).penalty > 0.);
}

TEST_CASE("regiment_campaign.losing_the_only_musket_also_loses_its_ranged_capability") {
    const auto start = Start(1);
    const auto &own = *FindRegiment(start, Own);
    auto lost_musket = start;
    auto lost_melee = start;
    FindUnit(lost_musket, own.units.front())->alive = false;
    FindUnit(lost_melee, own.units.back())->alive = false;
    CHECK(FinishAfterOneSecond(start, lost_melee, Mission::Reserve).preserve -
          FinishAfterOneSecond(start, lost_musket, Mission::Reserve).preserve > .06);
}

TEST_CASE("regiment_campaign.stationary_defence_and_reserve_at_their_post_are_valid") {
    auto start = Start();
    FindRegiment(start, Own)->pose.position = Objective;
    FindRegiment(start, Enemy)->pose.position = {35.f, 0.f, 0.f};
    for (const auto mission : {Mission::Defend, Mission::Reserve}) {
        Tracker tracker(start, Own, Partner, Enemy, mission, Objective, LegacyHorizon);
        auto world = start;
        for (unsigned seconds = 1; seconds <= 180; ++seconds) {
            world.tick = seconds * TicksPerSecond;
            tracker.Observe(world);
        }
        CHECK(tracker.Finish(world).penalty == doctest::Approx(0.));
    }
}

TEST_CASE("regiment_campaign.branch_tracks_churn_from_the_order_already_in_force") {
    auto start = Start();
    start.tick = 20 * TicksPerSecond;
    Tracker inherited(start, Own, Partner, Enemy, Mission::Attack, Objective, LegacyHorizon, 12 * TicksPerSecond);
    Tracker fresh(start, Own, Partner, Enemy, Mission::Attack, Objective, LegacyHorizon);
    auto changed = start;
    changed.tick += TicksPerSecond;
    inherited.Observe(changed, true);
    fresh.Observe(changed, true);
    CHECK(inherited.Finish(changed).penalty > fresh.Finish(changed).penalty);
}

TEST_CASE("regiment_campaign.reserve_moves_into_position_before_earning_full_credit") {
    auto start = Start();
    FindRegiment(start, Own)->pose.position = {16.f, 0.f, 0.f};
    auto at_post = start;
    FindRegiment(at_post, Own)->pose.position = Objective;
    const auto waiting = FinishAfterOneSecond(start, start, Mission::Reserve);
    const auto ready = FinishAfterOneSecond(start, at_post, Mission::Reserve);
    CHECK(ready.mission_score > waiting.mission_score + .25);
}

TEST_CASE("regiment_campaign.late_fork_preserves_ammunition_baseline_after_ranged_casualties") {
    const auto start = Start(3);
    const auto member = FindRegiment(start, Own)->units.back();
    auto late = start;
    for (const auto casualty : FindRegiment(start, Own)->units)
        if (casualty != member)
            FindUnit(late, casualty)->alive = false;
    FindRegiment(late, Own)->units = {member};
    const auto early_tracker = FinishAfterOneSecond(start, late, Mission::Reserve);
    late.tick = 50 * TicksPerSecond;
    const Tracker late_tracker(late, Own, Partner, Enemy, Mission::Reserve, Objective, LegacyHorizon);
    CHECK(late_tracker.Finish(late).preserve == doctest::Approx(early_tracker.preserve));
}

TEST_CASE("regiment_campaign.rout_waits_for_a_continuous_full_interval") {
    auto world = Start();
    world.tick = 20 * TicksPerSecond;
    const Tick fork = world.tick;
    auto &enemy = *FindRegiment(world, Enemy);
    enemy.panic = true;
    RoutVictory rout;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::None);
    world.tick = fork + 15 * TicksPerSecond - 1;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::None);
    CHECK(world.outcome == BattleOutcome::Running);
    ++world.tick;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::Rout);
    CHECK(world.outcome == BattleOutcome::Victory);
    CHECK(world.winner_team == 0);
    CHECK(enemy.units.size() == 4);
    CHECK(std::ranges::all_of(world.units, [](const auto &unit) { return unit.alive; }));
}

TEST_CASE("regiment_campaign.rally_restarts_rout_timer_for_the_entire_side") {
    auto world = Start();
    auto &own = *FindRegiment(world, Own);
    FindRegiment(world, Partner)->panic = true;
    FindRegiment(world, Other)->panic = true;
    own.panic = true;
    RoutVictory rout;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::None);
    world.tick = 14 * TicksPerSecond;
    own.panic = false;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::None);
    ++world.tick;
    const auto new_rout = world.tick;
    own.panic = true;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::None);
    world.tick = new_rout + 15 * TicksPerSecond - 1;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::None);
    ++world.tick;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::Rout);
    CHECK(world.outcome == BattleOutcome::Victory);
    CHECK(world.winner_team == 1);
}

TEST_CASE("regiment_campaign.double_rout_waits_for_the_second_side") {
    auto world = Start();
    FindRegiment(world, Enemy)->panic = true;
    RoutVictory rout;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::None);
    world.tick = TicksPerSecond;
    for (auto &regiment : world.regiments)
        regiment.panic = true;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::None);
    world.tick = 15 * TicksPerSecond;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::None);
    CHECK(world.outcome == BattleOutcome::Running);
    world.tick = 16 * TicksPerSecond;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::DoubleRout);
    CHECK(world.outcome == BattleOutcome::Draw);
}

TEST_CASE("regiment_campaign.natural_victory_has_priority_over_rout") {
    auto world = Start();
    FindRegiment(world, Enemy)->panic = true;
    RoutVictory rout;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::None);
    world.tick = 15 * TicksPerSecond;
    world.outcome = BattleOutcome::Victory;
    world.winner_team = 1;
    CHECK(rout.Update(world, TicksPerSecond) == RoutResolution::None);
    CHECK(world.outcome == BattleOutcome::Victory);
    CHECK(world.winner_team == 1);
}

TEST_CASE("regiment_campaign.bounded_field_contains_the_fork_even_after_a_long_opening") {
    auto world = Start();
    for (auto &regiment : world.regiments)
        regiment.rally_point = regiment.pose.position;
    const auto normal = CampaignFieldBounds(world);
    CHECK(normal.half_width_m == doctest::Approx(80.f));
    CHECK(normal.half_height_m == doctest::Approx(80.f));
    auto &own = *FindRegiment(world, Own);
    own.pose.position = {82.f, 0.f, 0.f};
    own.panic = true;
    const auto expanded = CampaignFieldBounds(world);
    CHECK(expanded.half_width_m == expanded.half_height_m);
    CHECK(expanded.half_width_m > 83.f);
    const auto shape = Footprint(own);
    const auto limit = TerrainFieldInset(expanded, own.pose.yaw, shape.depth_m * .5f, shape.width_m * .5f);
    CHECK(limit.x >= own.pose.position.x + .99f);
}
