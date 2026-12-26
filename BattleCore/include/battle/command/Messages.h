#pragma once
#include "Perception.h"
#include <compare>
#include <variant>

namespace battle::command {
enum class TaskKind : uint8_t {
    HoldArea,
    MoveToArea,
    Attack,
    Defend,
    Screen,
    Support,
    Flank,
    Exploit,
    Reserve,
    Withdraw,
    Rally,
    Reform
};
enum class InitiativePolicy : uint8_t { AwaitOrders, WithinIntent, EmergencyOnly, Free };
enum class TaskStatus : uint8_t { Draft, Accepted, Active, Completed, Failed, Cancelled };
enum class DurationOrigin : uint8_t { Created, Delivered };
enum class StaffDirective : uint8_t {
    None, GroupLine, GroupFocusFire, GroupAssault, GroupAssaultAdvance, GroupAssaultWait, GroupFlankLeft, GroupFlankRight,
    GroupReserve, GroupCommitReserve, GroupWithdraw, GroupAttackNearest,
    GeneralAdvanceLine, GeneralDefend, GeneralMainAttack, GeneralReinforce, GeneralWithdraw,
    GeneralAllAdvance, HoldScope, HoldWing, AttackScope, Release, Retry,
    RegimentAssignment, RegimentFocus, RegimentAssault, RegimentReserve,
    RegimentAdvanceLine, RegimentHoldPost,
    RegimentRelease, DrawnFront, RegimentFront
};

struct CommandIntent {
    bool operator==(const CommandIntent &) const = default;
    std::string purpose; // Explanation; no language model or script executes this text.
    Vec3 objective_position{};
    float objective_radius_m{};
    NodeId target_command{};
    RegimentId target_regiment{};
    std::optional<Pose> flank_waypoint;
};

struct AuthorityLimits {
    bool operator==(const AuthorityLimits &) const = default;
    InitiativePolicy initiative{InitiativePolicy::AwaitOrders};
    bool may_pursue{}, may_break_formation{}, may_change_target{};
    std::optional<float> pursuit_limit_m, acceptable_loss_fraction;
};

struct IssueRevision {
    Tick tick{};
    uint64_t sequence{};
    auto operator<=>(const IssueRevision &) const = default;
};

enum class FrontSide : uint8_t { Left, Right };
struct FrontGap {
    uint32_t segment{};
    float begin{}, end{}; // Fractions measured along the segment, in [0, 1].
    bool operator==(const FrontGap &) const = default;
};
struct FrontArrow {
    uint32_t segment{};
    Vec3 target{};
    bool operator==(const FrontArrow &) const = default;
};
struct FrontPlacement {
    RegimentId regiment{};
    uint32_t segment{};
    float fraction{.5f};
    bool operator==(const FrontPlacement &) const = default;
};
struct FrontOrder {
    std::vector<Vec3> vertices;
    FrontSide enemy_side{FrontSide::Left};
    float tolerance_m{3.f};
    bool defend{};
    std::vector<FrontGap> gaps;
    std::vector<FrontArrow> arrows;
    std::vector<RegimentId> reserve_regiments;
    std::optional<Vec3> reserve_area;
    std::vector<FrontPlacement> placements;
    bool withdraw{};
    bool operator==(const FrontOrder &) const = default;
};
struct FrontAssignment {
    RegimentId regiment{};
    uint32_t segment{};
    Pose post{};
    bool reserve{};
    std::optional<Vec3> advance_goal;
    RegimentId relieves{};
    bool explicit_address{};
    bool operator==(const FrontAssignment &) const = default;
};

struct CommandTask {
    bool operator==(const CommandTask &) const = default;
    TaskId id{}, parent_task{};
    NodeId issuer{}, recipient{};
    OfficerId author{};
    TaskKind action{TaskKind::HoldArea};
    CommandIntent intent;
    AuthorityLimits authority;
    int priority{};
    Tick created_tick{};
    std::optional<Tick> not_before_tick, expiry_tick, duration_ticks;
    DurationOrigin duration_origin{DurationOrigin::Delivered};
    TaskStatus status{TaskStatus::Draft};
    std::optional<uint32_t> formation_columns;
    std::optional<float> formation_spacing_m;
    std::optional<Tick> received_tick;
    // Scoped player dispatches replace only direct orders submitted before this cutoff.
    std::optional<uint64_t> supersede_player_orders_through;
    StaffDirective staff_directive{};
    // The issuing input is shared by the dispatch, its retries and descendants.
    std::optional<IssueRevision> player_revision;
    RegimentId addressed_regiment{};
    std::optional<FrontOrder> front;
    std::vector<FrontAssignment> front_assignments;
};

enum class ReportKind : uint8_t {
    Situation,
    Acknowledged,
    CannotExecute,
    NeedSupport,
    TaskCompleted,
    CommanderLost
};
struct SituationReport {
    bool operator==(const SituationReport &) const = default;
    ReportKind kind{ReportKind::Situation};
    NodeId sender{}, recipient{};
    TaskId about_task{};
    Tick observed_tick{}, created_tick{};
    LocalSituation situation;
    std::string explanation;
};

enum class DeliveryChannel : uint8_t { Voice, Signal, Courier };
enum class DeliveryStatus : uint8_t {
    Queued,
    InTransit,
    Delivered,
    Expired,
    Lost,
    RecipientUnavailable
};
struct MessageEnvelope {
    bool operator==(const MessageEnvelope &) const = default;
    MessageId id{};
    NodeId sender{}, recipient{};
    DeliveryChannel channel{DeliveryChannel::Voice};
    UnitId courier{}; // Empty until a queued staff dispatch is assigned a rider.
    Tick created_tick{}, delivery_tick{};
    std::optional<Tick> expiry_tick;
    DeliveryStatus status{DeliveryStatus::Queued};
    std::variant<CommandTask, SituationReport> payload;
};
struct CommunicationsState {
    bool operator==(const CommunicationsState &) const = default;
    std::vector<MessageEnvelope> messages;
};
struct CommunicationsUpdate {
    bool operator==(const CommunicationsUpdate &) const = default;
    CommunicationsState next;
    std::vector<MessageEnvelope> delivered;
};
} // namespace battle::command
