#include "ReplayIo.h"
#include "TestSupport.h"
#include "battle/Magic.h"
#include "battle/PersonalCombat.h"
#include "doctest.h"
#include "json.hpp"
#include <limits>

using namespace battle;

namespace {
constexpr UnitId Officer{1}, Opponent{2};

Scenario OfficerDuel(Vec3 opponent = {1.1f, 0.f, 0.f}) {
    auto scenario = test::Duel();
    scenario.officers.push_back({{1}, Officer, 2});
    scenario.units[0].pose = scenario.regiments[0].pose = {};
    scenario.units[1].pose = scenario.regiments[1].pose = {opponent, Pi};
    for (auto &unit : scenario.units) {
        unit.health = 100.f;
        unit.speed = .01f;
        unit.weapon.damage = 10.f;
    }
    for (auto &regiment : scenario.regiments)
        regiment.speed = .01f;
    return scenario;
}

void PlaceFriendly(Scenario &scenario, float x) {
    auto regiment = scenario.regiments[0];
    regiment.id = {3};
    regiment.pose.position.x = x;
    scenario.regiments.push_back(regiment);
    auto unit = scenario.units[0];
    unit.id = {3};
    unit.regiment = regiment.id;
    unit.pose = regiment.pose;
    scenario.units.push_back(unit);
}

Command Action(PersonalCombatAction action, PersonalCombatSide side = PersonalCombatSide::Center) {
    return {.kind = CommandKind::PersonalCombat, .unit = Officer, .personal_action = action, .personal_side = side};
}

struct Duel {
    explicit Duel(const Scenario &scenario = OfficerDuel()) {
        auto created = CreateWorld(scenario, 42);
        REQUIRE(created);
        world = std::move(created.value);
        for (auto &unit : world.units)
            if (unit.id != Officer)
                unit.ready_tick = 400;
        Send({{.kind = CommandKind::AcquireControl, .unit = Officer}});
    }

    void Send(std::initializer_list<Command> cmds = {}) {
        std::vector<CommandEnvelope> commands;
        for (const auto &command : cmds)
            commands.push_back({world.tick, sequence++, command});
        REQUIRE(Step(world, commands, {}, nav));
        history.insert(history.end(), commands.begin(), commands.end());
    }

    void To(Tick until) {
        while (world.tick < until)
            Send();
    }

    const BattleEvent *Event(EventKind kind, PersonalCombatResult result) const {
        const auto event = std::ranges::find_if(world.events, [&](const BattleEvent &e) {
            return e.kind == kind && e.personal_result == result;
        });
        return event == world.events.end() ? nullptr : &*event;
    }

    UnitState &Unit(UnitId id) { return *FindUnit(world, id); }
    PersonalCombatStatus Status() const { return InspectPersonalCombat(world, Officer); }

    World world;
    FlatNavigationService nav;
    uint64_t sequence{1};
    std::vector<CommandEnvelope> history;
};
} // namespace

TEST_CASE("control.personal_combat_submits_real_simulation_commands") {
    Duel duel;
    REQUIRE(duel.Status().eligible);
    duel.Send({Action(PersonalCombatAction::BeginStrike)});
    CHECK(duel.Status().charging);
    CHECK(duel.Status().charge_started_tick == 1);
    CHECK_FALSE(duel.Status().heavy_ready);
    CHECK_FALSE(duel.Event(EventKind::AttackLaunched, PersonalCombatResult::LightStrike));
}

TEST_CASE("control.personal_combat_uses_the_seven_tick_charge_boundary") {
    Duel duel;
    Tick held = 7;
    SUBCASE("same-tick down and up launches a light strike") { held = 0; }
    SUBCASE("six tick hold remains a light strike") { held = 6; }
    SUBCASE("seven tick hold launches a heavy strike") {}
    const auto kind = held == 7 ? PersonalCombatResult::HeavyStrike : PersonalCombatResult::LightStrike;
    const Tick pressed = duel.world.tick;
    if (held) {
        duel.Send({Action(PersonalCombatAction::BeginStrike)});
        duel.To(pressed + held);
        CHECK(duel.Status().heavy_ready == (held == 7));
        duel.Send({Action(PersonalCombatAction::ReleaseStrike)});
    } else {
        duel.Send({Action(PersonalCombatAction::BeginStrike), Action(PersonalCombatAction::ReleaseStrike)});
    }
    CHECK_FALSE(duel.Status().charging);
    const auto *launch = duel.Event(EventKind::AttackLaunched, kind);
    REQUIRE(launch);
    REQUIRE(launch->target == Opponent);
    const Tick due = launch->due_tick;
    CHECK(due - pressed - held == (held == 7 ? 5 : 2));
    CHECK(duel.Status().strike_ready_tick == pressed + held + (held == 7 ? 23 : 12));
    duel.To(due);
    REQUIRE(duel.Event(EventKind::Hit, kind));
    CHECK(duel.Unit(Opponent).health == doctest::Approx(held == 7 ? 84.f : 90.f));
    CHECK((duel.Event(EventKind::PersonalCombat, PersonalCombatResult::Stagger) != nullptr) == (held == 7));
    duel.To(duel.Status().strike_ready_tick);
    CHECK(duel.Status().can_attack);
    CHECK(duel.Unit(Opponent).health == doctest::Approx(held == 7 ? 84.f : 90.f));
}

