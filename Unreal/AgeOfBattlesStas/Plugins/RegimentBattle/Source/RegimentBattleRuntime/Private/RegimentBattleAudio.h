#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "battle/Types.h"

class UAudioComponent;
class USoundAttenuation;
class USoundWave;
class UWorld;
struct FRegimentEraFaction;
struct FMissionRosterEntry;
namespace battle { struct UnitSpec; }

namespace battle { struct UnitState; struct World; }
namespace RegimentVoiceOrders { struct FClip; }
enum class ERegimentHistoricalFigure : uint8;

class FRegimentPhalanxAudioContacts
{
public:
    void Refresh(const battle::World& World);
    bool ObserveHit(const battle::World& World, const battle::BattleEvent& Event,
        const battle::UnitState& Attacker, const battle::UnitState& Defender,
        ERegimentHistoricalFigure AttackerStyle, ERegimentHistoricalFigure DefenderStyle);

private:
    TMap<TPair<uint64, uint64>, uint64> LastContact;
};

enum class ERegimentSound : uint8
{
    Steel, Bow, ArrowImpact, Musket, Cannon, Catapult, Ballista,
    Cavalry, ElephantImpact, OfficerHit, OfficerParry,
    AttackSignal, Rally, Retreat, RegimentSignal, ChargeShout,
    GrassWalk, GrassRun, GravelWalk, GravelRun, MudWalk, MudRun, Gear,
    March, HorseWalk, HorseGallop,
    KettleSignal, CornuSignal, AulosSignal, FifeSignal, ConchSignal, CarnyxSignal, ZurnaSignal,
    FlintlockMusket, BakerRifle, SixPounder, TwelvePounder,
    PhalanxImpact, CasualtyVoice, MagicRingWind,
    SpellInvocation, SpellRelease, SpellResisted, SpellFire, SpellTornado,
    SiegeStoneImpact, SiegeWoodImpact, PhalanxRoll,
    OrcDeath, MonsterGrowl, OrcShout, HumanShout, MagicSwirl, MarchDrum, OfficerCall,
    Count
};

bool RegimentUsesBakerRifles(const FRegimentEraFaction& Faction, const FMissionRosterEntry& Entry);
ERegimentSound RegimentNapoleonicShot(const battle::UnitSpec& Unit, bool bBakerRifles);
TOptional<ERegimentSound> RegimentSiegeImpactSound(const battle::World& World, const battle::BattleEvent& Event);
const battle::UnitState* RegimentCasualtyVoiceTarget(const battle::World& World, const battle::BattleEvent& Event,
    battle::RegimentId PracticeTargets);

class FRegimentBattleAudio
{
public:
    FRegimentBattleAudio();
    ~FRegimentBattleAudio();

    bool CanPlay(UWorld& World) const;
    void Preload(UWorld& World);
    void Play(UWorld& World, ERegimentSound Sound, const FVector& Position, uint64 Source, uint64 Tick,
        bool bPersonal = false, bool bUseCooldown = true);
    void PlayHeroResponse(UWorld& World, ERegimentSound Voice, const FVector& Position, uint64 Source, uint64 Tick);
    float PlayOfficerCall(UWorld& World, const FVector& Position, uint64 Source, uint64 Tick,
        battle::OfficerOrderAction Action, bool bRelay, bool bAllowSpeech = true);
    void PlayMarchInstrument(UWorld& World, ERegimentSound Instrument, const FVector& Position,
        uint64 Source, uint64 Tick);
    void PlayMagicRingWind(UWorld& World, const FVector& Position, uint64 Caster, uint64 DueTick, float Phase);
    void StopMagicRingWind();
    void SetPaused(bool bPaused);
    void UpdateAmbience(UWorld& World, const TOptional<FVector>& Water, const TOptional<FVector>& Melee, bool bGunpowder);

private:
    struct FSourcePlayback
    {
        uint64 Tick;
        int32 Variant;
    };

    struct FVoice
    {
        TWeakObjectPtr<UAudioComponent> Component;
        ERegimentSound Sound;
        FVector Position;
        float Gain;
        float AppliedGain;
        bool bPriority;
        bool bCadence;
        uint64 Source;
    };

    struct FLoop
    {
        TStrongObjectPtr<USoundWave> Sample;
        TWeakObjectPtr<UAudioComponent> Component;
        float Gain = 0.f;
    };

    void PlayCue(UWorld& World, ERegimentSound Sound, const FVector& Position, uint64 Source, uint64 Tick,
        bool bPersonal, bool bUseCooldown, float Phase, bool bCadence = false,
        const RegimentVoiceOrders::FClip* Speech = nullptr, float* Duration = nullptr);
    USoundAttenuation* GetAttenuation(UWorld& World, int32 Range);
    void UpdateLoop(UWorld& World, FLoop& Loop, float TargetGain, const FVector* Position = nullptr,
        int32 Range = 0, const TArray<int16>* Stream = nullptr);

    static constexpr int32 AttenuationCount = 7;
    TArray<TStrongObjectPtr<USoundWave>> Samples[int32(ERegimentSound::Count)];
    TMap<uint64, FSourcePlayback> LastPlayed[2][int32(ERegimentSound::Count)];
    TArray<FVoice> Voices;
    TMap<FString, const TCHAR*> LastFieldRecording;
    TStrongObjectPtr<USoundAttenuation> Attenuation[AttenuationCount];
    FLoop Wind, River, CloseRiver, DistantMelee, DistantGunpowder;
    bool bLoaded = false;
    bool bPaused = false;
};
