#include "TestSupport.h"
#include "ReplayIo.h"
#include "battle/Control.h"
#include "battle/Magic.h"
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
    FindUnit(world, {9})->magic_mana_adjustment = 2;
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

TEST_CASE("combat.magic_ai_grave_picks_an_independent_enemy_commander") {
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
    CHECK_FALSE(FindUnit(world, {8})->alive);
    const auto resolved = std::ranges::find(world.events, EventKind::SpellResolved, &BattleEvent::kind);
    REQUIRE(resolved != world.events.end());
    CHECK(resolved->target == UnitId{8});
    CHECK(resolved->aim_point == FindUnit(world, {8})->pose.position);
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
