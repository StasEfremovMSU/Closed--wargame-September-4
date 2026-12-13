#pragma once

#include "Brains.h"

namespace battle::command {

// Offline collection may try a different legal action at one existing decision. A variant
// is scoped to the current Think call and is never part of a snapshot or policy configuration.
enum class CommandForkVariant : uint8_t {
    Default, Conservative, Flexible, GroupCandidate, ShortApproach, SupportInsteadOfFlank
};

struct CommandForkView {
    const BrainContext &context;
    const DecisionProposal &baseline;
    std::function<StubResult<DecisionProposal>(CommandForkVariant)> plan;
};

struct CommandForkObserver {
    void *user{};
    bool (*interested)(void *, Tick, NodeId, Level) {};
    CommandForkVariant (*select)(void *, const CommandForkView &) {};
};

namespace detail {
inline thread_local const CommandForkObserver *command_fork_observer = nullptr;
inline thread_local CommandForkVariant command_fork_variant = CommandForkVariant::Default;

class ScopedCommandForkVariant {
  public:
    explicit ScopedCommandForkVariant(CommandForkVariant variant) noexcept
        : previous_(command_fork_variant) { command_fork_variant = variant; }
    ~ScopedCommandForkVariant() { command_fork_variant = previous_; }
    ScopedCommandForkVariant(const ScopedCommandForkVariant &) = delete;
    ScopedCommandForkVariant &operator=(const ScopedCommandForkVariant &) = delete;

  private:
    CommandForkVariant previous_;
};
}

class ScopedCommandForkObserver {
  public:
    explicit ScopedCommandForkObserver(const CommandForkObserver &observer) noexcept
        : observer_(observer), previous_(detail::command_fork_observer) {
        detail::command_fork_observer = &observer_;
    }
    ~ScopedCommandForkObserver() { detail::command_fork_observer = previous_; }
    ScopedCommandForkObserver(const ScopedCommandForkObserver &) = delete;
    ScopedCommandForkObserver &operator=(const ScopedCommandForkObserver &) = delete;

  private:
    CommandForkObserver observer_;
    const CommandForkObserver *previous_;
};
} // namespace battle::command
