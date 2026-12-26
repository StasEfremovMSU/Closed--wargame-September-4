#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RegimentGroupPolicy.h"
#include "RegimentMergon.h"
#include "RegimentMissionProgress.h"
#include "RegimentMissionScenario.h"

THIRD_PARTY_INCLUDES_START
#include "BattleTrace.h"
#include "ReplayIo.h"
#include "battle/Formation.h"
#include "battle/Magic.h"
#include "battle/Simulation.h"
#include "battle/Terrain.h"
#include <functional>
#include <map>
#include <sstream>
#include <tuple>
THIRD_PARTY_INCLUDES_END

namespace
{
using namespace battle;

struct FCommandValidationCase
{
    const TCHAR* Name;
    FGuid Id;
    bool bExtended = false;
};

const FCommandValidationCase CommandValidationCases[] =
{
    {TEXT("Waterloo"), FGuid(0x7E801C0A, 0x1E9941BD, 0x983E0DFE, 0x4DC07B33)},
    {TEXT("Daykan"), MissionDaykanId},
    {TEXT("GoldenLion"), FGuid(0x18627BCD, 0x68974E3C, 0xA25685F0, 0x263244F1)},
    {TEXT("HastingsDefense"), FGuid(0xB1CED0D3, 0xC76848B1, 0xB8AAEEA9, 0x1E6E501A), true},
    {TEXT("CopperRoadCrossing"), MissionLargeCopperRoadBridgeId, true},
    {TEXT("Palaepaphos"), MissionPalaepaphosId},
    {TEXT("MagicalEncounter"), MissionFirstEncounterId, true},
    {TEXT("Gaugamela"), FGuid(0x7A83238C, 0xB3734E18, 0x96F84565, 0xA8C2ACD1), true},
};

constexpr uint64 CommandValidationSeed = 42;
constexpr int32 DefaultCommandValidationTicks = 32;
constexpr int32 RepeatCommandValidationTicks = 12;

struct FCommandValidationRun
{
    std::vector<std::pair<UnitId, Pose>> DeployedUnits;
    std::vector<std::tuple<RegimentId, int32_t, Pose, size_t>> DeployedRegiments;
    std::vector<uint64> OpeningHashes;
};

bool RunCommandValidation(FAutomationTestBase& Test, const FCommandValidationCase& Entry,
    const FMissionPreset& Preset, Scenario ScenarioSpec, int32 TickBudget, bool bTactical,
    bool bCheckCheckpoint, bool bRepeat, const FString& Output, FCommandValidationRun& Run);
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRegimentCommandScenarioTest, "RegimentBattle.CommandValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FRegimentCommandScenarioTest::GetTests(TArray<FString>& OutNames, TArray<FString>& OutCommands) const
{
    const bool bExtended = FParse::Param(FCommandLine::Get(), TEXT("RegimentCommandValidationExtended"));
    for (const auto& Entry : CommandValidationCases)
    {
        if (!Entry.bExtended || bExtended)
        {
            OutNames.Add(Entry.Name);
            OutCommands.Add(Entry.Name);
        }
    }
}

bool FRegimentCommandScenarioTest::RunTest(const FString& Parameters)
{
    const auto Entry = std::ranges::find_if(CommandValidationCases,
        [&](const auto& Item) { return Parameters == Item.Name; });
    if (!TestTrue(TEXT("Validation case exists"), Entry != std::end(CommandValidationCases)))
        return false;

    int32 TickBudget = DefaultCommandValidationTicks;
    FParse::Value(FCommandLine::Get(), TEXT("RegimentCommandValidationTicks="), TickBudget);
    if (!TestTrue(TEXT("Tick budget is between 2 and 20000"), TickBudget >= 2 && TickBudget <= 20000))
        return false;
    FString Output;
    FParse::Value(FCommandLine::Get(), TEXT("RegimentCommandValidationOutput="), Output, false);

    FMissionPreset Preset;
    if (!TestTrue(TEXT("The stock mission opens in battle with its authored command setup"),
        RegimentMissionPresets::LoadBuiltIn(Entry->Id, Preset) && Preset.StartsInBattle() && Preset.bRegimentTactics))
        return false;
    const auto ScenarioSpec = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    if (!TestTrue(TEXT("The authored battle has a command hierarchy and live roster"),
        ScenarioSpec.command_setup.has_value() && !ScenarioSpec.regiments.empty() && !ScenarioSpec.units.empty()))
        return false;
    if (Parameters == TEXT("Daykan"))
        TestTrue(TEXT("Full-scale Eastern Daykan deploys over 10000 figures and a fortress"),
            Preset.Terrain == MarchTerrain::EasternDaykan && ScenarioSpec.units.size() >= 10000 && ScenarioSpec.fortress.has_value());
    else if (Parameters == TEXT("GoldenLion"))
        TestTrue(TEXT("Golden Lion fields the royal army and Decker's Legion by the Umbrelstadt crossing"),
            Preset.Terrain == MarchTerrain::OpenField && Preset.Objective.Goal == EMissionGoal::Eliminate &&
            Preset.Era.Id == MagicalMedievalEraId && Preset.Era.BlueFaction == TEXT("humans") &&
            Preset.Era.OrangeFaction == TEXT("undead") && RegimentMergon::FindFortress(Preset.Id) &&
            ScenarioSpec.rules.automatic_magic &&
            std::ranges::any_of(ScenarioSpec.obstacles, [](const auto& Area) { return Area.feature == TerrainFeature::Bridge; }) &&
            std::ranges::any_of(ScenarioSpec.officers, [](const auto& Officer) { return Officer.magic_school == MagicSchool::Grave; }));
    else if (Parameters == TEXT("Palaepaphos"))
        TestTrue(TEXT("Palaepaphos deploys the Cypriot garrison against the Persian siege"),
            Preset.Terrain == MarchTerrain::Palaepaphos && Preset.Era.BlueFaction == TEXT("greece") &&
            Preset.Era.OrangeFaction == TEXT("persia") && ScenarioSpec.fortress &&
            ScenarioSpec.fortress->defending_team == 0 &&
            std::ranges::any_of(ScenarioSpec.siege_segments,
                [](const auto& Segment) { return Segment.kind == SiegeSegmentKind::Gate; }));
    else if (Parameters == TEXT("Waterloo"))
        TestTrue(TEXT("Waterloo uses line infantry on its authored terrain"),
            Preset.Terrain == MarchTerrain::Waterloo && ScenarioSpec.rules.linear_infantry);

    FCommandValidationRun Legacy;
    FCommandValidationRun Tactical;
    const bool bRoundTrip = Parameters == TEXT("GoldenLion");
    if (!RunCommandValidation(*this, *Entry, Preset, ScenarioSpec, TickBudget, false, bRoundTrip, false, Output, Legacy) ||
        !RunCommandValidation(*this, *Entry, Preset, ScenarioSpec, TickBudget, true, bRoundTrip, false, Output, Tactical))
        return false;
    TestTrue(TEXT("Both rulesets start with the same deployed forces and poses"),
        Tactical.DeployedUnits == Legacy.DeployedUnits && Tactical.DeployedRegiments == Legacy.DeployedRegiments);
    if (bRoundTrip)
    {
        for (const bool bTactical : {false, true})
        {
            FCommandValidationRun Repeat;
            if (!RunCommandValidation(*this, *Entry, Preset, ScenarioSpec,
                FMath::Min(TickBudget, RepeatCommandValidationTicks), bTactical, false, true, {}, Repeat))
                return false;
            const auto& Original = bTactical ? Tactical : Legacy;
            TestTrue(bTactical ? TEXT("Tactical opening repeats every hash at the same seed")
                               : TEXT("Legacy opening repeats every hash at the same seed"),
                !Repeat.OpeningHashes.empty() && Repeat.OpeningHashes == Original.OpeningHashes);
        }
    }
    return !HasAnyErrors();
}

namespace
{
constexpr Tick StallWindowTicks = 20;
constexpr double MotionEpsilonM = 0.001;

struct FCommandRegimentMetrics
{
    Pose PreviousPose;
    size_t PreviousWaypoint = 0;
    OrderId PreviousOrder;
    Tick MotionlessIntentTicks = 0;
    Tick LastAttack = 0;
    uint64 Moving = 0, Idle = 0, Pursuing = 0, Stalled = 0, Engaged = 0, Waypoints = 0, WithoutRoute = 0;
    double TravelM = 0.;
    std::map<std::string, uint64> Reasons;
    std::string LastReason;
};

struct FCommandBattleMetrics
{
    std::map<RegimentId, FCommandRegimentMetrics> Regiments;
    uint64 Launches = 0, Hits = 0, Deaths = 0, Spells = 0, Breaches = 0, ClimbPeak = 0;
    uint64 MeleeLaunches = 0, ProjectileLaunches = 0, FlankOrRearLaunches = 0;
    Tick FirstAttack = 0;
    std::vector<double> StepMs;
    Tick PeakTick = 0;
    StepProfile PeakProfile;
    double PeakMs = 0.;
    command::CommandAudit Audit;

