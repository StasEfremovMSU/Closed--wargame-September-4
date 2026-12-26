#pragma once
#include "battle/PersonalCombat.h"
#include "battle/Snapshot.h"
#include "json.hpp"
#include <limits>
namespace battle {
inline void to_json(nlohmann::json &j, CommandKind value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, CommandKind &value) {
    uint64_t raw{};
    if (j.is_number_unsigned())
        raw = j.get<uint64_t>();
    else if (j.is_number_integer() && j.get<int64_t>() >= 0)
        raw = uint64_t(j.get<int64_t>());
    else
        throw std::invalid_argument("CommandKind must be a nonnegative integer");
    if (raw > uint8_t(CommandKind::PickUpStandard))
        throw std::invalid_argument("invalid CommandKind value");
    value = CommandKind(raw);
}
inline uint64_t ReadJsonUnsigned(const nlohmann::json &j, uint64_t maximum, const char *error) {
    if (!j.is_number_integer() ||
        (!j.is_number_unsigned() && j.get<int64_t>() < 0) ||
        j.get<uint64_t>() > maximum)
        throw std::invalid_argument(error);
    return j.get<uint64_t>();
}
inline void to_json(nlohmann::json &j, OfficerOrderAction action) { j = uint8_t(action); }
inline void from_json(const nlohmann::json &j, OfficerOrderAction &action) {
    action = OfficerOrderAction(ReadJsonUnsigned(j, uint8_t(OfficerOrderAction::Count) - 1,
                                                  "invalid officer order action"));
}
inline void to_json(nlohmann::json &j, MagicSchool value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, MagicSchool &value) {
    value = MagicSchool(ReadJsonUnsigned(j, uint8_t(MagicSchool::Count) - 1, "invalid MagicSchool value"));
}
inline void to_json(nlohmann::json &j, SpellKind value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, SpellKind &value) {
    value = SpellKind(ReadJsonUnsigned(j, uint8_t(SpellKind::Count) - 1, "invalid SpellKind value"));
}
inline void to_json(nlohmann::json &j, RankPriority value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, RankPriority &value) {
    value = RankPriority(ReadJsonUnsigned(j, uint8_t(RankPriority::MeleeFront), "invalid RankPriority value"));
}
inline void to_json(nlohmann::json &j, FireDiscipline value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, FireDiscipline &value) {
    value = FireDiscipline(ReadJsonUnsigned(j, uint8_t(FireDiscipline::Cease), "invalid FireDiscipline value"));
}
inline void to_json(nlohmann::json &j, UnitTroop value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, UnitTroop &value) {
    value = UnitTroop(ReadJsonUnsigned(j, uint8_t(UnitTroop::Mounted), "invalid UnitTroop value"));
}
inline void to_json(nlohmann::json &j, CavalryClass value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, CavalryClass &value) {
    value = CavalryClass(ReadJsonUnsigned(j, uint8_t(CavalryClass::Heavy), "invalid CavalryClass value"));
}
inline void to_json(nlohmann::json &j, FormationShape value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, FormationShape &value) {
    value = FormationShape(ReadJsonUnsigned(j, uint8_t(FormationShape::Avalanche), "invalid FormationShape value"));
}
inline void to_json(nlohmann::json &j, RangedWeapon value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, RangedWeapon &value) {
    value = RangedWeapon(ReadJsonUnsigned(j, uint8_t(RangedWeapon::Arcane), "invalid RangedWeapon value"));
}
inline void to_json(nlohmann::json &j, BattlePlatform value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, BattlePlatform &value) {
    value = BattlePlatform(ReadJsonUnsigned(j, uint8_t(BattlePlatform::FieldGun), "invalid BattlePlatform value"));
}
inline void to_json(nlohmann::json &j, FieldGunClass value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, FieldGunClass &value) {
    value = FieldGunClass(ReadJsonUnsigned(j, uint8_t(FieldGunClass::Light), "invalid FieldGunClass value"));
}
inline void to_json(nlohmann::json &j, TerrainFeature value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, TerrainFeature &value) {
    value = TerrainFeature(ReadJsonUnsigned(j, uint8_t(TerrainFeature::RedoubtFrontBank), "invalid TerrainFeature value"));
}
template <class T> void to_json(nlohmann::json &j, const Id<T> &v) {
    j = v.value;
}
template <class T> void from_json(const nlohmann::json &j, Id<T> &v) {
    if (!j.is_number_unsigned() && !j.is_number_integer())
        throw std::invalid_argument("ID must be an integer");
    if (j.type() == nlohmann::json::value_t::number_integer && j.get<int64_t>() < 0)
        throw std::invalid_argument("negative ID");
    v.value = j.get<uint64_t>();
}
} // namespace battle
namespace battle {
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Vec3, x, y, z)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Pose, position, yaw)
inline void to_json(nlohmann::json &j, const FormationSpec &formation) {
    j = {{"columns", formation.columns}, {"spacing_m", formation.spacing_m},
         {"body_radius_m", formation.body_radius_m}};
    if (formation.shape != FormationShape::Rectangle)
        j["shape"] = formation.shape;
    if (formation.slot_stagger != 0.f)
        j["slot_stagger"] = formation.slot_stagger;
}
inline void from_json(const nlohmann::json &j, FormationSpec &formation) {
    const FormationSpec defaults;
    formation = {j.value("columns", defaults.columns), j.value("spacing_m", defaults.spacing_m),
                 j.value("body_radius_m", defaults.body_radius_m), j.value("shape", defaults.shape),
                 j.value("slot_stagger", defaults.slot_stagger)};
}
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(WeaponSpec, damage, range, cooldown_ticks,
                                                windup_ticks, projectile_speed_mps, base_accuracy)
inline void to_json(nlohmann::json &j, const D20Profile &profile) {
    j = {{"attack_bonus", profile.attack_bonus}, {"defense", profile.defense}};
    if (profile.magic_resistance != D20Profile{}.magic_resistance)
        j["magic_resistance"] = profile.magic_resistance;
}
inline void from_json(const nlohmann::json &j, D20Profile &profile) {
    const auto &attack = j.at("attack_bonus");
    const auto &defense = j.at("defense");
    if (!attack.is_number_integer() || (attack.is_number_unsigned() && attack.get<uint64_t>() > 20) ||
        attack.get<int64_t>() < -20 || attack.get<int64_t>() > 20)
        throw std::invalid_argument("invalid D20 attack bonus");
    profile.attack_bonus = attack.get<int32_t>();
    profile.defense = int32_t(ReadJsonUnsigned(defense, 40, "invalid D20 defense"));
    profile.magic_resistance = D20Profile{}.magic_resistance;
    if (const auto resistance = j.find("magic_resistance"); resistance != j.end())
        profile.magic_resistance = int32_t(ReadJsonUnsigned(*resistance, 20, "invalid magic resistance"));
    if (!profile.defense)
        throw std::invalid_argument("invalid D20 defense");
}
inline void to_json(nlohmann::json &j, const UnitSpec &u) {
    j = {{"id", u.id}, {"regiment", u.regiment}, {"name", u.name}, {"pose", u.pose},
         {"health", u.health}, {"speed", u.speed}, {"armour", u.armour},
         {"archer_skill", u.archer_skill}, {"archer", u.archer}, {"equipment", u.equipment},
         {"weapon", u.weapon}, {"legacy_id", u.legacy_id}, {"independent_team", u.independent_team},
         {"troop", u.troop}};
    if (u.cavalry != CavalryClass::None)
        j["cavalry"] = u.cavalry;
    if (u.ranged_weapon != RangedWeapon::None)
        j["ranged_weapon"] = u.ranged_weapon;
    if (u.ammunition)
        j["ammunition"] = u.ammunition;
    if (u.platform != BattlePlatform::None)
        j["platform"] = u.platform;
    if (u.field_gun_class != FieldGunClass::Heavy)
        j["field_gun_class"] = u.field_gun_class;
    if (u.ranged_attack)
        j["ranged_attack"] = *u.ranged_attack;
    if (u.kneeling_fire)
        j["kneeling_fire"] = true;
    if (u.d20)
        j["d20"] = *u.d20;
    if (u.raiseable_skeleton)
        j["raiseable_skeleton"] = true;
    if (u.time_skiff)
        j["time_skiff"] = true;
    if (u.dragon_body_wound_limit)
        j["dragon_body_wound_limit"] = u.dragon_body_wound_limit;
    if (u.pikeman)
        j["pikeman"] = true;
    if (u.orc)
        j["orc"] = true;
    if (u.orc_chief)
        j["orc_chief"] = true;
    if (u.monster_kind != MonsterKind::None)
        j["monster_kind"] = u.monster_kind;
    if (u.bansrot != BansrotProfile::None)
        j["bansrot"] = u.bansrot;
    if (u.royal_heavy_knight)
        j["royal_heavy_knight"] = true;
}
inline void from_json(const nlohmann::json &j, UnitSpec &u) {
    const UnitSpec defaults;
    u.id = j.value("id", defaults.id);
    u.regiment = j.value("regiment", defaults.regiment);
    u.name = j.value("name", defaults.name);
    u.pose = j.value("pose", defaults.pose);
    u.health = j.value("health", defaults.health);
    u.speed = j.value("speed", defaults.speed);
    u.armour = j.value("armour", defaults.armour);
    u.archer_skill = j.value("archer_skill", defaults.archer_skill);
    u.archer = j.value("archer", defaults.archer);
    u.equipment = j.value("equipment", defaults.equipment);
    u.weapon = j.value("weapon", defaults.weapon);
    u.legacy_id = j.value("legacy_id", defaults.legacy_id);
    u.independent_team = j.value("independent_team", defaults.independent_team);
    u.troop = j.value("troop", defaults.troop);
    u.cavalry = j.value("cavalry", defaults.cavalry);
    u.ranged_weapon = j.value("ranged_weapon", defaults.ranged_weapon);
    u.platform = j.value("platform", defaults.platform);
    u.field_gun_class = j.value("field_gun_class", defaults.field_gun_class);
    u.ranged_attack.reset();
    if (const auto attack = j.find("ranged_attack"); attack != j.end())
        u.ranged_attack = attack->get<WeaponSpec>();
    u.kneeling_fire = j.value("kneeling_fire", defaults.kneeling_fire);
    u.raiseable_skeleton = j.value("raiseable_skeleton", false);
    u.time_skiff = j.value("time_skiff", false);
    u.dragon_body_wound_limit = 0;
    if (const auto limit = j.find("dragon_body_wound_limit"); limit != j.end())
        u.dragon_body_wound_limit = uint8_t(ReadJsonUnsigned(*limit, 4, "invalid dragon wound limit"));
    u.pikeman = j.value("pikeman", false);
    u.orc = j.value("orc", false);
    u.orc_chief = j.value("orc_chief", false);
    u.monster_kind = MonsterKind::None;
    if (const auto kind = j.find("monster_kind"); kind != j.end())
        u.monster_kind = MonsterKind(ReadJsonUnsigned(*kind, uint8_t(MonsterKind::Dragon), "invalid monster kind"));
    u.bansrot = BansrotProfile::None;
    if (const auto profile = j.find("bansrot"); profile != j.end())
        u.bansrot = BansrotProfile(ReadJsonUnsigned(*profile, uint8_t(BansrotProfile::Marshal), "invalid Bansrot profile"));
    u.royal_heavy_knight = j.value("royal_heavy_knight", false);
    u.d20.reset();
    if (const auto d20 = j.find("d20"); d20 != j.end())
        u.d20 = d20->get<D20Profile>();
    u.ammunition = defaults.ammunition;
    if (auto it = j.find("ammunition"); it != j.end())
        u.ammunition = uint32_t(ReadJsonUnsigned(*it, std::numeric_limits<uint32_t>::max(),
                                                "ammunition must be a nonnegative integer"));
}
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(RegimentSpec, id, team, pose, formation, speed,
                                                turn_rate, rally_point, name, skirmisher_count,
                                                deployment_ticks, initial_fatigue, loose_skirmish, wall_detachment,
                                                siege_testudo, disallow_temporary_command, disallow_testudo, requires_undead_leadership,
                                                center_command_ranks, flight_capable, autonomous_single_figure,
                                                initial_morale, long_range_skirmish)
