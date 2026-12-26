#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MassEntityTypes.h"
#include "RegimentCommanderTraits.h"
#include "RegimentOfficerInput.h"
#include "UObject/StrongObjectPtr.h"
#include "RegimentBattleField.generated.h"

class ACameraActor;
class APlayerController;
class FRegimentMarchBoard;
class FRegimentOfficerSettings;
class SRegimentBattleHud;
class SWidget;
class UInstancedStaticMeshComponent;
class ULocalPlayer;
class UMaterialInterface;
class USkeletalMesh;
class UStaticMesh;
class UStaticMeshComponent;
enum class ERegimentBattleSpeed : uint8;
struct FKey;
struct FRegimentBattleSession;
struct FRegimentMissionRuntime;
struct FRegimentBattleNotice;
struct FRegimentBattleCrisisCard;
namespace RegimentSiegePotential { struct FView; }
namespace battle { enum class MagicSchool : uint8; enum class SpellKind : uint8; enum class SpellBoost : uint8; enum class SpellOption : uint8; struct ManualFieldGunAim; }
namespace battle { enum class OfficerOrderAction : uint8; struct BattleEvent; struct RegimentStandardState; struct UnitState; }

namespace battle { struct Obstacle; struct TerrainHill; struct PersonalContribution; struct World; }

struct FRegimentOfficerMap
{
    FVector Origin;
    FVector2D HalfExtentMeters;
    FVector OfficerLocation;
    TConstArrayView<battle::Obstacle> Terrain;
    const battle::TerrainHill* Hill = nullptr;
};

struct FRegimentVoiceOrderRow
{
    FText Status;
    bool bReady = false;
    bool bActive = false;
};

struct FRegimentStandardPickupOffer
{
    uint64 Actor = 0;
    uint64 Bearer = 0;
    FText Label;
};

enum class ERegimentBattleStatus : uint8
{
    Preparing, FormingUp, Running, BlueWon, OrangeWon, Draw, Failed
};

struct FRegimentBattleHudState
{
    FText BlueFaction;
    FText OrangeFaction;
    int32 BlueAlive = 0;
    int32 OrangeAlive = 0;
    int32 BlueStarting = 0;
    int32 OrangeStarting = 0;
    uint64 ElapsedSeconds = 0;
    ERegimentBattleStatus Status = ERegimentBattleStatus::Preparing;
};

enum class ERegimentPlayerOrder : uint8
{
    Line, Column, Hold, Attack, Withdraw, Skirmishers, Follow, NextRegiment, Release,
    Maneuver, GroupManeuver, Pace, HoldLine, Brace, Pursue, Cover, FireSector, CommandHold, WingHold,
    Wedge, Square, Testudo, Circle,
    RankAuto, RankRanged, RankMelee, CommandAttackNearest, MeleeAssault, NarrowFrontage, WidenFrontage, FollowRearRank,
    MoveToFirePosition, FireScreen, FireArea, FireAtWill, ConserveFire, CeaseFire, ClearFireTarget,
    DeployBattery, LimberBattery, Rally, ResumeInitiative,
    GroupLine, GroupFocusFire, GroupAssault, GroupAssaultAdvance, GroupAssaultWait, GroupFlankLeft, GroupFlankRight, GroupReserve, GroupCommitReserve,
    GroupWithdraw, GroupAttackNearest,
    GeneralAdvanceLine, GeneralDefend, GeneralMainAttack, GeneralReinforce, GeneralWithdraw, GeneralAllAdvance,
    StaffRelease, StaffRetry, OpenOrder,
    NextWallPost, ReinforceWall, AscendFortress, DescendFortress,
    ClaimSiegeLadder, RaiseSiegeLadder, ClaimSiegeRam, StrikeSiegeGate, AttackSiegeSegment,
    Avalanche, FlightGround, FlightLow, FlightHigh, NextArmyGroup, ArmyGroupHold, ArmyGroupAttackNearest,
    TacticalPlan, TacticalHold, TacticalAttack, TacticalWithdraw, TacticalLeadFront, TacticalLeadRear
};

enum class ERegimentOrderTarget : uint8 { None, Enemy, Point, Frontage };