TEST_CASE("control.personal_combat_bias_changes_the_attack_arc_after_same_tick_camera_input") {
    auto side = PersonalCombatSide::Right;
    float sign = 1.f;
    SUBCASE("right input strikes right") {}
    SUBCASE("left input strikes left") { side = PersonalCombatSide::Left; sign = -1.f; }
    SUBCASE("a centered strike cannot reach the same flank") { side = PersonalCombatSide::Center; }
    Duel duel(OfficerDuel({.28f, sign * 1.03f, 0.f}));
    duel.Send({Action(PersonalCombatAction::BeginStrike), Action(PersonalCombatAction::ReleaseStrike, side),
               {.kind = CommandKind::FaceControlledUnit, .unit = Officer, .pose = {{}, Pi}}});
    const auto *launch = duel.Event(EventKind::AttackLaunched, PersonalCombatResult::LightStrike);
    REQUIRE(launch);
    CHECK(launch->personal_side == side);
    CHECK(launch->target == (side == PersonalCombatSide::Center ? UnitId{} : Opponent));
    duel.To(launch->due_tick);
    CHECK(duel.Unit(Opponent).health == doctest::Approx(side == PersonalCombatSide::Center ? 100.f : 90.f));
}

TEST_CASE("control.personal_combat_rechecks_enemy_and_terrain_at_impact") {
    auto scenario = OfficerDuel();
    bool obstructed_at_launch = false, moves_out_of_reach = false;
    SUBCASE("an obstacle blocks a close target") {
        scenario.obstacles.push_back({.49f, -.3f, .52f, .3f, true});
        obstructed_at_launch = true;
    }
    SUBCASE("a friendly body blocks even without local melee AI") {
        PlaceFriendly(scenario, .55f);
        obstructed_at_launch = true;
    }
    SUBCASE("the target leaves the original range before impact") { moves_out_of_reach = true; }
    Duel duel(scenario);
    duel.Send({Action(PersonalCombatAction::BeginStrike), Action(PersonalCombatAction::ReleaseStrike)});
    const auto *launch = duel.Event(EventKind::AttackLaunched, PersonalCombatResult::LightStrike);
    REQUIRE(launch);
    CHECK(bool(launch->target) != obstructed_at_launch);
    if (moves_out_of_reach)
        duel.Unit(Opponent).pose.position.x += 3.f;
    duel.To(launch->due_tick);
    CHECK(duel.Event(EventKind::Miss, PersonalCombatResult::LightStrike));
    CHECK(duel.Unit(Opponent).health == 100.f);
}

TEST_CASE("control.personal_combat_heavy_commitment_applies_with_fantasy_defense_and_local_melee") {
    auto scenario = OfficerDuel();
    scenario.rules.local_melee = true;
    scenario.rules.regiment_tactics = true;
    scenario.units[0].d20 = D20Profile{20, 10, 10};
    scenario.units[1].d20 = D20Profile{0, 10, 10};
    Duel quick(scenario), heavy(scenario);
    quick.Send({Action(PersonalCombatAction::BeginStrike), Action(PersonalCombatAction::ReleaseStrike)});
    quick.Send();
    REQUIRE(quick.Event(EventKind::Hit, PersonalCombatResult::LightStrike));
    heavy.Send({Action(PersonalCombatAction::BeginStrike)});
    heavy.To(8);
    heavy.Send({Action(PersonalCombatAction::ReleaseStrike)});
    heavy.To(13);
    REQUIRE(heavy.Event(EventKind::Hit, PersonalCombatResult::HeavyStrike));
    CHECK(heavy.Unit(Opponent).health < quick.Unit(Opponent).health);
    CHECK(heavy.Event(EventKind::PersonalCombat, PersonalCombatResult::Stagger));
}

TEST_CASE("control.personal_combat_parry_is_frontal_and_counter_is_explicit") {
    Duel duel;
    bool ideal = true, flank = false, expired = false;
    unsigned offset = 1;
    SUBCASE("first result tick is perfect") {}
    SUBCASE("second result tick is perfect") { offset = 2; }
    SUBCASE("third result tick is ordinary") { offset = 3; ideal = false; }
    SUBCASE("sixth result tick is ordinary") { offset = 6; ideal = false; }
    SUBCASE("seventh result tick is too late") { offset = 7; expired = true; }
    SUBCASE("a strike behind the guard lands during the perfect window") { flank = true; }
    duel.Unit(Opponent).ready_tick = duel.world.tick;
    duel.Send();
    const auto incoming = std::ranges::find_if(duel.world.events, [](const BattleEvent &event) {
        return event.kind == EventKind::AttackLaunched && event.source == Opponent;
    });
    REQUIRE(incoming != duel.world.events.end());
    const Tick due = incoming->due_tick;
    duel.To(due - offset);
    auto parry = Action(PersonalCombatAction::Parry);
    parry.pose.yaw = flank ? Pi : 0.f;
    duel.Send({parry});
    duel.To(due);
    if (flank || expired) {
        CHECK(duel.Unit(Officer).health < 100.f);
        CHECK_FALSE(duel.Status().counter_target);
        return;
    }
    const auto *guard = duel.Event(EventKind::Parried, ideal ? PersonalCombatResult::PerfectParry : PersonalCombatResult::Parry);
    REQUIRE(guard);
    CHECK(guard->source == Officer);
    CHECK(guard->target == Opponent);
    CHECK(duel.Unit(Officer).health == 100.f);
    CHECK(duel.Unit(Opponent).health == 100.f);
    CHECK(duel.Status().counter_target == Opponent);
    CHECK(duel.Status().counter_until == due + 10);
    bool counter = true;
    SUBCASE("last available command tick triggers the counter") { duel.To(due + 9); }
    SUBCASE("expiry produces a normal strike") { duel.To(due + 10); counter = false; }
    CHECK(duel.Unit(Opponent).health == 100.f);
    duel.Send({Action(PersonalCombatAction::BeginStrike), Action(PersonalCombatAction::ReleaseStrike)});
    const auto *strike = duel.Event(EventKind::AttackLaunched, counter ? PersonalCombatResult::CounterStrike : PersonalCombatResult::LightStrike);
    REQUIRE(strike);
    CHECK(strike->due_tick - strike->tick == (counter ? 1 : 2));
    CHECK_FALSE(duel.Status().counter_target);
}

