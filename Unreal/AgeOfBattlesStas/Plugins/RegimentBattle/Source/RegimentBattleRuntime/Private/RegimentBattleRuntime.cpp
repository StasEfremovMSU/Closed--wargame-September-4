#include "Modules/ModuleManager.h"

#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "RegimentLocalVoice.h"
#include "Widgets/SWindow.h"

#if WITH_EDITOR
#include "RegimentMissionAuthoringTab.h"
#endif

namespace
{
bool AllowsBackgroundFrameLimit(const TCHAR* CommandLine)
{
    return !FParse::Param(CommandLine, TEXT("RenderOffscreen")) &&
        !FParse::Param(CommandLine, TEXT("RegimentPerfReport")) &&
        !FParse::Param(CommandLine, TEXT("RegimentBattleSmoke")) &&
        !FParse::Param(CommandLine, TEXT("RegimentMissionSmoke"));
}

class FBackgroundFrameLimit
{
public:
    void Update(IConsoleVariable& MaxFps, bool bBackground)
    {
        if (!bBackground)
        {
            if (bApplied)
            {
                MaxFps.Unset(ECVF_SetByTemp, Tag);
                bApplied = false;
            }
            return;
        }

        constexpr float BackgroundFps = 30.f;
        const float CurrentFps = MaxFps.GetFloat();
        if (!bApplied && (CurrentFps <= 0.f || CurrentFps > BackgroundFps) &&
            (MaxFps.GetFlags() & ECVF_SetByMask) <= ECVF_SetByTemp)
        {
            MaxFps.Set(BackgroundFps, ECVF_SetByTemp, Tag);
            bApplied = true;
        }
    }

private:
    const FName Tag = TEXT("RegimentBackgroundFrameLimit");
    bool bApplied = false;
};
}

class FRegimentBattleRuntimeModule : public FDefaultModuleImpl
{
    void StartupModule() override
    {
#if WITH_EDITOR
        RegimentMissionAuthoringTab::Register();
#endif
        if (IsRunningGame() && !GIsEditor && !IsRunningCommandlet() && !IsRunningDedicatedServer() &&
            FApp::CanEverRender() && !FApp::IsUnattended() && AllowsBackgroundFrameLimit(FCommandLine::Get()))
        {
            BackgroundLimitTick = FTSTicker::GetCoreTicker().AddTicker(
                FTickerDelegate::CreateRaw(this, &FRegimentBattleRuntimeModule::UpdateBackgroundFrameLimit));
        }
    }

    void ShutdownModule() override
    {
        RegimentVoiceOrders::Shutdown();
        if (BackgroundLimitTick.IsValid())
        {
            FTSTicker::RemoveTicker(BackgroundLimitTick);
            if (auto* MaxFps = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")))
                BackgroundLimit.Update(*MaxFps, false);
        }
#if WITH_EDITOR
        RegimentMissionAuthoringTab::Unregister();
#endif
    }

    bool UpdateBackgroundFrameLimit(float)
    {
        if (auto* MaxFps = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")))
        {
            const auto Window = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr;
            const bool bBackground = Window && FSlateApplication::IsInitialized() && !GIsAutomationTesting &&
                !FApp::IsBenchmarking() && !FApp::UseFixedTimeStep() && !GEngine->bUseFixedFrameRate &&
                (Window->IsWindowMinimized() || !FSlateApplication::Get().IsActive());
            BackgroundLimit.Update(*MaxFps, bBackground);
        }
        return true;
    }

    FTSTicker::FDelegateHandle BackgroundLimitTick;
    FBackgroundFrameLimit BackgroundLimit;
};

IMPLEMENT_MODULE(FRegimentBattleRuntimeModule, RegimentBattleRuntime)

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBackgroundFrameLimitTest, "RegimentBattle.Presentation.BackgroundFrameLimit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBackgroundFrameLimitTest::RunTest(const FString& Parameters)
{
    const TCHAR* TestCVarName = TEXT("RegimentBattle.Test.BackgroundMaxFPS");
    auto& Console = IConsoleManager::Get();
    IConsoleVariable* MaxFps = Console.RegisterConsoleVariable(TestCVarName, 0.f, TEXT("Test frame rate."));
    FBackgroundFrameLimit Limit;

    Limit.Update(*MaxFps, false);
    TestEqual(TEXT("An active game remains unlimited"), MaxFps->GetFloat(), 0.f);
    Limit.Update(*MaxFps, true);
    TestEqual(TEXT("An inactive game uses the temporary cap"), MaxFps->GetFloat(), 30.f);
    Limit.Update(*MaxFps, false);
    TestEqual(TEXT("Refocusing restores the unlimited setting"), MaxFps->GetFloat(), 0.f);
    MaxFps->Set(60.f, ECVF_SetByGameSetting);
    Limit.Update(*MaxFps, true);
    Limit.Update(*MaxFps, false);
    TestEqual(TEXT("Refocusing restores the underlying setting"), MaxFps->GetFloat(), 60.f);
    MaxFps->Set(20.f, ECVF_SetByGameSetting);
    Limit.Update(*MaxFps, true);
    TestEqual(TEXT("A lower user limit stays in effect"), MaxFps->GetFloat(), 20.f);
    Limit.Update(*MaxFps, false);
    TestEqual(TEXT("Refocusing retains the lower user limit"), MaxFps->GetFloat(), 20.f);
    Console.UnregisterConsoleObject(TestCVarName, false);

    TestTrue(TEXT("A normal game launch is eligible"), AllowsBackgroundFrameLimit(TEXT("-game")));
    TestFalse(TEXT("Offscreen capture is excluded"), AllowsBackgroundFrameLimit(TEXT("-RenderOffscreen")));
    TestFalse(TEXT("The performance report is excluded"), AllowsBackgroundFrameLimit(TEXT("-RegimentPerfReport")));
    return !HasAnyErrors();
}
#endif
