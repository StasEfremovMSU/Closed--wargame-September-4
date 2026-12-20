#include "RegimentBattleAudio.h"
#include "RegimentLocalVoice.h"

#include "AudioDefines.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Base64.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RegimentAncientFigures.h"
#include "RegimentAudioSettings.h"
#include "RegimentEraCatalog.h"
#include "RegimentMagicRingFeedback.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundWaveProcedural.h"
#include "Math/RandomStream.h"
#include "battle/World.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace
{
using RegimentAudioSettings::EBus;
using RegimentAudioSettings::GetVolume;

constexpr int32 MaximumCombatVoices = 7;
constexpr int32 MaximumVoices = 11;

enum ERange : int32 { Close, Field, Distant, Water, MagicRing, Phalanx, NearRiver };

struct FRange
{
    float Inner;
    float Falloff;
};

constexpr FRange Ranges[] = {{240.f, 2200.f}, {650.f, 9400.f}, {1450.f, 32000.f}, {320.f, 3200.f},
    {FRegimentMagicRingFeedback::FullStrengthCm,
        FRegimentMagicRingFeedback::FarLimitCm - FRegimentMagicRingFeedback::FullStrengthCm}, {6000.f, 50000.f}, {500.f, 2000.f}};

enum class ESignalTone : uint8 { None, Kettle, Cornu, Aulos, Fife, Conch, Carnyx, Zurna };

struct FCue
{
    const TCHAR* Name;
    EBus Bus;
    float Gain;
    uint64 Cooldown;
    int32 VoiceLimit;
    double Separation;
    ERange Range;
    const TCHAR* Assets[3];
    ESignalTone Tone = ESignalTone::None;
    const TCHAR* RecordingCategory = nullptr;
};

// Cooldowns use the simulation clock at 20 Hz. The voice budget also applies at accelerated playback.
constexpr FCue Cues[] = {
    {TEXT("steel"), EBus::Combat, .34f, 12, 3, 650., Field,
        {TEXT("Combat/Steel_Clash_01"), TEXT("Combat/Steel_Clash_02"), TEXT("Combat/Steel_Clash_03")}},
    {TEXT("bow_release"), EBus::Combat, .30f, 9, 3, 700., Field,
        {TEXT("Combat/Bow_Release_01"), TEXT("Combat/Bow_Release_02"), TEXT("Combat/Bow_Release_03")}},
    {TEXT("arrow_impact"), EBus::Combat, .27f, 10, 2, 480., Close,
        {TEXT("Combat/Arrow_Target_01"), TEXT("Combat/Arrow_Target_02")}},
    {TEXT("musket"), EBus::Combat, .46f, 18, 3, 1050., Distant,
        {TEXT("Combat/Musket_Shot_01")}, ESignalTone::None, TEXT("Musket")},
    {TEXT("cannon"), EBus::Combat, .72f, 21, 3, 1050., Distant,
        {TEXT("Combat/Field_Cannon_01"), TEXT("Combat/Field_Cannon_02")}},
    {TEXT("catapult"), EBus::Combat, .55f, 18, 2, 800., Field,
        {TEXT("Siege/Catapult_Release_01")}},
    {TEXT("ballista"), EBus::Combat, .48f, 15, 2, 800., Field,
        {TEXT("Siege/Ballista_Release_01")}},
    {TEXT("cavalry_impact"), EBus::Combat, .49f, 15, 2, 800., Field,
        {TEXT("Combat/Cavalry_Impact_01")}},
    {TEXT("elephant"), EBus::Combat, .55f, 35, 2, 950., Field,
        {TEXT("Animals/Elephant_Asian_Call_01")}},
    {TEXT("officer_hit"), EBus::Combat, .55f, 2, 2, 0., Close,
        {TEXT("Combat/Officer_Hit_01")}},
    {TEXT("officer_parry"), EBus::Combat, .57f, 2, 2, 0., Close,
        {TEXT("Combat/Officer_Parry_01")}},
    {TEXT("attack_signal"), EBus::Commands, .57f, 34, 2, 1400., Field,
        {TEXT("Signals/Horn_Call_01")}, ESignalTone::None, TEXT("Horn")},
    {TEXT("rally"), EBus::Commands, .59f, 45, 2, 1400., Field,
        {TEXT("Signals/Bugle_Phrase_01")}, ESignalTone::None, TEXT("Horn")},
    {TEXT("retreat"), EBus::Commands, .49f, 36, 2, 1400., Field,
        {TEXT("Signals/Drum_Roll_01")}},
    {TEXT("regiment_signal"), EBus::Commands, .33f, 40, 1, 1200., Field,
        {TEXT("Signals/Drum_Hit_01")}},
    {TEXT("charge_shout"), EBus::Combat, .28f, 90, 1, 1000., Field,
        {TEXT("Ambience/Charge_Shouts_01")}},
    {TEXT("foot_grass_walk"), EBus::Combat, .33f, 4, 2, 0., Close,
        {TEXT("Movement/Foot_Grass_Walk_02"), TEXT("Movement/Foot_Grass_Walk_03")}},
    {TEXT("foot_grass_run"), EBus::Combat, .34f, 3, 2, 0., Close,
        {TEXT("Movement/Foot_Grass_Run_02"), TEXT("Movement/Foot_Grass_Run_03")}},
    {TEXT("foot_gravel_walk"), EBus::Combat, .32f, 4, 2, 0., Close,
        {TEXT("Movement/Foot_Gravel_Walk_01"), TEXT("Movement/Foot_Gravel_Walk_02")}},
    {TEXT("foot_gravel_run"), EBus::Combat, .32f, 3, 2, 0., Close,
        {TEXT("Movement/Foot_Gravel_Run_01"), TEXT("Movement/Foot_Gravel_Run_02")}},
    {TEXT("foot_mud_walk"), EBus::Combat, .34f, 4, 2, 0., Close,
        {TEXT("Movement/Foot_Mud_Walk_01"), TEXT("Movement/Foot_Mud_Walk_02")}},
    {TEXT("foot_mud_run"), EBus::Combat, .34f, 3, 2, 0., Close,
        {TEXT("Movement/Foot_Mud_Run_01"), TEXT("Movement/Foot_Mud_Run_02")}},
    {TEXT("gear"), EBus::Combat, .20f, 12, 1, 0., Close,
        {TEXT("Movement/Gear_Leather_01"), TEXT("Movement/Gear_Buckle_01")}},
    {TEXT("march"), EBus::Combat, .22f, 40, 2, 850., Field,
        {TEXT("Movement/Regiment_March_Short")}},
    // Sparse hoof transients peak at -13 dBFS but average just -40 dBFS in the cooked source.
    // The walk has 0.7 seconds of rustle after the last step. Repeat only its rhythmic phrase.
    {TEXT("horse_walk"), EBus::Combat, 2.4f, 23, 2, 850., Field,
        {TEXT("Movement/Horse_Walk_Short")}},
    {TEXT("horse_gallop"), EBus::Combat, 2.8f, 36, 2, 950., Field,
        {TEXT("Movement/Horse_Gallop_Short")}},
    {TEXT("kettle_signal"), EBus::Commands, .50f, 40, 2, 1400., Field, {}, ESignalTone::Kettle},
    {TEXT("cornu_signal"), EBus::Commands, .48f, 40, 2, 1400., Field, {}, ESignalTone::Cornu},
    {TEXT("aulos_signal"), EBus::Commands, .44f, 40, 2, 1400., Field, {}, ESignalTone::Aulos},
    {TEXT("fife_signal"), EBus::Commands, .40f, 40, 2, 1400., Field, {}, ESignalTone::Fife},
    {TEXT("conch_signal"), EBus::Commands, .48f, 40, 2, 1400., Field, {}, ESignalTone::Conch},
    {TEXT("carnyx_signal"), EBus::Commands, .48f, 40, 2, 1400., Field, {}, ESignalTone::Carnyx},
    {TEXT("zurna_signal"), EBus::Commands, .42f, 40, 2, 1400., Field, {}, ESignalTone::Zurna},
    {TEXT("flintlock"), EBus::Combat, .46f, 18, 3, 1050., Distant,
        {TEXT("Combat/Flintlock_Musket_01"), TEXT("Combat/Flintlock_Musket_02")}, ESignalTone::None, TEXT("Musket")},
    {TEXT("baker_rifle"), EBus::Combat, .46f, 18, 3, 1050., Distant,
        {TEXT("Combat/Baker_Rifle_01"), TEXT("Combat/Baker_Rifle_02")}},
    {TEXT("six_pounder"), EBus::Combat, .62f, 21, 3, 1050., Distant,
        {TEXT("Combat/Six_Pounder_01"), TEXT("Combat/Six_Pounder_02")}},
    {TEXT("twelve_pounder"), EBus::Combat, .69f, 21, 3, 1050., Distant,
        {TEXT("Combat/Twelve_Pounder_01"), TEXT("Combat/Twelve_Pounder_02")}},
    {TEXT("phalanx_impact"), EBus::Combat, .58f, 0, 3, 300., Phalanx,
        {TEXT("Combat/Phalanx_Impact_01")}},
    {TEXT("casualty_voice"), EBus::Combat, .32f, 14, 2, 650., Close,
        {TEXT("Combat/Casualty_Voice_01"), TEXT("Combat/Casualty_Voice_02"), TEXT("Combat/Casualty_Voice_03")}},
    {TEXT("magic_ring_wind"), EBus::Combat, .43f, 0, 1, 0., MagicRing, {}},
    {TEXT("spell_invocation"), EBus::Combat, .10f, 12, 2, 360., Field, {}},
    {TEXT("spell_release"), EBus::Combat, .46f, 7, 2, 260., Field, {}},
    {TEXT("spell_resisted"), EBus::Combat, .42f, 7, 2, 260., Field, {}},
    {TEXT("spell_fire"), EBus::Combat, .76f, 9, 2, 330., Field, {}},
    {TEXT("spell_tornado"), EBus::Combat, .82f, 9, 2, 450., Field, {}},
    {TEXT("siege_stone_impact"), EBus::Combat, .59f, 9, 2, 450., Field, {}},
    {TEXT("siege_wood_impact"), EBus::Combat, .47f, 9, 2, 450., Field,
        {TEXT("Siege/Wood_Resonance_01"), TEXT("Siege/Wood_Resonance_02")}},
    {TEXT("phalanx_roll"), EBus::Combat, .90f, 0, 3, 300., Phalanx, {}},
    {TEXT("orc_death"), EBus::Combat, .31f, 18, 2, 650., Close, {}, ESignalTone::None, TEXT("OrcDeath")},
    {TEXT("monster_growl"), EBus::Combat, .46f, 72, 2, 1150., Field, {}, ESignalTone::None, TEXT("Growl")},
    {TEXT("orc_shout"), EBus::Combat, .29f, 90, 1, 1100., Field, {}, ESignalTone::None, TEXT("Shout")},
    {TEXT("human_shout"), EBus::Combat, .27f, 90, 1, 1100., Field, {}, ESignalTone::None, TEXT("HumanShout")},
    {TEXT("magic_swirl"), EBus::Combat, .35f, 85, 2, 1250., Field, {}, ESignalTone::None, TEXT("Swirl")},
    {TEXT("march_drum"), EBus::Commands, .47f, 90, 2, 1700., Field, {}, ESignalTone::None, TEXT("Drum")},
    {TEXT("officer_call"), EBus::Commands, .85f, 0, 3, 0., Field, {TEXT("Signals/Drum_Hit_01")}},
};
static_assert(UE_ARRAY_COUNT(Cues) == int32(ERegimentSound::Count));

constexpr const TCHAR* LoopAssets[] = {
    TEXT("Ambience/Forest_Wind_Loop"), TEXT("Ambience/Brook_Loop"),
    TEXT("Ambience/Distant_Melee_Battle_Loop"), TEXT("Ambience/Distant_BlackPowder_Battle")
};

USoundWave* LoadWave(const TCHAR* Relative)
{
    const FString Asset = FString::Printf(TEXT("/Game/Battle/Audio/%s.%s"), Relative, *FPaths::GetCleanFilename(FString(Relative)));
    return LoadObject<USoundWave>(nullptr, *Asset);
}

constexpr int32 SignalSampleRate = 24000;
constexpr float SignalDuration = .9f;

struct FWindTone
{
    float Frequency;
    float Octave;
    float Third;
    float Buzz;
    float Flutter;
};

FWindTone WindTone(ESignalTone Tone)
{
    switch (Tone)
    {
    case ESignalTone::Cornu: return {158.f, .30f, .23f, .14f, .30f};
    case ESignalTone::Aulos: return {414.f, .17f, .36f, .21f, .50f};
    case ESignalTone::Fife: return {785.f, .12f, .035f, .02f, .16f};
    case ESignalTone::Conch: return {210.f, .21f, .055f, .04f, .95f};
    case ESignalTone::Carnyx: return {127.f, .45f, .28f, .22f, 1.40f};
    default: return {545.f, .40f, .29f, .26f, .60f}; // Zurna
    }
}

TArray<int16> GenerateSignal(ESignalTone Tone)
{
    TArray<int16> Samples;
    if (Tone == ESignalTone::None)
        return Samples;

    Samples.SetNumUninitialized(FMath::RoundToInt(SignalSampleRate * SignalDuration));
    FRandomStream Breath(704);
    const FWindTone Timbre = WindTone(Tone);
    constexpr float Turn = 2.f * UE_PI;
    constexpr float NoteStart[] = {0.f, .22f, .47f};
    for (int32 Sample = 0; Sample < Samples.Num(); ++Sample)
    {
        const float Time = float(Sample) / SignalSampleRate;
        float Value = 0.f;
        if (Tone == ESignalTone::Kettle)
        {
            for (int32 Beat = 0; Beat < UE_ARRAY_COUNT(NoteStart); ++Beat)
            {
                const float Age = Time - NoteStart[Beat];
                if (Age < 0.f)
                    continue;
                const float Phase = Turn * Age * (Beat == 1 ? 132.f : 96.f);
                const float Attack = FMath::Min(Age * 450.f, 1.f);
                Value += Attack * (.62f * FMath::Sin(Phase) * FMath::Exp(-11.f * Age) +
                    .22f * FMath::Sin(Phase * 1.58f) * FMath::Exp(-21.f * Age) +
                    Breath.FRandRange(-.24f, .24f) * FMath::Exp(-65.f * Age));
            }
        }
        else
        {
            const bool bSustained = Tone == ESignalTone::Conch || Tone == ESignalTone::Carnyx;
            const int32 Note = bSustained ? 0 : Time >= NoteStart[2] ? 2 : Time >= NoteStart[1] ? 1 : 0;
            const float Age = Time - NoteStart[Note];
            const float Length = bSustained ? .79f : Note == 2 ? .31f : .17f;
            const float Interval = Tone == ESignalTone::Fife || Tone == ESignalTone::Aulos ||
                Tone == ESignalTone::Zurna ? 1.20f : 1.50f;
            const float Frequency = Timbre.Frequency * (Note == 1 ? Interval : 1.f);
            const float Phase = Turn * Age * Frequency + Timbre.Flutter * FMath::Sin(Turn * 4.6f * Age);
            const float Attack = FMath::Clamp(Age / (bSustained ? .11f : .028f), 0.f, 1.f);
            const float Release = FMath::Clamp((Length - Age) / (bSustained ? .17f : .045f), 0.f, 1.f);
            const float TwinReed = Tone == ESignalTone::Aulos ? .18f * FMath::Sin(Phase * 1.032f) : 0.f;
            Value = Attack * Release * (.60f * FMath::Sin(Phase) + Timbre.Octave * FMath::Sin(2.f * Phase) +
                Timbre.Third * FMath::Sin(3.f * Phase) + Timbre.Buzz * FMath::Sin(5.f * Phase) + TwinReed +
                Breath.FRandRange(-.07f, .07f));
        }
        const float Tail = FMath::Clamp((SignalDuration - Time) * 30.f, 0.f, 1.f);
        Samples[Sample] = int16(FMath::RoundToInt(FMath::Clamp(Value * Tail * .66f, -.93f, .93f) * 32767.f));
    }
    return Samples;
}

constexpr float RingWindDuration = .65f;

TArray<int16> GenerateRingWind(float StartSeconds)
{
    TArray<int16> Data;
    const int32 TotalSamples = FMath::RoundToInt(SignalSampleRate * RingWindDuration);
    const int32 FirstSample = FMath::Clamp(FMath::RoundToInt(StartSeconds * SignalSampleRate), 0, TotalSamples);
    Data.Reserve(TotalSamples - FirstSample);
    FRandomStream Breath(2067);
    float SlowNoise = 0.f;
    float FastNoise = 0.f;
    double Phase = 0.;
    for (int32 Sample = 0; Sample < TotalSamples; ++Sample)
    {
        const float Time = float(Sample) / SignalSampleRate;
        const float Noise = Breath.FRandRange(-1.f, 1.f);
        SlowNoise += .045f * (Noise - SlowNoise);
        FastNoise += .28f * (Noise - FastNoise);
        const float Frequency = 465.f + 420.f * FMath::Exp(-5.f * Time)
            + 22.f * FMath::Sin(2.f * UE_PI * 11.f * Time);
        Phase += 2. * UE_DOUBLE_PI * Frequency / SignalSampleRate;
        if (Sample < FirstSample)
            continue;
        const float Attack = FMath::SmoothStep(0.f, .025f, Time - StartSeconds);
        const float Tail = 1.f - FMath::SmoothStep(.37f, RingWindDuration, Time);
        const float Whistle = .32f * float(FMath::Sin(Phase)) * FMath::Exp(-6.f * Time);
        const float Gust = .83f * (FastNoise - SlowNoise) * FMath::Exp(-3.2f * Time);
        Data.Add(int16(FMath::RoundToInt(FMath::Clamp(Attack * Tail * (Whistle + Gust), -1.f, 1.f) * 32767.f)));
    }
    return Data;
}

bool IsProceduralSpellCue(ERegimentSound Cue)
{
    return Cue >= ERegimentSound::SpellInvocation && Cue <= ERegimentSound::SpellTornado;
}

TArray<int16> GenerateSpellCue(ERegimentSound Cue, uint32 Variation)
{
    const bool bVoice = Cue == ERegimentSound::SpellInvocation;
    const bool bFire = Cue == ERegimentSound::SpellFire;
    const bool bTornado = Cue == ERegimentSound::SpellTornado;
    const bool bFailed = Cue == ERegimentSound::SpellResisted;
    const float Duration = bVoice ? .94f : bTornado ? 1.24f : bFire ? .83f : .45f;
    TArray<int16> Data;
    Data.SetNumUninitialized(FMath::RoundToInt(SignalSampleRate * Duration));
    FRandomStream Noise(int32(Variation & 0x7fffffffu));
    float Low = 0.f;
    float Mid = 0.f;
    double Phase = 0.;
    const double Pitch = 104. + Variation % 32;
    constexpr double Turn = 2. * UE_DOUBLE_PI;
    for (int32 Index = 0; Index < Data.Num(); ++Index)
    {
        const float Time = float(Index) / SignalSampleRate;
        const float Grain = Noise.FRandRange(-1.f, 1.f);
        Low += .023f * (Grain - Low);
        Mid += .22f * (Grain - Mid);
        float Value;
        if (bVoice)
        {
            // Two breathed syllables from a glottal pulse and moving vowel resonances.
            const float Start = Time < .29f ? 0.f : .29f;
            const float T = Time - Start;
            const float Length = Start == 0.f ? .29f : .59f;
            const float Shape = FMath::SmoothStep(.015f, .075f, T) *
                (1.f - FMath::SmoothStep(Length * .70f, Length, T));
            const double Frequency = Pitch + (Start == 0.f ? 7. : 26.) - 65. * T +
                4.5 * FMath::Sin(Turn * 6.5 * Time);
            Phase += Turn * Frequency / SignalSampleRate;
            const double Formant1 = FMath::Lerp(380., 780., double(FMath::SmoothStep(.045f, .33f, T)));
            const double Formant2 = FMath::Lerp(1440., 1050., double(FMath::SmoothStep(.02f, .45f, T)));
            double Voiced = .17 * FMath::Sin(Phase);
            for (int32 Partial = 2; Partial <= 18; ++Partial)
            {
                const double Harmonic = Frequency * Partial;
                const double F1 = (Harmonic - Formant1) / 160.;
                const double F2 = (Harmonic - Formant2) / 240.;
                const double Filter = .34 * FMath::Exp(-F1 * F1) + .21 * FMath::Exp(-F2 * F2);
                Voiced += Filter * FMath::Sin(Phase * Partial) * (Partial % 2 == 0 ? 1. : -.68);
            }
            Value = Shape * float(Voiced) + (.16f - .11f * Shape) * (Mid - Low);
        }
        else
        {
            const float Frequency = bFire ? 60.f + 155.f * FMath::Exp(-12.f * Time)
                : bTornado ? 250.f + 520.f * FMath::Exp(-3.2f * Time)
                : bFailed ? 200.f - 290.f * Time : 330.f + 580.f * Time;
            Phase += Turn * Frequency / SignalSampleRate;
            const float Core = float(FMath::Sin(Phase));
            if (bFire)
                Value = (.49f * Core + .24f * float(FMath::Sin(Phase * 1.41)) + 1.09f * (Mid - Low)) *
                    FMath::Exp(-3.6f * Time);
            else if (bTornado)
            {
                const float Surge = .68f + .32f * FMath::Sin(float(Turn) * (11.f * Time - 2.1f * Time * Time));
                Value = Surge * (.22f * Core + 1.55f * (Mid - Low) + 1.28f * Low);
            }
            else
                Value = (.44f * Core + .25f * float(FMath::Sin(Phase * (bFailed ? 1.53 : 1.99))) +
                    .72f * (Mid - Low)) * FMath::Exp(-(bFailed ? 8.3f : 5.2f) * Time);
        }
        const float Envelope = FMath::SmoothStep(0.f, bVoice || bTornado ? .05f : .012f, Time) *
            (1.f - FMath::SmoothStep(Duration * .63f, Duration - 1.f / SignalSampleRate, Time));
        Data[Index] = int16(FMath::RoundToInt(FMath::Clamp(Value * Envelope, -.91f, .91f) * 32767.f));
    }
    return Data;
}

TArray<int16> GenerateStoneImpact(uint32 Seed)
{
    // A short body impact followed by a faster-decaying grit transient.
    constexpr float Duration = .28f;
    TArray<int16> Data;
    Data.SetNumUninitialized(FMath::RoundToInt(SignalSampleRate * Duration));
    FRandomStream Random(int32(Seed & 0x7fffffffu));
    const float Resonance = 72.f + 13.f * Random.GetFraction();
    float Body = 0.f;
    float Previous = 0.f;
    for (int32 Index = 0; Index < Data.Num(); ++Index)
    {
        const float Time = float(Index) / SignalSampleRate;
        const float Noise = Random.FRandRange(-1.f, 1.f);
        Body += .11f * (Noise - Body);
        const float Grit = Noise - Previous;
        Previous = Noise;
        const float Thud = (.62f * FMath::Sin(2.f * PI * Resonance * Time) + .52f * Body) *
            FMath::Exp(-22.f * Time);
        const float Crack = .34f * Grit * FMath::Exp(-85.f * Time);
        const float Edge = FMath::SmoothStep(0.f, .002f, Time) *
            (1.f - FMath::SmoothStep(.18f, Duration - 1.f / SignalSampleRate, Time));
        Data[Index] = int16(FMath::RoundToInt(FMath::Clamp((Thud + Crack) * Edge, -.96f, .96f) * 32767.f));
    }
    return Data;
}

TArray<int16> GeneratePhalanxRoll(uint32 Seed)
{
    constexpr float Duration = .62f;
    constexpr float Ranks[] = {0.f, .041f, .099f, .168f, .249f, .319f};
    TArray<int16> Data;
    Data.SetNumUninitialized(FMath::RoundToInt(SignalSampleRate * Duration));
    FRandomStream Random(int32(Seed & 0x7fffffffu));
    const float Pitch = 63.f + 8.f * Random.GetFraction();
    float SlowNoise = 0.f;
    float FastNoise = 0.f;
    for (int32 Index = 0; Index < Data.Num(); ++Index)
    {
        const float Time = float(Index) / SignalSampleRate;
        const float Noise = Random.FRandRange(-1.f, 1.f);
        SlowNoise += .045f * (Noise - SlowNoise);
        FastNoise += .32f * (Noise - FastNoise);
        float Value = .37f * SlowNoise * FMath::Exp(-3.2f * Time) * FMath::SmoothStep(0.f, .027f, Time);
        for (int32 Rank = 0; Rank < UE_ARRAY_COUNT(Ranks); ++Rank)
        {
            const float Age = Time - Ranks[Rank];
            if (Age < 0.f)
                break;
            const float Phase = 2.f * UE_PI * Age;
            const float Thud = (.79f * FMath::Sin(Phase * (Pitch - 2.8f * Rank)) + .29f * SlowNoise) *
                FMath::Exp(-18.f * Age);
            const float Crack = (.47f * (FastNoise - SlowNoise) +
                .22f * FMath::Sin(Phase * (710.f + 46.f * Rank))) * FMath::Exp(-57.f * Age);
            Value += (Thud + Crack) * FMath::SmoothStep(0.f, .003f, Age) * (1.f - .11f * Rank);
        }
        const float Tail = 1.f - FMath::SmoothStep(.42f, Duration - 1.f / SignalSampleRate, Time);
        Data[Index] = int16(FMath::RoundToInt(FMath::Clamp(Value * Tail, -.94f, .94f) * 32767.f));
    }
    return Data;
}

USoundWaveProcedural* CreateProceduralWave(UWorld& World, const TArray<int16>& Data,
    const TCHAR* Name = nullptr, int32 SampleRate = SignalSampleRate)
{
    if (Data.IsEmpty())
        return nullptr;
    const FName WaveName = Name
        ? MakeUniqueObjectName(&World, USoundWaveProcedural::StaticClass(), FName(Name)) : NAME_None;
    auto* Wave = NewObject<USoundWaveProcedural>(&World, WaveName);
    Wave->SetSampleRate(SampleRate);
    Wave->NumChannels = 1;
    Wave->Duration = float(Data.Num()) / SampleRate;
    Wave->bLooping = false;
    Wave->QueueAudio(reinterpret_cast<const uint8*>(Data.GetData()), Data.Num() * int32(sizeof(int16)));
    return Wave;
}

#include "RegimentFieldRecordings.inl"

struct FDecodedFieldRecording
{
    const TCHAR* Name;
    TArray<int16> Samples;
};

TConstArrayView<FDecodedFieldRecording> GetFieldRecordings(const TCHAR* Category)
{
    if (!Category)
        return {};
    static const auto Bank = []()
    {
        TMap<FString, TArray<FDecodedFieldRecording>> Categories;
        TArray<uint8> PCM;
        PCM.Reserve(UE_ARRAY_COUNT(FieldRecordingChunks) * 3072);
        TArray<uint8> ChunkPCM;
        for (const ANSICHAR* Chunk : FieldRecordingChunks)
        {
            if (!FBase64::Decode(FString(ANSI_TO_TCHAR(Chunk)), ChunkPCM))
                return Categories;
            PCM.Append(ChunkPCM);
        }
        for (const auto& Entry : FieldRecordings)
        {
            int32 Separator;
            const FStringView Name(Entry.Name);
            if (!Name.FindChar(TEXT('_'), Separator) || Entry.OffsetBytes < 0 ||
                Entry.SizeBytes <= 0 || Entry.SizeBytes % sizeof(int16) ||
                Entry.OffsetBytes > PCM.Num() - Entry.SizeBytes)
                continue;
            auto& Recording = Categories.FindOrAdd(FString(Name.Left(Separator))).AddDefaulted_GetRef();
            Recording.Name = Entry.Name;
            Recording.Samples.SetNumUninitialized(Entry.SizeBytes / sizeof(int16));
            FMemory::Memcpy(Recording.Samples.GetData(), PCM.GetData() + Entry.OffsetBytes, Entry.SizeBytes);
        }
        return Categories;
    }();
    if (const auto* Recordings = Bank.Find(Category))
        return *Recordings;
    return {};
}

float CloseRiverGain(double Distance)
{
    return 1.f - float(FMath::SmoothStep(double(Ranges[NearRiver].Inner),
        double(Ranges[NearRiver].Inner + Ranges[NearRiver].Falloff), Distance));
}

int32 SelectCueVariant(uint32 Choice, int32 Count, int32 PreviousSource, int32 PreviousRecording)
{
    const int32 First = PreviousSource == INDEX_NONE ? int32(Choice % Count) : (PreviousSource + 1) % Count;
    if (Count < 2 || First != PreviousRecording)
        return First;
    const int32 Next = (First + 1) % Count;
    return Next == PreviousSource ? First : Next;
}

bool ShouldProbe()
{
    static const bool bProbe = FParse::Param(FCommandLine::Get(), TEXT("RegimentAudioProbe"));
    return bProbe;
}
}

