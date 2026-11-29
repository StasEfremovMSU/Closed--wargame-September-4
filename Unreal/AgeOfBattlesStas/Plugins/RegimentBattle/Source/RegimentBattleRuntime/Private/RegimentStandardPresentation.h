#pragma once

#include "Containers/StringView.h"

struct FRegimentAncientFigure;

enum class ERegimentFieldStandard : uint8 { Generic, Russian, French, Livonian };

inline constexpr double RegimentStandardClothWidth = 114.0;
inline constexpr double RegimentStandardClothHeight = 88.0;
inline constexpr double RegimentStandardGripToCloth = 132.0;

ERegimentFieldStandard RegimentFieldStandard(FStringView Era, FStringView Faction);
// X starts at the hoist, Z is centered on the cloth. The same mesh is visible from both sides.
FRegimentAncientFigure BuildRegimentFieldStandard(ERegimentFieldStandard Style, bool bWithPole = false);
