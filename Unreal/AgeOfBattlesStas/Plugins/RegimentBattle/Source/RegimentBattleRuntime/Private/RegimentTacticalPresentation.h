#pragma once

#include "Internationalization/Text.h"

THIRD_PARTY_INCLUDES_START
#include "battle/World.h"
THIRD_PARTY_INCLUDES_END

namespace RegimentTacticalPresentation
{
enum class EPhase : uint8 { None, Sent, Received, Executing, Passage, Help, Complete, Interrupted };

battle::command::NodeId ControlledNode(const battle::World& World);
EPhase Phase(const battle::World& World, battle::command::NodeId Recipient);
FText Caption(EPhase Phase);
FText Describe(const battle::World& World, battle::command::NodeId Recipient);
}
