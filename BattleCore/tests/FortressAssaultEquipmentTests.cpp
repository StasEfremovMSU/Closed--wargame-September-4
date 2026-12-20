#include "TestSupport.h"
#include "../src/Fortress.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Snapshot.h"
#include "doctest.h"

using namespace battle;

namespace {
void AddCompany(Scenario &scenario, RegimentId id, int team, Vec3 start, uint32_t count = 8, uint32_t columns = 4,
                float spacing = 1.f) {
    RegimentSpec company;
    company.id = id;
    company.team = team;
    company.pose = {start, team ? 0.f : Pi};
    company.formation = {std::min(count, columns), spacing, .23f};
    company.rally_point = start;
    scenario.regiments.push_back(company);
    auto unit_id = 10 * id.value;
    for (const auto slot : BuildFormationSlots(company.formation, company.pose, count)) {
        UnitSpec unit;
        unit.id = {++unit_id};
        unit.regiment = id;
        unit.pose = slot;
        unit.health = 24.f;
        unit.speed = 3.2f;
        scenario.units.push_back(unit);
    }
}

Scenario EquipmentTerrain(MarchTerrain terrain, MarchField field) {
    Scenario scenario;
    scenario.rules.ranged_cohorts = 1;
    scenario.fortress = MarchFortressLayout(field, terrain);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(terrain, field);
    scenario.field_bounds = TerrainFieldBounds{field.HalfWidth(), field.HalfHeight()};
    return scenario;
}
}

TEST_CASE("fortress.equipment_small Daykan crews take ladders when no formation can man a ram") {
    constexpr MarchField field{360, 260};
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, field);
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    AddCompany(scenario, {2}, 1, {-75.f, -55.f, 0.f}, 2);
    AddCompany(scenario, {3}, 1, {-75.f, -30.f, 0.f}, 2);
    AddCompany(scenario, {4}, 1, {-75.f, -10.f, 0.f}, 2);
    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    const auto &equipment = created.value.siege_equipment;
    REQUIRE(equipment.size() == 3);
    for (const auto &ladder : equipment) {
        CHECK(ladder.outer_landing.has_value());
        CHECK(ladder.phase == SiegeEquipmentPhase::Carrying);
        CHECK(std::ranges::count(ladder.crew, UnitId{}) == 2);
    }
    for (int tick = 0; tick < 600; ++tick) {
        ++created.value.tick;
        AdvanceFortressEquipment(created.value);
    }
    for (const auto &ladder : equipment)
        CHECK(ladder.phase == SiegeEquipmentPhase::Emplaced);
}

TEST_CASE("fortress.equipment_ram replacement marches to an abandoned ram before resuming the assault") {
    constexpr MarchField field{180, 110};
    auto scenario = EquipmentTerrain(MarchTerrain::AntiqueFortress, field);
    const float west = scenario.fortress->center.x - scenario.fortress->half_width;
    AddCompany(scenario, {1}, 0, {west + 8.f, 8.f, 0.f});
    AddCompany(scenario, {2}, 1, {west - 13.f, 0.f, 0.f});
    AddCompany(scenario, {3}, 1, {west - 52.f, 0.f, 0.f});
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    std::erase_if(world.siege_equipment, [](const auto &equipment) {
        return equipment.kind == SiegeEquipmentKind::Ladder;
    });
    REQUIRE(world.siege_equipment.size() == 1);
    auto &ram = world.siege_equipment.front();
    const auto gate = FortressGateSegment(world);
    REQUIRE(gate);
    auto &fallen = *FindRegiment(world, {2});
    const Vec3 abandoned{west - 9.f, 0.f, 0.f};
    ram.pose.position = abandoned;
    ram.phase = SiegeEquipmentPhase::Carrying;
    ram.siege_segment = gate;
    ram.crew_regiment = fallen.id;
    std::copy_n(fallen.units.begin(), ram.crew.size(), ram.crew.begin());
    for (const auto id : fallen.units) {
        auto &unit = *FindUnit(world, id);
        unit.alive = false;
        unit.health = 0.f;
        unit.control = ControlMode::Dead;
    }
    fallen.units.clear();
    fallen.slots.clear();
    ++world.tick;
    AdvanceFortressEquipment(world);
    CHECK(ram.phase == SiegeEquipmentPhase::Parked);
    const auto start = FindRegiment(world, {3})->pose.position;
    const GridNavigationService nav(scenario.obstacles, 1.f, 181, 111, {-90.f, -55.f, 0.f});
    for (int tick = 0; tick < 120 && ram.phase == SiegeEquipmentPhase::Parked; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(ram.phase == SiegeEquipmentPhase::Approaching);
    CHECK(ram.crew_regiment == RegimentId{3});
    CHECK(ram.pose.position == abandoned);
    CHECK_FALSE(ram.crew.front());
    const auto restored = Restore(Capture(world));
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));

    const auto initial_hits = world.siege_segments[gate - 1].remaining_hits;
    float rearmost = ram.pose.position.x;
    for (int tick = 0; tick < 950 && world.siege_segments[gate - 1].remaining_hits == initial_hits; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        rearmost = std::min(rearmost, ram.pose.position.x);
    }
    CHECK(Distance(FindRegiment(world, {3})->pose.position, start) > 30.f);
    CHECK(rearmost >= abandoned.x - .01f);
    CHECK(ram.pose.position.x > abandoned.x + 3.f);
    CHECK(world.siege_segments[gate - 1].remaining_hits < initial_hits);
}

