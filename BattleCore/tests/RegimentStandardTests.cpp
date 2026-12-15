#include "ReplayIo.h"
#include "TestSupport.h"
#include "battle/Control.h"
#include "battle/MarchMission.h"
#include "battle/OfficerOrders.h"
#include "battle/Officers.h"
#include "battle/RegimentStandards.h"
#include "battle/Snapshot.h"
#include "../src/MagicRules.h"
#include "../src/RegimentDiscipline.h"
#include "doctest.h"

using namespace battle;

namespace {
constexpr UnitId Captain{1}, Bearer{2}, Rescuer{3}, Enemy{9};
constexpr RegimentId Owner{1};
constexpr auto PickUp = CommandKind::PickUpStandard;
constexpr auto Dropped = EventKind::StandardDropped;
constexpr auto Captured = EventKind::StandardCaptured;
constexpr auto Recovered = EventKind::StandardRecovered;

Scenario StandardScenario(bool tactics = true, bool time_mage = false, bool fortress = false) {
    auto scenario = test::Duel(8);
    scenario.rules.regiment_tactics = tactics;
    scenario.rules.local_player_signals = true;
    scenario.officers = {{{1}, Captain, 2, .8f, .8f, .8f, 18.f},
                         {{2}, Bearer, 3, .7f, .7f, .7f, 18.f}};
    for (auto &regiment : scenario.regiments)
        regiment.formation.spacing_m = .8f;
    if (time_mage) {
        scenario.officers.front().magic_school = MagicSchool::Time;
        scenario.officers.front().time_mana_crystals = 30;
    }
    if (fortress) {
        const MarchFortress fort{{14.f, 0.f, 0.f}, 8.f, 8.f, .8f, 4.8f};
        scenario.fortress = fort;
        const auto walls = MarchFortressWalls(fort);
        scenario.obstacles.assign(walls.begin(), walls.end());
    }
    for (auto &unit : scenario.units) {
        unit.health = 100.f;
        unit.speed = .001f;
        unit.weapon.damage = 0.f;
    }
    return scenario;
}

struct StandardBattle {
    explicit StandardBattle(bool tactics = true, uint64_t seed = 41, bool time_mage = false,
                            bool fortress = false)
        : StandardBattle(StandardScenario(tactics, time_mage, fortress), seed) {}

    explicit StandardBattle(const Scenario &scenario, uint64_t seed = 41) {
        auto result = CreateWorld(scenario, seed);
        REQUIRE(result);
        world = std::move(result.value);
        REQUIRE(AcquireControl(world, Captain) == Status::Ok);
        fall_point = regiment().pose.position;
        fall_point.y += 9.f;
        unit(Bearer).pose.position = fall_point;
    }

    void step() {
        REQUIRE(Step(world, {}, {}, navigation));
    }
    void to(Tick tick) {
        while (world.tick < tick)
            step();
    }
    Status send(Command command) {
        const CommandEnvelope packet{world.tick, sequence++, command};
        return Step(world, std::span{&packet, 1}, {}, navigation).status;
    }
    void pickup(UnitId actor, UnitId target = Bearer) {
        REQUIRE(send({.kind = PickUp, .unit = actor, .target = target}) == Status::Ok);
    }
    void kill(UnitId id) {
        ApplyMagicLethalHit(world, id == Enemy ? Captain : Enemy, unit(id));
        REQUIRE_FALSE(unit(id).alive);
    }
    void move(UnitId id, Vec3 point) {
        if (world.controlled == id) {
            REQUIRE(SetExternalPose(world, id, {point, unit(id).pose.yaw}, world.tick) == Status::Ok);
        } else {
            unit(id).pose.position = point;
        }
    }
    const BattleEvent *event(EventKind kind) const {
        const auto it = std::ranges::find(world.events, kind, &BattleEvent::kind);
        return it == world.events.end() ? nullptr : &*it;
    }
    UnitState &unit(UnitId id) { return *FindUnit(world, id); }
    RegimentState &regiment() { return *FindRegiment(world, Owner); }

