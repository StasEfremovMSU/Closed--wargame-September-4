#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "doctest.h"

using namespace battle;

namespace {
Scenario MountedShockScenario(BattlePlatform platform, FormationShape defense = FormationShape::Rectangle,
                              bool spears = false, bool wall = false) {
    auto scenario = test::Duel(6);
    scenario.rules.local_melee = scenario.rules.regiment_tactics = true;
    scenario.rules.adaptive_battle = scenario.rules.sustained_melee = true;
    scenario.regiments.front().pose.position = {-14.f, 0.f, 0.f};
    scenario.regiments.front().speed = 5.f;
    scenario.regiments.front().formation = {1, 2.4f, IsElephant(platform) ? 1.f : .32f};
    auto &defending = scenario.regiments.back();
    defending.pose.position = {1.25f, 0.f, 0.f};
    defending.formation = {spears ? 2u : 1u, .54f, .25f, defense};
    std::erase_if(scenario.units, [](const auto &unit) { return unit.id.value > 1 && unit.id.value < 7; });
    for (auto &unit : scenario.units) {
        unit.pose = scenario.regiments[unit.regiment.value - 1].pose;
        unit.health = 100.f;
        unit.weapon = {0.f, 1.2f, 24, 1};
        if (unit.id == UnitId{1}) {
            unit.platform = platform;
            unit.troop = IsElephant(platform) ? UnitTroop::Infantry : UnitTroop::Mounted;
            unit.cavalry = IsElephant(platform) ? CavalryClass::None : CavalryClass::Heavy;
            unit.speed = 6.f;
            unit.weapon = {12.f, IsElephant(platform) ? 1.25f : 1.55f, 24, 1};
        } else if (spears) {
            unit.troop = UnitTroop::Spearman;
            unit.weapon.range = 2.8f;
        }
    }
    if (wall)
        scenario.obstacles.push_back({2.95f, -2.f, 3.15f, 2.f, true, TerrainFeature::StoneWall});
    return scenario;
}

struct ChargeOutcome {
    float damage{}, advance{}, morale{}, cohesion{};
    bool disordered{}, rider_alive{};
    float clearance{};
    std::vector<float> pushed;
};

ChargeOutcome RunMountedShock(Scenario scenario, bool brace = false, bool stop = false) {
    auto created = CreateWorld(scenario, 7);
    REQUIRE(created);
    auto &world = created.value;
    Order order;
    order.type = OrderType::MeleeAssault;
    order.recipient = {1};
    order.target_regiment = {2};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    order.type = brace ? OrderType::Brace : OrderType::HoldLine;
    order.recipient = {2};
    order.target_regiment = {};
    REQUIRE(SubmitOrder(world, order) == Status::Ok);
    const FlatNavigationService nav;
    for (int tick = 0; tick < 140; ++tick) {
        std::vector<Pose> before;
        for (const auto &unit : world.units)
            before.push_back(unit.pose);
        if (stop && world.regiments.front().charge_runup_m >= 6.f) {
            order.type = OrderType::HoldLine;
            order.recipient = {1};
            REQUIRE(SubmitOrder(world, order) == Status::Ok);
            stop = false;
        }
        REQUIRE(Step(world, {}, {}, nav));
        for (const auto &event : world.events) {
            if (event.kind != EventKind::CavalryImpact || event.source != UnitId{1})
                continue;
            const auto &defenders = world.regiments.back();
            ChargeOutcome result{event.amount, world.units.front().pose.position.x - before.front().position.x,
                                 defenders.morale, defenders.cohesion, defenders.disordered,
                                 world.units.front().alive, 100.f};
            for (size_t i = 1; i < world.units.size(); ++i) {
                result.pushed.push_back(world.units[i].pose.position.x - before[i].position.x);
                for (size_t j = 0; j < i; ++j) {
                    if (!world.units[i].alive || !world.units[j].alive)
                        continue;
                    const float first_radius = j == 0 ? scenario.regiments.front().formation.body_radius_m : .25f;
                    result.clearance = std::min(result.clearance,
                        Distance(world.units[i].pose.position, world.units[j].pose.position) - first_radius - .25f);
                }
            }
            return result;
        }
    }
    return {};
}
} // namespace

TEST_CASE("combat.mounted_shock_elephants_drive_through_several_living_ranks") {
    for (const auto platform : {BattlePlatform::IndianElephant, BattlePlatform::AfricanElephant}) {
        CAPTURE(int(platform));
        const auto impact = RunMountedShock(MountedShockScenario(platform));
        REQUIRE(impact.damage > 0.f);
        CAPTURE(impact.damage);
        CAPTURE(impact.advance);
        CAPTURE(impact.morale);
        CAPTURE(impact.cohesion);
        CHECK(impact.advance >= .65f);
        CHECK(impact.damage >= 32.f);
        CHECK(std::ranges::count_if(impact.pushed, [](float distance) { return distance > .25f; }) >= 3);
        CHECK(std::ranges::all_of(impact.pushed, [](float distance) { return distance <= 1.9f; }));
        CHECK(impact.morale <= .75f);
        CHECK(impact.disordered);
        CHECK(impact.clearance >= -.001f);
    }
}

