#pragma once

#include "Brains.h"

namespace battle::command {

// Only valid for the duration of a regiment decision. Contains no mutable simulation state.
struct RegimentDecisionView {
    const BrainContext &context;
    const DecisionProposal &baseline;
    std::span<const RegimentId> group_children;
    bool player_authority{};
    // Optional read-only route checks. Runtime supplies them when observing an actual Step.
    std::function<bool(const KnownContact &)> can_attack;
    std::function<bool(Pose, RegimentId)> can_flank;
    std::function<bool(Vec3)> can_move;
    // Nearest first. A null entry means a linked task is no longer active.
    std::span<const CommandTask *const> ancestors;
    float formation_width_m{};
    bool melee_engaged{};
};

struct RegimentDecisionObserver {
    void *user{};
    void (*observe)(void *, const RegimentDecisionView &) noexcept {};
};

namespace detail {
inline thread_local const RegimentDecisionObserver *regiment_decision_observer = nullptr;
}

inline const RegimentDecisionObserver *CurrentRegimentDecisionObserver() noexcept {
    return detail::regiment_decision_observer;
}

class ScopedRegimentDecisionObserver {
public:
    explicit ScopedRegimentDecisionObserver(RegimentDecisionObserver observer) noexcept
        : observer_(observer), previous_(detail::regiment_decision_observer) {
        detail::regiment_decision_observer = &observer_;
    }
    ~ScopedRegimentDecisionObserver() { detail::regiment_decision_observer = previous_; }
    ScopedRegimentDecisionObserver(const ScopedRegimentDecisionObserver &) = delete;
    ScopedRegimentDecisionObserver &operator=(const ScopedRegimentDecisionObserver &) = delete;

private:
    RegimentDecisionObserver observer_;
    const RegimentDecisionObserver *previous_;
};

} // namespace battle::command
