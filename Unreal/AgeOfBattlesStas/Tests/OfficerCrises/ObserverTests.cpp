#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include "RegimentBattleCrisis.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Snapshot.h"

using namespace battle;
using namespace RegimentBattleCrisis;

namespace {
struct Fixture {
    Scenario scenario;
    std::vector<Pose> positions;

    RegimentId Add(int team, Vec3 point, UnitTroop troop = UnitTroop::Infantry,
                   BattlePlatform platform = BattlePlatform::None, unsigned count = 4) {
        RegimentSpec regiment;
        regiment.id = {scenario.regiments.size() + 1};
        regiment.team = team;
        regiment.pose.position = point;
        scenario.regiments.push_back(regiment);
        for (unsigned i = 0; i < count; ++i) {
            UnitSpec unit;
            unit.id = {scenario.units.size() + 1};
            unit.regiment = regiment.id;
            unit.pose.position = point + Vec3{0.f, (float(i) - float(count - 1) * .5f) * .35f, 0.f};
            unit.troop = troop;
            unit.platform = platform;
            unit.archer = IsSiegeEngine(platform);
            if (troop == UnitTroop::Mounted && platform == BattlePlatform::None)
                unit.cavalry = CavalryClass::Heavy;
            scenario.units.push_back(unit);
            positions.push_back(unit.pose);
        }
        return regiment.id;
    }

    World Publish() const {
        auto created = CreateWorld(scenario, 18);
        if (!created) {
            for (const auto &diagnostic : created.diagnostics)
                MESSAGE(diagnostic.message);
        }
        REQUIRE(created);
        for (size_t i = 0; i < positions.size(); ++i)
            created.value.units[i].pose = positions[i];
        return std::move(created.value);
    }
};

std::optional<RegimentBattleCrisis::Result> Through(Observer &observer, World &world, Tick end, int32_t team = 0,
                              const RegimentVisible &visible = {}) {
    while (world.tick < end) {
        observer.Update(world, team, visible);
        ++world.tick;
    }
    return observer.Update(world, team, visible);
}

void Move(World &world, RegimentId regiment, Vec3 offset) {
    for (auto &unit : world.units)
        if (unit.regiment == regiment)
            unit.pose.position = unit.pose.position + offset;
}

void Kill(World &world, RegimentId regiment) {
    for (auto &unit : world.units) {
        if (unit.regiment == regiment) {
            unit.alive = false;
            unit.control = ControlMode::Dead;
            unit.health = 0.f;
        }
    }
}

Fixture Crossing(TerrainFeature feature = TerrainFeature::Bridge) {
    Fixture fixture;
    fixture.scenario.obstacles = {
        {-5, -70, 5, -3, false, TerrainFeature::River},
        {-5, 3, 5, 70, false, TerrainFeature::River},
        {-5, -3, 5, 3, false, feature}
    };
    fixture.Add(0, {-5, 0, 0});
    fixture.Add(1, {7, 0, 0});
    return fixture;
}

World Distress() {
    Fixture fixture;
    fixture.Add(0, {0, 0, 0});
    fixture.Add(1, {8, 0, 0});
    auto world = fixture.Publish();
    world.regiments.front().morale = .29f;
    return world;
}
}

TEST_CASE("a contested bridge or ford needs a continuous second of local pressure") {
    TerrainFeature feature = TerrainFeature::Bridge;
    SUBCASE("bridge") {}
    SUBCASE("ford") { feature = TerrainFeature::Ford; }
    auto world = Crossing(feature).Publish();
    Observer observer;
    CHECK_FALSE(Through(observer, world, 19));
    const auto alert = Through(observer, world, 20);
    REQUIRE(alert);
    CHECK(alert->kind == Kind::Crossing);
    CHECK(alert->state == State::Active);
    CHECK(alert->actionable);
    CHECK(alert->regiment == RegimentId{1});
    CHECK(alert->position.x == 1.f);
    CHECK(std::abs(alert->position.y) < 1.f);
    CHECK(alert->position.z == 0.f);
}

