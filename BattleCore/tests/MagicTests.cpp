#include "TestSupport.h"
#include "../src/MagicRules.h"
#include "JsonBindings.h"
#include "ReplayIo.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/Combat.h"
#include "battle/Magic.h"
#include "../src/MagicRules.h"
#include "doctest.h"
using namespace battle;

namespace {
Scenario CircleBattle() {
    auto scenario = test::Duel();
    const auto add_mage = [&](uint64_t id, MagicSchool school, float y, int team, bool circle) {
        UnitSpec mage;
        mage.id = {id};
        mage.independent_team = team;
        mage.pose.position = {-24.f, y, 0.f};
        scenario.units.push_back(mage);
        OfficerSpec officer{{id}, mage.id, 1};
        officer.magic_school = school;
        nlohmann::json encoded = officer;
        if (circle)
            encoded["magic_circle"] = true;
        scenario.officers.push_back(encoded.get<OfficerSpec>());
    };
    add_mage(3, MagicSchool::Fire, 0.f, 0, true);
    add_mage(4, MagicSchool::Air, 1.f, 0, true);
    add_mage(5, MagicSchool::Air, 2.f, 0, false);
    add_mage(6, MagicSchool::Air, 3.f, 1, true);
    for (uint64_t id = 7; id <= 12; ++id)
        add_mage(id, MagicSchool::Grave, 4.f + float(id - 7), 0, id != 12);
    return scenario;
}

Scenario MagicCircleRegiments() {
    auto scenario = test::Duel();
    for (int team = 0; team < 2; ++team) {
        RegimentSpec regiment;
        regiment.id = {3 + uint64_t(team)};
        regiment.team = team;
        regiment.pose.position = {-24.f, 8.f + float(team) * 10.f, 0.f};
        regiment.rally_point = regiment.pose.position;
        regiment.formation = {5, 1.8f, .3f, FormationShape::Circle};
        regiment.speed = 3.8f;
        regiment.disallow_testudo = true;
        scenario.regiments.push_back(regiment);
        constexpr MagicSchool power[]{MagicSchool::Fire, MagicSchool::Nature, MagicSchool::Air,
                                      MagicSchool::Water, MagicSchool::Illusion};
        for (size_t i = 0; i < 5; ++i) {
            UnitSpec mage;
            mage.id = {3 + 5 * uint64_t(team) + i};
            mage.regiment = regiment.id;
            mage.pose = regiment.pose;
            mage.pose.position = mage.pose.position + Forward(float(i) * (2.f * Pi / 5.f)) * 1.6f;
            mage.speed = 4.3f;
            scenario.units.push_back(mage);
            OfficerSpec officer{{mage.id.value}, mage.id, 1};
            officer.magic_school = team == 0 ? power[i] : MagicSchool::Grave;
            officer.magic_circle = true;
            scenario.officers.push_back(officer);
        }
    }
    return scenario;
}

void CheckMagicCircleFacesCenter(const World &world, std::span<const UnitId> roster) {
    REQUIRE(roster.size() == 5);
    Vec3 center;
    for (const auto id : roster)
        center = center + FindUnit(world, id)->pose.position;
    center = center * .2f;
    for (const auto id : roster) {
        CAPTURE(id.value);
        const auto &pose = FindUnit(world, id)->pose;
        auto inward = center - pose.position;
        inward.z = 0.f;
        REQUIRE(Length(inward) > .01f);
        CHECK(Dot(Forward(pose.yaw), inward) / Length(inward) > .99999f);
    }
}
} // namespace

TEST_CASE("combat.magic_wolf_weather_follows_the_formation_center") {
    auto built = CreateWorld(test::Duel(2), 42);
    REQUIRE(built);
    auto &world = built.value;
    auto &solo = world.units.emplace_back();
    solo.id = {5};
    auto &regiment = *FindRegiment(world, {1});
    auto &fringe = *FindUnit(world, {1});
    auto &rear = *FindUnit(world, {2});
    world.magic_effects = {{{5}, {}, SpellKind::BookWolfBlizzard, 200}};
    auto &effect = world.magic_effects.front();
    SUBCASE("Blizzard") {}
    SUBCASE("Wolf Satiety") { effect.spell = SpellKind::BookWolfSatiety; }

    regiment.pose.position.x = 2.f;
    fringe.pose.position.x = 0.f;
    rear.pose.position.x = 12.f;
    CHECK(MagicEffectHasModifiers(world, effect, regiment.id));
    CHECK(MagicEffectHasModifiers(world, effect, regiment.id, rear.id));
    CHECK(MagicEffectHasModifiers(world, effect, {}, rear.id));
    CHECK(MagicEffectHasModifiers(world, effect, {}, solo.id));

    regiment.pose.position.x = 12.f;
    CHECK_FALSE(MagicEffectHasModifiers(world, effect, regiment.id));
    CHECK_FALSE(MagicEffectHasModifiers(world, effect, regiment.id, fringe.id));
    CHECK_FALSE(MagicEffectHasModifiers(world, effect, {}, fringe.id));

    effect.spell = SpellKind::BookWolfBlizzard;
    effect.caster = fringe.id;
    effect.target = regiment.id;
    effect.unit = fringe.id;
    effect.result = -1;
    regiment.pose.position.x = 0.f;
    CHECK(MagicEffectHasModifiers(world, effect, {}, fringe.id));
    CHECK_FALSE(MagicEffectHasModifiers(world, effect, regiment.id));
    CHECK_FALSE(MagicEffectHasModifiers(world, effect, regiment.id, rear.id));
    CHECK_FALSE(MagicEffectHasModifiers(world, effect, {}, solo.id));
}

TEST_CASE("combat.magic_circle_faces_its_actual_center_at_spawn_and_idle") {
    auto scenario = MagicCircleRegiments();
    scenario.units[2].pose.position.x += .4f;
    scenario.units[7].pose.position.y += .4f;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    FlatNavigationService nav;
    for (const std::string_view stage : {"at spawn", "after idle step"}) {
        CAPTURE(stage);
        for (const auto anchor : {UnitId{3}, UnitId{8}})
            CheckMagicCircleFacesCenter(world, MagicCircleRoster(world, anchor));
        REQUIRE(Step(world, {}, {}, nav));
    }
}

TEST_CASE("combat.magic_circle_faces_center_through_regiment_march") {
    for (const auto anchor : {UnitId{3}, UnitId{8}}) {
        CAPTURE(anchor.value);
        auto built = CreateWorld(MagicCircleRegiments(), 42);
        REQUIRE(built);
        auto &world = built.value;
        const auto *regiment = FindRegiment(world, FindUnit(world, anchor)->regiment);
        const auto roster = MagicCircleRoster(world, anchor);
        const auto start = regiment->pose.position;
        Order march;
        march.id = {1};
        march.recipient = regiment->id;
        march.type = OrderType::MoveTo;
        march.point = start + Vec3{8.f, 0.f, 0.f};
        march.priority = PlayerOrderPriority;
        march.player_direct = true;
        REQUIRE(SubmitOrder(world, march) == Status::Ok);
        FlatNavigationService nav;
        for (int i = 0; i < 40; ++i) {
            REQUIRE(Step(world, {}, {}, nav));
            if (i % 10 == 0)
                CheckMagicCircleFacesCenter(world, roster);
        }
        CHECK(regiment->pose.position.x > start.x + .5f);
    }
}

TEST_CASE("combat.magic_circle_faces_center_during_automatic_casts") {
    auto scenario = MagicCircleRegiments();
    scenario.rules.automatic_magic = true;
    for (auto &mage : scenario.units)
        if (mage.regiment == RegimentId{3} || mage.regiment == RegimentId{4})
            mage.health = 100.f;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    FlatNavigationService nav;
    bool power_cast = false;
    bool death_cast = false;
    for (int i = 0; i < 40 && (!power_cast || !death_cast); ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &cast : world.magic_casts) {
            if (!cast.automatic || !cast.due_tick)
                continue;
            auto &seen = FindUnit(world, cast.caster)->regiment == RegimentId{3} ? power_cast : death_cast;
            if (!seen) {
                CheckMagicCircleFacesCenter(world, MagicCircleRoster(world, cast.caster));
                seen = true;
            }
        }
    }
    CHECK(power_cast);
    CHECK(death_cast);
}

TEST_CASE("combat.magic_circle_possession_moves_the_whole_dedicated_regiment") {
    for (const UnitId anchor : {UnitId{3}, UnitId{9}}) {
        CAPTURE(anchor.value);
        auto built = CreateWorld(MagicCircleRegiments(), 42);
        REQUIRE(built);
        auto &world = built.value;
        const auto *regiment = FindRegiment(world, FindUnit(world, anchor)->regiment);
        const auto roster = MagicCircleRoster(world, anchor);
        REQUIRE(roster.size() == 5);
        std::vector<Vec3> start;
        for (const auto member : roster)
            start.push_back(FindUnit(world, member)->pose.position);
        const auto initial_center = regiment->pose.position;
        const UnitId other = anchor.value == 3 ? UnitId{8} : UnitId{3};
        const auto other_position = FindUnit(world, other)->pose.position;
        Command acquire;
        acquire.kind = CommandKind::AcquireControl;
        acquire.unit = anchor;
        Command move;
        move.kind = CommandKind::MoveControlledUnit;
        move.unit = anchor;
        move.velocity = {2.f, 0.f, 0.f};
        FlatNavigationService nav;
        const CommandEnvelope enter{world.tick, 1, acquire};
        REQUIRE(Step(world, {&enter, 1}, {}, nav));
        Command face;
        face.kind = CommandKind::FaceControlledUnit;
        face.unit = anchor;
        face.pose.yaw = -.4f;
        const CommandEnvelope cursor{world.tick, 2, face};
        REQUIRE(Step(world, {&cursor, 1}, {}, nav));
        CheckMagicCircleFacesCenter(world, roster);
        const CommandEnvelope walk{world.tick, 3, move};
        REQUIRE(Step(world, {&walk, 1}, {}, nav));
        for (int i = 0; i < 9; ++i)
            REQUIRE(Step(world, {}, {}, nav));
        CheckMagicCircleFacesCenter(world, roster);
        CHECK(world.controlled == anchor);
        CHECK(regiment->pose.position.x == doctest::Approx(initial_center.x + 1.f));
        for (size_t i = 0; i < roster.size(); ++i) {
            const auto *member = FindUnit(world, roster[i]);
            CHECK(member->pose.position.x == doctest::Approx(start[i].x + 1.f));
            CHECK(member->pose.position.y == doctest::Approx(start[i].y));
            CHECK(CanDirectSpellCaster(world, member->id));
        }
        CHECK(FindUnit(world, other)->pose.position.x < other_position.x + .5f);
        move.velocity = {};
        const CommandEnvelope halt{world.tick, 4, move};
        REQUIRE(Step(world, {&halt, 1}, {}, nav));
        REQUIRE(Step(world, {}, {}, nav));
        CheckMagicCircleFacesCenter(world, roster);
        CHECK(regiment->pose.position.x == doctest::Approx(initial_center.x + 1.f));
        REQUIRE(ReleaseControl(world, anchor) == Status::Ok);
        CHECK_FALSE(world.controlled);
    }
}