TEST_CASE("control.personal_combat_held_guard_follows_aim_beyond_the_short_parry") {
    Duel duel;
    auto parry = Action(PersonalCombatAction::Parry);
    parry.pose.yaw = Pi;
    duel.Send({parry});
    const Tick perfect_until = duel.Status().perfect_parry_until;
    const Tick parry_ready_tick = duel.Status().parry_ready_tick;
    const auto maintain = Action(PersonalCombatAction::MaintainGuard);
    duel.Send({maintain});
    CHECK(duel.Status().parry_ready_tick == parry_ready_tick);
    while (duel.world.tick < 18)
        duel.Send({maintain});

    CHECK(duel.Unit(Officer).pose.yaw == doctest::Approx(0.f));
    CHECK(duel.Status().parry_until == duel.world.tick + 1);
    CHECK(duel.Status().parry_ready_tick >= duel.Status().parry_until);
    CHECK(duel.Status().perfect_parry_until == perfect_until);
}

TEST_CASE("control.personal_combat_held_guard_blocks_one_frontal_strike_then_allows_a_counter") {
    auto scenario = OfficerDuel();
    bool counter = false;
    SUBCASE("continued hold cannot block a second frontal attack against historical infantry") {
        scenario.rules.linear_infantry = true;
    }
    SUBCASE("fantasy foot combat") {
        scenario.rules.local_melee = true;
        scenario.rules.regiment_tactics = true;
        scenario.units[1].d20 = D20Profile{20, 10, 10};
        scenario.units[0].d20 = D20Profile{0, 10, 10};
    }
    SUBCASE("continued hold leaves the explicit counter available") { counter = true; }
    Duel duel(scenario);
    auto parry = Action(PersonalCombatAction::Parry);
    parry.pose.yaw = Pi;
    duel.Send({parry});
    const auto maintain = Action(PersonalCombatAction::MaintainGuard);
    while (duel.world.tick < 20)
        duel.Send({maintain});

    duel.Unit(Opponent).ready_tick = duel.world.tick;
    duel.Send({maintain});
    REQUIRE(duel.world.attacks.size() == 1);
    const auto attack = duel.world.attacks.front();
    while (duel.world.tick < attack.due_tick)
        duel.Send({maintain});

    const auto *guard = duel.Event(EventKind::Parried, PersonalCombatResult::Parry);
    REQUIRE(guard);
    CHECK(guard->cause == attack.id);
    CHECK(guard->source == Officer);
    CHECK(guard->target == Opponent);
    CHECK(duel.Unit(Officer).health == 100.f);
    CHECK(duel.Status().counter_target == Opponent);
    CHECK(duel.Status().parry_until == 0);

    if (counter) {
        duel.Send({maintain, Action(PersonalCombatAction::BeginStrike), Action(PersonalCombatAction::ReleaseStrike)});
        CHECK(duel.Event(EventKind::AttackLaunched, PersonalCombatResult::CounterStrike));
    } else {
        duel.Unit(Opponent).ready_tick = duel.world.tick;
        duel.Send({maintain});
        REQUIRE(duel.world.attacks.size() == 1);
        const auto due = duel.world.attacks.front().due_tick;
        while (duel.world.tick < due)
            duel.Send({maintain});
        CHECK_FALSE(duel.Event(EventKind::Parried, PersonalCombatResult::Parry));
        CHECK(duel.Unit(Officer).health < 100.f);

        duel.Send({Action(PersonalCombatAction::Parry)});
        CHECK(duel.Status().parry_until > duel.world.tick);
    }
}

