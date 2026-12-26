#pragma once
#include "CommandBrainCommon.h"

namespace battle::command::detail {
const CommandTask *ArbitrateRegimentAssignment(const BrainContext &, Prepared &,
                                               const CommandTask *incumbent);
const KnownContact *ArbitrateLocalAttack(const BrainContext &, Prepared &, const char *&reason);
bool PreferredDelivery(const Order &, const Order &);
bool EquivalentRoutineOrder(const Order &, const Order &);
bool WaitsForSafeRegimentTransition(const Command &);
} // namespace battle::command::detail
