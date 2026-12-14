#include "JsonBindings.h"
#include "TestSupport.h"
#include "../src/LocalMelee.h"
#include "battle/Combat.h"
#include "battle/Formation.h"
#include "doctest.h"
#include <array>

using namespace battle;

namespace {
World CloseLines(uint64_t seed = 7) {
    auto scenario = test::Duel(5);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.sustained_melee = true;
    for (auto &regiment : scenario.regiments) {
        regiment.pose.position.x = regiment.team ? .6f : -.6f;
        regiment.formation = {5, 1.1f, .25f};
    }
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.weapon.damage = 0.f;
    }
    auto created = CreateWorld(scenario, seed);
    REQUIRE(created);
    return std::move(created.value);
}

void PullOpponentAway(World &world) {
    auto &enemy = world.regiments[1];
    enemy.pose.position.x += 12.f;
    for (auto &slot : enemy.slots)
        slot.position.x += 12.f;
    for (const auto id : enemy.units) {
        auto &unit = *FindUnit(world, id);
        unit.pose.position.x += 12.f;
        unit.slot.position.x += 12.f;
    }
}

World ContactRows(float stagger, bool mounted, bool muskets = false) {
    auto scenario = test::Duel(14);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.sustained_melee = true;
    for (auto &regiment : scenario.regiments) {
        regiment.pose.position.x = regiment.team ? 1.15f : -1.15f;
        regiment.formation = {7, 1.10f, .23f};
    }
    scenario.regiments.front().formation.slot_stagger = stagger;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.weapon.damage = 0.f;
        if (muskets)
            unit.health = 200.f; // Fixed bayonet damage would otherwise end the test immediately.
        if (mounted && unit.regiment.value == 1) {
            unit.troop = UnitTroop::Mounted;
            unit.cavalry = CavalryClass::Light;
            unit.weapon.range = 1.8f;
            unit.speed = 5.f;
        }
        if (muskets && unit.regiment.value == 1) {
            unit.archer = true;
            unit.ranged_weapon = RangedWeapon::Musket;
            unit.ammunition = 10;
            unit.weapon.range = 26.f;
        }
    }
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    Order attack;
    attack.recipient = {1};
    attack.type = OrderType::Attack;
    attack.target_regiment = {2};
    REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    Order hold;
    hold.type = OrderType::HoldLine;
    hold.recipient = {2};
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    return std::move(world);
}
}

TEST_CASE("combat.sustained_infantry_opening_varies_with_seed_and_replays") {
    const auto opening = [](World world) {
        std::vector<std::pair<Tick, UnitId>> launches;
        const FlatNavigationService nav;
        for (unsigned tick = 0; tick < 12; ++tick) {
            REQUIRE(Step(world, {}, {}, nav));
            for (const auto &event : world.events)
                if (event.kind == EventKind::AttackLaunched && !event.projectile)
                    launches.emplace_back(event.tick, event.source);
        }
        REQUIRE(world.regiments.front().melee_engaged);
        REQUIRE_FALSE(launches.empty());
        return std::pair{std::move(launches), StateHash(world)};
    };

    const auto initial = CloseLines();
    const auto restored = Restore(Capture(initial));
    REQUIRE(restored);
    const auto first = opening(initial);
    const auto replay = opening(restored.value);
    CHECK(first.first == replay.first);
    CHECK(first.second == replay.second);
    CHECK(first.first != opening(CloseLines(8)).first);
}