constexpr ERegimentOrderTarget RegimentOrderTarget(ERegimentPlayerOrder Order)
{
    using O = ERegimentPlayerOrder;
    using Target = ERegimentOrderTarget;
    switch (Order)
    {
    case O::Attack: case O::FireScreen: case O::MeleeAssault: case O::Pursue:
    case O::GroupFocusFire: case O::GroupAssault: case O::GroupAssaultAdvance: case O::GroupAssaultWait:
    case O::GroupFlankLeft: case O::GroupFlankRight: case O::GeneralMainAttack:
        return Target::Enemy;
    case O::FireArea: case O::Cover: case O::Withdraw: case O::GroupLine: case O::GroupWithdraw:
    case O::AttackSiegeSegment:
    case O::GeneralAdvanceLine: case O::GeneralDefend: case O::GeneralReinforce:
    case O::GeneralWithdraw: case O::GeneralAllAdvance:
        return Target::Point;
    case O::Maneuver: case O::MoveToFirePosition: case O::GroupManeuver:
        return Target::Frontage;
    default:
        return Target::None;
    }
}

constexpr ERegimentPlayerOrder RegimentHigherManeuverShortcut(int32 CommandTier)
{
    return CommandTier == 3 ? ERegimentPlayerOrder::GeneralAdvanceLine : ERegimentPlayerOrder::GroupManeuver;
}

constexpr bool RegimentUsesOrderOverview(int32 CommandTier, ERegimentPlayerOrder Order)
{
    const auto Target = RegimentOrderTarget(Order);
    return CommandTier == 3 && (Target == ERegimentOrderTarget::Point || Target == ERegimentOrderTarget::Frontage || Order == ERegimentPlayerOrder::GeneralMainAttack);
}

constexpr int32 RegimentOrderCommandTier(ERegimentPlayerOrder Order)
{
    using O = ERegimentPlayerOrder;
    if (Order >= O::GroupLine && Order <= O::GroupAttackNearest)
        return 2;
    if ((Order >= O::GeneralAdvanceLine && Order <= O::GeneralAllAdvance) ||
        Order == O::ArmyGroupHold || Order == O::ArmyGroupAttackNearest)
        return 3;
    return 0;
}

constexpr bool IsRegimentRankOrder(ERegimentPlayerOrder Order)
{
    return Order >= ERegimentPlayerOrder::RankAuto && Order <= ERegimentPlayerOrder::RankMelee;
}

constexpr uint8 RegimentSpecialFormationBit(ERegimentPlayerOrder Order)
{
    switch (Order)
    {
    case ERegimentPlayerOrder::Wedge: return 1;
    case ERegimentPlayerOrder::Square: return 2;
    case ERegimentPlayerOrder::Testudo: return 4;
    case ERegimentPlayerOrder::Circle: return 8;
    case ERegimentPlayerOrder::OpenOrder: return 16;
    case ERegimentPlayerOrder::Avalanche: return 32;
    default: return 0;
    }
}

enum class ERegimentFieldLineKind : uint8
{
    Route, Blocked, Front, Fire, FireBlocked, FireFriendly, FireMelee, FireRisk,
    Pending, Heading, BlockedFront, BlockedHeading, Conflict, ArtillerySector, ArtilleryForecast,
    OrderRecipient, OrderTarget
};

struct FRegimentFieldLine
{
    FVector From;
    FVector To;
    ERegimentFieldLineKind Kind;
};

struct FRegimentFieldCard
{
    uint64 Id = 0;
    uint64 Command = 0;
    FText Name;
    FText Activity;
    FText OrderWarning;
    FText FlagState;
    FVector Location = FVector::ZeroVector;
    int32 Living = 0;
    int32 Starting = 0;
    int32 Morale = 0;
    TOptional<int32> Cohesion;
    int32 Fatigue = 0;
    int32 Ammo = 0;
    int32 Mana = 0;
    int32 ManaCap = 0;
    int32 LanternMana = 0;
    int32 LanternManaCap = 0;
    bool bMagic = false;
    bool bShaman = false;
    bool bCanEnterOfficer = false;
    bool bInCommand = false;
    bool bTemporaryCommand = false;
    bool bFiniteAmmo = false;
    bool bArtillery = false;
    bool bMounted = false;
    bool bDisordered = false;
    bool bWithdrawing = false;
    bool bContact = false;
};