bool RegimentUsesBakerRifles(const FRegimentEraFaction& Faction, const FMissionRosterEntry& Entry)
{
    const auto* Infantry = Faction.InfantryProfiles.Find(Entry.InfantryProfile);
    const auto* Troop = Infantry ? &Infantry->Troop : RegimentEraCatalog::RangedTroop(Faction, Entry.RangedClass);
    static const FName BakerRifles(TEXT("baker_rifles"));
    return Troop && Troop->ArchetypeId == BakerRifles;
}

ERegimentSound RegimentNapoleonicShot(const battle::UnitSpec& Unit, bool bBakerRifles)
{
    if (Unit.platform == battle::BattlePlatform::FieldGun)
        return Unit.field_gun_class == battle::FieldGunClass::Light ? ERegimentSound::SixPounder : ERegimentSound::TwelvePounder;
    return bBakerRifles ? ERegimentSound::BakerRifle : ERegimentSound::FlintlockMusket;
}

TOptional<ERegimentSound> RegimentSiegeImpactSound(const battle::World& World, const battle::BattleEvent& Event)
{
    using battle::EventKind;
    if (!Event.aim_point || Event.amount <= 0.f)
        return {};
    if (Event.kind == EventKind::Hit && Event.siege_tower)
        return ERegimentSound::SiegeWoodImpact;
    if (Event.kind != EventKind::SiegeDamaged || !Event.siege_segment ||
        Event.siege_segment > World.scenario.siege_segments.size())
        return {};
    return World.scenario.siege_segments[Event.siege_segment - 1].kind == battle::SiegeSegmentKind::Wall
        ? ERegimentSound::SiegeStoneImpact : ERegimentSound::SiegeWoodImpact;
}