TEST_CASE("fortress.equipment_ram a relief detail can reach the court ram ahead of its company") {
    auto scenario = EquipmentTerrain(MarchTerrain::Palaepaphos, {200, 122});
    AddCompany(scenario, {1}, 0, {90.f, -50.f, 0.f});
    AddCompany(scenario, {2}, 1, {-9.f, 7.f, 0.f});
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    const Pose abandoned{{17.85f, 7.f, 0.f}, 0.f};
    world.siege_equipment = {{SiegeEquipmentKind::Ram, SiegeEquipmentPhase::Parked, abandoned}};
    const GridNavigationService nav(scenario.obstacles, 1.f, 201, 123, {-100.f, -61.f, 0.f});
    PlanFortressRam(world, nav, {});
    REQUIRE(Step(world, {}, {}, nav));
    auto &company = *FindRegiment(world, {2});
    auto &ram = world.siege_equipment.front();
    REQUIRE(ram.phase == SiegeEquipmentPhase::Approaching);
    REQUIRE(ram.siege_segment == FortressOuterGateSegment(world));
    REQUIRE(company.order);
    REQUIRE(company.order->id == ram.approach_order);
    REQUIRE(company.order->status == OrderStatus::Active);
    REQUIRE(Distance(company.pose.position, abandoned.position) > 22.f);
    for (size_t i = 0; i < 4; ++i)
        FindUnit(world, company.units[i])->pose.position = {-3.f, 5.5f + float(i), 0.f};
    world.tick = 40;
    auto expected = SiegeEquipmentPhase::Approaching;
    auto expected_order = OrderStatus::Active;
    SUBCASE("four reachable infantry claim the ram without moving it or teleporting") {
        expected = SiegeEquipmentPhase::Carrying;
        expected_order = OrderStatus::Completed;
    }
    SUBCASE("the fourth soldier is outside the detached crew radius") {
        FindUnit(world, company.units[3])->pose.position.x = -5.f;
    }
    SUBCASE("only three infantry are available in the company") {
        for (size_t i = 3; i < company.units.size(); ++i)
            FindUnit(world, company.units[i])->speed = 0.f;
        expected = SiegeEquipmentPhase::Parked;
        expected_order = OrderStatus::Cancelled;
    }
    SUBCASE("a barrier cuts off the detail") {
        world.scenario.obstacles.push_back({5.f, 2.f, 6.f, 12.f});
    }
    SUBCASE("enemy ranks block the detached crew") {
        FindRegiment(world, {1})->pose.position = {8.f, 7.f, 0.f};
    }
    SUBCASE("the company panics") {
        company.panic = true;
        expected = SiegeEquipmentPhase::Parked;
        expected_order = OrderStatus::Cancelled;
    }
    SUBCASE("the approach failed") {
        company.order->status = OrderStatus::Failed;
        expected = SiegeEquipmentPhase::Parked;
        expected_order = OrderStatus::Failed;
    }
    SUBCASE("the approach timed out") {
        world.tick = 2440;
        expected = SiegeEquipmentPhase::Parked;
        expected_order = OrderStatus::Cancelled;
    }
    SUBCASE("a replacement order remains in force") {
        company.order->id = {world.next_order_id++};
        expected = SiegeEquipmentPhase::Parked;
    }
    SUBCASE("a manual pickup waits for the company") {
        ram.siege_segment = 0;
        company.order->player_direct = true;
        company.order->priority = PlayerOrderPriority;
    }
    AdvanceFortressEquipment(world);
    CHECK(company.order->status == expected_order);
    CHECK(ram.pose == abandoned);
    REQUIRE(ram.phase == expected);
    if (expected == SiegeEquipmentPhase::Carrying) {
        CHECK(company.route.empty());
        for (size_t i = 0; i < 4; ++i) {
            CHECK(std::ranges::count(ram.crew, company.units[i]) == 1);
            CHECK(FindUnit(world, company.units[i])->pose.position == Vec3{-3.f, 5.5f + float(i), 0.f});
        }
    } else {
        CHECK(std::ranges::count(ram.crew, UnitId{}) == 4);
    }
}

