#pragma once
#include "MagicRules.h"
#include "battle/Formation.h"
#include "battle/Navigation.h"

namespace battle {
class BookTerrainNavigation final : public NavigationService {
    const NavigationService &base_;
    std::vector<FormationBlock> blocks_;
    std::vector<FormationBlock> fire_walls_;

public:
    BookTerrainNavigation(const World &w, const NavigationService &base) : base_(base) {
        AddBookTerrainBlocks(w, blocks_, fire_walls_);
    }

    bool Active() const { return !blocks_.empty() || !fire_walls_.empty(); }
    bool HasFireWalls() const { return !fire_walls_.empty(); }

    PathResult FindPath(const PathRequest &request) const override {
        auto occupied = blocks_;
        for (const auto &wall : fire_walls_)
            if (std::min(request.start.position.z, request.goal.z) < wall.pose.position.z + FireWallClearanceM &&
                !RectanglesOverlap(request.start, request.footprint, wall.pose, wall.footprint))
                occupied.push_back(wall);
        occupied.insert(occupied.end(), request.occupied.begin(), request.occupied.end());
        auto constrained = request;
        constrained.occupied = occupied;
        return base_.FindPath(constrained);
    }
};
}