inline void to_json(nlohmann::json &j, const OfficerSpec &o) {
    j = {{"id", o.id}, {"unit", o.unit}, {"role", o.role}, {"charisma", o.charisma},
         {"tactic_mind", o.tactic_mind}, {"lead_skill", o.lead_skill}, {"lead_dist", o.lead_dist},
         {"legacy_id", o.legacy_id}};
    if (o.magic_school != MagicSchool::None)
        j["magic_school"] = o.magic_school;
    if (o.magic_circle)
        j["magic_circle"] = true;
    if (o.simplification_medallion)
        j["simplification_medallion"] = true;
    if (o.time_mana_crystals)
        j["time_mana_crystals"] = o.time_mana_crystals;
    if (o.time_ring != TimeRing::None)
        j["time_ring"] = uint8_t(o.time_ring);
}
inline void from_json(const nlohmann::json &j, OfficerSpec &o) {
    const OfficerSpec defaults;
    o = {j.value("id", defaults.id), j.value("unit", defaults.unit), j.value("role", defaults.role),
         j.value("charisma", defaults.charisma), j.value("tactic_mind", defaults.tactic_mind),
         j.value("lead_skill", defaults.lead_skill), j.value("lead_dist", defaults.lead_dist),
         j.value("legacy_id", defaults.legacy_id), j.value("magic_school", defaults.magic_school),
         j.value("magic_circle", defaults.magic_circle),
         j.value("simplification_medallion", defaults.simplification_medallion)};
    if (j.contains("time_mana_crystals"))
        o.time_mana_crystals = uint8_t(ReadJsonUnsigned(j.at("time_mana_crystals"), 30, "invalid mana crystal stock"));
    if (j.contains("time_ring"))
        o.time_ring = TimeRing(ReadJsonUnsigned(j.at("time_ring"), uint8_t(TimeRing::Area), "invalid time ring"));
}
inline void to_json(nlohmann::json &j, const Obstacle &o) {
    j = {{"min_x", o.min_x}, {"min_y", o.min_y}, {"max_x", o.max_x}, {"max_y", o.max_y},
         {"blocks_projectiles", o.blocks_projectiles}};
    if (o.feature != TerrainFeature::Barrier)
        j["feature"] = o.feature;
}
inline void from_json(const nlohmann::json &j, Obstacle &o) {
    const Obstacle defaults;
    o.min_x = j.value("min_x", defaults.min_x);
    o.min_y = j.value("min_y", defaults.min_y);
    o.max_x = j.value("max_x", defaults.max_x);
    o.max_y = j.value("max_y", defaults.max_y);
    o.blocks_projectiles = j.value("blocks_projectiles", defaults.blocks_projectiles);
    o.feature = j.value("feature", defaults.feature);
}
inline void to_json(nlohmann::json &j, const Rules &r) {
    j = {{"panic_fraction", r.panic_fraction},
         {"calm_ticks", r.calm_ticks},
         {"rally_tolerance_m", r.rally_tolerance_m},
         {"rally_safe_radius_m", r.rally_safe_radius_m},
         {"ranged_cohorts", r.ranged_cohorts}, {"local_melee", r.local_melee}};
    if (r.regiment_tactics)
        j["regiment_tactics"] = true;
    if (r.risky_volley)
        j["risky_volley"] = true;
    if (r.adaptive_battle)
        j["adaptive_battle"] = true;
    if (r.linear_infantry)
        j["linear_infantry"] = true;
    if (r.mixed_rank_tactics)
        j["mixed_rank_tactics"] = true;
    if (r.formed_fire_on_skirmishers)
        j["formed_fire_on_skirmishers"] = true;
    if (r.sustained_melee)
        j["sustained_melee"] = true;
    if (r.controlled_arrow_aim)
        j["controlled_arrow_aim"] = true;
    if (r.individual_rout)
        j["individual_rout"] = true;
    if (r.stationary_threat_facing)
        j["stationary_threat_facing"] = *r.stationary_threat_facing;
    if (r.meeting_engagement)
        j["meeting_engagement"] = true;
    if (r.local_player_signals)
        j["local_player_signals"] = true;
    if (r.close_ranged_casualty_gaps)
        j["close_ranged_casualty_gaps"] = true;
    if (r.magic_cycle_seconds != Rules{}.magic_cycle_seconds)
        j["magic_cycle_seconds"] = r.magic_cycle_seconds;
    if (r.reference_grave_mana)
        j["reference_grave_mana"] = true;
    if (r.automatic_magic)
        j["automatic_magic"] = true;
    if (r.manual_power_ring_team)
        j["manual_power_ring_team"] = *r.manual_power_ring_team;
    if (r.hero_era != HeroEra::None)
        j["hero_era"] = r.hero_era;
    if (r.stationary_death_ring_team)
        j["stationary_death_ring_team"] = *r.stationary_death_ring_team;
    if (r.tactical_command)
        j["tactical_command"] = true;
}
inline void from_json(const nlohmann::json &j, Rules &r) {
    const Rules defaults;
    r.tactical_command = j.value("tactical_command", defaults.tactical_command);
    r.hero_era = HeroEra(ReadJsonUnsigned(j.value("hero_era", nlohmann::json(0)),
                                          uint8_t(HeroEra::Magic), "invalid hero era"));
    r.magic_cycle_seconds = defaults.magic_cycle_seconds;
    if (const auto seconds = j.find("magic_cycle_seconds"); seconds != j.end())
        r.magic_cycle_seconds = uint32_t(ReadJsonUnsigned(*seconds, 3600, "invalid magic cycle duration"));
    r.reference_grave_mana = j.value("reference_grave_mana", false);
    r.automatic_magic = j.value("automatic_magic", false);
    r.manual_power_ring_team = j.contains("manual_power_ring_team")
        ? std::optional(j.at("manual_power_ring_team").get<int32_t>()) : std::nullopt;
    r.stationary_death_ring_team = j.contains("stationary_death_ring_team")
        ? std::optional(j.at("stationary_death_ring_team").get<int32_t>()) : std::nullopt;
    r.panic_fraction = j.value("panic_fraction", defaults.panic_fraction);
    r.calm_ticks = j.value("calm_ticks", defaults.calm_ticks);
    r.rally_tolerance_m = j.value("rally_tolerance_m", defaults.rally_tolerance_m);
    r.rally_safe_radius_m = j.value("rally_safe_radius_m", defaults.rally_safe_radius_m);
    r.local_melee = j.value("local_melee", defaults.local_melee);
    r.regiment_tactics = j.value("regiment_tactics", defaults.regiment_tactics);
    r.risky_volley = j.value("risky_volley", defaults.risky_volley);
    r.adaptive_battle = j.value("adaptive_battle", defaults.adaptive_battle);
    r.linear_infantry = j.value("linear_infantry", defaults.linear_infantry);
    r.mixed_rank_tactics = j.value("mixed_rank_tactics", defaults.mixed_rank_tactics);
    r.formed_fire_on_skirmishers = j.value("formed_fire_on_skirmishers", defaults.formed_fire_on_skirmishers);
    r.sustained_melee = j.value("sustained_melee", defaults.sustained_melee);
    r.controlled_arrow_aim = j.value("controlled_arrow_aim", defaults.controlled_arrow_aim);
    r.individual_rout = j.value("individual_rout", defaults.individual_rout);
    r.stationary_threat_facing = j.contains("stationary_threat_facing")
        ? std::optional(j.at("stationary_threat_facing").get<bool>()) : std::nullopt;
    r.meeting_engagement = j.value("meeting_engagement", defaults.meeting_engagement);
    r.local_player_signals = j.value("local_player_signals", defaults.local_player_signals);
    r.close_ranged_casualty_gaps = j.value("close_ranged_casualty_gaps", defaults.close_ranged_casualty_gaps);
    r.ranged_cohorts = defaults.ranged_cohorts;
    if (!j.contains("ranged_cohorts"))
        return;
    const auto &count = j.at("ranged_cohorts");
    // Check the JSON type and wide value before narrowing to avoid wrapping into1..64.
    if (count.is_number_unsigned()) {
        auto n = count.get<uint64_t>();
        if (n < 1 || n > 64)
            throw std::invalid_argument("ranged_cohorts must be an integer1..64");
        r.ranged_cohorts = uint32_t(n);
    } else if (count.is_number_integer()) {
        auto n = count.get<int64_t>();
        if (n < 1 || n > 64)
            throw std::invalid_argument("ranged_cohorts must be an integer1..64");
        r.ranged_cohorts = uint32_t(n);
    } else
        throw std::invalid_argument("ranged_cohorts must be an integer1..64");
}
} // namespace battle
#include "CommandJson.h"
namespace battle {
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(TerrainHill, radius_x_m, radius_y_m,
                                                height_m, crest_fraction, relief)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(TerrainFieldBounds, half_width_m, half_height_m)
inline void to_json(nlohmann::json &j, const ScenarioObjective &objective) {
    j = {{"center", objective.center}, {"radius_m", objective.radius_m},
         {"defending_team", objective.defending_team}};
}
inline void from_json(const nlohmann::json &j, ScenarioObjective &objective) {
    const ScenarioObjective defaults;
    objective.center = j.value("center", defaults.center);
    objective.radius_m = j.value("radius_m", defaults.radius_m);
    objective.defending_team = defaults.defending_team;
    if (const auto team = j.find("defending_team"); team != j.end()) {
        if (team->is_number_integer() && !team->is_number_unsigned() && team->get<int64_t>() == -1)
            return;
        objective.defending_team = int32_t(ReadJsonUnsigned(*team, std::numeric_limits<int32_t>::max(),
                                                            "invalid objective defending_team"));
    }
}
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(SceneryCover, center, radius)
inline void to_json(nlohmann::json &j, const MarchFortress &fort) {
    j = {{"center", fort.center}, {"half_width", fort.half_width}, {"half_height", fort.half_height},
         {"wall_half_thickness", fort.wall_half_thickness}, {"walk_height", fort.walk_height},
         {"ladder_feet", fort.ladder_feet}, {"ladder_tops", fort.ladder_tops}};
    if (fort.defending_team)
        j["defending_team"] = fort.defending_team;
    if (fort.gate_y_offset != 0.f)
        j["gate_y_offset"] = fort.gate_y_offset;
    if (fort.castle_town)
        j["castle_town"] = true;
    if (fort.terraced_keep)
        j["terraced_keep"] = true;
    if (fort.additional_attack_ladder)
        j["additional_attack_ladder"] = *fort.additional_attack_ladder;
    if (!fort.extra_attack_ladders.empty())
        j["extra_attack_ladders"] = fort.extra_attack_ladders;
}
inline void from_json(const nlohmann::json &j, MarchFortress &fort) {
    j.at("center").get_to(fort.center);
    j.at("half_width").get_to(fort.half_width);
    j.at("half_height").get_to(fort.half_height);
    j.at("wall_half_thickness").get_to(fort.wall_half_thickness);
    j.at("walk_height").get_to(fort.walk_height);
    j.at("ladder_feet").get_to(fort.ladder_feet);
    j.at("ladder_tops").get_to(fort.ladder_tops);
    fort.defending_team = j.value("defending_team", 0);
    fort.gate_y_offset = j.value("gate_y_offset", 0.f);
    fort.castle_town = j.value("castle_town", false);
    fort.terraced_keep = j.value("terraced_keep", false);
    fort.additional_attack_ladder = j.contains("additional_attack_ladder")
        ? std::optional(j.at("additional_attack_ladder").get<Vec3>()) : std::nullopt;
    fort.extra_attack_ladders = j.value("extra_attack_ladders", std::vector<Vec3>{});
}
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(SiegeSegmentSpec, bounds, kind)
inline void to_json(nlohmann::json &j, const Scenario &s) {
    j = {{"schema_version", s.schema_version}, {"units", s.units}, {"regiments", s.regiments},
         {"officers", s.officers}, {"obstacles", s.obstacles}, {"rules", s.rules},
         {"command_setup", s.command_setup}};
    if (!s.skirmisher_cover.empty())
        j["skirmisher_cover"] = s.skirmisher_cover;
    if (s.hill)
        j["hill"] = *s.hill;
    if (s.objective)
        j["objective"] = *s.objective;
    if (s.field_bounds)
        j["field_bounds"] = *s.field_bounds;
    if (s.fortress)
        j["fortress"] = *s.fortress;
    if (!s.siege_segments.empty())
        j["siege_segments"] = s.siege_segments;
    if (!s.siege_mantlets.empty())
        j["siege_mantlets"] = s.siege_mantlets;
}
inline void from_json(const nlohmann::json &j, Scenario &s) {
    const Scenario defaults;
    s.schema_version = j.value("schema_version", defaults.schema_version);
    s.units = j.value("units", defaults.units);
    s.regiments = j.value("regiments", defaults.regiments);
    s.officers = j.value("officers", defaults.officers);
    s.obstacles = j.value("obstacles", defaults.obstacles);
    s.skirmisher_cover = j.value("skirmisher_cover", defaults.skirmisher_cover);
    s.rules = j.value("rules", defaults.rules);
    s.command_setup = j.value("command_setup", defaults.command_setup);
    s.hill = j.value("hill", defaults.hill);
    s.objective = j.value("objective", defaults.objective);
    s.field_bounds = j.value("field_bounds", defaults.field_bounds);
    s.fortress = j.value("fortress", defaults.fortress);
    s.siege_segments = j.value("siege_segments", defaults.siege_segments);
    s.siege_mantlets = j.value("siege_mantlets", defaults.siege_mantlets);
}
inline void to_json(nlohmann::json &j, const Order &o) {
    j = {{"id", o.id}, {"issuer", o.issuer}, {"recipient", o.recipient}, {"type", o.type},
         {"priority", o.priority}, {"point", o.point}, {"target_unit", o.target_unit},
         {"target_regiment", o.target_regiment}, {"created_tick", o.created_tick},
         {"delivery_tick", o.delivery_tick}, {"expiry_tick", o.expiry_tick}, {"status", o.status}};
    if (o.player_direct)
        j["player_direct"] = true;
    if (o.pace != MovementPace::Walk)
        j["pace"] = uint8_t(o.pace);
    if (o.facing)
        j["facing"] = *o.facing;
    if (o.move_columns)
        j["move_columns"] = *o.move_columns;
    if (o.maneuver_group)
        j["maneuver_group"] = o.maneuver_group;
    if (o.player_revision)
        j["player_revision"] = *o.player_revision;
}
inline void from_json(const nlohmann::json &j, Order &o) {
    const Order defaults;
    o.id = j.value("id", defaults.id);
    o.issuer = j.value("issuer", defaults.issuer);
    o.recipient = j.value("recipient", defaults.recipient);
    o.type = j.value("type", defaults.type);
    o.priority = j.value("priority", defaults.priority);
    o.point = j.value("point", defaults.point);
    o.target_unit = j.value("target_unit", defaults.target_unit);
    o.target_regiment = j.value("target_regiment", defaults.target_regiment);
    o.created_tick = j.value("created_tick", defaults.created_tick);
    o.delivery_tick = j.value("delivery_tick", defaults.delivery_tick);
    o.expiry_tick = j.value("expiry_tick", defaults.expiry_tick);
    o.status = j.value("status", defaults.status);
    o.player_direct = j.value("player_direct", defaults.player_direct);
    o.player_revision = j.value("player_revision", defaults.player_revision);
    o.pace = defaults.pace;
    o.facing.reset();
    o.move_columns.reset();
    o.maneuver_group = 0;
    if (const auto pace = j.find("pace"); pace != j.end())
        o.pace = MovementPace(ReadJsonUnsigned(*pace, uint8_t(MovementPace::Run), "invalid order pace"));
    if (const auto facing = j.find("facing"); facing != j.end()) {
        if (!facing->is_number() || !std::isfinite(facing->get<float>()))
            throw std::invalid_argument("order facing must be a finite number");
        o.facing = facing->get<float>();
    }
    if (const auto columns = j.find("move_columns"); columns != j.end()) {
        o.move_columns = uint32_t(ReadJsonUnsigned(*columns, std::numeric_limits<uint32_t>::max(),
                                                   "invalid order move_columns"));
        if (!*o.move_columns || o.type != OrderType::MoveTo)
            throw std::invalid_argument("order move_columns requires a move order and positive width");
    }
    if (const auto group = j.find("maneuver_group"); group != j.end()) {
        o.maneuver_group = ReadJsonUnsigned(*group, std::numeric_limits<uint64_t>::max(),
                                            "invalid order maneuver_group");
        if (!o.maneuver_group || o.type != OrderType::MoveTo)
            throw std::invalid_argument("order maneuver_group requires a move order and a positive ID");
    }
}
inline void to_json(nlohmann::json &j, const RegimentFireDirective &directive) {
    j = {{"mode", uint8_t(directive.mode)}, {"target", directive.target}, {"point", directive.point}};
}
inline void from_json(const nlohmann::json &j, RegimentFireDirective &directive) {
    directive.mode = RegimentFireMode(ReadJsonUnsigned(j.at("mode"), uint8_t(RegimentFireMode::ClearTarget),
                                                      "invalid fire directive mode"));
    directive.target = j.at("target");
    directive.point = j.at("point");
    if (!ValidFireDirective(directive))
        throw std::invalid_argument("invalid fire directive");
}
inline void to_json(nlohmann::json &j, const Command &c) {
    j = {{"kind", c.kind}, {"order", c.order}, {"regiment", c.regiment},
         {"formation", c.formation}, {"unit", c.unit}, {"target", c.target},
         {"velocity", c.velocity}, {"pose", c.pose}, {"sample_tick", c.sample_tick},
         {"command_task", c.command_task}, {"skirmishers_enabled", c.skirmishers_enabled}};
    if (c.kind == CommandKind::PersonalCombat) {
        j["personal_action"] = uint8_t(c.personal_action);
        j["personal_side"] = uint8_t(c.personal_side);
    }
    if (c.kind == CommandKind::OfficerOrder)
        j["officer_order"] = c.officer_order;
    if (c.kind == CommandKind::SetRegimentFollowing)
        j["follow_enabled"] = c.follow_enabled;
    if (c.kind == CommandKind::SetRegimentFollowing && c.follow_position == RegimentFollowPosition::RearRank)
        j["follow_position"] = c.follow_position;
    if (c.kind == CommandKind::MoveControlledUnit && c.rear_rank_march)
        j["rear_rank_march"] = true;
    if (c.kind == CommandKind::SetRankPriority)
        j["rank_priority"] = c.rank_priority;
    if (c.kind == CommandKind::SetStationaryThreatFacing)
        j["stationary_threat_facing"] = c.stationary_threat_facing;
    if (c.kind == CommandKind::SetMagicCircleAutomation) {
        if (c.manual_power_ring_team)
            j["manual_power_ring_team"] = *c.manual_power_ring_team;
        if (c.stationary_death_ring_team)
            j["stationary_death_ring_team"] = *c.stationary_death_ring_team;
    }
    if (c.kind == CommandKind::SetRegimentFireDirective)
        j["fire_directive"] = c.fire_directive;
    if (c.kind == CommandKind::SetRegimentBatteryDeployed)
        j["battery_deployed"] = c.battery_deployed;
    if (c.siege_segment)
        j["siege_segment"] = c.siege_segment;
    if (c.kind == CommandKind::SetFlightAltitude)
        j["flight_altitude"] = c.flight_altitude;
    if (c.kind == CommandKind::CastSpell) {
        j["spell"] = c.spell;
        if (c.spell_boost != SpellBoost::None || c.spell_extra_mana)
            j["spell_boost"] = c.spell_boost;
        if (c.spell_extra_mana)
            j["spell_extra_mana"] = c.spell_extra_mana;
        if (c.spell_additional_range_mana)
            j["spell_additional_range_mana"] = c.spell_additional_range_mana;
        if (c.spell_option != SpellOption::Default)
            j["spell_option"] = uint8_t(c.spell_option);
    }
}
inline void from_json(const nlohmann::json &j, Command &c) {
    const Command defaults;
    c.kind = j.value("kind", defaults.kind);
    c.order = j.value("order", defaults.order);
    c.regiment = j.value("regiment", defaults.regiment);
    c.formation = j.value("formation", defaults.formation);
    c.unit = j.value("unit", defaults.unit);
    c.target = j.value("target", defaults.target);
    c.velocity = j.value("velocity", defaults.velocity);
    c.pose = j.value("pose", defaults.pose);
    c.personal_action = defaults.personal_action;
    c.personal_side = defaults.personal_side;
    if (c.kind == CommandKind::PersonalCombat) {
        c.personal_action = PersonalCombatAction(ReadJsonUnsigned(
            j.at("personal_action"), uint8_t(PersonalCombatAction::MaintainGuard), "invalid personal combat action"));
        c.personal_side = PersonalCombatSide(ReadJsonUnsigned(
            j.at("personal_side"), uint8_t(PersonalCombatSide::Right), "invalid personal combat side"));
        if (!ValidPersonalCombatCommand(c))
            throw std::invalid_argument("invalid personal combat command");
    } else if (j.contains("personal_action") || j.contains("personal_side")) {
        throw std::invalid_argument("personal combat fields require a personal combat command");
    }
    c.officer_order = OfficerOrderAction::None;
    if (c.kind == CommandKind::OfficerOrder) {
        c.officer_order = j.at("officer_order").get<OfficerOrderAction>();
        if (!IsOfficerOrderAction(c.officer_order) || !c.unit || !c.regiment)
            throw std::invalid_argument("invalid officer order command");
    } else if (j.contains("officer_order")) {
        throw std::invalid_argument("officer order action requires an officer order command");
    }
    c.sample_tick = j.value("sample_tick", defaults.sample_tick);
    c.command_task = j.value("command_task", defaults.command_task);
    c.skirmishers_enabled = j.value("skirmishers_enabled", defaults.skirmishers_enabled);
    c.follow_enabled = c.kind == CommandKind::SetRegimentFollowing &&
                       j.at("follow_enabled").get<bool>();
    c.follow_position = j.value("follow_position", defaults.follow_position);
    c.rear_rank_march = j.value("rear_rank_march", false);
    c.rank_priority = c.kind == CommandKind::SetRankPriority
        ? j.at("rank_priority").get<RankPriority>() : defaults.rank_priority;
    c.stationary_threat_facing = c.kind == CommandKind::SetStationaryThreatFacing
        ? j.at("stationary_threat_facing").get<bool>() : defaults.stationary_threat_facing;
    c.manual_power_ring_team = c.kind == CommandKind::SetMagicCircleAutomation && j.contains("manual_power_ring_team")
        ? std::optional(j.at("manual_power_ring_team").get<int32_t>()) : std::nullopt;
    c.stationary_death_ring_team = c.kind == CommandKind::SetMagicCircleAutomation &&
            j.contains("stationary_death_ring_team")
        ? std::optional(j.at("stationary_death_ring_team").get<int32_t>()) : std::nullopt;
    c.fire_directive = c.kind == CommandKind::SetRegimentFireDirective
        ? j.at("fire_directive").get<RegimentFireDirective>() : defaults.fire_directive;
    c.battery_deployed = c.kind == CommandKind::SetRegimentBatteryDeployed
        ? j.at("battery_deployed").get<bool>() : defaults.battery_deployed;
    c.siege_segment = j.value("siege_segment", defaults.siege_segment);
    c.flight_altitude = c.kind == CommandKind::SetFlightAltitude
        ? FlightAltitude(ReadJsonUnsigned(j.at("flight_altitude"), uint8_t(FlightAltitude::High),
                                           "invalid Pegasus flight altitude"))
        : FlightAltitude::Ground;
    c.spell = c.kind == CommandKind::CastSpell ? j.at("spell").get<SpellKind>() : defaults.spell;
    c.spell_boost = j.contains("spell_boost")
        ? SpellBoost(ReadJsonUnsigned(j.at("spell_boost"), uint8_t(SpellBoost::AreaWidth), "invalid spell boost"))
        : defaults.spell_boost;
    c.spell_option = j.contains("spell_option")
        ? SpellOption(ReadJsonUnsigned(j.at("spell_option"), uint8_t(SpellOption::TimeWindsRanged), "invalid spell option"))
        : defaults.spell_option;
    c.spell_extra_mana = j.value("spell_extra_mana", defaults.spell_extra_mana);
    c.spell_additional_range_mana = j.value("spell_additional_range_mana", defaults.spell_additional_range_mana);
}
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(CommandEnvelope, tick, sequence, command)
inline void to_json(nlohmann::json &j, const BattleEvent &e) {
    j = {{"id", e.id}, {"tick", e.tick}, {"kind", e.kind}, {"source", e.source}, {"target", e.target},
         {"regiment", e.regiment}, {"amount", e.amount}, {"reason", e.reason}, {"due_tick", e.due_tick},
         {"hit", e.hit}, {"projectile", e.projectile}, {"cause", e.cause}, {"aspect", e.aspect},
         {"high_arc", e.high_arc}};
    if (e.aim_point)
        j["aim_point"] = *e.aim_point;
    if (e.siege_segment)
        j["siege_segment"] = e.siege_segment;
    if (e.siege_tower)
        j["siege_tower"] = e.siege_tower;
    if (e.personal_result != PersonalCombatResult::None) {
        j["personal_result"] = uint8_t(e.personal_result);
        j["personal_side"] = uint8_t(e.personal_side);
    }
    if (e.deed != HeroicDeed::None)
        j["deed"] = e.deed;
    if (e.officer_order != OfficerOrderAction::None)
        j["officer_order"] = e.officer_order;
}
inline void from_json(const nlohmann::json &j, BattleEvent &e) {
    e.id = j.value("id", EventId{});
    e.tick = j.value("tick", Tick{});
    e.kind = EventKind(ReadJsonUnsigned(j.value("kind", nlohmann::json(0)),
                                        uint8_t(EventKind::HeroicDeed), "invalid event kind"));
    e.source = j.value("source", UnitId{});
    e.target = j.value("target", UnitId{});
    e.regiment = j.value("regiment", RegimentId{});
    e.amount = j.value("amount", 0.f);
    e.reason = j.value("reason", std::string{});
    e.due_tick = j.value("due_tick", Tick{});
    e.hit = j.value("hit", false);
    e.projectile = j.value("projectile", false);
    e.cause = j.value("cause", EventId{});
    e.aspect = j.value("aspect", AttackAspect::Front);
    e.high_arc = j.value("high_arc", false);
    e.siege_segment = j.value("siege_segment", uint32_t{});
    e.siege_tower = j.value("siege_tower", uint32_t{});
    e.personal_result = j.contains("personal_result")
        ? PersonalCombatResult(ReadJsonUnsigned(j.at("personal_result"), uint8_t(PersonalCombatResult::Stagger),
                                               "invalid personal combat event"))
        : PersonalCombatResult::None;
    e.personal_side = j.contains("personal_side")
        ? PersonalCombatSide(ReadJsonUnsigned(j.at("personal_side"), uint8_t(PersonalCombatSide::Right),
                                             "invalid personal combat event side"))
        : PersonalCombatSide::Center;
    e.officer_order = j.value("officer_order", OfficerOrderAction::None);
    if ((e.kind == EventKind::OfficerOrder && (!IsOfficerOrderAction(e.officer_order) || !e.source ||
                                             !e.regiment || e.source == e.target)) ||
        (j.contains("officer_order") && (!IsOfficerOrderAction(e.officer_order) ||
            (e.kind != EventKind::OfficerOrder && e.kind != EventKind::CommandRejected))))
        throw std::invalid_argument("invalid officer order event");
    e.deed = HeroicDeed(ReadJsonUnsigned(j.value("deed", nlohmann::json(0)),
                                          uint8_t(HeroicDeed::SoulHarvest), "invalid deed"));
    const bool heroic = e.kind == EventKind::HeroicDeed;
    if (heroic != (e.deed != HeroicDeed::None) || (heroic && (!e.source || !j.contains("aim_point") || e.projectile)))
        throw std::invalid_argument("invalid heroic event");
    const bool standard_event = e.kind >= EventKind::StandardDropped && e.kind <= EventKind::StandardRecovered;
    if (standard_event && (!e.source || !e.target || !e.regiment || e.projectile || !j.contains("aim_point")))
        throw std::invalid_argument("invalid standard event");
    e.aim_point.reset();
    if (const auto point = j.find("aim_point"); point != j.end()) {
        e.aim_point = point->get<Vec3>();
        const bool structure_event = e.siege_segment &&
            (e.kind == EventKind::SiegeDamaged || e.kind == EventKind::SiegeBreached ||
             (e.kind == EventKind::Miss && e.projectile));
        const bool tower_impact = e.siege_tower && !e.siege_segment && e.projectile &&
            (e.kind == EventKind::Hit || e.kind == EventKind::Miss);
        const bool harvest = e.kind == EventKind::GraveManaHarvested && e.source && e.target && !e.projectile;
        if (!Finite(*e.aim_point) ||
            (!heroic && !standard_event && !harvest && (e.target ||
             (!structure_event && !tower_impact && (e.kind != EventKind::AttackLaunched || !e.projectile)))))
            throw std::invalid_argument("invalid event aim point");
    }
}
inline void to_json(nlohmann::json &j, PersonalCombatResult value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, PersonalCombatResult &value) {
    value = PersonalCombatResult(ReadJsonUnsigned(j, uint8_t(PersonalCombatResult::Stagger),
                                                  "invalid personal combat result"));
}
inline void to_json(nlohmann::json &j, PersonalCombatSide value) { j = uint8_t(value); }
inline void from_json(const nlohmann::json &j, PersonalCombatSide &value) {
    value = PersonalCombatSide(ReadJsonUnsigned(j, uint8_t(PersonalCombatSide::Right), "invalid personal combat side"));
}
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(PersonalStrikeIntent, result, side, aim_yaw, target)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(PersonalCombatState, charge_start, strike_ready_tick,
    heavy_recovery_until, perfect_parry_until, counter_target, counter_until, dodge_direction, dodge_until,
    dodge_ready_tick, shove_ready_tick, cry_until, cry_ready_tick, stagger_until, queued_strike)
inline void to_json(nlohmann::json &j, const UnitState &u) {
    j = static_cast<const UnitSpec &>(u);
    j["alive"] = u.alive;
    if (u.magic_mana_adjustment)
        j["magic_mana_adjustment"] = u.magic_mana_adjustment;
    if (u.soul_lantern_spent_cycle)
        j["soul_lantern_spent_cycle"] = u.soul_lantern_spent_cycle;
    if (u.shaman_mana_spent_cycle)
        j["shaman_mana_spent_cycle"] = u.shaman_mana_spent_cycle;
    if (u.time_returned)
        j["time_returned"] = true;
    if (u.time_skiff_climb_until)
        j["time_skiff_climb_until"] = u.time_skiff_climb_until;
    if (u.melee_threat) {
        j["melee_threat"] = u.melee_threat;
        j["melee_threat_until"] = u.melee_threat_until;
    }
    if (u.perfect_reply_until)
        j["perfect_reply_until"] = u.perfect_reply_until;
    if (u.officer_defeat_counted)
        j["officer_defeat_counted"] = true;
    if (u.dragon_wounds != DragonWounds{}) {
        const auto &wounds = u.dragon_wounds;
        j["dragon_wounds"] = {{"head", wounds.head}, {"torso", wounds.torso},
            {"forelegs", wounds.forelegs}, {"wings", wounds.wings}, {"tail", wounds.tail}};
    }
    if (u.fortress_descending)
        j["fortress_descending"] = true;
    if (u.fallen_magic_tick)
        j["fallen_magic_tick"] = u.fallen_magic_tick;
    j["control"] = u.control;
    j["slot"] = u.slot;
    j["slot_index"] = u.slot_index;
    j["ready_tick"] = u.ready_tick;
    j["desired_velocity"] = u.desired_velocity;
    if (u.rear_rank_march)
        j["rear_rank_march"] = true;
    j["attack_target"] = u.attack_target;
    j["dagger_drawn"] = u.dagger_drawn;
    j["skirmisher"] = u.skirmisher;
    j["skirmisher_returning"] = u.skirmisher_returning;
    j["bypassing"] = u.bypassing;
    if (u.melee_bypass_side)
        j["melee_bypass_side"] = u.melee_bypass_side;
    if (u.melee_bypass_retry_tick)
        j["melee_bypass_retry_tick"] = u.melee_bypass_retry_tick;
    j["dagger_ready_tick"] = u.dagger_ready_tick;
    j["contact_travel"] = u.contact_travel;
    if (u.jump_started_tick) {
        j["jump_started_tick"] = u.jump_started_tick;
        j["jump_base_z"] = u.jump_base_z;
    }
    if (u.parry_ready_tick) {
        j["parry_until"] = u.parry_until;
        j["parry_ready_tick"] = u.parry_ready_tick;
        j["parry_yaw"] = u.parry_yaw;
    }
    if (u.personal_combat != PersonalCombatState{})
        j["personal_combat"] = u.personal_combat;
    if (u.ammunition)
        j["ammunition_remaining"] = u.ammunition_remaining;
    if (u.ranged_ready_tick)
        j["ranged_ready_tick"] = u.ranged_ready_tick;
    if (u.kneeling_fire_tick)
        j["kneeling_fire_tick"] = u.kneeling_fire_tick;
    if (u.field_gun_deploy_until)
        j["field_gun_deploy_until"] = u.field_gun_deploy_until;
    if (u.rout_waypoint)
        j["rout_waypoint"] = u.rout_waypoint;
}
inline void from_json(const nlohmann::json &j, UnitState &u) {
    const UnitState defaults;
    static_cast<UnitSpec &>(u) = j.get<UnitSpec>();
    u.alive = j.value("alive", defaults.alive);
    u.magic_mana_adjustment = j.value("magic_mana_adjustment", int64_t{0});
    u.soul_lantern_spent_cycle = j.value("soul_lantern_spent_cycle", Tick{0});
    u.shaman_mana_spent_cycle = 0;
    if (const auto cycle = j.find("shaman_mana_spent_cycle"); cycle != j.end())
        u.shaman_mana_spent_cycle = ReadJsonUnsigned(*cycle, std::numeric_limits<Tick>::max(), "invalid shaman mana cycle");
    u.time_returned = j.value("time_returned", false);
    u.time_skiff_climb_until = j.value("time_skiff_climb_until", Tick{});
    u.melee_threat = j.value("melee_threat", UnitId{});
    u.melee_threat_until = j.value("melee_threat_until", Tick{});
    u.perfect_reply_until = j.value("perfect_reply_until", Tick{});
    u.officer_defeat_counted = j.value("officer_defeat_counted", false);
    u.dragon_wounds = {};
    if (const auto wounds = j.find("dragon_wounds"); wounds != j.end()) {
        const auto read_count = [&](const char *name, uint8_t maximum) {
            return uint8_t(ReadJsonUnsigned(wounds->at(name), maximum, "invalid dragon wound count"));
        };
        u.dragon_wounds = {read_count("head", 1), read_count("torso", u.dragon_body_wound_limit),
            read_count("forelegs", 2), read_count("wings", 2), read_count("tail", 1)};
    }
    u.fortress_descending = j.value("fortress_descending", false);
    u.fallen_magic_tick = 0;
    if (const auto tick = j.find("fallen_magic_tick"); tick != j.end())
        u.fallen_magic_tick = ReadJsonUnsigned(*tick, std::numeric_limits<Tick>::max(), "invalid fallen tick");
    u.control = j.value("control", defaults.control);
    u.slot = j.value("slot", defaults.slot);
    u.slot_index = j.value("slot_index", defaults.slot_index);
    u.ready_tick = j.value("ready_tick", defaults.ready_tick);
    u.desired_velocity = j.value("desired_velocity", defaults.desired_velocity);
    u.rear_rank_march = j.value("rear_rank_march", false);
    u.attack_target = j.value("attack_target", defaults.attack_target);
    u.dagger_drawn = j.value("dagger_drawn", defaults.dagger_drawn);
    u.skirmisher = j.value("skirmisher", defaults.skirmisher);
    u.skirmisher_returning = j.value("skirmisher_returning", defaults.skirmisher_returning);
    u.bypassing = j.value("bypassing", defaults.bypassing);
    u.melee_bypass_side = 0;
    if (const auto side = j.find("melee_bypass_side"); side != j.end()) {
        u.melee_bypass_side = side->is_number_integer() && !side->is_number_unsigned() && side->get<int64_t>() == -1
            ? int8_t{-1} : int8_t(ReadJsonUnsigned(*side, 1, "invalid melee bypass side"));
    }
    u.melee_bypass_retry_tick = 0;
    if (const auto retry = j.find("melee_bypass_retry_tick"); retry != j.end())
        u.melee_bypass_retry_tick = ReadJsonUnsigned(*retry, std::numeric_limits<Tick>::max(), "invalid melee bypass tick");
    u.dagger_ready_tick = j.value("dagger_ready_tick", defaults.dagger_ready_tick);
    u.contact_travel = j.value("contact_travel", defaults.contact_travel);
    u.jump_started_tick = j.value("jump_started_tick", defaults.jump_started_tick);
    u.jump_base_z = j.value("jump_base_z", defaults.jump_base_z);
    u.parry_until = j.value("parry_until", defaults.parry_until);
    u.parry_ready_tick = j.value("parry_ready_tick", defaults.parry_ready_tick);
    u.parry_yaw = j.value("parry_yaw", defaults.parry_yaw);
    u.personal_combat = j.value("personal_combat", defaults.personal_combat);
    u.ammunition_remaining = defaults.ammunition_remaining;
    u.ranged_ready_tick = j.value("ranged_ready_tick", defaults.ranged_ready_tick);
    u.kneeling_fire_tick = defaults.kneeling_fire_tick;
    if (const auto tick = j.find("kneeling_fire_tick"); tick != j.end())
        u.kneeling_fire_tick = ReadJsonUnsigned(*tick, std::numeric_limits<Tick>::max(), "invalid kneeling fire tick");
    u.field_gun_deploy_until = j.value("field_gun_deploy_until", defaults.field_gun_deploy_until);
    u.rout_waypoint = j.value("rout_waypoint", defaults.rout_waypoint);
    if (const auto count = j.find("ammunition_remaining"); count != j.end())
        u.ammunition_remaining = uint32_t(ReadJsonUnsigned(*count, std::numeric_limits<uint32_t>::max(),
                                                          "invalid ammunition_remaining"));
}
inline void to_json(nlohmann::json &j, const MarchLane &lane) {
    j = {{"waypoint", lane.waypoint}, {"goal", lane.goal}, {"order", lane.order},
         {"stalled_seconds", lane.stalled_seconds}, {"detour", lane.detour}, {"next", lane.next},
         {"recovery_attempts", lane.recovery_attempts}};
    if (lane.yield_to)
        j["yield_to"] = lane.yield_to;
}
inline void from_json(const nlohmann::json &j, MarchLane &lane) {
    j.at("waypoint").get_to(lane.waypoint);
    j.at("goal").get_to(lane.goal);
    j.at("order").get_to(lane.order);
    j.at("stalled_seconds").get_to(lane.stalled_seconds);
    const auto &detour = j.at("detour");
    if (!detour.is_array() || detour.size() > MarchLane::YieldDetourPoints)
        throw std::invalid_argument("invalid march detour");
    detour.get_to(lane.detour);
    lane.next = size_t(ReadJsonUnsigned(j.at("next"), MarchLane::YieldDetourPoints,
                                        "invalid march detour point index"));
    lane.recovery_attempts = uint8_t(ReadJsonUnsigned(j.at("recovery_attempts"), MarchLane::MaxAttempts,
                                                       "invalid march recovery attempt count"));
    lane.yield_to = j.value("yield_to", RegimentId{});
}
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ArtillerySupply, pose, status, route, waypoint, replan_tick, destination)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(FortressTransit, segment, order, entry, exit, destination,
                                   best_remaining_m, progress_tick)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(HeroSupport, push_until, march_until, ready_tick, volley_until,
                                   holding_since, volley_leader, holder, fallen_bearer, fall_point, hold_until,
                                   reserve_used)
