#pragma once

#include "Containers/Set.h"
#include "Math/Color.h"
#include "Misc/Optional.h"
#include "RegimentMissionPreset.h"
#include "RegimentMissionTutorial.h"

THIRD_PARTY_INCLUDES_START
#include "battle/World.h"
THIRD_PARTY_INCLUDES_END

class FRegimentMissionProgress
{
public:
    FRegimentMissionProgress(const FMissionPreset& Preset, battle::World& World);

    void Update(battle::World& World, bool bOfficerCommandsOpen = false,
        battle::UnitId Station = {}, std::span<const battle::CommandEnvelope> Commands = {});
    bool StartsPossessed() const { return (Tutorial && Tutorial->StartsPossessed()) || IsHillDefense(); }
    bool AwaitingTutorialReport() const { return Tutorial && Tutorial->AwaitingReport(); }
    uint64 InitialCommander() const { return ReserveCommander; }
    bool IsHillDefense() const { return Objective.Goal == EMissionGoal::HillDefense; }
    FLinearColor CrestTint() const;
    bool ShowsCrest() const { return IsCrestObjective(Objective.Goal) && Result.IsEmpty(); }
    bool HidesRegiment(battle::RegimentId Regiment) const
    {
        return AwaitsReinforcement(Regiment) || (Tutorial && Tutorial->HidesRegiment(Regiment));
    }
    bool AwaitsReinforcement(battle::RegimentId Regiment) const;
    bool ReinforcementsArrivedAt(battle::Tick Tick) const
    {
        return LastReinforcementArrival && *LastReinforcementArrival == Tick;
    }
    int32 ArrivedFigureCount(int32 Team) const { return LastArrivalStrength[Team]; }
    std::optional<battle::ScenarioObjective> TutorialMarker() const
    {
        return Tutorial ? Tutorial->Marker() : std::nullopt;
    }
    bool IsReserveExercise() const { return Objective.Goal == EMissionGoal::ReserveExercise; }
    bool HasReserve() const { return bool(Reserve); }
    bool CanReleaseReserve(const battle::World& World) const;
    bool AwaitsReserveRelease(battle::RegimentId Regiment) const;
    void ReleaseReserve(battle::World& World);
    FText Status(const battle::World& World) const;
    FText Report() const;
    TOptional<battle::Tick> FirstCrestControlTick() const { return FirstHillControl; }
    bool CrestHeldAt(battle::Tick Tick) const
    {
        return LastHillSample && *LastHillSample == Tick && bBlueOnCrest && !bHillContested;
    }
    TOptional<battle::Tick> FirstReserveContactTick() const { return FirstContact; }

private:
    struct FDeferredCommand
    {
        battle::command::CommandNode Node;
        std::optional<battle::command::NodeRuntime> Brain;
        std::vector<battle::command::SupportAssignment> Support;
    };
    struct FReinforcement
    {
        battle::Tick Arrival = 0;
        battle::RegimentState Regiment;
        std::vector<FDeferredCommand> Commands;
        TArray<battle::UnitId> Staff;
    };

    void ScheduleReinforcements(const FMissionRoster& Roster, battle::World& World);
    void ActivateReinforcements(battle::World& World);
    FText ObjectiveStatus(const battle::World& World) const;
    void Finish(battle::World& World, int32 Winner, FText Explanation);
    void UpdateElimination(battle::World& World, battle::Tick Deadline);
    void UpdateHillHold(battle::World& World, battle::Tick Deadline);
    void ObserveReserve(const battle::World& World);
    void UpdateBreakthrough(battle::World& World, battle::Tick Deadline);

    FGuid MissionId;
    FMissionObjective Objective;
    battle::MarchTerrain Terrain;
    battle::MarchField Field;
    TOptional<FRegimentTutorialProgress> Tutorial;
    FText Result;
    TArray<FReinforcement> Reinforcements;
    TOptional<battle::Tick> LastReinforcementArrival;
    int32 LastArrivalStrength[2] = {};
    TArray<battle::RegimentId> StartsOnAttackingBank;
    TSet<uint64> UsedCrossing;
    TSet<uint64> Passed;
    TArray<battle::RegimentId> BreakthroughInfantry;
    int32 InBreakthrough = 0;
    battle::RegimentId Lead{}, Reserve{};
    battle::OrderId ReleaseOrder{};
    uint64 ReserveCommander = 0;
    bool bReserveAtLine = false;
    bool bReserveOrderFailed = false;
    TOptional<battle::Tick> Issued, Delivered, FirstContact;
    uint64 LeadInitial = 0;
    uint64 LeadAtContact = 0;
    TOptional<battle::Tick> LastHillSample, FirstHillControl;
    battle::Tick HillHeldTicks = 0;
    battle::Tick BestHillHeldTicks = 0;
    bool bHillContested = false;
    bool bBlueOnCrest = false;
    battle::Tick HillLostTicks = 0;
};
