#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Map.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "RegimentMissionProgress.h"
#include "RegimentMissionScenario.h"

THIRD_PARTY_INCLUDES_START
#include "battle/FortressSiege.h"
#include "battle/Simulation.h"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDaykanProgressionTest, "RegimentBattle.Mission.DaykanProgression",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDaykanProgressionTest::RunTest(const FString&)
{
    using namespace battle;
    int32 TickBudget = 0;
    if (!FParse::Value(FCommandLine::Get(), TEXT("DaykanProgressTicks="), TickBudget) || TickBudget <= 0)
        return true;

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
    struct FAssaultMotion
    {
        Vec3 Previous;
        Tick Stationary = 0;
    };
    TMap<uint64, FAssaultMotion> Motion;
    Tick LongestStall = 0;
    RegimentId StalledRegiment;
    const double Started = FPlatformTime::Seconds();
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
        AddInfo(FString::Printf(
            TEXT("Daykan %s tick=%llu wallSeconds=%.2f alive[A/D]=%d/%d eastmost=%.1f town=%d courtyard=%d ")
            TEXT("gateHP[outer/inner]=%u/%u openedAt=%llu/%llu wallHP[outer/inner]=%u/%u collapsed=%u/%u ")
            TEXT("hits[outer/town/inner]=%d/%d/%d melee=%d/%d/%d firstHit=%llu/%llu/%llu firstMelee=%llu/%llu/%llu ")
            TEXT("routes=%d transit=%d blocked=%d rerouted=%d longestStall=%llu stallRegiment=%llu navRebuilds=%d ")
            TEXT("ladders[parked/carrying/raising/emplaced/striking/approaching/withdrawing]=%d/%d/%d/%d/%d/%d/%d ")
            TEXT("rams=%s towers[advancing/lowering/deployed/destroyed]=%d/%d/%d/%d boarders=%d outcome=%d winner=%d"),
            Label, World.tick, FPlatformTime::Seconds() - Started, Attackers, Defenders, FurthestX, Town, Courtyard,
            World.siege_segments[OuterGate - 1].remaining_hits, World.siege_segments[InnerGate - 1].remaining_hits,
            OuterOpened, InnerOpened, OuterWallHits, InnerWallHits, OuterDown, InnerDown,
            Hits[0], Hits[1], Hits[2], Melee[0], Melee[1], Melee[2], FirstHit[0], FirstHit[1], FirstHit[2],
            FirstMelee[0], FirstMelee[1], FirstMelee[2], Routing, InTransit, Blocked, Rerouted,
            LongestStall, StalledRegiment.value, Rebuilds,
            LadderPhases[0], LadderPhases[1], LadderPhases[2], LadderPhases[3], LadderPhases[4], LadderPhases[5],
            LadderPhases[6], *Rams, TowerPhases[0], TowerPhases[1], TowerPhases[2], TowerPhases[3], TowerBoarders,
            int32(World.outcome), World.winner_team));
    };
    AddInfo(FString::Printf(TEXT("Daykan seed=42 authoredTarget=%d figures=%llu"), Preset.FigureTarget, uint64(World.units.size())));
    Report(TEXT("opening"));
    while (World.tick < Tick(TickBudget) && World.outcome == BattleOutcome::Running)
    {
        const auto ObstacleCount = World.scenario.obstacles.size();
        const auto Advanced = Step(World, {}, {}, Navigation);
        if (!Advanced)
        {
            AddError(FString::Printf(TEXT("Daykan step failed at tick %llu"), World.tick));
            for (const auto& Diagnostic : Advanced.diagnostics)
                AddInfo(UTF8_TO_TCHAR(Diagnostic.message.c_str()));
            return false;
        }
        bool bRebuild = ObstacleCount != World.scenario.obstacles.size();
        for (const auto& Event : World.events)
        {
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
        if (bOuterJustOpened || bInnerJustOpened || World.tick % 300 == 0)
            Report(bInnerJustOpened ? TEXT("citadel opened") : bOuterJustOpened ? TEXT("outer line opened") : TEXT("progress"));
    }
    Report(TEXT("final"));
    AddInfo(Mission.Status(World).ToString());
    return !HasAnyErrors();
}

#endif
