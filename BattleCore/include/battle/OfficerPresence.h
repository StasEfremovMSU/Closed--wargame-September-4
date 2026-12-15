#pragma once

#include "World.h"

namespace battle {
enum class OfficerPresencePosition : uint8_t { None, Rear, Center, Front, Ahead, Flank, Outside };

// Rates are signed fractions of the corresponding baseline, before encounter-specific caps.
struct OfficerPresenceDisplay {
    OfficerPresencePosition position{};
    float influence{};
    float order_response{}, rank_refill{}, march_speed{};
    float cohesion_recovery{}, panic_risk{}, morale_loss{};
    float melee_pressure{}, ranged_accuracy{}, melee_recovery{};
    float death_morale_loss{}; // Absolute morale loss when witnessed, before the zero floor.
};

// Evaluates the selected recipient only. A null, foreign or ineligible recipient yields an empty result.
OfficerPresenceDisplay InspectOfficerPresence(const World &, RegimentId, bool inspect_ranged = true);

// Predicts the acceptance-time delivery of an unprocessed IssueOrder packet.
Tick PreviewPersonalOrderDelivery(const World &, const Command &);

// Estimates a planned maneuver before its order or group is installed.
float PreviewManeuverTravelSpeed(const World &, const RegimentState &, OrderType, MovementPace,
                                 bool synchronized);
} // namespace battle
