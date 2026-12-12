#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/MarchMission.h"
#include "doctest.h"

using namespace battle;

namespace {
constexpr unsigned Samples = 512;

Scenario MarksmanDuel(RangedWeapon weapon, float distance = 30.f) {
    auto scenario = test::Duel();
    scenario.regiments[0].pose = scenario.units[0].pose = {{0, 0, 0}, 0};
    scenario.regiments[1].pose = scenario.units[1].pose = {{distance, 0, 0}, Pi};
    auto &shooter = scenario.units[0];
    shooter.archer = true;
    shooter.ranged_weapon = weapon;
    shooter.ammunition = 3;
    shooter.weapon = {8.f, 30.f, 20, 1, 50.f, .8f};
    scenario.units[1].health = 100.f;
    return scenario;
}

struct ShotSample {
    unsigned launches{}, arcs{}, damaging_hits{};
    float damage{};
};

ShotSample SampleShots(const Scenario &scenario, UnitId shooter_id = {1},
                       bool controlled = false, bool mixed_ranks = false) {
    ShotSample result;
    const auto target_id = scenario.units.back().id;
    for (unsigned seed = 0; seed < Samples; ++seed) {
        auto created = CreateWorld(scenario, seed);
        INFO((created.diagnostics.empty() ? "" : created.diagnostics.front().message));
        REQUIRE(created);
        auto &world = created.value;
        auto &shooter = *FindUnit(world, shooter_id);
        auto &target = *FindUnit(world, target_id);
        if (mixed_ranks)
            world.regiments.front().rank_layout = RankPriority::MeleeFront;
        if (controlled) {
            shooter.control = ControlMode::PlayerControlled;
            shooter.attack_target = target.id;
            world.controlled = shooter.id;
        }
        std::vector<BattleEvent> launches;
        BuildCombatEvents(world, launches);
        const auto shot = std::ranges::find_if(launches, [&](const auto &event) {
            return event.source == shooter_id && event.projectile;
        });
        if (shot == launches.end())
            continue;
        ++result.launches;
        result.arcs += shot->high_arc;
        CommitCombatEvents(world, std::span(&*shot, 1));
        CHECK(shooter.ammunition_remaining + 1 == shooter.ammunition);
        world.tick = shot->due_tick;
        CommitCombatEvents(world, {});
        const float damage = scenario.units.back().health - target.health;
        result.damaging_hits += damage > 0;
        result.damage += damage;
    }
    return result;
}
}

TEST_CASE("combat.marksman_budget_at_two_thirds_range") {
    struct Fixture {
        const char *name;
        RangedWeapon weapon;
        unsigned minimum_hits;
    };
    const Fixture fixtures[]{
        {"legacy archer", RangedWeapon::None, 185},
        {"D20 fantasy archer", RangedWeapon::Bow, 105},
        {"medieval crossbow", RangedWeapon::Crossbow, 195},
        {"ancient sling", RangedWeapon::Sling, 175},
        {"ancient secondary javelin", RangedWeapon::Javelin, 160},
        {"gunpowder infantry", RangedWeapon::Gunpowder, 175},
        {"mounted musket", RangedWeapon::Musket, 170},
    };
    for (const auto &fixture : fixtures) {
        auto scenario = MarksmanDuel(fixture.weapon);
        auto &shooter = scenario.units[0];
        auto &target = scenario.units[1];
        if (fixture.weapon == RangedWeapon::Bow) {
            shooter.d20 = D20Profile{2, 10};
            target.d20 = D20Profile{0, 12};
        }
        if (fixture.weapon == RangedWeapon::Javelin || fixture.weapon == RangedWeapon::Musket) {
            shooter.archer = false;
            shooter.ranged_attack = shooter.weapon;
            shooter.weapon = WeaponSpec{};
        }
        if (fixture.weapon == RangedWeapon::Musket) {
            shooter.troop = UnitTroop::Mounted;
            shooter.cavalry = CavalryClass::Light;
            scenario.rules.regiment_tactics = true;
        }
        const auto result = SampleShots(scenario, {1}, fixture.weapon == RangedWeapon::None);
        MESSAGE(std::string(fixture.name), " launches=", result.launches,
                " hits=", result.damaging_hits, " damage=", result.damage);
        CHECK(result.launches == Samples);
        CHECK(result.damaging_hits >= fixture.minimum_hits);
        CHECK(result.damaging_hits < Samples / 2);
    }
}

