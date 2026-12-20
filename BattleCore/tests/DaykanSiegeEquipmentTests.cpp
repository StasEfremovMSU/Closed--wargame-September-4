#include "TestSupport.h"
#include "JsonBindings.h"
#include "../src/MagicRules.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Snapshot.h"
#include "doctest.h"
#include <map>

using namespace battle;

namespace {
Scenario DaykanSiege(bool with_archers = true) {
    auto scenario = test::Duel(12);
    const MarchField field{360, 260};
    const auto fort = MarchFortressLayout(field, MarchTerrain::EasternDaykan);
    scenario.fortress = fort;
    scenario.siege_segments = MarchFortressSegments(fort);
    scenario.obstacles = MarchObstacles(MarchTerrain::EasternDaykan, field);
    scenario.regiments[0].pose = {{-32.f, -35.f, 0.f}, Pi};
    scenario.regiments[1].pose = {{-80.f, -35.f, 0.f}, 0.f};
    for (auto &unit : scenario.units) {
        unit.pose = unit.regiment == scenario.regiments[0].id ? scenario.regiments[0].pose : scenario.regiments[1].pose;
        unit.archer = false;
        unit.ammunition = 0;
    }
    if (!with_archers)
        return scenario;
    auto bow = scenario.regiments[1];
    bow.id = {3};
    bow.pose.position.y = -43.f;
    scenario.regiments.push_back(bow);
    for (unsigned index = 0; index < 8; ++index) {
        auto archer = scenario.units.back();
        archer.id = {100 + index};
        archer.regiment = bow.id;
        archer.pose = bow.pose;
        archer.archer = true;
        archer.ranged_weapon = RangedWeapon::Bow;
        archer.ammunition = 100;
        scenario.units.push_back(archer);
    }
    return scenario;
}

constexpr UnitId Gun{200};

Scenario DaykanBallista() {
    auto scenario = DaykanSiege();
    auto post = scenario.regiments.front();
    post.id = {4};
    post.pose = {{-50.f, -45.f, 7.58f}, Pi};
    post.formation.columns = 1;
    post.wall_detachment = true;
    post.speed = 0.f;
    scenario.regiments.push_back(post);
    UnitSpec gun;
    gun.id = Gun;
    gun.regiment = post.id;
    gun.pose = post.pose;
    gun.platform = BattlePlatform::Ballista;
    gun.archer = true;
    gun.ammunition = 100;
    gun.weapon.range = 90.f;
    gun.weapon.damage = 10.f;
    gun.weapon.base_accuracy = 1.f;
    gun.weapon.cooldown_ticks = 40;
    gun.weapon.projectile_speed_mps = 35.f;
    scenario.units.push_back(gun);
    return scenario;
}

void StageLadderRecovery(World &world, SiegeEquipmentState &ladder) {
    const float advance = ladder.outer_landing->x - SiegeExteriorLadderRunM - 2.f - ladder.pose.position.x;
    ladder.pose.position.x += advance;
    auto &company = *FindRegiment(world, ladder.crew_regiment);
    company.pose.position.x += advance;
    for (const auto id : company.units) {
        if (!IsSiegeEquipmentCrew(world, id) || std::ranges::find(ladder.crew, id) != ladder.crew.end())
            FindUnit(world, id)->pose.position.x += advance;
    }
}
}

TEST_CASE("fortress.Daykan attacking infantry carry their assigned ladder from deployment") {
    auto created = CreateWorld(DaykanSiege(), 8513);
    REQUIRE(created);
    CHECK(std::ranges::any_of(created.value.siege_equipment, [](const auto &device) {
        return device.kind == SiegeEquipmentKind::Ladder && device.phase == SiegeEquipmentPhase::Carrying &&
               device.crew_regiment == RegimentId{2} && device.crew[0] && device.crew[1];
    }));
}

TEST_CASE("fortress.Daykan reserves the outer ladder company until the ladder is emplaced") {
    auto created = CreateWorld(DaykanSiege(false), 8513);
    REQUIRE(created);
    auto &world = created.value;
    const auto ladder = std::ranges::find_if(world.siege_equipment, [](const auto &device) {
        return device.outer_landing.has_value();
    });
    REQUIRE(ladder != world.siege_equipment.end());
    const auto *company = FindRegiment(world, ladder->crew_regiment);
    REQUIRE(company);
    REQUIRE(ladder->phase == SiegeEquipmentPhase::Carrying);
    CHECK(ladder->siege_segment == 0);

    Order routine;
    routine.id = {world.next_order_id};
    routine.recipient = company->id;
    routine.type = OrderType::MoveTo;
    routine.point = company->pose.position + Vec3{5.f, 0.f, 0.f};
    auto player = routine;
    player.player_direct = true;
    CHECK(RoutineOrderBlockedBySiegeEquipment(world, *company, routine));
    CHECK_FALSE(RoutineOrderBlockedBySiegeEquipment(world, *company, player));

    for (Tick tick = 0; tick < 600 && ladder->phase == SiegeEquipmentPhase::Carrying; ++tick) {
        ++world.tick;
        AdvanceFortressEquipment(world);
    }
    REQUIRE(ladder->phase == SiegeEquipmentPhase::Raising);
    CHECK(RoutineOrderBlockedBySiegeEquipment(world, *company, routine));
    CHECK_FALSE(RoutineOrderBlockedBySiegeEquipment(world, *company, player));

    for (Tick tick = 0; tick < 600 && ladder->phase == SiegeEquipmentPhase::Raising; ++tick) {
        ++world.tick;
        AdvanceFortressEquipment(world);
    }
    REQUIRE(ladder->phase == SiegeEquipmentPhase::Emplaced);
    CHECK_FALSE(RoutineOrderBlockedBySiegeEquipment(world, *company, routine));
}

