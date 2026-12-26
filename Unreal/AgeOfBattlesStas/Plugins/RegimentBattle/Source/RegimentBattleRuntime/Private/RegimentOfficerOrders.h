#pragma once

#include "CoreTypes.h"
#include "Containers/Map.h"
#include "Containers/StringView.h"
#include "Internationalization/Text.h"
#include "Math/Vector.h"
#include "Misc/Optional.h"
#include <span>

THIRD_PARTY_INCLUDES_START
#include "battle/Control.h"
#include "battle/Navigation.h"
#include "battle/World.h"
THIRD_PARTY_INCLUDES_END

enum class ERegimentPlayerOrder : uint8;
struct FRegimentOrderPresentation;
struct FMergonFortress;

namespace RegimentOfficerOrders
{
struct FFormationContext
{
    FStringView Era;
    FStringView Faction;
};

struct FIncomingOrder
{
    battle::command::NodeId Sender;
    battle::command::TaskKind Action;
    battle::command::DeliveryChannel Channel;
    battle::command::StaffDirective StaffDirective{};
};

std::optional<FIncomingOrder> IncomingOrder(const battle::World&, battle::UnitId Receiver);

uint8 SpecialFormations(const battle::World&, const battle::RegimentState&, FFormationContext);
ERegimentPlayerOrder FormationOrder(battle::FormationShape);
FText FormationName(battle::FormationShape);

class FPlayerOrderJournal
{
public:
    void Observe(const battle::World&);
    const battle::Order* Latest(battle::RegimentId Regiment, battle::OfficerId Issuer) const;

private:
    TMap<uint64, TMap<uint64, battle::Order>> Orders;
};

struct FManeuverConflict
{
    battle::RegimentId Other;
    battle::Vec3 Position;
    float Seconds;
    bool bDestinationOverlap = false;
};
struct FManeuverRoute
{
    battle::RegimentId Id;
    battle::Pose Start;
    battle::Pose Goal;
    std::optional<uint32_t> Columns;
    std::vector<battle::Pose> Path;
    bool bReachable = false;
    std::optional<FManeuverConflict> TrafficConflict{};
    bool bRedoubtStation = false;
    bool bIndependentRoute = false;
    battle::Tick WaitTicks = 0;
    bool bFortressTransit = false;
    bool bFrontageBlocked = false;
    bool bFixedFrontage = false;
    uint32 CorridorColumns = 0;
};

battle::FormationFootprint ManeuverArrivalFootprint(const battle::RegimentState&, const FManeuverRoute&);
FText DescribeManeuver(const battle::World&, const battle::RegimentState&, const FManeuverRoute&);
FText DescribeCharge(const battle::World&, const battle::RegimentState&);

std::vector<FManeuverRoute> PreviewManeuver(const battle::World&, const battle::NavigationService&,
    battle::RegimentId, battle::Vec3 Begin, std::optional<battle::Vec3> End, bool bGroup, bool bPreserveFacing = false,
    std::span<const battle::CommandEnvelope> Pending = {}, bool bAllowFortressTransit = false);
void CheckManeuverConflicts(const battle::World&, const battle::NavigationService&, std::span<FManeuverRoute>,
    battle::OrderType, battle::MovementPace, std::span<const battle::CommandEnvelope>);
FText QueueManeuver(const battle::World&, std::span<const FManeuverRoute>, battle::OrderType,
    battle::MovementPace, std::vector<battle::CommandEnvelope>&, uint64& Sequence, const battle::NavigationService&);
std::optional<FText> QueueStaffHold(const battle::World&, std::span<const battle::RegimentId> Recipients,
    std::vector<battle::CommandEnvelope>&, uint64& Sequence);
FText QueueScopedAttack(const battle::World&, const battle::NavigationService&,
    std::span<const battle::RegimentId> Excluded, std::vector<battle::CommandEnvelope>&, uint64& Sequence);
FRegimentOrderPresentation DescribeOrder(const battle::World& World, const battle::RegimentState& Regiment,
    std::span<const battle::CommandEnvelope> Pending, bool bPaused, const FPlayerOrderJournal* Journal = nullptr);
FText DescribeFireActivity(const battle::World&, const battle::RegimentState&);
FText DescribeSiegeTarget(const battle::World&, const battle::RegimentState&, uint32 Segment, bool bPreview);
battle::UnitId FindOfficer(const battle::World& World, uint64 NodeId);
uint64 MagicPickerNode(battle::UnitId Caster);
uint64 DragonPickerNode(battle::UnitId Dragon);
uint64 IndependentMeleePickerNode(battle::UnitId Unit);
bool IsDragonPickerNode(uint64 NodeId);
battle::UnitId ResolvePickerUnit(const battle::World& World, uint64 NodeId);
battle::UnitId PendingOfficer(const battle::World&, std::span<const battle::CommandEnvelope>);
std::vector<battle::RegimentId> HoldRecipients(const battle::World&, battle::RegimentId Selected, bool bWing);
bool CanSelectRegiment(const battle::World&, battle::UnitId Officer, battle::RegimentId Regiment);
std::vector<battle::RegimentId> Regiments(const battle::World& World, battle::UnitId Officer);
bool IsWallOrder(ERegimentPlayerOrder);
std::vector<battle::RegimentId> WallPosts(const battle::World&, battle::UnitId Officer);
FText LocalSignalBlocker(battle::LocalSignalStatus);
FText LocalSignalText(const battle::LocalSignalAssessment&);
FText QueueOrder(const battle::World& World, const battle::NavigationService& Navigation,
    battle::RegimentId Regiment, ERegimentPlayerOrder Order, std::optional<battle::Vec3> Cursor,
    std::vector<battle::CommandEnvelope>& Pending, uint64& NextSequence, FFormationContext FormationContext = {},
    battle::RegimentId Target = {}, bool bDetachedScreen = false, battle::UnitId TargetUnit = {}, uint32 SiegeSegment = 0);
bool FireTargetAboveArtillery(const battle::World&, const battle::RegimentState& Source,
    const battle::RegimentState& Target, battle::UnitId TargetUnit = {});
battle::RegimentId PointedEnemy(const battle::World&, battle::Vec3 Cursor, bool bFleeingOnly = false,
    bool bDetachedScreen = false);
struct FEnemyOrderPick
{
    battle::RegimentId Regiment;
    battle::UnitId Unit;
    battle::Vec3 Point;
};
std::optional<FEnemyOrderPick> PointedEnemyRay(const battle::World&, const FVector& OriginMetres,
    const FVector& Direction, const TOptional<FVector>& GroundMetres, bool bFleeingOnly = false,
    bool bDetachedScreen = false, const FMergonFortress* Fortress = nullptr);
battle::UnitId PersonalTarget(const battle::World& World, float AimYaw, bool bDragonBreathOnly = false, bool bReadyOnly = false);
battle::RegimentId EnemyAhead(const battle::World&, const battle::UnitState&, battle::Vec3 Forward);
bool SeesEnemyAhead(const battle::World& World, const battle::UnitState& Officer, battle::Vec3 Forward);
}
