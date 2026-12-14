#include "JsonBindings.h"
#include "../src/MagicRules.h"
#include "TestSupport.h"
#include "ReplayIo.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/Magic.h"
#include "battle/Officers.h"
#include "doctest.h"

using namespace battle;

namespace {
void AddMage(Scenario &scenario, uint64_t id, MagicSchool school, float x, bool circle = false) {
    UnitSpec mage;
    mage.id = {id};
    mage.independent_team = 0;
    mage.pose.position = {x, 5.f + float(id % 5), 0.f};
    scenario.units.push_back(mage);
    OfficerSpec officer{{id}, mage.id, 1};
    officer.magic_school = school;
    officer.magic_circle = circle;
    scenario.officers.push_back(officer);
}

void Advance(World &world, int ticks) {
    FlatNavigationService nav;
    while (ticks-- > 0)
        REQUIRE(Step(world, {}, {}, nav));
}

const MagicCastState *CastBy(const World &world, UnitId caster) {
    const auto cast = std::ranges::find(world.magic_casts, caster, &MagicCastState::caster);
    return cast == world.magic_casts.end() ? nullptr : &*cast;
}

void MakeRing(Scenario &scenario, RegimentId regiment, MagicSchool school) {
    auto &spec = scenario.regiments[regiment.value - 1];
    spec.formation = {5, 1.8f, .3f, FormationShape::Circle};
    spec.speed = 3.8f;
    unsigned index = 0;
    for (auto &unit : scenario.units) {
        if (unit.regiment != regiment)
            continue;
        unit.pose = spec.pose;
        unit.speed = 4.3f;
        const float angle = spec.pose.yaw + 2.f * Pi * float(index++) / 5.f;
        unit.pose.position = unit.pose.position + Forward(angle) * 1.6f;
        auto &officer = scenario.officers.emplace_back(OfficerSpec{{unit.id.value}, unit.id, 1});
        officer.magic_school = school;
        officer.magic_circle = true;
    }
}
} // namespace

TEST_CASE("combat.magic_ai_casts_from_human_grave_shaman_and_legacy_schools") {
    auto scenario = test::Duel(3);
    scenario.rules.automatic_magic = true;
    AddMage(scenario, 7, MagicSchool::Fire, -11.f);
    AddMage(scenario, 8, MagicSchool::Grave, -11.f);
    AddMage(scenario, 9, MagicSchool::Tiger, -11.f);
    AddMage(scenario, 10, MagicSchool::Crown, -11.f);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    FindRegiment(world, {1})->cohesion = .5f;
    Advance(world, 20);
    for (uint64_t id : {7, 8, 9, 10}) {
        CAPTURE(id);
        const auto *cast = CastBy(world, {id});
        REQUIRE(cast);
        CHECK(FindSpellSpec(cast->spell)->school == scenario.officers[id - 7].magic_school);
        CHECK(cast->due_tick > world.tick);
    }

    test::TempDir dir;
    const auto snapshot = dir.path / "magic-ai.json";
    REQUIRE(io::SaveSnapshot(snapshot, Capture(world)));
    auto restored = io::LoadSnapshot(snapshot);
    REQUIRE(restored);
    std::vector<UnitId> resolved;
    for (int i = 0; i < 20; ++i) {
        Advance(world, 1);
        Advance(restored.value.state, 1);
        for (const auto &event : world.events)
            if (event.kind == EventKind::SpellResolved && event.reason != "spell cancelled")
                resolved.push_back(event.source);
    }
    CHECK(StateHash(world) == StateHash(restored.value.state));
    for (uint64_t id : {7, 8, 9, 10}) {
        CAPTURE(id);
        const auto *cast = CastBy(world, {id});
        REQUIRE(cast);
        CHECK(cast->due_tick == 0);
        CHECK(std::ranges::find(resolved, UnitId{id}) != resolved.end());
    }
}