TEST_CASE("combat.sustained_head_on_melee_opens_the_outer_files") {
    auto world = CloseLines();
    const auto &regiment = world.regiments[0];
    const auto &outer = *FindUnit(world, {5});
    const auto opening = outer.pose.position;
    FlatNavigationService nav;
    Order hold;
    hold.type = OrderType::HoldLine;
    hold.recipient = world.regiments[1].id;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    for (unsigned i = 0; i < 20; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(regiment.melee_engaged);
    CHECK(outer.pose.position.y < opening.y + .25f);

    float widest = opening.y;
    bool turned_the_shoulder = false;
    for (unsigned i = 0; i < 140; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        widest = std::max(widest, outer.pose.position.y);
        turned_the_shoulder |= outer.pose.position.y > opening.y + .45f && outer.pose.position.x > .10f;
    }
    CAPTURE(widest);
    CHECK(turned_the_shoulder);
}

TEST_CASE("combat.fantasy_bowmen_defend_their_line_when_spears_reach_them") {
    Scenario scenario;
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.mixed_rank_tactics = scenario.rules.sustained_melee = true;
    scenario.rules.ranged_cohorts = 3;
    scenario.rules.panic_fraction = .52f;
    for (unsigned side = 0; side < 2; ++side) {
        const bool spears = side == 1;
        RegimentSpec regiment;
        regiment.id = {side + 1};
        regiment.team = int32_t(side);
        regiment.pose = {{spears ? 12.5f : -12.5f, 0, 0}, spears ? Pi : 0.f};
        // The So-Leyl archers use the Orc avalanche; the Legion fights in files.
        regiment.formation = {spears ? 6u : 7u, 1.1f, spears ? .25f : .325f,
                              spears ? FormationShape::Rectangle : FormationShape::Avalanche};
        regiment.speed = spears ? 3.48f : 4.45f;
        scenario.regiments.push_back(regiment);
        for (unsigned i = 0; i < (spears ? 52u : 31u); ++i) {
            UnitSpec unit;
            unit.id = {scenario.units.size() + 1};
            unit.regiment = regiment.id;
            unit.pose = regiment.pose;
            unit.archer = !spears;
            unit.troop = spears ? UnitTroop::Spearman : UnitTroop::Infantry;
            unit.ranged_weapon = spears ? RangedWeapon::None : RangedWeapon::Bow;
            unit.ammunition = spears ? 0u : 10u;
            unit.weapon = spears ? WeaponSpec{3.15f, 2.67f, 22, 4, 20.f, .77f}
                                 : WeaponSpec{3.4f, 18.f, 24, 4, 28.f, .77f};
            unit.armour = spears ? .46f : .13f;
            unit.speed = regiment.speed;
            unit.health = spears ? 23.f : 18.f;
            unit.d20 = D20Profile{3, spears ? 13 : 11};
            scenario.units.push_back(unit);
        }
    }
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    Order hold;
    hold.recipient = {1};
    hold.type = OrderType::HoldLine;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    Order assault;
    assault.recipient = {2};
    assault.type = OrderType::MeleeAssault;
    assault.target_regiment = {1};
    REQUIRE(SubmitOrder(world, assault) == Status::Ok);

    FlatNavigationService nav;
    bool bowmen_hit = false;
    bool spearmen_hit = false;
    for (unsigned tick = 0; tick < 240 && !(bowmen_hit && spearmen_hit); ++tick) {
        const auto step = Step(world, {}, {}, nav);
        REQUIRE(step);
        for (const auto &event : step.value.events) {
            if (event.kind != EventKind::Hit || event.projectile || event.amount <= 0.f)
                continue;
            const auto &source = *FindUnit(world, event.source);
            bowmen_hit |= source.regiment == hold.recipient;
            spearmen_hit |= source.regiment == assault.recipient;
        }
    }
    CHECK(spearmen_hit);
    CHECK(bowmen_hit);
    CHECK(world.regiments[0].pose.position.x == doctest::Approx(-12.5f));
}

TEST_CASE("combat.symmetric_outer_files_do_not_break_ranks_on_the_same_tick") {
    auto world = CloseLines();
    Order hold;
    hold.type = OrderType::HoldLine;
    hold.recipient = {2};
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);
    const auto &left = *FindUnit(world, {1});
    const auto &right = *FindUnit(world, {5});
    Tick left_bypass{}, right_bypass{};
    FlatNavigationService nav;
    for (unsigned i = 0; i < 145 && (!left_bypass || !right_bypass); ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        if (left.bypassing && !left_bypass)
            left_bypass = world.tick;
        if (right.bypassing && !right_bypass)
            right_bypass = world.tick;
    }
    REQUIRE(left_bypass != 0);
    REQUIRE(right_bypass != 0);
    CAPTURE(left_bypass);
    CAPTURE(right_bypass);
    CHECK(std::max(left_bypass, right_bypass) - std::min(left_bypass, right_bypass) >= 3);
}