TEST_CASE("control.personal_combat_held_guard_preserves_perfect_timing_and_the_frontal_sector") {
    Duel duel;
    Tick offset = 2;
    float yaw = 0.f;
    SUBCASE("a hold can still deflect perfectly on the second result tick") {}
    SUBCASE("the next result tick deflects without perfect timing") { offset = 3; }
    SUBCASE("turning the shield past its sector fails to block") { yaw = Pi / 3.f; offset = 6; }
    duel.Unit(Opponent).ready_tick = duel.world.tick;
    duel.Send();
    REQUIRE(duel.world.attacks.size() == 1);
    const Tick due = duel.world.attacks.front().due_tick;
    REQUIRE(due >= duel.world.tick + offset);
    duel.To(due - offset);
    duel.Send({Action(PersonalCombatAction::Parry)});
    auto maintain = Action(PersonalCombatAction::MaintainGuard);
    maintain.pose.yaw = yaw;
    while (duel.world.tick < due)
        duel.Send({maintain});

    if (yaw == 0.f) {
        CHECK(duel.Event(EventKind::Parried, offset == 2 ? PersonalCombatResult::PerfectParry : PersonalCombatResult::Parry));
        CHECK(duel.Unit(Officer).health == 100.f);
    } else {
        CHECK(duel.Unit(Officer).health < 100.f);
        CHECK(duel.Status().parry_until > due);
        CHECK_FALSE(duel.Status().counter_target);
    }
}

TEST_CASE("control.personal_combat_held_guard_consumes_on_only_one_simultaneous_attack") {
    auto scenario = OfficerDuel();
    const UnitId other{3};
    auto regiment = scenario.regiments[1];
    regiment.id = {3};
    regiment.pose.position.y = .52f;
    scenario.regiments.push_back(regiment);
    auto unit = scenario.units[1];
    unit.id = other;
    unit.regiment = regiment.id;
    unit.pose = regiment.pose;
    scenario.units.push_back(unit);
    Duel duel(scenario);
    duel.Send({Action(PersonalCombatAction::Parry)});
    const auto maintain = Action(PersonalCombatAction::MaintainGuard);
    while (duel.world.tick < 20)
        duel.Send({maintain});

    duel.Unit(Opponent).ready_tick = duel.Unit(other).ready_tick = duel.world.tick;
    duel.Send({maintain});
    REQUIRE(duel.world.attacks.size() == 2);
    const auto due = duel.world.attacks.front().due_tick;
    REQUIRE(duel.world.attacks.back().due_tick == due);
    while (duel.world.tick < due)
        duel.Send({maintain});
    REQUIRE(duel.Event(EventKind::Parried, PersonalCombatResult::Parry));
    CHECK(std::ranges::count(duel.world.events, EventKind::Parried, &BattleEvent::kind) == 1);
    CHECK(duel.Unit(Officer).health == doctest::Approx(90.f));
}

TEST_CASE("control.personal_combat_held_guard_ends_and_cannot_restart_without_a_new_press") {
    Duel duel;
    const auto maintain = Action(PersonalCombatAction::MaintainGuard);
    SUBCASE("an unstarted guard cannot be renewed") {}
    SUBCASE("ordinary non-personal parry cannot be renewed") {
        duel.Send({{.kind = CommandKind::ParryControlledUnit, .unit = Officer}});
        while (duel.world.tick < 8)
            duel.Send({maintain});
    }
    SUBCASE("an extended guard expires on the first missed renewal") {
        duel.Send({Action(PersonalCombatAction::Parry)});
        while (duel.world.tick < 18)
            duel.Send({maintain});
        duel.Send();
        REQUIRE(duel.Status().parry_until == 0);
    }
    SUBCASE("a control switch discards the old guard") {
        duel.Send({Action(PersonalCombatAction::Parry)});
        duel.Send({{.kind = CommandKind::AcquireControl, .unit = Opponent},
                   {.kind = CommandKind::AcquireControl, .unit = Officer}});
    }
    SUBCASE("stasis interrupts an extended guard") {
        duel.Send({Action(PersonalCombatAction::Parry)});
        while (duel.world.tick < 18)
            duel.Send({maintain});
        duel.world.magic_effects.push_back({.spell = SpellKind::BookTimeStasis, .expires_tick = 21,
            .location = duel.Unit(Officer).pose.position, .time_length_m = .5f, .time_width_m = .5f});
        duel.Send();
        CHECK(duel.Unit(Officer).parry_until == 0);
        duel.To(22);
    }
    for (int i = 0; i < 16; ++i) {
        duel.Send({maintain});
        CHECK(duel.Status().parry_until == 0);
    }
    duel.Send({Action(PersonalCombatAction::Parry)});
    CHECK(duel.Status().parry_until == duel.world.tick + 6);
}

TEST_CASE("control.personal_combat_held_guard_survives_snapshot") {
    Duel duel;
    duel.Send({Action(PersonalCombatAction::Parry)});
    const auto short_parry = Restore(Capture(duel.world));
    REQUIRE(short_parry);
    CHECK(StateHash(short_parry.value) == StateHash(duel.world));

    auto maintain = Action(PersonalCombatAction::MaintainGuard);
    maintain.pose.yaw = .25f;
    while (duel.world.tick < 20)
        duel.Send({maintain});
    CHECK(duel.Status().parry_until == 21);
    const auto restored = Restore(Capture(duel.world));
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(duel.world));
    auto corrupted = Capture(duel.world);
    auto *guard = FindUnit(corrupted.state, Officer);
    ++guard->parry_until;
    ++guard->parry_ready_tick;
    CHECK_FALSE(Restore(corrupted));
}

