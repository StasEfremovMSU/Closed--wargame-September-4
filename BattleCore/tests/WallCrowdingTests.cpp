#include "TestSupport.h"
#include "../src/FortressBodies.h"
#include "battle/Control.h"
#include "battle/FortressEquipment.h"
#include "battle/MarchMission.h"
#include "battle/Navigation.h"
#include "doctest.h"
#include <tuple>

using namespace battle;

namespace {
constexpr Vec3 Landing{-50.f, -35.f, SiegeTowerBridgeHeightM};

Scenario WallCrowding() {
    auto scenario = test::Duel();
    constexpr MarchField field{360, 260};
    constexpr auto terrain = MarchTerrain::EasternDaykan;
    scenario.fortress = MarchFortressLayout(field, terrain);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(terrain, field);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.regiments.front().wall_detachment = true;
    scenario.regiments[0].pose = {Landing, Pi};
    scenario.regiments[1].pose = {{-57.f, -35.f, 0.f}, 0.f};
    for (size_t i = 0; i < scenario.regiments.size(); ++i) {
        auto &regiment = scenario.regiments[i];
        regiment.formation = {1, .7f, .23f};
        regiment.speed = 0.f;
        scenario.units[i].pose = regiment.pose;
        scenario.units[i].health = 30.f;
        scenario.units[i].speed = i ? 3.2f : 0.f;
        scenario.units[i].weapon = {.damage = i ? 10.f : 0.f, .range = .78f,
                                    .cooldown_ticks = 12, .windup_ticks = 3, .base_accuracy = 1.f};
    }
    return scenario;
}

UnitId AddFile(Scenario &scenario, bool attacker, Vec3 point) {
    auto unit = scenario.units[attacker ? 1 : 0];
    unit.id = {scenario.units.size() + 1};
    unit.pose.position = point;
    scenario.units.push_back(unit);
    return unit.id;
}

void ClearEquipment(World &world) {
    world.siege_equipment.clear();
    world.siege_towers.clear();
    world.siege_mantlets.clear();
}

bool OnDeck(const UnitState &unit) {
    return unit.pose.position.z == Landing.z;
}
}

TEST_CASE("fortress.wall_crowding an exterior ladder queues below a blocked dismount") {
    auto scenario = WallCrowding();
    scenario.units[1].pose.position = Landing + Vec3{-SiegeExteriorLadderRunM - .4f, -.38f, -Landing.z};
    const auto second = AddFile(scenario, true, scenario.units[1].pose.position + Vec3{0.f, .76f, 0.f});
    // Both sides of the ladder mouth are occupied before the first file arrives.
    for (float y : {-1.68f, -.99f, -.33f, .33f, .99f, 1.68f})
        for (float x : {-.34f, .34f})
            AddFile(scenario, false, Landing + Vec3{x, y, 0.f});
    for (float y : {-2.05f, 2.05f})
        AddFile(scenario, false, Landing + Vec3{0.f, y, 0.f});
    scenario.units[0].pose.position.y += 6.f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    ClearEquipment(world);
    FindUnit(world, {2})->pose.position = scenario.units[1].pose.position;
    FindUnit(world, second)->pose.position = scenario.units[second.value - 1].pose.position;
    SiegeEquipmentState ladder;
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.pose.position = Landing - Vec3{SiegeExteriorLadderRunM, 0.f, Landing.z};
    ladder.outer_landing = Landing;
    ladder.crew_regiment = {2};
    world.siege_equipment.push_back(ladder);

    const FlatNavigationService nav;
    auto &first_unit = *FindUnit(world, {2});
    auto &second_unit = *FindUnit(world, second);
    for (unsigned tick = 0; tick < 72; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        CAPTURE(tick);
        REQUIRE(first_unit.pose.position.z == 0.f);
        REQUIRE(second_unit.pose.position.z == 0.f);
    }

    for (auto &unit : world.units)
        if (unit.id.value > second.value)
            unit.pose.position.y -= 9.f;
    bool first_landed = false, second_landed = false;
    bool hit = false;
    for (unsigned tick = 0; tick < 250 && !(first_landed && second_landed && !FindUnit(world, {1})->alive); ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        first_landed |= OnDeck(first_unit);
        second_landed |= OnDeck(second_unit);
        if (OnDeck(first_unit) && OnDeck(second_unit))
            REQUIRE(Distance(first_unit.pose.position, second_unit.pose.position) >= .459f);
        hit |= std::ranges::any_of(world.events, [](const auto &event) {
            return event.kind == EventKind::Hit && event.target == UnitId{1};
        });
    }
    CHECK(first_landed);
    CHECK(second_landed);
    CHECK(hit);
    CHECK_FALSE(FindUnit(world, {1})->alive);
}