TEST_CASE("combat.infantry_facing_follows_contact_while_working_around_its_own_ranks") {
    auto world = ContactRows(.35f, false, true);
    FlatNavigationService nav;
    unsigned bypassing_samples = 0;
    unsigned facing_contact_samples = 0;
    for (unsigned tick = 0; tick < 190; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        if (!world.regiments.front().melee_engaged)
            continue;
        for (const auto &unit : world.units) {
            if (!unit.alive || unit.regiment != RegimentId{1} || !unit.bypassing)
                continue;
            Vec3 contact_offset{};
            float closest = 4.f;
            for (const auto &opponent : world.units) {
                if (!opponent.alive || opponent.regiment != RegimentId{2})
                    continue;
                const auto offset = opponent.pose.position - unit.pose.position;
                const float distance = Length(offset);
                if (distance < closest) {
                    contact_offset = offset;
                    closest = distance;
                }
            }
            if (contact_offset == Vec3{})
                continue;
            ++bypassing_samples;
            facing_contact_samples += Dot(Forward(unit.pose.yaw), contact_offset) > .25f * closest;
        }
    }
    CAPTURE(bypassing_samples);
    CAPTURE(facing_contact_samples);
    REQUIRE(bypassing_samples >= 50);
    CHECK(facing_contact_samples * 100 >= bypassing_samples * 90);
}

TEST_CASE("combat.short_weapons_keep_body_clearance_and_still_land_hits") {
    auto world = CloseLines();
    for (auto &unit : world.units)
        unit.weapon.range = .85f;
    FlatNavigationService nav;
    float least_gap = 2.f;
    unsigned hits = 0;
    for (unsigned i = 0; i < 25; ++i) {
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &friendly : world.units)
            for (const auto &enemy : world.units)
                if (friendly.regiment.value == 1 && enemy.regiment.value == 2)
                    least_gap = std::min(least_gap, Distance(friendly.pose.position, enemy.pose.position));
        for (const auto &event : world.events)
            hits += event.kind == EventKind::Hit && !event.projectile;
    }
    REQUIRE(world.regiments.front().melee_engaged);
    CAPTURE(least_gap);
    CHECK(least_gap >= .635f);
    CHECK(hits > 0);
}

