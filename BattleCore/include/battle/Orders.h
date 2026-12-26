#pragma once
#include "Scenario.h"
namespace battle {
enum class OrderType : uint8_t {
    Hold, MoveTo, Attack, Withdraw, Rally, HoldLine, FallBack, Brace, Pursue, MeleeAssault, AttachToInfantry
};
enum class OrderStatus : uint8_t { Pending, Active, Completed, Failed, Cancelled };
enum class MovementPace : uint8_t { Walk, March, Run };
enum class RankPriority : uint8_t { Automatic, RangedFront, MeleeFront };
// FrontRank records where a nearby BehindOfficer request placed the commander.
enum class RegimentFollowPosition : uint8_t { BehindOfficer, RearRank, FrontRank };
enum class FireDiscipline : uint8_t { AtWill, Conserve, Cease };
enum class RegimentFireMode : uint8_t { AtWill, Conserve, Cease, TargetRegiment, TargetScreen, TargetArea, ClearTarget };
struct RegimentFireDirective {
    RegimentFireMode mode{RegimentFireMode::AtWill};
    RegimentId target{};
    Vec3 point{};
};
inline bool IsFireDesignation(RegimentFireMode mode) {
    return mode == RegimentFireMode::TargetRegiment || mode == RegimentFireMode::TargetScreen ||
           mode == RegimentFireMode::TargetArea;
}
bool ValidFireDirective(const RegimentFireDirective &);

inline bool IsHolding(OrderType type) {
    return type == OrderType::Hold || type == OrderType::HoldLine || type == OrderType::Brace;
}
inline bool IsAttacking(OrderType type) {
    return type == OrderType::Attack || type == OrderType::Pursue || type == OrderType::MeleeAssault;
}
inline bool IsWithdrawing(OrderType type) {
    return type == OrderType::Withdraw || type == OrderType::Rally || type == OrderType::FallBack;
}
inline constexpr int PlayerOrderPriority = 120;
struct Order {
    OrderId id{};
    OfficerId issuer{};
    RegimentId recipient{};
    OrderType type{OrderType::Hold};
    int priority{};
    Vec3 point{};
    UnitId target_unit{};
    RegimentId target_regiment{};
    Tick created_tick{}, delivery_tick{}, expiry_tick{};
    OrderStatus status{OrderStatus::Pending};
    bool player_direct{};
    MovementPace pace{MovementPace::Walk};
    std::optional<float> facing;
    std::optional<uint32_t> move_columns;
    uint64_t maneuver_group{};
    std::optional<command::IssueRevision> player_revision;
};
enum class PersonalCompletion : uint8_t { Arrive, Attack, Follow, Hold };
enum class PersonalOrderEnd : uint8_t { None, Completed, Unreachable, Expired, Replaced, Dispersed };
struct PersonalOrder {
    command::IssueRevision revision;
    UnitId officer{};
    OrderId order{};
    PersonalCompletion completion{};
    PersonalOrderEnd end{};
    Vec3 objective{};
};
enum class CommandKind : uint8_t {
    IssueOrder,
    ReformRegiment,
    AcquireControl,
    ReleaseControl,
    MoveControlledUnit,
    AttackControlledUnit,
    ExternalPoseSample,
    IssueCommandTask,
    SetSkirmishers,
    FaceControlledUnit,
    SetRegimentFollowing,
    JumpControlledUnit,
    ParryControlledUnit,
    FireFieldGun,
    SetRankPriority,
    SetStationaryThreatFacing,
    RecruitArmyAdjutant,
    SetRegimentFireDirective,
    ResumeRegimentInitiative,
    SetRegimentBatteryDeployed,
    ReinforceWall,
    UseFortressLadder,
    OrderSiegeAttack,
    ClaimSiegeEquipment,
    OperateSiegeEquipment,
    CastSpell,
    SetFlightAltitude,
    SetMagicCircleAutomation,
    PersonalCombat,
    OfficerOrder,
    PickUpStandard
};
enum class PersonalCombatAction : uint8_t { BeginStrike, ReleaseStrike, CancelStrike, Parry, Dodge, Shove, BattleCry, MaintainGuard };
// A tagged wire record; only fields belonging to kind are consumed.
enum class SpellBoost : uint8_t { None, Power, Range, AreaLength, AreaWidth };
enum class SpellOption : uint8_t { Default, TimeLoopMove, TimeLoopRanged, TimeLoopMelee, TimeWindsRanged };

struct Command {
    CommandKind kind{CommandKind::IssueOrder};
    Order order{};
    RegimentId regiment{};
    FormationSpec formation{};
    UnitId unit{}, target{};
    Vec3 velocity{};
    Pose pose{};
    Tick sample_tick{};
    command::CommandTask command_task{};
    bool skirmishers_enabled{}, follow_enabled{};
    RegimentFollowPosition follow_position{RegimentFollowPosition::BehindOfficer};
    bool rear_rank_march{};
    RankPriority rank_priority{RankPriority::Automatic};
    bool stationary_threat_facing{true};
    RegimentFireDirective fire_directive{};
    bool battery_deployed{true};
    uint32_t siege_segment{};
    SpellKind spell{SpellKind::Ward};
    FlightAltitude flight_altitude{};
    SpellBoost spell_boost{};
    int32_t spell_extra_mana{};
    int32_t spell_additional_range_mana{};
    std::optional<int32_t> manual_power_ring_team;
    std::optional<int32_t> stationary_death_ring_team;
    SpellOption spell_option{};
    PersonalCombatAction personal_action{};
    PersonalCombatSide personal_side{};
    OfficerOrderAction officer_order{};
};
struct CommandEnvelope {
    Tick tick{};
    uint64_t sequence{};
    Command command{};
};
struct World;
struct RegimentState;
Status SubmitOrder(World &, const Order &);
bool ValidOrderShape(const Order &);
bool HasPersonalOrder(const RegimentState &);
bool InUnsafeOrderTransition(const World &, const RegimentState &);
void EndPersonalOrder(World &, RegimentState &, PersonalOrderEnd);
void StartPersonalFollow(World &, RegimentState &, UnitId, command::IssueRevision);
void FinishPersonalFollow(World &, RegimentState &);
void UpdatePersonalOrders(World &);
} // namespace battle
