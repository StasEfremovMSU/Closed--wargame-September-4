#pragma once

#include "CoreMinimal.h"
#include <span>

THIRD_PARTY_INCLUDES_START
#include "battle/MarchMission.h"
THIRD_PARTY_INCLUDES_END

class UTexture2D;

// Give the active field and its immediate surroundings space in one continuous image.
constexpr double RegimentPalaepaphosSurveyScale = 1.65;

UTexture2D* BuildRegimentPalaepaphosSurvey(battle::MarchField Field, std::span<const battle::Obstacle> Areas);
