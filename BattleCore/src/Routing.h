#pragma once
#include "battle/World.h"
#include <array>

namespace battle {
class LocalMelee;
class NavigationService;
struct PathRequest;
inline constexpr float RallySlotArrivalM = .08f;
class RetreatThreats {
public:
    RetreatThreats() = default;
    RetreatThreats(const World &, const RegimentState &, bool notice_distant = true);
    bool Empty() const { return threats.empty(); }
    bool Clears(Vec3 from, Vec3 to) const;
    bool Clears(Vec3 from, std::span<const Pose> route) const;
    Vec3 Away() const;

private:
    struct Threat {
        Vec3 position;
        float distance, clearance;
        bool immediate;
    };
    Vec3 origin{};
    std::optional<Vec3> nearest_visible;
    std::vector<Threat> threats;
};

std::array<Vec3, 8> RetreatDirections(Vec3 preferred);
bool SupportTerrainUnreachable(const NavigationService &, const World &, const RegimentState &, Vec3 goal);
bool VacatesMarchLane(const World &, const RegimentState &moving, Pose goal, const RegimentState &other);
bool CrossingAllyLeavesStation(const World &, const RegimentState &moving, Pose arrival, const RegimentState &other);
PathRequest IndividualRoutRequest(const World &, const RegimentState &, Vec3 destination,
                                  bool rallying, const RetreatThreats &);
std::vector<Pose> RoutWaypoints(Vec3 start, std::span<const Pose> path);
void AdvanceIndividualRout(World &, RegimentState &, float seconds, const LocalMelee *);
}