inline void to_json(nlohmann::json &j, const OfficerOrderState &state) {
    j = {{"action", state.action}, {"issuer", state.issuer}, {"standard", state.standard},
         {"movement_order", state.movement_order}, {"started_tick", state.started_tick},
         {"active_until", state.active_until}, {"started_follow", state.started_follow},
         {"ready_ticks", state.ready_ticks}};
}
inline void from_json(const nlohmann::json &j, OfficerOrderState &state) {
    const auto tick = [](const nlohmann::json &value) {
        return ReadJsonUnsigned(value, std::numeric_limits<Tick>::max(), "invalid officer order tick");
    };
    state.action = j.at("action").get<OfficerOrderAction>();
    state.issuer = j.at("issuer").get<UnitId>();
    state.standard = j.at("standard").get<UnitId>();
    state.movement_order = j.at("movement_order").get<OrderId>();
    state.started_tick = tick(j.at("started_tick"));
    state.active_until = tick(j.at("active_until"));
    state.started_follow = j.at("started_follow").get<bool>();
    const auto &ready = j.at("ready_ticks");
    if (!ready.is_array() || ready.size() != OfficerOrderCount)
        throw std::invalid_argument("invalid officer order cooldown count");
    for (size_t i = 0; i < state.ready_ticks.size(); ++i)
        state.ready_ticks[i] = tick(ready[i]);
}
inline void to_json(nlohmann::json &j, const PersonalOrder &p) {
    j = {{"revision", p.revision}, {"officer", p.officer}, {"order", p.order},
         {"completion", uint8_t(p.completion)}, {"end", uint8_t(p.end)}, {"objective", p.objective}};
}
inline void from_json(const nlohmann::json &j, PersonalOrder &p) {
    p.revision = j.at("revision").get<command::IssueRevision>();
    p.officer = j.at("officer").get<UnitId>();
    p.order = j.at("order").get<OrderId>();
    p.completion = PersonalCompletion(ReadJsonUnsigned(j.at("completion"), uint8_t(PersonalCompletion::Hold),
                                                       "invalid personal order completion"));
    p.end = PersonalOrderEnd(ReadJsonUnsigned(j.at("end"), uint8_t(PersonalOrderEnd::Dispersed),
                                              "invalid personal order end"));
    p.objective = j.at("objective").get<Vec3>();
}
inline void to_json(nlohmann::json &j, const RegimentState &r) {
    j = static_cast<const RegimentSpec &>(r);
    if (r.flight_altitude != FlightAltitude::Ground)
        j["flight_altitude"] = r.flight_altitude;
    if (r.manual_flight_control)
        j["manual_flight_control"] = true;
    if (r.hero != HeroSupport{})
        j["hero"] = r.hero;
    if (r.officer_order != OfficerOrderState{})
        j["officer_order"] = r.officer_order;
    j["units"] = r.units;
    j["slots"] = r.slots;
    j["route"] = r.route;
    j["waypoint"] = r.waypoint;
    if (r.march_corridor)
        j["march_corridor"] = {{"deploy_columns", r.march_corridor->deploy_columns},
                               {"forming", r.march_corridor->forming}};
    if (r.march_lane)
        j["march_lane"] = *r.march_lane;
    if (r.fortress_transit)
        j["fortress_transit"] = *r.fortress_transit;
    if (r.siege_assault_release)
        j["siege_assault_release"] = *r.siege_assault_release;
    if (r.siege_firing_post)
        j["siege_firing_post"] = *r.siege_firing_post;
    if (r.artillery_supply)
        j["artillery_supply"] = *r.artillery_supply;
    if (r.siege_target)
        j["siege_target"] = r.siege_target;
    if (r.retreat_waypoint)
        j["retreat_waypoint"] = *r.retreat_waypoint;
    j["order"] = r.order ? nlohmann::json(*r.order) : nlohmann::json(nullptr);
    j["initial_count"] = r.initial_count;
    j["panic"] = r.panic;
    j["calm_counter"] = r.calm_counter;
    j["last_damage_tick"] = r.last_damage_tick;
    if (r.last_hostile_shot_tick)
        j["last_hostile_shot_tick"] = r.last_hostile_shot_tick;
    if (r.artillery_pressure > 0.f)
        j["artillery_pressure"] = r.artillery_pressure;
    j["decision_tick"] = r.decision_tick;
    j["decision_until"] = r.decision_until;
    j["ai_action"] = r.ai_action;
    j["ai_target"] = r.ai_target;
    if (r.rank_priority != RankPriority::Automatic)
        j["rank_priority"] = r.rank_priority;
    if (r.rank_layout != RankPriority::Automatic)
        j["rank_layout"] = r.rank_layout;
    if (r.fire_discipline != FireDiscipline::AtWill)
        j["fire_discipline"] = r.fire_discipline;
    if (IsFireDesignation(r.fire_directive.mode))
        j["fire_directive"] = r.fire_directive;
    if (r.manual_fire_control)
        j["manual_fire_control"] = true;
    if (r.staff_fire_target)
        j["staff_fire_target"] = r.staff_fire_target;
    if (r.battery_limbered)
        j["battery_limbered"] = true;
    j["panic_loss_count"] = r.panic_loss_count;
    j["melee_engaged"] = r.melee_engaged;
    j["skirmishers_enabled"] = r.skirmishers_enabled;
    j["morale"] = r.morale;
    j["cohesion"] = r.cohesion;
    j["fatigue"] = r.fatigue;
    j["disordered"] = r.disordered;
    if (r.command_rank_released)
        j["command_rank_released"] = true;
    if (r.following_officer) {
        j["following_officer"] = r.following_officer;
        j["follow_replan_tick"] = r.follow_replan_tick;
        if (r.follow_position != RegimentFollowPosition::BehindOfficer)
            j["follow_position"] = r.follow_position;
    }
    if (r.cavalry_phase != CavalryPhase::None)
        j["cavalry_phase"] = uint8_t(r.cavalry_phase);
    if (r.cavalry_target)
        j["cavalry_target"] = r.cavalry_target;
    if (r.pursuit_target)
        j["pursuit_target"] = r.pursuit_target;
    if (r.melee_opponent)
        j["melee_opponent"] = r.melee_opponent;
    if (r.charge_runup_m)
        j["charge_runup_m"] = r.charge_runup_m;
    if (r.cavalry_phase_until)
        j["cavalry_phase_until"] = r.cavalry_phase_until;
    if (r.brace_ready_tick)
        j["brace_ready_tick"] = r.brace_ready_tick;
    if (r.pursuit_check_tick)
        j["pursuit_check_tick"] = r.pursuit_check_tick;
    if (r.separate_since)
        j["separate_since"] = r.separate_since;
    if (r.contact_end_tick)
        j["contact_end_tick"] = r.contact_end_tick;
    if (r.march_launch_age)
        j["march_launch_age"] = r.march_launch_age;
    if (r.melee_shock_contact_tick)
        j["melee_shock_contact_tick"] = r.melee_shock_contact_tick;
    if (r.last_melee_shock_tick)
        j["last_melee_shock_tick"] = r.last_melee_shock_tick;
    if (r.melee_contact_since)
        j["melee_contact_since"] = r.melee_contact_since;
    if (r.melee_recovery_until)
        j["melee_recovery_until"] = r.melee_recovery_until;
    if (r.ranged_gap_since)
        j["ranged_gap_since"] = r.ranged_gap_since;
    if (r.braced)
        j["braced"] = r.braced;
    if (r.discipline_window_count)
        j["discipline_window_count"] = r.discipline_window_count;
    if (r.discipline_window_until)
        j["discipline_window_until"] = r.discipline_window_until;
    if (r.breach_rearm_tick)
        j["breach_rearm_tick"] = r.breach_rearm_tick;
    if (r.ranged_losses)
        j["ranged_losses"] = r.ranged_losses;
    if (r.melee_losses)
        j["melee_losses"] = r.melee_losses;
    if (r.melee_kills)
        j["melee_kills"] = r.melee_kills;
    if (r.ranged_checked)
        j["ranged_checked"] = r.ranged_checked;
    if (r.rear_checked)
        j["rear_checked"] = r.rear_checked;
    if (r.retreat_overlap)
        j["retreat_overlap"] = r.retreat_overlap;
    if (r.cannot_rally)
        j["cannot_rally"] = r.cannot_rally;
    if (r.melee_attack_aspects)
        j["melee_attack_aspects"] = r.melee_attack_aspects;
    if (r.rout_direction != Vec3{})
        j["rout_direction"] = r.rout_direction;
    if (r.individual_routing) {
        j["individual_routing"] = true;
        j["rout_to_rally"] = r.rout_to_rally;
        j["rout_progress_tick"] = r.rout_progress_tick;
    }
    if (r.personal_order)
        j["personal_order"] = *r.personal_order;
}
inline void from_json(const nlohmann::json &j, RegimentState &r) {
    static_cast<RegimentSpec &>(r) = j.get<RegimentSpec>();
    r.flight_altitude = FlightAltitude::Ground;
    if (const auto altitude = j.find("flight_altitude"); altitude != j.end())
        r.flight_altitude = FlightAltitude(ReadJsonUnsigned(*altitude, uint8_t(FlightAltitude::High),
                                                            "invalid Pegasus flight altitude"));
    r.manual_flight_control = j.value("manual_flight_control", false);
    r.hero = j.value("hero", HeroSupport{});
    r.officer_order = j.value("officer_order", OfficerOrderState{});
    r.personal_order = j.value("personal_order", std::optional<PersonalOrder>{});
    r.artillery_supply.reset();
    if (const auto cart = j.find("artillery_supply"); cart != j.end())
        r.artillery_supply = cart->get<ArtillerySupply>();
    r.siege_target = j.value("siege_target", uint32_t{});
    r.units = j.at("units").get<std::vector<UnitId>>();
    r.slots = j.at("slots").get<std::vector<Pose>>();
    r.route = j.at("route").get<std::vector<Pose>>();
    r.waypoint = j.at("waypoint").get<size_t>();
    r.march_corridor.reset();
    if (const auto corridor = j.find("march_corridor"); corridor != j.end())
        r.march_corridor = MarchCorridor{
            uint32_t(ReadJsonUnsigned(corridor->at("deploy_columns"), UINT32_MAX, "invalid corridor deployment width")),
            corridor->at("forming").get<bool>()};
    r.march_lane.reset();
    if (const auto lane = j.find("march_lane"); lane != j.end())
        r.march_lane = lane->get<MarchLane>();
    r.fortress_transit.reset();
    if (const auto transit = j.find("fortress_transit"); transit != j.end())
        r.fortress_transit = transit->get<FortressTransit>();
    r.siege_assault_release.reset();
    if (const auto release = j.find("siege_assault_release"); release != j.end())
        r.siege_assault_release = release->get<Tick>();
    r.siege_firing_post.reset();
    if (const auto post = j.find("siege_firing_post"); post != j.end())
        r.siege_firing_post = post->get<Pose>();
    if (j.contains("retreat_waypoint"))
        r.retreat_waypoint = j.at("retreat_waypoint").get<Vec3>();
    if (!j.at("order").is_null())
        r.order = j.at("order").get<Order>();
    r.initial_count = j.at("initial_count");
    r.panic = j.at("panic");
    r.calm_counter = j.at("calm_counter");
    r.last_damage_tick = j.at("last_damage_tick");
    r.artillery_pressure = j.value("artillery_pressure", 0.f);
    r.last_hostile_shot_tick = 0;
    if (const auto shot = j.find("last_hostile_shot_tick"); shot != j.end())
        r.last_hostile_shot_tick = ReadJsonUnsigned(*shot, std::numeric_limits<Tick>::max(),
                                                    "invalid last_hostile_shot_tick");
    r.decision_tick = j.at("decision_tick");
    r.decision_until = j.at("decision_until");
    r.ai_action = j.at("ai_action");
    r.ai_target = j.at("ai_target");
    r.rank_priority = j.value("rank_priority", RankPriority::Automatic);
    r.rank_layout = j.value("rank_layout", RankPriority::Automatic);
    r.fire_discipline = j.value("fire_discipline", FireDiscipline::AtWill);
    r.fire_directive = j.value("fire_directive", RegimentFireDirective{});
    r.manual_fire_control = j.value("manual_fire_control", false);
    r.staff_fire_target = j.value("staff_fire_target", RegimentId{});
    r.battery_limbered = j.value("battery_limbered", false);
    r.panic_loss_count = j.at("panic_loss_count");
    r.melee_engaged = j.value("melee_engaged", false);
    r.skirmishers_enabled = j.value("skirmishers_enabled", false);
    r.morale = j.value("morale", 1.f);
    r.cohesion = j.value("cohesion", 1.f);
    r.fatigue = j.value("fatigue", 0.f);
    r.disordered = j.value("disordered", false);
    r.command_rank_released = j.value("command_rank_released", false);
    r.following_officer = j.value("following_officer", UnitId{});
    r.follow_replan_tick = j.value("follow_replan_tick", Tick{});
    r.follow_position = j.value("follow_position", RegimentFollowPosition::BehindOfficer);
    r.cavalry_phase = CavalryPhase::None;
    if (const auto phase = j.find("cavalry_phase"); phase != j.end())
        r.cavalry_phase = CavalryPhase(ReadJsonUnsigned(*phase, uint8_t(CavalryPhase::Reform),
                                                        "invalid cavalry_phase"));
    r.cavalry_target = j.value("cavalry_target", RegimentId{});
    r.pursuit_target = j.value("pursuit_target", RegimentId{});
    r.melee_opponent = j.value("melee_opponent", RegimentId{});
    r.charge_runup_m = j.value("charge_runup_m", 0.f);
    r.cavalry_phase_until = j.value("cavalry_phase_until", Tick{});
    r.brace_ready_tick = j.value("brace_ready_tick", Tick{});
    r.pursuit_check_tick = j.value("pursuit_check_tick", Tick{});
    r.separate_since = j.value("separate_since", Tick{});
    r.contact_end_tick = j.value("contact_end_tick", Tick{});
    r.march_launch_age = j.value("march_launch_age", 0.f);
    r.melee_contact_since = j.value("melee_contact_since", Tick{});
    r.melee_shock_contact_tick = j.value("melee_shock_contact_tick", Tick{});
    r.last_melee_shock_tick = j.value("last_melee_shock_tick", Tick{});
    r.melee_recovery_until = j.value("melee_recovery_until", Tick{});
    r.ranged_gap_since = j.value("ranged_gap_since", Tick{});
    r.braced = j.value("braced", false);
    r.discipline_window_count = j.value("discipline_window_count", uint64_t{});
    r.discipline_window_until = j.value("discipline_window_until", Tick{});
    r.breach_rearm_tick = j.value("breach_rearm_tick", Tick{});
    r.ranged_losses = j.value("ranged_losses", uint32_t{});
    r.melee_losses = j.value("melee_losses", uint32_t{});
    r.melee_kills = j.value("melee_kills", uint32_t{});
    r.ranged_checked = j.value("ranged_checked", false);
    r.rear_checked = j.value("rear_checked", false);
    r.retreat_overlap = j.value("retreat_overlap", false);
    r.cannot_rally = j.value("cannot_rally", false);
    r.melee_attack_aspects = 0;
    if (const auto aspects = j.find("melee_attack_aspects"); aspects != j.end())
        r.melee_attack_aspects = uint8_t(ReadJsonUnsigned(*aspects, 3, "invalid melee_attack_aspects"));
    r.rout_direction = j.value("rout_direction", Vec3{});
    r.individual_routing = j.value("individual_routing", false);
    r.rout_to_rally = j.value("rout_to_rally", false);
    r.rout_progress_tick = j.value("rout_progress_tick", Tick{});
}
inline void to_json(nlohmann::json &j, const PendingAttack &a) {
    j = {{"id", a.id}, {"source", a.source}, {"target", a.target}, {"due_tick", a.due_tick}, {"damage", a.damage},
         {"hit", a.hit}, {"range_m", a.range_m}, {"projectile", a.projectile}};
    if (a.charge)
        j["charge"] = true;
    if (a.pursuit)
        j["pursuit"] = true;
    if (a.round_shot)
        j["round_shot"] = {{"origin", a.round_shot->origin}, {"aim", a.round_shot->aim}};
    if (a.officer_arrow)
        j["officer_arrow"] = {{"origin", a.officer_arrow->origin}, {"aim", a.officer_arrow->aim}};
    if (a.siege_segment)
        j["siege_segment"] = a.siege_segment;
    if (a.siege_tower)
        j["siege_tower"] = a.siege_tower;
    if (a.player_launched)
        j["player_launched"] = true;
    if (a.personal_result != PersonalCombatResult::None) {
        j["personal_result"] = a.personal_result;
        j["personal_side"] = a.personal_side;
        j["personal_aim_yaw"] = a.personal_aim_yaw;
        j["personal_power"] = a.personal_power;
    }
}
inline void from_json(const nlohmann::json &j, PendingAttack &a) {
    const PendingAttack defaults;
    a.id = j.value("id", defaults.id);
    a.source = j.value("source", defaults.source);
    a.target = j.value("target", defaults.target);
    a.due_tick = j.value("due_tick", defaults.due_tick);
    a.damage = j.value("damage", defaults.damage);
    a.hit = j.value("hit", defaults.hit);
    a.range_m = j.value("range_m", defaults.range_m);
    a.projectile = j.value("projectile", defaults.projectile);
    a.charge = j.value("charge", defaults.charge);
    a.pursuit = j.value("pursuit", defaults.pursuit);
    a.siege_segment = j.value("siege_segment", defaults.siege_segment);
    a.siege_tower = j.value("siege_tower", defaults.siege_tower);
    a.player_launched = j.value("player_launched", false);
    a.personal_result = j.value("personal_result", defaults.personal_result);
    a.personal_side = j.value("personal_side", defaults.personal_side);
    a.personal_aim_yaw = j.value("personal_aim_yaw", defaults.personal_aim_yaw);
    a.personal_power = j.value("personal_power", defaults.personal_power);
    a.round_shot.reset();
    if (const auto shot = j.find("round_shot"); shot != j.end())
        a.round_shot = RoundShotTrajectory{shot->at("origin").get<Vec3>(), shot->at("aim").get<Vec3>()};
    a.officer_arrow.reset();
    if (const auto arrow = j.find("officer_arrow"); arrow != j.end())
        a.officer_arrow = OfficerArrowTrajectory{arrow->at("origin").get<Vec3>(), arrow->at("aim").get<Vec3>()};
}
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SmokeCloud, center, radius_m, expires_tick)
inline void to_json(nlohmann::json &j, const SiegeSegmentState &s) {
    j = {{"remaining_hits", s.remaining_hits}};
    if (s.gate_capture_ticks)
        j["gate_capture_ticks"] = s.gate_capture_ticks;
}
inline void from_json(const nlohmann::json &j, SiegeSegmentState &s) {
    j.at("remaining_hits").get_to(s.remaining_hits);
    s.gate_capture_ticks = j.value("gate_capture_ticks", 0u);
}
inline void to_json(nlohmann::json &j, const SiegeEquipmentState &equipment) {
    j = {{"kind", equipment.kind}, {"phase", equipment.phase}, {"pose", equipment.pose},
         {"crew_regiment", equipment.crew_regiment}, {"crew", equipment.crew},
         {"phase_started", equipment.phase_started}, {"impact_tick", equipment.impact_tick},
         {"siege_segment", equipment.siege_segment}};
    if (equipment.approach_order)
        j["approach_order"] = equipment.approach_order;
    if (equipment.withdrawal_target)
        j["withdrawal_target"] = *equipment.withdrawal_target;
    if (equipment.outer_landing)
        j["outer_landing"] = *equipment.outer_landing;
}
inline void from_json(const nlohmann::json &j, SiegeEquipmentState &equipment) {
    j.at("kind").get_to(equipment.kind);
    j.at("phase").get_to(equipment.phase);
    j.at("pose").get_to(equipment.pose);
    j.at("crew_regiment").get_to(equipment.crew_regiment);
    j.at("crew").get_to(equipment.crew);
    j.at("phase_started").get_to(equipment.phase_started);
    j.at("impact_tick").get_to(equipment.impact_tick);
    j.at("siege_segment").get_to(equipment.siege_segment);
    equipment.approach_order = j.value("approach_order", OrderId{});
    equipment.withdrawal_target =
        j.contains("withdrawal_target") ? std::optional(j.at("withdrawal_target").get<Pose>()) : std::nullopt;
    equipment.outer_landing =
        j.contains("outer_landing") ? std::optional(j.at("outer_landing").get<Vec3>()) : std::nullopt;
}
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SiegeMantletState, pose, regiment, pushers)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SiegeTowerBoarder, unit, phase)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SiegeTowerState, pose, landing, regiment, passengers,
                                               phase, phase_started, remaining_hits, boarders)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(MagicCastState, caster, target, spell, due_tick, ready_tick,
                                                last_roll, last_succeeded, last_threshold,
                                                last_roll_is_resistance, fallen_unit, selected_unit, location,
                                                siege_segment, last_die, automatic, power_bonus, range_bonus_m,
                                                circle, circle_origin, time_option, time_yaw,
                                                time_length_m, time_width_m, time_rift)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(MagicEffectState, caster, target, spell, expires_tick,
                                               result, location, unit, power_bonus, circle, time_yaw,
                                               time_length_m, time_width_m, next_upkeep_tick)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(RegimentStandardState, original_bearer, carrier, owner,
                                               owner_team, capturing_team, position, pickup_tick)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(GateJam, segment, unit, waiting, entry, exit, position,
                                               stalled_since, observed_tick, marked_tick, cleared_tick)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(FortressClimb, unit, departure, queued_tick, requested_tick,
                                               observed_tick, stalled_ticks, sample, underway, landing)