TEST_CASE("fortress.Daykan supplied bows close on a wall archer while a ladder company assaults") {
    auto scenario = DaykanSiege();
    std::erase_if(scenario.units, [](const UnitSpec &unit) {
        return unit.regiment == RegimentId{2} && unit.id.value > 18;
    });
    auto &archers = scenario.regiments.back();
    archers.pose.position = {-108.f, -46.f, 0.f};
    archers.speed = 3.f;
    auto post = scenario.regiments.front();
    post.id = {4};
    post.pose = {{-50.f, -45.f, 7.58f}, Pi};
    post.wall_detachment = true;
    post.speed = 0.f;
    scenario.regiments.push_back(post);
    for (auto &unit : scenario.units) {
        if (unit.regiment != RegimentId{3})
            continue;
        unit.pose = scenario.regiments[2].pose;
        unit.speed = 3.f;
        unit.weapon = {.damage = 1.f, .range = 25.f, .base_accuracy = 1.f};
    }
    UnitSpec defender = scenario.units.back();
    defender.id = {200};
    defender.regiment = post.id;
    defender.pose = post.pose;
    defender.speed = 0.f;
    defender.health = 100.f;
    defender.weapon.damage = .01f;
    scenario.units.push_back(defender);
    SUBCASE("the preferred firing distance falls in water") {
        // The usual posts at x = -71.75 lie in the water. A company on the
        // west bank still has a clear shot when it reaches bow range.
        scenario.regiments[2].formation.columns = 4;
        scenario.regiments[2].formation.spacing_m = 1.f;
        scenario.obstacles.push_back({-74.f, -54.f, -70.f, -36.f, false, TerrainFeature::River});
        scenario.regiments[1].pose.position.y = -20.f;
        for (auto &unit : scenario.units)
            if (unit.regiment == RegimentId{2})
                unit.pose.position.y = -20.f;
    }
    SUBCASE("the rear line has to work around an obstruction before it can shoot") {
        scenario.regiments[2].formation.columns = 4;
        scenario.regiments[2].formation.spacing_m = 1.f;
        scenario.obstacles.push_back({-95.f, -54.f, -91.f, -38.f, false, TerrainFeature::River});
    }
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    FlatNavigationService nav;
    bool shot = false;
    for (unsigned tick = 0; tick < 620 && !shot; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        shot = std::ranges::any_of(world.events, [&](const BattleEvent &event) {
            return event.kind == EventKind::AttackLaunched && event.projectile &&
                event.target == defender.id && event.regiment == RegimentId{3} &&
                FindUnit(world, event.source)->pose.position.z == 0.f;
        });
    }
    CHECK(FindRegiment(world, {3})->pose.position.x > -87.f);
    CHECK(shot);
    CHECK(std::ranges::any_of(world.siege_equipment, [](const auto &equipment) {
        return equipment.kind == SiegeEquipmentKind::Ladder && equipment.outer_landing &&
            equipment.phase != SiegeEquipmentPhase::Parked;
    }));
}

TEST_CASE("fortress.Daykan supplied rear bows bypass their occupied staging station") {
    auto scenario = DaykanSiege();
    auto &bows = scenario.regiments.back();
    bows.pose.position = {-108.f, -88.f, 0.f};
    bows.formation.columns = 4;
    bows.formation.spacing_m = 1.f;
    auto screen = bows;
    screen.id = {4};
    screen.pose.position.x = -103.f;
    screen.formation.columns = 1;
    screen.speed = 0.f;
    scenario.regiments.push_back(screen);
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{3})
            unit.pose = scenario.regiments[2].pose;
    auto blocker = scenario.units.back();
    blocker.id = {200};
    blocker.regiment = screen.id;
    blocker.pose = screen.pose;
    blocker.speed = 0.f;
    scenario.units.push_back(blocker);

    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    world.tick = 3;
    PlanFortressAssault(world, FlatNavigationService{});
    const auto order = std::ranges::find(world.pending_orders, RegimentId{3}, &Order::recipient);
    REQUIRE(order != world.pending_orders.end());
    CHECK(order->type == OrderType::MoveTo);
    CHECK(order->point != screen.pose.position);
    CHECK(order->point.x > scenario.regiments[2].pose.position.x);
}