TEST_CASE("combat.magic_staffs_ai_uses_accessible_spells_and_medallion_price") {
    for (const auto staff : {MagicSchool::Thunder, MagicSchool::Absolute}) {
        CAPTURE(int(staff));
        auto scenario = test::Duel();
        scenario.rules.automatic_magic = true;
        AddMage(scenario, 3, staff, -11.f);
        scenario.officers.back().simplification_medallion = true;
        auto built = CreateWorld(scenario, 42);
        REQUIRE(built);
        auto &world = built.value;
        Advance(world, 20);
        const auto *cast = CastBy(world, {3});
        REQUIRE(cast);
        CHECK(cast->automatic);
        CHECK(HasSpellSchool(world, {3}, cast->spell));
        if (staff == MagicSchool::Thunder) {
            CHECK(cast->spell == SpellKind::BookThunderLightning);
            CHECK(cast->selected_unit == UnitId{2});
            CHECK(AvailableMana(world, {3}) == 0);
        }
    }
}

TEST_CASE("combat.magic_ai_preserves_player_circle_and_waits_for_nearby_combat") {
    auto scenario = test::Duel(3);
    scenario.rules.automatic_magic = true;
    AddMage(scenario, 7, MagicSchool::Fire, -11.f, true);
    AddMage(scenario, 8, MagicSchool::Air, -11.f, true);
    AddMage(scenario, 9, MagicSchool::Nature, -150.f);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {7}) == Status::Ok);
    FindUnit(world, {9})->magic_mana_adjustment = 20;
    Advance(world, 20);
    CHECK(world.magic_casts.empty());
    CHECK(AvailableMana(world, {7}) == 2);
    CHECK(AvailableMana(world, {8}) == 2);
    CHECK(AvailableMana(world, {9}) == 22);
}

TEST_CASE("combat.magic_ai_moves_an_independent_shaman_with_its_front_line") {
    auto scenario = test::Duel(3);
    scenario.rules.automatic_magic = true;
    for (auto &regiment : scenario.regiments)
        if (regiment.team == 1)
            regiment.pose.position.x = 100.f;
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{2})
            unit.pose.position.x = 100.f;
    AddMage(scenario, 7, MagicSchool::Tiger, -55.f);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    Advance(world, 20);
    CHECK(FindUnit(world, {7})->pose.position.x > -54.f);
    CHECK(CastBy(world, {7}) == nullptr);
}

TEST_CASE("combat.magic_ai_reserves_only_circle_mages_in_player_casting_range") {
    auto scenario = test::Duel(3);
    scenario.rules.automatic_magic = true;
    AddMage(scenario, 7, MagicSchool::Fire, -11.f, true);
    AddMage(scenario, 8, MagicSchool::Fire, -11.f, true);
    AddMage(scenario, 9, MagicSchool::Fire, 9.f, true);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {7}) == Status::Ok);
    REQUIRE(CanDirectSpellCaster(world, {8}));
    REQUIRE_FALSE(CanDirectSpellCaster(world, {9}));

    Advance(world, 20);
    CHECK(CastBy(world, {7}) == nullptr);
    CHECK(CastBy(world, {8}) == nullptr);
    const auto *cast = CastBy(world, {9});
    REQUIRE(cast);
    CHECK(cast->automatic);
    CHECK(cast->spell == SpellKind::FireBolt);
}