TEST_CASE("fortress.Daykan a ram crew resumes the assault through a road too narrow for its regiment") {
    constexpr MarchField field{360, 260};
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, field);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    AddCompany(scenario, {1}, 0, {8.f, -11.f, 0.f});
    constexpr float company_start = -77.5f;
    AddCompany(scenario, {2}, 1, {company_start, -20.f, 0.f}, 96);
    auto &authored = scenario.regiments.back();
    authored.formation.columns = 24;
    const auto slots = BuildFormationSlots(authored.formation, authored.pose, 96);
    for (size_t figure = 0; figure < slots.size(); ++figure)
        scenario.units[8 + figure].pose = slots[figure];
    scenario.obstacles.push_back({-66.f, -29.f, -54.f, -23.f});
    scenario.obstacles.push_back({-66.f, -17.f, -54.f, -11.f});

    auto created = CreateWorld(scenario, 26);
    REQUIRE(created);
    auto &world = created.value;
    const auto first_ram = std::ranges::find(world.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    REQUIRE(first_ram != world.siege_equipment.end());
    auto recovered = *first_ram;
    float yaw = 0.f;
    SUBCASE("ram aligned with the road") {}
    SUBCASE("ram must turn into line before rolling") { yaw = .55f; }
    recovered.pose = {{-73.8f, -20.f, 0.f}, yaw};
    world.siege_equipment = {recovered};
    auto &ram = world.siege_equipment.front();
    world.tick = ram.phase_started = 80;
    const auto gate = FortressOuterGateSegment(world);
    const auto &door = world.scenario.siege_segments[gate - 1].bounds;
    const Pose strike{{door.min_x - 3.f, -20.f, 0.f}, 0.f};
    GridNavigationService nav(world.scenario.obstacles, .5f, 721, 521, {-180.f, -130.f, 0.f});
    auto &company = *FindRegiment(world, {2});
    REQUIRE(nav.CanTraverse({ram.pose.position, 0.f}, strike, {2.28f, 5.14f}));
    REQUIRE_FALSE(nav.CanTraverse(company.pose, strike, Footprint(company)));
    const auto hits = world.siege_segments[gate - 1].remaining_hits;
    for (unsigned tick = 0; tick < 260 && ram.pose.position.x < -72.f; ++tick) {
        const auto previous = ram.pose;
        REQUIRE(Step(world, {}, {}, nav));
        if (previous.yaw != 0.f)
            CHECK(ram.pose.position == previous.position);
    }
    REQUIRE(ram.pose.position.x >= -72.f);
    REQUIRE(ram.phase == SiegeEquipmentPhase::Carrying);
    const auto surviving_file = ram.crew;
    auto &casualty = *FindUnit(world, ram.crew.front());
    casualty.alive = false;
    casualty.health = 0.f;
    casualty.control = ControlMode::Dead;
    std::erase(company.units, casualty.id);
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(ram.phase == SiegeEquipmentPhase::Carrying);
    for (size_t i = 1; i < surviving_file.size(); ++i)
        CHECK(ram.crew[i] == surviving_file[i]);
    for (unsigned tick = 0; tick < 650 && world.siege_segments[gate - 1].remaining_hits == hits; ++tick) {
        const auto previous = ram.pose.position;
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(Distance(ram.pose.position, previous) <= .11f);
    }
    CHECK(ram.pose.position.x > -54.f);
    CHECK(world.siege_segments[gate - 1].remaining_hits < hits);
    CHECK(company.pose.position.x > company_start + 5.f);
}

TEST_CASE("fortress.Daykan the outer ram clears the road when its usual withdrawal point is obstructed") {
    constexpr MarchField field{360, 260};
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, field);
    AddCompany(scenario, {1}, 0, {8.f, -11.f, 0.f});
    AddCompany(scenario, {2}, 1, {-75.f, -20.f, 0.f});
    scenario.obstacles.push_back({-41.4f, -23.f, -40.5f, -17.f});
    auto created = CreateWorld(scenario, 26);
    REQUIRE(created);
    auto &world = created.value;
    const auto gate = FortressOuterGateSegment(world);
    auto &company = *FindRegiment(world, {2});
    REQUIRE(DamageSiegeSegment(world, gate, company.units.front(), SiegeGateHits));
    world.siege_equipment = {{.kind = SiegeEquipmentKind::Ram, .phase = SiegeEquipmentPhase::Withdrawing,
                             .pose = {{-44.5f, -20.f, 0.f}, 0.f}, .crew_regiment = company.id,
                             .siege_segment = gate}};
    auto &ram = world.siege_equipment.front();
    std::copy_n(company.units.begin(), ram.crew.size(), ram.crew.begin());
    for (size_t i = 0; i < ram.crew.size(); ++i)
        FindUnit(world, ram.crew[i])->pose.position = ram.pose.position +
            Vec3{i < 2 ? -.75f : .65f, i % 2 == 0 ? -1.f : 1.f, 0.f};
    for (unsigned tick = 0; tick < 100 && ram.phase != SiegeEquipmentPhase::Parked; ++tick) {
        ++world.tick;
        const auto previous = ram.pose.position;
        AdvanceFortressEquipment(world);
        CHECK(Distance(ram.pose.position, previous) <= .11f);
    }
    CHECK(ram.phase == SiegeEquipmentPhase::Parked);
    CHECK(std::abs(ram.pose.position.y + 20.f) >= 4.f);
}

TEST_CASE("fortress.Daykan an abandoned ram in the breached gateway yields to the assault files") {
    constexpr MarchField field{360, 260};
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, field);
    AddCompany(scenario, {1}, 0, {8.f, -11.f, 0.f});
    AddCompany(scenario, {2}, 1, {-57.f, -20.f, 0.f});
    auto created = CreateWorld(scenario, 26);
    REQUIRE(created);
    auto &world = created.value;
    const auto gate = FortressOuterGateSegment(world);
    const auto actor = FindRegiment(world, {2})->units.front();
    world.siege_equipment = {{.kind = SiegeEquipmentKind::Ram,
                             .phase = SiegeEquipmentPhase::Parked,
                             .pose = {{-51.f, -20.f, 0.f}, 0.f}}};
    const Pose outside{{-54.f, -20.f, 0.f}, 0.f}, inside{{-46.f, -20.f, 0.f}, 0.f};
    constexpr FormationFootprint file{.46f, .46f};
    CHECK(FortressRamPassageLimit(world, outside, inside, file) < 1.f);
    REQUIRE(DamageSiegeSegment(world, gate, actor, SiegeGateHits));
    CHECK(FortressRamPassageLimit(world, outside, inside, file) == 1.f);
    const Pose courtyard{{-35.f, -20.f, 0.f}, 0.f};
    world.siege_equipment.push_back({.kind = SiegeEquipmentKind::Ram,
                                     .phase = SiegeEquipmentPhase::Parked,
                                     .pose = {{-40.f, -20.f, 0.f}, 0.f}});
    const auto limit = FortressRamPassageLimit(world, outside, courtyard, file);
    CHECK(limit < 1.f);
    CHECK(outside.position.x + (courtyard.position.x - outside.position.x) * limit > -46.f);
    world.siege_equipment.pop_back();
    GridNavigationService nav(world.scenario.obstacles, .5f, 721, 521, {-180.f, -130.f, 0.f});
    for (unsigned tick = 0; tick < 200 && FindUnit(world, actor)->pose.position.x < -48.f; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(FindUnit(world, actor)->pose.position.x > -48.f);

}

