#include "../src/Fortress.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Navigation.h"
#include "battle/Snapshot.h"
#include "battle/Simulation.h"
#include "doctest.h"

using namespace battle;

namespace {
constexpr MarchField Field{360, 260};

void AddCompany(Scenario &scenario, RegimentId id, int team, Vec3 start, uint32_t count = 8) {
    RegimentSpec company;
    company.id = id;
    company.team = team;
    company.pose = {start, team ? 0.f : Pi};
    company.formation = {std::min(count, 4u), 1.f, .23f};
    company.rally_point = start;
    scenario.regiments.push_back(company);
    auto unit_id = 100 * id.value;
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

Scenario DaykanReserve(unsigned attackers) {
    Scenario scenario;
    scenario.rules.ranged_cohorts = 1;
    scenario.fortress = MarchFortressLayout(Field, MarchTerrain::EasternDaykan);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(MarchTerrain::EasternDaykan, Field);
    scenario.field_bounds = TerrainFieldBounds{Field.HalfWidth(), Field.HalfHeight()};
    AddCompany(scenario, {1}, 0, {8.f, -11.f, 0.f});
    AddCompany(scenario, {2}, 1, {-69.f, -20.f, 0.f});
    constexpr float lanes[]{-55.f, -30.f, -10.f, 17.f, 29.f, 52.f, -22.f, -14.f, -28.f, -35.f, -40.f};
    for (unsigned index = 1; index < attackers; ++index)
        AddCompany(scenario, {index + 2}, 1, {index < 7 ? -84.f : -105.f, lanes[index - 1], 0.f});
    return scenario;
}

void PlaceReserveCompany(Scenario &scenario, Vec3 point) {
    auto &company = scenario.regiments[1];
    const auto offset = point - company.pose.position;
    company.pose.position = point;
    for (auto &unit : scenario.units)
        if (unit.regiment == company.id)
            unit.pose.position = unit.pose.position + offset;
}

auto ReserveRam(World &world) {
    const auto first = std::ranges::find(world.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    return first == world.siege_equipment.end() ? first
        : std::find_if(first + 1, world.siege_equipment.end(), [](const auto &equipment) {
            return equipment.kind == SiegeEquipmentKind::Ram;
        });
}

class CountUnavailableRoutes final : public NavigationService {
public:
    mutable unsigned requests{};
    PathResult FindPath(const PathRequest &) const override {
        ++requests;
        return {Status::Conflict, {}};
    }
};
}

TEST_CASE("fortress.DaykanReserve stages distinct inner equipment without diverting the first assault") {
    auto created = CreateWorld(DaykanReserve(11), 26);
    REQUIRE(created);
    auto &world = created.value;
    const auto reserve_ram = ReserveRam(world);
    REQUIRE(reserve_ram != world.siege_equipment.end());
    CHECK(reserve_ram->phase == SiegeEquipmentPhase::Parked);
    CHECK(reserve_ram->pose.position.x < -50.f);
    CHECK(std::count_if(reserve_ram + 1, world.siege_equipment.end(), [](const auto &equipment) {
        return equipment.kind == SiegeEquipmentKind::Ladder && equipment.phase == SiegeEquipmentPhase::Parked &&
            !equipment.crew_regiment && !equipment.outer_landing && equipment.pose.position.x < -50.f;
    }) >= 3);
    const FlatNavigationService nav;
    ++world.tick;
    PlanFortressRam(world, nav, {});
    PlanFortressLadder(world, nav, {});
    for (auto device = reserve_ram; device != world.siege_equipment.end(); ++device) {
        CHECK(device->phase == SiegeEquipmentPhase::Parked);
        CHECK_FALSE(device->crew_regiment);
    }
    const auto restored = Restore(Capture(world));
    REQUIRE(restored);
    CHECK(StateHash(restored.value) == StateHash(world));
}

TEST_CASE("fortress.DaykanReserve AI walks a nearby unassigned company to a dropped exterior ladder") {
    auto created = CreateWorld(DaykanReserve(3), 26);
    REQUIRE(created);
    auto &world = created.value;
    const auto dropped = std::ranges::find_if(world.siege_equipment, [](const auto &equipment) {
        return equipment.outer_landing.has_value();
    });
    REQUIRE(dropped != world.siege_equipment.end());
    auto &owner = *FindRegiment(world, dropped->crew_regiment);
    owner.panic = true;
    world.tick = 20;
    AdvanceFortressEquipment(world);
    REQUIRE(dropped->phase == SiegeEquipmentPhase::Parked);
    const auto start = dropped->pose;
    // Both relief companies are in reach of the ladder. The nearer one has an explicit order.
    const auto relief = owner.id == RegimentId{3} ? RegimentId{4} : RegimentId{3};
    auto &candidate = *FindRegiment(world, relief);
    const Vec3 relief_position{start.position.x - 19.f, start.position.y, 0.f};
    const auto delta = relief_position - candidate.pose.position;
    candidate.pose.position = candidate.pose.position + delta;
    for (const auto id : candidate.units)
        FindUnit(world, id)->pose.position = FindUnit(world, id)->pose.position + delta;
    auto &nearer = *FindRegiment(world, {2});
    Order hold;
    hold.recipient = nearer.id;
    hold.type = OrderType::HoldLine;
    hold.point = nearer.pose.position;
    hold.priority = PlayerOrderPriority;
    hold.player_direct = true;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);

    // The relief company is free because its previous exterior work has finished.
    for (auto &equipment : world.siege_equipment)
        if (&equipment != &*dropped && equipment.crew_regiment == relief) {
            equipment.crew = {};
            equipment.crew_regiment = {};
            equipment.phase = SiegeEquipmentPhase::Emplaced;
        }
    const GridNavigationService nav(world.scenario.obstacles, 1.f, 361, 261, {-180.f, -130.f, 0.f});
    for (unsigned tick = 0; tick < 380 && dropped->phase != SiegeEquipmentPhase::Carrying; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        if (dropped->phase == SiegeEquipmentPhase::Approaching)
            CHECK(dropped->pose == start);
    }
    INFO("relief company x=", candidate.pose.position.x, ", y=", candidate.pose.position.y,
         "; pickup x=", start.position.x, ", y=", start.position.y,
         "; active owner=", dropped->crew_regiment.value,
         "; order status=", candidate.order ? int(candidate.order->status) : -1,
         "; order x=", candidate.order ? candidate.order->point.x : 0.f,
         "; order y=", candidate.order ? candidate.order->point.y : 0.f);
    REQUIRE(dropped->phase == SiegeEquipmentPhase::Carrying);
    CHECK(dropped->crew_regiment == relief);
}

TEST_CASE("fortress.DaykanReserve the relief ram rolls through a usable west breach and strikes the inner gate") {
    auto created = CreateWorld(DaykanReserve(11), 26);
    REQUIRE(created);
    auto &world = created.value;
    const auto ram = ReserveRam(world);
    REQUIRE(ram != world.siege_equipment.end());
    const auto outer = FortressOuterGateSegment(world);
    const auto inner = FortressGateSegment(world);
    REQUIRE(DamageSiegeSegment(world, outer, FindRegiment(world, {2})->units.front(), 100));
    const auto hits = world.siege_segments[inner - 1].remaining_hits;
    const auto start = ram->pose.position;
    const FlatNavigationService nav;
    SUBCASE("a ram abandoned in the west gate delays the reserve without becoming passable") {
        auto &abandoned = *std::ranges::find(world.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
        abandoned.pose = {{-50.f, -20.f, 0.f}, 0.f};
        const FortressTransit pass{.segment = outer, .entry = {-54.f, -20.f, 0.f}, .exit = {-46.f, -20.f, 0.f}};
        CHECK(FindFortressPassageFiles(world, *FindRegiment(world, {2}), pass).Blocked());
        for (unsigned tick = 0; tick < 40; ++tick)
            REQUIRE(Step(world, {}, {}, nav));
        CHECK(ram->phase == SiegeEquipmentPhase::Parked);
        abandoned.pose.position = {-44.5f, -16.f, 0.f};
    }
    bool through = false;
    bool restored_while_carrying = false;
    for (unsigned tick = 0; tick < 1600 && world.siege_segments[inner - 1].remaining_hits == hits; ++tick) {
        const auto previous = ram->pose.position;
        REQUIRE(Step(world, {}, {}, nav));
        CHECK(Distance(previous, ram->pose.position) < .15f);
        if (!restored_while_carrying && ram->phase == SiegeEquipmentPhase::Carrying &&
            ram->pose.position != start) {
            const auto restored = Restore(Capture(world));
            REQUIRE(restored);
            CHECK(StateHash(restored.value) == StateHash(world));
            restored_while_carrying = true;
        }
        if (previous.x <= -50.f && ram->pose.position.x > -50.f) {
            CHECK(ram->pose.position.y == doctest::Approx(-20.f).epsilon(.02));
            through = true;
        }
    }
    INFO("reserve ram phase=", int(ram->phase), "; ram pose=", ram->pose.position.x, ", ", ram->pose.position.y,
         "; starting x=", start.x, "; company=", ram->crew_regiment.value);
    CHECK(through);
    CHECK(restored_while_carrying);
    CHECK(world.siege_segments[inner - 1].remaining_hits < hits);
}

TEST_CASE("fortress.DaykanReserve the reserve ram clears a carrying leg blocked by another ram") {
    auto created = CreateWorld(DaykanReserve(11), 26);
    REQUIRE(created);
    auto &world = created.value;
    auto &company = *FindRegiment(world, {2});
    REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), company.units.front(), SiegeGateHits));
    auto &main_ram = *std::ranges::find(world.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    const auto reserve = ReserveRam(world);
    REQUIRE(reserve != world.siege_equipment.end());
    reserve->pose = {{-40.f, -20.f, 0.f}, 0.f};
    reserve->phase = SiegeEquipmentPhase::Carrying;
    reserve->crew_regiment = company.id;
    reserve->siege_segment = FortressGateSegment(world);
    std::copy_n(company.units.begin(), reserve->crew.size(), reserve->crew.begin());
    for (size_t i = 0; i < reserve->crew.size(); ++i)
        FindUnit(world, reserve->crew[i])->pose.position = reserve->pose.position +
            Vec3{i < 2 ? -.75f : .65f, i % 2 == 0 ? -1.f : 1.f, 0.f};

    const FlatNavigationService nav;
    world.tick = Tick(reserve - world.siege_equipment.begin()) % 12;
    SUBCASE("planning detects a ram beyond the outer gateway probe") {
        main_ram.pose = {{-24.f, -20.f, 0.f}, 0.f};
        PlanFortressRam(world, nav, {});
        CHECK_FALSE(reserve->withdrawal_target);
    }
    SUBCASE("a ram moved onto the selected leg stops it until the road clears") {
        main_ram.pose = {{-24.f, -30.f, 0.f}, 0.f};
        PlanFortressRam(world, nav, {});
        REQUIRE(reserve->withdrawal_target);
        main_ram.pose.position.y = -20.f;
        const auto start = reserve->pose;
        AdvanceFortressEquipment(world);
        CHECK(reserve->pose == start);
        CHECK_FALSE(reserve->withdrawal_target);

        main_ram.pose.position.y = -30.f;
        world.tick += 12;
        PlanFortressRam(world, nav, {});
        REQUIRE(reserve->withdrawal_target);
        AdvanceFortressEquipment(world);
        CHECK(reserve->pose.position.x > start.position.x);
    }
}

