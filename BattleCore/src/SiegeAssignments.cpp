#include "SiegeAssignments.h"
#include "PassageTraffic.h"
#include "battle/Formation.h"

#include <algorithm>
#include <tuple>

namespace battle {

std::vector<SiegePassageReservation> SelectSiegePassageAssignments(
    std::vector<SiegePassageProposal> proposals, std::vector<SiegePassageReservation> reserved) {
    std::ranges::sort(proposals, {}, [](const SiegePassageProposal &proposal) {
        const auto &slot = proposal.reservation;
        const auto travel = proposal.approach_seconds + proposal.wait_seconds + proposal.deploy_seconds;
        return std::tuple{-proposal.need, travel, slot.regiment, slot.path.segment, slot.path.entry.x,
                          slot.path.entry.y, slot.path.destination.position.x, slot.path.destination.position.y};
    });
    const auto existing = reserved.size();
    for (const auto &proposal : proposals) {
        const auto &slot = proposal.reservation;
        if (std::ranges::any_of(reserved, [&](const SiegePassageReservation &other) {
                return slot.regiment == other.regiment || (slot.team == other.team &&
                    (BreachLanesOverlap(slot.path, slot.radius, other.path, other.radius) ||
                     RectanglesOverlap(slot.path.destination, slot.footprint, other.path.destination, other.footprint)));
            }))
            continue;
        reserved.push_back(slot);
    }
    return {reserved.begin() + existing, reserved.end()};
}

} // namespace battle