FRegimentBattleAudio::FRegimentBattleAudio() = default;

const battle::UnitState* RegimentCasualtyVoiceTarget(const battle::World& World, const battle::BattleEvent& Event,
    battle::RegimentId PracticeTargets)
{
    if (Event.kind != battle::EventKind::Died)
        return nullptr;
    const auto* Victim = battle::FindUnit(World, Event.target);
    if (!Victim || Victim->alive || Victim->platform != battle::BattlePlatform::None ||
        (PracticeTargets && Victim->regiment == PracticeTargets))
        return nullptr;
    return Victim;
}

void FRegimentPhalanxAudioContacts::Refresh(const battle::World& World)
{
    // Contact can flicker for a few steps as the front ranks adjust their spacing.
    constexpr battle::Tick RearmAfterSeparation = 32;
    for (auto Contact = LastContact.CreateIterator(); Contact; ++Contact)
    {
        const auto* A = battle::FindRegiment(World, {Contact.Key().Key});
        const auto* B = battle::FindRegiment(World, {Contact.Key().Value});
        if (A && B && A->melee_engaged && B->melee_engaged &&
            (!World.scenario.rules.regiment_tactics || A->melee_opponent == B->id || B->melee_opponent == A->id))
            Contact.Value() = World.tick;
        else if (!A || !B || World.tick - Contact.Value() >= RearmAfterSeparation)
            Contact.RemoveCurrent();
    }
}

