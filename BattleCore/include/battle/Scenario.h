#pragma once
#include "Types.h"
#include "Terrain.h"
#include "battle/command/Setup.h"
namespace battle {
enum class FormationShape : uint8_t { Rectangle, Wedge, Square, Testudo, Circle, OpenOrder, Avalanche };
constexpr bool HasStaggeredRanks(FormationShape shape) {
    return shape == FormationShape::OpenOrder || shape == FormationShape::Avalanche;
}
struct FormationSpec {
    bool operator==(const FormationSpec &) const = default;
    uint32_t columns{5};
    float spacing_m{2};
    float body_radius_m{0.3f};
    FormationShape shape{FormationShape::Rectangle};
    float slot_stagger{}; // [0, 1] of the allowed variation within a rectangular slot grid.
};
constexpr bool ValidSlotStagger(float value) { return value >= 0.f && value <= 1.f; }
constexpr bool HasOutwardRanks(FormationShape shape) {
    return shape == FormationShape::Square || shape == FormationShape::Circle;
}
FormationSpec TravelColumnFormation(FormationSpec);
struct WeaponSpec {
    bool operator==(const WeaponSpec &) const = default;
    float damage{1}, range{1.5f};
    Tick cooldown_ticks{20}, windup_ticks{2};
    float projectile_speed_mps{20}, base_accuracy{0.8f};
};
enum class UnitTroop : uint8_t { Infantry, Spearman, Mounted };
enum class CavalryClass : uint8_t { None, Light, Heavy };
enum class RangedWeapon : uint8_t { None, Bow, Crossbow, Sling, Javelin, Gunpowder, Musket, Arcane };
constexpr bool UsesGunpowder(RangedWeapon weapon) {
    return weapon == RangedWeapon::Gunpowder || weapon == RangedWeapon::Musket;
}
enum class BattlePlatform : uint8_t { None, IndianElephant, AfricanElephant, ScythedChariot, Catapult, Ballista, FieldGun };
enum class HeroEra : uint8_t {
    None, Ancient, HighMedieval, LateMedieval, Renaissance, Sengoku, NorthernWar, Napoleonic, Magic
};
enum class MonsterKind : uint8_t { None, Troll, SiegeLizard, Dragon };
enum class BansrotProfile : uint8_t { None, Sword, Chain, Flail, Marshal };
enum class FieldGunClass : uint8_t { Heavy, Light };
constexpr bool IsSiegeEngine(BattlePlatform platform) {
    return platform == BattlePlatform::Catapult || platform == BattlePlatform::Ballista ||
           platform == BattlePlatform::FieldGun;
}
constexpr float SiegeTravelLimit(BattlePlatform platform, FieldGunClass field_gun = FieldGunClass::Heavy) {
    if (platform == BattlePlatform::Ballista)
        return 0.f;
    if (platform == BattlePlatform::FieldGun && field_gun == FieldGunClass::Light)
        return 2.4f;
    return platform == BattlePlatform::Catapult ? 1.f : 1.1f;
}
constexpr bool IsElephant(BattlePlatform platform) {
    return platform == BattlePlatform::IndianElephant || platform == BattlePlatform::AfricanElephant;
}
struct D20Profile {
    int32_t attack_bonus{}, defense{10};
    int32_t magic_resistance{10};
    bool operator==(const D20Profile &) const = default;
};
struct UnitSpec {
    bool operator==(const UnitSpec &) const = default;
    UnitId id{};
    RegimentId regiment{};
    std::string name;
    Pose pose{};
    float health{1}, speed{2}, armour{}, archer_skill{1};
    bool archer{};
    std::vector<uint32_t> equipment;
    WeaponSpec weapon{};
    int32_t legacy_id{-1};
    int32_t independent_team{}; // Faction of a command figure without a regiment.
    UnitTroop troop{UnitTroop::Infantry};
    CavalryClass cavalry{};
    RangedWeapon ranged_weapon{};
    uint32_t ammunition{}; // A zero starting stock preserves unlimited fire in legacy scenarios.
    BattlePlatform platform{};
    FieldGunClass field_gun_class{};
    std::optional<WeaponSpec> ranged_attack{}; // Finite ammunition for a projectile weapon carried alongside a melee weapon.
    bool kneeling_fire{}; // Foot musket profiles trained to fire kneeling, including in formed ranks.
    std::optional<D20Profile> d20;
    bool raiseable_skeleton{};
    bool time_skiff{};
    uint8_t dragon_body_wound_limit{}; // Zero means ordinary health without a dragon wound table.
    MonsterKind monster_kind{};
    bool orc_chief{}, orc{}, pikeman{};
    BansrotProfile bansrot{};
    bool royal_heavy_knight{};
};
constexpr MonsterKind EffectiveMonsterKind(const UnitSpec &unit) {
    // Scenarios saved before monster kinds identified dragons through their wound table.
    return unit.monster_kind == MonsterKind::None && unit.dragon_body_wound_limit
        ? MonsterKind::Dragon : unit.monster_kind;
}
constexpr bool IsMountedBow(const UnitSpec &unit) {
    return unit.troop == UnitTroop::Mounted && unit.cavalry == CavalryClass::Light &&
           unit.platform == BattlePlatform::None && unit.ranged_weapon == RangedWeapon::Bow && unit.ranged_attack;
}
constexpr bool IsMountedArchery(const UnitSpec &unit) {
    return IsMountedBow(unit) ||
           (unit.troop == UnitTroop::Mounted && unit.cavalry == CavalryClass::Light &&
            unit.platform == BattlePlatform::None && unit.ranged_weapon == RangedWeapon::Crossbow &&
            unit.ranged_attack);
}
struct RegimentSpec {
    bool operator==(const RegimentSpec &) const = default;
    RegimentId id{};
    int32_t team{};
    Pose pose{};
    FormationSpec formation{};
    float speed{2}, turn_rate{Pi / 2};
    Vec3 rally_point{};
    std::string name;
    uint32_t skirmisher_count{};
    Tick deployment_ticks{}; // Hold in a travel column through the opening tactical ticks.
    float initial_fatigue{};
    bool loose_skirmish{};
    bool wall_detachment{};
    bool siege_testudo{}; // AI infantry closes ranks against missiles on a fortress approach.
    bool disallow_temporary_command{};
    bool disallow_testudo{}; // This regiment has no training in the shielded formation.
    bool requires_undead_leadership{};
    bool center_command_ranks{};
    bool flight_capable{};
    bool autonomous_single_figure{}; // A single figure uses tactical AI without a regiment commander.
    float initial_morale{1.f};
    bool long_range_skirmish{}; // Bows use their reach and pull back from approaching melee.
};
struct OfficerSpec {
    bool operator==(const OfficerSpec &) const = default;
    OfficerId id{};
    UnitId unit{};
    uint32_t role{1};
    float charisma{}, tactic_mind{}, lead_skill{}, lead_dist{};
    int32_t legacy_id{-1};
    MagicSchool magic_school{MagicSchool::None};
    bool magic_circle{};
    bool simplification_medallion{};
    uint8_t time_mana_crystals{};
    TimeRing time_ring{};
};
struct Obstacle {
    float min_x{}, min_y{}, max_x{}, max_y{};
    bool blocks_projectiles{};
    TerrainFeature feature{TerrainFeature::Barrier};
    bool operator==(const Obstacle &) const = default;
};
enum class SiegeSegmentKind : uint8_t { Wall, Gate, OuterGate };
struct SiegeSegmentSpec {
    Obstacle bounds{};
    SiegeSegmentKind kind{};
};
struct Rules {
    float panic_fraction{0.5f};
    Tick calm_ticks{100};
    float rally_tolerance_m{2}, rally_safe_radius_m{20};
    uint32_t ranged_cohorts{4};
    bool local_melee{};
    bool regiment_tactics{};
    bool risky_volley{};
    bool adaptive_battle{};
    bool linear_infantry{};
    bool mixed_rank_tactics{};
    bool sustained_melee{};
    bool controlled_arrow_aim{};
    bool individual_rout{};
    // An unstated setting retains the behavior of older recorded battles.
    std::optional<bool> stationary_threat_facing;
    bool meeting_engagement{};
    bool formed_fire_on_skirmishers{};
    bool local_player_signals{};
    bool close_ranged_casualty_gaps{};
    uint32_t magic_cycle_seconds{10};
    bool reference_grave_mana{}; // Casualties generate mana for the Grave mage in the killer's regiment.
    bool automatic_magic{};
    std::optional<int32_t> manual_power_ring_team;
    std::optional<int32_t> stationary_death_ring_team;
    HeroEra hero_era{};
    bool tactical_command{};
};
struct ScenarioObjective {
    bool operator==(const ScenarioObjective &) const = default;
    Vec3 center{};
    float radius_m{5.f};
    int32_t defending_team{-1}; // -1 for a neutral objective, otherwise a regiment team ID.
};
struct SceneryCover {
    Vec3 center{};
    float radius{};
    bool Shelters(Vec3 occupant, Vec3 attacker) const;
};
inline constexpr std::size_t MaxSiegeMantlets = 16;
inline constexpr float SiegeMantletHalfWidthM = 1.12f;
inline constexpr float SiegeMantletBoardBaseM = .30f;
inline constexpr float SiegeMantletBoardTopM = 2.26f;
struct Scenario {
    uint32_t schema_version{1};
    std::vector<UnitSpec> units;
    std::vector<RegimentSpec> regiments;
    std::vector<OfficerSpec> officers;
    std::vector<Obstacle> obstacles;
    Rules rules{};
    std::optional<command::CommandSetup> command_setup;
    std::optional<TerrainHill> hill;
    std::optional<ScenarioObjective> objective;
    std::optional<TerrainFieldBounds> field_bounds;
    std::vector<SceneryCover> skirmisher_cover;
    std::optional<MarchFortress> fortress;
    std::vector<SiegeSegmentSpec> siege_segments;
    std::vector<Pose> siege_mantlets; // The plank face looks toward the incoming arrows.
};
Result<Scenario> ValidateScenario(Scenario input);
} // namespace battle