TEST_CASE("combat.magic_circle_possession_stops_at_a_passage_narrower_than_the_regiment") {
    auto scenario = MagicCircleRegiments();
    scenario.obstacles.push_back({-20.f, -10.f, -18.f, 7.3f});
    scenario.obstacles.push_back({-20.f, 8.7f, -18.f, 15.f});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    const UnitId anchor{3};
    REQUIRE(AcquireControl(world, anchor) == Status::Ok);
    const auto roster = MagicCircleRoster(world, anchor);
    std::vector<Vec3> start;
    for (const auto id : roster)
        start.push_back(FindUnit(world, id)->pose.position);
    const auto *r = FindRegiment(world, {3});
    const auto initial_center = r->pose.position;
    Command move;
    move.kind = CommandKind::MoveControlledUnit;
    move.unit = anchor;
    move.velocity = {2.f, 0.f, 0.f};
    FlatNavigationService nav;
    const CommandEnvelope walk{world.tick, 1, move};
    REQUIRE(Step(world, {&walk, 1}, {}, nav));
    for (int i = 1; i < 80; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    const Vec3 advance = r->pose.position - initial_center;
    CHECK(advance.x > 1.f);
    CHECK(advance.x < 4.f);
    for (size_t i = 0; i < roster.size(); ++i) {
        const auto position = FindUnit(world, roster[i])->pose.position;
        CHECK(position.x == doctest::Approx(start[i].x + advance.x));
        CHECK(position.y == doctest::Approx(start[i].y));
    }
}

TEST_CASE("combat.magic_circle_possession_breaks_on_the_first_mage_casualty") {
    for (const UnitId anchor : {UnitId{3}, UnitId{8}}) {
        CAPTURE(anchor.value);
        auto scenario = MagicCircleRegiments();
        const RegimentId origin{anchor.value == 3 ? 3u : 4u};
        const int32_t team = anchor.value == 3 ? 0 : 1;
        auto &hierarchy = scenario.command_setup.emplace().hierarchy;
        hierarchy.nodes = {
            {.id = {20}, .level = command::Level::Group, .team = team, .children = {{21}}},
            {.id = {21}, .parent = {20}, .level = command::Level::Regiment, .team = team,
             .commander = {anchor.value}, .succession = {{anchor.value + 1}}, .regiment = origin}};
        hierarchy.officers.push_back({.officer = {anchor.value}});
        auto built = CreateWorld(scenario, 42);
        REQUIRE(built);
        auto &world = built.value;
        const auto roster = MagicCircleRoster(world, anchor);
        REQUIRE(AcquireControl(world, anchor) == Status::Ok);
        FlatNavigationService nav;
        Command move;
        move.kind = CommandKind::MoveControlledUnit;
        move.unit = anchor;
        move.velocity = {2.f, 0.f, 0.f};
        const CommandEnvelope walk{world.tick, 1, move};
        REQUIRE(Step(world, {&walk, 1}, {}, nav));
        CHECK(CanDirectSpellCaster(world, roster[1]));
        world.attacks.push_back({{world.next_event_id++}, {2}, roster.back(), world.tick + 1, 5.f, true, 100.f, true});
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE_FALSE(FindUnit(world, roster.back())->alive);
        CHECK(world.controlled == anchor);
        CHECK(CanDirectSpellCaster(world, anchor));
        CHECK_FALSE(CanDirectSpellCaster(world, roster[1]));
        const auto *r = FindRegiment(world, origin);
        CHECK(r->units.empty());
        for (const auto id : std::span(roster).first(4)) {
            const auto &mage = *FindUnit(world, id);
            CHECK_FALSE(bool(mage.regiment));
            CHECK(UnitTeam(world, mage) == team);
            CHECK(MagicCircleRoster(world, id).empty());
            CHECK(AvailableMana(world, id) == 0);
        }
        const auto center = r->pose.position;
        const auto leader = FindUnit(world, anchor)->pose.position;
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(FindUnit(world, anchor)->pose.position.x > leader.x + .05f);
        CHECK(Forward(FindUnit(world, anchor)->pose.yaw).x > .99999f);
        CHECK(r->pose.position == center);
        const auto replay = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
        INFO((replay.diagnostics.empty() ? "" : replay.diagnostics.front().message));
        REQUIRE(replay);
        CHECK(StateHash(replay.value) == StateHash(world));
        const auto *first = FindUnit(world, roster[1]);
        const auto *second = FindUnit(world, roster[2]);
        const auto cluster = Distance(first->pose.position, second->pose.position);
        world.scenario.rules.automatic_magic = true;
        for (int tick = 0; tick != 150; ++tick)
            AdvanceAutomaticMagicSupport(world, .05f, nav);
        CHECK(Distance(first->pose.position, second->pose.position) > cluster + 1.f);
        CHECK(world.controlled == anchor);
        if (team == 0) {
            world.tick += MagicCycleTicks(world);
            for (const auto id : std::span(roster).first(4))
                CHECK(AvailableMana(world, id) == 1);
        }
    }
}

TEST_CASE("combat.magic_circle_possession_ignores_compressed_members_but_stops_at_other_bodies") {
    auto scenario = MagicCircleRegiments();
    scenario.rules.local_melee = true;
    const auto front = scenario.units[2].pose.position;
    scenario.units[3].pose.position = front + Vec3{.12f, 0.f, 0.f};
    scenario.regiments[0].pose.position = front + Vec3{1.25f, 0.f, 0.f};
    scenario.units[0].pose = scenario.regiments[0].pose;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    const UnitId anchor{3};
    REQUIRE(AcquireControl(world, anchor) == Status::Ok);
    const auto *r = FindRegiment(world, {3});
    const auto initial_center = r->pose.position;
    const auto roster = MagicCircleRoster(world, anchor);
    std::vector<Vec3> start;
    for (const auto id : roster)
        start.push_back(FindUnit(world, id)->pose.position);

    Command move;
    move.kind = CommandKind::MoveControlledUnit;
    move.unit = anchor;
    move.velocity = {2.f, 0.f, 0.f};
    FlatNavigationService nav;
    const CommandEnvelope walk{world.tick, 1, move};
    REQUIRE(Step(world, {&walk, 1}, {}, nav));
    CHECK(r->pose.position.x == doctest::Approx(initial_center.x + .1f));
    // The officer is steering the whole circle. An allied file should not
    // step aside as though the leader were walking through it alone.
    CHECK(FindUnit(world, {1})->pose.position == scenario.units[0].pose.position);
    for (int i = 1; i < 15; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    const Vec3 advance = r->pose.position - initial_center;
    CHECK(advance.x > .25f);
    CHECK(advance.x < .85f);
    for (size_t i = 0; i < roster.size(); ++i)
        CHECK(Distance(FindUnit(world, roster[i])->pose.position, start[i] + advance) < .001f);
}

TEST_CASE("combat.magic_circle_delegates_spells_across_snapshot_and_cancels_when_control_leaves") {
    auto built = CreateWorld(CircleBattle(), 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {3}) == Status::Ok);
    CHECK(CanDirectSpellCaster(world, {3}));
    CHECK(CanDirectSpellCaster(world, {4}));
    CHECK_FALSE(CanDirectSpellCaster(world, {5}));
    CHECK_FALSE(CanDirectSpellCaster(world, {6}));
    CHECK_FALSE(CanDirectSpellCaster(world, {7}));
    auto distant = world;
    FindUnit(distant, {4})->pose.position.x += 15.f;
    CHECK_FALSE(CanDirectSpellCaster(distant, {4}));
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.spell = SpellKind::BookAirHaste;
    cast.regiment = {1};
    FlatNavigationService nav;
    int serial = 0;
    for (const UnitId invalid : {UnitId{5}, UnitId{6}}) {
        cast.unit = invalid;
        const CommandEnvelope input{world.tick, uint64_t(++serial), cast};
        REQUIRE(Step(world, {&input, 1}, {}, nav));
        CHECK(world.magic_casts.empty());
    }

    cast.unit = {4};
    const CommandEnvelope input{world.tick, uint64_t(++serial), cast};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    REQUIRE(world.magic_casts.front().due_tick);
    CHECK(world.controlled == UnitId{3});

    test::TempDir temp;
    const auto path = temp.path / "circle-cast.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    auto restored = io::LoadSnapshot(path);
    REQUIRE(restored);
    CHECK(StateHash(restored.value.state) == StateHash(world));
    const std::vector<UnitId> roster{{3}, {4}};
    CHECK(MagicCircleRoster(restored.value.state, {4}) == roster);
    CHECK(MagicCircleRoster(restored.value.state, {5}).empty());
    auto unmarked = world;
    unmarked.officers.front().magic_circle = false;
    CHECK(StateHash(unmarked) != StateHash(world));
    const auto due = world.magic_casts.front().due_tick;
    while (restored.value.state.tick < due)
        REQUIRE(Step(restored.value.state, {}, {}, nav));
    CHECK(restored.value.state.magic_casts.front().last_succeeded);
    CHECK(restored.value.state.controlled == UnitId{3});

    REQUIRE(AcquireControl(world, {7}) == Status::Ok);
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(world.magic_casts.front().due_tick == 0);
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::SpellResolved && event.source == UnitId{4} &&
               event.reason == "spell cancelled";
    }));
}

TEST_CASE("combat.magic_circle_moves_together_with_spacing_and_stops") {
    auto built = CreateWorld(CircleBattle(), 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {4}) == Status::Ok);
    const Vec3 start = FindUnit(world, {3})->pose.position;
    Command move;
    move.kind = CommandKind::MoveControlledUnit;
    move.unit = {4};
    move.velocity = {2.f, 0.f, 0.f};
    FlatNavigationService nav;
    const CommandEnvelope start_move{0, 1, move};
    REQUIRE(Step(world, {&start_move, 1}, {}, nav));
    for (int i = 0; i < 10; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    const Vec3 follower = FindUnit(world, {3})->pose.position;
    CHECK(follower.x > start.x + .5f);
    CHECK(Distance(follower, FindUnit(world, {4})->pose.position) == doctest::Approx(1.f));
    CHECK(FindUnit(world, {5})->pose.position.x == start.x);
    CHECK(FindUnit(world, {6})->pose.position.x == start.x);
    CHECK(FindUnit(world, {7})->pose.position.x == start.x);
    CHECK(FindUnit(world, {3})->control == ControlMode::FormationControlled);

    move.velocity = {};
    const CommandEnvelope stop_move{world.tick, 2, move};
    REQUIRE(Step(world, {&stop_move, 1}, {}, nav));
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindUnit(world, {3})->pose.position == follower);
}

TEST_CASE("combat.magic_circle_regroups_when_the_leader_waits") {
    auto scenario = CircleBattle();
    scenario.units[2].speed = 1.f;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {4}) == Status::Ok);
    const Vec3 start = FindUnit(world, {3})->pose.position;
    Command move;
    move.kind = CommandKind::MoveControlledUnit;
    move.unit = {4};
    move.velocity = {2.f, 0.f, 0.f};
    FlatNavigationService nav;
    const CommandEnvelope start_move{0, 1, move};
    REQUIRE(Step(world, {&start_move, 1}, {}, nav));
    for (int i = 0; i < 10; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    const Vec3 lagging = FindUnit(world, {3})->pose.position;
    CHECK(lagging.x == doctest::Approx(start.x + .55f));

    move.velocity = {};
    const CommandEnvelope stop_move{world.tick, 2, move};
    REQUIRE(Step(world, {&stop_move, 1}, {}, nav));
    for (int i = 0; i < 15; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    const Vec3 regrouped = FindUnit(world, {3})->pose.position;
    CHECK(regrouped.x == doctest::Approx(start.x + 1.1f));
    CHECK(Distance(regrouped, FindUnit(world, {4})->pose.position) == doctest::Approx(1.f));
}

TEST_CASE("combat.magic_circle_follows_the_leader_across_a_narrow_crossing") {
    auto scenario = CircleBattle();
    scenario.obstacles.push_back({-23.f, -20.f, -21.f, .2f});
    scenario.obstacles.push_back({-23.f, 1.8f, -21.f, 20.f});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {4}) == Status::Ok);
    const GridNavigationService nav(scenario.obstacles, .5f, 160, 81, {-50.f, -20.f, 0.f});
    Command move;
    move.kind = CommandKind::MoveControlledUnit;
    move.unit = {4};
    move.velocity = {2.f, 0.f, 0.f};
    const CommandEnvelope start{0, 1, move};
    REQUIRE(Step(world, {&start, 1}, {}, nav));
    for (int i = 1; i < 60; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    move.velocity = {};
    const CommandEnvelope stop{world.tick, 2, move};
    REQUIRE(Step(world, {&stop, 1}, {}, nav));
    for (int i = 0; i < 80; ++i)
        REQUIRE(Step(world, {}, {}, nav));

    const auto *leader = FindUnit(world, {4});
    const auto *follower = FindUnit(world, {3});
    REQUIRE(leader->pose.position.x > -20.f);
    CHECK(follower->pose.position.x == doctest::Approx(leader->pose.position.x));
    CHECK(follower->pose.position.y == doctest::Approx(0.f));
}

TEST_CASE("combat.magic_circle_requires_its_own_five_living_mages") {
    auto built = CreateWorld(CircleBattle(), 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {7}) == Status::Ok);
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {7};
    cast.regiment = {1};
    cast.spell = SpellKind::BookGraveMagicNet;
    REQUIRE(CanTargetSpell(world, cast));
    world.attacks.push_back({{world.next_event_id++}, {2}, {11}, 1, 5.f, true, 100.f, true});
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE_FALSE(FindUnit(world, {11})->alive);
    const std::vector<UnitId> roster{{7}, {8}, {9}, {10}, {11}};
    CHECK(MagicCircleRoster(world, {11}) == roster);
    CHECK_FALSE(CanDirectSpellCaster(world, {11}));
    CHECK_FALSE(CanTargetSpell(world, cast));
}

