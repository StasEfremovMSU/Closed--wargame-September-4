#include "ReplayIo.h"
#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/Magic.h"
#include "battle/OfficerPresence.h"
#include "battle/PersonalContribution.h"
#include "battle/Snapshot.h"
#include "../src/RegimentDiscipline.h"
#include "doctest.h"

using namespace battle;

namespace {
constexpr UnitId Officer{1};
constexpr RegimentId OwnRegiment{1};
constexpr RegimentId OtherRegiment{2};
constexpr int FiguresPerRegiment = 9;

Scenario PresenceScenario(bool fantasy = false) {
    auto scenario = test::Duel(FiguresPerRegiment);
    scenario.rules.regiment_tactics = true;
    scenario.rules.local_player_signals = true;
    // A three-rank formation gives distinct center, first-rank and rear posts.
    for (auto &regiment : scenario.regiments) {
        regiment.formation = {3, 1.f, .3f};
        regiment.speed = 4.f;
    }
    for (auto &unit : scenario.units) {
        unit.speed = 4.f;
        unit.health = 100.f;
        if (fantasy)
            unit.d20 = D20Profile{2, 12};
    }
    scenario.officers.push_back({{1}, Officer, fantasy ? 1u : 2u, .6f, .5f, .5f, 4.f});
    return scenario;
}

World PresenceWorld(bool fantasy = false, uint64_t seed = 41) {
    auto created = CreateWorld(PresenceScenario(fantasy), seed);
    REQUIRE(created);
    return std::move(created.value);
}

void TakePost(World &world, float depth, float lateral = 0.f) {
    const auto &regiment = *FindRegiment(world, OwnRegiment);
    REQUIRE(AcquireControl(world, Officer) == Status::Ok);
    auto pose = regiment.pose;
    pose.position = pose.position + Forward(pose.yaw) * depth + Right(pose.yaw) * lateral;
    REQUIRE(SetExternalPose(world, Officer, pose, world.tick) == Status::Ok);
}

void Run(World &world, unsigned ticks) {
    const FlatNavigationService nav;
    while (ticks--)
        REQUIRE(Step(world, {}, {}, nav));
}

Tick QueueDirectOrder(World &world, Tick delay = 20, uint64_t group = 0, Tick expiry = 0,
                      RegimentId recipient = OwnRegiment) {
    Command input{CommandKind::IssueOrder};
    input.order.type = OrderType::MoveTo;
    input.order.recipient = recipient;
    input.order.issuer = {1};
    input.order.priority = PlayerOrderPriority;
    input.order.created_tick = world.tick;
    input.order.delivery_tick = world.tick + delay;
    input.order.expiry_tick = expiry;
    input.order.point = {-5.f, 0.f, 0.f};
    input.order.maneuver_group = group;
    const Tick forecast = PreviewPersonalOrderDelivery(world, input);
    // Like a direct HUD order, the issuer can be carried solely in the order.
    const CommandEnvelope envelope{world.tick, world.tick + 1, input};
    REQUIRE(Step(world, {&envelope, 1}, {}, FlatNavigationService{}));
    return forecast;
}

void ApplyHitPressure(World &world, RegimentId defending, UnitId attacker, UnitId target,
                      bool projectile = false) {
    world.events.clear();
    BattleEvent hit{{world.next_event_id++}, world.tick + 1, EventKind::Hit,
                    attacker, target, defending, 50.f, "melee hit: front"};
    hit.projectile = projectile;
    world.events.push_back(hit);
    FindRegiment(world, defending)->last_damage_tick = world.tick + 1;
    UpdateRegimentDiscipline(world);
}

void KillOfficer(World &world) {
    const BattleEvent fatal{{world.next_event_id}, world.tick, EventKind::AttackLaunched,
                             {10}, Officer, OtherRegiment, 250.f, "ranged attack",
                             world.tick + 1, true, true};
    world.events.clear();
    CommitCombatEvents(world, {&fatal, 1});
    REQUIRE_FALSE(FindUnit(world, Officer)->alive);
    UpdateRegimentDiscipline(world);
}
} // namespace

TEST_CASE("officers.presence_direct_order_delivers_once_at_fifteen_ticks") {
    for (bool fantasy : {false, true}) {
        auto world = PresenceWorld(fantasy);
        TakePost(world, -1.05f);
        const Tick forecast = QueueDirectOrder(world);
        REQUIRE(world.pending_orders.size() == 1);
        CHECK(forecast == 15);
        CHECK(world.pending_orders.front().delivery_tick == forecast);
        CHECK(world.pending_orders.front().player_direct);
        CHECK(world.pending_orders.front().delivery_tick == 15);

        const test::TempDir temporary;
        const auto file = temporary.path / "officer-order.json";
        REQUIRE(io::SaveSnapshot(file, Capture(world)));
        auto saved = io::LoadSnapshot(file);
        REQUIRE(saved);
        auto restored = Restore(saved.value);
        REQUIRE(restored);
        auto &resumed = restored.value;
        REQUIRE(ReleaseControl(world, Officer) == Status::Ok);
        REQUIRE(ReleaseControl(resumed, Officer) == Status::Ok);

        Run(world, 14);
        Run(resumed, 14);
        REQUIRE(world.pending_orders.size() == 1);
        CHECK(world.pending_orders.front().delivery_tick == 15);
        Run(world, 1);
        Run(resumed, 1);
        CHECK(world.pending_orders.empty());
        const auto &regiment = world.regiments.front();
        REQUIRE(regiment.order);
        CHECK(regiment.order->delivery_tick == 15);
        CHECK(StateHash(resumed) == StateHash(world));
    }
}

