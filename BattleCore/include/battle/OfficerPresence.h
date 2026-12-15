#pragma once

#include "World.h"

namespace battle {
// Predicts the acceptance-time delivery of an unprocessed IssueOrder packet.
Tick PreviewPersonalOrderDelivery(const World &, const Command &);

// Estimates a planned maneuver before its order or group is installed.
float PreviewManeuverTravelSpeed(const World &, const RegimentState &, OrderType, MovementPace,
                                 bool synchronized);
} // namespace battle