enum class ERegimentFollowStatus : uint8 { Off, Active, Melee, Panic, Deploying };
enum class ERegimentFollowMode : uint8 { None, OfficerInFront, OfficerAtRear, JoinInfantry, LeaveInfantry };
enum class ERegimentOrderDelivery : uint8
{
    None, Queued, InTransit, Paused, Executing, Complete, Unapplied, AwaitingCourier, Delivered, Blocked
};

struct FRegimentOrderPresentation
{
    ERegimentFollowStatus Follow = ERegimentFollowStatus::Off;
    ERegimentFollowMode FollowMode = ERegimentFollowMode::None;
    ERegimentOrderDelivery Delivery = ERegimentOrderDelivery::None;
    uint64 OrderId = 0;
    bool bCourier = false;
    bool bCanSetRanks = false;
    ERegimentPlayerOrder RankOrder = ERegimentPlayerOrder::RankAuto;
    FText RankActivity;
    FText Recipient;
    FText Action;
    FText OrderDetail;
    FText Activity;
};

enum class ERegimentOfficerCombatCue : uint8
{
    None, Hit, Armour, Miss, Blocked, Parried, ArrowDodged, Wounded, PerfectParry, Shove
};

enum class ERegimentContextHint : uint8 { None, Maneuver, Enemy, OutsideSignal };

struct FRegimentMagicHudSpell
{
    FText Name;
    FText Details;
    int32 ManaCost = 0;
    FText Range;
    FText Effect;
    bool bNeedsCircle = false;
    bool bHasMana = false;
};

struct FRegimentMagicCooldown
{
    FVector Location;
    float Progress = 0.f;
};

struct FRegimentSpellStatus
{
    FVector Location;
    TArray<FText, TInlineAllocator<2>> Names;
};

struct FRegimentMagicCastResult
{
    FText Title;
    FText Roll;
    bool bSucceeded = false;
};

enum class ERegimentMagicPicker : uint8 { Closed, Schools, Spells, Recent };

struct FRegimentMagicPickerEntry
{
    FText Name;
    FText Detail;
    bool bEnabled = true;
};

struct FRegimentPersonalCombatHudState
{
    bool bEligible = false;
    bool bCharging = false;
    bool bHeavyReady = false;
    bool bDodgeReady = false;
    bool bShoveReady = false;
    bool bCryReady = false;
    bool bPerfectGuard = false;
    bool bGuardRepress = false;
    float Charge = 0.f;
    float StrikeWait = 0.f;
    float ParryWait = 0.f;
    float DodgeWait = 0.f;
    float ShoveWait = 0.f;
    float CryWait = 0.f;
    float CryActive = 0.f;
    float Counter = 0.f;
};

struct FRegimentArmyGroup
{
    uint64 Node = 0;
    FText Name;
    FText Sector;
    FText Status;
    FText Strength;
    int32 Living = 0;
    int32 Losses = 0;
    int32 Morale = 0;
    bool bAvailable = false;
};

struct FRegimentOfficerHudState
{
    TArray<FRegimentArmyGroup> ArmyGroups;
    uint64 SelectedArmyGroup = 0;
    const FRegimentArmyGroup* FindArmyGroup(uint64 Node) const
    {
        return ArmyGroups.FindByPredicate([Node](const auto& Group) { return Group.Node == Node; });
    }