    explicit FCommandBattleMetrics(const World& World)
    {
        for (const auto& Regiment : World.regiments)
        {
            auto& Metrics = Regiments[Regiment.id];
            Metrics.PreviousPose = Regiment.pose;
            Metrics.PreviousWaypoint = Regiment.waypoint;
            Metrics.PreviousOrder = Regiment.order ? Regiment.order->id : OrderId{};
        }
    }

    void Record(const World& World)
    {
        ClimbPeak = FMath::Max(ClimbPeak, uint64(World.fortress_climbs.size()));
        for (const auto& Event : World.events)
        {
            switch (Event.kind)
            {
            case EventKind::AttackLaunched:
            {
                ++Launches;
                if (Event.projectile)
                    ++ProjectileLaunches;
                else
                    ++MeleeLaunches;
                FlankOrRearLaunches += Event.aspect != AttackAspect::Front;
                if (FirstAttack == 0)
                    FirstAttack = World.tick;
                RegimentId Id = Event.regiment;
                if (const auto* Unit = FindUnit(World, Event.source); !Id && Unit)
                    Id = Unit->regiment;
                if (const auto Found = Regiments.find(Id); Found != Regiments.end())
                    Found->second.LastAttack = World.tick;
                break;
            }
            case EventKind::Hit: ++Hits; break;
            case EventKind::Died: ++Deaths; break;
            case EventKind::SpellResolved: ++Spells; break;
            case EventKind::SiegeBreached: ++Breaches; break;
            case EventKind::DecisionTrace:
            case EventKind::CommandRejected:
            case EventKind::OrderChanged:
                if (const auto Found = Regiments.find(Event.regiment);
                    Found != Regiments.end() && !Event.reason.empty())
                {
                    ++Found->second.Reasons[Event.reason];
                    Found->second.LastReason = Event.reason;
                }
                break;
            default: break;
            }
        }

        for (const auto& Regiment : World.regiments)
        {
            auto [Found, bNew] = Regiments.try_emplace(Regiment.id);
            auto& Metrics = Found->second;
            const auto* Order = Regiment.order && Regiment.order->status == OrderStatus::Active ? &*Regiment.order : nullptr;
            const auto OrderIdNow = Order ? Order->id : OrderId{};
            const bool bSameOrder = OrderIdNow == Metrics.PreviousOrder;
            const double Meters = bNew ? 0. : Distance(Regiment.pose.position, Metrics.PreviousPose.position);
            const bool bMoving = Meters >= MotionEpsilonM;
            const bool bWaypointAdvanced = !bNew && bSameOrder && Regiment.waypoint > Metrics.PreviousWaypoint;
            Metrics.PreviousPose = Regiment.pose;
            Metrics.PreviousWaypoint = Regiment.waypoint;
            Metrics.PreviousOrder = OrderIdNow;
            if (Regiment.units.empty() || IsDeploying(World, Regiment))
            {
                Metrics.MotionlessIntentTicks = 0;
                continue;
            }

            const bool bCombat = Regiment.melee_engaged ||
                (Metrics.LastAttack > 0 && World.tick - Metrics.LastAttack < StallWindowTicks);
            const bool bHasRoute = Regiment.waypoint < Regiment.route.size();
            const bool bPursuing = !bCombat && !Regiment.fortress_transit &&
                (Regiment.panic || Regiment.retreat_waypoint || (Order && !IsHolding(Order->type) &&
                    (IsAttacking(Order->type) || Order->type == OrderType::MoveTo || IsWithdrawing(Order->type))) || (!Order && bHasRoute));
            Metrics.Moving += bMoving;
            Metrics.Engaged += bCombat;
            Metrics.Idle += !bMoving && !bPursuing && !bCombat && !Order && !Regiment.fortress_transit;
            Metrics.Pursuing += bPursuing;
            Metrics.WithoutRoute += bPursuing && !bHasRoute;
            Metrics.TravelM += Meters;
            Metrics.Waypoints += bWaypointAdvanced;
            if (!bPursuing || bMoving || bWaypointAdvanced || !bSameOrder)
                Metrics.MotionlessIntentTicks = 0;
            else if (++Metrics.MotionlessIntentTicks >= StallWindowTicks)
                ++Metrics.Stalled;
        }
    }