TEST_CASE("combat.genuine_melee_disengagement_pauses_march_and_leaves_fatigue") {
    auto world = CloseLines();
    auto &regiment = world.regiments[0];
    const auto speed = FormationTravelSpeed(world, regiment);
    FlatNavigationService nav;
    for (unsigned i = 0; i < 60; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(regiment.melee_engaged);
    const auto rest_point = regiment.pose;
    PullOpponentAway(world);
    REQUIRE(Step(world, {}, {}, nav));
    REQUIRE_FALSE(regiment.melee_engaged);
    CHECK(IsRecoveringFromMelee(world, regiment));
    CHECK(regiment.fatigue > .1f);
    CHECK(FormationTravelSpeed(world, regiment) < speed * .96f);
    const auto saved = nlohmann::json::parse(nlohmann::json(Capture(world)).dump()).get<Snapshot>();
    const auto restored = Restore(saved);
    REQUIRE(restored);
    CHECK(IsRecoveringFromMelee(restored.value, restored.value.regiments[0]));
    CHECK(StateHash(restored.value) == StateHash(world));

    Order move;
    move.type = OrderType::MoveTo;
    move.recipient = regiment.id;
    move.point = {-8.f, 0.f, 0.f};
    REQUIRE(SubmitOrder(world, move) == Status::Ok);
    for (unsigned i = 0; i < 16; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK(regiment.pose == rest_point);
    for (unsigned i = 0; i < 120; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    CHECK_FALSE(IsRecoveringFromMelee(world, regiment));
    CHECK(regiment.pose.position.x < rest_point.position.x - 1.f);
}

TEST_CASE("combat.brief_formation_contact_does_not_exhaust_the_regiment") {
    auto world = CloseLines();
    auto &regiment = world.regiments[0];
    FlatNavigationService nav;
    for (unsigned i = 0; i < 4; ++i)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(regiment.melee_engaged);
    PullOpponentAway(world);
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(regiment.fatigue == 0.f);
    CHECK_FALSE(IsRecoveringFromMelee(world, regiment));
}

TEST_CASE("combat.ordinary_rear_files_press_gaps_after_contact_while_drilled_files_hold") {
    const auto files_pressing = [](float stagger, bool muskets) {
        auto world = ContactRows(stagger, false, muskets);
        std::array<float, 5> start{}, lateral{};
        for (size_t file = 0; file < start.size(); ++file)
            start[file] = FindUnit(world, {9 + file})->pose.position.y;
        FlatNavigationService nav;
        for (unsigned tick = 0; tick < 140; ++tick) {
            REQUIRE(Step(world, {}, {}, nav));
            for (size_t file = 0; file < start.size(); ++file) {
                const float travel = std::abs(FindUnit(world, {9 + file})->pose.position.y - start[file]);
                if (tick == 15)
                    CHECK(travel < .20f);
                lateral[file] = std::max(lateral[file], travel);
            }
        }
        REQUIRE(world.regiments.front().melee_engaged);
        CAPTURE(stagger);
        CAPTURE(muskets);
        return std::ranges::count_if(lateral, [](float travel) { return travel > .25f; });
    };
    CHECK(files_pressing(.37f, false) >= 2);
    CHECK(files_pressing(0.f, false) == 0);
    CHECK(files_pressing(0.f, true) >= 1);
}

TEST_CASE("combat.a_stalled_support_file_retries_during_sustained_melee") {
    auto world = ContactRows(.35f, false);
    auto &regiment = world.regiments.front();
    auto &lead = *FindUnit(world, {4});
    auto &support = *FindUnit(world, {11});
    for (auto &unit : world.units)
        if (unit.regiment == regiment.id && unit.id != lead.id && unit.id != support.id) {
            unit.pose.position.x -= 12.f;
            unit.control = ControlMode::PlayerControlled;
        }
    lead.pose.position = {-.57f, 0.f, 0.f};
    lead.speed = 0.f;
    support.pose.position = {-1.36f, 0.f, 0.f};
    support.weapon.range = .65f;
    world.tick = 130;
    regiment.melee_contact_since = 1;

    const auto advance = [&] {
        LocalMelee melee(world, .05f);
        REQUIRE(melee.Engaged(regiment));
        melee.AdvanceLine(world, regiment, .05f);
        ++world.tick;
    };
    for (unsigned tick = 0; tick < 16 && support.pose.position.y > -.24f; ++tick)
        advance();
    REQUIRE(support.bypassing);
    const auto first_lane = support.pose.position;
    REQUIRE(first_lane.y < -.24f);

    // The chosen shoulder closes after the first push. The other shoulder still has room.
    world.scenario.obstacles.push_back({-2.7f, first_lane.y - .38f - 2.f, .25f, first_lane.y - .38f});
    bool saved_retry = false;
    for (unsigned tick = 0; tick < 155 &&
         (support.pose.position.y < .38f || support.pose.position.x <= first_lane.x + .16f); ++tick) {
        advance();
        if (!saved_retry && support.melee_bypass_retry_tick) {
            const auto saved = nlohmann::json::parse(nlohmann::json(support).dump()).get<UnitState>();
            CHECK(saved.melee_bypass_side == -1);
            CHECK(saved.melee_bypass_retry_tick == support.melee_bypass_retry_tick);
            saved_retry = true;
        }
    }
    CAPTURE(first_lane.y);
    CAPTURE(support.pose.position.y);
    CHECK(saved_retry);
    CHECK(support.pose.position.y > .38f);
    CHECK(support.pose.position.x > first_lane.x + .16f);

    // Close the newly chosen lane as well. A retry is still allowed after the second blockage.
    const auto second_lane = support.pose.position;
    world.scenario.obstacles.front() = {-2.7f, second_lane.y + .38f, .25f, second_lane.y + .38f + 2.f};
    for (unsigned tick = 0; tick < 155 && support.pose.position.y > -.38f; ++tick)
        advance();
    CHECK(support.pose.position.y < -.38f);
}

TEST_CASE("combat.displaced_cavalry_closes_the_gap_to_actual_riders") {
    bool blocked = false;
    SUBCASE("open ground") {}
    SUBCASE("wall between the mounted files") { blocked = true; }

    auto scenario = test::Duel(7);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.sustained_melee = scenario.rules.adaptive_battle = true;
    for (auto &regiment : scenario.regiments) {
        regiment.formation = {7, 1.20f, .32f};
        regiment.pose.position = regiment.team ? Vec3{.75f, .55f, 0.f} : Vec3{-.75f, 0.f, 0.f};
    }
    for (auto &unit : scenario.units) {
        const auto &regiment = scenario.regiments[unit.regiment.value - 1];
        unit.pose = regiment.pose;
        unit.troop = UnitTroop::Mounted;
        unit.cavalry = CavalryClass::Heavy;
        unit.speed = regiment.team ? 6.15f : 6.05f;
        unit.health = 250.f;
        unit.weapon.range = 2.35f;
        unit.weapon.damage = 2.f;
        unit.weapon.windup_ticks = 4;
    }
    if (blocked)
        scenario.obstacles.push_back({-.12f, -10.f, .12f, 10.f, true, TerrainFeature::Barrier});

    auto created = CreateWorld(scenario, 5);
    REQUIRE(created);
    auto &world = created.value;
    world.tick = 20;
    const auto initial_pose = world.regiments.front().pose;
    for (auto &regiment : world.regiments) {
        regiment.melee_contact_since = 1;
        regiment.melee_engaged = true;
    }
    for (auto &unit : world.units)
        unit.pose.position.x += unit.regiment.value == 1 ? -.72f : .72f;

    FlatNavigationService navigation;
    bool hit[2] = {};
    int contact_ticks = 0;
    for (int tick = 0; tick < 80; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        contact_ticks += world.regiments.front().melee_engaged && world.regiments.back().melee_engaged;
        for (const auto &event : world.events) {
            if (event.kind == EventKind::Hit && !event.projectile)
                hit[event.source.value <= 7 ? 0 : 1] = true;
        }
        for (size_t i = 0; i < world.units.size(); ++i)
            for (size_t j = 0; j < i; ++j)
                CHECK(Distance(world.units[i].pose.position, world.units[j].pose.position) >= .638f);
    }
    CAPTURE(contact_ticks);
    if (blocked) {
        CHECK(contact_ticks == 0);
        CHECK_FALSE(hit[0]);
        CHECK_FALSE(hit[1]);
    } else {
        CHECK(contact_ticks > 60);
        CHECK(hit[0]);
        CHECK(hit[1]);
        CHECK(world.regiments.front().pose == initial_pose);
    }
}

TEST_CASE("combat.engaged_cavalry_circulates_past_the_initial_horse_files") {
    auto world = ContactRows(.88f, true);
    auto replay = world;
    const auto &support = *FindUnit(world, {10});
    const auto start = support.pose.position;
    float lateral = 0.f;
    float closest = Distance(start, world.regiments.back().pose.position);
    FlatNavigationService nav;
    for (unsigned tick = 0; tick < 95; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        REQUIRE(Step(replay, {}, {}, nav));
        lateral = std::max(lateral, std::abs(support.pose.position.y - start.y));
        closest = std::min(closest, Distance(support.pose.position, world.regiments.back().pose.position));
        for (const auto &other : world.units)
            if (other.id != support.id)
                CHECK(Distance(support.pose.position, other.pose.position) >= .46f - .005f);
    }
    CAPTURE(lateral);
    CAPTURE(closest);
    CHECK(lateral > .58f);
    CHECK(closest < Distance(start, world.regiments.back().pose.position) - .65f);
    CHECK(StateHash(world) == StateHash(replay));
}

TEST_CASE("combat.mounted_contact_turns_gradually_and_continues_during_a_windup") {
    auto world = ContactRows(.88f, true);
    for (auto &unit : world.units)
        if (unit.troop == UnitTroop::Mounted)
            unit.weapon.windup_ticks = 7;
    FlatNavigationService nav;
    for (int tick = 0; tick < 40; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(world.regiments.front().melee_engaged);
    float windup_distance = 0.f;
    float max_turn = 0.f;
    for (int tick = 0; tick < 100; ++tick) {
        std::array<Pose, 14> before;
        std::array<bool, 14> winding_up{};
        for (size_t i = 0; i < before.size(); ++i) {
            before[i] = world.units[i].pose;
            winding_up[i] = std::ranges::any_of(world.attacks, [&](const auto &attack) {
                return attack.source == world.units[i].id && !attack.projectile && attack.due_tick > world.tick;
            });
        }
        REQUIRE(Step(world, {}, {}, nav));
        for (size_t i = 0; i < before.size(); ++i) {
            const auto pose = world.units[i].pose;
            if (winding_up[i])
                windup_distance += Distance(before[i].position, pose.position);
            max_turn = std::max(max_turn, std::abs(std::remainder(pose.yaw - before[i].yaw, 2.f * Pi)));
        }
    }
    CAPTURE(windup_distance);
    CAPTURE(max_turn);
    CHECK(windup_distance > .6f);
    CHECK(max_turn < .25f);
}

TEST_CASE("combat.an_attacking_wedge_feeds_its_interior_ranks_into_contact") {
    auto scenario = test::Duel(28);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = scenario.rules.sustained_melee = true;
    scenario.regiments.front().formation = {7, 1.1f, .23f, FormationShape::Wedge};
    scenario.regiments.front().pose.position.x = -3.55f;
    scenario.regiments.back().formation = {14, 1.1f, .23f};
    scenario.regiments.back().pose.position.x = 1.f;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.health = 200.f;
        unit.weapon.damage = 1.f;
        unit.weapon.range = 1.2f;
        if (unit.regiment == RegimentId{1})
            unit.troop = UnitTroop::Mounted;
    }
    auto created = CreateWorld(scenario, 5);
    REQUIRE(created);
    auto &world = created.value;
    Order order;
    order.type = OrderType::MeleeAssault;
    order.recipient = {1};
    order.target_regiment = {2};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    order.type = OrderType::HoldLine;
    order.recipient = {2};
    order.target_regiment = {};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);

    std::array<float, 4> furthest{};
    const std::array<UnitId, 4> interior{{{8}, {13}, {18}, {24}}};
    for (const auto id : interior)
        REQUIRE_FALSE(IsFormationFrontRank(world.regiments.front(), *FindUnit(world, id)));
    FlatNavigationService navigation;
    for (int tick = 0; tick < 160; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        for (size_t i = 0; i < interior.size(); ++i) {
            const auto unit = FindUnit(world, interior[i]);
            furthest[i] = std::max(furthest[i], unit->pose.position.x - unit->slot.position.x);
        }
    }
    REQUIRE(world.regiments.front().melee_engaged);
    for (float progress : furthest)
        CHECK(progress > .30f);
}

TEST_CASE("combat.melee_assault_closes_beyond_a_recessed_defending_front") {
    auto scenario = test::Duel(5);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = scenario.rules.sustained_melee = true;
    scenario.regiments.front().pose.position.x = -8.f;
    scenario.regiments.back().pose.position.x = 0.f;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.weapon.range = 1.1f;
        unit.weapon.damage = 1.f;
        unit.health = 100.f;
        if (unit.regiment == RegimentId{2})
            unit.speed = .001f;
    }
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    for (auto &unit : world.units)
        if (unit.regiment == RegimentId{2})
            unit.pose.position.x += 2.5f;
    Order order;
    order.type = OrderType::MeleeAssault;
    order.recipient = {1};
    order.target_regiment = {2};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    order.type = OrderType::HoldLine;
    order.recipient = {2};
    order.target_regiment = {};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);

    FlatNavigationService navigation;
    bool struck = false;
    for (int tick = 0; tick < 150 && !struck; ++tick) {
        REQUIRE(Step(world, {}, {}, navigation));
        for (const auto &event : world.events)
            struck |= event.kind == EventKind::Hit && event.source.value <= 5;
    }
    CAPTURE(world.regiments.front().pose.position.x);
    CAPTURE(FindUnit(world, {3})->pose.position.x);
    CHECK(struck);
}


