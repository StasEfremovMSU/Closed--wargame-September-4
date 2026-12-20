#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Map.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "RegimentMissionProgress.h"
#include "RegimentMissionScenario.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/Simulation.h"
THIRD_PARTY_INCLUDES_END

DEFINE_LOG_CATEGORY_STATIC(LogDaykanProgression, Log, All);

namespace
{
class FDaykanPathTrace final : public battle::NavigationService
{
public:
    FDaykanPathTrace(const battle::NavigationService& InNavigation, const battle::Tick& InTick)
        : Navigation(InNavigation), Tick(InTick)
    {
    }

    battle::PathResult FindPath(const battle::PathRequest& Request) const override
    {
        const double Started = FPlatformTime::Seconds();
        auto Result = Navigation.FindPath(Request);
        const double Milliseconds = (FPlatformTime::Seconds() - Started) * 1000.;
        if (Milliseconds > 50. && ++SlowProbes <= 32)
        {
            const auto& From = Request.start.position;
            const auto& To = Request.goal;
            UE_LOG(LogDaykanProgression, Display,
                TEXT("Daykan slow path step=%llu ms=%.1f from=(%.1f,%.1f) to=(%.1f,%.1f) footprint=%.1fx%.1f ")
                TEXT("occupied=%llu status=%d waypoints=%llu"),
                Tick + 1, Milliseconds, From.x, From.y, To.x, To.y, Request.footprint.width_m, Request.footprint.depth_m,
                uint64(Request.occupied.size()), int32(Result.status), uint64(Result.waypoints.size()));
        }
        return Result;
    }

private:
    const battle::NavigationService& Navigation;
    const battle::Tick& Tick;
    mutable int32 SlowProbes = 0;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDaykanProgressionTest, "RegimentBattle.Mission.DaykanProgression",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDaykanProgressionTest::RunTest(const FString&)
{
    using namespace battle;
    const bool bVerifyBreach = FParse::Param(FCommandLine::Get(), TEXT("DaykanVerifyBreach"));
    int32 TickBudget = 0;
    if (!FParse::Value(FCommandLine::Get(), TEXT("DaykanProgressTicks="), TickBudget) || TickBudget <= 0)
    {
        if (bVerifyBreach)
        {
            AddError(TEXT("-DaykanVerifyBreach requires a positive -DaykanProgressTicks tick budget."));
            return false;
        }
        AddInfo(TEXT("Set -DaykanProgressTicks=<positive tick budget> to run the authored siege benchmark."));
        return true;
    }
    const bool bTraceRams = FParse::Param(FCommandLine::Get(), TEXT("DaykanRamTrace"));
    const bool bTraceInfantry = FParse::Param(FCommandLine::Get(), TEXT("DaykanInfantryTrace"));
    const bool bTraceBatteries = FParse::Param(FCommandLine::Get(), TEXT("DaykanBatteryTrace"));

    FMissionPreset Preset;
    if (!TestTrue(TEXT("Eastern Daykan loads at its default authored scale"),
        RegimentMissionPresets::LoadBuiltIn(MissionDaykanId, Preset) &&
        Preset.Terrain == MarchTerrain::EasternDaykan && Preset.StartsInBattle()))
        return false;
    auto Created = CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
    if (!Created)
    {
        for (const auto& Diagnostic : Created.diagnostics)
            AddError(UTF8_TO_TCHAR(Diagnostic.message.c_str()));
        return false;
    }

    auto& World = Created.value;
    World.paced_playback = true;
    if (!TestTrue(TEXT("The complete siege deploys under tactical command"),
        World.scenario.fortress && World.command_state && World.units.size() >= 10000))
        return false;
    const auto& Fort = *World.scenario.fortress;
    const auto OuterGate = FortressOuterGateSegment(World);
    const auto InnerGate = FortressGateSegment(World);
    if (!TestTrue(TEXT("Both Daykan gates are intact at deployment"),
        OuterGate && InnerGate && SiegeSegmentIntact(World, OuterGate) && SiegeSegmentIntact(World, InnerGate)))
        return false;

    FRegimentMissionProgress Mission(Preset, World);
    auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    const FDaykanPathTrace PathTrace(Navigation, World.tick);
    const bool bTracePaths = FParse::Param(FCommandLine::Get(), TEXT("DaykanPathTrace"));
    const NavigationService& StepNavigation = bTracePaths ? static_cast<const NavigationService&>(PathTrace) : Navigation;
    const auto RegimentStateText = [&](RegimentId Id, Vec3 ReferencePoint)
    {
        const auto* Regiment = FindRegiment(World, Id);
        if (!Regiment)
            return FString();
        const auto Point = Regiment->pose.position;
        const auto* Order = Regiment->order ? &*Regiment->order : nullptr;
        int32 EquipmentSlot = INDEX_NONE;
        for (size_t Index = 0; Index < World.siege_equipment.size(); ++Index)
            if (World.siege_equipment[Index].crew_regiment == Id &&
                World.siege_equipment[Index].phase != SiegeEquipmentPhase::Emplaced)
                EquipmentSlot = int32(Index + 1);
        const auto Tower = std::ranges::find(World.siege_towers, Id, &SiegeTowerState::regiment);
        return FString::Printf(TEXT(" regiment=%llu pos=(%.1f,%.1f) gap=%.1f strength=%llu flags[P/M/D]=%d/%d/%d equip=%d tower=%d ")
            TEXT("order[id/type/status/priority]=%llu/%d/%d/%d goal=(%.1f,%.1f) waypoint=%llu/%llu"),
            Id.value, Point.x, Point.y, std::hypot(Point.x - ReferencePoint.x, Point.y - ReferencePoint.y),
            uint64(Regiment->units.size()), int32(Regiment->panic), int32(Regiment->melee_engaged), int32(Regiment->disordered),
            EquipmentSlot, Tower != World.siege_towers.end() ? int32(Tower->phase) : INDEX_NONE,
            Order ? Order->id.value : 0, Order ? int32(Order->type) : INDEX_NONE, Order ? int32(Order->status) : INDEX_NONE,
            Order ? Order->priority : 0, Order ? Order->point.x : 0.f, Order ? Order->point.y : 0.f,
            uint64(Regiment->waypoint), uint64(Regiment->route.size()));
    };
    TArray<UnitId> Batteries;
    if (bTraceBatteries)
        for (const auto& Unit : World.units)
            if (Unit.platform == BattlePlatform::Catapult && IsSiegeAttacker(World, UnitTeam(World, Unit)))
                Batteries.Add(Unit.id);
    std::vector<SiegeEquipmentState> LastEquipment;
    if (bTraceRams)
        LastEquipment = World.siege_equipment;
    const auto TraceRams = [&]
    {
        const bool bSample = (World.tick <= 600 && World.tick % 40 == 0) || World.tick % 300 == 0;
        for (size_t Index = 0; Index < World.siege_equipment.size(); ++Index)
        {
            const auto& Ram = World.siege_equipment[Index];
            if (Ram.kind != SiegeEquipmentKind::Ram)
                continue;
            const auto& Previous = LastEquipment[Index];
            const bool bChanged = Ram.phase != Previous.phase || Ram.crew_regiment != Previous.crew_regiment ||
                Ram.approach_order != Previous.approach_order || Ram.siege_segment != Previous.siege_segment;
            if (bChanged || bSample)
            {
                FString Reason;
                for (const auto& Event : World.events)
                    if ((Event.siege_segment == Index + 1 &&
                            (Event.reason == FortressPickupOrdered || Event.reason == FortressPickupClaimed ||
                             Event.reason == FortressPickupCancelled || Event.reason == FortressPickupFailed)) ||
                        (Event.regiment && Event.regiment == Previous.crew_regiment &&
                            (Event.kind == EventKind::OrderChanged || Event.kind == EventKind::CommandRejected)))
                        Reason += FString::Printf(TEXT(" [%s]"), UTF8_TO_TCHAR(Event.reason.c_str()));
                const int32 Survivors = int32(std::ranges::count_if(Previous.crew, [&](UnitId Id)
                {
                    const auto* Member = FindUnit(World, Id);
                    return Member && Member->alive;
                }));
                const auto CrewId = Ram.crew_regiment ? Ram.crew_regiment : Previous.crew_regiment;
                const auto Company = RegimentStateText(CrewId, Ram.pose.position);
                UE_LOG(LogDaykanProgression, Display,
                    TEXT("Daykan ram tick=%llu slot=%llu phase=%d->%d crew=%llu->%llu priorCrewAlive=%d approach=%llu->%llu ")
                    TEXT("target=%u->%u pos=(%.1f,%.1f)%s events=%s"),
                    World.tick, uint64(Index + 1), int32(Previous.phase), int32(Ram.phase),
                    Previous.crew_regiment.value, Ram.crew_regiment.value, Survivors,
                    Previous.approach_order.value, Ram.approach_order.value, Previous.siege_segment, Ram.siege_segment,
                    Ram.pose.position.x, Ram.pose.position.y, *Company, *Reason);
                if (bSample && !Ram.crew_regiment)
                {
                    std::vector<std::pair<float, RegimentId>> Nearby;
                    for (const auto& Regiment : World.regiments)
                        if (Regiment.team == 1 - Fort.defending_team && !Regiment.units.empty() && Regiment.speed > 0.f)
                            Nearby.emplace_back(std::hypot(Regiment.pose.position.x - Ram.pose.position.x,
                                Regiment.pose.position.y - Ram.pose.position.y), Regiment.id);
                    std::ranges::sort(Nearby);
                    for (size_t Rank = 0; Rank < FMath::Min(size_t(3), Nearby.size()); ++Rank)
                        UE_LOG(LogDaykanProgression, Display, TEXT("Daykan ram nearby tick=%llu slot=%llu%s"),
                            World.tick, uint64(Index + 1), *RegimentStateText(Nearby[Rank].second, Ram.pose.position));
                }
            }
            LastEquipment[Index] = Ram;
        }
    };
    const auto InCitadel = [&](Vec3 Point, float Margin)
    {
        return FMath::Abs(Point.x - Fort.center.x) <= Fort.half_width + Margin &&
            FMath::Abs(Point.y - Fort.center.y) <= Fort.half_height + Margin;
    };

    Tick FirstMelee[3] = {};
    Tick FirstHit[3] = {};
    int32 Hits[3] = {};
    int32 Melee[3] = {};
    int32 Blocked = 0;
    int32 Rerouted = 0;
    int32 Rebuilds = 0;
    Tick OuterOpened = 0;
    Tick InnerOpened = 0;
    Tick FirstCitadelHitAfterOuterOpened = 0;
    Tick FirstTownEntry = 0;
    RegimentId FirstTownInfantryRegiment;
    Tick PeakTownInfantryTick = 0;
    int32 PeakTownInfantry = 0;
    TSet<uint64> RamCrewHistory;
    TSet<uint64> TownInfantryHistory;
    const auto ObserveRamCrew = [&]
    {
        for (const auto& Device : World.siege_equipment)
            if (Device.kind == SiegeEquipmentKind::Ram)
                for (const auto Member : Device.crew)
                    if (Member)
                        RamCrewHistory.Add(Member.value);
    };
    ObserveRamCrew();
    TSet<uint64> Officers;
    Officers.Reserve(int32(World.officers.size()));
    for (const auto& Officer : World.officers)
        Officers.Add(Officer.unit.value);
    const auto OpeningInnerGateHits = World.siege_segments[InnerGate - 1].remaining_hits;
    struct FAssaultMotion
    {
        Vec3 Previous;
        Tick Stationary = 0;
    };
    TMap<uint64, FAssaultMotion> Motion;
    Motion.Reserve(int32(World.regiments.size()));
    for (const auto& Regiment : World.regiments)
        if (Regiment.team == 1 - Fort.defending_team)
            Motion.Add(Regiment.id.value, FAssaultMotion{Regiment.pose.position});
    Tick LongestStall = 0;
    RegimentId StalledRegiment;
    double MaxStepMs = 0.;
    Tick MaxStepTick = 0;
    int32 SlowSteps = 0;
    constexpr int32 MaxSlowStepLogs = 12;
    const double Started = FPlatformTime::Seconds();
    const auto TraceInfantry = [&]
    {
        const auto OuterPoint = SiegeSegmentAimPoint(World, OuterGate);
        const auto InnerPoint = SiegeSegmentAimPoint(World, InnerGate);
        constexpr size_t ReserveRamIndex = 8;
        if (World.siege_equipment.size() > ReserveRamIndex &&
            World.siege_equipment[ReserveRamIndex].kind == SiegeEquipmentKind::Ram)
        {
            const auto& Ram = World.siege_equipment[ReserveRamIndex];
            const auto Target = Ram.withdrawal_target ? Ram.withdrawal_target->position : Vec3{};
            UE_LOG(LogDaykanProgression, Display,
                TEXT("Daykan reserve ram tick=%llu slot=9 phase=%d crew=%llu pos=(%.1f,%.1f) hasWithdrawalTarget=%d withdrawalTarget=(%.1f,%.1f)"),
                World.tick, int32(Ram.phase), Ram.crew_regiment.value, Ram.pose.position.x, Ram.pose.position.y,
                int32(Ram.withdrawal_target.has_value()), Target.x, Target.y);
        }
        for (const auto& Regiment : World.regiments)
        {
            if (!IsSiegeAttacker(World, Regiment.team) || Regiment.flight_capable || Regiment.units.empty())
                continue;
            const auto Point = Regiment.pose.position;
            const double OuterGap = std::hypot(Point.x - OuterPoint.x, Point.y - OuterPoint.y);
            const double InnerGap = std::hypot(Point.x - InnerPoint.x, Point.y - InnerPoint.y);
            int32 Ground = 0, Above = 0, Crew = 0, Inside = 0;
            for (const auto Id : Regiment.units)
            {
                const auto* Unit = FindUnit(World, Id);
                if (!Unit || !Unit->alive || Unit->troop == UnitTroop::Mounted || Unit->platform != BattlePlatform::None ||
                    Unit->time_skiff || Officers.Contains(Id.value))
                    continue;
                const bool bGround = Unit->pose.position.z < Fort.center.z + 2.f;
                Ground += bGround;
                Above += !bGround;
                Crew += IsSiegeEquipmentCrew(World, Id);
                Inside += bGround && InDaykanOuterCurtain(Fort, Unit->pose.position, 2.f);
            }
            if (!Ground && !Above)
                continue;
            const auto* Transit = Regiment.fortress_transit ? &*Regiment.fortress_transit : nullptr;
            const auto Company = RegimentStateText(Regiment.id, OuterPoint);
            const auto Size = Footprint(Regiment);
            UE_LOG(LogDaykanProgression, Display,
                TEXT("Daykan infantry tick=%llu outerGap=%.1f innerGap=%.1f footprint=%.1fx%.1f foot[ground/above/crew/inside]=%d/%d/%d/%d ")
                TEXT("siegeTarget=%u assaultReleaseTick=%llu transit=%u transitProgressTick=%llu%s"),
                World.tick, OuterGap, InnerGap, Size.width_m, Size.depth_m, Ground, Above, Crew, Inside,
                Regiment.siege_target, Regiment.siege_assault_release.value_or(0),
                Transit ? Transit->segment : 0, Transit ? Transit->progress_tick : 0, *Company);
        }
    };
    const auto TraceWestGate = [&]
    {
        constexpr size_t ReserveRamIndex = 8;
        const auto* Ram = World.siege_equipment.size() > ReserveRamIndex &&
            World.siege_equipment[ReserveRamIndex].kind == SiegeEquipmentKind::Ram
            ? &World.siege_equipment[ReserveRamIndex] : nullptr;
        const bool bProbeRam = Ram && Ram->withdrawal_target.has_value();
        // Use the reserve ram's current hull and next movement increment to probe individual body collisions.
        constexpr FormationFootprint RamHull{2.28f, 5.14f};
        Pose From{}, To{};
        if (bProbeRam)
        {
            const auto Target = *Ram->withdrawal_target;
            From = Ram->pose;
            To = From;
            const float Turn = std::remainder(Target.yaw - From.yaw, 2.f * Pi);
            if (FMath::Abs(Turn) > .001f)
                To.yaw += FMath::Clamp(Turn, -.1f, .1f);
            else
            {
                const auto Delta = Target.position - From.position;
                const float Gap = Length(Delta);
                To = Gap <= .105f ? Target : Pose{From.position + Delta * (.105f / Gap), Target.yaw};
            }
            From.position = From.position + Forward(From.yaw) * .41f;
            To.position = To.position + Forward(To.yaw) * .41f;
        }

        int32 Occupants = 0, Defenders = 0, DefenderBlocks = 0, OtherBlocks = 0;
        TArray<const UnitState*> Sample;
        Sample.Reserve(24);
        const auto BlocksRam = [&](const UnitState& Unit, const FormationFootprint& Body)
        {
            if (!bProbeRam || FMath::Abs(Unit.pose.position.z - Ram->pose.position.z) > .8f ||
                std::ranges::find(Ram->crew, Unit.id) != Ram->crew.end() ||
                SweepLimit(From, To, RamHull, Unit.pose, Body) >= .999f)
                return false;
            return FMath::Abs(std::remainder(To.yaw - From.yaw, 2.f * Pi)) >= .00001f ||
                !RectanglesOverlap(From, RamHull, Unit.pose, Body) ||
                RectanglesOverlap(To, RamHull, Unit.pose, Body);
        };
        const auto BodySize = [&](const UnitState& Unit)
        {
            if (Unit.platform != BattlePlatform::None)
                return FormationFootprint{2.f, 2.f};
            if (Unit.troop == UnitTroop::Mounted)
                return FormationFootprint{1.f, 1.6f};
            const auto* Regiment = FindRegiment(World, Unit.regiment);
            const float Width = Regiment ? 2.f * Regiment->formation.body_radius_m : .55f;
            return FormationFootprint{Width, Width};
        };
        for (const auto& Unit : World.units)
        {
            if (!Unit.alive)
                continue;
            const auto Point = Unit.pose.position;
            const bool bInGate = Point.x >= -55.f && Point.x <= -39.f && Point.y >= -24.f && Point.y <= -16.f;
            const bool bNearRam = bProbeRam && FMath::Abs(Point.x - From.position.x) < 6.f &&
                FMath::Abs(Point.y - From.position.y) < 6.f;
            if (!bInGate && !bNearRam)
                continue;
            const bool bDefender = UnitTeam(World, Unit) == Fort.defending_team;
            if (bNearRam && BlocksRam(Unit, BodySize(Unit)))
                (bDefender ? DefenderBlocks : OtherBlocks) += 1;
            if (bInGate)
            {
                ++Occupants;
                Defenders += bDefender;
                if (Sample.Num() < 24)
                    Sample.Add(&Unit);
            }
        }
        UE_LOG(LogDaykanProgression, Display,
            TEXT("Daykan west gate tick=%llu occupants=%d defenders=%d sampled=%d ramNextProbe=%d defenderBlocks=%d otherBlocks=%d"),
            World.tick, Occupants, Defenders, Sample.Num(), int32(bProbeRam), DefenderBlocks, OtherBlocks);
        for (const auto* Unit : Sample)
        {
            const auto Point = Unit->pose.position;
            const auto Body = BodySize(*Unit);
            UE_LOG(LogDaykanProgression, Display,
                TEXT("Daykan west gate unit tick=%llu id=%llu team=%d regiment=%llu pos=(%.2f,%.2f,%.2f) yaw=%.2f ")
                TEXT("body=%.2fx%.2f ground=%d equipment=%d control=%d bypass=%d descending=%d ramHullBlock=%d"),
                World.tick, Unit->id.value, UnitTeam(World, *Unit), Unit->regiment.value, Point.x, Point.y, Point.z,
                Unit->pose.yaw, Body.width_m, Body.depth_m, int32(Point.z < Fort.center.z + 2.f),
                int32(IsSiegeEquipmentCrew(World, Unit->id)), int32(Unit->control), int32(Unit->bypassing),
                int32(Unit->fortress_descending), int32(BlocksRam(*Unit, Body)));
        }
    };
    auto Report = [&](const TCHAR* Label)
    {
        int32 Attackers = 0, Defenders = 0, Town = 0, Courtyard = 0, InTransit = 0, Routing = 0;
        float FurthestX = -Preset.Field.HalfWidth();
        for (const auto& Unit : World.units)
        {
            if (!Unit.alive || Mission.HidesRegiment(Unit.regiment))
                continue;
            const auto Team = UnitTeam(World, Unit);
            if (Team == Fort.defending_team)
            {
                ++Defenders;
                continue;
            }
            if (Team != 1 - Fort.defending_team)
                continue;
            const auto Point = Unit.pose.position;
            ++Attackers;
            FurthestX = FMath::Max(FurthestX, Point.x);
            Town += InDaykanOuterCurtain(Fort, Point, 2.f);
            Courtyard += Point.z < Fort.center.z + 2.f && InCitadel(Point, -2.f);
        }
        for (const auto& Regiment : World.regiments)
        {
            if (Regiment.team == Fort.defending_team || Regiment.units.empty())
                continue;
            InTransit += bool(Regiment.fortress_transit);
            Routing += Regiment.waypoint < Regiment.route.size();
        }

        unsigned OuterWallHits = 0, InnerWallHits = 0, OuterDown = 0, InnerDown = 0;
        for (size_t Index = 0; Index < World.siege_segments.size(); ++Index)
        {
            if (World.scenario.siege_segments[Index].kind != SiegeSegmentKind::Wall)
                continue;
            const auto Remaining = World.siege_segments[Index].remaining_hits;
            const bool bInner = InCitadel(SiegeSegmentAimPoint(World, uint32(Index + 1)), 4.f);
            (bInner ? InnerWallHits : OuterWallHits) += Remaining;
            (bInner ? InnerDown : OuterDown) += Remaining == 0;
        }
        int32 LadderPhases[7] = {};
        FString Rams;
        for (const auto& Device : World.siege_equipment)
        {
            const int32 Phase = int32(Device.phase);
            if (Device.kind == SiegeEquipmentKind::Ladder)
                ++LadderPhases[Phase];
            else
                Rams += FString::Printf(TEXT(" {phase=%d crew=%llu target=%u x=%.1f y=%.1f}"),
                    Phase, Device.crew_regiment.value, Device.siege_segment, Device.pose.position.x, Device.pose.position.y);
        }
        int32 TowerPhases[4] = {};
        int32 TowerBoarders = 0;
        for (const auto& Tower : World.siege_towers)
        {
            ++TowerPhases[int32(Tower.phase)];
            TowerBoarders += int32(std::ranges::count_if(Tower.boarders, [](const auto& Boarder) { return bool(Boarder.unit); }));
        }
        const FString Summary = FString::Printf(
            TEXT("Daykan %s tick=%llu wallSeconds=%.2f alive[A/D]=%d/%d eastmost=%.1f town=%d courtyard=%d ")
            TEXT("firstTownInfantryTick=%llu firstTownInfantryRegiment=%llu uniqueTownInfantry=%d peakTownInfantry=%d peakTownInfantryTick=%llu ")
            TEXT("gateHP[outer/inner]=%u/%u openedAt=%llu/%llu wallHP[outer/inner]=%u/%u collapsed=%u/%u ")
            TEXT("hits[outer/town/inner]=%d/%d/%d melee=%d/%d/%d firstHit=%llu/%llu/%llu firstMelee=%llu/%llu/%llu ")
            TEXT("firstCitadelHitAfterOuterOpened=%llu ")
            TEXT("routes=%d transit=%d blocked=%d rerouted=%d longestStall=%llu stallRegiment=%llu navRebuilds=%d ")
            TEXT("ladders[parked/carrying/raising/emplaced/striking/approaching/withdrawing]=%d/%d/%d/%d/%d/%d/%d ")
            TEXT("rams=%s towers[advancing/lowering/deployed/destroyed]=%d/%d/%d/%d boarders=%d outcome=%d winner=%d ")
            TEXT("maxStepMs=%.1f maxStepTick=%llu stepsOver500ms=%d"),
            Label, World.tick, FPlatformTime::Seconds() - Started, Attackers, Defenders, FurthestX, Town, Courtyard,
            FirstTownEntry, FirstTownInfantryRegiment.value, TownInfantryHistory.Num(), PeakTownInfantry, PeakTownInfantryTick,
            World.siege_segments[OuterGate - 1].remaining_hits, World.siege_segments[InnerGate - 1].remaining_hits,
            OuterOpened, InnerOpened, OuterWallHits, InnerWallHits, OuterDown, InnerDown,
            Hits[0], Hits[1], Hits[2], Melee[0], Melee[1], Melee[2], FirstHit[0], FirstHit[1], FirstHit[2],
            FirstMelee[0], FirstMelee[1], FirstMelee[2], FirstCitadelHitAfterOuterOpened, Routing, InTransit, Blocked, Rerouted,
            LongestStall, StalledRegiment.value, Rebuilds,
            LadderPhases[0], LadderPhases[1], LadderPhases[2], LadderPhases[3], LadderPhases[4], LadderPhases[5],
            LadderPhases[6], *Rams, TowerPhases[0], TowerPhases[1], TowerPhases[2], TowerPhases[3], TowerBoarders,
            int32(World.outcome), World.winner_team, MaxStepMs, MaxStepTick, SlowSteps);
        UE_LOG(LogDaykanProgression, Display, TEXT("%s"), *Summary);
        AddInfo(Summary);
    };
    AddInfo(FString::Printf(TEXT("Daykan seed=42 authoredTarget=%d figures=%llu"), Preset.FigureTarget, uint64(World.units.size())));
    Report(TEXT("opening"));
    if (bTraceRams)
        TraceRams();
    while (World.tick < Tick(TickBudget) && World.outcome == BattleOutcome::Running)
    {
        const auto ObstacleCount = World.scenario.obstacles.size();
        StepProfile Profile;
        const double StepStarted = FPlatformTime::Seconds();
        const auto Advanced = Step(World, {}, {}, StepNavigation, &Profile);
        const double StepMs = (FPlatformTime::Seconds() - StepStarted) * 1000.;
        if (StepMs > MaxStepMs)
        {
            MaxStepMs = StepMs;
            MaxStepTick = World.tick;
        }
        if (StepMs > 500. && ++SlowSteps <= MaxSlowStepLogs)
            UE_LOG(LogDaykanProgression, Display,
                TEXT("Daykan slow step tick=%llu stepMs=%.1f ordersMs=%.1f movementMs=%.1f targetingMs=%.1f commitMs=%.1f sample=%d/%d"),
                World.tick, StepMs, Profile.orders_ms, Profile.movement_ms, Profile.targeting_ms, Profile.commit_ms,
                SlowSteps, MaxSlowStepLogs);
        if (!Advanced)
        {
            AddError(FString::Printf(TEXT("Daykan step failed at tick %llu"), World.tick));
            for (const auto& Diagnostic : Advanced.diagnostics)
                AddInfo(UTF8_TO_TCHAR(Diagnostic.message.c_str()));
            return false;
        }
        if (bTraceBatteries && (World.tick == 1 || World.tick == 25 || World.tick % 50 == 0))
            for (const auto GunId : Batteries)
            {
                const auto* Gun = FindUnit(World, GunId);
                if (!Gun)
                    continue;
                const auto* Company = FindRegiment(World, Gun->regiment);
                const auto Position = Gun->pose.position;
                const auto Orders = RegimentStateText(Gun->regiment, Position);
                UE_LOG(LogDaykanProgression, Display,
                    TEXT("Daykan battery tick=%llu gun=%llu pos=(%.1f,%.1f) alive=%d hp=%.1f ammo=%u target=%u%s"),
                    World.tick, GunId.value, Position.x, Position.y, int32(Gun->alive), Gun->health,
                    Gun->ammunition_remaining, Company ? Company->siege_target : 0u, *Orders);
            }
        bool bRebuild = ObstacleCount != World.scenario.obstacles.size();
        for (const auto& Event : World.events)
        {
            if (bTraceBatteries && (Batteries.Contains(Event.source) || Batteries.Contains(Event.target)))
                UE_LOG(LogDaykanProgression, Display,
                    TEXT("Daykan battery event tick=%llu source=%llu target=%llu segment=%u kind=%d amount=%.1f reason=%s"),
                    World.tick, Event.source.value, Event.target.value, Event.siege_segment,
                    int32(Event.kind), Event.amount, UTF8_TO_TCHAR(Event.reason.c_str()));
            if (bTraceInfantry && Event.reason == "undead: disintegrated without leadership")
                UE_LOG(LogDaykanProgression, Display, TEXT("Daykan undead disintegration tick=%llu regiment=%llu"),
                    Event.tick, Event.regiment.value);
            bRebuild |= Event.kind == EventKind::SiegeBreached || Event.kind == EventKind::SiegeGateOpened;
            if (Event.kind == EventKind::SpellResolved && Event.hit)
            {
                const auto Cast = std::ranges::find(World.magic_casts, Event.source, &MagicCastState::caster);
                bRebuild |= Cast != World.magic_casts.end() &&
                    (Cast->spell == SpellKind::BookNatureForest || Cast->spell == SpellKind::BookAurochsStoneSquall);
            }
            if (Event.kind == EventKind::DecisionTrace)
            {
                Blocked += Event.reason == "assigned movement route blocked by formations";
                Rerouted += Event.reason == "reroute around occupied formations";
            }
            if (Event.kind != EventKind::Hit || Event.amount <= 0.f)
                continue;
            const auto* Source = FindUnit(World, Event.source);
            const auto* Target = FindUnit(World, Event.target);
            if (!Source || !Target)
                continue;
            const auto SourceTeam = UnitTeam(World, *Source);
            const auto TargetTeam = UnitTeam(World, *Target);
            if (SourceTeam == TargetTeam || SourceTeam < 0 || SourceTeam > 1 || TargetTeam < 0 || TargetTeam > 1)
                continue;
            const auto Assault = (SourceTeam == Fort.defending_team ? Target : Source)->pose.position;
            const auto Defense = (SourceTeam == Fort.defending_team ? Source : Target)->pose.position;
            const bool bTown = InDaykanOuterCurtain(Fort, Assault, 2.f);
            const int32 Zone = bTown && InCitadel(Defense, 3.f) ? 2 : bTown ? 1 : 0;
            if (Zone == 2 && OuterOpened && !FirstCitadelHitAfterOuterOpened)
                FirstCitadelHitAfterOuterOpened = World.tick;
            if (++Hits[Zone] == 1)
                FirstHit[Zone] = World.tick;
            if (Event.cause && !Event.projectile && ++Melee[Zone] == 1)
                FirstMelee[Zone] = World.tick;
        }
        if (bRebuild)
        {
            Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
            ++Rebuilds;
        }
        Mission.Update(World);
        ObserveRamCrew();
        if (bTraceRams)
            TraceRams();
        for (const auto& Regiment : World.regiments)
        {
            if (Regiment.team != 1 - Fort.defending_team || Regiment.units.empty())
                continue;
            auto& Travel = Motion.FindOrAdd(Regiment.id.value);
            const auto Point = Regiment.pose.position;
            const bool bMovingOrder = Regiment.order && Regiment.order->status == OrderStatus::Active &&
                Regiment.waypoint < Regiment.route.size() && !Regiment.melee_engaged &&
                !Regiment.panic && !Regiment.disordered;
            const bool bStationary = FMath::Abs(Point.x - Travel.Previous.x) < .01f &&
                FMath::Abs(Point.y - Travel.Previous.y) < .01f;
            Travel.Stationary = bMovingOrder && bStationary ? Travel.Stationary + 1 : 0;
            Travel.Previous = Point;
            if (Travel.Stationary > LongestStall)
            {
                LongestStall = Travel.Stationary;
                StalledRegiment = Regiment.id;
            }
        }
        if (Mission.ReinforcementsArrivedAt(World.tick))
            AddInfo(FString::Printf(TEXT("Daykan relief arrived tick=%llu blue=%d orange=%d"), World.tick,
                Mission.ArrivedFigureCount(0), Mission.ArrivedFigureCount(1)));

        const bool bOuterJustOpened = !OuterOpened && FortressOuterLineBreached(World);
        const bool bInnerJustOpened = !InnerOpened && !SiegeSegmentIntact(World, InnerGate);
        if (bOuterJustOpened)
            OuterOpened = World.tick;
        if (bInnerJustOpened)
            InnerOpened = World.tick;
        if (OuterOpened)
        {
            int32 TownInfantry = 0;
            for (const auto& Unit : World.units)
            {
                if (!Unit.alive || Unit.troop == UnitTroop::Mounted || Unit.platform != BattlePlatform::None ||
                    Unit.time_skiff || Unit.pose.position.z >= Fort.center.z + 2.f ||
                    !InDaykanOuterCurtain(Fort, Unit.pose.position, 2.f))
                    continue;
                const auto* Regiment = FindRegiment(World, Unit.regiment);
                if (!Regiment || !IsSiegeAttacker(World, Regiment->team) || Regiment->flight_capable ||
                    Officers.Contains(Unit.id.value) || RamCrewHistory.Contains(Unit.id.value) ||
                    IsSiegeEquipmentCrew(World, Unit.id))
                    continue;
                ++TownInfantry;
                TownInfantryHistory.Add(Unit.id.value);
                if (!FirstTownEntry)
                {
                    FirstTownEntry = World.tick;
                    FirstTownInfantryRegiment = Regiment->id;
                }
            }
            if (TownInfantry > PeakTownInfantry)
            {
                PeakTownInfantry = TownInfantry;
                PeakTownInfantryTick = World.tick;
            }
        }
        if (bOuterJustOpened || bInnerJustOpened || World.tick % 300 == 0)
            Report(bInnerJustOpened ? TEXT("citadel opened") : bOuterJustOpened ? TEXT("outer line opened") : TEXT("progress"));
        if (bTraceInfantry && OuterOpened && (bOuterJustOpened || World.tick % 150 == 0))
            TraceInfantry();
        if (bTraceInfantry && OuterOpened && (bOuterJustOpened || World.tick % 300 == 0))
            TraceWestGate();
    }
    Report(TEXT("final"));
    AddInfo(Mission.Status(World).ToString());
    if (bVerifyBreach)
    {
        TestTrue(TEXT("The autonomous assault opens an outer gate"), OuterOpened > 0);
        TestTrue(TEXT("Assault infantry enter the town at street level after the outer breach"), FirstTownEntry > 0);
        TestTrue(TEXT("The second line exchanges fire or sustains citadel gate damage"),
            OuterOpened > 0 && (FirstCitadelHitAfterOuterOpened > 0 ||
                World.siege_segments[InnerGate - 1].remaining_hits < OpeningInnerGateHits));
    }
    return !HasAnyErrors();
}

#endif