bool FRegimentPhalanxAudioContacts::ObserveHit(const battle::World& World, const battle::BattleEvent& Event,
    const battle::UnitState& Attacker, const battle::UnitState& Defender,
    ERegimentHistoricalFigure AttackerStyle, ERegimentHistoricalFigure DefenderStyle)
{
    using E = ERegimentHistoricalFigure;
    const auto IsPhalanxFighter = [](const battle::UnitState& Unit, E Style)
    {
        return (Style == E::Hoplite || Style == E::Sarissa) && Unit.troop == battle::UnitTroop::Spearman &&
            !Unit.archer && !Unit.skirmisher && !Unit.skirmisher_returning &&
            (Unit.control == battle::ControlMode::FormationControlled || Unit.control == battle::ControlMode::Dead);
    };
    if (Event.kind != battle::EventKind::Hit || Event.projectile || Event.amount <= 0.f ||
        Event.aspect != battle::AttackAspect::Front || !Attacker.regiment || !Defender.regiment ||
        Attacker.regiment == Defender.regiment ||
        !IsPhalanxFighter(Attacker, AttackerStyle) || !IsPhalanxFighter(Defender, DefenderStyle))
        return false;

    const auto IsFormed = [](const battle::RegimentState* Regiment)
    {
        return Regiment && Regiment->melee_engaged && !Regiment->panic && !Regiment->disordered &&
            Regiment->formation.shape == battle::FormationShape::Rectangle && Regiment->formation.columns > 1;
    };
    const auto* A = battle::FindRegiment(World, Attacker.regiment);
    const auto* B = battle::FindRegiment(World, Defender.regiment);
    if (!IsFormed(A) || !IsFormed(B) || A->team == B->team)
        return false;

    const auto Direction = Defender.pose.position - Attacker.pose.position;
    const auto ForwardA = battle::Forward(A->pose.yaw);
    const auto ForwardB = battle::Forward(B->pose.yaw);
    if (battle::Dot(ForwardA, ForwardB) > -.5f || battle::Dot(ForwardA, Direction) <= 0.f ||
        battle::Dot(ForwardB, Direction) >= 0.f)
        return false;

    const TPair<uint64, uint64> Pair(FMath::Min(A->id.value, B->id.value), FMath::Max(A->id.value, B->id.value));
    if (uint64* Previous = LastContact.Find(Pair))
    {
        *Previous = World.tick;
        return false;
    }
    LastContact.Add(Pair, World.tick);
    return true;
}

FRegimentBattleAudio::~FRegimentBattleAudio()
{
    for (const FVoice& Voice : Voices)
        if (auto* Component = Voice.Component.Get())
            Component->Stop();
    for (const FLoop* Loop : {&Wind, &River, &CloseRiver, &DistantMelee, &DistantGunpowder})
        if (auto* Component = Loop->Component.Get())
            Component->Stop();
}

bool FRegimentBattleAudio::CanPlay(UWorld& World) const
{
    return World.AllowAudioPlayback() && World.GetAudioDeviceRaw() && World.GetFirstPlayerController();
}

void FRegimentBattleAudio::Preload(UWorld& World)
{
    if (bLoaded || !CanPlay(World))
        return;

    bLoaded = true;
    RegimentVoiceOrders::Prewarm();
    Voices.Reserve(MaximumVoices);
    GetFieldRecordings(TEXT("River"));
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Cues); ++Index)
        for (const TCHAR* Path : Cues[Index].Assets)
            if (Path)
                if (USoundWave* Wave = LoadWave(Path))
                    Samples[Index].Emplace(Wave);

    FLoop* Loops[] = {&Wind, &River, &DistantMelee, &DistantGunpowder};
    static_assert(UE_ARRAY_COUNT(Loops) == UE_ARRAY_COUNT(LoopAssets));
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Loops); ++Index)
        if (USoundWave* Wave = LoadWave(LoopAssets[Index]))
        {
            Wave->bLooping = true;
            Loops[Index]->Sample.Reset(Wave);
        }
}

