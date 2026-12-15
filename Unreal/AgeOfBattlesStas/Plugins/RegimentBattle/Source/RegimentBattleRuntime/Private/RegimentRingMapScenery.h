#pragma once

#include "RegimentFieldScenery.h"

enum class ERegimentRingMapScenery : uint8
{
    None, CopperRoad, SoLeyl, ThirdOutpost, SaltPillars, WatchHill, RuinedEstate, SinenaBridge, PairedSinenaBridge
};

ERegimentRingMapScenery RegimentRingMapSceneryFor(const FGuid& MissionId, battle::MarchTerrain Terrain);

void AddRegimentRingFieldScenery(FRegimentFieldScenery& Layout, ERegimentRingMapScenery Site,
    battle::MarchTerrain Terrain, battle::MarchField Field = {});
void AddRegimentRingExteriorScenery(FRegimentFieldScenery& Layout, ERegimentRingMapScenery Site,
    FVector2D HalfExtent, FRegimentFieldScenery::FHeight Height);
