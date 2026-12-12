#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario RangedDuel(Pose shooter, Pose target) {
    auto scenario = test::Duel();
    scenario.regiments[0].pose = scenario.units[0].pose = shooter;
    scenario.regiments[1].pose = scenario.units[1].pose = target;
    scenario.units[0].archer = true;
    scenario.units[0].ranged_weapon = RangedWeapon::Bow;
    scenario.units[0].weapon.range = 20.f;
    scenario.units[0].ammunition = 3;
    return scenario;
}

bool ReleaseProjectile(World &world) {
    std::vector<BattleEvent> events;
    BuildCombatEvents(world, events);
    CommitCombatEvents(world, events);
    return std::ranges::any_of(events, [](const BattleEvent &event) {
        return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} && event.projectile;
    });
}

void InstallDaykan(Scenario &scenario) {
    constexpr MarchField field{360, 260};
    constexpr auto terrain = MarchTerrain::EasternDaykan;
    scenario.fortress = MarchFortressLayout(field, terrain);
    scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
    scenario.obstacles = MarchObstacles(terrain, field);
}
}

TEST_CASE("combat.projectile_reach_scales_all_projectile_profiles_and_stops_at_maximum") {
    auto scenario = RangedDuel({{0, 0, 0}, 0}, {{29.5f, 0, 0}, Pi});
    SUBCASE("legacy archer") { scenario.units[0].ranged_weapon = RangedWeapon::None; }
    SUBCASE("bow") {}
    SUBCASE("crossbow") { scenario.units[0].ranged_weapon = RangedWeapon::Crossbow; }
    SUBCASE("sling") { scenario.units[0].ranged_weapon = RangedWeapon::Sling; }
    SUBCASE("secondary javelin") {
        auto &shooter = scenario.units[0];
        shooter.archer = false;
        shooter.ranged_weapon = RangedWeapon::Javelin;
        shooter.ranged_attack = shooter.weapon;
        shooter.weapon = WeaponSpec{};
    }
    SUBCASE("gunpowder") { scenario.units[0].ranged_weapon = RangedWeapon::Gunpowder; }
    SUBCASE("musket") { scenario.units[0].ranged_weapon = RangedWeapon::Musket; }
    SUBCASE("arcane") { scenario.units[0].ranged_weapon = RangedWeapon::Arcane; }
    SUBCASE("catapult") { scenario.units[0].platform = BattlePlatform::Catapult; }
    SUBCASE("ballista") { scenario.units[0].platform = BattlePlatform::Ballista; }
    SUBCASE("field gun") { scenario.units[0].platform = BattlePlatform::FieldGun; }
    if (IsSiegeEngine(scenario.units[0].platform))
        scenario.units[0].ranged_weapon = RangedWeapon::None;

    auto inside = CreateWorld(scenario, 42);
    REQUIRE(inside);
    CHECK(ReleaseProjectile(inside.value));
    CHECK(inside.value.units[0].ammunition_remaining == 2);

    scenario.regiments[1].pose.position.x = scenario.units[1].pose.position.x = 30.5f;
    auto outside = CreateWorld(scenario, 42);
    REQUIRE(outside);
    CHECK_FALSE(ReleaseProjectile(outside.value));
    CHECK(outside.value.units[0].ammunition_remaining == 3);
}

TEST_CASE("combat.projectile_reach_preserves_ammunition_when_a_shot_cannot_hit") {
    auto scenario = RangedDuel({{0, 0, 0}, 0}, {{10, 0, 0}, Pi});
    SUBCASE("exact maximum range") {
        scenario.regiments[1].pose.position.x = scenario.units[1].pose.position.x = 30.f;
    }
    SUBCASE("zero projectile skill") { scenario.units[0].archer_skill = 0.f; }
    SUBCASE("d20 defense exceeds the highest possible roll") {
        scenario.units[0].d20 = D20Profile{2, 10};
        scenario.units[1].d20 = D20Profile{0, 23};
    }
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    CHECK_FALSE(ReleaseProjectile(created.value));
    CHECK(created.value.units[0].ammunition_remaining == 3);
    CHECK(created.value.units[0].ready_tick == 0);
    CHECK(created.value.attacks.empty());
}

