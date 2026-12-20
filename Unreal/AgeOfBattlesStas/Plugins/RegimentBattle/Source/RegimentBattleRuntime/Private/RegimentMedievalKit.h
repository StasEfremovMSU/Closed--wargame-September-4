#pragma once

#include "RegimentFieldScenery.h"

namespace RegimentMedievalKit
{
void DressField(FRegimentFieldScenery& Layout, battle::MarchTerrain Terrain, FVector2D Half,
    std::span<const battle::Obstacle> Areas, FRegimentFieldScenery::FHeight Height, bool bSurveyRiver, bool bSurveyLake);
void DressHorizon(FRegimentFieldScenery& Layout, battle::MarchTerrain Terrain, FVector2D Half,
    FRegimentFieldScenery::FHeight Height, bool bAllowLateMedieval = true);
}