TEST_CASE("combat.magic_ai_respects_circle_size_and_this_tick_explicit_cast") {
    auto scenario = test::Duel(3);
    scenario.regiments[1].pose.position.x = 100.f;
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{2})
            unit.pose.position.x = 100.f;
    scenario.rules.automatic_magic = true;
    for (uint64_t id = 7; id <= 11; ++id)
        AddMage(scenario, id, MagicSchool::Fire, -11.f, true);
    AddMage(scenario, 12, MagicSchool::Water, 0.f);
    scenario.units.back().independent_team = 1;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto world = built.value;
    FindUnit(world, {11})->pose.position.x = -100.f;
    Advance(world, 20);
    CHECK(std::ranges::none_of(world.magic_casts, [](const auto &cast) {
        return cast.spell == SpellKind::BookFirePillar;
    }));

    world = built.value;
    Advance(world, 7);
    Command request;
    request.kind = CommandKind::CastSpell;
    request.unit = {7};
    request.spell = SpellKind::BookFirePillar;
    request.target = {12};
    const CommandEnvelope input{world.tick, 1, request};
    FlatNavigationService nav;
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    CHECK(CastBy(world, {7}) == nullptr);
    Advance(world, 1);
    const auto *cast = CastBy(world, {8});
    REQUIRE(cast);
    CHECK(cast->spell == SpellKind::BookFirePillar);
    CHECK(cast->selected_unit == UnitId{12});
}

TEST_CASE("combat.magic_ai_death_ring_approaches_the_nearest_enemy_on_full_mana") {
    auto scenario = test::Duel(5);
    scenario.rules.automatic_magic = true;
    scenario.regiments[1].pose.position.x = 195.f;
    MakeRing(scenario, {1}, MagicSchool::Grave);
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{2})
            unit.pose = scenario.regiments[1].pose;
    auto farther = scenario.regiments[1];
    farther.id = {3};
    farther.pose.position.x = -260.f;
    scenario.regiments.push_back(farther);
    auto farther_unit = scenario.units.back();
    farther_unit.id = {11};
    farther_unit.regiment = farther.id;
    farther_unit.pose = farther.pose;
    scenario.units.push_back(farther_unit);

    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    CHECK(AvailableMana(world, {1}) == 20);
    auto shattered = world;
    FindUnit(shattered, {5})->pose.position.x -= 50.f;
    FindUnit(shattered, {1})->magic_mana_adjustment = StableManaCap - 3;
    CHECK(AvailableMana(shattered, {1}) == 31);
    Advance(shattered, 20);
    CHECK(FindRegiment(shattered, {1})->pose.position.x == -10.f);
    Advance(world, 20);
    CHECK(FindRegiment(world, {1})->pose.position.x == -10.f);
    FindUnit(world, {1})->magic_mana_adjustment = 14;
    CHECK(AvailableMana(world, {1}) == 34);
    Advance(world, 20);
    CHECK(FindRegiment(world, {1})->pose.position.x == -10.f);
    ++FindUnit(world, {1})->magic_mana_adjustment;
    CHECK(AvailableMana(world, {1}) == 35);
    Advance(world, 20);
    CHECK(FindRegiment(world, {1})->pose.position.x > -9.f);
    CHECK(world.magic_casts.empty());

    for (int tick = 0; tick < 360 && world.magic_casts.empty(); ++tick)
        Advance(world, 1);
    REQUIRE_FALSE(world.magic_casts.empty());
    CHECK(world.magic_casts.front().target == RegimentId{2});
    CHECK(world.magic_casts.front().automatic);
    const auto casting_position = FindRegiment(world, {1})->pose.position;
    Advance(world, 12);
    CHECK(Distance(FindRegiment(world, {1})->pose.position, casting_position) < .3f);
}

TEST_CASE("combat.magic_ai_death_ring_holds_to_attack_an_enemy_already_at_spell_range") {
    auto scenario = test::Duel(5);
    scenario.rules.automatic_magic = true;
    scenario.regiments[1].pose.position.x = 160.f;
    MakeRing(scenario, {1}, MagicSchool::Grave);
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{2})
            unit.pose = scenario.regiments[1].pose;

    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    FindUnit(world, {1})->magic_mana_adjustment = 15;
    Advance(world, 20);
    REQUIRE_FALSE(world.magic_casts.empty());
    CHECK(world.magic_casts.front().target == RegimentId{2});
    CHECK(FindRegiment(world, {1})->pose.position.x == -10.f);
}