    bool bMage = false;
    bool bTimeSpellBook = false;
    static constexpr int32 SpellsPerPage = 3;
    int32 MagicPage = 0;
    int32 MagicPageCount = 0;
    int32 Mana = 0;
    int32 ManaCap = 0;
    int32 LanternMana = 0;
    int32 LanternManaCap = 0;
    TOptional<int32> ManaCycleSeconds;
    FText ManaPoolName;
    FText MagicSchoolStatus;
    FText MagicSchoolName;
    TArray<FRegimentMagicHudSpell> MagicSpells;
    FText MagicTarget;
    FText MagicActivity;
    FText MagicRoll;
    FText MagicCircleStatus;
    bool bMagicCircle = false;
    ERegimentMagicPicker MagicPicker = ERegimentMagicPicker::Closed;
    bool bMagicPickerCanGoBack = false;
    uint32 MagicPickerRevision = 0;
    FText MagicPickerTitle;
    TArray<FRegimentMagicPickerEntry> MagicPickerEntries;
    FText PreparedMagic;
    FText PreparedMagicDetails;
    int32 PreparedPowerMana = 0;
    int32 PreparedRangeMana = 0;
    int32 PreparedExtraMana = 0;
    int32 PreparedAreaMana = 0;
    bool bCanBoostLength = false;
    bool bCanBoostWidth = false;
    battle::SpellKind PreparedSpellKind{};
    battle::SpellOption PreparedOption{};
    bool bCanBoostPower = false;
    bool bCanBoostRange = false;
    bool bCanCastOnSelf = false;
    bool bChoosingMagicDestination = false;
    bool bChoosingMagicDirection = false;
    bool bActive = false;
    bool bCanPossess = false;
    bool bCanCommand = false;
    bool bCanRetryDispatch = false;
    bool bCanReinforceSector = false;
    bool bAdditionalRegiments = false;
    bool bFortress = false;
    bool bWallPost = false;
    bool bNearbyWallPost = false;
    bool bCanReinforceWall = false;
    bool bCanAscendFortress = false;
    bool bCanDescendFortress = false;
    bool bOnFortressWall = false;
    bool bLadderInUse = false;
    FText FortressStatus;
    bool bSiegeAttacker = false;
    bool bCanClaimLadder = false;
    bool bCanRaiseLadder = false;
    bool bCanClaimRam = false;
    bool bCanStrikeGate = false;
    bool bCatapult = false;
    bool bPlanning = false;
    bool bBattery = false;
    bool bFlightCapable = false;
    bool bTimeSkiff = false;
    int32 DragonTorsoLimit = 0;
    int32 DragonWoundCounts[5] = {};
    int32 DragonBreaths = 0;
    FText DragonBreathState;
    int32 DragonBreathCapacity = 0;
    float DragonHeight = 0.f;
    ERegimentPlayerOrder FlightOrder = ERegimentPlayerOrder::FlightGround;
    bool bFieldBattery = false;
    bool bCanLimberBattery = false;
    bool bBatteryLimbered = false;
    bool bRangedRegiment = false;
    bool bCanDeploySkirmishers = false;
    ERegimentPlayerOrder FireMode = ERegimentPlayerOrder::FireAtWill;
    FText TargetInstruction;
    FText TargetPreview;
    FText StaffOrderStatus;
    FText FireActivity;
    FText BatteryActivity;
    FText ChargeActivity;
    bool bFirstPerson = true;
    bool bAttackReady = true;
    bool bParryReady = true;
    bool bParryActive = false;
    bool bIncomingArrow = false;
    FRegimentPersonalCombatHudState PersonalCombat;
    ERegimentOfficerCombatCue CombatCue = ERegimentOfficerCombatCue::None;
    ERegimentContextHint ContextHint = ERegimentContextHint::None;
    FText CombatText;
    TOptional<FVector> AimPoint;
    TOptional<FVector> ImpactPoint;
    TOptional<float> HealthFraction;
    FText Pace;
    FRegimentOrderPresentation Order;
    FText Officer;
    FText CommandTitle;
    FText CommandScope;
    FText PresenceSummary;
    FText PresenceDetails;
    FText PresencePosition;
    FText PresenceEffects;
    FText AdjutantStatus;
    FText AdjutantDonor;
    bool bCanRequestAdjutant = false;
    FText StaffLink;
    FText StaffLinkDetails;
    bool bStaffLinkLimited = false;
    FText SignalStatus;
    FText SignalWarning;
    FText SignalSupport;
    FText IncomingOrderAction;
    FText IncomingOrderSender;
    bool bTemporaryCommand = false;
    TArray<FRegimentCommanderTrait> Traits;
    FText TacticalSkill;
    FText FieldGunStatus;
    FText FieldGunName;
    FText FieldGunDetails;
    TOptional<FVector> FieldGunAimPoint;
    bool bOperatingFieldGun = false;
    FText RankIcon;
    TWeakObjectPtr<class UTexture2D> Portrait;
    int32 CommandTier = 1;
    FText Regiment;
    FText RegimentCondition;
    FText Formation;
    uint8 SpecialFormations = 0;
    uint8 ActiveSpecialFormation = 0;
    FText Notice;
};

