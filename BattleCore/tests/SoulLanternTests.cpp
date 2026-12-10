#include "TestSupport.h"
#include "JsonBindings.h"
#include "battle/Control.h"
#include "battle/Magic.h"
#include "battle/Snapshot.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario DeathCircleLanterns() {
    auto scenario = test::Duel(5);
    for (uint64_t id = 1; id <= 5; ++id) {
        auto &officer = scenario.officers.emplace_back(OfficerSpec{{id}, {id}, 1});
        officer.magic_school = MagicSchool::Grave;
        officer.magic_circle = true;
    }
    return scenario;
}

void CastSurge(World &world, const NavigationService &nav) {
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {1};
    cast.spell = SpellKind::GraveSurge;
    const CommandEnvelope input{world.tick, 1, cast};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
}
}

TEST_CASE("combat.soul lanterns restore one personal charge per magic cycle without accumulating") {
    auto created = CreateWorld(DeathCircleLanterns(), 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    CHECK(SpellAvailableMana(world, {1}, SpellKind::GraveSurge) == 20);
    auto old_snapshot = nlohmann::json(Capture(world));
    for (auto &unit : old_snapshot.at("state").at("units"))
        unit.erase("soul_lantern_spent_cycle");
    const auto legacy = Restore(old_snapshot.get<Snapshot>());
    REQUIRE(legacy);
    CHECK(AvailableMana(legacy.value, {1}) == 20);
    CHECK(StateHash(legacy.value) == StateHash(world));
    const auto full_pool = PreviewSpellCast(world, {1}, SpellKind::GraveSurge);
    CHECK(full_pool.mana_cap == 35);
    CHECK(full_pool.lantern_mana == 5);
    CHECK(full_pool.lantern_mana_cap == 5);
    FlatNavigationService nav;
    CastSurge(world, nav);
    CHECK(AvailableMana(world, {1}) == 17);
    CHECK(PreviewSpellCast(world, {1}, SpellKind::GraveSurge).lantern_mana == 2);
    const auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    REQUIRE(restored);
    CHECK(AvailableMana(restored.value, {1}) == 17);
    CHECK(StateHash(restored.value) == StateHash(world));

    auto far = world;
    FindUnit(far, {5})->pose.position.x += 50.f;
    CHECK(SpellAvailableMana(far, {1}, SpellKind::BookGraveMagicNet) == 0);
    CHECK(AvailableMana(far, {1}) == 3);
    CHECK(AvailableMana(far, {2}) == 3);
    CHECK(AvailableMana(far, {3}) == 3);
    CHECK(AvailableMana(far, {4}) == 4);
    CHECK(AvailableMana(far, {5}) == 4);

    while (world.tick < 199)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(AvailableMana(world, {1}) == 17);
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(AvailableMana(world, {1}) == 20);
    while (world.tick < 600)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(AvailableMana(world, {1}) == 20);
}

TEST_CASE("combat.soul lanterns stay above the stable mana cap and belong to surviving necromancers") {
    auto scenario = DeathCircleLanterns();
    scenario.rules.reference_grave_mana = true;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    FindUnit(world, {1})->magic_mana_adjustment = 15;
    CHECK(AvailableMana(world, {1}) == 35);
    FlatNavigationService nav;
    CastSurge(world, nav);
    CHECK(AvailableMana(world, {1}) == 32);

    world.attacks.push_back({{world.next_event_id++}, {2}, {7}, world.tick + 1, 5.f, true, 50.f, true});
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE_FALSE(FindUnit(world, {7})->alive);
    CHECK(AvailableMana(world, {1}) == 32);

    world.attacks.push_back({{world.next_event_id++}, {6}, {4}, world.tick + 1, 5.f, true, 50.f, true});
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE_FALSE(FindUnit(world, {4})->alive);
    CHECK(AvailableMana(world, {1}) == 0);
    CHECK(AvailableMana(world, {4}) == 0);
    CHECK(AvailableMana(world, {5}) == 1);
}

TEST_CASE("combat.a lone necromancer carries one lantern while another school receives none") {
    auto scenario = test::Duel();
    scenario.officers.push_back({{1}, {1}, 2});
    scenario.officers.back().magic_school = MagicSchool::Grave;
    scenario.officers.push_back({{2}, {2}, 1});
    scenario.officers.back().magic_school = MagicSchool::Fire;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    CHECK(AvailableMana(created.value, {1}) == 4);
    CHECK(AvailableMana(created.value, {2}) == 2);
}

TEST_CASE("combat.soul lanterns fund upkeep before stable mana at the extended boundary") {
    auto created = CreateWorld(DeathCircleLanterns(), 42);
    REQUIRE(created);
    auto &world = created.value;
    for (uint64_t id = 1; id <= 5; ++id)
        FindUnit(world, {id})->magic_mana_adjustment = -3;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    static constexpr auto spell = SpellKind::BookGravePoisonWeapon;
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {1};
    cast.spell = spell;
    const CommandEnvelope input{0, 1, cast};
    FlatNavigationService nav;
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    CHECK(AvailableMana(world, {1}) == 3);
    while (world.tick < 200)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(std::ranges::any_of(world.magic_effects, [](const auto &effect) { return effect.spell == spell; }));
    CHECK(AvailableMana(world, {1}) == 5);
    CHECK(PreviewSpellCast(world, {1}, spell).lantern_mana == 5);

    // Grave mages have no passive stable mana income. Add one point to distinguish
    // paying upkeep with two lantern charges from spending stable mana first.
    FindUnit(world, {1})->magic_mana_adjustment += 1;
    while (world.tick < 399)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(AvailableMana(world, {1}) == 6);
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(std::ranges::any_of(world.magic_effects, [](const auto &effect) { return effect.spell == spell; }));
    CHECK(AvailableMana(world, {1}) == 4);
    CHECK(PreviewSpellCast(world, {1}, spell).lantern_mana == 3);
}

TEST_CASE("combat.soul lanterns are used before stable mana when a spell steals mana") {
    auto scenario = test::Duel();
    for (uint64_t id : {1u, 2u}) {
        auto &officer = scenario.officers.emplace_back(OfficerSpec{{id}, {id}, 1});
        officer.magic_school = MagicSchool::Grave;
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    FindUnit(world, {1})->magic_mana_adjustment = 17;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    static constexpr auto spell = SpellKind::BookGraveStealMana;
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.target = {2};
    cast.regiment = {2};
    cast.spell = spell;
    const CommandEnvelope input{0, 1, cast};
    FlatNavigationService nav;
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    CHECK(AvailableMana(world, {1}) == 11);
    while (world.magic_casts.front().due_tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(world.magic_casts.front().last_succeeded);
    const auto taken = std::min(int(world.magic_casts.front().last_roll), 4);
    CHECK(AvailableMana(world, {1}) == 11 + taken);
    CHECK(AvailableMana(world, {2}) == 4 - taken);
    CHECK(PreviewSpellCast(world, {2}, spell).lantern_mana == 0);
}
