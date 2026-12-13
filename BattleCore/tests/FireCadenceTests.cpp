#include "TestSupport.h"
#include "battle/Combat.h"
#include "doctest.h"
#include <array>
#include <map>
#include <set>

using namespace battle;

TEST_CASE("combat.a_battery_spreads_discharge_even_when_all_guns_are_ready_together") {
    auto scenario = test::Duel(6);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.adaptive_battle = true;
    scenario.rules.ranged_cohorts = 4;
    scenario.regiments[0].formation.spacing_m = 3.f;
    scenario.regiments[1].formation.spacing_m = 3.f;
    scenario.regiments[1].pose.position.x = 70.f;
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        if (unit.regiment == RegimentId{1}) {
            unit.archer = true;
            unit.platform = BattlePlatform::FieldGun;
            unit.weapon = {0.f, 100.f, 40, 1, 84.f, .001f};
            unit.ammunition = 3;
        }
    }
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    SUBCASE("at battle start") {}
    SUBCASE("on a simultaneous reload") {
        world.tick = 40;
        for (auto &unit : world.units)
            if (unit.platform == BattlePlatform::FieldGun)
                unit.ready_tick = world.tick;
    }
    std::map<UnitId, Tick> fired;
    std::set<Tick> times;
    const Tick end = world.tick + 26;
    for (; world.tick < end; ++world.tick) {
        std::vector<BattleEvent> launches;
        BuildCombatEvents(world, launches);
        for (const auto &event : launches)
            if (event.projectile) {
                CHECK(fired.emplace(event.source, event.tick).second);
                times.insert(event.tick);
            }
        CommitCombatEvents(world, launches);
    }
    CHECK(fired.size() == 6);
    CHECK(times.size() >= 4);
    REQUIRE_FALSE(times.empty());
    CHECK(*times.rbegin() - *times.begin() >= 6);
    for (const auto &[id, tick] : fired)
        CHECK(FindUnit(world, id)->ammunition_remaining == 2);
}

TEST_CASE("combat.infantry_begin_their_first_windups_across_multiple_ticks") {
    auto scenario = test::Duel(8);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.sustained_melee = true;
    for (auto &regiment : scenario.regiments) {
        regiment.pose.position.x = regiment.team ? .6f : -.6f;
        regiment.formation = {8, 1.1f, .25f};
    }
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.weapon = {0.f, 1.6f, 20, 4};
    }
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    std::map<UnitId, Tick> started;
    std::set<Tick> start_ticks, impact_ticks;
    for (; world.tick < 10; ++world.tick) {
        std::vector<BattleEvent> launches;
        BuildCombatEvents(world, launches);
        for (const auto &event : launches) {
            CHECK_FALSE(event.projectile);
            CHECK(started.emplace(event.source, event.tick).second);
            CHECK(event.due_tick > event.tick);
            start_ticks.insert(event.tick);
            impact_ticks.insert(event.due_tick);
        }
        CommitCombatEvents(world, launches);
    }
    CHECK(started.size() == 16);
    CHECK(start_ticks.size() >= 3);
    CHECK(impact_ticks.size() >= 3);
}