TEST_CASE("crossing rejects misleading centers and another lane") {
    auto world = Crossing().Publish();
    Observer observer;
    SUBCASE("formation center still at the crossing after the fighters left") {
        Move(world, {1}, {-70, 0, 0});
    }
    SUBCASE("hostile troops at the river bank outside the crossing lane") {
        Move(world, {2}, {0, 13, 0});
    }
    CHECK_FALSE(Through(observer, world, 100));
}

TEST_CASE("a fight near either end of the Sinena bridge marks local contact") {
    Fixture fixture;
    fixture.scenario.obstacles = MarchTerrainAreas(MarchTerrain::SinenaBridge, {180, 90});
    fixture.Add(0, {52, 0, 0}, UnitTroop::Infantry, BattlePlatform::None, 2);
    fixture.Add(1, {57, 0, 0}, UnitTroop::Infantry, BattlePlatform::None, 1);
    auto world = fixture.Publish();
    world.units[0].pose.position = {52, 0, 0};
    world.units[1].pose.position = {52, 0, 0};
    SUBCASE("a comrade in the middle must not hide the contact near the mouth") {
        world.units[0].pose.position.x = 0;
    }
    SUBCASE("all fighters are near one end") {}

    Observer observer;
    const auto east = Through(observer, world, 20);
    REQUIRE(east);
    CHECK(east->kind == Kind::Crossing);
    CHECK(east->regiment == RegimentId{1});
    CHECK(east->position == Vec3{54.5f, 0, 0});

    world.units[1].pose.position.x = -52;
    world.units[2].pose.position.x = -57;
    const auto west = Through(observer, world, 25);
    REQUIRE(west);
    CHECK(west->actionable);
    CHECK(west->kind == Kind::Crossing);
    CHECK(west->regiment == RegimentId{1});
    CHECK(west->position == Vec3{-54.5f, 0, 0});
}

TEST_CASE("a Daykan breach needs both sides at the same section and height") {
    Fixture fixture;
    const MarchField field{360, 260};
    fixture.scenario.fortress = MarchFortressLayout(field, MarchTerrain::EasternDaykan);
    REQUIRE(fixture.scenario.fortress);
    fixture.scenario.siege_segments = MarchFortressSegments(*fixture.scenario.fortress);
    fixture.scenario.obstacles = MarchObstacles(MarchTerrain::EasternDaykan, field);
    const auto section = std::ranges::find(fixture.scenario.siege_segments, SiegeSegmentKind::OuterGate,
                                           &SiegeSegmentSpec::kind);
    REQUIRE(section != fixture.scenario.siege_segments.end());
    const auto bounds = section->bounds;
    const Vec3 center{(bounds.min_x + bounds.max_x) * .5f, (bounds.min_y + bounds.max_y) * .5f, 0};
    const bool acrossX = (bounds.max_x - bounds.min_x) < (bounds.max_y - bounds.min_y);
    const Vec3 normal = acrossX ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    const Vec3 tangent = acrossX ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    fixture.Add(0, center + normal * 3);
    fixture.Add(1, center - normal * 3);
    auto world = fixture.Publish();
    const auto sectionId = uint32_t(section - fixture.scenario.siege_segments.begin() + 1);
    world.siege_segments.at(sectionId - 1).remaining_hits = 0;
    std::erase(world.scenario.obstacles, bounds);

    bool expectBreach = true;
    SUBCASE("opponents at the open gate") {}
    SUBCASE("opponents elsewhere on the wall") {
        Move(world, {2}, tangent * 12);
        expectBreach = false;
    }
    SUBCASE("both sides outside the same mouth of the open gate") {
        Move(world, {2}, normal * 8);
        expectBreach = false;
    }
    SUBCASE("defenders on a different level") {
        Move(world, {1}, {0, 0, 4.8f});
        expectBreach = false;
    }
    SUBCASE("the gate is still intact") {
        world.siege_segments.at(sectionId - 1).remaining_hits = 5;
        world.scenario.obstacles.push_back(bounds);
        expectBreach = false;
    }
    Observer observer;
    const auto alert = Through(observer, world, 30);
    CHECK(bool(alert && alert->kind == Kind::Breach) == expectBreach);
    if (expectBreach) {
        REQUIRE(alert);
        CHECK(alert->regiment == RegimentId{1});
        CHECK(alert->position == center);
        CHECK(alert->siege_contact == SiegeContact::OpenGate);
    }
}