struct FRegimentDecisionHudEntry
{
    uint64 Node = 0;
    uint64 Parent = 0;
    uint64 Regiment = 0;
    uint64 Commander = 0;
    int32 Team = 0;
    int32 Skirmishers = 0;
    int32 MeleeRegiments = 0;
    bool bGeneral = false;
    bool bPreferOrderState = false;
    bool bCanDetach = false;
    bool bCanRally = false;
    bool bIndividualMage = false;
    bool bSkirmishersEnabled = false;
    bool bSkirmisherOrderQueued = false;
    FText Name;
    FText CommanderName;
    FText Duty;
    TArray<FRegimentCommanderTrait> Traits;
    FText TacticalSkill;
    FString RankIcon;
    TWeakObjectPtr<class UTexture2D> Portrait;
    int32 CommandTier = 1;
    FText State;
    FText Action;
    FText Contact;
    FText Intel;
    FText Detail;
};

struct FRegimentBattleSessionDeleter
{
    void operator()(FRegimentBattleSession* Session) const;
};
struct FRegimentMissionDeleter
{
    void operator()(FRegimentMissionRuntime* Mission) const;
};
struct FRegimentMarchBoardDeleter
{
    void operator()(FRegimentMarchBoard* Board) const;
};

USTRUCT()
struct FRegimentBattleUnitFragment : public FMassFragment
{
    GENERATED_BODY()

    uint64 CoreUnitId = 0;
    uint64 CoreRegimentId = 0;
};

UCLASS()
class REGIMENTBATTLERUNTIME_API ARegimentBattleField : public AActor
{
    GENERATED_BODY()

public:
    ARegimentBattleField();
    virtual ~ARegimentBattleField() override;
    virtual void Tick(float DeltaSeconds) override;