TEST_CASE("combat.magic_ai_death_ring_setting_preserves_enemy_automation_and_explicit_marches") {
    auto scenario = test::Duel(5);
    scenario.rules.automatic_magic = true;
    scenario.regiments[0].pose.position.x = -110.f;
    scenario.regiments[1].pose.position.x = 110.f;
    MakeRing(scenario, {1}, MagicSchool::Grave);
    MakeRing(scenario, {2}, MagicSchool::Grave);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    FindUnit(world, {1})->magic_mana_adjustment = 15;
    FindUnit(world, {6})->magic_mana_adjustment = 15;

    Command change;
    change.kind = CommandKind::SetMagicCircleAutomation;
    change.stationary_death_ring_team = 0;
    const auto input = nlohmann::json(CommandEnvelope{world.tick + 1, 1, change}).get<CommandEnvelope>();
    FlatNavigationService nav;
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    const auto position_before_toggle = FindRegiment(world, {1})->pose.position;
    auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    REQUIRE(restored);
    Advance(world, 20);
    Advance(restored.value, 20);
    CHECK(StateHash(restored.value) == StateHash(world));
    CHECK(world.scenario.rules.stationary_death_ring_team == 0);
    CHECK(FindRegiment(world, {1})->pose.position == position_before_toggle);
    CHECK(FindRegiment(world, {2})->pose.position.x < 109.f);

    Order move;
    move.recipient = {1};
    move.type = OrderType::MoveTo;
    move.point = {-110.f, -8.f, 0.f};
    move.player_direct = true;
    REQUIRE(SubmitOrder(world, move) == Status::Ok);
    Advance(world, 20);
    CHECK(FindRegiment(world, {1})->pose.position.y < -1.f);
}

TEST_CASE("combat.magic_ai_power_ring_manual_mode_reserves_only_the_players_ring") {
    auto scenario = test::Duel(5);
    scenario.rules.automatic_magic = true;
    MakeRing(scenario, {1}, MagicSchool::Fire);
    MakeRing(scenario, {2}, MagicSchool::Fire);
    nlohmann::json configured = scenario;
    configured["rules"]["manual_power_ring_team"] = 0;
    auto built = CreateWorld(configured.get<Scenario>(), 42);
    REQUIRE(built);
    auto &world = built.value;
    Advance(world, 20);
    for (uint64_t id = 1; id <= 5; ++id)
        CHECK(CastBy(world, {id}) == nullptr);
    REQUIRE(std::ranges::any_of(world.magic_casts, [](const auto &cast) {
        return cast.automatic && cast.caster.value >= 6;
    }));

    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {2};
    cast.spell = SpellKind::FireBolt;
    const CommandEnvelope input{world.tick, 1, cast};
    FlatNavigationService nav;
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(CastBy(world, {1}));
    CHECK_FALSE(CastBy(world, {1})->automatic);
}