    void Report(FAutomationTestBase& Test, const FString& Label, const World& World)
    {
        uint64 Moving = 0, Idle = 0, Pursuing = 0, Stalled = 0, Engaged = 0, Waypoints = 0, WithoutRoute = 0;
        double TravelM = 0.;
        for (const auto& [Id, Metrics] : Regiments)
        {
            Moving += Metrics.Moving;
            Idle += Metrics.Idle;
            Pursuing += Metrics.Pursuing;
            Stalled += Metrics.Stalled;
            Engaged += Metrics.Engaged;
            Waypoints += Metrics.Waypoints;
            WithoutRoute += Metrics.WithoutRoute;
            TravelM += Metrics.TravelM;
            if (Metrics.Reasons.empty() && Metrics.Pursuing == 0 && Metrics.Idle == 0)
                continue;

            FString Reasons;
            std::vector<std::pair<std::string, uint64>> Top(Metrics.Reasons.begin(), Metrics.Reasons.end());
            std::ranges::stable_sort(Top, std::greater<>{}, &std::pair<std::string, uint64>::second);
            for (size_t Index = 0; Index < FMath::Min(size_t(3), Top.size()); ++Index)
                Reasons += FString::Printf(TEXT(" [%s:%llu]"), UTF8_TO_TCHAR(Top[Index].first.c_str()), Top[Index].second);
            Test.AddInfo(FString::Printf(
                TEXT("%s regiment=%llu meters=%.2f moving=%llu idle=%llu engaged=%llu progress=%llu ")
                TEXT("stalled=%llu/%llu withoutRoute=%llu lastReason=\"%s\" top=%s"),
                *Label, Id.value, Metrics.TravelM, Metrics.Moving, Metrics.Idle, Metrics.Engaged, Metrics.Waypoints,
                Metrics.Stalled, Metrics.Pursuing, Metrics.WithoutRoute, UTF8_TO_TCHAR(Metrics.LastReason.c_str()), *Reasons));
        }

        double TotalMs = 0.;
        for (double Ms : StepMs)
            TotalMs += Ms;
        std::ranges::sort(StepMs);
        const auto Percentile = [&](double Percent)
        {
            return StepMs.at(size_t(std::ceil(Percent * double(StepMs.size()))) - 1);
        };
        const auto& Group = Audit.For(command::Level::Group);
        const auto& Regiment = Audit.For(command::Level::Regiment);
        Test.AddInfo(FString::Printf(
            TEXT("%s seed=%llu tick=%llu hash=%llu figures=%llu regiments=%llu outcome=%d winner=%d ")
            TEXT("meterTravel=%.2f movementRegimentTicks=%llu idleRegimentTicks=%llu engagedRegimentTicks=%llu ")
            TEXT("waypointAdvances=%llu stallPct=%.2f stalledRegimentTicks=%llu intentRegimentTicks=%llu ")
            TEXT("withoutRouteRegimentTicks=%llu attacks=%llu melee=%llu projectile=%llu flankOrRear=%llu hits=%llu ")
            TEXT("deaths=%llu spells=%llu breaches=%llu peakClimbers=%llu firstAttackTick=%llu ")
            TEXT("groupIssued=%llu groupReceived=%llu groupBlocked=%llu regimentReceived=%llu ")
            TEXT("stepMeanMs=%.3f stepP95Ms=%.3f stepP99Ms=%.3f stepMaxMs=%.3f stepMaxTick=%llu ")
            TEXT("stepMaxOrdersMs=%.3f stepMaxMovementMs=%.3f stepMaxTargetingMs=%.3f stepMaxCommitMs=%.3f"),
            *Label, World.seed, World.tick, StateHash(World), uint64(World.units.size()), uint64(World.regiments.size()),
            int32(World.outcome), World.winner_team, TravelM, Moving, Idle, Engaged, Waypoints,
            Pursuing ? 100. * double(Stalled) / double(Pursuing) : 0., Stalled, Pursuing, WithoutRoute,
            Launches, MeleeLaunches, ProjectileLaunches, FlankOrRearLaunches, Hits, Deaths, Spells, Breaches, ClimbPeak,
            FirstAttack, Group.issued, Group.received, Group.blocked, Regiment.received,
            TotalMs / double(StepMs.size()), Percentile(.95), Percentile(.99), PeakMs, PeakTick,
            PeakProfile.orders_ms, PeakProfile.movement_ms, PeakProfile.targeting_ms, PeakProfile.commit_ms));
    }
};

template <typename T>
bool CheckCommandValidationResult(FAutomationTestBase& Test, const FString& Operation, const Result<T>& Result)
{
    if (Result)
        return true;
    Test.AddError(Operation);
    for (const auto& Diagnostic : Result.diagnostics)
        Test.AddError(UTF8_TO_TCHAR(Diagnostic.message.c_str()));
    return false;
}

std::optional<command::GroupPolicy> LoadCommandValidationPolicy(const FMissionPreset& Preset, std::string& Weights)
{
    const FString Directory = FPaths::ProjectContentDir() / TEXT("Battle/GroupPolicies");
    const bool bPromoted = FPaths::FileExists(Directory / TEXT("FirearmsV3.bmlp"));
    for (const bool bTryPromoted : {bPromoted, false})
    {
        const TCHAR* Filename = RegimentGroupPolicy::WeightsForEra(Preset.Era.Id, false, bTryPromoted);
        FString Contents;
        if (Filename && FFileHelper::LoadFileToString(Contents, *(Directory / Filename)))
        {
            std::string Text(TCHAR_TO_UTF8(*Contents));
            std::istringstream Input(Text);
            auto Policy = command::LoadGroupPolicy(Input);
            if (Policy && Policy->FeatureSchema() == command::GroupPolicyCommitmentFeatureSchema)
            {
                Weights = std::move(Text);
                return Policy;
            }
        }
        if (!bTryPromoted)
            break;
    }
    return std::nullopt;
}

uint64 PendingCommandTasks(const World& World)
{
    if (!World.command_state)
        return 0;
    return uint64(std::ranges::count_if(World.command_state->communications.messages, [](const auto& Message)
    {
        return std::holds_alternative<command::CommandTask>(Message.payload) &&
            (Message.status == command::DeliveryStatus::Queued || Message.status == command::DeliveryStatus::InTransit);
    }));
}

void UpdateCommandValidationMission(FRegimentMissionProgress& Mission, World& World)
{
    const auto Before = World.outcome;
    Mission.Update(World);
    if (Before == BattleOutcome::Running && World.outcome != BattleOutcome::Running)
        ExpireTimeReturns(World);
}

bool RunCommandValidation(FAutomationTestBase& Test, const FCommandValidationCase& Entry,
    const FMissionPreset& Preset, Scenario ScenarioSpec, int32 TickBudget, bool bTactical,
    bool bCheckCheckpoint, bool bRepeat, const FString& Output, FCommandValidationRun& Run)
{
    const FString Label = FString::Printf(TEXT("commandValidation scenario=%s mode=%s"),
        Entry.Name, bTactical ? TEXT("tactical") : TEXT("legacy"));
    ScenarioSpec.rules.tactical_command = bTactical;
    auto Created = CreateWorld(std::move(ScenarioSpec), CommandValidationSeed);
    if (!CheckCommandValidationResult(Test, Label + TEXT(" failed world creation"), Created))
        return false;
    auto& World = Created.value;
    World.paced_playback = true;
    FRegimentMissionProgress Mission(Preset, World);
    if (!Test.TestTrue(Label + TEXT(" has active command and the selected ruleset"),
        World.command_state.has_value() && World.scenario.rules.tactical_command == bTactical))
        return false;

    for (const auto& Unit : World.units)
        if (Unit.alive)
            Run.DeployedUnits.emplace_back(Unit.id, Unit.pose);
    for (const auto& Regiment : World.regiments)
        Run.DeployedRegiments.emplace_back(Regiment.id, Regiment.team, Regiment.pose, Regiment.units.size());
    auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    std::string Weights;
    const auto Policy = LoadCommandValidationPolicy(Preset, Weights);
    const auto Options = RegimentGroupPolicy::SimulationOptions(Policy ? &*Policy : nullptr);
    if (Preset.Era.Id == TEXT("napoleonic") && !Test.TestTrue(Label + TEXT(" loaded the stock group policy"), Policy.has_value()))
        return false;

    FCommandBattleMetrics Metrics(World);
    std::optional<battle::World> Resumed;
    std::optional<FRegimentMissionProgress> ResumedMission;
    Tick CheckpointEnd = 0;
    io::BattleTraceWriter Trace;
    FString TraceDirectory;
    std::filesystem::path TracePath;
    bool bTracePending = !Output.IsEmpty();
    bool bRecording = false;
    std::vector<RegimentId> WaitingRegiments;
    if (bTracePending)
    {
        for (const auto& Regiment : World.regiments)
            if (Mission.AwaitsReinforcement(Regiment.id))
                WaitingRegiments.push_back(Regiment.id);
        if (!WaitingRegiments.empty())
            Test.AddInfo(FString::Printf(TEXT("%s trace waits for %llu host-scheduled reinforcement regiments"),
                *Label, uint64(WaitingRegiments.size())));
    }
    uint64 RecordedNextOrder = World.next_order_id;
    std::vector<Order> HostOrders;
    const auto CollectHostOrders = [&]
    {
        HostOrders.clear();
        for (const auto& Order : World.pending_orders)
            if (Order.id.value >= RecordedNextOrder)
                HostOrders.push_back(Order);
    };
    const auto FinishTrace = [&]
    {
        bRecording = false;
        CollectHostOrders();
        if (!CheckCommandValidationResult(Test, Label + TEXT(" could not finish trace"), Trace.Finish(World, HostOrders)))
            return false;
        const auto Replayed = io::ReplayBattleTrace(TracePath);
        if (!CheckCommandValidationResult(Test, Label + TEXT(" could not replay trace"), Replayed))
            return false;
        Test.AddInfo(FString::Printf(TEXT("%s traceTick=%llu traceHash=%llu traceStallSamples=%llu path=\"%s\""),
            *Label, Replayed.value.tick, Replayed.value.hash, uint64(Replayed.value.stall_samples), *TraceDirectory));
        return Test.TestTrue(Label + TEXT(" trace replay matches its complete ending"),
            Replayed.value.complete && Replayed.value.tick == World.tick && Replayed.value.hash == StateHash(World));
    };

    const auto OpenTrace = [&]
    {
        // The campaign owns deferred figures, command nodes and their arrival times outside BattleCore.
        std::erase_if(WaitingRegiments, [&](RegimentId Id) { return !Mission.AwaitsReinforcement(Id); });
        if (!WaitingRegiments.empty())
            return true;

        bTracePending = false;
        bRecording = true;
        RecordedNextOrder = World.next_order_id;
        const auto Subdirectory = FString::Printf(TEXT("%s-%s-%s"), Entry.Name, bTactical ? TEXT("tactical") : TEXT("legacy"),
            *FGuid::NewGuid().ToString(EGuidFormats::Digits));
        TraceDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(Output, Subdirectory));
        TracePath = std::filesystem::path(*TraceDirectory);
        io::BattleTraceConfig Config{Navigation.Geometry(), Weights, Options.group_order_commitment};
        FString RegimentList;
        if (FParse::Value(FCommandLine::Get(), TEXT("RegimentCommandValidationRegiments="), RegimentList, false))
        {
            TArray<FString> Tokens;
            RegimentList.ParseIntoArray(Tokens, TEXT(","), true);
            for (const auto& Token : Tokens)
            {
                uint64 Id = 0;
                if (!Test.TestTrue(TEXT("Detailed trace regiment IDs are positive integers"),
                    LexTryParseString(Id, *Token) && Id != 0))
                    return false;
                if (FindRegiment(World, RegimentId{Id}))
                    Config.detailed_regiments.push_back({Id});
            }
        }
        return CheckCommandValidationResult(Test, Label + TEXT(" could not open trace"), Trace.Begin(TracePath, World, Config));
    };

