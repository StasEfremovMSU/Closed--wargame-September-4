#pragma once
#include "Brains.h"
#include "Setup.h"

namespace battle {
class NavigationService;
struct World;
} // namespace battle
namespace battle::command {
struct NodeRuntime {
    bool operator==(const NodeRuntime &) const = default;
    NodeId node{};
    BrainMemory memory;
    std::vector<CommandTask> orders;
    std::vector<SituationReport> reports;
    BrainSchedule schedule;
    OrderId last_order_id{};
    std::vector<CommandTask> sent_tasks;
};

struct CommandState {
    bool operator==(const CommandState &) const = default;
    CommandHierarchy hierarchy;
    std::vector<NodeRuntime> nodes;
    CommunicationsState communications;
    TaskId next_task_id{1};
    MessageId next_message_id{1};
};

bool ValidTaskRequest(const CommandTask &);
StubResult<bool> InitializeCommand(World &);
StubResult<TaskId> SubmitTask(World &, CommandTask, std::optional<IssueRevision> input_revision = {});
bool CanOrderScopedAttack(const World &, UnitId);
std::vector<Command> PlanStaffOrders(const World &, UnitId, StaffDirective, RegimentId selected,
                                     std::optional<Vec3> point, RegimentId enemy,
                                     std::span<const NodeId> unavailable_reserve_groups = {});
bool StaffTaskAddress(const CommandHierarchy &, const CommandTask &);
NodeId StaffReserveRegiment(const CommandState &, NodeId group);
std::vector<Command> PlanScopedAttacks(const World &, const NavigationService &, UnitId,
                                       std::span<const RegimentId> excluded = {});
bool UsesStaffCourier(const World &, NodeId sender, NodeId recipient);
struct ArmyAdjutantRoster {
    uint32_t ready{}, delivering{}, coming_to_staff{}, lost{}, recruited{};
    RegimentId donor{};
};
inline constexpr std::string_view ArmyAdjutantRecruitedReason = "cavalry rider transferred to army staff";
inline constexpr std::string_view ArmyAdjutantUnavailableReason = "no reachable cavalry rider for army staff";
std::optional<ArmyAdjutantRoster> InspectArmyAdjutants(const World &, UnitId general);
Pose ArmyStaffStation(Pose commander, SupportDuty duty, size_t index);
StubResult<bool> UpdateCommand(World &, const NavigationService &,
                               const ITacticalEvaluator *group_policy = nullptr,
                               bool group_order_commitment = false);
void WakeCommandForPanicChange(World &, RegimentId);
battle::Result<bool> ValidateCommandState(const World &, const CommandState &);
uint64_t CommandStateHash(const CommandState &);
uint64_t CommandSetupHash(const CommandSetup &);
uint64_t CommandTaskHash(const CommandTask &);
} // namespace battle::command