TEST_CASE("fortress.Daykan bows hold their station immediately after an approach finishes") {
    auto scenario = DaykanSiege();
    scenario.regiments[2].pose.position = {-108.f, -88.f, 0.f};
    scenario.regiments[2].formation.columns = 4;
    scenario.regiments[2].formation.spacing_m = 1.f;
    for (auto &unit : scenario.units)
        if (unit.regiment == RegimentId{3})
            unit.pose = scenario.regiments[2].pose;

    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    FlatNavigationService nav;
    world.tick = 3;
    PlanFortressAssault(world, nav);
    const auto order = std::ranges::find(world.pending_orders, RegimentId{3}, &Order::recipient);
    REQUIRE(order != world.pending_orders.end());
    REQUIRE(order->type == OrderType::MoveTo);
    auto &regiment = *FindRegiment(world, {3});
    regiment.order = *order;
    regiment.order->status = OrderStatus::Completed;
    regiment.pose.position = order->point;
    world.pending_orders.erase(order);

    world.tick = 11;
    PlanFortressAssault(world, nav);
    const auto hold = std::ranges::find(world.pending_orders, RegimentId{3}, &Order::recipient);
    REQUIRE(hold != world.pending_orders.end());
    CHECK(hold->type == OrderType::HoldLine);
    CHECK(hold->point == regiment.pose.position);
}

TEST_CASE("fortress.Daykan the two siege tower rooftop archers shoot with empty quivers") {
    auto scenario = DaykanSiege();
    const Pose post{{-50.f, -40.f, 4.8f}, Pi};
    scenario.regiments.front().wall_detachment = true;
    scenario.regiments.front().pose = post;
    std::erase_if(scenario.units, [](const auto &unit) { return unit.regiment == RegimentId{1} && unit.id != UnitId{1}; });
    scenario.units.front().pose = post;
    scenario.units.front().health = 100.f;
    scenario.units.front().weapon.damage = 0.f;
    for (auto &archer : scenario.units) {
        if (!archer.archer)
            continue;
        archer.ammunition = 1;
        archer.weapon.range = 32.f;
        archer.weapon.cooldown_ticks = 3;
        archer.weapon.damage = 0.f;
    }
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(world.siege_towers.size() == 1);
    auto &tower = world.siege_towers.front();
    auto phase = SiegeTowerPhase::Advancing;
    SUBCASE("advancing") {}
    SUBCASE("deployed") {
        phase = SiegeTowerPhase::Deployed;
        tower.phase = phase;
        tower.pose.position.x = tower.landing.x - SiegeTowerBridgeReachM;
    }
    const auto start = tower.pose.position;
    const std::array rooftop{tower.passengers[4], tower.passengers[5]};
    REQUIRE((rooftop[0] && rooftop[1] && rooftop[0] != rooftop[1]));
    for (auto &archer : world.units)
        if (archer.archer)
            archer.ammunition_remaining = 0;
    unsigned shots[2] = {};
    const FlatNavigationService nav;
    for (unsigned tick = 0; tick < 12; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events) {
            if (event.kind != EventKind::AttackLaunched || !event.projectile)
                continue;
            CHECK(event.target == UnitId{1});
            REQUIRE((event.source == rooftop[0] || event.source == rooftop[1]));
            ++shots[event.source == rooftop[1]];
        }
    }
    CHECK(tower.phase == phase);
    if (phase == SiegeTowerPhase::Advancing)
        CHECK(tower.pose.position.x > start.x);
    CHECK(shots[0] > 1);
    CHECK(shots[1] > 1);
    for (const auto &archer : world.units)
        if (archer.archer) {
            CHECK(archer.ammunition_remaining == 0);
            CHECK(HasProjectileAmmunition(world, archer) == (archer.id == rooftop[0] || archer.id == rooftop[1]));
        }
}

TEST_CASE("fortress.Daykan replaces fallen ladder carriers while keeping both ladders") {
    auto scenario = DaykanSiege(false);
    auto infantry = scenario.regiments[1];
    infantry.id = {4};
    infantry.pose.position.y = -10.f;
    scenario.regiments.push_back(infantry);
    for (unsigned index = 0; index < 12; ++index) {
        auto soldier = scenario.units[12 + index];
        soldier.id = {200 + index};
        soldier.regiment = infantry.id;
        soldier.pose = infantry.pose;
        scenario.units.push_back(soldier);
    }
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    std::erase_if(world.siege_equipment, [](const auto &device) { return !device.outer_landing; });
    std::vector<size_t> ladders;
    for (size_t i = 0; i < world.siege_equipment.size(); ++i)
        if (world.siege_equipment[i].outer_landing)
            ladders.push_back(i);
    REQUIRE(ladders.size() == 2);
    for (const auto i : ladders)
        StageLadderRecovery(world, world.siege_equipment[i]);
    const auto index = ladders.front();
    const auto start = world.siege_equipment[index];
    const auto other_crew = world.siege_equipment[ladders.back()].crew;
    const auto device_count = world.siege_equipment.size();
    bool both_fallen = false;
    SUBCASE("one carrier falls") {}
    SUBCASE("both carriers fall") { both_fallen = true; }
    const auto kill = [&](UnitId id) { ApplyMagicLethalHit(world, UnitId{1}, *FindUnit(world, id)); };
    kill(start.crew[0]);
    if (both_fallen)
        kill(start.crew[1]);
    std::map<UnitId, Vec3> before_pickup;
    for (const auto &unit : world.units)
        before_pickup.emplace(unit.id, unit.pose.position);
    const FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    const auto &ladder = world.siege_equipment[index];
    CHECK(ladder.pose.position.x > start.pose.position.x);
    REQUIRE(ladder.phase == SiegeEquipmentPhase::Carrying);
    for (size_t slot = 0; slot < ladder.crew.size(); ++slot) {
        const auto *carrier = FindUnit(world, ladder.crew[slot]);
        REQUIRE((carrier && carrier->alive));
        CHECK(std::ranges::find(other_crew, carrier->id) == other_crew.end());
        CHECK(Distance(carrier->pose.position, before_pickup.at(carrier->id)) <= .1f * carrier->speed + .01f);
    }
    CHECK(ladder.crew[0] != ladder.crew[1]);
    if (!both_fallen)
        CHECK(ladder.crew[1] == start.crew[1]);
    auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    INFO((restored.diagnostics.empty() ? "" : restored.diagnostics.front().message));
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
    bool lifted = false;
    for (unsigned tick = 0; tick < 125 && ladder.phase != SiegeEquipmentPhase::Emplaced; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(Step(restored.value, {}, {}, nav));
        CHECK(StateHash(restored.value) == StateHash(world));
        lifted |= ladder.pose != start.pose;
    }
    CHECK(lifted);
    CHECK(ladder.phase == SiegeEquipmentPhase::Emplaced);
    CHECK(ladder.outer_landing == start.outer_landing);
    CHECK(world.siege_equipment.size() == device_count);
    CHECK(world.siege_equipment[ladders.back()].phase == SiegeEquipmentPhase::Emplaced);
}