TEST_CASE("control.personal_combat_held_guard_survives_replay") {
    const test::TempDir temporary;
    const auto path = temporary.path / "replay.json";
    const auto scenario = OfficerDuel();
    Duel duel(scenario);
    duel.Send({Action(PersonalCombatAction::Parry)});
    auto maintain = Action(PersonalCombatAction::MaintainGuard);
    maintain.pose.yaw = .25f;
    while (duel.world.tick < 20)
        duel.Send({maintain});
    REQUIRE(io::WriteReplay(path, scenario, 42, duel.history));
    const auto loaded = io::LoadReplay(path);
    REQUIRE(loaded);
    REQUIRE(loaded.value.commands.size() == duel.history.size());
    CHECK(loaded.value.commands.back().command.personal_action == PersonalCombatAction::MaintainGuard);
    CHECK(loaded.value.commands.back().command.pose.yaw == .25f);

    Duel replay(loaded.value.scenario);
    const auto commands = std::span(loaded.value.commands).subspan(1);
    REQUIRE(Step(replay.world, commands, {}, replay.nav));
    replay.To(duel.world.tick);
    CHECK(StateHash(replay.world) == StateHash(duel.world));
}

TEST_CASE("control.personal_combat_held_guard_rejects_non_finite_aim") {
    Duel duel;
    duel.Send({Action(PersonalCombatAction::Parry)});
    auto maintain = Action(PersonalCombatAction::MaintainGuard);
    maintain.pose.yaw = std::numeric_limits<float>::quiet_NaN();
    const auto hash = StateHash(duel.world);
    const CommandEnvelope malformed{duel.world.tick, duel.sequence, maintain};
    CHECK(Step(duel.world, {&malformed, 1}, {}, duel.nav).status == battle::Status::InvalidInput);
    CHECK(StateHash(duel.world) == hash);
}

TEST_CASE("control.personal_combat_guard_cancels_an_older_attack_designation_before_counter") {
    Duel duel;
    duel.Unit(Officer).ready_tick = 100;
    duel.Send({{.kind = CommandKind::AttackControlledUnit, .unit = Officer, .target = Opponent}});
    duel.Unit(Opponent).ready_tick = duel.world.tick;
    duel.Send();
    REQUIRE(duel.world.attacks.size() == 1);
    const Tick due = duel.world.attacks.front().due_tick;
    duel.To(due - 1);
    duel.Send({Action(PersonalCombatAction::Parry)});
    REQUIRE(duel.Status().counter_target == Opponent);
    duel.To(due + 3);
    CHECK(duel.Unit(Opponent).health == 100.f);
}

TEST_CASE("control.personal_combat_dodge_moves_in_four_bounded_steps_with_its_own_cooldown") {
    auto scenario = OfficerDuel({5.f, 0.f, 0.f});
    bool blocked = false;
    SUBCASE("clear ground moves by ninety centimetres") {}
    SUBCASE("a movement barrier clips the distance") {
        scenario.obstacles.push_back({.62f, -.3f, .64f, .3f, true});
        blocked = true;
    }
    SUBCASE("a friendly body clips the distance") {
        PlaceFriendly(scenario, .84f);
        blocked = true;
    }
    SUBCASE("a field boundary clips the distance") {
        scenario.field_bounds = TerrainFieldBounds{10.f, .75f};
        blocked = true;
    }
    const bool field_edge = scenario.field_bounds.has_value();
    Duel duel(scenario);
    auto dodge = Action(PersonalCombatAction::Dodge);
    dodge.velocity = field_edge ? Vec3{0.f, 1000.f, 0.f} : Vec3{1000.f, 0.f, 0.f};
    const auto origin = duel.Unit(Officer).pose.position;
    const auto initial = duel.world.tick;
    duel.Send({dodge, {.kind = CommandKind::FaceControlledUnit, .unit = Officer, .pose = {{}, Pi}}});
    REQUIRE(duel.Event(EventKind::PersonalCombat, PersonalCombatResult::Dodge));
    for (Tick tick = initial + 2; tick <= initial + 4; ++tick) {
        const Vec3 previous = duel.Unit(Officer).pose.position;
        duel.To(tick);
        CHECK(Distance(previous, duel.Unit(Officer).pose.position) <= .22501f);
        CHECK_FALSE(duel.Event(EventKind::PersonalCombat, PersonalCombatResult::Dodge));
    }
    const float distance = Distance(origin, duel.Unit(Officer).pose.position);
    REQUIRE(distance > .2f);
    if (blocked)
        CHECK(distance < .6f);
    else
        CHECK(distance == doctest::Approx(.9f));
    CHECK_FALSE(duel.Status().can_dodge);
    CHECK(duel.Status().can_attack);
    duel.To(initial + 26);
    CHECK(duel.Status().can_dodge);
}