TEST_CASE("fortress.equipment_tower support companies close in before their soldiers board distinct towers") {
    constexpr MarchField field{360, 260};
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, field);
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    AddCompany(scenario, {2}, 1, {-80.f, -35.f, 0.f});
    AddCompany(scenario, {3}, 1, {-80.f, -5.f, 0.f});
    AddCompany(scenario, {4}, 1, {-95.f, -19.f, 0.f});
    auto created = CreateWorld(scenario, 15);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    for (const unsigned id : {2, 3}) {
        const auto lane = FindRegiment(world, {id})->pose.position.y;
        SiegeTowerState tower;
        tower.pose.position = {-50.f - SiegeTowerBridgeReachM, lane, 0.f};
        tower.landing = {-50.f, lane, SiegeTowerBridgeHeightM};
        tower.regiment = {id};
        tower.phase = SiegeTowerPhase::Deployed;
        tower.remaining_hits = SiegeTowerMaxHits;
        world.siege_towers.push_back(tower);
    }
    const GridNavigationService nav(scenario.obstacles, 1.f, 361, 261, {-180.f, -130.f, 0.f});
    std::array<RegimentId, 2> feeders{{{2}, {3}}};
    SUBCASE("each owner feeds its tower") {}
    SUBCASE("an allied company relieves the tower owner under a player hold order") {
        const auto *owner = FindRegiment(world, {2});
        Order hold;
        hold.recipient = owner->id;
        hold.type = OrderType::HoldLine;
        hold.point = owner->pose.position;
        hold.priority = PlayerOrderPriority;
        hold.player_direct = true;
        REQUIRE(SubmitOrder(world, hold) == Status::Ok);
        feeders[0] = {4};
    }
    SUBCASE("an allied company relieves the tower owner at a player-assigned post") {
        auto &owner = *FindRegiment(world, {2});
        Order march;
        march.id = {world.next_order_id++};
        march.recipient = owner.id;
        march.type = OrderType::MoveTo;
        march.point = owner.pose.position;
        march.priority = PlayerOrderPriority;
        march.player_direct = true;
        march.status = OrderStatus::Completed;
        owner.order = march;
        feeders[0] = {4};
    }
    REQUIRE(Step(world, {}, {}, nav));
    for (const auto &tower : world.siege_towers)
        CHECK(std::ranges::none_of(tower.boarders, [](const auto &boarder) { return bool(boarder.unit); }));
    const auto restored = Restore(Capture(world));
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));

    std::set<RegimentId> boarding;
    for (int tick = 0; tick < 480 && boarding.size() < 2; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &tower : world.siege_towers) {
            for (const auto &boarder : tower.boarders) {
                if (!boarder.unit)
                    continue;
                const auto &unit = *FindUnit(world, boarder.unit);
                CHECK(unit.regiment == feeders[tower.regiment.value - 2]);
                CHECK(Distance(FindRegiment(world, unit.regiment)->pose.position, tower.pose.position) < 10.f);
                CHECK(Distance(unit.pose.position, tower.pose.position) < 10.f);
                boarding.insert(unit.regiment);
            }
        }
    }
    CHECK(boarding.size() == 2);
}

TEST_CASE("fortress.equipment_ladders Daykan issues six exterior ladders to separate companies that plant them") {
    constexpr MarchField field{360, 260};
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, field);
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    AddCompany(scenario, {2}, 1, {-68.f, -20.f, 0.f});
    const std::array lanes{-55.f, -30.f, -10.f, 17.f, 29.f, 52.f};
    for (unsigned index = 0; index < lanes.size(); ++index)
        AddCompany(scenario, {index + 3}, 1, {-83.f, lanes[index], 0.f});
    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    std::set<RegimentId> companies;
    std::vector<std::pair<size_t, UnitId>> ladders;
    for (size_t i = 0; i < world.siege_equipment.size(); ++i) {
        const auto &ladder = world.siege_equipment[i];
        if (!ladder.outer_landing)
            continue;
        CHECK(ladder.phase == SiegeEquipmentPhase::Carrying);
        REQUIRE(ladder.crew.front());
        CHECK(ladder.crew_regiment != RegimentId{2});
        CHECK(FindUnit(world, ladder.crew.front())->regiment == ladder.crew_regiment);
        CHECK(companies.insert(ladder.crew_regiment).second);
        ladders.emplace_back(i, ladder.crew.front());
    }
    REQUIRE(ladders.size() == 6);
    const auto repair = std::ranges::find_if(ladders, [&](const auto &entry) {
        return world.siege_equipment[entry.first].outer_landing->y > 0.f;
    });
    REQUIRE(repair != ladders.end());
    auto &ladder = world.siege_equipment[repair->first];
    auto &casualty = *FindUnit(world, repair->second);
    casualty.alive = false;
    casualty.health = 0.f;
    casualty.control = ControlMode::Dead;
    const auto original_crew = ladder.crew;
    const auto pickup_pose = ladder.pose;
    ++world.tick;
    AdvanceFortressEquipment(world);
    REQUIRE(ladder.phase == SiegeEquipmentPhase::Carrying);
    CHECK(ladder.pose.position.x > pickup_pose.position.x);
    CHECK(ladder.crew[0] != casualty.id);
    CHECK(ladder.crew[1] == original_crew[1]);
    REQUIRE(ladder.crew[0]);
    CHECK(FindUnit(world, ladder.crew[0])->regiment == ladder.crew_regiment);
    repair->second = ladder.crew[0];
    for (int tick = 0; tick < 720; ++tick) {
        ++world.tick;
        AdvanceFortressEquipment(world);
    }
    for (const auto &[index, carrier] : ladders) {
        const auto &ladder = world.siege_equipment[index];
        CHECK(ladder.phase == SiegeEquipmentPhase::Emplaced);
        const auto point = FindUnit(world, carrier)->pose.position;
        CHECK(point.z == ladder.outer_landing->z);
        CHECK(CanStandOnFortressDeck(world, point));
    }
}