    while (World.tick < Tick(TickBudget) && World.outcome == BattleOutcome::Running)
    {
        if (bTracePending && !OpenTrace())
            return false;
        if (bRecording)
            CollectHostOrders();

        const size_t ObstacleCount = World.scenario.obstacles.size();
        StepProfile Profile;
        const double Start = FPlatformTime::Seconds();
        Result<TickResult> Advanced;
        {
            const command::ScopedCommandAudit AuditScope(Metrics.Audit);
            const auto Observer = bRecording ? Trace.Observer() : nullptr;
            const command::ScopedExecutionObserver AuditObserver(Observer.get());
            Advanced = Step(World, {}, Options, Navigation, &Profile);
        }
        const double Ms = (FPlatformTime::Seconds() - Start) * 1000.;
        if (!CheckCommandValidationResult(Test, Label + TEXT(" could not step"), Advanced))
            return false;
        Metrics.StepMs.push_back(Ms);
        if (Ms > Metrics.PeakMs)
        {
            Metrics.PeakMs = Ms;
            Metrics.PeakTick = World.tick;
            Metrics.PeakProfile = Profile;
        }

        const io::BattleTraceOutcome StepOutcome{World.outcome, World.winner_team};
        const bool bRebuildNavigation = ObstacleCount != World.scenario.obstacles.size() ||
            std::ranges::any_of(World.events, [&](const auto& Event)
            {
                if (Event.kind == EventKind::SiegeBreached || Event.kind == EventKind::SiegeGateOpened)
                    return true;
                if (Event.kind != EventKind::SpellResolved || !Event.hit)
                    return false;
                const auto Cast = std::ranges::find(World.magic_casts, Event.source, &MagicCastState::caster);
                return Cast != World.magic_casts.end() &&
                    (Cast->spell == SpellKind::BookNatureForest || Cast->spell == SpellKind::BookAurochsStoneSquall);
            });
        RecordedNextOrder = World.next_order_id;
        UpdateCommandValidationMission(Mission, World);
        Metrics.Record(World);
        if (bRecording)
        {
            std::optional<io::BattleTraceOutcome> MissionResult;
            if (StepOutcome.outcome != World.outcome || StepOutcome.winner != World.winner_team)
                MissionResult = io::BattleTraceOutcome{World.outcome, World.winner_team};
            if (!CheckCommandValidationResult(Test, Label + TEXT(" could not record step"),
                Trace.Record({}, World, HostOrders, MissionResult)))
                return false;
        }

        if (FCString::Strcmp(Entry.Name, TEXT("GoldenLion")) == 0 && World.tick <= RepeatCommandValidationTicks)
            Run.OpeningHashes.push_back(StateHash(World));

        if (Resumed)
        {
            if (!CheckCommandValidationResult(Test, Label + TEXT(" could not step restored world"),
                Step(*Resumed, {}, Options, Navigation)))
                return false;
            UpdateCommandValidationMission(*ResumedMission, *Resumed);
            if (!Test.TestEqual(Label + FString::Printf(TEXT(" resume hash at tick %llu"), World.tick),
                StateHash(*Resumed), StateHash(World)))
                return false;
            if (World.tick >= CheckpointEnd || World.outcome != BattleOutcome::Running)
            {
                Resumed.reset();
                ResumedMission.reset();
            }
        }
        if (bCheckCheckpoint && CheckpointEnd == 0 && World.outcome == BattleOutcome::Running &&
            (World.tick == Tick(TickBudget / 2) ||
                (World.tick >= Tick(TickBudget / 3) && PendingCommandTasks(World) != 0)))
        {
            const auto Saved = Capture(World);
            if (!Test.TestEqual(Label + TEXT(" snapshot schema records selected rules"), Saved.schema_version, bTactical ? 4u : 3u))
                return false;
            const FString Path = FPaths::CreateTempFilename(*(FPaths::ProjectSavedDir() / TEXT("Automation")),
                TEXT("RegimentCommandValidation-"), TEXT(".json"));
            const std::filesystem::path SnapshotPath(*Path);
            const auto Written = io::SaveSnapshot(SnapshotPath, Saved);
            const auto Loaded = Written ? io::LoadSnapshot(SnapshotPath) : Result<Snapshot>{Written.status, {}, Written.diagnostics};
            IFileManager::Get().Delete(*Path, false, true, true);
            if (!CheckCommandValidationResult(Test, Label + TEXT(" could not write and read checkpoint"), Loaded))
                return false;
            auto Restored = Restore(Loaded.value);
            if (!CheckCommandValidationResult(Test, Label + TEXT(" could not restore checkpoint"), Restored))
                return false;
            // Pacing is a host session setting and the disk snapshot omits it.
            Restored.value.paced_playback = World.paced_playback;
            if (!Test.TestEqual(Label + TEXT(" loaded checkpoint hash"), StateHash(Restored.value), StateHash(World)))
                return false;
            Resumed.emplace(std::move(Restored.value));
            ResumedMission.emplace(Mission);
            CheckpointEnd = World.tick + 8;
            Test.AddInfo(FString::Printf(TEXT("%s snapshotTick=%llu pendingCommandTasks=%llu climbing=%llu"),
                *Label, World.tick, PendingCommandTasks(World), uint64(World.fortress_climbs.size())));
        }
        if (bRebuildNavigation)
        {
            // Trace replay uses the grid baked from the initial obstacles.
            if (bRecording)
            {
                Test.AddInfo(Label + TEXT(" trace ends at the first navigation rebuild"));
                if (!FinishTrace())
                    return false;
            }
            Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        }
    }

    if (bTracePending)
        Test.AddInfo(Label + TEXT(" no trace in this interval because campaign reinforcements are still parked"));
    if (bRecording && !FinishTrace())
        return false;
    if (!Test.TestTrue(Label + TEXT(" sampled real simulation steps"), World.tick > 0 && Metrics.StepMs.size() == World.tick &&
            (World.tick == Tick(TickBudget) || World.outcome != BattleOutcome::Running)))
        return false;
    if (bCheckCheckpoint && !Test.TestTrue(Label + TEXT(" continued beyond the persisted checkpoint"),
        CheckpointEnd != 0 && World.tick > CheckpointEnd - 8))
        return false;
    if (!bRepeat)
        Metrics.Report(Test, Label, World);
    return true;
}
}

#endif