TEST_CASE("fortress.DaykanReserve a ram already clear of the west jamb can take the road around a hostile figure") {
    auto created = CreateWorld(DaykanReserve(11), 26);
    REQUIRE(created);
    auto &world = created.value;
    auto &company = *FindRegiment(world, {2});
    REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), company.units.front(), SiegeGateHits));
    auto &main_ram = *std::ranges::find(world.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    main_ram.pose = {{-44.7f, -16.f, 0.f}, 0.f};
    const auto reserve = ReserveRam(world);
    REQUIRE(reserve != world.siege_equipment.end());
    reserve->pose = {{-44.5f, -20.f, 0.f}, 0.f};
    reserve->phase = SiegeEquipmentPhase::Carrying;
    reserve->crew_regiment = company.id;
    reserve->siege_segment = FortressGateSegment(world);
    reserve->withdrawal_target = Pose{{-43.f, -20.f, 0.f}, 0.f};
    std::copy_n(company.units.begin(), reserve->crew.size(), reserve->crew.begin());
    for (size_t i = 0; i < reserve->crew.size(); ++i)
        FindUnit(world, reserve->crew[i])->pose.position = reserve->pose.position +
            Vec3{i < 2 ? -.75f : .65f, i % 2 == 0 ? -1.f : 1.f, 0.f};
    auto &defender = *FindUnit(world, {101});
    bool blocked_ahead = false;
    SUBCASE("the parked first ram leaves the road clear") {}
    SUBCASE("an enemy figure holds the road") {
        defender.pose.position = {-41.23f, -20.f, 0.f};
        blocked_ahead = true;
    }

    const FlatNavigationService nav;
    const auto inner = reserve->siege_segment;
    const auto hits = world.siege_segments[inner - 1].remaining_hits;
    for (unsigned tick = 0; tick < 700 && world.siege_segments[inner - 1].remaining_hits == hits; ++tick) {
        ++world.tick;
        const auto previous = reserve->pose.position;
        PlanFortressRam(world, nav, {});
        AdvanceFortressEquipment(world);
        CHECK(Distance(previous, reserve->pose.position) <= .11f);
        if (blocked_ahead) {
            const Pose hull{reserve->pose.position + Forward(reserve->pose.yaw) * .41f, reserve->pose.yaw};
            CHECK_FALSE(RectanglesOverlap(hull, {2.28f, 5.14f}, defender.pose, {.46f, .46f}));
        }
    }
    CHECK(reserve->pose.position.x > -39.f);
    CHECK(world.siege_segments[inner - 1].remaining_hits < hits);
}