TEST_CASE("combat.magic_windup_recovery_and_snapshot") {
    auto scenario = test::Duel();
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.front().magic_school = MagicSchool::Crown;
    scenario.units.front().d20 = D20Profile{3, 12};
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    FlatNavigationService nav;
    Command spell;
    spell.kind = CommandKind::CastSpell;
    spell.unit = {1};
    spell.regiment = {2};
    spell.spell = SpellKind::Ward;
    CommandEnvelope input{0, 1, spell};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    CHECK(world.magic_casts.empty());
    input = {world.tick, 2, spell};
    input.command.regiment = {1};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    const auto due = world.magic_casts.front().due_tick;
    CHECK(due == input.tick + 20);
    test::TempDir temp;
    const auto path = temp.path / "casting.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    auto restored = io::LoadSnapshot(path);
    REQUIRE(restored);
    CHECK(StateHash(restored.value.state) == StateHash(world));
    while (world.tick + 1 < due)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(world.magic_casts.front().last_roll == 0);
    REQUIRE(Step(world, {}, {}, nav));
    const auto &cast = world.magic_casts.front();
    CHECK(cast.last_roll >= 1);
    CHECK(cast.last_roll <= 20);
    CHECK(cast.due_tick == 0);
    CHECK(cast.ready_tick == due + 120);
    CHECK(world.tick == due);
    CHECK(std::ranges::any_of(world.events, [&](const auto &event) {
        return event.kind == EventKind::SpellResolved && event.source == cast.caster &&
               event.regiment == cast.target && event.due_tick == due &&
               event.amount == float(cast.last_roll) && event.hit == cast.last_succeeded;
    }));
    input = {world.tick, 3, input.command};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    CHECK(world.magic_casts.front().due_tick == 0);
}

TEST_CASE("combat.magic_rejects_historical_officer_and_cancels_when_control_ends") {
    auto scenario = test::Duel();
    scenario.officers.push_back({{1}, {1}, 1});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    Command spell;
    spell.kind = CommandKind::CastSpell;
    spell.unit = {1};
    spell.regiment = {1};
    CommandEnvelope input{0, 1, spell};
    FlatNavigationService nav;
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    CHECK(world.magic_casts.empty());

    scenario.officers.front().magic_school = MagicSchool::Crown;
    built = CreateWorld(scenario, 42);
    REQUIRE(built);
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.front().due_tick);
    REQUIRE(ReleaseControl(world, {1}) == Status::Ok);
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(world.magic_casts.front().due_tick == 0);
    CHECK(world.magic_casts.front().last_roll == 0);
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::SpellResolved && event.reason == "spell cancelled";
    }));
}

TEST_CASE("combat.d20_defense_checks_normal_melee_launches") {
    auto scenario = test::Duel();
    scenario.regiments[0].pose.position.x = 0.f;
    scenario.regiments[1].pose.position.x = 1.f;
    scenario.units[0].pose = scenario.regiments[0].pose;
    scenario.units[1].pose = scenario.regiments[1].pose;
    const auto primary_launch_hits = [&](const Scenario &spec) {
        auto built = CreateWorld(spec, 42);
        REQUIRE(built);
        std::vector<BattleEvent> attacks;
        BuildCombatEvents(built.value, attacks);
        const auto launch = std::ranges::find(attacks, UnitId{1}, &BattleEvent::source);
        REQUIRE(launch != attacks.end());
        return launch->hit;
    };
    CHECK(primary_launch_hits(scenario));
    scenario.units[0].d20 = D20Profile{0, 10};
    CHECK(primary_launch_hits(scenario));
    scenario.units[1].d20 = D20Profile{0, 21};
    CHECK_FALSE(primary_launch_hits(scenario));
    scenario.units[1].d20->defense = 1;
    CHECK(primary_launch_hits(scenario));
}

TEST_CASE("combat.magic_effects_apply_only_when_the_D20_check_succeeds") {
    auto scenario = test::Duel();
    scenario.officers.push_back({{1}, {1}, 1});
    auto &mage = scenario.officers.front();
    Command spell;
    spell.kind = CommandKind::CastSpell;
    spell.unit = mage.unit;
    uint64_t seed = 42;
    SUBCASE("Mend restores living health up to the initial maximum") {
        mage.magic_school = MagicSchool::Crown;
        spell.regiment = {1};
        spell.spell = SpellKind::Mend;
    }
    SUBCASE("Dread lowers enemy morale on a successful check") {
        mage.magic_school = MagicSchool::Grave;
        spell.regiment = {2};
        spell.spell = SpellKind::Dread;
        seed = 0;
    }
    SUBCASE("Dread leaves enemy morale alone on a failed check") {
        mage.magic_school = MagicSchool::Grave;
        spell.regiment = {2};
        spell.spell = SpellKind::Dread;
    }

    auto built = CreateWorld(scenario, seed);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, mage.unit) == Status::Ok);
    FindUnit(world, mage.unit)->health = .8f;
    FlatNavigationService nav;
    const CommandEnvelope input{0, 1, spell};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    while (world.tick < 20)
        REQUIRE(Step(world, {}, {}, nav));
    const auto &cast = world.magic_casts.front();
    if (spell.spell == SpellKind::Mend) {
        CHECK(cast.last_succeeded);
        CHECK(FindUnit(world, mage.unit)->health == 1.f);
    } else {
        const bool succeeded = seed == 0;
        CHECK(cast.last_succeeded == succeeded);
        CHECK(FindRegiment(world, spell.regiment)->morale == doctest::Approx(succeeded ? .76f : 1.f));
    }
}

TEST_CASE("combat.fire_bolt_records_the_defender_resistance_roll") {
    auto scenario = test::Duel(2);
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.front().magic_school = MagicSchool::Fire;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    Command spell;
    spell.kind = CommandKind::CastSpell;
    spell.unit = {1};
    spell.regiment = {2};
    spell.spell = SpellKind::FireBolt;
    const CommandEnvelope input{0, 1, spell};
    FlatNavigationService nav;
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    while (world.tick < 19)
        REQUIRE(Step(world, {}, {}, nav));
    const auto hash_before_preview = StateHash(world);
    const auto preview = PreviewFireBoltTarget(world, spell.unit, spell.regiment);
    CHECK(preview != UnitId{});
    CHECK(StateHash(world) == hash_before_preview);
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(std::ranges::any_of(world.events, [&](const auto &event) {
        return event.kind == EventKind::SpellResolved && event.target == preview;
    }));
    const auto &cast = world.magic_casts.front();
    CHECK(cast.last_roll >= 1);
    CHECK(cast.last_roll <= 20);
    CHECK(cast.last_roll_is_resistance);
    CHECK(cast.last_threshold == 10);
    CHECK(cast.last_succeeded == (cast.last_roll > 10));
    CHECK(world.regiments[1].units.size() == (cast.last_succeeded ? 1 : 2));
}

TEST_CASE("combat.magic_reference_card_costs_and_upkeep") {
    struct Expected {
        SpellKind spell;
        int cost;
        int upkeep;
        float range;
        int power;
    };
    constexpr Expected Reference[] = {
        {SpellKind::GraveRaise, 1, 0, 240.f, 0},
        {SpellKind::GraveGloom, 3, 0, 150.f, 0},
        {SpellKind::GraveSurge, 3, 0, 150.f, 0},
        {SpellKind::FireBolt, 1, 0, 120.f, 0},
        {SpellKind::FireRing, 3, 0, 90.f, 0},
        {SpellKind::FireEdge, 4, 0, 90.f, 0},
        {SpellKind::NatureSnare, 1, 0, 120.f, 1},
        {SpellKind::NatureBark, 3, 1, 90.f, 0},
        {SpellKind::NatureBear, 8, 1, 60.f, 0},
    };
    for (const auto &expected : Reference) {
        const auto *spell = FindSpellSpec(expected.spell);
        REQUIRE(spell);
        CHECK(spell->mana_cost == expected.cost);
        CHECK(spell->upkeep == expected.upkeep);
        CHECK(FindBookSpell(expected.spell)->spec.range_m * 3.f == expected.range);
        CHECK(spell->range_m == expected.range);
        CHECK(spell->power == expected.power);
    }
}

TEST_CASE("combat.magic_book_expands_the_three_existing_schools") {
    CHECK(SpellsForSchool(MagicSchool::Fire).size() == 9);
    CHECK(SpellsForSchool(MagicSchool::Nature).size() == 9);
    CHECK(SpellsForSchool(MagicSchool::Grave).size() == 16);
}

TEST_CASE("combat.magic_staffs_use_their_own_spell_lists") {
    const auto lightning = SpellsForSchool(MagicSchool::Thunder);
    REQUIRE(lightning.size() == 1);
    CHECK(lightning.front() == SpellKind::BookThunderLightning);
    const auto *card = FindBookSpell(lightning.front());
    REQUIRE(card);
    CHECK(card->id == "thunder_lightning");
    CHECK(card->page == 85);
    CHECK(card->spec.mana_cost == 3);
    CHECK(card->check == BookCheck::Resistance);
    CHECK(FindSpellSpec(lightning.front())->range_m == 90.f);

    const auto catalog = SpellsForSchool(MagicSchool::Absolute);
    constexpr std::array schools{MagicSchool::Fire, MagicSchool::Air, MagicSchool::Illusion,
        MagicSchool::Nature, MagicSchool::Water};
    for (const auto &candidate : AllBookSpells()) {
        const bool eligible = std::ranges::find(schools, candidate.spec.school) != schools.end() &&
            candidate.spec.mana_cost <= 3 && !candidate.circle_only;
        CHECK(std::ranges::count(catalog, candidate.spell) == int(eligible));
    }
    CHECK(catalog.size() > 5);

    auto scenario = MagicCircleRegiments();
    for (const auto staff : {MagicSchool::Thunder, MagicSchool::Absolute}) {
        scenario.officers.front().magic_school = staff;
        CHECK_FALSE(CreateWorld(scenario, 42));
    }
}

TEST_CASE("combat.magic_staffs_thunder_targets_the_selected_fighter_and_checks_resistance") {
    for (const int resistance : {0, 20}) {
        CAPTURE(resistance);
        auto scenario = test::Duel(3);
        scenario.officers.push_back({{1}, {1}, 1});
        scenario.officers.front().magic_school = MagicSchool::Thunder;
        scenario.officers.front().simplification_medallion = true;
        scenario.obstacles.push_back({-1.f, -5.f, 1.f, 5.f, true});
        constexpr UnitId victim{6};
        scenario.units.back().d20 = D20Profile{};
        scenario.units.back().d20->magic_resistance = resistance;
        auto built = CreateWorld(scenario, 42);
        REQUIRE(built);
        auto &world = built.value;
        REQUIRE(AcquireControl(world, {1}) == Status::Ok);
        Command cast{};
        cast.kind = CommandKind::CastSpell;
        cast.unit = {1};
        cast.regiment = {2};
        cast.target = victim;
        cast.spell = SpellKind::BookThunderLightning;
        CHECK_FALSE(HasSpellSchool(world, {1}, SpellKind::FireBolt));
        CHECK(CanTargetSpell(world, cast.unit, cast.regiment, cast.spell));
        REQUIRE(CanTargetSpell(world, cast));
        FlatNavigationService nav;
        const CommandEnvelope input{0, 1, cast};
        REQUIRE(Step(world, {&input, 1}, {}, nav));
        REQUIRE(world.magic_casts.size() == 1);
        CHECK(world.magic_casts.front().selected_unit == victim);
        CHECK(AvailableMana(world, {1}) == 0);

        auto encoded = nlohmann::json(Capture(world));
        auto restored = Restore(encoded.get<Snapshot>());
        REQUIRE(restored);
        CHECK(restored.value.officers.front().simplification_medallion);
        CHECK(StateHash(restored.value) == StateHash(world));
        while (world.magic_casts.front().due_tick)
            REQUIRE(Step(world, {}, {}, nav));
        const auto &result = world.magic_casts.front();
        CHECK(result.last_succeeded == (resistance == 0));
        CHECK(result.last_roll_is_resistance);
        CHECK(result.last_threshold == resistance);
        CHECK(FindUnit(world, victim)->alive == (resistance == 20));
        CHECK(FindUnit(world, {4})->alive);
        CHECK(FindUnit(world, {5})->alive);
    }
}

