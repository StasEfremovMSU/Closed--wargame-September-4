#pragma once

#include "battle/World.h"
#include <unordered_map>

namespace battle {
class LocalMelee;

// A transient index of current poses for sequential courtyard and equipment moves.
class FortressBodies {
public:
    explicit FortressBodies(const World &, const LocalMelee *contact = nullptr,
                            std::optional<Obstacle> vicinity = {});
    float Radius(const UnitState &) const;
    float MaxRadius() const { return max_radius_; }
    bool Occupied(const UnitState &, Vec3 point, float margin = 0.f) const;
    float MoveLimit(const UnitState &, Vec3 to, float margin = 0.f) const;
    float MoveLimit(const UnitState &, Vec3 from, Vec3 to, float margin = 0.f) const;
    void Move(UnitState &, Vec3 to);
    size_t Count(Obstacle bounds, float height, float tolerance) const;
    std::vector<const UnitState *> Nearby(Vec3, float reach) const;

private:
    using Cell = std::pair<int64_t, int64_t>;
    static Cell CellAt(Vec3);
    static uint64_t Key(Cell);
    bool InVicinity(Vec3, float radius) const;
    template<class Predicate> bool Visit(Obstacle bounds, Predicate) const;

    const World &world_;
    std::optional<Obstacle> vicinity_;
    std::vector<float> radii_;
    std::unordered_map<uint64_t, std::vector<const UnitState *>> cells_;
    float max_radius_{};
};
} // namespace battle