TEST_CASE("combat.formed_muskets_use_the_center_file_of_each_five_file_section") {
    auto scenario = test::Duel(16);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.linear_infantry = true;
    for (auto &regiment : scenario.regiments)
        regiment.formation.columns = 8;
    for (auto &unit : scenario.units) {
        if (unit.regiment != RegimentId{1})
            continue;
        unit.archer = true;
        unit.ranged_weapon = RangedWeapon::Musket;
        unit.weapon = {4.f, 80.f, 20, 4, 400.f};
        unit.ammunition = 3;
    }
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    world.tick = 2;
    auto &first_file = *FindUnit(world, {1});
    auto &second_file = *FindUnit(world, {2});
    auto &first_center = *FindUnit(world, {3});
    const auto &last_center = *FindUnit(world, {7});
    REQUIRE(first_center.slot_index == 2);
    REQUIRE(last_center.slot_index == 6);
    const auto shots = [&](bool commit = false) {
        std::vector<BattleEvent> launches;
        BuildCombatEvents(world, launches);
        std::map<UnitId, UnitId> targets;
        for (const auto &event : launches)
            if (event.projectile)
                CHECK(targets.emplace(event.source, event.target).second);
        if (commit)
            CommitCombatEvents(world, launches);
        return targets;
    };

    SUBCASE("a fully ready line searches once per section") {
        StepProfile profile;
        std::vector<BattleEvent> launches;
        BuildCombatEvents(world, launches, nullptr, nullptr, {}, nullptr, &profile);
        CHECK(profile.front_rank_aim_requests == 8);
        CHECK(profile.front_rank_aim_searches == 2);
        std::set<UnitId> targets;
        for (const auto &event : launches)
            if (event.projectile)
                targets.insert(event.target);
        CHECK(targets.size() >= 6);
    }
    SUBCASE("a player-controlled file keeps its explicit target") {
        first_file.control = ControlMode::PlayerControlled;
        first_file.attack_target = {20};
        const auto targets = shots();
        REQUIRE(targets.contains(first_file.id));
        CHECK(targets.at(first_file.id) == UnitId{20});
    }
    SUBCASE("an active attack order keeps its designated figure") {
        world.regiments.front().order = Order{.type = OrderType::Attack, .target_unit = {20},
                                              .status = OrderStatus::Active};
        const auto targets = shots();
        REQUIRE(targets.size() == 8);
        for (const auto &[source, target] : targets)
            CHECK(target == UnitId{20});
    }
    SUBCASE("a center out of ammunition still aims for teammates with independent reloads") {
        FindUnit(world, {22})->health = 100.f;
        first_center.ammunition_remaining = 0;
        first_file.weapon.cooldown_ticks = 11;
        second_file.ready_tick = 8;
        const std::map<UnitId, UnitId> first_shots{
            {{1}, {24}}, {{4}, {21}}, {{5}, {20}}, {{6}, {19}}, {{7}, {18}}, {{8}, {17}},
        };
        CHECK(shots(true) == first_shots);
        CHECK(first_file.ammunition_remaining == 2);
        CHECK(first_file.ready_tick == 13);
        CHECK(second_file.ammunition_remaining == 3);
        CHECK(second_file.ready_tick == 8);
        CHECK(first_center.ammunition_remaining == 0);
        world.tick = 8;
        const std::map<UnitId, UnitId> second_shots{{{2}, {23}}};
        CHECK(shots(true) == second_shots);
        CHECK(second_file.ammunition_remaining == 2);
        CHECK(second_file.ready_tick == 28);
    }
    SUBCASE("a vacant center uses the nearest lower file when both neighbors are present") {
        first_center.alive = false;
        const std::map<UnitId, UnitId> expected{
            {{1}, {24}}, {{2}, {23}}, {{4}, {21}}, {{5}, {21}}, {{6}, {19}}, {{7}, {18}}, {{8}, {17}},
        };
        CHECK(shots() == expected);
    }

    // Close to file 3, this short wall blocks its view of the entire enemy front.
    // Files on both sides still have a clear lane of their own.
    const Obstacle wall{-8.5f, -3.45f, -8.3f, -2.5f, true};
    SUBCASE("a reloading center with blocked sight holds its entire section") {
        world.scenario.obstacles.push_back(wall);
        first_center.ready_tick = 8;
        const std::map<UnitId, UnitId> expected{{{6}, {19}}, {{7}, {18}}, {{8}, {17}}};
        CHECK(shots() == expected);
    }
    SUBCASE("a skirmisher finds its own target beside a blocked section") {
        world.scenario.obstacles.push_back(wall);
        first_file.skirmisher = true;
        const std::map<UnitId, UnitId> expected{{{1}, {24}}, {{6}, {19}}, {{7}, {18}}, {{8}, {17}}};
        CHECK(shots() == expected);
    }
    SUBCASE("a clear section cannot fire through cover in front of one file") {
        const auto p = first_file.pose.position;
        world.scenario.obstacles.push_back({p.x + .4f, p.y - .3f, p.x + .6f, p.y + .3f, true});
        const auto targets = shots();
        CHECK(targets.contains(first_center.id));
        CHECK_FALSE(targets.contains(first_file.id));
    }
    SUBCASE("a blocked neighboring aim falls back to the observer's clear target") {
        const auto target = FindUnit(world, {24})->pose.position;
        world.scenario.obstacles.push_back({target.x - 1.f, target.y - .25f,
                                            target.x - .8f, target.y + .25f, true});
        const auto targets = shots();
        REQUIRE(targets.contains(first_file.id));
        CHECK(targets.at(first_file.id) == UnitId{22});
    }
}