TEST_CASE("combat.magic_ai_ring_members_face_the_center_at_spawn_and_during_formation_marches") {
    auto scenario = test::Duel(5);
    scenario.rules.regiment_tactics = true;
    scenario.regiments[1].pose.position.x = 120.f;
    MakeRing(scenario, {1}, MagicSchool::Fire);
    MakeRing(scenario, {2}, MagicSchool::Grave);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    const auto check_ring = [&](RegimentId id) {
        const auto &ring = *FindRegiment(world, id);
        for (auto member : ring.units) {
            const auto &mage = *FindUnit(world, member);
            CAPTURE(member.value);
            const auto inward = ring.pose.position - mage.pose.position;
            REQUIRE(Length(inward) > .3f);
            CHECK(Dot(Forward(mage.pose.yaw), inward) > .99f * Length(inward));
        }
    };
    for (RegimentId id : {RegimentId{1}, RegimentId{2}}) {
        check_ring(id);
        Order move;
        move.recipient = id;
        move.type = OrderType::MoveTo;
        move.point = FindRegiment(world, id)->pose.position + Vec3{0.f, 7.f, 0.f};
        move.player_direct = true;
        REQUIRE(SubmitOrder(world, move) == Status::Ok);
    }
    for (int ticks : {30, 180}) {
        Advance(world, ticks);
        CHECK(FindRegiment(world, {1})->pose.position.y > 1.f);
        check_ring({1});
        check_ring({2});
    }
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    Command movement;
    movement.kind = CommandKind::MoveControlledUnit;
    movement.unit = {1};
    movement.velocity = {2.f, 0.f, 0.f};
    const CommandEnvelope input{world.tick, 1, movement};
    FlatNavigationService nav;
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    const auto before = FindRegiment(world, {1})->pose.position;
    Advance(world, 20);
    const auto after = FindRegiment(world, {1})->pose.position;
    CHECK(after.x > before.x + 1.f);
    CHECK(after.y == doctest::Approx(before.y));
    CHECK(FindUnit(world, {1})->desired_velocity == movement.velocity);
    check_ring({1});
}


TEST_CASE("combat.magic_ai_uses_power_ring_range_beyond_single_mage_contact") {
    auto scenario = test::Duel(5);
    scenario.rules.automatic_magic = true;
    scenario.regiments[1].pose.position.x = 150.f;
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{2})
            unit.pose = scenario.regiments[1].pose;
    MakeRing(scenario, {1}, MagicSchool::Fire);
    AddMage(scenario, 11, MagicSchool::Fire, -10.f);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(PreviewSpellCast(world, {1}, SpellKind::FireBolt).power_ring);
    REQUIRE_FALSE(PreviewSpellCast(world, {11}, SpellKind::FireBolt).power_ring);
    Advance(world, 20);
    const auto *cast = CastBy(world, {1});
    REQUIRE(cast);
    CHECK(cast->automatic);
    CHECK(cast->circle == SpellCircle::Power);
    CHECK(cast->spell == SpellKind::FireBolt);
    CHECK(cast->target == RegimentId{2});
    CHECK(CastBy(world, {11}) == nullptr);
}

TEST_CASE("combat.magic_ai_grave_uses_winged_demon_before_approaching") {
    auto scenario = test::Duel(3);
    scenario.rules.automatic_magic = true;
    const auto base_range = FindSpellSpec(SpellKind::BookGraveWingedDemon)->range_m;
    AddMage(scenario, 7, MagicSchool::Grave, 4.f - base_range);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto *mage = FindUnit(world, {7});
    mage->magic_mana_adjustment = 2;
    const auto origin = mage->pose.position;
    Advance(world, 8);
    const auto *cast = CastBy(world, {7});
    REQUIRE(cast);
    CHECK(cast->spell == SpellKind::BookGraveWingedDemon);
    CHECK(cast->range_bonus_m == 10.f);
    CHECK(mage->pose.position == origin);
}