TEST_CASE("combat.mounted_shock_formed_cavalry_punishes_open_foot_but_not_steady_counters") {
    const auto open = RunMountedShock(MountedShockScenario(BattlePlatform::None, FormationShape::OpenOrder));
    const auto formed = RunMountedShock(MountedShockScenario(BattlePlatform::None));
    const auto spear = RunMountedShock(MountedShockScenario(BattlePlatform::None, FormationShape::Rectangle, true), true);
    const auto square = RunMountedShock(MountedShockScenario(BattlePlatform::None, FormationShape::Square));
    REQUIRE(open.damage > 0.f);
    REQUIRE(formed.damage > 0.f);
    REQUIRE(spear.damage > 0.f);
    REQUIRE(square.damage > 0.f);
    CAPTURE(open.damage);
    CAPTURE(formed.damage);
    CAPTURE(spear.damage);
    CAPTURE(square.damage);
    CHECK(open.damage >= 45.f);
    CHECK(open.damage >= 1.2f * formed.damage);
    CHECK(open.morale < .7f);
    CHECK_FALSE(spear.rider_alive);
    CHECK(spear.damage < open.damage * .25f);
    CHECK(square.damage < open.damage * .35f);
}

TEST_CASE("combat.mounted_shock_breakthrough_respects_obstacles_and_a_halt") {
    for (const auto platform : {BattlePlatform::IndianElephant, BattlePlatform::AfricanElephant}) {
        CAPTURE(int(platform));
        const auto walled = RunMountedShock(MountedShockScenario(platform, FormationShape::Rectangle, false, true));
        const auto open = RunMountedShock(MountedShockScenario(platform));
        const auto halted = RunMountedShock(MountedShockScenario(platform), false, true);
        REQUIRE(walled.damage > 0.f);
        REQUIRE(walled.pushed.size() == 6);
        CHECK(walled.pushed.back() <= .101f);
        CHECK(walled.advance + .1f < open.advance);
        CHECK(walled.clearance >= -.001f);
        CHECK(halted.damage == 0.f);
    }
}

TEST_CASE("combat.mounted_shock_damage_tracks_forward_speed_at_contact") {
    auto fast = MountedShockScenario(BattlePlatform::None, FormationShape::OpenOrder);
    auto slow = fast;
    slow.regiments.front().speed = 2.5f;
    slow.units.front().speed = 3.f;
    const auto full_speed = RunMountedShock(fast);
    const auto half_speed = RunMountedShock(slow);
    REQUIRE(half_speed.damage > 0.f);
    REQUIRE(full_speed.advance > half_speed.advance + .05f);
    CAPTURE(full_speed.damage);
    CAPTURE(half_speed.damage);
    CHECK(full_speed.damage > half_speed.damage * 1.15f);
}

TEST_CASE("combat.mounted_shock_delayed_impact_preserves_the_speed_of_the_charge") {
    for (const auto platform : {BattlePlatform::None, BattlePlatform::IndianElephant, BattlePlatform::AfricanElephant}) {
        CAPTURE(int(platform));
        auto fast = MountedShockScenario(platform, FormationShape::OpenOrder);
        fast.units.front().weapon.windup_ticks = 5;
        auto slow = fast;
        slow.regiments.front().speed = 2.5f;
        slow.units.front().speed = 3.f;
        const auto full_speed = RunMountedShock(fast);
        const auto half_speed = RunMountedShock(slow);
        REQUIRE(half_speed.damage > 0.f);
        CAPTURE(full_speed.damage);
        CAPTURE(half_speed.damage);
        CHECK(full_speed.damage > half_speed.damage * 1.15f);
    }
}

TEST_CASE("combat.mounted_shock_zero_speed_battle_cannot_spend_an_elephant_runup") {
    auto scenario = MountedShockScenario(BattlePlatform::IndianElephant);
    scenario.regiments.front().pose.position.x = -1.38f;
    scenario.units.front().pose = scenario.regiments.front().pose;
    for (auto &regiment : scenario.regiments)
        regiment.speed = 0.f;
    for (auto &unit : scenario.units)
        unit.speed = 0.f;
    auto created = CreateWorld(scenario, 7);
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
    auto &elephants = world.regiments.front();
    elephants.cavalry_phase = CavalryPhase::Approach;
    elephants.cavalry_target = {2};
    elephants.charge_runup_m = 8.f;
    const FlatNavigationService nav;
    REQUIRE(Step(world, {}, {}, nav));
    CHECK(std::ranges::any_of(world.events, [](const auto &event) {
        return event.kind == EventKind::Hit && event.source == UnitId{1};
    }));
    CHECK(std::ranges::none_of(world.events, [](const auto &event) {
        return event.kind == EventKind::CavalryImpact;
    }));
}

TEST_CASE("heroism.possessed_rider_leads_real_regiment_charge") {
    auto scenario = MountedShockScenario(BattlePlatform::None);
    scenario.rules.hero_era = HeroEra::HighMedieval;
    scenario.officers.push_back({{1}, {1}, 2, .9f, .9f, .9f, 18.f});
    auto made = CreateWorld(scenario, 7);
    REQUIRE(made);
    auto &w = made.value;
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    Order charge;
    charge.type = OrderType::MeleeAssault;
    charge.recipient = {1};
    charge.target_regiment = {2};
    REQUIRE(SubmitOrder(w, charge) == Status::Ok);
    REQUIRE(ApplyControlCommand(w, {.kind = CommandKind::MoveControlledUnit, .unit = {1},
                                    .velocity = {6.f, 0.f, 0.f}}) == Status::Ok);
    REQUIRE(ApplyControlCommand(w, {.kind = CommandKind::AttackControlledUnit, .unit = {1},
                                    .target = {7}}) == Status::Ok);
    for (unsigned i = 0; i < 80; ++i) {
        REQUIRE(Step(w, {}, {}, FlatNavigationService{}));
        if (std::ranges::count(w.events, HeroicDeed::MountedCharge, &BattleEvent::deed)) {
            CHECK(w.regiments.front().hero.push_until > w.tick);
            return;
        }
    }
    CAPTURE(w.units.front().pose.position.x);
    CAPTURE(w.regiments.front().charge_runup_m);
    FAIL("no personal charge despite a mounted approach");
}
