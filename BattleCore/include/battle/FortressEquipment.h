#pragma once

#include "World.h"
#include <set>
#include <string_view>

namespace battle {
inline constexpr Tick SiegeLadderRaiseTicks = 32;
inline constexpr float SiegeExteriorLadderRunM = 2.45f;
inline float SiegeExteriorLadderWallRise(const MarchFortress &fort) {
    // The highest merlons on the full-size FortWall rise 1.055 m above the 4.8 m deck.
    return fort.walk_height * (5.855f / 4.8f) + .10f;
}
inline constexpr Tick SiegeRamPeriodTicks = 40;
inline constexpr Tick SiegeRamImpactTicks = 14;

void InitializeFortressEquipment(World &);
bool ValidateFortressEquipment(const World &);
bool CanClaimFortressEquipment(const World &, const Command &);
bool CanOperateFortressEquipment(const World &, const Command &);
class NavigationService;
void PlanFortressRam(World &, const NavigationService &, const std::set<RegimentId> &player_regiments);
void PlanFortressLadder(World &, const NavigationService &, const std::set<RegimentId> &player_regiments);
Vec3 ClearFortressRamApproach(const World &, const NavigationService &, const RegimentState &, Pose staging);
Vec3 FortressRamClearanceGoal(const World &, const RegimentState &, const UnitState &, Vec3 station);
enum class FortressPickupStatus : uint8_t { Ready, NeedInfantry, SignalBlocked, Unavailable };
FortressPickupStatus AssessFortressPickup(const World &, const Command &);
struct FortressEquipmentChoice {
    uint32_t pickup{};
    uint32_t operation{};
    FortressPickupStatus pickup_status{FortressPickupStatus::Unavailable};
};
FortressEquipmentChoice ChooseFortressEquipment(const World &, UnitId, RegimentId, SiegeEquipmentKind);
Status HandleFortressEquipmentCommand(World &, const Command &, const NavigationService *nav = nullptr);
inline constexpr std::string_view FortressPickupOrdered = "fortress equipment pickup ordered";
inline constexpr std::string_view FortressPickupClaimed = "fortress equipment crew assigned";
inline constexpr std::string_view FortressPickupFailed = "fortress equipment approach failed";
inline constexpr std::string_view FortressPickupCancelled = "fortress equipment approach replaced";
void AdvanceFortressEquipment(World &);
float SiegeEquipmentTravelLimit(const World &, RegimentId);
bool RamHasTravelPriority(const World &, RegimentId);
bool RoutineOrderBlockedBySiegeEquipment(const World &, const RegimentState &, const Order &);
bool HoldAutonomousSiegeStation(const World &, const RegimentState &);
bool IsSiegeEquipmentCrew(const World &, UnitId);
bool IsFortressAssaultTrooper(const World &, const UnitState &);
std::optional<Vec3> ExternalFortressLadderDestination(const World &, Vec3 position, bool ascend);
} // namespace battle