TEST_CASE("fortress.Daykan carriers remain separated during the lift and two can finish it") {
    auto created = CreateWorld(DaykanSiege(false), 8513);
    REQUIRE(created);
    auto &world = created.value;
    const auto outer = std::ranges::find_if(world.siege_equipment, [](const auto &device) {
        return device.outer_landing.has_value();
    });
    REQUIRE(outer != world.siege_equipment.end());
    auto &ladder = *outer;
    StageLadderRecovery(world, ladder);
    const auto team = ladder.crew;
    REQUIRE(std::ranges::count(team, UnitId{}) == 0);
    const auto step = [&] {
        ++world.tick;
        AdvanceFortressEquipment(world);
    };
    for (int tick = 0; tick < 50 && ladder.phase == SiegeEquipmentPhase::Carrying; ++tick)
        step();
    REQUIRE(ladder.phase == SiegeEquipmentPhase::Raising);
    const auto started = ladder.phase_started;
    float minimum_distance = 10.f;
    while (world.tick - started < SiegeLadderRaiseTicks - 1) {
        step();
        for (auto id : team)
            for (auto other : team)
                if (id < other)
                    minimum_distance = std::min(minimum_distance, Distance(FindUnit(world, id)->pose.position,
                                                                          FindUnit(world, other)->pose.position));
    }
    CHECK(minimum_distance > .5f);
    std::array<size_t, 2> losses{0, 1};
    SUBCASE("the original diagonal pair falls") {}
    SUBCASE("only the left carriers remain") { losses = {1, 3}; }
    SUBCASE("only the right carriers remain") { losses = {0, 2}; }
    for (auto index : losses)
        ApplyMagicLethalHit(world, UnitId{1}, *FindUnit(world, team[index]));
    step();
    REQUIRE(ladder.phase == SiegeEquipmentPhase::Emplaced);
    CHECK(ValidateFortressEquipment(world));
    for (auto id : team)
        if (FindUnit(world, id)->alive)
            CHECK(IsSiegeEquipmentCrew(world, id));
    for (int tick = 0; tick < 160; ++tick) {
        step();
        const auto climbing = std::ranges::count_if(team, [&](UnitId id) {
            const auto *soldier = FindUnit(world, id);
            return soldier->alive && IsSiegeEquipmentCrew(world, id) && soldier->pose.position.z > 0.f;
        });
        CHECK(climbing <= 1);
    }
    for (auto id : team)
        if (FindUnit(world, id)->alive)
            CHECK(FindUnit(world, id)->pose.position.z == ladder.outer_landing->z);
}

TEST_CASE("fortress.Daykan carriers keep their corners until fewer than two can carry") {
    auto created = CreateWorld(DaykanSiege(false), 8513);
    REQUIRE(created);
    auto &world = created.value;
    auto outer = std::ranges::find_if(world.siege_equipment, [](const auto &device) {
        return device.outer_landing.has_value();
    });
    REQUIRE(outer != world.siege_equipment.end());
    auto &ladder = *outer;
    const auto team = ladder.crew;
    REQUIRE(std::ranges::count(team, UnitId{}) == 0);
    for (const auto id : FindRegiment(world, ladder.crew_regiment)->units)
        if (!IsSiegeEquipmentCrew(world, id))
            FindUnit(world, id)->pose.position.x -= 45.f;
    for (size_t loss = 0; loss < 3; ++loss) {
        const auto start = ladder.pose;
        ApplyMagicLethalHit(world, UnitId{1}, *FindUnit(world, team[loss]));
        ++world.tick;
        AdvanceFortressEquipment(world);
        if (loss == 2) {
            CHECK(ladder.pose == start);
            CHECK(ladder.phase == SiegeEquipmentPhase::Parked);
            CHECK_FALSE(IsSiegeEquipmentCrew(world, team.back()));
            CHECK(FindUnit(world, team.back())->control == ControlMode::Returning);
        } else {
            CHECK(ladder.pose.position.x > start.position.x);
            CHECK(std::ranges::count(ladder.crew, UnitId{}) == loss + 1);
            CHECK(ValidateFortressEquipment(world));
            for (size_t i = loss + 1; i < team.size(); ++i)
                CHECK(ladder.crew[i] == team[i]);
            auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
            REQUIRE(restored);
            CHECK(StateHash(restored.value) == StateHash(world));
        }
    }
}

