#include "JsonBindings.h"
#include "ReplayIo.h"
#include "TestSupport.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/PersonalContribution.h"
#include "doctest.h"

using namespace battle;

namespace {
World Skirmish(unsigned era) {
    auto scenario = test::Duel(3);
    nlohmann::json rules = scenario.rules;
    rules["hero_era"] = era;
    scenario.rules = rules.get<Rules>();
    scenario.officers = {{{1}, {1}, 2}, {{2}, {4}, 2}};
    auto created = CreateWorld(scenario, 14);
    REQUIRE(created);
    auto w = std::move(created.value);
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    w.regiments.front().morale = .5f;
    FindUnit(w, {4})->pose.position = FindUnit(w, {1})->pose.position + Vec3{1.f, 0, 0};
    return w;
}
void Strike(World &w, UnitId source = {1}, UnitId target = {4}, Tick delay = 1, bool projectile = false) {
    BattleEvent hit{{w.next_event_id}, w.tick, EventKind::AttackLaunched, source, target,
                    FindUnit(w, source)->regiment, 2.f, "attack", w.tick + delay, true, projectile};
    CommitCombatEvents(w, std::span{&hit, 1});
}
} // namespace

TEST_CASE("heroism.personally_defeating_a_commander_inspires_the_line") {
    auto w = Skirmish(1);
    Strike(w);
    REQUIRE_FALSE(FindUnit(w, {4})->alive);
    CHECK(w.regiments.front().morale > .5f);
    auto legacy = Skirmish(0);
    Strike(legacy);
    CHECK(legacy.regiments.front().morale == .5f);
    CHECK(w.next_event_id == legacy.next_event_id);
}

namespace {
using Deed = HeroicDeed;
const BattleEvent *DeedEvent(const World &w, Deed deed) {
    auto found = std::ranges::find(w.events, deed, &BattleEvent::deed);
    return found == w.events.end() ? nullptr : &*found;
}
void Advance(World &w, unsigned count = 1) {
    while (count--)
        REQUIRE(Step(w, {}, {}, FlatNavigationService{}));
}
World RoundTrip(const World &w) {
    test::TempDir dir;
    const auto path = dir.path / "hero.json";
    REQUIRE(io::SaveSnapshot(path, Capture(w)));
    auto loaded = io::LoadSnapshot(path);
    REQUIRE(loaded);
    CHECK(StateHash(loaded.value.state) == StateHash(w));
    return std::move(loaded.value.state);
}
} // namespace

TEST_CASE("heroism.deferred_kill_follows_control_at_launch_even_after_save") {
    for (bool was_player : {true, false}) {
        auto w = Skirmish(2);
        if (!was_player)
            REQUIRE(AcquireControl(w, {2}) == Status::Ok);
        Strike(w, {1}, {4}, 2, true);
        REQUIRE(w.attacks.size() == 1);
        REQUIRE(AcquireControl(w, was_player ? UnitId{2} : UnitId{1}) == Status::Ok);
        ++w.tick;
        w = RoundTrip(w);
        CommitCombatEvents(w, {});
        REQUIRE_FALSE(FindUnit(w, {4})->alive);
        const auto *event = DeedEvent(w, Deed::OfficerDefeated);
        REQUIRE(bool(event) == was_player);
        if (event) {
            CHECK(event->source == UnitId{1});
            CHECK(event->target == UnitId{4});
            CHECK(nlohmann::json(*event).get<BattleEvent>().deed == Deed::OfficerDefeated);
        }
    }
}

TEST_CASE("heroism.medieval_duel_requires_reciprocal_melee_and_credits_once") {
    for (unsigned era : {1u, 2u, 3u}) {
        for (bool fought_back : {false, true}) {
            auto w = Skirmish(era);
            if (fought_back)
                Strike(w, {4}, {1}, 4);
            Strike(w);
            const bool duel = fought_back && era != 1;
            CHECK(bool(DeedEvent(w, Deed::DuelWon)) == duel);
            CHECK(bool(DeedEvent(w, Deed::OfficerDefeated)) != duel);
            CHECK(w.regiments.front().morale == doctest::Approx(duel ? .66f : .60f));
        }
    }
}