TEST_CASE("combat.marksman_mixed_formation_and_wall_volley") {
    auto scenario = MarksmanDuel(RangedWeapon::Bow);
    unsigned minimum_hits = 136;
    unsigned expected_arcs = Samples;
    bool mixed_ranks = true;
    SUBCASE("bows loft from the rear of a mixed formation") {
        scenario.rules.regiment_tactics = scenario.rules.local_melee = scenario.rules.mixed_rank_tactics = true;
        scenario.regiments[0].formation.columns = 1;
        auto lead = scenario.units.front();
        lead.archer = false;
        lead.ranged_weapon = RangedWeapon::None;
        lead.ammunition = 0;
        lead.weapon = WeaponSpec{};
        scenario.units[0].id = {3};
        scenario.units.insert(scenario.units.begin(), lead);
    }
    SUBCASE("bows shoot from a Daykan wall post") {
        constexpr MarchField field{360, 260};
        constexpr auto terrain = MarchTerrain::EasternDaykan;
        scenario.fortress = MarchFortressLayout(field, terrain);
        scenario.siege_segments = MarchFortressSegments(*scenario.fortress);
        scenario.obstacles = MarchObstacles(terrain, field);
        scenario.regiments[0].wall_detachment = true;
        scenario.regiments[0].pose = scenario.units[0].pose = {{-50, -35, 4.8f}, Pi};
        scenario.regiments[1].pose = scenario.units[1].pose = {{-84, -35, 0}, 0};
        minimum_hits = 207;
        expected_arcs = 0;
        mixed_ranks = false;
    }
    const auto result = SampleShots(scenario, {mixed_ranks ? 3u : 1u}, false, mixed_ranks);
    const std::string mode = mixed_ranks ? "mixed-rank loft" : "wall bow";
    MESSAGE(mode, " launches=", result.launches, " arcs=", result.arcs,
            " hits=", result.damaging_hits, " damage=", result.damage);
    CHECK(result.launches == Samples);
    CHECK(result.arcs == expected_arcs);
    CHECK(result.damaging_hits >= minimum_hits);
    CHECK(result.damaging_hits < Samples * 3 / 5);
}

TEST_CASE("combat.marksman_crossbow_remains_effective_against_medium_armour") {
    auto scenario = MarksmanDuel(RangedWeapon::Crossbow, 20.f);
    scenario.units.back().armour = 8.f;
    const auto medium = SampleShots(scenario);
    MESSAGE("crossbow vs medium armour hits=", medium.damaging_hits, " damage=", medium.damage);
    CHECK(medium.damaging_hits > Samples / 3);
    CHECK(medium.damage > 100.f);
    scenario.units.back().armour = 20.f;
    CHECK(SampleShots(scenario).damage == 0.f);
}

TEST_CASE("combat.marksman_fantasy_archers_threaten_spears_at_close_range") {
    auto scenario = MarksmanDuel(RangedWeapon::Bow, 6.f);
    scenario.rules.regiment_tactics = scenario.rules.local_melee = true;
    auto &orc = scenario.units.front();
    auto &spear = scenario.units.back();
    // Orc archers and undead spears from the magical-medieval era module.
    orc.weapon = {3.4f, 18.f, 24, 4, 28.f, .77f};
    orc.health = 18.f;
    orc.armour = .13f;
    orc.d20 = D20Profile{3, 11};
    orc.ammunition = 10;
    spear.weapon = {3.15f, 2.67f, 22, 4, 20.f, .77f};
    spear.troop = UnitTroop::Spearman;
    spear.health = 23.f;
    spear.armour = .46f;
    spear.d20 = D20Profile{3, 13};

    const auto one_shot = SampleShots(scenario);
    REQUIRE(one_shot.damaging_hits > 0);
    const float per_hit = one_shot.damage / float(one_shot.damaging_hits);
    const auto hits_to_kill = int(std::ceil(spear.health / per_hit));
    MESSAGE("orc archers vs undead spears at 6 m launches=", one_shot.launches,
            " hits=", one_shot.damaging_hits, " damage=", one_shot.damage,
            " HP per hit=", per_hit, " damaging hits to kill=", hits_to_kill);
    CHECK(one_shot.launches == Samples);
    CHECK(one_shot.damaging_hits < Samples / 2);
    CHECK(hits_to_kill >= 4);
    CHECK(hits_to_kill <= 5);
}