TEST_CASE("combat.magic_staffs_absolute_uses_discounted_casts_and_printed_eligibility") {
    auto scenario = test::Duel();
    auto &officer = scenario.officers.emplace_back(OfficerSpec{{1}, {1}, 1});
    officer.magic_school = MagicSchool::Absolute;
    officer.simplification_medallion = true;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    CHECK(HasSpellSchool(world, {1}, SpellKind::BookAirHaste));
    CHECK_FALSE(HasSpellSchool(world, {1}, SpellKind::FireEdge));
    CHECK_FALSE(HasSpellSchool(world, {1}, SpellKind::BookThunderLightning));
    CHECK(PreviewSpellCast(world, {1}, SpellKind::FireBolt).mana_cost == 1);
    CHECK(PreviewSpellCast(world, {1}, SpellKind::BookAirDispel, SpellBoost::Power, 1).mana_cost == 3);
    constexpr auto cast_spell = SpellKind::BookWaterMirrorArmor;
    CHECK(PreviewSpellCast(world, {1}, cast_spell).mana_cost == 2);
    auto burdened = world;
    burdened.magic_effects.push_back({{2}, {}, SpellKind::BookWaterDoubleBurden, 200, 0, {}, {1}});
    CHECK(PreviewSpellCast(burdened, {1}, cast_spell).mana_cost == 4);
    auto plain = scenario;
    plain.officers.front().simplification_medallion = false;
    auto plain_world = CreateWorld(plain, 42);
    REQUIRE(plain_world);
    CHECK(StateHash(plain_world.value) != StateHash(world));
    const nlohmann::json encoded = plain.officers.front();
    CHECK_FALSE(encoded.contains("simplification_medallion"));
    CHECK_FALSE(encoded.get<OfficerSpec>().simplification_medallion);

    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    Command cast{};
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {1};
    cast.spell = cast_spell;
    REQUIRE(CanTargetSpell(world, cast));
    FlatNavigationService nav;
    const CommandEnvelope input{0, 1, cast};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    CHECK(AvailableMana(world, {1}) == 0);
    while (world.magic_casts.front().due_tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(world.magic_effects.size() == 1);
    CHECK(world.magic_effects.front().spell == cast_spell);
    CHECK(Restore(Capture(world)));
}
TEST_CASE("combat.magic_book_owns_each_card_in_exactly_one_school") {
    constexpr std::array schools{MagicSchool::Fire, MagicSchool::Air, MagicSchool::Illusion, MagicSchool::Nature,
        MagicSchool::Water, MagicSchool::Grave, MagicSchool::Wolf, MagicSchool::Tiger, MagicSchool::Aurochs, MagicSchool::Time};
    const auto book = AllBookSpells();
    REQUIRE(book.size() == 85);
    for (const auto &card : book) {
        CHECK(FindBookSpell(card.spell) == &card);
        CHECK(std::ranges::count(book, card.id, &BookSpellSpec::id) == 1);
        CHECK(!card.name.empty());
        if (card.spell != SpellKind::BookThunderLightning)
            CHECK((card.spec.school == MagicSchool::Time ? card.page == 0 : card.page >= 90));
        const auto school_spells = SpellsForSchool(card.spec.school);
        CHECK(std::ranges::count(school_spells, card.spell) == 1);
        const auto *spec = FindSpellSpec(card.spell);
        REQUIRE(spec);
        CHECK(spec->mana_cost == card.spec.mana_cost);
    }
    for (size_t i = 0; i < schools.size(); ++i)
        CHECK(SpellsForSchool(schools[i]).size() == (i < 5 ? 9 : i == 5 ? 16 : i == 9 ? 8 : 5));
}

TEST_CASE("combat.magic_book_resolves_every_card_through_a_player_command") {
    for (const auto &card : AllBookSpells()) {
        // Time reactions and fallen figures need separate fixtures (TimeMagicTests.cpp).
        if (card.spec.school == MagicSchool::Time)
            continue;
        CAPTURE(card.id);
        auto scenario = test::Duel(8);
        for (auto &regiment : scenario.regiments) {
            regiment.pose.position.x *= .6f;
            regiment.formation.columns = 4;
        }
        for (auto &unit : scenario.units)
            unit.pose.position.x *= .6f;
        for (uint64_t id = 1; id <= 5; ++id) {
            scenario.officers.push_back({{id}, {id}, 1});
            scenario.officers.back().magic_school = card.spec.school;
            scenario.officers.back().magic_circle = card.circle_only;
        }
        scenario.officers.push_back({{7}, {7}, 2});
        scenario.officers.push_back({{9}, {9}, 1});
        scenario.officers.back().magic_school = MagicSchool::Fire;
        scenario.units[5].raiseable_skeleton = true;
        scenario.units[6].raiseable_skeleton = true;
        if (card.spell == SpellKind::BookTigerFlamingArrows ||
            card.spell == SpellKind::BookWaterAccuracy) {
            scenario.units[7].archer = true;
            scenario.units[7].ranged_weapon = RangedWeapon::Bow;
            scenario.units[7].ammunition = 4;
        }
        if (card.spec.target == SpellTarget::Structure) {
            scenario.fortress = MarchFortress{{10.f, 0.f, 0.f}, 10.f, 12.f, .8f, 4.8f};
            scenario.fortress->defending_team = 1;
            scenario.siege_segments = {{{-.8f, -1.f, .8f, 1.f, false}, SiegeSegmentKind::Wall}};
        }

        const bool shaman = IsShamanSchool(card.spec.school);
        // The first mana roll is three at seed 42 and six at seed 8.
        auto built = CreateWorld(scenario, shaman && card.spec.mana_cost > 3 ? 8 : 42);
        REQUIRE(built);
        auto &world = built.value;
        REQUIRE(AcquireControl(world, {1}) == Status::Ok);
        FlatNavigationService nav;
        if (card.spec.target == SpellTarget::FallenAlly) {
            const UnitId casualty = card.spell == SpellKind::GraveRaise ? UnitId{6} : UnitId{7};
            world.attacks.push_back({{world.next_event_id++}, {9}, casualty, 1, 5.f, true, 50.f, true});
            REQUIRE(Step(world, {}, {}, nav));
            REQUIRE_FALSE(FindUnit(world, casualty)->alive);
        }
        if (!shaman)
            FindUnit(world, {1})->magic_mana_adjustment = 30;
        const auto kind = card.spec.target;
        const bool enemy = kind == SpellTarget::Enemy || kind == SpellTarget::HeroEnemy ||
                           kind == SpellTarget::ArmyEnemy;
        Command cast{};
        cast.kind = CommandKind::CastSpell;
        cast.unit = {1};
        cast.spell = card.spell;
        cast.regiment = {enemy ? 2u : 1u};
        cast.pose.position = {6.f, 0.f, 0.f};
        cast.siege_segment = kind == SpellTarget::Structure ? 1u : 0u;
        if (kind == SpellTarget::HeroEnemy || kind == SpellTarget::HeroAlly || kind == SpellTarget::HeroAny)
            cast.target = {enemy ? 9u : 2u};

        const auto mana_before_cast = AvailableMana(world, {1});
        REQUIRE(CanTargetSpell(world, cast));
        const CommandEnvelope input{world.tick, 1, cast};
        REQUIRE(Step(world, {&input, 1}, {}, nav));
        REQUIRE(world.magic_casts.size() == 1);
        CHECK(AvailableMana(world, {1}) == mana_before_cast - card.spec.mana_cost);
        const Tick due = input.tick + MagicWindupTicks +
            (card.spell == SpellKind::BookGraveWingedDemon ? WingedDemonContactDelayTicks : 0);
        while (world.tick < due)
            REQUIRE(Step(world, {}, {}, nav));
        CHECK(world.magic_casts.front().due_tick == 0);
        CHECK(std::ranges::any_of(world.events, [&](const BattleEvent &event) {
            return event.kind == EventKind::SpellResolved && event.source == cast.unit &&
                   event.tick == due && (event.reason == "spell succeeded" || event.reason == "spell failed");
        }));
        CHECK(Restore(Capture(world)));
    }
}

TEST_CASE("combat.magic_book_ground_cast_keeps_its_point_when_loading") {
    auto scenario = test::Duel(2);
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.front().magic_school = MagicSchool::Fire;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    FindUnit(world, {1})->magic_mana_adjustment = 2;
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.spell = SpellKind::BookFireWall;
    cast.pose.position = {0.f, 3.f, 0.f};
    REQUIRE(CanTargetSpell(world, cast));
    FlatNavigationService nav;
    const CommandEnvelope input{0, 1, cast};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    test::TempDir temp;
    const auto path = temp.path / "wall-cast.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    auto loaded = io::LoadSnapshot(path);
    REQUIRE(loaded);
    CHECK(StateHash(loaded.value.state) == StateHash(world));
    const Tick due = world.magic_casts.front().due_tick;
    while (world.tick < due) {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(Step(loaded.value.state, {}, {}, nav));
    }
    CHECK(StateHash(loaded.value.state) == StateHash(world));
    CHECK(world.magic_casts.front().last_succeeded);
    REQUIRE(world.magic_effects.size() == 1);
    CHECK(world.magic_effects.front().location == cast.pose.position);
}

TEST_CASE("combat.magic_book_fire_wall_blocks_movement_and_burns_late_arrivals") {
    auto scenario = test::Duel(2);
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.back().magic_school = MagicSchool::Fire;
    for (size_t i = 2; i < scenario.units.size(); ++i) {
        scenario.units[i].d20.emplace();
        scenario.units[i].d20->magic_resistance = 0;
    }
    UnitSpec mage;
    mage.id = {5};
    mage.independent_team = 1;
    mage.pose.position = {14.f, 4.f, 0.f};
    scenario.units.push_back(mage);
    scenario.officers.push_back({{5}, {5}, 1});
    scenario.officers.back().magic_school = MagicSchool::Grave;
    scenario.officers.push_back({{3}, {3}, 2});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    FlatNavigationService nav;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    FindUnit(world, {1})->magic_mana_adjustment = 10;
    Command wall;
    wall.kind = CommandKind::CastSpell;
    wall.unit = {1};
    wall.spell = SpellKind::BookFireWall;
    wall.pose.position = {0.f, 5.f, 0.f};
    const CommandEnvelope cast_wall{0, 1, wall};
    REQUIRE(Step(world, {&cast_wall, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    while (world.magic_casts.front().due_tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(world.magic_effects.size() == 1);
    REQUIRE(FindUnit(world, {3})->alive);
    REQUIRE(FindUnit(world, {4})->alive);

    SUBCASE("controlled soldier stops outside the wall") {
        REQUIRE(AcquireControl(world, {3}) == Status::Ok);
        auto *soldier = FindUnit(world, {3});
        soldier->pose.position = {0.f, 6.05f, 0.f};
        Command move;
        move.kind = CommandKind::MoveControlledUnit;
        move.unit = {3};
        move.velocity = {0.f, -2.f, 0.f};
        const CommandEnvelope enter{world.tick, 2, move};
        REQUIRE(Step(world, {&enter, 1}, {}, nav));
        CHECK(soldier->alive);
        CHECK(soldier->pose.position.y > 6.f);
        CHECK(FindUnit(world, {4})->alive);
    }
    SUBCASE("materializes inside instead of walking through") {
        REQUIRE(AcquireControl(world, {5}) == Status::Ok);
        FindUnit(world, {5})->magic_mana_adjustment = 10;
        FindUnit(world, {3})->pose.position = {20.f, 5.f, 0.f};
        FindUnit(world, {3})->speed = .001f;
        Command teleport;
        teleport.kind = CommandKind::CastSpell;
        teleport.unit = {5};
        teleport.regiment = {2};
        teleport.target = {3};
        teleport.spell = SpellKind::BookGraveDemonPortal;
        teleport.pose.position = wall.pose.position;
        const CommandEnvelope input{world.tick, 2, teleport};
        REQUIRE(Step(world, {&input, 1}, {}, nav));
        REQUIRE(world.magic_casts.size() == 2);
        while (world.magic_casts.back().due_tick)
            REQUIRE(Step(world, {}, {}, nav));
        CHECK(world.magic_casts.back().last_succeeded);
        CHECK_FALSE(FindUnit(world, {3})->alive);
        CHECK(FindUnit(world, {4})->alive);
    }
}

TEST_CASE("combat.magic_book_totem_uses_six_sided_roll") {
    auto scenario = test::Duel(2);
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.front().magic_school = MagicSchool::Tiger;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {1};
    cast.spell = SpellKind::BookTigerCatEyes;
    FlatNavigationService nav;
    const CommandEnvelope input{0, 1, cast};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    while (world.magic_casts.front().due_tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(world.magic_casts.front().last_die == 6);
    CHECK(world.magic_casts.front().last_roll >= 1);
    CHECK(world.magic_casts.front().last_roll <= 6);
    REQUIRE(world.magic_effects.size() == 1);
    CHECK(world.magic_effects.front().target == RegimentId{1});
    CHECK(world.magic_effects.front().expires_tick > world.tick);
}

TEST_CASE("combat.magic_shaman_mana_rolls_all_faces_and_is_stable_within_a_cycle") {
    auto scenario = test::Duel(2);
    scenario.rules.magic_cycle_seconds = 2;
    scenario.officers = {{{1}, {1}, 1}, {{2}, {2}, 1}, {{3}, {3}, 1}};
    scenario.officers[0].magic_school = MagicSchool::Tiger;
    scenario.officers[1].magic_school = MagicSchool::Wolf;
    scenario.officers[2].magic_school = MagicSchool::Aurochs;
    constexpr std::array spells{SpellKind::BookTigerCatEyes, SpellKind::BookWolfBlizzard,
                                SpellKind::BookAurochsMight};
    auto built = CreateWorld(scenario, 42);
    auto different_seed = CreateWorld(scenario, 43);
    REQUIRE(built);
    REQUIRE(different_seed);
    auto &world = built.value;
    test::TempDir temp;
    const auto path = temp.path / "shaman-mana-roll.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    auto restored = io::LoadSnapshot(path);
    REQUIRE(restored);

    std::array<std::array<bool, 6>, spells.size()> seen{};
    bool distinct_shamans = false;
    bool distinct_seed = false;
    FlatNavigationService nav;
    for (Tick cycle = 0; cycle < 32; ++cycle) {
        std::array<int, spells.size()> rolls{};
        CAPTURE(cycle);
        for (size_t i = 0; i < spells.size(); ++i) {
            const UnitId id{i + 1};
            const int mana = AvailableMana(world, id);
            CAPTURE(id.value);
            REQUIRE(mana >= 1);
            REQUIRE(mana <= 6);
            seen[i][mana - 1] = true;
            rolls[i] = mana;
            const auto preview = PreviewSpellCast(world, id, spells[i]);
            CHECK(preview.mana == mana);
            CHECK(preview.mana_cap == 6);
            CHECK(SpellAvailableMana(world, id, spells[i]) == mana);
            CHECK(AvailableMana(restored.value.state, id) == mana);
            distinct_seed |= AvailableMana(different_seed.value, id) != mana;
        }
        distinct_shamans |= rolls[0] != rolls[1] || rolls[1] != rolls[2];
        const auto boundary = (cycle + 1) * MagicCycleTicks(world);
        while (world.tick < boundary) {
            for (size_t i = 0; i < spells.size(); ++i)
                CHECK(AvailableMana(world, {i + 1}) == rolls[i]);
            REQUIRE(Step(world, {}, {}, nav));
            REQUIRE(Step(restored.value.state, {}, {}, nav));
            REQUIRE(Step(different_seed.value, {}, {}, nav));
        }
    }
    for (const auto &faces : seen)
        CHECK(std::ranges::all_of(faces, [](bool rolled) { return rolled; }));
    CHECK(distinct_shamans);
    CHECK(distinct_seed);
    CHECK(StateHash(restored.value.state) == StateHash(world));
}

TEST_CASE("combat.magic_shaman_success_spends_only_personal_cast_cost_until_next_cycle") {
    auto scenario = test::Duel(2);
    scenario.officers = {{{1}, {1}, 1}, {{2}, {2}, 1}, {{3}, {3}, 1}};
    scenario.officers[0].magic_school = MagicSchool::Tiger;
    scenario.officers[1].magic_school = MagicSchool::Wolf;
    scenario.officers[2].magic_school = MagicSchool::Aurochs;
    bool can_cast_twice = false;
    SUBCASE("the remainder cannot pay for a second cast") {}
    SUBCASE("six mana can pay for two casts") { can_cast_twice = true; }
    auto built = CreateWorld(scenario, can_cast_twice ? 8 : 41);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    Command cast{};
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {1};
    cast.spell = SpellKind::BookTigerCatEyes;
    FlatNavigationService nav;
    const auto queue = [&](uint64_t id) {
        const CommandEnvelope input{world.tick, id, cast};
        REQUIRE(Step(world, {&input, 1}, {}, nav));
    };

    const auto initial = PreviewSpellCast(world, {1}, cast.spell);
    CHECK(initial.mana_cap == 6);
    REQUIRE(initial.mana > initial.mana_cost);
    REQUIRE((initial.mana >= 2 * initial.mana_cost) == can_cast_twice);
    const int wolf_mana = AvailableMana(world, {2});
    const int aurochs_mana = AvailableMana(world, {3});
    queue(1);
    REQUIRE(world.magic_casts.size() == 1);
    const auto pending = PreviewSpellCast(world, {1}, cast.spell);
    CHECK(pending.mana == initial.mana - initial.mana_cost);
    CHECK(pending.mana_cap == 6);
    while (world.tick < 20)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(world.magic_casts.front().last_succeeded);
    CHECK(AvailableMana(world, {1}) == pending.mana);
    CHECK(AvailableMana(world, {2}) == wolf_mana);
    CHECK(AvailableMana(world, {3}) == aurochs_mana);

    test::TempDir temp;
    const auto path = temp.path / "shaman-partial-mana.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    const auto restored = io::LoadSnapshot(path);
    REQUIRE(restored);
    CHECK(AvailableMana(restored.value.state, {1}) == pending.mana);
    CHECK(StateHash(restored.value.state) == StateHash(world));

    while (world.tick < 140)
        REQUIRE(Step(world, {}, {}, nav));
    queue(2);
    const int remainder = can_cast_twice ? 0 : pending.mana;
    if (can_cast_twice) {
        REQUIRE(world.magic_casts.front().due_tick == 160);
        while (world.tick < 160)
            REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(world.magic_casts.front().last_succeeded);
    }
    CHECK(world.magic_casts.front().due_tick == 0);
    CHECK(AvailableMana(world, {1}) == remainder);
    while (world.tick + 1 < MagicCycleTicks(world))
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(AvailableMana(world, {1}) == remainder);
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(AvailableMana(world, {1}) == 4);
    if (!can_cast_twice) {
        queue(3);
        CHECK(world.magic_casts.front().due_tick == MagicCycleTicks(world) + MagicWindupTicks);
    }
}

TEST_CASE("combat.magic_shaman_interruption_keeps_movement_and_unlocks_casting_on_refresh") {
    auto scenario = test::Duel(2);
    scenario.rules.magic_cycle_seconds = 2;
    scenario.officers = {{{1}, {1}, 1}};
    scenario.officers[0].magic_school = MagicSchool::Tiger;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    Command cast{};
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {2};
    cast.spell = SpellKind::BookTigerCatEyes;
    FlatNavigationService nav;
    const auto queue = [&](uint64_t id, const Command &command) {
        const CommandEnvelope input{world.tick, id, command};
        REQUIRE(Step(world, {&input, 1}, {}, nav));
    };
    queue(1, cast);
    CHECK(world.magic_casts.empty());
    CHECK(AvailableMana(world, {1}) == 3);
    cast.regiment = {1};
    queue(2, cast);
    REQUIRE(world.magic_casts.size() == 1);
    REQUIRE(ReleaseControl(world, {1}) == Status::Ok);
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::SpellResolved && event.reason == "spell cancelled";
    }));
    CHECK(AvailableMana(world, {1}) == 0);

    test::TempDir temp;
    const auto path = temp.path / "shaman-cancelled-cast.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    const auto restored = io::LoadSnapshot(path);
    REQUIRE(restored);
    CHECK(StateHash(restored.value.state) == StateHash(world));
    CHECK(AvailableMana(restored.value.state, {1}) == 0);

    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    queue(3, cast);
    CHECK(world.magic_casts.front().due_tick == 0);
    Command move{};
    move.kind = CommandKind::MoveControlledUnit;
    move.unit = {1};
    move.velocity = {0.f, 2.f, 0.f};
    const auto start_y = FindUnit(world, {1})->pose.position.y;
    queue(4, move);
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindUnit(world, {1})->pose.position.y > start_y);
    while (world.tick < 39)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(AvailableMana(world, {1}) == 0);
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(AvailableMana(world, {1}) == 5);
    queue(5, cast);
    CHECK(world.magic_casts.front().due_tick == 60);
}

TEST_CASE("combat.magic_shaman_failed_cast_on_boundary_exhausts_the_new_cycle") {
    auto scenario = test::Duel(2);
    scenario.rules.magic_cycle_seconds = 2;
    scenario.officers = {{{1}, {1}, 1}};
    scenario.officers[0].magic_school = MagicSchool::Tiger;
    auto built = CreateWorld(scenario, 8);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    FlatNavigationService nav;
    while (world.tick < 20)
        REQUIRE(Step(world, {}, {}, nav));
    Command cast{};
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {1};
    cast.spell = SpellKind::BookTigerCatEyes;
    const CommandEnvelope input{20, 1, cast};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    while (world.tick < 40)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(world.magic_casts.front().last_roll == 1);
    CHECK_FALSE(world.magic_casts.front().last_succeeded);
    CHECK(AvailableMana(world, {1}) == 0);
    CHECK(PreviewSpellCast(world, {1}, cast.spell).ready_tick == 80);

    // A snapshot from the fixed-pool rules could have spent five with one left.
    // The four-mana roll in this cycle must not become negative after loading it.
    auto legacy = world;
    FindUnit(legacy, {1})->magic_mana_adjustment = -5;
    test::TempDir temp;
    const auto path = temp.path / "shaman-legacy-mana.json";
    REQUIRE(io::SaveSnapshot(path, Capture(legacy)));
    auto restored = io::LoadSnapshot(path);
    REQUIRE(restored);
    CHECK(AvailableMana(restored.value.state, {1}) == 0);
    CHECK(PreviewSpellCast(restored.value.state, {1}, cast.spell).mana == 0);

    while (world.tick < 80)
        REQUIRE(Step(world, {}, {}, nav));
    while (restored.value.state.tick < 80)
        REQUIRE(Step(restored.value.state, {}, {}, nav));
    CHECK(AvailableMana(world, {1}) == 3);
    CHECK(AvailableMana(restored.value.state, {1}) == 3);
}

TEST_CASE("combat.magic_book_death_circle_shares_mana_and_needs_five_casters") {
    auto scenario = test::Duel(5);
    for (uint64_t id = 1; id <= 5; ++id) {
        scenario.officers.push_back({{id}, {id}, 1});
        scenario.officers.back().magic_school = MagicSchool::Grave;
        scenario.officers.back().magic_circle = true;
    }
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    FindUnit(world, {1})->magic_mana_adjustment = -3;
    const auto spell = SpellKind::BookGraveMagicNet;
    constexpr int stable_mana = 12;
    constexpr int lantern_mana = 5;
    CHECK(SpellAvailableMana(world, {1}, spell) == stable_mana + lantern_mana);
    CHECK(SpellAvailableMana(world, {2}, SpellKind::GraveSurge) == stable_mana + lantern_mana);
    CHECK(PreviewSpellCast(world, {1}, spell).lantern_mana == lantern_mana);
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {1};
    cast.spell = spell;
    REQUIRE(CanTargetSpell(world, cast));
    auto too_far = world;
    FindUnit(too_far, {5})->pose.position.x += 50.f;
    CHECK_FALSE(CanTargetSpell(too_far, cast));
    FlatNavigationService nav;
    const CommandEnvelope input{0, 1, cast};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    CHECK(AvailableMana(world, {1}) == stable_mana + (lantern_mana - 1));
    CHECK(AvailableMana(world, {2}) == stable_mana + (lantern_mana - 1));
    CHECK(PreviewSpellCast(world, {2}, SpellKind::GraveSurge).lantern_mana == lantern_mana - 1);
    REQUIRE(world.magic_casts.size() == 1);
    while (world.magic_casts.front().due_tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(world.magic_casts.front().last_succeeded);
}

TEST_CASE("combat.magic_book_illusion_cannot_target_undead") {
    auto scenario = test::Duel();
    scenario.regiments[1].requires_undead_leadership = true;
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.back().magic_school = MagicSchool::Illusion;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    auto *caster = FindUnit(world, {1});
    caster->pose.position = FindRegiment(world, {2})->pose.position;
    caster->magic_mana_adjustment = 15;
    CHECK_FALSE(CanTargetSpell(world, {1}, {2}, SpellKind::BookIllusionBlindness));
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {2};
    cast.spell = SpellKind::BookIllusionBlindness;
    FlatNavigationService nav;
    const CommandEnvelope input{0, 1, cast};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    CHECK(world.magic_casts.empty());
    CHECK(AvailableMana(world, {1}) == 17);
}

TEST_CASE("combat.magic_book_power_circle_pays_for_both_boosts_and_preserves_a_failed_roll") {
    auto scenario = test::Duel(5);
    for (uint64_t id = 1; id <= 5; ++id) {
        scenario.officers.push_back({{id}, {id}, 1});
        scenario.officers.back().magic_school = id == 1 ? MagicSchool::Fire : MagicSchool::Air;
        scenario.officers.back().magic_circle = true;
    }
    scenario.officers.push_back({{6}, {6}, 1});
    scenario.officers.back().magic_school = MagicSchool::Fire;
    for (size_t i = 5; i < scenario.units.size(); ++i) {
        scenario.units[i].d20.emplace();
        scenario.units[i].d20->magic_resistance = 20;
    }
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    const auto set_enemy_x = [&](float distance) {
        const auto x = FindUnit(world, {1})->pose.position.x + distance;
        FindRegiment(world, {2})->pose.position.x = x;
        for (auto id : FindRegiment(world, {2})->units) {
            FindUnit(world, id)->pose.position.x = x;
            FindUnit(world, id)->slot.position.x = x;
        }
    };
    const auto spell = SpellKind::FireBolt;
    CHECK(FindBookSpell(spell)->spec.range_m == 40.f);
    CHECK(PreviewSpellCast(world, {1}, spell).range_m == 180.f);
    set_enemy_x(100.f);
    CHECK(CanTargetSpell(world, {1}, {2}, spell));
    set_enemy_x(183.f);
    CHECK_FALSE(CanTargetSpell(world, {1}, {2}, spell));

    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {2};
    cast.spell = spell;
    cast.spell_boost = SpellBoost::Power;
    cast.spell_extra_mana = 3;
    cast.spell_additional_range_mana = 2;
    const auto preview = PreviewSpellCast(world, cast.unit, cast.spell, cast.spell_boost,
                                          cast.spell_extra_mana, cast.spell_additional_range_mana);
    CHECK(preview.boost_valid);
    CHECK(preview.mana == 10);
    CHECK(preview.mana_cost == 6);
    CHECK(preview.power == 1);
    CHECK(preview.range_m == 190.f);
    CHECK_FALSE(PreviewSpellCast(world, {6}, spell, SpellBoost::Power, 3).boost_valid);
    REQUIRE(CanTargetSpell(world, cast));
    const nlohmann::json encoded = cast;
    const CommandEnvelope input{0, 1, encoded.get<Command>()};
    FlatNavigationService nav;
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    CHECK(AvailableMana(world, {5}) == 4);
    CHECK(AvailableMana(world, {6}) == 2);
    test::TempDir temp;
    const auto path = temp.path / "boosted-cast.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    auto restored = io::LoadSnapshot(path);
    REQUIRE(restored);
    CHECK(StateHash(restored.value.state) == StateHash(world));
    while (world.magic_casts.front().due_tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(world.magic_casts.front().last_threshold == 19);
    CHECK(world.magic_casts.front().last_roll_is_resistance);
    CHECK_FALSE(world.magic_casts.front().last_succeeded);
    CHECK(AvailableMana(world, {1}) == 4);
}

TEST_CASE("combat.magic_book_self_mana_is_capped_and_independent_hero_can_enchant_himself") {
    auto scenario = CircleBattle();
    scenario.officers.front().magic_school = MagicSchool::Nature;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {3}) == Status::Ok);
    FindUnit(world, {3})->magic_mana_adjustment = 50;
    CHECK(AvailableMana(world, {3}) == 30);
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {3};
    cast.target = {3};
    cast.spell = SpellKind::NatureBark;
    CHECK(CanTargetSpell(world, cast));
    cast.spell = SpellKind::BookNatureGainMana;
    FlatNavigationService nav;
    const CommandEnvelope input{0, 1, cast};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    CHECK(AvailableMana(world, {3}) == 20);
    REQUIRE(world.magic_casts.size() == 1);
    while (world.magic_casts.front().due_tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(world.magic_casts.front().last_succeeded);
    CHECK(AvailableMana(world, {3}) == std::min(30, 20 + world.magic_casts.front().last_roll));
    CHECK(AvailableMana(world, {4}) == 2);
}

TEST_CASE("combat.magic_book_tornado_scatters_figures_from_their_slots") {
    auto scenario = test::Duel(3);
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.back().magic_school = MagicSchool::Air;
    for (size_t i = 3; i < scenario.units.size(); ++i) {
        scenario.units[i].d20.emplace();
        scenario.units[i].d20->magic_resistance = 0;
    }
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    FindUnit(world, {1})->magic_mana_adjustment = 10;
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {2};
    cast.spell = SpellKind::BookAirTornado;
    FlatNavigationService nav;
    const CommandEnvelope input{0, 1, cast};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    while (world.magic_casts.front().due_tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(world.magic_casts.front().last_succeeded);
    CHECK(FindRegiment(world, {2})->disordered);
    REQUIRE(world.magic_effects.size() == 1);
    CHECK(world.magic_effects.front().expires_tick == world.tick + 400);
    CHECK(std::ranges::any_of(FindRegiment(world, {2})->units, [&](UnitId id) {
        const auto *unit = FindUnit(world, id);
        return Distance(unit->pose.position, unit->slot.position) > 3.f;
    }));
}

TEST_CASE("combat.magic_book_commander_cannot_restore_an_annihilated_regiment") {
    auto scenario = test::Duel(2);
    scenario.units[0].raiseable_skeleton = true;
    scenario.units[1].raiseable_skeleton = true;
    scenario.officers.push_back({{1}, {1}, 2});
    UnitSpec mage;
    mage.id = {5};
    mage.independent_team = 0;
    mage.pose.position = {-18.f, 3.f, 0.f};
    scenario.units.push_back(mage);
    scenario.officers.push_back({{5}, {5}, 1});
    scenario.officers.back().magic_school = MagicSchool::Grave;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {5}) == Status::Ok);
    FlatNavigationService nav;
    world.attacks.push_back({{world.next_event_id++}, {3}, {1}, 1, 5.f, true, 50.f, true});
    REQUIRE(Step(world, {}, {}, nav));
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {5};
    cast.regiment = {1};
    cast.target = {1};
    cast.spell = SpellKind::BookGraveRaiseCommander;
    REQUIRE(CanTargetSpell(world, cast));
    const CommandEnvelope input{world.tick, 1, cast};
    world.attacks.push_back({{world.next_event_id++}, {3}, {2}, 3, 5.f, true, 50.f, true});
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.front().due_tick);
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(FindRegiment(world, {1})->units.empty());
    CHECK_FALSE(CanTargetSpell(world, cast));
    CHECK(world.magic_casts.front().due_tick == 0);
    CHECK_FALSE(FindUnit(world, {1})->alive);
    CHECK(CanTargetSpell(world, {5}, {1}, SpellKind::GraveRaise));
}

TEST_CASE("combat.magic_book_curse_upkeep_buys_two_cycles") {
    auto scenario = test::Duel(2);
    scenario.rules.magic_cycle_seconds = 3;
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.back().magic_school = MagicSchool::Grave;
    for (auto &unit : scenario.units) {
        unit.d20.emplace();
        unit.d20->magic_resistance = 0;
    }
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {2};
    cast.spell = SpellKind::BookGraveCurse;
    FlatNavigationService nav;
    const CommandEnvelope input{0, 1, cast};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    while (world.magic_casts.front().due_tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(world.magic_effects.size() == 1);
    while (world.tick < 60)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(world.magic_effects.size() == 1);
    CHECK(FindUnit(world, {1})->soul_lantern_spent_cycle == 1);
    while (world.tick < 120)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(world.magic_effects.size() == 1);
    CHECK(FindUnit(world, {1})->soul_lantern_spent_cycle == 3);
}

TEST_CASE("combat.magic_book_flaming_arrows_need_an_effective_ranged_weapon") {
    auto scenario = test::Duel(2);
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.back().magic_school = MagicSchool::Tiger;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    const auto spell = SpellKind::BookTigerFlamingArrows;
    CHECK_FALSE(CanTargetSpell(world, {1}, {1}, spell));
    auto *archer = FindUnit(world, {2});
    archer->archer = true;
    archer->ranged_weapon = RangedWeapon::Bow;
    archer->ranged_attack = WeaponSpec{.range = 30.f, .projectile_speed_mps = 35.f};
    archer->ammunition = archer->ammunition_remaining = 4;
    CHECK(CanTargetSpell(world, {1}, {1}, spell));
    archer->ammunition_remaining = 0;
    CHECK_FALSE(CanTargetSpell(world, {1}, {1}, spell));
}

TEST_CASE("combat.magic_book_illusion_preserves_skeleton_immunity_in_legacy_snapshots") {
    auto scenario = test::Duel(3);
    scenario.rules.regiment_tactics = true;
    scenario.units[3].raiseable_skeleton = true;
    scenario.units[4].raiseable_skeleton = true;
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.front().magic_school = MagicSchool::Illusion;
    scenario.officers.push_back({{6}, {6}, 3});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto *caster = FindUnit(world, {1});
    caster->pose.position = FindRegiment(world, {2})->pose.position;
    caster->magic_mana_adjustment = 15;

    nlohmann::json snapshot = Capture(world);
    auto &state = snapshot.at("state");
    for (auto *regiments : {&state.at("regiments"), &state.at("scenario").at("regiments")})
        for (auto &regiment : *regiments) {
            regiment.erase("requires_undead_leadership");
            regiment.erase("center_command_ranks");
        }
    test::TempDir temp;
    const auto path = temp.path / "legacy-undead.json";
    test::Write(path, snapshot.dump());
    const auto restored = io::LoadSnapshot(path);
    for (const auto &diagnostic : restored.diagnostics)
        MESSAGE(diagnostic.message);
    REQUIRE(restored);
    CHECK(StateHash(restored.value.state) == StateHash(world));
    CHECK_FALSE(CanTargetSpell(restored.value.state, {1}, {2}, SpellKind::BookIllusionBlindness));

    auto living = restored.value.state;
    FindUnit(living, {4})->raiseable_skeleton = false;
    CHECK(CanTargetSpell(living, {1}, {2}, SpellKind::BookIllusionBlindness));
}

TEST_CASE("combat.magic_book_uses_a_separate_spell_for_fallen_skeleton_commanders") {
    auto scenario = test::Duel(3);
    scenario.units[1].raiseable_skeleton = true;
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.front().magic_school = MagicSchool::Grave;
    scenario.officers.push_back({{2}, {2}, 2});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    world.attacks.push_back({{world.next_event_id++}, {4}, {2}, 1, 5.f, true, 50.f, true});
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE_FALSE(FindUnit(world, {2})->alive);
    CHECK_FALSE(CanTargetSpell(world, {1}, {1}, SpellKind::GraveRaise));
    CHECK(CanTargetSpell(world, {1}, {1}, SpellKind::BookGraveRaiseCommander));
}

TEST_CASE("combat.magic_raises_only_the_explicitly_selected_fallen_figure") {
    auto scenario = test::Duel(4);
    for (size_t i = 1; i < 4; ++i)
        scenario.units[i].raiseable_skeleton = true;
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.front().magic_school = MagicSchool::Grave;
    scenario.officers.push_back({{2}, {2}, 2});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    FlatNavigationService nav;
    for (const auto corpse : {UnitId{2}, UnitId{3}, UnitId{4}}) {
        world.attacks.push_back({{world.next_event_id++}, {5}, corpse, world.tick + 1, 5.f, true, 50.f, true});
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE_FALSE(FindUnit(world, corpse)->alive);
    }

    Command cast;
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.regiment = {1};
    cast.spell = SpellKind::GraveRaise;
    CHECK(CanTargetSpell(world, cast));
    cast.target = {2};
    CHECK_FALSE(CanTargetSpell(world, cast));
    auto commander = cast;
    commander.spell = SpellKind::BookGraveRaiseCommander;
    CHECK(CanTargetSpell(world, commander));
    commander.target = {3};
    CHECK_FALSE(CanTargetSpell(world, commander));
    const CommandEnvelope invalid{world.tick, 1, cast};
    REQUIRE(Step(world, {&invalid, 1}, {}, nav));
    CHECK(world.magic_casts.empty());
    const auto unspent = PreviewSpellCast(world, {1}, SpellKind::GraveRaise);
    CHECK(unspent.lantern_mana == 1);
    CHECK(AvailableMana(world, {1}) - unspent.lantern_mana == 3);

    cast.target = {3}; // Older than the most recent eligible corpse, unit 4.
    REQUIRE(CanTargetSpell(world, cast));
    const CommandEnvelope exact{world.tick, 2, cast};
    REQUIRE(Step(world, {&exact, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    CHECK(world.magic_casts.front().fallen_unit == UnitId{3});
    while (world.magic_casts.front().due_tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindUnit(world, {3})->fallen_magic_tick == 0);
    CHECK(FindUnit(world, {4})->fallen_magic_tick != 0);
}

TEST_CASE("combat.nature_upkeep_accounts_for_the_new_cycle_and_survives_reload") {
    auto scenario = test::Duel(2);
    scenario.rules.magic_cycle_seconds = 2;
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.front().magic_school = MagicSchool::Nature;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    CHECK(AvailableMana(world, {1}) == 2);
    Command spell;
    spell.kind = CommandKind::CastSpell;
    spell.unit = {1};
    spell.regiment = {1};
    spell.spell = SpellKind::NatureBark;
    FlatNavigationService nav;
    const CommandEnvelope too_early{0, 1, spell};
    REQUIRE(Step(world, {&too_early, 1}, {}, nav));
    CHECK(world.magic_casts.empty());
    while (world.tick < 40)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(AvailableMana(world, {1}) == 3);
    const CommandEnvelope available{world.tick, 2, spell};
    REQUIRE(Step(world, {&available, 1}, {}, nav));
    CHECK(AvailableMana(world, {1}) == 0);
    while (world.tick < 80)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(world.magic_effects.size() == 1);
    CHECK(world.magic_effects.front().next_upkeep_tick == 0);
    CHECK(AvailableMana(world, {1}) == 0);
    CHECK(world.magic_casts.front().last_succeeded);
    CHECK(world.magic_casts.front().last_roll == 0);
    test::TempDir temp;
    const auto path = temp.path / "maintained.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    auto restored = io::LoadSnapshot(path);
    REQUIRE(restored);
    CHECK(StateHash(restored.value.state) == StateHash(world));
    REQUIRE(Step(restored.value.state, {}, {}, nav));
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(StateHash(restored.value.state) == StateHash(world));
}

TEST_CASE("combat.grave_raise_returns_an_eligible_casualty_to_its_regiment") {
    auto scenario = test::Duel(3);
    scenario.units[1].raiseable_skeleton = true;
    scenario.rules.reference_grave_mana = true;
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.front().magic_school = MagicSchool::Grave;
    auto built = CreateWorld(scenario, 1);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    constexpr int stable_mana = 3;
    constexpr int lantern_mana = 1;
    CHECK(AvailableMana(world, {1}) == stable_mana + lantern_mana);
    CHECK(PreviewSpellCast(world, {1}, SpellKind::GraveRaise).lantern_mana == lantern_mana);
    CHECK_FALSE(CanTargetSpell(world, {1}, {1}, SpellKind::GraveRaise));
    world.attacks.push_back({{world.next_event_id++}, {4}, {2}, 1, 5.f, true, 50.f, true});
    world.attacks.push_back({{world.next_event_id++}, {3}, {4}, 1, 5.f, true, 50.f, true});
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(FindUnit(world, {2})->alive);
    CHECK(AvailableMana(world, {1}) == stable_mana + 1 + lantern_mana);
    CHECK(PreviewSpellCast(world, {1}, SpellKind::GraveRaise).lantern_mana == lantern_mana);
    CHECK(CanTargetSpell(world, {1}, {1}, SpellKind::GraveRaise));
    Command spell;
    spell.kind = CommandKind::CastSpell;
    spell.unit = {1};
    spell.regiment = {1};
    spell.spell = SpellKind::GraveRaise;
    const CommandEnvelope input{1, 1, spell};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    REQUIRE(world.magic_casts.size() == 1);
    CHECK(AvailableMana(world, {1}) == stable_mana + 1);
    CHECK(PreviewSpellCast(world, {1}, SpellKind::GraveRaise).lantern_mana == 0);
    while (world.tick < 21)
        REQUIRE(Step(world, {}, {}, nav));
    const auto &cast = world.magic_casts.front();
    CHECK(cast.last_threshold == 13);
    CHECK(cast.last_succeeded == (cast.last_roll <= 13));
    const auto *raised = FindUnit(world, {2});
    CHECK(raised->fallen_magic_tick == 0);
    CHECK(raised->alive == cast.last_succeeded);
    REQUIRE(cast.last_succeeded);
    CHECK(raised->health == scenario.units[1].health);
    CHECK(raised->regiment == RegimentId{1});
    CHECK(world.regiments[0].units.back() == raised->id);
    CHECK(std::ranges::any_of(world.events, [&](const auto &event) {
        return event.kind == EventKind::SpellResolved && event.target == raised->id && event.hit;
    }));
    CHECK(Restore(Capture(world)));
}

TEST_CASE("combat.grave_mana_harvest_identifies_the_corpse_and_recipient") {
    auto scenario = test::Duel(3);
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.front().magic_school = MagicSchool::Grave;
    for (const auto [regiment_income, net_income, initial_stable_mana, expected_gain] :
         {std::tuple{true, false, 3, 1}, std::tuple{false, true, 3, 1},
          std::tuple{true, true, 3, 2}, std::tuple{true, true, 30, 0}}) {
        CAPTURE(regiment_income);
        CAPTURE(net_income);
        CAPTURE(initial_stable_mana);
        scenario.rules.reference_grave_mana = regiment_income;
        auto built = CreateWorld(scenario, 1);
        REQUIRE(built);
        auto &world = built.value;
        FindUnit(world, {1})->magic_mana_adjustment = initial_stable_mana - 3;
        const auto initial_mana = AvailableMana(world, {1});
        if (net_income)
            world.magic_effects.push_back({{1}, {1}, SpellKind::BookGraveMagicNet, 30});
        world.attacks.push_back({{world.next_event_id++}, {2}, {4}, 1, 5.f, true, 50.f, true});
        FlatNavigationService nav;
        REQUIRE(Step(world, {}, {}, nav));
        const auto *victim = FindUnit(world, {4});
        REQUIRE_FALSE(victim->alive);
        CHECK(AvailableMana(world, {1}) == initial_mana + expected_gain);
        const auto is_harvest = [](const BattleEvent &event) {
            return event.kind == EventKind::GraveManaHarvested &&
                event.aim_point && event.source == UnitId{4} && event.target == UnitId{1};
        };
        CHECK(std::ranges::count_if(world.events, is_harvest) == (expected_gain > 0 ? 1 : 0));
        if (const auto event = std::ranges::find_if(world.events, is_harvest); event != world.events.end()) {
            CHECK(event->amount == float(expected_gain));
            CHECK(*event->aim_point == victim->pose.position);
            nlohmann::json encoded = *event;
            CHECK(encoded.get<BattleEvent>().aim_point == event->aim_point);
        }
    }
}

TEST_CASE("combat.grave_group_mage_gains_mana_when_a_subordinate_regiment_kills") {
    auto scenario = test::Duel(3);
    scenario.rules.reference_grave_mana = true;
    scenario.units[2].regiment = {};
    scenario.officers.push_back({{1}, {1}, 2});
    scenario.officers.push_back({{3}, {3}, 1});
    scenario.officers.back().magic_school = MagicSchool::Grave;
    auto &hierarchy = scenario.command_setup.emplace().hierarchy;
    command::CommandNode group;
    group.id = {1};
    group.level = command::Level::Group;
    group.commander = {3};
    group.children = {{2}};
    command::CommandNode leaf;
    leaf.id = {2};
    leaf.parent = group.id;
    leaf.level = command::Level::Regiment;
    leaf.commander = {1};
    leaf.regiment = {1};
    hierarchy.nodes = {group, leaf};
    hierarchy.officers.push_back({{1}});
    hierarchy.officers.push_back({{3}});
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    const auto before_kill = PreviewSpellCast(world, {3}, SpellKind::GraveSurge);
    CHECK(before_kill.lantern_mana == 1);
    CHECK(AvailableMana(world, {3}) - before_kill.lantern_mana == 3);
    world.attacks.push_back({{world.next_event_id++}, {2}, {4}, 1, 5.f, true, 50.f, true});
    FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(FindUnit(world, {4})->alive);
    const auto after_kill = PreviewSpellCast(world, {3}, SpellKind::GraveSurge);
    CHECK(after_kill.lantern_mana == before_kill.lantern_mana);
    CHECK(AvailableMana(world, {3}) - after_kill.lantern_mana == 4);
}

TEST_CASE("combat.magic_fire_ball_uses_the_row_facing_its_source") {
    auto scenario = test::Duel(6);
    scenario.regiments[1].formation.columns = 3;
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.back().magic_school = MagicSchool::Fire;
    for (auto &unit : scenario.units) {
        unit.d20.emplace();
        unit.d20->magic_resistance = 0;
    }
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    auto *caster = FindUnit(world, {1});
    caster->pose.position = {30.f, 0.f, 0.f};
    caster->slot = caster->pose;
    const auto closest = PreviewFireBoltTarget(world, {1}, {2});
    REQUIRE(closest);
    CHECK(FindUnit(world, closest)->slot_index >= 3);
}

TEST_CASE("combat.magic_fire_pillar_accepts_a_selected_rank_and_file_figure") {
    auto built = CreateWorld(MagicCircleRegiments(), 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {3}) == Status::Ok);
    FindUnit(world, {3})->magic_mana_adjustment = 10;
    Command cast{};
    cast.kind = CommandKind::CastSpell;
    cast.unit = {3};
    cast.regiment = {2};
    cast.target = {2};
    cast.spell = SpellKind::BookFirePillar;
    REQUIRE(CanTargetSpell(world, cast));
}

TEST_CASE("combat.magic_ring_fire_sword_keeps_its_power_when_the_circle_breaks") {
    auto built = CreateWorld(MagicCircleRegiments(), 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {3}) == Status::Ok);
    Command cast{};
    cast.kind = CommandKind::CastSpell;
    cast.unit = {3};
    cast.regiment = {1};
    cast.spell = SpellKind::FireEdge;
    REQUIRE(CanTargetSpell(world, cast));
    FlatNavigationService nav;
    const CommandEnvelope input{0, 1, cast};
    REQUIRE(Step(world, {&input, 1}, {}, nav));
    while (world.tick < MagicWindupTicks)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(world.magic_casts.front().last_succeeded);
    auto *former_member = FindUnit(world, {7});
    former_member->pose.position.x += 40.f;
    test::TempDir temp;
    const auto path = temp.path / "ring-sword.json";
    REQUIRE(io::SaveSnapshot(path, Capture(world)));
    auto loaded = io::LoadSnapshot(path);
    REQUIRE(loaded);
    CHECK(StateHash(loaded.value.state) == StateHash(world));
    REQUIRE_FALSE(loaded.value.state.magic_effects.empty());
    CHECK(MagicMeleePower(loaded.value.state, {1}) == 5);
}


TEST_CASE("combat.magic_fire_armor_protects_after_wounds_and_checks_missed_strikes") {
    auto scenario = test::Duel(2);
    for (auto &unit : scenario.units) {
        unit.health = 10.f;
        unit.d20.emplace();
        unit.d20->magic_resistance = 0;
    }
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    FindUnit(world, {1})->pose.position = {0.f, 0.f, 0.f};
    FindUnit(world, {3})->pose.position = {1.f, 0.f, 0.f};
    FindUnit(world, {4})->pose.position = {0.f, 1.f, 0.f};
    world.magic_effects.push_back({{1}, {1}, SpellKind::BookFireArmor});
    world.attacks.push_back({{world.next_event_id++}, {3}, {1}, 1, 3.f, true, 1.5f});
    world.attacks.push_back({{world.next_event_id++}, {4}, {1}, 1, 3.f, false, 1.5f});
    CommitCombatEvents(world, {});
    CHECK(FindUnit(world, {1})->health == 7.f);
    CHECK_FALSE(FindUnit(world, {3})->alive);
    CHECK_FALSE(FindUnit(world, {4})->alive);
    REQUIRE_FALSE(world.events.empty());
    CHECK(world.events.front().kind == EventKind::Hit);
    CHECK(world.events.front().source == UnitId{3});
}

TEST_CASE("combat.magic_ring_fire_wall_checks_creation_and_one_roll_per_traversal") {
    auto built = CreateWorld(MagicCircleRegiments(), 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {3}) == Status::Ok);
    auto *victim = FindUnit(world, {2});
    victim->d20.emplace();
    victim->d20->magic_resistance = 20;
    victim->pose.position = {9.f, 3.f, 0.f};
    victim->slot = victim->pose;
    Command cast{};
    cast.kind = CommandKind::CastSpell;
    cast.unit = {3};
    cast.spell = SpellKind::BookFireWall;
    cast.pose.position = {0.f, 3.f, 0.f};
    REQUIRE(StartMagicCast(world, cast) == Status::Ok);
    world.tick = MagicWindupTicks - 1;
    ResolveMagicCasts(world);
    REQUIRE(victim->alive);
    REQUIRE(world.magic_effects.size() == 1);
    CHECK(MagicBlocksShot(world, {9.f, 0.f, 0.f}, {9.f, 6.f, 0.f}));
    CHECK_FALSE(MagicBlocksShot(world, {11.f, 0.f, 0.f}, {11.f, 6.f, 0.f}));
    victim->d20->magic_resistance = 0;
    victim->pose.position.y = 3.5f;
    CheckFireWallCrossing(world, *victim, {9.f, 3.f, 0.f});
    REQUIRE(victim->alive);
    victim->pose.position.y = 5.f;
    CheckFireWallCrossing(world, *victim, {9.f, 3.5f, 0.f});
    REQUIRE(victim->alive);
    world.magic_effects.front().location.z = 8.f;
    victim->pose.position = {9.f, 3.f, 13.f};
    CheckFireWallCrossing(world, *victim, {9.f, 5.f, 13.f});
    REQUIRE(victim->alive);
    victim->pose.position = {9.f, 3.f, 8.f};
    CheckFireWallCrossing(world, *victim, {9.f, 5.f, 8.f});
    CHECK_FALSE(victim->alive);
}

TEST_CASE("combat.magic_wind_shield_and_strong_wind_modify_defense_and_projectile_reach") {
    auto scenario = test::Duel();
    scenario.units[1].archer = true;
    scenario.units[1].weapon.range = 30.f;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto *archer = FindUnit(world, {2});
    const float base_range = MaxProjectileRange(world, *archer);
    MagicEffectState shield{{2}, {2}, SpellKind::BookAirWindShield};
    world.magic_effects = {shield};
    auto modifiers = MagicModifiers(world, {2}, {2});
    CHECK(modifiers.ranged_defense == 4);
    CHECK(modifiers.flags == 2);
    world.magic_effects.front().circle = SpellCircle::Power;
    CHECK(MagicModifiers(world, {2}, {2}).ranged_defense == 6);

    MagicEffectState wind{{1}, {2}, SpellKind::BookAirStrongWind};
    world.magic_effects = {wind};
    CHECK(MaxProjectileRange(world, *archer) == base_range - 8.f);
    world.magic_effects.front().circle = SpellCircle::Power;
    CHECK(MaxProjectileRange(world, *archer) == base_range - 12.f);
}


TEST_CASE("combat.magic_water_counters_accept_paid_threshold_increases") {
    auto built = CreateWorld(MagicCircleRegiments(), 42);
    REQUIRE(built);
    auto &world = built.value;
    const auto ring = PreviewSpellCast(world, {6}, SpellKind::BookWaterRedirect, SpellBoost::Power, 2);
    CHECK(ring.power_ring);
    CHECK(ring.boost_valid);
    CHECK(ring.power == 4);
    CHECK(ring.mana_cost == 12);
    FindUnit(world, {7})->pose.position.x += 40.f;
    const auto solo = PreviewSpellCast(world, {6}, SpellKind::BookWaterDeflect, SpellBoost::Power, 1);
    CHECK_FALSE(solo.power_ring);
    CHECK(solo.boost_valid);
    CHECK(solo.power == 2);
    CHECK(solo.mana_cost == 3);
}

TEST_CASE("combat.magic_blizzard_reaches_elevated_gate_defenders_at_ground_range") {
    auto scenario = test::Duel(2);
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.back().magic_school = MagicSchool::Wolf;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    REQUIRE(AcquireControl(world, {1}) == Status::Ok);
    auto &gate = *FindRegiment(world, {2});
    const auto origin = FindUnit(world, {1})->pose.position;
    const auto range = PreviewSpellCast(world, {1}, SpellKind::BookWolfBlizzard).range_m;
    const Vec3 point{origin.x + range - .25f, origin.y, origin.z + 8.f};
    gate.wall_detachment = true;
    gate.pose.position = point;
    FindUnit(world, {3})->pose.position = point;
    FindUnit(world, {4})->pose.position = point + Vec3{0.f, 2.f, 0.f};

    Command cast{};
    cast.kind = CommandKind::CastSpell;
    cast.unit = {1};
    cast.spell = SpellKind::BookWolfBlizzard;
    cast.pose.position = point;
    REQUIRE(StartMagicCast(world, cast) == Status::Ok);
    const auto due = world.magic_casts.front().due_tick;
    world.tick = due - 1;
    ResolveMagicCasts(world);
    REQUIRE(world.magic_casts.front().last_succeeded);
    CHECK(MagicModifiers(world, {2}, {3}).movement < 1.f);
    CHECK((MagicModifiers(world, {2}, {4}).flags & 2) != 0);
}

TEST_CASE("combat.magic_fire_wall_halts_an_existing_formation_route_at_the_flames") {
    auto scenario = test::Duel(2);
    scenario.regiments.front().pose = {{0.f, -5.f, 0.f}, Pi * .5f};
    for (auto &unit : scenario.units)
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
    auto built = CreateWorld(scenario, 42);
    REQUIRE(built);
    auto &world = built.value;
    auto &regiment = *FindRegiment(world, {1});
    regiment.route = {{{0.f, 8.f, 0.f}, Pi * .5f}};
    regiment.ai_action = OrderType::MoveTo;
    MagicEffectState wall{};
    wall.spell = SpellKind::BookFireWall;
    wall.caster = {3};
    wall.expires_tick = 600;
    world.magic_effects.push_back(wall);

    for (int i = 0; i < 80; ++i) {
        ++world.tick;
        AdvanceFormations(world, .05f);
    }
    CHECK(regiment.pose.position.y > -4.f);
    CHECK(regiment.pose.position.y < -1.f);
    for (auto id : regiment.units)
        CHECK(FindUnit(world, id)->pose.position.y < -1.f);
}

TEST_CASE("combat.magic tagged solitary monster takes distinct fire wounds and ordinary artillery dies once") {
    for (const auto kind : {MonsterKind::Troll, MonsterKind::SiegeLizard, MonsterKind::Dragon, MonsterKind::None}) {
        CAPTURE(kind);
        auto scenario = test::Duel();
        scenario.regiments[1].autonomous_single_figure = true;
        auto &target = scenario.units[1];
        target.monster_kind = kind;
        target.health = 40.f;
        target.d20 = D20Profile{.magic_resistance = 0};
        if (kind == MonsterKind::Dragon) {
            scenario.regiments[1].flight_capable = true;
            target.dragon_body_wound_limit = 4;
        } else if (kind != MonsterKind::Troll) {
            target.platform = BattlePlatform::Catapult;
            target.archer = true;
            target.weapon.range = 30.f;
        }
        scenario.officers.push_back({.id = {1}, .unit = {1}, .magic_school = MagicSchool::Fire});
        auto built = CreateWorld(scenario, 42);
        REQUIRE(built);
        auto &world = built.value;
        REQUIRE(AcquireControl(world, {1}) == Status::Ok);
        Command cast{};
        cast.kind = CommandKind::CastSpell;
        cast.unit = {1};
        cast.regiment = {2};
        cast.spell = SpellKind::FireBolt;
        auto &victim = *FindUnit(world, {2});
        const auto snapshot = nlohmann::json(Capture(world)).get<Snapshot>();
        CHECK(FindUnit(snapshot.state, {2})->monster_kind == kind);
        REQUIRE(Restore(snapshot));
        if (kind != MonsterKind::None) {
            cast.target = {2};
            CHECK(CanTargetSpell(world, cast));
            cast.target = {};
        }
        constexpr uint64_t wound_salt = 0x445241474F4Eull;
        while (DeterministicD20(world.seed, world.tick, {2}, wound_salt ^ world.next_event_id) != 11)
            ++world.next_event_id;
        world.magic_casts.push_back({.caster = {1}, .target = {2}, .spell = SpellKind::FireBolt, .due_tick = 1});
        ResolveMagicCasts(world);
        switch (kind) {
        case MonsterKind::None: CHECK_FALSE(victim.alive); break;
        case MonsterKind::Dragon:
            CHECK(victim.alive);
            CHECK(victim.dragon_wounds.forelegs == 1);
            break;
        default: CHECK(victim.health == 20.f); break;
        }
    }
}

TEST_CASE("combat.magic grave spells apply the same targeting rules to monsters and their regiments") {
    for (const auto kind : {MonsterKind::Troll, MonsterKind::SiegeLizard, MonsterKind::Dragon, MonsterKind::None}) {
        CAPTURE(kind);
        auto scenario = test::Duel();
        scenario.regiments[1].autonomous_single_figure = true;
        scenario.units[1].monster_kind = kind;
        if (kind == MonsterKind::Dragon) {
            scenario.regiments[1].flight_capable = true;
            scenario.units[1].dragon_body_wound_limit = 4;
        } else if (kind == MonsterKind::SiegeLizard) {
            scenario.units[1].platform = BattlePlatform::Catapult;
            scenario.units[1].archer = true;
            scenario.units[1].weapon.range = 30.f;
        }
        scenario.officers.push_back({.id = {1}, .unit = {1}, .magic_school = MagicSchool::Grave});
        auto built = CreateWorld(scenario, 42);
        REQUIRE(built);
        auto &world = built.value;
        REQUIRE(AcquireControl(world, {1}) == Status::Ok);
        FindUnit(world, {2})->d20 = D20Profile{.magic_resistance = 0};
        const bool monster = kind != MonsterKind::None;
        for (const auto spell : {SpellKind::BookGraveWeakness, SpellKind::BookGraveCurse,
                                 SpellKind::BookGraveWingedDemon, SpellKind::BookGraveDeathHand,
                                 SpellKind::BookGraveTemptation, SpellKind::BookGraveSubstitution,
                                 SpellKind::GraveGloom}) {
            CAPTURE(spell);
            const bool gloom = spell == SpellKind::GraveGloom;
            const bool temptation = spell == SpellKind::BookGraveTemptation;
            const bool hits = spell == SpellKind::BookGraveDeathHand || spell == SpellKind::BookGraveWingedDemon;
            CHECK(SpellCanTargetMonster(spell) == !gloom);
            CHECK(CanTargetSpell(world, {1}, {2}, spell) == (monster ? !gloom : !temptation));
            Command cast{};
            cast.kind = CommandKind::CastSpell;
            cast.unit = {1};
            cast.regiment = {2};
            cast.target = {2};
            cast.spell = spell;
            CHECK(CanTargetSpell(world, cast) == (monster ? !gloom : hits || gloom));
        }
        if (!monster)
            continue;
        for (const auto spell : {SpellKind::BookGraveWeakness, SpellKind::BookGraveCurse}) {
            CAPTURE(spell);
            for (const bool explicit_figure : {false, true}) {
                CAPTURE(explicit_figure);
                world.magic_effects.clear();
                world.magic_casts = {{.caster = {1}, .target = {2}, .spell = spell, .due_tick = 1,
                    .selected_unit = explicit_figure ? UnitId{2} : UnitId{}}};
                ResolveMagicCasts(world);
                REQUIRE(world.magic_casts.front().last_succeeded);
                REQUIRE(world.magic_effects.size() == 1);
                CHECK(world.magic_effects.front().unit == UnitId{2});
                CHECK(MagicModifiers(world, {2}, {2}).power ==
                      (spell == SpellKind::BookGraveWeakness ? -1 : 0));
            }
        }
        FindRegiment(world, {2})->team = 0;
        for (const auto spell : {SpellKind::BookGravePoisonWeapon, SpellKind::BookGraveVenomBreath,
                                 SpellKind::BookGraveGhostArmor, SpellKind::BookGraveDemonPortal}) {
            CAPTURE(spell);
            CHECK(SpellCanTargetMonster(spell));
            CHECK(CanTargetSpell(world, {1}, {2}, spell));
            Command cast{};
            cast.kind = CommandKind::CastSpell;
            cast.unit = {1};
            cast.regiment = {2};
            cast.target = {2};
            cast.spell = spell;
            CHECK(CanTargetSpell(world, cast));
        }
    }
}

TEST_CASE("combat.magic fire strikes hit a monster repeatedly through either target picker") {
    for (const auto spell : {SpellKind::FireBolt, SpellKind::FireRing}) {
        for (const bool circle : {false, true}) {
            for (const bool selected : {false, true}) {
                CAPTURE(spell);
                CAPTURE(circle);
                CAPTURE(selected);
                auto scenario = test::Duel();
                scenario.officers.push_back({.id = {1}, .unit = {1}, .magic_school = MagicSchool::Fire});
                scenario.regiments[1].flight_capable = scenario.regiments[1].autonomous_single_figure = true;
                auto &target = scenario.units[1];
                target.monster_kind = MonsterKind::Dragon;
                target.dragon_body_wound_limit = 4;
                target.health = 60.f;
                target.d20 = D20Profile{.magic_resistance = 0};
                auto built = CreateWorld(scenario, 2);
                REQUIRE(built);
                auto &world = built.value;
                REQUIRE(AcquireControl(world, {1}) == Status::Ok);
                // Pick a sequence with low torso rolls and no fatal head strike.
                constexpr uint64_t wound_salt = 0x445241474F4Eull;
                while (true) {
                    unsigned torso = 0;
                    bool head = false;
                    for (unsigned attempt = 0; attempt < 5; ++attempt) {
                        const auto roll = DeterministicD20(world.seed, world.tick, {2}, wound_salt ^ (world.next_event_id + attempt));
                        head |= roll == 1;
                        torso += roll < 11;
                    }
                    if (!head && torso <= 1)
                        break;
                    ++world.seed;
                }
                world.magic_casts.push_back({.caster = {1}, .target = {2}, .spell = spell, .due_tick = 1,
                    .selected_unit = selected ? UnitId{2} : UnitId{},
                    .circle = circle ? SpellCircle::Power : SpellCircle::None,
                    .circle_origin = FindUnit(world, {1})->pose.position});
                ResolveMagicCasts(world);
                REQUIRE(FindUnit(world, {2})->alive);
                const auto hits = std::ranges::count_if(world.events, [](const BattleEvent &event) {
                    return event.kind == EventKind::Hit && event.target == UnitId{2};
                });
                CHECK(hits == (spell == SpellKind::FireBolt ? (circle ? 2 : 1) : (circle ? 5 : 3)));
            }
        }
    }
}
