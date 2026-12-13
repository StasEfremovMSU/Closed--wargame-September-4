#include "TestSupport.h"
#include "JsonBindings.h"
#include "battle/Control.h"
#include "battle/Combat.h"
#include "battle/Magic.h"
#include "../src/MagicRules.h"
#include "doctest.h"

using namespace battle;

namespace {
TEST_CASE("combat.magic_time_book_registers_eight_cards") {
    const auto school = MagicSchool::Time;
    const auto spells = SpellsForSchool(school);
    REQUIRE(spells.size() == 8);
    const int costs[]{1, 6, 5, 5, 1, 5, 8, 3};
    const int ranges[]{100000, 180, 120, 90, 120, 120, 100000, 90};
    for (size_t i = 0; i < spells.size(); ++i) {
        const auto *spec = FindSpellSpec(spells[i]);
        REQUIRE(spec);
        CHECK(spec->mana_cost == costs[i]);
        CHECK(spec->range_m == ranges[i]);
    }
}
}

namespace {
Scenario TimeDuel(uint8_t crystals = 30, TimeRing ring = TimeRing::None) {
    auto scenario = test::Duel(2);
    scenario.rules.magic_cycle_seconds = 3;
    UnitSpec mage;
    mage.id = {5};
    mage.independent_team = 0;
    mage.pose.position = {-24.f, 0.f, 0.f};
    scenario.units.push_back(mage);
    OfficerSpec officer{{5}, {5}, 1};
    officer.magic_school = MagicSchool::Time;
    officer.time_mana_crystals = crystals;
    officer.time_ring = ring;
    scenario.officers.push_back(officer);
    return scenario;
}

Command TimeCast(SpellKind spell, RegimentId regiment = {}, UnitId target = {}) {
    Command command;
    command.kind = CommandKind::CastSpell;
    command.unit = {5};
    command.spell = spell;
    command.regiment = regiment;
    command.target = target;
    return command;
}

void Advance(World &world, int ticks) {
    FlatNavigationService nav;
    for (int i = 0; i < ticks; ++i)
        REQUIRE(Step(world, {}, {}, nav));
}

void Cast(World &world, const Command &command, int ticks = 20) {
    const CommandEnvelope input{world.tick, world.tick + 1, command};
    FlatNavigationService nav;
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    Advance(world, ticks - 1);
}
}