TEST_CASE("heroism.a_rescue_needs_a_real_attack_on_another_living_commander") {
    for (bool threatened : {false, true}) {
        auto w = Skirmish(1);
        auto &ally = w.regiments.emplace_back();
        ally.team = 0;
        ally.id = {3};
        ally.pose = w.units.front().pose;
        ally.units = {{7}};
        ally.morale = .5f;
        UnitState captain = w.units.front();
        captain.id = {7};
        captain.regiment = ally.id;
        captain.control = ControlMode::FormationControlled;
        w.units.push_back(captain);
        w.officers.push_back({{3}, {7}, 2});
        if (threatened)
            Strike(w, {4}, {7}, 4);
        Strike(w);
        CHECK(bool(DeedEvent(w, Deed::CommanderSaved)) == threatened);
        CHECK((ally.hero.push_until > w.tick) == threatened);
        auto &target = *FindUnit(w, {5});
        target.pose.position = captain.pose.position + Vec3{1.f, 0.f, 0.f};
        target.health = 10.f;
        Strike(w, {7}, {5});
        CHECK(target.health == doctest::Approx(threatened ? 7.7f : 8.f));
    }
}

TEST_CASE("heroism.invalid_profiles_rejected") {
    auto s = test::Duel();
    s.rules.hero_era = HeroEra(255);
    CHECK_FALSE(CreateWorld(s, 1));
    CHECK_THROWS((nlohmann::json{{"hero_era", 257}}.get<Rules>()));
}

TEST_CASE("heroism.magic_harvest_matches_actual_income") {
    auto scenario = test::Duel(3);
    scenario.rules.hero_era = HeroEra::Magic;
    scenario.rules.reference_grave_mana = true;
    scenario.officers.push_back({{1}, {1}, 1});
    scenario.officers.front().magic_school = MagicSchool::Grave;
    auto created = CreateWorld(scenario, 1);
    REQUIRE(created);
    auto &w = created.value;
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    w.attacks.push_back({{w.next_event_id++}, {2}, {4}, 1, 5.f, true, 50.f, true});
    Advance(w);
    REQUIRE(DeedEvent(w, Deed::SoulHarvest));
    CHECK(DeedEvent(w, Deed::SoulHarvest)->amount == 1.f);
    CHECK(FindUnit(w, {1})->magic_mana_adjustment == 1);
}

TEST_CASE("heroism.magic_troll_and_dragon_disrupt_nearby_foot_only") {
    for (bool dragon : {false, true}) {
        auto scenario = test::Duel(4);
        scenario.rules.hero_era = HeroEra::Magic;
        scenario.units.erase(scenario.units.begin() + 1, scenario.units.begin() + 4);
        auto &r = scenario.regiments.front();
        r.flight_capable = dragon;
        r.autonomous_single_figure = true;
        auto &monster = scenario.units.front();
        monster.monster_kind = dragon ? MonsterKind::Dragon : MonsterKind::Troll;
        monster.dragon_body_wound_limit = dragon ? 4 : 0;
        monster.health = 60;
        monster.d20.emplace(6, 14, 15);
        monster.weapon.range = 4;
        auto created = CreateWorld(scenario, 1);
        REQUIRE(created);
        auto &w = created.value;
        REQUIRE(AcquireControl(w, {1}) == Status::Ok);
        for (auto id : {5u, 6u})
            FindUnit(w, {id})->pose.position = w.units.front().pose.position + Vec3{2.f, float(id - 5), 0.f};
        FindUnit(w, {5})->health = 15.f;
        const auto start = FindUnit(w, {6})->pose.position;
        if (dragon) {
            w.regiments.front().pose.position.z = w.units.front().pose.position.z = .1f;
            Advance(w);
        } else {
            Strike(w, {1}, {5});
            CHECK(Distance(start, FindUnit(w, {6})->pose.position) > .3f);
        }
        REQUIRE(DeedEvent(w, dragon ? Deed::DragonLanding : Deed::TrollBlow));
        CHECK(FindUnit(w, {6})->personal_combat.stagger_until > w.tick);
        CHECK_FALSE(FindUnit(w, {7})->personal_combat.stagger_until);
        CHECK(std::ranges::any_of(w.events, [](const BattleEvent &e) {
            return e.kind == EventKind::PersonalCombat && e.personal_result == PersonalCombatResult::Stagger &&
                !e.id && e.source == UnitId{1} && e.target == UnitId{6};
        }));
    }
}