    const FRegimentBattleHudState& GetHudState() const { return HudState; }
    TConstArrayView<FRegimentBattleNotice> GetBattleNotices() const;
    TConstArrayView<FRegimentFieldLine> GetFieldLines() const;
    TConstArrayView<FRegimentFieldLine> GetArtilleryLines() const;
    TConstArrayView<FVector> GetArtillerySector() const;
    const RegimentSiegePotential::FView* GetSiegePotentialView() const;
    bool IsSiegePotentialMapOpen() const;
    TConstArrayView<FRegimentFieldCard> GetRegimentCards() const;
    uint64 GetSelectedRegimentCard() const;
    uint64 GetActiveCrisisRegiment() const;
    TOptional<FRegimentOfficerMap> GetOfficerMap() const;
    bool CanSelectBattleMarker() const;
    void SelectRegimentCard(uint64 Id, bool bFollowCamera = false);
    uint64 GetCameraRegiment() const;
    void StopFollowingRegiment();
    void EnterRegimentCardOfficer(uint64 Id);
    bool IsCardOfficerQueued(uint64 Id) const;
    uint64 GetBattleNoticeTick() const;
    bool IsBattlePaused() const;
    ERegimentBattleSpeed GetBattleSpeed() const;
    void ToggleBattlePause();
    bool CanRequestDefeat() const;
    bool IsConfirmingDefeat() const;
    void RequestDefeat();
    void CancelDefeat();
    void ConfirmDefeat();
    void SetBattleSpeed(ERegimentBattleSpeed Speed);
    void RequestBattleRestart();
    void RequestMissionSetup();
    bool CanReturnToMissionSetup() const;
    bool HasMissionReserve() const;
    bool CanIntroduceReserve() const;
    void IntroduceReserve();
    FText GetMissionName() const;
    FText GetMissionObjectiveText() const;
    FText GetMissionReport() const;
    bool GetMissionMarker(FVector& Center, TArray<FVector>& Outline, FLinearColor& Tint) const;
    TConstArrayView<FRegimentDecisionHudEntry> GetDecisionEntries() const;
    bool ProjectCommander(uint64 UnitId, FVector2D& Normalized) const;
    void ToggleSkirmishers(uint64 NodeId);
    void RallyRegiment(uint64 NodeId);
    const FRegimentOfficerHudState& GetOfficerControlState() const { return OfficerHudState; }
    const FRegimentDecisionHudEntry* GetPendingOfficerPreview() const;
    bool OfficerCommandsOpen() const { return OfficerInput.bCommandsOpen; }
    void ToggleOfficerCommands();
    void IssueVoiceOrder(battle::OfficerOrderAction Action);
    FRegimentVoiceOrderRow GetVoiceOrderRow(battle::OfficerOrderAction Action) const;
    FText GetHeroNotice() const;
    FText GetHeroEraTip() const;
    FText GetVoiceOrderCue() const;
    FText GetVoiceOrderRange() const;
    FRegimentStandardPickupOffer GetStandardPickupOffer() const;
    bool IsStandardPickupCursorVisible() const;
    void ClickStandardPickup(uint64 ExpectedActor, uint64 ExpectedBearer);
    void ToggleOfficerView();
    static FKey OfficerSpellShortcut(int32 SpellIndex);
    void CastOfficerSpell(int32 SpellIndex);
    void ChangeOfficerSpellPage(int32 Delta);
    FText GetOfficerSpellTargetPreview(int32 SpellIndex) const;
    void ToggleMagicPicker(bool bRecent);
    void ChooseMagicPickerEntry(int32 Index);
    void BackMagicPicker();
    void CloseMagicPicker();
    void CastPreparedMagicOnSelf();
    void AdjustPreparedMagicBoost(battle::SpellBoost Boost);
    void ChoosePreparedTimeOption(battle::SpellOption Option);
    FRegimentMagicCastResult GetMagicCastResult() const;
    void GatherMagicCooldowns(TArray<FRegimentMagicCooldown, TInlineAllocator<16>>& Cooldowns) const;
    TConstArrayView<FRegimentSpellStatus> GetSpellStatuses() const;
    bool CanPossessOfficer(uint64 NodeId) const;
    void PossessOfficer(uint64 NodeId = 0);
    const FRegimentBattleCrisisCard* GetBattleCrisisCard() const;
    FText GetBattleCrisisDestination() const;
    bool HasBattleCrisisCursor() const;
    bool CanUseBattleCrisisAction() const;
    void AcceptBattleCrisis(uint64 Revision, uint64 Officer);
    bool IsChoosingOfficer() const;
    void OpenOfficerPicker(uint64 FocusNode = 0);
    uint32 GetOfficerPickerRevision() const { return OfficerPickerRevision; }
    uint64 GetPreferredOfficerNode() const { return PreferredOfficerNode; }
    void CloseOfficerPicker();
    void ChooseOfficer(uint64 NodeId);
    void SelectArmyGroup(uint64 Node);
    void IssueOfficerOrder(ERegimentPlayerOrder Order);
    bool UsesTacticalCommand() const;
    const battle::World* GetTacticalWorld() const;
    bool HasTacticalDraft() const;
    void ConfirmTacticalDraft();
    void CancelTacticalDraft();
    void FlipTacticalFront();
    void SetTacticalReserveMode(bool bEnabled);
    bool IsOfficerOrderVisible(ERegimentPlayerOrder Order) const;
    FText GetStaffOrderPreview(ERegimentPlayerOrder Order) const;
    void RequestArmyAdjutant();
    void SetStationaryThreatFacing(bool bEnabled);
    bool HasPlayerMagicCircle(bool bDeath) const;
    void SetMagicCircleAutomation(bool bManualPower, bool bDeathApproach);

    UPROPERTY(EditInstanceOnly, Category = "Battle")
    TObjectPtr<ACameraActor> OverviewCamera;

    UPROPERTY(EditInstanceOnly, Category = "Battle")
    TObjectPtr<USkeletalMesh> SwordsmanMesh;

    UPROPERTY(EditInstanceOnly, Category = "Battle")
    TObjectPtr<USkeletalMesh> ArcherMesh;

    UPROPERTY(EditInstanceOnly, Category = "Battle")
    TObjectPtr<USkeletalMesh> CaptainMesh;

    UPROPERTY(EditAnywhere, Category = "Battle|Figures")
    TObjectPtr<UStaticMesh> SwordsmanWeapon;

    UPROPERTY(EditAnywhere, Category = "Battle|Figures")
    TObjectPtr<UStaticMesh> CaptainWeapon;