TEST_CASE("combat.magic_time_crystals_are_finite") {
    auto built = CreateWorld(TimeDuel(3), 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    CHECK(AvailableMana(world, {5}) == 3);
    CHECK(PreviewSpellCast(world, {5}, SpellKind::BookTimeSlow).mana_cap == 3);
    Cast(world, TimeCast(SpellKind::BookTimeCorridor, {1}), 1);
    CHECK(AvailableMana(world, {5}) == 0);
    Advance(world, 180);
    CHECK(AvailableMana(world, {5}) == 0);
    CHECK_FALSE(CreateWorld(TimeDuel(31), 101));
    auto empty = CreateWorld(TimeDuel(0), 101);
    REQUIRE(empty);
    CHECK(AvailableMana(empty.value, {5}) == 0);
}

TEST_CASE("combat.magic_time_rings_allow_only_one_kind_of_boost") {
    auto power = CreateWorld(TimeDuel(10, TimeRing::Power), 101);
    auto range = CreateWorld(TimeDuel(10, TimeRing::Range), 101);
    auto area = CreateWorld(TimeDuel(10, TimeRing::Area), 101);
    REQUIRE(power);
    REQUIRE(range);
    REQUIRE(area);
    const auto force = PreviewSpellCast(power.value, {5}, SpellKind::BookTimeSlow, SpellBoost::Power, 4);
    CHECK(force.boost_valid);
    CHECK(force.mana_cost == 5);
    CHECK(force.power == 4);
    CHECK_FALSE(PreviewSpellCast(power.value, {5}, SpellKind::BookTimeSlow, SpellBoost::Power, 3).boost_valid);
    const auto reach = PreviewSpellCast(range.value, {5}, SpellKind::BookTimeSlow, SpellBoost::Range, 2);
    CHECK(reach.boost_valid);
    CHECK(reach.mana_cost == 3);
    CHECK(reach.range_m == 180.f);
    CHECK_FALSE(PreviewSpellCast(range.value, {5}, SpellKind::BookTimeSlow, SpellBoost::Power, 2, 1).boost_valid);
    const auto width = PreviewSpellCast(area.value, {5}, SpellKind::BookTimeStasis, SpellBoost::AreaWidth, 2);
    CHECK(width.boost_valid);
    CHECK(width.mana_cost == 7);
    CHECK(width.area_width_m == 10.f);
    CHECK(width.area_length_m == 12.f);
    CHECK_FALSE(PreviewSpellCast(area.value, {5}, SpellKind::BookTimeSlow, SpellBoost::AreaLength, 1).boost_valid);
    const nlohmann::json saved = area.value.scenario.officers.front();
    CHECK(saved.get<OfficerSpec>() == area.value.scenario.officers.front());
}

TEST_CASE("combat.magic_time_range_validates_beyond_the_old_limit") {
    auto built = CreateWorld(TimeDuel(), 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    auto stasis = TimeCast(SpellKind::BookTimeStasis);
    stasis.pose.position = {17.f, 0.f, 0.f}; // 41 m, just beyond the old range.
    CHECK(CanTargetSpell(world, stasis));
    stasis.pose.position.x = 96.01f;
    CHECK_FALSE(CanTargetSpell(world, stasis));
    stasis.pose.position.x = 96.f;
    REQUIRE(CanTargetSpell(world, stasis));
    Cast(world, stasis);
    CHECK(std::ranges::any_of(world.magic_effects, [](const auto &effect) {
        return effect.spell == SpellKind::BookTimeStasis;
    }));
}

TEST_CASE("combat.magic_time_rift_interrupts_a_pending_spell_once") {
    auto scenario = TimeDuel();
    scenario.officers.push_back({{3}, {3}, 1});
    scenario.officers.back().magic_school = MagicSchool::Fire;
    auto built = CreateWorld(scenario, 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {3}) == Status::Ok);
    Command flame;
    flame.kind = CommandKind::CastSpell;
    flame.unit = {3};
    flame.spell = SpellKind::FireBolt;
    flame.regiment = {1};
    FindUnit(world, {1})->pose.position.x = -16.f;
    FindUnit(world, {2})->pose.position.x = -16.f;
    FindRegiment(world, {1})->pose.position.x = -16.f;
    REQUIRE(StartMagicCast(world, flame) == Status::Ok);
    // Let the hostile cast continue after possession returns to the player sorceress.
    world.scenario.rules.automatic_magic = true;
    world.magic_casts.front().automatic = true;
    REQUIRE(ReleaseControl(world, {3}) == Status::Ok);
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    const auto rift = TimeCast(SpellKind::BookTimeRift, {}, {3});
    REQUIRE(CanTargetSpell(world, rift));
    REQUIRE(StartMagicCast(world, rift) == Status::Ok);
    CHECK_FALSE(CanTargetSpell(world, rift));
    CHECK(AvailableMana(world, {5}) == 29);
    Advance(world, 20);
    const auto *victim = FindUnit(world, {1});
    REQUIRE(victim);
    CHECK(victim->alive);
    CHECK_FALSE(world.magic_casts.front().last_succeeded);
}

TEST_CASE("combat.magic_time_stasis_protects_contents_and_blocks_crossing_shots") {
    auto built = CreateWorld(TimeDuel(30, TimeRing::Area), 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    auto stasis = TimeCast(SpellKind::BookTimeStasis);
    stasis.pose.position = {-10.f, 0.f, 0.f};
    stasis.spell_boost = SpellBoost::AreaWidth;
    stasis.spell_extra_mana = 1;
    Cast(world, stasis);
    CHECK(MagicMovementMultiplier(world, {1}) == 0.f);
    CHECK(MagicBlocksShot(world, {-20.f, 3.5f, 20.f}, {0.f, 3.5f, 20.f}));
    CHECK_FALSE(MagicBlocksShot(world, {-20.f, 5.f, 20.f}, {0.f, 5.f, 20.f}));
    CHECK_FALSE(CanTargetSpell(world, TimeCast(SpellKind::BookTimeSlow, {1})));
    const nlohmann::json encoded = Capture(world);
    REQUIRE(Restore(encoded.get<Snapshot>()));
    Advance(world, 60);
    CHECK_FALSE(MagicBlocksShot(world, {-20.f, 3.5f, 20.f}, {0.f, 3.5f, 20.f}));
}

TEST_CASE("combat.magic_time_corridor_returns_after_the_cycle") {
    auto built = CreateWorld(TimeDuel(), 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    const auto origin = FindRegiment(world, {1})->pose;
    Cast(world, TimeCast(SpellKind::BookTimeCorridor, {1}));
    CHECK(MagicMovementMultiplier(world, {1}) == 0.f);
    CHECK_FALSE(CanTargetSpell(world, TimeCast(SpellKind::BookTimeSlow, {1})));
    CHECK(world.outcome == BattleOutcome::Running);
    Advance(world, 40);
    CHECK(FindRegiment(world, {1})->pose == origin);
    CHECK(MagicMovementMultiplier(world, {1}) > 0.f);
}

TEST_CASE("combat.magic_time_return_revives_an_officer_once") {
    auto scenario = TimeDuel();
    scenario.officers.push_back({{1}, {1}, 1});
    auto built = CreateWorld(scenario, 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    ApplyMagicLethalHit(world, {3}, *FindUnit(world, {1}));
    REQUIRE_FALSE(FindUnit(world, {1})->alive);
    Cast(world, TimeCast(SpellKind::BookTimeReturn, {}, {1}));
    REQUIRE(FindUnit(world, {1})->alive);
    CHECK(Restore(Capture(world)));
    ApplyMagicLethalHit(world, {3}, *FindUnit(world, {1}));
    CHECK_FALSE(CanTargetSpell(world, TimeCast(SpellKind::BookTimeReturn, {}, {1})));
}

TEST_CASE("combat.magic_time_return_restores_each_dragon_at_its_corpse") {
    uint8_t torso_limit{};
    SUBCASE("ice dragon") { torso_limit = 3; }
    SUBCASE("fire dragon") { torso_limit = 4; }

    auto scenario = TimeDuel();
    auto &flight = scenario.regiments.emplace_back();
    flight.id = {3};
    flight.pose = {{-10.f, 18.f, 0.f}, .25f};
    flight.flight_capable = true;
    flight.autonomous_single_figure = true;
    auto &spec = scenario.units.emplace_back();
    spec.id = {6};
    spec.regiment = flight.id;
    spec.pose = flight.pose;
    spec.health = 100.f;
    spec.dragon_body_wound_limit = torso_limit;

    auto built = CreateWorld(scenario, 101);
    REQUIRE(built);
    auto &world = built.value;
    auto &dragon = *FindUnit(world, {6});
    auto &regiment = *FindRegiment(world, {3});
    regiment.flight_altitude = FlightAltitude::High;
    regiment.manual_flight_control = true;
    regiment.pose.position.z = FlightHeight(FlightAltitude::High);
    dragon.pose.position = {-14.f, 15.f, regiment.pose.position.z};
    dragon.dragon_wounds.torso = torso_limit - 1;

    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    const auto returning = TimeCast(SpellKind::BookTimeReturn, {}, dragon.id);
    CHECK_FALSE(CanTargetSpell(world, returning));
    ApplyMagicLethalHit(world, {3}, dragon);
    REQUIRE_FALSE(dragon.alive);
    REQUIRE(regiment.units.empty());
    const Pose corpse = dragon.pose;
    REQUIRE(corpse.position == Vec3{-14.f, 15.f, 0.f});

    REQUIRE(CanTargetSpell(world, returning));
    Cast(world, returning);
    REQUIRE(dragon.alive);
    CHECK(dragon.time_returned);
    CHECK(dragon.health == 1.f);
    CHECK(dragon.dragon_wounds == DragonWounds{});
    CHECK(dragon.pose == corpse);
    CHECK(dragon.slot == corpse);
    CHECK(regiment.pose == corpse);
    CHECK(regiment.flight_altitude == FlightAltitude::Ground);
    CHECK_FALSE(regiment.manual_flight_control);
    CHECK(regiment.units == std::vector<UnitId>{dragon.id});
    CHECK(regiment.slots == std::vector<Pose>{corpse});
    CHECK(Restore(nlohmann::json(Capture(world)).get<Snapshot>()));

    ExpireTimeReturns(world);
    CHECK(dragon.alive);
    world.outcome = BattleOutcome::Victory;
    world.winner_team = 0;
    ExpireTimeReturns(world);
    CHECK_FALSE(dragon.alive);
    CHECK(regiment.units.empty());
    CHECK_FALSE(CanTargetSpell(world, returning));
}

TEST_CASE("combat.magic_time_return_restores_a_fallen_circle_mage_independently") {
    auto scenario = TimeDuel();
    RegimentSpec circle;
    circle.id = {3};
    circle.formation = {5, 1.8f, .3f, FormationShape::Circle};
    circle.pose.position = {-28.f, 4.f, 0.f};
    scenario.regiments.push_back(circle);
    for (uint64_t id = 6; id != 11; ++id) {
        auto &mage = scenario.units.emplace_back();
        mage.id = {id};
        mage.regiment = circle.id;
        mage.pose = circle.pose;
        auto &officer = scenario.officers.emplace_back();
        officer.id = {id};
        officer.unit = mage.id;
        officer.magic_school = MagicSchool::Fire;
        officer.magic_circle = true;
    }
    auto built = CreateWorld(scenario, 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    ApplyMagicLethalHit(world, {3}, *FindUnit(world, {6}));
    REQUIRE_FALSE(FindUnit(world, {6})->alive);
    CHECK(FindRegiment(world, {3})->units.empty());
    Cast(world, TimeCast(SpellKind::BookTimeReturn, {}, {6}));
    REQUIRE(FindUnit(world, {6})->alive);
    CHECK(FindRegiment(world, {3})->units.empty());
    for (uint64_t id = 6; id != 11; ++id) {
        CHECK_FALSE(bool(FindUnit(world, {id})->regiment));
        CHECK(UnitTeam(world, *FindUnit(world, {id})) == 0);
    }
    CHECK(Restore(nlohmann::json(Capture(world)).get<Snapshot>()));
}

TEST_CASE("combat.magic_time_loop_grants_one_selected_phase") {
    auto built = CreateWorld(TimeDuel(), 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    auto loop = TimeCast(SpellKind::BookTimeLoop, {1});
    loop.spell_option = SpellOption::TimeLoopMove;
    Cast(world, loop);
    CHECK(MagicMovementMultiplier(world, {1}) == 2.f);
    CHECK(nlohmann::json(loop).get<Command>().spell_option == SpellOption::TimeLoopMove);
    Advance(world, 60);
    CHECK(MagicMovementMultiplier(world, {1}) == 1.f);
}

TEST_CASE("combat.magic_time_ghost_arrows_pass_low_cover_at_short_range") {
    auto scenario = TimeDuel();
    scenario.units[0].archer = true;
    scenario.units[0].ranged_weapon = RangedWeapon::Bow;
    scenario.units[0].weapon.range = 90.f;
    scenario.obstacles.push_back({-.5f, -4.f, .5f, 4.f, true, TerrainFeature::StoneWall});
    auto built = CreateWorld(scenario, 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    std::vector<BattleEvent> shots;
    BuildCombatEvents(world, shots);
    const auto shoots = [](const BattleEvent &event) { return event.source == UnitId{1} && event.projectile; };
    REQUIRE(std::ranges::none_of(shots, shoots));
    Cast(world, TimeCast(SpellKind::BookTimeGhostArrows, {1}));
    auto *archer = FindUnit(world, {1});
    archer->ready_tick = world.tick;
    BuildCombatEvents(world, shots);
    CHECK(std::ranges::any_of(shots, shoots));
}

TEST_CASE("combat.magic_time_slow_stacks_across_casters") {
    auto scenario = TimeDuel();
    for (size_t i : {2, 3})
        scenario.units[i].d20 = D20Profile{0, 10, 0};
    scenario.regiments[1].speed = 4.f;
    auto mage = scenario.units.back();
    mage.id = {6};
    mage.pose.position.y += 1.f;
    scenario.units.push_back(mage);
    auto officer = scenario.officers.back();
    officer.unit = mage.id;
    officer.id = {6};
    scenario.officers.push_back(officer);
    auto built = CreateWorld(scenario, 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    auto slow = TimeCast(SpellKind::BookTimeSlow, {2});
    Cast(world, slow);
    CHECK(MagicMovementMultiplier(world, {2}) == .75f);
    REQUIRE(ReleaseControl(world, {5}) == Status::Ok);
    REQUIRE(AcquireControl(world, {6}) == Status::Ok);
    slow.unit = {6};
    Cast(world, slow);
    CHECK(MagicMovementMultiplier(world, {2}) == .5f);
}

TEST_CASE("combat.magic_time_winds_keep_independent_ranged_and_melee_penalties") {
    auto scenario = TimeDuel();
    for (size_t i : {2, 3})
        scenario.units[i].d20 = D20Profile{0, 10, 0};
    auto built = CreateWorld(scenario, 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    auto winds = TimeCast(SpellKind::BookTimeWinds, {2});
    Cast(world, winds);
    Advance(world, 120);
    winds.spell_option = SpellOption::TimeWindsRanged;
    Cast(world, winds);
    const auto both = MagicModifiers(world, {2});
    CHECK(both.attack == -1);
    CHECK(both.power == -1);
    CHECK(both.defense == -1);
    CHECK(both.ranged_accuracy == -1);
    CHECK(both.ranged_range_penalty_m == 6.f);
    Advance(world, 120);
    Cast(world, winds);
    CHECK(MagicModifiers(world, {2}).ranged_accuracy == -1);
}

TEST_CASE("combat.magic_time_crystal_spend_round_trips_before_first_cycle") {
    auto built = CreateWorld(TimeDuel(5), 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    auto stasis = TimeCast(SpellKind::BookTimeStasis);
    stasis.pose.position.x = -12.f;
    Cast(world, stasis, 1);
    const auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    REQUIRE(restored);
    CHECK(AvailableMana(restored.value, {5}) == 0);
}

TEST_CASE("combat.magic_time_return_does_not_restore_spent_crystals") {
    auto scenario = TimeDuel();
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.back().magic_school = MagicSchool::Time;
    scenario.officers.back().time_mana_crystals = 5;
    auto built = CreateWorld(scenario, 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    auto ghost = TimeCast(SpellKind::BookTimeGhostArrows, {1});
    ghost.unit = {1};
    Cast(world, ghost);
    REQUIRE(AvailableMana(world, {1}) == 0);
    ApplyMagicLethalHit(world, {3}, *FindUnit(world, {1}));
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    Cast(world, TimeCast(SpellKind::BookTimeReturn, {}, {1}));
    REQUIRE(FindUnit(world, {1})->alive);
    CHECK(AvailableMana(world, {1}) == 0);
    CHECK(Restore(Capture(world)));
}

TEST_CASE("combat.magic_time_stasis_rejects_an_independent_hero_in_melee") {
    auto scenario = TimeDuel();
    UnitSpec hero;
    hero.id = {6};
    hero.independent_team = 1;
    hero.pose.position = {-4.f, 0.f, 0.f};
    scenario.units.push_back(hero);
    scenario.officers.push_back({{6}, {6}, 1});
    auto built = CreateWorld(scenario, 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    auto stasis = TimeCast(SpellKind::BookTimeStasis);
    stasis.pose.position = hero.pose.position;
    REQUIRE(CanTargetSpell(world, stasis));
    world.attacks.push_back({{7}, {6}, {1}, 2, 1.f, true, 1.5f});
    CHECK_FALSE(CanTargetSpell(world, stasis));
}

TEST_CASE("combat.magic_time_corridor_uses_a_clear_destination_if_a_file_is_occupied") {
    auto built = CreateWorld(TimeDuel(), 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    const auto origin = FindRegiment(world, {1})->pose;
    Cast(world, TimeCast(SpellKind::BookTimeCorridor, {1}));
    auto &occupant = *FindUnit(world, {3});
    // A formation file can be occupied while its nominal center stays clear.
    auto &file = *FindUnit(world, {2});
    const Vec3 occupied = origin.position + Vec3{0.f, 3.f, 0.f};
    file.pose.position = occupied;
    occupant.pose.position = occupied;
    world.tick = world.magic_effects.front().expires_tick - 1;
    UpdateMagicEffects(world);
    CHECK_FALSE(IsInTimeCorridor(world, {1}));
    CHECK(FindRegiment(world, {1})->pose.yaw == origin.yaw);
    CHECK(Distance(file.pose.position, occupied) >= 12.f);
}

TEST_CASE("combat.magic_time_return_expires_when_a_mission_ends") {
    auto scenario = TimeDuel();
    scenario.officers.push_back({{1}, {1}, 1});
    auto built = CreateWorld(scenario, 101);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    ApplyMagicLethalHit(world, {3}, *FindUnit(world, {1}));
    Cast(world, TimeCast(SpellKind::BookTimeReturn, {}, {1}));
    REQUIRE(FindUnit(world, {1})->alive);
    ExpireTimeReturns(world);
    CHECK(FindUnit(world, {1})->alive);
    world.outcome = BattleOutcome::Victory;
    world.winner_team = 0;
    ExpireTimeReturns(world);
    CHECK_FALSE(FindUnit(world, {1})->alive);
    const auto events = world.events.size();
    ExpireTimeReturns(world);
    CHECK(world.events.size() == events);
}

TEST_CASE("combat.magic time return recognizes a dead troll, not a dead regular soldier") {
    auto scenario = TimeDuel();
    auto &troll = scenario.units.emplace_back();
    auto &monsters = scenario.regiments.emplace_back();
    monsters.id = {3};
    monsters.team = 0;
    monsters.pose.position = {-25.f, 3.f, 0.f};
    monsters.autonomous_single_figure = true;
    troll.id = {6};
    troll.regiment = monsters.id;
    troll.pose = monsters.pose;
    troll.monster_kind = MonsterKind::Troll;
    troll.health = 20.f;
    auto built = CreateWorld(scenario, 10);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    ApplyMagicLethalHit(world, {3}, *FindUnit(world, {2}));
    ApplyMagicLethalHit(world, {3}, *FindUnit(world, {6}));
    CHECK_FALSE(CanTargetSpell(world, TimeCast(SpellKind::BookTimeReturn, {}, {2})));
    const auto returning = TimeCast(SpellKind::BookTimeReturn, {}, {6});
    REQUIRE(CanTargetSpell(world, returning));
    Cast(world, returning);
    CHECK(FindUnit(world, {6})->alive);
    CHECK(FindUnit(world, {6})->monster_kind == MonsterKind::Troll);
}