    FlatNavigationService navigation;
    World world;
    Vec3 fall_point;
    uint64_t sequence{1};
};
} // namespace

TEST_CASE("standards.fall_uses_the_bearers_actual_pose") {
    StandardBattle battle;
    CHECK(GetStaffEffects(battle.world, battle.regiment()).standard == doctest::Approx(.7f));
    battle.kill(Bearer);
    const auto *event = battle.event(Dropped);
    REQUIRE(event);
    CHECK(event->source == Bearer);
    CHECK(event->target == Bearer);
    CHECK(event->regiment == Owner);
    REQUIRE(event->aim_point);
    CHECK(*event->aim_point == battle.fall_point);
    CHECK(GetStaffEffects(battle.world, battle.regiment()).standard == 0.f);
}

TEST_CASE("standards.possessed_figure_has_time_and_must_pick_up_explicitly") {
    StandardBattle battle;
    battle.kill(Bearer);
    battle.move(Captain, battle.fall_point);
    battle.move(Rescuer, battle.fall_point);
    battle.pickup(Captain);
    CHECK(battle.event(EventKind::CommandRejected));
    CHECK_FALSE(NearbyStandardPickup(battle.world, Captain));
    battle.to(18);
    CHECK(GetStaffEffects(battle.world, battle.regiment()).standard == 0.f);
    CHECK(NearbyStandardPickup(battle.world, Captain) == Bearer);
    battle.pickup(Captain);
    REQUIRE(battle.event(Recovered));
    CHECK(battle.event(Recovered)->source == Captain);
    CHECK(AssessLocalSignal(battle.world, Captain, Owner).standard_bearer == Captain);
    CHECK(GetStaffEffects(battle.world, battle.regiment()).standard == doctest::Approx(.7f));
    REQUIRE(battle.send({.kind = CommandKind::OfficerOrder, .regiment = Owner, .unit = Captain,
                         .officer_order = OfficerOrderAction::RallyToStandard}) == Status::Ok);
    CHECK(battle.event(EventKind::OfficerOrder));
    CHECK(battle.regiment().officer_order.standard == Captain);
    CHECK(Restore(Capture(battle.world)));
}

TEST_CASE("standards.ai_recovers_when_no_possessed_figure_is_in_reach") {
    StandardBattle battle;
    battle.kill(Bearer);
    battle.move(Rescuer, battle.fall_point);
    battle.to(7);
    REQUIRE(battle.event(Recovered));
    CHECK(battle.event(Recovered)->source == Rescuer);
    CHECK(GetStaffEffects(battle.world, battle.regiment()).standard == doctest::Approx(.7f));
}

TEST_CASE("standards.possessed_figure_never_picks_up_automatically") {
    StandardBattle battle;
    battle.kill(Bearer);
    battle.move(Captain, battle.fall_point);
    battle.to(40);
    CHECK(GetStaffEffects(battle.world, battle.regiment()).standard == 0.f);
    battle.pickup(Captain);
    CHECK(battle.event(Recovered));
}

TEST_CASE("standards.authority_rejects_stale_far_airborne_and_forged_pickups") {
    StandardBattle battle;
    battle.move(Captain, battle.fall_point);
    battle.pickup(Captain);
    CHECK(battle.event(EventKind::CommandRejected));
    battle.kill(Bearer);
    battle.to(7);
    battle.move(Captain, battle.fall_point + Vec3{0.f, 4.f, 0.f});
    battle.pickup(Captain);
    CHECK(battle.event(EventKind::CommandRejected));
    // An authoritative player command from a different figure cannot claim it.
    battle.pickup(Rescuer);
    CHECK(battle.event(EventKind::CommandRejected));
    battle.unit(Captain).pose.position = battle.fall_point + Vec3{0.f, 0.f, 3.f};
    battle.pickup(Captain);
    CHECK(battle.event(EventKind::CommandRejected));
    battle.move(Captain, battle.fall_point);
    battle.pickup(Captain, Enemy);
    CHECK(battle.event(EventKind::CommandRejected));
    battle.pickup(Captain);
    CHECK(battle.event(Recovered));
}

