#pragma once
#include "battle/FortressSiege.h"
#include <set>
#include <span>

namespace battle {
class LocalMelee;
struct FormationFootprint;
bool MarkSiegeTowerDamage(World &, uint32_t index, UnitId source, EventId cause,
                         std::vector<UnitId> &casualties);
void ApplyStructuralCasualties(World &, std::span<const UnitId> victims, UnitId source, EventId cause,
                               bool projectile, std::string_view reason);
struct FortressPassageFile {
    float offset;
    float stop{std::numeric_limits<float>::infinity()};
};
struct FortressPassageFiles {
    std::array<FortressPassageFile, 2> lanes;
    bool two_files;
    bool Blocked() const {
        return std::isfinite(lanes[0].stop) && (!two_files || std::isfinite(lanes[1].stop));
    }
};
FortressPassageFiles FindFortressPassageFiles(const World &, const RegimentState &,
                                            const FortressTransit &, const LocalMelee * = nullptr,
                                            std::span<const UnitId> ignored = {}, bool inspect_ground_bodies = false);
bool UsesDaykanPassageFiles(const World &, const FortressTransit &);
void ReplanStalledBreach(World &, RegimentState &);
bool IsDestroyedFortressGate(const World &, uint32_t segment);
bool ObserveFortressGateJam(World &, const RegimentState &, const FortressTransit &,
                            std::optional<bool> files_blocked = {});
void AdvanceFortressGateWatch(World &, const LocalMelee *);
bool HoldClearedGateBlocker(const World &, const UnitState &, const RegimentState &);
inline constexpr Tick FortressAssaultClimbTicks = 30;
inline constexpr unsigned FortressGateCaptureTicks = 40;
inline constexpr size_t FortressGateGuardCount = 4;
inline bool IsCapturedFortressGate(const SiegeSegmentState &state) {
    // The open door has no collider. Its capture counter retains any damage,
    // with an unhurt captured door using the original snapshot value of 40.
    return !state.remaining_hits && state.gate_capture_ticks >= FortressGateCaptureTicks &&
        state.gate_capture_ticks < FortressGateCaptureTicks + SiegeGateHits;
}
inline constexpr int SiegeAssaultPriority = PlayerOrderPriority - 1;
inline constexpr float WallReinforcementRadiusM = 30.f;
inline constexpr float DaykanWallGuardRadiusM = 4.f;
inline constexpr uint32_t DefaultFortressBowAmmunition = 10;

inline bool UsesFootBow(const UnitSpec &unit) {
    return unit.platform == BattlePlatform::None && unit.troop != UnitTroop::Mounted &&
        unit.archer && unit.ranged_weapon == RangedWeapon::Bow;
}

inline bool IsDaykanWallPost(const World &world, const UnitSpec &unit, const RegimentState *post) {
    const auto &fort = world.scenario.fortress;
    return fort && fort->castle_town && post && post->wall_detachment &&
        post->team == fort->defending_team && unit.platform == BattlePlatform::None;
}

bool WithinDaykanWallPost(const World &, Vec3 post, Vec3 point);
bool IsDaykanRampartPosition(const World &, Vec3 point);
bool CanReachDaykanReliefPost(const World &, Vec3 home, Vec3 point);
bool ValidateFortressClimbs(const World &);
bool FortressClimbIsClear(const World &, const UnitState &, Vec3 lower, Vec3 upper, bool ascend);
bool EquipmentLandingReserved(const World &, const UnitState &, Vec3 from, Vec3 landing, float radius);

inline bool IsFortressBallista(const World &world, const UnitSpec &unit, const RegimentState *post) {
    return unit.platform == BattlePlatform::Ballista && post && post->wall_detachment &&
           world.scenario.fortress && !world.siege_segments.empty() &&
           post->team == world.scenario.fortress->defending_team;
}

bool WallPostProfileMatches(const UnitSpec &replacement, const UnitSpec &original);
unsigned ReinforceWall(World &, RegimentId reserve, unsigned limit = std::numeric_limits<unsigned>::max());
void ReplenishFortressDefenders(World &, const std::set<RegimentId> &player_regiments);
bool InFortressCourtyard(const MarchFortress &, Vec3);
std::vector<SiegePotentialPoint> AssaultCourts(const MarchFortress &);
std::vector<SiegePotentialPoint> SiegeDefenseObjectives(const World &);
float SiegeGroundScore(const MarchFortress &, std::span<const SiegePotentialPoint>, Vec3,
                       SiegePotentialLayer = SiegePotentialLayer::Attack);
bool FortressAssaultOrdersOverride(const World &, const RegimentState &);
bool CanStageForSiegeEquipment(const World &, const RegimentState &, const SiegeEquipmentState &,
                              const std::set<RegimentId> &players);
bool CanStageForSiegeTower(const World &, const RegimentState &, const SiegeTowerState &,
                          const std::set<RegimentId> &players);
std::optional<Pose> FortressGateDefensePost(const World &);
bool CanGuardFortressGate(const UnitState &);
bool UsesFortressGateDefense(const World &, const RegimentState &);
struct GatehouseRoof {
    Obstacle bounds;
    Vec3 center;
};
std::optional<GatehouseRoof> FortressGatehouseRoof(const World &, uint32_t gate);
bool OnGatehouseRoof(const GatehouseRoof &, Vec3, float tolerance);
bool CanOccupyGatehouse(const World &, const UnitState &);
std::array<Vec3, 8> GatehouseGuardPosts(const World &, uint32_t gate, const GatehouseRoof &);
bool HasReservedGateGuardPost(const World &, const UnitState &);
bool SiegeEquipmentOccupiesDoorway(const World &, uint32_t gate);
float FortressRamPassageLimit(const World &, Pose from, Pose to, FormationFootprint,
                              const SiegeEquipmentState *moving = nullptr);
void AdvanceFortressGateCapture(World &);
struct FortressWallBay {
    Obstacle bounds;
    float height;
    bool Contains(Vec3) const;
};
std::vector<FortressWallBay> FortressWallBays(const World &);
std::optional<size_t> FortressWallBayAt(std::span<const FortressWallBay>, Vec3);
bool UsesCourtyardAssault(const World &, const RegimentState &);
void AppendDeckPotentialDebug(const World &, bool ramparts, std::vector<SiegePotentialPoint> &);
bool IsInwardAssaultTransit(const World &, const RegimentState &);
const UnitState *CourtyardAttackTarget(const World &, const RegimentState &);
void AdvanceIncomingCourtyardFiles(World &, const RegimentState &, std::span<const UnitId>,
                                   float dt, const LocalMelee *);
std::vector<bool> AdvanceCourtyardAssault(World &, float dt, const LocalMelee *);
} // namespace battle