TEST_CASE("officers.presence_preserves_group_delays_expiry_and_immediate_orders") {
    auto world = PresenceWorld();
    TakePost(world, -1.05f);
    Tick delay = 20, expiry = 0;
    uint64_t group = 0;

    SUBCASE("synchronized launch") { group = 7; }
    SUBCASE("explicit start wait") { delay = 27; }
    SUBCASE("immediate order") { delay = 0; }
    SUBCASE("order expired before original delivery") { expiry = 18; }

    const Tick forecast = QueueDirectOrder(world, delay, group, expiry);
    CHECK(forecast == delay);
    if (!delay) {
        REQUIRE(world.regiments.front().order);
        CHECK(world.regiments.front().order->delivery_tick == 0);
    } else {
        REQUIRE(world.pending_orders.size() == 1);
        CHECK(world.pending_orders.front().delivery_tick == delay);
        CHECK(world.pending_orders.front().expiry_tick == expiry);
    }
}

TEST_CASE("officers.presence_does_not_accelerate_a_temporarily_commanded_regiment") {
    auto scenario = PresenceScenario();
    scenario.regiments[1].team = 0;
    scenario.regiments[1].pose.position = {-7.f, 0.f, 0.f};
    scenario.regiments[1].pose.yaw = 0.f;
    for (auto &unit : std::span(scenario.units).subspan(FiguresPerRegiment))
        unit.pose = scenario.regiments[1].pose;
    auto enemy = scenario.regiments[1];
    enemy.id = {3};
    enemy.team = 1;
    enemy.pose.position.x = 20.f;
    scenario.regiments.push_back(enemy);
    auto soldier = scenario.units.back();
    soldier.id = {19};
    soldier.regiment = enemy.id;
    soldier.pose = enemy.pose;
    scenario.units.push_back(soldier);
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    TakePost(world, 1.f);
    REQUIRE(AssessLocalSignal(world, Officer, OtherRegiment).temporary_command);
    REQUIRE(AssessLocalSignal(world, Officer, OtherRegiment).status == LocalSignalStatus::Ready);
    CHECK(InspectOfficerPresence(world, OtherRegiment).position == OfficerPresencePosition::None);
    CHECK(QueueDirectOrder(world, 20, 0, 0, OtherRegiment) == 20);
    REQUIRE(world.pending_orders.size() == 1);
    CHECK(world.pending_orders.front().player_direct);
    CHECK(world.pending_orders.front().delivery_tick == 20);
}

TEST_CASE("officers.presence_march_speed_fades_in_the_rotated_footprint_frame") {
    auto world = PresenceWorld();
    auto &regiment = world.regiments.front();
    regiment.pose.yaw = Pi / 2.f;
    const auto control_speed = FormationTravelSpeed(world, regiment, OrderType::MoveTo, MovementPace::Walk);
    REQUIRE(control_speed == doctest::Approx(4.f));

    TakePost(world, -1.05f);
    CHECK(FormationTravelSpeed(world, regiment) == doctest::Approx(4.2f));
    CHECK(FormationTravelSpeed(world, world.regiments.back()) == doctest::Approx(4.f));
    TakePost(world, -3.30f);
    CHECK(FormationTravelSpeed(world, regiment) == doctest::Approx(4.1f));
    TakePost(world, -5.31f);
    CHECK(FormationTravelSpeed(world, regiment) == doctest::Approx(4.f));

    TakePost(world, -1.05f);
    regiment.route = {{{-10.f, 10.f, 0.f}, regiment.pose.yaw}};
    regiment.ai_action = OrderType::MoveTo;
    const float from = regiment.pose.position.y;
    AdvanceFormations(world, .05f);
    CHECK(regiment.pose.position.y - from == doctest::Approx(.21f));
    REQUIRE(ReleaseControl(world, Officer) == Status::Ok);
    CHECK(FormationTravelSpeed(world, regiment) == doctest::Approx(4.f));
}

TEST_CASE("officers.presence_ineligible_figures_leave_formation_speed_at_baseline") {
    auto scenario = PresenceScenario();
    UnitId controlled = Officer;

    SUBCASE("staff role") { scenario.officers.front().role = 3; }
    SUBCASE("detached mage") {
        scenario.units.front().regiment = {};
        scenario.units.front().independent_team = 0;
        scenario.officers.front().role = 1;
        scenario.officers.front().magic_school = MagicSchool::Time;
    }
    SUBCASE("the only figure in a regiment") {
        scenario.units.erase(scenario.units.begin() + 1, scenario.units.begin() + FiguresPerRegiment);
        scenario.regiments.front().autonomous_single_figure = true;
    }
    SUBCASE("ordinary figure in player control") { controlled = {2}; }

    auto result = CreateWorld(scenario, 41);
    REQUIRE(result);
    auto &world = result.value;
    REQUIRE(AcquireControl(world, controlled) == Status::Ok);
    CHECK(FormationTravelSpeed(world, world.regiments.front()) == doctest::Approx(4.f));
}