TEST_CASE("combat.a_free_rear_rank_can_step_out_of_the_file_and_approach_the_fight") {
    auto scenario = test::Duel(28);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = scenario.rules.sustained_melee = true;
    for (auto &regiment : scenario.regiments) {
        regiment.pose.position.x = regiment.team ? 2.2f : -2.2f;
        regiment.formation = {7, 1.1f, .25f};
    }
    scenario.regiments[0].formation.slot_stagger = .35f;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.weapon.damage = 0.f;
    }
    auto created = CreateWorld(scenario, 37);
    REQUIRE(created);
    auto &world = created.value;
    Order attack;
    attack.recipient = {1};
    attack.type = OrderType::Attack;
    attack.target_regiment = {2};
    REQUIRE(SubmitOrder(world, attack) == Status::Ok);
    Order hold;
    hold.recipient = {2};
    hold.type = OrderType::HoldLine;
    REQUIRE(SubmitOrder(world, hold) == Status::Ok);

    const UnitId rear[] = {{24}, {25}, {26}};
    std::array<Vec3, 3> start{};
    std::array<bool, 3> reached_a_new_lane{};
    for (size_t index = 0; index < start.size(); ++index)
        start[index] = FindUnit(world, rear[index])->pose.position;
    FlatNavigationService nav;
    for (int tick = 0; tick < 165; ++tick) {
        REQUIRE(Step(world, {}, {}, nav));
        for (size_t index = 0; index < start.size(); ++index) {
            const auto delta = FindUnit(world, rear[index])->pose.position - start[index];
            reached_a_new_lane[index] |= std::abs(delta.y) > .42f && delta.x > .95f;
        }
    }
    REQUIRE(world.regiments.front().melee_engaged);
    CHECK(std::ranges::count(reached_a_new_lane, true) >= 2);
}