USoundAttenuation* FRegimentBattleAudio::GetAttenuation(UWorld& World, int32 Range)
{
    static_assert(UE_ARRAY_COUNT(Ranges) == AttenuationCount);
    auto& Profile = Attenuation[Range];
    if (!Profile.IsValid())
    {
        Profile.Reset(NewObject<USoundAttenuation>(&World));
        auto& Settings = Profile->Attenuation;
        // Near river gain follows the camera-to-bank distance, with this profile providing panning.
        Settings.bAttenuate = Range != NearRiver;
        Settings.bSpatialize = true;
        Settings.AttenuationShapeExtents = FVector(Ranges[Range].Inner);
        Settings.FalloffDistance = Ranges[Range].Falloff;
        if (Range == MagicRing)
        {
            Settings.DistanceAlgorithm = EAttenuationDistanceModel::Custom;
            auto& Curve = *Settings.CustomAttenuationCurve.GetRichCurve();
            Curve.SetKeyInterpMode(Curve.AddKey(0.f, 1.f), RCIM_Cubic, false);
            Curve.SetKeyInterpMode(Curve.AddKey(1.f, 0.f), RCIM_Cubic, false);
        }
    }
    return Profile.Get();
}

void FRegimentBattleAudio::Play(UWorld& World, ERegimentSound Sound, const FVector& Position, uint64 Source,
    uint64 Tick, bool bPersonal, bool bUseCooldown)
{
    PlayCue(World, Sound, Position, Source, Tick, bPersonal, bUseCooldown, 0.f);
}

void FRegimentBattleAudio::PlayHeroResponse(UWorld& World, ERegimentSound Voice, const FVector& Position,
    uint64 Source, uint64 Tick)
{
    const auto* Speech = Voice == ERegimentSound::HumanShout ? RegimentVoiceOrders::HeroResponseClip() : nullptr;
    PlayCue(World, Voice, Position, Source, Tick, true, false, 0.f, false, Speech);
}

float FRegimentBattleAudio::PlayOfficerCall(UWorld& World, const FVector& Position, uint64 Source, uint64 Tick,
    battle::OfficerOrderAction Action, bool bRelay, bool bAllowSpeech)
{
    const auto* Speech = bAllowSpeech ? RegimentVoiceOrders::FindClip(Action) : nullptr;
    float Duration = 0.f;
    PlayCue(World, ERegimentSound::OfficerCall, Position, Source, Tick, !bRelay, false, 0.f, false, Speech, &Duration);
    if (ShouldProbe())
        UE_LOG(LogTemp, Display, TEXT("RegimentVoice order=%d relay=%d tick=%llu source=%llu xyz=(%.0f,%.0f,%.0f) rate=%d playing=%d"),
            int32(Action), int32(bRelay), static_cast<unsigned long long>(Tick), static_cast<unsigned long long>(Source),
            Position.X, Position.Y, Position.Z, Speech ? Speech->SampleRate : 0, int32(Duration > 0.f));
    return Duration;
}

void FRegimentBattleAudio::PlayMarchInstrument(UWorld& World, ERegimentSound Instrument, const FVector& Position,
    uint64 Source, uint64 Tick)
{
    if (Instrument == ERegimentSound::RegimentSignal || Instrument == ERegimentSound::KettleSignal)
        Instrument = ERegimentSound::MarchDrum;
    PlayCue(World, Instrument, Position, Source, Tick, false, true, 0.f, true);
}

void FRegimentBattleAudio::PlayMagicRingWind(UWorld& World, const FVector& Position, uint64 Caster,
    uint64 DueTick, float Phase)
{
    if (Phase < RingWindDuration)
        PlayCue(World, ERegimentSound::MagicRingWind, Position, Caster, DueTick, false, false, Phase);
}

void FRegimentBattleAudio::StopMagicRingWind()
{
    Voices.RemoveAll([](const FVoice& Voice)
    {
        if (Voice.Sound != ERegimentSound::MagicRingWind)
            return false;
        if (auto* Component = Voice.Component.Get())
            Component->Stop();
        return true;
    });
}

void FRegimentBattleAudio::PlayCue(UWorld& World, ERegimentSound Sound, const FVector& Position, uint64 Source,
    uint64 Tick, bool bPersonal, bool bUseCooldown, float Phase, bool bCadence,
    const RegimentVoiceOrders::FClip* Speech, float* Duration)
{
    if (bPaused || !CanPlay(World))
        return;

    const int32 Index = int32(Sound);
    const FCue& Cue = Cues[Index];
    const float BusGain = GetVolume(Cue.Bus);
    if (BusGain <= 0.f)
        return;
    const auto IsHoofbeat = [](ERegimentSound CueKind)
    {
        return CueKind == ERegimentSound::HorseWalk || CueKind == ERegimentSound::HorseGallop;
    };
    const bool bHooves = IsHoofbeat(Sound);
    if (bHooves)
    {
        // Follow a moving source between phrases. Change gait without layering two recordings
        // or waiting for the old gait's cooldown when a rider slows down again.
        for (int32 I = 0; I < Voices.Num(); ++I)
        {
            auto& Voice = Voices[I];
            if (Voice.Source != Source || !IsHoofbeat(Voice.Sound))
                continue;
            if (auto* Active = Voice.Component.Get(); Active && Active->IsPlaying())
            {
                if (Voice.Sound == Sound)
                {
                    Voice.Position = Position;
                    Active->SetWorldLocation(Position);
                    return;
                }
                Active->FadeOut(.06f, 0.f);
            }
            LastPlayed[false][int32(Voice.Sound)].Remove(Source);
            Voices.RemoveAtSwap(I, EAllowShrinking::No);
            break;
        }
    }
    auto& History = LastPlayed[bCadence][Index];
    const auto* Previous = History.Find(Source);
    if (bUseCooldown && Previous && Tick >= Previous->Tick && Tick - Previous->Tick < Cue.Cooldown)
        return;

    FVector Listener;
    FRotator Rotation;
    World.GetFirstPlayerController()->GetPlayerViewPoint(Listener, Rotation);
    const double Distance = FVector::DistSquared(Listener, Position);
    if (Distance >= FMath::Square(Ranges[Cue.Range].Inner + Ranges[Cue.Range].Falloff))
        return;

    Preload(World);
    const auto& Variants = Samples[Index];
    const bool bRingWind = Sound == ERegimentSound::MagicRingWind;
    const bool bSpellCue = IsProceduralSpellCue(Sound);
    const bool bStoneImpact = Sound == ERegimentSound::SiegeStoneImpact;
    const bool bPhalanxRoll = Sound == ERegimentSound::PhalanxRoll;
    const bool bGenerated = bRingWind || bSpellCue || bStoneImpact || bPhalanxRoll || Cue.Tone != ESignalTone::None;
    const auto Recordings = GetFieldRecordings(Cue.RecordingCategory);
    const int32 BaseCount = Variants.Num() + int32(bGenerated);
    const int32 VariantCount = BaseCount + Recordings.Num();
    if (!Speech && VariantCount == 0)
        return;

    Voices.RemoveAll([](const FVoice& Voice) { return !Voice.Component.IsValid() || !Voice.Component->IsPlaying(); });
    const bool bPriority = (Cue.Bus == EBus::Commands && !bCadence) || bPersonal ||
        Sound == ERegimentSound::OfficerHit || Sound == ERegimentSound::OfficerParry ||
        Sound == ERegimentSound::PhalanxImpact || bPhalanxRoll || bRingWind;
    int32 CombatVoices = 0;
    int32 SameCueVoices = 0;
    int32 FurthestSame = INDEX_NONE;
    int32 CadenceConflict = INDEX_NONE;
    int32 FurthestCombat = INDEX_NONE;
    double SameDistance = Distance;
    double CombatDistance = Distance;
    for (int32 VoiceIndex = 0; VoiceIndex < Voices.Num(); ++VoiceIndex)
    {
        const auto& Voice = Voices[VoiceIndex];
        const double OtherDistance = FVector::DistSquared(Listener, Voice.Position);
        if (!Voice.bPriority)
        {
            ++CombatVoices;
            if (OtherDistance > CombatDistance || (bPriority && FurthestCombat == INDEX_NONE))
            {
                FurthestCombat = VoiceIndex;
                CombatDistance = OtherDistance;
            }
        }
        const bool bBothCadence = bCadence && Voice.bCadence;
        const auto* OtherCategory = Cues[int32(Voice.Sound)].RecordingCategory;
        const bool bBothHooves = bHooves && IsHoofbeat(Voice.Sound);
        if (!bBothCadence && !bBothHooves && Voice.Sound != Sound && (!Cue.RecordingCategory || !OtherCategory ||
            FCString::Strcmp(Cue.RecordingCategory, OtherCategory) != 0))
            continue;

        ++SameCueVoices;
        const double Separation = bBothCadence ? 1700. : Cue.Separation;
        if (FVector::DistSquared2D(Voice.Position, Position) < FMath::Square(Separation))
        {
            if (bPriority && Cue.Bus == EBus::Commands && Voice.bCadence)
                CadenceConflict = VoiceIndex;
            else if (!bPersonal || Voice.bPriority)
                return;
        }
        const bool bCanReplacePriority = Cue.Bus == EBus::Commands && !bCadence;
        const bool bReplaceLowerPriority = bPersonal && !Voice.bPriority && FurthestSame == INDEX_NONE;
        if (bReplaceLowerPriority || ((!Voice.bPriority || bCanReplacePriority || Cue.Range == Phalanx) && OtherDistance > SameDistance))
        {
            FurthestSame = VoiceIndex;
            SameDistance = OtherDistance;
        }
    }
    int32 Replace = INDEX_NONE;
    if (CadenceConflict != INDEX_NONE)
        Replace = CadenceConflict;
    else if (SameCueVoices >= Cue.VoiceLimit)
    {
        if (FurthestSame == INDEX_NONE)
            return;
        Replace = FurthestSame;
    }
    else if (Voices.Num() >= MaximumVoices || (!bPriority && CombatVoices >= MaximumCombatVoices))
    {
        if (FurthestCombat == INDEX_NONE)
            return;
        Replace = FurthestCombat;
    }
    if (Replace != INDEX_NONE)
    {
        Voices[Replace].Component->Stop();
        Voices.RemoveAtSwap(Replace, EAllowShrinking::No);
    }

    const uint32 Choice = HashCombineFast(GetTypeHash(Source), GetTypeHash(Tick));
    const TCHAR* LastRecording = Cue.RecordingCategory ? LastFieldRecording.FindRef(Cue.RecordingCategory) : nullptr;
    const int32 LastRecordingIndex = Recordings.IndexOfByPredicate([LastRecording](const FDecodedFieldRecording& Recording)
    {
        return Recording.Name == LastRecording;
    });
    const int32 Variant = Speech ? INDEX_NONE : SelectCueVariant(Choice, VariantCount, Previous ? Previous->Variant : INDEX_NONE,
        LastRecordingIndex == INDEX_NONE ? INDEX_NONE : BaseCount + LastRecordingIndex);
    const auto* Recording = Variant >= BaseCount ? &Recordings[Variant - BaseCount] : nullptr;
    USoundWave* Wave;
    if (Speech)
        Wave = CreateProceduralWave(World, Speech->Samples, TEXT("RegimentOfficerVoice"), Speech->SampleRate);
    else if (Recording)
        Wave = CreateProceduralWave(World, Recording->Samples, Recording->Name);
    else if (bRingWind)
        Wave = CreateProceduralWave(World, GenerateRingWind(Phase));
    else if (bSpellCue)
        Wave = CreateProceduralWave(World, GenerateSpellCue(Sound, Choice));
    else if (bStoneImpact)
        Wave = CreateProceduralWave(World, GenerateStoneImpact(Choice));
    else if (bPhalanxRoll)
        Wave = CreateProceduralWave(World, GeneratePhalanxRoll(Choice));
    else if (bGenerated)
        Wave = CreateProceduralWave(World, GenerateSignal(Cue.Tone));
    else
        Wave = Variants[Variant].Get();
    if (!Wave)
        return;
    const float Pitch = Cue.Bus == EBus::Commands || bRingWind ? 1.f : .97f + float((Choice >> 8) % 7) * .01f;
    const float Gain = (Sound == ERegimentSound::OfficerCall && !Speech ? .33f : Cue.Gain) *
        (bCadence ? .48f : bPersonal ? 1.08f : 1.f);
    auto* Audio = UGameplayStatics::SpawnSoundAtLocation(&World, Wave, Position, FRotator::ZeroRotator,
        Gain * BusGain, Pitch, 0.f, GetAttenuation(World, Cue.Range));
    if (!Audio)
        return;

    if (Sound == ERegimentSound::HorseWalk)
        Audio->StopDelayed(1.15f / Pitch);
    else if (bGenerated || Recording || Speech)
        Audio->StopDelayed(Wave->Duration / Pitch + .10f);
    if (Duration)
        *Duration = Wave->Duration / Pitch;
    History.Add(Source, {Tick, Variant});
    if (Recording)
        LastFieldRecording.Add(Cue.RecordingCategory, Recording->Name);
    Voices.Add({Audio, Sound, Position, Gain, Gain * BusGain, bPriority, bCadence, Source});
    if (ShouldProbe())
        UE_LOG(LogTemp, Display, TEXT("RegimentAudio cue=%s sample=%s tick=%llu source=%llu xy=(%.0f,%.0f) spatial=1 playing=%d cadence=%d recording=%s"),
            Cue.Name, *Wave->GetName(), static_cast<unsigned long long>(Tick), static_cast<unsigned long long>(Source),
            Position.X, Position.Y, int32(Audio->IsPlaying()), int32(bCadence), Recording ? Recording->Name : TEXT("none"));
}

