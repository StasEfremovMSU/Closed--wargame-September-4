#pragma once

#include "battle/command/CommandAudit.h"
#include "battle/command/RegimentDecisionObserver.h"
#include <array>
#include <deque>
#include <filesystem>
#include <map>

namespace battle::regiment_shadow {

enum class Action : uint8_t { Fsm, Hold, Attack, Flank, Withdraw };
inline constexpr std::array<std::string_view, 5> ActionNames{"fsm", "hold", "attack", "flank", "withdraw"};

inline constexpr auto FeatureNames = std::to_array<std::string_view>({
    "f_state_elapsed_s", "f_state_own_living", "f_state_own_initial", "f_state_morale", "f_state_fatigue",
    "f_state_cohesion", "f_state_panic", "f_state_ammunition_fraction", "f_state_under_ranged_fire",
    "f_state_enemy_count_known", "f_state_enemy_living_known", "f_state_enemy_nearest_living",
    "f_state_enemy_forward_m", "f_state_enemy_right_m", "f_state_enemy_facing_forward", "f_state_enemy_facing_right",
    "f_state_brigade_living_known", "f_state_army_living_known", "f_state_partner_visible",
    "f_state_partner_forward_m", "f_state_partner_right_m", "f_state_officer_aggression", "f_state_officer_caution",
    "f_state_objective_forward_m", "f_state_objective_right_m", "f_state_rally_forward_m", "f_state_rally_right_m",
    "f_state_mission_attack", "f_state_mission_defend", "f_state_mission_support", "f_state_mission_withdraw",
    "f_state_mission_reserve", "f_state_previous_fsm", "f_state_previous_hold", "f_state_previous_attack",
    "f_state_previous_flank", "f_state_previous_withdraw", "f_state_order_present", "f_state_order_age_s",
    "f_state_order_forward_m", "f_state_order_right_m", "f_state_fsm_goal_forward_m", "f_state_fsm_goal_right_m",
    "f_state_fsm_attacking", "f_state_fsm_withdrawing", "f_action_fsm", "f_action_hold", "f_action_attack",
    "f_action_flank", "f_action_withdraw", "f_action_destination_forward_m", "f_action_destination_right_m",
    "f_action_matches_previous",
});

using FeatureVector = std::array<double, FeatureNames.size()>;

struct Candidate {
    Action action{};
    std::optional<Vec3> destination;
    RegimentId target{};
    std::optional<float> facing;
};

class Policy {
public:
    static std::optional<Policy> Parse(std::string_view json) noexcept;
    static std::optional<Policy> Load(const std::filesystem::path &path) noexcept;
    std::optional<double> Score(FeatureVector features) const noexcept;

private:
    Policy() = default;
    struct HiddenUnit {
        FeatureVector weights;
        double bias{}, output_weight{};
    };
    FeatureVector means_{}, scales_{};
    std::vector<HiddenUnit> hidden_;
    double output_bias_{};
};

FeatureVector Features(const command::BrainContext &context, const command::CommandTask &assignment,
                       std::span<const RegimentId> group_children, Action previous,
                       const Candidate &candidate);
std::vector<Candidate> Candidates(const command::RegimentDecisionView &view);
std::optional<Order> ExecutionOrder(const command::CommandTask &assignment, const Candidate &candidate,
                                    const command::CommandNode &node, FormationSpec formation, Tick tick);

struct ScoredCandidate {
    Candidate candidate;
    FeatureVector features;
    double score;
};

struct DecisionSample {
    Tick tick{};
    command::NodeId node{}, parent{}, issuer{};
    RegimentId regiment{};
    OfficerId commander{};
    int32_t team{};
    command::TaskId task{}, parent_task{};
    command::TaskKind assignment{};
    command::AuthorityLimits authority;
    Vec3 objective{};
    RegimentId assigned_target{};
    std::optional<Order> baseline;
    std::vector<ScoredCandidate> scores;
    Action preferred{};
};

// One capture per battle; call the observer exclusively on the simulation thread.
class Capture {
public:
    explicit Capture(Policy policy) : policy_(std::move(policy)) {}
    command::RegimentDecisionObserver Observer() noexcept;

    uint64_t observed{}, authority_blocked{}, ineligible{}, sampled{}, no_alternative{},
        disagreements{}, invalid_scores{}, throttled{};
    std::array<uint64_t, ActionNames.size()> preferred{};
    std::deque<DecisionSample> samples;

private:
    void Observe(const command::RegimentDecisionView &view);
    Policy policy_;
    std::map<command::NodeId, Tick> last_sample_;
    Tick sampled_tick_{};
    unsigned samples_this_tick_{};
};

bool SaveReport(const std::filesystem::path &path, Tick tick, const command::CommandAudit &audit,
                command::GroupWingMode wing_mode, const Capture *capture,
                bool group_apply_suppressed = false) noexcept;

} // namespace battle::regiment_shadow