TEST_CASE("fortress.Daykan leaves a dropped ladder in place until an eligible crew returns") {
    auto created = CreateWorld(DaykanSiege(false), 8513);
    REQUIRE(created);
    auto &world = created.value;
    std::erase_if(world.siege_equipment, [](const auto &device) { return !device.outer_landing; });
    auto ladder = std::ranges::find_if(world.siege_equipment, [](const auto &device) {
        return device.outer_landing.has_value();
    });
    REQUIRE(ladder != world.siege_equipment.end());
    StageLadderRecovery(world, *ladder);
    const auto drop = ladder->pose;
    const auto landing = ladder->outer_landing;
    const auto original_crew = ladder->crew;
    const auto company_units = FindRegiment(world, ladder->crew_regiment)->units;
    std::vector<UnitId> reserves;
    for (const auto id : company_units) {
        auto &soldier = *FindUnit(world, id);
        if (std::ranges::find(original_crew, id) != original_crew.end()) {
            ApplyMagicLethalHit(world, UnitId{1}, soldier);
        } else if (!IsSiegeEquipmentCrew(world, id)) {
            soldier.control = ControlMode::Returning;
            soldier.pose.position.x -= 45.f;
            reserves.push_back(id);
        }
    }
    REQUIRE(reserves.size() >= 2);
    const FlatNavigationService nav;
    for (unsigned tick = 0; tick < 25; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(ladder->phase == SiegeEquipmentPhase::Parked);
        CHECK(ladder->pose == drop);
        CHECK(ladder->outer_landing == landing);
    }
    auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    INFO((restored.diagnostics.empty() ? "" : restored.diagnostics.front().message));
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
    for (const auto id : reserves) {
        auto &soldier = *FindUnit(world, id);
        soldier.control = ControlMode::FormationControlled;
        soldier.pose.position = drop.position - Vec3{5.f, 0.f, 0.f};
        *FindUnit(restored.value, id) = soldier;
    }
    for (unsigned tick = 0; tick < 145 && ladder->phase != SiegeEquipmentPhase::Emplaced; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(Step(restored.value, {}, {}, nav));
        CHECK(StateHash(restored.value) == StateHash(world));
    }
    CHECK(ladder->phase == SiegeEquipmentPhase::Emplaced);
}

TEST_CASE("fortress.Daykan restores a legacy mantlet attached to an archer company") {
    auto created = CreateWorld(DaykanSiege(), 8513);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(world.siege_mantlets.size() == 1);
    auto &mantlet = world.siege_mantlets.front();
    mantlet.regiment = {3};
    mantlet.pushers = {};
    for (const auto id : FindRegiment(world, {3})->units) {
        if (IsSiegeEquipmentCrew(world, id))
            continue;
        if (!mantlet.pushers[0])
            mantlet.pushers[0] = id;
        else {
            mantlet.pushers[1] = id;
            break;
        }
    }
    REQUIRE(mantlet.pushers[1]);
    REQUIRE(Restore(Capture(world)));
    CHECK(mantlet.regiment == RegimentId{3});
    const auto &archers = *FindRegiment(world, mantlet.regiment);
    CHECK(SiegeEquipmentTravelLimit(world, archers.id) == SiegeMantletSpeed);
    const auto start = mantlet.pose.position;
    FindRegiment(world, archers.id)->pose.position.x += 1.f;
    AdvanceFortressEquipment(world);
    CHECK(mantlet.pose.position.x > start.x);
    CHECK(Distance(mantlet.pose.position, start) == doctest::Approx(.05f * SiegeMantletSpeed));
    for (const auto id : mantlet.pushers) {
        const auto *archer = FindUnit(world, id);
        REQUIRE((archer && archer->alive && archer->archer));
        CHECK(IsSiegeEquipmentCrew(world, id));
        CHECK(archer->pose.position.x < mantlet.pose.position.x);
        CHECK(archer->pose.position.x > archers.pose.position.x);
    }
}