TEST_CASE("standards.enemy_trophy_drops_and_same_side_reclaim_avoids_a_new_capture") {
    StandardBattle battle;
    battle.kill(Bearer);
    battle.move(Enemy, battle.fall_point);
    battle.to(7);
    REQUIRE(battle.event(Captured));
    CHECK(battle.event(Captured)->source == Enemy);
    CHECK(GetStaffEffects(battle.world, battle.regiment()).standard == 0.f);
    const UnitId next_enemy{Enemy.value + 1};
    battle.kill(Enemy);
    REQUIRE(battle.event(Dropped));
    CHECK(battle.event(Dropped)->source == Enemy);
    CHECK(battle.event(Dropped)->target == Bearer);
    battle.move(next_enemy, battle.fall_point);
    for (unsigned i = 0; i < 10; ++i) {
        battle.step();
        CHECK_FALSE(battle.event(Captured));
    }
    battle.kill(next_enemy);
    CHECK(battle.event(Dropped));
    battle.move(Rescuer, battle.fall_point);
    battle.to(battle.world.tick + 7);
    REQUIRE(battle.event(Recovered));
    CHECK(battle.event(Recovered)->source == Rescuer);
}

TEST_CASE("standards.enemy_capture_causes_a_discipline_test_in_both_rule_sets") {
    for (bool tactics : {false, true}) {
        StandardBattle battle(tactics, 1);
        battle.kill(Bearer);
        CHECK_FALSE(battle.regiment().panic);
        battle.move(Captain, battle.fall_point + Vec3{0.f, 40.f, 0.f});
        battle.move(Enemy, battle.fall_point);
        battle.to(7);
        REQUIRE(battle.event(Captured));
        CHECK(battle.regiment().panic);
        CHECK(std::ranges::any_of(battle.world.events, [](const auto &event) {
            return event.kind == EventKind::OrderChanged && event.regiment == Owner &&
                event.reason == "panic: lost the regimental standard to the enemy";
        }));
    }
}

TEST_CASE("standards.snapshot_round_trips_trophy_state_and_queued_pickup") {
    StandardBattle battle;
    battle.kill(Bearer);
    battle.move(Enemy, battle.fall_point);
    battle.to(7);
    const auto flags = RegimentStandards(battle.world);
    REQUIRE(flags.size() == 1);
    CHECK(flags.front().original_bearer == Bearer);
    CHECK(flags.front().carrier == Enemy);
    CHECK(flags.front().owner == Owner);
    CHECK(flags.front().owner_team == 0);
    CHECK(flags.front().capturing_team == 1);
    test::TempDir temporary;
    const auto path = temporary.path / "trophy.json";
    REQUIRE(io::SaveSnapshot(path, Capture(battle.world)));
    const auto trophy = io::LoadSnapshot(path);
    REQUIRE(trophy);
    CHECK(StateHash(trophy.value.state) == StateHash(battle.world));
    auto tampered = trophy.value;
    tampered.state.regiment_standards.front().capturing_team = 0;
    CHECK_FALSE(Restore(tampered));
    CHECK(StateHash(tampered.state) != StateHash(trophy.value.state));

    battle.kill(Enemy);
    battle.move(Captain, battle.fall_point);
    const CommandEnvelope pending{battle.world.tick + 7, battle.sequence++,
                                  {.kind = PickUp, .unit = Captain, .target = Bearer}};
    REQUIRE(Step(battle.world, std::span{&pending, 1}, {}, battle.navigation));
    REQUIRE(io::SaveSnapshot(path, Capture(battle.world)));
    const auto dropped = io::LoadSnapshot(path);
    REQUIRE(dropped);
    auto continued = dropped.value.state;
    battle.to(pending.tick + 1);
    while (continued.tick <= pending.tick)
        REQUIRE(Step(continued, {}, {}, battle.navigation));
    CHECK(StateHash(continued) == StateHash(battle.world));
    REQUIRE(RegimentStandards(continued).size() == 1);
    CHECK(RegimentStandards(continued).front().carrier == Captain);
    CHECK_FALSE(RegimentStandards(continued).front().capturing_team);
}