TEST_CASE("a wall fight distinguishes an intact wall walk from a destroyed wall") {
    Fixture fixture;
    const MarchField field{360, 260};
    fixture.scenario.fortress = MarchFortressLayout(field, MarchTerrain::EasternDaykan);
    REQUIRE(fixture.scenario.fortress);
    const auto& fort = *fixture.scenario.fortress;
    fixture.scenario.siege_segments = MarchFortressSegments(fort);
    fixture.scenario.obstacles = MarchObstacles(MarchTerrain::EasternDaykan, field);
    const auto section = std::ranges::find(fixture.scenario.siege_segments, SiegeSegmentKind::Wall,
                                           &SiegeSegmentSpec::kind);
    REQUIRE(section != fixture.scenario.siege_segments.end());
    const auto bounds = section->bounds;
    const Vec3 center{(bounds.min_x + bounds.max_x) * .5f, (bounds.min_y + bounds.max_y) * .5f, fort.center.z};
    const bool acrossX = (bounds.max_x - bounds.min_x) < (bounds.max_y - bounds.min_y);
    const Vec3 normal = acrossX ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    const Vec3 tangent = acrossX ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    const auto wallWalk = center + Vec3{0, 0, fort.walk_height};
    fixture.Add(0, wallWalk - tangent * .4f, UnitTroop::Infantry, BattlePlatform::None, 1);
    fixture.Add(1, wallWalk + tangent * .4f, UnitTroop::Infantry, BattlePlatform::None, 1);
    auto world = fixture.Publish();
    SiegeContact expected = SiegeContact::WallWalk;
    SUBCASE("fighters on the intact wall walk") {}
    SUBCASE("fighters at the actual breach") {
        const auto sectionIndex = size_t(section - fixture.scenario.siege_segments.begin());
        world.siege_segments.at(sectionIndex).remaining_hits = 0;
        std::erase(world.scenario.obstacles, bounds);
        world.units[0].pose.position = center - normal;
        world.units[1].pose.position = center + normal;
        expected = SiegeContact::BreachedWall;
    }
    Observer observer;
    const auto alert = Through(observer, world, 20);
    REQUIRE(alert);
    CHECK(alert->kind == Kind::Breach);
    CHECK(alert->siege_contact == expected);
}

TEST_CASE("Waterloo cavalry threatens live unscreened artillery but a gun line can be screened") {
    Fixture fixture;
    const MarchField field{560, 380};
    fixture.scenario.hill = MarchHill(MarchTerrain::Waterloo, field);
    fixture.scenario.obstacles = MarchTerrainAreas(MarchTerrain::Waterloo, field);
    fixture.Add(0, {-90, -110, 0}, UnitTroop::Infantry, BattlePlatform::FieldGun);
    fixture.Add(1, {-75, -110, 0}, UnitTroop::Mounted);
    bool expectThreat = true;
    SUBCASE("no supporting line") {}
    SUBCASE("formed infantry between cavalry and guns") {
        fixture.Add(0, {-83, -110, 0});
        expectThreat = false;
    }
    SUBCASE("mounted target cannot fly overhead") {
        for (auto &pose : std::span(fixture.positions).last(4))
            pose.position.z = 6.f;
        fixture.scenario.regiments.back().flight_capable = true;
        expectThreat = false;
    }
    SUBCASE("wheeled chariots are not cavalry") {
        for (auto &unit : std::span(fixture.scenario.units).last(4))
            unit.platform = BattlePlatform::ScythedChariot;
        expectThreat = false;
    }
    auto world = fixture.Publish();
    if (world.regiments[1].flight_capable)
        world.regiments[1].flight_altitude = FlightAltitude::High;
    Observer observer;
    const auto alert = Through(observer, world, 30);
    CHECK(bool(alert && alert->kind == Kind::Artillery) == expectThreat);
}

