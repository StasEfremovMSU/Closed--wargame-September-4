#pragma once
#include "battle/World.h"

namespace battle {
void RecordHeroLaunch(World &, PendingAttack &, UnitState &, bool volley);
void RecordHeroHit(World &, const PendingAttack &, const UnitState &, bool lethal, bool charge);
void RecordHeroLanding(World &, const UnitState &);
void RecordWallAscent(World &, const UnitState &);
void RecordTrophy(World &, const RegimentStandardState &, UnitId);
void RecordStandardLoss(World &, const RegimentStandardState &, UnitId);
void RecordHeroRally(World &, const RegimentState &);
void InterruptHeroHold(RegimentState &);
void AdvanceHeroism(World &);
void RecordHeroMovement(World &, RegimentState &, Vec3 previous);
bool ValidHeroism(const World &);
} // namespace battle
