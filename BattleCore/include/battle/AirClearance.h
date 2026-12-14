#pragma once

#include "Formation.h"
#include "Magic.h"
#include "World.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace battle {
// Draw high flyers apart while preserving their logical flight levels.
class AirClearance {
  public:
    void Rebuild(const World &world) {
        flyers_.clear();
        // A whole formation shares its offset. Independent skiffs use unit IDs.
        for (const auto &unit : world.units)
            if (unit.time_skiff && unit.alive && unit.pose.position.z > BlendStartM)
                flyers_.push_back({{{}, unit.id}, unit.pose.position, 3.5, 2.4, 1.4});
        for (const auto &regiment : world.regiments) {
            if (!regiment.flight_capable || regiment.units.empty() || regiment.pose.position.z <= BlendStartM ||
                IsInTimeCorridor(world, regiment.id))
                continue;
            const auto *lead = FindUnit(world, regiment.units.front());
            const bool dragon = lead && EffectiveMonsterKind(*lead) == MonsterKind::Dragon;
            const auto size = Footprint(regiment);
            const double radius = .5 * std::hypot(size.width_m, size.depth_m);
            flyers_.push_back({{regiment.id, {}}, regiment.pose.position, radius + (dragon ? 5. : 1.5),
                dragon ? 7. : 2.8, dragon ? 1. : .4});
        }
        // World unit and regiment lists are ID-sorted, so lane precedence stays stable throughout a pass.
        for (size_t index = 1; index < flyers_.size(); ++index) {
            auto &upper = flyers_[index];
            for (size_t other = 0; other < index; ++other) {
                const auto &lower = flyers_[other];
                const double reach = upper.radius_m + lower.radius_m;
                const auto delta = upper.position - lower.position;
                const double distance = std::hypot(delta.x, delta.y);
                const double proximity = 1. - SmoothStep((distance - reach) / ApproachDistanceM);
                const double height = std::min(upper.position.z, lower.position.z);
                const double high = SmoothStep((height - BlendStartM) / (FullClearanceM - BlendStartM));
                const double lift = lower.offset_m - delta.z + lower.above_m + upper.below_m + MarginM;
                upper.offset_m = std::max(upper.offset_m, proximity * high * lift);
            }
        }
    }

    double OffsetM(const UnitState &unit) const {
        if (!unit.alive || unit.pose.position.z <= BlendStartM)
            return 0.;
        const FlyerId id{unit.regiment, unit.time_skiff ? unit.id : UnitId{}};
        const auto found = std::ranges::lower_bound(flyers_, id, {}, &Flyer::id);
        return found != flyers_.end() && found->id == id ? found->offset_m : 0.;
    }

  private:
    using FlyerId = std::pair<RegimentId, UnitId>;
    struct Flyer {
        FlyerId id;
        Vec3 position;
        double radius_m;
        double above_m;
        double below_m;
        double offset_m = 0.;
    };

    static constexpr double BlendStartM = 3.;
    static constexpr double FullClearanceM = 5.;
    static constexpr double ApproachDistanceM = 14.;
    static constexpr double MarginM = .8;

    static double SmoothStep(double alpha) {
        alpha = std::clamp(alpha, 0., 1.);
        return alpha * alpha * (3. - 2. * alpha);
    }

    std::vector<Flyer> flyers_;
};
} // namespace battle