TEST_CASE("combat.historical_musket_damage_varies_without_raising_mean_damage") {
    auto scenario = test::Duel();
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.linear_infantry = true;
    auto &shooter = scenario.units.front();
    shooter.archer = true;
    shooter.ranged_weapon = RangedWeapon::Musket;
    shooter.weapon = {12.5f, 80.f, 20, 4, 400.f};
    shooter.ammunition = 3;
    scenario.units.back().health = 20.f;

    SUBCASE("opening hits and pairs of hits respond to a 15 percent change") {
        auto created = CreateWorld(scenario, 31);
        REQUIRE(created);
        auto &world = created.value;
        constexpr int PairCount = 128;
        std::array<int, 3> lethal_hits{}, lethal_pairs{};
        float total_damage = 0.f;
        constexpr std::array scales{.85f, 1.f, 1.15f};
        for (size_t variant = 0; variant < scales.size(); ++variant) {
            FindUnit(world, {1})->weapon.damage = 12.5f * scales[variant];
            Tick tick = 0;
            for (int pair = 0; pair < PairCount; ++pair) {
                float damage = 0.f;
                int hits = 0;
                for (; hits < 2 && tick < 1024; ++tick) {
                    world.tick = tick;
                    std::vector<BattleEvent> launches;
                    BuildCombatEvents(world, launches);
                    REQUIRE(launches.size() == 1);
                    REQUIRE(launches.front().projectile);
                    if (launches.front().hit) {
                        const float amount = launches.front().amount;
                        lethal_hits[variant] += amount >= 20.f;
                        damage += amount;
                        ++hits;
                    }
                }
                REQUIRE(hits == 2);
                lethal_pairs[variant] += damage >= 20.f;
                if (variant == 1)
                    total_damage += damage;
            }
        }
        CHECK(lethal_hits[0] < lethal_hits[1]);
        CHECK(lethal_hits[1] < lethal_hits[2]);
        CHECK(lethal_pairs[0] < lethal_pairs[1]);
        CHECK(lethal_pairs[1] < lethal_pairs[2]);
        CHECK(total_damage / (2 * PairCount) == doctest::Approx(14.f).epsilon(.05));
    }
    SUBCASE("D20 damage remains fixed") {
        shooter.d20 = D20Profile{4, 10, 10};
        scenario.units.back().d20 = D20Profile{};
        auto created = CreateWorld(scenario, 31);
        REQUIRE(created);
        std::vector<BattleEvent> launches;
        BuildCombatEvents(created.value, launches);
        REQUIRE(launches.size() == 1);
        REQUIRE(launches.front().projectile);
        CHECK(launches.front().amount == doctest::Approx(14.f));
    }
}

TEST_CASE("combat.bow_files_use_their_own_clear_lanes_beside_a_blocked_center") {
    auto scenario = test::Duel(5);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    for (auto &unit : scenario.units) {
        if (unit.regiment != RegimentId{1})
            continue;
        unit.archer = true;
        unit.ranged_weapon = RangedWeapon::Bow;
        unit.weapon.range = 30.f;
        unit.ammunition = 3;
    }
    // At x=-9.5, cover the center file's full view while leaving the outer files clear.
    scenario.obstacles.push_back({-9.6f, -.3f, -9.4f, .3f, true});
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    std::vector<BattleEvent> launches;
    BuildCombatEvents(created.value, launches);
    const auto fires = [&](UnitId id) {
        return std::ranges::any_of(launches, [&](const auto &event) {
            return event.source == id && event.projectile;
        });
    };
    CHECK(fires({1}));
    CHECK(fires({5}));
    CHECK_FALSE(fires({3}));
}

TEST_CASE("combat.loose_bow_ranks_loft_over_their_own_files_at_moderate_range") {
    auto scenario = test::Duel(4);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    auto &bows = scenario.regiments[0];
    bows.formation.columns = 2;
    bows.loose_skirmish = true;
    scenario.units.resize(5);
    for (auto &unit : scenario.units) {
        if (unit.regiment != RegimentId{1})
            continue;
        unit.archer = true;
        unit.ranged_weapon = RangedWeapon::Bow;
        unit.weapon.range = 60.f;
        unit.ammunition = 3;
    }
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    auto &target = *FindUnit(world, {5});
    target.pose.position.y = FindUnit(world, {3})->pose.position.y;
    std::vector<BattleEvent> launches;
    BuildCombatEvents(world, launches);
    CHECK(std::ranges::any_of(launches, [](const auto &event) {
        return event.source == UnitId{3} && event.target == UnitId{5} && event.projectile && event.high_arc;
    }));
}

