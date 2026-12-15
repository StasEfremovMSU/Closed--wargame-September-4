#pragma once

#include "CoreMinimal.h"
#include "battle/Types.h"

namespace RegimentVoiceOrders
{
inline constexpr const TCHAR* Phrases[] = {TEXT("За мной!"), TEXT("Держать строй!"), TEXT("Вперёд!"),
    TEXT("Сомкнуть ряды!"), TEXT("К знамени!"), TEXT("Огонь по моей команде!"), TEXT("Стоять насмерть!")};
static_assert(UE_ARRAY_COUNT(Phrases) == battle::OfficerOrderCount);

struct FClip
{
    TArray<int16> Samples;
    int32 SampleRate = 0;
};

enum class ELocalVoiceStatus { Preparing, Unavailable, Installed };

// Game-thread cache. Prewarming owns no world and never touches UObjects on the worker.
void Prewarm();
const FClip* FindClip(battle::OfficerOrderAction Action);
const FClip* HeroResponseClip();
ELocalVoiceStatus LocalVoiceStatus();
void Shutdown();
}