TEST_CASE("combat.ballista hits an enemy unit independently of archer skill") {
    auto scenario = RangedDuel({{0, 0, 0}, 0}, {{10, 0, 0}, Pi});
    auto &gun = scenario.units[0];
    gun.platform = BattlePlatform::Ballista;
    gun.ranged_weapon = RangedWeapon::None;
    gun.weapon.base_accuracy = .8f;
    SUBCASE("zero archer skill") { gun.archer_skill = 0.f; }
    SUBCASE("low archer skill") { gun.archer_skill = .25f; }
    SUBCASE("full archer skill") {}

    // At tick zero the seeded roll is about .527, between the old low-skill chance and .8.
    auto created = CreateWorld(scenario, 19);
    REQUIRE(created);

    std::vector<BattleEvent> shots;
    BuildCombatEvents(created.value, shots);
    const auto shot = std::ranges::find_if(shots, [](const auto &event) {
        return event.kind == EventKind::AttackLaunched && event.source == UnitId{1} &&
            event.target == UnitId{2} && event.projectile;
    });
    REQUIRE(shot != shots.end());
    CHECK(shot->hit);
}

TEST_CASE("combat.projectile_reach_uses_daykan_wall_and_tower_bonuses_against_lower_targets") {
    Vec3 post{-50, -35, 4.8f};
    float reach = 36.f;
    SUBCASE("west curtain") {}
    SUBCASE("southwest round tower") {
        post = {-50, -65, 8.44f};
        reach = 42.f;
    }

    auto scenario = RangedDuel({post, Pi}, {{post.x - reach + .5f, post.y, 0}, 0});
    InstallDaykan(scenario);
    scenario.regiments[0].wall_detachment = true;
    auto inside = CreateWorld(scenario, 42);
    REQUIRE(inside);
    CHECK(FortressDeckMeleePath(inside.value, post, post));
    CHECK(FortressAllowsShot(inside.value, post, scenario.units[1].pose.position));
    CHECK(ReleaseProjectile(inside.value));

    scenario.regiments[1].pose.position.x = scenario.units[1].pose.position.x = post.x - reach - .5f;
    auto outside = CreateWorld(scenario, 42);
    REQUIRE(outside);
    CHECK(FortressAllowsShot(outside.value, post, scenario.units[1].pose.position));
    CHECK_FALSE(ReleaseProjectile(outside.value));
}

TEST_CASE("combat.projectile_reach_adds_only_the_difference_between_daykan_decks") {
    const Vec3 curtain{-50, -35, 4.8f}, second_curtain{-50, -30, 4.8f};
    const Vec3 tower{-50, -65, 8.44f}, second_tower{55, -65, 8.44f};
    const Vec3 ground{-59, -35, 0};
    auto scenario = RangedDuel({curtain, Pi}, {ground, 0});
    scenario.units[0].weapon.range = 36.f;
    InstallDaykan(scenario);
    scenario.regiments[0].wall_detachment = true;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &shooter = world.units[0];
    for (const Vec3 deck : {curtain, second_curtain, tower, second_tower})
        CHECK(FortressDeckMeleePath(world, deck, deck));

    CHECK(ProjectileRange(world, shooter, ground) == doctest::Approx(60.f));
    CHECK(ProjectileRange(world, shooter, second_curtain) == doctest::Approx(54.f));
    CHECK(ProjectileRange(world, shooter, tower) == doctest::Approx(54.f));
    shooter.pose.position = tower;
    CHECK(ProjectileRange(world, shooter, ground) == doctest::Approx(66.f));
    CHECK(ProjectileRange(world, shooter, curtain) == doctest::Approx(60.f));
    CHECK(ProjectileRange(world, shooter, second_tower) == doctest::Approx(54.f));
}

