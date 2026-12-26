#pragma once
#include "Orders.h"
#include "battle/command/Runtime.h"
namespace battle {
struct DragonWounds {
    bool operator==(const DragonWounds &) const = default;
    uint8_t head{}, torso{}, forelegs{}, wings{}, tail{};
};
struct PersonalStrikeIntent {
    bool operator==(const PersonalStrikeIntent &) const = default;
    PersonalCombatResult result{};
    PersonalCombatSide side{};
    float aim_yaw{};
    UnitId target{};
};
struct PersonalCombatState {
    bool operator==(const PersonalCombatState &) const = default;
    Tick charge_start{}; // One-based tick to represent a press at tick zero.
    Tick strike_ready_tick{}, heavy_recovery_until{};
    Tick perfect_parry_until{};
    UnitId counter_target{};
    Tick counter_until{};
    Vec3 dodge_direction{};
    Tick dodge_until{}, dodge_ready_tick{}, shove_ready_tick{};
    Tick cry_until{}, cry_ready_tick{};
    Tick stagger_until{};
    PersonalStrikeIntent queued_strike{};
};
struct UnitState : UnitSpec {
    bool alive{true};
    ControlMode control{ControlMode::FormationControlled};
    Pose slot{};
    uint32_t slot_index{};
    Tick ready_tick{};
    Vec3 desired_velocity{};
    bool rear_rank_march{};
    UnitId attack_target{};
    bool dagger_drawn{}, skirmisher{}, skirmisher_returning{}, bypassing{};
    Tick dagger_ready_tick{};
    Vec3 contact_travel{};
    uint32_t ammunition_remaining{};
    Tick jump_started_tick{};
    float jump_base_z{};
    Tick parry_until{}, parry_ready_tick{};
    float parry_yaw{};
    PersonalCombatState personal_combat{};
    Tick ranged_ready_tick{};
    uint32_t rout_waypoint{};
    Tick field_gun_deploy_until{};
    Tick melee_bypass_retry_tick{};
    int8_t melee_bypass_side{};
    Tick kneeling_fire_tick{}; // Scheduled release for a kneeling musket or lifted siege lizard tail.
    int64_t magic_mana_adjustment{}; // Adjustment to the school baseline, or shaman mana spent this cycle.
    Tick shaman_mana_spent_cycle{}; // One-based cycle associated with the shaman's adjustment.
    Tick soul_lantern_spent_cycle{}; // One-based cycle of the last spent charge, or zero when unused.
    Tick fallen_magic_tick{};
    bool time_returned{};
    Tick time_skiff_climb_until{};
    bool fortress_descending{};
    DragonWounds dragon_wounds{};
    UnitId melee_threat{};
    Tick melee_threat_until{}, perfect_reply_until{};
    bool officer_defeat_counted{};
};
inline constexpr float DragonGroundSpeedScale(const UnitState &unit) {
    return 1.f - .5f * unit.dragon_wounds.forelegs;
}
inline constexpr float DragonFlightSpeedScale(const UnitState &unit) {
    return 1.f - .5f * unit.dragon_wounds.wings;
}
enum class CavalryPhase : uint8_t { None, Approach, Impact, Reform };
enum class ArtillerySupplyStatus : uint8_t { EnRoute, Delivered, Destroyed };
struct ArtillerySupply {
    Pose pose{};
    ArtillerySupplyStatus status{};
    std::vector<Vec3> route;
    size_t waypoint{};
    Tick replan_tick{};
    Vec3 destination{};
};
inline constexpr std::string_view ArtillerySupplyDispatched = "artillery supply dispatched";
inline constexpr std::string_view ArtillerySupplyDelivered = "artillery supply delivered";
inline constexpr std::string_view ArtillerySupplyDestroyed = "artillery supply destroyed";
struct MarchLane {
    static constexpr float StallSeconds = .6f;
    static constexpr uint8_t MaxAttempts = 2;
    static constexpr size_t MaxDetourPoints = 3;
    static constexpr size_t YieldDetourPoints = 4;
    Pose waypoint{}, goal{};
    OrderId order{};
    float stalled_seconds{};
    std::vector<Vec3> detour;
    size_t next{};
    uint8_t recovery_attempts{};
    RegimentId yield_to{};
};
struct MarchCorridor {
    uint32_t deploy_columns{};
    bool forming{};
};
struct FortressTransit {
    uint32_t segment{};
    OrderId order{};
    Vec3 entry{}, exit{};
    Pose destination{};
    float best_remaining_m{};
    Tick progress_tick{};
};
struct GateJam {
    uint32_t segment{};
    UnitId unit{};
    RegimentId waiting{};
    Vec3 entry{}, exit{}, position{};
    // One-based ticks. A zero mark or clearance means it has not occurred.
    Tick stalled_since{}, observed_tick{}, marked_tick{}, cleared_tick{};
};
struct FortressClimb {
    UnitId unit{};
    uint32_t departure{}; // One-based deck endpoint index.
    Tick queued_tick{}, requested_tick{}, observed_tick{}, stalled_ticks{};
    Vec3 sample{};
    bool underway{};
    std::optional<Vec3> landing{};
};
struct OfficerOrderState {
    OfficerOrderAction action{};
    UnitId issuer{}, standard{};
    OrderId movement_order{};
    Tick started_tick{}, active_until{};
    bool started_follow{};
    std::array<Tick, OfficerOrderCount> ready_ticks{};
    bool operator==(const OfficerOrderState &) const = default;
};
struct HeroSupport {
    bool operator==(const HeroSupport &) const = default;
    Tick push_until{}, march_until{}, ready_tick{}, volley_until{}, holding_since{};
    UnitId volley_leader{}, holder{}, fallen_bearer{};
    Vec3 fall_point{};
    Tick hold_until{};
    bool reserve_used{};
};
struct RegimentState : RegimentSpec {
    std::vector<UnitId> units;
    std::vector<Pose> slots;
    std::vector<Pose> route;
    size_t waypoint{};
    std::optional<MarchLane> march_lane;
    std::optional<MarchCorridor> march_corridor;
    std::optional<FortressTransit> fortress_transit;
    std::optional<Vec3> retreat_waypoint;
    std::optional<Order> order;
    uint64_t initial_count{};
    bool panic{};
    Tick calm_counter{}, last_damage_tick{};
    Tick last_hostile_shot_tick{};
    Tick ranged_gap_since{};
    uint64_t panic_loss_count{};
    Tick decision_tick{}, decision_until{};
    OrderType ai_action{OrderType::Hold};
    RegimentId ai_target{};
    bool melee_engaged{}, skirmishers_enabled{};
    float morale{1.f}, cohesion{1.f}, fatigue{}, artillery_pressure{};
    bool disordered{};
    bool manual_frontage{};
    RankPriority rank_priority{RankPriority::Automatic};
    RankPriority rank_layout{RankPriority::Automatic};
    FireDiscipline fire_discipline{FireDiscipline::AtWill};
    RegimentFireDirective fire_directive{};
    bool manual_fire_control{};
    RegimentId staff_fire_target{};
    bool battery_limbered{};
    UnitId following_officer{};
    RegimentFollowPosition follow_position{RegimentFollowPosition::BehindOfficer};
    bool command_rank_released{}; // Keep ordinary files until the controlled officer leaves the row.
    Tick follow_replan_tick{}; // Nonzero while follow owns the regiment's route.
    CavalryPhase cavalry_phase{CavalryPhase::None};
    RegimentId cavalry_target{}, pursuit_target{}, melee_opponent{};
    float charge_runup_m{};
    Tick cavalry_phase_until{}, brace_ready_tick{}, pursuit_check_tick{}, separate_since{};
    Tick contact_end_tick{};
    Tick melee_contact_since{}, melee_recovery_until{};
    Tick melee_shock_contact_tick{}, last_melee_shock_tick{};
    float march_launch_age{};
    bool braced{};
    uint64_t discipline_window_count{};
    Tick discipline_window_until{};
    Tick breach_rearm_tick{}; // Requires a full unbroken interval before the next penetration check.
    uint32_t ranged_losses{}, melee_losses{}, melee_kills{};
    bool ranged_checked{}, rear_checked{}, retreat_overlap{}, cannot_rally{};
    uint8_t melee_attack_aspects{};
    Vec3 rout_direction{};
    bool individual_routing{}, rout_to_rally{};
    Tick rout_progress_tick{};
    std::optional<ArtillerySupply> artillery_supply;
    uint32_t siege_target{};
    std::optional<Tick> siege_assault_release;
    std::optional<Pose> siege_firing_post;
    FlightAltitude flight_altitude{};
    bool manual_flight_control{};
    OfficerOrderState officer_order{};
    HeroSupport hero{};
    std::optional<PersonalOrder> personal_order;
};
struct SmokeCloud {
    Vec3 center{};
    float radius_m{};
    Tick expires_tick{};
};
struct RoundShotTrajectory {
    Vec3 origin{}, aim{};
};
struct OfficerArrowTrajectory {
    Vec3 origin{}, aim{};
};
struct PendingAttack {
    EventId id{};
    UnitId source{}, target{};
    Tick due_tick{};
    float damage{};
    bool hit{};
    float range_m{1.5f};
    bool projectile{};
    bool charge{}, pursuit{};
    std::optional<RoundShotTrajectory> round_shot;
    std::optional<OfficerArrowTrajectory> officer_arrow;
    uint32_t siege_segment{};
    uint32_t siege_tower{};
    PersonalCombatResult personal_result{};
    PersonalCombatSide personal_side{};
    float personal_aim_yaw{};
    float personal_power{1.f};
    bool player_launched{};
};
struct SiegeSegmentState {
    unsigned remaining_hits{};
    unsigned gate_capture_ticks{};
};
enum class SiegeEquipmentKind : uint8_t { Ladder, Ram };
enum class SiegeEquipmentPhase : uint8_t { Parked, Carrying, Raising, Emplaced, Striking, Approaching, Withdrawing };
struct SiegeEquipmentState {
    SiegeEquipmentKind kind{};
    SiegeEquipmentPhase phase{};
    Pose pose{};
    RegimentId crew_regiment{};
    std::array<UnitId, 4> crew{};
    Tick phase_started{}, impact_tick{};
    uint32_t siege_segment{};
    OrderId approach_order{};
    std::optional<Pose> withdrawal_target;
    std::optional<Vec3> outer_landing;
};
struct SiegeMantletState {
    Pose pose{};
    RegimentId regiment{};
    std::array<UnitId, 2> pushers{};
};
enum class SiegeTowerPhase : uint8_t { Advancing, Lowering, Deployed, Destroyed };
enum class SiegeTowerBoardingPhase : uint8_t { Approaching, Mounting, Climbing, Crossing, Landing };
struct SiegeTowerBoarder {
    UnitId unit{};
    SiegeTowerBoardingPhase phase{};
};
struct SiegeTowerState {
    Pose pose{};
    Vec3 landing{};
    RegimentId regiment{};
    std::array<UnitId, 6> passengers{};
    SiegeTowerPhase phase{};
    Tick phase_started{};
    unsigned remaining_hits{};
    std::array<SiegeTowerBoarder, 2> boarders{};
};
inline constexpr float MagicCastRangeM = 42.f;
enum class SpellCircle : uint8_t { None, Power, Death };
struct MagicCastState {
    UnitId caster{};
    RegimentId target{};
    SpellKind spell{};
    Tick due_tick{}, ready_tick{};
    int32_t last_roll{};
    bool last_succeeded{};
    int32_t last_threshold{};
    bool last_roll_is_resistance{};
    UnitId fallen_unit{};
    UnitId selected_unit{};
    Vec3 location{};
    uint32_t siege_segment{};
    int32_t last_die{20};
    bool automatic{};
    int32_t power_bonus{};
    float range_bonus_m{};
    SpellCircle circle{};
    Vec3 circle_origin{};
    SpellOption time_option{};
    float time_yaw{}, time_length_m{}, time_width_m{};
    bool time_rift{};
};
struct MagicEffectState {
    UnitId caster{};
    RegimentId target{};
    SpellKind spell{};
    Tick expires_tick{};
    int32_t result{};
    Vec3 location{};
    UnitId unit{};
    int32_t power_bonus{};
    SpellCircle circle{};
    float time_yaw{}, time_length_m{}, time_width_m{};
    Tick next_upkeep_tick{}; // Zero preserves the original one-cycle cadence for older effects.
};
// A standard is implicit on its original officer until first lost.
struct RegimentStandardState {
    UnitId original_bearer{}, carrier{};
    RegimentId owner{};
    int32_t owner_team{};
    std::optional<int32_t> capturing_team{};
    Vec3 position{}; // Last ground position. The live carrier supplies its carried pose.
    Tick pickup_tick{};
};
struct World {
    Tick tick{};
    uint64_t seed{}, next_event_id{1}, next_order_id{1}, last_launch_id{};
    Scenario scenario{};
    std::vector<UnitState> units;
    std::vector<RegimentState> regiments;
    std::vector<OfficerSpec> officers;
    std::vector<PendingAttack> attacks;
    std::vector<Order> pending_orders;
    std::vector<CommandEnvelope> commands;
    std::vector<uint64_t> accepted_sequences;
    UnitId controlled{};
    std::vector<BattleEvent> events;
    uint64_t neighbor_checks{}, combat_events{};
    BattleOutcome outcome{BattleOutcome::Running};
    int32_t winner_team{};
    std::optional<command::CommandState> command_state;
    std::vector<SmokeCloud> smoke;
    std::vector<SiegeSegmentState> siege_segments;
    std::vector<GateJam> gate_jams;
    std::vector<FortressClimb> fortress_climbs;
    std::vector<SiegeEquipmentState> siege_equipment;
    std::vector<SiegeMantletState> siege_mantlets;
    std::vector<SiegeTowerState> siege_towers;
    std::vector<MagicCastState> magic_casts;
    std::vector<MagicEffectState> magic_effects;
    std::vector<RegimentStandardState> regiment_standards;
    std::vector<Vec3> claimed_wall_bays; // Stable centres, including auxiliary Daykan decks.
    // Interactive playback runs at 13 instead of 20 ticks per real second.
    // Keep the command clock and marching pace separate from close combat.
    bool paced_playback{};
    Tick MeleeTicks(Tick ticks) const {
        return !paced_playback || !ticks ? ticks : (ticks * 13 + 10) / 20;
    }
    float ShotSpeed(const UnitState &unit, float speed) const {
        return paced_playback && unit.platform == BattlePlatform::Catapult ? speed * 2.4f : speed;
    }
};
struct WorldStats {
    uint64_t living_units{}, dead_units{}, regiment_count{}, rank_and_file_count{},
        officer_role_count{};
};
Result<World> CreateWorld(const Scenario &, uint64_t seed);
WorldStats GetStats(const World &);
std::optional<UnitState> GetUnit(const World &, UnitId);
UnitState *FindUnit(World &, UnitId);
const UnitState *FindUnit(const World &, UnitId);
RegimentState *FindRegiment(World &, RegimentId);
const RegimentState *FindRegiment(const World &, RegimentId);
int32_t UnitTeam(const World &, const UnitState &);
} // namespace battle
