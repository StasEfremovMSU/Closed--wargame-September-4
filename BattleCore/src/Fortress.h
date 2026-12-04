#pragma once
#include "battle/World.h"
#include <set>
#include <span>

namespace battle {
class LocalMelee;
inline constexpr Tick FortressAssaultClimbTicks = 30;
inline constexpr int SiegeAssaultPriority = PlayerOrderPriority - 1;
inline constexpr float WallBowRangeMultiplier = 1.30f;
inline constexpr float WallBallistaRangeMultiplier = 1.30f;
inline constexpr float WallReinforcementRadiusM = 30.f;

inline bool IsFortressBallista(const World &world, const UnitSpec &unit, const RegimentState *post) {
    return unit.platform == BattlePlatform::Ballista && post && post->wall_detachment &&
           world.scenario.fortress && !world.siege_segments.empty() &&
           post->team == world.scenario.fortress->defending_team;
}

bool WallPostProfileMatches(const UnitSpec &replacement, const UnitSpec &original);
unsigned ReinforceWall(World &, RegimentId reserve, unsigned limit = std::numeric_limits<unsigned>::max());
void ReplenishFortressDefenders(World &, const std::set<RegimentId> &player_regiments);
bool InFortressCourtyard(const MarchFortress &, Vec3);
std::optional<int32_t> LivingCourtyardArmyCommand(const World &);
bool FortressAssaultOrdersOverride(const World &, const RegimentState &);
std::optional<Pose> FortressGateDefensePost(const World &);
bool CanGuardFortressGate(const UnitState &);
bool UsesFortressGateDefense(const World &, const RegimentState &);
std::optional<Vec3> FortressLadderDeckClearance(const World &, const UnitState &, float step);
bool UsesCourtyardAssault(const World &, const RegimentState &);
bool IsInwardAssaultTransit(const World &, const RegimentState &);
const UnitState *CourtyardAttackTarget(const World &, const RegimentState &);
void AdvanceIncomingCourtyardFiles(World &, const RegimentState &, std::span<const UnitId>,
                                   float dt, const LocalMelee *);
std::vector<bool> AdvanceCourtyardAssault(World &, float dt, const LocalMelee *);
} // namespace battle