TEST_CASE("fortress.DaykanReserve a tall relief ladder reaches a climber onto the inner wall") {
    auto created = CreateWorld(DaykanReserve(11), 26);
    REQUIRE(created);
    auto &world = created.value;
    const auto ram = ReserveRam(world);
    REQUIRE(ram != world.siege_equipment.end());
    REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), FindRegiment(world, {2})->units.front(), 100));
    const FlatNavigationService nav;
    std::set<const SiegeEquipmentState *> crossed;
    std::set<UnitId> carried;
    bool landed = false;
    for (unsigned tick = 0; tick < 1800 && !landed; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (auto ladder = ram + 1; ladder != world.siege_equipment.end(); ++ladder) {
            if (ladder->phase == SiegeEquipmentPhase::Carrying && ladder->pose.position.x > -50.f) {
                if (crossed.insert(&*ladder).second)
                    CHECK(ladder->pose.position.y == doctest::Approx(-20.f).epsilon(.02));
                for (const auto id : ladder->crew)
                    if (id)
                        carried.insert(id);
            }
            if (ladder->phase != SiegeEquipmentPhase::Emplaced || !crossed.contains(&*ladder))
                continue;
            REQUIRE(ladder->siege_segment);
            CHECK(SiegeLadderDeckHeight(*world.scenario.fortress, *ladder) == doctest::Approx(7.2f));
            const auto top = SiegeSegmentAimPoint(world, ladder->siege_segment);
            for (const auto id : carried) {
                const auto p = FindUnit(world, id)->pose.position;
                landed |= p.z == world.scenario.fortress->walk_height &&
                    std::hypot(p.x - top.x, p.y - top.y) < 1.f && CanStandOnFortressDeck(world, p);
            }
        }
    }
    CHECK_FALSE(crossed.empty());
    CHECK(landed);
}