TEST_CASE("formation.presence_rear_officer_closes_a_gap_faster_than_center") {
    const auto distance = [](std::optional<float> depth) {
        auto world = PresenceWorld();
        if (depth)
            TakePost(world, *depth);
        auto &member = *FindUnit(world, {2});
        member.pose.position.x -= 2.f;
        const auto from = member.pose.position;
        AdvanceFormations(world, .05f);
        return Distance(from, member.pose.position);
    };

    CHECK(distance(std::nullopt) == doctest::Approx(.20f));
    CHECK(distance(0.f) == doctest::Approx(.22f));
    CHECK(distance(-1.05f) == doctest::Approx(.24f));
}

TEST_CASE("formation.presence_does_not_speed_up_unpossessed_members_of_a_shared_translation") {
    auto scenario = PresenceScenario();
    auto &ally = scenario.regiments[1];
    ally.pose = {{-10.f, 4.f, 0.f}, 0.f};
    ally.team = 0;
    ally.speed = 5.f;
    for (auto &unit : std::span(scenario.units).subspan(FiguresPerRegiment)) {
        unit.pose = ally.pose;
        unit.speed = 5.f;
    }
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    TakePost(world, -1.05f);
    const auto &led = world.regiments.front();
    CHECK(PreviewManeuverTravelSpeed(world, led, OrderType::MoveTo, MovementPace::Walk, true) ==
          doctest::Approx(4.f));
    CHECK(PreviewManeuverTravelSpeed(world, led, OrderType::MoveTo, MovementPace::Walk, false) ==
          doctest::Approx(4.2f));
    for (const auto &regiment : world.regiments) {
        Order march;
        march.type = OrderType::MoveTo;
        march.recipient = regiment.id;
        march.maneuver_group = 7;
        march.point = regiment.pose.position + Vec3{8.f, 0.f, 0.f};
        march.facing = regiment.pose.yaw;
        REQUIRE(SubmitOrder(world, march) == Status::Ok);
    }
    Run(world, 1);
    for (const auto &regiment : world.regiments)
        CHECK(regiment.pose.position.x == doctest::Approx(-9.8f));
    CHECK(FormationTravelSpeed(world, world.regiments.front()) == doctest::Approx(4.f));
}

TEST_CASE("combat.presence_rebuilds_cohesion_faster_and_mitigates_morale_at_first_rank") {
    auto baseline = PresenceWorld();
    auto world = baseline;
    TakePost(world, 1.f);
    baseline.regiments.front().cohesion = world.regiments.front().cohesion = .70f;
    UpdateRegimentDiscipline(baseline);
    UpdateRegimentDiscipline(world);
    const float baseline_gain = baseline.regiments.front().cohesion - .70f;
    REQUIRE(baseline_gain > 0.f);
    CHECK(world.regiments.front().cohesion - .70f == doctest::Approx(1.20f * baseline_gain));

    ApplyHitPressure(world, OwnRegiment, {10}, {2}, true);
    ApplyHitPressure(baseline, OwnRegiment, {10}, {2}, true);
    CHECK(world.regiments.front().morale > baseline.regiments.front().morale);
}

TEST_CASE("combat.presence_inside_ranks_reduces_panic_risk_and_preserves_mandatory_rout") {
    unsigned baseline_panics = 0, led_panics = 0;
    for (unsigned seed = 0; seed < 128; ++seed) {
        auto baseline = PresenceWorld(false, seed);
        auto world = baseline;
        TakePost(world, 0.f);
        // Existing sustained shooting-loss incident: 4 losses of a nine-file window.
        baseline.regiments.front().ranged_losses = world.regiments.front().ranged_losses = 4;
        UpdateRegimentDiscipline(baseline);
        UpdateRegimentDiscipline(world);
        baseline_panics += baseline.regiments.front().panic;
        led_panics += world.regiments.front().panic;
    }
    CHECK(led_panics < baseline_panics);

    auto world = PresenceWorld();
    TakePost(world, 0.f);
    world.regiments.front().ranged_losses = 5;
    UpdateRegimentDiscipline(world);
    CHECK(world.regiments.front().panic);
}

TEST_CASE("combat.personal_contribution_reports_only_a_tipped_panic_roll") {
    // At full open-order morale the shooting check passes on 13 or lower.
    // Seed 4 rolls 14 and is saved by an officer at the center; seed 0 already
    // passes with 13 and seed 6 rolls 17 even with the presence bonus.
    uint64_t seed = 4;
    bool credit = true, panic = false;
    unsigned losses = 4, melee_losses = 0;
    bool already_panic = false, release = false, undead = false;
    SUBCASE("a marginal roll is saved") {}
    SUBCASE("an ordinary pass earns no credit") { seed = 0; credit = false; }
    SUBCASE("an unsuccessful roll earns no credit") { seed = 6; credit = false; panic = true; }
    SUBCASE("the mandatory shooting rout earns no credit") { losses = 5; credit = false; panic = true; }
    SUBCASE("a failed melee roll overrides a tipped shooting roll") { melee_losses = 5; credit = false; panic = true; }
    SUBCASE("two tipped rolls credit the regiment once") { melee_losses = 1; }
    SUBCASE("an already panicking regiment earns no credit") { already_panic = true; credit = false; panic = true; }
    SUBCASE("an immune regiment earns no credit") { undead = true; credit = false; }
    SUBCASE("giving up control earns no credit") { release = true; credit = false; panic = true; }
    auto world = PresenceWorld(false, seed);
    auto &regiment = world.regiments.front();
    regiment.formation.shape = FormationShape::OpenOrder;
    regiment.ranged_losses = losses;
    if (melee_losses) {
        regiment.discipline_window_until = world.tick + 1;
        regiment.discipline_window_count = FiguresPerRegiment;
        regiment.melee_losses = melee_losses;
    }
    regiment.panic = already_panic;
    regiment.requires_undead_leadership = undead;
    TakePost(world, 0.f);
    std::vector<CommandEnvelope> commands;
    if (release)
        commands.push_back({world.tick, 1, {.kind = CommandKind::ReleaseControl, .unit = Officer}});
    PersonalContribution contribution;
    CHECK_FALSE(contribution.controlled);
    CHECK(contribution.saved_regiments.empty());
    REQUIRE(StepWithPersonalContribution(world, commands, {}, FlatNavigationService{}, contribution));
    CHECK(contribution.controlled == (release ? UnitId{} : Officer));
    CHECK(regiment.panic == panic);
    const std::vector<RegimentId> expected = credit ? std::vector{OwnRegiment} : std::vector<RegimentId>{};
    CHECK(contribution.saved_regiments == expected);
}