TEST_CASE("fortress.equipment_reinforcements Daykan infantry approach their raised flank ladder in formation") {
    constexpr MarchField field{360, 260};
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, field);
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    AddCompany(scenario, {2}, 1, {-77.f, 73.f, 0.f});
    AddCompany(scenario, {3}, 1, {-105.f, 52.f, 0.f});
    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    SiegeEquipmentState ladder;
    ladder.kind = SiegeEquipmentKind::Ladder;
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.pose.position = {-50.f - SiegeExteriorLadderRunM, 52.f, 0.f};
    ladder.outer_landing = Vec3{-50.f, 52.f, SiegeTowerBridgeHeightM};
    ladder.crew_regiment = {3};
    world.siege_equipment.push_back(ladder);
    auto &crew = *FindRegiment(world, {3});
    crew.order = Order{.recipient = crew.id, .type = OrderType::HoldLine, .priority = PlayerOrderPriority,
                       .point = crew.pose.position, .status = OrderStatus::Active, .player_direct = true};
    const GridNavigationService nav(scenario.obstacles, 1.f, 361, 261, {-180.f, -130.f, 0.f});
    const auto &company = *FindRegiment(world, {2});
    std::set<UnitId> landed;
    for (unsigned tick = 0; tick < 650 && landed.size() < 3; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto id : company.units) {
            const auto &unit = *FindUnit(world, id);
            if (unit.pose.position.z == ladder.outer_landing->z && CanStandOnFortressDeck(world, unit.pose.position))
                landed.insert(id);
        }
    }
    CHECK(Distance(company.pose.position, ladder.pose.position) < 14.f);
    CHECK(landed.size() >= 3);
}

TEST_CASE("fortress.equipment_reinforcements a rear company stages behind a crewed ram") {
    constexpr MarchField field{360, 260};
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, field);
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    AddCompany(scenario, {2}, 1, {-69.f, -10.f, 0.f});
    float rear_x = -101.f;
    SUBCASE("first reserve line") {}
    SUBCASE("Daykan rear line") {
        rear_x = -155.f;
    }
    AddCompany(scenario, {3}, 1, {rear_x, -8.f, 0.f});
    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_towers.clear();
    world.siege_equipment.clear();
    SiegeEquipmentState ram;
    ram.kind = SiegeEquipmentKind::Ram;
    ram.phase = SiegeEquipmentPhase::Approaching;
    ram.pose.position = {-69.f, -10.f, 0.f};
    ram.crew_regiment = {2};
    ram.crew = {{{21}, {22}, {23}, {24}}};
    ram.siege_segment = FortressOuterGateSegment(world);
    REQUIRE(ram.siege_segment != 0);
    world.siege_equipment.push_back(ram);

    const auto points = SiegePotentialDebug(world, SiegePotentialLayer::Attack);
    const auto peak = std::ranges::find(points, SiegePotentialKind::Equipment, &SiegePotentialPoint::kind);
    REQUIRE(peak != points.end());
    CHECK(peak->value >= 90.f);
    CHECK(std::ranges::any_of(points, [&](const auto &point) {
        return point.kind == SiegePotentialKind::Terrain && point.enclosure == 0 && point.value >= 25.f &&
            Distance(point.position, ram.pose.position) >= 30.f;
    }));
    CHECK(std::ranges::any_of(points, [&](const auto &point) {
        return point.kind == SiegePotentialKind::Terrain && point.enclosure == 0 && point.value > 0.f &&
            Distance(point.position, Vec3{rear_x, -8.f, 0.f}) < 3.f;
    }));

    const FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    const auto staging = std::ranges::find(world.pending_orders, RegimentId{3}, &Order::recipient);
    REQUIRE(staging != world.pending_orders.end());
    CHECK(staging->type == OrderType::MoveTo);
    CHECK(staging->point.x < ram.pose.position.x);
    CHECK(Distance(staging->point, ram.pose.position) <= 14.f);
}