inline void to_json(nlohmann::json &j, const World &w) {
    j = {{"tick", w.tick}, {"seed", w.seed}, {"next_event_id", w.next_event_id},
         {"next_order_id", w.next_order_id}, {"last_launch_id", w.last_launch_id}, {"scenario", w.scenario},
         {"units", w.units}, {"regiments", w.regiments}, {"officers", w.officers},
         {"attacks", w.attacks}, {"pending_orders", w.pending_orders}, {"commands", w.commands},
         {"accepted_sequences", w.accepted_sequences}, {"controlled", w.controlled}, {"events", w.events},
         {"neighbor_checks", w.neighbor_checks}, {"combat_events", w.combat_events}, {"outcome", w.outcome},
         {"winner_team", w.winner_team}, {"command_state", w.command_state}};
    if (!w.smoke.empty())
        j["smoke"] = w.smoke;
    if (!w.claimed_wall_bays.empty())
        j["claimed_wall_bays"] = w.claimed_wall_bays;
    if (!w.siege_segments.empty())
        j["siege_segments"] = w.siege_segments;
    if (!w.gate_jams.empty())
        j["gate_jams"] = w.gate_jams;
    if (!w.fortress_climbs.empty())
        j["fortress_climbs"] = w.fortress_climbs;
    if (!w.siege_equipment.empty())
        j["siege_equipment"] = w.siege_equipment;
    if (!w.siege_mantlets.empty())
        j["moving_siege_mantlets"] = w.siege_mantlets;
    if (!w.siege_towers.empty())
        j["siege_towers"] = w.siege_towers;
    if (!w.magic_casts.empty())
        j["magic_casts"] = w.magic_casts;
    if (!w.magic_effects.empty())
        j["magic_effects"] = w.magic_effects;
    if (!w.regiment_standards.empty())
        j["regiment_standards"] = w.regiment_standards;
}
inline void from_json(const nlohmann::json &j, World &w) {
    const World defaults;
    w.tick = j.value("tick", defaults.tick);
    w.seed = j.value("seed", defaults.seed);
    w.next_event_id = j.value("next_event_id", defaults.next_event_id);
    w.next_order_id = j.value("next_order_id", defaults.next_order_id);
    w.last_launch_id = j.value("last_launch_id", defaults.last_launch_id);
    w.scenario = j.value("scenario", defaults.scenario);
    w.units = j.value("units", defaults.units);
    w.regiments = j.value("regiments", defaults.regiments);
    w.officers = j.value("officers", defaults.officers);
    w.attacks = j.value("attacks", defaults.attacks);
    w.pending_orders = j.value("pending_orders", defaults.pending_orders);
    w.commands = j.value("commands", defaults.commands);
    w.accepted_sequences = j.value("accepted_sequences", defaults.accepted_sequences);
    w.controlled = j.value("controlled", defaults.controlled);
    w.events = j.value("events", defaults.events);
    w.neighbor_checks = j.value("neighbor_checks", defaults.neighbor_checks);
    w.combat_events = j.value("combat_events", defaults.combat_events);
    w.outcome = j.value("outcome", defaults.outcome);
    w.winner_team = j.value("winner_team", defaults.winner_team);
    w.command_state = j.value("command_state", defaults.command_state);
    w.smoke = j.value("smoke", defaults.smoke);
    w.claimed_wall_bays = j.value("claimed_wall_bays", defaults.claimed_wall_bays);
    w.siege_segments = j.value("siege_segments", defaults.siege_segments);
    w.gate_jams = j.value("gate_jams", defaults.gate_jams);
    w.fortress_climbs = j.value("fortress_climbs", defaults.fortress_climbs);
    w.siege_equipment = j.value("siege_equipment", defaults.siege_equipment);
    w.siege_mantlets = j.value("moving_siege_mantlets", defaults.siege_mantlets);
    w.siege_towers = j.value("siege_towers", defaults.siege_towers);
    w.magic_casts = j.value("magic_casts", defaults.magic_casts);
    w.magic_effects = j.value("magic_effects", defaults.magic_effects);
    w.regiment_standards = j.value("regiment_standards", defaults.regiment_standards);
}
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Snapshot, schema_version, state)
} // namespace battle