TEST_CASE("fortress.Daykan nearby infantry roll an independent mantlet short of the wall and release it") {
    auto created = CreateWorld(DaykanSiege(), 8513);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(world.siege_mantlets.size() == 1);
    auto &mantlet = world.siege_mantlets.front();
    CHECK_FALSE(mantlet.regiment);
    CHECK_FALSE(mantlet.pushers[0]);
    CHECK_FALSE(mantlet.pushers[1]);
    world.siege_towers.clear();
    world.siege_equipment.clear();
    mantlet.pose = {{-71.f, -20.f, 0.f}, 0.f};
    auto &company = *FindRegiment(world, {2});
    for (const auto id : company.units) {
        auto &soldier = *FindUnit(world, id);
        soldier.pose.position.x = -73.f;
        soldier.pose.position.y = -20.f + .75f * (id.value % 4) - 1.125f;
        soldier.pose.position.z = 0.f;
    }
    UnitId first_pusher;
    bool replaced = false;
    for (unsigned tick = 0; tick < 460; ++tick) {
        ++world.tick;
        AdvanceFortressEquipment(world);
        if (mantlet.pose.position.x > -69.f && !first_pusher && mantlet.pushers[0]) {
            first_pusher = mantlet.pushers[0];
            REQUIRE(Restore(Capture(world)));
            auto &casualty = *FindUnit(world, first_pusher);
            casualty.alive = false;
            casualty.health = 0.f;
            casualty.control = ControlMode::Dead;
            std::erase(company.units, first_pusher);
            for (const auto id : company.units)
                if (!IsSiegeEquipmentCrew(world, id))
                    FindUnit(world, id)->pose.position.x += 3.f;
        } else if (first_pusher && mantlet.pushers[0] && mantlet.pushers[0] != first_pusher) {
            replaced = true;
            CHECK_FALSE(FindUnit(world, mantlet.pushers[0])->archer);
        }
    }
    CHECK(first_pusher);
    CHECK(replaced);
    CHECK(mantlet.pose.position.x > -62.f);
    CHECK(mantlet.pose.position.x < -54.f);
    CHECK_FALSE(mantlet.regiment);
    CHECK_FALSE(mantlet.pushers[0]);
    CHECK_FALSE(mantlet.pushers[1]);
    CHECK(Restore(Capture(world)));

    const auto parked = mantlet.pose;
    company.pose.position = parked.position + Vec3{-2.f, 0.f, 0.f};
    for (const auto id : company.units) {
        auto &soldier = *FindUnit(world, id);
        soldier.pose.position = parked.position + Vec3{-2.f, .75f * (id.value % 4) - 1.125f, 0.f};
    }
    for (unsigned tick = 0; tick < 30; ++tick) {
        ++world.tick;
        AdvanceFortressEquipment(world);
        CHECK_FALSE(mantlet.regiment);
        CHECK(mantlet.pose == parked);
    }
    REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), company.units.front(), SiegeGateHits));
    for (unsigned tick = 0; tick < 80; ++tick) {
        ++world.tick;
        AdvanceFortressEquipment(world);
    }
    CHECK(mantlet.pose.position.x > parked.position.x + 1.f);
}

TEST_CASE("fortress.Daykan siege tower carries three levels, lowers its bridge and sends soldiers onto the deck") {
    auto created = CreateWorld(DaykanSiege(), 8513);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(world.siege_towers.size() == 1);
    const auto &tower = world.siege_towers.front();
    const auto passengers = tower.passengers;
    const auto top = SiegeTowerBridgeElevation(*world.scenario.fortress, tower);
    CHECK(tower.phase == SiegeTowerPhase::Advancing);
    for (size_t i = 0; i < passengers.size(); ++i) {
        const auto *unit = FindUnit(world, passengers[i]);
        REQUIRE((unit && unit->alive));
        CHECK(IsSiegeEquipmentCrew(world, unit->id));
        CHECK(IsSiegeTowerArcher(world, unit->id) == (i >= 4));
        const float model_deck = i < 2 ? .95f : i < 4 ? SiegeTowerBridgeHeightM : SiegeTowerRoofM;
        CHECK(unit->pose.position.z == doctest::Approx(model_deck * top / SiegeTowerBridgeHeightM));
    }
    const auto start = tower.pose.position;
    constexpr Tick Limit = 1400;
    Tick lowering = 0;
    for (; world.tick < Limit && tower.passengers[0]; ++world.tick) {
        AdvanceFortressEquipment(world);
        if (tower.phase == SiegeTowerPhase::Lowering && !lowering)
            lowering = world.tick;
        if (lowering && world.tick - lowering < SiegeTowerLowerTicks) {
            REQUIRE(tower.phase == SiegeTowerPhase::Lowering);
            CHECK(FindUnit(world, passengers[2])->pose.position.x < tower.pose.position.x + 1.f);
        }
    }
    CHECK(tower.pose.position.x > start.x);
    REQUIRE(lowering > 0);
    CHECK(tower.phase == SiegeTowerPhase::Deployed);
    for (size_t i = 0; i < 4; ++i) {
        CHECK_FALSE(tower.passengers[i]);
        const auto *unit = FindUnit(world, passengers[i]);
        REQUIRE(unit);
        CHECK(unit->pose.position.x == doctest::Approx(tower.landing.x));
        CHECK(CanStandOnFortressDeck(world, unit->pose.position));
    }
    CHECK(tower.passengers[4] == passengers[4]);
    CHECK(tower.passengers[5] == passengers[5]);
    const auto restored = Restore(nlohmann::json(Capture(world)).get<Snapshot>());
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
}