TEST_CASE("fortress.equipment_reinforcements a rear company moves to an occupied tower's shoulder") {
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, {360, 260});
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    AddCompany(scenario, {2}, 1, {-66.f, -35.f, 0.f});
    const Vec3 rear{-94.f, -33.f, 0.f};
    AddCompany(scenario, {3}, 1, rear);
    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    SiegeTowerState tower;
    tower.pose.position = {-50.f - SiegeTowerBridgeReachM, -35.f, 0.f};
    tower.landing = {-50.f, -35.f, SiegeTowerBridgeHeightM};
    tower.regiment = {2};
    tower.phase = SiegeTowerPhase::Deployed;
    tower.remaining_hits = SiegeTowerMaxHits;
    world.siege_towers.push_back(tower);

    const GridNavigationService nav(scenario.obstacles, 1.f, 361, 261, {-180.f, -130.f, 0.f});
    PlanFortressAssault(world, nav);
    const auto order = std::ranges::find(world.pending_orders, RegimentId{3}, &Order::recipient);
    REQUIRE(order != world.pending_orders.end());
    CHECK(order->type == OrderType::MoveTo);
    CHECK(order->point.x < tower.pose.position.x);
    CHECK(std::abs(order->point.y - tower.pose.position.y) > 2.f);
    CHECK(Distance(order->point, tower.pose.position) < 14.f);
    for (unsigned tick = 0; tick < 140; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(Distance(FindRegiment(world, {3})->pose.position, tower.pose.position) <
          Distance(rear, tower.pose.position) - 10.f);
}

TEST_CASE("fortress.equipment_reinforcements a distant company advances when both ram posts are filled") {
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, {360, 260});
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    AddCompany(scenario, {2}, 1, {-69.f, -10.f, 0.f});
    const Vec3 rear{-155.f, -10.f, 0.f};
    AddCompany(scenario, {3}, 1, rear);
    constexpr Vec3 ram_point{-69.f, -10.f, 0.f};
    const auto size = Footprint(scenario.regiments.back().formation, 8);
    for (unsigned index = 0; index < 2; ++index)
        AddCompany(scenario, {4 + index}, 1, ram_point +
            Vec3{-.5f * size.depth_m - 4.f, (index ? 1.f : -1.f) * (size.width_m + .7f), 0.f});
    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_towers.clear();
    world.siege_equipment.clear();
    auto &ram = world.siege_equipment.emplace_back();
    ram.kind = SiegeEquipmentKind::Ram;
    ram.phase = SiegeEquipmentPhase::Approaching;
    ram.pose.position = ram_point;
    ram.crew_regiment = {2};
    ram.crew = {{{21}, {22}, {23}, {24}}};
    ram.siege_segment = FortressOuterGateSegment(world);
    for (const auto id : {RegimentId{4}, RegimentId{5}}) {
        auto &company = *FindRegiment(world, id);
        company.order = Order{.recipient = id, .type = OrderType::HoldLine, .priority = SiegeAssaultPriority - 1,
                              .point = company.pose.position, .status = OrderStatus::Completed, .facing = 0.f};
    }

    const FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    const auto order = std::ranges::find(world.pending_orders, RegimentId{3}, &Order::recipient);
    REQUIRE(order != world.pending_orders.end());
    CHECK(order->type == OrderType::MoveTo);
    CHECK(order->point.x >= rear.x + 15.f);
    CHECK(order->point.x <= rear.x + 24.f);
    CHECK(std::abs(order->point.y - rear.y) <= 5.f);

    // At the last feeder post, the full primary queue should leave the
    // company in place until a shoulder opens.
    auto &rear_company = *FindRegiment(world, {3});
    rear_company.order = *order;
    rear_company.pose.position.x = ram_point.x - 26.f - .5f * size.depth_m;
    rear_company.order->point = rear_company.pose.position;
    rear_company.order->status = OrderStatus::Completed;
    std::erase_if(world.pending_orders, [&](const Order &pending) {
        return pending.recipient == rear_company.id;
    });
    world.tick = 14;
    PlanFortressAssault(world, nav);
    const auto waiting = std::ranges::find(world.pending_orders, rear_company.id, &Order::recipient);
    REQUIRE(waiting != world.pending_orders.end());
    CHECK(waiting->type == OrderType::HoldLine);
    CHECK(waiting->point == rear_company.pose.position);
    rear_company.order = *waiting;
    rear_company.order->status = OrderStatus::Active;
    std::erase_if(world.pending_orders, [&](const Order &pending) {
        return pending.recipient == rear_company.id;
    });
    ++world.tick;
    PlanFortressAssault(world, nav);
    CHECK(std::ranges::none_of(world.pending_orders, [&](const Order &pending) {
        return pending.recipient == rear_company.id;
    }));
}

TEST_CASE("fortress.equipment_reinforcements a rear file advances from its old post to a busy breach") {
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, {360, 260});
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    AddCompany(scenario, {2}, 1, {-51.f, -20.f, 0.f});
    const Vec3 rear{-74.f, -17.f, 0.f};
    AddCompany(scenario, {3}, 1, rear);
    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    const auto gate = FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, gate, {21}, SiegeGateHits));
    FindRegiment(world, {2})->fortress_transit = FortressTransit{.segment = gate};
    auto &company = *FindRegiment(world, {3});
    company.siege_assault_release = 0;
    company.order = Order{.recipient = company.id, .type = OrderType::HoldLine,
                          .priority = SiegeAssaultPriority - 1, .point = rear, .status = OrderStatus::Completed,
                          .facing = 0.f};
    world.tick = 20;

    const FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    const auto order = std::ranges::find(world.pending_orders, company.id, &Order::recipient);
    REQUIRE(order != world.pending_orders.end());
    CHECK(order->type == OrderType::MoveTo);
    CHECK(order->point.x > rear.x + 10.f);
    CHECK(order->point.x < SiegeSegmentAimPoint(world, gate).x);
}