TEST_CASE("combat.projectile_reach_targeted_order_resumes_when_its_target_moves_inside_the_cap") {
    auto scenario = RangedDuel({{0, 0, 0}, 0}, {{30.5f, 0, 0}, Pi});
    scenario.rules.regiment_tactics = true;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &shooter = world.regiments[0];
    shooter.manual_fire_control = true;
    shooter.fire_directive = {RegimentFireMode::TargetRegiment, {2}};

    CHECK(AssessRegimentFireDirective(world, {1}) == RegimentFireStatus::OutOfRange);
    CHECK_FALSE(ReleaseProjectile(world));
    CHECK(world.units[0].ammunition_remaining == 3);
    CHECK(shooter.fire_directive.mode == RegimentFireMode::TargetRegiment);
    CHECK(shooter.fire_directive.target == RegimentId{2});

    world.regiments[1].pose.position.x = world.units[1].pose.position.x = 30.f;
    CHECK(AssessRegimentFireDirective(world, {1}) == RegimentFireStatus::ImpossibleShot);
    CHECK_FALSE(ReleaseProjectile(world));
    CHECK(world.units[0].ammunition_remaining == 3);

    world.regiments[1].pose.position.x = world.units[1].pose.position.x = 29.5f;
    CHECK(AssessRegimentFireDirective(world, {1}) == RegimentFireStatus::Ready);
    CHECK(ReleaseProjectile(world));
    CHECK(world.units[0].ammunition_remaining == 2);
}

TEST_CASE("combat.projectile_reach_conserved_round_shot_keeps_its_launch_cap") {
    auto scenario = RangedDuel({{0, 0, 0}, 0}, {{50, 0, 0}, Pi});
    scenario.units[0].platform = BattlePlatform::FieldGun;
    scenario.units[0].ranged_weapon = RangedWeapon::None;
    scenario.units[0].weapon.range = 80.f;
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    world.regiments[0].fire_discipline = FireDiscipline::Conserve;

    REQUIRE(ReleaseProjectile(world));
    REQUIRE(world.attacks.size() == 1);
    CHECK(world.attacks.front().range_m == doctest::Approx(60.f));
}

TEST_CASE("combat.projectile_reach_counts_mobile_tower_roof_but_not_its_lower_passengers") {
    const Vec3 ground{-59, -35, 0}, curtain{-50, -35, 4.8f};
    auto scenario = RangedDuel({{-80, -35, 0}, 0}, {curtain, Pi});
    InstallDaykan(scenario);
    auto created = CreateWorld(scenario, 42);
    REQUIRE(created);
    auto &world = created.value;
    auto &archer = world.units[0];
    auto &tower = world.siege_towers.emplace_back();
    tower.pose = archer.pose;
    tower.landing = curtain;
    tower.remaining_hits = SiegeTowerMaxHits;
    const float bridge = SiegeTowerBridgeElevation(*world.scenario.fortress, tower);
    archer.pose.position = tower.pose.position + Vec3{.70f, -.63f, SiegeTowerRoofM * bridge / SiegeTowerBridgeHeightM};
    tower.passengers[4] = archer.id;

    CHECK(ProjectileRange(world, archer, ground) == doctest::Approx(42.f));
    CHECK(ProjectileRange(world, archer, curtain) == doctest::Approx(36.f));
    auto &target = world.units[1];
    target.pose.position = {-50, -65, 8.44f};
    const float base = BaseProjectileRange(target);
    CHECK(ProjectileRange(world, target, archer.pose.position) == doctest::Approx(base));

    tower.passengers[4] = {};
    tower.passengers[0] = archer.id;
    archer.pose.position = tower.pose.position + Vec3{-.65f, -.48f, .95f * bridge / SiegeTowerBridgeHeightM};
    CHECK(ProjectileRange(world, archer, ground) == doctest::Approx(30.f));
}