TEST_CASE("standards.time_return_does_not_duplicate_a_recovered_standard") {
    StandardBattle battle(true, 101, true);
    battle.kill(Bearer);
    battle.move(Rescuer, battle.fall_point);
    battle.to(7);
    REQUIRE(battle.event(Recovered));
    REQUIRE(battle.send({.kind = CommandKind::CastSpell, .unit = Captain, .target = Bearer,
                         .spell = SpellKind::BookTimeReturn}) == Status::Ok);
    battle.to(27);
    REQUIRE(battle.unit(Bearer).alive);
    REQUIRE(RegimentStandards(battle.world).size() == 1);
    CHECK(RegimentStandards(battle.world).front().carrier == Rescuer);
    battle.kill(Bearer);
    CHECK_FALSE(battle.event(Dropped));
    CHECK(RegimentStandards(battle.world).front().carrier == Rescuer);
}

TEST_CASE("standards.wall_standard_can_only_be_reached_from_the_same_deck") {
    StandardBattle battle(true, 41, false, true);
    battle.fall_point = {6.f, -4.f, 4.8f};
    REQUIRE(ReleaseControl(battle.world, Captain) == Status::Ok);
    REQUIRE(AcquireControl(battle.world, Bearer) == Status::Ok);
    battle.move(Bearer, battle.fall_point + Vec3{0.f, 0.f, 1.2f});
    battle.kill(Bearer);
    REQUIRE(battle.event(Dropped));
    CHECK(battle.event(Dropped)->aim_point == battle.fall_point);
    REQUIRE(AcquireControl(battle.world, Captain) == Status::Ok);
    battle.move(Captain, {5.f, -4.f, 0.f});
    battle.to(7);
    CHECK_FALSE(NearbyStandardPickup(battle.world, Captain));
    battle.pickup(Captain);
    CHECK(battle.event(EventKind::CommandRejected));
    battle.move(Captain, {6.f, -4.8f, 4.8f});
    CHECK(NearbyStandardPickup(battle.world, Captain) == Bearer);
    battle.pickup(Captain);
    CHECK(battle.event(Recovered));
}

TEST_CASE("standards.unsupported_external_pose_cannot_create_or_reach_a_floating_standard") {
    for (const float ground : {0.f, 2.25f}) {
        auto scenario = StandardScenario();
        for (auto &regiment : scenario.regiments)
            regiment.pose.position.z = ground;
        for (auto &unit : scenario.units)
            unit.pose.position.z = ground;
        StandardBattle battle(scenario);
        const auto floating = battle.fall_point + Vec3{0.f, 0.f, 3.f};
        REQUIRE(ReleaseControl(battle.world, Captain) == Status::Ok);
        REQUIRE(AcquireControl(battle.world, Bearer) == Status::Ok);
        battle.move(Bearer, floating);
        battle.kill(Bearer);
        REQUIRE(battle.event(Dropped));
        CHECK(battle.event(Dropped)->aim_point == battle.fall_point);
        REQUIRE(AcquireControl(battle.world, Captain) == Status::Ok);
        battle.move(Captain, floating);
        battle.to(7);
        CHECK_FALSE(NearbyStandardPickup(battle.world, Captain));
        battle.pickup(Captain);
        CHECK(battle.event(EventKind::CommandRejected));
        battle.move(Captain, battle.fall_point);
        battle.pickup(Captain);
        CHECK(battle.event(Recovered));
    }
}