TEST_CASE("control.personal_combat_dodge_obeys_immobilization_before_and_during_motion") {
    auto scenario = OfficerDuel({5.f, 0.f, 0.f});
    scenario.officers.push_back({.id = {2}, .unit = Opponent, .magic_school = MagicSchool::Nature});
    Duel duel(scenario);
    auto dodge = Action(PersonalCombatAction::Dodge);
    dodge.velocity = {1.f, 0.f, 0.f};
    bool started = false;
    SUBCASE("a rooted officer cannot start a dodge") {}
    SUBCASE("an active dodge stops on the first rooted tick") {
        started = true;
        duel.Send({dodge});
        REQUIRE(duel.Event(EventKind::PersonalCombat, PersonalCombatResult::Dodge));
    }
    duel.world.magic_effects.push_back({.caster = Opponent, .target = {1}, .spell = SpellKind::NatureSnare,
        .expires_tick = duel.world.tick + 20, .circle = SpellCircle::Power});
    const auto position = duel.Unit(Officer).pose.position;
    if (started) {
        duel.Send();
    } else {
        CHECK_FALSE(duel.Status().can_dodge);
        duel.Send({dodge});
    }
    CHECK(duel.Unit(Officer).pose.position == position);
    CHECK(duel.Status().dodge_until == 0);
    CHECK_FALSE(duel.Event(EventKind::PersonalCombat, PersonalCombatResult::Dodge));
}

TEST_CASE("control.personal_combat_dodge_does_not_execute_an_older_attack_designation") {
    Duel duel(OfficerDuel({1.7f, 0.f, 0.f}));
    duel.Send({{.kind = CommandKind::AttackControlledUnit, .unit = Officer, .target = Opponent}});
    REQUIRE(duel.world.attacks.empty());
    auto dodge = Action(PersonalCombatAction::Dodge);
    dodge.velocity = {1.f, 0.f, 0.f};
    const Tick start = duel.world.tick;
    duel.Send({dodge});
    REQUIRE(duel.Event(EventKind::PersonalCombat, PersonalCombatResult::Dodge));
    CHECK(duel.world.attacks.empty());
    duel.To(start + 4);
    CHECK(duel.Unit(Opponent).health == 100.f);
    duel.Send({Action(PersonalCombatAction::BeginStrike), Action(PersonalCombatAction::ReleaseStrike)});
    CHECK(duel.Event(EventKind::AttackLaunched, PersonalCombatResult::LightStrike));
}

TEST_CASE("control.personal_combat_bounded_dodge_respects_reduced_mobility_distance") {
    auto scenario = OfficerDuel({5.f, 0.f, 0.f});
    scenario.field_bounds = TerrainFieldBounds{10.f, .75f};
    scenario.officers.push_back({.id = {2}, .unit = Opponent, .magic_school = MagicSchool::Nature});
    Duel duel(scenario);
    auto dodge = Action(PersonalCombatAction::Dodge);
    dodge.velocity = {1.f, 0.f, 0.f};
    duel.Send({dodge});
    REQUIRE(duel.Event(EventKind::PersonalCombat, PersonalCombatResult::Dodge));
    bool outside_inset = true;
    auto circle = SpellCircle::None;
    SUBCASE("rooted near the field edge") { circle = SpellCircle::Power; }
    SUBCASE("slowed near the field edge") {}
    SUBCASE("slowed inside the field") { outside_inset = false; }
    if (outside_inset)
        duel.Unit(Officer).pose.position.y = .61f;
    duel.world.magic_effects.push_back({.caster = Opponent, .target = {1}, .spell = SpellKind::NatureSnare,
        .expires_tick = duel.world.tick + 20, .circle = circle});
    const auto position = duel.Unit(Officer).pose.position;
    duel.Send();
    const float moved = Distance(position, duel.Unit(Officer).pose.position);
    if (circle == SpellCircle::Power)
        CHECK(moved == 0.f);
    else if (outside_inset)
        CHECK(moved <= .11251f);
    else
        CHECK(moved == doctest::Approx(.1125f));
}

TEST_CASE("control.personal_combat_shove_interrupts_one_melee_attack_without_damage") {
    Duel duel;
    duel.Unit(Opponent).ready_tick = duel.world.tick;
    duel.Send();
    REQUIRE(duel.world.attacks.size() == 1);
    const Tick incoming = duel.world.attacks.front().due_tick;
    const Tick start = duel.world.tick;
    auto shove = Action(PersonalCombatAction::Shove);
    shove.target = Opponent;
    duel.Send({shove});
    const auto *event = duel.Event(EventKind::PersonalCombat, PersonalCombatResult::Shove);
    REQUIRE(event);
    CHECK(event->target == Opponent);
    CHECK(duel.Unit(Opponent).health == 100.f);
    CHECK(duel.world.attacks.empty());
    CHECK(InspectPersonalCombat(duel.world, Opponent).stagger_until == duel.world.tick + 7);
    CHECK(duel.Status().can_cry);
    CHECK_FALSE(duel.Status().can_shove);
    duel.To(incoming);
    CHECK(duel.Unit(Officer).health == 100.f);
    duel.To(start + 30);
    CHECK(duel.Status().can_shove);
}

TEST_CASE("control.personal_combat_whiffed_shove_cannot_disrupt_mounted_or_distant_targets") {
    auto scenario = OfficerDuel();
    SUBCASE("out of range") {
        scenario.units[1].pose.position.x = scenario.regiments[1].pose.position.x = 1.4f;
    }
    SUBCASE("mounted target in range") {
        scenario.units[1].troop = UnitTroop::Mounted;
    }
    Duel duel(scenario);
    auto shove = Action(PersonalCombatAction::Shove);
    shove.target = Opponent;
    duel.Send({shove});
    CHECK_FALSE(duel.Event(EventKind::PersonalCombat, PersonalCombatResult::Shove));
    CHECK(InspectPersonalCombat(duel.world, Opponent).stagger_until == 0);
    CHECK_FALSE(duel.Status().can_shove);
}

