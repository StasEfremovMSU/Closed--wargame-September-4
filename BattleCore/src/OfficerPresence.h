#pragma once

#include "battle/OfficerPresence.h"
#include <cmath>

namespace battle {
struct OfficerPresence {
    RegimentId regiment{};
    OfficerId officer{};
    float strength{}, reach_m{};
    float rear{}, interior{}, front{}, ahead{};
    OfficerPresencePosition position{};

    float OrderResponse() const { return .30f * strength * std::lerp(.5f, 1.f, rear); }
    float RankRefill() const { return .20f * strength * std::lerp(.5f, 1.f, rear); }
    float MarchSpeed() const { return .05f * strength; }
    float CohesionRecovery() const { return .20f * strength; }
    float PanicResistance() const { return .15f * strength * std::lerp(.5f, 1.f, interior); }
    float MoraleSteadiness() const { return .08f * strength * front; }
    float MeleePressure() const { return .12f * strength * ahead; }
    float RangedAccuracy() const { return .05f * strength; }
    float DeathMoraleLoss() const { return .10f * strength; }
};

// Scope the query when a caller already knows which regiment could benefit.
OfficerPresence GetOfficerPresence(const World &, RegimentId = {}, bool inspect_position = false);
void ApplyPersonalOrderResponse(const World &, Order &);

inline bool AllowsPresenceMarch(const RegimentState &regiment, OrderType action) {
    return !regiment.panic && !regiment.fortress_transit && !IsWithdrawing(action) &&
        action != OrderType::Pursue && !regiment.pursuit_target &&
        regiment.cavalry_phase == CavalryPhase::None;
}

inline bool SynchronizedMarch(const RegimentState &regiment) {
    return regiment.order && regiment.order->status == OrderStatus::Active && regiment.order->maneuver_group;
}

inline bool AllowsPresenceAssault(const RegimentState &regiment) {
    return !regiment.panic && regiment.flight_altitude == FlightAltitude::Ground &&
        IsAttacking(regiment.ai_action) && regiment.ai_action != OrderType::Pursue &&
        (regiment.waypoint < regiment.route.size() || regiment.melee_engaged);
}

constexpr Tick PresenceRecoveryPeriod = 20;
constexpr Tick PresenceExtraRecoveryTicks = 3;
bool AllowsPresenceMeleeRecovery(const World &, const RegimentState &);
bool HasPresenceShooter(const World &, const RegimentState &);
} // namespace battle