TEST_CASE("standards.native_jump_drops_to_the_scenario_base_plane") {
    auto scenario = StandardScenario();
    for (auto &regiment : scenario.regiments)
        regiment.pose.position.z = 2.25f;
    for (auto &unit : scenario.units)
        unit.pose.position.z = 2.25f;
    StandardBattle battle(scenario);
    REQUIRE(ReleaseControl(battle.world, Captain) == Status::Ok);
    REQUIRE(AcquireControl(battle.world, Bearer) == Status::Ok);
    REQUIRE(battle.send({.kind = CommandKind::JumpControlledUnit, .unit = Bearer}) == Status::Ok);
    battle.to(6);
    REQUIRE(battle.unit(Bearer).pose.position.z > 2.25f);
    battle.kill(Bearer);
    REQUIRE(battle.event(Dropped));
    CHECK(battle.event(Dropped)->aim_point == battle.fall_point);
}

TEST_CASE("standards.a_nearby_sampled_figure_must_stand_on_its_supported_level") {
    StandardBattle battle;
    battle.kill(Bearer);
    battle.move(Captain, battle.fall_point + Vec3{0.f, 0.f, .3f});
    battle.to(7);
    CHECK_FALSE(NearbyStandardPickup(battle.world, Captain));
    battle.pickup(Captain);
    CHECK(battle.event(EventKind::CommandRejected));
    battle.move(Captain, battle.fall_point);
    battle.pickup(Captain);
    CHECK(battle.event(Recovered));
}

TEST_CASE("standards.recovery_preserves_support_assignment_and_commander_identity") {
    auto scenario = StandardScenario();
    auto &hierarchy = scenario.command_setup.emplace().hierarchy;
    hierarchy.nodes = {{.id = {1}, .level = command::Level::Group, .children = {{2}}},
                       {.id = {2}, .parent = {1}, .level = command::Level::Regiment,
                        .commander = {1}, .regiment = Owner}};
    hierarchy.officers = {{.officer = {1}}};
    hierarchy.support = {{{2}, {2}, command::SupportDuty::StandardBearer}};
    StandardBattle battle(scenario);
    CHECK(GetStaffEffects(battle.world, battle.regiment()).standard == doctest::Approx(.7f));
    battle.kill(Bearer);
    battle.move(Rescuer, battle.fall_point);
    battle.to(7);
    REQUIRE(battle.event(Recovered));
    CHECK(GetStaffEffects(battle.world, battle.regiment()).standard == doctest::Approx(.7f));
    CHECK(Commander(battle.world, Owner) == OfficerId{1});
    CHECK(battle.world.command_state->hierarchy.support == hierarchy.support);
}

TEST_CASE("standards.routed_carrier_leaves_the_standard_where_it_exited") {
    StandardBattle battle;
    battle.kill(Bearer);
    battle.move(Rescuer, battle.fall_point);
    battle.to(7);
    REQUIRE(battle.event(Recovered));
    auto &regiment = battle.regiment();
    const Vec3 exit{-20.f, 0.f, 0.f};
    battle.world.scenario.field_bounds = TerrainFieldBounds{20.f, 20.f};
    regiment.pose.position = exit;
    regiment.panic = true;
    battle.move(Rescuer, exit + Vec3{1.f, 1.f, 0.f});
    battle.world.events.clear();
    UpdateRegimentDiscipline(battle.world);
    CHECK_FALSE(battle.unit(Rescuer).alive);
    REQUIRE(battle.event(Dropped));
    CHECK(battle.event(Dropped)->source == Rescuer);
    CHECK(battle.event(Dropped)->aim_point == Vec3{-19.f, 1.f, 0.f});
    CHECK_FALSE(RegimentStandards(battle.world).front().carrier);
}

