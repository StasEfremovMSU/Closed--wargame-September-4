#pragma once

#include "battle/World.h"

namespace battle {
struct OfficerPresence {
    RegimentId regiment{};
    OfficerId officer{};
    float strength{}, reach_m{};
    float rear{}, interior{}, front{}, ahead{};
};

// Scope the query when a caller already knows which regiment could benefit.
OfficerPresence GetOfficerPresence(const World &, RegimentId = {});
void ApplyPersonalOrderResponse(const World &, Order &);
} // namespace battle