TEST_CASE("combat.a_dragoon_uses_only_its_own_stock_and_keeps_its_blade") {
    auto scenario = test::Duel(2);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.linear_infantry = true;
    for (auto &unit : scenario.units) {
        if (unit.regiment != RegimentId{1})
            continue;
        unit.troop = UnitTroop::Mounted;
        unit.cavalry = CavalryClass::Light;
        unit.weapon = {3.f, 2.1f, 19, 4};
        unit.ranged_weapon = RangedWeapon::Musket;
        unit.ranged_attack = WeaponSpec{9.f, 45.f, 320, 8, 350.f, .45f};
        unit.ammunition = unit.id == UnitId{1} ? 1 : 8;
    }
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    auto &first = *FindUnit(world, {1});
    auto &neighbor = *FindUnit(world, {2});
    const auto launch = [&] {
        std::vector<BattleEvent> events;
        BuildCombatEvents(world, events);
        CommitCombatEvents(world, events);
        return events;
    };
    const auto fire_from = [](const auto &events, UnitId id) {
        return std::ranges::any_of(events, [&](const auto &event) {
            return event.source == id && event.projectile;
        });
    };
    CHECK(fire_from(launch(), first.id));
    CHECK(first.ammunition_remaining == 0);
    CHECK(first.ready_tick == 0);
    CHECK(first.ranged_ready_tick == 320);
    CHECK(neighbor.ammunition_remaining == 7);
    world.tick = 320;
    const auto second = launch();
    CHECK_FALSE(fire_from(second, first.id));
    CHECK(fire_from(second, neighbor.id));
    CHECK(neighbor.ammunition_remaining == 6);

    ++world.tick;
    FindUnit(world, {3})->pose.position = first.pose.position + Vec3{1.f, 0.f, 0.f};
    const auto melee = launch();
    CHECK(std::ranges::any_of(melee, [&](const auto &event) {
        return event.source == first.id && !event.projectile && event.target == UnitId{3};
    }));
    CHECK(first.ammunition_remaining == 0);
}

TEST_CASE("combat.muskets_hold_fire_when_a_friendly_regiment_spans_the_lane") {
    auto scenario = test::Duel();
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.linear_infantry = true;
    auto ally = scenario.regiments[0];
    ally.id = {3};
    ally.formation = {2, 1.2f, .25f};
    ally.pose.position = {};
    scenario.regiments.push_back(ally);
    auto &shooter = scenario.units[0];
    const auto shooter_id = shooter.id;
    shooter.ranged_weapon = RangedWeapon::Musket;
    shooter.ammunition = 12;
    const WeaponSpec musket{4.f, 80.f, 20, 4, 400.f};
    bool manual = false;
    bool moving_line = false;
    SUBCASE("primary musket") {
        shooter.archer = true;
        shooter.weapon = musket;
    }
    SUBCASE("secondary musket") {
        shooter.ranged_attack = musket;
    }
    SUBCASE("player aimed musket") {
        shooter.archer = true;
        shooter.weapon = musket;
        manual = true;
    }
    SUBCASE("without tactical targeting") {
        scenario.rules.local_melee = scenario.rules.regiment_tactics = false;
        shooter.archer = true;
        shooter.weapon = musket;
    }
    SUBCASE("across the side of a friendly column") {
        scenario.regiments.back().formation.columns = 1;
        scenario.regiments.back().pose.yaw = Pi / 2;
        shooter.archer = true;
        shooter.weapon = musket;
    }
    SUBCASE("while a friendly line is trailing its posts") {
        shooter.archer = true;
        shooter.weapon = musket;
        moving_line = true;
    }
    auto blocker = scenario.units[1];
    blocker.regiment = ally.id;
    blocker.pose = scenario.regiments.back().pose;
    blocker.id = {3};
    scenario.units.push_back(blocker);
    blocker.id = {4};
    scenario.units.push_back(blocker);
    auto created = CreateWorld(scenario, 31);
    REQUIRE(created);
    auto &world = created.value;
    if (manual) {
        auto &controlled = *FindUnit(world, shooter_id);
        controlled.control = ControlMode::PlayerControlled;
        controlled.attack_target = {2};
    }
    if (moving_line)
        for (const auto id : {UnitId{3}, UnitId{4}})
            FindUnit(world, id)->pose.position.x -= 1.f;
    const auto shot = [&] {
        std::vector<BattleEvent> launches;
        BuildCombatEvents(world, launches);
        return std::ranges::any_of(launches, [&](const auto &event) {
            return event.source == shooter_id && event.projectile;
        });
    };
    REQUIRE(FindUnit(world, {3})->pose.position.y * FindUnit(world, {4})->pose.position.y < 0.f);
    CHECK_FALSE(shot());
    FindUnit(world, {4})->alive = false;
    CHECK(shot());
    auto &lone_ally = *FindUnit(world, {3});
    lone_ally.pose.position.y = 0.f;
    lone_ally.control = ControlMode::Returning;
    CHECK_FALSE(shot());
}
