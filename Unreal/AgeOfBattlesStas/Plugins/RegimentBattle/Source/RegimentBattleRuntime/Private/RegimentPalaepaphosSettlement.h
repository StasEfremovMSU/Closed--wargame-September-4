#pragma once

#include "RegimentFieldScenery.h"

enum class EPalaepaphosFinish : uint8
{
    Limestone, StoneShade, Plaster, ClayPlaster, Roof, RoofLight, Timber, Reed, Shadow, Terracotta, Count
};

struct FPalaepaphosBox
{
    EPalaepaphosFinish Finish;
    FVector Position;
    FVector Size;
    double Yaw;
    bool bRound = false;
    double Pitch = 0.;
};

TArray<FPalaepaphosBox> BuildPalaepaphosRearHouses(battle::MarchField Field, FRegimentFieldScenery::FHeight Height);
TArray<FPalaepaphosBox> BuildPalaepaphosGatePiers(const battle::MarchFortress& Fort);
TArray<FPalaepaphosBox> BuildPalaepaphosExteriorSettlement(FVector2D Half, FRegimentFieldScenery::FHeight Height);
void AddPalaepaphosDressing(FRegimentFieldScenery& Scenery, battle::MarchField Field,
    std::span<const battle::Obstacle> Areas, FRegimentFieldScenery::FHeight Height, bool bExterior);