TEST_CASE("combat.magic_ai_winged_demon_hits_its_independent_target_at_contact") {
    auto scenario = test::Duel(3);
    scenario.rules.automatic_magic = true;
    AddMage(scenario, 7, MagicSchool::Grave, -34.f);
    AddMage(scenario, 8, MagicSchool::None, 2.f);
    scenario.units.back().independent_team = 1;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    FindUnit(world, {7})->magic_mana_adjustment = 2;
    Advance(world, 8);
    const auto *cast = CastBy(world, {7});
    REQUIRE(cast);
    CHECK(cast->spell == SpellKind::BookGraveWingedDemon);
    CHECK(cast->selected_unit == UnitId{8});
    CHECK(cast->range_bonus_m == 0.f);
    const Tick due = cast->due_tick;
    Advance(world, int(due - world.tick));
    REQUIRE(FindUnit(world, {8})->alive);
    CHECK(std::ranges::none_of(world.events, [](const auto &event) {
        return event.kind == EventKind::SpellResolved && event.source == UnitId{7};
    }));

    constexpr Tick contact_delay = 63;
    Advance(world, int(contact_delay - 1));
    REQUIRE(FindUnit(world, {8})->alive);
    FindUnit(world, {8})->pose.position.y += 3.f;
    auto resumed = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    REQUIRE(resumed);
    Advance(world, 1);
    Advance(resumed.value, 1);
    CHECK(StateHash(world) == StateHash(resumed.value));
    CHECK_FALSE(FindUnit(world, {8})->alive);
    const auto resolved = std::ranges::find(world.events, EventKind::SpellResolved, &BattleEvent::kind);
    REQUIRE(resolved != world.events.end());
    CHECK(resolved->tick == due + contact_delay);
    CHECK(resolved->target == UnitId{8});
    CHECK(resolved->aim_point == FindUnit(world, {8})->pose.position);
    const auto death = std::ranges::find(world.events, EventKind::Died, &BattleEvent::kind);
    REQUIRE(death != world.events.end());
    CHECK(death->tick == resolved->tick);
    CHECK(death->target == resolved->target);
}

TEST_CASE("combat.magic_ai_grave_buffs_allied_archers_before_approaching") {
    auto scenario = test::Duel(3);
    scenario.rules.automatic_magic = true;
    auto &archer = scenario.units.front();
    archer.archer = true;
    archer.ranged_weapon = RangedWeapon::Bow;
    archer.weapon.range = 40.f;
    AddMage(scenario, 7, MagicSchool::Grave, -43.f);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    const auto origin = FindUnit(world, {7})->pose.position;
    Advance(world, 8);
    const auto *cast = CastBy(world, {7});
    REQUIRE(cast);
    CHECK(cast->spell == SpellKind::BookGravePoisonWeapon);
    CHECK(cast->target == RegimentId{1});
    CHECK(FindUnit(world, {7})->pose.position == origin);
}

TEST_CASE("combat.magic_ai_blizzard_values_the_formation_it_can_disrupt") {
    auto scenario = test::Duel(4);
    scenario.rules.automatic_magic = true;
    scenario.regiments[0].pose.position.x = -20.f;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto scout = scenario.regiments[1];
    scout.id = {3};
    scout.pose.position = {0.f, 15.f, 0.f};
    scenario.regiments.push_back(scout);
    auto figure = scenario.units.back();
    figure.id = {9};
    figure.regiment = scout.id;
    figure.pose = scout.pose;
    scenario.units.push_back(figure);
    AddMage(scenario, 10, MagicSchool::Wolf, -10.f);

    bool affordable = true;
    Vec3 expected = scenario.regiments[1].pose.position;
    SUBCASE("the exposed main force is worth more than a closer scout") {}
    SUBCASE("friendly infantry near the main force rule out that cast") {
        scenario.regiments[0].pose.position = {8.f, -5.f, 0.f};
        for (auto &unit : scenario.units)
            if (unit.regiment == RegimentId{1})
                unit.pose = scenario.regiments[0].pose;
        expected = scout.pose.position;
    }
    SUBCASE("one mana cannot pay for blizzard") { affordable = false; }
    auto built = CreateWorld(scenario, affordable ? 41 : 42);
    REQUIRE(built);
    auto &world = built.value;
    const int mana_before = AvailableMana(world, {10});
    Advance(world, 20);
    const auto *cast = CastBy(world, {10});
    if (!affordable) {
        REQUIRE(mana_before == 1);
        CHECK_FALSE(cast);
        CHECK(AvailableMana(world, {10}) == mana_before);
        return;
    }
    REQUIRE(cast);
    CHECK(cast->automatic);
    CHECK(cast->spell == SpellKind::BookWolfBlizzard);
    CHECK(cast->location == expected);
    CHECK(AvailableMana(world, {10}) == mana_before - 2);
}

