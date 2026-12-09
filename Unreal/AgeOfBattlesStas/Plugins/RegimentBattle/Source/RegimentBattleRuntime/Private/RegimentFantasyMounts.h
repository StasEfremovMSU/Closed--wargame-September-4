#pragma once

#include "RegimentAncientFigures.h"

// Crown and other unsupported styles use the caller's ordinary horse.
FRegimentAncientFigure BuildRegimentFantasyMount(ERegimentHistoricalFigure Style, bool bFlying = false);
TOptional<FRegimentRiderTack> RegimentFantasyMountTack(ERegimentHistoricalFigure Style);
