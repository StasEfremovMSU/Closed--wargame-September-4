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
inline constexpr float PalaepaphosLightRamScale = .55f;
inline constexpr uint32_t PalaepaphosCatapultAmmunition = 24;
// A heavy engine can reach the keep over the outer town from behind the assault lines.
inline constexpr float CastleTownCatapultRange = 85.f;
bool IsPalaepaphosLightRam(const World &, const SiegeEquipmentState &);
inline constexpr Tick SiegeTowerLowerTicks = 44;
inline constexpr unsigned SiegeTowerMaxHits = 3;
inline constexpr float SiegeTowerBridgeHingeM = 2.04f;
inline constexpr float SiegeTowerBridgeReachM = 5.39f;
inline constexpr float SiegeTowerBridgeHeightM = 4.8f;
inline constexpr float SiegeTowerRoofM = 7.18f;
inline constexpr float SiegeMantletSpeed = 1.15f;
inline float SiegeTowerBridgeElevation(const MarchFortress &fort, const SiegeTowerState &tower) {
    // The bridge clears the merlons, with a step down inside the parapet.
    return tower.landing.z + fort.wall_half_thickness * (1.105f / .8f);
}
inline float SiegeLadderDeckHeight(const MarchFortress &fort, const SiegeEquipmentState &ladder) {
    return ladder.outer_landing ? ladder.outer_landing->z : fort.walk_height;
}
inline float SiegeLadderWallRise(const MarchFortress &fort, const SiegeEquipmentState &ladder) {
    return ladder.outer_landing ? ladder.outer_landing->z + fort.wall_half_thickness * (1.055f / .8f) + .1f
                                : SiegeExteriorLadderWallRise(fort);
}

void InitializeFortressEquipment(World &);
bool ValidateFortressEquipment(const World &);
bool CanClaimFortressEquipment(const World &, const Command &);
bool CanOperateFortressEquipment(const World &, const Command &);
class NavigationService;
void PlanFortressRam(World &, const NavigationService &, const std::set<RegimentId> &player_regiments);
void PlanFortressLadder(World &, const NavigationService &, const std::set<RegimentId> &player_regiments);
void PlanFortressTowerSupport(World &, const NavigationService &, const std::set<RegimentId> &player_regiments);
bool AssignedToSiegeTower(const World &, const RegimentState &);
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
bool IsSiegeTowerArcher(const World &, UnitId);
bool ReleaseSiegeTowerOccupant(World &, UnitId);
Vec3 SiegeTowerAimPoint(const SiegeTowerState &);
bool DamageSiegeTower(World &, uint32_t index, UnitId source, EventId cause);
bool IsFortressAssaultTrooper(const World &, const UnitState &);
std::optional<Vec3> ExternalFortressLadderDestination(const World &, Vec3 position, bool ascend, float reach);
} // namespace battle