TEST_CASE("combat.magic_ai_mend_prioritizes_recoverable_health") {
    auto scenario = test::Duel(4);
    scenario.rules.automatic_magic = true;
    auto casualties = scenario.regiments.front();
    casualties.id = {3};
    casualties.pose.position = {-9.f, -5.f, 0.f};
    scenario.regiments.push_back(casualties);
    for (const uint64_t id : {9, 10}) {
        auto figure = scenario.units.front();
        figure.id = {id};
        figure.regiment = casualties.id;
        figure.pose = casualties.pose;
        scenario.units.push_back(figure);
    }
    AddMage(scenario, 11, MagicSchool::Crown, -13.f);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    for (const auto id : FindRegiment(world, {1})->units)
        FindUnit(world, id)->health *= .99f;
    for (const auto id : FindRegiment(world, casualties.id)->units)
        FindUnit(world, id)->health *= .50f;

    Advance(world, 20);
    const auto *cast = CastBy(world, {11});
    REQUIRE(cast);
    CHECK(cast->automatic);
    CHECK(cast->spell == SpellKind::Mend);
    CHECK(cast->target == casualties.id);
}

TEST_CASE("combat.magic_ai_death_ring_retreats_beyond_a_live_bows_range") {
    auto scenario = test::Duel(5);
    scenario.rules.automatic_magic = true;
    scenario.regiments[1].pose.position.x = 40.f;
    MakeRing(scenario, {1}, MagicSchool::Grave);
    for (auto &unit : scenario.units) {
        if (unit.regiment != RegimentId{2})
            continue;
        unit.pose = scenario.regiments[1].pose;
        unit.speed = 0.f;
        unit.archer = true;
        unit.ranged_weapon = RangedWeapon::Bow;
        unit.weapon.range = 40.f;
        unit.weapon.damage = 0.f;
        unit.health = 100.f;
        unit.ammunition = 100;
        unit.pose.position.y = float(int(unit.id.value) - 8) * 1.1f;
    }
    scenario.regiments[1].speed = 0.f;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    bool retreats = true;
    SUBCASE("recharging Death Ring") {}
    SUBCASE("full mana Death Ring") { FindUnit(world, {1})->magic_mana_adjustment = 15; }
    SUBCASE("empty quivers do not force a retreat") {
        retreats = false;
        for (auto &unit : world.units)
            if (unit.regiment == RegimentId{2})
                unit.ammunition_remaining = 0;
    }
    SUBCASE("a player can hold the ring in range") {
        retreats = false;
        Order hold{.recipient = {1}, .type = OrderType::HoldLine, .priority = PlayerOrderPriority,
                   .point = {-10.f, 0.f, 0.f}, .player_direct = true};
        REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    }
    FlatNavigationService nav;
    for (unsigned i = 0; i < 180; ++i) {
        ++world.tick;
        UpdateOfficers(world, nav);
        AdvanceFormations(world, .05f);
    }
    const auto &ring = *FindRegiment(world, {1});
    if (retreats) {
        // The bow's configured 40 m range scales to 60 m. Leave room for the front mage as well.
        for (const auto id : ring.units)
            CHECK(FindUnit(world, id)->pose.position.x < -21.f);
    } else
        CHECK(ring.pose.position.x == doctest::Approx(-10.f));
}