TEST_CASE("flank side comes from nearby troops and formation heading") {
    Fixture fixture;
    fixture.Add(0, {0, 0, 0});
    fixture.Add(1, {0, -6, 0});
    bool expectFlank = true;
    SUBCASE("left flank") {}
    SUBCASE("frontal contact") {
        for (auto &pose : std::span(fixture.positions).last(4))
            pose.position = {6, 0, 0};
        expectFlank = false;
    }
    SUBCASE("infantry across a barrier") {
        fixture.scenario.obstacles.push_back({-10, -3.2f, 10, -2.8f, true, TerrainFeature::StoneWall});
        expectFlank = false;
    }
    auto world = fixture.Publish();
    Observer observer;
    const auto alert = Through(observer, world, 25);
    if (expectFlank) {
        REQUIRE(alert);
        CHECK(alert->kind == Kind::Flank);
        CHECK(alert->flank == FlankSide::Left);
    } else {
        CHECK_FALSE(alert);
    }
}

TEST_CASE("distress needs actual nearby enemy fighters despite stale combat flags") {
    auto world = Distress();
    world.regiments.front().melee_engaged = true;
    world.regiments.front().melee_opponent = {2};
    Observer observer;
    bool expectDistress = true;
    SUBCASE("live local threat") {}
    SUBCASE("dead threat") {
        Kill(world, {2});
        expectDistress = false;
    }
    SUBCASE("old contact with now-distant enemy") {
        Move(world, {2}, {60, 0, 0});
        expectDistress = false;
    }
    SUBCASE("unreleased hostile reserve") {
        CHECK_FALSE(Through(observer, world, 30, 0, [](RegimentId r) { return r != RegimentId{2}; }));
        return;
    }
    const auto alert = Through(observer, world, 30);
    CHECK(bool(alert && alert->kind == Kind::Distress) == expectDistress);
}

TEST_CASE("qualifying crossing beats simultaneous distress and keeps its subject") {
    auto fixture = Crossing();
    fixture.Add(0, {35, 40, 0});
    fixture.Add(1, {43, 40, 0});
    auto world = fixture.Publish();
    world.regiments[2].morale = .29f;
    Observer observer;
    const auto alert = Through(observer, world, 20);
    REQUIRE(alert);
    CHECK(alert->kind == Kind::Crossing);
    CHECK(alert->regiment == RegimentId{1});

    // A reinforcement arrives closer to the crossing while the first regiment can still hold.
    const auto center = world.regiments[2].pose.position;
    Move(world, {3}, Vec3{-1, 0, 0} - center);
    const auto later = Through(observer, world, 50);
    REQUIRE(later);
    CHECK(later->regiment == RegimentId{1});
}

TEST_CASE("a pause and a gap in publication cannot complete qualification") {
    auto world = Distress();
    Observer observer;
    CHECK_FALSE(Through(observer, world, 10));
    for (int frame = 0; frame < 120; ++frame)
        CHECK_FALSE(observer.Update(world, 0));
    world.tick = 100;
    CHECK_FALSE(observer.Update(world, 0));
    CHECK_FALSE(Through(observer, world, 119));
    REQUIRE(Through(observer, world, 120));
}

TEST_CASE("an officer offer cannot be accepted after the first published loss of contact") {
    auto world = Distress();
    Observer observer;
    const auto initial = Through(observer, world, 30);
    REQUIRE(initial);
    REQUIRE(initial->actionable);
    REQUIRE(observer.Revalidate(world, 0));
    CHECK_FALSE(observer.Revalidate(world, 1));
    CHECK_FALSE(observer.Revalidate(world, 0, [](RegimentId id) { return id != RegimentId{2}; }));
    ++world.tick;
    Move(world, {2}, {65, 0, 0});
    const auto offer = observer.Update(world, 0);
    REQUIRE(offer);
    REQUIRE(offer->actionable);
    CHECK_FALSE(observer.Revalidate(world, 0));
    Move(world, {2}, {-65, 0, 0});
    CHECK(observer.Revalidate(world, 0));
}

