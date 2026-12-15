#include "RegimentLocalVoice.h"

#include "Async/Async.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include "RegimentVoiceWinRT.h"
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace RegimentVoiceOrders
{
namespace
{
struct FClips
{
    std::array<FClip, battle::OfficerOrderCount + 1> Orders;
    bool bRussianVoice = false;
};
TFuture<FClips> VoiceWarmup;
TOptional<FClips> VoiceCache;

FClips SynthesizeRussianClips()
{
    FClips Clips;
#if PLATFORM_WINDOWS
    const WinRT::FApartment Apartment;
    if (!Apartment.IsReady())
        return Clips;
    const auto Synth = WinRT::OpenRussianSynthesizer();
    if (!Synth)
        return Clips;
    Clips.bRussianVoice = true;
    const auto Deadline = WinRT::FClock::now() + std::chrono::seconds(2);
    for (size_t Index = 0; Index < Clips.Orders.size(); ++Index)
    {
        const auto* Phrase = Index == battle::OfficerOrderCount ? TEXT("За командиром!") : Phrases[Index];
        const auto Wave = WinRT::SynthesizeWave(Synth.Get(), Phrase, Deadline);
        if (const auto Pcm = ParseVoiceWave(Wave))
        {
            auto& Clip = Clips.Orders[Index];
            Clip.SampleRate = Pcm->SampleRate;
            Clip.Samples.SetNumUninitialized(int32(Pcm->ByteCount / sizeof(int16)));
            FMemory::Memcpy(Clip.Samples.GetData(), Wave.data() + Pcm->Offset, Pcm->ByteCount);
        }
    }
#endif
    return Clips;
}
}

void Prewarm()
{
    if (!VoiceWarmup.IsValid() && !VoiceCache.IsSet())
        VoiceWarmup = Async(EAsyncExecution::ThreadPool, SynthesizeRussianClips);
}

const FClip* FindClip(battle::OfficerOrderAction Action)
{
    if (!battle::IsOfficerOrderAction(Action) || LocalVoiceStatus() != ELocalVoiceStatus::Installed)
        return nullptr;
    const auto& Clip = VoiceCache.GetValue().Orders[size_t(Action) - 1];
    return Clip.Samples.IsEmpty() ? nullptr : &Clip;
}

const FClip* HeroResponseClip()
{
    if (LocalVoiceStatus() != ELocalVoiceStatus::Installed)
        return nullptr;
    const auto& Clip = VoiceCache.GetValue().Orders.back();
    return Clip.Samples.IsEmpty() ? nullptr : &Clip;
}

ELocalVoiceStatus LocalVoiceStatus()
{
    if (VoiceWarmup.IsValid() && VoiceWarmup.IsReady())
        VoiceCache.Emplace(VoiceWarmup.Consume());
    if (!VoiceCache.IsSet())
        return ELocalVoiceStatus::Preparing;
    return VoiceCache->bRussianVoice ? ELocalVoiceStatus::Installed : ELocalVoiceStatus::Unavailable;
}

void Shutdown()
{
    if (VoiceWarmup.IsValid())
        VoiceWarmup.Wait();
    VoiceWarmup = {};
    VoiceCache.Reset();
}
}