TEST_CASE("fortress.Daykan an emplaced ladder uses a free shoulder even with seven soldiers on the wall") {
    auto created = CreateWorld(DaykanSiege(false), 8513);
    REQUIRE(created);
    auto &world = created.value;
    std::erase_if(world.siege_equipment, [](const auto &device) { return !device.outer_landing; });
    REQUIRE(world.siege_equipment.size() == 1);
    auto &ladder = world.siege_equipment.front();
    const auto landing = *ladder.outer_landing;
    ladder.phase = SiegeEquipmentPhase::Emplaced;
    ladder.pose = {landing - Vec3{SiegeExteriorLadderRunM, 0.f, landing.z}, 0.f};
    ladder.crew = {};
    const auto company = FindRegiment(world, ladder.crew_regiment)->units;
    REQUIRE(company.size() >= 9);
    for (size_t i = 0; i < 7; ++i)
        FindUnit(world, company[i])->pose.position = landing + Vec3{0.f, .65f * (float(i) - 3.f), 0.f};
    for (size_t i = 7; i < company.size(); ++i)
        FindUnit(world, company[i])->pose.position = ladder.pose.position - Vec3{1.f, float(i - 7) * .75f, 0.f};
    const FlatNavigationService nav;
    PlanFortressLadder(world, nav, {});
    // Seven nearby allies no longer block a free lateral landing by count.
    CHECK(bool(ladder.crew[0]) != bool(ladder.crew[1]));
    FindUnit(world, company.front())->pose.position.y -= 3.f;
    PlanFortressLadder(world, nav, {});
    CHECK(bool(ladder.crew[0]) != bool(ladder.crew[1]));
}

TEST_CASE("fortress.Daykan tower roof archers shoot at an adjacent square tower from the side") {
    auto scenario = DaykanSiege();
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    auto &garrison = scenario.regiments.front();
    garrison.pose = {{-51.56f, -45.f, 7.58f}, Pi};
    garrison.speed = 0.f;
    garrison.wall_detachment = true;
    for (auto &unit : scenario.units) {
        if (unit.regiment == garrison.id) {
            unit.pose = garrison.pose;
            unit.speed = 0.f;
            unit.health = 100.f;
        } else if (unit.archer) {
            unit.weapon.range = 25.f;
        }
    }
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(world.siege_towers.size() == 1);
    auto &tower = world.siege_towers.front();
    tower.pose.position.x = tower.landing.x - SiegeTowerBridgeReachM;
    tower.phase = SiegeTowerPhase::Lowering;
    const auto bow = tower.passengers[4];
    REQUIRE(IsSiegeTowerArcher(world, bow));
    const auto &target = *FindUnit(world, {1});
    const FlatNavigationService nav;
    bool fired = false;
    for (unsigned tick = 0; tick < 35 && !fired; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        fired = std::ranges::any_of(world.events, [&](const auto &event) {
            return event.kind == EventKind::AttackLaunched && event.projectile && event.source == bow &&
                FindUnit(world, event.target) && FindUnit(world, event.target)->regiment == target.regiment;
        });
    }
    CHECK(fired);
    CHECK(IsSiegeTowerArcher(world, bow));
    const auto &shooter = *FindUnit(world, bow);
    CHECK(Forward(shooter.pose.yaw).y < -.5f);
}

TEST_CASE("fortress.Daykan tower ballista targets the tower and can destroy it with three marks") {
    auto scenario = DaykanBallista();
    auto created = CreateWorld(scenario, 8513);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(world.siege_towers.size() == 1);
    const auto &tower = world.siege_towers.front();
    bool launched = false;
    unsigned marks = 0;
    for (; world.tick < 1000 && tower.remaining_hits; ++world.tick) {
        world.events.clear();
        std::vector<BattleEvent> shots;
        BuildCombatEvents(world, shots);
        launched |= std::ranges::any_of(shots, [](const auto &event) {
            return event.source == Gun && event.siege_tower == 1 && event.projectile && !event.target;
        });
        CommitCombatEvents(world, shots);
        marks += static_cast<unsigned>(std::ranges::count_if(world.events, [](const auto &event) {
            return event.kind == EventKind::Hit && event.source == Gun && event.siege_tower == 1;
        }));
    }
    CHECK(launched);
    CHECK(marks == 3);
    CHECK(tower.remaining_hits == 0);
    CHECK(tower.phase == SiegeTowerPhase::Destroyed);
    CHECK(std::ranges::none_of(tower.passengers, [](UnitId id) { return bool(id); }));
    REQUIRE(Restore(nlohmann::json(Capture(world)).get<Snapshot>()));
}

TEST_CASE("fortress.Daykan ballista hits a siege tower independently of archer skill") {
    auto scenario = DaykanBallista();
    auto &gun = scenario.units.back();
    gun.weapon.base_accuracy = .8f;
    SUBCASE("zero archer skill") { gun.archer_skill = 0.f; }
    SUBCASE("low archer skill") { gun.archer_skill = .25f; }
    SUBCASE("full archer skill") {}

    // At tick zero this seed rolls a 14 against the tower in the middle range band.
    auto created = CreateWorld(scenario, 4);
    REQUIRE(created);
    REQUIRE(created.value.siege_towers.size() == 1);

    std::vector<BattleEvent> shots;
    BuildCombatEvents(created.value, shots);
    const auto shot = std::ranges::find_if(shots, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == Gun &&
            event.siege_tower == 1 && event.projectile && !event.target;
    });
    REQUIRE(shot != shots.end());
    CHECK(shot->hit);
}