TEST_CASE("fortress.DaykanReserve an officer can reclaim and operate reserve equipment in the ward with the gates shut") {
    auto scenario = DaykanReserve(11);
    PlaceReserveCompany(scenario, {-14.13f, -20.f, 0.f});
    scenario.officers.push_back({{1}, {201}, 2, 0, 0, 0, 16.f});
    auto created = CreateWorld(scenario, 26);
    REQUIRE(created);
    auto &world = created.value;
    const auto ram = ReserveRam(world);
    REQUIRE(ram != world.siege_equipment.end());
    auto device = ram;
    Vec3 placement{-10.93f, -20.f, 0.f};
    SUBCASE("ram") {}
    SUBCASE("ladder") {
        device = std::find_if(ram + 1, world.siege_equipment.end(), [](const auto &equipment) {
            return equipment.kind == SiegeEquipmentKind::Ladder;
        });
        const auto wall = SiegeSegmentAt(world, {-5.f, -31.f, 0.f});
        REQUIRE(wall);
        const auto &bounds = scenario.siege_segments[wall - 1].bounds;
        placement = {-5.f - SiegeExteriorLadderRunM, .5f * (bounds.min_y + bounds.max_y), 0.f};
    }
    REQUIRE(device != world.siege_equipment.end());
    REQUIRE_FALSE(FortressOuterLineBreached(world));
    auto &officer = *FindUnit(world, {201});
    REQUIRE(AcquireControl(world, officer.id) == Status::Ok);
    device->pose = {placement, 0.f};
    auto &company = *FindRegiment(world, {2});
    const auto offset = placement - Vec3{3.2f, 0.f, 0.f} - company.pose.position;
    company.pose.position = company.pose.position + offset;
    for (const auto id : company.units)
        FindUnit(world, id)->pose.position = FindUnit(world, id)->pose.position + offset;
    officer.pose.position = placement + Vec3{-4.f, 0.f, 0.f};
    Command claim{.kind = CommandKind::ClaimSiegeEquipment, .regiment = {2}, .unit = officer.id,
                  .siege_segment = uint32_t(device - world.siege_equipment.begin() + 1)};
    REQUIRE(AssessFortressPickup(world, claim) == FortressPickupStatus::Ready);
    REQUIRE(HandleFortressEquipmentCommand(world, claim) == Status::Ok);
    for (const auto id : company.units)
        if (id != officer.id && std::ranges::find(device->crew, id) == device->crew.end())
            FindUnit(world, id)->pose.position = placement + Vec3{-5.f, float(id.value % 4), 0.f};
    auto operate = claim;
    operate.kind = CommandKind::OperateSiegeEquipment;
    for (unsigned tick = 0; tick < 200 && !CanOperateFortressEquipment(world, operate); ++tick) {
        ++world.tick;
        AdvanceFortressEquipment(world);
    }
    REQUIRE(HandleFortressEquipmentCommand(world, operate) == Status::Ok);
    CHECK(device->phase == (device->kind == SiegeEquipmentKind::Ram ? SiegeEquipmentPhase::Striking
                                                                  : SiegeEquipmentPhase::Raising));
}

