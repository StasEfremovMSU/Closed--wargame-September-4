#pragma once
#include "World.h"
#include <string_view>
namespace battle {
void ApplyBansrotTraits(UnitSpec &, BansrotProfile);
bool IsBansrotRegiment(const World &, const RegimentState &);
inline constexpr std::string_view FieldGunCanisterReason = "field gun canister";
inline constexpr std::string_view FieldGunRoundShotReason = "field gun round shot";
inline constexpr std::string_view FieldGunRejectedReason = "field gun unavailable or target blocked";
inline constexpr std::string_view FieldGunImpossibleShotReason = "field gun shot has no chance to hit";
inline constexpr std::string_view OfficerArrowDodgeReason = "officer moved clear of arrow";
inline constexpr std::string_view SiegeMantletImpactReason = "arrow struck siege mantlet";
inline constexpr std::string_view ControlledOffHandStrikeReason = "off-hand strike";
inline constexpr std::string_view ControlledDragonSweepReason = "dragon sweep";
// Reserved UnitSpec::equipment ID for the dual-axe loadout. Carried by existing save/replay data.
inline constexpr uint32_t PairedAxesEquipmentId = 0x80000001u;
inline constexpr float FieldGunOfficerReachM = 14.f;
inline constexpr float FieldGunSectorHalfAngle = Pi * .25f;
inline constexpr float ProjectileRangeScale = 1.5f;
inline constexpr float FieldGunCanisterRangeM = 28.f * ProjectileRangeScale;
inline constexpr float CatapultMinimumRangeM = 10.f;
inline constexpr float BaseProjectileRange(const WeaponSpec &weapon) {
    return weapon.range * ProjectileRangeScale;
}
inline bool IsAirbornePegasus(const World &world, const UnitState &unit) {
    if (unit.pose.position.z <= 0.f || unit.troop != UnitTroop::Mounted)
        return false;
    const auto *regiment = FindRegiment(world, unit.regiment);
    return regiment && regiment->flight_capable;
}
inline bool ArtilleryCanTarget(const World &world, const UnitState &source, const UnitState &target) {
    return !IsSiegeEngine(source.platform) || !IsAirbornePegasus(world, target);
}
float BaseProjectileRange(const UnitSpec &);
float ProjectileDistance(Vec3 from, Vec3 to);
float ProjectileRange(const World &, const UnitState &, Vec3 target, FireDiscipline = FireDiscipline::AtWill);
float MaxProjectileRange(const World &, const UnitState &, FireDiscipline = FireDiscipline::AtWill);
UnitId SelectControlledFigureTarget(const World &, const UnitState &, float aim_yaw);
enum class ManualFieldGunStatus : uint8_t {
    NoBattery, Distant, Empty, Reloading, Deploying, Unavailable, NoTarget, OutsideSector, OutOfRange, Blocked, Ready,
    ImpossibleShot
};
struct ManualFieldGunAim {
    ManualFieldGunStatus status{ManualFieldGunStatus::NoBattery};
    UnitId gun{}, target{};
    Vec3 point{};
    float distance_m{}, range_m{};
    Tick ready_tick{}, travel_ticks{};
    uint32_t ammunition{};
    bool canister{};
};
inline constexpr Tick LightFieldGunDeployTicks = 42;
inline bool FieldGunCanFireWhenStationary(const World &world, const UnitState &gun) {
    const auto *battery = FindRegiment(world, gun.regiment);
    return gun.field_gun_deploy_until <= world.tick && (!battery || !battery->battery_limbered);
}
// FireFieldGun carries its optional station in order.target_unit. Older orders select automatically.
ManualFieldGunAim AssessManualFieldGun(const World &, UnitId officer, UnitId target = {}, UnitId station = {});
enum class RegimentFireStatus : uint8_t {
    NoDesignation, Ceased, NoTarget, NoAmmunition, Waiting, Blocked, Ready,
    OutOfRange, OutsideArc, TerrainObstruction, FriendlyObstruction, MeleeObstruction, ImpossibleShot
};
RegimentFireStatus AssessRegimentFireDirective(const World &, RegimentId);
RegimentFireStatus AssessRegimentSiegeTarget(const World &, RegimentId, uint32_t segment);
bool HasProjectileAmmunition(const World &, const UnitState &);
enum class FireLaneMask : uint8_t { Clear, Cover, Terrain, Friendly, Melee, Risky, ImpossibleShot };
struct FireSectorSegment {
    Vec3 from, to;
    FireLaneMask mask{};
};
// A sampled fan from the frontmost central available archer. Shares targeting geometry with combat.
std::vector<FireSectorSegment> SampleFireSector(const World &, const RegimentState &,
                                                unsigned rays_per_side = 6, unsigned samples = 24);
bool SmokeObscures(const World &, Vec3 from, Vec3 to);
uint32_t RangedPhase(UnitId, RegimentId, uint32_t cohorts);
float HitProbability(float base_accuracy, float skill, float distance, float range);
// Bearing from the defender to the attacker at their current positions.
AttackAspect ClassifyAttackAspect(const World &, const UnitState &attacker,
                                  const UnitState &defender);
void BuildCombatEvents(const World &, std::vector<BattleEvent> &,
                       uint64_t *neighbor_checks = nullptr);
class LocalMelee;
struct StepProfile;
void BuildCombatEvents(const World &, std::vector<BattleEvent> &, uint64_t *neighbor_checks,
                       const LocalMelee *, std::span<const UnitId> moving_siege, const Command *field_gun_shot,
                       StepProfile *profile = nullptr);
void CommitCombatEvents(World &, std::span<const BattleEvent>);
void UpdateKneelingFire(World &);
void PrepareKneelingFire(World &, std::vector<BattleEvent> &);
inline constexpr Tick KneelingFireWindupTicks = 12;
inline constexpr Tick KneelingFireRecoveryTicks = 54;
inline constexpr Tick SiegeLizardWindupTicks = 8;
void UpdateMorale(World &);
} // namespace battle
