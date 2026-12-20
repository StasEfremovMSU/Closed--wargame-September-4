#include "battle/World.h"
#include "Fortress.h"
#include "battle/Formation.h"
#include "battle/FortressSiege.h"
#include "battle/FortressEquipment.h"
#include "battle/MagicCircle.h"
#include "battle/MarchMission.h"
#include <map>
#include <set>
namespace battle {
namespace {
bool ValidWeapon(const WeaponSpec &weapon) {
    return std::isfinite(weapon.range) && weapon.range > 0 &&
           std::isfinite(weapon.damage) && weapon.damage >= 0 &&
           weapon.base_accuracy >= 0 && weapon.base_accuracy <= 1 &&
           std::isfinite(weapon.projectile_speed_mps) && weapon.projectile_speed_mps > 0 &&
           weapon.cooldown_ticks != 0;
}
bool ValidObstacle(const Obstacle &obstacle) {
    return std::isfinite(obstacle.min_x) && std::isfinite(obstacle.min_y) &&
        std::isfinite(obstacle.max_x) && std::isfinite(obstacle.max_y) &&
        obstacle.min_x < obstacle.max_x && obstacle.min_y < obstacle.max_y &&
        obstacle.feature <= TerrainFeature::RedoubtFrontBank;
}
} // namespace

Result<Scenario> ValidateScenario(Scenario s) {
    auto bad = [&](std::string message) {
        return Result<Scenario>{Status::InvalidInput, {}, {{"scenario", 0, std::move(message)}}};
    };
    if (s.rules.hero_era > HeroEra::Magic)
        return bad("invalid hero era");
    if (s.schema_version != 1)
        return bad("unsupported scenario version");
    if (s.rules.magic_cycle_seconds == 0 || s.rules.magic_cycle_seconds > 3600)
        return bad("invalid magic cycle duration");
    if (s.hill && !ValidHill(*s.hill))
        return bad("invalid terrain hill");
    if (s.field_bounds && (!std::isfinite(s.field_bounds->half_width_m) || s.field_bounds->half_width_m <= 0.f ||
                           !std::isfinite(s.field_bounds->half_height_m) || s.field_bounds->half_height_m <= 0.f))
        return bad("invalid battlefield bounds");
    if (s.objective && (!Finite(s.objective->center) || !std::isfinite(s.objective->radius_m) ||
                        s.objective->radius_m <= 0 || s.objective->defending_team < -1))
        return bad("invalid scenario objective");
    if (const auto &fort = s.fortress; fort &&
        (!Finite(fort->center) || !std::isfinite(fort->half_width) || !std::isfinite(fort->half_height) ||
         !std::isfinite(fort->wall_half_thickness) || !std::isfinite(fort->walk_height) ||
         fort->half_width <= fort->wall_half_thickness || fort->half_height <= fort->wall_half_thickness ||
         fort->wall_half_thickness <= 0.f || fort->walk_height <= 0.f ||
         !std::isfinite(fort->gate_y_offset) || (fort->gate_y_offset != 0.f &&
            std::abs(fort->gate_y_offset) + 6.25f * (fort->wall_half_thickness / .8f) >= fort->half_height) ||
         fort->defending_team < 0 || fort->defending_team > 1 ||
         !std::ranges::all_of(fort->ladder_feet, [](Vec3 p) { return Finite(p); }) ||
         !std::ranges::all_of(fort->ladder_tops, [](Vec3 p) { return Finite(p); })))
        return bad("invalid fortress layout");
    if (s.fortress) {
        const auto &fort = *s.fortress;
        const auto valid_staging = [&](Vec3 start) {
            const auto offset = start - fort.center;
            return Finite(start) && offset.z == 0.f &&
                (std::abs(offset.x) > fort.half_width + fort.wall_half_thickness ||
                 std::abs(offset.y) > fort.half_height + fort.wall_half_thickness) &&
                (!s.field_bounds || (std::abs(start.x) < s.field_bounds->half_width_m &&
                                     std::abs(start.y) < s.field_bounds->half_height_m));
        };
        if ((fort.additional_attack_ladder && !valid_staging(*fort.additional_attack_ladder)) ||
            !std::ranges::all_of(fort.extra_attack_ladders, valid_staging))
            return bad("invalid exterior ladder staging position");
    }
    if ((!s.fortress && !s.siege_segments.empty()) || s.siege_segments.size() > 256)
        return bad("invalid siege segment layout");
    const bool palaepaphos_court = s.fortress && ActivePalaepaphosCourt(*s.fortress, s.obstacles).has_value() &&
        std::ranges::find(s.siege_segments, SiegeSegmentKind::OuterGate, &SiegeSegmentSpec::kind) != s.siege_segments.end();
    unsigned gates = 0;
    for (size_t i = 0; i < s.siege_segments.size(); ++i) {
        const auto &segment = s.siege_segments[i];
        if (segment.kind > SiegeSegmentKind::OuterGate || !ValidObstacle(segment.bounds) ||
            (segment.kind == SiegeSegmentKind::OuterGate && (!s.fortress ||
                (!s.fortress->castle_town && !palaepaphos_court))) ||
            segment.bounds.feature != TerrainFeature::Barrier || segment.bounds.blocks_projectiles ||
            std::ranges::count(s.obstacles, segment.bounds) > 1 ||
            (segment.kind == SiegeSegmentKind::Gate && ++gates > 1) ||
            std::ranges::any_of(std::span(s.siege_segments).first(i), [&](const auto &other) {
                return other.bounds == segment.bounds;
            }))
            return bad("invalid or duplicate siege segment");
    }
    std::set<uint64_t> regs, units, offs, off_units, classified_cavalry_regiments;
    std::set<RegimentId> loose_regiments, solitary_flyers, solitary_regiments;
    std::map<RegimentId, float> wall_elevations;
    std::map<RegimentId, FormationShape> shaped_regiments;
    for (const auto &r : s.regiments) {
        if (!r.id || !regs.insert(r.id.value).second || !Finite(r.pose) || !Finite(r.rally_point) ||
            r.formation.columns == 0 || !std::isfinite(r.formation.spacing_m) ||
            r.formation.spacing_m <= 0 || !std::isfinite(r.formation.body_radius_m) ||
            r.formation.body_radius_m <= 0 || r.formation.shape > FormationShape::Avalanche ||
            !ValidSlotStagger(r.formation.slot_stagger) ||
            !std::isfinite(r.speed) || r.speed < 0 ||
            !std::isfinite(r.turn_rate) || r.turn_rate <= 0)
            return bad("invalid or duplicate regiment");
        if (r.deployment_ticks > 1200 || !(r.initial_fatigue >= 0.f && r.initial_fatigue <= 1.f))
            return bad("regiment deployment exceeds 60 seconds or fatigue is outside [0,1]");
        if (!(r.initial_morale >= 0.f && r.initial_morale <= 1.f))
            return bad("regiment initial morale must be in [0,1]");
        if (r.disallow_testudo && (r.formation.shape == FormationShape::Testudo || r.siege_testudo))
            return bad("a regiment without testudo training cannot deploy in testudo");
        if (r.flight_capable && r.wall_detachment)
            return bad("a wall detachment cannot fly");
        if (r.flight_capable && r.autonomous_single_figure)
            solitary_flyers.insert(r.id);
        if (r.autonomous_single_figure)
            solitary_regiments.insert(r.id);
        if (r.loose_skirmish)
            loose_regiments.insert(r.id);
        if (r.wall_detachment) {
            if (r.formation.shape != FormationShape::Rectangle || r.loose_skirmish ||
                r.deployment_ticks || r.skirmisher_count || r.pose.position.z <= 0.f)
                return bad("wall detachments require a stationary elevated formation");
            wall_elevations.emplace(r.id, r.pose.position.z);
        }
        if (r.formation.shape != FormationShape::Rectangle) {
            if (r.loose_skirmish && !(s.fortress && r.formation.shape == FormationShape::OpenOrder))
                return bad("a loose skirmish formation cannot use a closed shape");
            shaped_regiments.emplace(r.id, r.formation.shape);
        }
    }
    std::map<RegimentId, unsigned> solitary_members;
    for (auto &u : s.units) {
        if (solitary_regiments.contains(u.regiment))
            ++solitary_members[u.regiment];
        if (u.raiseable_skeleton && (!u.regiment || u.troop == UnitTroop::Mounted ||
                                     u.platform != BattlePlatform::None || wall_elevations.contains(u.regiment) ||
                                     std::ranges::any_of(s.officers, [&](const auto &officer) {
                                         return officer.unit == u.id &&
                                                (officer.role != 2 || officer.magic_school != MagicSchool::None);
                                     })))
            return bad("invalid raiseable skeleton");
        if (!u.id || !units.insert(u.id.value).second ||
            (u.regiment && !regs.contains(u.regiment.value)) ||
            uint8_t(u.troop) > uint8_t(UnitTroop::Mounted) ||
            !Finite(u.pose) || !std::isfinite(u.health) || u.health <= 0 ||
            !std::isfinite(u.speed) || u.speed < 0 || !std::isfinite(u.armour) || u.armour < 0 ||
            !std::isfinite(u.archer_skill) || u.archer_skill < 0 || u.archer_skill > 1 ||
            !ValidWeapon(u.weapon))
            return bad("invalid or duplicate unit");
        if (u.time_skiff && (u.regiment || u.platform != BattlePlatform::None ||
                             u.pose.position.z != FlightHeight(FlightAltitude::Low)))
            return bad("invalid flying skiff placement");
        if (u.monster_kind > MonsterKind::Dragon ||
            (u.monster_kind != MonsterKind::None &&
             (!solitary_regiments.contains(u.regiment) || u.troop != UnitTroop::Infantry ||
              u.raiseable_skeleton || u.time_skiff ||
              (u.monster_kind == MonsterKind::SiegeLizard ? u.platform != BattlePlatform::Catapult :
                                                          u.platform != BattlePlatform::None) ||
              (u.monster_kind == MonsterKind::Dragon ? !u.dragon_body_wound_limit : u.dragon_body_wound_limit != 0))))
            return bad("invalid monster profile");
        if (u.bansrot > BansrotProfile::Marshal || (u.bansrot != BansrotProfile::None &&
            ((!u.regiment && (u.bansrot != BansrotProfile::Sword ||
                std::ranges::none_of(s.officers, [&](const auto &officer) { return officer.unit == u.id; }))) ||
             u.troop != UnitTroop::Infantry || u.platform != BattlePlatform::None ||
             u.archer || u.ranged_attack || u.raiseable_skeleton ||
             u.monster_kind != (u.bansrot == BansrotProfile::Marshal ? MonsterKind::Troll : MonsterKind::None))))
            return bad("invalid Bansrot profile");
        if (u.royal_heavy_knight && (u.troop != UnitTroop::Mounted || u.cavalry != CavalryClass::Heavy ||
                                     u.platform != BattlePlatform::None))
            return bad("royal knights must be heavy horse cavalry");
        if (u.dragon_body_wound_limit && (u.dragon_body_wound_limit > 4 ||
            !solitary_flyers.contains(u.regiment) || u.platform != BattlePlatform::None ||
            u.raiseable_skeleton || u.troop != UnitTroop::Infantry))
            return bad("invalid dragon wound profile");
        if (u.d20 && (u.d20->attack_bonus < -20 || u.d20->attack_bonus > 20 ||
                      u.d20->defense < 1 || u.d20->defense > 40 ||
                      u.d20->magic_resistance < 0 || u.d20->magic_resistance > 20))
            return bad("invalid D20 profile");
        if (uint8_t(u.cavalry) > uint8_t(CavalryClass::Heavy) ||
            (u.cavalry != CavalryClass::None && u.troop != UnitTroop::Mounted) ||
            uint8_t(u.ranged_weapon) > uint8_t(RangedWeapon::Arcane) ||
            ((u.ranged_weapon != RangedWeapon::None || u.ammunition != 0) && !u.archer &&
             !u.ranged_attack) ||
            uint8_t(u.platform) > uint8_t(BattlePlatform::FieldGun) ||
            u.field_gun_class > FieldGunClass::Light ||
            (u.field_gun_class != FieldGunClass::Heavy && u.platform != BattlePlatform::FieldGun))
            return bad("invalid unit troop profile");
        if (const auto wall = wall_elevations.find(u.regiment); wall != wall_elevations.end() &&
            (u.troop == UnitTroop::Mounted ||
             (u.platform != BattlePlatform::None && u.platform != BattlePlatform::Ballista) ||
             u.pose.position.z != wall->second))
            return bad("wall detachments require elevated foot soldiers");
        if (u.ranged_attack && (u.archer || u.platform != BattlePlatform::None ||
            (u.ranged_weapon != RangedWeapon::Javelin && u.ranged_weapon != RangedWeapon::Musket &&
             !IsMountedArchery(u) &&
             !(u.ranged_weapon == RangedWeapon::Arcane && solitary_flyers.contains(u.regiment))) ||
            !u.ammunition || !ValidWeapon(*u.ranged_attack)))
            return bad("invalid secondary ranged profile");
        if (u.kneeling_fire && (!u.archer || u.ranged_weapon != RangedWeapon::Musket ||
            u.troop == UnitTroop::Mounted || u.platform != BattlePlatform::None))
            return bad("kneeling fire requires a foot musket");
        if (s.fortress && wall_elevations.contains(u.regiment) && !u.ammunition && UsesFootBow(u))
            u.ammunition = DefaultFortressBowAmmunition;
        if ((u.troop == UnitTroop::Mounted || u.platform != BattlePlatform::None) &&
            loose_regiments.contains(u.regiment))
            return bad("loose skirmish formations require foot troops");
        if (const auto shape = shaped_regiments.find(u.regiment);
            shape != shaped_regiments.end() && !CanUseFormationShape(shape->second, u))
            return bad("unit troop profile does not support the regiment's shape");
        if (IsSiegeEngine(u.platform)) {
            const bool catapult = u.platform == BattlePlatform::Catapult;
            const bool field_gun = u.platform == BattlePlatform::FieldGun;
            if (!u.archer || u.ranged_weapon != RangedWeapon::None || u.cavalry != CavalryClass::None ||
                (catapult && u.weapon.range < (solitary_regiments.contains(u.regiment) ? 16.f : 10.f)))
                return bad("invalid siege engine profile");
            const uint32_t stock = field_gun ? 10u : catapult ? 12u : 14u;
            const uint32_t limit = catapult && palaepaphos_court ? PalaepaphosCatapultAmmunition : stock;
            u.ammunition = u.ammunition ? std::min(u.ammunition, limit) : stock;
            const float catapult_limit = solitary_regiments.contains(u.regiment) ? 55.f :
                                         s.fortress && s.fortress->castle_town ? CastleTownCatapultRange : 40.f;
            u.weapon.range = std::min(u.weapon.range, field_gun ? 220.f : catapult ? catapult_limit : 30.f);
            u.weapon.cooldown_ticks = std::max(u.weapon.cooldown_ticks, field_gun ? Tick{160} : catapult ? Tick{80} : Tick{60});
            u.speed = std::min(u.speed, SiegeTravelLimit(u.platform, u.field_gun_class));
        }
        if (u.regiment && u.cavalry != CavalryClass::None)
            classified_cavalry_regiments.insert(u.regiment.value);
    }
    if (!classified_cavalry_regiments.empty())
        for (const auto &u : s.units)
            if (u.troop != UnitTroop::Mounted && classified_cavalry_regiments.contains(u.regiment.value))
                return bad("a classified cavalry regiment cannot include infantry");
    for (const auto &o : s.officers) {
        if (!o.id || !offs.insert(o.id.value).second || !units.contains(o.unit.value) ||
            !off_units.insert(o.unit.value).second || o.role < 1 ||
            o.role > command::ArmyStaffOfficerRole || o.magic_school >= MagicSchool::Count ||
            o.time_mana_crystals > 30 || o.time_ring > TimeRing::Area ||
            (o.magic_school == MagicSchool::Time ? o.magic_circle :
             (o.time_mana_crystals != 0 || o.time_ring != TimeRing::None)) ||
            !std::isfinite(o.charisma) || !std::isfinite(o.tactic_mind) ||
            !std::isfinite(o.lead_skill) || !std::isfinite(o.lead_dist))
            return bad("invalid officer reference");
        if (o.magic_circle && (o.magic_school == MagicSchool::Thunder || o.magic_school == MagicSchool::Absolute))
            return bad("staff of thunder and staff of absolute cannot enter a magic circle");
        if (o.role == command::ArmyStaffOfficerRole &&
            (!s.command_setup || std::ranges::none_of(s.command_setup->hierarchy.support, [&](const auto &staff) {
                return staff.officer == o.id && command::IsArmyStaffDuty(staff.duty);
            })))
            return bad("independent army staff require a support assignment");
    }
    for (const auto &u : s.units) {
        if (u.monster_kind != MonsterKind::None && (solitary_members[u.regiment] != 1 || off_units.contains(u.id.value)))
            return bad("monsters require a single figure regiment without an officer");
        if (wall_elevations.contains(u.regiment) && off_units.contains(u.id.value))
            return bad("wall detachments cannot contain officers");
        if (!u.regiment && std::none_of(s.officers.begin(), s.officers.end(), [&](auto &officer) {
                return officer.unit == u.id &&
                       (officer.role == 1 || officer.role == command::ArmyStaffOfficerRole);
            }))
            return bad("only independent command figures can omit regiment membership");
    }
    for (const auto &cover : s.skirmisher_cover)
        if (!Finite(cover.center) || !std::isfinite(cover.radius) || cover.radius <= 0.f)
            return bad("invalid skirmisher cover");
    if ((!s.fortress && !s.siege_mantlets.empty()) || s.siege_mantlets.size() > MaxSiegeMantlets)
        return bad("invalid siege mantlet count");
    for (const auto &pose : s.siege_mantlets)
        if (!Finite(pose))
            return bad("invalid siege mantlet pose");
    for (const auto &o : s.obstacles)
        if (!ValidObstacle(o))
            return bad("invalid obstacle");
    const auto &r = s.rules;
    if (r.ranged_cohorts == 0 || r.ranged_cohorts > 64)
        return bad("ranged_cohorts must be 1..64");
    if (!std::isfinite(r.panic_fraction) || r.panic_fraction < 0 || r.panic_fraction > 1 ||
        r.calm_ticks == 0 || !std::isfinite(r.rally_tolerance_m) || r.rally_tolerance_m < 0 ||
        !std::isfinite(r.rally_safe_radius_m) || r.rally_safe_radius_m < 0)
        return bad("invalid morale rules");
    return {Status::Ok, std::move(s), {}};
}
Result<World> CreateWorld(const Scenario &s, uint64_t seed) {
    auto valid = ValidateScenario(s);
    if (!valid)
        return {valid.status, {}, valid.diagnostics};
    World w;
    w.scenario = std::move(valid.value);
    w.seed = seed;
    for (const auto &segment : w.scenario.siege_segments) {
        if (std::ranges::find(w.scenario.obstacles, segment.bounds) == w.scenario.obstacles.end())
            w.scenario.obstacles.push_back(segment.bounds);
        const auto hits = segment.kind == SiegeSegmentKind::Gate ? SiegeGateHits : SiegeWallHits;
        w.siege_segments.push_back({hits});
    }
    auto canonical = [](auto &a, auto &b) { return a.id < b.id; };
    std::sort(w.scenario.units.begin(), w.scenario.units.end(), canonical);
    std::sort(w.scenario.regiments.begin(), w.scenario.regiments.end(), canonical);
    std::sort(w.scenario.officers.begin(), w.scenario.officers.end(), canonical);
    for (const auto &r : w.scenario.regiments) {
        RegimentState x;
        static_cast<RegimentSpec &>(x) = r;
        x.morale = r.initial_morale;
        x.skirmishers_enabled = w.scenario.rules.local_melee && r.skirmisher_count > 0;
        if (w.scenario.rules.regiment_tactics)
            x.fatigue = r.initial_fatigue;
        w.regiments.push_back(x);
    }
    for (const auto &u : w.scenario.units) {
        UnitState x;
        static_cast<UnitSpec &>(x) = u;
        x.slot = u.pose;
        x.ammunition_remaining = u.ammunition;
        w.units.push_back(x);
    }
    std::sort(w.units.begin(), w.units.end(), [](auto &a, auto &b) { return a.id < b.id; });
    std::sort(w.regiments.begin(), w.regiments.end(), [](auto &a, auto &b) { return a.id < b.id; });
    w.officers = w.scenario.officers;
    for (const auto &u : w.units)
        if (auto *regiment = FindRegiment(w, u.regiment))
            regiment->units.push_back(u.id);
    for (auto &r : w.regiments)
        r.initial_count = r.units.size();
    InitializeFormations(w);
    InitializeFortressEquipment(w);
    UpdateMagicCircleFacing(w);
    auto command = command::InitializeCommand(w);
    if (command.status != command::StubStatus::Ready)
        return {Status::InvalidInput,
                {},
                {{"scenario.command_setup", 0, "invalid command hierarchy or missions"}}};
    return {Status::Ok, std::move(w), {}};
}
UnitState *FindUnit(World &w, UnitId id) {
    auto i = std::lower_bound(w.units.begin(), w.units.end(), id,
                              [](const auto &u, UnitId x) { return u.id < x; });
    return i != w.units.end() && i->id == id ? &*i : nullptr;
}
const UnitState *FindUnit(const World &w, UnitId id) {
    return FindUnit(const_cast<World &>(w), id);
}
RegimentState *FindRegiment(World &w, RegimentId id) {
    auto i = std::lower_bound(w.regiments.begin(), w.regiments.end(), id,
                              [](const auto &r, RegimentId x) { return r.id < x; });
    return i != w.regiments.end() && i->id == id ? &*i : nullptr;
}
const RegimentState *FindRegiment(const World &w, RegimentId id) {
    return FindRegiment(const_cast<World &>(w), id);
}
int32_t UnitTeam(const World &w, const UnitState &u) {
    const auto *regiment = FindRegiment(w, u.regiment);
    return regiment ? regiment->team : u.independent_team;
}
std::optional<UnitState> GetUnit(const World &w, UnitId id) {
    auto u = FindUnit(w, id);
    if (u)
        return *u;
    return {};
}
WorldStats GetStats(const World &w) {
    WorldStats s;
    s.regiment_count = w.regiments.size();
    for (const auto &u : w.units) {
        if (!u.alive) {
            ++s.dead_units;
            continue;
        }
        ++s.living_units;
        bool officer = std::any_of(w.officers.begin(), w.officers.end(),
                                   [&](auto &o) { return o.unit == u.id; });
        if (officer)
            ++s.officer_role_count;
        else
            ++s.rank_and_file_count;
    }
    return s;
}
} // namespace battle
