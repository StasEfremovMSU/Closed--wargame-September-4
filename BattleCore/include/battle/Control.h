#pragma once
#include "World.h"
#include <string_view>
namespace battle {
class NavigationService;
class LocalMelee;
bool CanCommandRegiment(const World &, UnitId, RegimentId);
bool CanTemporarilyCommandRegiment(const World &, UnitId, RegimentId);

enum class LocalSignalStatus : uint8_t {
    Ready, NoOfficer, NoRegiment, EnemyRegiment, OutsideCommand, OutOfRange
};
struct LocalSignalAssessment {
    LocalSignalStatus status{LocalSignalStatus::NoOfficer};
    bool temporary_command{};
    float base_range_m{}, range_m{}, distance_m{};
    UnitId receiver{}, standard_bearer{}, musician{};
    size_t sampled_units{};
};

LocalSignalAssessment AssessLocalSignal(const World &, UnitId, RegimentId);
std::string_view LocalSignalRejectionReason(LocalSignalStatus);
bool CanContinueRegimentFollow(const World &, UnitId, RegimentId);
Status AcquireControl(World &, UnitId);
Status ReleaseControl(World &, UnitId);
RegimentId ControlledMagicCircleRegiment(const World &);
Status SetExternalPose(World &, UnitId, Pose, Tick);
Status ApplyControlCommand(World &, const Command &);
bool CanStandOnFortressDeck(const World &, Vec3);
inline constexpr float FortressLadderUseReachM = 2.4f;
std::optional<Vec3> FortressLadderDestination(const World &, UnitId, bool ascend);
inline constexpr std::string_view FortressLadderAscended = "fortress ladder ascended";
inline constexpr std::string_view FortressLadderDescended = "fortress ladder descended";
void ClearRegimentFollowing(World &, UnitId);
bool UpdateRegimentFollowing(World &, RegimentState &, const NavigationService &);
inline RegimentId AttachedInfantry(const RegimentState &figure) {
    return figure.order && figure.order->status == OrderStatus::Active &&
        figure.order->type == OrderType::AttachToInfantry ? figure.order->target_regiment : RegimentId{};
}
bool IsIndependentMeleeFigure(const World &, const UnitState &);
bool CanAttachToInfantry(const World &, const RegimentState &figure, const RegimentState &infantry);
RegimentId NearbyInfantryRegiment(const World &, const UnitState &);
void DetachFromInfantry(RegimentState &);
void UpdateInfantryAttachment(World &, RegimentState &, UnitState &, Vec3 previous);
void AdvanceInfantryAttachment(World &, RegimentState &, float dt, const NavigationService &, const LocalMelee *);
bool CanEnterFrontRank(const World &, const RegimentState &, const UnitState &);
const RegimentState *ReadyCommandRankRegiment(const World &);
Pose RankCommandPost(const RegimentState &, RegimentFollowPosition);
bool IsRearRankMarching(const World &, const RegimentState &);
const RegimentState *ReadyRearRankRegiment(const World &);
Pose RearRankCommandPost(const RegimentState &);
void ClearPersonalActions(UnitState &);
void AdvanceControlled(World &, float dt_seconds, const RegimentState *rear_rank = nullptr);
void AdvanceControlled(World &, float dt_seconds, const RegimentState *rear_rank, const NavigationService *);
void AdvanceControlled(World &, float dt_seconds, const RegimentState *rear_rank, const NavigationService *,
                       const LocalMelee *);
} // namespace battle
