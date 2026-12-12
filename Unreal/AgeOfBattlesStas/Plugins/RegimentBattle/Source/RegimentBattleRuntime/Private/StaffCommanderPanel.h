#pragma once

#include "Delegates/Delegate.h"
#include "Templates/SharedPointer.h"

class SWidget;
struct FMissionPreset;

TSharedRef<SWidget> MakeStaffCommanderPanel(FMissionPreset& Draft, int32 Team, FSimpleDelegate OnChanged);