namespace {
World Lines(HeroEra era) {
    auto scenario = test::Duel(4);
    scenario.rules.hero_era = era;
    scenario.rules.local_player_signals = true;
    scenario.rules.regiment_tactics = true;
    scenario.officers.push_back({{1}, {1}, 2, .8f, .8f, .8f, 20.f});
    auto &first = scenario.regiments.front();
    first.formation.spacing_m = .9f;
    auto other = first;
    other.id = {3};
    other.pose.position.y += 6.f;
    scenario.regiments.push_back(other);
    for (unsigned i = 0; i < 4; ++i) {
        auto unit = scenario.units[i];
        unit.id = {9 + i};
        unit.regiment = other.id;
        unit.pose = other.pose;
        if (era == HeroEra::Renaissance) {
            scenario.units[i].pikeman = true;
            unit.ranged_weapon = RangedWeapon::Musket;
            unit.archer = true;
            unit.weapon.range = 30.f;
        }
        if (era == HeroEra::Magic)
            unit.orc = true;
        scenario.units.push_back(unit);
    }
    if (era == HeroEra::Magic)
        scenario.units.front().orc_chief = true;
    auto made = CreateWorld(scenario, 104);
    REQUIRE(made);
    auto w = std::move(made.value);
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    for (auto &u : w.units)
        u.ready_tick = 500;
    return w;
}
void GiveOrder(World &w, OfficerOrderAction action) {
    CommandEnvelope packet{w.tick, w.tick + 1,
        {.kind = CommandKind::OfficerOrder, .regiment = {1}, .unit = {1}, .officer_order = action}};
    REQUIRE(Step(w, std::span{&packet, 1}, {}, FlatNavigationService{}));
    REQUIRE(std::ranges::count(w.events, EventKind::OfficerOrder, &BattleEvent::kind) == 1);
}
} // namespace

TEST_CASE("heroism.two_close_lines_and_pike_support_require_holding") {
    for (HeroEra era : {HeroEra::Ancient, HeroEra::Renaissance}) {
        auto w = Lines(era);
        GiveOrder(w, OfficerOrderAction::HoldFormation);
        CHECK_FALSE(w.regiments.front().hero.push_until);
        Advance(w, 19);
        REQUIRE(DeedEvent(w, era == HeroEra::Ancient ? Deed::ShieldLine : Deed::PikeAndShot));
        CHECK(w.regiments.front().hero.push_until > w.tick);
        CHECK(w.regiments.back().hero.push_until > w.tick);
        auto copy = RoundTrip(w);
        Advance(copy, 85);
        CHECK(copy.regiments.front().hero.push_until <= copy.tick);
        CHECK_FALSE(DeedEvent(copy, Deed::ShieldLine));
    }
}

TEST_CASE("heroism.fresh_reserves_and_chief_need_real_ordered_movement") {
    for (HeroEra era : {HeroEra::Napoleonic, HeroEra::Magic}) {
        auto w = Lines(era);
        w.regiments.back().last_damage_tick = 1;
        const auto from = w.regiments.front().pose.position;
        GiveOrder(w, OfficerOrderAction::Advance);
        for (int i = 0; i < 10 && !w.regiments.back().hero.march_until; ++i)
            Advance(w);
        CHECK(Distance(from, w.regiments.front().pose.position) > 0.f);
        CHECK(w.regiments.back().hero.march_until > w.tick);
        CHECK(DeedEvent(w, era == HeroEra::Magic ? Deed::OrcCharge : Deed::ReserveCommitted));
    }
}

