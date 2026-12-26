#pragma once

#include "battle/command/Hierarchy.h"
#include <array>

namespace battle { struct World; }
namespace battle::command {

enum class GroupWingMode : uint8_t { Disabled, Shadow, Apply };

struct CommandLevelAudit {
    // Issued counts dispatches by sender level, before transport. Received and blocked
    // deliveries are attributed to the recipient. Regiment also includes
    // execution-order submissions and player/external execution-order blocks.
    uint64_t issued{};
    uint64_t received{};
    uint64_t blocked{};
    uint64_t blocked_delivery{};
    uint64_t blocked_external{};
    uint64_t blocked_submit{};
    uint64_t brain_decisions{};

    // Alternatives exclude the baseline. Overrides are selected legal options
    // differing from the baseline, before transport and execution.
    uint64_t evaluations{};
    uint64_t alternatives{};
    uint64_t overrides{};
    uint64_t rejected_evaluations{};
    uint64_t evaluation_ns{};
    uint64_t shadow_evaluations{};
    uint64_t shadow_alternatives{};
    uint64_t shadow_overrides{};
    uint64_t shadow_rejected_evaluations{};
    uint64_t shadow_evaluation_ns{};
    uint64_t wings_eligible{};
    uint64_t wings_no_alternative{};
    uint64_t wings_committed{};
    uint64_t wings_player_protected{};
    uint64_t shadow_wings_eligible{};
    uint64_t shadow_wings_no_alternative{};
    uint64_t shadow_wings_committed{};
    uint64_t shadow_wings_player_protected{};
};

struct CommandAudit {
    CommandLevelAudit &For(Level level) noexcept {
        return levels[static_cast<size_t>(level)];
    }
    const CommandLevelAudit &For(Level level) const noexcept {
        return levels[static_cast<size_t>(level)];
    }

  private:
    std::array<CommandLevelAudit, static_cast<size_t>(Level::Regiment) + 1> levels{};
};

namespace detail {
inline thread_local CommandAudit *command_audit = nullptr;
inline thread_local GroupWingMode group_wing_mode = GroupWingMode::Disabled;
} // namespace detail

inline CommandAudit *CurrentCommandAudit() noexcept { return detail::command_audit; }
inline GroupWingMode CurrentGroupWingMode() noexcept { return detail::group_wing_mode; }

// Install on the thread executing Step. Nested scopes restore their predecessor.
// Use separate audit objects for independently running simulation threads.
class ScopedCommandAudit {
  public:
    explicit ScopedCommandAudit(CommandAudit &audit, GroupWingMode wing_mode = GroupWingMode::Disabled) noexcept
        : previous_audit(detail::command_audit), previous_mode(detail::group_wing_mode) {
        detail::command_audit = &audit;
        detail::group_wing_mode = wing_mode;
    }
    ~ScopedCommandAudit() {
        detail::command_audit = previous_audit;
        detail::group_wing_mode = previous_mode;
    }
    ScopedCommandAudit(const ScopedCommandAudit &) = delete;
    ScopedCommandAudit &operator=(const ScopedCommandAudit &) = delete;

  private:
    CommandAudit *previous_audit;
    GroupWingMode previous_mode;
};

enum class ExecutionPhase : uint8_t {
    OfficerOrders, FlightMovement, Command, FortressPlan, FieldPosture, Officers, FormationMovement,
    InfantryAttachment, ControlledMovement, MagicSupport, SiegeEquipment, Shoves, FireWallConstraint,
    GateWatch, MeleeRecovery, ArtillerySupply, Combat
};

class ExecutionObserver {
  public:
    virtual ~ExecutionObserver() = default;
    virtual bool Tracks(RegimentId) const noexcept = 0;
    virtual void Phase(const World &, ExecutionPhase, bool after) noexcept = 0;
    virtual void Sweep(RegimentId, float step_m, float fraction, RegimentId blocker) noexcept = 0;
    virtual void UnitLimit(RegimentId, UnitId unit, float step_m, UnitId blocker) noexcept = 0;
    virtual void Decision(RegimentId, OrderId, std::string_view) noexcept = 0;
    virtual void CombatReach(RegimentId, UnitId target, bool ranged) noexcept = 0;
};

namespace detail {
inline thread_local ExecutionObserver *execution_observer = nullptr;
} // namespace detail

// Scope the observer on the thread doing the work, including worker steps.
class ScopedExecutionObserver {
  public:
    explicit ScopedExecutionObserver(ExecutionObserver *observer) noexcept
        : previous(detail::execution_observer) {
        detail::execution_observer = observer;
    }
    ~ScopedExecutionObserver() { detail::execution_observer = previous; }
    ScopedExecutionObserver(const ScopedExecutionObserver &) = delete;
    ScopedExecutionObserver &operator=(const ScopedExecutionObserver &) = delete;

  private:
    ExecutionObserver *previous;
};

inline ExecutionObserver *CurrentExecutionObserver() noexcept { return detail::execution_observer; }

inline void ObserveExecutionPhase(const World &world, ExecutionPhase phase, bool after) noexcept {
    if (auto *observer = CurrentExecutionObserver())
        observer->Phase(world, phase, after);
}

} // namespace battle::command
