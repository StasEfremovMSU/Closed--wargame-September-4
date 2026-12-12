#pragma once

#include "Containers/StringView.h"
#include "Math/Transform.h"
#include "Internationalization/Text.h"

struct FRegimentAncientFigure;
enum class ERegimentSound : uint8;

enum class ERegimentInstrument : uint8
{
    Drum, KettleDrums, Horn, Trumpet, StraightTrumpet, RomanCornu, Aulos, Fife, Horagai, Carnyx, Zurna, WarConch,
    OrcDrums, ElvenFlute, ElvenHorn, Count
};

namespace RegimentMusicians
{
ERegimentInstrument Instrument(FStringView Era, FStringView Faction, bool bMounted);
ERegimentSound Signal(ERegimentInstrument Instrument);
FText RoleName(ERegimentInstrument Instrument);
FRegimentAncientFigure Build(ERegimentInstrument Instrument);
// Resting pose in centimeters, relative to the X-forward figure's feet.
// The elven horn's mesh origin is its right-hand grip.
FTransform Carry(ERegimentInstrument Instrument, bool bMounted);
}