TEST_CASE("heroism.mounted_impact_needs_an_actual_hit") {
    for (bool hit : {false, true}) {
        auto w = Skirmish(2);
        w.units.front().troop = UnitTroop::Mounted;
        BattleEvent event{{w.next_event_id}, w.tick, EventKind::AttackLaunched, {1}, {4}, {1}, 2.f,
                          "cavalry impact", 1, hit};
        CommitCombatEvents(w, std::span{&event, 1});
        CHECK(bool(DeedEvent(w, Deed::MountedCharge)) == hit);
        CHECK((w.regiments.front().hero.push_until > w.tick) == hit);
    }
}

TEST_CASE("heroism.independent_chief_leads_orcs_by_example") {
    auto scenario = test::Duel(3);
    scenario.rules.hero_era = HeroEra::Magic;
    scenario.units[0].regiment = {};
    scenario.units[0].orc_chief = true;
    scenario.units[1].orc = true;
    scenario.officers.push_back({{1}, {1}, 1, .9f, .9f, .9f, 18.f});
    auto made = CreateWorld(scenario, 18);
    REQUIRE(made);
    auto &w = made.value;
    REQUIRE(AcquireControl(w, {1}) == Status::Ok);
    FindUnit(w, {4})->pose.position = w.units.front().pose.position + Vec3{1.f, 0.f, 0.f};
    Strike(w);
    REQUIRE(DeedEvent(w, Deed::OrcCharge));
    CHECK(w.regiments.front().hero.push_until > w.tick);
}

TEST_CASE("heroism.reporting_independent_and_corrupt_state_rejected") {
    auto w = Lines(HeroEra::Ancient);
    GiveOrder(w, OfficerOrderAction::HoldFormation);
    Advance(w, 18);
    auto reported = RoundTrip(w);
    PersonalContribution contribution;
    REQUIRE(StepWithPersonalContribution(reported, {}, {}, FlatNavigationService{}, contribution));
    Advance(w);
    REQUIRE(DeedEvent(w, Deed::ShieldLine));
    CHECK(StateHash(w) == StateHash(reported));
    CHECK(DeedEvent(reported, Deed::ShieldLine));
    reported.regiments.front().hero.push_until = 100000;
    CHECK(StateHash(w) != StateHash(reported));
    CHECK_FALSE(Restore(Capture(reported)));
}

TEST_CASE("heroism.touching_flanks_support_despite_wide_centres") {
    auto w = Lines(HeroEra::Ancient);
    auto &other = w.regiments.back();
    other.pose.position.y += 7.f;
    other.formation.columns = 4;
    for (auto id : other.units)
        FindUnit(w, id)->pose.position.y += 7.f;
    GiveOrder(w, OfficerOrderAction::HoldFormation);
    Advance(w, 19);
    CAPTURE(w.units.front().pose.position.y);
    CAPTURE(other.pose.position.y);
    CAPTURE(other.formation.spacing_m);
    CHECK(DeedEvent(w, Deed::ShieldLine));
}

TEST_CASE("heroism.support_measures_the_gap_between_both_formation_edges") {
    for (const bool officer_between : {false, true}) {
        auto w = Lines(HeroEra::Ancient);
        auto &other = w.regiments.back();
        // Widths are 3.3 m. The two gaps are 11.7 m and 14.7 m.
        const float delta = officer_between ? 12.f : 9.f;
        other.pose.position.y += delta;
        for (auto id : other.units)
            FindUnit(w, id)->pose.position.y += delta;
        if (officer_between)
            REQUIRE(SetExternalPose(w, {1}, {{-10.f, 8.f, 0.f}, 0.f}, w.tick) == Status::Ok);
        GiveOrder(w, OfficerOrderAction::HoldFormation);
        Advance(w, 19);
        CHECK(bool(DeedEvent(w, Deed::ShieldLine)) == !officer_between);
    }
}