TEST_CASE("combat.personal_contribution_credits_current_officer_orders_for_each_saved_regiment") {
    auto scenario = PresenceScenario();
    auto &ally = scenario.regiments.back();
    ally.team = scenario.regiments.front().team;
    ally.pose = {{-10.f, 3.5f, 0.f}, 0.f};
    ally.formation.shape = FormationShape::OpenOrder;
    for (auto &unit : std::span(scenario.units).last(FiguresPerRegiment))
        unit.pose = ally.pose;
    auto made = CreateWorld(scenario, 1);
    REQUIRE(made);
    auto &world = made.value;
    TakePost(world, 0.f);
    for (auto &regiment : world.regiments)
        regiment.ranged_losses = 4;

    std::vector<CommandEnvelope> commands;
    for (const auto &regiment : world.regiments) {
        commands.push_back({world.tick, commands.size() + 1,
                            {.kind = CommandKind::OfficerOrder, .regiment = regiment.id, .unit = Officer,
                             .officer_order = OfficerOrderAction::StandFast}});
    }
    UnitId expected_actor = Officer;
    bool saves_both = true;
    SUBCASE("both orders avert rout") {}
    SUBCASE("switching control cancels the previous officer's orders") {
        expected_actor = {2};
        saves_both = false;
        commands.push_back({world.tick, 3, {.kind = CommandKind::AcquireControl, .unit = expected_actor}});
    }
    PersonalContribution contribution;
    REQUIRE(StepWithPersonalContribution(world, commands, {}, FlatNavigationService{}, contribution));
    CHECK(contribution.controlled == expected_actor);
    for (const auto &regiment : world.regiments) {
        CHECK(regiment.panic == !saves_both);
        CHECK(std::ranges::any_of(world.events, [&](const BattleEvent &event) {
            return event.kind == EventKind::OfficerOrder && event.officer_order == OfficerOrderAction::StandFast &&
                event.regiment == regiment.id && event.source == Officer;
        }));
    }
    const std::vector<RegimentId> expected = saves_both ? std::vector{OwnRegiment, OtherRegiment}
                                                       : std::vector<RegimentId>{};
    CHECK(contribution.saved_regiments == expected);
}

TEST_CASE("combat.personal_contribution_matches_default_capture_and_clears_on_reuse") {
    auto world = PresenceWorld(false, 4);
    auto &regiment = world.regiments.front();
    regiment.formation.shape = FormationShape::OpenOrder;
    regiment.ranged_losses = 4;
    TakePost(world, 0.f);
    auto baseline = world;
    const FlatNavigationService navigation;
    PersonalContribution contribution;
    auto reported = StepWithPersonalContribution(world, {}, {}, navigation, contribution);
    auto original = Step(baseline, {}, {}, navigation);
    REQUIRE(reported);
    REQUIRE(original);
    REQUIRE(contribution.saved_regiments == std::vector{OwnRegiment});
    CHECK(reported.value.tick == original.value.tick);
    REQUIRE(reported.value.events.size() == original.value.events.size());
    for (size_t i = 0; i < original.value.events.size(); ++i) {
        const auto &a = reported.value.events[i], &b = original.value.events[i];
        CHECK(a.id == b.id);
        CHECK(a.kind == b.kind);
        CHECK(a.reason == b.reason);
    }

    const test::TempDir temporary;
    const auto reported_path = temporary.path / "reported.json";
    const auto original_path = temporary.path / "original.json";
    const auto reported_snapshot = Capture(world), original_snapshot = Capture(baseline);
    REQUIRE(io::SaveSnapshot(reported_path, reported_snapshot));
    REQUIRE(io::SaveSnapshot(original_path, original_snapshot));
    CHECK(StateHash(reported_snapshot.state) == StateHash(original_snapshot.state));
    const auto saved_reported = io::LoadSnapshot(reported_path), saved_original = io::LoadSnapshot(original_path);
    REQUIRE(saved_reported);
    REQUIRE(saved_original);
    CHECK(StateHash(saved_reported.value.state) == StateHash(saved_original.value.state));

    REQUIRE(StepWithPersonalContribution(world, {}, {}, navigation, contribution));
    CHECK(contribution.controlled == Officer);
    CHECK(contribution.saved_regiments.empty());

    contribution.saved_regiments.push_back(OwnRegiment);
    SimulationOptions invalid;
    invalid.tick_ms = 25;
    CHECK_FALSE(StepWithPersonalContribution(world, {}, invalid, navigation, contribution));
    CHECK_FALSE(contribution.controlled);
    CHECK(contribution.saved_regiments.empty());
}

