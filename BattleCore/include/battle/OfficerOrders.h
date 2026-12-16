#pragma once
#include "Control.h"

namespace battle {
enum class OfficerOrderStatus : uint8_t {
    Ready, Disabled, NoOfficer, NoRegiment, EnemyRegiment, OutsideCommand, OutOfRange,
    UnsuitableTroops, Routed, Busy, Cooldown, NoStandard, FireCeased, NoShooters, NoTarget, NoPath
};

struct OfficerOrderAvailability {
    OfficerOrderStatus status{OfficerOrderStatus::NoOfficer};
    Tick ready_tick{}; // Absolute tick. Zero when no cooldown remains.
};

struct OfficerOrdersStatus {
    LocalSignalAssessment signal;
    OfficerOrderAction active{};
    Tick active_until{}, volley_tick{};
    std::array<OfficerOrderAvailability, OfficerOrderCount> actions{};
};

// Entries are indexed by size_t(action) - 1 for the seven valid actions.
OfficerOrdersStatus InspectOfficerOrders(const World &, UnitId officer, RegimentId recipient);
OfficerOrdersStatus InspectOfficerOrders(const World &, UnitId officer, RegimentId recipient,
                                         const NavigationService &);
inline constexpr std::array FieldOfficerActions{OfficerOrderAction::FollowMe, OfficerOrderAction::HoldFormation,
                                               OfficerOrderAction::CloseRanks};
// Only the three personal-view shortcuts are inspected. Other action slots are disabled.
OfficerOrdersStatus InspectFieldOfficerOrders(const World &, UnitId officer, RegimentId recipient);
std::string_view OfficerOrderRejectionReason(OfficerOrderStatus);
}
