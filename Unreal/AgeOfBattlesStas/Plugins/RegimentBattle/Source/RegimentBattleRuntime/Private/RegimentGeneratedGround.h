#pragma once

#include "CoreMinimal.h"

class UTexture2D;
enum class ERegimentRingMapScenery : uint8;
namespace battle { struct MarchField; }

// The input pixels can be overwritten while building successive mips.
UTexture2D* MakeRegimentGroundAtlas(int32 Width, int32 Height, TArray<FColor>& Colors);
UTexture2D* BuildRegimentRingGround(ERegimentRingMapScenery Site, battle::MarchField Field);