TEST_CASE("fortress.equipment_reinforcements Daykan flank companies close laterally from the curtain line") {
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, {360, 260});
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    float flank = -123.f;
    SUBCASE("south of the curtain") {}
    SUBCASE("north of the curtain") { flank = 91.f; }
    const Vec3 start{-76.f, flank, 0.f};
    AddCompany(scenario, {3}, 1, start);
    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    const auto gate = FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, gate, {31}, SiegeGateHits));
    auto &company = *FindRegiment(world, {3});
    company.order = Order{.recipient = company.id, .type = OrderType::HoldLine,
                          .priority = SiegeAssaultPriority - 1, .point = start, .status = OrderStatus::Active,
                          .facing = 0.f};
    company.siege_assault_release = 0;
    world.tick = 13;

    const GridNavigationService nav(scenario.obstacles, 1.f, 361, 261, {-180.f, -130.f, 0.f});
    PlanFortressAssault(world, nav);
    const auto order = std::ranges::find(world.pending_orders, company.id, &Order::recipient);
    REQUIRE(order != world.pending_orders.end());
    CHECK(order->type == OrderType::MoveTo);
    CHECK(std::abs(order->point.y + 20.f) < std::abs(start.y + 20.f) - 12.f);
    for (unsigned tick = 0; tick < 140; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(Distance(company.pose.position, SiegeSegmentAimPoint(world, gate)) <
          Distance(start, SiegeSegmentAimPoint(world, gate)) - 12.f);
}

TEST_CASE("fortress.equipment_reinforcements Daykan flank companies leave a screened curtain lane") {
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, {360, 260});
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    float flank = -123.f;
    bool ladder_only = false;
    SUBCASE("south flank") {}
    SUBCASE("north flank") { flank = 91.f; }
    SUBCASE("north flank between the house and a raised ladder") {
        flank = 91.1f;
        ladder_only = true;
    }
    const Vec3 start{ladder_only ? -72.f : -76.f, flank, 0.f};
    const float spacing = ladder_only ? 1.1f : 1.f;
    const RegimentId company_id{ladder_only ? 72u : 3u};
    AddCompany(scenario, company_id, 1, start, 142, 10, spacing);
    const float separation = ladder_only ? -12.1f : (flank < 0.f ? 11.5f : -11.5f);
    AddCompany(scenario, {20}, 1, start + Vec3{0.f, separation, 0.f}, 146, 10, spacing);
    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    Vec3 objective;
    if (ladder_only) {
        auto &ladder = world.siege_equipment.emplace_back();
        ladder.kind = SiegeEquipmentKind::Ladder;
        ladder.phase = SiegeEquipmentPhase::Emplaced;
        ladder.pose.position = {-50.f - SiegeExteriorLadderRunM, 52.f, 0.f};
        ladder.outer_landing = Vec3{-50.f, 52.f, SiegeTowerBridgeHeightM};
        ladder.crew_regiment = {20};
        objective = ladder.pose.position;
    } else {
        const auto gate = FortressOuterGateSegment(world);
        REQUIRE(DamageSiegeSegment(world, gate, {31}, SiegeGateHits));
        objective = SiegeSegmentAimPoint(world, gate);
    }
    auto &blocker = *FindRegiment(world, {20});
    blocker.order = Order{.recipient = blocker.id, .type = OrderType::HoldLine, .priority = PlayerOrderPriority,
                          .point = blocker.pose.position, .status = OrderStatus::Active, .player_direct = true};
    auto &company = *FindRegiment(world, company_id);
    company.order = Order{.recipient = company.id, .type = OrderType::HoldLine, .priority = SiegeAssaultPriority - 1,
                          .point = start, .status = OrderStatus::Active, .facing = 0.f};
    company.siege_assault_release = ladder_only ? 400 : 0;
    world.tick = ladder_only ? 402 : 13;

    const FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    const auto order = std::ranges::find(world.pending_orders, company.id, &Order::recipient);
    REQUIRE(order != world.pending_orders.end());
    CHECK(order->type == OrderType::MoveTo);
    CHECK(std::abs(order->point.x - start.x) > 4.f);
    for (unsigned tick = 0; tick < 500; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(Distance(company.pose.position, objective) < Distance(start, objective) - 12.f);
}

TEST_CASE("fortress.equipment_reinforcements Daykan reserves use another entrance when all near lanes are screened") {
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, {360, 260});
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    const Vec3 start{-76.f, 5.f, 0.f};
    AddCompany(scenario, {13}, 1, start);
    AddCompany(scenario, {20}, 1, {-76.f, 2.f, 0.f}, 60, 2);
    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    const auto gate = FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, gate, {131}, SiegeGateHits));
    auto &ladder = world.siege_equipment.emplace_back();
    ladder.kind = SiegeEquipmentKind::Ladder;
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.pose.position = {-50.f - SiegeExteriorLadderRunM, 52.f, 0.f};
    ladder.outer_landing = Vec3{-50.f, 52.f, SiegeTowerBridgeHeightM};
    auto &blocker = *FindRegiment(world, {20});
    blocker.order = Order{.recipient = blocker.id, .type = OrderType::HoldLine, .priority = PlayerOrderPriority,
                          .point = blocker.pose.position, .status = OrderStatus::Active, .player_direct = true};
    auto &company = *FindRegiment(world, {13});
    company.siege_assault_release = 0;
    world.tick = 23;

    const FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    const auto order = std::ranges::find(world.pending_orders, company.id, &Order::recipient);
    REQUIRE(order != world.pending_orders.end());
    CHECK(order->type == OrderType::MoveTo);
    CHECK(order->point.y > start.y + 12.f);
    CHECK(Distance(order->point, start) <= 24.01f);
}