TEST_CASE("combat.personal_contribution_excludes_rout_from_a_later_spell") {
    auto scenario = PresenceScenario();
    scenario.rules.automatic_magic = true;
    scenario.regiments.front().formation.shape = FormationShape::OpenOrder;
    scenario.regiments.back().pose.position.x = 5.f;
    const UnitId mage{10};
    scenario.officers.push_back({.id = {2}, .unit = mage, .magic_school = MagicSchool::Illusion});
    for (auto &unit : std::span(scenario.units).first(FiguresPerRegiment))
        unit.d20 = D20Profile{.magic_resistance = 0};
    auto made = CreateWorld(scenario, 4);
    REQUIRE(made);
    auto &world = made.value;
    world.regiments.front().ranged_losses = 4;
    TakePost(world, 0.f);
    const FlatNavigationService navigation;
    PersonalContribution contribution;

    auto no_spell = world;
    REQUIRE(StepWithPersonalContribution(no_spell, {}, {}, navigation, contribution));
    REQUIRE(contribution.saved_regiments == std::vector{OwnRegiment});
    REQUIRE_FALSE(no_spell.regiments.front().panic);

    world.magic_casts.push_back({.caster = mage, .target = OwnRegiment,
        .spell = SpellKind::BookIllusionHomesickness, .due_tick = world.tick + 1, .automatic = true});
    REQUIRE(StepWithPersonalContribution(world, {}, {}, navigation, contribution));
    REQUIRE(world.regiments.front().panic);
    REQUIRE(std::ranges::any_of(world.events, [&](const BattleEvent &event) {
        return event.kind == EventKind::SpellResolved && event.source == mage &&
            event.regiment == OwnRegiment && event.hit;
    }));
    CHECK(contribution.saved_regiments.empty());
}

TEST_CASE("combat.personal_contribution_keeps_the_actor_killed_after_a_control_switch") {
    auto world = PresenceWorld();
    TakePost(world, 0.f);
    const UnitId replacement{2};
    const CommandEnvelope change{world.tick, 1, {.kind = CommandKind::AcquireControl, .unit = replacement}};
    PendingAttack hit;
    hit.id = {world.next_event_id++};
    hit.source = {10};
    hit.target = replacement;
    hit.due_tick = world.tick + 1;
    hit.damage = 250.f;
    hit.hit = hit.projectile = true;
    world.attacks.push_back(hit);
    PersonalContribution contribution;
    REQUIRE(StepWithPersonalContribution(world, {&change, 1}, {}, FlatNavigationService{}, contribution));
    REQUIRE_FALSE(FindUnit(world, replacement)->alive);
    CHECK_FALSE(world.controlled);
    CHECK(contribution.controlled == replacement);
    CHECK(contribution.saved_regiments.empty());
}

TEST_CASE("combat.presence_ahead_of_advancing_front_adds_only_regimental_shock") {
    auto baseline = PresenceWorld();
    auto world = baseline;
    auto aside = baseline;
    auto behind = baseline;
    auto personal = baseline;
    for (auto *battle : {&baseline, &world, &aside, &behind, &personal}) {
        auto &regiment = battle->regiments.front();
        regiment.ai_action = OrderType::MeleeAssault;
        regiment.ai_target = OtherRegiment;
        regiment.route = {{{0.f, 0.f, 0.f}, 0.f}};
    }
    TakePost(world, 2.3f);
    TakePost(aside, 2.3f, 2.f);
    TakePost(behind, -1.f);
    TakePost(personal, 2.3f);
    ApplyHitPressure(baseline, OtherRegiment, {2}, {10});
    ApplyHitPressure(world, OtherRegiment, {2}, {10});
    ApplyHitPressure(aside, OtherRegiment, {2}, {10});
    ApplyHitPressure(behind, OtherRegiment, {2}, {10});
    ApplyHitPressure(personal, OtherRegiment, Officer, {10});

    const auto &defending = world.regiments.back();
    const auto &control = baseline.regiments.back();
    CHECK(defending.morale < control.morale);
    CHECK(defending.cohesion < control.cohesion);
    for (const auto *negative : {&aside, &behind, &personal}) {
        CHECK(negative->regiments.back().morale == control.morale);
        CHECK(negative->regiments.back().cohesion == control.cohesion);
    }
}

TEST_CASE("combat.presence_earns_recovery_only_while_the_officer_is_available") {
    auto baseline = PresenceWorld();
    auto world = baseline;
    TakePost(world, 0.f);
    for (auto *battle : {&baseline, &world}) {
        battle->scenario.rules.local_melee = battle->scenario.rules.sustained_melee = true;
        battle->tick = 100;
        auto &regiment = battle->regiments.front();
        regiment.melee_contact_since = 20;
        regiment.melee_engaged = true;
        Run(*battle, 1);
    }
    REQUIRE(baseline.regiments.front().melee_recovery_until == 128);
    CHECK(world.regiments.front().melee_recovery_until == 128);
    Run(world, 7);
    CHECK(world.regiments.front().melee_recovery_until == 127);

    REQUIRE(ReleaseControl(world, Officer) == Status::Ok);
    Run(world, 7);
    CHECK(world.regiments.front().melee_recovery_until == 127);
    CHECK(IsRecoveringFromMelee(world, world.regiments.front()));

    TakePost(world, 0.f);
    Run(world, 6);
    CHECK(world.regiments.front().melee_recovery_until == 126);
    TakePost(world, -12.f);
    Run(world, 5);
    CHECK(world.regiments.front().melee_recovery_until == 0);
    REQUIRE(ReleaseControl(world, Officer) == Status::Ok);
    CHECK_FALSE(IsRecoveringFromMelee(world, world.regiments.front()));
}

