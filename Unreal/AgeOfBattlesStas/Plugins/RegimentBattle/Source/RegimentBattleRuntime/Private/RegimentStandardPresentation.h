#pragma once

#include "Containers/StringView.h"

struct FRegimentAncientFigure;

enum class ERegimentFieldStandard : uint8 { Generic, Russian, French, Livonian, Royal, Signum, OrcTotem, Elven };

inline constexpr double RegimentStandardClothWidth = 114.0;
inline constexpr double RegimentStandardClothHeight = 88.0;
inline constexpr double RegimentStandardGripToCloth = 132.0;

ERegimentFieldStandard RegimentFieldStandard(FStringView Era, FStringView Faction);
bool RegimentFieldStandardFlutters(ERegimentFieldStandard Style);
// The pole runs on the Z axis. Cloth flies along X and its center is near Z = 0.
FRegimentAncientFigure BuildRegimentFieldStandard(ERegimentFieldStandard Style, bool bWithPole = false);