TEST_CASE("relief takes three seconds and the cooldown covers the same subject across kinds") {
    auto world = Distress();
    Observer observer;
    REQUIRE(Through(observer, world, 20));
    Move(world, {2}, {65, 0, 0});
    const auto easing = Through(observer, world, 25);
    REQUIRE(easing);
    CHECK(easing->state == State::Active);
    CHECK_FALSE(easing->actionable);
    const auto pending = Through(observer, world, 84);
    REQUIRE(pending);
    CHECK(pending->state == State::Active);
    const auto relieved = Through(observer, world, 85);
    REQUIRE(relieved);
    CHECK(relieved->state == State::Relieved);
    CHECK_FALSE(relieved->actionable);
    CHECK_FALSE(Through(observer, world, 165));

    Move(world, {2}, {-73, -6, 0});
    CHECK_FALSE(Through(observer, world, 484));
    const auto later = Through(observer, world, 505);
    REQUIRE(later);
    CHECK(later->kind == Kind::Flank);
}

TEST_CASE("a defender disappearing distinguishes occupation from inconclusive abandonment") {
    auto world = Crossing().Publish();
    Observer observer;
    REQUIRE(Through(observer, world, 20));
    Move(world, {1}, {-50, 0, 0});
    State expected = State::Ended;
    SUBCASE("enemy now occupies the crossing") {
        Move(world, {2}, {-7, 0, 0});
        expected = State::Lost;
    }
    SUBCASE("everyone left the crossing") {
        Move(world, {2}, {50, 0, 0});
    }
    REQUIRE(Through(observer, world, 25));
    const auto outcome = Through(observer, world, 85);
    REQUIRE(outcome);
    CHECK(outcome->state == expected);
}

TEST_CASE("loss of the artillery is a loss even if its supporting infantry survives") {
    Fixture fixture;
    fixture.Add(0, {0, 0, 0}, UnitTroop::Infantry, BattlePlatform::FieldGun);
    fixture.Add(1, {13, 0, 0}, UnitTroop::Mounted);
    auto world = fixture.Publish();
    world.units[2].platform = world.units[3].platform = BattlePlatform::None;
    Observer observer;
    REQUIRE(Through(observer, world, 20));
    for (auto &unit : std::span(world.units).first(2)) {
        unit.alive = false;
        unit.control = ControlMode::Dead;
    }
    const auto outcome = Through(observer, world, 85);
    REQUIRE(outcome);
    CHECK(outcome->state == State::Lost);
}

TEST_CASE("result is cleared on rewind, side switch, end, reset or newly hidden subject") {
    auto world = Distress();
    Observer observer;
    REQUIRE(Through(observer, world, 20));
    SUBCASE("same-tick team change") {
        CHECK_FALSE(observer.Update(world, 1));
    }
    SUBCASE("same-tick conclusion") {
        world.outcome = BattleOutcome::Draw;
        CHECK_FALSE(observer.Update(world, 0));
    }
    SUBCASE("rewind") {
        world.tick = 14;
        CHECK_FALSE(observer.Update(world, 0));
    }
    SUBCASE("explicit reset") {
        observer.Reset();
        CHECK_FALSE(observer.Update(world, 0));
    }
    SUBCASE("hidden subject") {
        CHECK_FALSE(observer.Update(world, 0, [](RegimentId r) { return r != RegimentId{1}; }));
    }
}

TEST_CASE("observer leaves the published world untouched") {
    auto world = Crossing().Publish();
    Observer observer;
    for (Tick tick = 0; tick <= 120; ++tick) {
        world.tick = tick;
        const auto before = StateHash(world);
        observer.Update(world, 0);
        CHECK(StateHash(world) == before);
    }
}

TEST_CASE("two nearby formations outside the same bridge mouth are a field contact") {
    auto world = Crossing().Publish();
    Move(world, {1}, {-2, 0, 0});
    Move(world, {2}, {-17, 0, 0});
    Observer observer;
    CHECK_FALSE(Through(observer, world, 40));
}

TEST_CASE("figures removed by a running time corridor cannot threaten a regiment") {
    auto world = Distress();
    world.magic_effects.push_back({.target = {2}, .spell = SpellKind::BookTimeCorridor, .expires_tick = 100});
    Observer observer;
    CHECK_FALSE(Through(observer, world, 40));
}
