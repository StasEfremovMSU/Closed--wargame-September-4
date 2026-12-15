#pragma once
#include "World.h"

namespace battle {
// Exceptions sorted by original bearer. Unlisted regimental role-3 officers
// carry their own standard while alive.
std::span<const RegimentStandardState> RegimentStandards(const World &);
// The closest eligible dropped standard for the currently possessed figure.
// The returned original bearer is the target of CommandKind::PickUpStandard.
std::optional<UnitId> NearbyStandardPickup(const World &, UnitId actor);
// The optional filter limits the offer to owners accepted by the caller.
// The callback borrows its context for the duration of this query.
std::optional<UnitId> NearbyStandardPickup(const World &, UnitId actor,
                                          bool (*accept_owner)(RegimentId, const void *), const void *context);
} // namespace battle