TEST_CASE("fortress.equipment_reinforcements a full Daykan ladder queue leaves the reserve free to approach a breach") {
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, {360, 260});
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    const Vec3 start{-77.f, 52.f, 0.f};
    AddCompany(scenario, {13}, 1, start);
    const Vec3 foot{-50.f - SiegeExteriorLadderRunM, 52.f, 0.f};
    for (unsigned index = 0; index < 3; ++index)
        AddCompany(scenario, {3 + index}, 1, foot + Vec3{-6.f, 5.f * (float(index) - 1.f), 0.f});
    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    const auto gate = FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, gate, {131}, SiegeGateHits));
    auto &ladder = world.siege_equipment.emplace_back();
    ladder.kind = SiegeEquipmentKind::Ladder;
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.pose.position = foot;
    ladder.outer_landing = Vec3{-50.f, 52.f, SiegeTowerBridgeHeightM};
    for (unsigned index = 0; index < 3; ++index) {
        auto &queued = *FindRegiment(world, {3 + index});
        queued.order = Order{.recipient = queued.id, .type = OrderType::MoveTo, .priority = SiegeAssaultPriority,
                             .point = queued.pose.position, .status = OrderStatus::Active,
                             .pace = MovementPace::Run, .facing = 0.f};
    }
    auto &company = *FindRegiment(world, {13});
    company.siege_assault_release = 0;
    world.tick = 23;

    const FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    const auto order = std::ranges::find(world.pending_orders, company.id, &Order::recipient);
    REQUIRE(order != world.pending_orders.end());
    CHECK(order->type == OrderType::MoveTo);
    CHECK(Distance(order->point, SiegeSegmentAimPoint(world, gate)) <
          Distance(start, SiegeSegmentAimPoint(world, gate)) - 12.f);
}

TEST_CASE("fortress.equipment_reinforcements a blocked Daykan reserve finds a shorter leg around the files") {
    auto scenario = EquipmentTerrain(MarchTerrain::EasternDaykan, {360, 260});
    AddCompany(scenario, {1}, 0, {-30.f, -20.f, 0.f});
    const Vec3 start{-157.f, 2.f, 0.f};
    AddCompany(scenario, {3}, 1, start);
    AddCompany(scenario, {4}, 1, {-146.f, 2.f, 0.f}, 24, 24);
    auto created = CreateWorld(scenario, 23);
    REQUIRE(created);
    auto &world = created.value;
    world.siege_equipment.clear();
    world.siege_towers.clear();
    const auto gate = FortressOuterGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, gate, {31}, SiegeGateHits));
    auto &blocker = *FindRegiment(world, {4});
    blocker.order = Order{.recipient = blocker.id, .type = OrderType::HoldLine, .priority = PlayerOrderPriority,
                          .point = blocker.pose.position, .status = OrderStatus::Active, .player_direct = true};
    auto &company = *FindRegiment(world, {3});
    company.siege_assault_release = 0;
    enum class Movement { Holding, Exhausted, Recovering, PendingYield, BlockedYield };
    auto movement = Movement::Holding;
    SUBCASE("ordinary Hold at a fully screened forward lane") {}
    SUBCASE("march controller exhausted local recovery") { movement = Movement::Exhausted; }
    SUBCASE("local recovery still in progress") { movement = Movement::Recovering; }
    SUBCASE("brief wait when the orders first cross") { movement = Movement::PendingYield; }
    SUBCASE("an allied march has not cleared the lane") { movement = Movement::BlockedYield; }
    if (movement == Movement::Holding) {
        company.order = Order{.recipient = company.id, .type = OrderType::Hold,
                              .point = {-54.f, 61.f, 0.f}, .status = OrderStatus::Active};
    } else {
        const Pose old_goal{{-133.f, 2.f, 0.f}, 0.f};
        company.order = Order{.id = {77}, .recipient = company.id, .type = OrderType::MoveTo,
                              .priority = SiegeAssaultPriority - 1, .point = old_goal.position,
                              .status = OrderStatus::Active, .pace = MovementPace::March, .facing = 0.f};
        company.route = {old_goal};
        company.march_lane = MarchLane{.waypoint = old_goal, .goal = old_goal, .order = company.order->id,
                                       .stalled_seconds = MarchLane::StallSeconds,
                                       .recovery_attempts = movement == Movement::Exhausted ?
                                           MarchLane::MaxAttempts : uint8_t{0}};
        if (movement == Movement::PendingYield || movement == Movement::BlockedYield) {
            blocker.order->type = OrderType::MoveTo;
            blocker.order->point = {-140.f, 2.f, 0.f};
            blocker.route = {{blocker.order->point, 0.f}};
            company.march_lane->yield_to = blocker.id;
        }
    }
    world.tick = movement == Movement::BlockedYield ? 213 : 13;

    const FlatNavigationService nav;
    PlanFortressAssault(world, nav);
    const auto order = std::ranges::find(world.pending_orders, company.id, &Order::recipient);
    if (movement == Movement::Recovering || movement == Movement::PendingYield) {
        CHECK(order == world.pending_orders.end());
        return;
    }
    REQUIRE(order != world.pending_orders.end());
    CHECK(order->type == OrderType::MoveTo);
    CHECK(order->point != Vec3{-133.f, 2.f, 0.f});
    CHECK(Distance(order->point, SiegeSegmentAimPoint(world, gate)) <
          Distance(start, SiegeSegmentAimPoint(world, gate)) - 4.f);
}