TEST_CASE("standards.a_figure_cannot_carry_two_standards") {
    auto scenario = StandardScenario();
    constexpr UnitId other_bearer{4};
    scenario.officers.push_back({{4}, other_bearer, 3});
    StandardBattle battle(scenario);
    battle.move(other_bearer, battle.fall_point);
    battle.kill(Bearer);
    battle.kill(other_bearer);
    battle.move(Captain, battle.fall_point);
    battle.to(7);
    battle.pickup(Captain);
    REQUIRE(battle.event(Recovered));
    CHECK_FALSE(NearbyStandardPickup(battle.world, Captain));
    battle.pickup(Captain, other_bearer);
    CHECK(battle.event(EventKind::CommandRejected));
    REQUIRE(RegimentStandards(battle.world).size() == 2);
    CHECK_FALSE(RegimentStandards(battle.world).back().carrier);
}

TEST_CASE("standards.no_loss_preserves_the_existing_state_hash") {
    auto scenario = test::Duel(8);
    scenario.rules.regiment_tactics = scenario.rules.local_player_signals = true;
    scenario.officers = {{{1}, Captain, 2, .8f, .8f, .8f, 18.f},
                         {{2}, Bearer, 3, .7f, .7f, .7f, 18.f}};
    auto created = CreateWorld(scenario, 41);
    REQUIRE(created);
    auto &world = created.value;
    for (int i = 0; i < 20; ++i)
        REQUIRE(Step(world, {}, {}, FlatNavigationService{}));
    REQUIRE(FindUnit(world, Bearer)->alive);
    CHECK(RegimentStandards(world).empty());
    // Recorded against the unchanged BattleCore at 7c53bc5.
    CHECK(StateHash(world) == 5512599880172727524ull);
}

TEST_CASE("heroism.hold_requires_continuous_presence_at_a_friendly_loss") {
    for (unsigned interruption : {0u, 1u, 2u, 3u, 4u, 5u}) {
        auto scenario = StandardScenario(false);
        scenario.rules.hero_era = HeroEra::Ancient;
        StandardBattle battle(scenario);
        battle.move(Captain, battle.fall_point);
        battle.kill(Bearer);
        battle.regiment().cohesion = .5f;
        battle.to(30);
        REQUIRE_FALSE(battle.event(EventKind::HeroicDeed));
        if (interruption == 1)
            battle.move(Captain, battle.fall_point + Vec3{5.f, 0.f, 0.f});
        if (interruption == 2) {
            REQUIRE(AcquireControl(battle.world, Rescuer) == Status::Ok);
            REQUIRE(AcquireControl(battle.world, Captain) == Status::Ok);
        }
        if (interruption == 3)
            battle.regiment().panic = true;
        if (interruption == 4)
            battle.kill(Captain);
        if (interruption == 5)
            battle.regiment().pose.position.y -= 20.f;
        battle.step();
        if (interruption == 5)
            battle.regiment().pose.position.y += 20.f;
        if (interruption == 1)
            battle.move(Captain, battle.fall_point);
        battle.to(61);
        CHECK((battle.regiment().cohesion > .5f) == !interruption);
        if (!interruption) {
            REQUIRE(battle.event(EventKind::HeroicDeed));
            CHECK(battle.event(EventKind::HeroicDeed)->deed == HeroicDeed::StandardHeld);
        }
    }
}

TEST_CASE("heroism.manual_trophy_echo_does_not_run_discipline_twice") {
    auto scenario = StandardScenario();
    scenario.rules.hero_era = HeroEra::HighMedieval;
    StandardBattle battle(scenario);
    REQUIRE(AcquireControl(battle.world, Enemy) == Status::Ok);
    battle.move(Enemy, battle.fall_point);
    battle.kill(Bearer);
    battle.to(7);
    battle.pickup(Enemy);
    REQUIRE(battle.event(Captured));
    REQUIRE(battle.event(EventKind::HeroicDeed));
    CHECK(battle.event(EventKind::HeroicDeed)->deed == HeroicDeed::StandardCaptured);
    CHECK(std::ranges::count(battle.world.events, Captured, &BattleEvent::kind) == 1);
}
