#pragma once
#include "battle/Combat.h"
#include "battle/Magic.h"
namespace battle {
MagicSchool MagicCircleRegimentSchool(const World &, const RegimentState &);
std::optional<Vec3> DeathRingDestination(const World &, const RegimentState &);
inline void FaceMagicCircleCenter(Pose &member, Vec3 center) {
    const auto inward = center - member.position;
    if (inward.x * inward.x + inward.y * inward.y > .000001f)
        member.yaw = std::atan2(inward.y, inward.x);
}
Status StartMagicCast(World &, const Command &);
void UpdateAutomaticMagic(World &, std::span<const UnitId> requested);
bool GraveMagicActionInRange(const World &, const UnitState &);
class NavigationService;
void AdvanceAutomaticMagicSupport(World &, float dt, const NavigationService &);
void ResolveMagicCasts(World &);
void UpdateMagicEffects(World &);
void RecordMagicCasualty(World &, UnitId source, UnitState &victim);
void ApplyMagicLethalHit(World &, UnitId source, UnitState &victim);
void ApplyMagicWound(World &, UnitId source, UnitState &victim);
float MonsterWoundDamage(const World &, const UnitState &);
void UpdateBattleOutcome(World &);
bool IsMaintainedSpell(SpellKind);
struct FormationBlock;
struct FormationFootprint;
inline constexpr float FireWallClearanceM = 5.f;
void AddBookTerrainBlocks(const World &, std::vector<FormationBlock> &, std::vector<FormationBlock> &fire_walls);
float FireWallMovementLimit(const World &, Pose from, Pose to, FormationFootprint);
void ConstrainFireWallMovement(World &, UnitState &, Vec3 previous);
bool MagicBlocksShot(const World &, Vec3 from, Vec3 to);
void CheckFireWallCrossing(World &, UnitState &, Vec3 previous);
BookModifiers MagicModifiers(const World &, RegimentId, UnitId = {});
int MagicMeleePower(const World &, RegimentId, UnitId = {});
int MagicWerewolfStrikes(const World &, const UnitState &);
int MagicDefense(const World &, RegimentId, UnitId = {});
float MagicMovementMultiplier(const World &, RegimentId, UnitId = {});
float MagicMoralePenalty(const World &, RegimentId);

inline uint64_t DeterministicRollBits(uint64_t seed, Tick tick, UnitId unit, uint64_t salt) {
    uint64_t x = seed ^ (tick * 0x9e3779b97f4a7c15ull) ^ (unit.value * 0xbf58476d1ce4e5b9ull) ^ salt;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

inline int32_t DeterministicD20(uint64_t seed, Tick tick, UnitId unit, uint64_t salt) {
    return int32_t(DeterministicRollBits(seed, tick, unit, salt) % 20) + 1;
}

inline bool PassesD20Attack(const World &w, const UnitState &source, const UnitState &target, bool projectile = false,
                            bool forfeited_defense = false) {
    constexpr uint64_t AttackSalt = 0x443230415454414bull;
    return !source.d20 || !target.d20 || DeterministicD20(w.seed, w.tick, source.id, AttackSalt) +
        source.d20->attack_bonus + MagicModifiers(w, source.regiment, source.id).attack >=
        (forfeited_defense ? 0 : target.d20->defense + MagicDefense(w, target.regiment, target.id) +
            (projectile ? MagicModifiers(w, target.regiment, target.id).ranged_defense +
                (IsAirbornePegasus(w, target) ? 2 : 0) : 0));
}
} // namespace battle