TEST_CASE("combat.magic_ai_death_ring_retreats_along_the_field_edge") {
    auto scenario = test::Duel(5);
    scenario.rules.automatic_magic = true;
    scenario.field_bounds = TerrainFieldBounds{18.f, 44.f};
    constexpr Vec3 ring_start{-14.f, 0.f, 0.f};
    scenario.regiments[0].pose.position = ring_start;
    bool south_blocked = false;
    SUBCASE("the ring follows the field edge") {}
    SUBCASE("an obstacle blocks the south bearing") {
        south_blocked = true;
        scenario.obstacles.push_back({-18.f, -9.f, -9.f, -8.f});
    }
    MakeRing(scenario, {1}, MagicSchool::Grave);
    for (auto &unit : scenario.units) {
        if (unit.regiment != RegimentId{2})
            continue;
        unit.archer = true;
        unit.ranged_weapon = RangedWeapon::Bow;
        unit.weapon.range = 25.f;
        unit.ammunition = 100;
    }
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    GridNavigationService nav(world.scenario.obstacles, .5f, 73, 177, {-18.f, -44.f, 0.f});
    UpdateOfficers(world, nav);

    const auto &ring = *FindRegiment(world, {1});
    REQUIRE(ring.ai_action == OrderType::MoveTo);
    REQUIRE_FALSE(ring.route.empty());
    const auto destination = ring.route.back().position;
    CHECK(std::abs(destination.x) < 16.f);
    CHECK(std::abs(destination.y) > 10.f);
    CHECK(Distance(destination, scenario.regiments[1].pose.position) > 30.f);
    if (south_blocked)
        CHECK(destination.y > 10.f);
}

TEST_CASE("combat.magic_ai_shaman_charges_a_boundary_cast_to_the_visible_cycle") {
    auto scenario = test::Duel(2);
    scenario.rules.automatic_magic = true;
    scenario.rules.magic_cycle_seconds = 1;
    scenario.regiments.front().pose.position.x = -20.f;
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    AddMage(scenario, 19, MagicSchool::Wolf, 0.f);

    // This shaman rolls one mana in the first cycle and five in the second.
    auto built = CreateWorld(scenario, 10);
    REQUIRE(built);
    auto &world = built.value;
    Advance(world, 19);
    REQUIRE(AvailableMana(world, {19}) == 1);
    CHECK(CastBy(world, {19}) == nullptr);

    Advance(world, 1);
    const auto *cast = CastBy(world, {19});
    REQUIRE(cast);
    REQUIRE(cast->spell == SpellKind::BookWolfBlizzard);
    CHECK(cast->automatic);
    CHECK(cast->due_tick > world.tick);
    constexpr int expected_mana = 5 - 2; // The new pool pays for the blizzard.
    CHECK(AvailableMana(world, {19}) == expected_mana);
    Advance(world, 1);
    CHECK(AvailableMana(world, {19}) == expected_mana);
}

TEST_CASE("combat.magic_ai_blizzard_targets_live_defenders_away_from_the_gate_formation_anchor") {
    auto scenario = test::Duel(2);
    scenario.rules.automatic_magic = true;
    scenario.regiments[0].pose.position.x = -32.f;
    scenario.regiments[1].pose.position = {35.f, 18.f, 8.f};
    AddMage(scenario, 19, MagicSchool::Wolf, -10.f);
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto &defenders = *FindRegiment(world, {2});
    defenders.wall_detachment = true;
    FindUnit(world, {3})->pose.position = {15.f, 0.f, 8.f};
    FindUnit(world, {4})->pose.position = {15.f, 1.f, 8.f};
    world.tick = 19;
    UpdateAutomaticMagic(world, {});
    const auto *cast = CastBy(world, {19});
    REQUIRE(cast);
    CHECK(cast->spell == SpellKind::BookWolfBlizzard);
    CHECK(cast->location.x == doctest::Approx(15.f));
}

TEST_CASE("combat.magic_ai_recharging_death_ring_retreats_from_nearby_infantry") {
    auto scenario = test::Duel(5);
    scenario.rules.automatic_magic = true;
    scenario.regiments[1].pose.position.x = 4.f;
    MakeRing(scenario, {1}, MagicSchool::Grave);
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{2})
            unit.pose = scenario.regiments[1].pose;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    FlatNavigationService nav;
    UpdateOfficers(world, nav);
    const auto &ring = *FindRegiment(world, {1});
    REQUIRE_FALSE(ring.route.empty());
    CHECK(ring.route.back().position.x < -12.f);
}