TEST_CASE("fortress.wall_crowding a tower chooses a free shoulder at an occupied bridge lane") {
    auto scenario = WallCrowding();
    // The lower deck passenger uses the positive-y lane. Side steps at the
    // lane center are covered, but the attacker can step onto the inner edge.
    const auto lane = Landing + Vec3{0.f, .48f, 0.f};
    scenario.units[0].pose.position = lane;
    const auto left = AddFile(scenario, false, lane + Vec3{0.f, -.7f, 0.f});
    const auto right = AddFile(scenario, false, lane + Vec3{0.f, .7f, 0.f});
    const auto boarder = AddFile(scenario, true, Landing + Vec3{0.f, -1.22f, 0.f});
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    ClearEquipment(world);
    SiegeTowerState tower;
    tower.phase = SiegeTowerPhase::Deployed;
    tower.pose.position = Landing - Vec3{SiegeTowerBridgeReachM, 0.f, Landing.z};
    tower.landing = Landing;
    tower.regiment = {2};
    tower.remaining_hits = SiegeTowerMaxHits;
    tower.passengers[1] = {2};
    tower.boarders[1] = {boarder, SiegeTowerBoardingPhase::Landing};
    const float bridge = SiegeTowerBridgeElevation(*world.scenario.fortress, tower);
    FindUnit(world, {2})->pose.position = {lane.x, lane.y, bridge};
    FindUnit(world, boarder)->pose.position.z = bridge;
    world.siege_towers.push_back(tower);

    const FlatNavigationService nav;
    bool hit = false;
    bool landed = false;
    for (unsigned tick = 0; tick < 100 && !hit; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        const auto &passenger = *FindUnit(world, {2});
        if (OnDeck(passenger)) {
            landed = true;
            REQUIRE_FALSE(IsSiegeEquipmentCrew(world, passenger.id));
            for (const auto id : {UnitId{1}, left, right, boarder}) {
                const auto &other = *FindUnit(world, id);
                if (other.alive && OnDeck(other))
                    REQUIRE(Distance(passenger.pose.position, other.pose.position) >= .459f);
            }
        }
        hit |= std::ranges::any_of(world.events, [](const auto &event) {
            return event.kind == EventKind::Hit && event.source == UnitId{2};
        });
    }
    CAPTURE(FindUnit(world, {2})->pose.position.x);
    CAPTURE(FindUnit(world, {2})->pose.position.y);
    CAPTURE(FindUnit(world, {2})->pose.position.z);
    CHECK(landed);
    CHECK(hit);
}

TEST_CASE("fortress.wall_crowding an old stacked landing spreads and keeps contact with the defender") {
    auto scenario = WallCrowding();
    scenario.units[0].health = 60.f;
    for (unsigned i = 0; i < 7; ++i)
        AddFile(scenario, true, Landing);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    ClearEquipment(world);
    for (auto &unit : world.units)
        unit.pose.position = Landing;

    const FlatNavigationService nav;
    bool hit = false;
    for (unsigned tick = 0; tick < 80; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events)
            if (event.kind == EventKind::AttackLaunched && event.target == UnitId{1})
                CHECK(Distance(FindUnit(world, event.source)->pose.position,
                               FindUnit(world, {1})->pose.position) >= .459f);
        hit |= std::ranges::any_of(world.events, [](const auto &event) {
            return event.kind == EventKind::Hit && event.target == UnitId{1};
        });
    }
    for (size_t i = 0; i < world.units.size(); ++i)
        for (size_t j = i + 1; j < world.units.size(); ++j)
            if (world.units[i].alive && world.units[j].alive && OnDeck(world.units[i]) && OnDeck(world.units[j]))
                CHECK(Distance(world.units[i].pose.position, world.units[j].pose.position) >= .459f);
    CHECK(hit);
    CHECK_FALSE(FindUnit(world, {1})->alive);
}

TEST_CASE("fortress.wall_crowding arrivals from separate bridges strike on their landing tick") {
    auto scenario = WallCrowding();
    const auto second = AddFile(scenario, true, scenario.units[1].pose.position);
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    ClearEquipment(world);
    for (const auto id : {UnitId{2}, second}) {
        const auto sign = id == second ? -1.f : 1.f;
        auto &unit = *FindUnit(world, id);
        unit.pose.position = Landing + Vec3{0.f, .5f * sign, .005f};
        SiegeTowerState tower;
        tower.phase = SiegeTowerPhase::Deployed;
        tower.landing = Landing + Vec3{0.f, -.48f * sign, 0.f};
        tower.pose.position = tower.landing - Vec3{SiegeTowerBridgeReachM, 0.f, tower.landing.z};
        tower.regiment = {2};
        tower.remaining_hits = SiegeTowerMaxHits;
        tower.passengers[id == second ? 0 : 1] = id;
        world.siege_towers.push_back(tower);
    }

    const FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(Distance(FindUnit(world, {2})->pose.position, FindUnit(world, second)->pose.position) >= .459f);
    for (const auto id : {UnitId{2}, second}) {
        CHECK(OnDeck(*FindUnit(world, id)));
        CHECK_FALSE(IsSiegeEquipmentCrew(world, id));
        CHECK(std::ranges::any_of(world.events, [&](const auto &event) {
            return event.kind == EventKind::AttackLaunched && event.source == id && event.target == UnitId{1};
        }));
    }
}