    UPROPERTY(EditAnywhere, Category = "Battle|Figures")
    TObjectPtr<USkeletalMesh> ArcherWeapon;

    UPROPERTY(EditAnywhere, Category = "Battle|Figures")
    TObjectPtr<UMaterialInterface> BlueFigureMaterial;

    UPROPERTY(EditAnywhere, Category = "Battle|Figures")
    TObjectPtr<UMaterialInterface> OrangeFigureMaterial;

    UPROPERTY(EditAnywhere, Category = "Battle|Figures")
    TObjectPtr<UMaterialInterface> WeaponMaterial;

    UPROPERTY(VisibleAnywhere, Category = "Battle")
    TObjectPtr<UInstancedStaticMeshComponent> BlueMarkers;

    UPROPERTY(VisibleAnywhere, Category = "Battle")
    TObjectPtr<UInstancedStaticMeshComponent> OrangeMarkers;

    UPROPERTY(VisibleAnywhere, Category = "Battle|Figures")
    TObjectPtr<UInstancedStaticMeshComponent> ArrowVisuals;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    void StartAdmittedGameplay();
    bool StartBattle();
    void ClearBattle();
#if WITH_DEV_AUTOMATION_TESTS
    friend class FRegimentCommandDeskTest;
    friend class FRegimentTacticalControllerTest;
    friend class FRegimentFireWallLifecycleTest;
    friend class FRegimentFieldCardPresentationTest;
    friend class FRegimentVoiceOrdersInputContextTest;
    friend class FRegimentTutorialStationTest;
    friend class FRegimentTutorialSkillsTest;
    friend class FRegimentVoluntaryDefeatTest;
    friend class FRegimentOfficerShieldViewTest;
    friend class FRegimentMergonAmbushOrderTest;
    friend struct FRegimentCrisisAutomationFixture;
#endif
    void AttachHud();
    void RemoveHud();
    FVector GetBattleOrigin() const;
    bool AdvanceBattleSimulation(float DeltaSeconds);
    void PresentBattleSimulation(float DeltaSeconds, bool bTickOverviewCamera, bool bFallenModeChanged);
    bool PresentFrame();
    void RefreshDecisionEntries();
    void RefreshMagicPicker(ERegimentMagicPicker Mode, bool bSkipSingleSchool = false);
    void SelectOfficerSpell(battle::SpellKind Spell);
    bool TryCastOfficerSpell(battle::SpellKind Spell, const APlayerController* TacticalController = nullptr,
        bool bExplicitSelf = false);
    void UpdatePreparedMagic();
    void ClearPreparedMagic();
    void ProcessOfficerInput();
    void UpdateSiegePotential();
    void ProcessOfficerInput(APlayerController* Controller, const FRegimentOfficerSettings& Bindings, bool bViewportFocused);
    const battle::RegimentStandardState* StandardPickupTarget() const;
    void QueueStandardPickup(uint64 ExpectedActor = 0, uint64 ExpectedBearer = 0);
    FText VoiceOrderInputBlocker() const;
    void UpdateVoiceOrderReadiness();
    void ObserveVoiceOrder(const battle::BattleEvent& Event);
    void UpdateVoiceOrderRelays();
    void CancelOfficerTarget();
    void OnOfficerPossessionQueued();
    bool HasBattleCrisisContext() const;
    bool IsPointerOverBattleCrisis() const;
    void ObserveBattleCrisis();
    void ShowOfficerNotice(FText Notice);
    void QueueOfficerMotion();
    void UpdateOfficerCamera(float DeltaSeconds);
    bool IsGeneralOrderOverview() const;
    bool IsOfficerTacticalOverview() const;
    void UpdateOfficerViewBlade(ACameraActor& Camera, double Swing);
    void UpdateOfficerViewShield(ACameraActor& Camera, const battle::UnitState& Officer, const FVector& Deflection);
    bool UpdateOfficerCombatEvents();
    void UpdateManeuverInput(APlayerController& Controller);
    void UpdateTacticalStaffInput(APlayerController& Controller);
    void StartTacticalOrder(ERegimentPlayerOrder Order);
    bool CanEditTacticalOrder() const;
    void RefreshRegimentCards();
    void RestoreOfficerCamera();
    void ObserveMissionOutcome(const battle::PersonalContribution* Contribution);
    void SetOfficerMouseCapture(bool bCapture);
    bool CanDirectControlOfficer() const;
    void ClearOfficerDirectInput();
    void QueueOfficerActions(float AimYaw, bool bDirect);
    void QueuePersonalOfficerActions(bool bDirect);
    bool CanUsePersonalOfficerInput() const;
    bool CanUsePersonalOfficerInput(bool bViewportFocused) const;
    void SuspendPersonalOfficerInput();
    battle::ManualFieldGunAim ReadOfficerGunAim() const;
    void LeaveFieldGun();
    void UpdateArtilleryAim(float DeltaSeconds, const ACameraActor& Camera);
    int32 CountFigures() const;
    int32 CountValidEntities() const;
    int32 CountMatchingPoses() const;
    FTransform ReadUnitTransform(uint64 UnitId) const;

