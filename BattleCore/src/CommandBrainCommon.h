#pragma once
#include "battle/Navigation.h"
#include "battle/Terrain.h"
#include "battle/command/Brains.h"
namespace battle {
struct World;
}
namespace battle::command::detail {
bool IsAutomaticAreaAttack(const CommandTask &);
Tick Later(Tick, Tick);
std::optional<Tick> TaskExpiry(const CommandTask &, Tick received);
bool NewerAssignment(const CommandTask &, const CommandTask &);
void ReportPersonalHandoff(World &, RegimentId, bool unreachable);
bool ValidTask(const CommandTask &);
bool ValidTaskTarget(const World &, const CommandNode &, const CommandTask &);
struct Prepared {
    BrainMemory memory;
    const CommandTask *task{};
    bool new_task{}, expired{};
};
StubResult<Prepared> Prepare(const BrainContext &, Level);
const CommandTask *LiveAssignment(const BrainContext &, TaskId parent, NodeId child);
std::optional<Tick> RecentSupportRequest(const BrainContext &, NodeId child,
                                         const CommandTask *assignment);
bool KnownEnemy(const BrainContext &, const KnownContact &);
bool ObservedSectorPressure(const BrainContext &, const ChildStatus &);
NodeId ReadyReserve(const BrainContext &, NodeId supported, TaskId parent,
                    std::span<const NodeId> unavailable = {});
using DefenseStationCheck = std::function<bool(NodeId, Vec3)>;
using StationFootprint = std::function<FormationFootprint(NodeId)>;
bool StationInBounds(const TerrainFieldBounds &, Pose, FormationFootprint);
void FitAdvanceStations(std::span<CommandTask>, Pose center, std::span<const ChildStatus>,
                        const DefenseStationCheck &, const StationFootprint &, const TerrainFieldBounds *, Level);
StubResult<DecisionProposal> ThinkArmy(const BrainContext &, const DefenseStationCheck &,
                                      const StationFootprint & = {},
                                      const TerrainFieldBounds *siege_bounds = nullptr);
StubResult<DecisionProposal> ThinkGroup(const BrainContext &, std::span<const NodeId> player_regiments,
                                       const DefenseStationCheck &, const StationFootprint & = {},
                                       const TerrainFieldBounds *siege_bounds = nullptr);
const KnownContact *Contact(const BrainContext &, RegimentId = {}, bool enemy = true);
const KnownContact *AttackContact(const BrainContext &, const Prepared &);
const KnownContact *AttackContact(const BrainContext &, const Prepared &,
                                  std::optional<float> maximum_distance);
bool AttackWorthwhile(const BrainContext &, const KnownContact &);
DecisionProposal Finish(const BrainContext &, Prepared, FsmState, TaskStatus, TacticalOption,
                        std::string);
CommandTask ChildTask(const BrainContext &, const Prepared &, const CommandNode &, TaskKind, Vec3,
                      RegimentId = {});
} // namespace battle::command::detail