TEST_CASE("fortress.wall_crowding a ladder arrival can strike beyond its ordinary march step") {
    auto scenario = WallCrowding();
    scenario.rules.adaptive_battle = true;
    scenario.units[0].pose.position = Landing + Vec3{0.f, .96f, 0.f};
    scenario.units[1].speed = .01f;
    scenario.units[1].weapon.range = .6f;
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    ClearEquipment(world);
    auto &attacker = *FindUnit(world, {2});
    attacker.pose.position = Landing + Vec3{0.f, .255f, .20f};
    SiegeEquipmentState ladder;
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.pose.position = Landing - Vec3{SiegeExteriorLadderRunM, 0.f, Landing.z};
    ladder.outer_landing = Landing;
    ladder.crew_regiment = {2};
    ladder.crew[1] = attacker.id;
    world.siege_equipment.push_back(ladder);

    const FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(OnDeck(attacker));
    CHECK_FALSE(IsSiegeEquipmentCrew(world, attacker.id));
    CHECK(std::ranges::any_of(world.events, [&](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == attacker.id && event.target == UnitId{1};
    }));
}

TEST_CASE("fortress.wall_crowding a long wall bay counts occupants beyond the equipment vicinity") {
    auto created = CreateWorld(test::Duel(2), 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.units[0].pose.position = {.2f, 0.f, Landing.z};
    world.units[1].pose.position = {25.f, 0.f, Landing.z};
    world.units[2].pose.position = {30.f, 0.f, 0.f};
    world.units[3].pose.position = {30.f, 0.f, Landing.z};
    world.units[3].alive = false;

    const FortressBodies bodies(world, nullptr, Obstacle{-2.f, -2.f, 2.f, 2.f});
    CHECK(bodies.Count({0.f, -.5f, 1.f, .5f}, Landing.z, .18f) == 1);
    CHECK(bodies.Count({0.f, -.5f, 50.f, .5f}, Landing.z, .18f) == 2);
}

TEST_CASE("fortress.wall_crowding overlapping equipment dismounts drain in order") {
    bool crossing_bridge = false;
    bool use_tower = false;
    SUBCASE("two portable ladders") {}
    SUBCASE("portable ladder and tower at the bridge lip") { use_tower = true; crossing_bridge = true; }
    SUBCASE("portable ladder and tower already dismounting") { use_tower = true; }
    auto scenario = WallCrowding();
    scenario.rules.tactical_command = true;
    scenario.units[0].pose.position.y += 8.f;
    const auto second = AddFile(scenario, true, Landing + Vec3{0.f, .28f, -1.35f});
    auto made = CreateWorld(scenario, 8513);
    REQUIRE(made);
    auto &world = made.value;
    ClearEquipment(world);
    for (const auto [id, y, height] : {std::tuple{UnitId{2}, -.10f, -.15f}, std::tuple{second, .16f, -1.35f}}) {
        if (use_tower && id == second) {
            SiegeTowerState tower;
            tower.phase = SiegeTowerPhase::Deployed;
            tower.landing = Landing + Vec3{0.f, .98f, 0.f};
            tower.pose.position = tower.landing - Vec3{SiegeTowerBridgeReachM, 0.f, Landing.z};
            tower.regiment = {2};
            tower.remaining_hits = SiegeTowerMaxHits;
            tower.boarders[0] = {second, crossing_bridge ? SiegeTowerBoardingPhase::Crossing :
                SiegeTowerBoardingPhase::Landing};
            const auto bridge = SiegeTowerBridgeElevation(*world.scenario.fortress, tower);
            FindUnit(world, second)->pose.position = {tower.landing.x - (crossing_bridge ? .04f : 0.f),
                                                     tower.landing.y - 1.22f, bridge};
            world.siege_towers.push_back(tower);
            continue;
        }
        const auto top = Landing + Vec3{0.f, y, 0.f};
        SiegeEquipmentState ladder;
        ladder.phase = SiegeEquipmentPhase::Emplaced;
        ladder.pose.position = top - Vec3{SiegeExteriorLadderRunM, 0.f, Landing.z};
        ladder.outer_landing = top;
        ladder.crew_regiment = {2};
        ladder.crew[0] = id;
        world.siege_equipment.push_back(ladder);
        auto &unit = *FindUnit(world, id);
        unit.pose.position = top + Vec3{0.f, -.38f, height};
    }
    const FlatNavigationService nav;
    bool first_landed = false, second_landed = false;
    for (unsigned tick = 0; tick < 130 && !(first_landed && second_landed); ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        first_landed |= OnDeck(*FindUnit(world, {2}));
        second_landed |= OnDeck(*FindUnit(world, second));
        if (OnDeck(*FindUnit(world, {2})) && OnDeck(*FindUnit(world, second)))
            CHECK(Distance(FindUnit(world, {2})->pose.position, FindUnit(world, second)->pose.position) >= .459f);
    }
    CHECK(first_landed);
    CHECK(second_landed);
}