    TUniquePtr<FRegimentBattleSession, FRegimentBattleSessionDeleter> Session;
    TUniquePtr<FRegimentMissionRuntime, FRegimentMissionDeleter> Mission;
    TUniquePtr<FRegimentMarchBoard, FRegimentMarchBoardDeleter> StandaloneBoard;
    bool bGameplayStarted = false;
    bool bUsedLaunchArguments = false;
    TOptional<uint64> PresentedTick;
    FRegimentBattleHudState HudState;
    FRegimentOfficerHudState OfficerHudState;
    TArray<battle::MagicSchool> MagicPickerSchools;
    TArray<battle::SpellKind> MagicPickerSpells;
    TArray<battle::SpellKind> RecentMagicSpells;
    TOptional<battle::MagicSchool> SelectedMagicSchool;
    TOptional<battle::MagicSchool> PresentedMagicSchool;
    TOptional<battle::SpellKind> PreparedSpell;
    int32 PreparedPowerExtraMana = 0;
    int32 PreparedRangeExtraMana = 0;
    int32 PreparedAreaExtraMana = 0;
    battle::SpellBoost PreparedAreaBoost{};
    uint32 OfficerPickerRevision = 0;
    uint64 PreferredOfficerNode = 0;
    uint64 PossessedOfficer = 0;
    uint64 SelectedOfficerRegiment = 0;
    uint64 StaffSelection() const;
    void RefreshArmyGroups();
    float OfficerNoticeSeconds = 0.f;
    float OfficerCueSeconds = 0.f;
    float OfficerAimSeconds = 0.f;
    double OfficerGuardAlpha = 0.0;
    TWeakObjectPtr<ACameraActor> OfficerCamera;
    TWeakObjectPtr<UStaticMeshComponent> OfficerViewBlade;
    TWeakObjectPtr<AActor> PreviousBattleView;
    FIntVector OfficerMotionTap{0, 0, 0};
    FRegimentOfficerInput OfficerInput;
    bool bOfficerMouseCaptured = false;
    bool bOfficerRunTap = false;
    bool bOfficerPresentationDirty = false;
    double OfficerCameraYaw = 0.0;
    double OfficerCameraPitch = -13.0;
    double OfficerCameraDistance = 365.0;
    double OfficerCameraZoom = 365.0;
    FVector OfficerCameraPivot = FVector::ZeroVector;
    TSharedPtr<SRegimentBattleHud> BattleHud;
    uint64 BattleCrisisRevision = 0;
    TWeakObjectPtr<ULocalPlayer> HudPlayer;
    // Runtime rendering resource, outside the serialized battlefield actor layout.
    TStrongObjectPtr<UMaterialInterface> FigurePartMaterial;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> BlueMarkerMaterial;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> OrangeMarkerMaterial;
    UPROPERTY()
    TObjectPtr<UStaticMesh> StaffBlock;
    UPROPERTY()
    TObjectPtr<UStaticMesh> StaffCylinder;
    UPROPERTY()
    TObjectPtr<UStaticMesh> SpearPoint;

    UPROPERTY(Transient)
    TObjectPtr<UStaticMesh> ProjectileSphere;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> TimberMaterial;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> FactionMaterials[2];

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> AncientFigureMaterials[2];
    bool bRestartRequested = false;
    bool bSetupRequested = false;
    bool bCameraApplied = false;
    bool bSmokeRun = false;
};