TEST_CASE("control.personal_combat_battle_cry_amplifies_only_the_officers_strike_and_expires") {
    Duel duel;
    const Tick start = duel.world.tick;
    duel.Send({Action(PersonalCombatAction::BattleCry)});
    REQUIRE(duel.Event(EventKind::PersonalCombat, PersonalCombatResult::BattleCry));
    CHECK(duel.Status().cry_until == start + 80);
    CHECK(duel.Status().cry_ready_tick == start + 240);
    CHECK(duel.Status().can_attack);
    CHECK_FALSE(duel.Status().can_cry);
    duel.Unit(Opponent).ready_tick = duel.world.tick;
    duel.Send({Action(PersonalCombatAction::BeginStrike), Action(PersonalCombatAction::ReleaseStrike)});
    duel.To(start + 3);
    CHECK(duel.Unit(Opponent).health == doctest::Approx(88.f));
    duel.To(start + 10);
    CHECK(duel.Unit(Officer).health == doctest::Approx(90.f));
    duel.Unit(Opponent).ready_tick = 400;
    duel.To(start + 80);
    duel.Send({Action(PersonalCombatAction::BeginStrike), Action(PersonalCombatAction::ReleaseStrike)});
    duel.To(start + 82);
    CHECK(duel.Unit(Opponent).health == doctest::Approx(78.f));
    duel.To(start + 240);
    CHECK(duel.Status().can_cry);
}

TEST_CASE("control.personal_combat_charge_clears_on_cancel_switch_and_death") {
    Duel duel;
    duel.Send({Action(PersonalCombatAction::BeginStrike)});
    REQUIRE(duel.Status().charging);
    bool dead = false;
    SUBCASE("cancel then release is inert") { duel.Send({Action(PersonalCombatAction::CancelStrike)}); }
    SUBCASE("switch and reacquire makes the old release inert") {
        duel.Send({{.kind = CommandKind::AcquireControl, .unit = Opponent},
                   {.kind = CommandKind::AcquireControl, .unit = Officer}});
    }
    SUBCASE("death clears charge and all action timers") {
        dead = true;
        duel.Unit(Officer).health = 5.f;
        duel.Unit(Opponent).ready_tick = duel.world.tick;
        duel.To(duel.world.tick + 11);
        CHECK_FALSE(duel.Unit(Officer).alive);
        CHECK(duel.Unit(Officer).personal_combat == PersonalCombatState{});
    }
    CHECK_FALSE(duel.Status().charging);
    if (!dead) {
        duel.Send({Action(PersonalCombatAction::ReleaseStrike)});
        CHECK(duel.world.attacks.empty());
        CHECK(duel.Status().can_attack);
    }
}

TEST_CASE("control.personal_combat_excludes_ranged_mounted_and_uncommissioned_control") {
    auto scenario = OfficerDuel();
    SUBCASE("controlled archer") { scenario.units[0].archer = true; }
    SUBCASE("controlled cavalry") { scenario.units[0].troop = UnitTroop::Mounted; }
    SUBCASE("controlled soldier without officer record") { scenario.officers.clear(); }
    Duel duel(scenario);
    CHECK_FALSE(duel.Status().eligible);
    duel.Send({Action(PersonalCombatAction::BeginStrike)});
    CHECK(std::ranges::any_of(duel.world.events, [](const BattleEvent &e) { return e.kind == EventKind::CommandRejected; }));
    CHECK(duel.Unit(Officer).personal_combat == PersonalCombatState{});
}

TEST_CASE("control.personal_combat_snapshot_roundtrips_charge_windup_hit_and_recovery") {
    const test::TempDir temporary;
    const auto path = temporary.path / "state.json";
    Duel duel;
    duel.Send({Action(PersonalCombatAction::BattleCry), Action(PersonalCombatAction::BeginStrike)});
    const auto copy = [&] {
        REQUIRE(io::SaveSnapshot(path, Capture(duel.world)));
        const auto loaded = io::LoadSnapshot(path);
        REQUIRE(loaded);
        auto restored = Restore(loaded.value);
        REQUIRE(restored);
        CHECK(StateHash(restored.value) == StateHash(duel.world));
        return std::move(restored.value);
    };
    const Tick press = duel.Status().charge_started_tick;
    duel.world = copy();
    duel.To(press + 7);
    duel.Send({Action(PersonalCombatAction::ReleaseStrike, PersonalCombatSide::Right)});
    const auto *launch = duel.Event(EventKind::AttackLaunched, PersonalCombatResult::HeavyStrike);
    REQUIRE(launch);
    const Tick due = launch->due_tick;
    auto restored = copy();
    while (duel.world.tick < due) {
        duel.Send();
        REQUIRE(Step(restored, {}, {}, duel.nav));
        CHECK(StateHash(restored) == StateHash(duel.world));
    }
    CHECK(duel.Unit(Opponent).health == doctest::Approx(80.8f));
    auto hit = copy();
    CHECK(std::ranges::any_of(hit.events, [](const auto &event) {
        return event.kind == EventKind::Hit && event.personal_result == PersonalCombatResult::HeavyStrike &&
            event.personal_side == PersonalCombatSide::Right;
    }));
    CHECK_FALSE(InspectPersonalCombat(restored, Officer).can_attack);
    CHECK(duel.Status().strike_ready_tick == press + 30);
}