TEST_CASE("combat.presence_nearby_commander_death_causes_a_single_extra_shock") {
    auto baseline = PresenceWorld();
    auto near = baseline;
    auto far = baseline;
    auto released = baseline;
    auto unwitnessed = baseline;
    TakePost(near, 0.f);
    TakePost(far, 7.f);
    TakePost(released, 0.f);
    TakePost(unwitnessed, 0.f);
    for (const auto id : unwitnessed.regiments.front().units)
        if (id != Officer)
            FindUnit(unwitnessed, id)->pose.position.y += 15.f;
    REQUIRE(ReleaseControl(released, Officer) == Status::Ok);
    UpdateRegimentDiscipline(released);
    CHECK(released.regiments.front().morale == 1.f);

    KillOfficer(baseline);
    KillOfficer(near);
    KillOfficer(far);
    KillOfficer(released);
    KillOfficer(unwitnessed);
    const float morale = baseline.regiments.front().morale;
    CHECK(near.regiments.front().morale == doctest::Approx(morale - .10f));
    CHECK(far.regiments.front().morale == morale);
    CHECK(released.regiments.front().morale == morale);
    CHECK(unwitnessed.regiments.front().morale == morale);
    const float after_loss = near.regiments.front().morale;
    near.events.clear();
    ++near.tick;
    UpdateRegimentDiscipline(near);
    CHECK(near.regiments.front().morale >= after_loss);
}

TEST_CASE("combat.presence_boosts_ordinary_regimental_projectile_hits_within_the_same_range") {
    auto scenario = PresenceScenario();
    auto &archer = scenario.units[1];
    archer.archer = true;
    archer.ranged_weapon = RangedWeapon::Bow;
    archer.ammunition = 8;
    archer.weapon = {8.f, 30.f, 20, 1, 50.f, .80f};
    auto built = CreateWorld(scenario, 41);
    REQUIRE(built);
    auto baseline = std::move(built.value);
    auto world = baseline;
    TakePost(world, -1.05f);
    const auto shot_sample = [](World &battle) {
        std::vector<BattleEvent> events;
        BuildCombatEvents(battle, events);
        const auto shot = std::ranges::find_if(events, [](const BattleEvent &event) {
            return event.source == UnitId{2} && event.projectile;
        });
        return shot == events.end() ? std::optional<BattleEvent>{} : std::optional(*shot);
    };

    unsigned baseline_hits = 0, led_hits = 0;
    for (unsigned seed = 0; seed < 128; ++seed) {
        baseline.seed = world.seed = seed;
        const auto original = shot_sample(baseline);
        const auto led = shot_sample(world);
        REQUIRE(original);
        REQUIRE(led);
        CHECK(led->projectile_range_m == original->projectile_range_m);
        if (original->hit) {
            CHECK(led->hit);
            CHECK(led->amount == original->amount);
        }
        baseline_hits += original->hit;
        led_hits += led->hit;
    }
    CHECK(led_hits > baseline_hits);

    auto &regiment = world.regiments.front();
    regiment.manual_fire_control = true;
    regiment.fire_directive = {RegimentFireMode::TargetRegiment, OtherRegiment};
    REQUIRE(AssessRegimentFireDirective(world, OwnRegiment) == RegimentFireStatus::Ready);
    FindUnit(world, {2})->archer_skill = 0.f;
    CHECK(AssessRegimentFireDirective(world, OwnRegiment) == RegimentFireStatus::ImpossibleShot);
    CHECK_FALSE(shot_sample(world));
}

TEST_CASE("formation.presence_respects_equipment_speed_cap") {
    auto scenario = PresenceScenario();
    for (auto &unit : std::span(scenario.units).subspan(1, FiguresPerRegiment - 1)) {
        unit.platform = BattlePlatform::FieldGun;
        unit.field_gun_class = FieldGunClass::Light;
        unit.archer = true;
        unit.weapon.range = 30.f;
    }
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    TakePost(world, -1.05f);
    CHECK(FormationTravelSpeed(world, world.regiments.front()) == doctest::Approx(2.4f));
    CHECK(FormationTravelSpeed(world, world.regiments.front(), OrderType::MoveTo, MovementPace::Run) ==
          doctest::Approx(2.4f));
}

