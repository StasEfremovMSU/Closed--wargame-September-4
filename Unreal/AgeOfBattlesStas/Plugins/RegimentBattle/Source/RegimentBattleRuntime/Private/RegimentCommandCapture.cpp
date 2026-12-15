#include "RegimentCommandCapture.h"

THIRD_PARTY_INCLUDES_START
#include "battle/PersonalContribution.h"
THIRD_PARTY_INCLUDES_END
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogRegimentCommandCapture, Log, All);

TUniquePtr<FRegimentCommandCapture> FRegimentCommandCapture::Configure()
{
    using battle::command::GroupWingMode;
    const TCHAR* CommandLine = FCommandLine::Get();
    FString ModelPath, OutputPath;
    const bool bRequestedShadow = FParse::Value(CommandLine, TEXT("RegimentCommandShadow="), ModelPath);
    const bool bRequestedOutput = FParse::Value(CommandLine, TEXT("RegimentCommandShadowOutput="), OutputPath);
    const bool bWingShadow = FParse::Param(CommandLine, TEXT("RegimentGroupWingShadow"));
    const bool bWingApply = FParse::Param(CommandLine, TEXT("RegimentGroupWingApply"));
    if (!bRequestedShadow && !bRequestedOutput && !bWingShadow && !bWingApply)
        return nullptr;

    auto Result = MakeUnique<FRegimentCommandCapture>();
    // The existing trace format can replay group comparison only in observe mode.
    const bool bTrace = FParse::Param(CommandLine, TEXT("RegimentTrace"));
    Result->bGroupApplySuppressed = bWingApply && (bWingShadow || bRequestedShadow || bTrace);
    Result->Mode = bWingShadow || Result->bGroupApplySuppressed ? GroupWingMode::Shadow
        : bWingApply ? GroupWingMode::Apply : GroupWingMode::Disabled;
    if (Result->bGroupApplySuppressed)
        UE_LOG(LogRegimentCommandCapture, Warning, TEXT("Observing group wings without applying scores because shadow or trace was requested."));
    if (bRequestedShadow)
    {
        if (auto Policy = battle::regiment_shadow::Policy::Load(std::filesystem::path(*ModelPath)))
        {
            Result->Shadow.emplace(std::move(*Policy));
            UE_LOG(LogRegimentCommandCapture, Display, TEXT("Observing regiment decisions with %s"), *ModelPath);
        }
        else
            UE_LOG(LogRegimentCommandCapture, Warning, TEXT("Cannot load regiment shadow policy %s"), *ModelPath);
    }
    if (!Result->Shadow && Result->Mode == GroupWingMode::Disabled && !bRequestedOutput)
        return nullptr;
    if (OutputPath.IsEmpty())
        OutputPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("CommandCaptures"),
            FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".json"));
    Result->Output = FPaths::ConvertRelativePathToFull(OutputPath);
    return Result;
}

bool FRegimentCommandCapture::Step(battle::World& World, std::span<const battle::CommandEnvelope> Commands,
    const battle::SimulationOptions& Options, const battle::NavigationService& Navigation,
    battle::StepProfile* Profile, battle::PersonalContribution* Contribution)
{
    const auto Step = [&]
    {
        return Contribution ? bool(battle::StepWithPersonalContribution(World, Commands, Options, Navigation,
            *Contribution, Profile)) : bool(battle::Step(World, Commands, Options, Navigation, Profile));
    };
    const battle::command::ScopedCommandAudit Scope(Audit, Mode);
    if (!Shadow)
        return Step();

    const auto Observer = Shadow->Observer();
    const battle::command::ScopedRegimentDecisionObserver RegimentScope(Observer);
    return Step();
}

void FRegimentCommandCapture::Flush(battle::Tick Tick)
{
    if (LastReportTick == Tick)
        return;
    if (battle::regiment_shadow::SaveReport(std::filesystem::path(*Output), Tick, Audit, Mode,
        Shadow ? &*Shadow : nullptr, bGroupApplySuppressed))
    {
        LastReportTick = Tick;
        UE_LOG(LogRegimentCommandCapture, Display, TEXT("Wrote command capture at tick %llu to %s"),
            static_cast<unsigned long long>(Tick), *Output);
    }
    else
        UE_LOG(LogRegimentCommandCapture, Warning, TEXT("Cannot write command capture %s"), *Output);
}

void FRegimentCommandCapture::Checkpoint(battle::Tick Tick, bool bTerminal, bool bMeasuring)
{
    constexpr battle::Tick Interval = 1200;
    if (bTerminal || (!bMeasuring && Tick >= LastReportTick.value_or(0) &&
        Tick - LastReportTick.value_or(0) >= Interval))
        Flush(Tick);
}
