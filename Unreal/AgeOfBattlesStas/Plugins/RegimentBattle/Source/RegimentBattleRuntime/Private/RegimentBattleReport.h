#pragma once

#include "CoreMinimal.h"
#include <span>

THIRD_PARTY_INCLUDES_START
#include "battle/Types.h"
THIRD_PARTY_INCLUDES_END

namespace battle { struct CommandEnvelope; struct PersonalContribution; struct UnitState; struct World; }

struct FRegimentBattleCount
{
    int32 Starting = 0;
    int32 Living = 0;
    int32 Eliminated = 0;
    int32 Panicked = 0;

    int32 Fallen() const { return Starting - Living; }
};

struct FRegimentBattleReportRow
{
    FText Name;
    int32 Team = 0;
    FRegimentBattleCount Count;
};

enum class ERegimentBattleMomentKind : uint8
{
    CrestControl,
    ReserveContact,
    Rout,
    CommandVacant,
    Panic,
    Rally,
    FirstLoss,
    FirstHit,
    BattleEnded
};

struct FRegimentBattleMoment
{
    ERegimentBattleMomentKind Kind;
    battle::Tick Tick;
    FText Description;
};

struct FRegimentBattleDebriefMilestones
{
    TOptional<battle::Tick> FirstCrestControl;
    TOptional<battle::Tick> FirstReserveContact;
};

enum class ERegimentPersonalObjective : uint8 { None, Crest, Crossing };

struct FRegimentPersonalZone
{
    ERegimentPersonalObjective Kind = ERegimentPersonalObjective::None;
    float BankX = 0.f;
    float Y = 0.f;
    float HalfWidth = 0.f;
};

// Order also defines which events take precedence in the short chronicle.
enum class ERegimentPersonalMoment : uint8
{
    Death, Heroism, PanicAverted, StandardRecovered, StandardCaptured, ObjectiveHeld, Rally, EnemyDefeated, Spell, Order, Parry
};

struct FRegimentPersonalEpisode
{
    ERegimentPersonalMoment Kind;
    battle::Tick Tick;
    battle::RegimentId Regiment;
    FText Description;
    battle::HeroicDeed Deed = battle::HeroicDeed::None;
};

struct FRegimentPersonalCard
{
    static constexpr int32 ResolutePanicSaves = 2;
    battle::UnitId Unit;
    battle::RegimentId FirstRegiment;
    FText Name;
    FText Role;
    FText Regiment;
    TOptional<bool> bAliveAtEnd;
    battle::Tick PlayedTicks = 0;
    battle::Tick ObjectiveTicks = 0;
    int32 EnemyDefeats = 0;
    int32 Parries = 0;
    int32 PanicSaves = 0;
    int32 Rallies = 0;
    int32 StandardsRecovered = 0;
    int32 StandardsCaptured = 0;
    int32 SuccessfulSpells = 0;
    int32 VoiceOrders = 0;
    int32 CohortSize = 0;
    int32 CohortSurvivors = 0;
    TArray<FRegimentPersonalEpisode, TInlineAllocator<3>> Episodes;
};

struct FRegimentBattleReport
{
    FText Mission;
    FText ObjectiveResult;
    FText SideNames[2];
    FRegimentBattleCount Sides[2];
    TArray<FRegimentBattleReportRow> Rows;
    TArray<FRegimentBattleMoment> Moments;
    TArray<FRegimentPersonalCard> PersonalCards;
    ERegimentPersonalObjective PersonalObjective = ERegimentPersonalObjective::None;
    battle::BattleOutcome Outcome = battle::BattleOutcome::Running;
    int32 Winner = -1;
    uint64 ElapsedSeconds = 0;
};

class FRegimentBattleReportAccumulator
{
public:
    explicit FRegimentBattleReportAccumulator(const battle::World& World, FRegimentPersonalZone Zone = {});

    void RegisterArrivals(const battle::World& World);
    void PreparePossession(const battle::World& World, std::span<const battle::CommandEnvelope> Commands);
    void Observe(const battle::World& World, const battle::PersonalContribution* Contribution = nullptr,
        bool bCrestHeld = false);
    TOptional<FRegimentBattleReport> Finish(const battle::World& World,
        const FRegimentBattleDebriefMilestones& Milestones = {});

private:
    struct FCharacterIdentity
    {
        battle::RegimentId Regiment;
        FText Name;
        FText Role;
    };

    void ObserveOrderMoment(const battle::BattleEvent& Event);
    void RememberMoment(ERegimentBattleMomentKind Kind, battle::Tick Tick, int32 Row, const FText& Message);
    void BuildTimeline(const battle::World& World, const FRegimentBattleDebriefMilestones& Milestones);
    int32 RegisterCharacter(const battle::World& World, battle::UnitId Id);
    static FCharacterIdentity DescribeCharacter(const battle::World& World, const battle::UnitState& Unit);
    void ObservePersonalEvent(const battle::World& World, const battle::BattleEvent& Event, int32& PlayedCard);
    void ObservePersonalDeath(const battle::World& World, const battle::BattleEvent& Event,
        const battle::UnitState& Target);
    void ObservePersonalTick(const battle::World& World, const battle::PersonalContribution& Contribution, bool bCrestHeld);
    void FinishPersonalCards(const battle::World& World);

    FRegimentBattleReport Report;
    TMap<uint64, int32> RowsByRegiment;
    TMap<uint64, int32> RowsByUnit;
    TOptional<FRegimentBattleMoment> CombatMoments[int32(ERegimentBattleMomentKind::BattleEnded)];
    TSet<uint64> ConfirmedDeaths;
    TOptional<battle::Tick> ObservedTick;
    TMap<uint64, int32> CardsByUnit;
    TMap<uint64, FCharacterIdentity> PreparedIdentities;
    battle::Tick PreparedFromTick = 0;
    struct FPersonalAttack
    {
        battle::EventId Id;
        battle::Tick Due;
        int32 Card;
    };
    struct FPersonalSpell
    {
        battle::Tick Due;
        int32 Card;
    };
    TArray<FPersonalAttack, TInlineAllocator<8>> PersonalAttacks;
    TMap<uint64, FPersonalSpell> PersonalSpells;
    FRegimentPersonalZone PersonalZone;
    battle::UnitId PreviousControlled;
    TOptional<battle::Tick> CrossingSample;
    bool bCrossingWasClear = false;
    bool bFinished = false;
};

struct FRegimentPlayerStats
{
    uint64 Victories = 0;
    uint64 Defeats = 0;
    uint64 Draws = 0;
    uint64 ElapsedSeconds = 0;
    uint64 Fallen = 0;
    uint64 Eliminated = 0;

    uint64 Completed() const { return Victories + Defeats + Draws; }
    void Record(const FRegimentBattleReport& Report, int32 PlayerTeam);
    void Load(const FString& Path);
    bool Save(const FString& Path) const;
    static FString SavePath();
};
