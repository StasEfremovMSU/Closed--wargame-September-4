#pragma once

#include "Containers/Set.h"
#include "RegimentMissionPreset.h"

THIRD_PARTY_INCLUDES_START
#include "battle/World.h"
THIRD_PARTY_INCLUDES_END

namespace RegimentMissionTutorial
{
struct FLesson
{
    ERegimentTutorial Id;
    FText Name;
    FText Description;
};

TConstArrayView<FLesson> Lessons();
bool Load(ERegimentTutorial Id, FMissionPreset& Out);
void PrepareScenario(ERegimentTutorial Id, battle::Scenario& Scenario);
}

class FRegimentTutorialProgress
{
public:
    FRegimentTutorialProgress(ERegimentTutorial Id, battle::World& World);

    bool StartsPossessed() const;
    bool AwaitingReport() const
    {
        return Step == EStep::ChargeReview || Step == EStep::MageReview || Step == EStep::DragonReview || Step == EStep::HeroReview;
    }
    bool AwaitsReserveRelease(battle::RegimentId Regiment) const;
    bool HidesRegiment(battle::RegimentId Regiment) const;
    void Update(battle::World& World, bool bOfficerCommandsOpen,
        battle::UnitId Station = {}, std::span<const battle::CommandEnvelope> Commands = {});
    FText Status() const;
    std::optional<battle::ScenarioObjective> Marker() const { return TargetZone; }

private:
    enum class EStep : uint8
    {
        InfantryMove, InfantryFollow, InfantryColumn, InfantryCross, InfantryLine, InfantryFront, InfantryRear, InfantryShoot,
        InfantryEnemyApproaches, InfantryAttack, InfantryWithdraw,
        CavalryPossess, CavalryFlank, CavalryFlankAttack, CavalryRear, CavalryAttack, CavalryWithdraw, CavalryLoss,
        ReservePossess, ReserveLine, ReserveShoot,
        ArtilleryEnter, ArtilleryShoot,
        GroupPossess, GroupPanel, GroupOrder, ArmyPossess, ArmyPanel, ArmyOrder,
        MagePossess, MageCast, MageReview,
        DragonPossess, DragonClimb, DragonFly, DragonAttack, DragonReview,
        HeroPresence, HeroOrder, HeroHold, HeroReview,
        ChargeAim, ChargeRun, ChargeWithdraw, ChargeReview, TacticalOrder, TacticalResult
    };

    void Advance(EStep Next, const battle::World& World);
    void Finish(battle::World& World);
    void Fail(battle::World& World);
    void UpdateInfantry(battle::World& World);
    void UpdateCharge(battle::World& World);
    void UpdateCavalry(battle::World& World);
    void UpdateArtillery(battle::World& World, battle::UnitId Station, std::span<const battle::CommandEnvelope> Commands);
    void UpdateCommand(battle::World& World, bool bOfficerCommandsOpen);
    void UpdateTactical(battle::World& World);
    void UpdateMage(battle::World& World);
    void UpdateDragon(battle::World& World);
    void UpdateHeroism(battle::World& World, bool bOfficerCommandsOpen);
    FText Instruction() const;

    ERegimentTutorial Lesson;
    EStep Step;
    battle::Tick StepStarted = 0;
    std::optional<battle::Vec3> StartLocation;
    std::optional<battle::ScenarioObjective> TargetZone;
    TSet<uint64> CrossedBridge;
    TSet<uint64> ArtilleryLaunches;
    battle::EventId Breath;
    bool bTooHigh = false;
    bool bOnGround = false;
    bool bMissed = false;
    bool bAway = false;
    bool bRearAttackOrdered = false;
    bool bFollowing = false;
    bool bChargeTurning = false;
    uint32 TrainingPassage = 0;
    FText Result;
};