TEST_CASE("fortress.Daykan tabletop ballista uses inclusive tower hit thresholds by launch range") {
    struct Shot {
        float distance_m;
        uint64_t seed;
        bool hit;
    };
    // The chosen seeds roll 18, 19, 18, 14, 14, 15, 14, 12, 13 respectively.
    constexpr Shot shots[]{
        {15.f, 27, true}, {15.f, 23, false}, {15.25f, 27, false}, {15.25f, 4, true},
        {30.f, 4, true}, {30.f, 6, false}, {30.25f, 4, false},
        {30.25f, 56, true}, {30.25f, 5, false}
    };
    for (const auto &shot : shots) {
        CAPTURE(shot.distance_m);
        CAPTURE(shot.seed);
        auto created = CreateWorld(DaykanBallista(), shot.seed);
        REQUIRE(created);
        auto &world = created.value;
        REQUIRE(world.siege_towers.size() == 1);
        const auto *gun = FindUnit(world, Gun);
        REQUIRE(gun);
        auto &tower = world.siege_towers.front();
        tower.pose.position.x = gun->pose.position.x - shot.distance_m;
        tower.pose.position.y = gun->pose.position.y;
        std::vector<BattleEvent> launches;
        BuildCombatEvents(world, launches);
        const auto bolt = std::ranges::find_if(launches, [](const auto &event) {
            return event.kind == EventKind::AttackLaunched && event.source == Gun && event.siege_tower == 1;
        });
        REQUIRE(bolt != launches.end());
        CHECK(bolt->hit == shot.hit);
    }
}

TEST_CASE("fortress.Daykan tabletop tower resistance distinguishes misses and bounces and destroys on the third mark") {
    auto created = CreateWorld(DaykanBallista(), 20261210);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE(world.siege_towers.size() == 1);
    const auto &tower = world.siege_towers.front();
    const auto *gun = FindUnit(world, Gun);
    REQUIRE(gun);
    CHECK(tower.remaining_hits == 3);

    struct Impact {
        Tick tick;
        EventId attack;
        bool hit;
        EventKind kind;
        unsigned remaining_hits;
        const char *reason;
    };
    // The impact rolls are 14, 13, 14, 20, and 15. The first shot missed at launch.
    constexpr Impact impacts[]{
        {55, {100}, false, EventKind::Miss, 3, "ballista bolt missed siege tower"},
        {99, {102}, true, EventKind::Miss, 3, "ballista bolt bounced off siege tower"},
        {206, {104}, true, EventKind::Hit, 2, "ballista bolt struck siege tower"},
        {247, {106}, true, EventKind::Hit, 1, "ballista bolt struck siege tower"},
        {316, {108}, true, EventKind::Hit, 0, "siege tower destroyed"}
    };
    for (const auto &impact : impacts) {
        CAPTURE(impact.tick);
        world.events.clear();
        world.tick = impact.tick - 8;
        BattleEvent launch{impact.attack, world.tick, EventKind::AttackLaunched, Gun, {}, gun->regiment};
        launch.due_tick = impact.tick;
        launch.projectile = true;
        launch.hit = impact.hit;
        launch.aim_point = SiegeTowerAimPoint(tower);
        launch.siege_tower = 1;
        CommitCombatEvents(world, std::span(&launch, 1));
        REQUIRE(world.attacks.size() == 1);
        world.tick = impact.tick - 1;
        CommitCombatEvents(world, {});
        REQUIRE(world.attacks.empty());
        const auto event = std::ranges::find(world.events, impact.attack, &BattleEvent::cause);
        REQUIRE(event != world.events.end());
        CHECK(event->kind == impact.kind);
        CHECK(event->reason == std::string_view(impact.reason));
        CHECK(event->amount == (impact.kind == EventKind::Hit ? 1.f : 0.f));
        CHECK(event->siege_tower == 1);
        CHECK(tower.remaining_hits == impact.remaining_hits);
        CHECK((tower.phase == SiegeTowerPhase::Destroyed) == (impact.remaining_hits == 0));
    }
    CHECK(std::ranges::none_of(tower.passengers, [](UnitId id) { return bool(id); }));
}

TEST_CASE("fortress.Daykan tabletop tower rules preserve a legacy tower's remaining hits in a snapshot") {
    auto created = CreateWorld(DaykanBallista(), 8513);
    REQUIRE(created);
    REQUIRE(created.value.siege_towers.size() == 1);
    created.value.siege_towers.front().remaining_hits = 7;
    auto restored = Restore(nlohmann::json(Capture(created.value)).get<Snapshot>());
    REQUIRE(restored);
    REQUIRE(restored.value.siege_towers.size() == 1);
    CHECK(restored.value.siege_towers.front().remaining_hits == 7);
}
