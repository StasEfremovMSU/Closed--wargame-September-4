#pragma once

#include "RegimentCommandCapture.h"
THIRD_PARTY_INCLUDES_START
#include "battle/PersonalContribution.h"
#include "battle/command/CommandAudit.h"
THIRD_PARTY_INCLUDES_END

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

// One persistent thread keeps BattleCore's thread-local navigation caches warm.
// The session owns the navigation, policy and capture until Commit or destruction.
// Only the game thread calls Start, Ready and Commit. It never waits during Tick.
class FRegimentStepWorker final
{
    enum class EPhase { Idle, Running, Complete, Shutdown };
    std::atomic<EPhase> Phase{EPhase::Idle};
    battle::World Buffer;
    battle::SimulationOptions Options;
    const battle::NavigationService* Navigation = nullptr;
    FRegimentCommandCapture* Capture = nullptr;
    std::shared_ptr<battle::command::ExecutionObserver> TraceObserver;
    battle::PersonalContribution Contribution;
    bool bSucceeded = false;
    bool bMeasure = false;
    bool bTrackContribution = false;

    void Run()
    {
        for (;;)
        {
            const EPhase State = Phase.load();
            if (State == EPhase::Shutdown)
                return;
            if (State != EPhase::Running)
            {
                Phase.wait(State);
                continue;
            }

            const auto Begin = std::chrono::steady_clock::now();
            const battle::command::ScopedExecutionObserver Audit(TraceObserver.get());
            Profile = {};
            auto* StepProfile = bMeasure ? &Profile : nullptr;
            if (Capture)
                bSucceeded = Capture->Step(Buffer, Commands, Options, *Navigation, StepProfile,
                    bTrackContribution ? &Contribution : nullptr);
            else if (bTrackContribution)
                bSucceeded = bool(battle::StepWithPersonalContribution(Buffer, Commands, Options, *Navigation,
                    Contribution, StepProfile));
            else
                bSucceeded = bool(battle::Step(Buffer, Commands, Options, *Navigation, StepProfile));
            Milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - Begin).count();
            EPhase Expected = EPhase::Running;
            if (!Phase.compare_exchange_strong(Expected, EPhase::Complete))
                return; // Shutdown requested during Step.
        }
    }

public:
    std::vector<battle::CommandEnvelope> Commands;
    battle::StepProfile Profile{};
    double Milliseconds = 0.0;

    FRegimentStepWorker() : Thread([this] { Run(); }) {}
    ~FRegimentStepWorker()
    {
        Phase.store(EPhase::Shutdown);
        Phase.notify_one();
        Thread.join();
    }

    bool Busy() const { return Phase.load() != EPhase::Idle; }
    bool Ready() const { return Phase.load() == EPhase::Complete; }

    // Start publishes Commands before waking the thread. Step only reads this
    // batch, and the game thread clears it only after Commit.
    std::span<const battle::CommandEnvelope> InFlight() const
    {
        return Busy() ? std::span<const battle::CommandEnvelope>(Commands)
                      : std::span<const battle::CommandEnvelope>{};
    }

    battle::UnitId OfficerAfterStep(battle::UnitId Current) const
    {
        for (const auto& Packet : InFlight())
        {
            if (Packet.command.kind == battle::CommandKind::AcquireControl)
                Current = Packet.command.unit;
            else if (Packet.command.kind == battle::CommandKind::ReleaseControl)
                Current = {};
        }
        return Current;
    }

    void Start(const battle::World& World, std::vector<battle::CommandEnvelope>& Pending,
        battle::SimulationOptions Settings, const battle::NavigationService& Paths, bool bMeasureStep,
        FRegimentCommandCapture* CommandCapture = nullptr, bool bTrackPersonalContribution = false,
        std::shared_ptr<battle::command::ExecutionObserver> Observer = {})
    {
        Buffer = World; // Reuse the previous frame's allocations, no shared simulation storage.
        Commands.clear();
        Commands.swap(Pending);
        Options = Settings;
        Navigation = &Paths;
        Capture = CommandCapture;
        TraceObserver = std::move(Observer);
        bMeasure = bMeasureStep;
        bTrackContribution = bTrackPersonalContribution;
        Phase.store(EPhase::Running);
        Phase.notify_one();
    }

    static void Retarget(battle::CommandEnvelope& Packet, battle::Tick Tick)
    {
        if (Packet.tick >= Tick)
            return;
        const auto Delta = Tick - Packet.tick;
        Packet.tick = Tick;
        if (Packet.command.kind == battle::CommandKind::ExternalPoseSample)
            Packet.command.sample_tick = Tick;
        if (Packet.command.kind == battle::CommandKind::IssueOrder)
        {
            auto& Order = Packet.command.order;
            Order.created_tick += Delta;
            Order.delivery_tick += Delta;
            if (Order.expiry_tick)
                Order.expiry_tick += Delta;
        }
    }

    bool Commit(battle::World& World, battle::PersonalContribution* CompletedContribution = nullptr)
    {
        if (!Ready())
            return false;
        if (bSucceeded)
        {
            std::swap(World, Buffer);
            if (CompletedContribution && bTrackContribution)
                std::swap(*CompletedContribution, Contribution);
        }
        Phase.store(EPhase::Idle);
        return bSucceeded;
    }

private:
    std::thread Thread;
};
