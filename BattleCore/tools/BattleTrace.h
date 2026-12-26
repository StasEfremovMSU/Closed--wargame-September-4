#pragma once
#include "battle/Simulation.h"
#include "battle/command/CommandAudit.h"
#include <filesystem>
#include <fstream>
#include <memory>

namespace battle::io {
struct BattleTraceConfig {
    std::optional<NavigationGridGeometry> grid;
    std::string group_policy;
    bool group_order_commitment{};
    std::vector<RegimentId> detailed_regiments;
};

struct BattleTraceOutcome {
    BattleOutcome outcome{};
    int32_t winner{};
};

struct BattleTraceSummary {
    Tick tick{};
    uint64_t hash{};
    size_t stall_samples{};
    bool complete{};
};

class BattleTraceWriter {
  public:
    Result<bool> Begin(const std::filesystem::path &directory, const World &initial,
                       const BattleTraceConfig &);
    Result<bool> Record(std::span<const CommandEnvelope> commands, const World &after,
                        std::span<const Order> host_orders = {},
                        std::optional<BattleTraceOutcome> mission_result = std::nullopt);
    Result<bool> Finish(const World &, std::span<const Order> host_orders = {});
    std::shared_ptr<command::ExecutionObserver> Observer() const;

  private:
    struct Sample {
        RegimentId id{};
        Pose pose{};
        size_t waypoint{};
        std::string_view phase;
        uint64_t revision{};
        Tick still_since{}, reported_since{}, passage_progress_tick{}, last_attack_tick{};
        uint32_t segment{};
        std::vector<UnitId> passed_units;
        size_t passed_in_window{};
        float passage_remaining{};
        std::string decision;
        std::string legacy_decision;
        Tick legacy_decision_tick{}, order_change_tick{};
    };
    std::ofstream ticks_;
    std::vector<Sample> samples_;
    class Detail;
    std::shared_ptr<Detail> detail_;
    Tick tick_{}, sample_tick_{};
};

struct BattleTraceFrame {
    Tick tick{}; // Post-step tick, or current tick for the end marker.
    std::vector<CommandEnvelope> commands;
    std::vector<Order> host_orders;
    std::optional<BattleTraceOutcome> mission_result;
    std::optional<uint64_t> hash;
    size_t stalls{};
    bool end{};
};

struct BattleTracePrefix {
    World world;
    BattleTraceConfig config;
    BattleTraceSummary summary;
    Tick start_tick{}, verified_tick{};
    std::vector<BattleTraceFrame> continuation;
};

// A v3 field recording with a recorded navigation grid is required for forks.
// Continuation input is read through the given tick and left unapplied.
Result<BattleTracePrefix> LoadBattleTracePrefix(const std::filesystem::path &directory,
                                                Tick at_tick, Tick through);
Result<bool> AdvanceBattleTraceFrame(World &, const BattleTraceFrame &,
                                     const SimulationOptions &, const NavigationService &,
                                     bool verify_hash);

Result<BattleTraceSummary> ReplayBattleTrace(const std::filesystem::path &directory);
} // namespace battle::io
