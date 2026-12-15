#pragma once
#include "battle/RegimentStandards.h"

namespace battle {
inline constexpr uint64_t StandardCaptureSalt = 0x5354414e44415244ull;
inline constexpr char StandardCapturePanicReason[] = "panic: lost the regimental standard to the enemy";
const UnitState *FriendlyStandardCarrier(const World &, UnitId original_bearer);
void DropRegimentStandard(World &, const UnitState &former_carrier);
void AdvanceRegimentStandards(World &);
Status PickUpRegimentStandard(World &, const Command &);
bool ValidStandardPickupCommand(const Command &);
bool ValidRegimentStandards(const World &);
} // namespace battle