TEST_CASE("fortress.DaykanReserve a dropped reserve ladder inside the closed curtain can resume the inner assault") {
    auto scenario = DaykanReserve(11);
    PlaceReserveCompany(scenario, {-19.f, -15.f, 0.f});
    auto created = CreateWorld(scenario, 26);
    REQUIRE(created);
    auto &world = created.value;
    REQUIRE_FALSE(FortressOuterLineBreached(world));
    const auto ram = ReserveRam(world);
    REQUIRE(ram != world.siege_equipment.end());
    const auto ladder = std::find_if(ram + 1, world.siege_equipment.end(), [](const auto &equipment) {
        return equipment.kind == SiegeEquipmentKind::Ladder;
    });
    REQUIRE(ladder != world.siege_equipment.end());
    ladder->pose = {{-14.f, -15.f, 0.f}, 0.f};
    world.tick = Tick(ladder - world.siege_equipment.begin()) % 30;
    const FlatNavigationService nav;
    PlanFortressLadder(world, nav, {});
    REQUIRE(ladder->phase == SiegeEquipmentPhase::Carrying);
    CHECK(ladder->crew_regiment == RegimentId{2});
    CHECK(ladder->siege_segment == SiegeSegmentAt(world, {-5.f, -15.f, 0.f}));
    for (unsigned tick = 0; tick < 300 && ladder->phase != SiegeEquipmentPhase::Emplaced; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(ladder->phase == SiegeEquipmentPhase::Emplaced);
}

TEST_CASE("fortress.DaykanReserve rear files claim the relief ram when the company cannot march to pickup") {
    auto scenario = DaykanReserve(11);
    PlaceReserveCompany(scenario, {-68.5f, -20.f, 0.f});
    scenario.obstacles.push_back({-85.f, -27.f, -72.f, -21.4f});
    scenario.obstacles.push_back({-85.f, -18.6f, -72.f, -13.f});
    auto created = CreateWorld(scenario, 26);
    REQUIRE(created);
    auto &world = created.value;
    auto &company = *FindRegiment(world, {2});
    REQUIRE(DamageSiegeSegment(world, FortressOuterGateSegment(world), company.units.front(), SiegeGateHits));
    auto &main_ram = *std::ranges::find(world.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    main_ram.pose.position = {-70.f, -30.f, 0.f};
    const auto reserve = ReserveRam(world);
    REQUIRE(reserve != world.siege_equipment.end());
    reserve->pose.position.x += 1.5f;
    const GridNavigationService nav(world.scenario.obstacles, .5f, 721, 521, {-180.f, -130.f, 0.f});
    REQUIRE_FALSE(nav.CanTraverse(company.pose, reserve->pose, Footprint(company)));
    REQUIRE(Distance(company.pose.position, reserve->pose.position) > 20.f);
    std::set<RegimentId> players;
    for (const auto &other : world.regiments)
        if (other.id != company.id)
            players.insert(other.id);
    world.tick = Tick(reserve - world.siege_equipment.begin()) % 30;
    PlanFortressRam(world, nav, players);
    REQUIRE(reserve->phase == SiegeEquipmentPhase::Carrying);
    CHECK(reserve->crew_regiment == company.id);
    CHECK(reserve->siege_segment == FortressGateSegment(world));
}

TEST_CASE("fortress.DaykanReserve dropped exterior ladder probes at most one formation detour per retry") {
    auto created = CreateWorld(DaykanReserve(5), 26);
    REQUIRE(created);
    auto &world = created.value;
    const auto outer = std::ranges::find_if(world.siege_equipment, [](const auto &equipment) {
        return equipment.outer_landing.has_value();
    });
    REQUIRE(outer != world.siege_equipment.end());
    const auto start = outer->pose.position;
    const auto landing = outer->outer_landing;
    world.siege_equipment = {{.pose = {start, 0.f}, .outer_landing = landing}};
    world.scenario.obstacles.push_back({start.x - 12.f, -130.f, start.x - 11.f, 130.f});
    for (auto &company : world.regiments) {
        if (company.team != 1)
            continue;
        const Vec3 position{start.x - 22.f, start.y + (float(company.id.value) - 3.5f) * 4.f, 0.f};
        const auto offset = position - company.pose.position;
        company.pose.position = position;
        for (const auto id : company.units) {
            auto &unit = *FindUnit(world, id);
            unit.pose.position = unit.pose.position + offset;
        }
    }
    const CountUnavailableRoutes nav;
    world.tick = 20;
    PlanFortressLadder(world, nav, {});
    CHECK(nav.requests == 1);
    CHECK(world.siege_equipment.front().phase == SiegeEquipmentPhase::Parked);
}
