#pragma once

#include "CoreMinimal.h"
#include <span>

THIRD_PARTY_INCLUDES_START
#include "battle/MarchMission.h"
THIRD_PARTY_INCLUDES_END

class UTexture2D;

// Give the active field and its immediate surroundings space in one continuous image.
constexpr double RegimentPalaepaphosSurveyScale = 1.65;

// Survey routes and widths are in metres, as are the original terrain areas.
struct FPalaepaphosRoadSection
{
    FVector2D Start;
    FVector2D End;
    double HalfWidth;
    double StartWear = 0.;
    double EndWear = 0.;
};

TArray<FPalaepaphosRoadSection> BuildPalaepaphosApproachTracks(std::span<const battle::Obstacle> Areas);
TArray<FPalaepaphosRoadSection> BuildPalaepaphosCivicLanes(battle::MarchField Field, const battle::MarchFortress& Fort);
UTexture2D* BuildRegimentPalaepaphosSurvey(battle::MarchField Field, std::span<const battle::Obstacle> Areas);