TEST_CASE("combat.presence_stasis_switch_and_release_remove_cohesion_bonus") {
    auto baseline = PresenceWorld(true);
    auto switched = baseline;
    auto halted = baseline;
    TakePost(switched, 0.f);
    TakePost(halted, 0.f);
    REQUIRE(AcquireControl(switched, {2}) == Status::Ok);
    for (auto *battle : {&baseline, &switched, &halted})
        battle->regiments.front().cohesion = .50f;

    MagicEffectState stasis;
    stasis.spell = SpellKind::BookTimeStasis;
    stasis.expires_tick = 20;
    stasis.location = FindUnit(halted, Officer)->pose.position;
    stasis.time_length_m = stasis.time_width_m = 2.f;
    halted.magic_effects.push_back(stasis);

    UpdateRegimentDiscipline(baseline);
    UpdateRegimentDiscipline(switched);
    UpdateRegimentDiscipline(halted);
    CHECK(switched.regiments.front().cohesion == baseline.regiments.front().cohesion);
    CHECK(halted.regiments.front().cohesion == baseline.regiments.front().cohesion);
}

TEST_CASE("officers.presence_display_tracks_rank_and_fade_in_rotated_formation") {
    auto world = PresenceWorld();
    world.regiments.front().pose.yaw = Pi / 2.f;
    struct Sample {
        float depth, lateral;
        OfficerPresencePosition position;
        float influence, orders, reform, panic, morale;
    };
    constexpr Sample posts[]{
        {-1.05f, 0.f, OfficerPresencePosition::Rear, 1.f, .30f, .20f, -.075f, 0.f},
        {0.f, 0.f, OfficerPresencePosition::Center, 1.f, .15f, .10f, -.15f, 0.f},
        {1.f, 0.f, OfficerPresencePosition::Front, 1.f, .15f, .10f, -.075f, -.08f},
        {2.3f, 0.f, OfficerPresencePosition::Ahead, .75f, .1125f, .075f, -.05625f, 0.f},
        {-3.3f, 0.f, OfficerPresencePosition::Outside, .5f, .15f, .10f, -.0375f, 0.f},
        {1.f, 3.3f, OfficerPresencePosition::Flank, .5f, .075f, .05f, -.0375f, -.04f},
        {-5.31f, 0.f, OfficerPresencePosition::None, 0.f, 0.f, 0.f, 0.f, 0.f},
    };
    for (const auto &post : posts) {
        CAPTURE(post.depth);
        CAPTURE(post.lateral);
        TakePost(world, post.depth, post.lateral);
        const auto display = InspectOfficerPresence(world, OwnRegiment);
        CHECK(display.position == post.position);
        CHECK(display.influence == doctest::Approx(post.influence));
        CHECK(display.order_response == doctest::Approx(post.orders));
        CHECK(display.rank_refill == doctest::Approx(post.reform));
        CHECK(display.panic_risk == doctest::Approx(post.panic));
        CHECK(display.morale_loss == doctest::Approx(post.morale));
        CHECK(display.melee_pressure == 0.f); // There is no assault.
        CHECK(display.ranged_accuracy == 0.f); // There are no shooters.
    }
}

TEST_CASE("officers.presence_display_uses_actual_rank_centers_at_different_depths") {
    auto scenario = PresenceScenario();
    float rear = -.5f, front = .5f;
    SUBCASE("two ranks") { scenario.regiments.front().formation.columns = 5; }
    SUBCASE("five ranks") {
        scenario.regiments.front().formation.columns = 2;
        rear = -2.f;
        front = 2.f;
    }
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    TakePost(world, rear);
    CHECK(InspectOfficerPresence(world, OwnRegiment).position == OfficerPresencePosition::Rear);
    TakePost(world, front);
    CHECK(InspectOfficerPresence(world, OwnRegiment).position == OfficerPresencePosition::Front);
    TakePost(world, front - .5f * (front - rear));
    CHECK(InspectOfficerPresence(world, OwnRegiment).position == OfficerPresencePosition::Center);
    if (front > 1.f) {
        TakePost(world, 1.f);
        const auto display = InspectOfficerPresence(world, OwnRegiment);
        CHECK(display.position == OfficerPresencePosition::Center);
        CHECK(display.morale_loss == 0.f);
    }
}

TEST_CASE("officers.presence_display_clears_on_recipient_and_possession_changes") {
    auto scenario = PresenceScenario(true);
    scenario.officers.push_back({{2}, {10}, 1u, .6f, .5f, .5f, 4.f});
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    TakePost(world, 0.f);
    CHECK(InspectOfficerPresence(world, OtherRegiment).position == OfficerPresencePosition::None);
    CHECK(InspectOfficerPresence(world, {}).position == OfficerPresencePosition::None);

    SUBCASE("stasis") {
        MagicEffectState stasis;
        stasis.spell = SpellKind::BookTimeStasis;
        stasis.expires_tick = 20;
        stasis.location = FindUnit(world, Officer)->pose.position;
        stasis.time_length_m = stasis.time_width_m = 2.f;
        world.magic_effects.push_back(stasis);
    }
    SUBCASE("release") { REQUIRE(ReleaseControl(world, Officer) == Status::Ok); }
    SUBCASE("death") { KillOfficer(world); }
    SUBCASE("switch officer") {
        REQUIRE(AcquireControl(world, {10}) == Status::Ok);
        CHECK(InspectOfficerPresence(world, OtherRegiment).influence > 0.f);
    }
    CHECK(InspectOfficerPresence(world, OwnRegiment).position == OfficerPresencePosition::None);
    CHECK(InspectOfficerPresence(world, OwnRegiment).cohesion_recovery == 0.f);
}