void FRegimentBattleAudio::SetPaused(bool bInPaused)
{
    if (bPaused == bInPaused)
        return;
    bPaused = bInPaused;
    if (bPaused)
        StopMagicRingWind();
    for (const FVoice& Voice : Voices)
        if (auto* Component = Voice.Component.Get())
            Component->SetPaused(bPaused);
    for (const FLoop* Loop : {&Wind, &River, &CloseRiver, &DistantMelee, &DistantGunpowder})
        if (auto* Component = Loop->Component.Get())
            Component->SetPaused(bPaused);
}

void FRegimentBattleAudio::UpdateLoop(UWorld& World, FLoop& Loop, float TargetGain, const FVector* Position, int32 Range,
    const TArray<int16>* Stream)
{
    if ((!Loop.Sample.IsValid() && !Stream) || bPaused)
        return;
    Loop.Gain = FMath::Lerp(Loop.Gain, TargetGain, .25f);
    auto* Component = Loop.Component.Get();
    if (TargetGain <= 0.f && (!Component || !Component->IsPlaying() || Loop.Gain < .003f))
    {
        if (Component)
            Component->Stop();
        Loop.Component.Reset();
        if (Stream)
            Loop.Sample.Reset();
        Loop.Gain = 0.f;
        return;
    }
    if (!Component || !Component->IsPlaying())
    {
        if (Stream)
        {
            auto* Wave = CreateProceduralWave(World, *Stream, TEXT("River_01"));
            if (Wave)
                Wave->Duration = INDEFINITELY_LOOPING_DURATION;
            Loop.Sample.Reset(Wave);
        }
        if (!Loop.Sample.IsValid())
            return;
        Component = Position ? UGameplayStatics::SpawnSoundAtLocation(&World, Loop.Sample.Get(), *Position,
            FRotator::ZeroRotator, Loop.Gain, 1.f, 0.f, GetAttenuation(World, Range))
            : UGameplayStatics::SpawnSound2D(&World, Loop.Sample.Get(), Loop.Gain);
        Loop.Component = Component;
        if (Component && ShouldProbe())
            UE_LOG(LogTemp, Display, TEXT("RegimentAudio ambience=%s spatial=%d playing=%d"),
                Stream ? TEXT("River_01") : *Loop.Sample->GetName(), int32(Position != nullptr), int32(Component->IsPlaying()));
    }
    else
    {
        Component->SetVolumeMultiplier(Loop.Gain);
        if (Position)
            Component->SetWorldLocation(*Position);
        if (Stream)
        {
            auto* Wave = CastChecked<USoundWaveProcedural>(Loop.Sample.Get());
            if (Wave->GetAvailableAudioByteCount() < SignalSampleRate * int32(sizeof(int16)) * 2)
                Wave->QueueAudio(reinterpret_cast<const uint8*>(Stream->GetData()), Stream->Num() * int32(sizeof(int16)));
        }
    }
}

