#pragma once

#include "CoreMinimal.h"

class SWidget;
struct FMissionAuthoringPreview;

struct FHistoricalPlateVertex
{
    FVector2f Position;
    FColor Ink;

    bool operator==(const FHistoricalPlateVertex&) const = default;
};

struct FHistoricalPlate
{
    static constexpr int32 Width = 360;
    static constexpr int32 Height = 174;

    TArray<FHistoricalPlateVertex> Vertices;
    TArray<uint32> Triangles;
};

struct FHistoricalBriefingIllustrations
{
    FHistoricalPlate Plan;
    FHistoricalPlate Panorama;
};

FHistoricalBriefingIllustrations DrawHistoricalBriefing(const FMissionAuthoringPreview& Preview);
TSharedRef<SWidget> MakeHistoricalPlate(FHistoricalPlate Plate);