TEST_CASE("officers.presence_display_reflects_current_maneuver_without_advancing_it") {
    auto world = PresenceWorld();
    TakePost(world, -3.30f);
    auto &regiment = world.regiments.front();
    const auto before = StateHash(world);
    const auto display = InspectOfficerPresence(world, OwnRegiment);
    CHECK(StateHash(world) == before);
    CHECK(display.march_speed == doctest::Approx(.025f));
    CHECK(display.cohesion_recovery == doctest::Approx(.10f));
    CHECK(display.death_morale_loss == doctest::Approx(-.05f));
    auto baseline = world;
    REQUIRE(ReleaseControl(baseline, Officer) == Status::Ok);
    CHECK(FormationTravelSpeed(world, regiment) ==
          doctest::Approx(FormationTravelSpeed(baseline, baseline.regiments.front()) * (1.f + display.march_speed)));
    CHECK(QueueDirectOrder(world) == 17);
    REQUIRE(world.pending_orders.size() == 1);
    CHECK(world.pending_orders.front().delivery_tick == 17);

    Order march;
    march.type = OrderType::MoveTo;
    march.recipient = OwnRegiment;
    march.maneuver_group = 7;
    march.point = regiment.pose.position + Vec3{8.f, 0.f, 0.f};
    REQUIRE(SubmitOrder(world, march) == Status::Ok);
    Run(world, 1);
    const auto shared = InspectOfficerPresence(world, OwnRegiment);
    CHECK(shared.march_speed == 0.f);
    CHECK(shared.order_response > 0.f); // A future solo order can still respond faster.
    CHECK(shared.rank_refill > 0.f);
    CHECK(FormationTravelSpeed(world, regiment) ==
          doctest::Approx(PreviewManeuverTravelSpeed(world, regiment, OrderType::MoveTo, MovementPace::Walk, true)));
}

TEST_CASE("officers.presence_display_shows_only_eligible_conditional_combat_rates") {
    auto scenario = PresenceScenario();
    scenario.rules.local_melee = scenario.rules.sustained_melee = true;
    auto &archer = scenario.units[1];
    archer.archer = true;
    archer.ranged_weapon = RangedWeapon::Bow;
    archer.ammunition = 8;
    archer.weapon = {8.f, 30.f, 20, 1, 50.f, .80f};
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    TakePost(world, 2.3f);
    auto &regiment = world.regiments.front();
    regiment.ai_action = OrderType::MeleeAssault;
    regiment.route = {{{0.f, 0.f, 0.f}, 0.f}};
    CHECK(InspectOfficerPresence(world, OwnRegiment).melee_pressure == doctest::Approx(.09f));
    CHECK(InspectOfficerPresence(world, OwnRegiment).melee_recovery == 0.f);
    TakePost(world, 2.3f, 2.f);
    CHECK(InspectOfficerPresence(world, OwnRegiment).melee_pressure == 0.f);

    TakePost(world, 0.f);
    regiment.ai_action = OrderType::Hold;
    world.tick = 100;
    regiment.contact_end_tick = 96;
    regiment.melee_recovery_until = 128;
    CHECK(InspectOfficerPresence(world, OwnRegiment).melee_recovery == doctest::Approx(.15f));
    CHECK(InspectOfficerPresence(world, OwnRegiment).ranged_accuracy == doctest::Approx(.05f));
    FindUnit(world, {2})->archer_skill = 0.f;
    CHECK(InspectOfficerPresence(world, OwnRegiment).ranged_accuracy == 0.f);

    regiment.panic = true;
    const auto routed = InspectOfficerPresence(world, OwnRegiment);
    CHECK(routed.melee_recovery == 0.f);
    CHECK(routed.panic_risk == 0.f);
    CHECK(routed.cohesion_recovery == 0.f);
    CHECK(routed.rank_refill == 0.f);
    CHECK(routed.march_speed == 0.f);
}

TEST_CASE("officers.presence_display_omits_shooters_unavailable_for_combat") {
    auto scenario = PresenceScenario();
    constexpr UnitId Shooter{2};
    auto &archer = scenario.units[1];
    archer.archer = true;
    archer.ranged_weapon = RangedWeapon::Bow;
    archer.ammunition = 8;
    archer.weapon = {8.f, 30.f, 20, 1, 50.f, .80f};
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    TakePost(world, -3.30f);
    REQUIRE(InspectOfficerPresence(world, OwnRegiment).ranged_accuracy == doctest::Approx(.025f));

    SUBCASE("time stasis") {
        MagicEffectState stasis;
        stasis.spell = SpellKind::BookTimeStasis;
        stasis.expires_tick = 20;
        stasis.location = FindUnit(world, Shooter)->pose.position;
        stasis.time_length_m = stasis.time_width_m = .5f;
        world.magic_effects.push_back(stasis);
        REQUIRE(IsTimeSuspended(world, OwnRegiment, Shooter));
        REQUIRE_FALSE(IsTimeSuspended(world, OwnRegiment, Officer));
    }
    SUBCASE("ram crew") {
        SiegeEquipmentState ram;
        ram.kind = SiegeEquipmentKind::Ram;
        ram.phase = SiegeEquipmentPhase::Striking;
        ram.crew[0] = Shooter;
        world.siege_equipment.push_back(ram);
        REQUIRE(IsSiegeEquipmentCrew(world, Shooter));
    }

    const auto display = InspectOfficerPresence(world, OwnRegiment);
    CHECK(display.influence == doctest::Approx(.5f));
    CHECK(display.ranged_accuracy == 0.f);
}