TEST_CASE("control.personal_combat_magic_casualty_cancels_pending_strike_before_capture") {
    auto scenario = OfficerDuel();
    scenario.rules.automatic_magic = true;
    scenario.officers.push_back({.id = {2}, .unit = Opponent, .magic_school = MagicSchool::Fire});
    scenario.units[0].d20.emplace();
    scenario.units[0].d20->magic_resistance = 0;
    Duel duel(scenario);
    constexpr Tick cast_due = 10;
    duel.world.magic_casts.push_back({.caster = Opponent, .target = {1}, .spell = SpellKind::FireBolt,
        .due_tick = cast_due, .ready_tick = cast_due + MagicRecoveryTicks, .automatic = true});
    duel.Send({Action(PersonalCombatAction::BeginStrike)});
    duel.To(8);
    duel.Send({Action(PersonalCombatAction::ReleaseStrike)});
    REQUIRE(duel.world.attacks.size() == 1);
    REQUIRE(duel.world.attacks.front().personal_result == PersonalCombatResult::HeavyStrike);
    REQUIRE(duel.world.attacks.front().due_tick > duel.world.tick + 1);
    REQUIRE(Restore(Capture(duel.world)));
    duel.Send();
    REQUIRE_FALSE(duel.Unit(Officer).alive);
    CHECK_FALSE(duel.world.controlled);
    CHECK(duel.world.attacks.empty());
    const auto restored = Restore(Capture(duel.world));
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(duel.world));
}

TEST_CASE("control.personal_combat_replay_preserves_intent_and_rejects_malformed_inputs") {
    const test::TempDir temporary;
    const auto path = temporary.path / "replay.json";
    const auto scenario = OfficerDuel();
    Duel duel(scenario);
    duel.Send({Action(PersonalCombatAction::BeginStrike), Action(PersonalCombatAction::ReleaseStrike, PersonalCombatSide::Left)});
    REQUIRE(io::WriteReplay(path, scenario, 42, duel.history));
    const auto loaded = io::LoadReplay(path);
    REQUIRE(loaded);
    REQUIRE(loaded.value.commands.size() == 3);
    CHECK(loaded.value.commands.back().command.personal_action == PersonalCombatAction::ReleaseStrike);
    CHECK(loaded.value.commands.back().command.personal_side == PersonalCombatSide::Left);

    Duel replay(loaded.value.scenario);
    const auto commands = std::span(loaded.value.commands).subspan(1);
    REQUIRE(Step(replay.world, commands, {}, replay.nav));
    CHECK(StateHash(replay.world) == StateHash(duel.world));

    auto invalid = Action(PersonalCombatAction::Dodge);
    SUBCASE("zero dodge vector") {}
    SUBCASE("vertical dodge vector") { invalid.velocity = {1.f, 0.f, .1f}; }
    SUBCASE("unknown action enum") { invalid.personal_action = PersonalCombatAction(255); }
    SUBCASE("unknown direction enum") {
        invalid.personal_action = PersonalCombatAction::ReleaseStrike;
        invalid.personal_side = PersonalCombatSide(255);
    }
    const auto hash = StateHash(duel.world);
    const CommandEnvelope malformed{duel.world.tick, duel.sequence, invalid};
    CHECK(Step(duel.world, {&malformed, 1}, {}, duel.nav).status == battle::Status::InvalidInput);
    CHECK(StateHash(duel.world) == hash);
    std::ifstream input(path);
    auto json = nlohmann::json::parse(input);
    input.close();
    json["commands"][2]["command"]["personal_action"] = 2.5;
    test::Write(path, json.dump());
    CHECK_FALSE(io::LoadReplay(path));
}

TEST_CASE("heroism.sengoku_only_a_landed_reply_after_a_perfect_parry_restores_cohesion") {
    for (Tick offset : {1u, 3u}) {
        auto scenario = OfficerDuel();
        scenario.rules.hero_era = HeroEra::Sengoku;
        Duel duel(scenario);
        duel.Unit(Opponent).ready_tick = duel.world.tick;
        duel.Send();
        REQUIRE_FALSE(duel.world.attacks.empty());
        auto due = duel.world.attacks.front().due_tick;
        duel.To(due - offset);
        duel.Send({Action(PersonalCombatAction::Parry)});
        duel.To(due);
        REQUIRE(duel.Status().counter_target);
        duel.world.regiments.front().cohesion = .5f;
        duel.Send({Action(PersonalCombatAction::BeginStrike), Action(PersonalCombatAction::ReleaseStrike)});
        REQUIRE(duel.Event(EventKind::Hit, PersonalCombatResult::CounterStrike));
        CHECK((duel.world.regiments.front().cohesion > .5f) == (offset == 1));
    }
}