void FRegimentBattleAudio::UpdateAmbience(UWorld& World, const TOptional<FVector>& WaterPosition,
    const TOptional<FVector>& MeleePosition, bool bGunpowder)
{
    if (!CanPlay(World))
        return;
    Preload(World);

    bool bCommand = false;
    for (FVoice& Voice : Voices)
    {
        const FCue& Cue = Cues[int32(Voice.Sound)];
        if (auto* Component = Voice.Component.Get(); Component && Component->IsPlaying())
        {
            const float Volume = GetVolume(Cue.Bus);
            const float Gain = Voice.Gain * Volume;
            if (!FMath::IsNearlyEqual(Voice.AppliedGain, Gain))
            {
                Component->SetVolumeMultiplier(Gain);
                Voice.AppliedGain = Gain;
            }
            bCommand |= Cue.Bus == EBus::Commands && !Voice.bCadence && Volume > 0.f && !bPaused;
        }
    }
    const float Gain = GetVolume(EBus::Ambience) * (bCommand ? .48f : 1.f);
    UpdateLoop(World, Wind, .15f * Gain);
    UpdateLoop(World, River, WaterPosition ? .24f * Gain : 0.f, WaterPosition ? &WaterPosition.GetValue() : nullptr, Water);
    const auto RiverRecordings = GetFieldRecordings(TEXT("River"));
    if (!RiverRecordings.IsEmpty())
    {
        FVector Listener;
        FRotator Rotation;
        World.GetFirstPlayerController()->GetPlayerViewPoint(Listener, Rotation);
        const float NearGain = WaterPosition ? CloseRiverGain(FVector::Dist(Listener, WaterPosition.GetValue())) : 0.f;
        UpdateLoop(World, CloseRiver, .35f * Gain * NearGain, WaterPosition ? &WaterPosition.GetValue() : nullptr,
            NearRiver, &RiverRecordings[0].Samples);
    }
    UpdateLoop(World, DistantMelee, MeleePosition ? .29f * Gain : 0.f,
        MeleePosition ? &MeleePosition.GetValue() : nullptr, Distant);
    UpdateLoop(World, DistantGunpowder, bGunpowder ? .18f * Gain : 0.f);
}

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFieldBankTest, "RegimentAudio.FieldBank",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFieldBankTest::RunTest(const FString&)
{
    constexpr struct { const TCHAR* Category; int32 Count; } Categories[] = {
        {TEXT("OrcDeath"), 4}, {TEXT("Growl"), 4}, {TEXT("Horn"), 3}, {TEXT("Shout"), 5},
        {TEXT("HumanShout"), 2}, {TEXT("Swirl"), 4}, {TEXT("Musket"), 6}, {TEXT("Drum"), 3}, {TEXT("River"), 1}
    };
    for (const auto& Expected : Categories)
    {
        const auto Recordings = GetFieldRecordings(Expected.Category);
        TestEqual(Expected.Category, Recordings.Num(), Expected.Count);
        for (const auto& Recording : Recordings)
            TestTrue(Recording.Name, Recording.Samples.Num() >= SignalSampleRate / 4 &&
                Recording.Samples.ContainsByPredicate([](int16 Value) { return FMath::Abs(int32(Value)) > 1000; }));
    }
    const auto Rivers = GetFieldRecordings(TEXT("River"));
    if (!Rivers.IsEmpty())
        TestEqual(TEXT("Eight-second river loop"), Rivers[0].Samples.Num(), 192000);
    TestEqual(TEXT("Single-choice cue still plays"), SelectCueVariant(8, 1, 0, 0), 0);
    TestEqual(TEXT("Repeat from one source varies"), SelectCueVariant(8, 4, 0, INDEX_NONE), 1);
    TestEqual(TEXT("Next source skips its last recording and the last recording heard"), SelectCueVariant(8, 4, 0, 1), 2);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFieldAttenuationTest, "RegimentAudio.FieldAttenuation",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFieldAttenuationTest::RunTest(const FString&)
{
    TestTrue(TEXT("A camera at the bank hears a full-strength near river"), CloseRiverGain(450.) > .95f);
    TestTrue(TEXT("At medium distance the recording is audible but faded"),
        CloseRiverGain(1350.) > 0.f && CloseRiverGain(1350.) < .75f);
    TestEqual(TEXT("At 25 metres the close river is silent"), CloseRiverGain(2500.), 0.f);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentNapoleonicShotsTest, "RegimentAudio.NapoleonicShots",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentNapoleonicShotsTest::RunTest(const FString&)
{
    TSet<FString> SamplesSeen;
    for (const TCHAR* Name : {TEXT("flintlock"), TEXT("baker_rifle"), TEXT("six_pounder"), TEXT("twelve_pounder")})
    {
        int32 Variants = 0;
        for (const FCue& Cue : Cues)
            if (FCString::Strcmp(Cue.Name, Name) == 0)
                for (const TCHAR* Path : Cue.Assets)
                    if (Path)
                    {
                        TestFalse(FString(Path) + TEXT(" belongs to one weapon"), SamplesSeen.Contains(Path));
                        SamplesSeen.Add(Path);
                        if (const USoundWave* Wave = LoadWave(Path); TestNotNull(Path, Wave))
                        {
                            TestEqual(FString(Path) + TEXT(" is spatial mono"), Wave->NumChannels, 1);
                            TestFalse(FString(Path) + TEXT(" is a single discharge"), Wave->bLooping);
                            ++Variants;
                        }
                    }
        TestTrue(FString(Name) + TEXT(" has at least two playable shot variants"), Variants >= 2);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPhalanxAudioContactTest, "RegimentAudio.PhalanxContacts",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPhalanxAudioContactTest::RunTest(const FString&)
{
    using E = ERegimentHistoricalFigure;
    battle::World World;
    World.scenario.rules.regiment_tactics = true;
    World.regiments.resize(3);
    auto& Left = World.regiments[0];
    auto& Right = World.regiments[1];
    auto& Second = World.regiments[2];
    Left.id = {1};
    Right.id = {2};
    Second.id = {3};
    Right.team = Second.team = 1;
    Right.pose = {{5.f, 0.f, 0.f}, battle::Pi};
    Second.pose = {{5.f, 1.f, 0.f}, battle::Pi};
    Left.melee_engaged = Right.melee_engaged = Second.melee_engaged = true;
    Left.melee_opponent = Right.id;
    Right.melee_opponent = Second.melee_opponent = Left.id;

    battle::UnitState A, B, C;
    A.id = {1};
    B.id = {2};
    C.id = {3};
    A.regiment = Left.id;
    B.regiment = Right.id;
    C.regiment = Second.id;
    A.pose.position = {1.5f, 0.f, 0.f};
    B.pose.position = {3.5f, 0.f, 0.f};
    C.pose.position = {3.5f, 1.f, 0.f};
    A.troop = B.troop = C.troop = battle::UnitTroop::Spearman;

    FRegimentPhalanxAudioContacts Contacts;
    const auto Hit = [&](const battle::UnitState& Source, const battle::UnitState& Target,
                         E SourceStyle, E TargetStyle, bool bProjectile = false,
                         battle::AttackAspect Aspect = battle::AttackAspect::Front)
    {
        battle::BattleEvent Event;
        Event.kind = battle::EventKind::Hit;
        Event.amount = .15f;
        Event.tick = World.tick;
        Event.source = Source.id;
        Event.target = Target.id;
        Event.projectile = bProjectile;
        Event.aspect = Aspect;
        return Contacts.ObserveHit(World, Event, Source, Target, SourceStyle, TargetStyle);
    };

    World.tick = 20;
    TestFalse(TEXT("A javelin landing has no formation impact"), Hit(A, B, E::Hoplite, E::Sarissa, true));
    TestFalse(TEXT("A flank hit has no head-on impact"),
        Hit(A, B, E::Hoplite, E::Sarissa, false, battle::AttackAspect::Flank));
    TestFalse(TEXT("A non-phalanx opponent has no shield wall impact"), Hit(A, B, E::Hoplite, E::Legionary));
    A.skirmisher = true;
    TestFalse(TEXT("A detached spearman cannot speak for the formation"), Hit(A, B, E::Hoplite, E::Sarissa));
    A.skirmisher = false;
    TestTrue(TEXT("The first frontal hit between the two formed ranks triggers the impact"), Hit(A, B, E::Hoplite, E::Sarissa));
    TestFalse(TEXT("A simultaneous reply belongs to the same contact"), Hit(B, A, E::Sarissa, E::Hoplite));
    TestTrue(TEXT("A different opposing formation has a separate contact"), Hit(A, C, E::Hoplite, E::Sarissa));

    World.tick = 120;
    Contacts.Refresh(World);
    TestFalse(TEXT("Sustained contact does not replay the opening impact"), Hit(A, B, E::Hoplite, E::Sarissa));
    Right.melee_engaged = false;
    Contacts.Refresh(World);
    World.tick = 121;
    Right.melee_engaged = true;
    Contacts.Refresh(World);
    TestFalse(TEXT("A one-tick separation does not replay the impact"), Hit(A, B, E::Hoplite, E::Sarissa));

    Right.melee_engaged = false;
    World.tick = 122;
    Contacts.Refresh(World);
    World.tick = 170;
    Contacts.Refresh(World);
    Right.melee_engaged = true;
    TestTrue(TEXT("A fresh charge after sustained separation can be heard"), Hit(A, B, E::Hoplite, E::Sarissa));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPhalanxRollTest, "RegimentAudio.PhalanxRoll",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPhalanxRollTest::RunTest(const FString&)
{
    const auto Samples = GeneratePhalanxRoll(22u);
    const auto Peak = [&](float Start, float End)
    {
        int32 Amplitude = 0;
        for (int32 Index = int32(Start * SignalSampleRate); Index < int32(End * SignalSampleRate); ++Index)
            Amplitude = FMath::Max(Amplitude, FMath::Abs(int32(Samples[Index])));
        return Amplitude;
    };
    if (!TestTrue(TEXT("The shield roll gives several ranks time to hit"), Samples.Num() > .55f * SignalSampleRate))
        return false;
    TestTrue(TEXT("The first rank produces a strong, unclipped impact"), Peak(0.f, .08f) > 14000 && Peak(0.f, .08f) < 32767);
    TestTrue(TEXT("The following ranks produce audible overlapping impacts"), Peak(.14f, .29f) > 8000);
    TestTrue(TEXT("The rumble rolls off at the end"), Peak(.53f, .55f) < 2600);
    const auto& Cue = Cues[int32(ERegimentSound::PhalanxRoll)];
    TestTrue(TEXT("The battle camera can hear a formation impact from high overview"),
        Ranges[Cue.Range].Inner + Ranges[Cue.Range].Falloff > 50000.f);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCasualtyVoiceTest, "RegimentAudio.CasualtyVoice",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCasualtyVoiceTest::RunTest(const FString&)
{
    battle::World World;
    auto& Victim = World.units.emplace_back();
    Victim.id = {1};
    Victim.regiment = {3};
    battle::BattleEvent Event;
    Event.target = Victim.id;
    Event.kind = battle::EventKind::Hit;
    TestNull(TEXT("A combat impact alone never triggers the casualty voice"), RegimentCasualtyVoiceTarget(World, Event, {}));
    Event.kind = battle::EventKind::Died;
    Victim.alive = true;
    TestNull(TEXT("A living figure never triggers the casualty voice"), RegimentCasualtyVoiceTarget(World, Event, {}));
    Victim.alive = false;
    TestTrue(TEXT("A confirmed death anchors the sound on the casualty"), RegimentCasualtyVoiceTarget(World, Event, {}) == &Victim);
    TestNull(TEXT("Practice targets have no voices"), RegimentCasualtyVoiceTarget(World, Event, Victim.regiment));
    Victim.platform = battle::BattlePlatform::FieldGun;
    TestNull(TEXT("Destroyed guns have no human voice"), RegimentCasualtyVoiceTarget(World, Event, {}));
    const auto& Cue = Cues[int32(ERegimentSound::CasualtyVoice)];
    TestTrue(TEXT("Nearby voices use the combat bus with a two-voice budget and regiment cooldown"),
        Cue.Bus == EBus::Combat && Cue.Range == Close && Cue.VoiceLimit == 2 && Cue.Cooldown >= 10);
    for (const TCHAR* Asset : Cue.Assets)
        if (const auto* Wave = LoadWave(Asset); TestNotNull(Asset, Wave))
            TestTrue(TEXT("The casualty variation is a spatial one-shot"), Wave->NumChannels == 1 && !Wave->bLooping);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHoofbeatsTest, "RegimentAudio.Hoofbeats",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHoofbeatsTest::RunTest(const FString&)
{
    for (const auto Sound : {ERegimentSound::HorseWalk, ERegimentSound::HorseGallop})
    {
        const auto& Cue = Cues[int32(Sound)];
        const auto* Wave = LoadWave(Cue.Assets[0]);
        if (!TestNotNull(Cue.Name, Wave))
            continue;
        TestTrue(TEXT("Spatial movement comes from a mono recording"), Wave->NumChannels == 1 &&
            Wave->GetDuration() > 1.8f && Wave->GetDuration() < 2.f);
        // Both short WAVs measure -40 dBFS RMS and -13 dBFS peak before attenuation.
        // Leave headroom for another formation while bringing nearby hoofbeats above -34 dBFS.
        TestTrue(FString(Cue.Name) + TEXT(" audible at source with headroom"),
            .0095f * Cue.Gain >= .020f && .224f * Cue.Gain * 1.08f < .75f);
        TestTrue(TEXT("Movement respects combat controls, finite range and formation density"),
            Cue.Bus == EBus::Combat && Cue.VoiceLimit <= 2 && Cue.Separation >= 600. &&
            Ranges[Cue.Range].Inner + Ranges[Cue.Range].Falloff <= 11000.f);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBattleAudioCatalogTest, "RegimentAudio.RecordedCatalog",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBattleAudioCatalogTest::RunTest(const FString&)
{
    for (const FCue& Cue : Cues)
        for (const TCHAR* Path : Cue.Assets)
            if (Path)
                if (const USoundWave* Wave = LoadWave(Path); TestNotNull(Path, Wave))
                {
                    TestEqual(FString(Path) + TEXT(" is mono for spatial playback"), Wave->NumChannels, 1);
                    TestTrue(FString(Path) + TEXT(" has a positive duration"), Wave->GetDuration() > 0.f);
                }
    for (const TCHAR* Path : LoopAssets)
        if (const USoundWave* Wave = LoadWave(Path); TestNotNull(Path, Wave))
            TestTrue(FString(Path) + TEXT(" has enough material for a background loop"), Wave->GetDuration() > 8.f);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeImpactAudioTest, "RegimentAudio.SiegeImpacts",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeImpactAudioTest::RunTest(const FString&)
{
    battle::World World;
    auto& Wall = World.scenario.siege_segments.emplace_back();
    Wall.kind = battle::SiegeSegmentKind::Wall;
    auto& Gate = World.scenario.siege_segments.emplace_back();
    Gate.kind = battle::SiegeSegmentKind::OuterGate;
    battle::BattleEvent Impact;
    Impact.kind = battle::EventKind::SiegeDamaged;
    Impact.amount = 1.f;
    Impact.aim_point = battle::Vec3{1.f, 2.f, 3.f};
    Impact.siege_segment = 1;
    TestTrue(TEXT("Wall impacts choose stone"), RegimentSiegeImpactSound(World, Impact).Get(ERegimentSound::Count) == ERegimentSound::SiegeStoneImpact);
    Impact.siege_segment = 2;
    TestTrue(TEXT("Gate impacts choose wood"),
        RegimentSiegeImpactSound(World, Impact).Get(ERegimentSound::Count) == ERegimentSound::SiegeWoodImpact);
    Impact.kind = battle::EventKind::SiegeBreached;
    TestFalse(TEXT("The breach notification does not repeat the preceding impact"), RegimentSiegeImpactSound(World, Impact).IsSet());
    Impact.kind = battle::EventKind::Hit;
    Impact.siege_segment = 0;
    Impact.siege_tower = 1;
    TestTrue(TEXT("Siege tower impacts choose wood"),
        RegimentSiegeImpactSound(World, Impact).Get(ERegimentSound::Count) == ERegimentSound::SiegeWoodImpact);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicRingWindTest, "RegimentBattle.Effects.MagicRing.Feedback.Wind",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicRingWindTest::RunTest(const FString&)
{
    const auto Samples = GenerateRingWind(0.f);
    const auto LateSamples = GenerateRingWind(.25f);
    TestEqual(TEXT("Wind has a 650 millisecond duration"), Samples.Num(), 15600);
    TestEqual(TEXT("Late sampling plays only the remaining wind"), LateSamples.Num(), 9600);
    if (Samples.Num() != 15600 || LateSamples.IsEmpty())
        return false;

    const auto Energy = [&Samples](int32 Start)
    {
        int64 Sum = 0;
        for (int32 Index = Start; Index < Start + 1200; ++Index)
            Sum += int64(Samples[Index]) * Samples[Index];
        return Sum;
    };
    TestEqual(TEXT("Wind eases in without a click"), Samples[0], int16(0));
    TestEqual(TEXT("A late start also eases in"), LateSamples[0], int16(0));
    TestTrue(TEXT("The tail decays to silence"), Energy(14400) < Energy(1200) / 100);
    TestTrue(TEXT("Wind repeats deterministically"), Samples == GenerateRingWind(0.f));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSpellAudioTest, "RegimentAudio.GeneratedSpellCues",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSpellAudioTest::RunTest(const FString&)
{
    const auto& Invocation = Cues[int32(ERegimentSound::SpellInvocation)];
    TestTrue(TEXT("Invocation speech stays below the spell release"),
        Invocation.Gain <= .16f && Invocation.Gain < Cues[int32(ERegimentSound::SpellRelease)].Gain);
    TArray<TArray<int16>> Signals;
    for (const ERegimentSound Cue : {ERegimentSound::SpellInvocation, ERegimentSound::SpellRelease,
        ERegimentSound::SpellResisted, ERegimentSound::SpellFire, ERegimentSound::SpellTornado})
    {
        auto PCM = GenerateSpellCue(Cue, 7);
        if (!TestTrue(TEXT("A bounded one-shot is generated"), PCM.Num() > 2000 && PCM.Num() <= 30000))
            continue;
        int32 Peak = 0;
        for (const int16 Sample : PCM)
            Peak = FMath::Max(Peak, FMath::Abs(int32(Sample)));
        TestTrue(TEXT("Original cue uses the PCM headroom"), Peak > 3000 && Peak < 32767);
        TestTrue(TEXT("Fade in and out avoids a click"), PCM[0] == 0 && FMath::Abs(PCM.Last()) < 2);
        TestFalse(TEXT("Each spell cue has distinct audio"), Signals.Contains(PCM));
        Signals.Add(MoveTemp(PCM));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGeneratedSignalTest, "RegimentAudio.GeneratedInstrumentSignals",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentGeneratedSignalTest::RunTest(const FString&)
{
    TArray<TArray<int16>> Signals;
    for (const FCue& Cue : Cues)
    {
        if (Cue.Tone == ESignalTone::None)
            continue;
        TestTrue(TEXT("Generated instruments use normal spatial command voices"),
            Cue.Bus == EBus::Commands && Cue.VoiceLimit <= 2 && Cue.Cooldown > 0);
        auto PCM = GenerateSignal(Cue.Tone);
        TestEqual(TEXT("Every generated cue lasts nine tenths of a second"), PCM.Num(), 21600);
        if (PCM.IsEmpty())
            continue;
        int32 Peak = 0;
        for (int16 Value : PCM)
            Peak = FMath::Max(Peak, FMath::Abs(int32(Value)));
        TestTrue(TEXT("The wave is audible and below saturation"), Peak > 3000 && Peak < 32767);
        TestEqual(TEXT("The sound starts without a click"), PCM[0], int16(0));
        TestTrue(TEXT("The sound ends close to zero"), FMath::Abs(int32(PCM.Last())) < 20);
        TestFalse(TEXT("Different instrument tones generate different waves"), Signals.Contains(PCM));
        Signals.Add(MoveTemp(PCM));
    }
    TestEqual(TEXT("Every generated instrument variant has a playable wave"), Signals.Num(), 7);
    return !HasAnyErrors();
}
#endif
