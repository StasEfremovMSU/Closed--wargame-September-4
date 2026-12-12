#pragma once
#include "battle/Spatial.h"
#include "battle/World.h"

namespace battle {
class LocalMelee;

// Valid between the end of unit movement and the first change to world units.
class FinalGroundIndex {
  public:
    FinalGroundIndex(const World &world, const LocalMelee &contact) : world_(world), contact_(contact) {}
    const SpatialIndex &Index();
    std::span<const int32_t> Teams() const { return teams_; }
    float MaxRadius() const { return max_radius_; }
    bool FinitePositions() const { return finite_positions_; }

  private:
    const World &world_;
    const LocalMelee &contact_;
    std::optional<SpatialIndex> index_;
    std::vector<int32_t> teams_;
    float max_radius_{};
    bool finite_positions_{true};
};

struct StepProfile;
void BuildCombatEvents(const World &, std::vector<BattleEvent> &, uint64_t *checks,
                       const LocalMelee *, std::span<const UnitId> moving_siege,
                       const Command *field_gun_shot, StepProfile *, FinalGroundIndex *);
} // namespace battle