TEST_CASE("combat.second_rank_pikes_can_thrust_past_steady_front_files") {
    auto scenario = test::Duel(12);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    for (auto &regiment : scenario.regiments) {
        regiment.formation = {4, 1.1f, .25f};
        regiment.pose.position.x = regiment.team ? 2.10f : -2.10f;
    }
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.troop = UnitTroop::Spearman;
        unit.weapon = {3.f, 3.25f, 20, 2};
    }
    auto made = CreateWorld(scenario, 3);
    REQUIRE(made);
    auto &world = made.value;
    const auto attacks_from = [&](uint64_t id) {
        std::vector<BattleEvent> launches;
        BuildCombatEvents(world, launches);
        return std::ranges::any_of(launches, [&](const auto &event) { return event.source == UnitId{id}; });
    };
    CHECK(attacks_from(2));
    CHECK(attacks_from(6));
    CHECK_FALSE(attacks_from(10));
    world.regiments.front().disordered = true;
    CHECK_FALSE(attacks_from(6));
}

TEST_CASE("combat.mounted_files_keep_moving_in_wedge_contact_between_strikes") {
    auto world = ContactRows(.3f, true);
    REQUIRE(ReformRegiment(world, {1}, {5, 1.1f, .23f, FormationShape::Wedge}) == Status::Ok);
    const auto position = [&] { return FindUnit(world, {5})->pose.position; };
    FlatNavigationService nav;
    for (int tick = 0; tick < 40; ++tick)
        REQUIRE(Step(world, {}, {}, nav));
    REQUIRE(world.regiments.front().melee_engaged);
    float moved = 0.f;
    for (int tick = 0; tick < 120; ++tick) {
        const auto before = position();
        REQUIRE(Step(world, {}, {}, nav));
        moved += Distance(before, position());
    }
    CAPTURE(moved);
    CHECK(moved > 1.25f);
}
