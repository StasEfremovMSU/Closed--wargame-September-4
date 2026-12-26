#pragma once
#include "Navigation.h"
#include "World.h"
#include <vector>

namespace battle {
inline constexpr unsigned SiegeWallHits = 5;
inline constexpr unsigned SiegeGateHits = 5;

uint32_t FortressGateSegment(const World &);
uint32_t FortressOuterGateSegment(const World &);
bool FortressOuterLineBreached(const World &);
uint32_t FortressAssaultGateSegment(const World &);
uint32_t SiegeSegmentAt(const World &, Vec3);
bool SiegeSegmentIntact(const World &, uint32_t);
bool SiegeWallSectionCollapsed(const World &, uint32_t);
bool IsGateJamImmobilized(const World &, const GateJam &);
Vec3 SiegeSegmentAimPoint(const World &, uint32_t);
bool DamageSiegeSegment(World &, uint32_t segment, UnitId source, unsigned hits = 1, EventId cause = {});
bool FortressAllowsShot(const World &, Vec3 from, Vec3 to);
bool FortressDeckMeleePath(const World &, Vec3 from, Vec3 to);
bool FortressMeleePath(const World &, Vec3 from, Vec3 to);
struct FortressRoofLadder {
    Vec3 lower, upper;
    std::optional<std::array<Vec3, 2>> roof_lip{};
};
std::vector<FortressRoofLadder> FortressRoofLadderPaths(const MarchFortress &);
std::vector<std::pair<Vec3, Vec3>> FortressRoofLadders(const MarchFortress &);
std::vector<std::pair<Vec3, Vec3>> FortressGroundStairs(const MarchFortress &);
enum class SiegePotentialLayer { Attack, Defense, Ramparts };
enum class SiegePotentialKind {
    Equipment, Breach, Entrance, Courtyard, Gatehouse, BallistaTower, ArcherTower, WallArchers, DefendedWall, EmptyWall,
    Terrain, Threat, OuterCourt, InnerCourt, CitadelCourt, Intruder
};
struct SiegePotentialPoint {
    Vec3 position;
    SiegePotentialKind kind;
    float value;
    float spacing{};
    uint8_t enclosure{}; // Terrain samples only. 0 outside, 1 outer, 2 inner.
};
struct SiegeGateRoofManning {
    Vec3 threshold;
    float shoulder_reach;
    size_t occupants;
    size_t capacity;
};
std::vector<SiegeGateRoofManning> SiegeGateRoofManningDebug(const World &);
struct SiegeClimbJam {
    UnitId unit;
    Vec3 from, landing;
    Tick stalled_ticks;
    bool going_up;
};
std::vector<SiegeClimbJam> SiegeClimbJamsDebug(const World &);
struct SiegePassageAssignment {
    RegimentId regiment;
    uint32_t segment;
    Vec3 entry, exit;
    Pose assembly;
    bool pending;
};
std::vector<SiegePassageAssignment> SiegePassageAssignmentsDebug(const World &);
// Ground values range from 0 to 100. Only terrain samples have nonzero spacing.
// Rampart values are ranks, with 1 the highest priority.
std::vector<SiegePotentialPoint> SiegePotentialDebug(const World &, SiegePotentialLayer);
// Ground values are distance credits in meters. Rampart values are ranks, with 1 the highest priority.
std::vector<SiegePotentialPoint> SiegePotentialDebug(const World &, bool ramparts);
void PlanFortressAssault(World &, const NavigationService &);
PathResult FindFortressTransitRoute(const World &, const RegimentState &, Pose goal);
bool UpdateFortressTransit(World &, RegimentState &, const NavigationService *new_order_navigation = nullptr);
bool IsSiegeAttacker(const World &, int32_t team);
std::optional<int32_t> LivingCourtyardArmyCommand(const World &);
} // namespace battle
