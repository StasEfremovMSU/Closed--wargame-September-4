#pragma once

#include "battle/Navigation.h"
#include "battle/World.h"

namespace battle {

struct SiegePassageReservation {
    RegimentId regiment;
    int32_t team;
    FortressTransit path;
    float radius;
    FormationFootprint footprint;
    bool pending{};
};

struct SiegePassageProposal {
    SiegePassageReservation reservation;
    float need;
    float approach_seconds, wait_seconds, deploy_seconds;
};

std::vector<SiegePassageReservation> SelectSiegePassageAssignments(
    std::vector<SiegePassageProposal> proposals, std::vector<SiegePassageReservation> reserved);

} // namespace battle
