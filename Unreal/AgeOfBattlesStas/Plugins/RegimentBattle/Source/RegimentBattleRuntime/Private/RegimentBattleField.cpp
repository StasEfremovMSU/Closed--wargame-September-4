#include "RegimentBattleField.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Algo/AllOf.h"
#include "Algo/Find.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/BitArray.h"
#include "ConvexVolume.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/PlatformMisc.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Mass/EntityFragments.h"
#include "MassCommandBuffer.h"
#include "MassCommands.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "UObject/Package.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Misc/CommandLine.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "RegimentBattleOpening.h"
#include "RegimentBattleTrace.h"
#include "RegimentStepWorker.h"
#include "RegimentVisualClock.h"
#include "Serialization/MemoryReader.h"
#include "HAL/PlatformProcess.h"
#include "RegimentGroupPolicy.h"
#include "RegimentBattleGround.h"
#include "RegimentBattleCrisisPresentation.h"
#include "RegimentAncientFigures.h"
#include "RegimentFantasyCreatures.h"
#include "RegimentEraCatalog.h"
#include "RegimentHillPresentation.h"
#include "RegimentPalaepaphosEarthworks.h"
#include "RegimentBattleNotices.h"
#include "RegimentFieldFeedback.h"
#include "RegimentHeroism.h"
#include "RegimentBattleAudio.h"
#include "RegimentLocalVoice.h"
#include "RegimentVoiceOrdersPresentation.h"
#include "RegimentVoiceOrderSupport.h"
#include "RegimentSmokePresentation.h"
#include "RegimentMarchBoard.h"
#include "RegimentMissionRuntime.h"
#include "RegimentMissionScenario.h"
#include "RegimentMissionProgress.h"
#include "RegimentOnlineSession.h"
#include "RegimentMusicians.h"
#include "RegimentStandardPresentation.h"
#include "RegimentBattlePlayback.h"
#include "RegimentFigureAppearance.h"
#include "RegimentFigureRig.h"
#include "RegimentFigureIdle.h"
#include "RegimentFigureEquipment.h"
#include "RegimentFieldGunFigure.h"
#include "RegimentFieldScenery.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#endif
#include "RegimentFigureLod.h"
#include "RegimentFallenPresentation.h"
#include "RegimentFallenArchive.h"
#include "RegimentArtilleryCameraKick.h"
#include "RegimentInstanceUpdates.h"
#include "RegimentOfficerOrders.h"
#include "RegimentDirectPossession.h"
#include "RegimentSiegePresentation.h"
#include "RegimentStaffOrders.h"
#include "RegimentCommanderProfiles.h"
#include "Engine/Texture2D.h"
#include "RegimentTacticalKnowledge.h"
#include "RegimentOfficerSettings.h"
#include "RegimentPersonalCombat.h"
#include "battle/PersonalCombat.h"
#include "UnrealClient.h"
#include "RegimentContextHints.h"
#include "RegimentOfficerView.h"
#include "RegimentPerfCapture.h"
#include "RegimentSpellStatuses.h"
#include "SceneView.h"
#include "RegimentTacticalSpellTarget.h"
#include "SRegimentBattleHud.h"
#include "StaticMeshAttributes.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/App.h"
#include "Layout/Children.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "GameFramework/PlayerInput.h"
#include "InputKeyEventArgs.h"
#include "Rendering/DrawElements.h"
#include "SRegimentFieldOverlay.h"
#include "SRegimentOfficerPicker.h"
#include "StaticMeshResources.h"
#include "Widgets/SWindow.h"
#endif
#include "UObject/ConstructorHelpers.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SViewport.h"
#include "RegimentSiegePotential.h"

THIRD_PARTY_INCLUDES_START
#include "battle/AirClearance.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/FieldPotential.h"
#include "battle/Magic.h"
#include "battle/MagicCircle.h"
#include "battle/OfficerPresence.h"
#include "battle/RegimentStandards.h"
#include "battle/Simulation.h"
#include "RegimentMagicEffects.h"
#include "RegimentMagicLabels.h"
#include "RegimentMagicRingEffects.h"
#include "RegimentMagicRingCamera.h"
#include "battle/Snapshot.h"
#include "battle/Terrain.h"
#include "battle/command/Services.h"
#include <sstream>
THIRD_PARTY_INCLUDES_END

#include "RegimentAreaSpellPresentation.inl"

DEFINE_LOG_CATEGORY_STATIC(LogRegimentBattle, Log, All);

#define LOCTEXT_NAMESPACE "RegimentBattle"

namespace
{
constexpr double OfficerDefaultCameraPitch = -13.0;
constexpr double MagicCircleCameraPitch = -24.0;
constexpr double MagicCircleCameraDistance = 570.0;
constexpr double DragonCameraDistance = 1250.0;
constexpr double DragonCameraPitch = -24.0;
using RegimentMagicLabels::BrokenMagicCircleName;
using RegimentMagicLabels::MagicCircleName;
using RegimentMagicLabels::MagicSchoolName;

FText PresenceValue(float Rate, bool bSigned = true, bool bMoralePoints = false)
{
    FNumberFormattingOptions Format;
    Format.SetMaximumFractionalDigits(1);
    const float Magnitude = FMath::Abs(Rate);
    const float Shown = FMath::Max(.001f, FMath::FloorToFloat(Magnitude * 1000.f) / 1000.f);
    auto Text = bMoralePoints
        ? FText::Format(LOCTEXT("PresenceMoralePoints", "{0} п. п."), FText::AsNumber(Shown * 100.f, &Format))
        : FText::AsPercent(Shown, &Format);
    if (Magnitude < .001f)
        Text = FText::Format(LOCTEXT("PresenceLessThan", "<{0}"), Text);
    return !bSigned ? Text
        : FText::Format(Rate < 0.f ? LOCTEXT("PresenceNegative", "−{0}") : LOCTEXT("PresencePositive", "+{0}"), Text);
}

void DescribeOfficerPresence(const battle::OfficerPresenceDisplay& Display, FRegimentOfficerHudState& State)
{
    using Position = battle::OfficerPresencePosition;
    FText PositionText;
    FText Title;
    FText Benefit = LOCTEXT("PresenceResponseShort", "отклик {0}");
    const float* Primary = &Display.order_response;
    switch (Display.position)
    {
    case Position::Rear:
        Title = LOCTEXT("PresenceRearTitle", "Личное командование");
        PositionText = LOCTEXT("PresenceRearPost", "Задний ряд");
        break;
    case Position::Center:
        Title = LOCTEXT("PresenceCenterTitle", "Опора строя");
        PositionText = LOCTEXT("PresenceCenterPost", "Внутри строя");
        if (Display.panic_risk < 0.f)
        {
            Benefit = LOCTEXT("PresencePanicShort", "риск паники {0}");
            Primary = &Display.panic_risk;
        }
        break;
    case Position::Front:
        Title = LOCTEXT("PresenceFrontTitle", "Личный пример");
        PositionText = LOCTEXT("PresenceFrontPost", "Первый ряд");
        if (Display.morale_loss < 0.f)
        {
            Benefit = LOCTEXT("PresenceMoraleShort", "потеря духа {0}");
            Primary = &Display.morale_loss;
        }
        break;
    case Position::Ahead:
        Title = LOCTEXT("PresenceFrontTitle", "Личный пример");
        PositionText = LOCTEXT("PresenceAheadPost", "Впереди строя");
        if (Display.melee_pressure > 0.f)
        {
            Benefit = LOCTEXT("PresenceAssaultShort", "натиск {0}");
            Primary = &Display.melee_pressure;
        }
        break;
    case Position::Flank:
    case Position::Outside:
        Title = LOCTEXT("PresenceNeutralTitle", "Присутствие командира");
        PositionText = Display.position == Position::Flank ? LOCTEXT("PresenceFlankPost", "На фланге")
                                                           : LOCTEXT("PresenceOutsidePost", "Вне строя");
        if (Display.march_speed > 0.f)
        {
            Benefit = LOCTEXT("PresenceMarchShort", "скорость марша {0}");
            Primary = &Display.march_speed;
        }
        break;
    default:
        State.PresencePosition = State.PresenceEffects = State.PresenceSummary = State.PresenceDetails = FText::GetEmpty();
        return;
    }
    State.PresenceSummary = FText::Format(LOCTEXT("PresenceSummary", "{0} · {1}"),
        PositionText, FText::Format(Benefit, PresenceValue(*Primary)));

    State.PresencePosition = PositionText;
    TArray<FText, TInlineAllocator<2>> Effects;
    if (*Primary != 0.f)
        Effects.Add(FText::Format(Benefit, PresenceValue(*Primary)));
    const auto ShortEffect = [&](FText Label, const float& Value)
    {
        if (&Value != Primary && Value != 0.f && Effects.Num() < 2)
            Effects.Add(FText::Format(LOCTEXT("StaffEffect", "{0} {1}"), Label, PresenceValue(Value)));
    };
    ShortEffect(LOCTEXT("PostResponse", "Отклик"), Display.order_response);
    ShortEffect(LOCTEXT("PostPanic", "Паника"), Display.panic_risk);
    ShortEffect(LOCTEXT("PostMorale", "Потеря духа"), Display.morale_loss);
    ShortEffect(LOCTEXT("PostMarch", "Марш"), Display.march_speed);
    ShortEffect(LOCTEXT("PostPressure", "Натиск"), Display.melee_pressure);
    ShortEffect(LOCTEXT("PostFire", "Точность"), Display.ranged_accuracy);
    ShortEffect(LOCTEXT("PostRefill", "Строй"), Display.rank_refill);
    ShortEffect(LOCTEXT("PostCohesion", "Сплочённость"), Display.cohesion_recovery);
    ShortEffect(LOCTEXT("PostRecovery", "Сбор"), Display.melee_recovery);
    State.PresenceEffects = Effects.Num() == 2 ? FText::Format(LOCTEXT("StaffEffectPair", "{0}  ·  {1}"), Effects[0], Effects[1])
        : Effects.Num() == 1 ? Effects[0] : FText::GetEmpty();

    TArray<FText> Lines{
        Title,
        FText::Format(LOCTEXT("PresencePostAndInfluence", "{0} · Влияние {1}"),
            PositionText, PresenceValue(Display.influence, false)),
        FText::GetEmpty()
    };
    const auto Add = [&](const FText& Label, float Value)
    {
        if (Value != 0.f)
            Lines.Add(FText::Format(LOCTEXT("PresenceModifier", "{0}  {1}"), Label, PresenceValue(Value)));
    };
    Add(LOCTEXT("PresenceOrderRate", "Скорость реакции на одиночный приказ"), Display.order_response);
    Add(LOCTEXT("PresenceRefillRate", "Возвращение бойцов на места"), Display.rank_refill);
    Add(LOCTEXT("PresenceMarchRate", "Скорость самостоятельного марша"), Display.march_speed);
    Add(LOCTEXT("PresenceCohesionRate", "Восстановление сплочённости в затишье"), Display.cohesion_recovery);
    Add(LOCTEXT("PresencePanicRate", "Риск паники при обычной проверке"), Display.panic_risk);
    Add(LOCTEXT("PresenceMoraleRate", "Потеря боевого духа от давления"), Display.morale_loss);
    Add(LOCTEXT("PresencePressureRate", "Натиск при ударах полка по врагу впереди"), Display.melee_pressure);
    Add(LOCTEXT("PresenceRangedRate", "Обычная стрельба · шанс попадания"), Display.ranged_accuracy);
    Add(LOCTEXT("PresenceRecoveryRate", "Скорость восстановления после рукопашной"), Display.melee_recovery);

    Lines.Add(FText::GetEmpty());
    Lines.Add(LOCTEXT("PresenceOrderCondition", "Реакция на приказ · обычная задержка, без отсрочки и общего манёвра."));
    if (Display.march_speed > 0.f)
        Lines.Add(LOCTEXT("PresenceMarchCondition", "Марш · действуют ограничения движения и снаряжения."));
    if (Display.ranged_accuracy > 0.f)
        Lines.Add(LOCTEXT("PresenceRangedCondition", "Стрельба · изменение относительно обычного шанса при доступном выстреле."));
    if (Display.death_morale_loss < 0.f)
        Lines.Add(FText::Format(LOCTEXT("PresenceDeathCondition", "Гибель командира рядом с действующим бойцом полка · боевой дух {0}"),
            PresenceValue(Display.death_morale_loss, true, true)));
    State.PresenceDetails = FText::Join(FText::FromString(TEXT("\n")), Lines);
}
FText MagicSpellName(battle::SpellKind Spell);
constexpr int32 RecentMagicLimit = 5;

constexpr double OfficerDefaultCameraDistance = 365.0;
constexpr double OfficerShoulderOffsetCm = -62.0;

struct FOfficerSwingVisual
{
    uint64 StartTick;
    uint64 WindupTicks;
    ERegimentStrikeVariant Variant;
    battle::PersonalCombatResult Result = battle::PersonalCombatResult::None;

    double Age(uint64 Tick, double Alpha) const
    {
        return FMath::Max(0.0, double(Tick - StartTick) - 1.0 + Alpha) * FRegimentBattlePlayback::StepSeconds;
    }

    double Windup() const { return double(WindupTicks) * FRegimentBattlePlayback::StepSeconds; }
};

ERegimentStrikeVariant OfficerStrikeVariant(const battle::BattleEvent& Event)
{
    using Side = battle::PersonalCombatSide;
    if (battle::IsPersonalStrike(Event.personal_result))
        return Event.personal_side == Side::Left ? ERegimentStrikeVariant::First
            : Event.personal_side == Side::Right ? ERegimentStrikeVariant::Third : ERegimentStrikeVariant::Second;
    return RegimentStrikeVariant(Event.id.value);
}

bool GunOwnsPrimary(const battle::ManualFieldGunAim& Aim)
{
    using Status = battle::ManualFieldGunStatus;
    return Aim.status != Status::NoBattery && Aim.status != Status::Distant;
}

bool ChangesControlledUnit(const battle::CommandEnvelope& Entry)
{
    return Entry.command.kind == battle::CommandKind::AcquireControl ||
           Entry.command.kind == battle::CommandKind::ReleaseControl;
}

FText StrikeDirection(battle::AttackAspect Aspect)
{
    switch (Aspect)
    {
        case battle::AttackAspect::Flank: return LOCTEXT("StrikeFlank", "Удар во фланг");
        case battle::AttackAspect::Rear: return LOCTEXT("StrikeRear", "Удар в тыл");
        default: return LOCTEXT("StrikeFront", "Удар с фронта");
    }
}

std::optional<battle::command::GroupPolicy> RequestedGroupPolicy(const FString& EraId, std::string& LoadedWeights)
{
    FString Filename, Fallback;
    const TCHAR* CommandLine = FCommandLine::Get();
    const bool bExplicitPolicy = FParse::Value(CommandLine, TEXT("RegimentGroupPolicy="), Filename);
    if (!bExplicitPolicy)
    {
        const bool bExperimentalAI = FParse::Param(CommandLine, TEXT("RegimentExperimentalGroupAI"));
        const bool bTrainedCandidate = FParse::Param(CommandLine, TEXT("RegimentCandidateGroupAI"));
        const FString Directory = FPaths::ProjectContentDir() / TEXT("Battle/GroupPolicies");
        const bool bNapoleonic = EraId == TEXT("napoleonic");
        const bool bPromoted = bNapoleonic && FPaths::FileExists(Directory / TEXT("FirearmsV3.bmlp"));
        const TCHAR* Weights = RegimentGroupPolicy::WeightsForEra(EraId, bExperimentalAI, bPromoted, bTrainedCandidate);
        if (!Weights)
            return std::nullopt;
        Filename = Directory / Weights;
        if (!bExperimentalAI && !FPaths::FileExists(Filename))
            return std::nullopt;
        if (bPromoted && !bExperimentalAI && !bTrainedCandidate)
            Fallback = Directory / TEXT("NapoleonicV3.bmlp");
    }

    const auto Load = [&](const FString& Path) -> std::optional<battle::command::GroupPolicy>
    {
        FString Contents;
        if (!FFileHelper::LoadFileToString(Contents, *Path))
            return std::nullopt;

        std::string Weights(TCHAR_TO_UTF8(*Contents));
        std::istringstream Stream(Weights);
        auto Policy = battle::command::LoadGroupPolicy(Stream);
        if (!Policy || (!bExplicitPolicy &&
            Policy->FeatureSchema() != battle::command::GroupPolicyCommitmentFeatureSchema))
            return std::nullopt;
        LoadedWeights = std::move(Weights);
        UE_LOG(LogRegimentBattle, Display, TEXT("Experimental group officer policy loaded: schema=%u %s"),
            Policy->FeatureSchema(), *Path);
        return Policy;
    };

    if (auto Policy = Load(Filename))
        return Policy;
    if (!Fallback.IsEmpty())
    {
        UE_LOG(LogRegimentBattle, Warning, TEXT("Group officer policy unavailable: %s. Trying %s."),
            *Filename, *Fallback);
        Filename = Fallback;
        if (auto Policy = Load(Filename))
            return Policy;
    }
    UE_LOG(LogRegimentBattle, Warning, TEXT("Group officer policy unavailable, using built-in rules: %s"), *Filename);
    return std::nullopt;
}

bool LogGroupPolicyOverride(const battle::World& World, uint32 Schema)
{
    if (!World.command_state)
        return false;
    for (const auto& Runtime : World.command_state->nodes)
    {
        const auto& Decisions = Runtime.memory.recent_decisions;
        if (Decisions.empty() || Decisions.back().tick != World.tick - 1 ||
            !Decisions.back().explanation.ends_with(battle::command::GroupPolicyOverrideExplanation))
            continue;
        UE_LOG(LogRegimentBattle, Display, TEXT("Experimental group officer policy override: schema=%u tick=%llu group=%llu %s"),
            Schema, Decisions.back().tick, Runtime.node.value, UTF8_TO_TCHAR(Decisions.back().explanation.c_str()));
        return true;
    }
    return false;
}

bool IsOutsideFormation(const battle::UnitState& Unit, const battle::RegimentState& Regiment)
{
    const auto Footprint = battle::Footprint(Regiment);
    const auto Relative = Unit.pose.position - Regiment.pose.position;
    return std::abs(battle::Dot(Relative, battle::Right(Regiment.pose.yaw))) > Footprint.width_m * .5f + .25f ||
           std::abs(battle::Dot(Relative, battle::Forward(Regiment.pose.yaw))) > Footprint.depth_m * .5f + .25f;
}

float FireSectorReach(const battle::World& World, const battle::RegimentState& Regiment)
{
    if (Regiment.panic || battle::IsDeploying(World, Regiment))
        return 0.f;
    float Reach = 0.f;
    for (auto Id : Regiment.units)
        if (const auto* Unit = battle::FindUnit(World, Id); Unit && Unit->alive && (Unit->archer || Unit->ranged_attack) &&
            !Unit->dagger_drawn && battle::HasProjectileAmmunition(World, *Unit))
            Reach = FMath::Max(Reach, battle::MaxProjectileRange(World, *Unit));
    return Reach;
}

constexpr uint64 UnitsPerTeam = 50;
constexpr uint64 CommandLevels = 4;
constexpr uint64 FirstArcher = 40;
constexpr uint64 SmokeAdvanceTick = 100;
constexpr uint64 SmokeEndTick = 600;
constexpr double CentimetersPerMeter = 100.0;
constexpr double AttackPoseTicks = 10.0;
constexpr double MusketMuzzleCm = 74.0;
constexpr double HitPoseTicks = 10.0;
constexpr double CollapseTicks = 7.0;
constexpr double ArrowScale = 0.72;

enum ERegimentFigureRole : uint8
{
    Swordsman, Archer, Captain, FigureRoleCount
};

enum class ECommandFigure : uint8
{
    None, Commander, Officer, Standard, Musician, General, Adjutant, Bodyguard, Count
};

ERegimentLodPriority FigurePriority(ECommandFigure Command)
{
    if (Command == ECommandFigure::General || Command == ECommandFigure::Commander ||
        Command == ECommandFigure::Officer)
        return ERegimentLodPriority::Command;
    return Command == ECommandFigure::None ? ERegimentLodPriority::Troop : ERegimentLodPriority::Rank;
}

bool WearsOfficerShield(ECommandFigure Command, const battle::UnitSpec& Unit)
{
    return FigurePriority(Command) == ERegimentLodPriority::Command && Unit.troop != battle::UnitTroop::Mounted &&
        Unit.platform == battle::BattlePlatform::None && !Unit.archer && !Unit.ranged_attack &&
        Unit.ranged_weapon == battle::RangedWeapon::None;
}

bool UsesWardenBlade(ECommandFigure Command, ERegimentHistoricalFigure Dress)
{
    return Dress == ERegimentHistoricalFigure::ElfWarden &&
        (FigurePriority(Command) == ERegimentLodPriority::Command || Command == ECommandFigure::Bodyguard);
}

bool UsesElvenSword(ERegimentHistoricalFigure Dress)
{
    using S = ERegimentHistoricalFigure;
    return Dress == S::ElfSword || Dress == S::ElfSwordMail || Dress == S::ElfVeteranSword || Dress == S::ElfWarden;
}

bool UsesBansrotWeapon(ECommandFigure Command, ERegimentHistoricalFigure Dress)
{
    return RegimentBansrotFigure(Dress) && Command != ECommandFigure::Standard &&
        Command != ECommandFigure::Musician && Command != ECommandFigure::Adjutant;
}

bool UsesCompleteElvenOutfit(ERegimentHistoricalFigure Dress)
{
    using S = ERegimentHistoricalFigure;
    return UsesElvenSword(Dress) || Dress == S::ElfSpear || Dress == S::ElfHalberd || Dress == S::ElfVeteranHalberd ||
        Dress == S::ElfBow || Dress == S::ElfVeteranBow || Dress == S::ElfRider || Dress == S::ElfBowRider;
}

void ConfigureStockFigureRender(UPoseableMeshComponent& Figure, ERegimentHistoricalFigure Dress, bool bHasValidOutfit)
{
    if (!bHasValidOutfit || (!UsesCompleteElvenOutfit(Dress) && !RegimentSkeletonArcher(Dress) && !RegimentBansrotFigure(Dress)))
        return;
    // Keep the stock component active to drive the outfit and its attached props.
    Figure.SetRenderInMainPass(false);
    Figure.SetRenderInDepthPass(false);
    Figure.SetVisibleInRayTracing(false);
    Figure.SetCastShadow(false);
}

const FVector ElvenSwordCarryAxis(.30, .12, -1.0);

FQuat ElvenSwordGripRotation(const FQuat& Grip, const FVector& Forward, const FRegimentFigureMotion& Motion)
{
    const double Phase = Motion.AttackPhase;
    const double Raised = FMath::SmoothStep(0.0, .14, FMath::Max(Phase, double(Motion.Windup))) *
        (1.0 - FMath::SmoothStep(.85, 1.0, Phase));
    if (Motion.bParrying || Raised >= 1.0)
        return Grip;
    const FVector Up = FVector::UpVector;
    const FVector Right = FVector::CrossProduct(Up, Forward);
    const FVector Carry = Forward * ElvenSwordCarryAxis.X + Right * ElvenSwordCarryAxis.Y + Up * ElvenSwordCarryAxis.Z;
    const auto Swing = FQuat::FindBetweenNormals(Grip.GetAxisZ(), Carry.GetSafeNormal());
    return (FQuat::Slerp(FQuat::Identity, Swing, 1.0 - Raised) * Grip).GetNormalized();
}

FTransform ElvenHornGripPose(FTransform Grip, double Scale)
{
    Grip.SetScale3D(FVector(Scale));
    return Grip;
}

FText DecisionState(battle::command::FsmState State)
{
    using battle::command::FsmState;
    switch (State)
    {
        case FsmState::Deploying: return LOCTEXT("Deploying", "Развёртывание");
        case FsmState::Holding: return LOCTEXT("Holding", "Удержание позиции");
        case FsmState::Advancing: return LOCTEXT("Advancing", "Выдвижение");
        case FsmState::Attacking: return LOCTEXT("Attacking", "Атака");
        case FsmState::Supporting: return LOCTEXT("Supporting", "Поддержка");
        case FsmState::Regrouping: return LOCTEXT("Regrouping", "Перестроение");
        case FsmState::Withdrawing: return LOCTEXT("Withdrawing", "Отход");
        case FsmState::Rallying: return LOCTEXT("Rallying", "Сбор");
        case FsmState::Reserve: return LOCTEXT("ReserveState", "Резерв");
        case FsmState::Failed: return LOCTEXT("FailedState", "Приказ сорван");
        case FsmState::Complete: return LOCTEXT("CompleteState", "Приказ выполнен");
        default: return LOCTEXT("IdleState", "Ожидание");
    }
}

FText DecisionAction(battle::command::TaskKind Action)
{
    using battle::command::TaskKind;
    switch (Action)
    {
        case TaskKind::MoveToArea: return LOCTEXT("MoveAction", "Выдвинуться к позиции");
        case TaskKind::Attack: return LOCTEXT("AttackAction", "Атаковать");
        case TaskKind::Defend: return LOCTEXT("DefendAction", "Оборонять позицию");
        case TaskKind::Screen: return LOCTEXT("ScreenAction", "Прикрыть");
        case TaskKind::Support: return LOCTEXT("SupportAction", "Поддержать");
        case TaskKind::Flank: return LOCTEXT("FlankAction", "Обойти с фланга");
        case TaskKind::Exploit: return LOCTEXT("ExploitAction", "Развить успех");
        case TaskKind::Reserve: return LOCTEXT("ReserveAction", "Остаться в резерве");
        case TaskKind::Withdraw: return LOCTEXT("WithdrawAction", "Отойти");
        case TaskKind::Rally: return LOCTEXT("RallyAction", "Собраться");
        case TaskKind::Reform: return LOCTEXT("ReformAction", "Перестроиться");
        default: return LOCTEXT("HoldAction", "Удерживать позицию");
    }
}

FText DecisionReason(const std::string& Reason)
{
    static const TPair<std::string_view, const TCHAR*> Translations[] = {
        {"Hold the battle line and protect the assigned sectors.", TEXT("Армия удерживает боевую линию и прикрывает свои участки.")},
        {"Army cannot execute without a commander and living parts.", TEXT("Армия лишилась командования или боеспособных групп.")},
        {"Army mission expired; parts return to a defensive posture.", TEXT("Срок задачи истёк. Группы переходят к обороне.")},
        {"Order an organized army withdrawal to the rally point.", TEXT("Генерал отводит группы к точке сбора.")},
        {"Assigned attack target is no longer visible; hold assigned sectors.", TEXT("Назначенная цель скрылась. Группы удерживают свои участки.")},
        {"Advance the assigned parts toward the visible battle objective.", TEXT("Генерал выдвигает группы к обнаруженной цели.")},
        {"Advance through assigned sectors to establish enemy contact.", TEXT("Генерал выдвигает группы по своим секторам на поиск противника.")},
        {"Hold position because no clear route reaches the search area.", TEXT("Группы удерживают позиции: проход к району поиска перекрыт.")},
        {"Attack the observed opposition in the assigned sectors.", TEXT("Группы атакуют обнаруженного противника каждая на своём участке.")},
        {"Center attacks while the wings take open flanks.", TEXT("Центр атакует, пока фланговые группы идут в обход.")},
        {"Center attacks with wings in support.", TEXT("Центр атакует при поддержке фланговых групп.")},
        {"Center attacks while the wings wait in reserve.", TEXT("Центр атакует. Фланговые группы держат резерв.")},
        {"Move the assigned parts to their army sectors.", TEXT("Генерал направляет группы на их участки.")},
        {"Coordinate support across the army sectors.", TEXT("Генерал координирует поддержку между группами.")},
        {"Keep reserve parts uncommitted behind the battle line.", TEXT("Резерв остаётся за боевой линией.")},
        {"Regroup the army before continuing the mission.", TEXT("Группы перестраиваются перед продолжением боя.")},
        {"Release the army reserve to support a threatened sector.", TEXT("Резерв направляется на помощь группе под угрозой.")},
        {"Hold pending orders.", TEXT("Офицер ждёт новых приказов.")},
        {"Coordinate assigned regiment positions.", TEXT("Командир распределяет позиции между полками.")},
        {"Deploy regiments before joint attack.", TEXT("Полки занимают позиции перед совместной атакой.")},
        {"Lead regiment attacks with coordinated support.", TEXT("Передовой полк атакует. Второй полк его поддерживает.")},
        {"Advance along the assigned flank.", TEXT("Группа выдвигается в назначенный обход.")},
        {"Lead regiment maintains its attack while support engages another observed enemy.",
            TEXT("Передовой полк продолжает атаку. Полк поддержки вступает в бой с другой обнаруженной целью.")},
        {"Lead regiment advances while support takes the open flank.",
            TEXT("Передовой полк выдвигается. Полк поддержки обходит противника с открытого фланга.")},
        {"Keep the supporting position while the flank is closed.",
            TEXT("Фланг закрыт. Полк остаётся на позиции поддержки.")},
        {"Hold the assigned supporting position.", TEXT("Полк удерживает позицию поддержки.")},
        {"Lead regiment pins the enemy. A second regiment takes the open flank.",
            TEXT("Передовой полк связывает противника боем. Второй полк идёт в обход.")},
        {"Move around the engaged line to the assigned flank.",
            TEXT("Полк обходит линию боя к назначенному флангу.")},
        {"Move to the observed enemy flank.", TEXT("Полк выдвигается к обнаруженному флангу противника.")},
        {"Strike the enemy from the assigned flank.", TEXT("Полк атакует противника с назначенного фланга.")},
        {"No passable flank. Keep the supporting position.",
            TEXT("Проходимый обход не найден. Полк держит позицию поддержки.")},
        {"Coordinate group withdrawal.", TEXT("Командир координирует отход обоих полков.")},
        {"Group cannot execute: missing force, commander, target or expired task.",
            TEXT("Группа не может выполнить приказ из-за состояния полков, цели, командира или срока приказа.")},
        {"Maintain committed decision.", TEXT("Офицер продолжает выполнять принятое решение.")},
        {"No live commander.", TEXT("Командир выбыл.")},
        {"Panic overrides ordinary orders.", TEXT("Полк потерял боевой дух и выходит из боя.")},
        {"Occupy assigned position.", TEXT("Полк выдвигается на назначенную позицию.")},
        {"reroute around occupied formations", TEXT("Полк обходит занятый проход.")},
        {"assigned movement route blocked by formations", TEXT("Путь перекрыт строем. Полку нужна доступная позиция.")},
        {"Hold assigned position.", TEXT("Полк достиг назначенной позиции и удерживает её.")},
        {"Attack observed assigned enemy.", TEXT("Назначенная цель обнаружена.")},
        {"Authorized local opportunity.", TEXT("Офицер использует возможность атаковать обнаруженную цель.")},
        {"Move to assigned destination.", TEXT("Полк движется к назначенной позиции.")},
        {"Destination reached.", TEXT("Полк прибыл на указанную позицию.")},
        {"Support recipient unavailable.", TEXT("Полк, которому нужна поддержка, вне поля зрения.")},
        {"Target unavailable in known contacts.", TEXT("Цель не обнаружена.")},
        {"Investigate last known contact.", TEXT("Полк проверяет последнюю известную позицию цели.")},
        {"No target at last known position.", TEXT("На последней известной позиции противника нет.")},
        {"Regroup and watch for the assigned enemy.", TEXT("Полк собирает строй и ищет назначенную цель.")},
        {"Advance toward the last known enemy position.", TEXT("Полк движется к последней известной позиции противника.")},
        {"Contact restored. Resume the attack.", TEXT("Цель снова обнаружена. Полк возобновляет атаку.")},
        {"Assigned enemy is gone. Attack a nearby observed enemy.",
            TEXT("Назначенная цель выбыла. Полк атакует ближайшего обнаруженного противника.")},
        {"Task expired.", TEXT("Срок выполнения приказа истёк.")},
        {"Terminal task awaits replacement.", TEXT("Офицер ждёт следующую задачу.")},
        {"Rally point reached.", TEXT("Полк достиг точки сбора.")},
        {"Ordered withdrawal or rally.", TEXT("Офицер выполняет приказ на отход или сбор.")},
        {"Apply assigned formation.", TEXT("Полк принимает назначенный строй.")},
        {"Formation restored.", TEXT("Полк восстановил строй.")},
        {"Granted casualty limit reached.", TEXT("Потери достигли установленного предела.")},
    };
    for (const auto& Translation : Translations)
        if (Translation.Key == Reason)
            return FText::AsCultureInvariant(Translation.Value);
    return FText::AsCultureInvariant(UTF8_TO_TCHAR(Reason.c_str()));
}

FText BattlePoint(battle::Vec3 Point)
{
    return FText::AsCultureInvariant(FString::Printf(TEXT("%.1f × %.1f м"), Point.x, Point.y));
}

ERegimentBattleStatus BattleStatus(const battle::World& World)
{
    switch (World.outcome)
    {
        case battle::BattleOutcome::Victory:
            return World.winner_team == 0 ? ERegimentBattleStatus::BlueWon : ERegimentBattleStatus::OrangeWon;
        case battle::BattleOutcome::Draw:
            return ERegimentBattleStatus::Draw;
        default:
            return ERegimentBattleStatus::Running;
    }
}

bool IsBuiltEntity(const FMassEntityManager& Mass, FMassEntityHandle Handle)
{
    return Mass.IsEntityValid(Handle) && Mass.IsEntityBuilt(Handle);
}

battle::Scenario MakeBattle()
{
    namespace Command = battle::command;
    battle::Scenario Scenario;
    Scenario.rules.local_melee = true;
    Scenario.command_setup.emplace();
    auto& Setup = *Scenario.command_setup;
    for (uint64 Side = 0; Side < 2; ++Side)
    {
        battle::RegimentSpec Regiment;
        Regiment.id = { Side + 1 };
        Regiment.team = static_cast<int32>(Side);
        Regiment.pose = { { Side == 0 ? -17.f : 17.f, 0.f, 0.f },
                          Side == 0 ? 0.f : FMath::DegreesToRadians(165.f) };
        Regiment.rally_point = Regiment.pose.position;
        Regiment.formation = { 10, 1.1f, 0.25f };
        Regiment.speed = 3.f;
        Regiment.name = Side == 0 ? "Blue Company" : "Orange Company";
        Scenario.regiments.push_back(Regiment);
        for (uint64 Index = 0; Index < UnitsPerTeam; ++Index)
        {
            battle::UnitSpec Unit;
            Unit.id = { Side * UnitsPerTeam + Index + 1 };
            Unit.regiment = Regiment.id;
            Unit.pose = Regiment.pose;
            Unit.health = 18.f;
            Unit.speed = 4.f;
            Unit.archer = Index >= FirstArcher;
            Unit.weapon.damage = Unit.archer ? 2.f : 3.f;
            Unit.weapon.range = Unit.archer ? 16.f : 1.65f;
            Scenario.units.push_back(Unit);
        }

        for (uint64 Rank = 0; Rank < CommandLevels; ++Rank)
        {
            const uint64 Id = Side * CommandLevels + Rank + 1;
            Scenario.officers.push_back({ { Id }, { Side * UnitsPerTeam + Rank + 1 },
                                          Rank == 3 ? 2u : 1u });
            Command::CommandNode Node;
            Node.id = { Id };
            Node.level = static_cast<Command::Level>(Rank);
            Node.team = Regiment.team;
            Node.commander = { Id };
            if (Rank > 0)
                Node.parent = { Id - 1 };
            if (Rank == 3)
                Node.regiment = Regiment.id;
            else
                Node.children.push_back({ Id + 1 });
            Setup.hierarchy.nodes.push_back(Node);
            Command::OfficerProfile Profile;
            Profile.officer = { Id };
            Profile.command_radius_m = 65.f;
            Profile.discipline = 0.8f;
            Profile.tactical_skill = 0.7f;
            Setup.hierarchy.officers.push_back(Profile);
        }

        Command::CommandTask Mission;
        Mission.id = { Side + 1 };
        Mission.recipient = { Side * CommandLevels + 1 };
        // Advance in the authored formation so the angled front makes contact on one flank first.
        Mission.action = Command::TaskKind::MoveToArea;
        Mission.intent.objective_position = { Side == 0 ? 17.f : -17.f, 0.f, 0.f };
        Mission.status = Command::TaskStatus::Active;
        Setup.missions.push_back(Mission);
    }
    RegimentCommanderProfiles::Apply(Scenario, FMissionPreset{});
    return Scenario;
}

struct FHitVisual
{
    uint64 Tick;
    FVector LeanAxis;
    uint8 StaggerTicks = 0;
};

struct FDragonHitVisual
{
    static constexpr double ImpactTicks = 2.;
    static constexpr double RecoveryTicks = 13.;

    uint64 Tick;
    FVector Start;
    FVector Impulse;

    FVector At(uint64 SampleTick, double ExtraTicks = 0.) const
    {
        const double Age = double(SampleTick) - double(Tick) + ExtraTicks;
        const double Impact = FMath::SmoothStep(0., ImpactTicks, Age);
        const double Recovery = 1. - FMath::SmoothStep(ImpactTicks, RecoveryTicks, Age);
        return FMath::Lerp(Start, Impulse, Impact) * Recovery;
    }
};

struct FDeathVisual
{
    uint64 Tick;
    FVector LeanAxis;
    FVector GroundLocation;
    FVector GroundNormal;
    bool bElevated;
    double PostBattleAge = 0.;
};

struct FFieldGunWreck
{
    FTransform Pose;
    uint64 Tick;
    int32 Side;
    double Scatter;
    double GroundOffset;
};

struct FRegimentOutfitAttachment
{
    UStaticMesh* Mesh;
    FTransform RelativePose;
    int32 PaintSlot;
    bool bOnMount;
    int32 TintSlot = INDEX_NONE;
    FLinearColor Tint = FLinearColor::White;
};

struct FFigureComponents
{
    TWeakObjectPtr<UPoseableMeshComponent> Figure;
    TWeakObjectPtr<UMeshComponent> Weapon;
    TWeakObjectPtr<UStaticMeshComponent> OffhandAxe;
    TWeakObjectPtr<UStaticMeshComponent> Dagger;
    TWeakObjectPtr<UStaticMeshComponent> Insignia;
    TWeakObjectPtr<UStaticMeshComponent> Shield;
    TWeakObjectPtr<UInstancedStaticMeshComponent> Mount;
    TWeakObjectPtr<UStaticMeshComponent> Skiff;
    TArray<TWeakObjectPtr<UStaticMeshComponent>> AttachedOutfit;
    TWeakObjectPtr<UInstancedStaticMeshComponent> MountedGun;

    void DestroyAttachedOutfit()
    {
        for (const auto& Prop : AttachedOutfit)
            if (auto* Mesh = Prop.Get())
                Mesh->DestroyComponent();
        AttachedOutfit.Reset();
    }

    void DestroyFigure()
    {
        DestroyAttachedOutfit();
        if (auto* Deck = Skiff.Get())
            Deck->DestroyComponent();
        if (auto* Horse = Mount.Get())
            Horse->DestroyComponent();
        if (auto* Prop = Insignia.Get())
            Prop->DestroyComponent();
        if (auto* Cover = Shield.Get())
            Cover->DestroyComponent();
        if (auto* Blade = Dagger.Get())
            Blade->DestroyComponent();
        if (auto* Props = Weapon.Get())
            Props->DestroyComponent();
        if (auto* Axe = OffhandAxe.Get())
            Axe->DestroyComponent();
        if (auto* Gun = MountedGun.Get())
            Gun->DestroyComponent();
        if (auto* Body = Figure.Get())
            Body->DestroyComponent();
    }
};

double AdvanceVisualFacing(double Current, double Desired, double Seconds, double DegreesPerSecond)
{
    const double Delta = FMath::FindDeltaAngleDegrees(Current, Desired);
    const double Limit = Seconds * DegreesPerSecond;
    return FMath::UnwindDegrees(Current + FMath::Clamp(Delta, -Limit, Limit));
}

struct FUnitView : FFigureComponents
{
    FMassEntityHandle Entity;
    int32 PresentationRoot = INDEX_NONE;
    battle::Pose LastMassPose{};
    battle::Pose PreviousVisualPose{};
    double PreviousVisualFacing = 0.;
    double PreviousAirClearance = 0.;
    double AirClearance = 0.;
    double MeshScale = 1.0;
    double FeetOffset = 0.0;
    FVector LastLocation = FVector::ZeroVector;
    double Facing = 0.0;
    double GunCoupling = 0.0;
    float StridePhase = 0.f;
    float IdlePhase = 0.f;
    bool bIdleWalking = false;
    TOptional<battle::Tick> InstrumentCueTick;
    FVector StandardHand = FVector::ZeroVector;
    bool bOriginalStandardProps = false;
    FRegimentFigureAppearance Appearance{};
    TUniquePtr<FRegimentFigureAnchors> Anchors;
    TArray<FRegimentOutfitAttachment> OutfitPose;
    FTransform ShieldRestPose;
    bool bPoseInitialized = false;
    bool bPoseWasMoving = false;
    bool bHeroPose = false;
    bool bIdlePose = false;
    uint64 IdlePoseTick = 0;
    bool bDagger = false;
    bool bLastDaggerDrawn = false;
    bool bKneelingCarry = false;
    bool bRoofShield = false;
    ERegimentSarissaRank SarissaRank = ERegimentSarissaRank::None;
    bool bPlatformVisible = false;

    void RemoveOriginalStandardProps()
    {
        if (!bOriginalStandardProps)
            return;
        if (auto* Pole = Weapon.Get())
            Pole->DestroyComponent();
        if (auto* Flag = Insignia.Get())
            Flag->DestroyComponent();
        Weapon.Reset();
        Insignia.Reset();
        bOriginalStandardProps = false;
    }
    TOptional<FVector> BreathMouth;
    int32 BreathRoot = INDEX_NONE;
    TOptional<FHitVisual> Hit;
    TOptional<FDragonHitVisual> DragonHit;
    TOptional<FDeathVisual> Death;

    void ReleaseRichFigure()
    {
        DestroyFigure();
        static_cast<FFigureComponents&>(*this) = {};
        bOriginalStandardProps = false;
        Anchors.Reset();
        OutfitPose.Reset();
        bPoseInitialized = bPoseWasMoving = bDagger = bRoofShield = bKneelingCarry = false;
    }

    double HitWeight(uint64 Tick) const
    {
        return Hit && !Hit->StaggerTicks ? FMath::Max(0.0, 1.0 - double(Tick - Hit->Tick) / HitPoseTicks) : 0.0;
    }
};

struct FFallenFigure
{
    FFigureComponents Components;
    FDeathVisual Death;
    double Scale;
    FQuat UprightRotation;
    FQuat MountRotation;
    bool bSettled = false;
};

struct FOfficerFigureMotion
{
    FTransform PreviousBody;
    FTransform Body;
    FTransform PreviousMount;
    FTransform Mount;
    bool bSampled = false;

    void Sample(const FTransform& NewBody, const FTransform& NewMount, bool bSnap)
    {
        PreviousBody = bSampled && !bSnap ? Body : NewBody;
        PreviousMount = bSampled && !bSnap ? Mount : NewMount;
        Body = NewBody;
        Mount = NewMount;
        bSampled = true;
    }

    FTransform PresentedBody(double Alpha) const
    {
        FTransform Pose;
        Pose.Blend(PreviousBody, Body, Alpha);
        return Pose;
    }

    void Present(FUnitView& View, double Alpha) const
    {
        if (!bSampled)
            return;
        if (auto* Figure = View.Figure.Get())
        {
            const FTransform Pose = PresentedBody(Alpha);
            if (!Pose.Equals(Figure->GetComponentTransform()))
                Figure->SetWorldTransform(Pose);
        }
        if (auto* Horse = View.Mount.Get())
        {
            FTransform Pose;
            Pose.Blend(PreviousMount, Mount, Alpha);
            if (!Pose.Equals(Horse->GetComponentTransform()))
                Horse->SetWorldTransform(Pose);
        }
    }
};

struct FAttackVisual
{
    uint64 StartTick;
    battle::UnitId TargetId;
    FVector Target;
    bool bProjectile;
    uint64 MeleeImpactTick = 0;
    ERegimentStrikeVariant StrikeVariant = ERegimentStrikeVariant::First;
    uint64 ProjectileImpactTick = 0;
    battle::PersonalCombatResult PersonalResult = battle::PersonalCombatResult::None;
};

constexpr double DualAxeRecoveryTicks = 7.5;

float DualAxeAttackPhase(const FAttackVisual* Attack, double Tick)
{
    if (!Attack || Attack->bProjectile || Tick < double(Attack->StartTick))
        return 0.f;
    const double Age = Tick - double(Attack->StartTick);
    const double Windup = FMath::Max(1., double(Attack->MeleeImpactTick) - double(Attack->StartTick));
    if (Age < Windup)
        return float(.5 * Age / Windup);
    return float(.5 + .5 * FMath::Clamp((Age - Windup) / DualAxeRecoveryTicks, 0., 1.));
}

bool IsAncientArtillery(battle::BattlePlatform Platform)
{
    return Platform == battle::BattlePlatform::Catapult || Platform == battle::BattlePlatform::Ballista;
}

FQuat AncientArtilleryFacing(const FVector& Source, const FVector& Target, double Yaw)
{
    const FVector Aim = Target - Source;
    // Both engines launch along the model's positive X axis.
    return FQuat(FVector::UpVector, Aim.SizeSquared2D() <= UE_DOUBLE_SMALL_NUMBER ? Yaw : FMath::Atan2(Aim.Y, Aim.X));
}

enum class EDragonBreath : uint8 { Fire, Ice, Count };
constexpr int32 DragonBreathMainCapacity = 30;
constexpr int32 DragonBreathMinCards = 3;
constexpr int32 DragonBreathMaxStreams = DragonBreathMainCapacity / DragonBreathMinCards;

struct FDragonBreathFlight
{
    battle::UnitId Source;
    EDragonBreath Species;
    FVector Mouth;
    FVector Impact;
    battle::Tick LaunchTick;
    battle::Tick ImpactTick;

    double Age(double Tick) const
    {
        return (Tick - double(LaunchTick)) * FRegimentBattlePlayback::StepSeconds;
    }

    static double TravelSeconds(battle::Tick Launch, battle::Tick Impact)
    {
        // Keep the gameplay impact time for normal shots and give very short shots time to read.
        return FMath::Max(.16, (double(Impact) - double(Launch)) * FRegimentBattlePlayback::StepSeconds);
    }

    static double AnimationAge(double Seconds, battle::Tick Launch, battle::Tick Impact)
    {
        constexpr double MouthOpenSeconds = .12;
        const double FlowEnd = FMath::Max(RegimentDragonBreathFlowSeconds, TravelSeconds(Launch, Impact) + .12);
        // Stretch the sustained exhale to cover long shots while keeping the opening and closing motion.
        if (Seconds > FlowEnd)
            return Seconds - (FlowEnd - RegimentDragonBreathFlowSeconds);
        if (Seconds > MouthOpenSeconds)
            return MouthOpenSeconds + (Seconds - MouthOpenSeconds) *
                (RegimentDragonBreathFlowSeconds - MouthOpenSeconds) / (FlowEnd - MouthOpenSeconds);
        return Seconds;
    }

    double AnimationAge(double Seconds) const { return AnimationAge(Seconds, LaunchTick, ImpactTick); }

    FVector Front(double Seconds) const
    {
        return FMath::Lerp(Mouth, Impact, FMath::SmoothStep(.04, TravelSeconds(LaunchTick, ImpactTick), Seconds));
    }
};

TOptional<ERegimentFantasyCreature> DragonProfile(FStringView Profile)
{
    if (Profile == TEXT("fire_dragon"))
        return ERegimentFantasyCreature::FireDragon;
    if (Profile == TEXT("ice_dragon"))
        return ERegimentFantasyCreature::IceDragon;
    return {};
}

TOptional<ERegimentHistoricalFigure> FantasyArtilleryCrew(FStringView Faction)
{
    using Figure = ERegimentHistoricalFigure;
    if (Faction == TEXT("humans"))
        return Figure::RoyalArtilleryCrew;
    if (Faction == TEXT("undead"))
        return Figure::GraveArtilleryCrew;
    if (Faction == TEXT("elves"))
        return Figure::ElfArtilleryCrew;
    return {};
}

struct FMeleeSmoke
{
    int32 Hits = 0;
    int32 Reactions = 0;
    int32 Deaths = 0;
    uint64 ReactionId = 0;
    uint64 DeathId = 0;
    FMassEntityHandle DeadEntity;
    TWeakObjectPtr<UPoseableMeshComponent> DeadModel;
    FVector DeathLocation = FVector::ZeroVector;
    TOptional<battle::Tick> FirstMeleeTick;
    bool bFirstMeleeOnFlank = true;
    bool bCollapsed = false;
    bool bExpired = false;
};

struct FArrowFlight
{
    FVector Start;
    FVector End;
    uint64 StartTick;
    uint64 EndTick;
    bool bHighArc = false;
    double HillClearanceApex = 0.0;
    battle::BattlePlatform Platform = battle::BattlePlatform::None;
    battle::RangedWeapon Weapon = battle::RangedWeapon::None;
    battle::EventId Launch;
    FVector GroundDirection = FVector::ZeroVector;
    double LengthScale = 1.0;
    bool bFlaming = false;

    FTransform At(double Tick, double TipOffset, double JavelinTipOffset) const
    {
        const double Alpha = FMath::Clamp((Tick - double(StartTick)) / double(EndTick - StartTick), 0.0, 1.0);
        const FVector Span = End - Start;
        const bool bFieldGun = Platform == battle::BattlePlatform::FieldGun;
        const bool bBolt = Platform == battle::BattlePlatform::Ballista;
        const double Apex = bFieldGun || bBolt ? 0.0 : FMath::Max(HillClearanceApex,
            bHighArc ? FMath::Min(330.0, Span.Size() * 0.32) : FMath::Min(85.0, Span.Size() * 0.14));
        const FVector Location = Start + Span * Alpha + FVector::UpVector * (4.0 * Apex * Alpha * (1.0 - Alpha));
        if (Platform == battle::BattlePlatform::Catapult)
            return FTransform(FQuat::Identity, Location, FVector(.32));
        if (bFieldGun)
            return FTransform(FQuat::Identity, Location, FVector(.24));
        if (Weapon == battle::RangedWeapon::Arcane)
            return FTransform(FQuat::Identity, Location, FVector(.23));
        if (Weapon == battle::RangedWeapon::Sling)
            return FTransform(FQuat::Identity, Location, FVector(.11));
        const FVector Direction = Span + FVector::UpVector * (4.0 * Apex * (1.0 - 2.0 * Alpha));
        const FVector Forward = Direction.GetSafeNormal();
        if (Weapon == battle::RangedWeapon::Javelin)
            return FTransform(FRotationMatrix::MakeFromZ(Forward).ToQuat(), Location - Forward * JavelinTipOffset);
        const FVector Scale = bBolt ? FVector(1.35, 2.23, 1.35) * ArrowScale
            : FVector(1., LengthScale, 1.) * ArrowScale;
        // Keep the shaft at the bow grip on release and the scaled head at the impact point on arrival.
        const double ReleaseTipLead = TipOffset * (LengthScale - 1.) * (1. - Alpha);
        return FTransform(FRotationMatrix::MakeFromY(-Forward).ToQuat(),
            Location + Forward * (ReleaseTipLead - TipOffset * (Scale.Y / ArrowScale)), Scale);
    }
};

void AppendArrowFlame(TArray<FTransform>& Core, TArray<FTransform>& Edges,
    const FTransform& Arrow, double TipOffset, double FlightAge)
{
    // Arrow tips point along local -Y. Taper tips point along local +Z, away from the head.
    const FVector Head = Arrow.TransformPosition(FVector(0, -TipOffset / ArrowScale, 0));
    const FVector Back = Arrow.GetUnitAxis(EAxis::Y);
    const FQuat Facing = FRotationMatrix::MakeFromZ(Back).ToQuat();
    const double Flicker = .86 + .14 * FMath::Sin(2.4 * FlightAge);
    Core.Emplace(Facing, Head + Back * 7., FVector(.168, .147, .29 * Flicker));
    for (int32 Index = 0; Index < 3; ++Index)
    {
        const double Phase = Index * (2. * UE_PI / 3.) - 1.6 * FlightAge;
        const FVector Radial = Arrow.GetUnitAxis(EAxis::X) * FMath::Cos(Phase) +
            Arrow.GetUnitAxis(EAxis::Z) * FMath::Sin(Phase);
        const double Reach = 22. + 4. * FMath::Sin(Phase + FlightAge);
        const FQuat EdgeFacing = FRotationMatrix::MakeFromZ(Back + .18 * Radial).ToQuat();
        Edges.Emplace(EdgeFacing, Head + Back * Reach + Radial * 4., FVector(.112, .096, .468 * Flicker));
    }
}

struct FDragonBreathCard
{
    RegimentAreaSpells::ELayer Layer;
    FVector Center;
    FVector Direction;
    double Length;
    double Width;
    FLinearColor Tint;
};

void AppendDragonBreath(TArray<FDragonBreathCard>& Main, TArray<FDragonBreathCard>& Details,
    const FDragonBreathFlight& Jet, double Seconds, int32 Budget)
{
    using Layer = RegimentAreaSpells::ELayer;
    const double Age = Jet.AnimationAge(Seconds);
    if (Age <= 0. || Age >= RegimentDragonBreathEndSeconds)
        return;

    const FVector Head = Jet.Front(Seconds);
    const double Detach = FMath::SmoothStep(RegimentDragonBreathFlowSeconds, RegimentDragonBreathEndSeconds, Age);
    const FVector Mouth = FMath::Lerp(Jet.Mouth, Head, Detach);
    const FVector Span = Head - Mouth;
    const double Length = Span.Length();
    if (Length < 1.)
        return;

    const bool bFire = Jet.Species == EDragonBreath::Fire;
    const FVector Forward = Span / Length;
    const auto Basis = FRotationMatrix::MakeFromZ(Forward);
    const FVector Right = Basis.GetUnitAxis(EAxis::X);
    const FVector Up = Basis.GetUnitAxis(EAxis::Y);
    const int32 Count = FMath::Clamp(FMath::CeilToInt(Length / 105.), DragonBreathMinCards, FMath::Min(18, Budget));
    const double Step = Length / Count;
    const double Time = Seconds * (bFire ? 24. : 17.);
    const float Fade = float(1. - .94 * Detach);
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const double Along = (Index + .5) / Count;
        const double Start = FMath::Max(0., (Index - .86) * Step);
        const double Finish = FMath::Min(Length, (Index + 1.86) * Step);
        const double Phase = Along * 18. - Time;
        const double Curl = .5 + .5 * FMath::Sin(Phase);
        const double Width = FMath::Lerp(51., bFire ? 218. : 286., Along * (1.55 - .55 * Along));
        const FVector Center = Mouth + Forward * ((Start + Finish) * .5);
        const FVector Radial = Right * FMath::Cos(Phase) + Up * FMath::Sin(Phase);
        const FLinearColor Hot = bFire ? FLinearColor(1.64f, 1.27f, .92f, .88f * Fade)
            : FLinearColor(.34f, .79f, 1.35f, .66f * Fade);
        Main.Add({bFire ? Layer::Flame : Layer::Storm, Center, Forward, Finish - Start,
            Width * (.89 + .11 * Curl), Hot});
        const FVector Drift = FVector::UpVector * Width * (bFire ? .21 : .27);
        if (Index > 0)
        {
            const FVector Wisp = Center + Radial * Width * (.24 + .13 * Curl) + Drift;
            const FLinearColor Mist = bFire ? FLinearColor(.43f, .28f, .165f, .26f * Fade)
                : FLinearColor(.53f, .86f, 1.18f, .44f * Fade);
            Details.Add({bFire ? Layer::Smoke : Layer::Storm, Wisp, Forward + Radial * .32,
                Width * 1.25, Width * 1.19, Mist});
            if (Index % 2 == 1)
            {
                const double Fall = FMath::Frac(Seconds * (bFire ? 3.8 : 2.15) + Along * 5.);
                const FVector Scatter = Center + Radial * Width * (.23 + .20 * Fall) +
                    FVector::UpVector * Width * (bFire ? .24 + .51 * Fall : .32 - .61 * Fall);
                const FLinearColor Light = bFire ? FLinearColor(2.0f, 1.42f, .66f, .83f * Fade)
                    : FLinearColor(.72f, 1.38f, 2.2f, .83f * Fade);
                Details.Add({bFire ? Layer::Embers : Layer::Snow, Scatter,
                    Forward + FVector::UpVector * (bFire ? .48 : -.65), Width * 1.42, Width * 1.06, Light});
            }
        }
    }
}

ERegimentLooseThrow LooseThrowFor(battle::RangedWeapon Weapon)
{
    switch (Weapon)
    {
    case battle::RangedWeapon::Javelin: return ERegimentLooseThrow::Javelin;
    case battle::RangedWeapon::Sling: return ERegimentLooseThrow::Sling;
    default: return ERegimentLooseThrow::None;
    }
}

constexpr bool ShowsHeldJavelin(bool bHasReserve, bool bLooseRelease = false, float AttackPhase = 0.f)
{
    return bHasReserve && (!bLooseRelease || AttackPhase >= .75f);
}

struct FFieldGunFlightLine
{
    FVector Muzzle;
    FVector Aim;
};

FFieldGunFlightLine FieldGunFlightLine(const FVector& GunGround, float Yaw, const FVector& AimGround)
{
    return {RegimentFieldGun::MuzzleAt(GunGround, Yaw), AimGround + FVector(0, 0, 102)};
}

FText FieldGunStatusText(const battle::ManualFieldGunAim& Aim, battle::Tick Tick)
{
    using Status = battle::ManualFieldGunStatus;
    switch (Aim.status)
    {
    case Status::NoBattery: return {};
    case Status::Distant: return LOCTEXT("FieldGunDistant", "Подойдите к орудию");
    case Status::Empty: return LOCTEXT("FieldGunEmpty", "Боезапас исчерпан");
    case Status::Reloading:
        return FText::Format(LOCTEXT("FieldGunReload", "Перезарядка · {0} с"),
            FText::AsNumber(FMath::CeilToInt(float(Aim.ready_tick > Tick ? Aim.ready_tick - Tick : 0) *
                FRegimentBattlePlayback::StepSeconds)));
    case Status::Deploying: return LOCTEXT("FieldGunDeploying", "Развёртывание орудия");
    case Status::Unavailable: return LOCTEXT("FieldGunUnavailable", "Орудие сейчас не может стрелять");
    case Status::NoTarget: return LOCTEXT("FieldGunNeedsTarget", "Наведитесь на вражеский строй");
    case Status::OutsideSector: return LOCTEXT("FieldGunOutsideSector", "Цель вне сектора огня");
    case Status::OutOfRange: return LOCTEXT("FieldGunOutOfRange", "Цель вне дальности");
    case Status::ImpossibleShot: return LOCTEXT("FieldGunImpossibleShot", "Шанс попадания 0% · цель недостижима");
    case Status::Blocked: return LOCTEXT("FieldGunLaneBlocked", "Линия огня перекрыта");
    case Status::Ready: return LOCTEXT("FieldGunReady", "Орудие готово");
    }
    return {};
}

constexpr int32 RichPromotionsPerFrame = 12;
constexpr int32 RichFallenLimit = 24;

struct FPresentationCamera
{
    FVector Location = FVector::ZeroVector;
    FRotator Rotation = FRotator::ZeroRotator;
    float FieldOfView = 90.f;
    bool bHasFrustum = false;
    FConvexVolume Frustum;

    bool Sees(const FVector& Center, float Radius) const
    {
        return !bHasFrustum || Frustum.IntersectSphere(Center, Radius);
    }
};

FPresentationCamera PlayerPresentationCamera(const APlayerController* Controller, bool bBuildFrustum,
    const ACameraActor* CurrentCamera = nullptr)
{
    FPresentationCamera Camera;
    if (!Controller)
        return Camera;
    Controller->GetPlayerViewPoint(Camera.Location, Camera.Rotation);
    if (Controller->PlayerCameraManager)
        Camera.FieldOfView = Controller->PlayerCameraManager->GetFOVAngle();
    if (CurrentCamera)
    {
        const auto* View = CurrentCamera->GetCameraComponent();
        Camera.Location = View->GetComponentLocation();
        Camera.Rotation = View->GetComponentRotation();
        Camera.FieldOfView = View->FieldOfView;
    }
    if (bBuildFrustum)
        if (const auto* Player = Controller->GetLocalPlayer(); Player && Player->ViewportClient && Player->ViewportClient->Viewport)
        {
            FSceneViewProjectionData Projection;
            if (Player->GetProjectionData(Player->ViewportClient->Viewport, Projection))
            {
                if (CurrentCamera)
                {
                    // The cached player projection still has the previous frame's camera orientation.
                    Projection.ViewOrigin = Camera.Location;
                    Projection.ViewRotationMatrix = FInverseRotationMatrix(Camera.Rotation) *
                        FMatrix(FPlane(0, 0, 1, 0), FPlane(1, 0, 0, 0), FPlane(0, 1, 0, 0), FPlane(0, 0, 0, 1));
                    auto* Component = CurrentCamera->GetCameraComponent();
                    if (Component->bOverrideAspectRatioAxisConstraint || (Controller->PlayerCameraManager &&
                        Controller->PlayerCameraManager->GetCameraCacheView().AspectRatioAxisConstraint.IsSet()))
                    {
                        // Keep the visibility test in sync when the order camera changes projection on a paused frame.
                        FMinimalViewInfo UpdatedView;
                        Component->GetCameraView(0.f, UpdatedView);
                        FMinimalViewInfo::CalculateProjectionMatrixGivenViewRectangle(UpdatedView,
                            Player->AspectRatioAxisConstraint, Projection.GetConstrainedViewRect(), Projection);
                    }
                }
                else
                    Camera.Location = Projection.ViewOrigin;
                GetViewFrustumBounds(Camera.Frustum, Projection.ComputeViewProjectionMatrix(), true);
                Camera.bHasFrustum = true;
            }
        }
    return Camera;
}

constexpr double MaxVisualBlendTravelCm = 500.;

// All parts of one soldier share the same rigid delta, including separate
// instance batches for clothing. Indices are rebuilt after each visibility pass.
struct FVisualRoot
{
    FTransform Start;
    FTransform End;
    FTransform Delta;
    battle::UnitId Unit;
    void Evaluate(double Alpha)
    {
        if (Alpha >= 1.)
        {
            Delta = FTransform::Identity;
            return;
        }
        FTransform Pose;
        Pose.Blend(Start, End, Alpha);
        Delta = End.Inverse() * Pose;
    }
};

struct FVisualInstances
{
    struct FPart
    {
        int32 Index;
        int32 Root;
        FTransform Target;
    };
    TArray<FPart> Parts;
    TArray<FTransform> Displayed;
    TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;

    void Present(const TArray<FVisualRoot>& Roots)
    {
        auto* Component = Mesh.Get();
        if (!Component || Component->GetInstanceCount() != Displayed.Num() || Parts.IsEmpty())
            return;
        for (const auto& Part : Parts)
            Displayed[Part.Index] = Part.Target * Roots[Part.Root].Delta;
        const int32 First = Parts[0].Index;
        const int32 Count = Parts.Last().Index - First + 1;
        Component->BatchUpdateInstancesTransforms(First,
            MakeArrayView<const FTransform>(Displayed.GetData() + First, Count), true, false);
    }
};

struct FVisualFrame
{
    struct FBody
    {
        TWeakObjectPtr<USceneComponent> Component;
        int32 Root;
        FTransform Target;
    };
    TArray<FVisualRoot> Roots;
    TArray<FBody> Bodies;
    TArray<TSharedPtr<FVisualInstances>> Batches;
    double Alpha = 1.;
    uint64 Revision = 0;

    void Begin(double Phase, bool bCameraOnly)
    {
        // Camera-only passes reuse the rig pose, so restore its unblended parent first.
        if (bCameraOnly)
            for (const auto& Body : Bodies)
                if (auto* Component = Body.Component.Get())
                    Component->SetWorldTransform(Body.Target);
        for (const auto& Batch : Batches)
            Batch->Parts.Reset();
        Batches.Reset();
        Bodies.Reset();
        Roots.Reset();
        Alpha = Phase;
        ++Revision;
    }

    int32 AddRoot(const FTransform& Start, const FTransform& End, battle::UnitId Unit = {})
    {
        const int32 Index = Roots.Add(FVisualRoot{Start, End, FTransform::Identity, Unit});
        Roots[Index].Evaluate(Alpha);
        return Index;
    }

    void AddBody(USceneComponent& Component, int32 Root)
    {
        const auto Target = Component.GetComponentTransform();
        Bodies.Add(FBody{&Component, Root, Target});
        Component.SetWorldTransform(Target * Roots[Root].Delta);
    }

    void Present(double Phase)
    {
        if (Phase == Alpha)
            return;
        Alpha = Phase;
        ++Revision;
        for (auto& Root : Roots)
            Root.Evaluate(Alpha);
        for (const auto& Body : Bodies)
            if (auto* Component = Body.Component.Get())
                Component->SetWorldTransform(Body.Target * Roots[Body.Root].Delta);
        for (const auto& Batch : Batches)
            Batch->Present(Roots);
    }
};

struct FInstanceBatch
{
    TArray<FTransform> Transforms;
    TArray<FTransform> Added;
    TArray<int32> Removed;
    TArray<float> PartData;
    TArray<float> PreviousPartData;
    TArray<FTransform> UnanimatedTransforms;
    TSharedPtr<FVisualInstances> Visuals;

    void Track(FVisualFrame& Frame, int32 Root, int32 First)
    {
        if (Root == INDEX_NONE || First >= Transforms.Num())
            return;
        if (!Visuals)
        {
            Visuals = MakeShared<FVisualInstances>();
            Swap(Visuals->Displayed, UnanimatedTransforms);
        }
        if (Visuals->Parts.IsEmpty())
            Frame.Batches.Add(Visuals);
        for (int32 Index = First; Index < Transforms.Num(); ++Index)
        {
            Visuals->Parts.Add(FVisualInstances::FPart{Index, Root, Transforms[Index]});
            Transforms[Index] = Transforms[Index] * Frame.Roots[Root].Delta;
        }
    }

    void TrackLast(FVisualFrame& Frame, int32 Root)
    {
        Track(Frame, Root, Transforms.Num() - 1);
    }

    TWeakObjectPtr<UInstancedStaticMeshComponent> PreviousMesh;
    FTransform PreviousMeshTransform;

    void AddPartData(const FLinearColor& Color, ERegimentFigureSurface Surface)
    {
        const float Data[] = {Color.R, Color.G, Color.B, float(Surface)};
        PartData.Append(Data, UE_ARRAY_COUNT(Data));
    }

    void PresentPartData(UInstancedStaticMeshComponent& Mesh, int32 Count, int32 Existing)
    {
        constexpr int32 Width = RegimentFigurePartDataCount;
        if (PartData.Num() != Count * Width || Mesh.NumCustomDataFloats != Width)
            return;

        int32 First = 0;
        int32 End = Count;
        if (PreviousMesh.Get() == &Mesh && PreviousPartData.Num() == Existing * Width)
        {
            const int32 Common = FMath::Min(Count, Existing);
            const auto Matches = [&](int32 Index)
            {
                return FMemory::Memcmp(PartData.GetData() + Index * Width,
                    PreviousPartData.GetData() + Index * Width, Width * sizeof(float)) == 0;
            };
            if (Common > 0 && FMemory::Memcmp(PartData.GetData(), PreviousPartData.GetData(),
                Common * Width * sizeof(float)) == 0)
            {
                First = Common;
            }
            else
            {
                while (First < Common && Matches(First))
                    ++First;
                if (Count <= Existing)
                    while (End > First && Matches(End - 1))
                        --End;
            }
        }
        if (First < End)
            Mesh.SetCustomData(First, End - 1,
                MakeArrayView<const float>(PartData.GetData() + First * Width, (End - First) * Width));
        Swap(PreviousPartData, PartData);
    }

    void Present(UInstancedStaticMeshComponent& Mesh)
    {
        auto& PreviousTransforms = Visuals ? Visuals->Displayed : UnanimatedTransforms;
        if (Visuals)
            Visuals->Mesh = &Mesh;
        const int32 Existing = Mesh.GetInstanceCount();
        const int32 Count = Transforms.Num();
        if (Count == 0)
        {
            if (Existing != 0)
                Mesh.ClearInstances();
            PreviousTransforms.Reset();
            PreviousPartData.Reset();
            return;
        }
        const FTransform MeshTransform = Mesh.GetComponentTransform();
        const FRegimentInstanceUpdateRange Update = PreviousMesh.Get() == &Mesh && PreviousTransforms.Num() == Existing
            && PreviousMeshTransform.Equals(MeshTransform, 0.0)
            ? RegimentChangedInstances(PreviousTransforms, Transforms)
            : FRegimentInstanceUpdateRange{0, FMath::Min(Count, Existing)};
        if (Update.Count != 0)
            Mesh.BatchUpdateInstancesTransforms(Update.First,
                MakeArrayView<const FTransform>(Transforms.GetData() + Update.First, Update.Count), true, false);
        if (Count > Existing)
        {
            Added.Reset();
            Added.Append(Transforms.GetData() + Existing, Count - Existing);
            Mesh.AddInstances(Added, false, true, false);
        }
        else if (Count < Existing)
        {
            Removed.Reset();
            for (int32 Index = Existing - 1; Index >= Count; --Index)
                Removed.Add(Index);
            Mesh.RemoveInstances(Removed, true);
        }
        if (!PartData.IsEmpty())
            PresentPartData(Mesh, Count, Existing);
        PreviousMesh = &Mesh;
        PreviousMeshTransform = MeshTransform;
        Swap(PreviousTransforms, Transforms);
    }
};

double FigureStature(ECommandFigure Command, ERegimentHistoricalFigure Dress)
{
    // Historical proxy riders have a fixed saddle and limb fit shared by both representations.
    if (Dress != ERegimentHistoricalFigure::None)
        return RegimentHistoricalFigureStature(Dress);
    const double Height = Command == ECommandFigure::General ? 198.0
        : Command == ECommandFigure::Commander ? 181.0 : RegimentFigureReferenceHeight;
    return Height / RegimentFigureReferenceHeight;
}

battle::RangedWeapon HistoricalHandProp(bool bAncient, ERegimentHistoricalFigure Style, const battle::UnitSpec& Unit)
{
    using W = battle::RangedWeapon;
    if (battle::IsMountedArchery(Unit) ||
        (Unit.archer && Unit.ranged_weapon == W::Bow && RegimentUsesFantasyBow(Style)) ||
        (Style == ERegimentHistoricalFigure::CrownCrossbow && Unit.ranged_weapon == W::Crossbow))
        return Unit.ranged_weapon;
    if (!bAncient)
        return W::None;
    if (Style == ERegimentHistoricalFigure::Numidian ||
        (Unit.ranged_attack && Unit.ranged_weapon == W::Javelin))
        return W::Javelin;
    if (!Unit.archer)
        return W::None;
    switch (Unit.ranged_weapon)
    {
    case W::Bow:
    case W::Sling:
    case W::Javelin:
        return Unit.ranged_weapon;
    default:
        return W::None;
    }
}

void AddTrainingTarget(FInstanceBatch& Batch, const FTransform& Transform)
{
    const auto Part = [&](FVector Position, FVector Size, const FLinearColor& Color)
    {
        Batch.Transforms.Emplace(Transform.GetRotation(), Transform.TransformPositionNoScale(Position), Size / 100.0);
        Batch.AddPartData(Color, ERegimentFigureSurface::Wood);
    };
    Part({0, 0, 56}, {12, 12, 112}, FLinearColor(.13f, .059f, .026f));
    Part({1, 0, 118}, {10, 70, 88}, FLinearColor(.44f, .26f, .12f));
    Part({7, 0, 118}, {3, 48, 48}, FLinearColor(.80f, .65f, .40f));
    Part({9, 0, 118}, {3, 25, 25}, FLinearColor(.54f, .078f, .056f));
}

void AddProxyFigure(FInstanceBatch& Batch, const FTransform& Transform, const battle::UnitState& Unit,
    ECommandFigure Command, bool bBakedBody, bool bCostumeHead, bool bHandProp, bool bMusket,
    double PikeLength, double FigureScale, double RiderHeight, const FRegimentRiderTack& Tack, double MountScale,
    bool bRefreshedPolearm, ERegimentSarissaRank SarissaRank,
    const FRegimentEraTroop* MountedProfile, const FRegimentEraFirearm* MountedFirearm, const FLinearColor& TeamColor,
    const FRegimentFigureAppearance& Appearance, bool bCarriesOriginalStandard, bool bPatternedStandard, double Stature)
{
    const auto Part = [&](FVector Position, FVector Size, const FLinearColor& Color,
        ERegimentFigureSurface Surface, double Pitch = 0.0)
    {
        const FQuat Rotation = Transform.GetRotation() * FRotator(Pitch, 0.0, 0.0).Quaternion();
        Batch.Transforms.Emplace(Rotation, Transform.TransformPosition(Position * FigureScale),
            Size * Transform.GetScale3D() * (FigureScale / 100.0));
        Batch.AddPartData(Color, Surface);
    };
    constexpr auto Cloth = ERegimentFigureSurface::Cloth;
    constexpr auto Hide = ERegimentFigureSurface::Leather;
    constexpr auto Wood = ERegimentFigureSurface::Wood;
    constexpr auto Metal = ERegimentFigureSurface::Metal;
    const FLinearColor Uniform = TeamColor * Appearance.ClothShade;
    const FLinearColor Timber = FLinearColor(.15f, .078f, .039f) * Appearance.LeatherShade;
    const FLinearColor Steel(.24f, .26f, .28f);
    const bool bMounted = Unit.troop == battle::UnitTroop::Mounted;
    const double Height = RiderHeight / FigureScale;
    const double MountRelativeScale = MountScale / FigureScale;
    const double RiderX = bMounted ? Tack.Seat.X * MountRelativeScale : 0.0;
    if (!bBakedBody)
    {
        const double TorsoHeight = bMounted ? 75.0 : 111.0;
        const double TorsoCenter = bMounted ? 92.0 : 74.0;
        Part({RiderX, 0, TorsoCenter * Stature + Height}, {37, 48, TorsoHeight * Stature}, Uniform, Cloth);
        if (!bCostumeHead)
            Part({RiderX, 0, 145 * Stature + Height}, FVector(29, 29, 35) * Stature, Appearance.Skin, Hide);
    }
    if (bMounted && !bBakedBody)
    {
        Part(FVector(0, 0, 72) * MountRelativeScale, FVector(122, 43, 83) * MountRelativeScale, Appearance.Coat.Body, Hide);
        Part(FVector(64, 0, 106) * MountRelativeScale, FVector(53, 35, 43) * MountRelativeScale,
            Appearance.Coat.Body * .74f + Appearance.Coat.Points * .26f,
            Hide, -22.0);
        const auto Segment = [&](FVector From, FVector To, double Width, const FLinearColor& Color)
        {
            const FQuat Rotation = Transform.GetRotation() * FRotationMatrix::MakeFromZ(To - From).ToQuat();
            Batch.Transforms.Emplace(Rotation, Transform.TransformPosition((From + To) * (.5 * FigureScale)),
                FVector(Width, Width, (To - From).Size()) * Transform.GetScale3D() * (FigureScale / 100.0));
            Batch.AddPartData(Color, Hide);
        };
        for (double Side : {-1.0, 1.0})
        {
            const FVector Hip = Tack.Seat * MountRelativeScale + FVector(0, Side * 13.0 * Stature, 0);
            FVector Ankle = Tack.RightAnkle * MountRelativeScale;
            Ankle.Y *= Side;
            const auto Leg = SolveRegimentLimb(Hip, Ankle, 39.0 * Stature, 38.0 * Stature, FVector::ForwardVector);
            Segment(Hip, Leg.Joint, 16.0 * Stature, Uniform);
            Segment(Leg.Joint, Leg.End, 13.0 * Stature, Timber);
            Part(Leg.End + FVector(4, 0, -4) * Stature, FVector(23, 16, 12) * Stature, Timber, Hide);
        }
    }
    if (Command == ECommandFigure::Standard && bCarriesOriginalStandard)
    {
        if (bPatternedStandard)
            Part({-10, 8, 162 + Height}, {4.2, 4.2, 192}, Timber, Wood);
        else
        {
            Part({-10, 8, 145 + Height}, {10, 10, 131}, Timber, Wood);
            Part({-10, 41, 189 + Height}, {14, 66, 50}, TeamColor, Cloth);
        }
    }
    else if (Command == ECommandFigure::Musician || Command == ECommandFigure::Adjutant || bHandProp)
        return;
    else if (MountedFirearm)
    {
        const FVector Grip(RiderX + (MountedFirearm->Kind == ERegimentFirearmKind::Pistol ? 52.0 : 37.0), 24, 118 + Height);
        for (const auto& Piece : RegimentMountedFirearmModel(MountedFirearm->Kind).Parts)
            Part(Grip + Piece.Center, Piece.Size, Piece.bMetal ? Steel : Timber, Piece.bMetal ? Metal : Wood, Piece.Pitch);
    }
    else if (Command == ECommandFigure::None && (bMusket || battle::UsesGunpowder(Unit.ranged_weapon)) &&
        !Unit.dagger_drawn && !(bMounted && Unit.ranged_attack))
    {
        constexpr double Pitch = 12.0;
        const FVector Grip(12, 28, 96 + Height);
        const FVector Barrel = FRotator(Pitch, 0.0, 0.0).Vector();
        Part(Grip + Barrel * 39.0, {117, 12, 13}, Steel * .62f, Metal, Pitch);
        Part(Grip - Barrel * 21.0 - FVector(0, 0, 6), {38, 15, 18}, Timber, Wood, Pitch + 13.0);
    }
    else if (Command == ECommandFigure::None && RegimentShowsPolearm(Unit, bMusket, MountedProfile))
    {
        if (!bRefreshedPolearm)
        {
            if (bMounted)
            {
                const double Length = bBakedBody ? PikeLength : 214.0;
                Part({28, 33, 106 + Height}, {9, 9, Length}, Timber, Wood, 25.0);
            }
            else
                Part({20, 32, 123 + (PikeLength - 242) * .35}, {12, 12, PikeLength - 15}, Timber, Wood, 15.0);
            return;
        }
        const bool bSarissa = SarissaRank != ERegimentSarissaRank::None;
        const auto Stance = RegimentSarissaStance(SarissaRank);
        const double Pitch = bSarissa ? Stance.Pitch : bMounted ? 25.0 : PikeLength >= 370.0 ? 13.0 : 75.0;
        const FVector Axis = FRotator(Pitch, 0, 0).Vector();
        const FVector Grip = bSarissa ? RegimentSarissaProxyShoulder + Stance.HandOffset : FVector(22, 32, 94.0 + Height);
        Part(Grip + Axis * (PikeLength * .24), {PikeLength, 7, 7}, Timber, Wood, Pitch);
        Part(Grip + Axis * (PikeLength * .74 + 9), {19, 11, 11}, Steel, Metal, Pitch);
    }
    else if (Unit.archer && !Unit.dagger_drawn)
        Part({25, 28, 94 + Height}, {14, 19, 83}, Timber, Wood, -29.0);
    else
        Part({31, 26, 68 + Height}, Unit.dagger_drawn ? FVector(33, 9, 11) : FVector(61, 14, 17), Steel, Metal, 29.0);
}

template <typename ComponentType>
ComponentType* NewFigureComponent(AActor& Owner, USceneComponent& Parent)
{
    auto* Component = NewObject<ComponentType>(&Owner);
    Owner.AddInstanceComponent(Component);
    Component->SetupAttachment(&Parent);
    Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Component->SetCanEverAffectNavigation(false);
    Component->SetMobility(EComponentMobility::Movable);
    return Component;
}

class FDragonBreathSprites
{
public:
    void Present(AActor& Owner, const FPresentationCamera& Camera, TConstArrayView<FDragonBreathCard> Cards)
    {
        if (!Cards.IsEmpty() && !bTriedResources)
        {
            bTriedResources = true;
            Base.Reset(LoadObject<UMaterialInterface>(nullptr,
                TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent")));
            if (Base)
                Plane.Reset(MakePlane(Owner, *Base));
        }
        if (!Plane)
            return;

        int32 Used[int32(RegimentAreaSpells::ELayer::Count)]{};
        const FVector Normal = -Camera.Rotation.Vector();
        const FVector Up = Camera.Rotation.RotateVector(FVector::UpVector);
        for (const auto& Card : Cards)
        {
            using Layer = RegimentAreaSpells::ELayer;
            const int32 Index = int32(Card.Layer);
            auto& Pool = Pools[Index];
            const int32 Capacity = Card.Layer == Layer::Flame || Card.Layer == Layer::Storm
                ? DragonBreathMainCapacity : 12;
            const int32 Slot = Used[Index];
            if (Slot >= Capacity || Card.Tint.A < .015f)
                continue;
            if (Slot >= Pool.Num())
            {
                const int32 Variant = Slot % 2;
                auto& Texture = Textures[Index][Variant];
                if (!Texture)
                    Texture.Reset(RegimentAreaSpells::MakeTexture(Card.Layer, Variant));
                if (!Texture)
                    continue;

                auto* Sprite = NewFigureComponent<UStaticMeshComponent>(Owner, *Owner.GetRootComponent());
                auto* Paint = UMaterialInstanceDynamic::Create(Base.Get(), Sprite);
                Paint->SetTextureParameterValue(TEXT("SlateUI"), Texture.Get());
                Paint->SetScalarParameterValue(TEXT("OpacityFromTexture"), 1.f);
                Sprite->SetStaticMesh(Plane.Get());
                Sprite->SetMaterial(0, Paint);
                Sprite->SetAbsolute(true, true, true);
                Sprite->SetCastShadow(false);
                Sprite->SetVisibility(false);
                Sprite->ComponentTags.Add(TEXT("DragonBreathSprite"));
                Sprite->RegisterComponent();
                Pool.Add({Sprite, Paint, FLinearColor::Transparent});
            }
            auto& Sprite = Pool[Slot];
            if (auto* Component = Sprite.Component.Get())
            {
                const FVector Direction = FVector::VectorPlaneProject(Card.Direction, Normal).GetSafeNormal(
                    UE_DOUBLE_SMALL_NUMBER, Up);
                const FQuat Facing = FRotationMatrix::MakeFromZX(Normal, Direction).ToQuat();
                Component->SetWorldTransform(FTransform(Facing, Card.Center,
                    FVector(Card.Length * .01, Card.Width * .01, 1.)));
                if (Sprite.Tint != Card.Tint)
                {
                    if (auto* Paint = Sprite.Material.Get())
                        Paint->SetVectorParameterValue(TEXT("TintColorAndOpacity"), Card.Tint);
                    Sprite.Tint = Card.Tint;
                }
                if (!Component->IsVisible())
                    Component->SetVisibility(true);
            }
            ++Used[Index];
        }
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Pools); ++Index)
            for (int32 Slot = Used[Index]; Slot < Pools[Index].Num(); ++Slot)
                if (auto* Component = Pools[Index][Slot].Component.Get(); Component && Component->IsVisible())
                    Component->SetVisibility(false);
    }

    void Clear()
    {
        for (auto& Pool : Pools)
        {
            for (const auto& Sprite : Pool)
                if (auto* Component = Sprite.Component.Get())
                    Component->DestroyComponent();
            Pool.Reset();
        }
    }

private:
    struct FSprite
    {
        TWeakObjectPtr<UStaticMeshComponent> Component;
        TWeakObjectPtr<UMaterialInstanceDynamic> Material;
        FLinearColor Tint;
    };

    static UStaticMesh* MakePlane(AActor& Owner, UMaterialInterface& Material)
    {
        FMeshDescription Description;
        FStaticMeshAttributes Attributes(Description);
        Attributes.Register();
        auto Uvs = Attributes.GetVertexInstanceUVs();
        Uvs.SetNumChannels(1);
        auto Positions = Attributes.GetVertexPositions();
        const auto Group = Description.CreatePolygonGroup();
        const FName Slot(TEXT("DragonBreath"));
        Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
        const FVector3f Corners[] = {{-50, -50, 0}, {-50, 50, 0}, {50, 50, 0}, {50, -50, 0}};
        TArray<FVertexInstanceID, TInlineAllocator<4>> Instances;
        for (const FVector3f& Corner : Corners)
        {
            const auto Vertex = Description.CreateVertex();
            Positions[Vertex] = Corner;
            const auto Instance = Description.CreateVertexInstance(Vertex);
            Attributes.GetVertexInstanceNormals()[Instance] = FVector3f::UpVector;
            Attributes.GetVertexInstanceTangents()[Instance] = FVector3f::RightVector;
            Attributes.GetVertexInstanceBinormalSigns()[Instance] = 1.f;
            Attributes.GetVertexInstanceColors()[Instance] = FVector4f(1, 1, 1, 1);
            // The existing flame texture has its narrow tip at the top. Local +X follows the jet.
            Uvs.Set(Instance, 0, FVector2f(.5f + .01f * Corner.Y, .5f - .01f * Corner.X));
            Instances.Add(Instance);
        }
        Description.CreatePolygon(Group, Instances);
        auto* Mesh = NewObject<UStaticMesh>(&Owner, NAME_None, RF_Transient);
        Mesh->bSupportRayTracing = false;
        Mesh->GetStaticMaterials().Emplace(&Material, Slot);
        UStaticMesh::FBuildMeshDescriptionsParams Params;
        Params.bFastBuild = true;
        Params.bCommitMeshDescription = false;
        Params.bMarkPackageDirty = false;
        return Mesh->BuildFromMeshDescriptions({&Description}, Params) ? Mesh : nullptr;
    }

    bool bTriedResources = false;
    TStrongObjectPtr<UMaterialInterface> Base;
    TStrongObjectPtr<UStaticMesh> Plane;
    TStrongObjectPtr<UTexture2D> Textures[int32(RegimentAreaSpells::ELayer::Count)][2];
    TArray<FSprite> Pools[int32(RegimentAreaSpells::ELayer::Count)];
};

bool IsPegasusFigure(ERegimentHistoricalFigure Dress)
{
    return Dress == ERegimentHistoricalFigure::ElfRider || Dress == ERegimentHistoricalFigure::ElfBowRider;
}

struct FAncientMeshBatch
{
    TStrongObjectPtr<UStaticMesh> Mesh;
    int32 PaintSlot = INDEX_NONE;
    int32 CoatSlot = INDEX_NONE;
    FInstanceBatch Batches[2];
    TWeakObjectPtr<UInstancedStaticMeshComponent> Components[2];
    bool bCastShadow = false;

    void Create(AActor& Owner, const FRegimentAncientFigure& Figure, UMaterialInterface* BaseMaterial,
        bool bTint = false, ERegimentAncientMaterial TintMaterial = ERegimentAncientMaterial::Hide)
    {
        Mesh.Reset(MakeRegimentAncientMesh(Owner, Figure, BaseMaterial, PaintSlot,
            bTint ? &CoatSlot : nullptr, TintMaterial));
    }

    void CreateHistoricalProxy(AActor& Owner, ERegimentHistoricalFigure Dress, bool bFlying, UMaterialInterface* BaseMaterial,
        bool bTint, ERegimentAncientMaterial TintMaterial = ERegimentAncientMaterial::Hide)
    {
        Create(Owner, BuildRegimentHistoricalProxy(Dress, ERegimentSarissaRank::None, bFlying), BaseMaterial, bTint, TintMaterial);
        bCastShadow = IsPegasusFigure(Dress) || Dress == ERegimentHistoricalFigure::BansrotMarshal;
    }

    void Reset()
    {
        for (auto& Batch : Batches)
        {
            Batch.Transforms.Reset();
            Batch.PartData.Reset();
        }
    }

    void Present(AActor& Owner, USceneComponent& Parent, UMaterialInterface* Blue, UMaterialInterface* Orange,
        UMaterialInterface* CoatMaterial = nullptr, bool bProxyEquipment = false)
    {
        if (!Mesh)
            return;
        for (int32 Side = 0; Side < 2; ++Side)
        {
            auto& Batch = Batches[Side];
            if (!Components[Side].IsValid() && !Batch.Transforms.IsEmpty())
            {
                auto* Component = NewFigureComponent<UInstancedStaticMeshComponent>(Owner, Parent);
                Component->SetStaticMesh(Mesh.Get());
                if (bProxyEquipment && Mesh->GetNumLODs() > 1)
                    Component->SetForcedLodModel(2);
                Component->SetCastShadow(bCastShadow);
                if (auto* Paint = Side == 0 ? Blue : Orange; PaintSlot != INDEX_NONE && Paint)
                    Component->SetMaterial(PaintSlot, Paint);
                if (CoatSlot != INDEX_NONE && CoatMaterial)
                {
                    Component->SetNumCustomDataFloats(RegimentFigurePartDataCount);
                    Component->SetMaterial(CoatSlot, CoatMaterial);
                }
                Component->RegisterComponent();
                Component->SetComponentTickEnabled(false);
                Components[Side] = Component;
            }
            if (auto* Component = Components[Side].Get())
                Batch.Present(*Component);
        }
    }

    void PresentEquipment(AActor& Owner, USceneComponent& Parent, UMaterialInterface* Blue, UMaterialInterface* Orange)
    {
        Present(Owner, Parent, Blue, Orange, nullptr, true);
    }

    void Destroy() const
    {
        for (const auto& Component : Components)
            if (auto* Live = Component.Get())
                Live->DestroyComponent();
    }
};

#include "RegimentCinderMesh.inl"

struct FCreatureMeshBatch : FAncientMeshBatch
{
    FAncientMeshBatch Sections[int32(ERegimentCreaturePart::Count)];

    void CreateCreature(AActor& Owner, ERegimentFantasyCreature Creature, UMaterialInterface* Material)
    {
        bCastShadow = Creature == ERegimentFantasyCreature::FireDragon || Creature == ERegimentFantasyCreature::IceDragon;
        if (bCastShadow && CreateDragon(Owner, Material, Creature == ERegimentFantasyCreature::IceDragon))
            return;

        FAncientMeshBatch::Create(Owner, BuildRegimentFallenCreature(Creature), Material);
        for (int32 I = 0; I < int32(ERegimentCreaturePart::Count); ++I)
        {
            const auto Section = RegimentCreatureSection(Creature, ERegimentCreaturePart(I));
            if (!Section.Parts.IsEmpty())
            {
                Sections[I].Create(Owner, Section, Material);
                Sections[I].bCastShadow = bCastShadow;
            }
        }
    }

    bool CreateDragon(AActor& Owner, UMaterialInterface* Material, bool bIce)
    {
        using Part = ERegimentCreaturePart;
        FCinderMesh Cinder;
        if (!ensure(Cinder.Read(Owner, Material, bIce)))
            return false;
        TStrongObjectPtr<UStaticMesh> Fallen(Cinder.Build(Owner, Part::Count));
        if (!Fallen)
            return false;
        TStrongObjectPtr<UStaticMesh> Parts[int32(Part::Count)];
        for (int32 Index = 0; Index < int32(Part::Count); ++Index)
        {
            if (Part(Index) == Part::LoadedStone)
                continue;
            Parts[Index].Reset(Cinder.Build(Owner, Part(Index)));
            if (!Parts[Index])
                return false;
        }
        Mesh = MoveTemp(Fallen);
        for (int32 Index = 0; Index < int32(Part::Count); ++Index)
        {
            Sections[Index].Mesh = MoveTemp(Parts[Index]);
            Sections[Index].bCastShadow = bCastShadow;
        }
        return true;
    }

    void AddPose(int32 Side, ERegimentFantasyCreature Creature, const FRegimentCreatureMotion& Motion,
        const FTransform& World, FVisualFrame* Frame = nullptr, int32 Root = INDEX_NONE)
    {
        for (int32 I = 0; I < int32(ERegimentCreaturePart::Count); ++I)
        {
            const auto Part = ERegimentCreaturePart(I);
            if (Part == ERegimentCreaturePart::LoadedStone && !RegimentLizardShowsStone(Motion.ShotAge))
                continue;
            if (Sections[I].Mesh)
            {
                auto& Batch = Sections[I].Batches[Side];
                Batch.Transforms.Add(RegimentCreaturePartPose(Creature, Part, Motion) * World);
                if (Frame)
                    Batch.TrackLast(*Frame, Root);
            }
        }
    }

    void Reset() { for (auto& Section : Sections) Section.Reset(); }
    void Present(AActor& Owner, USceneComponent& Parent, UMaterialInterface* Blue, UMaterialInterface* Orange)
    {
        for (auto& Section : Sections)
            Section.Present(Owner, Parent, Blue, Orange);
    }
    void Destroy() const
    {
        FAncientMeshBatch::Destroy();
        for (const auto& Section : Sections)
            Section.Destroy();
    }
};

struct FHistoricalOutfitBatch
{
    FAncientMeshBatch Segments[int32(ERegimentFigureAnchor::Count)];
};

struct FAnimatedPlatformBatch
{
    FAncientMeshBatch Hardware;
    FAncientMeshBatch Living;

    void Create(AActor& Owner, const FRegimentAncientFigure& Model, UMaterialInterface* Material)
    {
        Hardware.Create(Owner, RegimentPlatformSection(Model, false), Material);
        Living.Create(Owner, RegimentPlatformSection(Model, true), Material);
    }

    bool AddIdle(int32 Side, const FTransform& Pose, double Breath, double Amplitude)
    {
        if (!Hardware.Mesh || !Living.Mesh)
            return false;
        Hardware.Batches[Side].Transforms.Add(Pose);
        Living.Batches[Side].Transforms.Add(RegimentStandingFigurePose(Pose, Breath, Amplitude));
        return true;
    }

    void Reset()
    {
        Hardware.Reset();
        Living.Reset();
    }

    void Present(AActor& Owner, USceneComponent& Parent, UMaterialInterface* Blue, UMaterialInterface* Orange)
    {
        Hardware.Present(Owner, Parent, Blue, Orange);
        Living.Present(Owner, Parent, Blue, Orange);
    }

    void Destroy() const
    {
        Hardware.Destroy();
        Living.Destroy();
    }
};

UStaticMeshComponent* NewFigureProp(AActor& Owner, USceneComponent& Parent, UStaticMesh& Mesh,
    UMaterialInterface* Material)
{
    auto* Prop = NewFigureComponent<UStaticMeshComponent>(Owner, Parent);
    Prop->SetStaticMesh(&Mesh);
    if (Material)
        Prop->SetMaterial(0, Material);
    Prop->RegisterComponent();
    Prop->SetComponentTickEnabled(false);
    return Prop;
}

void PresentAttachedOutfit(AActor& Owner, FFigureComponents& Figure, TConstArrayView<FRegimentOutfitAttachment> Pose,
    UMaterialInterface* Paint, UMaterialInterface* PartMaterial)
{
    for (int32 Index = Pose.Num(); Index < Figure.AttachedOutfit.Num(); ++Index)
        if (auto* Part = Figure.AttachedOutfit[Index].Get())
            Part->DestroyComponent();
    Figure.AttachedOutfit.SetNum(Pose.Num());
    for (int32 Index = 0; Index < Pose.Num(); ++Index)
    {
        const auto& Item = Pose[Index];
        USceneComponent* Parent = Item.bOnMount ? static_cast<USceneComponent*>(Figure.Mount.Get()) : Figure.Figure.Get();
        if (!Parent)
            continue;
        auto* Mesh = Item.Mesh;
        auto& Slot = Figure.AttachedOutfit[Index];
        auto* Component = Slot.Get();
        if (Component && (Component->GetStaticMesh() != Mesh || Component->GetAttachParent() != Parent))
        {
            Component->DestroyComponent();
            Component = nullptr;
        }
        if (!Component)
        {
            Component = NewFigureProp(Owner, *Parent, *Mesh, nullptr);
            Component->SetVisibility(Parent->IsVisible());
            if (Paint && Item.PaintSlot != INDEX_NONE)
                Component->SetMaterial(Item.PaintSlot, Paint);
            if (PartMaterial && Item.TintSlot != INDEX_NONE)
                if (auto* Tint = UMaterialInstanceDynamic::Create(PartMaterial, Component))
                {
                    Tint->SetVectorParameterValue(TEXT("PartColor"), Item.Tint);
                    Tint->SetScalarParameterValue(TEXT("PartSurface"), float(ERegimentFigureSurface::Leather));
                    Component->SetMaterial(Item.TintSlot, Tint);
                }
            Component->SetCastShadow(false);
            Slot = Component;
        }
        Component->SetRelativeTransform(Item.RelativePose);
    }
}

void AddPaintedPart(UInstancedStaticMeshComponent& Mesh, const FTransform& Transform,
    const FLinearColor& Color, ERegimentFigureSurface Surface)
{
    const int32 Index = Mesh.AddInstance(Transform);
    if (Mesh.NumCustomDataFloats == RegimentFigurePartDataCount)
    {
        const float Data[] = {Color.R, Color.G, Color.B, float(Surface)};
        Mesh.SetCustomData(Index, MakeArrayView(Data));
    }
}

UInstancedStaticMeshComponent* NewBayonetMusket(AActor& Owner, USceneComponent& Parent,
    UStaticMesh& Block, UMaterialInterface* PartMaterial, UMaterialInterface* WoodMaterial)
{
    auto* Musket = NewFigureComponent<UInstancedStaticMeshComponent>(Owner, Parent);
    Musket->SetStaticMesh(&Block);
    if (PartMaterial)
    {
        Musket->SetMaterial(0, PartMaterial);
        Musket->SetNumCustomDataFloats(RegimentFigurePartDataCount);
    }
    else if (WoodMaterial)
        Musket->SetMaterial(0, WoodMaterial);
    AddPaintedPart(*Musket, FTransform(FQuat::Identity, FVector(30, 0, 0), FVector(.88, .052, .063)),
        FLinearColor(.13f, .14f, .16f), ERegimentFigureSurface::Metal);
    AddPaintedPart(*Musket, FTransform(FRotator(13, 0, 0), FVector(-21, 0, -6), FVector(.34, .10, .16)),
        FLinearColor(.14f, .063f, .028f), ERegimentFigureSurface::Wood);
    Musket->RegisterComponent();
    Musket->SetComponentTickEnabled(false);
    return Musket;
}

UInstancedStaticMeshComponent* NewMountedFirearm(AActor& Owner, USceneComponent& Parent, UStaticMesh& Block,
    UMaterialInterface* PartMaterial, UMaterialInterface* WoodMaterial, ERegimentFirearmKind Kind)
{
    auto* Gun = NewFigureComponent<UInstancedStaticMeshComponent>(Owner, Parent);
    Gun->SetStaticMesh(&Block);
    Gun->SetMaterial(0, PartMaterial ? PartMaterial : WoodMaterial);
    if (PartMaterial)
        Gun->SetNumCustomDataFloats(RegimentFigurePartDataCount);
    for (const auto& Piece : RegimentMountedFirearmModel(Kind).Parts)
        AddPaintedPart(*Gun, FTransform(FRotator(Piece.Pitch, 0, 0), Piece.Center, Piece.Size / 100.0),
            Piece.bMetal ? FLinearColor(.20f, .22f, .24f) : FLinearColor(.19f, .092f, .043f),
            Piece.bMetal ? ERegimentFigureSurface::Metal : ERegimentFigureSurface::Wood);
    Gun->RegisterComponent();
    Gun->SetComponentTickEnabled(false);
    return Gun;
}

UInstancedStaticMeshComponent* NewHistoricalMount(AActor& Owner, USceneComponent& Parent,
    const FAncientMeshBatch& Model, UMaterialInterface* Paint, UMaterialInterface* CoatMaterial,
    const FRegimentHorseCoat& Coat)
{
    auto* Mount = NewFigureComponent<UInstancedStaticMeshComponent>(Owner, Parent);
    Mount->SetStaticMesh(Model.Mesh.Get());
    if (Model.PaintSlot != INDEX_NONE && Paint)
        Mount->SetMaterial(Model.PaintSlot, Paint);
    if (Model.CoatSlot != INDEX_NONE && CoatMaterial)
    {
        Mount->SetMaterial(Model.CoatSlot, CoatMaterial);
        Mount->SetNumCustomDataFloats(RegimentFigurePartDataCount);
    }
    AddPaintedPart(*Mount, FTransform::Identity, Coat.Body, ERegimentFigureSurface::Leather);
    Mount->RegisterComponent();
    Mount->SetComponentTickEnabled(false);
    return Mount;
}

UInstancedStaticMeshComponent* NewMount(AActor& Owner, USceneComponent& Parent,
    UStaticMesh& Block, UMaterialInterface* PartMaterial, UMaterialInterface* FallbackMaterial,
    const FRegimentHorseCoat& Coat)
{
    // Horse-local X is forward. The legs, neck and head remain one rendered component.
    auto* Horse = NewFigureComponent<UInstancedStaticMeshComponent>(Owner, Parent);
    Horse->SetStaticMesh(&Block);
    if (PartMaterial)
    {
        Horse->SetMaterial(0, PartMaterial);
        Horse->SetNumCustomDataFloats(RegimentFigurePartDataCount);
    }
    else if (FallbackMaterial)
        Horse->SetMaterial(0, FallbackMaterial);
    const auto AddPart = [&](FVector Position, FVector Size, double Pitch = 0.0, bool bPoints = false)
    {
        constexpr double LengthScale = .72;
        Position.X *= LengthScale;
        Size.X *= LengthScale;
        AddPaintedPart(*Horse, FTransform(FRotator(Pitch, 0.0, 0.0), Position, Size / 100.0),
            bPoints ? Coat.Points : Coat.Body, ERegimentFigureSurface::Leather);
    };
    AddPart({ -7, 0, 94 }, { 128, 50, 48 });
    AddPart({ -60, 0, 93 }, { 35, 54, 53 });
    AddPart({ 48, 0, 100 }, { 38, 41, 46 });
    AddPart({ 55, 0, 130 }, { 28, 32, 57 }, -25.0);
    AddPart({ 82, 0, 153 }, { 44, 30, 26 }, -12.0);
    AddPart({ 103, 0, 144 }, { 27, 26, 19 }, -12.0, true);
    for (double Side : { -1.0, 1.0 })
        AddPart({ 73, Side * 9.0, 173 }, { 10, 8, 18 }, 12.0);
    for (double X : { -61.0, 50.0 })
    for (double Y : { -17.0, 17.0 })
        AddPart({ X, Y, 39 }, { 14, 13, 80 }, X < 0.0 ? -7.0 : 7.0, true);
    AddPart({ -78, 0, 73 }, { 14, 18, 47 }, 24.0, true);
    Horse->RegisterComponent();
    Horse->SetComponentTickEnabled(false);
    return Horse;
}
}

static FText SiegeEquipmentName(battle::SiegeEquipmentKind Kind)
{
    return Kind == battle::SiegeEquipmentKind::Ladder
        ? LOCTEXT("SiegeEquipmentLadder", "Лестница") : LOCTEXT("SiegeEquipmentRam", "Таран");
}

struct FRegimentMagicPulse
{
    FVector Source;
    FVector Center;
    battle::Tick Start;
    battle::SpellKind Spell;
    bool bSucceeded;
    battle::UnitId RaisedUnit;
    FVector WallExtent = FVector::ZeroVector;
    battle::UnitId Caster;
    bool bContinueWindup = false;
};

struct FRegimentGraveHarvest
{
    FVector Body;
    battle::UnitId Mage;
    battle::Tick Start;
};

constexpr int32 MaxGraveHarvests = 128;

static const auto& OfficerDigitKeys()
{
    static const FKey Keys[] = {EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four,
        EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
    return Keys;
}

enum class EOfficerHotkeyAction { None, Saved, NoOfficerToSave, Queued, AlreadyControlled, Unavailable, PersonalKey };

enum class EPilotAltitudeInput { None, Climb, Descend };

struct FPilotAltitudeKeys
{
    battle::UnitId PendingControlTap;
    bool bControlWasHeld = false;

    EPilotAltitudeInput Sample(battle::UnitId Pilot, bool bSpacePressed, bool bSpaceHeld,
        bool bControlPressed, bool bControlHeld, bool bControlReleased, bool bDigit)
    {
        const bool bStartedControl = bControlPressed && !bControlWasHeld;
        bControlWasHeld = bControlHeld;
        const bool bControl = bControlPressed || bControlHeld || bControlReleased;
        if (!Pilot || ((bDigit || bSpacePressed || bSpaceHeld) && bControl))
        {
            PendingControlTap = {};
            return EPilotAltitudeInput::None;
        }

        if (PendingControlTap != Pilot)
            PendingControlTap = {};
        if (bStartedControl)
            PendingControlTap = Pilot;
        // A release distinguishes a standalone tap from the Ctrl+digit possession shortcut.
        if (!bControlHeld)
        {
            const bool bDescend = bControlReleased && PendingControlTap == Pilot;
            PendingControlTap = {};
            if (bDescend)
                return EPilotAltitudeInput::Descend;
        }
        return bSpacePressed ? EPilotAltitudeInput::Climb : EPilotAltitudeInput::None;
    }
};

TOptional<battle::FlightAltitude> NextPilotAltitude(battle::FlightAltitude Current, bool bSkiff, EPilotAltitudeInput Input)
{
    using Altitude = battle::FlightAltitude;
    if (Input == EPilotAltitudeInput::Climb && Current != Altitude::High)
        return Current == Altitude::Ground ? Altitude::Low : Altitude::High;
    if (Input == EPilotAltitudeInput::Descend && Current != Altitude::Ground)
    {
        if (Current == Altitude::High)
            return Altitude::Low;
        if (!bSkiff)
            return Altitude::Ground;
    }
    return {};
}

struct FOfficerHotkeyPress
{
    EOfficerHotkeyAction Action = EOfficerHotkeyAction::None;
    int32 Digit = 0;
};

struct FDragonImpact
{
    battle::UnitId Source{};
    battle::EventId Launch{};
    battle::Tick Until{};
    bool bHit = false;

    void Observe(const battle::BattleEvent& Event)
    {
        if (!Event.cause || (Event.kind != battle::EventKind::Hit && Event.kind != battle::EventKind::Miss))
            return;
        // The cone resolves once per victim. Any damaging hit wins over misses from that launch.
        if (Launch != Event.cause || Source != Event.source)
        {
            Source = Event.source;
            Launch = Event.cause;
            bHit = false;
        }
        bHit |= Event.kind == battle::EventKind::Hit && Event.amount > 0.f;
        Until = Event.tick + 4 * FRegimentBattlePlayback::StepsPerSecond;
    }

    FText Status(battle::UnitId Dragon, battle::Tick Tick, const FText& Readiness) const
    {
        if (Source != Dragon || Tick >= Until)
            return Readiness;
        const auto Impact = bHit ? LOCTEXT("BreathImpact", "Дыхание попало в цель") : LOCTEXT("BreathMissed", "Промах");
        return Readiness.IsEmpty() ? Impact : FText::Format(LOCTEXT("BreathAndRecovery", "{0}\n{1}"), Impact, Readiness);
    }
};

struct FRegimentBattleSession
{
    FDragonImpact DragonImpact;
    RegimentBattleCrisis::Observer CrisisObserver;
    std::optional<RegimentBattleCrisis::Result> CrisisResult;
    TOptional<battle::Tick> LastCrisisTick;
    FRegimentBattleCrisisCard CrisisCard;
#if WITH_DEV_AUTOMATION_TESTS
    std::optional<RegimentBattleCrisis::Result> CrisisPreview;
    bool bBuildCrisisPreview = false;
#endif

    FRegimentHintMotion ContextHintMotion;
    uint64 ContextHintSampleTick = 0;
    bool bHintSeesEnemy = false;

    explicit FRegimentBattleSession(battle::World&& InWorld, bool bInCampaign, battle::MarchField Field,
        battle::MarchTerrain Terrain, FGuid PresetId = {})
        : Simulation(std::move(InWorld)), MergonFortress(RegimentMergon::FindFortress(PresetId)), bCampaign(bInCampaign)
    {
        if (Terrain == battle::MarchTerrain::River || Terrain == battle::MarchTerrain::StirlingBridge ||
            Terrain == battle::MarchTerrain::Bouvines)
            for (const auto& Area : Simulation.scenario.obstacles)
                if (Area.feature == battle::TerrainFeature::Bridge)
                    Bridges.Emplace(Area, GetHill());
        if (Terrain == battle::MarchTerrain::Palaepaphos)
            for (const auto& Area : Simulation.scenario.obstacles)
                if (Area.feature == battle::TerrainFeature::RedoubtRamp || Area.feature == battle::TerrainFeature::RedoubtBank)
                    PalaepaphosEarthworks.Add(Area);
        if (bCampaign)
        {
            auto Grid = MakeMissionNavigation(Simulation.scenario.obstacles, Field);
            TraceGrid = Grid.Geometry();
            Navigation = MakeUnique<battle::GridNavigationService>(std::move(Grid));
        }
        else
        {
            Opening.Emplace(Simulation);
            Navigation = MakeUnique<battle::FlatNavigationService>();
        }
        for (const auto& Officer : Simulation.officers)
        {
            auto Figure = ECommandFigure::Officer;
            if (bCampaign && Simulation.command_state)
            {
                switch (Officer.role)
                {
                    case 1:
                    {
                        const auto& Nodes = Simulation.command_state->hierarchy.nodes;
                        const bool bArmyCommander = std::ranges::any_of(Nodes, [&](const auto& Node)
                        {
                            return Node.level == battle::command::Level::Army && Node.commander == Officer.id;
                        });
                        const bool bLieutenant = std::ranges::any_of(Nodes, [&](const auto& Node)
                        {
                            return Node.level == battle::command::Level::Group &&
                                std::ranges::find(Node.succession, Officer.id) != Node.succession.end();
                        });
                        Figure = bArmyCommander ? ECommandFigure::General
                            : bLieutenant ? ECommandFigure::Officer : ECommandFigure::Commander;
                        break;
                    }
                    case 3: Figure = ECommandFigure::Standard; break;
                    case 4: Figure = ECommandFigure::Musician; break;
                    default: break;
                }
            }
            OfficerUnits.Add(Officer.unit.value, Figure);
        }
        if (Simulation.command_state)
            for (const auto& Assignment : Simulation.command_state->hierarchy.support)
            {
                using Duty = battle::command::SupportDuty;
                ECommandFigure Figure;
                switch (Assignment.duty)
                {
                case Duty::Adjutant: Figure = ECommandFigure::Adjutant; break;
                case Duty::Bodyguard: Figure = ECommandFigure::Bodyguard; break;
                case Duty::StandardBearer: Figure = ECommandFigure::Standard; break;
                case Duty::Musician: Figure = ECommandFigure::Musician; break;
                default: continue;
                }
                const auto Staff = std::ranges::find(Simulation.officers, Assignment.officer, &battle::OfficerSpec::id);
                if (Staff != Simulation.officers.end())
                    OfficerUnits.Add(Staff->unit.value, Figure);
            }
        TMap<uint64, int32> MountedBalance;
        for (const auto& Unit : Simulation.units)
            if (Unit.regiment && !OfficerUnits.Contains(Unit.id.value) && !battle::IsSiegeEngine(Unit.platform) &&
                Unit.platform != battle::BattlePlatform::FieldGun)
            {
                const bool bMounted = Unit.troop == battle::UnitTroop::Mounted ||
                    Unit.platform == battle::BattlePlatform::ScythedChariot;
                MountedBalance.FindOrAdd(Unit.regiment.value) += bMounted ? 1 : -1;
            }
        for (const auto& Entry : MountedBalance)
            if (Entry.Value > 0)
                MountedAudioRegiments.Add(Entry.Key);
        PreviousFormationAudioPositions.Reserve(int32(Simulation.regiments.size()));

        if (Simulation.command_state)
            for (const auto& Node : Simulation.command_state->hierarchy.nodes)
            {
                if (Node.level != battle::command::Level::Army || Node.team != 0 || !Node.commander)
                    continue;
                const auto General = std::ranges::find(Simulation.officers, Node.commander, &battle::OfficerSpec::id);
                if (General != Simulation.officers.end() && IsOfficerAvailable(General->unit))
                {
                    OfficerHotkeys[1] = General->unit;
                    break;
                }
            }
    }

    battle::World Simulation;
    const FMergonFortress* MergonFortress = nullptr;
    TArray<battle::Obstacle, TInlineAllocator<2>> PalaepaphosEarthworks;
    TArray<FRegimentBridgeDeck, TInlineAllocator<2>> Bridges;
    const FRegimentEraFaction* Factions[2] = {};
    const FRegimentEraFaction* RosterFactions[MissionRosterCapacity] = {};
    TMap<uint64, const FRegimentEraFaction*> GroupOfficerFactions;
    const FRegimentEraFaction* FigureFaction(const battle::UnitState& Unit, int32 Side) const
    {
        if (const int32 Slot = MissionAuthoredRegimentSlot(Unit.regiment); Slot != INDEX_NONE)
            if (const auto* Faction = RosterFactions[Slot])
                return Faction;
        if (!Unit.regiment)
            if (const auto* Faction = GroupOfficerFactions.FindRef(Unit.id.value))
                return Faction;
        return Factions[Side];
    }
    FStringView EraId;
    RegimentOfficerOrders::FFormationContext FormationContext(int32 Team) const
    {
        const auto* Faction = Factions[Team == 0 ? 0 : 1];
        return {EraId, Faction ? FStringView(Faction->Id) : FStringView()};
    }
    const FRegimentEraTroop* MountedProfiles[MissionRosterCapacity] = {};
    TOptional<ERegimentFantasyCreature> DragonProfiles[MissionRosterCapacity];
    bool BakerRifles[MissionRosterCapacity] = {};
    bool bKneelingFireProfiles[MissionRosterCapacity] = {};
    bool bAncient = false;
    TOptional<FRegimentBattleOpening> Opening;
    TUniquePtr<battle::NavigationService> Navigation;
    struct FEquipmentVisual
    {
        TWeakObjectPtr<UStaticMeshComponent> Mesh;
        TArray<TWeakObjectPtr<UStaticMeshComponent>> LightRam;
    };
    TArray<FEquipmentVisual> SiegeMeshes;
    TWeakObjectPtr<UInstancedStaticMeshComponent> SiegeMantlets;
    struct FTowerVisual
    {
        TWeakObjectPtr<UStaticMeshComponent> Body;
        TWeakObjectPtr<UStaticMeshComponent> Bridge;
        TWeakObjectPtr<UStaticMeshComponent> Ropes[2];
    };
    TArray<FTowerVisual> SiegeTowers;

    void PresentDaykanEquipment(AActor& Owner, const FVector& Origin, UStaticMesh* Cylinder, UMaterialInterface* PartMaterial)
    {
        if (auto* Instances = SiegeMantlets.Get())
        {
            int32 Index = int32(Simulation.scenario.siege_mantlets.size());
            for (const auto& Mantlet : Simulation.siege_mantlets)
            {
                const FQuat Facing(FVector::UpVector, Mantlet.pose.yaw);
                Instances->UpdateInstanceTransform(Index++, FTransform(Facing, WorldLocation(Mantlet.pose.position, Origin)),
                    true, true, true);
            }
        }
        if (Simulation.siege_towers.empty())
            return;
        if (SiegeTowers.IsEmpty())
        {
            SiegeTowers.SetNum(int32(Simulation.siege_towers.size()));
            auto* Body = LoadObject<UStaticMesh>(nullptr, RegimentSiegePresentation::TowerBodyAsset);
            auto* Bridge = LoadObject<UStaticMesh>(nullptr, RegimentSiegePresentation::TowerBridgeAsset);
            auto* Hemp = PartMaterial ? UMaterialInstanceDynamic::Create(PartMaterial, &Owner) : nullptr;
            if (Hemp)
                Hemp->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(FColor(119, 96, 65)));
            for (auto& Visual : SiegeTowers)
            {
                if (Body)
                    Visual.Body = NewFigureProp(Owner, *Owner.GetRootComponent(), *Body, nullptr);
                if (Bridge)
                    Visual.Bridge = NewFigureProp(Owner, *Owner.GetRootComponent(), *Bridge, nullptr);
                if (Body && Bridge && Cylinder)
                    for (auto& Rope : Visual.Ropes)
                    {
                        Rope = NewFigureProp(Owner, *Owner.GetRootComponent(), *Cylinder, Hemp);
                        Rope->SetCastShadow(false);
                    }
            }
        }
        using Phase = battle::SiegeTowerPhase;
        const double Scale = Simulation.scenario.fortress->wall_half_thickness / .8;
        for (int32 Index = 0; Index < SiegeTowers.Num(); ++Index)
        {
            const auto& Tower = Simulation.siege_towers[Index];
            const auto& Visual = SiegeTowers[Index];
            const auto Ground = WorldLocation(Tower.pose.position, Origin);
            auto Parapet = Tower.landing;
            Parapet.z = battle::SiegeTowerBridgeElevation(*Simulation.scenario.fortress, Tower);
            const auto Landing = WorldLocation(Parapet, Origin);
            const double Height = Landing.Z - Ground.Z;
            const FVector Size(100. * Scale, 100. * Scale, Height / battle::SiegeTowerBridgeHeightM);
            const FQuat Facing(FRotator(0., FMath::RadiansToDegrees(double(Tower.pose.yaw)) - 90., 0.));
            const double SincePhase = double(Simulation.tick - Tower.phase_started) + VisualAlpha();
            const bool bDestroyed = Tower.phase == Phase::Destroyed;
            const double Collapse = bDestroyed ? FMath::SmoothStep(0., 1., SincePhase / 24.) : 0.;
            const FQuat Lean(FVector::RightVector, Collapse * .95);
            const FTransform BodyPose(Facing * Lean, Ground - FVector(0., 0., Collapse * 70.), Size);
            if (auto* Body = Visual.Body.Get())
                Body->SetWorldTransform(BodyPose);
            if (auto* Bridge = Visual.Bridge.Get())
            {
                Bridge->SetVisibility(!bDestroyed);
                if (!bDestroyed)
                    Bridge->SetWorldTransform(RegimentSiegePresentation::TowerBridgePose(BodyPose, Tower.phase, SincePhase));
                for (int32 Strand = 0; Strand < UE_ARRAY_COUNT(Visual.Ropes); ++Strand)
                    if (auto* Rope = Visual.Ropes[Strand].Get())
                    {
                        Rope->SetVisibility(!bDestroyed);
                        if (!bDestroyed)
                            Rope->SetWorldTransform(RegimentSiegePresentation::TowerRopePose(
                                BodyPose, Bridge->GetComponentTransform(), Strand == 0 ? -1. : 1.));
                    }
            }
        }
    }

    void PresentSiegeEquipment(AActor& Owner, const FVector& Origin, UStaticMesh* Block, UStaticMesh* Cylinder,
        UMaterialInterface* PartMaterial)
    {
        PresentDaykanEquipment(Owner, Origin, Cylinder, PartMaterial);
        if (Simulation.siege_equipment.empty())
            return;
        const int32 Count = int32(Simulation.siege_equipment.size());
        if (SiegeMeshes.IsEmpty())
        {
            SiegeMeshes.SetNum(Count);
            static const TCHAR* RamAsset =
                TEXT("/BattleScenery/Meshes/AntiqueFortress/FortRam.FortRam");
            for (int32 Index = 0; Index < Count; ++Index)
            {
                const auto& Device = Simulation.siege_equipment[Index];
                auto& Visual = SiegeMeshes[Index];
                if (Block && Cylinder && battle::IsPalaepaphosLightRam(Simulation, Device))
                {
                    const auto Material = [&](FColor Color) -> UMaterialInstanceDynamic*
                    {
                        if (auto* Instance = PartMaterial ? UMaterialInstanceDynamic::Create(PartMaterial, &Owner) : nullptr)
                        {
                            Instance->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(Color));
                            return Instance;
                        }
                        return nullptr;
                    };
                    auto* Timber = Material(FColor(132, 87, 47));
                    auto* Iron = Material(FColor(73, 71, 66));
                    for (const auto& Part : RegimentSiegePresentation::LightRamParts)
                        Visual.LightRam.Add(NewFigureProp(Owner, *Owner.GetRootComponent(),
                            Part.bWheel ? *Cylinder : *Block, Part.bIron ? Iron : Timber));
                }
                else if (auto* Mesh = LoadObject<UStaticMesh>(nullptr, Device.kind == battle::SiegeEquipmentKind::Ladder
                    ? RegimentSiegePresentation::LadderAsset : RamAsset))
                    Visual.Mesh = NewFigureProp(Owner, *Owner.GetRootComponent(), *Mesh, nullptr);
            }
        }
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const auto& Visual = SiegeMeshes[Index];
            auto* Component = Visual.Mesh.Get();
            if (!Component && Visual.LightRam.IsEmpty())
                continue;
            const auto& Device = Simulation.siege_equipment[Index];
            const auto Ground = WorldLocation(Device.pose.position, Origin);
            const auto Pose = RegimentSiegePresentation::DeviceTransform(
                Simulation, Device, Origin, Ground, VisualAlpha(),
                Component ? Component->GetStaticMesh()->GetBoundingBox() : FBox(ForceInit),
                [&](const FVector& Point) { return TerrainZAt(Point, Origin); });
            if (Component)
                Component->SetWorldTransform(Pose);
            for (int32 Part = 0; Part < Visual.LightRam.Num(); ++Part)
                if (auto* Mesh = Visual.LightRam[Part].Get())
                    Mesh->SetWorldTransform(RegimentSiegePresentation::LightRamParts[Part].Pose * Pose);
        }
    }
    TMap<uint64, ECommandFigure> OfficerUnits;
    TSet<uint64> ZombieNecromancers;
    struct FRecentMelee
    {
        battle::RegimentId Opponent;
        battle::Tick Tick;
    };
    TMap<uint64, FRecentMelee> RecentMelee;
    struct FIncomingStrike
    {
        FRecentMelee Contact;
        battle::AttackAspect Aspect = battle::AttackAspect::Front;
    };
    TMap<uint64, FIncomingStrike> IncomingStrikes;
    TMap<uint64, int32> FriendlyHits;
    TArray<FRegimentDecisionHudEntry> DecisionEntries;
    battle::UnitId OfficerHotkeys[UE_ARRAY_COUNT(OfficerDigitKeys())]{};
    TOptional<battle::Tick> LastIncomingOrderTick;
    TOptional<battle::Tick> LastOfficerPresenceTick;
    battle::RegimentId LastOfficerPresenceRegiment;
    battle::Tick LastOfficerStatusTick = 0;
    battle::UnitId LastStatusOfficer;
    battle::RegimentId LastStatusRegiment;
    TWeakObjectPtr<AActor> PickerPreviousView;
    TMap<uint64, RegimentCommanderProfiles::FCommanderCard> CommanderCards;
    RegimentOfficerOrders::FPlayerOrderJournal PlayerOrderJournal;
    FRegimentBattleNotices Notices;
    FRegimentFieldFeedback Feedback;
    RegimentHeroism::FResponse HeroResponse;
    FRegimentBattleAudio Audio;
    struct FVoiceOrderReadiness
    {
        battle::UnitId Officer;
        battle::RegimentId Regiment;
        battle::Tick NextRefresh;
        bool bFullSheet;
        battle::OfficerOrdersStatus View;
    };
    TOptional<FVoiceOrderReadiness> VoiceOrderReadiness;
    RegimentVoiceOrders::FDigitLatch VoiceDigits;
    struct FVoiceOrderReceipt
    {
        battle::EventId Event;
        battle::UnitId Officer;
        battle::RegimentId Regiment;
        battle::OfficerOrderAction Action;
        double ExpiresAt;
        FText Rejection;
        bool bRelayed = false;
    };
    TOptional<FVoiceOrderReceipt> VoiceOrderReceipt;
    struct FVoiceOrderRelay
    {
        battle::BattleEvent Accepted;
        battle::RegimentId OriginalJuniorRegiment;
        double DueAt;
        bool bAllowSpeech;
    };
    TArray<FVoiceOrderRelay, TInlineAllocator<4>> VoiceOrderRelays;
    struct FAudioMotion
    {
        FVector Position = FVector::ZeroVector;
        bool bAirborne = false;
    };
    TMap<uint64, FVector> PreviousFormationAudioPositions;
    TSet<uint64> MountedAudioRegiments;
    FAudioMotion PreviousOfficerAudioMotion;
    FRegimentRearMarchCue RearMarchCue;
    uint64 AudioOfficer = 0;
    double OfficerStepDistance = 0.0;
    uint32 OfficerStepCount = 0;
    double NextAmbientUpdate = 0.0;
    TSet<uint64> AudibleMeleeContacts;
    FRegimentPhalanxAudioContacts PhalanxAudioContacts;
    TOptional<battle::Tick> LastMeleeAudioTick;
    TOptional<battle::Tick> LastGunpowderAudioTick;
    FRegimentSmokePresentation Smoke;
    TArray<FRegimentFieldLine> FieldLines;
    RegimentSiegePotential::FView SiegePotential;
    TArray<FRegimentFieldCard> FieldCards;
    struct FFormationAnchor
    {
        FVector Ground;
        FVector Previous;
        FVector Current;
    };
    TMap<uint64, FFormationAnchor> FormationAnchors;
    struct FUnitCardAnchor
    {
        battle::UnitId Unit;
        int32 Living;
        double Height;
    };
    TMap<uint64, FUnitCardAnchor> UnitCardAnchors;
    TOptional<uint64> FieldCardPresentation;
    TOptional<battle::Tick> SpellStatusTick;
    TArray<RegimentSpellStatuses::FTarget> SpellStatusTargets;
    TArray<FRegimentSpellStatus> SpellStatuses;
    FRegimentMagicCastResult MagicCastResult;
    double MagicCastResultEnd = 0.;
    battle::UnitId PendingMagicResultCaster{};
    battle::Tick PendingMagicResultDeadline{};
    TOptional<uint64> OverviewRegiment;
    TOptional<ERegimentPlayerOrder> PlotOrder;
    std::optional<battle::Command> SpellDestinationTarget;
    FRegimentSpellTargetCamera SpellTargetCamera;
    TOptional<EAspectRatioAxisConstraint> SpellTargetPersonalAspectConstraint;
    bool bSpellTargeting = false;
    float SpellTargetWheel = 0.f;
    FVector2D SpellTargetMovement = FVector2D::ZeroVector;
    TOptional<battle::Vec3> DragAnchor;
    battle::MovementPace Pace = battle::MovementPace::Walk;
    double NextFieldRefresh = 0.0;
    bool bFireSector = false;
    battle::Tick SectorTick{};
    battle::RegimentId SectorRegiment{};
    std::vector<battle::FireSectorSegment> SectorSamples;
    TArray<FRegimentFieldLine> ArtilleryLines;
    TArray<FVector> ArtillerySector;
    battle::UnitId Station{}, StationOfficer{};
    double BeforeStationYaw = 0., BeforeStationPitch = 0.;
    bool bStationKeyConsumed = false;
    battle::ManualFieldGunAim GunAim;
    battle::UnitId GunAimOfficer;
    float GunAimSeconds = 0.f;
    struct FPendingLadder
    {
        battle::UnitId Officer;
        battle::Vec3 Destination;
        battle::Tick EndsAt;
    };
    TOptional<FPendingLadder> Ladder;
    std::vector<battle::CommandEnvelope> PendingCommands;
    FRegimentBattleTrace Trace;
    std::optional<battle::NavigationGridGeometry> TraceGrid;
    TOptional<FRegimentMissionProgress> MissionProgress;

    std::vector<battle::RegimentId> ProtectedReserves() const
    {
        std::vector<battle::RegimentId> Result;
        if (MissionProgress)
            for (const auto& Regiment : Simulation.regiments)
                if (MissionProgress->AwaitsReserveRelease(Regiment.id) || MissionProgress->HidesRegiment(Regiment.id))
                    Result.push_back(Regiment.id);
        return Result;
    }
    std::optional<battle::command::GroupPolicy> GroupPolicy;
    TUniquePtr<FRegimentCommandCapture> CommandCapture;
    battle::PersonalContribution StepContribution;
    // Teardown joins the worker before destroying its navigation, policy or capture.
    TUniquePtr<FRegimentStepWorker> Worker;
    FRegimentVisualClock VisualClock;
    FVisualFrame VisualFrame;
    battle::AirClearance AirClearance;
    double VisualAlpha() const
    {
        if (Simulation.outcome != battle::BattleOutcome::Running)
            return 1.;
        return Worker ? VisualClock.Alpha : Playback.RenderAlpha();
    }
    TArray<uint64> DeferredRallies;
    bool bDeferredReserve = false;
    enum class EDefeat { None, Confirming, Submitted, Accepted };
    EDefeat Defeat = EDefeat::None;
    bool bLoggedGroupPolicyOverride = false;
    uint64 NextCommandSequence = 1;
    TOptional<battle::Tick> LastDecisionPresentation;
    TOptional<battle::Tick> LastAdjutantStatus;
    bool bCampaign = false;
    uint64 SmokeSkirmisherNode = 0;
    TSet<uint64> SmokeFlankGroups;
    bool bSmokeRecalled = false;
    bool bSmokeDeployed = false;
    TMap<uint64, FUnitView> Units;
    TArray<FRegimentLodCandidate> LodCandidates;
    TBitArray<> VisibleUnits;
    TArray<FVector> PresentationLocations;
    TSet<uint64> RichUnitIds;
    TWeakObjectPtr<UInstancedStaticMeshComponent> ProxyMeshes[2];
    FInstanceBatch ProxyBatches[2];
    TStrongObjectPtr<UMaterialInstanceDynamic> FigureWood;
    TStrongObjectPtr<UMaterialInstanceDynamic> ShieldPaint[2];
    TStrongObjectPtr<UMaterialInstanceDynamic> FigureSteel;
    FInstanceBatch ArrowBatch;
    FInstanceBatch StoneBatch;
    TWeakObjectPtr<UInstancedStaticMeshComponent> StoneVisuals;
    FInstanceBatch SlingShotBatch;
    TWeakObjectPtr<UInstancedStaticMeshComponent> SlingShotVisuals;
    FInstanceBatch JavelinBatch;
    TWeakObjectPtr<UInstancedStaticMeshComponent> JavelinVisuals;
    FInstanceBatch ArcaneBatch;
    TWeakObjectPtr<UInstancedStaticMeshComponent> ArcaneVisuals;
    FInstanceBatch ArrowFlameBatches[2];
    TWeakObjectPtr<UInstancedStaticMeshComponent> ArrowFlameVisuals[2];
    FDragonBreathSprites DragonBreathSprites;
    TArray<FDragonBreathCard> DragonBreathCards;
    TArray<FDragonBreathCard> DragonBreathDetails;
    TArray<FRegimentMagicPulse> MagicPulses;
    RegimentAreaSpells::FPresentation AreaSpells;
    TArray<FRegimentGraveHarvest> GraveHarvests;
    TMap<uint64, TPair<battle::Tick, FVector>> EmberReleases;
    FInstanceBatch MagicPulseBatches[RegimentMagicEffects::BatchCount];
    TWeakObjectPtr<UInstancedStaticMeshComponent> MagicPulseMeshes[RegimentMagicEffects::BatchCount];
    bool bPersistentSpellsVisible = false;
    TArray<FRegimentMagicRingCue> MagicRingCues;
    FRegimentMagicRingCue MagicRingFeedbackCue;
    TSharedRef<FRegimentMagicRingFeedback> MagicRingFeedback = MakeShared<FRegimentMagicRingFeedback>();
    TWeakObjectPtr<URegimentMagicRingCamera> MagicRingCamera;
    FInstanceBatch MagicRingBatches[RegimentMagicRing::BatchCount];
    TArray<FTransform> MagicRingTransforms[RegimentMagicRing::BatchCount];
    TWeakObjectPtr<UInstancedStaticMeshComponent> MagicRingMeshes[RegimentMagicRing::BatchCount];
    TMap<battle::BattlePlatform, FAncientMeshBatch> Platforms;
    TMap<battle::BattlePlatform, FAnimatedPlatformBatch> PlatformIdle;
    TMap<ERegimentFantasyCreature, FCreatureMeshBatch> FantasyCreatures;
    TArray<battle::UnitId> DragonFigures;
    TMap<ERegimentHistoricalFigure, FAncientMeshBatch> FantasyCrews;
    FAncientMeshBatch FieldGunTrain[int32(RegimentFieldGun::ETrainVehicle::Count)];
    FAnimatedPlatformBatch FieldGunTrainIdle[int32(RegimentFieldGun::ETrainVehicle::Count)];
    FAncientMeshBatch LightGunCarriage;
    FAncientMeshBatch LightGunCrew;
    FAncientMeshBatch GunWreckParts[int32(RegimentFieldGun::EWreckPart::Count)];
    TArray<FFieldGunWreck> GunWrecks;
    bool bGunWrecksSettling = false;
    TMap<ERegimentAncientShield, FAncientMeshBatch> AncientShields;
    TMap<ERegimentAncientShield, FAncientMeshBatch> OfficerShields;
    TMap<ERegimentInstrument, FAncientMeshBatch> Instruments;
    TMap<ERegimentFieldStandard, FAncientMeshBatch> FieldStandards;
    TMap<ERegimentFieldStandard, FAncientMeshBatch> FallenFieldStandards;

    bool HasMovedStandard(battle::UnitId Bearer) const
    {
        return std::ranges::binary_search(battle::RegimentStandards(Simulation), Bearer, {},
            &battle::RegimentStandardState::original_bearer);
    }
    TMap<ERegimentEraVisual, FAncientMeshBatch> EraHeadgear;
    TArray<ERegimentHistoricalFigure> HistoricalFigures;
    TMap<ERegimentHistoricalFigure, FHistoricalOutfitBatch> HistoricalDress;
    FAncientMeshBatch AdjutantKit;
    FAncientMeshBatch CommandKits[2];
    FAncientMeshBatch CostumeFaces[int32(ERegimentCostumeFace::Count)];
    TMap<ERegimentHistoricalFigure, FAncientMeshBatch> HistoricalProxies;
    TMap<TPair<ERegimentHistoricalFigure, ERegimentInstrument>, FAncientMeshBatch> MusicianProxies;
    TMap<ERegimentHistoricalFigure, FAncientMeshBatch> FlyingProxies;
    FAncientMeshBatch SarissaProxies[int32(ERegimentSarissaRank::Carry)];
    TMap<ERegimentHistoricalFigure, FAncientMeshBatch> HistoricalMounts;
    TMap<ERegimentHistoricalFigure, FAncientMeshBatch> FlyingMounts;
    FAncientMeshBatch TimeSkiff;
    TMap<ERegimentHistoricalFigure, FAncientMeshBatch> HistoricalTack;
    TMap<battle::RangedWeapon, FAncientMeshBatch> LooseWeapons;
    TMap<ERegimentHistoricalFigure, FAncientMeshBatch> RiggedWeapons;
    FAncientMeshBatch SengokuBanners[RegimentSengokuBannerVariantCount];
    FPresentationCamera LastPresentationCamera;
    double LastPresentationTime = 0.0;
    int32 LastDetailPreset = INDEX_NONE;
    bool bRichPromotionPending = false;
    bool bQueueInitialPossession = false;
    bool bPerfFullDetail = false;
    bool bPerfBaselinePresentation = false;
    bool bPerfOfficerView = false;
    battle::UnitId PerfOfficer;
    TWeakObjectPtr<ACameraActor> PerfCamera;
    FTransform PerfOverview;
    TOptional<FRegimentPerfCapture> Perf;
    TOptional<bool> DaykanSceneryLoaded;
    TOptional<bool> PerfKeepFallen;
    TMap<uint64, FMassEntityHandle> InitialHandles;
    TUniquePtr<FRegimentFigureRig> Rigs[FigureRoleCount];
    TMap<uint64, FAttackVisual> Attacks;
    TWeakObjectPtr<UStaticMeshComponent> OfficerViewOffhandAxe;
    TWeakObjectPtr<UStaticMeshComponent> OfficerViewShield;
    TMap<uint64, TPair<battle::UnitId, battle::Tick>> PersonalGunShots;
    TMap<uint64, FFallenFigure> Fallen;
    struct FWallFall
    {
        FVector Landing;
        FVector Normal;
        uint64 Tick;
        double HeightCm;

        double Progress(double CurrentTick) const
        {
            constexpr double DropDurationTicks = .75 * FRegimentBattlePlayback::StepsPerSecond;
            return FMath::Clamp((CurrentTick - double(Tick)) / DropDurationTicks, 0., 1.);
        }

        FVector Location(double Progress) const
        {
            return Landing + FVector(0., 0., HeightCm * (1. - Progress * Progress));
        }
    };
    TMap<uint64, FWallFall> WallFalls;
    FRegimentFallenArchive FallenArchive;
    FRegimentFallenProxies FallenProxies[2];
    TMap<ERegimentHistoricalFigure, FAncientMeshBatch> FallenBodies;
    FAncientMeshBatch FallenCoveredFallback;
    TMap<ERegimentHistoricalFigure, FAncientMeshBatch> FallenMounts;
    TMap<ERegimentFallenEquipment, FAncientMeshBatch> FallenEquipment;
    TMap<ERegimentAncientShield, FAncientMeshBatch> FallenShields;
    TMap<const UStaticMesh*, FAncientMeshBatch> FallenDraw;
    TWeakObjectPtr<URegimentArtilleryCameraKick> ArtilleryKick;
    TOptional<FMeleeSmoke> MeleeSmoke;
    TArray<FArrowFlight> Arrows;
    TArray<FDragonBreathFlight> DragonBreaths;
    TSet<uint64> FlamingBowLaunchers;
    FRegimentBattlePlayback Playback;
    TOptional<FOfficerSwingVisual> OfficerSwing;
    RegimentPersonalCombat::FInput PersonalInput;
    RegimentPersonalCombat::FFocus ParryFocus;
    RegimentOfficerView::FParryContact ParryContact;
    std::array<FKey, RegimentPersonalCombat::Count> PersonalBindings;
    double OfficerGuardContactAt = -1.;
    double OfficerImpactAt = -1.;
    double OfficerImpactStrength = 0.;
    TOptional<TPair<battle::Tick, battle::PersonalCombatResult>> OfficerGesture;
    TMap<uint64, FOfficerFigureMotion> OfficerMotion;
    battle::Tick AttemptedMeleeWindup = 0;
    bool bDragonBreathPressed = false;
    FPilotAltitudeKeys PilotAltitudeKeys;
    battle::UnitId PreviousControlledOfficer;
    battle::Vec3 PreviousOfficerPosition;
    double PreviousOfficerAirClearance = 0.;
    FVector ReleasedBowGrip = FVector::ZeroVector;
    FVector ReleasedJavelinGrip = FVector::ZeroVector;
    FVector ReleasedSlingGrip = FVector::ZeroVector;
    FVector LastMassOrigin = FVector::ZeroVector;
    double PostBattleTicks = 0.0;
    uint64 LastDragonHitTick = 0;

    void QueueCommand(const battle::Command& Command)
    {
        if (MissionProgress &&
            (MissionProgress->AwaitsReinforcement(Command.regiment) ||
                MissionProgress->AwaitsReinforcement(Command.order.recipient)))
            return;
        PendingCommands.push_back({Simulation.tick, NextCommandSequence++, Command});
    }

    RegimentDirectPossession::EKind DirectPossessionKind(const battle::UnitState& Unit,
        const FMissionPreset* Preset = nullptr) const
    {
        using EKind = RegimentDirectPossession::EKind;
        const int32 Team = battle::UnitTeam(Simulation, Unit);
        if (!Unit.alive || Team != 0)
            return EKind::None;
        if (Unit.dragon_body_wound_limit)
            return EKind::Monster;
        if (Unit.regiment)
        {
            if (const auto* Regiment = battle::FindRegiment(Simulation, Unit.regiment);
                Regiment && Regiment->autonomous_single_figure && Regiment->units.size() == 1 &&
                Regiment->units.front() == Unit.id)
            {
                if (const auto Creature = FantasyCreature(Unit);
                    battle::EffectiveMonsterKind(Unit) == battle::MonsterKind::Troll ||
                    (Creature && *Creature == ERegimentFantasyCreature::OrcSiegeLizard))
                    return EKind::Monster;
                if (battle::IsIndependentMeleeFigure(Simulation, Unit))
                    return EKind::Hero;
            }
            return EKind::None;
        }
        if (IsMissionIndividualId(Unit.id))
        {
            const auto Officer = std::ranges::find(Simulation.officers, Unit.id, &battle::OfficerSpec::unit);
            if (Officer != Simulation.officers.end() && Officer->magic_school == battle::MagicSchool::None)
                return battle::EffectiveMonsterKind(Unit) == battle::MonsterKind::Troll ? EKind::Monster : EKind::Hero;
        }
        if (EraId == TEXT("magical_medieval") && CommandFigure(Unit.id) == ECommandFigure::General &&
            Unit.troop != battle::UnitTroop::Mounted)
            if (const auto* Faction = FigureFaction(Unit, Team); Faction && Faction->Id == TEXT("orcs"))
                return EKind::Hero;
        return EKind::None;
    }

    bool IsOfficerAvailable(battle::UnitId Id) const
    {
        const auto* Unit = Id ? battle::FindUnit(Simulation, Id) : nullptr;
        if (!Unit || !Unit->alive || battle::UnitTeam(Simulation, *Unit) != 0 ||
            (std::ranges::find(Simulation.officers, Id, &battle::OfficerSpec::unit) == Simulation.officers.end() &&
                DirectPossessionKind(*Unit) == RegimentDirectPossession::EKind::None))
            return false;
        const auto* Regiment = battle::FindRegiment(Simulation, Unit->regiment);
        return (!Regiment || !Regiment->wall_detachment) &&
            (!MissionProgress || !MissionProgress->AwaitsReserveRelease(Unit->regiment));
    }

    // Published state can lag a dispatched control change, even while paused.
    // The dispatched batch is immutable. New input only edits PendingCommands.
    mutable std::vector<battle::CommandEnvelope> CommandPreview;
    std::span<const battle::CommandEnvelope> VisibleCommands() const
    {
        if (!Worker || Worker->InFlight().empty())
            return PendingCommands;
        const auto Sent = Worker->InFlight();
        if (PendingCommands.empty())
            return Sent;
        CommandPreview.assign(Sent.begin(), Sent.end());
        CommandPreview.insert(CommandPreview.end(), PendingCommands.begin(), PendingCommands.end());
        return CommandPreview;
    }

    battle::UnitId OfficerAfterStep() const
    {
        return Worker ? Worker->OfficerAfterStep(Simulation.controlled) : Simulation.controlled;
    }

    bool CanQueueOfficerPossession(battle::UnitId Candidate) const
    {
        return !IsOpening() && Simulation.outcome == battle::BattleOutcome::Running &&
            (Candidate != Simulation.controlled || Candidate != OfficerAfterStep()) && IsOfficerAvailable(Candidate);
    }

    bool QueueOfficerPossession(battle::UnitId Candidate)
    {
        if (!CanQueueOfficerPossession(Candidate))
            return false;
        std::erase_if(PendingCommands, ChangesControlledUnit);
        battle::Command Command;
        Command.kind = battle::CommandKind::AcquireControl;
        Command.unit = Candidate;
        QueueCommand(Command);
        bQueueInitialPossession = false;
        return true;
    }

    bool IsCrisisRegimentVisible(battle::RegimentId Id) const
    {
        return !MissionProgress || (!MissionProgress->HidesRegiment(Id) && !MissionProgress->AwaitsReserveRelease(Id));
    }

    battle::UnitId FindCrisisOfficer(const RegimentBattleCrisis::Result& Situation) const
    {
        using namespace RegimentBattleCrisis;
        if (Situation.state != State::Active || !Situation.actionable)
            return {};
        battle::UnitId Best;
        float BestDistance = FMath::Square(24.f);
        for (const auto& Officer : Simulation.officers)
        {
            const auto* Unit = battle::FindUnit(Simulation, Officer.unit);
            if (!Unit || !Unit->alive || Unit->health <= 0.f || Unit->control == battle::ControlMode::Dead ||
                Unit->jump_started_tick || Unit->fortress_descending)
                continue;
            const auto Offset = Unit->pose.position - Situation.position;
            const float Distance = FMath::Square(Offset.x) + FMath::Square(Offset.y);
            if (FMath::Abs(Offset.z) > 1.15f || Distance > BestDistance ||
                (Best && Distance == BestDistance && Officer.unit >= Best) || !CanQueueOfficerPossession(Officer.unit))
                continue;
            const auto* Regiment = battle::FindRegiment(Simulation, Unit->regiment);
            if (battle::IsInTimeCorridor(Simulation, Unit->regiment) ||
                (Regiment && Regiment->flight_capable && Regiment->flight_altitude != battle::FlightAltitude::Ground))
                continue;
            Best = Officer.unit;
            BestDistance = Distance;
        }
        return Best;
    }

#if WITH_DEV_AUTOMATION_TESTS
    std::optional<RegimentBattleCrisis::Result> MakeCrisisPreview() const
    {
        using namespace RegimentBattleCrisis;
        // Isolated pressure scenario. Nothing is written to the running battle.
        for (const auto& Officer : Simulation.officers)
        {
            if (!IsOfficerAvailable(Officer.unit))
                continue;
            const auto* Anchor = battle::FindUnit(Simulation, Officer.unit);
            if (!Anchor || !Anchor->regiment)
                continue;
            battle::World Fixture;
            Fixture.regiments.resize(2);
            auto& Friendly = Fixture.regiments[0];
            Friendly.id = Anchor->regiment;
            Friendly.formation.shape = battle::FormationShape::Square;
            Friendly.morale = .35f;
            Friendly.initial_count = 1;
            Friendly.units = {{1}};
            auto& Enemy = Fixture.regiments[1];
            Enemy.id = {Friendly.id.value + 1};
            Enemy.team = 1;
            Enemy.initial_count = 1;
            Enemy.units = {{2}};
            Fixture.units.resize(2);
            Fixture.units[0].id = {1};
            Fixture.units[0].regiment = Friendly.id;
            Fixture.units[0].pose.position = Anchor->pose.position;
            Fixture.units[1].id = {2};
            Fixture.units[1].regiment = Enemy.id;
            Fixture.units[1].pose.position = Anchor->pose.position + battle::Vec3{6.f, 0.f, 0.f};
            Observer PreviewObserver;
            std::optional<Result> Preview;
            for (Fixture.tick = 0; Fixture.tick <= 20; ++Fixture.tick)
                Preview = PreviewObserver.Update(Fixture, 0);
            return Preview;
        }
        return {};
    }
#endif

    bool SetDirectPossessionCard(FRegimentFieldCard& Card, const battle::UnitState& Unit,
        const FMissionPreset* Preset = nullptr) const
    {
        const auto Kind = DirectPossessionKind(Unit, Preset);
        if (Kind == RegimentDirectPossession::EKind::None)
            return false;
        Card.Command = RegimentDirectPossession::Command(Unit.id.value, Kind);
        Card.bCanEnterOfficer = CanQueueOfficerPossession(Unit.id);
        Card.bInCommand |= Simulation.controlled == Unit.id;
        return true;
    }

    bool QueueDirectCardPossession(const FRegimentFieldCard& Card)
    {
        if (!Card.bCanEnterOfficer || RegimentDirectPossession::Kind(Card.Command) == RegimentDirectPossession::EKind::None)
            return false;
        const battle::UnitId Id{RegimentDirectPossession::Unit(Card.Command)};
        const auto* Unit = battle::FindUnit(Simulation, Id);
        return Unit && (!MissionProgress || !MissionProgress->AwaitsReinforcement(Unit->regiment)) &&
            QueueOfficerPossession(Id);
    }

    FOfficerHotkeyPress PressOfficerHotkey(const FKey& Key, bool bControlHeld, bool bOrdersOpen,
        const FRegimentOfficerSettings& Bindings)
    {
        using Action = EOfficerHotkeyAction;
        if (bOrdersOpen && !bControlHeld)
            return {};
        const auto& Keys = OfficerDigitKeys();
        const auto Found = std::ranges::find(Keys, Key);
        if (Found == std::end(Keys))
            return {};
        const int32 Digit = int32(Found - std::begin(Keys));

        if (Digit == 0)
            for (int32 Index = 0; Index < FRegimentOfficerSettings::ActionCount; ++Index)
                if (Bindings.Key(ERegimentOfficerInputAction(Index)) == Key)
                    return {bControlHeld ? Action::PersonalKey : Action::None, Digit};

        auto& Assigned = OfficerHotkeys[Digit];
        if (bControlHeld)
        {
            if (!IsOfficerAvailable(Simulation.controlled))
                return {Action::NoOfficerToSave, Digit};
            Assigned = Simulation.controlled;
            return {Action::Saved, Digit};
        }
        if (!Assigned)
            return {};
        if (Assigned == Simulation.controlled && Assigned == OfficerAfterStep() && IsOfficerAvailable(Assigned))
        {
            // A new selection made while paused can intentionally keep the current officer.
            std::erase_if(PendingCommands, ChangesControlledUnit);
            return {Action::AlreadyControlled, Digit};
        }
        return {QueueOfficerPossession(Assigned) ? Action::Queued : Action::Unavailable, Digit};
    }

    void PresentOfficerMotion(double Alpha)
    {
        for (const auto& Entry : OfficerMotion)
            if (auto* View = Units.Find(Entry.Key))
                Entry.Value.Present(*View, Alpha);
    }

    void TrackOfficerMotion(battle::UnitId Controlled)
    {
        PresentOfficerMotion(1.0);
        OfficerMotion.Reset();
        if (!Controlled)
            return;
        OfficerMotion.Add(Controlled.value);
        for (const auto Member : battle::MagicCircleRoster(Simulation, Controlled))
            OfficerMotion.FindOrAdd(Member.value);
        if (!Simulation.command_state)
            return;
        const auto Commander = std::ranges::find(Simulation.officers, Controlled, &battle::OfficerSpec::unit);
        if (Commander == Simulation.officers.end())
            return;
        const auto& Hierarchy = Simulation.command_state->hierarchy;
        const auto Army = std::ranges::find_if(Hierarchy.nodes, [Commander](const auto& Node)
        {
            return Node.level == battle::command::Level::Army && Node.commander == Commander->id;
        });
        if (Army == Hierarchy.nodes.end())
            return;
        for (const auto& Staff : Hierarchy.support)
        {
            using Duty = battle::command::SupportDuty;
            if (Staff.command != Army->id ||
                (Staff.duty != Duty::Bodyguard && Staff.duty != Duty::Adjutant && Staff.duty != Duty::StandardBearer))
                continue;
            const auto Rider = std::ranges::find(Simulation.officers, Staff.officer, &battle::OfficerSpec::id);
            if (Rider != Simulation.officers.end())
                OfficerMotion.Add(Rider->unit.value);
        }
    }

    bool IsOpening() const { return Opening && Opening->IsActive(); }
    uint64 GetDisplayTick() const { return Simulation.tick + (Opening ? Opening->GetElapsedTicks() : 0); }
    ERegimentFigureRole FigureRole(const battle::UnitState& Unit) const
    {
        return OfficerUnits.Contains(Unit.id.value) ? Captain : Unit.archer ? Archer : Swordsman;
    }

    ECommandFigure CommandFigure(battle::UnitId Unit) const
    {
        return OfficerUnits.FindRef(Unit.value);
    }

    FAncientMeshBatch* CommandKit(ECommandFigure Command, ERegimentHistoricalFigure Dress)
    {
        if (Dress == ERegimentHistoricalFigure::ElfWarden)
            return nullptr;
        if (Command == ECommandFigure::Adjutant)
            return &AdjutantKit;
        if (FigurePriority(Command) == ERegimentLodPriority::Command)
            return &CommandKits[Command == ECommandFigure::General];
        return nullptr;
    }

    ERegimentInstrument MusicianInstrument(const battle::UnitState& Unit, int32 Side) const
    {
        const auto* Faction = FigureFaction(Unit, Side);
        return RegimentMusicians::Instrument(EraId, Faction ? FStringView(Faction->Id) : FStringView(),
            Unit.troop == battle::UnitTroop::Mounted);
    }

    TOptional<ERegimentAncientShield> ShieldStyle(int32 Side, ERegimentHistoricalFigure Dress,
        bool bMounted, const battle::UnitState& Unit) const
    {
        const auto* Faction = FigureFaction(Unit, Side);
        auto Style = Faction ? RegimentHistoricalShield(Dress, Faction->Shield) : RegimentHistoricalShield(Dress);
        if (!Style && bAncient && Faction && !bMounted && Dress == ERegimentHistoricalFigure::None)
            Style = RegimentAncientShieldStyle(Faction->Id);
        if (Style && bAncient && Faction)
            return RegimentPaintedShieldStyle(*Style, Faction->Id, Unit.id.value);
        return Style;
    }

    TOptional<ERegimentAncientShield> EquippedShield(int32 Side, ERegimentHistoricalFigure Dress,
        bool bMounted, const battle::UnitState& Unit, ECommandFigure Command) const
    {
        return Command == ECommandFigure::None || WearsOfficerShield(Command, Unit)
            ? ShieldStyle(Side, Dress, bMounted, Unit) : TOptional<ERegimentAncientShield>{};
    }

    double PikeLength(int32 Side, bool bMounted, ERegimentHistoricalFigure Dress, const battle::UnitState& Unit) const
    {
        if (Dress != ERegimentHistoricalFigure::None)
            return RegimentHistoricalSpearLength(Dress);
        if (bMounted)
            return 218.0;
        const auto* Faction = FigureFaction(Unit, Side);
        if (Faction && Faction->Visual == ERegimentEraVisual::PikeShot)
            return 310.0;
        return bAncient && Faction ? RegimentAncientPikeLength(Faction->Id) : 242.0;
    }

    const battle::TerrainHill* GetHill() const
    {
        const auto& Hill = Simulation.scenario.hill;
        return Hill ? &*Hill : nullptr;
    }

    FVector WorldLocation(const battle::Vec3& Position, const FVector& Origin) const
    {
        if (MergonFortress)
        {
            FVector Point = RegimentTerrainLocation(Position, Origin, nullptr);
            Point.Z += MergonFortress->WalkingHeightCm({100. * Position.x, 100. * Position.y});
            return Point;
        }
        for (const auto& Bridge : Bridges)
            if (const auto Surface = Bridge.Surface({100. * Position.x, 100. * Position.y}))
                return Origin + FVector(100. * Position.x, 100. * Position.y, 100. * Position.z + *Surface);
        FVector Location = RegimentTerrainLocation(Position, Origin, GetHill());
        if (!PalaepaphosEarthworks.IsEmpty())
            Location.Z += RegimentPalaepaphosReliefCm(
                {PalaepaphosEarthworks.GetData(), size_t(PalaepaphosEarthworks.Num())},
                {100.0 * Position.x, 100.0 * Position.y});
        return Location;
    }

    RegimentSiegePotential::FPatch FieldPatch(battle::Vec3 Position, const FVector& Origin,
        float Radius, FLinearColor Color) const
    {
        using namespace RegimentSiegePotential;
        FPatch Patch;
        const FVector Lift(0., 0., FieldLiftCm);
        Patch.Center = WorldLocation(Position, Origin) + Lift;
        Patch.Color = Color;
        for (int32 Side = 0; Side < PatchSides; ++Side)
        {
            const float Angle = (2.f * PI / PatchSides) * Side;
            const battle::Vec3 Offset{Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), 0.f};
            Patch.Rim[Side] = WorldLocation(Position + Offset, Origin) + Lift;
        }
        return Patch;
    }

    bool IsMotionSampleDue() const
    {
        using namespace RegimentSiegePotential;
        return SiegePotential.Mode == EMode::Motion && (!SiegePotential.LastMotionTick.IsSet() ||
            ShouldSampleMotion(GetDisplayTick() + 1, SiegePotential.LastMotionTick.GetValue()));
    }

    void PublishMotionField(const TMap<uint64, FVector>& Before, const FVector& Origin)
    {
        using namespace RegimentSiegePotential;
        constexpr double CellMeters = 3.0;
        constexpr double LevelMeters = 2.0;
        constexpr int32 MaxCells = 2048;
        constexpr int32 MaxRoutePoints = 4096;
        struct FCell
        {
            FVector Velocity = FVector::ZeroVector;
            double Speed = 0.0;
            double Height = 0.0;
            int32 Count = 0;
        };
        TMap<FIntVector, FCell> Cells;
        TSet<uint64> VisibleRegiments;
        for (const auto& Unit : Simulation.units)
        {
            if (!Unit.alive || !IsCrisisRegimentVisible(Unit.regiment))
                continue;
            VisibleRegiments.Add(Unit.regiment.value);
            const auto* Previous = Before.Find(Unit.id.value);
            if (!Previous)
                continue;
            const auto& P = Unit.pose.position;
            const FIntVector Key(FMath::FloorToInt(P.x / CellMeters), FMath::FloorToInt(P.y / CellMeters),
                FMath::RoundToInt(P.z / LevelMeters));
            FCell* Cell = Cells.Find(Key);
            if (!Cell)
            {
                if (Cells.Num() >= MaxCells)
                    continue;
                Cell = &Cells.Add(Key);
            }
            const FVector Velocity = MotionVelocity(*Previous, FVector(P.x, P.y, P.z));
            Cell->Velocity += Velocity;
            Cell->Speed += Velocity.Size();
            Cell->Height += P.z;
            ++Cell->Count;
        }
        SiegePotential.LastMotionTick = GetDisplayTick();
        SiegePotential.Patches.Reset(Cells.Num());
        for (const auto& Pair : Cells)
        {
            const auto& Key = Pair.Key;
            const auto& Cell = Pair.Value;
            const battle::Vec3 Position{float((Key.X + .5) * CellMeters), float((Key.Y + .5) * CellMeters),
                float(Cell.Height / Cell.Count)};
            const float Speed = float(Cell.Speed / Cell.Count);
            const float Alpha = .38f + .035f * float(FMath::Min(Cell.Count, 5));
            auto Patch = FieldPatch(Position, Origin, 3.3f, MotionColor(Speed).CopyWithNewOpacity(Alpha));
            const FVector Velocity = Cell.Velocity / Cell.Count;
            if (Velocity.SizeSquared() >= FMath::Square(.15))
                Patch.Direction = Velocity.GetSafeNormal() * FMath::Clamp(Velocity.Size() * 90., 85., 180.);
            SiegePotential.Patches.Add(MoveTemp(Patch));
        }
        SiegePotential.Routes.Reset();
        int32 PointsLeft = MaxRoutePoints;
        const FVector RouteLift(0., 0., FieldLiftCm + 8.);
        for (const auto& Regiment : Simulation.regiments)
        {
            if (PointsLeft < 2)
                break;
            if (Regiment.waypoint >= Regiment.route.size() || !VisibleRegiments.Contains(Regiment.id.value))
                continue;
            auto& Route = SiegePotential.Routes.AddDefaulted_GetRef();
            battle::Vec3 Previous = Regiment.pose.position;
            Route.Add(WorldLocation(Previous, Origin) + RouteLift);
            --PointsLeft;
            const auto AppendLeg = [&](battle::Vec3 Destination)
            {
                const auto Delta = Destination - Previous;
                const float Length = battle::Length(Delta);
                if (Length < .001f)
                    return;
                constexpr float SampleSpacingMeters = 4.f;
                const int32 Segments = FMath::CeilToInt(Length / SampleSpacingMeters);
                for (int32 I = 1; I <= Segments && PointsLeft > 0; ++I, --PointsLeft)
                {
                    const auto Point = I == Segments ? Destination : Previous + Delta * (float(I) / Segments);
                    Route.Add(WorldLocation(Point, Origin) + RouteLift);
                }
                Previous = Destination;
            };

            size_t Waypoint = Regiment.waypoint;
            if (const auto& Lane = Regiment.march_lane; Lane && Lane->next < Lane->detour.size())
            {
                for (size_t I = Lane->next; I < Lane->detour.size() && PointsLeft > 0; ++I)
                    AppendLeg(Lane->detour[I]);

                // Mirror FinishMarchDetour in BattleCore. Yielding regiments return to their original waypoint.
                if (!Lane->yield_to && Lane->detour.size() >= 2)
                {
                    const auto Travel = Lane->detour[1] - Lane->detour[0];
                    const battle::Vec3 Side{-Travel.y, Travel.x, 0.f};
                    const float LateralLength = battle::Length(Side);
                    if (LateralLength >= .01f)
                    {
                        const auto SideUnit = Side * (1.f / LateralLength);
                        const auto End = Lane->detour.back();
                        constexpr size_t MaxMarchLookahead = 32;
                        const size_t Limit = Waypoint + FMath::Min(Regiment.route.size() - Waypoint, MaxMarchLookahead);
                        for (; Waypoint < Limit; ++Waypoint)
                        {
                            const auto& Pose = Regiment.route[Waypoint];
                            const auto Offset = Pose.position - End;
                            const float YawDelta = std::remainder(Pose.yaw - Lane->waypoint.yaw, 2.f * battle::Pi);
                            if (battle::Dot(Offset, Travel) > .001f || FMath::Abs(YawDelta) >= .0001f ||
                                FMath::Abs(battle::Dot(Offset, SideUnit)) >= .002f)
                                break;
                        }
                    }
                }
            }

            for (; Waypoint < Regiment.route.size() && PointsLeft > 0; ++Waypoint)
                AppendLeg(Regiment.route[Waypoint].position);
            if (Route.Num() == 1)
            {
                SiegePotential.Routes.Pop();
                ++PointsLeft;
            }
        }
    }

    TOptional<FVector> PickGround(const FVector& RayOrigin, const FVector& Ray, const FVector& Origin) const
    {
        return RegimentGroundPoint(RayOrigin, Ray, Origin, Simulation.scenario.hill,
            {PalaepaphosEarthworks.GetData(), size_t(PalaepaphosEarthworks.Num())}, MergonFortress);
    }

    void AddGroundLine(battle::Vec3 From, battle::Vec3 To, const FVector& Origin, ERegimentFieldLineKind Kind)
    {
        const int32 Count = MergonFortress ? FMath::Max(1, FMath::CeilToInt(battle::Length(To - From) / .55f)) : 1;
        const FVector Lift(0, 0, 15);
        FVector Previous = WorldLocation(From, Origin) + Lift;
        for (int32 I = 1; I <= Count; ++I)
        {
            const FVector Next = WorldLocation(From + (To - From) * (float(I) / Count), Origin) + Lift;
            FieldLines.Add({Previous, Next, Kind});
            Previous = Next;
        }
    }

    double AirClearanceCm(const battle::UnitState& Unit) const
    {
        return CentimetersPerMeter * AirClearance.OffsetM(Unit);
    }

    FVector VisualUnitLocation(const battle::UnitState& Unit, const FVector& Origin) const
    {
        return WorldLocation(Unit.pose.position, Origin) + FVector(0., 0., AirClearanceCm(Unit));
    }

    FVector PresentedUnitLocation(const battle::UnitState& Unit, const FVector& Origin) const
    {
        if (const auto* View = Units.Find(Unit.id.value); View && VisualFrame.Roots.IsValidIndex(View->PresentationRoot))
        {
            const auto& Root = VisualFrame.Roots[View->PresentationRoot];
            if (Root.Unit == Unit.id)
                return Root.Delta.TransformPosition(Root.End.GetLocation());
        }
        const FVector Footing = VisualUnitLocation(Unit, Origin);
        if (const auto* Motion = OfficerMotion.Find(Unit.id.value); Motion && Motion->bSampled)
            return Footing + Motion->PresentedBody(VisualAlpha()).GetLocation() - Motion->Body.GetLocation();
        return Footing;
    }

    void CaptureFormationAnchors(const FVector& Origin, bool bInterpolate)
    {
        for (const auto& Regiment : Simulation.regiments)
        {
            if (Regiment.team != 0 || Regiment.wall_detachment)
                continue;
            if (Regiment.units.size() <= 1)
            {
                FormationAnchors.Remove(Regiment.id.value);
                continue;
            }
            const FVector Ground = WorldLocation(Regiment.pose.position, Origin);
            const auto* Leader = battle::FindUnit(Simulation, Regiment.units.front());
            const double Clearance = Leader ? AirClearanceCm(*Leader) : 0.;
            const FVector Current = Ground + FVector(0., 0., Clearance);
            const auto* Old = FormationAnchors.Find(Regiment.id.value);
            const FVector Previous = bInterpolate && Old &&
                FVector::DistSquared(Old->Ground, Ground) <= FMath::Square(MaxVisualBlendTravelCm) ? Old->Current : Current;
            FormationAnchors.Add(Regiment.id.value, FFormationAnchor{Ground, Previous, Current});
        }
    }

    void PresentFieldCards(const FVector& Origin)
    {
        if (FieldCardPresentation == VisualFrame.Revision)
            return;
        FieldCardPresentation = VisualFrame.Revision;
        // Text, orders and resources stay on the decision refresh cadence.
        // Slate projects this world point for both the drawn card and its hit box.
        for (auto& Card : FieldCards)
        {
            if (const auto* Anchor = UnitCardAnchors.Find(Card.Id))
            {
                const auto* Unit = battle::FindUnit(Simulation, Anchor->Unit);
                Card.Living = Unit && Unit->alive ? Anchor->Living : 0;
                if (Card.Living)
                    Card.Location = PresentedUnitLocation(*Unit, Origin) + FVector(0., 0., Anchor->Height);
                continue;
            }
            const auto* Regiment = battle::FindRegiment(Simulation, {Card.Id});
            Card.Living = Regiment ? int32(Regiment->units.size()) : 0;
            if (Card.Living == 1)
            {
                const auto* Unit = battle::FindUnit(Simulation, Regiment->units.front());
                Card.Living = Unit && Unit->alive ? 1 : 0;
                if (Card.Living)
                    Card.Location = PresentedUnitLocation(*Unit, Origin) + FVector(0., 0., 330.);
            }
            else if (Card.Living > 1)
            {
                const auto* Anchor = FormationAnchors.Find(Card.Id);
                const FVector Center = Anchor ? FMath::Lerp(Anchor->Previous, Anchor->Current, VisualFrame.Alpha)
                    : WorldLocation(Regiment->pose.position, Origin);
                Card.Location = Center + FVector(0., 0., 330.);
            }
        }
    }

    bool IsAnimatedWindup(const battle::MagicCastState& Cast) const
    {
        const auto* Caster = battle::FindUnit(Simulation, Cast.caster);
        const bool bFinishingSummon = battle::WingedDemonInFlight(Cast, Simulation.tick) &&
            double(Simulation.tick - Cast.due_tick) < RegimentMagicEffects::WindupTailTicks;
        return Simulation.outcome == battle::BattleOutcome::Running &&
            (Cast.due_tick > Simulation.tick || bFinishingSummon) && Caster && Caster->alive;
    }

    const battle::MagicCastState* AnimatedWindup(battle::UnitId Id) const
    {
        const auto Cast = std::ranges::lower_bound(Simulation.magic_casts, Id, {}, &battle::MagicCastState::caster);
        return Cast != Simulation.magic_casts.end() && Cast->caster == Id && IsAnimatedWindup(*Cast) ? &*Cast : nullptr;
    }

    bool HasAnimatedWindup() const
    {
        return std::ranges::any_of(Simulation.magic_casts, [this](const auto& Cast) { return IsAnimatedWindup(Cast); });
    }

    void UpdateMagicRingWindups(const FVector& Origin, std::span<const battle::BattleEvent> Events = {})
    {
        RegimentMagicRing::UpdateCues(MagicRingCues, RegimentMagicRing::CollectWindups(Simulation,
            [this, &Origin](const battle::Vec3& Point) { return WorldLocation(Point, Origin); }), Events);
    }

    void SampleMagicRingPhase()
    {
        const double Fraction = Simulation.outcome == battle::BattleOutcome::Running
            ? VisualAlpha() : PostBattleTicks;
        RegimentMagicRing::SamplePhases(MagicRingCues, Simulation.tick, Fraction);
    }

    void SetSpellTargeting(bool bActive)
    {
        bSpellTargeting = bActive;
        if (auto* Modifier = MagicRingCamera.Get())
            Modifier->SetSpellTargeting(bActive);
        if (auto* Kick = ArtilleryKick.Get())
            Kick->SetSpellTargeting(bActive);
    }

    void UpdateMagicRingFeedback(UWorld& World)
    {
        const bool bPaused = Playback.IsPaused();
        MagicRingFeedbackCue = RegimentMagicRing::SelectFeedbackCue(MagicRingCues, MagicRingFeedbackCue);
        const auto& Cue = MagicRingFeedbackCue;
        const bool bHadRelease = MagicRingFeedback->HasRelease();
        const bool bStartWind = MagicRingFeedback->Update(Cue, bPaused);
        if (bHadRelease && (!MagicRingFeedback->HasRelease() || bStartWind))
            Audio.StopMagicRingWind();
        if (bStartWind)
            Audio.PlayMagicRingWind(World, Cue.Center, Cue.Caster.value, Cue.DueTick, Cue.Phase);

        if (!MagicRingCamera.IsValid() && Cue.bActive && !Cue.bGrave && !bPaused)
            if (const auto* Controller = World.GetFirstPlayerController(); Controller && Controller->PlayerCameraManager)
                MagicRingCamera = Cast<URegimentMagicRingCamera>(
                    Controller->PlayerCameraManager->AddNewCameraModifier(URegimentMagicRingCamera::StaticClass()));
        if (auto* Modifier = MagicRingCamera.Get())
        {
            Modifier->SetSpellTargeting(bSpellTargeting);
            Modifier->SetFeedback(MagicRingFeedback, ArtilleryKick.Get());
        }
    }

    void PresentMagicRing()
    {
        if (MagicRingCues.IsEmpty() && std::ranges::none_of(MagicRingMeshes, [](const auto& Handle)
            { const auto* Mesh = Handle.Get(); return Mesh && Mesh->GetInstanceCount() > 0; }))
            return;
        for (int32 Index = 0; Index < RegimentMagicRing::BatchCount; ++Index)
            MagicRingTransforms[Index].Reset();
        for (const auto& Cue : MagicRingCues)
            RegimentMagicRing::Append(MagicRingTransforms, Cue);
        for (int32 Index = 0; Index < RegimentMagicRing::BatchCount; ++Index)
        {
            auto& Batch = MagicRingBatches[Index];
            Swap(Batch.Transforms, MagicRingTransforms[Index]);
            if (auto* Mesh = MagicRingMeshes[Index].Get())
                Batch.Present(*Mesh);
        }
    }

    double WindupProgress(const battle::MagicCastState& Cast) const
    {
        return RegimentMagicEffects::WindupPhase(double(Simulation.tick) - double(Cast.due_tick));
    }

    double MagicPulseAge(const FRegimentMagicPulse& Pulse, double PostBattleAge) const
    {
        return double(Simulation.tick - Pulse.Start) + PostBattleAge -
            (Pulse.bContinueWindup ? RegimentMagicEffects::WindupTailTicks : 0.);
    }

    void AppendDemonBody(const FVector& Source, const FVector& Target, double Progress, bool bHitAtContact)
    {
        using namespace RegimentMagicEffects;
        AppendWingedDemon(MagicPulseBatches[DemonBodyBatch].Transforms,
            MagicPulseBatches[DemonLeftWingBatch].Transforms, MagicPulseBatches[DemonRightWingBatch].Transforms,
            MagicPulseBatches[BatchIndex(battle::SpellKind::BookGraveWingedDemon)].Transforms,
            Source, Target, Progress, bHitAtContact);
    }

    void ArchiveFallen(const battle::UnitState& Unit, const FDeathVisual& Death, bool bTrainingInfantry)
    {
        if (Unit.platform != battle::BattlePlatform::None || FantasyCreature(Unit) ||
            (bTrainingInfantry && Unit.regiment == battle::RegimentId{MissionRegimentsPerTeam + 1}))
            return;
        const double Turn = (int32(Unit.id.value % 11) - 5) * .17;
        const int32 FigureIndex = int32(&Unit - Simulation.units.data());
        const auto Style = HistoricalFigures.IsValidIndex(FigureIndex) ? HistoricalFigures[FigureIndex] : ERegimentHistoricalFigure::None;
        FallenArchive.Add(Death.GroundLocation, Unit.pose.yaw + Turn,
            battle::UnitTeam(Simulation, Unit) == 0 ? 0 : 1, Unit.troop == battle::UnitTroop::Mounted,
            Death.GroundNormal, Unit.id.value, Style);
    }

    FVector SpellCenter(const battle::MagicCastState& Cast, const FVector& Origin) const
    {
        const auto* Profile = battle::FindSpellSpec(Cast.spell);
        if (Profile && Profile->target == battle::SpellTarget::Structure && Cast.siege_segment)
            return WorldLocation(battle::SiegeSegmentAimPoint(Simulation, Cast.siege_segment), Origin);
        if (Profile && Profile->target == battle::SpellTarget::Ground)
            return WorldLocation(Cast.location, Origin);
        if (const auto* Unit = battle::FindUnit(Simulation, Cast.fallen_unit ? Cast.fallen_unit : Cast.selected_unit))
            return WorldLocation(Unit->pose.position, Origin);
        if (const auto* Regiment = battle::FindRegiment(Simulation, Cast.target))
            return WorldLocation(Regiment->pose.position, Origin);
        if (const auto* Caster = battle::FindUnit(Simulation, Cast.caster))
            return WorldLocation(Caster->pose.position, Origin);
        return Origin;
    }

    FRegimentCreatureMotion CreatureMotionAt(const battle::UnitState& Unit, ERegimentFantasyCreature Creature,
        const FUnitView* View, const FAttackVisual* Attack, uint64 DisplayTick) const
    {
        FRegimentCreatureMotion Motion;
        Motion.Phase = double(DisplayTick) * FRegimentBattlePlayback::StepSeconds * 5.2 +
            (View ? View->IdlePhase : RegimentInitialStridePhase(Unit.id.value));
        const bool bDragon = Creature != ERegimentFantasyCreature::OrcSiegeLizard;
        const double Height = Unit.pose.position.z;
        Motion.Flight = FMath::SmoothStep(.05, bDragon ? double(battle::FlightHeight(battle::FlightAltitude::Low)) : 2.8, Height);
        if (bDragon)
            Motion.HighFlight = FMath::SmoothStep(double(battle::FlightHeight(battle::FlightAltitude::Low)),
                double(battle::FlightHeight(battle::FlightAltitude::High)), Height);
        Motion.Walk = View && View->bIdleWalking ? 1. - Motion.Flight : 0.;
        if (bDragon)
        {
            if (Unit.alive && View && View->DragonHit)
            {
                const FQuat Facing(FVector::UpVector, FMath::DegreesToRadians(View->Facing));
                Motion.HitRecoil = Facing.UnrotateVector(View->DragonHit->At(Simulation.tick, FMath::FloorToDouble(PostBattleTicks)));
            }
            if (const auto* Regiment = battle::FindRegiment(Simulation, Unit.regiment); Regiment && Regiment->flight_capable)
                Motion.Climb = FMath::Clamp((battle::FlightHeight(Regiment->flight_altitude) - Height) * 4., -1., 1.);
            if (const auto* Cast = AnimatedWindup(Unit.id))
                Motion.SpellWindup = WindupProgress(*Cast);
            else if (const auto* Finishing = MagicPulses.FindByPredicate([&](const FRegimentMagicPulse& Pulse)
                { return Pulse.Caster == Unit.id && MagicPulseAge(Pulse, PostBattleTicks) < 0.; }))
            {
                Motion.SpellWindup = FMath::Clamp(1. + MagicPulseAge(*Finishing, PostBattleTicks) /
                    (battle::MagicWindupTicks * RegimentMagicEffects::AnimationTimeScale), 0., 1.);
            }
            if (Motion.SpellWindup > 0.)
                Motion.Walk = 0.;
        }
        if (!bDragon && Unit.kneeling_fire_tick && Unit.kneeling_fire_tick >= Simulation.tick)
        {
            // Simulation events are sampled after the step containing the release.
            Motion.ShotAge = (double(Simulation.tick) - double(Unit.kneeling_fire_tick) - 1.) *
                FRegimentBattlePlayback::StepSeconds;
        }
        else if (Attack && DisplayTick >= Attack->StartTick)
        {
            const double Age = double(DisplayTick - Attack->StartTick);
            if (Attack->bProjectile)
            {
                const double Seconds = (Age + (bDragon ? PostBattleTicks : -1.)) * FRegimentBattlePlayback::StepSeconds;
                Motion.ShotAge = bDragon
                    ? FDragonBreathFlight::AnimationAge(Seconds, Attack->StartTick, Attack->ProjectileImpactTick) : Seconds;
            }
            else
            {
                const double Windup = FMath::Max(1., double(Attack->MeleeImpactTick) - double(Attack->StartTick));
                Motion.StrikePhase = Age <= Windup ? .5 * Age / Windup : FMath::Min(1., .5 + (Age - Windup) / 12.);
            }
        }
        return Motion;
    }

    FVector CasterSource(const battle::UnitState& Unit, battle::SpellKind Spell, double Windup, const FVector& Origin) const
    {
        if (const auto Creature = FantasyCreature(Unit); Creature && *Creature != ERegimentFantasyCreature::OrcSiegeLizard)
        {
            const auto* Attack = Attacks.Find(Unit.id.value);
            const uint64 DisplayTick = GetDisplayTick();
            auto Motion = CreatureMotionAt(Unit, *Creature, Units.Find(Unit.id.value), Attack, DisplayTick);
            Motion.SpellWindup = Windup;
            if (Windup > 0.)
                Motion.Walk = 0.;
            const FVector Feet = VisualUnitLocation(Unit, Origin);
            const auto* View = Units.Find(Unit.id.value);
            const double Yaw = View ? FMath::DegreesToRadians(View->Facing) : Unit.pose.yaw;
            const FQuat Facing(FVector::UpVector, Yaw);
            return Feet + Facing.RotateVector(RegimentCreatureLaunchAt(*Creature, Motion));
        }
        const int32 Index = int32(&Unit - Simulation.units.data());
        const auto Dress = HistoricalFigures.IsValidIndex(Index) ? HistoricalFigures[Index] : ERegimentHistoricalFigure::None;
        const auto* Faction = Factions[battle::UnitTeam(Simulation, Unit)];
        const double EraScale = RegimentEraFigureScale(Faction ? Faction->Visual : ERegimentEraVisual::Classic);
        const double Scale = EraScale * FigureStature(CommandFigure(Unit.id), Dress);
        const auto* Mount = HistoricalMounts.Find(Dress);
        const double Seat = RegimentHistoricalRiderTack(Dress).Seat.Z * (Mount && Mount->Mesh ? EraScale : 1.);
        const double RiderHeight = Unit.troop == battle::UnitTroop::Mounted
            ? Seat - (Dress == ERegimentHistoricalFigure::None ? 53. : 65.) * Scale : 0.;
        const auto* Book = RegimentMagicEffects::BookVisual(Spell);
        const bool bHand = Spell != battle::SpellKind::GraveRaise;
        const FVector Local = bHand
            ? (Book ? RegimentBookMagic::CastingHand(Book->Gesture, Windup)
                : RegimentMagicEffects::CastingHand(Spell, Windup)) + FVector(0, 0, 13)
            : FVector(-5, -37, 65);
        if (const auto* View = Units.Find(Unit.id.value); View && View->Figure.IsValid() && View->bPoseInitialized)
        {
            const auto* Figure = View->Figure.Get();
            const auto* Rig = Rigs[FigureRole(Unit)].Get();
            static const FName LeftHand(TEXT("hand_L"));
            if (bHand && Figure->GetBoneIndex(LeftHand) != INDEX_NONE)
                return Figure->GetSocketLocation(LeftHand) + FVector::UpVector * (13. * Scale);
            if (Rig && View->Anchors)
            {
                const FTransform Body = Figure->GetComponentTransform();
                const FTransform Dressed = RegimentHistoricalDressPose(Body, Rig->GetMeshForwardYaw(),
                    View->FeetOffset - RiderHeight, Scale * RegimentFigureReferenceHeight);
                const FTransform Torso = (Dressed.GetRelativeTransform(Body) * View->Anchors->At(ERegimentFigureAnchor::Torso)) * Body;
                return Torso.TransformPosition(Local);
            }
        }
        const FVector Feet = WorldLocation(Unit.pose.position, Origin) + FVector(0, 0, RiderHeight);
        return FTransform(FQuat(FVector::UpVector, Unit.pose.yaw), Feet, FVector(Scale)).TransformPosition(Local);
    }

    void PresentEffects(AActor& Owner, const FVector& Origin, const FPresentationCamera& Camera, bool bOfficerCamera)
    {
        FRegimentEffectView View{Camera.Location, Camera.bHasFrustum ? &Camera.Frustum : nullptr};
        const bool bOfficerView = IsScriptedPerf() ? PerfCamera.IsValid() && bPerfOfficerView : bOfficerCamera;
        if (bOfficerView)
        {
            const auto Unit = IsScriptedPerf() ? PerfOfficer : Simulation.controlled;
            if (const auto* Officer = battle::FindUnit(Simulation, Unit); Officer && Officer->alive)
                View.Observer = WorldLocation(Officer->pose.position, Origin);
        }
        Smoke.Update(Owner, Origin, Simulation, View, PostBattleTicks);
        // The officer's interpolated root is applied after PresentFrame.
        if (!HasAnimatedWindup())
            PresentMagicEffects(Origin);
    }

    void PresentMagicEffects(const FVector& Origin)
    {
        using RegimentMagicEffects::FirstPersistentBatch;
        const auto IsTotem = [](battle::SpellKind Spell)
        {
            const auto* Book = battle::FindBookSpell(Spell);
            return Book && Book->check == battle::BookCheck::TotemD6;
        };
        const auto IsGroundFeature = [&](const battle::MagicEffectState& Effect)
        {
            const auto Spell = Effect.spell;
            if (Spell == battle::SpellKind::BookAurochsStoneSquall)
                return true; // Animate settling dust while the persistent pass draws the rocks.
            if (RegimentAreaSpells::UsesAreaPresentation(Spell) || RegimentMagicEffects::PersistentBatchIndex(Spell) != INDEX_NONE)
                return false;
            return IsTotem(Spell) || Spell == battle::SpellKind::BookTimeStasis;
        };
        const bool bGroundFeatures = std::ranges::any_of(Simulation.magic_effects, IsGroundFeature);
        const bool bDemonFlying = Simulation.outcome == battle::BattleOutcome::Running &&
            std::ranges::any_of(Simulation.magic_casts, [this](const auto& Cast)
                { return battle::WingedDemonInFlight(Cast, Simulation.tick); });
        if (HasAnimatedWindup() || bDemonFlying || bGroundFeatures || !MagicPulses.IsEmpty() || !GraveHarvests.IsEmpty() ||
            std::ranges::any_of(MakeArrayView(MagicPulseMeshes, FirstPersistentBatch), [](const auto& Handle)
            {
                const auto* Mesh = Handle.Get();
                return Mesh && Mesh->GetInstanceCount() > 0;
            }))
        {
            MagicPulses.RemoveAll([&](const FRegimentMagicPulse& Pulse)
            {
                return MagicPulseAge(Pulse, PostBattleTicks) >= (Pulse.WallExtent.IsNearlyZero()
                    ? RegimentMagicEffects::PulseDuration(Pulse.Spell) : RegimentMagicEffects::WallDispersalTicks);
            });
            for (int32 Index = 0; Index < FirstPersistentBatch; ++Index)
                MagicPulseBatches[Index].Transforms.Reset();
            const auto HarvestAge = [this](const FRegimentGraveHarvest& Harvest)
            {
                const double Fraction = Simulation.outcome == battle::BattleOutcome::Running
                    ? VisualAlpha() : PostBattleTicks;
                return double(Simulation.tick - Harvest.Start) + Fraction;
            };
            GraveHarvests.RemoveAll([&](const FRegimentGraveHarvest& Harvest)
            {
                const auto* Mage = battle::FindUnit(Simulation, Harvest.Mage);
                return HarvestAge(Harvest) >= RegimentMagicEffects::GraveHarvestTicks || !Mage || !Mage->alive;
            });
            for (const auto& Harvest : GraveHarvests)
            {
                const auto& Mage = *battle::FindUnit(Simulation, Harvest.Mage);
                const FVector At = CasterSource(Mage, battle::SpellKind::GraveGloom, 0., Origin);
                RegimentMagicEffects::AppendGraveHarvest(MagicPulseBatches[RegimentMagicEffects::GraveHarvestBatch].Transforms,
                    Harvest.Body, At, HarvestAge(Harvest) / RegimentMagicEffects::GraveHarvestTicks);
            }
            const double EffectTick = double(Simulation.tick) + PostBattleTicks + VisualAlpha();
            if (bGroundFeatures)
                for (const auto& Effect : Simulation.magic_effects)
                {
                    if (!IsGroundFeature(Effect))
                        continue;
                    const auto* Visual = RegimentMagicEffects::BookVisual(Effect.spell);
                    if (!Visual)
                        continue;
                    if (Effect.spell == battle::SpellKind::BookTimeStasis)
                    {
                        const int32 BatchIndex = RegimentMagicEffects::BatchIndex(Effect.spell);
                        if (BatchIndex == INDEX_NONE)
                            continue;
                        const auto Forward = battle::Forward(Effect.time_yaw) * (Effect.time_length_m * .5f);
                        const auto Right = battle::Right(Effect.time_yaw) * (Effect.time_width_m * .5f);
                        auto& Lines = MagicPulseBatches[BatchIndex].Transforms;
                        const auto Stroke = [&Lines](const FVector& A, const FVector& B, double Width)
                        {
                            const auto Delta = B - A;
                            Lines.Emplace(FQuat::FindBetweenNormals(FVector::UpVector, Delta.GetSafeNormal()),
                                (A + B) * .5, FVector(Width, Width, Delta.Length()) * .01);
                        };
                        const battle::Vec3 Corners[] = {Effect.location - Forward - Right, Effect.location + Forward - Right,
                            Effect.location + Forward + Right, Effect.location - Forward + Right};
                        for (int32 Edge = 0; Edge < UE_ARRAY_COUNT(Corners); ++Edge)
                        {
                            constexpr int32 Segments = 12;
                            const auto Step = (Corners[(Edge + 1) % UE_ARRAY_COUNT(Corners)] - Corners[Edge]) *
                                (1.f / Segments);
                            for (int32 Segment = 0; Segment < Segments; ++Segment)
                            {
                                const auto A = WorldLocation(Corners[Edge] + Step * float(Segment), Origin) + FVector(0, 0, 16);
                                const auto B = WorldLocation(Corners[Edge] + Step * float(Segment + 1), Origin) + FVector(0, 0, 16);
                                const double Phase = EffectTick * .15 - Segment * .62 - Edge * 1.4;
                                const double Width = 2.4 + 2.2 * FMath::Square(.5 + .5 * FMath::Sin(Phase));
                                Stroke(A, B, Width);
                                if (Segment % 3 == 0)
                                    Stroke(A, A + FVector(0, 0, 36 + 16 * FMath::Sin(Phase)), Width);
                            }
                        }
                        continue;
                    }
                    if (IsTotem(Effect.spell))
                    {
                        const auto* Unit = battle::FindUnit(Simulation, Effect.unit);
                        const auto* Regiment = battle::FindRegiment(Simulation, Effect.target);
                        const auto At = WorldLocation(Unit && Unit->alive ? Unit->pose.position :
                            Regiment ? Regiment->pose.position : Effect.location, Origin);
                        const double Phase = FMath::Fmod(EffectTick + double(Effect.caster.value % 31), 54.) / 20.;
                        if (Phase < 1.)
                        {
                            RegimentBookMagic::AppendPulse(MagicPulseBatches[RegimentMagicEffects::BatchIndex(Effect.spell)].Transforms,
                                *Visual, At, At, Phase, Effect.result >= 0);
                            RegimentMagicEffects::AppendDetailPulse(
                                MagicPulseBatches[RegimentMagicEffects::DetailBatchIndex(Effect.spell)].Transforms,
                                Effect.spell, At, At, Phase, Effect.result >= 0);
                        }
                        continue;
                    }
                    const auto* Burst = MagicPulses.FindByPredicate([&](const FRegimentMagicPulse& Pulse)
                    {
                        return Pulse.Spell == Effect.spell && Pulse.Caster == Effect.caster &&
                            FVector::DistSquaredXY(Pulse.Center, WorldLocation(Effect.location, Origin)) < FMath::Square(200.);
                    });
                    const double Age = Burst ? MagicPulseAge(*Burst, PostBattleTicks) / RegimentMagicEffects::DurationTicks : 1.;
                    const bool bWide = Effect.result > 0 || Effect.circle == battle::SpellCircle::Power;
                    const int32 Count = bWide ? 12 : 7;
                    const double HalfWidth = bWide ? 1000. : 500.;
                    const double HalfDepth = Effect.result > 0 ? 200. : 100.;
                    FRandomStream Shapes(int32(Effect.caster.value ^ Effect.expires_tick));
                    if (Age >= 0. && Age < 1.)
                    {
                        auto& Dust = MagicPulseBatches[RegimentMagicEffects::TornadoDustBatch].Transforms;
                        for (int32 I = 0; I < Count * 2; ++I)
                        {
                            auto Point = Effect.location;
                            Point.x += float(Shapes.FRandRange(-1.f, 1.f) * HalfWidth / 100.);
                            Point.y += float(Shapes.FRandRange(-1.f, 1.f) * HalfDepth / 100.);
                            const double Scale = (1. - Age) * Shapes.FRandRange(.20f, .58f);
                            Dust.Emplace(FQuat::Identity, WorldLocation(Point, Origin) + FVector(0, 0, 12. + 95. * Age),
                                FVector(Scale * 1.8, Scale, Scale * .53));
                        }
                    }
                }
            for (const auto& Cast : Simulation.magic_casts)
            {
                if (bDemonFlying && battle::WingedDemonInFlight(Cast, Simulation.tick))
                {
                    const double Age = double(Simulation.tick - Cast.due_tick) - RegimentMagicEffects::WindupTailTicks;
                    if (Age >= 0.)
                    {
                        AppendDemonBody(WorldLocation(Cast.location, Origin), SpellCenter(Cast, Origin),
                            Age / RegimentMagicEffects::PulseDuration(Cast.spell), false);
                        continue;
                    }
                }
                if (!IsAnimatedWindup(Cast))
                    continue;
                const auto* Preparing = &Cast;
                const auto* Caster = battle::FindUnit(Simulation, Preparing->caster);
                const double Progress = WindupProgress(*Preparing);
                const bool bFire = Preparing->spell == battle::SpellKind::FireBolt;
                const auto* Book = RegimentMagicEffects::BookVisual(Preparing->spell);
                const bool bInHand = bFire && Progress < RegimentMagicEffects::FireRelease;
                const auto TargetId = bFire && !bInHand
                    ? (Preparing->selected_unit ? Preparing->selected_unit :
                        battle::PreviewFireBoltTarget(Simulation, Preparing->caster, Preparing->target))
                    : Preparing->fallen_unit;
                const auto* Target = battle::FindUnit(Simulation, TargetId);
                if (Caster && Book)
                {
                    if (const int32 Index = RegimentMagicEffects::BatchIndex(Preparing->spell); Index != INDEX_NONE)
                    {
                        const FVector Source = CasterSource(*Caster, Preparing->spell, Progress, Origin);
                        const FVector Aim = Preparing->spell == battle::SpellKind::BookGraveWingedDemon ? Source : SpellCenter(*Preparing, Origin);
                        RegimentBookMagic::AppendWindup(MagicPulseBatches[Index].Transforms, *Book, Source, Aim, Progress);
                        RegimentMagicEffects::AppendDetailWindup(
                            MagicPulseBatches[RegimentMagicEffects::DetailBatchIndex(Preparing->spell)].Transforms,
                            Preparing->spell, Source, Aim, Progress);
                    }
                }
                else if (Caster && (bInHand || Target))
                {
                    FVector Source;
                    const auto* Release = EmberReleases.Find(Preparing->caster.value);
                    if (bFire && !bInHand && Release && Release->Key == Preparing->due_tick)
                        Source = Release->Value;
                    else
                    {
                        Source = CasterSource(*Caster, Preparing->spell, Progress, Origin);
                        if (bFire && !bInHand)
                        {
                            EmberReleases.Add(Preparing->caster.value, {Preparing->due_tick, Source});
                        }
                    }
                    const FVector Aim = Target ? WorldLocation(Target->pose.position, Origin) : Source;
                    RegimentMagicEffects::AppendWindup(MagicPulseBatches[bFire ? RegimentMagicEffects::EmberBatch : 0].Transforms,
                        Preparing->spell, Source, Aim, Progress);
                    RegimentMagicEffects::AppendDetailWindup(
                        MagicPulseBatches[RegimentMagicEffects::DetailBatchIndex(Preparing->spell)].Transforms,
                        Preparing->spell, Source, Aim, Progress);
                }
                else if (Caster)
                {
                    const FVector Source = CasterSource(*Caster, Preparing->spell, Progress, Origin);
                    const FVector Aim = bFire || Preparing->spell == battle::SpellKind::GraveRaise
                        ? Source : SpellCenter(*Preparing, Origin);
                    RegimentMagicEffects::AppendDetailWindup(
                        MagicPulseBatches[RegimentMagicEffects::DetailBatchIndex(Preparing->spell)].Transforms,
                        Preparing->spell, Source, Aim, Progress);
                }
            }
            for (const auto& Pulse : MagicPulses)
            {
                const double Age = MagicPulseAge(Pulse, PostBattleTicks);
                if (Age < 0.)
                {
                    if (const auto* Caster = battle::FindUnit(Simulation, Pulse.Caster); Caster && Caster->alive)
                    {
                        const double Windup = FMath::Clamp(1. + Age /
                            (battle::MagicWindupTicks * RegimentMagicEffects::AnimationTimeScale), 0., 1.);
                        const int32 Index = Pulse.Spell == battle::SpellKind::FireBolt
                            ? RegimentMagicEffects::EmberBatch : RegimentMagicEffects::BatchIndex(Pulse.Spell);
                        if (Index != INDEX_NONE)
                        {
                            const auto* Book = RegimentMagicEffects::BookVisual(Pulse.Spell);
                            auto& Transforms = MagicPulseBatches[Index].Transforms;
                            const auto Creature = FantasyCreature(*Caster);
                            const bool bDragon = Creature && *Creature != ERegimentFantasyCreature::OrcSiegeLizard;
                            const FVector Source = bDragon ? CasterSource(*Caster, Pulse.Spell, Windup, Origin) : Pulse.Source;
                            const FVector Aim = Pulse.Spell == battle::SpellKind::BookGraveWingedDemon ? Source : Pulse.Center;
                            if (Book)
                                RegimentBookMagic::AppendWindup(Transforms, *Book, Source, Aim, Windup);
                            else
                                RegimentMagicEffects::AppendWindup(Transforms, Pulse.Spell, Source, Aim, Windup);
                            RegimentMagicEffects::AppendDetailWindup(
                                MagicPulseBatches[RegimentMagicEffects::DetailBatchIndex(Pulse.Spell)].Transforms,
                                Pulse.Spell, Source, Aim, Windup);
                        }
                    }
                    continue;
                }
                const double Progress = Age / RegimentMagicEffects::PulseDuration(Pulse.Spell);
                if (Pulse.bSucceeded && RegimentAreaSpells::UsesAreaPresentation(Pulse.Spell))
                    continue;
                RegimentMagicEffects::AppendDetailPulse(
                    MagicPulseBatches[RegimentMagicEffects::DetailBatchIndex(Pulse.Spell)].Transforms,
                    Pulse.Spell, Pulse.Source, Pulse.Center, Progress, Pulse.bSucceeded);
                if (Pulse.bSucceeded && Pulse.Spell == battle::SpellKind::BookAurochsStoneSquall)
                    continue;
                if (Pulse.Spell == battle::SpellKind::BookGraveWingedDemon && Pulse.bContinueWindup)
                {
                    AppendDemonBody(Pulse.Source, Pulse.Center, Progress, Pulse.bSucceeded);
                    continue;
                }
                if (Pulse.bSucceeded && (Pulse.Spell == battle::SpellKind::BookFirePillar ||
                    Pulse.Spell == battle::SpellKind::BookAirTornado))
                {
                    const int32 EffectBatch = Pulse.Spell == battle::SpellKind::BookFirePillar
                        ? RegimentMagicEffects::FireGlowBatch : RegimentMagicEffects::TornadoDustBatch;
                    RegimentMagicEffects::AppendElementImpact(MagicPulseBatches[EffectBatch].Transforms,
                        Pulse.Spell, Pulse.Center, Progress);
                    continue;
                }
                const int32 Index = Pulse.Spell == battle::SpellKind::FireBolt ? RegimentMagicEffects::EmberBatch : RegimentMagicEffects::BatchIndex(Pulse.Spell);
                if (Index == INDEX_NONE)
                    continue;
                if (!Pulse.WallExtent.IsNearlyZero())
                    RegimentMagicEffects::AppendWallDispersal(MagicPulseBatches[Index].Transforms,
                        Pulse.Center, Pulse.WallExtent, Age / RegimentMagicEffects::WallDispersalTicks);
                if (const auto* Book = RegimentMagicEffects::BookVisual(Pulse.Spell))
                    RegimentBookMagic::AppendPulse(MagicPulseBatches[Index].Transforms, *Book,
                        Pulse.Source, Pulse.Center, Progress, Pulse.bSucceeded);
                else
                    RegimentMagicEffects::AppendPulse(MagicPulseBatches[Index].Transforms, Pulse.Spell,
                        Pulse.Source, Pulse.Center, Progress, Pulse.bSucceeded);
            }
            for (int32 Index = 0; Index < FirstPersistentBatch; ++Index)
                if (auto* Mesh = MagicPulseMeshes[Index].Get())
                    MagicPulseBatches[Index].Present(*Mesh);
        }
    }

    void PresentPersistentSpells(const FVector& Origin)
    {
        using namespace RegimentMagicEffects;
        const bool bRunning = Simulation.outcome == battle::BattleOutcome::Running;
        if (!bPersistentSpellsVisible && (!bRunning || Simulation.magic_effects.empty()))
            return;
        for (int32 Index = FirstPersistentBatch; Index < BatchCount; ++Index)
            MagicPulseBatches[Index].Transforms.Reset();
        const double Alpha = VisualAlpha();
        const double Tick = double(Simulation.tick) + Alpha;
        const auto UnitPoint = [&](const battle::UnitState& Unit, const FUnitView* View)
        {
            if (!View)
                return WorldLocation(Unit.pose.position, Origin);
            const auto Position = View->PreviousVisualPose.position +
                (Unit.pose.position - View->PreviousVisualPose.position) * float(Alpha);
            return WorldLocation(Position, Origin);
        };
        if (bRunning)
            for (const auto& Effect : Simulation.magic_effects)
            {
                const int32 Index = PersistentBatchIndex(Effect.spell);
                if (Index == INDEX_NONE || !MagicPulseMeshes[Index].IsValid() ||
                    (Effect.expires_tick && Effect.expires_tick <= Simulation.tick))
                    continue;
                auto& Out = MagicPulseBatches[Index].Transforms;
                if (Out.Num() >= MaxPersistentInstancesPerBatch)
                    continue;
                if (Index == StoneWallBatch)
                {
                    const int32 FirstSlab = Out.Num();
                    AppendStoneWall(Out, WorldLocation(Effect.location, Origin), Effect.circle, Effect.result,
                        Effect.caster.value, [&](const FVector& Point) { return TerrainZAt(Point, Origin); });
                    auto& Chips = MagicPulseBatches[StoneChipBatch].Transforms;
                    const double HalfDepth = Effect.result > 0 ? 200. : 100.;
                    for (int32 Slab = FirstSlab; Slab < Out.Num() && Chips.Num() < MaxPersistentInstancesPerBatch; ++Slab)
                    {
                        const double Side = ((Slab - FirstSlab) % 2 == 0) ? -1. : 1.;
                        auto Foot = Out[Slab].GetTranslation() + FVector(0., Side * HalfDepth * .62, 0.);
                        Foot.Z = TerrainZAt(Foot, Origin) + 18.;
                        Chips.Emplace(FRotator(-14. * Side, -22. * Side, 28. * Side), Foot, FVector(.46, .46, .54));
                    }
                    continue;
                }

                const auto* Unit = Effect.unit ? battle::FindUnit(Simulation, Effect.unit) : nullptr;
                const auto* Regiment = Effect.unit ? nullptr : battle::FindRegiment(Simulation, Effect.target);
                if ((!Unit || !Unit->alive) && !Regiment)
                    continue;
                if (Index == NetBatch || Index == WindBatch)
                {
                    const auto Pose = Unit ? Unit->pose : Regiment->pose;
                    const FVector At = Unit ? UnitPoint(*Unit, Units.Find(Unit->id.value)) : WorldLocation(Pose.position, Origin);
                    FVector Direction = FQuat(FVector::UpVector, Pose.yaw).GetAxisX();
                    if (Index == WindBatch)
                        if (const auto* Caster = battle::FindUnit(Simulation, Effect.caster))
                            Direction = (At - WorldLocation(Caster->pose.position, Origin)).GetSafeNormal2D(1.e-4, Direction);
                    AppendPersistent(Out, Effect.spell, FTransform(Direction.Rotation().Quaternion(), At), Tick, Effect.caster.value);
                    continue;
                }

                const auto AppendUnit = [&](const battle::UnitState& Target)
                {
                    if (!Target.alive)
                        return;
                    const auto* View = Units.Find(Target.id.value);
                    if (Index == PoisonBladeBatch)
                    {
                        if (!View || Target.dagger_drawn)
                            return;
                        const auto* Weapon = Cast<UStaticMeshComponent>(View->Weapon.Get());
                        const UStaticMesh* Blade = Weapon && Weapon->IsVisible() ? Weapon->GetStaticMesh().Get() : nullptr;
                        const auto Command = CommandFigure(Target.id);
                        if (!Blade || Target.archer || Target.troop == battle::UnitTroop::Spearman ||
                            Command == ECommandFigure::Standard || Command == ECommandFigure::Musician)
                            return;
                        const int32 FigureIndex = int32(&Target - Simulation.units.data());
                        const auto Dress = HistoricalFigures.IsValidIndex(FigureIndex) ? HistoricalFigures[FigureIndex]
                            : ERegimentHistoricalFigure::None;
                        if (RegimentFantasyMageFigure(Dress) || Dress == ERegimentHistoricalFigure::OrcTroll ||
                            Dress == ERegimentHistoricalFigure::BansrotMarshal ||
                            Dress == ERegimentHistoricalFigure::BansrotChain || Dress == ERegimentHistoricalFigure::BansrotFlail ||
                            HistoricalHandProp(bAncient, Dress, Target) != battle::RangedWeapon::None)
                            return;
                        const auto Bounds = Blade->GetBoundingBox();
                        const auto Extent = Bounds.GetSize();
                        const int32 LongAxis = Extent.Z > Extent.X && Extent.Z > Extent.Y ? 2 : Extent.X > Extent.Y ? 0 : 1;
                        FVector LocalFrom = Bounds.GetCenter();
                        FVector LocalTo = LocalFrom;
                        LocalFrom[LongAxis] = Bounds.Min[LongAxis];
                        LocalTo[LongAxis] = Bounds.Max[LongAxis];
                        if (FMath::Abs(LocalFrom[LongAxis]) > FMath::Abs(LocalTo[LongAxis]))
                            Swap(LocalFrom, LocalTo);
                        const auto& WeaponPose = Weapon->GetComponentTransform();
                        const FVector Start = WeaponPose.TransformPosition(FMath::Lerp(LocalFrom, LocalTo, .28));
                        const FVector End = WeaponPose.TransformPosition(LocalTo);
                        const FVector BladeAxis = End - Start;
                        const double Length = BladeAxis.Size();
                        if (Length < 18. || Length > 138.)
                            return;
                        const FQuat Rotation = FQuat::FindBetweenNormals(FVector::UpVector, BladeAxis / Length);
                        AppendPersistent(Out, Effect.spell, FTransform(Rotation, (Start + End) * .5,
                            FVector(.078, .078, Length * .01)), Tick, Target.id.value);
                        return;
                    }
                    AppendPersistent(Out, Effect.spell, FTransform(FQuat::Identity, UnitPoint(Target, View)), Tick, Target.id.value);
                };
                if (Unit)
                    AppendUnit(*Unit);
                else
                {
                    // Sample only the affected formation. Spread the samples across its ranks on large units.
                    const int32 MemberCount = int32(Regiment->units.size());
                    const int32 SampleCount = FMath::Min(MemberCount, Index == GrassBatch ? 32 : 96);
                    for (int32 Sample = 0; Sample < SampleCount && Out.Num() < MaxPersistentInstancesPerBatch; ++Sample)
                        if (const auto* Target = battle::FindUnit(Simulation, Regiment->units[Sample * MemberCount / SampleCount]))
                            AppendUnit(*Target);
                }
            }
        bPersistentSpellsVisible = false;
        for (int32 Index = FirstPersistentBatch; Index < BatchCount; ++Index)
            if (auto* Mesh = MagicPulseMeshes[Index].Get())
            {
                auto& Batch = MagicPulseBatches[Index];
                if (!Batch.Transforms.IsEmpty() || Mesh->GetInstanceCount())
                    Batch.Present(*Mesh);
                bPersistentSpellsVisible |= Mesh->GetInstanceCount() > 0;
            }
    }

    void PresentAreaSpells(AActor& Owner, const FVector& Origin)
    {
        AreaSpells.Update(Owner, Simulation, double(Simulation.tick) + VisualAlpha(),
            [&](battle::Vec3 Point) { return WorldLocation(Point, Origin); });
        PresentPersistentSpells(Origin);
    }

    double TerrainZAt(const FVector& WorldPosition, const FVector& Origin) const
    {
        const FVector Point = (WorldPosition - Origin) / CentimetersPerMeter;
        return WorldLocation({float(Point.X), float(Point.Y), 0.f}, Origin).Z;
    }

    FVector FallenGroundNormal(const FVector& Point, const FVector& Origin) const
    {
        if (!MergonFortress && !GetHill() && PalaepaphosEarthworks.IsEmpty() && Bridges.IsEmpty())
            return FVector::UpVector;
        constexpr double Reach = 55.;
        const auto Grade = [&](const FVector& Offset)
        {
            return FMath::Clamp((TerrainZAt(Point + Offset, Origin) - TerrainZAt(Point - Offset, Origin)) /
                (2. * Reach), -2., 2.);
        };
        return FVector(-Grade(FVector(Reach, 0, 0)), -Grade(FVector(0, Reach, 0)), 1.).GetSafeNormal();
    }

    TOptional<ERegimentFantasyCreature> FantasyCreature(const battle::UnitState& Unit) const
    {
        if (EraId != TEXT("magical_medieval"))
            return {};
        if (Unit.platform == battle::BattlePlatform::Catapult)
        {
            const auto* Faction = FigureFaction(Unit, battle::UnitTeam(Simulation, Unit));
            if (Faction && Faction->Id == TEXT("orcs"))
                return ERegimentFantasyCreature::OrcSiegeLizard;
        }
        if ((Unit.archer || Unit.ranged_attack) && Unit.ranged_weapon == battle::RangedWeapon::Arcane &&
            Unit.regiment && Unit.regiment.value <= MissionRosterCapacity)
            return DragonProfiles[Unit.regiment.value - 1];
        return {};
    }

    TOptional<ERegimentHistoricalFigure> FantasyCrew(const battle::UnitState& Unit, int32 Side) const
    {
        if (EraId == TEXT("magical_medieval") && Unit.platform == battle::BattlePlatform::Ballista)
            if (const auto* Faction = FigureFaction(Unit, Side))
                return FantasyArtilleryCrew(Faction->Id);
        return {};
    }

    FAncientMeshBatch* PlatformModel(const battle::UnitState& Unit)
    {
        if (const auto Creature = FantasyCreature(Unit))
            if (auto* Figure = FantasyCreatures.Find(*Creature); Figure && Figure->Mesh)
                return Figure;
        if (Unit.field_gun_class == battle::FieldGunClass::Light && LightGunCarriage.Mesh)
            return &LightGunCarriage;
        return Platforms.Find(Unit.platform);
    }

    void StageTrainVehicle(int32 Index, FTransform Pose, const FVector& Origin, int32 Side,
        const FPresentationCamera* Camera, TOptional<double> IdleBreath)
    {
        auto& Vehicle = FieldGunTrain[Index];
        auto Axle = Pose.GetLocation();
        Axle.Z = TerrainZAt(Axle, Origin);
        Pose.SetTranslation(Axle);
        const auto Rotation = Pose.GetRotation();
        const auto Forward = Rotation.GetAxisX();
        const double Reach = RegimentFieldGun::TrainHorseCenterCm * Pose.GetScale3D().X;
        const double TeamHeight = TerrainZAt(Axle + Forward * Reach, Origin);
        const double Grade = FMath::Clamp((TeamHeight - Axle.Z) / Reach, -.35, .35);
        Pose.SetRotation(FRotationMatrix::MakeFromXY(Forward + FVector(0, 0, Grade), Rotation.GetAxisY()).ToQuat());
        const auto Bounds = Vehicle.Mesh->GetBounds();
        const double Radius = Bounds.SphereRadius * Pose.GetScale3D().GetMax();
        if ((!Camera || Camera->Sees(Pose.TransformPosition(Bounds.Origin), Radius)) &&
            (!IdleBreath || !FieldGunTrainIdle[Index].AddIdle(Side, Pose, *IdleBreath, .015)))
            Vehicle.Batches[Side].Transforms.Add(Pose);
    }

    void StageSupplyWagons(const FVector& Origin, const FPresentationCamera* Camera, double IdleSeconds)
    {
        using Supply = battle::ArtillerySupplyStatus;
        constexpr int32 Caisson = int32(RegimentFieldGun::ETrainVehicle::Caisson);
        if (!FieldGunTrain[Caisson].Mesh)
            return;
        for (const auto& Battery : Simulation.regiments)
        {
            if (!Battery.artillery_supply || Battery.artillery_supply->status == Supply::Delivered)
                continue;
            const auto& Cart = *Battery.artillery_supply;
            const bool bWreck = Cart.status == Supply::Destroyed;
            const FRotator Rotation(0., FMath::RadiansToDegrees(double(Cart.pose.yaw)), bWreck ? -66. : 0.);
            const TOptional<double> Breath = bWreck ? TOptional<double>{} :
                TOptional<double>{RegimentIdle::BreathAt(IdleSeconds, RegimentInitialStridePhase(Battery.id.value))};
            StageTrainVehicle(Caisson, FTransform(Rotation, WorldLocation(Cart.pose.position, Origin), FVector(.72)),
                Origin, Battery.team == 0 ? 0 : 1, Camera, Breath);
        }
    }

    void StageFieldGunTrain(const battle::UnitState& Gun, const FTransform& GunPose, const FVector& Origin,
        int32 Side, double Coupling, const FPresentationCamera* Camera, TOptional<double> IdleBreath)
    {
        if (!FieldGunTrain[0].Mesh)
            return;
        using namespace RegimentFieldGun;
        const auto* Battery = battle::FindRegiment(Simulation, Gun.regiment);
        if (Battery && !StagesTrainBehindSlot(Gun.slot_index, Battery->formation.columns, uint32(Battery->slots.size())))
            return;

        const auto& Facing = GunPose.GetRotation();
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(FieldGunTrain); ++Index)
        {
            auto& Vehicle = FieldGunTrain[Index];
            if (!Vehicle.Mesh)
                continue;
            const bool bLightLimber = ETrainVehicle(Index) == ETrainVehicle::Limber &&
                Gun.field_gun_class == battle::FieldGunClass::Light;
            const FTransform Pose = bLightLimber ? LimberPose(Coupling) * GunPose
                : TrainPose(ETrainVehicle(Index), GunPose.GetLocation(), Facing);
            StageTrainVehicle(Index, Pose, Origin, Side, Camera, IdleBreath);
        }
    }

    bool AddFieldGunWreck(AActor& Owner, UMaterialInterface* Material, int32 Side, const battle::UnitState& Gun,
        const FDeathVisual& Death, double Coupling, const FVector& Origin)
    {
        using namespace RegimentFieldGun;
        if (!GunWreckParts[0].Mesh)
            for (int32 Part = 0; Part < UE_ARRAY_COUNT(GunWreckParts); ++Part)
                GunWreckParts[Part].Create(Owner, BuildWreckPart(EWreckPart(Part)), Material);
        if (!GunWreckParts[0].Mesh)
            return false;
        FTransform Pose(FQuat(FVector::UpVector, Gun.pose.yaw), Death.GroundLocation);
        const double Scatter = FVector::DotProduct(Death.LeanAxis, Pose.GetUnitAxis(EAxis::X)) < 0.0 ? -1.0 : 1.0;
        const double Height = Pose.GetLocation().Z - TerrainZAt(Pose.GetLocation(), Origin);
        if (Gun.field_gun_class == battle::FieldGunClass::Light)
        {
            Pose = CarriagePose(Coupling) * Pose;
            Pose.SetRotation(FQuat(FVector::UpVector, Pose.Rotator().Yaw * UE_DOUBLE_PI / 180.0));
            Pose.SetScale3D(FVector(.86));
        }
        GunWrecks.Add({Pose, Death.Tick, Side, Scatter, Height});
        bGunWrecksSettling = true;
        return true;
    }

    void PresentFieldGunWrecks(AActor& Owner, const FPresentationCamera* Camera, const FVector& Origin,
        UMaterialInterface* Blue, UMaterialInterface* Orange)
    {
        if (GunWrecks.IsEmpty())
            return;
        using namespace RegimentFieldGun;
        for (auto& Part : GunWreckParts)
            Part.Reset();
        bGunWrecksSettling = false;
        for (const auto& Wreck : GunWrecks)
        {
            const double Age = double(Simulation.tick - Wreck.Tick) + PostBattleTicks;
            bGunWrecksSettling |= Age < WreckSettleTicks;
            if (Camera && !Camera->Sees(Wreck.Pose.GetLocation() + FVector(0, 0, 65), 365.0))
                continue;
            for (int32 Part = 0; Part < UE_ARRAY_COUNT(GunWreckParts); ++Part)
            {
                auto& Batch = GunWreckParts[Part];
                if (!Batch.Mesh)
                    continue;
                const FTransform Local = WreckPose(EWreckPart(Part), Age, Wreck.Scatter);
                const FTransform Pose = Local * Wreck.Pose;
                FVector Ground = Pose.GetLocation();
                Ground.Z = TerrainZAt(Ground, Origin) + Wreck.GroundOffset + Local.GetLocation().Z;
                Batch.Batches[Wreck.Side].Transforms.Add(RegimentGroundedFallenPose(
                    Batch.Mesh->GetBounds().GetBox(), Ground, Pose.GetRotation(), Pose.GetScale3D()));
            }
        }
        for (auto& Part : GunWreckParts)
            Part.Present(Owner, *Owner.GetRootComponent(), Blue, Orange);
    }

    FVector LimitOfficerCamera(const FVector& Pivot, const FVector& Wanted, const FVector& Origin,
        battle::MarchTerrain Terrain) const
    {
        float Unobstructed = 1.f;
        for (const auto& Obstacle : Simulation.scenario.obstacles)
        {
            using battle::TerrainFeature;
            double Height;
            switch (Obstacle.feature)
            {
            case TerrainFeature::StoneWall:
                Height = Terrain == battle::MarchTerrain::Palaepaphos ? RegimentPalaepaphosWallCrestCm(Obstacle)
                    : Terrain == battle::MarchTerrain::StoneWalls ? 181.0
                    : Terrain == battle::MarchTerrain::Poltava ? 166.0 : 266.0;
                break;
            case TerrainFeature::Hedge: Height = 210.0; break;
            case TerrainFeature::RedoubtBank:
                // The Palaepaphos camera's terrain clearance already follows the bank's surface.
                if (Terrain == battle::MarchTerrain::Palaepaphos)
                    continue;
                Height = 172.0;
                break;
            case TerrainFeature::RedoubtFrontBank: Height = 241.0; break;
            case TerrainFeature::Barrier: Height = 360.0; break;
            default: continue;
            }
            const FVector AreaMin = Origin + FVector(Obstacle.min_x, Obstacle.min_y, 0.0) * CentimetersPerMeter;
            const FVector AreaMax = Origin + FVector(Obstacle.max_x, Obstacle.max_y, 0.0) * CentimetersPerMeter;
            const double GroundZ = TerrainZAt((AreaMin + AreaMax) * .5, Origin);
            const FBox Box(FVector(AreaMin.X, AreaMin.Y, GroundZ),
                FVector(AreaMax.X, AreaMax.Y, GroundZ + Height));
            FVector HitLocation, HitNormal;
            float HitTime;
            if (FMath::LineExtentBoxIntersection(Box, Pivot, Wanted, FVector(18.0), HitLocation, HitNormal, HitTime))
                Unobstructed = FMath::Min(Unobstructed, HitTime);
        }
        return FMath::Lerp(Pivot, Wanted, Unobstructed);
    }

    void LogOpeningCheckpoint() const
    {
        const uint32 Tick = Opening->GetElapsedTicks();
        if (Tick != FRegimentBattleOpening::ColumnTick && Tick != FRegimentBattleOpening::DurationTicks)
            return;

        double Width[2] = {};
        for (const auto& Regiment : Simulation.regiments)
        {
            const auto Right = battle::Right(Regiment.pose.yaw);
            auto& HalfWidth = Width[Regiment.id.value - 1];
            for (const auto Id : Regiment.units)
            {
                const auto* Unit = battle::FindUnit(Simulation, Id);
                const auto Offset = Unit->pose.position - Regiment.pose.position;
                HalfWidth = FMath::Max(HalfWidth, FMath::Abs(double(battle::Dot(Offset, Right))));
            }
        }
        UE_LOG(LogRegimentBattle, Display,
            TEXT("RegimentBattle opening: phase=%s coreTick=%llu width1=%.2f width2=%.2f"),
            Tick == FRegimentBattleOpening::ColumnTick ? TEXT("column") : TEXT("ready"),
            static_cast<unsigned long long>(Simulation.tick), 2 * Width[0], 2 * Width[1]);
    }

    bool OfficerKeyHeld(const APlayerController& Controller, const FKey& Key) const
    {
        return !(bStationKeyConsumed && Key == EKeys::E) && Controller.IsInputKeyDown(Key);
    }

    const battle::UnitState* NearbyStation() const
    {
        using Status = battle::ManualFieldGunStatus;
        const auto* Officer = battle::FindUnit(Simulation, Simulation.controlled);
        if (!Officer || !Officer->alive || (Station && StationOfficer != Officer->id))
            return nullptr;
        const auto* Regiment = battle::FindRegiment(Simulation, Officer->regiment);
        if (!Regiment || Regiment->panic || Regiment->melee_engaged || battle::IsDeploying(Simulation, *Regiment))
            return nullptr;
        const battle::UnitState* Nearest = nullptr;
        float Reach = 4.f;
        for (const auto Id : Regiment->units)
        {
            if (Station && Id != Station)
                continue;
            const auto* Unit = battle::FindUnit(Simulation, Id);
            if (!Unit || !Unit->alive || Unit->platform != battle::BattlePlatform::FieldGun ||
                !battle::FieldGunCanFireWhenStationary(Simulation, *Unit))
                continue;
            const float Distance = battle::Distance(Officer->pose.position, Unit->pose.position);
            if (Distance > Reach)
                continue;
            const auto Aim = battle::AssessManualFieldGun(Simulation, Officer->id, {}, Id);
            if (Aim.status == Status::NoTarget || Aim.status == Status::Reloading)
            {
                Nearest = Unit;
                Reach = Distance;
            }
        }
        return Nearest;
    }

    battle::ManualFieldGunAim AimFieldGun(const FVector& Eye, const FVector& Ray, const FVector& Origin) const
    {
        if (!Station || !NearbyStation())
            return {};
        auto Aim = battle::AssessManualFieldGun(Simulation, Simulation.controlled, {}, Station);
        if (Aim.status != battle::ManualFieldGunStatus::NoTarget)
            return Aim;
        const auto* Officer = battle::FindUnit(Simulation, Simulation.controlled);
        const int32 Team = battle::UnitTeam(Simulation, *Officer);
        battle::UnitId Target;
        double BestSlope = .028;
        for (const auto& Unit : Simulation.units)
        {
            if (!Unit.alive || battle::UnitTeam(Simulation, Unit) == Team)
                continue;
            const FVector Delta = WorldLocation(Unit.pose.position, Origin) + FVector(0, 0, 102) - Eye;
            const double Along = FVector::DotProduct(Delta, Ray);
            if (Along <= 0.0)
                continue;
            const double Slope = (Delta - Ray * Along).Size() / Along;
            if (Slope < BestSlope)
            {
                BestSlope = Slope;
                Target = Unit.id;
            }
        }
        return Target ? battle::AssessManualFieldGun(Simulation, Simulation.controlled, Target, Station) : Aim;
    }

    void CaptureFlamingBowLaunchers()
    {
        FlamingBowLaunchers.Reset();
        constexpr auto Enchantment = battle::SpellKind::BookTigerFlamingArrows;
        constexpr uint16 FlamingArrowsModifier = 32768;
        const auto* Book = battle::FindBookSpell(Enchantment);
        if (!Book || !(Book->modifiers.flags & FlamingArrowsModifier))
            return;

        TArray<const battle::MagicEffectState*, TInlineAllocator<4>> ActiveEffects;
        for (const auto& Effect : Simulation.magic_effects)
            if (Effect.spell == Enchantment && Effect.result >= 0 &&
                (!Effect.expires_tick || Simulation.tick < Effect.expires_tick))
                ActiveEffects.Add(&Effect);
        if (ActiveEffects.IsEmpty())
            return;

        for (const auto& Unit : Simulation.units)
            if (Unit.alive && Unit.ranged_weapon == battle::RangedWeapon::Bow &&
                Unit.platform == battle::BattlePlatform::None &&
                ActiveEffects.ContainsByPredicate([&](const auto* Effect)
                    { return battle::MagicEffectHasModifiers(Simulation, *Effect, Unit.regiment, Unit.id); }) &&
                !battle::IsTimeSuspended(Simulation, Unit.regiment, Unit.id))
                FlamingBowLaunchers.Add(Unit.id.value);
    }

    void RecordCombatEvents(UWorld& World, const FVector& Origin, const FVector& CameraLocation, bool bTrainingInfantry,
        const TMap<uint64, battle::Vec3>& CorpsesBeforeStep = {})
    {
        Notices.Expire(Simulation.tick);
        for (const auto& Cast : Simulation.magic_casts)
        {
            if (Cast.due_tick <= Simulation.tick || !IsAnimatedWindup(Cast))
                continue;
            const battle::Tick Left = Cast.due_tick - Simulation.tick;
            const auto* Book = RegimentMagicEffects::BookVisual(Cast.spell);
            const bool bCasting = Left == battle::MagicWindupTicks - 1;
            const bool bFlight = Left == battle::MagicWindupTicks * 3 / 10 &&
                (Book || Cast.spell == battle::SpellKind::FireBolt);
            if (!bCasting && !bFlight)
                continue;
            const auto* Caster = battle::FindUnit(Simulation, Cast.caster);
            const FVector Feet = WorldLocation(Caster->pose.position, Origin);
            if (bCasting)
                Audio.Play(World, ERegimentSound::SpellInvocation, Feet + FVector(0, 0, 146),
                    Cast.caster.value, Simulation.tick, Cast.caster == Simulation.controlled);
            const FVector Target = SpellCenter(Cast, Origin);
            if (bFlight && (Cast.spell == battle::SpellKind::BookGraveWingedDemon ||
                FVector::DistSquared2D(Feet, Target) < FMath::Square(150.)))
                continue;
            FVector NoticeLocation = Feet;
            if (bFlight)
            {
                const double Progress = WindupProgress(Cast);
                const FVector Source = CasterSource(*Caster, Cast.spell, Progress, Origin);
                NoticeLocation = Book ? RegimentBookMagic::FlightCenter(*Book, Source, Target, Progress)
                    : FMath::Lerp(Source, Target, .48);
            }
            if (bFlight && Book && Cast.due_tick % 3 == 0 &&
                Cast.spell != battle::SpellKind::BookAirTornado && Cast.spell != battle::SpellKind::BookWolfBlizzard)
                Audio.Play(World, ERegimentSound::MagicSwirl, NoticeLocation, Cast.caster.value, Simulation.tick);
            // The controlled mage sees live cast progress. A timed flight label would outlast the result.
            if (!bFlight || Cast.caster != Simulation.controlled)
                Notices.ObserveSpell(MagicSpellName(Cast.spell), battle::UnitTeam(Simulation, *Caster),
                    Simulation.tick, NoticeLocation, bFlight);
        }
        for (const auto& Event : Simulation.events)
        {
            if (Event.kind == battle::EventKind::GraveManaHarvested)
            {
                if (const auto* Mage = battle::FindUnit(Simulation, Event.target); Event.aim_point && Mage && Mage->alive)
                {
                    if (GraveHarvests.Num() >= MaxGraveHarvests)
                        GraveHarvests.RemoveAt(0);
                    GraveHarvests.Add({WorldLocation(*Event.aim_point, Origin) + FVector(0., 0., 25.),
                        Mage->id, Simulation.tick});
                }
                continue;
            }
            if (Event.kind == battle::EventKind::CorpseDropped)
            {
                if (const auto* Body = battle::FindUnit(Simulation, Event.target);
                    Body && Body->platform != battle::BattlePlatform::ScythedChariot)
                {
                    const auto Location = WorldLocation(Body->pose.position, Origin);
                    const auto Normal = Body->pose.position.z > .15f ? FVector::UpVector : FallenGroundNormal(Location, Origin);
                    WallFalls.Add(Body->id.value, {Location, Normal, Event.tick, Event.amount * 100.});
                }
                continue;
            }
            if (Event.kind == battle::EventKind::SpellResolved && Event.reason != "spell cancelled")
            {
                const auto Cast = std::ranges::find(Simulation.magic_casts, Event.source, &battle::MagicCastState::caster);
                const auto* Caster = battle::FindUnit(Simulation, Event.source);
                const auto* Affected = battle::FindUnit(Simulation, Event.target);
                const bool bRaised = Cast != Simulation.magic_casts.end() &&
                    (Cast->spell == battle::SpellKind::GraveRaise || Cast->spell == battle::SpellKind::BookGraveRaiseCommander) &&
                    Event.hit && Affected && Affected->alive;
                const bool bReturned = Cast != Simulation.magic_casts.end() &&
                    Cast->spell == battle::SpellKind::BookTimeReturn && Event.hit && Affected && Affected->alive;
                if (bRaised || bReturned)
                {
                    if (auto* Body = Fallen.Find(Affected->id.value))
                        Body->Components.DestroyFigure();
                    Fallen.Remove(Affected->id.value);
                    for (auto& Proxies : FallenProxies)
                        Proxies.Remove(Affected->id.value);
                    FallenArchive.Remove(Affected->id.value);
                    WallFalls.Remove(Affected->id.value);
                }
                if (Cast != Simulation.magic_casts.end())
                {
                    const bool bTornado = Cast->spell == battle::SpellKind::BookAirTornado;
                    const bool bDemon = Cast->spell == battle::SpellKind::BookGraveWingedDemon;
                    const bool bDemonContact = bDemon && Event.reason != "spell cancelled";
                    const FVector At = bDemon && Event.aim_point ? WorldLocation(*Event.aim_point, Origin) : Affected && !bTornado
                        ? WorldLocation(Affected->pose.position, Origin) : SpellCenter(*Cast, Origin);
                    const auto* Card = battle::FindBookSpell(Cast->spell);
                    if (!Card || !Card->circle_only)
                    {
                        const bool bFire = Cast->spell == battle::SpellKind::BookFirePillar ||
                            Cast->spell == battle::SpellKind::BookFireWall || Cast->spell == battle::SpellKind::FireBolt ||
                            Cast->spell == battle::SpellKind::FireRing;
                        const auto Cue = !Event.hit ? ERegimentSound::SpellResisted : bTornado ? ERegimentSound::SpellTornado
                            : bFire ? ERegimentSound::SpellFire : ERegimentSound::SpellRelease;
                        Audio.Play(World, Cue, At + FVector(0, 0, 85), Event.source.value,
                            Simulation.tick, Event.source == Simulation.controlled);
                        if (bTornado && Event.hit)
                            Audio.Play(World, ERegimentSound::MagicSwirl, At + FVector(0, 0, 85),
                                Event.source.value, Simulation.tick);
                    }
                    FVector From = Caster ? CasterSource(*Caster, Cast->spell, RegimentMagicEffects::WindupPhase(0.), Origin) : At;
                    if (bDemonContact)
                        From = WorldLocation(Cast->location, Origin);
                    if (const auto* Release = EmberReleases.Find(Event.source.value); Release && Release->Key == Event.due_tick)
                        From = Release->Value;
                    const auto* CorpseBeforeStep = CorpsesBeforeStep.Find(Event.source.value);
                    if (Cast->spell == battle::SpellKind::GraveRaise && CorpseBeforeStep)
                        From = WorldLocation(*CorpseBeforeStep, Origin);
                    if ((Cast->spell != battle::SpellKind::GraveRaise || CorpseBeforeStep) &&
                        (Cast->spell != battle::SpellKind::FireBolt || Affected))
                    {
                        FVector WallExtent = FVector::ZeroVector;
                        if (Cast->siege_segment && std::ranges::any_of(Simulation.events, [&](const auto& Breach)
                        {
                            return Breach.kind == battle::EventKind::SiegeBreached && Breach.source == Event.source &&
                                Breach.siege_segment == Cast->siege_segment;
                        }))
                        {
                            const auto& Box = Simulation.scenario.siege_segments[Cast->siege_segment - 1].bounds;
                            WallExtent = FVector((Box.max_x - Box.min_x) * 50., (Box.max_y - Box.min_y) * 50.,
                                Simulation.scenario.fortress->walk_height * 50.);
                        }
                        const battle::Tick Start = bDemonContact ? Event.due_tick : Simulation.tick;
                        MagicPulses.Add({From, At, Start, Cast->spell, Event.hit,
                            bRaised ? Event.target : battle::UnitId{}, WallExtent, Event.source,
                            bDemonContact || (!bDemon && bool(Event.due_tick))});
                    }

                }
            }
            if (Event.kind == battle::EventKind::SpellResolved)
                EmberReleases.Remove(Event.source.value);
            if (Event.kind == battle::EventKind::DecisionTrace && Event.reason == battle::ArtillerySupplyDestroyed)
                if (const auto* Battery = battle::FindRegiment(Simulation, Event.regiment); Battery && Battery->artillery_supply)
                {
                    FVector Impact = WorldLocation(Battery->artillery_supply->pose.position, Origin) + FVector(0, 0, 46.);
                    auto Direction = FVector::ForwardVector;
                    if (auto* Flight = Arrows.FindByPredicate([&](const FArrowFlight& Shot) { return Shot.Launch == Event.cause; }))
                    {
                        Flight->End = Impact;
                        Direction = Flight->GroundDirection;
                    }
                    Smoke.ObserveGroundStrike(Simulation, Origin, CameraLocation, Impact, Direction, Simulation.tick + 1);
                }
            if (Event.kind == battle::EventKind::Miss && Event.projectile && Event.cause)
                if (const auto* Source = battle::FindUnit(Simulation, Event.source);
                    Source && Source->platform == battle::BattlePlatform::FieldGun)
                    if (auto* Flight = Arrows.FindByPredicate([&](const FArrowFlight& Shot)
                        { return Shot.Launch == Event.cause; }))
                    {
                        // A shot can miss after launch. Resolve the last flight pose at the ground.
                        Flight->End.Z = TerrainZAt(Flight->End, Origin) + 12.f;
                        // The projectile presentation trails the simulation by up to one tick.
                        const uint64 Arrival = FMath::Max(Simulation.tick, Flight->EndTick) + 1;
                        Smoke.ObserveGroundStrike(Simulation, Origin, CameraLocation,
                            Flight->End, Flight->GroundDirection, Arrival);
                    }
            if (Simulation.scenario.rules.regiment_tactics && Event.kind == battle::EventKind::Hit &&
                Event.amount > 0.f && Event.regiment)
                if (const auto* Source = battle::FindUnit(Simulation, Event.source))
                {
                    if (!Event.projectile && Source->regiment)
                    {
                        auto& Latest = IncomingStrikes.FindOrAdd(Event.regiment.value);
                        if (!Latest.Contact.Opponent || Latest.Contact.Tick != Event.tick || Latest.Aspect <= Event.aspect)
                            Latest = {{Source->regiment, Event.tick}, Event.aspect};
                    }
                    else if (Event.projectile)
                    {
                        const auto* Target = battle::FindUnit(Simulation, Event.target);
                        if (Target && battle::UnitTeam(Simulation, *Source) == battle::UnitTeam(Simulation, *Target))
                            ++FriendlyHits.FindOrAdd(Event.regiment.value);
                    }
                }
            if (Event.aim_point && (Event.kind == battle::EventKind::StandardDropped ||
                Event.kind == battle::EventKind::StandardCaptured || Event.kind == battle::EventKind::StandardRecovered))
            {
                const auto* Carrier = battle::FindUnit(Simulation, Event.source);
                if (IsCrisisRegimentVisible(Event.regiment) && (!Carrier || IsCrisisRegimentVisible(Carrier->regiment)))
                    Notices.ObserveStandard(Simulation, Event, WorldLocation(*Event.aim_point, Origin));
            }
            if (Event.kind == battle::EventKind::OfficerSucceeded || Event.kind == battle::EventKind::CommandVacant ||
                (Event.kind == battle::EventKind::Died && OfficerUnits.Contains(Event.target.value)))
                if (const auto* FallenUnit = battle::FindUnit(Simulation, Event.target))
                    Notices.ObserveStaff(Simulation, Event, *FallenUnit, WorldLocation(FallenUnit->pose.position, Origin));
            if ((Event.kind == battle::EventKind::CavalryImpact ||
                 Event.kind == battle::EventKind::DirectionalMeleeShock) && Event.amount > 0.f)
                if (const auto* Target = battle::FindUnit(Simulation, Event.target))
                    Notices.ObserveHit(Simulation, Event, *Target, WorldLocation(Target->pose.position, Origin));
            const bool bParried = Event.kind == battle::EventKind::Parried;
            const bool bShoved = Event.kind == battle::EventKind::PersonalCombat &&
                Event.personal_result == battle::PersonalCombatResult::Shove;
            const bool bStaggered = Event.kind == battle::EventKind::PersonalCombat &&
                Event.personal_result == battle::PersonalCombatResult::Stagger;
            if (bParried || bShoved || bStaggered || (Event.kind == battle::EventKind::Hit && Event.amount > 0.f) ||
                Event.kind == battle::EventKind::Died)
            {
                auto* View = Units.Find(Event.target.value);
                const auto* Target = battle::FindUnit(Simulation, Event.target);
                if (!Target)
                    continue;
                FVector GroundLocation = WorldLocation(Target->pose.position, Origin);
                const bool bGroundWreck = Target->platform == battle::BattlePlatform::ScythedChariot;
                if ((Target->time_skiff || bGroundWreck) && Event.kind == battle::EventKind::Died)
                    GroundLocation.Z = TerrainZAt(GroundLocation, Origin);
                const bool bElevated = !Target->time_skiff && !bGroundWreck &&
                    Simulation.scenario.fortress && Target->pose.position.z > .15f;
                const FVector GroundNormal = Event.kind != battle::EventKind::Died || bElevated
                    ? FVector::UpVector : FallenGroundNormal(GroundLocation, Origin);
                const auto* Source = battle::FindUnit(Simulation, Event.source);
                FVector Away = Source ? (GroundLocation - WorldLocation(Source->pose.position, Origin)).GetSafeNormal2D()
                                      : FVector::ZeroVector;
                if (Source && Source->platform == battle::BattlePlatform::FieldGun && Event.cause)
                    if (const auto* Shot = Arrows.FindByPredicate([&](const FArrowFlight& Flight)
                        { return Flight.Launch == Event.cause; }))
                        Away = Shot->GroundDirection;
                if (Away.IsNearlyZero())
                    Away = -FRotator(0, View ? View->Facing : FMath::RadiansToDegrees(double(Target->pose.yaw)), 0).Vector();
                const FVector Axis = FVector::CrossProduct(FVector::UpVector, Away);
                if (Event.kind == battle::EventKind::Died)
                {
                    if (View)
                    {
                        View->DragonHit.Reset();
                        View->Hit.Reset();
                    }
                    const FDeathVisual Death{Event.tick, Axis, GroundLocation, GroundNormal, bElevated};
                    ArchiveFallen(*Target, Death, bTrainingInfantry);
                    if (View)
                        View->Death = Death;
                }
                else if (View)
                {
                    if (bStaggered)
                        View->Hit = FHitVisual{Event.tick, Axis, uint8(FMath::Clamp(Event.amount, 1.f, 8.f))};
                    else if (!View->Hit || !View->Hit->StaggerTicks || Event.tick >= View->Hit->Tick + View->Hit->StaggerTicks)
                        View->Hit = FHitVisual{Event.tick, Axis};
                    if (!bParried && !bShoved && !bStaggered && Target->alive)
                        if (const auto Creature = FantasyCreature(*Target);
                            Creature && *Creature != ERegimentFantasyCreature::OrcSiegeLizard)
                        {
                            // Start each impact from the current recoil. A volley can redirect the pose,
                            // while its strength stays bounded by one hit.
                            const FVector Start = View->DragonHit ? View->DragonHit->At(Event.tick) : FVector::ZeroVector;
                            const double Strength = FMath::Lerp(.6, 1., FMath::Clamp(double(Event.amount) / 10., 0., 1.));
                            View->DragonHit = FDragonHitVisual{Event.tick, Start, Away.GetSafeNormal2D() * Strength};
                            LastDragonHitTick = Event.tick;
                        }
                }
                if (!View)
                    continue;
                if (!bParried && !bShoved && !bStaggered && MeleeSmoke && Source && !Source->archer)
                {
                    if (Event.kind == battle::EventKind::Died)
                    {
                        ++MeleeSmoke->Deaths;
                        if (MeleeSmoke->DeathId == 0)
                        {
                            MeleeSmoke->DeathId = Event.target.value;
                            MeleeSmoke->DeadEntity = View->Entity;
                            MeleeSmoke->DeadModel = View->Figure;
                            MeleeSmoke->DeathLocation = GroundLocation;
                        }
                    }
                    else
                    {
                        ++MeleeSmoke->Hits;
                        if (Target->alive)
                            MeleeSmoke->ReactionId = Event.target.value;
                    }
                }
                continue;
            }
            if (Event.kind != battle::EventKind::AttackLaunched)
                continue;
            Feedback.ObserveAttack(Event);
            if (MeleeSmoke && !Event.projectile)
            {
                auto& Check = MeleeSmoke.GetValue();
                if (!Check.FirstMeleeTick)
                    Check.FirstMeleeTick = Event.tick;
                if (Event.tick == Check.FirstMeleeTick.GetValue())
                {
                    // Orange's front edge on the negative Y side should reach blue first.
                    const auto* Source = battle::FindUnit(Simulation, Event.source);
                    Check.bFirstMeleeOnFlank &= Source && Source->pose.position.y < -1.f;
                }
            }
            const auto* Target = battle::FindUnit(Simulation, Event.target);
            if (!Target && !Event.aim_point)
                continue;
            if (bCampaign && !Event.projectile && Target && Target->regiment)
                if (const auto* Source = battle::FindUnit(Simulation, Event.source); Source && Source->regiment)
                {
                    RecentMelee.Add(Source->regiment.value, {Target->regiment, Event.tick});
                    RecentMelee.Add(Target->regiment.value, {Source->regiment, Event.tick});
                }
            const FVector TargetPos = Event.aim_point
                ? WorldLocation(*Event.aim_point, Origin) : VisualUnitLocation(*Target, Origin);
            const bool bMeleeImpact = !Event.projectile &&
                !Event.reason.starts_with("cavalry impact") && Event.due_tick > Event.tick;
            // Secondary blows share the primary launch pose and keep their own damage feedback.
            if (!Event.reason.starts_with(battle::ControlledOffHandStrikeReason) &&
                !Event.reason.starts_with(battle::ControlledDragonSweepReason))
                Attacks.Add(Event.source.value, { Event.tick, Event.target, TargetPos, Event.projectile,
                    bMeleeImpact ? Event.due_tick : 0, OfficerStrikeVariant(Event),
                    Event.projectile ? Event.due_tick : 0, Event.personal_result });
            if (Event.projectile)
            {
                const auto* Source = battle::FindUnit(Simulation, Event.source);
                if (Source && Source->platform == battle::BattlePlatform::FieldGun)
                    if (const auto* Controller = World.GetFirstPlayerController(); Controller && Controller->PlayerCameraManager)
                    {
                        if (!ArtilleryKick.IsValid())
                            ArtilleryKick = Cast<URegimentArtilleryCameraKick>(
                                Controller->PlayerCameraManager->AddNewCameraModifier(URegimentArtilleryCameraKick::StaticClass()));
                        if (auto* Kick = ArtilleryKick.Get())
                        {
                            Kick->SetSpellTargeting(bSpellTargeting);
                            Kick->KickFrom(WorldLocation(Source->pose.position, Origin));
                        }
                    }
                if (Source && !battle::UsesGunpowder(Source->ranged_weapon) &&
                    Event.reason != battle::FieldGunCanisterReason)
                {
                    const FVector SourcePos = VisualUnitLocation(*Source, Origin);
                    const FVector Aim = (TargetPos - SourcePos).GetSafeNormal2D();
                    const auto* View = Units.Find(Event.source.value);
                    FVector Start = SourcePos + FVector(0, 0, 116);
                    double ForwardOffset = 55.0;
                    const auto Throw = Source->archer ? LooseThrowFor(Source->ranged_weapon) : ERegimentLooseThrow::None;
                    const bool bSling = Throw == ERegimentLooseThrow::Sling;
                    if (Throw != ERegimentLooseThrow::None)
                    {
                        const FVector Right = FVector::CrossProduct(FVector::UpVector, Aim);
                        Start = SourcePos + FVector(0, 0, 151) + Right * (bSling ? 48.0 : 30.0);
                        ForwardOffset = bSling ? 65.0 : 119.0;
                    }
                    const auto Creature = FantasyCreature(*Source);
                    const bool bLizard = Creature && *Creature == ERegimentFantasyCreature::OrcSiegeLizard;
                    if (Creature)
                    {
                        auto Motion = CreatureMotionAt(*Source, *Creature, View, Attacks.Find(Event.source.value), GetDisplayTick());
                        Motion.ShotAge = 0.;
                        // Events are consumed before presentation updates the gait from this step's pose.
                        if (Motion.SpellWindup == 0.)
                            Motion.Walk = View && View->LastMassPose.position != Source->pose.position ? 1. - Motion.Flight : 0.;
                        const double Yaw = View ? FMath::DegreesToRadians(View->Facing) : Source->pose.yaw;
                        Start = SourcePos + FQuat(FVector::UpVector, Yaw)
                            .RotateVector(RegimentCreatureLaunchAt(*Creature, Motion));
                        ForwardOffset = 0.0;
                    }
                    else if (IsAncientArtillery(Source->platform))
                    {
                        const FQuat Facing = Simulation.siege_segments.empty()
                            ? FQuat(FVector::UpVector, Source->pose.yaw)
                            : AncientArtilleryFacing(SourcePos, TargetPos, Source->pose.yaw);
                        Start = SourcePos + Facing.RotateVector(RegimentAncientLaunchSocket(Source->platform));
                        ForwardOffset = 0.0;
                    }
                    else if (Source->platform == battle::BattlePlatform::FieldGun)
                    {
                        Start = FieldGunFlightLine(SourcePos, Source->pose.yaw, TargetPos).Muzzle;
                        ForwardOffset = 0.0;
                    }
                    else if (View && View->Figure.IsValid() && Rigs[Archer] && Rigs[Archer]->IsValid())
                    {
                        const FQuat Rotation(FVector::UpVector,
                            FMath::Atan2(Aim.Y, Aim.X) - Rigs[Archer]->GetMeshForwardYaw());
                        const FVector& Grip = Throw == ERegimentLooseThrow::Javelin ? ReleasedJavelinGrip
                            : bSling ? ReleasedSlingGrip : ReleasedBowGrip;
                        Start = SourcePos + FVector(0, 0, View->FeetOffset) +
                            Rotation.RotateVector(Grip * View->MeshScale);
                        if (Throw != ERegimentLooseThrow::None)
                            ForwardOffset = bSling ? 22.0 : 82.0;
                    }
                    FVector End = Source->platform == battle::BattlePlatform::FieldGun
                        ? FieldGunFlightLine(SourcePos, Source->pose.yaw, TargetPos).Aim
                        : TargetPos + FVector(0, 0, 102);
                    if (Event.reason == battle::SiegeMantletImpactReason)
                        End = TargetPos;
                    else if (Event.aim_point && !Target)
                        End = TargetPos + FVector(0, 0, 12);
                    else if (!Event.hit)
                    {
                        const FVector Across = FVector::CrossProduct(FVector::UpVector, Aim);
                        End = TargetPos + Aim * 70.0 + Across * (Event.id.value % 2 ? -55.0 : 55.0) + FVector(0, 0, 12);
                        if (GetHill())
                            End.Z += TerrainZAt(End, Origin) - TargetPos.Z;
                    }
                    if (Creature && *Creature != ERegimentFantasyCreature::OrcSiegeLizard)
                    {
                        const auto Species = *Creature == ERegimentFantasyCreature::FireDragon
                            ? EDragonBreath::Fire : EDragonBreath::Ice;
                        DragonBreaths.Add({ Source->id, Species, Start, End, Event.tick, Event.due_tick });
                        continue;
                    }
                    Start += Aim * ForwardOffset;
                    double ClearanceApex = 0.0;
                    if (GetHill())
                        for (double Alpha : {.125, .25, .375, .5, .625, .75, .875})
                        {
                            const FVector Sample = FMath::Lerp(Start, End, Alpha);
                            const double Required = (TerrainZAt(Sample, Origin) + 30.0 - Sample.Z) / (4.0 * Alpha * (1.0 - Alpha));
                            ClearanceApex = FMath::Max(ClearanceApex, Required);
                        }
                    const auto* Faction = FigureFaction(*Source, battle::UnitTeam(Simulation, *Source));
                    const bool bOrcArrow = EraId == TEXT("magical_medieval") && Faction && Faction->Id == TEXT("orcs") &&
                        Source->platform == battle::BattlePlatform::None && Source->ranged_weapon == battle::RangedWeapon::Bow;
                    Arrows.Add({ Start, End, Event.tick + (bLizard ? 1 : 0),
                        FMath::Max(Event.due_tick, Event.tick + 2), Event.high_arc, ClearanceApex, Source->platform,
                        Source->ranged_weapon, Event.id, Aim, bOrcArrow ? RegimentOrcArrowLengthScale : 1.,
                        FlamingBowLaunchers.Contains(Source->id.value) });
                }
            }
        }
    }

    ERegimentSound OfficerFootstep(const battle::UnitState& Unit, bool bRunning) const
    {
        using battle::TerrainFeature;
        const auto& At = Unit.pose.position;
        bool bMud = false;
        for (const auto& Area : Simulation.scenario.obstacles)
        {
            if (At.x < Area.min_x || At.x > Area.max_x || At.y < Area.min_y || At.y > Area.max_y)
                continue;
            // Bridge decking and roads take precedence over the underlying river or marsh.
            if (Area.feature == TerrainFeature::Bridge || Area.feature == TerrainFeature::Road)
                return bRunning ? ERegimentSound::GravelRun : ERegimentSound::GravelWalk;
            bMud |= Area.feature == TerrainFeature::Marsh || Area.feature == TerrainFeature::Ford ||
                Area.feature == TerrainFeature::River;
        }
        if (bMud)
            return bRunning ? ERegimentSound::MudRun : ERegimentSound::MudWalk;
        return bRunning ? ERegimentSound::GrassRun : ERegimentSound::GrassWalk;
    }

    void PlayRearMarchSignal(UWorld& World, const FVector& Origin, const battle::UnitState* Officer,
        battle::RegimentId ReadyBeforeStep)
    {
        const auto Follower = Officer && Officer->alive
            ? std::ranges::find(Simulation.regiments, Officer->id, &battle::RegimentState::following_officer)
            : Simulation.regiments.end();
        if (Follower == Simulation.regiments.end() || Follower->follow_position != battle::RegimentFollowPosition::RearRank)
        {
            RearMarchCue = {};
            return;
        }
        const auto At = Follower->pose.position;
        const auto Forward = battle::Forward(Follower->pose.yaw);
        if (!RearMarchCue.Observe(Follower->id.value, {At.x, At.y}, {Forward.x, Forward.y},
                Officer->rear_rank_march, ReadyBeforeStep == Follower->id && battle::IsRearRankMarching(Simulation, *Follower)))
            return;
        const auto Signal = battle::AssessLocalSignal(Simulation, Officer->id, Follower->id);
        const auto* Musician = battle::FindUnit(Simulation, Signal.musician);
        ERegimentSound Cue = ERegimentSound::RegimentSignal;
        if (Musician)
        {
            if (bAncient)
                if (auto* View = Units.Find(Musician->id.value))
                    View->InstrumentCueTick = Simulation.tick;
            Cue = RegimentMusicians::Signal(MusicianInstrument(*Musician, battle::UnitTeam(Simulation, *Musician)));
        }
        if (!Audio.CanPlay(World))
            return;
        Audio.Play(World, Cue, WorldLocation((Musician ? Musician : Officer)->pose.position, Origin),
            (uint64(1) << 62) | Officer->id.value, Simulation.tick, /*bPersonal=*/true, /*bUseCooldown=*/false);
    }

    bool IsOrcVoice(const battle::UnitState& Unit) const
    {
        const auto* Faction = FigureFaction(Unit, battle::UnitTeam(Simulation, Unit));
        return Faction && Faction->Id == TEXT("orcs");
    }

    ERegimentSound ChargeVoice(const battle::UnitState& Unit) const
    {
        if (battle::EffectiveMonsterKind(Unit) != battle::MonsterKind::None)
            return ERegimentSound::MonsterGrowl;
        const auto* Faction = FigureFaction(Unit, battle::UnitTeam(Simulation, Unit));
        if (Faction && Faction->Id == TEXT("orcs"))
            return ERegimentSound::OrcShout;
        return EraId != TEXT("magical_medieval") || (Faction && Faction->Id == TEXT("humans"))
            ? ERegimentSound::HumanShout : ERegimentSound::ChargeShout;
    }

    const battle::UnitState* LivingMusician(const battle::RegimentState& Regiment) const
    {
        for (const auto Id : Regiment.units)
            if (CommandFigure(Id) == ECommandFigure::Musician)
                if (const auto* Player = battle::FindUnit(Simulation, Id); Player && Player->alive)
                    return Player;
        return nullptr;
    }

    void PlayMovementSounds(UWorld& World, const FVector& Origin)
    {
        const auto* Unit = battle::FindUnit(Simulation, Simulation.controlled);
        if (Unit && Unit->alive && Unit->platform == battle::BattlePlatform::None)
        {
            const FVector At = WorldLocation(Unit->pose.position, Origin);
            const bool bAirborne = Unit->jump_started_tick != 0;
            if (AudioOfficer != Unit->id.value)
            {
                AudioOfficer = Unit->id.value;
                OfficerStepDistance = 0.0;
                OfficerStepCount = 0;
                PreviousOfficerAudioMotion = {At, bAirborne};
            }
            const double Travel = FVector::Dist2D(At, PreviousOfficerAudioMotion.Position);
            const bool bLanded = !bAirborne && PreviousOfficerAudioMotion.bAirborne;
            const bool bRunning = battle::Length(Unit->desired_velocity) > Unit->speed * .75f;
            const bool bMounted = Unit->troop == battle::UnitTroop::Mounted;
            const double Stride = bMounted ? (bRunning ? 125.0 : 78.0) : (bRunning ? 91.0 : 63.0);
            PreviousOfficerAudioMotion = {At, bAirborne};
            if (bAirborne || Travel > 450.0 || (Travel < 1.0 && !bLanded))
                OfficerStepDistance = 0.0;
            else
            {
                OfficerStepDistance += Travel;
                if (bLanded || OfficerStepDistance >= Stride)
                {
                    OfficerStepDistance = bLanded ? 0.0 : FMath::Fmod(OfficerStepDistance, Stride);
                    const ERegimentSound Cue = bMounted
                        ? (bRunning ? ERegimentSound::HorseGallop : ERegimentSound::HorseWalk)
                        : OfficerFootstep(*Unit, bRunning);
                    const uint64 Source = (uint64(1) << 63) | Unit->id.value;
                    Audio.Play(World, Cue, At, Source, Simulation.tick, true);
                    if (bLanded || ++OfficerStepCount % 4 == 0)
                        Audio.Play(World, ERegimentSound::Gear, At, Source, Simulation.tick, true);
                }
            }
        }
        else
            AudioOfficer = 0;
    }

    void UpdateMarchSoundsAndPoses(UWorld& World, const FVector& Origin, bool bAudible)
    {
        // Sample formations at 4 Hz. No per-soldier scans or audio components for individual troops.
        if (Simulation.tick % 5 != 0)
            return;
        for (const auto& Regiment : Simulation.regiments)
        {
            if (Regiment.units.empty())
                continue;
            const FVector At = WorldLocation(Regiment.pose.position, Origin);
            const auto* Previous = PreviousFormationAudioPositions.Find(Regiment.id.value);
            const double Travel = Previous ? FVector::Dist2D(*Previous, At) : 0.0;
            PreviousFormationAudioPositions.Add(Regiment.id.value, At);
            if (Travel < 11.0 || Travel > 600.0 || Regiment.melee_engaged || battle::IsDeploying(Simulation, Regiment))
                continue;
            const bool bMounted = MountedAudioRegiments.Contains(Regiment.id.value);
            const bool bCharging = Regiment.cavalry_phase == battle::CavalryPhase::Approach &&
                Regiment.charge_runup_m > .30f;
            const ERegimentSound Cue = !bMounted ? ERegimentSound::March
                : (bCharging || Travel > 100.0 ? ERegimentSound::HorseGallop : ERegimentSound::HorseWalk);
            if (bAudible)
                Audio.Play(World, Cue, At, Regiment.id.value, Simulation.tick);
            // Stagger the 5.5-second phrases across marching formations.
            if (Simulation.tick % 110 != (Regiment.id.value % 22) * 5)
                continue;
            if (const auto* Musician = LivingMusician(Regiment))
            {
                if (bAncient)
                    Units.FindOrAdd(Musician->id.value).InstrumentCueTick = Simulation.tick;
                if (bAudible)
                    Audio.PlayMarchInstrument(World, RegimentMusicians::Signal(MusicianInstrument(*Musician, Regiment.team)),
                        WorldLocation(Musician->pose.position, Origin) + FVector(0, 0, 120), Regiment.id.value, Simulation.tick);
            }
        }
    }

    void UpdateAcoustics(UWorld& World, const FVector& Origin, battle::MarchTerrain Terrain, battle::MarchField Field)
    {
        const double Now = FPlatformTime::Seconds();
        if (Now < NextAmbientUpdate || !Audio.CanPlay(World))
            return;
        NextAmbientUpdate = Now + .12;
        FVector Listener;
        FRotator Rotation;
        World.GetFirstPlayerController()->GetPlayerViewPoint(Listener, Rotation);

        const FVector LocalListener = (Listener - Origin) / CentimetersPerMeter;
        FVector Nearest = FVector::ZeroVector;
        double BestDistance = FMath::Square(34.0);
        bool bNearWater = false;
        const auto TryWater = [&](double X, double Y)
        {
            const FVector At(X, Y, 0.0);
            const double Distance = FVector::DistSquared(LocalListener, At);
            if (Distance < BestDistance)
            {
                BestDistance = Distance;
                Nearest = At;
                bNearWater = true;
            }
        };
        if (battle::MarchHasWaterCrossings(Terrain))
            TryWater(0.0, FMath::Clamp(LocalListener.Y, -double(Field.HalfHeight()), double(Field.HalfHeight())));
        if (Terrain == battle::MarchTerrain::Cannae)
            TryWater(FMath::Clamp(LocalListener.X, -double(Field.HalfWidth()), double(Field.HalfWidth())), -Field.HalfHeight() - 4.0);
        for (const auto& Area : Simulation.scenario.obstacles)
            if (Area.feature == battle::TerrainFeature::River)
                TryWater(FMath::Clamp(LocalListener.X, double(Area.min_x), double(Area.max_x)),
                    FMath::Clamp(LocalListener.Y, double(Area.min_y), double(Area.max_y)));
        TOptional<FVector> Water;
        if (bNearWater)
            Water = WorldLocation({float(Nearest.X), float(Nearest.Y), 0.f}, Origin);
        const bool bRunning = Simulation.outcome == battle::BattleOutcome::Running;
        const auto HeardRecently = [this, bRunning](const TOptional<battle::Tick>& Played, battle::Tick Window)
        {
            return bRunning && Played && Simulation.tick >= *Played && Simulation.tick - *Played <= Window;
        };
        TOptional<FVector> Melee;
        if (HeardRecently(LastMeleeAudioTick, 140))
        {
            double Closest = TNumericLimits<double>::Max();
            for (const auto& Regiment : Simulation.regiments)
            {
                if (!Regiment.melee_engaged || Regiment.units.empty())
                    continue;
                const auto Location = WorldLocation(Regiment.pose.position, Origin);
                const double Distance = FVector::DistSquared(Listener, Location);
                if (Distance < Closest)
                {
                    Melee = Location;
                    Closest = Distance;
                }
            }
        }
        Audio.UpdateAmbience(World, Water, Melee, HeardRecently(LastGunpowderAudioTick, 160));
    }

    void PlayBattleSounds(UWorld& World, const FVector& Origin, battle::RegimentId ReadyBeforeStep,
        battle::RegimentId PracticeTargets)
    {
        const bool bAudible = Audio.CanPlay(World);
        if (bAncient || bAudible)
            PlayRearMarchSignal(World, Origin, battle::FindUnit(Simulation, Simulation.controlled), ReadyBeforeStep);
        if (!bAudible)
        {
            if (bAncient)
                UpdateMarchSoundsAndPoses(World, Origin, false);
            return;
        }
        if (HeroResponse.Start && Simulation.tick == HeroResponse.Start && HeroResponse.Speaker)
            if (const auto* Witness = battle::FindUnit(Simulation, HeroResponse.Speaker))
                Audio.PlayHeroResponse(World, ChargeVoice(*Witness),
                    WorldLocation(Witness->pose.position, Origin) + FVector(0., 0., 146.), Witness->id.value, Simulation.tick);
        if (HeroResponse.MusicianSignalAt(Simulation.tick))
            if (const auto* Player = battle::FindUnit(Simulation, HeroResponse.Musician); Player && HeroResponse.IsLocal(*Player))
                Audio.Play(World, RegimentMusicians::Signal(MusicianInstrument(*Player, battle::UnitTeam(Simulation, *Player))),
                    WorldLocation(Player->pose.position, Origin) + FVector(0., 0., 120.), Player->id.value, Simulation.tick, false, false);
        if (bAncient)
            PhalanxAudioContacts.Refresh(Simulation);
        using battle::EventKind;
        for (const auto& Event : Simulation.events)
        {
            const battle::UnitState* Unit = nullptr;
            const battle::RegimentState* Regiment = nullptr;
            bool bPersonal = Simulation.controlled &&
                (Event.source == Simulation.controlled || Event.target == Simulation.controlled);
            if (const auto SiegeImpact = RegimentSiegeImpactSound(Simulation, Event); SiegeImpact.IsSet())
            {
                const uint64 Structure = Event.siege_tower ? (uint64(1) << 32) | Event.siege_tower : Event.siege_segment;
                Audio.Play(World, SiegeImpact.GetValue(), WorldLocation(*Event.aim_point, Origin),
                    Structure, Event.tick, bPersonal);
                continue;
            }

            ERegimentSound Sound;
            switch (Event.kind)
            {
            case EventKind::Died:
                if (const auto* Victim = RegimentCasualtyVoiceTarget(Simulation, Event, PracticeTargets))
                    Audio.Play(World, battle::EffectiveMonsterKind(*Victim) != battle::MonsterKind::None
                        ? ERegimentSound::MonsterGrowl : IsOrcVoice(*Victim) ? ERegimentSound::OrcDeath
                        : ERegimentSound::CasualtyVoice, WorldLocation(Victim->pose.position, Origin) +
                        FVector(0, 0, Victim->troop == battle::UnitTroop::Mounted ? 205.0 : 125.0),
                        Victim->regiment ? Victim->regiment.value : (uint64(1) << 63) | Victim->id.value, Event.tick);
                continue;
            case EventKind::AttackLaunched:
                if (!Event.projectile && EraId != TEXT("magical_medieval"))
                    continue;
                Unit = battle::FindUnit(Simulation, Event.source);
                if (!Unit)
                    continue;
                if (battle::EffectiveMonsterKind(*Unit) != battle::MonsterKind::None)
                    Audio.Play(World, ERegimentSound::MonsterGrowl,
                        WorldLocation(Unit->pose.position, Origin) + FVector(0, 0, 180),
                        Unit->regiment ? Unit->regiment.value : (uint64(1) << 63) | Unit->id.value, Event.tick);
                if (!Event.projectile)
                    continue;
                switch (Unit->platform)
                {
                case battle::BattlePlatform::FieldGun:
                    Sound = ERegimentSound::Cannon;
                    if (const auto* Officer = battle::FindUnit(Simulation, Simulation.controlled))
                        bPersonal |= Officer->regiment == Unit->regiment &&
                            battle::CanCommandRegiment(Simulation, Officer->id, Unit->regiment);
                    break;
                case battle::BattlePlatform::Catapult: Sound = ERegimentSound::Catapult; break;
                case battle::BattlePlatform::Ballista: Sound = ERegimentSound::Ballista; break;
                default:
                    if (Unit->ranged_weapon == battle::RangedWeapon::Arcane)
                        continue;
                    Sound = battle::UsesGunpowder(Unit->ranged_weapon) ? ERegimentSound::Musket : ERegimentSound::Bow;
                    break;
                }
                if (Sound == ERegimentSound::Cannon || Sound == ERegimentSound::Musket)
                {
                    LastGunpowderAudioTick = Event.tick;
                    if (EraId == TEXT("napoleonic"))
                    {
                        const bool bRifle = Unit->regiment && Unit->regiment.value <= MissionRosterCapacity &&
                            BakerRifles[Unit->regiment.value - 1];
                        Sound = RegimentNapoleonicShot(*Unit, bRifle);
                    }
                }
                break;
            case EventKind::Hit:
            {
                // Charge impacts already have a separate event at this contact.
                if (Event.reason.starts_with("cavalry impact") || (Event.amount <= 0.f && (!bPersonal || Event.projectile)))
                    continue;
                Unit = battle::FindUnit(Simulation, Event.target);
                const auto* Attacker = battle::FindUnit(Simulation, Event.source);
                if (Event.projectile)
                {
                    if (!Attacker || Attacker->platform != battle::BattlePlatform::None ||
                        (!Attacker->archer && Attacker->ranged_weapon != battle::RangedWeapon::Bow &&
                            Attacker->ranged_weapon != battle::RangedWeapon::Crossbow) ||
                        battle::UsesGunpowder(Attacker->ranged_weapon) || Attacker->ranged_weapon == battle::RangedWeapon::Arcane)
                        continue;
                    Sound = ERegimentSound::ArrowImpact;
                }
                else
                {
                    LastMeleeAudioTick = Event.tick;
                    if (bAncient && Attacker && Unit && PhalanxAudioContacts.ObserveHit(Simulation, Event, *Attacker, *Unit,
                        HistoricalFigures[int32(Attacker - Simulation.units.data())],
                        HistoricalFigures[int32(Unit - Simulation.units.data())]))
                    {
                        const auto Center = (Attacker->pose.position + Unit->pose.position) * .5f;
                        const FVector Clash = WorldLocation(Center, Origin) + FVector(0., 0., 90.);
                        Audio.Play(World, ERegimentSound::PhalanxRoll, Clash, Attacker->regiment.value, Event.tick);
                        Audio.Play(World, ERegimentSound::PhalanxImpact, Clash, Attacker->regiment.value, Event.tick);
                        continue;
                    }
                    Sound = Attacker && battle::IsElephant(Attacker->platform) ? ERegimentSound::ElephantImpact
                        : bPersonal ? (Event.amount > 0.f ? ERegimentSound::OfficerHit : ERegimentSound::OfficerParry)
                                    : ERegimentSound::Steel;
                }
                break;
            }
            case EventKind::Parried:
                Unit = battle::FindUnit(Simulation, Event.source);
                LastMeleeAudioTick = Event.tick;
                Sound = bPersonal ? ERegimentSound::OfficerParry : ERegimentSound::Steel;
                break;
            case EventKind::PersonalCombat:
                Unit = battle::FindUnit(Simulation, Event.source);
                if (!Unit)
                    continue;
                if (Event.personal_result == battle::PersonalCombatResult::BattleCry)
                    Sound = ChargeVoice(*Unit);
                else if (Event.personal_result == battle::PersonalCombatResult::Shove)
                    Sound = ERegimentSound::OfficerHit;
                else
                    continue;
                break;
            case EventKind::CavalryImpact:
                Unit = battle::FindUnit(Simulation, Event.source);
                Regiment = battle::FindRegiment(Simulation, Event.regiment);
                LastMeleeAudioTick = Event.tick;
                Sound = Unit && battle::IsElephant(Unit->platform) ? ERegimentSound::ElephantImpact : ERegimentSound::Cavalry;
                if (Unit)
                {
                    const auto* Charging = battle::FindRegiment(Simulation, Unit->regiment);
                    Audio.Play(World, ChargeVoice(*Unit),
                        WorldLocation(Charging ? Charging->pose.position : Unit->pose.position, Origin),
                        Charging ? Charging->id.value : (uint64(1) << 63) | Unit->id.value, Event.tick);
                }
                break;
            case EventKind::OfficerSucceeded:
                Unit = battle::FindUnit(Simulation, Event.source);
                Regiment = battle::FindRegiment(Simulation, Event.regiment);
                Sound = Regiment && Regiment->order && Regiment->order->type == battle::OrderType::Rally
                    ? ERegimentSound::Rally : ERegimentSound::RegimentSignal;
                if (Regiment && Sound == ERegimentSound::RegimentSignal)
                    if (const auto* Player = LivingMusician(*Regiment))
                    {
                        Unit = Player;
                        Sound = RegimentMusicians::Signal(MusicianInstrument(*Unit, Regiment->team));
                    }
                break;
            case EventKind::OrderChanged:
                Regiment = battle::FindRegiment(Simulation, Event.regiment);
                if (!Regiment)
                    continue;
                if (Event.reason.starts_with("rallied:"))
                    Sound = ERegimentSound::Rally;
                else if (Event.reason.starts_with("panic:"))
                    Sound = ERegimentSound::Retreat;
                else if (Event.reason == "order delivered" && Event.tick > 0 && Regiment->order)
                {
                    const auto Type = Regiment->order->type;
                    bPersonal = Regiment->order->player_direct;
                    if (Type == battle::OrderType::Rally && bPersonal)
                        Sound = ERegimentSound::Rally;
                    else if (battle::IsWithdrawing(Type))
                        Sound = ERegimentSound::Retreat;
                    else if (battle::IsAttacking(Type))
                        Sound = ERegimentSound::AttackSignal;
                    else if (bPersonal)
                        Sound = ERegimentSound::RegimentSignal;
                    else
                        continue;
                }
                else
                    continue;
                break;
            default:
                continue;
            }
            if (Unit || Regiment)
            {
                const uint64 Source = bPersonal && Unit && Simulation.controlled
                    ? (uint64(1) << 63) | Simulation.controlled.value
                    : Unit && Unit->regiment ? Unit->regiment.value : Regiment ? Regiment->id.value :
                        (uint64(1) << 63) | Unit->id.value;
                Audio.Play(World, Sound, WorldLocation(Unit ? Unit->pose.position : Regiment->pose.position, Origin),
                    Source, Event.tick, bPersonal);
            }
        }
        for (const auto& Company : Simulation.regiments)
        {
            if (!Company.melee_engaged || Company.units.empty())
            {
                AudibleMeleeContacts.Remove(Company.id.value);
                continue;
            }
            if (!AudibleMeleeContacts.Contains(Company.id.value))
            {
                AudibleMeleeContacts.Add(Company.id.value);
                for (const auto Id : Company.units)
                    if (const auto* Soldier = battle::FindUnit(Simulation, Id); Soldier && Soldier->alive)
                    {
                        Audio.Play(World, ChargeVoice(*Soldier), WorldLocation(Company.pose.position, Origin),
                            Company.id.value, Simulation.tick);
                        break;
                    }
            }
        }
        for (const auto& Effect : Simulation.magic_effects)
            if (Effect.spell == battle::SpellKind::BookWolfBlizzard &&
                !RegimentAreaSpells::IsBlizzardBackfire(Effect) &&
                (!Effect.expires_tick || Simulation.tick < Effect.expires_tick) &&
                Simulation.tick % 90 == Effect.caster.value % 90)
                Audio.Play(World, ERegimentSound::MagicSwirl, WorldLocation(Effect.location, Origin) + FVector(0, 0, 90),
                    Effect.caster.value, Simulation.tick);
        PlayMovementSounds(World, Origin);
        UpdateMarchSoundsAndPoses(World, Origin, true);
    }

    void AddFallenProxy(AActor& Owner, UMaterialInterface* Material, int32 Side, int32 UnitIndex,
        const FUnitView& Former, const FVector& Origin)
    {
        using E = ERegimentFallenEquipment;
        using W = battle::RangedWeapon;
        const auto& Unit = Simulation.units[UnitIndex];
        const auto& Death = *Former.Death;
        if (Unit.platform == battle::BattlePlatform::FieldGun &&
            AddFieldGunWreck(Owner, Material, Side, Unit, Death, Former.GunCoupling, Origin))
            return;
        FRegimentFallenProxy Body{Death.GroundLocation};
        Body.UnitId = Unit.id.value;
        const FQuat Facing(FVector::UpVector, Unit.pose.yaw);
        const FVector Axis = Death.LeanAxis.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, Facing.GetAxisY());
        const auto Place = [&](const FAncientMeshBatch* Asset, const FTransform& Pose,
            const FLinearColor& Tint = FLinearColor::White)
        {
            if (!Asset || !Asset->Mesh)
                return;
            auto* Mesh = Asset->Mesh.Get();
            auto& Draw = FallenDraw.FindOrAdd(Mesh);
            if (!Draw.Mesh)
            {
                Draw.Mesh.Reset(Mesh);
                Draw.PaintSlot = Asset->PaintSlot;
                Draw.CoatSlot = Asset->CoatSlot;
            }
            Body.Pieces.Add({Mesh, Pose, Tint});
        };
        const auto GroundAt = [&](FVector Offset)
        {
            FVector Site = Body.Location + Facing.RotateVector(Offset);
            if (!Death.bElevated)
                Site.Z = TerrainZAt(Site, Origin);
            return Site;
        };
        const auto Grounded = [&](const FAncientMeshBatch* Asset, FVector At, const FQuat& Rotation, FVector Scale,
            const FLinearColor& Tint = FLinearColor::White)
        {
            if (Asset && Asset->Mesh)
                Place(Asset, RegimentGroundedFallenPose(Asset->Mesh->GetBounds().GetBox(), At, Rotation, Scale,
                    Death.GroundNormal), Tint);
        };
        if (const auto Creature = FantasyCreature(Unit))
        {
            Body.Location.Z = TerrainZAt(Body.Location, Origin);
            Grounded(FantasyCreatures.Find(*Creature), Body.Location, Facing, FVector::OneVector);
        }
        else if (Unit.platform == battle::BattlePlatform::ScythedChariot)
        {
            // The whole team rolls onto its side around the drawbar.
            const FVector Drawbar = Facing.GetAxisX();
            const double Roll = FMath::DegreesToRadians(FVector::DotProduct(Drawbar, Axis) < 0. ? -90. : 90.);
            Grounded(Platforms.Find(Unit.platform), Body.Location, FQuat(Drawbar, Roll) * Facing, FVector::OneVector);
        }
        else if (Unit.platform != battle::BattlePlatform::None)
        {
            const double Angle = battle::IsElephant(Unit.platform) ? 81.0 : 38.0;
            Grounded(Platforms.Find(Unit.platform), Body.Location, FQuat(Axis, FMath::DegreesToRadians(Angle)) * Facing,
                FVector(1.0), Unit.platform == battle::BattlePlatform::FieldGun
                    ? FLinearColor(.56f, .48f, .40f) : FLinearColor::White);
        }
        else
        {
            const auto Dress = HistoricalFigures[UnitIndex];
            const auto Command = CommandFigure(Unit.id);
            const bool bMounted = Unit.troop == battle::UnitTroop::Mounted;
            const auto* Faction = FigureFaction(Unit, Side);
            const auto Visual = Faction ? Faction->Visual : ERegimentEraVisual::Classic;
            const double EraScale = RegimentEraFigureScale(Visual);
            const FVector BodyScale(EraScale * FigureStature(Command, Dress));
            const bool bCoveredFallback = Dress == ERegimentHistoricalFigure::None &&
                RegimentHeadgearCoversFace(Dress, Visual);
            auto& BodyMesh = bCoveredFallback ? FallenCoveredFallback : FallenBodies.FindOrAdd(Dress);
            if (!BodyMesh.Mesh)
                BodyMesh.Create(Owner, BuildRegimentFallenBody(Dress, bCoveredFallback), Material, true,
                    RegimentZombieFigure(Dress) ? ERegimentAncientMaterial::ZombieSkin : ERegimentAncientMaterial::Hide);
            if (!BodyMesh.Mesh)
                return;
            const auto* Hat = Dress == ERegimentHistoricalFigure::None ? EraHeadgear.Find(Visual) : nullptr;
            const FTransform HatLocal = RegimentEraHeadgearPose(FTransform::Identity);
            FBox FittedBounds = BodyMesh.Mesh->GetBounds().GetBox();
            if (Hat && Hat->Mesh)
                FittedBounds += Hat->Mesh->GetBounds().GetBox().TransformBy(HatLocal);
            const FVector At = bMounted ? GroundAt({-14, 60, 0}) : Body.Location;
            const FTransform Posed = RegimentGroundedFallenPose(FittedBounds, At,
                FQuat(Axis, FMath::DegreesToRadians(88.0)) * Facing, BodyScale, Death.GroundNormal);
            Place(&BodyMesh, Posed, Former.Appearance.Skin);
            Place(Hat, HatLocal * Posed);
            Place(CommandKit(Command, Dress), Posed);
            if (Command == ECommandFigure::None && Visual == ERegimentEraVisual::Sengoku &&
                Dress != ERegimentHistoricalFigure::None && Unit.id.value % 6 == 0)
                Place(&SengokuBanners[RegimentSengokuBannerVariant(Unit.id.value)], Posed);

            if (bMounted)
            {
                const auto* Mount = HistoricalMounts.Find(Dress);
                if (!Mount || !Mount->Mesh)
                {
                    auto& Fallback = FallenMounts.FindOrAdd(Dress);
                    if (!Fallback.Mesh)
                        Fallback.Create(Owner, BuildRegimentFallenMount(Dress), Material, true);
                    Mount = &Fallback;
                }
                Grounded(Mount, GroundAt({13, -44, 0}), Facing * FRotator(0, 0, -84).Quaternion(),
                    FVector(EraScale), Former.Appearance.Coat.Body);
            }

            const auto* MountedProfile = bMounted && Unit.regiment && Unit.regiment.value <= MissionRosterCapacity
                ? MountedProfiles[Unit.regiment.value - 1] : nullptr;
            const bool bMusket = Command == ECommandFigure::None && RegimentShowsBayonetMusket(Unit, Faction);
            const bool bRanged = Unit.archer && !Former.bLastDaggerDrawn;
            const bool bPike = Command == ECommandFigure::None && RegimentShowsPolearm(Unit, bMusket, MountedProfile);
            const auto Shield = ShieldStyle(Side, Dress, bMounted, Unit);
            if (Command == ECommandFigure::None && !Unit.archer && !bMusket)
            {
                const FAncientMeshBatch* Cover = Shield ? AncientShields.Find(*Shield) : nullptr;
                if ((!Cover || !Cover->Mesh) && (Shield || (Faction && !bMounted &&
                    (Dress == ERegimentHistoricalFigure::None || Visual == ERegimentEraVisual::Sengoku))))
                {
                    const auto Style = Shield.Get(Faction && Faction->Shield == ERegimentEraShield::Kite
                        ? ERegimentAncientShield::Kite : Faction && Faction->Shield == ERegimentEraShield::Rectangular
                        ? ERegimentAncientShield::Scutum : ERegimentAncientShield::RoundMedieval);
                    auto& Fallback = FallenShields.FindOrAdd(Style);
                    if (!Fallback.Mesh)
                        Fallback.Create(Owner, BuildRegimentAncientShield(Style), Material);
                    Cover = &Fallback;
                }
                Grounded(Cover, GroundAt({-2, bMounted ? 116.0 : -39.0, 0}),
                    Facing * FRotator(83, -19, 0).Quaternion(), FVector(EraScale));
            }

            const auto Drop = [&](E Equipment, FVector Offset, double Yaw = 13.0, double LengthScale = 1.0)
            {
                if (Command == ECommandFigure::Adjutant)
                    return;
                auto& Mesh = FallenEquipment.FindOrAdd(Equipment);
                if (!Mesh.Mesh)
                    Mesh.Create(Owner, BuildRegimentFallenEquipment(Equipment), Material);
                Grounded(&Mesh, GroundAt(Offset), Facing * FRotator(-89, Yaw, 0).Quaternion(),
                    FVector(EraScale, EraScale, EraScale * LengthScale));
            };
            const double GearSide = bMounted ? 109.0 : 40.0;
            const FVector Grip(20, GearSide, 0);
            const auto Hand = HistoricalHandProp(bAncient, Dress, Unit);
            const auto* RiggedWeapon = RiggedWeapons.Find(Dress);
            if (Command == ECommandFigure::Musician)
                Grounded(Instruments.Find(MusicianInstrument(Unit, Side)), GroundAt(Grip),
                    Facing * FRotator(11, -42, 70).Quaternion(), FVector(EraScale));
            else if (Command == ECommandFigure::Standard && !HasMovedStandard(Unit.id))
            {
                const auto Style = RegimentFieldStandard(EraId, Faction ? FStringView(Faction->Id) : FStringView());
                auto& Flag = FallenFieldStandards.FindOrAdd(Style);
                if (!Flag.Mesh)
                    Flag.Create(Owner, BuildRegimentFieldStandard(Style, true), Material);
                if (Flag.Mesh)
                    Grounded(&Flag, GroundAt(Grip), Facing * FRotator(0, -33, 88).Quaternion(), FVector(EraScale));
                else
                    Drop(E::Standard, Grip);
            }
            else if (Former.bLastDaggerDrawn && !RegimentZombieFigure(Dress) && !RegimentBansrotFigure(Dress))
                Drop(E::Dagger, Grip);
            else if ((Command == ECommandFigure::None || UsesWardenBlade(Command, Dress) ||
                UsesBansrotWeapon(Command, Dress) || RegimentFantasyMageFigure(Dress)) &&
                RiggedWeapon && RiggedWeapon->Mesh)
            {
                const double Pitch = Dress == ERegimentHistoricalFigure::SengokuArquebusier ? 0.0 : -89.0;
                Grounded(RiggedWeapon, GroundAt(Grip), Facing * FRotator(Pitch, 13, 0).Quaternion(), BodyScale);
            }
            else if (Hand == W::Javelin || (bRanged && Unit.ranged_weapon == W::Javelin))
                Drop(E::Javelin, Grip);
            else if (bMusket || (bRanged && battle::UsesGunpowder(Unit.ranged_weapon)))
                Drop(E::Musket, Grip);
            else if (bPike)
            {
                const double Length = Dress == ERegimentHistoricalFigure::SengokuAshigaru
                    ? FMath::Clamp(Unit.weapon.range * 100.0, 245.0, 320.0) : PikeLength(Side, bMounted, Dress, Unit);
                const double Spread = bAncient ? RegimentAncientSpearLength(Length, Unit.id.value) : Length;
                Drop(E::Polearm, Grip, 12.0, Spread / RegimentFallenPikeModelLength);
            }
            else if (bRanged || (battle::IsMountedArchery(Unit) && Unit.ammunition_remaining > 0))
            {
                const auto Weapon = Unit.ranged_weapon;
                Drop(Weapon == W::Sling ? E::Sling : Weapon == W::Crossbow ? E::Crossbow :
                    Weapon == W::Arcane ? E::Staff : E::Bow, Grip);
            }
            else if (!RegimentZombieFigure(Dress) && !UsesWardenBlade(Command, Dress))
                Drop(E::Blade, Grip);
        }
        if (!Body.Pieces.IsEmpty())
            FallenProxies[Side].Add(MoveTemp(Body), Simulation.tick);
    }

    bool UpdateFallenMode(bool bKeep)
    {
        const bool bChanged = FallenArchive.SetEnabled(bKeep);
        if (bChanged && bKeep)
        {
            for (auto& Entry : Fallen)
                Entry.Value.Components.DestroyFigure();
            Fallen.Reset();
            for (auto& Entry : FallenDraw)
                Entry.Value.Destroy();
            FallenDraw.Reset();
            for (auto& Proxies : FallenProxies)
                Proxies = FRegimentFallenProxies{};
        }
        return bChanged;
    }

    bool HasFallen() const
    {
        return bGunWrecksSettling || !Fallen.IsEmpty() || !WallFalls.IsEmpty() ||
            !FallenProxies[0].GetBodies().IsEmpty() || !FallenProxies[1].GetBodies().IsEmpty();
    }

    FTransform FallenDragonPose(const battle::UnitState& Unit, const FBox& Bounds, const FVector& Origin) const
    {
        auto Location = WorldLocation(Unit.pose.position, Origin);
        auto Normal = Unit.pose.position.z > .15f ? FVector::UpVector : FallenGroundNormal(Location, Origin);
        if (const auto* Drop = WallFalls.Find(Unit.id.value))
        {
            const double Progress = Drop->Progress(double(Simulation.tick) + PostBattleTicks);
            if (Progress < 1.)
            {
                Location = Drop->Location(Progress);
                Normal = FVector::UpVector;
            }
        }
        return RegimentGroundedFallenPose(Bounds, Location, FQuat(FVector::UpVector, Unit.pose.yaw),
            FVector::OneVector, Normal);
    }

    FBox FallenDragonBounds(const battle::UnitState& Unit, const FVector& Origin) const
    {
        if (Unit.dragon_body_wound_limit)
            if (const auto Creature = FantasyCreature(Unit))
                if (const auto* Batch = FantasyCreatures.Find(*Creature); Batch && Batch->Mesh)
                {
                    const auto Bounds = Batch->Mesh->GetBounds().GetBox();
                    return Bounds.TransformBy(FallenDragonPose(Unit, Bounds, Origin));
                }
        return FBox(ForceInit);
    }

    void PresentFallenDragons(AActor& Owner, const FVector& Origin, UMaterialInterface* Blue, UMaterialInterface* Orange)
    {
        if (DragonFigures.IsEmpty())
            return;
        for (auto& Entry : FantasyCreatures)
            Entry.Value.FAncientMeshBatch::Reset();
        // Dragon corpses follow the simulation instead of the temporary corpse budget.
        for (const auto Id : DragonFigures)
        {
            const auto* Unit = battle::FindUnit(Simulation, Id);
            if (!Unit || Unit->alive)
                continue;
            const auto Creature = FantasyCreature(*Unit);
            auto* Batch = Creature ? FantasyCreatures.Find(*Creature) : nullptr;
            if (Batch && Batch->Mesh)
            {
                const int32 Side = battle::UnitTeam(Simulation, *Unit) == 0 ? 0 : 1;
                Batch->Batches[Side].Transforms.Add(FallenDragonPose(*Unit, Batch->Mesh->GetBounds().GetBox(), Origin));
            }
        }
        for (auto& Entry : FantasyCreatures)
            Entry.Value.FAncientMeshBatch::Present(Owner, *Owner.GetRootComponent(), Blue, Orange);
    }

    void PresentMovedStandards(AActor& Owner, const FPresentationCamera* Camera, const FVector& Origin,
        battle::UnitId HiddenOfficer, UMaterialInterface* Base, UMaterialInterface* Blue, UMaterialInterface* Orange)
    {
        for (auto& Flag : FallenFieldStandards)
            Flag.Value.Reset();
        for (const auto& Standard : battle::RegimentStandards(Simulation))
        {
            if (!IsCrisisRegimentVisible(Standard.owner))
                continue;
            const auto* Carrier = battle::FindUnit(Simulation, Standard.carrier);
            if (Standard.carrier && (!Carrier || !Carrier->alive || Carrier->id == HiddenOfficer ||
                !IsCrisisRegimentVisible(Carrier->regiment) ||
                (Camera && !VisibleUnits[int32(Carrier - Simulation.units.data())])))
                continue;
            FVector At = Carrier ? VisualUnitLocation(*Carrier, Origin) : WorldLocation(Standard.position, Origin);
            if (!Carrier && Camera && !Camera->Sees(At, 180.f))
                continue;
            const int32 Side = Standard.owner_team == 0 ? 0 : 1;
            const int32 Slot = MissionAuthoredRegimentSlot(Standard.owner);
            const auto* Faction = Slot != INDEX_NONE && RosterFactions[Slot] ? RosterFactions[Slot] : Factions[Side];
            const auto Style = RegimentFieldStandard(EraId, Faction ? FStringView(Faction->Id) : FStringView());
            const double Scale = Faction ? RegimentEraFigureScale(Faction->Visual) : 1.;
            auto& Asset = FallenFieldStandards.FindOrAdd(Style);
            if (!Asset.Mesh)
                Asset.Create(Owner, BuildRegimentFieldStandard(Style, true), Base);
            if (!Asset.Mesh)
                continue;
            auto& Batch = Asset.Batches[Side];
            if (Carrier)
            {
                // Sling the pole on the left shoulder so the carrier keeps their own weapon and poses.
                const auto* View = Units.Find(Carrier->id.value);
                const double Yaw = View ? View->Facing : FMath::RadiansToDegrees(double(Carrier->pose.yaw));
                const FQuat Facing = FRotator(0, Yaw, 0).Quaternion();
                const double Height = Carrier->troop == battle::UnitTroop::Mounted ? 268. : 195.;
                At += Facing.RotateVector(FVector(-18, -38, Height) * Scale);
                Batch.Transforms.Emplace(Facing * FRotator(8, -90, -7).Quaternion(), At, FVector(Scale));
                if (View)
                    Batch.TrackLast(VisualFrame, View->PresentationRoot);
            }
            else
            {
                const bool bElevated = Simulation.scenario.fortress && Standard.position.z >
                    Simulation.scenario.fortress->center.z + .15f;
                const FVector Normal = bElevated ? FVector::UpVector : FallenGroundNormal(At, Origin);
                const double Yaw = double(Standard.original_bearer.value % 360);
                Batch.Transforms.Add(RegimentGroundedFallenPose(Asset.Mesh->GetBounds().GetBox(), At,
                    FRotator(0, Yaw, 90).Quaternion(), FVector(Scale), Normal));
            }
        }
        for (auto& Flag : FallenFieldStandards)
            Flag.Value.Present(Owner, *Owner.GetRootComponent(), Blue, Orange);
    }

    void PresentFallen(AActor& Owner, const FPresentationCamera* Camera, const FVector& Origin,
        UMaterialInterface* Blue, UMaterialInterface* Orange, UMaterialInterface* PartMaterial)
    {
        PresentFieldGunWrecks(Owner, Camera, Origin, Blue, Orange);
        PresentFallenDragons(Owner, Origin, Blue, Orange);
        for (auto It = WallFalls.CreateIterator(); It; ++It)
        {
            const auto& Drop = It.Value();
            const double Progress = Drop.Progress(double(Simulation.tick) + PostBattleTicks);
            const auto Location = Drop.Location(Progress);
            const auto Normal = Progress < 1. ? FVector::UpVector : Drop.Normal;
            if (auto* Fall = Fallen.Find(It.Key()))
            {
                Fall->Death.GroundLocation = Location;
                Fall->Death.GroundNormal = Normal;
                Fall->Death.bElevated = Progress < 1.;
                Fall->bSettled = false;
            }
            for (auto& Proxies : FallenProxies)
                Proxies.Relocate(It.Key(), Location);
            FallenArchive.Relocate(It.Key(), Location, Normal);
            if (Progress >= 1.)
                It.RemoveCurrent();
        }
        for (auto It = Fallen.CreateIterator(); It; ++It)
        {
            auto& Fall = It.Value();
            const double Age = double(Simulation.tick - Fall.Death.Tick) + PostBattleTicks - Fall.Death.PostBattleAge;
            auto* Body = Fall.Components.Figure.Get();
            if (!Body || Age >= RegimentFallenLifetimeTicks)
            {
                if (MeleeSmoke && MeleeSmoke->DeathId == It.Key() && MeleeSmoke->bCollapsed)
                    MeleeSmoke->bExpired = Age >= RegimentFallenLifetimeTicks;
                Fall.Components.DestroyFigure();
                It.RemoveCurrent();
                continue;
            }
            if (Camera)
            {
                const bool bVisible = Camera->Sees(Fall.Death.GroundLocation + FVector(0, 0, 70), 225.f);
                if (Body->IsVisible() != bVisible)
                    Body->SetVisibility(bVisible, true);
                if (auto* Horse = Fall.Components.Mount.Get(); Horse && Horse->IsVisible() != bVisible)
                    Horse->SetVisibility(bVisible, true);
                if (!bVisible)
                    continue;
            }
            if (Fall.bSettled)
                continue;
            const double Progress = FMath::Clamp((Age + 1.0) / CollapseTicks, 0.0, 1.0);
            Fall.bSettled = Progress == 1.0;
            const double Angle = FMath::DegreesToRadians(86.0 * FMath::SmoothStep(0.0, 1.0, Progress));
            const FQuat Lean(Fall.Death.LeanAxis, Angle);
            const FVector Normal = FMath::Lerp(FVector::UpVector, Fall.Death.GroundNormal, Progress).GetSafeNormal();
            Body->SetWorldTransform(RegimentGroundedFallenPose(Body->GetSkinnedAsset()->GetBounds().GetBox(),
                Fall.Death.GroundLocation, Lean * Fall.UprightRotation, FVector(Fall.Scale), Normal));
            if (auto* Horse = Fall.Components.Mount.Get())
                Horse->SetWorldTransform(RegimentGroundedFallenPose(Horse->GetStaticMesh()->GetBoundingBox(),
                    Fall.Death.GroundLocation, Lean * Fall.MountRotation,
                    Horse->GetComponentTransform().GetScale3D(), Normal));
        }
        const double Tick = double(Simulation.tick) + PostBattleTicks;
        const bool bBlueChanged = FallenProxies[0].TakeChanges(Tick);
        const bool bOrangeChanged = FallenProxies[1].TakeChanges(Tick);
        if (!bBlueChanged && !bOrangeChanged)
            return;
        for (auto& Entry : FallenDraw)
            Entry.Value.Reset();
        for (int32 Side = 0; Side < 2; ++Side)
            for (const auto& Body : FallenProxies[Side].GetBodies())
                for (const auto& Piece : Body.Pieces)
                {
                    auto& Draw = FallenDraw.FindChecked(Piece.Mesh);
                    auto& Batch = Draw.Batches[Side];
                    Batch.Transforms.Add(Piece.Pose);
                    if (PartMaterial && Draw.CoatSlot != INDEX_NONE)
                        Batch.AddPartData(Piece.Tint, ERegimentFigureSurface::Leather);
                }
        for (auto& Entry : FallenDraw)
            Entry.Value.Present(Owner, *Owner.GetRootComponent(), Blue, Orange, PartMaterial);
    }

    void PresentArrows(UInstancedStaticMeshComponent& Visuals, const FPresentationCamera* Camera)
    {
        const UStaticMesh* Mesh = Visuals.GetStaticMesh();
        auto* Stones = StoneVisuals.Get();
        auto* SlingShots = SlingShotVisuals.Get();
        auto* Javelins = JavelinVisuals.Get();
        auto* Arcane = ArcaneVisuals.Get();
        auto* Fire = ArrowFlameVisuals[0].Get();
        if (!Mesh && !Stones && !SlingShots && !Javelins && !Arcane && !Fire)
            return;
        if (Simulation.outcome != battle::BattleOutcome::Running)
        {
            Arrows.Reset();
            if (Visuals.GetInstanceCount() != 0)
                Visuals.ClearInstances();
            for (auto* Other : {Stones, SlingShots, Javelins, Arcane})
                if (Other && Other->GetInstanceCount() != 0)
                    Other->ClearInstances();
            for (const auto& Flame : ArrowFlameVisuals)
                if (auto* Component = Flame.Get(); Component && Component->GetInstanceCount() != 0)
                    Component->ClearInstances();
            return;
        }
        Arrows.RemoveAllSwap([this](const FArrowFlight& Arrow) { return Arrow.EndTick < Simulation.tick; });
        const auto Bounds = Mesh ? Mesh->GetBounds() : FBoxSphereBounds(ForceInit);
        const double TipOffset = (Bounds.BoxExtent.Y - Bounds.Origin.Y) * ArrowScale;
        const auto* JavelinMesh = Javelins ? Javelins->GetStaticMesh().Get() : nullptr;
        const double JavelinTipOffset = JavelinMesh ? JavelinMesh->GetBoundingBox().Max.Z : 0.0;
        const double GunFrame = double(Simulation.tick) - (1.0 - VisualAlpha());
        ArrowBatch.Transforms.Reset();
        StoneBatch.Transforms.Reset();
        SlingShotBatch.Transforms.Reset();
        JavelinBatch.Transforms.Reset();
        ArcaneBatch.Transforms.Reset();
        for (auto& Flame : ArrowFlameBatches)
            Flame.Transforms.Reset();
        for (const FArrowFlight& Arrow : Arrows)
        {
            const double Frame = Arrow.Platform == battle::BattlePlatform::FieldGun ? GunFrame : double(Simulation.tick);
            const FTransform Transform = Arrow.At(Frame, TipOffset, JavelinTipOffset);
            const double Radius = Arrow.Platform == battle::BattlePlatform::Ballista ? 180. : 110. * Arrow.LengthScale;
            if (Camera && !Camera->Sees(Transform.GetTranslation(), Radius))
                continue;
            if (Arrow.Platform == battle::BattlePlatform::Catapult || Arrow.Platform == battle::BattlePlatform::FieldGun)
                StoneBatch.Transforms.Add(Transform);
            else if (Arrow.Weapon == battle::RangedWeapon::Sling)
                SlingShotBatch.Transforms.Add(Transform);
            else if (Arrow.Weapon == battle::RangedWeapon::Javelin)
                JavelinBatch.Transforms.Add(Transform);
            else if (Arrow.Weapon == battle::RangedWeapon::Arcane)
                ArcaneBatch.Transforms.Add(Transform);
            else
            {
                ArrowBatch.Transforms.Add(Transform);
                if (Arrow.bFlaming && Mesh && Fire)
                {
                    AppendArrowFlame(ArrowFlameBatches[0].Transforms, ArrowFlameBatches[1].Transforms,
                        Transform, TipOffset, Frame - double(Arrow.StartTick));
                }
            }
        }
        if (Mesh)
            ArrowBatch.Present(Visuals);
        if (Stones)
            StoneBatch.Present(*Stones);
        if (SlingShots)
            SlingShotBatch.Present(*SlingShots);
        if (Javelins)
            JavelinBatch.Present(*Javelins);
        if (Arcane)
            ArcaneBatch.Present(*Arcane);
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(ArrowFlameBatches); ++Index)
            if (auto* Flame = ArrowFlameVisuals[Index].Get())
                ArrowFlameBatches[Index].Present(*Flame);
    }

    void PresentDragonBreaths(AActor& Owner, const FPresentationCamera* Camera)
    {
        if (DragonBreaths.IsEmpty())
            return;
        const double Frame = double(Simulation.tick) - (1. - VisualAlpha()) + PostBattleTicks;
        DragonBreaths.RemoveAllSwap([Frame](const FDragonBreathFlight& Jet)
        {
            return Jet.AnimationAge(Jet.Age(Frame)) >= RegimentDragonBreathPoseSeconds;
        });
        DragonBreathCards.Reset();
        DragonBreathDetails.Reset();
        struct FVisibleJet
        {
            const FDragonBreathFlight* Jet;
            double Age;
            double DistanceSquared;
        };
        const auto View = PlayerPresentationCamera(Owner.GetWorld()->GetFirstPlayerController(), false);
        TArray<FVisibleJet, TInlineAllocator<8>> Visible;
        int32 Counts[int32(EDragonBreath::Count)]{};
        for (auto& Jet : DragonBreaths)
        {
            if (const auto* Unit = Units.Find(Jet.Source.value); Unit && Unit->BreathMouth)
            {
                Jet.Mouth = *Unit->BreathMouth;
                if (VisualFrame.Roots.IsValidIndex(Unit->BreathRoot))
                    Jet.Mouth = VisualFrame.Roots[Unit->BreathRoot].Delta.TransformPosition(Jet.Mouth);
            }
            const double Age = Jet.Age(Frame);
            if (Age <= .04 || Jet.AnimationAge(Age) >= RegimentDragonBreathEndSeconds)
                continue;
            const FVector Head = Jet.Front(Age);
            const FVector Center = (Head + Jet.Mouth) * .5;
            if (!Camera || Camera->Sees(Center, FVector::Dist(Center, Head) + 260.))
            {
                Visible.Add({&Jet, Age, FVector::DistSquared(View.Location, Center)});
                ++Counts[int32(Jet.Species)];
            }
        }
        // Give every nearby cast a complete centerline before spending spare sprites on its fringe.
        Visible.StableSort([](const auto& A, const auto& B) { return A.DistanceSquared < B.DistanceSquared; });
        int32 Drawn[int32(EDragonBreath::Count)]{};
        for (const auto& Entry : Visible)
        {
            const int32 Species = int32(Entry.Jet->Species);
            if (Drawn[Species]++ >= DragonBreathMaxStreams)
                continue;
            const int32 Budget = DragonBreathMainCapacity / FMath::Min(Counts[Species], DragonBreathMaxStreams);
            AppendDragonBreath(DragonBreathCards, DragonBreathDetails, *Entry.Jet, Entry.Age, Budget);
        }
        DragonBreathCards.Append(DragonBreathDetails);
        DragonBreathSprites.Present(Owner, View, DragonBreathCards);
    }

    bool IsScriptedPerf() const { return Perf && Perf->IsScripted(); }
    bool IsPerfOfficerView() const { return bPerfOfficerView || bool(Simulation.controlled); }

    void UpdatePerfCamera(UWorld& World, const FVector& Origin, battle::MarchTerrain Terrain)
    {
        auto* Controller = World.GetFirstPlayerController();
        if (!Controller)
            return;
        auto* Camera = PerfCamera.Get();
        if (!Camera)
        {
            const auto* Original = Cast<ACameraActor>(Controller->GetViewTarget());
            if (!Original)
                return;
            PerfOverview = Original->GetActorTransform();
            Camera = World.SpawnActor<ACameraActor>(PerfOverview.GetLocation(), PerfOverview.Rotator());
            if (!Camera)
                return;
            PerfCamera = Camera;
            auto* View = Camera->GetCameraComponent();
            View->SetFieldOfView(bPerfOfficerView ? 76.f : Original->GetCameraComponent()->FieldOfView);
            View->bConstrainAspectRatio = !bPerfOfficerView && Original->GetCameraComponent()->bConstrainAspectRatio;
            const auto& OriginalSettings = Original->GetCameraComponent()->PostProcessSettings;
            View->PostProcessSettings.bOverride_AutoExposureBias = OriginalSettings.bOverride_AutoExposureBias;
            View->PostProcessSettings.AutoExposureBias = OriginalSettings.AutoExposureBias;
            ApplyRegimentBattleCameraExposure(*View);
            View->PostProcessSettings.bOverride_MotionBlurAmount = true;
            View->PostProcessSettings.MotionBlurAmount = 0.0f;
            Controller->SetViewTarget(Camera);
        }
        const double YawOffset = FRegimentPerfCapture::OrbitYaw(Simulation.tick);
        const auto MoveCamera = [&](const FVector& Position, const FRotator& Rotation)
        {
            const FRotator Previous = Camera->GetActorRotation();
            Camera->SetActorLocationAndRotation(Position, Rotation);
            if (Controller->GetViewTarget() == Camera && !Camera->GetActorRotation().Equals(Previous, .01))
                Perf->ObserveCameraMotion(Simulation.tick);
        };
        if (bPerfOfficerView)
        {
            const auto* Officer = battle::FindUnit(Simulation, PerfOfficer);
            if (!Officer || !Officer->alive)
            {
                PerfOfficer = RegimentOfficerOrders::FindOfficer(Simulation, 0);
                Officer = battle::FindUnit(Simulation, PerfOfficer);
            }
            if (!Officer || !Officer->alive)
                return;
            const double Yaw = FMath::RadiansToDegrees(double(Officer->pose.yaw)) + YawOffset;
            FRotator Rotation(OfficerDefaultCameraPitch, Yaw, 0.0);
            const bool bMounted = Officer->troop == battle::UnitTroop::Mounted;
            const FVector Pivot = WorldLocation(Officer->pose.position, Origin) + FVector(0, 0, bMounted ? 207.0 : 143.0);
            const FVector Focus = Pivot + FRotationMatrix(Rotation).GetScaledAxis(EAxis::Y) * OfficerShoulderOffsetCm;
            FVector Wanted = Focus - Rotation.Vector() * (OfficerDefaultCameraDistance + (bMounted ? 80.0 : 0.0));
            const double MinimumZ = TerrainZAt(Wanted, Origin) + 85.0;
            if (Wanted.Z < MinimumZ)
            {
                Wanted.Z = MinimumZ;
                Rotation = (Focus - Wanted).Rotation();
            }
            MoveCamera(LimitOfficerCamera(Pivot, Wanted, Origin, Terrain), Rotation);
            return;
        }
        const FVector Position = PerfOverview.GetLocation();
        FRotator Rotation = PerfOverview.Rotator();
        const FVector Forward = Rotation.Vector();
        const double Radius = Forward.Z < -.001 ? (Origin.Z - Position.Z) / Forward.Z : 3000.0;
        const FVector Focus = Position + Forward * Radius;
        Rotation.Yaw += YawOffset;
        MoveCamera(Focus + (Position - Focus).RotateAngleAxis(YawOffset, FVector::UpVector), Rotation);
    }

    void ReportPerf()
    {
        if (Perf && Perf->IsMeasuring())
        {
            if (CommandCapture && (!Worker || !Worker->Busy()))
                CommandCapture->Flush(Simulation.tick);
            TOptional<uint64> StateHash;
            if (Perf->IsScripted())
                StateHash = battle::StateHash(Simulation);
            const FString Summary = Perf->Finish(Simulation.tick, StateHash, DaykanSceneryLoaded);
            if (!Summary.IsEmpty())
                UE_LOG(LogRegimentBattle, Display, TEXT("%s"), *Summary);
        }
    }
};

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentElvenStockBodyTest, "RegimentBattle.Presentation.ElvenStockBody",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentElvenStockBodyTest::RunTest(const FString&)
{
    using S = ERegimentHistoricalFigure;
    for (const S Dress : {S::ElfSword, S::ElfSwordMail, S::ElfSpear, S::ElfHalberd, S::ElfVeteranSword,
        S::ElfVeteranHalberd, S::ElfBow, S::ElfVeteranBow, S::ElfRider, S::ElfBowRider, S::ElfWarden})
    {
        auto* Driver = NewObject<UPoseableMeshComponent>();
        ConfigureStockFigureRender(*Driver, Dress, true);
        TestTrue(TEXT("A complete elf outfit keeps its pose component visible to attachments"), Driver->IsVisible());
        TestFalse(TEXT("The stock body is absent from the color pass"), bool(Driver->bRenderInMainPass));
        TestFalse(TEXT("The stock body is absent from the depth pass"), bool(Driver->bRenderInDepthPass));
        TestFalse(TEXT("The stock body is absent from ray tracing"), bool(Driver->bVisibleInRayTracing));
        TestFalse(TEXT("The stock body casts no shadow"), bool(Driver->CastShadow));
    }
    for (const S Other : {S::ElfArtilleryCrew, S::ElfSorceress, S::CrownSword})
    {
        auto* Driver = NewObject<UPoseableMeshComponent>();
        ConfigureStockFigureRender(*Driver, Other, true);
        TestTrue(TEXT("Existing partial outfits keep their stock body"), bool(Driver->bRenderInMainPass));
    }
    auto* Fallback = NewObject<UPoseableMeshComponent>();
    ConfigureStockFigureRender(*Fallback, S::ElfSword, false);
    TestTrue(TEXT("An unavailable elf outfit keeps the stock body"), bool(Fallback->bRenderInMainPass));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentVisualRootTest, "RegimentBattle.Presentation.VisualRoot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentVisualRootTest::RunTest(const FString&)
{
    FVisualFrame Frame;
    Frame.Begin(.5, false);
    const FTransform From(FRotator(0., 170., 0.), FVector::ZeroVector);
    const FTransform To(FRotator(0., -170., 0.), FVector(100., 0., 0.));
    const int32 Root = Frame.AddRoot(From, To);
    FInstanceBatch Batch;
    Batch.Transforms.Add(FTransform::Identity);
    Batch.Transforms.Add(FTransform(FVector(10., 0., 0.)) * To);
    Batch.TrackLast(Frame, Root);
    TestTrue(TEXT("Stationary neighbor untouched"), Batch.Transforms[0].Equals(FTransform::Identity));
    TestTrue(TEXT("Short yaw arc and rigid outfit offset"),
        Batch.Transforms[1].GetLocation().Equals(FVector(40., 0., 0.), .001));
    Frame.Present(1.);
    TestTrue(TEXT("Settled root"), Frame.Roots[Root].Delta.Equals(FTransform::Identity));
    TestTrue(TEXT("A visual turn follows the short arc across the yaw seam"),
        FMath::IsNearlyEqual(FMath::Abs(AdvanceVisualFacing(170., -170., .04, 250.)), 180.));
    TestTrue(TEXT("Turn speed is stable across frame partitions"),
        FMath::IsNearlyEqual(AdvanceVisualFacing(AdvanceVisualFacing(0., 140., .02, 250.), 140., .02, 250.),
            AdvanceVisualFacing(0., 140., .04, 250.)));
    TestTrue(TEXT("Pause freezes visual facing"),
        FMath::IsNearlyEqual(AdvanceVisualFacing(32., -140., 0., 250.), 32.));
    TestEqual(TEXT("The complete time spellbook fits the eight shortcut positions"),
        int32(battle::SpellsForSchool(battle::MagicSchool::Time).size()), 8);
    const auto Eyes = RegimentOfficerView::DragonEyes(FVector(0, 0, 600), 90.);
    TestTrue(TEXT("Dragon eyes follow altitude and turn at a stable dragon-scale offset"),
        Eyes.Equals(FVector(0., 310., 1085.), .01));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFallenChariotTest, "RegimentBattle.Presentation.FallenChariot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFallenChariotTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Field = World->SpawnActor<ARegimentBattleField>();
    if (!TestNotNull(TEXT("Battlefield"), Field))
        return false;

    using battle::BattlePlatform;
    auto Session = MakeUnique<FRegimentBattleSession>(battle::World{}, false, battle::MarchField{},
        battle::MarchTerrain::OpenField);
    auto& Simulation = Session->Simulation;
    auto& Chariot = Simulation.units.emplace_back();
    Chariot.id = {1};
    Chariot.platform = BattlePlatform::ScythedChariot;
    Chariot.pose.position = {4.f, 2.f, 4.f};
    Chariot.pose.yaw = .7f;
    Chariot.alive = false;
    Simulation.tick = 10;
    Simulation.events = {
        {{1}, Simulation.tick, battle::EventKind::Died, {}, Chariot.id},
        {{2}, Simulation.tick, battle::EventKind::CorpseDropped, {}, Chariot.id, {}, 4.f},
    };
    auto& View = Session->Units.Add(Chariot.id.value);
    auto& Model = Session->Platforms.Add(Chariot.platform);
    Model.Create(*Field, BuildRegimentAncientPlatform(Chariot.platform), nullptr);
    if (!TestNotNull(TEXT("Chariot mesh"), Model.Mesh.Get()))
        return false;

    const FVector Origin(2100., -3200., 135.);
    Session->RecordCombatEvents(*World, Origin, Origin, false);
    if (!TestTrue(TEXT("The death event records a wreck"), View.Death.IsSet()))
        return false;
    TestFalse(TEXT("The wreck has no airborne fall animation"), Session->WallFalls.Contains(Chariot.id.value));
    Session->AddFallenProxy(*Field, nullptr, 0, 0, View, Origin);
    const auto& Wrecks = Session->FallenProxies[0].GetBodies();
    if (!TestEqual(TEXT("One chariot wreck is rendered"), Wrecks.Num(), 1))
        return false;
    const auto& Wreck = Wrecks.First();
    const auto& Pose = Wreck.Pieces[0].Pose;
    const auto At = Origin + FVector(400., 200., 0.);
    TestTrue(TEXT("The wreck sits on the field at the casualty location"), Wreck.Location.Equals(At));
    const FBox Bounds = Model.Mesh->GetBounds().GetBox().TransformBy(Pose);
    TestTrue(TEXT("The wreck's lower edge touches the ground"), FMath::IsNearlyEqual(Bounds.Min.Z, At.Z + 2.));
    TestTrue(TEXT("The drawbar lies along the field"), FMath::IsNearlyZero(Pose.GetUnitAxis(EAxis::X).Z));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFieldCardPresentationTest, "RegimentBattle.Presentation.FieldCardAnchor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFieldCardPresentationTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Field = World->SpawnActor<ARegimentBattleField>();
    auto* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    auto* CaptainAsset = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Captain.Mercenary_Captain"));
    if (!TestNotNull(TEXT("Battlefield"), Field) || !TestNotNull(TEXT("Fixture mesh"), Sphere) ||
        !TestNotNull(TEXT("Officer mesh"), CaptainAsset))
        return false;
    Field->StaffBlock = Sphere;
    Field->CaptainMesh = CaptainAsset;

    battle::World Simulation;
    Simulation.tick = 10;
    const auto Regiment = [&](uint64 Id, battle::Vec3 Position, std::vector<battle::UnitId> Units)
    {
        auto& Row = Simulation.regiments.emplace_back();
        Row.id = {Id};
        Row.pose.position = Position;
        Row.units = std::move(Units);
        Row.initial_count = Row.units.size();
        Row.flight_capable = Id <= 2;
    };
    const auto Unit = [&](uint64 Id, uint64 RegimentId, battle::Vec3 Position)
    {
        auto& Row = Simulation.units.emplace_back();
        Row.id = {Id};
        Row.regiment = {RegimentId};
        Row.pose.position = Position;
        if (RegimentId <= 2)
        {
            Row.monster_kind = battle::MonsterKind::Dragon;
            Row.dragon_body_wound_limit = RegimentId == 1 ? 4 : 3;
            Row.ranged_weapon = battle::RangedWeapon::Arcane;
            Row.ranged_attack = battle::WeaponSpec{};
        }
    };
    Regiment(1, {10, 2, 8}, {{1}});
    Regiment(2, {14, 2, 8}, {{2}});
    Regiment(3, {3, 20, 0}, {{3}});
    Regiment(4, {4, 30, 0}, {{4}, {5}});
    Regiment(5, {4, 40, 0}, {{6}});
    Unit(1, 1, {10, 2, 8});
    Unit(2, 2, {14, 2, 8});
    Unit(3, 3, {3, 20, 0});
    Unit(4, 4, {4, 29, 0});
    Unit(5, 4, {4, 31, 0});
    Unit(6, 5, {4, 40, 0});
    Simulation.officers.push_back({.id = {1}, .unit = {6}, .magic_school = battle::MagicSchool::Fire});

    Field->Session.Reset(new FRegimentBattleSession(std::move(Simulation), false, {}, battle::MarchTerrain::OpenField));
    auto& Session = *Field->Session;
    Session.EraId = TEXT("magical_medieval");
    Session.TrackOfficerMotion({6});
    Session.HistoricalFigures.Init(ERegimentHistoricalFigure::None, int32(Session.Simulation.units.size()));
    Session.DragonProfiles[0] = ERegimentFantasyCreature::FireDragon;
    Session.DragonProfiles[1] = ERegimentFantasyCreature::IceDragon;
    for (const auto Profile : {ERegimentFantasyCreature::FireDragon, ERegimentFantasyCreature::IceDragon})
    {
        auto& Mesh = Session.FantasyCreatures.Add(Profile);
        Mesh.Mesh.Reset(Sphere);
        Mesh.Sections[int32(ERegimentCreaturePart::Body)].Mesh.Reset(Sphere);
    }

    const auto Location = [&](uint64 Id)
    {
        const auto Cards = Field->GetRegimentCards();
        const auto* Card = Cards.FindByPredicate([Id](const auto& Row) { return Row.Id == Id; });
        return Card && Card->Living > 0 ? TOptional<FVector>(Card->Location) : TOptional<FVector>{};
    };
    const auto Check = [&](const TCHAR* Label, uint64 Id, const FVector& Expected)
    {
        const auto Point = Location(Id);
        TestTrue(Label, Point && Point->Equals(Expected, .01));
    };
    const auto NextTick = [&]()
    {
        ++Session.Simulation.tick;
        Session.AirClearance.Rebuild(Session.Simulation);
        Session.Playback.ResetClock();
        Session.Playback.AddTime(FRegimentBattlePlayback::StepSeconds * .25);
        return Field->PresentFrame();
    };
    if (!TestTrue(TEXT("Render initial pose"), Field->PresentFrame()))
        return false;
    // Verify that presentation preserves a magic row's reported living count.
    // Starting strength can differ from living strength in roster rows.
    auto* Magic = Session.FieldCards.FindByPredicate([](const auto& Card) { return Card.bMagic; });
    if (!TestNotNull(TEXT("Fixture magic card"), Magic))
        return false;
    Magic->Starting = 2;

    for (auto& State : Session.Simulation.units)
        State.pose.position.x += 2.f;
    for (auto& State : Session.Simulation.regiments)
        State.pose.position.x += 2.f;
    // Keep the fire dragon's logical formation center behind the individual, as during direct control.
    Session.Simulation.regiments[0].pose.position.x = 10;
    if (!TestTrue(TEXT("Render moving unit roots"), NextTick()))
        return false;
    TestTrue(TEXT("The real figure pass generated interpolation roots"), Session.VisualFrame.Roots.Num() >= 5);
    Check(TEXT("Fire marker tracks the individual flight root"), 1, FVector(1050, 200, 1130));
    Check(TEXT("Ice marker includes rendered separation in high flight"), 2, FVector(1450, 200, 2010));
    Check(TEXT("A fast ground unit advances inside the same simulation tick"), 3, FVector(350, 2000, 330));
    Check(TEXT("The group marker stays over the interpolated formation center"), 4, FVector(450, 3000, 330));
    Check(TEXT("The magic marker follows its unit"), 5, FVector(450, 4000, 210));
    TestTrue(TEXT("The magic marker fixture uses rich officer motion"), Session.OfficerMotion.FindChecked(6).bSampled);
    TestEqual(TEXT("Painting a magic marker preserves its reported strength"), Magic->Living, 1);

    auto* Controller = World->SpawnActor<APlayerController>();
    auto* Camera = World->SpawnActor<ACameraActor>(FVector(-2800, 200, 3200), FRotator(-25, 0, 0));
    if (!TestNotNull(TEXT("Overview controller"), Controller) || !TestNotNull(TEXT("Overview camera"), Camera))
        return false;
    World->AddController(Controller);
    if (!TestTrue(TEXT("The test world exposes its overview controller"), World->GetFirstPlayerController() == Controller))
        return false;
    Field->Mission.Reset(new FRegimentMissionRuntime(*Field, false));
    auto& Mission = *Field->Mission;
    Mission.Origin = FVector::ZeroVector;
    Mission.TacticalCamera = Camera;
    Controller->SetViewTarget(Camera);
    Mission.FollowRegiment(2, 1);
    TestEqual(TEXT("Overview follows the ice dragon"), Mission.CameraRegiment(), uint64(2));
    const FVector CameraBefore = Camera->GetActorLocation();
    const FRotator RotationBefore = Camera->GetActorRotation();
    constexpr float CameraStep = 1.f / 60.f;
    Mission.TickCamera(CameraStep);
    TestTrue(TEXT("Overview input leaves the follow camera ready for the current rendered pose"),
        Camera->GetActorLocation().Equals(CameraBefore, .01));

    Session.Playback.AddTime(FRegimentBattlePlayback::StepSeconds * .5);
    Session.VisualFrame.Present(Session.VisualAlpha());
    FRegimentFollowCamera ExpectedFollow;
    ExpectedFollow.Frame(RotationBefore.Yaw, 1);
    const auto& Preset = Mission.GetPreset();
    const auto Hill = battle::MarchHill(Preset.Terrain, Preset.Field);
    const auto ExpectedView = ExpectedFollow.Advance({CameraBefore, RotationBefore}, FVector(1550, 200, 1780),
        CameraStep, Mission.Origin, Preset.Field, Hill);
    Mission.PresentFollowCamera(CameraStep);
    TestTrue(TEXT("One smooth follow step aims at the current rendered dragon, including flight clearance"),
        Camera->GetActorLocation().Equals(ExpectedView.Location, .01) &&
        Camera->GetActorRotation().Equals(ExpectedView.Rotation, .01));
    Check(TEXT("The icon moves between rendered frames without a metadata refresh"), 1, FVector(1150, 200, 1130));
    Check(TEXT("Ground marker shares the next render phase"), 3, FVector(450, 2000, 330));

    Session.Playback.SetPaused(true);
    Session.Opening.Reset();
    const auto Overlay = SNew(SRegimentFieldOverlay).Owner(Field);
    const auto Window = SNew(SWindow);
    const FIntRect Rect(0, 0, 1280, 720);
    const auto Geometry = FGeometry::MakeRoot(FVector2D(1280, 720), FSlateLayoutTransform());
    struct FMarkerAt
    {
        FVector2D Projection;
        FVector2D Click;
    };
    const auto PaintIceMarker = [&]() -> TOptional<FMarkerAt>
    {
        const auto* Ice = Field->GetRegimentCards().FindByPredicate([](const auto& Card) { return Card.Id == 2; });
        if (!Ice)
            return {};
        FMinimalViewInfo View;
        Camera->GetCameraComponent()->GetCameraView(0.f, View);
        FSceneViewProjectionData Projection;
        Projection.ViewOrigin = View.Location;
        Projection.ViewRotationMatrix = FInverseRotationMatrix(View.Rotation) * FMatrix(
            FPlane(0, 0, 1, 0), FPlane(1, 0, 0, 0), FPlane(0, 1, 0, 0), FPlane(0, 0, 0, 1));
        Projection.SetViewRectangle(Rect);
        FMinimalViewInfo::CalculateProjectionMatrixGivenViewRectangle(View, AspectRatio_MaintainXFOV, Rect, Projection);
        const FMatrix ViewProjection = Projection.ComputeViewProjectionMatrix();
        FVector2D Screen = FVector2D::ZeroVector;
        FSlateWindowElementList Elements(Window);
        Overlay->PaintRegimentMarkers(Geometry, Elements, 0, MakeArrayView(Ice, 1), 0,
            Field->CanSelectBattleMarker(), [&](FVector Location, FVector2D& Point)
        {
            if (!FSceneView::ProjectWorldToScreen(Location, Rect, ViewProjection, Point))
                return false;
            Screen = Point;
            return true;
        });
        if (Overlay->MarkerHits.Num() != 1)
            return {};
        return FMarkerAt{Screen, Overlay->MarkerHits[0].Bounds.GetCenter()};
    };
    const auto BeforePan = PaintIceMarker();
    Camera->SetActorLocationAndRotation(FVector(-2800, 1750, 3200), FRotator(-25, -5, 0));
    if (!TestTrue(TEXT("Rebuild presentation without a new simulation tick"), Field->PresentFrame()))
        return false;
    Check(TEXT("Camera-only passes preserve a paused marker"), 4, FVector(550, 3000, 330));
    const auto AfterPan = PaintIceMarker();
    if (!TestTrue(TEXT("The dragon marker is drawn in both camera positions"), BeforePan && AfterPan))
        return false;
    const FVector2D ProjectionShift = AfterPan->Projection - BeforePan->Projection;
    TestTrue(TEXT("The painted marker and its click bounds move with camera projection"),
        ProjectionShift.Size() > 100. && (AfterPan->Click - BeforePan->Click).Equals(ProjectionShift, .01));
    const auto ClickAt = [&](FVector2D Point)
    {
        return Overlay->OnMouseButtonDown(Geometry,
            FPointerEvent(0, Point, Point, {EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0.f, {})).IsEventHandled();
    };
    TestFalse(TEXT("The old marker location no longer accepts a click"), ClickAt(BeforePan->Click));
    TestTrue(TEXT("Clicking the moved marker selects it"), ClickAt(AfterPan->Click));
    TestEqual(TEXT("The projected marker selected the ice dragon regiment"), Field->GetSelectedRegimentCard(), uint64(2));
    Session.Playback.SetPaused(false);
    if (!TestTrue(TEXT("Render a stopped tick"), NextTick()))
        return false;
    Check(TEXT("Stopping settles at the final footing immediately"), 3, FVector(500, 2000, 330));
    Check(TEXT("Stopping settles the formation marker"), 4, FVector(600, 3000, 330));

    Session.Simulation.units[1].alive = false;
    Session.Simulation.regiments[1].units.clear();
    if (!TestTrue(TEXT("Render a casualty before the next metadata refresh"), NextTick()))
        return false;
    TestFalse(TEXT("A dead dragon has no visible marker"), Location(2).IsSet());
    Session.Simulation.units[0].pose.position = {18, 2, 1.5};
    Session.Simulation.regiments[0].pose.position = {18, 2, 1.5};
    if (!TestTrue(TEXT("Render a discontinuity into low flight"), NextTick()))
        return false;
    Check(TEXT("Low-flight marker snaps with its dragon after a teleport"), 1, FVector(1800, 200, 480));
    Session.Simulation.units[0].pose.position.z = 0;
    Session.Simulation.regiments[0].pose.position.z = 0;
    if (!TestTrue(TEXT("Render the dragon landing"), NextTick()))
        return false;
    Check(TEXT("The marker follows the dragon through landing"), 1, FVector(1800, 200, 442.5));
    Field->ClearBattle();
    TestTrue(TEXT("Clearing the battle removes the marker anchors"), Field->GetRegimentCards().IsEmpty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCinematicSpellDispatchTest, "RegimentBattle.Presentation.CinematicSpellDispatch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCinematicSpellDispatchTest::RunTest(const FString&)
{
    using namespace RegimentMagicEffects;
    using battle::SpellKind;
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Field = World->SpawnActor<ARegimentBattleField>();
    auto* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if (!TestNotNull(TEXT("Battlefield"), Field) || !TestNotNull(TEXT("Particle mesh"), Sphere))
        return false;
    auto OwnedSession = MakeUnique<FRegimentBattleSession>(battle::World{}, false, battle::MarchField{},
        battle::MarchTerrain::OpenField);
    auto& Session = *OwnedSession;
    for (int32 Index = FirstDetailBatch; Index < BatchCount; ++Index)
    {
        auto* Mesh = NewFigureComponent<UInstancedStaticMeshComponent>(*Field, *Field->GetRootComponent());
        Mesh->SetStaticMesh(Sphere);
        Mesh->RegisterComponent();
        Session.MagicPulseMeshes[Index] = Mesh;
    }

    auto& Simulation = Session.Simulation;
    Simulation.tick = 100;
    auto& Caster = Simulation.units.emplace_back();
    Caster.id = {1};
    const FVector Origin(2100., -3200., 0.);
    const FVector Target = Origin + FVector(1000., 500., 12.);
    for (int32 Number = 0; Number < int32(SpellKind::Count); ++Number)
    {
        const auto Spell = static_cast<SpellKind>(Number);
        const auto Name = FString::Printf(TEXT("Spell %d"), Number);
        const auto Detail = Session.MagicPulseMeshes[DetailBatchIndex(Spell)];
        const double Phase = Spell == SpellKind::BookGraveWingedDemon ? DemonContact + .01 : .32;
        Session.MagicPulses.Reset();
        const FVector Source = Spell == SpellKind::GraveRaise ? Target - FVector(70., 30., 0.) : Origin + FVector(0., 0., 140.);
        Session.MagicPulses.Add({Source, Target, Simulation.tick, Spell, true, {}});
        Session.PostBattleTicks = Phase * PulseDuration(Spell);
        Session.PresentMagicEffects(Origin);
        if (Spell == SpellKind::BookFireWall || Spell == SpellKind::BookNatureForest ||
            Spell == SpellKind::BookWolfBlizzard)
        {
            TestEqual(Name + TEXT(" leaves the cast site to its persistent area presentation"), Detail->GetInstanceCount(), 0);
            continue;
        }
        FTransform Particle;
        if (TestTrue(Name + TEXT(" presents detail geometry in its palette"), Detail->GetInstanceCount() > 0) &&
            TestTrue(Name + TEXT(" has a world transform"), Detail->GetInstanceTransform(0, Particle, true)))
            TestTrue(Name + TEXT(" resolves at the stored cast site"), FVector::Dist(Particle.GetLocation(), Target) < 280.);
    }

    Session.MagicPulses.Reset();
    Session.PostBattleTicks = 0.;
    const struct { SpellKind Spell; battle::SpellCircle Circle; } CastingModes[] = {
        {SpellKind::BookFirePillar, battle::SpellCircle::Power},
        {SpellKind::BookGraveWingedDemon, battle::SpellCircle::Death},
        {SpellKind::BookTimeLoop, battle::SpellCircle::None},
    };
    for (const auto& Entry : CastingModes)
    {
        Simulation.magic_casts = {{.caster = Caster.id, .spell = Entry.Spell,
            .due_tick = Simulation.tick + battle::MagicWindupTicks / 2, .location = {10.f, 5.f, 0.f},
            .circle = Entry.Circle}};
        Session.PresentMagicEffects(Origin);
        TestTrue(TEXT("Power, Death and Time casts gather detail through the live windup path"),
            Session.MagicPulseMeshes[DetailBatchIndex(Entry.Spell)]->GetInstanceCount() > 0);
    }
    Simulation.magic_casts.clear();
    Session.PresentMagicEffects(Origin);
    for (int32 Index = FirstDetailBatch; Index < BatchCount; ++Index)
        TestEqual(TEXT("An idle battlefield clears detail instances"), Session.MagicPulseMeshes[Index]->GetInstanceCount(), 0);

    auto* DemonMesh = NewFigureComponent<UInstancedStaticMeshComponent>(*Field, *Field->GetRootComponent());
    DemonMesh->SetStaticMesh(Sphere);
    DemonMesh->RegisterComponent();
    Session.MagicPulseMeshes[DemonBodyBatch] = DemonMesh;
    constexpr auto DemonSpell = SpellKind::BookGraveWingedDemon;
    auto* DemonEffects = NewFigureComponent<UInstancedStaticMeshComponent>(*Field, *Field->GetRootComponent());
    DemonEffects->SetStaticMesh(Sphere);
    DemonEffects->RegisterComponent();
    Session.MagicPulseMeshes[BatchIndex(DemonSpell)] = DemonEffects;
    constexpr battle::Tick Summon = 100;
    const auto CasterId = Caster.id;
    auto& Victim = Simulation.units.emplace_back();
    Victim.id = {2};
    Victim.alive = true;
    Victim.pose.position = {10.f, 0.f, 0.f};
    Simulation.magic_casts = {{.caster = CasterId, .spell = DemonSpell, .due_tick = Summon, .selected_unit = Victim.id}};
    const auto PresentDemon = [&](battle::Tick Tick, FTransform& Pose)
    {
        Simulation.tick = Tick;
        Session.PresentMagicEffects(Origin);
        return DemonMesh->GetInstanceTransform(0, Pose, true);
    };
    constexpr battle::Tick Contact = Summon + battle::WingedDemonContactDelayTicks;
    FTransform BeforeMove, AfterMove, ContactPose, Recovery;
    TestTrue(TEXT("The demon is visible during the simulation's dive"), PresentDemon(Contact - 6, BeforeMove));
    Victim.pose.position.x += 4.f;
    TestTrue(TEXT("The demon follows a moving victim"), PresentDemon(Contact - 5, AfterMove));
    TestTrue(TEXT("The dive follows the victim's movement"), AfterMove.GetLocation().X - BeforeMove.GetLocation().X > 300.);
    const auto* Sparks = Session.MagicPulseMeshes[DetailBatchIndex(DemonSpell)].Get();
    TestEqual(TEXT("Contact sparks wait for the real hit"), Sparks->GetInstanceCount(), 0);
    Victim.pose.position.x += 4.f;
    const FVector ContactChest = Session.WorldLocation(Victim.pose.position, Origin) + FVector(0., 0., 90.);
    Simulation.tick = Contact;
    Simulation.magic_casts.front().due_tick = 0;
    Simulation.events = {{{1}, Contact, battle::EventKind::SpellResolved, CasterId, Victim.id, {},
        0.f, "spell succeeded", Summon, true}};
    Simulation.events.front().aim_point = Victim.pose.position;
    Session.RecordCombatEvents(*World, Origin, Origin, false);
    TestTrue(TEXT("The demon is visible on the hit event's first frame"), PresentDemon(Contact, ContactPose));
    TestTrue(TEXT("The rake meets the victim at its current position"),
        FVector::Dist(ContactPose.GetLocation(), ContactChest) < 10.);
    TestTrue(TEXT("The first contact frame displays impact sparks"), Sparks->GetInstanceCount() > 0);
    TestTrue(TEXT("The hit emits a burst at the target"), DemonEffects->GetInstanceCount() > 0);
    Victim.pose.position.x += 12.f;
    TestTrue(TEXT("The demon remains visible in recovery"), PresentDemon(Contact + 2, Recovery));
    TestTrue(TEXT("Recovery stays anchored to the point of contact"),
        FVector::Dist(Recovery.GetLocation(), ContactChest) < 100.);

    constexpr battle::Tick SecondSummon = Contact + 20;
    constexpr battle::Tick Miss = SecondSummon + battle::WingedDemonContactDelayTicks;
    Simulation.magic_casts.front().due_tick = SecondSummon;
    TestTrue(TEXT("The second demon is already visible before the failed contact"), PresentDemon(Miss - 1, BeforeMove));
    Simulation.tick = Miss;
    Simulation.magic_casts.front().due_tick = 0;
    Simulation.events = {{{2}, Miss, battle::EventKind::SpellResolved, CasterId, {}, {},
        0.f, "spell failed", SecondSummon, false}};
    Simulation.events.front().aim_point = Victim.pose.position;
    Session.RecordCombatEvents(*World, Origin, Origin, false);
    TestTrue(TEXT("A failed contact keeps the demon visible"), PresentDemon(Miss, ContactPose));
    TestEqual(TEXT("A failed contact emits no hit burst"), DemonEffects->GetInstanceCount(), 0);
    TestTrue(TEXT("The demon climbs away after failing to hit"), PresentDemon(Miss + 5, Recovery) &&
        Recovery.GetLocation().Z > ContactPose.GetLocation().Z + 30.);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFireWallLifecycleTest, "RegimentBattle.Presentation.FireWallLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFireWallLifecycleTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Field = World->SpawnActor<ARegimentBattleField>();
    if (!TestNotNull(TEXT("Battlefield actor"), Field))
        return false;
    const FVector Origin(2100., -3200., 0.);
    Field->SetActorLocation(Origin);
    Field->Session.Reset(new FRegimentBattleSession({}, false, {}, battle::MarchTerrain::OpenField));
    auto& Session = *Field->Session;
    auto& Simulation = Session.Simulation;
    Simulation.tick = 100;
    const auto Present = [&]() { Session.PresentAreaSpells(*Field, Origin); };
    const auto Visible = [&](const TCHAR* Tag)
    {
        TArray<UPrimitiveComponent*> Components;
        Field->GetComponents(Components);
        Components.RemoveAll([&](const auto* Component)
        {
            return !Component->IsVisible() || !Component->ComponentHasTag(FName(Tag));
        });
        return Components;
    };

    Present();
    TestTrue(TEXT("A fresh battlefield has no fire-wall sprites"), Visible(TEXT("SpellFlame")).IsEmpty());
    const battle::MagicEffectState Wall{.caster = {1}, .spell = battle::SpellKind::BookFireWall,
        .location = {27.f, -11.f, 0.f}};
    const FVector Site = Origin + FVector(2700., -1100., 0.);
    Simulation.magic_effects = {Wall};
    Present();
    const auto Flames = Visible(TEXT("SpellFlame"));
    TestTrue(TEXT("The active spell renders a textured wall"), Flames.Num() > 0);
    TestTrue(TEXT("Smoke and embers rise above the burning wall"),
        !Visible(TEXT("SpellSmoke")).IsEmpty() && !Visible(TEXT("SpellEmbers")).IsEmpty());
    for (double Sign : {-1., 1.})
        TestTrue(TEXT("Flames cover both ends of a ten-metre wall"), Flames.ContainsByPredicate([&](const auto* Flame)
        {
            const FVector Offset = Flame->GetComponentLocation() - Site;
            return Sign * Offset.X > 420. && FMath::Abs(Offset.Y) <= 100.;
        }));

    Simulation.magic_effects.clear();
    Present();
    TestTrue(TEXT("Removing a one-frame wall clears all its layers"),
        Visible(TEXT("SpellFlame")).IsEmpty() && Visible(TEXT("SpellSmoke")).IsEmpty() &&
        Visible(TEXT("SpellEmbers")).IsEmpty());

    Simulation.magic_effects = {Wall};
    Simulation.magic_effects.front().expires_tick = 101;
    Present();
    TestTrue(TEXT("A timed wall renders before its deadline"), !Visible(TEXT("SpellFlame")).IsEmpty());
    Simulation.tick = 101;
    Present();
    TestTrue(TEXT("A timed wall disappears at its deadline"), Visible(TEXT("SpellFlame")).IsEmpty());

    Simulation.magic_effects = {Wall};
    Present();
    Simulation.outcome = battle::BattleOutcome::Draw;
    Present();
    TestTrue(TEXT("Battle outcome extinguishes a wall whose upkeep can no longer run"), Visible(TEXT("SpellFlame")).IsEmpty());

    Simulation.outcome = battle::BattleOutcome::Running;
    auto& Effect = Simulation.magic_effects.front();
    Effect.spell = battle::SpellKind::BookWolfBlizzard;
    Present();
    const auto Storm = Visible(TEXT("SpellStorm"));
    const auto Snow = Visible(TEXT("SpellSnow"));
    TestTrue(TEXT("The blizzard covers ground and is filled with snow"), !Storm.IsEmpty() && !Snow.IsEmpty());
    for (double X : {-610., 0., 610.})
        for (double Y : {-430., 0., 430.})
            TestTrue(TEXT("Dense mist reaches every part of the 16 by 12 metre footprint"),
                Storm.ContainsByPredicate([&](const auto* Fog)
                { return FVector::Dist2D(Fog->GetComponentLocation(), Site + FVector(X, Y, 0.)) < 240.; }));
    if (!Snow.IsEmpty())
    {
        const auto* Flurry = Snow[0];
        const FVector Before = Flurry->GetComponentLocation();
        Session.Playback.SetPaused(true);
        Session.Playback.AddTime(.032);
        Present();
        TestTrue(TEXT("With the presentation clock frozen, snow stays in place"), Before.Equals(Flurry->GetComponentLocation()));
        Session.Playback.SetPaused(false);
        ++Simulation.tick;
        Present();
        TestFalse(TEXT("Snow travels as the battle clock advances"), Before.Equals(Flurry->GetComponentLocation()));
    }
    const int32 ActiveStormCount = Visible(TEXT("SpellStorm")).Num();
    const int32 ActiveSnowCount = Visible(TEXT("SpellSnow")).Num();
    auto FailedBlizzard = Simulation.magic_effects.front();
    FailedBlizzard.unit = {1048588};
    FailedBlizzard.result = -1;
    FailedBlizzard.location.x += 40.f;
    Simulation.magic_effects.push_back(FailedBlizzard);
    Present();
    TestTrue(TEXT("A personal blizzard backfire adds no second storm or snow layer"),
        Visible(TEXT("SpellStorm")).Num() == ActiveStormCount &&
        Visible(TEXT("SpellSnow")).Num() == ActiveSnowCount);
    Simulation.magic_effects.pop_back();
    Simulation.magic_effects.front().spell = battle::SpellKind::BookNatureForest;
    Simulation.magic_effects.front().location.z = 24.f;
    Simulation.magic_effects.front().circle = battle::SpellCircle::Power;
    Present();
    TestTrue(TEXT("The blizzard clears when the effect is removed"), Visible(TEXT("SpellStorm")).IsEmpty());
    Simulation.tick += 20;
    Present();
    const auto Grove = Visible(TEXT("SpellGrove"));
    for (const auto* Tree : Grove)
        TestTrue(TEXT("Power grove roots ignore the elevation of the aim point"),
            FMath::Abs(Tree->Bounds.Origin.Z - Tree->Bounds.BoxExtent.Z - Origin.Z) < 5.);
    TestTrue(TEXT("The grove grows textured trees and undergrowth"), Grove.Num() >= 4 &&
        Grove.ContainsByPredicate([](const auto* Component)
        {
            const auto* Mesh = Cast<UStaticMeshComponent>(Component);
            return Mesh && Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetFName() == TEXT("HazelShrub");
        }));
    TestTrue(TEXT("The grove has airborne pollen"), !Visible(TEXT("SpellPollen")).IsEmpty());
    Simulation.magic_effects.clear();
    Simulation.tick += 18;
    Present();
    TestTrue(TEXT("The grove and its pollen clear after expiry"),
        Visible(TEXT("SpellGrove")).IsEmpty() && Visible(TEXT("SpellPollen")).IsEmpty());

    Session.DragonBreaths.Add({{1}, EDragonBreath::Fire, Site + FVector(0, 0, 300.),
        Site + FVector(1400., 0, 100.), Simulation.tick - 6, Simulation.tick - 1});
    Session.PresentDragonBreaths(*Field, nullptr);
    TestTrue(TEXT("The breath pool is separate from fire-wall sprites"), !Visible(TEXT("DragonBreathSprite")).IsEmpty());
    TArray<UActorComponent*> Owned;
    for (auto* Component : Field->GetInstanceComponents())
        if (Component->ComponentHasTag(TEXT("SpellFlame")) || Component->ComponentHasTag(TEXT("SpellStorm")) ||
            Component->ComponentHasTag(TEXT("SpellGrove")) || Component->ComponentHasTag(TEXT("DragonBreathSprite")))
            Owned.Add(Component);
    for (auto& Handle : Session.ArrowFlameVisuals)
    {
        auto* Flame = NewFigureComponent<UInstancedStaticMeshComponent>(*Field, *Field->GetRootComponent());
        Flame->RegisterComponent();
        Handle = Flame;
        Owned.Add(Flame);
    }
    Field->ClearBattle();
    for (auto* Component : Owned)
    {
        TestFalse(TEXT("Battle teardown unregisters the effect component"), Component->IsRegistered());
        TestFalse(TEXT("Battle teardown removes the effect from its owner"), Field->GetInstanceComponents().Contains(Component));
    }
    return !HasAnyErrors();
}

struct FRegimentCrisisAutomationFixture
{
    static constexpr battle::RegimentId Hostiles{MissionRegimentsPerTeam + 2};
    UWorld* World = nullptr;
    ARegimentBattleField* Field = nullptr;
    APlayerController* Controller = nullptr;

    ~FRegimentCrisisAutomationFixture()
    {
        if (World)
            World->DestroyWorld(false);
    }

    bool Start()
    {
        World = UWorld::CreateWorld(EWorldType::Game, false);
        if (!World)
            return false;
        Field = World->SpawnActor<ARegimentBattleField>();
        Controller = World->SpawnActor<APlayerController>();
        if (!Field || !Controller)
            return false;
        World->AddController(Controller);
        Controller->SetAsLocalPlayerController();
        Controller->bShowMouseCursor = true;

        battle::World Simulation;
        auto& Defenders = Simulation.regiments.emplace_back();
        Defenders.id = {1};
        Defenders.name = "North Company";
        Defenders.units = {{11}, {12}};
        Defenders.initial_count = 2;
        Defenders.formation.shape = battle::FormationShape::Square;
        Defenders.morale = .35f;
        auto& Attackers = Simulation.regiments.emplace_back();
        Attackers.id = Hostiles;
        Attackers.team = 1;
        Attackers.units = {{21}};
        Attackers.initial_count = 1;
        for (const auto Id : {11u, 12u, 21u})
        {
            auto& Unit = Simulation.units.emplace_back();
            Unit.id = {Id};
            Unit.regiment = Id == 21 ? Hostiles : battle::RegimentId{1};
            Unit.pose.position.x = Id == 21 ? 6.f : float(Id - 11);
        }
        Simulation.officers.push_back({.id = {1}, .unit = {11}});
        Simulation.officers.push_back({.id = {2}, .unit = {21}});
        Field->Session.Reset(new FRegimentBattleSession(MoveTemp(Simulation), false, {}, battle::MarchTerrain::OpenField));
        Field->Session->Opening.Reset();
        Field->Session->HistoricalFigures.Init(ERegimentHistoricalFigure::None, 3);
        return true;
    }

    FRegimentBattleSession& Session() const { return *Field->Session; }
    FVector Origin() const { return Field->GetBattleOrigin(); }

    UMaterialInterface* SetStandardTestPaint() const
    {
        auto* Base = UMaterial::GetDefaultMaterial(MD_Surface);
        Field->BlueFigureMaterial = UMaterialInstanceDynamic::Create(Base, Field);
        Field->BlueMarkerMaterial = UMaterialInstanceDynamic::Create(Base, Field);
        return Field->BlueFigureMaterial.Get();
    }

    void PrepareStandardInput()
    {
        Controller->PlayerInput = NewObject<UPlayerInput>(Controller);
        auto& Simulation = Session().Simulation;
        Simulation.tick = 20;
        Simulation.controlled = {11};
        Simulation.units[0].control = battle::ControlMode::PlayerControlled;
        Simulation.units[1].alive = false;
        Simulation.units[1].control = battle::ControlMode::Dead;
        Simulation.officers[0].role = 2;
        Simulation.officers.push_back({.id = {3}, .unit = {12}, .role = 3});
        Session().OfficerUnits.Add(12, ECommandFigure::Standard);
        Simulation.regiments[1].name = "South Company";
        Simulation.regiment_standards.push_back({
            .original_bearer = {12}, .owner = {1}, .position = {1.f, 0.f, 0.f}, .pickup_tick = 19});
        Field->OfficerHudState.bActive = true;
    }

    void SampleInput(const FRegimentOfficerSettings& Bindings, bool bFocused = true)
    {
        Controller->PlayerInput->ProcessInputStack({}, 1.f / 60.f, false);
        Field->ProcessOfficerInput(Controller, Bindings, bFocused);
    }

    bool PublishThrough(battle::Tick Tick) const
    {
        for (;; ++Session().Simulation.tick)
        {
            if (!Field->PresentFrame())
                return false;
            if (Session().Simulation.tick >= Tick)
                return true;
        }
    }
};

namespace
{
TSharedPtr<SWidget> FindCrisisWidget(const TSharedRef<SWidget>& Root, FName Tag)
{
    if (Root->GetTag() == Tag)
        return Root;
    FChildren* Children = Root->GetAllChildren();
    for (int32 Index = 0; Index < Children->Num(); ++Index)
        if (const auto Match = FindCrisisWidget(Children->GetChildAt(Index), Tag))
            return Match;
    return {};
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCrisisSessionFeedbackTest, "RegimentBattle.Crises.SessionFeedback",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCrisisSessionFeedbackTest::RunTest(const FString&)
{
    FRegimentCrisisAutomationFixture Setup;
    if (!TestTrue(TEXT("Create the test battle session"), Setup.Start()))
        return false;
    const auto Hud = SNew(SRegimentBattleHud).Field(Setup.Field);
    const auto Card = FindCrisisWidget(Hud, TEXT("BattleCrisisCard"));
    const auto Name = FindCrisisWidget(Hud, TEXT("BattleCrisisRegiment"));
    const auto Detail = FindCrisisWidget(Hud, TEXT("BattleCrisisDetail"));
    const auto Destination = FindCrisisWidget(Hud, TEXT("BattleCrisisDestination"));
    if (!TestTrue(TEXT("The battle HUD includes the actual crisis card, friendly name, detail and destination"),
        Card && Name && Detail && Destination))
        return false;

    const auto Visible = [&] { Hud->SlatePrepass(); return Card->GetVisibility().IsVisible(); };
    const auto Text = [](const TSharedPtr<SWidget>& Row) { return StaticCastSharedPtr<STextBlock>(Row)->GetText(); };
    TestTrue(TEXT("Present confirmed distress"), Setup.PublishThrough(30));
    TestTrue(TEXT("A real nearby threat shows in the battle HUD"), Visible());
    TestEqual(TEXT("The card names the actual allied regiment"), Text(Name).ToString(), FString(TEXT("North Company")));
    TestFalse(TEXT("The player can locate the crisis"), Text(Destination).IsEmpty());
    const FText Danger = Text(Detail);
    TestFalse(TEXT("The card explains the risk"), Danger.IsEmpty());

    Setup.Session().Playback.SetPaused(true);
    TestTrue(TEXT("A redraw of the same paused tick succeeds"), Setup.PublishThrough(30));
    TestTrue(TEXT("Pausing preserves the current crisis"), Visible() && Text(Detail).EqualTo(Danger));
    Setup.Session().Playback.SetPaused(false);

    Setup.Session().Simulation.units[2].pose.position.x = 100.f;
    Setup.Session().Simulation.regiments[0].morale = .9f;
    TestTrue(TEXT("Present sustained recovery"), Setup.PublishThrough(100));
    TestTrue(TEXT("Recovery replaces the risk with a short factual outcome"),
        Visible() && !Text(Detail).IsEmpty() && !Text(Detail).EqualTo(Danger));
    TestTrue(TEXT("Present normal expiry"), Setup.PublishThrough(185));
    TestTrue(TEXT("The published outcome clears itself on simulation ticks"), Setup.Field->GetBattleCrisisCard() == nullptr);
    TestFalse(TEXT("The card collapses in the Slate layout when the outcome expires"), Visible());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentStandardPickupInputTest, "RegimentBattle.Standards.PickupInput",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentStandardPickupInputTest::RunTest(const FString&)
{
    FRegimentCrisisAutomationFixture Setup;
    if (!TestTrue(TEXT("Create a battle with a possessed officer"), Setup.Start()))
        return false;
    Setup.PrepareStandardInput();
    auto& Session = Setup.Session();
    auto& Standards = Session.Simulation.regiment_standards;
    auto& Actor = Session.Simulation.units[0];
    FRegimentOfficerSettings Bindings;
    const auto Key = [&](const FKey& Button, EInputEvent Edge)
    {
        Setup.Controller->PlayerInput->InputKey(FInputKeyEventArgs::CreateSimulated(Button, Edge,
            Edge == IE_Released ? 0.f : 1.f, 0, INPUTDEVICEID_NONE));
        Setup.SampleInput(Bindings);
    };
    const auto SubmittedPickup = [&]
    {
        return Session.PendingCommands.size() == 1 &&
            Session.PendingCommands.front().command.kind == battle::CommandKind::PickUpStandard &&
            Session.PendingCommands.front().command.unit == battle::UnitId{11} &&
            Session.PendingCommands.front().command.target == battle::UnitId{12};
    };
    Setup.Controller->bShowMouseCursor = false;
    Key(EKeys::P, IE_Pressed);
    TestTrue(TEXT("Default P submits one physical pickup from the possessed officer"), SubmittedPickup());
    Session.PendingCommands.clear();
    Key(EKeys::P, IE_Released);
    Actor.pose.position.x = -5.f;
    Key(EKeys::P, IE_Pressed);
    TestTrue(TEXT("P cannot submit a pickup outside the core's reach"), Session.PendingCommands.empty());
    Key(EKeys::P, IE_Released);
    Actor.pose.position.x = 0.f;
    const auto Hud = SNew(SRegimentBattleHud).Field(Setup.Field);
    const auto Button = StaticCastSharedPtr<SButton>(FindCrisisWidget(Hud, TEXT("RegimentStandardPickup")));
    if (!TestTrue(TEXT("The real Slate HUD supplies a dedicated pickup button"), Button.IsValid()))
        return false;
    Hud->SlatePrepass();
    TestFalse(TEXT("Direct control shows the shortcut without a clickable action"), Button->GetVisibility().IsVisible());
    Setup.Controller->bShowMouseCursor = true;
    Hud->SlatePrepass();
    TestTrue(TEXT("The contextual button becomes clickable in cursor mode"), Button->GetVisibility().IsVisible());
    TestFalse(TEXT("The button does not take keyboard focus"), Button->SupportsKeyboardFocus());
    TestEqual(TEXT("An unclaimed friendly standard names its original regiment"),
        Setup.Field->GetStandardPickupOffer().Label.ToString(), FString(TEXT("Поднять знамя · North Company")));
    Standards.front().capturing_team = 1;
    TestEqual(TEXT("The friendly player can return a former trophy"),
        Setup.Field->GetStandardPickupOffer().Label.ToString(), FString(TEXT("Вернуть знамя · North Company")));
    Standards.front().capturing_team.reset();
    const FVector2D Point(12, 12);
    const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(240, 30), FSlateLayoutTransform());
    const FPointerEvent Down(0, Point, Point, {EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0.f, {});
    const FPointerEvent Up(0, Point, Point, {}, EKeys::LeftMouseButton, 0.f, {});
    Button->OnMouseEnter(Geometry, Down);
    Button->OnMouseButtonDown(Geometry, Down);
    Actor.pose.position.x = -5.f;
    Standards.push_back({.original_bearer = {21}, .owner = FRegimentCrisisAutomationFixture::Hostiles,
        .owner_team = 1, .position = {-5.f, 0.f, 0.f}, .pickup_tick = 19});
    TestEqual(TEXT("A nearby hostile standard offers capture and names its owner"),
        Setup.Field->GetStandardPickupOffer().Label.ToString(), FString(TEXT("Захватить знамя · South Company")));
    Button->OnMouseButtonUp(Geometry, Up);
    TestTrue(TEXT("Releasing a stale click cannot pick up a different standard"), Session.PendingCommands.empty());
    Standards.pop_back();
    Actor.pose.position.x = 0.f;
    Button->OnMouseButtonDown(Geometry, Down);
    Button->OnMouseButtonUp(Geometry, Up);
    TestTrue(TEXT("Click submits the same actor and original bearer as P"), SubmittedPickup());
    Session.PendingCommands.clear();

    FMissionPreset Preset;
    Preset.Tutorial = ERegimentTutorial::Infantry;
    Session.MissionProgress.Emplace(Preset, Session.Simulation);
    Standards.push_back({.original_bearer = {21}, .owner = FRegimentCrisisAutomationFixture::Hostiles,
        .owner_team = 1, .position = {.25f, 0.f, 0.f}, .pickup_tick = 19});
    TestTrue(TEXT("The enemy owner is hidden by the active tutorial"),
        Session.MissionProgress->HidesRegiment(FRegimentCrisisAutomationFixture::Hostiles));
    TestEqual(TEXT("A nearer hidden standard does not mask the visible offer"),
        Setup.Field->GetStandardPickupOffer().Bearer, uint64(12));
    Button->OnMouseButtonDown(Geometry, Down);
    Button->OnMouseButtonUp(Geometry, Up);
    TestTrue(TEXT("The click selects the visible standard when a hidden standard is closer"), SubmittedPickup());
    Session.PendingCommands.clear();
    Setup.Controller->bShowMouseCursor = false;
    Key(EKeys::P, IE_Pressed);
    TestTrue(TEXT("The shortcut selects the visible standard when a hidden standard is closer"), SubmittedPickup());
    Session.PendingCommands.clear();
    Key(EKeys::P, IE_Released);
    Standards.pop_back();
    Session.MissionProgress.Reset();

    using Action = ERegimentOfficerInputAction;
    for (int32 Index = 0; Index < FRegimentOfficerSettings::ActionCount; ++Index)
        if (Bindings.Key(Action(Index)) == EKeys::P)
            TestTrue(TEXT("The standard shortcut can be rebound"), Bindings.Bind(Action(Index), EKeys::F12));
    Setup.Controller->bShowMouseCursor = false;
    Key(EKeys::P, IE_Pressed);
    TestTrue(TEXT("P respects the rebind"), Session.PendingCommands.empty());
    Key(EKeys::P, IE_Released);
    Key(EKeys::F12, IE_Pressed);
    TestTrue(TEXT("The new shortcut uses the same validated pickup action"), SubmittedPickup());
    Session.PendingCommands.clear();
    Key(EKeys::F12, IE_Released);
    Standards.front().carrier = {21};
    Key(EKeys::F12, IE_Pressed);
    TestTrue(TEXT("A carried standard cannot be picked up again"), Session.PendingCommands.empty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentStandardPresentationTest, "RegimentBattle.Standards.Presentation",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentStandardPresentationTest::RunTest(const FString&)
{
    FRegimentCrisisAutomationFixture Setup;
    if (!TestTrue(TEXT("Create a battle with a dropped standard"), Setup.Start()))
        return false;
    Setup.PrepareStandardInput();
    auto& Session = Setup.Session();
    Session.bPerfFullDetail = true;
    const auto* OriginalPaint = Setup.SetStandardTestPaint();
    auto& Simulation = Session.Simulation;
    auto& Standard = Simulation.regiment_standards.front();
    const auto Mesh = [&] { return Session.FallenFieldStandards.Find(ERegimentFieldStandard::Generic); };
    TestTrue(TEXT("Present the standard after its bearer falls"), Setup.PublishThrough(20));
    if (!TestTrue(TEXT("The battle renders the physical standard as a field batch"),
        Mesh() && Mesh()->Components[0].IsValid()))
        return false;
    const auto Transform = [&]
    {
        FTransform Pose;
        TestTrue(TEXT("There is one visible owner's standard"), Mesh()->Components[0]->GetInstanceCount() == 1 &&
            Mesh()->Components[0]->GetInstanceTransform(0, Pose, true));
        return Pose;
    };
    const auto Ground = Transform();
    TestTrue(TEXT("The fallen pole lies by the drop point"), FMath::Abs(Ground.GetLocation().X -
        Setup.Origin().X - 100.) < 80. && FMath::Abs(Ground.GetRotation().GetAxisZ().Z) < .15);
    TestTrue(TEXT("Fallen generic cloth keeps the original figure material"),
        Mesh()->PaintSlot != INDEX_NONE && Mesh()->Components[0]->GetMaterial(Mesh()->PaintSlot) == OriginalPaint);

    battle::BattleEvent Drop{.tick = 20, .kind = battle::EventKind::StandardDropped,
        .source = {12}, .target = {12}, .regiment = {1}, .aim_point = Standard.position};
    const FVector DropPoint = Setup.Origin() + FVector(100, 0, 0);
    Session.Notices.ObserveStandard(Simulation, Drop, DropPoint);
    Drop.kind = battle::EventKind::Died;
    Session.Notices.ObserveStaff(Simulation, Drop, Simulation.units[1], DropPoint);
    if (TestEqual(TEXT("A fallen standard supersedes the older casualty notice"), Session.Notices.GetEntries().Num(), 1))
    {
        TestEqual(TEXT("The drop notice identifies the standard's owner"),
            Session.Notices.GetEntries()[0].Actor.Name.ToString(), FString(TEXT("North Company")));
        TestEqual(TEXT("The drop notice anchors at the standard"),
            Session.Notices.GetEntries()[0].Location, DropPoint);
    }

    Standard.carrier = {21};
    Standard.capturing_team = 1;
    Simulation.units[1].alive = true;
    Simulation.units[1].control = battle::ControlMode::FormationControlled;
    TestTrue(TEXT("Present the enemy carrier and revived original bearer"), Setup.PublishThrough(21));
    const auto Carried = Transform();
    TestTrue(TEXT("The trophy stands upright at the enemy carrier"), FMath::Abs(Carried.GetLocation().X -
        Setup.Origin().X - 600.) < 80. && Carried.GetRotation().GetAxisZ().Z > .8);
    TestTrue(TEXT("The trophy retains the original side's paint batch"),
        !Mesh()->Components[1].IsValid() || Mesh()->Components[1]->GetInstanceCount() == 0);
    TestTrue(TEXT("Captured generic cloth keeps the original figure material"),
        Mesh()->PaintSlot != INDEX_NONE && Mesh()->Components[0]->GetMaterial(Mesh()->PaintSlot) == OriginalPaint);
    Drop.kind = battle::EventKind::StandardCaptured;
    Drop.source = {21};
    Session.Notices.ObserveStandard(Simulation, Drop, DropPoint);
    const auto& Capture = Session.Notices.GetEntries().Last();
    TestEqual(TEXT("The capture notice identifies the enemy carrier"), Capture.Actor.Name.ToString(), FString(TEXT("South Company")));
    TestEqual(TEXT("The capture notice still identifies the original regiment"), Capture.Target.Name.ToString(), FString(TEXT("North Company")));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCrisisMissionVisibilityTest, "RegimentBattle.Crises.MissionVisibility",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCrisisMissionVisibilityTest::RunTest(const FString&)
{
    FRegimentCrisisAutomationFixture Setup;
    if (!TestTrue(TEXT("Create the test battle session"), Setup.Start()))
        return false;
    auto& Session = Setup.Session();
    FMissionPreset Preset;
    Preset.Tutorial = ERegimentTutorial::Infantry;
    Session.MissionProgress.Emplace(Preset, Session.Simulation);
    using Fixture = FRegimentCrisisAutomationFixture;
    if (!TestTrue(TEXT("The nearby tutorial regiment is hidden separately from reserves"),
        Session.MissionProgress->HidesRegiment(Fixture::Hostiles) &&
            !Session.MissionProgress->AwaitsReserveRelease(Fixture::Hostiles)))
        return false;
    TestTrue(TEXT("Publish while the adversary is hidden"), Setup.PublishThrough(30));
    TestTrue(TEXT("Only the unrevealed enemy was in contact, so there is no alert"), Setup.Field->GetBattleCrisisCard() == nullptr);
    Session.MissionProgress.Reset();
    TestTrue(TEXT("Publish the same contact after visibility restrictions lift"), Setup.PublishThrough(55));
    TestTrue(TEXT("A visible opponent can now establish pressure"), Setup.Field->GetBattleCrisisCard() != nullptr);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCrisisPossessionSafetyTest, "RegimentBattle.Crises.PossessionSafety",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCrisisPossessionSafetyTest::RunTest(const FString&)
{
    FRegimentCrisisAutomationFixture Setup;
    if (!TestTrue(TEXT("Create the test battle session"), Setup.Start()))
        return false;
    const auto Hud = SNew(SRegimentBattleHud).Field(Setup.Field);
    const auto Button = StaticCastSharedPtr<SButton>(FindCrisisWidget(Hud, TEXT("BattleCrisisPossession")));
    if (!TestTrue(TEXT("The battle HUD supplies an ordinary Slate possession action"), Button.IsValid()))
        return false;

    auto& Session = Setup.Session();
    TestTrue(TEXT("Present confirmed distress"), Setup.PublishThrough(30));
    Hud->SlatePrepass();
    TestTrue(TEXT("A living eligible friendly officer is selectable"), Button->GetVisibility().IsVisible());
    TestFalse(TEXT("The action does not take keyboard focus"), Button->SupportsKeyboardFocus());
    const FVector2D Point(12, 12);
    const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(95, 30), FSlateLayoutTransform());
    const FPointerEvent MouseDown(0, Point, Point, {EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0.f, {});
    const FPointerEvent MouseUp(0, Point, Point, {}, EKeys::LeftMouseButton, 0.f, {});
    Button->OnMouseEnter(Geometry, MouseDown);
    const auto Press = [&] { return Button->OnMouseButtonDown(Geometry, MouseDown).IsEventHandled(); };
    const auto Release = [&] { return Button->OnMouseButtonUp(Geometry, MouseUp).IsEventHandled(); };

    TestTrue(TEXT("The button consumes a mouse press"), Press());
    Session.Simulation.units[0].alive = false;
    TestTrue(TEXT("The button consumes the release for a changed officer"), Release());
    TestTrue(TEXT("Click-time eligibility rejects a casualty even before Slate redraws"), Session.PendingCommands.empty());
    Session.Simulation.units[0].alive = true;
    TestTrue(TEXT("A new press captures the current offer"), Press());
    Setup.Controller->bShowMouseCursor = false;
    TestTrue(TEXT("The prior press can complete without issuing a command"), Release());
    TestTrue(TEXT("The action does not accept a captured-mouse click"), Session.PendingCommands.empty());
    Setup.Controller->bShowMouseCursor = true;
    TestTrue(TEXT("Press before the published threat changes"), Press());
    Session.Simulation.units[2].pose.position.x = 100.f;
    TestTrue(TEXT("Publish the first tick of lost contact before the next observer sample"), Setup.PublishThrough(31));
    TestTrue(TEXT("The regular observer sample still advertises the previous offer"), Setup.Field->CanUseBattleCrisisAction());
    TestTrue(TEXT("The stale press is handled on release"), Release());
    TestTrue(TEXT("The prior offer cannot activate on the first tick without contact"), Session.PendingCommands.empty());

    TestTrue(TEXT("Wait for the next regular sample to remove the action"), Setup.PublishThrough(35));
    Session.Simulation.units[2].pose.position.x = 6.f;
    TestTrue(TEXT("Publish restored pressure"), Setup.PublishThrough(40));
    Hud->SlatePrepass();
    TestTrue(TEXT("Press the fresh action"), Press());
    TestTrue(TEXT("The fresh button release is handled"), Release());
    if (TestEqual(TEXT("The ordinary pipeline queues one voluntary switch"), Session.PendingCommands.size(), size_t(1)))
    {
        const auto& Command = Session.PendingCommands.front().command;
        TestTrue(TEXT("The switch names the exact allied officer and changes no immediate state"),
            Command.kind == battle::CommandKind::AcquireControl && Command.unit == battle::UnitId{11} &&
                !Session.Simulation.controlled);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCommandDeskTest, "RegimentBattle.Presentation.CommandDesk",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCommandDeskTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!World)
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Field = World->SpawnActor<ARegimentBattleField>();
    FMissionPreset Preset;
    Preset.Roster = MakeDefaultMissionRoster();
    const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field);
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
    if (!Field || !Created || !Created.value.command_state)
        return false;
    Field->Session.Reset(new FRegimentBattleSession(std::move(Created.value), false, {}, battle::MarchTerrain::OpenField));
    auto& Session = *Field->Session;
    auto& Simulation = Session.Simulation;
    Session.Opening.Reset();
    TOptional<bool> LocatedButtonEnabled;
    const auto Locate = [&](const auto& Self, const FArrangedWidget& Widget, const FString& Caption) -> TOptional<FSlateRect>
    {
        if (Widget.Widget->GetType() == FName(TEXT("STextBlock")) &&
            StaticCastSharedRef<STextBlock>(Widget.Widget)->GetText().ToString().Contains(Caption))
            return Widget.Geometry.GetLayoutBoundingRect();
        FArrangedChildren Children(EVisibility::Visible);
        Widget.Widget->ArrangeChildren(Widget.Geometry, Children);
        for (int32 Index = 0; Index < Children.Num(); ++Index)
            if (const auto Found = Self(Self, Children[Index], Caption))
            {
                if (Widget.Widget->GetType() == FName(TEXT("SButton")))
                    LocatedButtonEnabled = Widget.Widget->IsEnabled();
                return Found;
            }
        return {};
    };
    const auto View = FGeometry::MakeRoot(FVector2D(1920, 1080), FSlateLayoutTransform(720.f / 1080.f));
    auto& Front = Simulation.regiments.front();
    Front.morale = .83f;
    Front.fatigue = .17f;
    Field->RefreshRegimentCards();
    const auto Overview = SNew(SRegimentBattleHud).Field(Field);
    Overview->SlatePrepass();
    const auto Morale = Locate(Locate, FArrangedWidget(Overview, View), TEXT("83%"));
    const auto Fatigue = Locate(Locate, FArrangedWidget(Overview, View), TEXT("17%"));
    TestTrue(TEXT("Selected morale and fatigue have separately readable values in the narrow dock"),
        Morale && Fatigue && Morale->Right < Fatigue->Left && Fatigue->Right <= 1280 && Morale->Left > 970);
    Field->OpenOfficerPicker();
    const auto Entries = Field->GetDecisionEntries();
    const auto* General = Entries.FindByPredicate([](const auto& Entry) { return !Entry.Team && Entry.bGeneral; });
    if (!TestTrue(TEXT("The test army has an eligible general"), General && Field->CanPossessOfficer(General->Node)))
        return false;
    const auto Officer = battle::UnitId{General->Commander};
    const auto Picker = SNew(SRegimentOfficerPicker).Field(Field);
    Picker->Tick(View, 0., 0.f);
    Picker->SlatePrepass();
    const auto Click = [](const TSharedRef<SWidget>& Root, FName Tag)
    {
        const auto Button = StaticCastSharedPtr<SButton>(FindCrisisWidget(Root, Tag));
        if (!Button || !Button->IsEnabled() || !Button->GetVisibility().IsVisible())
            return false;
        const FVector2D Point(12, 12);
        const auto Geometry = FGeometry::MakeRoot(FVector2D(240, 40), FSlateLayoutTransform());
        const FPointerEvent Down(0, Point, Point, {EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0.f, {});
        const FPointerEvent Up(0, Point, Point, {}, EKeys::LeftMouseButton, 0.f, {});
        Button->OnMouseEnter(Geometry, Down);
        return Button->OnMouseButtonDown(Geometry, Down).IsEventHandled() &&
            Button->OnMouseButtonUp(Geometry, Up).IsEventHandled();
    };
    TestTrue(TEXT("One action in the picker queues the friendly general"),
        Click(Picker, TEXT("PossessArmyCommander")) &&
        RegimentOfficerOrders::PendingOfficer(Simulation, Session.PendingCommands) == Officer);
    Field->CloseOfficerPicker();
    Session.PendingCommands.clear();
    if (battle::AcquireControl(Simulation, Officer) != battle::Status::Ok)
        return false;

    using Sector = battle::command::SectorRole;
    const auto SetGroupRole = [&](Sector Role)
    {
        for (auto& Node : Simulation.command_state->hierarchy.nodes)
            if (!Node.team && Node.level == battle::command::Level::Group)
                Node.sector_role = Role;
        Simulation.tick += 6;
        Field->UpdateOfficerCamera(0.f);
    };
    SetGroupRole(Sector::MainBody);
    Field->OfficerInput.bCommandsOpen = true;
    auto& State = Field->OfficerHudState;
    using O = ERegimentPlayerOrder;
    TestTrue(TEXT("The actual army officer has no selected regiment or local signal"),
        State.CommandTier == 3 && !Field->GetSelectedRegimentCard() && !State.bAdditionalRegiments &&
        State.SignalStatus.IsEmpty() && State.SignalWarning.IsEmpty() && State.Regiment.IsEmpty());
    Field->SelectRegimentCard(3, false);
    TestFalse(TEXT("Selecting a regiment card cannot redirect army orders"), bool(Field->GetSelectedRegimentCard()));
    for (const auto Action : {O::NextRegiment, O::Maneuver, O::Hold, O::Follow, O::Line, O::FireSector,
        O::MeleeAssault, O::GroupLine, O::GroupManeuver, O::Pace})
    {
        TestFalse(TEXT("No direct orders for the general"), Field->IsOfficerOrderVisible(Action));
        Field->IssueOfficerOrder(Action);
    }
    TestTrue(TEXT("Old shortcuts cannot queue a local order or begin targeting"),
        !Session.PlotOrder && Session.PendingCommands.empty() && !Field->GetSelectedRegimentCard());
    Field->CancelOfficerTarget();
    Field->OfficerInput.bCommandsOpen = true;
    Session.PendingCommands.clear();
    const auto Hud = SNew(SRegimentBattleHud).Field(Field);
    const auto OnDesk = [&](const FString& Caption)
    {
        LocatedButtonEnabled.Reset();
        Hud->SlatePrepass();
        const auto Rect = Locate(Locate, FArrangedWidget(Hud, View), Caption);
        return Rect && Rect->Left > 0 && Rect->Right <= 505 && Rect->Top >= 45 &&
            Rect->Bottom <= 560 && Rect->Right > Rect->Left && Rect->Bottom > Rect->Top;
    };
    for (const auto* Action : {TEXT("Всем группам выдвинуться"), TEXT("Назначить главный удар"),
        TEXT("Группе выйти на рубеж"), TEXT("Группе оборонять сектор"), TEXT("Группе отойти"),
        TEXT("Усилить участок резервом"), TEXT("Группе держать позиции"), TEXT("Группе атаковать ближайшего"),
        TEXT("Фланги и группы"), TEXT("Штаб ожидает приказа")})
        TestTrue(FString::Printf(TEXT("Visible above the officer strip without scrolling: %s"), Action), OnDesk(Action));
    for (const auto* Label : {TEXT("Переместить полк"), TEXT("Выбранный полк"), TEXT("Следующий полк"),
        TEXT("полков доступно"), TEXT("До полка"), TEXT("Голосовые приказы")})
        TestFalse(FString::Printf(TEXT("No local controls on army sheet: %s"), Label),
            Locate(Locate, FArrangedWidget(Hud, View), Label).IsSet());
    auto* Controller = World->SpawnActor<APlayerController>();
    if (!Controller)
        return false;
    Controller->PlayerInput = NewObject<UPlayerInput>(Controller);
    const FRegimentOfficerSettings Bindings;
    const auto Press = [&](const FKey& Key)
    {
        for (const auto Edge : {IE_Pressed, IE_Released})
        {
            Controller->PlayerInput->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Edge,
                Edge == IE_Pressed ? 1.f : 0.f, 0, INPUTDEVICEID_NONE));
            Controller->PlayerInput->ProcessInputStack({}, 1.f / 60.f, false);
            Field->ProcessOfficerInput(Controller, Bindings, true);
        }
    };
    for (const bool bOpen : {false, true})
    {
        Press(EKeys::Tab);
        TestEqual(TEXT("Tab switches between direct and staff controls"), Field->OfficerCommandsOpen(), bOpen);
        const uint64 Previous = State.SelectedArmyGroup;
        Press(EKeys::R);
        Simulation.tick += 6;
        Field->UpdateOfficerCamera(0.f);
        TestTrue(TEXT("R changes group through the next camera refresh without selecting a regiment"),
            Previous && State.SelectedArmyGroup && State.SelectedArmyGroup != Previous && !Field->GetSelectedRegimentCard());
        const auto Next = Session.NextCommandSequence;
        Press(EKeys::K);
        TestTrue(TEXT("K sends one hold to the group selected with R"),
            Session.PendingCommands.size() == 1 &&
            Session.PendingCommands.front().command.command_task.recipient.value == State.SelectedArmyGroup &&
            Session.PendingCommands.front().command.command_task.staff_directive == battle::command::StaffDirective::HoldWing);
        TestTrue(TEXT("One staff order consumes exactly the next available sequence"),
            Session.PendingCommands.size() == 1 && Session.PendingCommands.front().sequence == Next &&
            Session.NextCommandSequence == Next + 1);
        auto Trial = Simulation;
        if (!TestTrue(TEXT("The simulation processes the selected group's hold"),
            bool(battle::Step(Trial, Session.PendingCommands, {}, *Session.Navigation)) && Trial.controlled == Officer))
            return false;
        Session.PendingCommands.clear();
        Press(EKeys::G);
        if (!TestTrue(TEXT("One G queues the exit after dispatch"), Session.PendingCommands.size() == 1 &&
            Session.PendingCommands.front().command.kind == battle::CommandKind::ReleaseControl))
            return false;
        FRegimentStepWorker::Retarget(Session.PendingCommands.front(), Trial.tick);
        TestTrue(TEXT("The next simulation tick releases the general on the first G after K"),
            bool(battle::Step(Trial, Session.PendingCommands, {}, *Session.Navigation)) && !Trial.controlled);
        Session.PendingCommands.clear();
    }
    Field->SelectArmyGroup(General->Node);
    TestTrue(TEXT("An army root is not a recipient"), State.SelectedArmyGroup != General->Node);
    for (uint64 Id : {1u, 3u})
    {
        const auto* Leaf = Entries.FindByPredicate([Id](const auto& Entry) { return Entry.Regiment == Id; });
        const auto* Group = Leaf ? Entries.FindByPredicate([Leaf](const auto& Entry) { return Entry.Node == Leaf->Parent; }) : nullptr;
        if (!TestNotNull(TEXT("The hierarchy contains the expected group"), Group))
            return false;
        TestTrue(TEXT("Each group is visible and selectable on the desk"), OnDesk(Group->Name.ToString()) &&
            Click(Hud, FName(*FString::Printf(TEXT("ArmyGroup_%llu"), Group->Node))));
        TestTrue(TEXT("The preview addresses the clicked group"),
            Field->GetStaffOrderPreview(O::GeneralDefend).ToString().Contains(Group->Name.ToString()));
        for (const auto Action : {O::ArmyGroupHold, O::ArmyGroupAttackNearest})
        {
            Field->IssueOfficerOrder(Action);
            TestTrue(TEXT("Quick group orders address only the selected group"),
                !Session.PlotOrder && Session.PendingCommands.size() == 1 &&
                Session.PendingCommands.front().command.command_task.recipient.value == Group->Node);
            const auto Receipt = RegimentStaffOrders::Latest(Simulation, {}, Session.PendingCommands).ToString();
            TestTrue(TEXT("Pending quick orders name the recipient and delivery state"),
                Receipt.Contains(Group->Name.ToString()) && Receipt.Contains(TEXT("ожидает отправки")));
            Session.PendingCommands.clear();
        }
        Field->IssueOfficerOrder(O::WingHold);
        TestTrue(TEXT("The hold order reaches the clicked group as a single staff task"),
            Session.PendingCommands.size() == 1 && Session.PendingCommands.front().command.command_task.recipient.value == Group->Node &&
            Session.PendingCommands.front().command.command_task.staff_directive == battle::command::StaffDirective::HoldWing);
        Session.PendingCommands.clear();
    }
    TestFalse(TEXT("The staff does not offer a retry before any dispatch failed"), OnDesk(TEXT("Повторить отправку")));
    TestTrue(TEXT("An army-wide nearest-target action can be issued despite the local signal limit"),
        OnDesk(TEXT("Всем атаковать ближайшего")));
    const auto FirstSequence = Session.NextCommandSequence;
    Field->IssueOfficerOrder(ERegimentPlayerOrder::CommandAttackNearest);
    TestTrue(TEXT("Army-wide dispatch uses consecutive numbers and leaves the next number free"),
        Session.PendingCommands.size() == 3 && Session.PendingCommands[0].sequence == FirstSequence &&
        Session.PendingCommands[1].sequence == FirstSequence + 1 && Session.PendingCommands[2].sequence == FirstSequence + 2 &&
        Session.NextCommandSequence == FirstSequence + 3);
    const auto ArmyReceipt = RegimentStaffOrders::Latest(Simulation, {}, Session.PendingCommands).ToString();
    TestTrue(TEXT("Pending army orders name every available group"), !State.ArmyGroups.FindByPredicate(
        [&](const auto& Group) { return Group.bAvailable && !ArmyReceipt.Contains(Group.Name.ToString()); }));
    TestTrue(TEXT("The nearest-target action dispatches a staff task to each of the three subordinate groups"),
        Session.PendingCommands.size() == 3 && std::ranges::all_of(Session.PendingCommands, [&](const auto& Packet)
        {
            const auto& Task = Packet.command.command_task;
            return Task.issuer.value == General->Node &&
                Task.staff_directive == battle::command::StaffDirective::AttackScope;
        }));
    const auto* Reinforce = TEXT("Усилить участок резервом");
    const auto* NoReserve = TEXT("Нет доступного резерва");
    TestTrue(TEXT("With no reserve the army action is disabled and the reason is visible"),
        OnDesk(Reinforce) && LocatedButtonEnabled && !*LocatedButtonEnabled && OnDesk(NoReserve));
    SetGroupRole(Sector::Reserve);
    TestTrue(TEXT("A live reserve enables reinforcement and clears its blocker"),
        OnDesk(Reinforce) && LocatedButtonEnabled && *LocatedButtonEnabled && !OnDesk(NoReserve));
    TestTrue(TEXT("The army roster identifies reserve groups"),
        OnDesk(TEXT("Резерв")) && !State.ArmyGroups.FindByPredicate(
            [](const auto& Group) { return !Group.Sector.ToString().Contains(TEXT("Резерв")); }));
    Session.PendingCommands.clear();
    Field->IssueOfficerOrder(O::GeneralDefend);
    auto* Third = battle::FindRegiment(Simulation, {3});
    auto* Fourth = battle::FindRegiment(Simulation, {4});
    if (!Third || !Fourth)
        return false;
    const auto BeforeLoss = Field->GetStaffOrderPreview(O::GeneralDefend);
    const auto Lost = int32(Third->units.size());
    Fourth->morale = .47f;
    Third->units.clear();
    SetGroupRole(Sector::Reserve);
    const auto* Remaining = State.FindArmyGroup(State.SelectedArmyGroup);
    TestTrue(TEXT("The group counts survivors, losses and their remaining morale"),
        Remaining && Remaining->Living == int32(Fourth->units.size()) && Remaining->Losses == Lost && Remaining->Morale == 47);
    TestTrue(TEXT("Losing one member preserves the chosen group and the plotted order"),
        Session.PlotOrder && Field->GetStaffOrderPreview(O::GeneralDefend).EqualTo(BeforeLoss));
    Fourth->units.clear();
    SetGroupRole(Sector::Reserve);
    TestTrue(TEXT("A lost group cancels the plotted order without redirecting it"),
        !Session.PlotOrder && Session.PendingCommands.empty() &&
        !Field->GetStaffOrderPreview(O::GeneralDefend).EqualTo(BeforeLoss));
    Field->IssueOfficerOrder(O::CommandHold);
    TestEqual(TEXT("Army-wide orders skip destroyed groups"), Session.PendingCommands.size(), size_t(2));
    Session.PendingCommands.clear();
    Field->OfficerInput.bCommandsOpen = true;
    const auto CycleVisible = [&]
    {
        Hud->SlatePrepass();
        return Locate(Locate, FArrangedWidget(Hud, View), TEXT("Следующая группа")).IsSet();
    };
    TestTrue(TEXT("The desk still offers R with two available groups"), CycleVisible());
    const auto PreviousGroup = State.SelectedArmyGroup;
    Press(EKeys::R);
    const auto LastGroup = State.SelectedArmyGroup;
    TestTrue(TEXT("R skips the destroyed group"), LastGroup && LastGroup != PreviousGroup &&
        State.FindArmyGroup(LastGroup) && State.FindArmyGroup(LastGroup)->bAvailable);
    auto* PreviousOfficer = battle::FindUnit(Simulation, RegimentOfficerOrders::FindOfficer(Simulation, PreviousGroup));
    if (!PreviousOfficer)
        return false;
    PreviousOfficer->alive = false;
    SetGroupRole(Sector::Reserve);
    TestFalse(TEXT("The last available group has no cycle shortcut"), Field->IsOfficerOrderVisible(O::NextArmyGroup));
    TestFalse(TEXT("The desk hides the cycle button when only one group can take orders"), CycleVisible());
    Press(EKeys::R);
    Press(EKeys::K);
    TestTrue(TEXT("R keeps the sole recipient and K can still dispatch to it"),
        State.SelectedArmyGroup == LastGroup && Session.PendingCommands.size() == 1 &&
        Session.PendingCommands.front().command.command_task.recipient.value == LastGroup);
    Session.PendingCommands.clear();
    const auto* Captain = Entries.FindByPredicate([](const auto& Entry) { return Entry.Regiment == 1; });
    if (!Captain || battle::AcquireControl(Simulation, {Captain->Commander}) != battle::Status::Ok)
        return false;
    Field->UpdateOfficerCamera(0.f);
    Field->OfficerInput.bCommandsOpen = true;
    TestEqual(TEXT("A captain retains his actual regiment"), Field->GetSelectedRegimentCard(), uint64(1));
    TestFalse(TEXT("Quick army group orders are hidden from a captain"), Field->IsOfficerOrderVisible(O::ArmyGroupHold));
    TestTrue(TEXT("A captain retains local controls"), Field->IsOfficerOrderVisible(O::Hold));
    const auto CaptainHud = SNew(SRegimentBattleHud).Field(Field);
    CaptainHud->SlatePrepass();
    TestTrue(TEXT("The captain sees his own movement order"),
        Locate(Locate, FArrangedWidget(CaptainHud, View), TEXT("Переместить полк")).IsSet());
    const auto CaptainPage = [&](const TCHAR* Caption)
    {
        CaptainHud->SlatePrepass();
        return Locate(Locate, FArrangedWidget(CaptainHud, View), Caption).IsSet();
    };
    TestTrue(TEXT("The primary page explains targeting without expanding the seven voice commands"),
        CaptainPage(TEXT("ЛКМ по врагу")) && !CaptainPage(TEXT("Голосовые приказы")));
    TestTrue(TEXT("Voice orders open in one click and never displace movement"),
        Click(CaptainHud, TEXT("RegimentVoicePage")) && CaptainPage(TEXT("Голосовые приказы")) &&
        !CaptainPage(TEXT("Переместить полк")));
    TestTrue(TEXT("The tactics page exposes formations"),
        Click(CaptainHud, TEXT("RegimentTacticsPage")) && CaptainPage(TEXT("Развернуть в линию")));
    TestTrue(TEXT("The officer page groups possession and keys"),
        Click(CaptainHud, TEXT("RegimentOfficerPage")) && CaptainPage(TEXT("Сменить офицера")) &&
        CaptainPage(TEXT("Ctrl + цифра")));
    TestTrue(TEXT("Returning to the main page restores movement"),
        Click(CaptainHud, TEXT("RegimentOrdersPage")) && CaptainPage(TEXT("Переместить полк")));
    TestFalse(TEXT("A regimental officer has no army-wide attack control"), OnDesk(TEXT("Назначить главный удар")));
    Field->IssueOfficerOrder(ERegimentPlayerOrder::GeneralMainAttack);
    TestFalse(TEXT("A stale staff click cannot enter army targeting after a tier change"), Session.PlotOrder.IsSet());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOfficerHotkeyTest, "RegimentBattle.Officer.PossessionHotkeys",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOfficerHotkeyTest::RunTest(const FString&)
{
    using Action = EOfficerHotkeyAction;
    using Level = battle::command::Level;
    const battle::UnitId Enemy{10}, General{21}, Mage{42}, WallOfficer{53};
    battle::World World;
    for (const auto Id : {Enemy, General, Mage, WallOfficer})
    {
        auto& Unit = World.units.emplace_back();
        Unit.id = Id;
        Unit.independent_team = Id == Enemy ? 1 : 0;
        World.officers.push_back({{Id.value + 100}, Id, 1});
    }
    World.officers[2].magic_school = battle::MagicSchool::Fire;
    auto& Wall = World.regiments.emplace_back();
    Wall.id = {3};
    Wall.wall_detachment = true;
    World.units.back().regiment = Wall.id;
    auto& Nodes = World.command_state.emplace().hierarchy.nodes;
    const auto AddArmy = [&](uint64 NodeId, uint64 OfficerId, int32 Team)
    {
        auto& Node = Nodes.emplace_back();
        Node.id = {NodeId};
        Node.commander = {OfficerId};
        Node.level = Level::Army;
        Node.team = Team;
    };
    AddArmy(1, 110, 1);
    AddArmy(2, 121, 0);

    FRegimentBattleSession TestBattle(battle::World(World), false, {}, battle::MarchTerrain::OpenField);
    FRegimentOfficerSettings Bindings;
    auto Press = [&](const FKey& Key, bool bCtrl = false, bool bOrdersOpen = false)
    {
        return TestBattle.PressOfficerHotkey(Key, bCtrl, bOrdersOpen, Bindings).Action;
    };
    const auto ApplyPossession = [&](battle::UnitId Expected)
    {
        auto& Pending = TestBattle.PendingCommands;
        if (!TestEqual(TEXT("One ordinary possession command is pending"), Pending.size(), size_t(1)))
            return;
        TestTrue(TEXT("Acquisition is deferred until the command runs"), TestBattle.Simulation.controlled != Expected);
        const auto& Command = Pending.front().command;
        TestTrue(TEXT("The queued control command uses the exact figure ID"),
            Command.kind == battle::CommandKind::AcquireControl && Command.unit == Expected);
        TestTrue(TEXT("The live control command acquires the officer"),
            battle::ApplyControlCommand(TestBattle.Simulation, Command) == battle::Status::Ok &&
                TestBattle.Simulation.controlled == Expected);
        Pending.clear();
    };

    TestTrue(TEXT("Tab reserves plain 1 for orders"), Press(EKeys::One, false, true) == Action::None);
    TestTrue(TEXT("Ctrl+2 without an officer is consumed even with Tab open"),
        Press(EKeys::Two, true, true) == Action::NoOfficerToSave);
    TestTrue(TEXT("Unassigned 2 still falls through"), Press(EKeys::Two) == Action::None);
    TestTrue(TEXT("Unassigned 0 still falls through"), Press(EKeys::Zero) == Action::None);
    TestBattle.bQueueInitialPossession = true;
    TestTrue(TEXT("Plain 1 selects the allied general"), Press(EKeys::One) == Action::Queued);
    TestFalse(TEXT("Explicit selection supersedes initial automatic possession"), TestBattle.bQueueInitialPossession);
    ApplyPossession(General);

    if (!TestTrue(TEXT("Possess a particular mage through the normal control command"),
        battle::ApplyControlCommand(TestBattle.Simulation,
            {.kind = battle::CommandKind::AcquireControl, .unit = Mage}) == battle::Status::Ok))
        return false;
    TestTrue(TEXT("Ctrl+2 stores the possessed mage while the order sheet is open"),
        Press(EKeys::Two, true, true) == Action::Saved);
    TestTrue(TEXT("Ctrl+0 stores the same exact mage in the zero slot"), Press(EKeys::Zero, true) == Action::Saved);
    TestTrue(TEXT("Press 1 to switch away from the mage"), Press(EKeys::One) == Action::Queued);
    ApplyPossession(General);
    TestTrue(TEXT("Switching released the mage"),
        battle::FindUnit(TestBattle.Simulation, Mage)->control != battle::ControlMode::PlayerControlled);

    TestTrue(TEXT("Press 2 to queue returning to the bound mage"), Press(EKeys::Two) == Action::Queued);
    TestTrue(TEXT("Reselecting the controlled general cancels the queued switch"),
        Press(EKeys::One) == Action::AlreadyControlled && TestBattle.PendingCommands.empty());
    TestTrue(TEXT("A personal action can still use 0"), Bindings.Bind(ERegimentOfficerInputAction::Attack, EKeys::Zero));
    TestTrue(TEXT("A personal 0 takes precedence over a saved officer and refuses Ctrl+0"),
        Press(EKeys::Zero) == Action::None && Press(EKeys::Zero, true) == Action::PersonalKey);
    Bindings = {};
    TestTrue(TEXT("Press 0 to return to the same mage"), Press(EKeys::Zero) == Action::Queued);
    ApplyPossession(Mage);
    TestTrue(TEXT("Slot 1 can also be overwritten"), Press(EKeys::One, true) == Action::Saved);
    TestTrue(TEXT("Leave the mage through the ordinary release command"),
        battle::ApplyControlCommand(TestBattle.Simulation,
            {.kind = battle::CommandKind::ReleaseControl, .unit = Mage}) == battle::Status::Ok);
    auto* BoundMage = battle::FindUnit(TestBattle.Simulation, Mage);
    BoundMage->alive = false;
    TestTrue(TEXT("An unavailable bound officer consumes 1 without queuing a command"),
        Press(EKeys::One) == Action::Unavailable && TestBattle.PendingCommands.empty());
    BoundMage->alive = true;
    BoundMage->regiment = Wall.id;
    TestTrue(TEXT("A bound officer assigned to the wall becomes unavailable"),
        Press(EKeys::Two) == Action::Unavailable && TestBattle.PendingCommands.empty());

    FRegimentBattleSession FreshBattle(battle::World(World), false, {}, battle::MarchTerrain::OpenField);
    TestTrue(TEXT("A new battle resets the custom slot"),
        FreshBattle.PressOfficerHotkey(EKeys::Two, false, false, Bindings).Action == Action::None);
    TestTrue(TEXT("A new battle restores the allied general on 1"),
        FreshBattle.PressOfficerHotkey(EKeys::One, false, false, Bindings).Action == Action::Queued &&
            RegimentOfficerOrders::PendingOfficer(FreshBattle.Simulation, FreshBattle.PendingCommands) == General);
    Nodes.pop_back();
    FRegimentBattleSession NoGeneralBattle(std::move(World), false, {}, battle::MarchTerrain::OpenField);
    TestTrue(TEXT("Without an allied general, 1 remains an ordinary number"),
        NoGeneralBattle.PressOfficerHotkey(EKeys::One, false, false, Bindings).Action == Action::None);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDirectRosterPossessionTest, "RegimentBattle.Officer.DirectRosterPossession",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDirectRosterPossessionTest::RunTest(const FString&)
{
    using EKind = RegimentDirectPossession::EKind;
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Load the deployed fantasy figures encounter"),
        RegimentMissionPresets::LoadBuiltIn(MissionFantasyFiguresId, Preset)))
        return false;
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset),
        EMissionDeployment::AuthoredStart), 12);
    if (!TestTrue(TEXT("The scenario creates a battle"), bool(Created)))
        return false;
    FRegimentBattleSession Session(std::move(Created.value), true, Preset.Field, Preset.Terrain);
    auto& World = Session.Simulation;
    const auto FindSolo = [&](int32 Team, int32 Slot) -> battle::UnitState*
    {
        const auto* Regiment = battle::FindRegiment(World, {uint64(MissionRosterIndex(Team, Slot) + 1)});
        return Regiment && Regiment->units.size() == 1 ? battle::FindUnit(World, Regiment->units.front()) : nullptr;
    };
    auto* Dragon = FindSolo(0, 0);
    auto* Berserker = FindSolo(0, 5);
    const auto* Enemy = FindSolo(1, 0);
    if (!TestNotNull(TEXT("The authored fire dragon"), Dragon) ||
        !TestNotNull(TEXT("The authored dual-axe berserker"), Berserker) ||
        !TestNotNull(TEXT("The opposing ice dragon"), Enemy))
        return false;

    const auto Possess = [&](const battle::UnitState& Unit, EKind Expected)
    {
        FRegimentFieldCard Card;
        if (!TestTrue(TEXT("An allied solo figure gets a direct roster button"),
            Session.SetDirectPossessionCard(Card, Unit) && RegimentDirectPossession::Kind(Card.Command) == Expected))
            return Card;
        if (!TestTrue(TEXT("Roster action queues possession and leaves the picker closed"),
            Session.QueueDirectCardPossession(Card) && !Session.Playback.IsSelectingOfficer() &&
            Session.PendingCommands.size() == 1))
            return Card;
        const auto Command = Session.PendingCommands.front().command;
        Session.PendingCommands.clear();
        TestTrue(TEXT("The queued control command acquires the exact roster figure"),
            Command.kind == battle::CommandKind::AcquireControl && Command.unit == Unit.id &&
            battle::ApplyControlCommand(World, Command) == battle::Status::Ok && World.controlled == Unit.id);
        return Card;
    };

    auto DragonCard = Possess(*Dragon, EKind::Monster);
    Possess(*Berserker, EKind::Hero);
    TestTrue(TEXT("Changing to the berserker releases the dragon"),
        Dragon->control != battle::ControlMode::PlayerControlled);
    TestTrue(TEXT("The ordinary release action returns to tactical play"), battle::ApplyControlCommand(World,
        {.kind = battle::CommandKind::ReleaseControl, .unit = Berserker->id}) == battle::Status::Ok && !World.controlled);

    FRegimentFieldCard EnemyCard;
    TestFalse(TEXT("The enemy dragon has no direct roster button"), Session.SetDirectPossessionCard(EnemyCard, *Enemy));
    Dragon->alive = false;
    TestFalse(TEXT("A stale card cannot possess a fallen dragon"), Session.QueueDirectCardPossession(DragonCard));
    TestTrue(TEXT("An invalid direct command cannot queue"), !Session.QueueOfficerPossession({9999999}) &&
        Session.PendingCommands.empty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentUmbrelstadtSurfaceTest, "RegimentBattle.Mergon.TacticalSurface",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentUmbrelstadtSurfaceTest::RunTest(const FString&)
{
    const FGuid GoldenLion(0x18627BCD, 0x68974E3C, 0xA25685F0, 0x263244F1);
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The fortress preset loads"), RegimentMissionPresets::LoadBuiltIn(GoldenLion, Preset)))
        return false;
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset),
        EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("The fortress battle starts"), bool(Created)))
        return false;
    FRegimentBattleSession Session(std::move(Created.value), true, Preset.Field, Preset.Terrain, Preset.Id);
    const FVector Origin(40., 23000., 60.);
    const FVector Incline = FVector(0., .4, -1.).GetSafeNormal();
    const auto PlanPoint = [](FVector2D At)
    {
        return FVector2D(18.95, 0.) + (At - FVector2D(18.95, 0.)) * 1.10;
    };
    const auto PlanPosition = [&](double X, double Y)
    {
        const auto At = PlanPoint({X, Y});
        return battle::Vec3{float(At.X), float(At.Y), 0.f};
    };
    const auto CheckSurface = [&](battle::Vec3 Position, double Height, const TCHAR* Label)
    {
        const FVector Expected = Origin + FVector(100. * Position.x, 100. * Position.y, Height);
        const auto Feet = Session.WorldLocation(Position, Origin);
        const auto Hit = Session.PickGround(Expected - 670. * Incline, Incline, Origin);
        TestTrue(FString(Label) + TEXT(" figure feet"), Feet.Equals(Expected, 1.));
        TestTrue(FString(Label) + TEXT(" oblique tactical pick"), Hit && Hit->Equals(Expected, 1.));
    };
    CheckSurface({6.f, 0.f, 0.f}, 0., TEXT("Unchanged field approach"));
    CheckSurface(PlanPosition(15.7, 0.), 8.8, TEXT("Western bridge deck"));
    CheckSurface(PlanPosition(28., 2.5), 825., TEXT("Intermediate landing"));
    CheckSurface(PlanPosition(45.5, 5.), 1254., TEXT("Upper court"));
    CheckSurface(PlanPosition(45.5, 22.), 566.5, TEXT("Ascending bridge"));
    const FVector UnderBridge(100. * PlanPoint({38.5, 22.}), 522.5);
    const FVector TowardBridge = FVector(1., 0., -.1).GetSafeNormal();
    TestFalse(TEXT("A ray into the side of the ascending bridge cannot issue a ground order"),
        Session.PickGround(Origin + UnderBridge, TowardBridge, Origin).IsSet());
    TestFalse(TEXT("A ray starting beneath the upper court cannot select the inside of its masonry"),
        Session.PickGround(Origin + FVector(100. * PlanPoint({45.5, 5.}), 1144.), -FVector::UpVector, Origin).IsSet());
    const auto CheckGrade = [&](FVector2D Start, FVector2D End, double StartCm, double EndCm, const TCHAR* Label)
    {
        const auto AtHeight = [&](FVector2D Point)
        {
            return Session.WorldLocation({float(Point.X), float(Point.Y), 0.f}, Origin).Z - Origin.Z;
        };
        double Previous = AtHeight(Start);
        bool bContinuous = FMath::IsNearlyEqual(Previous, StartCm, 1.);
        for (int32 Sample = 1; Sample <= 100; ++Sample)
        {
            const double Height = AtHeight(FMath::Lerp(Start, End, Sample / 100.));
            bContinuous &= Height >= Previous - .01 && Height <= Previous + 18.;
            Previous = Height;
        }
        TestTrue(Label, bContinuous && FMath::IsNearlyEqual(Previous, EndCm, 1.));
    };
    CheckGrade(PlanPoint({29., 2.5}), PlanPoint({42., 2.5}), 825., 1254.,
        TEXT("The western stairs climb continuously from the landing"));
    CheckGrade(PlanPoint({45.5, 30.}), PlanPoint({45.5, 14.35}), 8.8, 1254.,
        TEXT("The southern stairs climb continuously from the lower gate"));
    Session.AddGroundLine(PlanPosition(45.5, 14.35), PlanPosition(45.5, 29.4), Origin, ERegimentFieldLineKind::Route);
    TestTrue(TEXT("A route preview follows the incline and the successive landings"), Session.FieldLines.Num() > 5 &&
        Algo::AllOf(Session.FieldLines, [&](const FRegimentFieldLine& Line)
        {
            const FVector Center = (Line.From + Line.To) * .5;
            const FVector At = (Center - Origin) / 100.;
            const FVector Ground = Session.WorldLocation({float(At.X), float(At.Y), 0.f}, Origin);
            return FMath::Abs(Center.Z - Ground.Z - 15.) < 25.;
        }));
    FRegimentBattleSession Plain({}, false, {}, battle::MarchTerrain::OpenField);
    const auto PlainHit = Plain.PickGround(Origin + FVector(4550., 500., 2500.), -FVector::UpVector, Origin);
    TestTrue(TEXT("Switching to an ordinary field leaves an unelevated endpoint"), PlainHit &&
        FMath::IsNearlyEqual(PlainHit->Z, Origin.Z) &&
        FMath::IsNearlyEqual(Plain.WorldLocation({45.5f, 5.f, 0.f}, Origin).Z, Origin.Z));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOrcArrowFlightTest, "RegimentBattle.Presentation.OrcArrowFlight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOrcArrowFlightTest::RunTest(const FString&)
{
    const FVector Start(0, 0, 145);
    const FVector Impact(1200, 20, 85);
    FArrowFlight Ordinary{Start, Impact, 8, 24};
    FArrowFlight Orc = Ordinary;
    Orc.LengthScale = RegimentOrcArrowLengthScale;
    constexpr double MeshTipY = -54.0;
    const double TipOffset = -MeshTipY * ArrowScale;
    const auto OrdinaryRelease = Ordinary.At(8., TipOffset, 0.);
    const auto OrcRelease = Orc.At(8., TipOffset, 0.);
    const auto RegularScale = OrdinaryRelease.GetScale3D();
    const auto OrcScale = OrcRelease.GetScale3D();
    TestTrue(TEXT("Orc arrows are 2.25 times as long without a change in thickness"),
        OrcScale.Equals(FVector(RegularScale.X, 2.25 * RegularScale.Y, RegularScale.Z), .001));
    TestTrue(TEXT("The shaft keeps the same release point"),
        OrcRelease.GetLocation().Equals(OrdinaryRelease.GetLocation(), .001));
    TestTrue(TEXT("The arrowhead stays on the trajectory at impact"),
        Orc.At(24., TipOffset, 0.).TransformPosition(FVector(0, MeshTipY, 0)).Equals(Impact, .001));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFlamingArrowsTest, "RegimentBattle.Presentation.FlamingArrows",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFlamingArrowsTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Owner = World->SpawnActor<AActor>();
    auto* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("Projectile test mesh"), Mesh))
        return false;
    const auto Layer = [&]()
    {
        auto* Component = NewObject<UInstancedStaticMeshComponent>(Owner);
        Component->SetStaticMesh(Mesh);
        Component->RegisterComponent();
        return Component;
    };
    auto* Arrows = Layer();
    auto* Core = Layer();
    auto* Edges = Layer();
    FRegimentBattleSession Session({}, false, {}, battle::MarchTerrain::OpenField);
    Session.ArrowFlameVisuals[0] = Core;
    Session.ArrowFlameVisuals[1] = Edges;
    auto& Simulation = Session.Simulation;
    auto& Shooter = Simulation.units.emplace_back();
    Shooter.id = {1};
    Shooter.archer = true;
    Shooter.ranged_weapon = battle::RangedWeapon::Bow;
    Simulation.magic_effects = {{.caster = Shooter.id, .spell = battle::SpellKind::BookTigerFlamingArrows,
        .expires_tick = 10, .result = 1, .unit = Shooter.id}};
    const auto Shoot = [&](battle::Tick Tick, battle::RangedWeapon Weapon)
    {
        Simulation.tick = Tick;
        Shooter.ranged_weapon = Weapon;
        Session.CaptureFlamingBowLaunchers();
        if (Tick == 8)
            Simulation.magic_effects.clear();
        Simulation.events = {{.id = {Tick}, .tick = Tick, .kind = battle::EventKind::AttackLaunched,
            .source = Shooter.id, .due_tick = Tick + 16, .hit = true, .projectile = true,
            .aim_point = battle::Vec3{12.f, 2.f, 0.f}}};
        Session.RecordCombatEvents(*World, FVector::ZeroVector, FVector::ZeroVector, false);
    };
    const auto Enchantment = Simulation.magic_effects[0];
    Shoot(8, battle::RangedWeapon::Bow);
    Simulation.magic_effects = {Enchantment};
    Shoot(9, battle::RangedWeapon::Javelin);
    Shoot(10, battle::RangedWeapon::Bow);
    if (!TestEqual(TEXT("Three live flights were recorded"), Session.Arrows.Num(), 3))
        return false;
    Session.Arrows[0].LengthScale = RegimentOrcArrowLengthScale;
    Session.Arrows[0].bHighArc = true;
    Simulation.tick = 16;
    Session.PresentArrows(*Arrows, nullptr);
    TestEqual(TEXT("Both ordinary and enchanted bows still display their shafts"), Arrows->GetInstanceCount(), 2);
    if (TestEqual(TEXT("Only the enchanted bow contributes a flame core after its buff expires"), Core->GetInstanceCount(), 1))
    {
        FTransform Shaft;
        FTransform Flame;
        Arrows->GetInstanceTransform(0, Shaft, true);
        Core->GetInstanceTransform(0, Flame, true);
        const FVector Tip = Shaft.TransformPosition(FVector(0, -50., 0));
        TestTrue(TEXT("The flame follows the tip of the scaled arrow mid-arc"), FVector::Dist(Tip, Flame.GetLocation()) < 12.);
        TestTrue(TEXT("The tail points back along the arrow's local Y"),
            FVector::DotProduct(Flame.GetUnitAxis(EAxis::Z), Shaft.GetUnitAxis(EAxis::Y)) > .95);
        TestTrue(TEXT("The flame has trailing edges"), Edges->GetInstanceCount() > 0);
    }
    Simulation.tick = 25;
    Session.PresentArrows(*Arrows, nullptr);
    TestTrue(TEXT("Both fire layers clear when the enchanted flight expires"),
        Core->GetInstanceCount() == 0 && Edges->GetInstanceCount() == 0);
    Simulation.magic_effects[0].expires_tick = 45;
    Shoot(30, battle::RangedWeapon::Bow);
    Simulation.tick = 31;
    Session.PresentArrows(*Arrows, nullptr);
    TestTrue(TEXT("A fresh enchanted flight renders before battle ends"), Core->GetInstanceCount() > 0);
    Simulation.outcome = battle::BattleOutcome::Draw;
    Session.PresentArrows(*Arrows, nullptr);
    TestTrue(TEXT("Battle end clears flights and both fire layers"),
        Session.Arrows.IsEmpty() && Core->GetInstanceCount() == 0 && Edges->GetInstanceCount() == 0);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDragonHitReactionTest, "RegimentBattle.Presentation.DragonHitReaction",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDragonHitReactionTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    using Creature = ERegimentFantasyCreature;
    using Part = ERegimentCreaturePart;
    using Altitude = battle::FlightAltitude;
    using Event = battle::EventKind;
    constexpr Part Parts[]{Part::Body, Part::Neck, Part::Head, Part::LeftWing, Part::RightWing};

    for (const auto Species : {Creature::FireDragon, Creature::IceDragon})
    for (const auto Height : {Altitude::Ground, Altitude::Low, Altitude::High})
    {
        FRegimentBattleSession Session({}, false, {}, battle::MarchTerrain::OpenField);
        Session.EraId = TEXT("magical_medieval");
        Session.DragonProfiles[0] = Species;
        auto& Sim = Session.Simulation;
        Sim.tick = 100;
        auto& Group = Sim.regiments.emplace_back();
        Group.id = {1};
        Group.flight_capable = true;
        Group.flight_altitude = Height;
        Group.units = {{1}, {2}};
        Sim.units.resize(3);
        for (int32 Index = 0; Index < 3; ++Index)
            Sim.units[Index].id = {uint64(Index + 1)};
        auto& Dragon = Sim.units[0];
        auto& Control = Sim.units[1];
        auto& Attacker = Sim.units[2];
        for (auto* Unit : {&Dragon, &Control})
        {
            Unit->regiment = {1};
            Unit->monster_kind = battle::MonsterKind::Dragon;
            Unit->ranged_weapon = battle::RangedWeapon::Arcane;
            Unit->ranged_attack = battle::WeaponSpec{};
            Unit->pose.position.z = battle::FlightHeight(Height);
            Session.Units.FindOrAdd(Unit->id.value).IdlePhase = 0.;
        }
        Attacker.pose.position.y = -4.f;
        uint64 NextEvent = 1;
        const auto Dispatch = [&](Event Kind, float Damage)
        {
            Sim.events = {{.id = {NextEvent++}, .tick = Sim.tick, .kind = Kind, .source = {3}, .target = {1},
                .amount = Damage, .hit = Kind == Event::Hit, .projectile = Height != Altitude::Ground}};
            Session.RecordCombatEvents(*World, FVector::ZeroVector, FVector::ZeroVector, false);
        };
        const auto Motion = [&](const battle::UnitState& Unit)
        {
            return Session.CreatureMotionAt(Unit, Species, Session.Units.Find(Unit.id.value), nullptr, Session.GetDisplayTick());
        };
        const auto Pose = [&](const battle::UnitState& Unit, Part Section)
        {
            return RegimentCreaturePartPose(Species, Section, Motion(Unit));
        };
        const auto AtRest = [&]()
        {
            for (const auto Section : Parts)
                if (!Pose(Dragon, Section).Equals(Pose(Control, Section), .001))
                    return false;
            return true;
        };
        for (const auto Kind : {Event::Miss, Event::Parried, Event::Hit})
        {
            Dispatch(Kind, 0.f);
            Sim.tick += 3;
            TestTrue(TEXT("A miss, parry or zero damage leaves the matched pose"), AtRest());
        }
        Dispatch(Event::Hit, 7.f);
        TestTrue(TEXT("The impact starts without a pose jump"), AtRest());
        Sim.tick += 3;
        for (const auto Section : Parts)
        {
            const auto Active = Pose(Dragon, Section);
            const auto Rest = Pose(Control, Section);
            const double Angle = FMath::RadiansToDegrees(Active.GetRotation().AngularDistance(Rest.GetRotation()));
            const double Shift = FVector::Dist(Active.GetLocation(), Rest.GetLocation());
            TestTrue(TEXT("Body, neck, head and both wings visibly react within 150 ms"), Angle > 1. || Shift > 2.);
            TestTrue(TEXT("The reaction stays within a local pose"), Angle < 35. && Shift < 150.);
        }
        const auto HeadShift = [&](const battle::UnitState& Unit)
        {
            return Pose(Unit, Part::Head).TransformPosition(FVector(300, 0, 460));
        };
        TestTrue(TEXT("Head recoils away from a flank hit"), HeadShift(Dragon).Y > HeadShift(Control).Y + 4.);
        TestTrue(TEXT("Left and right outer wing membranes follow their roots"),
            Pose(Dragon, Part::LeftWingTip).Equals(Pose(Dragon, Part::LeftWing)) &&
            Pose(Dragon, Part::RightWingTip).Equals(Pose(Dragon, Part::RightWing)));

        const auto BeforeRepeat = Pose(Dragon, Part::Head);
        Attacker.pose.position.y = 4.f;
        Dispatch(Event::Hit, 7.f);
        TestTrue(TEXT("A repeat impact starts from the current reaction"), Pose(Dragon, Part::Head).Equals(BeforeRepeat, .001));
        Sim.tick += 3;
        TestTrue(TEXT("A hit from the other flank reverses the response"), HeadShift(Dragon).Y < HeadShift(Control).Y - 4.);
        Sim.tick += 18;
        TestTrue(TEXT("Recovery fully restores the matched flight or idle pose"), AtRest());

        Dispatch(Event::Hit, 7.f);
        Sim.outcome = battle::BattleOutcome::Victory;
        Session.PostBattleTicks = 3.;
        TestFalse(TEXT("The reaction can reach its peak after the final battle step"), AtRest());
        Session.PostBattleTicks = 18.;
        TestTrue(TEXT("The reaction returns to rest after the final battle step"), AtRest());
        Session.PostBattleTicks = 0.;
        Sim.outcome = battle::BattleOutcome::Running;

        Dispatch(Event::Hit, 7.f);
        Sim.tick += 3;
        Dragon.alive = false;
        TestTrue(TEXT("Death suppresses the nonlethal reaction"), AtRest());
        Dragon.alive = true;
        Sim.events.clear();
        Session.Units.Reset();
        Session.Units.FindOrAdd(1).IdlePhase = 0.;
        Session.Units.FindOrAdd(2).IdlePhase = 0.;
        TestTrue(TEXT("Reset clears the prior life’s hit reaction"), AtRest());
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDragonBreathFlightTest, "RegimentBattle.Presentation.DragonBreath",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDragonBreathFlightTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Owner = World->SpawnActor<AActor>();
    auto* Root = NewObject<USceneComponent>(Owner);
    Owner->SetRootComponent(Root);
    Root->RegisterComponent();
    FRegimentBattleSession Session({}, false, {}, battle::MarchTerrain::OpenField);
    Session.EraId = TEXT("magical_medieval");
    Session.DragonProfiles[0] = ERegimentFantasyCreature::FireDragon;
    Session.DragonProfiles[1] = ERegimentFantasyCreature::IceDragon;
    using Layer = RegimentAreaSpells::ELayer;
    const auto ActiveSprites = [&]()
    {
        TArray<UStaticMeshComponent*> Components;
        Owner->GetComponents(Components);
        Components.RemoveAll([](const auto* Component)
        {
            return !Component->IsVisible() || !Component->ComponentHasTag(TEXT("DragonBreathSprite"));
        });
        return Components;
    };

    auto& Simulation = Session.Simulation;
    for (uint64 Id : {1, 2})
    {
        auto& Unit = Simulation.units.emplace_back();
        Unit.id = {Id};
        Unit.regiment = {Id};
        Unit.monster_kind = battle::MonsterKind::Dragon;
        Unit.dragon_body_wound_limit = Id == 1 ? 4 : 3;
        Unit.archer = false;
        Unit.ranged_weapon = battle::RangedWeapon::Arcane;
        Unit.ranged_attack = battle::WeaponSpec{};
    }
    const FVector Origin(210, 40, 28);
    // Launch events have the same shape for direct control and for the AI.
    Simulation.controlled = Simulation.units.front().id;
    Simulation.tick = 10;
    Simulation.events = {
        {.id = {1}, .tick = 10, .kind = battle::EventKind::AttackLaunched, .source = {1}, .due_tick = 11,
            .hit = true, .projectile = true, .aim_point = battle::Vec3{12.f, 2.f, 0.f}},
        {.id = {2}, .tick = 10, .kind = battle::EventKind::AttackLaunched, .source = {2}, .due_tick = 11,
            .hit = true, .projectile = true, .aim_point = battle::Vec3{8.f, -5.f, 0.f}},
    };
    Session.RecordCombatEvents(*World, Origin, Origin, false);
    if (!TestEqual(TEXT("Manual fire and AI frost enter the same visual path"), Session.DragonBreaths.Num(), 2))
        return false;
    TestTrue(TEXT("Neither dragon wastes an ordinary projectile instance"), Session.Arrows.IsEmpty());

    Session.VisualFrame.Begin(.5, false);
    for (const FDragonBreathFlight& Jet : Session.DragonBreaths)
    {
        auto& View = Session.Units.FindOrAdd(Jet.Source.value);
        View.BreathMouth = Jet.Mouth + FVector(80., 30., 5.);
        View.BreathRoot = Session.VisualFrame.AddRoot(FTransform(FVector(0, 0, 20.)), FTransform::Identity);
    }
    Session.Simulation.tick = 16;
    Session.PresentDragonBreaths(*Owner, nullptr);
    const auto Sprites = ActiveSprites();
    TestTrue(TEXT("Fire and frost use a bounded pool of visible cards"), !Sprites.IsEmpty() && Sprites.Num() <= 96);
    for (const auto* Sprite : Sprites)
        TestTrue(TEXT("Breath cards use a translucent material"),
            Sprite->GetMaterial(0) && Sprite->GetMaterial(0)->GetBlendMode() == BLEND_Translucent);
    const auto* Flame = Session.DragonBreathCards.FindByPredicate([](const auto& Card) { return Card.Layer == Layer::Flame; });
    const auto* Frost = Session.DragonBreathCards.FindByPredicate([](const auto& Card) { return Card.Layer == Layer::Storm; });
    TestTrue(TEXT("The visible flame is warm and the visible frost is cool"),
        Flame && Flame->Tint.R > Flame->Tint.B && Frost && Frost->Tint.B > Frost->Tint.R);
    for (const FDragonBreathFlight& Jet : Session.DragonBreaths)
    {
        const auto& View = Session.Units.FindChecked(Jet.Source.value);
        const FVector Mouth = *View.BreathMouth + FVector(0, 0, 10.);
        const FVector Forward = (Jet.Impact - Mouth).GetSafeNormal();
        const bool bFire = Jet.Species == EDragonBreath::Fire;
        const auto MainLayer = bFire ? Layer::Flame : Layer::Storm;
        const auto DetailLayer = bFire ? Layer::Embers : Layer::Snow;
        TArray<FDragonBreathCard> LaterMain, LaterDetails;
        AppendDragonBreath(LaterMain, LaterDetails, Jet, .35, 18);
        TestTrue(TEXT("Fire carries embers and frost carries snow"), LaterDetails.ContainsByPredicate([DetailLayer](const auto& Card)
        { return Card.Layer == DetailLayer; }));
        double Covered = 0.;
        bool bStarted = false;
        bool bFlares = false;
        for (const auto& Card : Session.DragonBreathCards)
        {
            if (Card.Layer != MainLayer || !Card.Direction.Equals(Forward))
                continue;
            const double Center = FVector::DotProduct(Card.Center - Mouth, Forward);
            const double Start = Center - Card.Length * .5;
            if (!bStarted)
                TestTrue(TEXT("The jet starts at the currently drawn mouth, including model interpolation"),
                    (Card.Center - Forward * Card.Length * .5).Equals(Mouth, .01));
            else
                TestTrue(TEXT("Successive translucent cards overlap"), Start <= Covered + .01);
            bStarted = true;
            bFlares |= Card.Width > 150.;
            Covered = FMath::Max(Covered, Center + Card.Length * .5);
        }
        TestTrue(TEXT("The textured stream flares away from the mouth"), bStarted && bFlares);
        TestTrue(TEXT("The textured stream reaches the actual impact"),
            FMath::IsNearlyEqual(Covered, FVector::Dist(Jet.Impact, Mouth), .01));
    }
    auto LongShot = Session.DragonBreaths[0];
    LongShot.ImpactTick = LongShot.LaunchTick + 25;
    constexpr double LongTravel = 25. * FRegimentBattlePlayback::StepSeconds;
    TArray<FDragonBreathCard> LongPlume, LongDetails;
    AppendDragonBreath(LongPlume, LongDetails, LongShot, LongTravel, 18);
    TestTrue(TEXT("A maximum-range breath stays in flight until gameplay impact"),
        !LongShot.Front(.50).Equals(LongShot.Impact, .01) && LongShot.Front(LongTravel).Equals(LongShot.Impact, .01));
    TestTrue(TEXT("The jaw and stream remain open at the long impact"),
        LongShot.AnimationAge(LongTravel) < RegimentDragonBreathFlowSeconds && !LongPlume.IsEmpty());

    Simulation.outcome = battle::BattleOutcome::Draw;
    Session.PresentDragonBreaths(*Owner, nullptr);
    TestTrue(TEXT("A shot which ends the battle remains visible"), !ActiveSprites().IsEmpty());
    Session.PostBattleTicks = 20.;
    Session.PresentDragonBreaths(*Owner, nullptr);
    TestTrue(TEXT("Both breaths finish and hide their sprites after the battle ends"),
        Session.DragonBreaths.IsEmpty() && ActiveSprites().IsEmpty());
    Simulation.outcome = battle::BattleOutcome::Running;
    Session.PostBattleTicks = 0.;
    Session.DragonBreaths = {
        {{4}, EDragonBreath::Ice, FVector(410, 200, 400), FVector(3500, 200, 100), 10, 35},
        {{5}, EDragonBreath::Ice, FVector(410, -600, 400), FVector(3500, -600, 100), 10, 35},
    };
    Simulation.tick = 36;
    Session.PresentDragonBreaths(*Owner, nullptr);
    const auto BothJets = ActiveSprites();
    for (const auto& Jet : Session.DragonBreaths)
        TestTrue(TEXT("Two long frost jets each allocate a visible card at the tip"),
            BothJets.ContainsByPredicate([&Jet](const auto* Card)
            {
                const auto Center = Card->GetComponentLocation();
                return FMath::IsNearlyEqual(Center.Y, Jet.Impact.Y, .01) && FVector::Dist(Center, Jet.Impact) < 225.;
            }));
    Session.DragonBreathSprites.Clear();
    for (const auto* Sprite : BothJets)
        TestFalse(TEXT("Breath teardown unregisters pooled sprites"), Sprite->IsRegistered());

    TSet<ERegimentHistoricalFigure> Crews;
    for (const TCHAR* Faction : {TEXT("humans"), TEXT("undead"), TEXT("orcs"), TEXT("elves")})
        if (const auto Crew = FantasyArtilleryCrew(Faction))
            Crews.Add(*Crew);
    TestEqual(TEXT("Three factions field separate artillery crews"), Crews.Num(), 3);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPilotAltitudeInputTest, "RegimentBattle.Presentation.PilotAltitudeInput",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPilotAltitudeInputTest::RunTest(const FString&)
{
    using Input = EPilotAltitudeInput;
    using Altitude = battle::FlightAltitude;
    const battle::UnitId Pilot{1};
    const battle::UnitId OtherPilot{2};
    FPilotAltitudeKeys Keys;
    TestTrue(TEXT("A direct pilot climbs on a fresh Space press"),
        Keys.Sample(Pilot, true, true, false, false, false, false) == Input::Climb);
    TestTrue(TEXT("Keeping Space down does not issue repeated climbs"),
        Keys.Sample(Pilot, false, true, false, false, false, false) == Input::None);
    TestTrue(TEXT("Simultaneous Space and Ctrl are neutral"),
        Keys.Sample(Pilot, true, true, true, true, false, false) == Input::None &&
        Keys.Sample(Pilot, false, false, false, false, true, false) == Input::None);
    TestTrue(TEXT("Either Ctrl can descend once without repeating"),
        Keys.Sample(Pilot, false, false, true, true, false, false) == Input::None &&
        Keys.Sample(Pilot, false, false, true, true, false, false) == Input::None &&
        Keys.Sample(Pilot, false, false, false, true, true, false) == Input::None &&
        Keys.Sample(Pilot, false, false, false, false, true, false) == Input::Descend &&
        Keys.Sample(Pilot, false, false, false, false, false, false) == Input::None);
    TestTrue(TEXT("Ctrl occupied by saving an officer never descends"),
        Keys.Sample(Pilot, false, false, true, true, false, false) == Input::None &&
        Keys.Sample(Pilot, false, false, false, true, false, true) == Input::None &&
        Keys.Sample(Pilot, false, false, true, true, false, false) == Input::None &&
        Keys.Sample(Pilot, false, false, false, false, true, false) == Input::None);
    TestTrue(TEXT("Possession changes and menus discard a pending descent"),
        Keys.Sample(Pilot, false, false, true, true, false, false) == Input::None &&
        Keys.Sample(OtherPilot, false, false, false, false, true, false) == Input::None &&
        Keys.Sample(Pilot, false, false, true, true, false, false) == Input::None &&
        Keys.Sample({}, false, false, false, true, false, false) == Input::None &&
        Keys.Sample(Pilot, false, false, false, false, true, false) == Input::None);
    TestTrue(TEXT("Ground controls and UI never consume the flight shortcuts"),
        Keys.Sample({}, true, true, false, false, false, false) == Input::None);
    TestTrue(TEXT("A dragon steps through all three altitudes"),
        NextPilotAltitude(Altitude::Ground, false, Input::Climb) == Altitude::Low &&
        NextPilotAltitude(Altitude::Low, false, Input::Climb) == Altitude::High &&
        NextPilotAltitude(Altitude::High, false, Input::Descend) == Altitude::Low &&
        NextPilotAltitude(Altitude::Low, false, Input::Descend) == Altitude::Ground);
    TestTrue(TEXT("A skiff only uses low and high altitude"),
        NextPilotAltitude(Altitude::Low, true, Input::Climb) == Altitude::High &&
        NextPilotAltitude(Altitude::High, true, Input::Descend) == Altitude::Low &&
        !NextPilotAltitude(Altitude::Low, true, Input::Descend) &&
        !NextPilotAltitude(Altitude::High, true, Input::Climb));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCinderMeshTest, "RegimentBattle.Presentation.CinderMesh",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCinderMeshTest::RunTest(const FString&)
{
    using Creature = ERegimentFantasyCreature;
    using Part = ERegimentCreaturePart;

    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Owner = World->SpawnActor<AActor>();
    auto* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (!TestNotNull(TEXT("Creature palette material"), Material))
        return false;
    FCreatureMeshBatch Dragon;
    Dragon.CreateCreature(*Owner, Creature::FireDragon, Material);
    int32 LiveTriangles = 0;
    int32 Sections = 0;
    FBox Standing(ForceInit);
    for (int32 Index = 0; Index < int32(Part::Count); ++Index)
    {
        const auto* Mesh = Dragon.Sections[Index].Mesh.Get();
        if (Part(Index) == Part::LoadedStone)
        {
            TestNull(TEXT("A fire dragon carries no siege ammunition"), Mesh);
            continue;
        }
        if (!TestNotNull(FString::Printf(TEXT("Authored mesh part %d"), Index), Mesh))
            continue;
        const auto& Lod = Mesh->GetRenderData()->LODResources[0];
        LiveTriangles += Lod.GetNumTriangles();
        Sections += Lod.Sections.Num();
        Standing += Mesh->GetBounds().GetBox();
    }
    TestEqual(TEXT("All authored faces survived mesh construction"), LiveTriangles, 24994);
    TestTrue(TEXT("Instanced parts share similar paint shades"), Sections < 140);
    TestTrue(TEXT("Rest model matches authored length, width and height in centimetres"),
        Standing.GetSize().Equals(FVector(1072.58, 1123.6, 650.2), .1));
    TestTrue(TEXT("Rest model stands at ground level"), FMath::IsNearlyZero(Standing.Min.Z, .01));

    const auto* Fallen = Dragon.Mesh.Get();
    if (TestNotNull(TEXT("A fallen dragon uses Cinder geometry"), Fallen))
    {
        TestEqual(TEXT("The corpse retains all authored faces"), int32(Fallen->GetRenderData()->LODResources[0].GetNumTriangles()), 24994);
        TestTrue(TEXT("The fallen model lies below the standing model"), Fallen->GetBounds().GetBox().GetSize().Z < 460.);
        TestTrue(TEXT("The fallen model retains its warm palette"), Fallen->GetStaticMaterials().ContainsByPredicate(
            [](const FStaticMaterial& Slot)
            {
                auto* Paint = Cast<UMaterialInstanceDynamic>(Slot.MaterialInterface.Get());
                if (!Paint)
                    return false;
                const auto Color = Paint->K2_GetVectorParameterValue(TEXT("Color"));
                return Color.R > .28f && Color.R > 5.f * Color.G;
            }));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentElvenEquipmentLodTest, "RegimentBattle.Presentation.ElvenEquipmentLod",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentElvenEquipmentLodTest::RunTest(const FString&)
{
    using S = ERegimentHistoricalFigure;
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Owner = World->SpawnActor<AActor>();
    auto* Root = NewObject<USceneComponent>(Owner);
    Owner->SetRootComponent(Root);
    Root->RegisterComponent();
    const auto Verify = [&](const TCHAR* Name, const FRegimentAncientFigure& Model, int32 TriangleBudget)
    {
        FAncientMeshBatch Gear;
        Gear.Create(*Owner, Model, nullptr);
        Gear.Batches[0].Transforms.Add(FTransform::Identity);
        Gear.PresentEquipment(*Owner, *Root, nullptr, nullptr);
        const auto* Component = Gear.Components[0].Get();
        if (TestNotNull(Name, Component))
        {
            const auto& Lods = Component->GetStaticMesh()->GetRenderData()->LODResources;
            if (TestEqual(TEXT("Equipment has two baked render LODs"), Lods.Num(), 2))
            {
                TestEqual(TEXT("The instanced equipment submits the cheap LOD"), Component->GetForcedLodModel(), 2);
                TestTrue(TEXT("The distant equipment fits its triangle budget"),
                    Lods[1].GetNumTriangles() > 0 && Lods[1].GetNumTriangles() <= TriangleBudget &&
                    Lods[1].GetNumTriangles() < Lods[0].GetNumTriangles());
            }
        }
        Gear.Destroy();
    };
    Verify(TEXT("Elven sword proxy"), BuildRegimentFantasyWeapon(S::ElfSword), 112);
    Verify(TEXT("Elven spear proxy"), BuildRegimentFantasyWeapon(S::ElfSpear), 64);
    Verify(TEXT("Elven shield proxy"), BuildRegimentAncientShield(ERegimentAncientShield::ElvenLeaf), 80);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentElvenEquipmentMotionTest, "RegimentBattle.Presentation.ElvenEquipmentMotion",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentElvenEquipmentMotionTest::RunTest(const FString&)
{
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Swordsman.Mercenary_Swordsman"));
    if (!TestNotNull(TEXT("Swordsman skeleton"), Mesh))
        return false;
    const FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    if (!TestTrue(TEXT("Swordsman rig is valid"), Rig.IsValid()))
        return false;
    TArray<FTransform> Local;
    FRegimentFigureMotion Motion;
    Motion.StrikeWeapon = ERegimentStrikeWeapon::Blade;
    const auto Rest = Rig.Evaluate(Motion, Local);
    const auto Carried = ElvenSwordGripRotation(Rest.GetRotation(), Rig.GetMeshForward(), Motion);
    TestTrue(TEXT("The blade points down at rest"), Carried.GetAxisZ().Z < -.9);

    Motion.AttackPhase = .36f;
    const auto Strike = Rig.Evaluate(Motion, Local);
    // Include explicit axial roll so an orientation rebuilt from blade direction cannot pass.
    const auto RolledStrike = Strike.GetRotation() * FQuat(FVector::UpVector, .5);
    TestTrue(TEXT("The raised sword retains attack edge alignment"),
        ElvenSwordGripRotation(RolledStrike, Rig.GetMeshForward(), Motion).Equals(RolledStrike, .001));
    TestTrue(TEXT("The horn's grip stays in the animated right hand"),
        ElvenHornGripPose(Rest, 1.).GetLocation().Equals(Rest.GetLocation(), .01) &&
        ElvenHornGripPose(Strike, 1.).GetLocation().Equals(Strike.GetLocation(), .01) &&
        !Rest.GetLocation().Equals(Strike.GetLocation(), .1));
    Motion.bParrying = true;
    const auto Parry = Rig.Evaluate(Motion, Local);
    TestTrue(TEXT("Entering the parry uses its evaluated edge alignment"),
        ElvenSwordGripRotation(Parry.GetRotation(), Rig.GetMeshForward(), Motion).Equals(Parry.GetRotation(), .001));

    using E = ERegimentInstrument;
    const auto HornCarry = RegimentMusicians::Carry(E::ElvenHorn, false);
    const auto Elf = BuildRegimentHistoricalProxy(ERegimentHistoricalFigure::ElfSword);
    TestTrue(TEXT("The horn's proxy grip lies in the baked right hand"), Elf.Parts.ContainsByPredicate([&](const auto& Piece)
    {
        return Piece.Material == ERegimentAncientMaterial::Skin &&
            Piece.Transform.GetLocation().Equals(FVector(19, 29, 93), .01) &&
            Piece.Transform.GetLocation().Equals(HornCarry.GetLocation(), .01);
    }));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentIceDragonMeshTest, "RegimentBattle.Presentation.IceDragonMesh",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentIceDragonMeshTest::RunTest(const FString&)
{
    using Creature = ERegimentFantasyCreature;
    using Part = ERegimentCreaturePart;
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Owner = World->SpawnActor<AActor>();
    auto* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (!TestNotNull(TEXT("Creature palette material"), Material))
        return false;
    FCreatureMeshBatch Frost;
    Frost.CreateCreature(*Owner, Creature::IceDragon, Material);
    const auto* Skull = Frost.Sections[int32(Part::Head)].Mesh.Get();
    const auto* Wing = Frost.Sections[int32(Part::RightWingTip)].Mesh.Get();
    if (TestNotNull(TEXT("Ice dragon has a modeled head"), Skull))
        TestTrue(TEXT("The ice dragon's crown raises its silhouette"), Skull->GetBounds().GetBox().Max.Z > 600.);
    if (TestNotNull(TEXT("Ice dragon has an outer wing"), Wing))
        TestTrue(TEXT("The ice dragon has a detailed wing membrane"), Wing->GetRenderData()->LODResources[0].GetNumTriangles() > 1000);
    if (TestNotNull(TEXT("Ice dragon has its own corpse mesh"), Frost.Mesh.Get()))
        TestTrue(TEXT("The corpse retains the ice dragon's surface detail"), Frost.Mesh->GetRenderData()->LODResources[0].GetNumTriangles() > 25000);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFlyingFigureShadowsTest, "RegimentBattle.Presentation.FlyingFigureShadows",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFlyingFigureShadowsTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Owner = World->SpawnActor<AActor>();
    auto* Root = NewObject<USceneComponent>(Owner);
    Owner->SetRootComponent(Root);
    Root->RegisterComponent();
    auto* Material = UMaterial::GetDefaultMaterial(MD_Surface);
    const FTransform InFlight(FVector(50, -100, 800));
    const auto CheckShadow = [&](const TCHAR* Name, const FAncientMeshBatch& Batch, bool bExpected)
    {
        const auto* Component = Batch.Components[0].Get();
        if (!TestNotNull(FString::Printf(TEXT("%s has a mesh component"), Name), Component))
            return;
        TestEqual(FString::Printf(TEXT("%s casts a dynamic shadow"), Name),
            bool(Component->CastShadow && Component->bCastDynamicShadow), bExpected);
        if (bExpected)
        {
            const auto* RenderData = Component->GetStaticMesh()->GetRenderData();
            if (TestTrue(FString::Printf(TEXT("%s has renderable LODs"), Name),
                    RenderData && RenderData->LODResources.Num() > 0))
                for (const auto& Lod : RenderData->LODResources)
                    TestTrue(FString::Printf(TEXT("%s has shadow-casting geometry at every LOD"), Name),
                        Lod.Sections.ContainsByPredicate([](const FStaticMeshSection& Section)
                        {
                            return Section.NumTriangles > 0 && Section.bCastShadow;
                        }));
        }
    };

    using Creature = ERegimentFantasyCreature;
    using Part = ERegimentCreaturePart;
    for (const auto Kind : {Creature::FireDragon, Creature::IceDragon})
    {
        FCreatureMeshBatch Dragon;
        Dragon.CreateCreature(*Owner, Kind, Material);
        Dragon.AddPose(0, Kind, {.Flight = 1.}, InFlight);
        Dragon.Present(*Owner, *Root, nullptr, nullptr);
        const bool bFire = Kind == Creature::FireDragon;
        CheckShadow(bFire ? TEXT("Fire dragon body") : TEXT("Ice dragon body"), Dragon.Sections[int32(Part::Body)], true);
        CheckShadow(bFire ? TEXT("Fire dragon wing") : TEXT("Ice dragon wing"), Dragon.Sections[int32(Part::LeftWing)], true);
        Dragon.Batches[0].Transforms.Add(FTransform::Identity);
        Dragon.FAncientMeshBatch::Present(*Owner, *Root, nullptr, nullptr);
        CheckShadow(bFire ? TEXT("Fallen fire dragon") : TEXT("Fallen ice dragon"), Dragon, true);
    }
    FCreatureMeshBatch Lizard;
    Lizard.CreateCreature(*Owner, Creature::OrcSiegeLizard, Material);
    Lizard.AddPose(0, Creature::OrcSiegeLizard, {}, FTransform::Identity);
    Lizard.Present(*Owner, *Root, nullptr, nullptr);
    CheckShadow(TEXT("Orc siege lizard"), Lizard.Sections[int32(Part::Body)], false);

    using Dress = ERegimentHistoricalFigure;
    for (const auto Style : {Dress::ElfRider, Dress::ElfBowRider})
        for (const bool bFlying : {false, true})
        {
            FAncientMeshBatch Proxy;
            Proxy.CreateHistoricalProxy(*Owner, Style, bFlying, Material, true);
            Proxy.Batches[0].Transforms.Add(bFlying ? InFlight : FTransform::Identity);
            Proxy.Present(*Owner, *Root, nullptr, nullptr);
            CheckShadow(bFlying ? TEXT("Flying Pegasus proxy") : TEXT("Landed Pegasus proxy"), Proxy, true);
        }
    FAncientMeshBatch Infantry;
    Infantry.CreateHistoricalProxy(*Owner, Dress::Egyptian, false, Material, false);
    Infantry.Batches[0].Transforms.Add(FTransform::Identity);
    Infantry.Present(*Owner, *Root, nullptr, nullptr);
    CheckShadow(TEXT("Ordinary infantry proxy"), Infantry, false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeLizardReleaseTest, "RegimentBattle.Presentation.SiegeLizardRelease",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeLizardReleaseTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    using Creature = ERegimentFantasyCreature;
    constexpr battle::Tick ReleaseTick = 108;
    FRegimentBattleSession Session(battle::World{}, false, {}, battle::MarchTerrain::OpenField);
    FRegimentEraFaction Orcs;
    Orcs.Id = TEXT("orcs");
    Session.EraId = TEXT("magical_medieval");
    Session.Factions[0] = &Orcs;
    auto& Simulation = Session.Simulation;
    auto& Lizard = Simulation.units.emplace_back();
    Lizard.id = {1};
    Lizard.independent_team = 0;
    Lizard.platform = battle::BattlePlatform::Catapult;
    Lizard.kneeling_fire_tick = ReleaseTick;
    Simulation.tick = ReleaseTick;
    Session.RecordCombatEvents(*World, FVector::ZeroVector, FVector::ZeroVector, false);
    TestEqual(TEXT("No released boulder during the lift"), Session.Arrows.Num(), 0);
    const auto Lift = Session.CreatureMotionAt(Lizard, Creature::OrcSiegeLizard, nullptr, nullptr, Simulation.tick);
    TestTrue(TEXT("The boulder remains on the tail during the lift"), RegimentLizardShowsStone(Lift.ShotAge));

    Simulation.tick = ReleaseTick + 1;
    Lizard.kneeling_fire_tick = 0;
    auto& Event = Simulation.events.emplace_back();
    Event.id = {1};
    Event.source = Lizard.id;
    Event.kind = battle::EventKind::AttackLaunched;
    Event.tick = ReleaseTick;
    Event.due_tick = ReleaseTick + 12;
    Event.hit = Event.projectile = Event.high_arc = true;
    Event.aim_point = battle::Vec3{30.f, 0.f, 0.f};
    Session.RecordCombatEvents(*World, FVector::ZeroVector, FVector::ZeroVector, false);
    if (!TestEqual(TEXT("Exactly one boulder leaves the tail"), Session.Arrows.Num(), 1))
        return false;
    const auto Release = Session.CreatureMotionAt(Lizard, Creature::OrcSiegeLizard, nullptr,
        Session.Attacks.Find(Lizard.id.value), Simulation.tick);
    TestFalse(TEXT("The loaded boulder disappears on the release frame"), RegimentLizardShowsStone(Release.ShotAge));
    const FVector Socket = RegimentCreatureLaunchAt(Creature::OrcSiegeLizard, Release);
    TestTrue(TEXT("The tail reaches its apex on release"), Socket.Z > RegimentCreatureLaunchAt(Creature::OrcSiegeLizard, Lift).Z);
    TestTrue(TEXT("The visible projectile begins at the presented tail socket"),
        Session.Arrows[0].At(double(Simulation.tick), 0., 0.).GetLocation().Equals(Socket, .01));
    TestEqual(TEXT("The visual flight ends at the simulation impact tick"), Session.Arrows[0].EndTick, Event.due_tick);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentLightInfantryFlightTest, "RegimentBattle.Ancient.LightInfantryFlight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentLightInfantryFlightTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Presentation world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* ArrowMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
    auto* StoneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    int32 PaintSlot = INDEX_NONE;
    auto* JavelinMesh = MakeRegimentAncientMesh(*GetTransientPackage(), BuildRegimentLooseWeapon(battle::RangedWeapon::Javelin),
        UMaterial::GetDefaultMaterial(MD_Surface), PaintSlot);
    if (!TestNotNull(TEXT("Arrow placeholder mesh"), ArrowMesh) ||
        !TestNotNull(TEXT("Spherical stone mesh"), StoneMesh) ||
        !TestNotNull(TEXT("Javelin mesh"), JavelinMesh))
        return false;
    auto* Arrows = NewObject<UInstancedStaticMeshComponent>();
    auto* SlingShots = NewObject<UInstancedStaticMeshComponent>();
    auto* Javelins = NewObject<UInstancedStaticMeshComponent>();
    Arrows->SetStaticMesh(ArrowMesh);
    SlingShots->SetStaticMesh(StoneMesh);
    Javelins->SetStaticMesh(JavelinMesh);
    battle::World Simulation;
    Simulation.tick = 3;
    for (const auto Weapon : {battle::RangedWeapon::Bow, battle::RangedWeapon::Sling, battle::RangedWeapon::Javelin})
    {
        auto& Shooter = Simulation.units.emplace_back();
        Shooter.id.value = Simulation.units.size();
        Shooter.archer = true;
        Shooter.ranged_weapon = Weapon;
        auto& Launch = Simulation.events.emplace_back();
        Launch.id.value = Shooter.id.value;
        Launch.source = Shooter.id;
        Launch.kind = battle::EventKind::AttackLaunched;
        Launch.tick = 1;
        Launch.due_tick = 8;
        Launch.projectile = true;
        Launch.aim_point = battle::Vec3{30.f, 0.f};
    }

    FRegimentBattleSession Session(std::move(Simulation), false, {}, battle::MarchTerrain::OpenField);
    Session.SlingShotVisuals = SlingShots;
    Session.JavelinVisuals = Javelins;
    Session.RecordCombatEvents(*World, FVector::ZeroVector, FVector::ZeroVector, false);
    Session.PresentArrows(*Arrows, nullptr);
    TestEqual(TEXT("Only the bow launch populates the arrow mesh"), Arrows->GetInstanceCount(), 1);
    TestEqual(TEXT("The sling launch produces a stone"), SlingShots->GetInstanceCount(), 1);
    TestEqual(TEXT("The throwing launch produces a javelin"), Javelins->GetInstanceCount(), 1);
    FTransform Stone;
    if (TestTrue(TEXT("The sling stone is visible in flight"), SlingShots->GetInstanceTransform(0, Stone)))
        TestTrue(TEXT("A sling stone is smaller than the parent sphere"),
            Stone.GetScale3D().IsUniform() && Stone.GetScale3D().X > 0.0 && Stone.GetScale3D().X < .20);
    Session.Simulation.tick = 8;
    Session.PresentArrows(*Arrows, nullptr);
    FTransform Javelin;
    if (TestTrue(TEXT("The javelin remains visible through arrival"), Javelins->GetInstanceTransform(0, Javelin)))
    {
        TestTrue(TEXT("The javelin points in the direction of travel"), Javelin.GetRotation().GetAxisZ().X > .8);
        const FVector Tip = Javelin.TransformPosition(FVector(0, 0, JavelinMesh->GetBoundingBox().Max.Z));
        TestTrue(TEXT("The javelin tip reaches the aim point"), Tip.Equals(FVector(3000, 0, 12), .1));
    }
    TestFalse(TEXT("The last throw leaves an empty hand in recovery"), ShowsHeldJavelin(false, true, .8f));
    TestFalse(TEXT("The last throw leaves an empty hand at rest"), ShowsHeldJavelin(false));
    TestFalse(TEXT("Throwing clears the hand before drawing from reserve"), ShowsHeldJavelin(true, true, .5f));
    TestTrue(TEXT("Late recovery draws a javelin from reserve"), ShowsHeldJavelin(true, true, .8f));
    return !HasAnyErrors();
}
#endif

void FRegimentBattleSessionDeleter::operator()(FRegimentBattleSession* Session) const
{
    delete Session;
}

void FRegimentMissionDeleter::operator()(FRegimentMissionRuntime* InMission) const
{
    delete InMission;
}

void FRegimentMarchBoardDeleter::operator()(FRegimentMarchBoard* Board) const
{
    delete Board;
}

ARegimentBattleField::ARegimentBattleField()
{
    PrimaryActorTick.bCanEverTick = true;
    // The world refreshes PlayerCameraManager after PostPhysics. The view target and its blade
    // must both be in their current positions before that refresh.
    PrimaryActorTick.TickGroup = TG_PostPhysics;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("FieldOrigin")));

    BlueMarkers = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("BlueMarkers"));
    OrangeMarkers = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("OrangeMarkers"));
    for (auto* Markers : { BlueMarkers.Get(), OrangeMarkers.Get() })
    {
        Markers->SetupAttachment(GetRootComponent());
        Markers->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Markers->SetCastShadow(false);
        Markers->SetCanEverAffectNavigation(false);
    }

    ArrowVisuals = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("ArrowVisuals"));
    ArrowVisuals->SetupAttachment(GetRootComponent());
    ArrowVisuals->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ArrowVisuals->SetCastShadow(false);
    ArrowVisuals->SetCanEverAffectNavigation(false);

#define MERCENARY_ASSET(Name) TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/" Name)
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Sword(MERCENARY_ASSET("Mercenary_Sword"));
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> LongSword(MERCENARY_ASSET("Mercenary_Long_Sword"));
    static ConstructorHelpers::FObjectFinderOptional<USkeletalMesh> Bow(MERCENARY_ASSET("Mercenary_Bow"));
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Arrow(MERCENARY_ASSET("Mercenary_Arrow"));
#undef MERCENARY_ASSET
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Blue(TEXT("/Game/Battle/Materials/MI_RegimentFigureBlue"));
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Orange(TEXT("/Game/Battle/Materials/MI_RegimentFigureOrange"));
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Weapon(TEXT("/Game/Battle/Materials/MI_RegimentWeapon"));
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> FigurePart(TEXT("/Game/Battle/Materials/M_RegimentFigureParts"));
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> BlueBase(TEXT("/Game/Battle/Materials/M_RegimentMarkerBlue"));
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> OrangeBase(TEXT("/Game/Battle/Materials/M_RegimentMarkerOrange"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Block(TEXT("/Engine/BasicShapes/Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere"));
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Wood(TEXT("/Engine/BasicShapes/BasicShapeMaterial"));
    SwordsmanWeapon = Sword.Get();
    CaptainWeapon = LongSword.Get();
    ArcherWeapon = Bow.Get();
    BlueFigureMaterial = Blue.Get();
    OrangeFigureMaterial = Orange.Get();
    WeaponMaterial = Weapon.Get();
    FigurePartMaterial.Reset(FigurePart.Get());
    BlueMarkerMaterial = BlueBase.Get();
    OrangeMarkerMaterial = OrangeBase.Get();
    StaffBlock = Block.Object;
    StaffCylinder = Cylinder.Object;
    SpearPoint = Cone.Object;
    ProjectileSphere = Sphere.Object;
    TimberMaterial = Wood.Get();
    ArrowVisuals->SetStaticMesh(Arrow.Get());
}

ARegimentBattleField::~ARegimentBattleField() = default;

void ARegimentBattleField::BeginPlay()
{
    Super::BeginPlay();
    if (GetNetMode() != NM_Standalone)
    {
        SetActorTickEnabled(false);
        return;
    }
    if (TimberMaterial)
    {
        auto* Timber = UMaterialInstanceDynamic::Create(TimberMaterial, this);
        Timber->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(FColor(116, 69, 38)));
        Timber->SetScalarParameterValue(TEXT("Roughness"), .90f);
        TimberMaterial = Timber;
    }
    // These components are still serialized in older levels.
    for (auto* LegacyBase : {BlueMarkers.Get(), OrangeMarkers.Get()})
    {
        LegacyBase->ClearInstances();
        LegacyBase->SetHiddenInGame(true);
    }
    if (WeaponMaterial)
        ArrowVisuals->SetMaterial(0, WeaponMaterial);
    StartAdmittedGameplay();
}

void ARegimentBattleField::StartAdmittedGameplay()
{
    const auto UseLaunchArguments = RegimentAuth::ConsumeStartup(RegimentAuth::CanPlay(), bUsedLaunchArguments);
    if (!UseLaunchArguments)
        return;
    const TCHAR* CommandLine = *UseLaunchArguments ? FCommandLine::Get() : TEXT("");
    bGameplayStarted = true;
    bSmokeRun = FParse::Param(CommandLine, TEXT("RegimentBattleSmoke"));
    if (bSmokeRun || FParse::Param(CommandLine, TEXT("RegimentFieldOnly")))
    {
        StandaloneBoard.Reset(FRegimentMarchBoard::CreateStandalone(*this, GetActorLocation()).Release());
        StartBattle();
    }
    else
        Mission.Reset(new FRegimentMissionRuntime(*this,
            FParse::Param(CommandLine, TEXT("RegimentMissionSmoke")), CommandLine));
}

bool ARegimentBattleField::StartBattle()
{
    if (!RegimentAuth::CanPlay())
        return false;
    if (!bSmokeRun && !(Mission && Mission->bSmoke) && GetWorld()->AllowAudioPlayback())
        RegimentVoiceOrders::Prewarm();
    const bool bCampaign = Mission && Mission->TacticalScenario.has_value();
    auto Scenario = bCampaign ? *Mission->TacticalScenario : MakeBattle();
    const auto& Settings = RegimentOfficerSettings();
    Scenario.rules.stationary_threat_facing = Settings.StationaryThreatFacing();
    Scenario.rules.manual_power_ring_team = Settings.ManualPowerRing() ? std::optional<int32>(0) : std::nullopt;
    Scenario.rules.stationary_death_ring_team = Settings.DeathRingApproach() ? std::nullopt : std::optional<int32>(0);
    Scenario.rules.local_player_signals = true;
    if (!bCampaign)
        Scenario.rules.close_ranged_casualty_gaps = Scenario.rules.regiment_tactics;
    const TCHAR* CommandLine = FCommandLine::Get();
    Scenario.rules.tactical_command = RegimentSiegePotential::UseTacticalCommand(CommandLine);
    auto Created = battle::CreateWorld(Scenario, 42);
    if (!Created)
    {
        const FString Reason = Created.diagnostics.empty()
            ? FString(TEXT("no diagnostic")) : FString(UTF8_TO_TCHAR(Created.diagnostics.front().message.c_str()));
        UE_LOG(LogRegimentBattle, Error, TEXT("BattleCore rejected the field scenario: %s"), *Reason);
        if (bSmokeRun || (Mission && Mission->bSmoke))
            FPlatformMisc::RequestExitWithStatus(false, 1);
        HudState.Status = ERegimentBattleStatus::Failed;
        return false;
    }
    const bool bRestarting = Session.IsValid();
    FRegimentBattlePlayback Playback = Session ? Session->Playback : FRegimentBattlePlayback{};
    Playback.SetOfficerSelection(false);
    Playback.ResetClock();
    ClearBattle();
    const auto Field = bCampaign ? Mission->GetPreset().Field : battle::MarchField{};
    const auto Terrain = bCampaign ? Mission->GetPreset().Terrain : battle::MarchTerrain::OpenField;
    const FGuid PresetId = bCampaign ? Mission->GetPreset().Id : FGuid{};
    Created.value.paced_playback = true;
    Session.Reset(new FRegimentBattleSession(std::move(Created.value), bCampaign, Field, Terrain, PresetId));
    Session->Units.Reserve(int32(Session->Simulation.units.size()));
    FString PotentialMode;
    if (FParse::Value(CommandLine, TEXT("-RegimentSiegePotential="), PotentialMode))
    {
        using namespace RegimentSiegePotential;
        const EMode Mode = ParseMode(PotentialMode);
        if (IsModeAvailable(Mode, Session->Simulation.scenario.fortress && !Session->Simulation.siege_segments.empty()))
            Session->SiegePotential.Mode = Mode;
    }
#if WITH_DEV_AUTOMATION_TESTS
    Session->bBuildCrisisPreview = !bCampaign && FApp::IsUnattended() &&
        FParse::Param(CommandLine, TEXT("RegimentFieldOnly")) && FParse::Param(CommandLine, TEXT("RegimentCrisisPreview"));
#endif
    if (FParse::Param(CommandLine, TEXT("RegimentPerfReport")))
    {
        int32 PerfTicks = 400;
        FParse::Value(CommandLine, TEXT("RegimentPerfTicks="), PerfTicks);
        FString OutputPath;
        FParse::Value(CommandLine, TEXT("RegimentPerfOutput="), OutputPath);
        FString CameraMode;
        FParse::Value(CommandLine, TEXT("RegimentPerfCamera="), CameraMode);
        Session->bPerfOfficerView = CameraMode.Equals(TEXT("officer"), ESearchCase::IgnoreCase);
        const bool bScripted = Session->bPerfOfficerView || CameraMode.Equals(TEXT("overview"), ESearchCase::IgnoreCase);
        Session->bPerfBaselinePresentation = FParse::Param(CommandLine, TEXT("RegimentPerfBaselinePresentation"));
        Session->bPerfFullDetail = Session->Simulation.units.size() <= 500 &&
            FParse::Param(CommandLine, TEXT("RegimentPerfDisableLod"));
        Session->Perf.Emplace(FMath::Clamp(PerfTicks, 1, 10000), MoveTemp(OutputPath), Session->bPerfFullDetail,
            bScripted);
        if (bCampaign && Terrain == battle::MarchTerrain::EasternDaykan)
            Session->DaykanSceneryLoaded = Mission->HasDaykanScenery();
        int32 KeepFallen = -1;
        if (FParse::Value(CommandLine, TEXT("RegimentPerfKeepFallen="), KeepFallen) && (KeepFallen == 0 || KeepFallen == 1))
            Session->PerfKeepFallen = KeepFallen == 1;
        Session->bQueueInitialPossession = !bScripted && FParse::Param(CommandLine, TEXT("RegimentPerfOfficer"));
    }
    else if (bCampaign && Mission->GetPreset().FigureTarget >= MissionMaxFigureTarget)
    {
        if (!bRestarting)
            Playback.SetSpeed(ERegimentBattleSpeed::Half);
        Session->bQueueInitialPossession = true;
    }
    std::string PolicyWeights;
    if (bCampaign)
        Session->GroupPolicy = RequestedGroupPolicy(Mission->GetPreset().Era.Id, PolicyWeights);
    const auto Options = RegimentGroupPolicy::SimulationOptions(Session->GroupPolicy ? &*Session->GroupPolicy : nullptr);
    Session->Trace.Configure(Session->TraceGrid, std::move(PolicyWeights), Options.group_order_commitment);
    if (!Session->Simulation.scenario.fortress && (!Mission || Mission->GetPreset().Era.Id != TEXT("magical_medieval")))
        Session->CommandCapture = FRegimentCommandCapture::Configure();
    if (bCampaign)
    {
        const auto& Preset = Mission->GetPreset();
        if (!Mission->bSmoke && !Preset.bSmokeExercise)
        {
            auto& Progress = Session->MissionProgress.Emplace(Preset, Session->Simulation);
            Session->bQueueInitialPossession |= Progress.StartsPossessed();
        }
    }
    if (bSmokeRun)
        Session->MeleeSmoke.Emplace();
    if (Mission)
        Mission->BeginBattleReport(Session->Perf || bSmokeRun || Mission->bSmoke ? nullptr : &Session->Simulation);
    Session->Playback = Playback;
    Session->Audio.SetPaused(Playback.IsPaused());
    PresentedTick.Reset();
    HudState = {};
    FactionMaterials[0] = FactionMaterials[1] = nullptr;
    AncientFigureMaterials[0] = AncientFigureMaterials[1] = nullptr;
    if (FigurePartMaterial.IsValid())
    {
        const auto MakeSurface = [&](const FLinearColor& Color, ERegimentFigureSurface Surface)
        {
            auto* Material = UMaterialInstanceDynamic::Create(FigurePartMaterial.Get(), this);
            Material->SetVectorParameterValue(TEXT("PartColor"), Color);
            Material->SetScalarParameterValue(TEXT("PartSurface"), float(Surface));
            return Material;
        };
        Session->FigureWood.Reset(MakeSurface(FLinearColor(.15f, .078f, .039f), ERegimentFigureSurface::Wood));
        Session->FigureSteel.Reset(MakeSurface(FLinearColor(.23f, .25f, .27f), ERegimentFigureSurface::Metal));
    }
    auto* BaseMaterial = TimberMaterial ? TimberMaterial->GetMaterial() : nullptr;
    if (!Session->Simulation.scenario.siege_mantlets.empty() || !Session->Simulation.siege_mantlets.empty())
    {
        int32 PaintSlot = INDEX_NONE;
        if (auto* Mesh = MakeRegimentAncientMesh(*this, BuildRegimentSiegeMantlet(), BaseMaterial, PaintSlot))
        {
            auto* Instances = NewFigureComponent<UInstancedStaticMeshComponent>(*this, *GetRootComponent());
            Instances->SetStaticMesh(Mesh);
            Instances->RegisterComponent();
            Instances->SetComponentTickEnabled(false);
            const FVector Origin = GetBattleOrigin();
            for (const auto& Mantlet : Session->Simulation.scenario.siege_mantlets)
            {
                const FQuat Facing(FVector::UpVector, Mantlet.yaw);
                const FVector Ground = Session->WorldLocation(Mantlet.position, Origin);
                Instances->AddInstance(FTransform(Facing, Ground), true);
            }
            for (const auto& Mantlet : Session->Simulation.siege_mantlets)
            {
                const FQuat Facing(FVector::UpVector, Mantlet.pose.yaw);
                const FVector Ground = Session->WorldLocation(Mantlet.pose.position, Origin);
                Instances->AddInstance(FTransform(Facing, Ground), true);
            }
            Session->SiegeMantlets = Instances;
        }
    }
    ERegimentHistoricalFigure HistoricalProfiles[MissionRosterCapacity] = {};
    FStringView EraId;
    bool bNapoleonic = false;
    if (bCampaign)
    {
        const auto& Selection = Mission->GetPreset().Era;
        if (const auto* Era = RegimentEraCatalog::Find(Selection.Id))
        {
            EraId = Era->Id;
            Session->EraId = EraId;
            Session->bAncient = Era->Id == TEXT("ancient");
            bNapoleonic = Era->Id == TEXT("napoleonic");
            Session->Factions[0] = RegimentEraCatalog::FindFaction(*Era, Selection.BlueFaction);
            Session->Factions[1] = RegimentEraCatalog::FindFaction(*Era, Selection.OrangeFaction);
            const auto& Roster = Mission->GetPreset().Roster;
            for (int32 Slot = 0; Slot < MissionRosterCapacity; ++Slot)
            {
                const auto& Entry = Roster[Slot];
                const auto* Faction = RegimentEraCatalog::RosterFaction(Era, Session->Factions[MissionTeam(Slot)], Entry);
                Session->RosterFactions[Slot] = Faction;
                if (bNapoleonic && Faction)
                    Session->BakerRifles[Slot] = RegimentUsesBakerRifles(*Faction, Roster[Slot]);
                if (Faction && Entry.bCavalry)
                    Session->MountedProfiles[Slot] = RegimentEraCatalog::MountedTroop(*Faction, Entry.MountedClass, Entry.MountedProfile);
                if (Session->bAncient || bNapoleonic || EraId == TEXT("magical_medieval"))
                    HistoricalProfiles[Slot] = RegimentHistoricalProfile(Entry.InfantryProfile);
                if (EraId == TEXT("magical_medieval"))
                    Session->DragonProfiles[Slot] = DragonProfile(Entry.InfantryProfile);
                if (EraId == TEXT("magical_medieval") && Session->MountedProfiles[Slot])
                    HistoricalProfiles[Slot] = RegimentHistoricalProfile(Session->MountedProfiles[Slot]->ArchetypeId.ToString());
                if (Faction && bNapoleonic)
                {
                    const auto* Infantry = Faction->InfantryProfiles.Find(Roster[Slot].InfantryProfile);
                    const auto* Ranged = Infantry ? &Infantry->Troop : RegimentEraCatalog::RangedTroop(*Faction, Roster[Slot].RangedClass);
                    Session->bKneelingFireProfiles[Slot] = Ranged && Ranged->bKneelingFire;
                }
            }
            if (Scenario.command_setup)
                for (const auto& Node : Scenario.command_setup->hierarchy.nodes)
                {
                    if (Node.level != battle::command::Level::Group || Node.children.empty())
                        continue;
                    const auto ChildFaction = [&](battle::command::NodeId Child)
                    {
                        return Child && Child.value <= MissionRosterCapacity ? Session->RosterFactions[Child.value - 1] : nullptr;
                    };
                    const auto* Faction = ChildFaction(Node.children.front());
                    if (!Faction || Faction == Session->Factions[Node.team] ||
                        !std::ranges::all_of(Node.children, [&](const auto Child) { return ChildFaction(Child) == Faction; }))
                        continue;
                    if (const auto Officer = std::ranges::find(Scenario.officers, Node.commander, &battle::OfficerSpec::id);
                        Officer != Scenario.officers.end())
                        Session->GroupOfficerFactions.Add(Officer->unit.value, Faction);
                }
            for (int32 Team = 0; Team < 2; ++Team)
            {
                if (const auto* Faction = Session->Factions[Team])
                {
                    (Team == 0 ? HudState.BlueFaction : HudState.OrangeFaction) = FText::FromString(Faction->Name);
                    if (BaseMaterial)
                    {
                        auto* Paint = UMaterialInstanceDynamic::Create(BaseMaterial, this);
                        Paint->SetVectorParameterValue(TEXT("Color"), Faction->Heraldry);
                        FactionMaterials[Team] = Paint;
                    }
                    if (FigurePartMaterial.IsValid())
                    {
                        auto* Paint = UMaterialInstanceDynamic::Create(FigurePartMaterial.Get(), this);
                        Paint->SetVectorParameterValue(TEXT("PartColor"), Faction->Heraldry);
                        Paint->SetScalarParameterValue(TEXT("PartSurface"), float(ERegimentFigureSurface::Wood));
                        Session->ShieldPaint[Team].Reset(Paint);
                    }
                    if (Faction->Visual != ERegimentEraVisual::Classic && !Session->EraHeadgear.Contains(Faction->Visual))
                        Session->EraHeadgear.Add(Faction->Visual).Create(*this,
                            BuildRegimentEraHeadgear(Faction->Visual), BaseMaterial);
                    if (Faction->Visual == ERegimentEraVisual::Sengoku)
                        for (int32 Variant = 0; Variant < RegimentSengokuBannerVariantCount; ++Variant)
                            if (auto& Banner = Session->SengokuBanners[Variant]; !Banner.Mesh)
                                Banner.Create(*this, BuildRegimentSengokuBanner(Variant), BaseMaterial);
                    if (Session->bAncient || Faction->Visual != ERegimentEraVisual::Classic)
                    {
                        if (auto* TeamMaterial = Team == 0 ? BlueFigureMaterial.Get() : OrangeFigureMaterial.Get())
                        {
                            auto* Cloth = UMaterialInstanceDynamic::Create(TeamMaterial, this);
                            Cloth->SetVectorParameterValue(TEXT("TeamTint"), Faction->Heraldry);
                            Cloth->SetScalarParameterValue(TEXT("TeamTintStrength"), .49f);
                            AncientFigureMaterials[Team] = Cloth;
                        }
                    }
                }
            }
        }
    }
    bool bArcane = false;
    bool bSling = false;
    bool bJavelin = false;
    bool bBowProjectiles = false;
    if (Session->bCampaign && Session->Simulation.command_state &&
        std::ranges::any_of(Session->Simulation.command_state->hierarchy.nodes, [](const auto& Node)
        {
            return Node.level == battle::command::Level::Army;
        }))
        Session->AdjutantKit.Create(*this, BuildRegimentAdjutantKit(), BaseMaterial);
    Session->HistoricalFigures.Reserve(int32(Session->Simulation.units.size()));
    for (const auto& Unit : Session->Simulation.units)
    {
        const int32 Side = battle::UnitTeam(Session->Simulation, Unit) == 0 ? 0 : 1;
        if (Unit.alive)
            ++(Side == 0 ? HudState.BlueStarting : HudState.OrangeStarting);
        const auto Creature = Session->FantasyCreature(Unit);
        const auto Crew = Session->FantasyCrew(Unit, Side);
        if (Creature && Unit.dragon_body_wound_limit)
            Session->DragonFigures.Add(Unit.id);
        if (Creature && !Session->FantasyCreatures.Contains(*Creature))
            Session->FantasyCreatures.Add(*Creature).CreateCreature(*this, *Creature, BaseMaterial);
        if (Crew && !Session->FantasyCrews.Contains(*Crew))
            Session->FantasyCrews.Add(*Crew).Create(*this, BuildRegimentHistoricalProxy(*Crew), BaseMaterial);
        if (!Creature && Unit.platform != battle::BattlePlatform::None && !Session->Platforms.Contains(Unit.platform))
        {
            auto Model = BuildRegimentAncientPlatform(Unit.platform);
            if (Crew)
                Model = RegimentPlatformSection(Model, false);
            Session->Platforms.Add(Unit.platform).Create(*this, Model, BaseMaterial);
            if (battle::IsSiegeEngine(Unit.platform) || Unit.platform == battle::BattlePlatform::ScythedChariot)
                Session->PlatformIdle.Add(Unit.platform).Create(*this, Model, BaseMaterial);
            const auto AddTrain = [&](RegimentFieldGun::ETrainVehicle Vehicle)
            {
                const int32 Index = int32(Vehicle);
                const auto Train = RegimentFieldGun::BuildTrainVehicle(Vehicle);
                Session->FieldGunTrain[Index].Create(*this, Train, BaseMaterial);
                Session->FieldGunTrainIdle[Index].Create(*this, Train, BaseMaterial);
            };
            if (RegimentFieldGun::HasTrain(Unit.platform, Session->EraId))
                for (int32 Index = 0; Index < UE_ARRAY_COUNT(Session->FieldGunTrain); ++Index)
                    AddTrain(RegimentFieldGun::ETrainVehicle(Index));
            else if (Unit.platform == battle::BattlePlatform::FieldGun)
                AddTrain(RegimentFieldGun::ETrainVehicle::Caisson);
        }
        if (Unit.field_gun_class == battle::FieldGunClass::Light && !Session->LightGunCarriage.Mesh)
        {
            Session->LightGunCarriage.Create(*this, RegimentFieldGun::BuildLightGunCarriage(), BaseMaterial);
            Session->LightGunCrew.Create(*this, RegimentFieldGun::BuildLightGunCrew(), BaseMaterial);
        }
        if (Session->CommandFigure(Unit.id) == ECommandFigure::Musician)
        {
            const ERegimentInstrument Model = Session->MusicianInstrument(Unit, Side);
            if (!Session->Instruments.Contains(Model))
                Session->Instruments.Add(Model).Create(*this, RegimentMusicians::Build(Model, Session->bAncient), BaseMaterial);
        }
        if (Unit.time_skiff && !Session->TimeSkiff.Mesh)
            Session->TimeSkiff.Create(*this, BuildRegimentElfTimeSkiff(), BaseMaterial, true);
        bArcane |= !Creature && Unit.ranged_weapon == battle::RangedWeapon::Arcane;
        bSling |= Unit.ranged_weapon == battle::RangedWeapon::Sling;
        bJavelin |= Unit.ranged_weapon == battle::RangedWeapon::Javelin;
        bBowProjectiles |= !Creature && Unit.ranged_weapon == battle::RangedWeapon::Bow &&
            Unit.platform == battle::BattlePlatform::None;
        auto Dress = ERegimentHistoricalFigure::None;
        const auto Command = Session->CommandFigure(Unit.id);
        if (Command == ECommandFigure::Standard)
        {
            if (const auto* Faction = Session->FigureFaction(Unit, Side))
            {
                const auto Style = RegimentFieldStandard(EraId, Faction->Id);
                if (!Session->FieldStandards.Contains(Style))
                    Session->FieldStandards.Add(Style).Create(*this, BuildRegimentFieldStandard(Style), BaseMaterial);
            }
        }
        if (const auto* Faction = Session->FigureFaction(Unit, Side); Faction && Unit.platform == battle::BattlePlatform::None)
        {
            if (Faction->Visual != ERegimentEraVisual::Classic && !Session->EraHeadgear.Contains(Faction->Visual))
                Session->EraHeadgear.Add(Faction->Visual).Create(*this, BuildRegimentEraHeadgear(Faction->Visual), BaseMaterial);
            const auto Profile = Unit.regiment && Unit.regiment.value <= MissionRosterCapacity
                ? HistoricalProfiles[Unit.regiment.value - 1] : ERegimentHistoricalFigure::None;
            const bool bMounted = Unit.troop == battle::UnitTroop::Mounted;
            const auto* MountedProfile = bMounted && Unit.regiment && Unit.regiment.value <= MissionRosterCapacity
                ? Session->MountedProfiles[Unit.regiment.value - 1] : nullptr;
            const bool bSengoku = Faction->Visual == ERegimentEraVisual::Sengoku;
            const bool bFantasy = EraId == TEXT("magical_medieval");
            const bool bTroll = bFantasy && battle::EffectiveMonsterKind(Unit) == battle::MonsterKind::Troll;
            const auto& Officers = Session->Simulation.officers;
            const auto Mage = bFantasy && Command != ECommandFigure::None
                ? std::ranges::find(Officers, Unit.id, &battle::OfficerSpec::unit) : Officers.end();
            const bool bZombieNecromancer = Mage != Officers.end() && Mage->role == 2 &&
                Faction->Id == TEXT("undead") && (Profile == ERegimentHistoricalFigure::GraveZombie ||
                    Profile == ERegimentHistoricalFigure::GravePlagueZombie);
            if (bFantasy && (Unit.bansrot == battle::BansrotProfile::Marshal || (bTroll && Faction->Id == TEXT("bansrot"))))
                Dress = ERegimentHistoricalFigure::BansrotMarshal;
            else if (bTroll)
                Dress = ERegimentHistoricalFigure::OrcTroll;
            else if (bMounted && Mage != Officers.end() && Faction->Id == TEXT("undead") && Mage->magic_school != battle::MagicSchool::None)
                Dress = ERegimentHistoricalFigure::GraveMountedNecromancer;
            else if (bZombieNecromancer)
            {
                Dress = RegimentGraveMageStyle(Unit.id.value);
                Session->ZombieNecromancers.Add(Unit.id.value);
            }
            else if (Mage != Officers.end() && Mage->magic_school != battle::MagicSchool::None)
            {
                Dress = RegimentFantasyMageStyle(Faction->Id, Mage->magic_school);
                if (Dress == ERegimentHistoricalFigure::GraveMage)
                    Dress = RegimentGraveMageStyle(Unit.id.value);
            }
            else if (MountedProfile && MountedProfile->MountClass == ERegimentMountClass::Camel)
                Dress = ERegimentHistoricalFigure::CamelRider;
            else if (bSengoku)
                Dress = RegimentSengokuStyle(Unit);
            else if (Command == ECommandFigure::None)
                Dress = RegimentHistoricalStyle(Profile, Faction->Id, Unit, EraId);
            else if (bFantasy && Faction->Id == TEXT("orcs") && Command == ECommandFigure::General && !bMounted)
                Dress = ERegimentHistoricalFigure::OrcChief;
            else if (bFantasy && Faction->Id == TEXT("elves") && !bMounted && Command == ECommandFigure::Standard)
                Dress = ERegimentHistoricalFigure::ElfWarden;
            else
                Dress = RegimentHistoricalOfficerStyle(Faction->Id, Unit, EraId,
                    FigurePriority(Command) == ERegimentLodPriority::Command || Command == ECommandFigure::Bodyguard);
            Dress = RegimentZombieStyle(Dress, Unit.id.value);
            if (Session->bAncient && Command == ECommandFigure::Musician)
            {
                const auto Instrument = Session->MusicianInstrument(Unit, Side);
                const TPair<ERegimentHistoricalFigure, ERegimentInstrument> Key(Dress, Instrument);
                if (!Session->MusicianProxies.Contains(Key))
                    if (const auto Hold = RegimentMusicians::AncientWindHold(Instrument, 0.))
                        Session->MusicianProxies.Add(Key).Create(*this, BuildRegimentAncientMusicianProxy(
                            Dress, *Hold, RegimentMusicians::Build(Instrument, true)), BaseMaterial);
            }
            if (Dress != ERegimentHistoricalFigure::None && !Session->HistoricalDress.Contains(Dress))
            {
                const auto Model = BuildRegimentHistoricalDress(Dress);
                const bool bZombie = RegimentZombieFigure(Dress);
                const bool bOrcSkin = RegimentOrcSkinFigure(Dress);
                const bool bTintSkin = bZombie || bOrcSkin;
                const auto TintMaterial = bZombie ? ERegimentAncientMaterial::ZombieSkin :
                    bOrcSkin ? ERegimentAncientMaterial::OrcSkin : ERegimentAncientMaterial::Hide;
                auto& Outfit = Session->HistoricalDress.Add(Dress);
                for (int32 Index = 0; Index < int32(ERegimentFigureAnchor::Count); ++Index)
                {
                    auto& Segment = Outfit.Segments[Index];
                    Segment.Create(*this,
                        RegimentHistoricalDressSegment(Model, ERegimentFigureAnchor(Index)), BaseMaterial, bTintSkin, TintMaterial);
                    Segment.bCastShadow = Dress == ERegimentHistoricalFigure::BansrotMarshal;
                }
                const auto Mount = bMounted ? BuildRegimentHistoricalMount(Dress) : FRegimentAncientFigure{};
                const bool bHasHistoricalMount = !Mount.Parts.IsEmpty();
                Session->HistoricalProxies.Add(Dress).CreateHistoricalProxy(*this, Dress, false, BaseMaterial,
                    bTintSkin || (bMounted && (bHasHistoricalMount || Dress >= ERegimentHistoricalFigure::Egyptian)),
                    TintMaterial);
                if (bMounted && IsPegasusFigure(Dress))
                {
                    Session->FlyingMounts.Add(Dress).Create(*this, BuildRegimentHistoricalMount(Dress, true), BaseMaterial, true);
                    Session->FlyingProxies.Add(Dress).CreateHistoricalProxy(*this, Dress, true, BaseMaterial, true);
                }
                if (Dress == ERegimentHistoricalFigure::Sarissa)
                    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Session->SarissaProxies); ++Index)
                        Session->SarissaProxies[Index].Create(*this,
                            BuildRegimentHistoricalProxy(Dress, ERegimentSarissaRank(Index + 1)), BaseMaterial);
                auto* GeneratedMount = bHasHistoricalMount ? &Session->HistoricalMounts.Add(Dress) : nullptr;
                if (GeneratedMount)
                    GeneratedMount->Create(*this, Mount, BaseMaterial, true);
                if (bMounted && (!GeneratedMount || !GeneratedMount->Mesh))
                    Session->HistoricalTack.Add(Dress).Create(*this, BuildRegimentHistoricalTack(Dress), BaseMaterial);
                if (bSengoku || bFantasy)
                {
                    const auto Weapon = bSengoku ? BuildRegimentSengokuWeapon(Dress) : BuildRegimentFantasyWeapon(Dress);
                    if (!Weapon.Parts.IsEmpty())
                        Session->RiggedWeapons.Add(Dress).Create(*this, Weapon, BaseMaterial);
                }
            }
            if (!Unit.archer)
            {
                const auto Shield = Session->EquippedShield(Side, Dress, bMounted, Unit, Command);
                if (Shield && !Session->AncientShields.Contains(*Shield))
                    Session->AncientShields.Add(*Shield).Create(*this, BuildRegimentAncientShield(*Shield), BaseMaterial);
                if (Session->bAncient && Shield && WearsOfficerShield(Command, Unit) && !Session->OfficerShields.Contains(*Shield))
                    Session->OfficerShields.Add(*Shield).Create(*this, BuildRegimentAncientShield(*Shield, true), BaseMaterial);
            }
            const auto HandProp = HistoricalHandProp(Session->bAncient, Dress, Unit);
            if (Command == ECommandFigure::None && HandProp != battle::RangedWeapon::None &&
                !Session->LooseWeapons.Contains(HandProp))
                Session->LooseWeapons.Add(HandProp).Create(*this, BuildRegimentLooseWeapon(HandProp), BaseMaterial);
        }
        if (auto* Kit = Session->CommandKit(Command, Dress); Kit && !Kit->Mesh && Session->bCampaign)
            Kit->Create(*this, Command == ECommandFigure::Adjutant ? BuildRegimentAdjutantKit() :
                BuildRegimentLeaderKit(Command == ECommandFigure::General), BaseMaterial);
        Session->HistoricalFigures.Add(Dress);
    }
    const auto AddProjectile = [&](UStaticMesh* Shape, TOptional<FColor> Color = {})
    {
        auto* Mesh = NewFigureComponent<UInstancedStaticMeshComponent>(*this, *GetRootComponent());
        Mesh->SetStaticMesh(Shape);
        Mesh->SetCastShadow(false);
        if (BaseMaterial && Color)
        {
            auto* Paint = UMaterialInstanceDynamic::Create(BaseMaterial, Mesh);
            Paint->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(Color.GetValue()));
            Mesh->SetMaterial(0, Paint);
        }
        Mesh->RegisterComponent();
        Mesh->SetComponentTickEnabled(false);
        return Mesh;
    };
    if (ProjectileSphere && (Session->FantasyCreatures.Contains(ERegimentFantasyCreature::OrcSiegeLizard) ||
        Session->Platforms.Contains(battle::BattlePlatform::Catapult) ||
        Session->Platforms.Contains(battle::BattlePlatform::FieldGun)))
        Session->StoneVisuals = AddProjectile(ProjectileSphere, FColor(117, 122, 128));
    if (ProjectileSphere && bSling)
        Session->SlingShotVisuals = AddProjectile(ProjectileSphere, FColor(119, 111, 95));
    if (bJavelin)
    {
        using W = battle::RangedWeapon;
        auto& Javelin = Session->LooseWeapons.FindOrAdd(W::Javelin);
        if (!Javelin.Mesh)
            Javelin.Create(*this, BuildRegimentLooseWeapon(W::Javelin), BaseMaterial);
        if (Javelin.Mesh)
            Session->JavelinVisuals = AddProjectile(Javelin.Mesh.Get());
    }
    if (!Session->HistoricalDress.IsEmpty() || !Session->EraHeadgear.IsEmpty())
        for (int32 Index = 0; Index < int32(ERegimentCostumeFace::Count); ++Index)
            Session->CostumeFaces[Index].Create(*this, BuildRegimentCostumeFace(ERegimentCostumeFace(Index)), BaseMaterial, true);
    if (ProjectileSphere && bArcane)
        Session->ArcaneVisuals = AddProjectile(ProjectileSphere, FColor(89, 183, 254));
    if (bBowProjectiles)
    {
        FRegimentAncientFigure Jet;
        // The narrow point of the taper follows enchanted arrow trails.
        Jet.Parts.Add({ERegimentAncientPrimitive::Taper, ERegimentAncientMaterial::Paint,
            FTransform(FQuat::Identity, FVector::ZeroVector, FVector(100.))});
        Jet.Bounds = FBox(FVector(-50.), FVector(50.));
        int32 PaintSlot;
        auto* JetMesh = MakeRegimentAncientMesh(*this, Jet, BaseMaterial, PaintSlot);
        const auto AddJetLayer = [&](FColor Color, float Brightness)
        {
            auto* Component = AddProjectile(JetMesh);
            if (BaseMaterial && PaintSlot != INDEX_NONE)
            {
                auto* Paint = UMaterialInstanceDynamic::Create(BaseMaterial, Component);
                Paint->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(Color) * Brightness);
                Component->SetMaterial(PaintSlot, Paint);
            }
            return Component;
        };
        if (bBowProjectiles && JetMesh)
        {
            Session->ArrowFlameVisuals[0] = AddJetLayer(FColor(255, 214, 98), 3.4f);
            Session->ArrowFlameVisuals[1] = AddJetLayer(FColor(255, 104, 24), 2.6f);
        }
    }
    if (ProjectileSphere && Mission && Mission->GetPreset().Era.Id == TEXT("magical_medieval"))
    {
        auto* CrossingMaterial = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/Battle/Materials/M_RegimentSpellGlow.M_RegimentSpellGlow"));
        FRegimentAncientFigure Ember;
        Ember.Parts.Add({ERegimentAncientPrimitive::BeveledBlock, ERegimentAncientMaterial::Paint,
            FTransform(FQuat::Identity, FVector::ZeroVector, FVector(85, 76, 100))});
        Ember.Bounds = FBox(FVector(-42.5, -38, -50), FVector(42.5, 38, 50));
        int32 EmberSlot;
        auto* EmberMesh = MakeRegimentAncientMesh(*this, Ember, BaseMaterial, EmberSlot);
        FRegimentAncientFigure Flame;
        for (const double Side : {-1., 0., 1.})
        {
            const FVector Size(Side == 0. ? 60. : 35., Side == 0. ? 55. : 32., Side == 0. ? 100. : 66.);
            const FTransform Tongue(FRotator(9. + Side * 18., 0, Side * 12.), FVector(Side * 22., Side * 9., Size.Z * .5 - 50.), Size);
            Flame.Parts.Add({ERegimentAncientPrimitive::Taper, ERegimentAncientMaterial::Paint, Tongue, ERegimentAncientFeature::None});
            Flame.Bounds += FBox(FVector(-.5), FVector(.5)).TransformBy(Tongue);
        }
        int32 FlameSlot;
        auto* FlameMesh = MakeRegimentAncientMesh(*this, Flame, BaseMaterial, FlameSlot);
        const auto SpellMeshPart = [](FRegimentAncientFigure& Model, ERegimentAncientPrimitive Shape, const FTransform& Pose)
        {
            Model.Parts.Add({Shape, ERegimentAncientMaterial::Paint, Pose, ERegimentAncientFeature::None});
            Model.Bounds += FBox(FVector(-.5), FVector(.5)).TransformBy(Pose);
        };
        FRegimentAncientFigure Sprout;
        for (const double Side : {-1., 0., 1.})
        {
            const double Height = Side == 0. ? 100. : 74.;
            const FVector Size(Side == 0. ? 14. : 11., Side == 0. ? 12. : 8., Height);
            SpellMeshPart(Sprout, ERegimentAncientPrimitive::Taper,
                FTransform(FRotator(24. * Side, 33. * Side, 9. * Side), FVector(18. * Side, 4. * Side, Height * .5 - 50.), Size));
        }
        int32 GrassSlot;
        auto* GrassMesh = MakeRegimentAncientMesh(*this, Sprout, BaseMaterial, GrassSlot);
        FRegimentAncientFigure Aura;
        for (int32 Mark = 0; Mark < 12; ++Mark)
        {
            const double Angle = 2. * UE_PI * Mark / 12.;
            const FVector Radial(FMath::Cos(Angle), FMath::Sin(Angle), 0.);
            const FVector Tangent(-Radial.Y, Radial.X, 0.);
            SpellMeshPart(Aura, ERegimentAncientPrimitive::BeveledBlock,
                FTransform(Tangent.Rotation(), Radial * 46. + FVector(0., 0., (Mark % 3) * 22.),
                    FVector(16., 3., 3.)));
            if (Mark % 3 == 0)
                SpellMeshPart(Aura, ERegimentAncientPrimitive::Taper,
                    FTransform(FQuat(FVector::UpVector, Angle), Radial * 43. + FVector::UpVector * 58., FVector(4., 4., 14.)));
        }
        int32 AuraSlot;
        auto* AuraMesh = MakeRegimentAncientMesh(*this, Aura, BaseMaterial, AuraSlot);
        FRegimentAncientFigure Stone;
        SpellMeshPart(Stone, ERegimentAncientPrimitive::BeveledBlock,
            FTransform(FRotator(-11, 6, 9), FVector(-8, 0, -3), FVector(79, 84, 100)));
        SpellMeshPart(Stone, ERegimentAncientPrimitive::Frustum,
            FTransform(FRotator(21, -19, 17), FVector(22, 8, 7), FVector(59, 72, 86)));
        int32 StoneSlot;
        auto* StoneMesh = MakeRegimentAncientMesh(*this, Stone, BaseMaterial, StoneSlot);
        for (int32 Index = 0; Index < RegimentMagicEffects::BatchCount; ++Index)
        {
            if (Index == RegimentMagicEffects::DemonBodyBatch || Index == RegimentMagicEffects::DemonLeftWingBatch ||
                Index == RegimentMagicEffects::DemonRightWingBatch)
            {
                const auto Figure = Index == RegimentMagicEffects::DemonBodyBatch ? BuildRegimentWingedDemonBody() :
                    BuildRegimentWingedDemonWing(Index == RegimentMagicEffects::DemonLeftWingBatch ? -1. : 1.);
                int32 PaintSlot;
                if (auto* Shape = MakeRegimentAncientMesh(*this, Figure, BaseMaterial, PaintSlot))
                    Session->MagicPulseMeshes[Index] = AddProjectile(Shape);
                continue;
            }
            if (Index == RegimentMagicEffects::ForestBatch)
                continue;
            using namespace RegimentMagicEffects;
            const FLinearColor Color = BatchColor(Index);
            const bool bDetail = Index >= FirstDetailBatch && Index < FirstPersistentBatch;
            const bool bStone = Index == StoneWallBatch || Index == StoneChipBatch;
            const bool bFilament = Index == TimeBatch || Index == DetailBatchIndex(battle::SpellKind::BookTimeStasis);
            UStaticMesh* Shape = ProjectileSphere.Get();
            if (bStone && StoneMesh)
                Shape = StoneMesh;
            if (bFilament && StaffBlock)
                Shape = StaffBlock.Get();
            if (Index == FireGlowBatch && FlameMesh)
                Shape = FlameMesh;
            if (Index == EmberBatch && EmberMesh)
                Shape = EmberMesh;
            if (Index == GrassBatch && GrassMesh)
                Shape = GrassMesh;
            if ((Index == LightAuraBatch || Index == GraniteAuraBatch) && AuraMesh)
                Shape = AuraMesh;
            auto* Mesh = AddProjectile(Shape, Color.ToFColorSRGB());
            const bool bPersistentGlow = Index >= FirstPersistentBatch && !bStone;
            if (CrossingMaterial && (bDetail || bFilament || bPersistentGlow || Index == FireGlowBatch || Index == EmberBatch))
            {
                auto* Glow = UMaterialInstanceDynamic::Create(CrossingMaterial, Mesh);
                const float Intensity = bPersistentGlow ? 1.65f : bDetail ? 2.45f : Index == FireGlowBatch ? 5.f : 3.2f;
                Glow->SetVectorParameterValue(TEXT("Color"), Color * Intensity);
                Mesh->SetMaterial(0, Glow);
            }
            Session->MagicPulseMeshes[Index] = Mesh;
        }

        // The black ribbons stay lit by the scene. The schools, sparks and crossings are emissive.
        for (int32 Index = 0; Index < RegimentMagicRing::BatchCount; ++Index)
        {
            const bool bSchool = Index < RegimentMagicRing::StrandCount;
            const bool bAccent = Index == RegimentMagicRing::AccentBatch;
            const auto Color = RegimentMagicRing::BatchColor(Index);
            auto* Mesh = AddProjectile(EmberMesh ? EmberMesh : StaffBlock.Get(),
                Color.ToFColorSRGB());
            if ((bSchool || bAccent || Index == RegimentMagicRing::AshBatch) && CrossingMaterial)
            {
                auto* Glow = UMaterialInstanceDynamic::Create(CrossingMaterial, Mesh);
                Glow->SetVectorParameterValue(TEXT("Color"), Color * (bAccent ? 3.f : bSchool ? 1.35f : 1.75f));
                Mesh->SetMaterial(0, Glow);
            }
            Session->MagicRingMeshes[Index] = Mesh;
        }
    }
    RefreshDecisionEntries();
    return true;
}

FVector ARegimentBattleField::GetBattleOrigin() const
{
    return Mission && Mission->TacticalScenario ? Mission->Origin : GetActorLocation();
}

bool ARegimentBattleField::IsBattlePaused() const
{
    return Session && Session->Playback.IsPaused();
}

bool ARegimentBattleField::CanRequestDefeat() const
{
    return Session && Mission && Mission->HasBattleReport() &&
        Session->Defeat != FRegimentBattleSession::EDefeat::Submitted &&
        Session->Simulation.outcome == battle::BattleOutcome::Running &&
        HudState.Status != ERegimentBattleStatus::Failed && !bRestartRequested && !bSetupRequested;
}

bool ARegimentBattleField::IsConfirmingDefeat() const
{
    return Session && Session->Defeat == FRegimentBattleSession::EDefeat::Confirming;
}

void ARegimentBattleField::RequestDefeat()
{
    if (CanRequestDefeat() && Session->Defeat == FRegimentBattleSession::EDefeat::None)
        Session->Defeat = FRegimentBattleSession::EDefeat::Confirming;
}

void ARegimentBattleField::CancelDefeat()
{
    if (IsConfirmingDefeat())
        Session->Defeat = FRegimentBattleSession::EDefeat::None;
}

void ARegimentBattleField::ConfirmDefeat()
{
    if (!IsConfirmingDefeat())
        return;
    CancelDefeat();
    if (!CanRequestDefeat())
        return;
    Session->Defeat = FRegimentBattleSession::EDefeat::Submitted;
    // Publish an already-started step first: its combat or objective may have won the battle.
    if (!Session->Worker || !Session->Worker->Busy())
        ObserveMissionOutcome(nullptr);
}

void ARegimentBattleField::ObserveMissionOutcome(const battle::PersonalContribution* Contribution)
{
    if (!Mission)
        return;
    auto& World = Session->Simulation;
    if (Session->Defeat == FRegimentBattleSession::EDefeat::Submitted)
    {
        Session->Defeat = FRegimentBattleSession::EDefeat::None;
        if (World.outcome == battle::BattleOutcome::Running)
        {
            // UI decisions between ticks are outside the deterministic command recording.
            Session->Trace.Finish(World);
            World.outcome = battle::BattleOutcome::Victory;
            World.winner_team = 1 - FRegimentMissionRuntime::PlayerTeam;
            battle::ExpireTimeReturns(World);
            Session->Defeat = FRegimentBattleSession::EDefeat::Accepted;
            if (Session->CommandCapture)
                Session->CommandCapture->Checkpoint(World.tick, true, false);
        }
    }
    if (World.outcome != battle::BattleOutcome::Running && Mission->HasBattleReport())
    {
        HudState.Status = BattleStatus(World);
        // Restoring the previous view can set viewport focus. Do it before the debrief takes focus.
        UpdateOfficerCamera(0.f);
    }
    Mission->RecordCampaignOutcome(World.outcome, World.winner_team);
    Mission->ObserveBattleReport(World, Session->MissionProgress ? &*Session->MissionProgress : nullptr, Contribution);
}

ERegimentBattleSpeed ARegimentBattleField::GetBattleSpeed() const
{
    return Session ? Session->Playback.GetSpeed() : ERegimentBattleSpeed::Normal;
}

void ARegimentBattleField::ToggleBattlePause()
{
    if (Session && !IsChoosingOfficer())
    {
        ClearPreparedMagic();
        Session->Playback.SetPaused(!IsBattlePaused());
        Session->Audio.SetPaused(IsBattlePaused());
        if (IsBattlePaused())
            Session->VoiceOrderRelays.Reset();
        Session->UpdateMagicRingFeedback(*GetWorld());
        if (auto* Kick = Session->ArtilleryKick.Get())
            Kick->ResetKick();
        ClearOfficerDirectInput();
    }
}

void ARegimentBattleField::SetBattleSpeed(ERegimentBattleSpeed Speed)
{
    if (Session)
        Session->Playback.SetSpeed(Speed);
}

void ARegimentBattleField::RequestBattleRestart()
{
    bRestartRequested = true;
}

void ARegimentBattleField::RequestMissionSetup()
{
    bSetupRequested = CanReturnToMissionSetup();
}

bool ARegimentBattleField::CanReturnToMissionSetup() const
{
    return Mission && Mission->TacticalScenario.has_value();
}

bool ARegimentBattleField::HasMissionReserve() const
{
    return Session && Session->MissionProgress && Session->MissionProgress->HasReserve();
}

bool ARegimentBattleField::CanIntroduceReserve() const
{
    return Session && !Session->bDeferredReserve && Session->MissionProgress && Session->MissionProgress->CanReleaseReserve(Session->Simulation);
}

void ARegimentBattleField::IntroduceReserve()
{
    if (!CanIntroduceReserve())
        return;
    if (Session->Worker && Session->Worker->Busy())
        Session->bDeferredReserve = true;
    else
        Session->MissionProgress->ReleaseReserve(Session->Simulation);
}

FText ARegimentBattleField::GetMissionName() const
{
    return Mission ? FText::FromString(Mission->GetPreset().Name) : FText::GetEmpty();
}

FText ARegimentBattleField::GetMissionObjectiveText() const
{
    if (Session && Session->Defeat == FRegimentBattleSession::EDefeat::Accepted)
        return LOCTEXT("DefeatAcknowledged", "Вы признали поражение.");
    return Session && Session->MissionProgress ? Session->MissionProgress->Status(Session->Simulation) : FText::GetEmpty();
}

FText ARegimentBattleField::GetMissionReport() const
{
    return Session && Session->MissionProgress ? Session->MissionProgress->Report() : FText::GetEmpty();
}

bool ARegimentBattleField::GetMissionMarker(FVector& Center, TArray<FVector>& Outline, FLinearColor& Tint) const
{
    if (!Session || !Session->MissionProgress)
        return false;
    const auto& Progress = *Session->MissionProgress;
    std::optional<battle::TerrainCrest> Zone;
    if (const auto Marker = Progress.TutorialMarker())
    {
        Zone = battle::TerrainCrest{Marker->center, Marker->radius_m, Marker->radius_m};
        Tint = FLinearColor(1.f, .73f, .32f);
    }
    else if (Progress.ShowsCrest() && Session->Simulation.scenario.hill)
    {
        Zone = battle::HillObjectiveCrest(*Session->Simulation.scenario.hill);
        Tint = Progress.CrestTint();
    }
    if (!Zone)
        return false;

    constexpr int32 Sides = 32;
    const auto Origin = GetBattleOrigin();
    auto GroundCenter = Zone->center;
    GroundCenter.z = 0.f;
    Center = Session->WorldLocation(GroundCenter, Origin);
    Outline.Reserve(Sides + 1);
    for (int32 Side = 0; Side <= Sides; ++Side)
    {
        const float Angle = 2.f * battle::Pi * float(Side) / Sides;
        const battle::Vec3 GroundPoint = GroundCenter +
            battle::Vec3{FMath::Cos(Angle) * Zone->radius_x_m, FMath::Sin(Angle) * Zone->radius_y_m, 0.f};
        Outline.Add(Session->WorldLocation(GroundPoint, Origin) + FVector(0, 0, 9));
    }
    return true;
}

TConstArrayView<FRegimentDecisionHudEntry> ARegimentBattleField::GetDecisionEntries() const
{
    return Session ? TConstArrayView<FRegimentDecisionHudEntry>(Session->DecisionEntries)
                   : TConstArrayView<FRegimentDecisionHudEntry>{};
}

TConstArrayView<FRegimentBattleNotice> ARegimentBattleField::GetBattleNotices() const
{
    return Session ? Session->Notices.GetEntries() : TConstArrayView<FRegimentBattleNotice>{};
}

uint64 ARegimentBattleField::GetBattleNoticeTick() const
{
    return Session ? Session->Simulation.tick + uint64(Session->PostBattleTicks) : 0;
}

bool ARegimentBattleField::ProjectCommander(uint64 UnitId, FVector2D& Normalized) const
{
    if (!Session || UnitId == 0)
        return false;
    const auto* Unit = battle::FindUnit(Session->Simulation, {UnitId});
    auto* Controller = GetWorld()->GetFirstPlayerController();
    if (!Unit || !Unit->alive || !Controller)
        return false;
    int32 Width = 0, Height = 0;
    Controller->GetViewportSize(Width, Height);
    if (Width <= 0 || Height <= 0)
        return false;
    FVector2D Projected;
    const double LabelHeight = Session->CommandFigure(Unit->id) == ECommandFigure::General ? 320.0
                             : Unit->troop == battle::UnitTroop::Mounted ? 266.0 : 222.0;
    if (!Controller->ProjectWorldLocationToScreen(
            Session->PresentedUnitLocation(*Unit, GetBattleOrigin()) + FVector(0, 0, LabelHeight), Projected))
        return false;
    Normalized = Projected / FVector2D(Width, Height);
    return Normalized.X > .04 && Normalized.X < .96 && Normalized.Y > .06 && Normalized.Y < .96;
}

void ARegimentBattleField::ToggleSkirmishers(uint64 NodeId)
{
    if (!Session || RegimentStaffOrders::PlayerArmy(Session->Simulation) || Session->Simulation.outcome != battle::BattleOutcome::Running)
        return;
    const auto* Entry = Session->DecisionEntries.FindByPredicate(
        [NodeId](const auto& Decision) { return Decision.Node == NodeId; });
    if (!Entry || !Entry->bCanDetach || Entry->bSkirmisherOrderQueued)
        return;
    battle::CommandEnvelope Request;
    Request.tick = Session->Simulation.tick;
    Request.sequence = Session->NextCommandSequence++;
    Request.command.kind = battle::CommandKind::SetSkirmishers;
    Request.command.regiment = {Entry->Regiment};
    Request.command.skirmishers_enabled = !Entry->bSkirmishersEnabled;
    Session->PendingCommands.push_back(Request);
    Session->LastDecisionPresentation.Reset();
    RefreshDecisionEntries();
}

void ARegimentBattleField::RallyRegiment(uint64 NodeId)
{
    if (!Session || RegimentStaffOrders::PlayerArmy(Session->Simulation) || Session->Simulation.outcome != battle::BattleOutcome::Running)
        return;
    const auto* Entry = Session->DecisionEntries.FindByPredicate(
        [NodeId](const auto& Decision) { return Decision.Node == NodeId; });
    if (!Entry || !Entry->bCanRally)
        return;
    const auto* Regiment = battle::FindRegiment(Session->Simulation, {Entry->Regiment});
    if (!Regiment || Regiment->units.empty() || !Regiment->panic)
        return;
    if (Session->Worker && Session->Worker->Busy())
    {
        Session->DeferredRallies.AddUnique(NodeId);
        return;
    }
    battle::Order Order;
    Order.recipient = Regiment->id;
    Order.type = battle::OrderType::Rally;
    Order.priority = 120;
    Order.point = Regiment->rally_point;
    Order.created_tick = Session->Simulation.tick;
    Order.delivery_tick = Order.created_tick + FRegimentBattlePlayback::StepsPerSecond;
    if (battle::SubmitOrder(Session->Simulation, Order) == battle::Status::Ok)
    {
        Session->LastDecisionPresentation.Reset();
        RefreshDecisionEntries();
    }
}

void ARegimentBattleField::RefreshDecisionEntries()
{
    auto& Battle = Session->Simulation;
    if (Session->LastDecisionPresentation && Battle.tick - Session->LastDecisionPresentation.GetValue() < 5)
        return;
    Session->LastDecisionPresentation = Battle.tick;
    Session->PlayerOrderJournal.Observe(Battle);
    RefreshRegimentCards();
    auto& Entries = Session->DecisionEntries;
    Entries.Reset(Battle.command_state ? int32(Battle.command_state->hierarchy.nodes.size()) : 0);
    if (Battle.command_state)
    {
    const auto& Command = *Battle.command_state;
    const auto FindNode = [&](battle::command::NodeId Id)
    {
        return std::find_if(Command.hierarchy.nodes.begin(), Command.hierarchy.nodes.end(),
            [&](const auto& Node) { return Node.id == Id; });
    };
    TMap<uint64, int32> EngagedRegiments;
    for (const auto& Leaf : Command.hierarchy.nodes)
        if (const auto* Regiment = battle::FindRegiment(Battle, Leaf.regiment);
            RegimentTacticalKnowledge::ShowsCommandNode(Leaf, 0) && Regiment && Regiment->melee_engaged)
        {
            ++EngagedRegiments.FindOrAdd(Leaf.id.value);
            for (auto Parent = FindNode(Leaf.parent); Parent != Command.hierarchy.nodes.end(); Parent = FindNode(Parent->parent))
                ++EngagedRegiments.FindOrAdd(Parent->id.value);
        }

    for (const auto& Node : Command.hierarchy.nodes)
    {
        if (!RegimentTacticalKnowledge::ShowsCommandNode(Node, 0))
            continue;
        const auto Runtime = std::find_if(Command.nodes.begin(), Command.nodes.end(),
            [&](const auto& Item) { return Item.node == Node.id; });
        if (Runtime == Command.nodes.end())
            continue;
        auto& Entry = Entries.AddDefaulted_GetRef();
        Entry.Node = Node.id.value;
        Entry.Parent = Node.parent.value;
        Entry.Regiment = Node.regiment.value;
        Entry.Team = Node.team;
        using battle::command::Level;
        Entry.bGeneral = Node.level == Level::Army;
        Entry.CommandTier = Entry.bGeneral ? 3 : Node.level == Level::Regiment ? 1 : 2;
        Entry.Duty = Entry.bGeneral ? LOCTEXT("PickerArmy", "Генерал армии")
            : Node.level == Level::Regiment ? LOCTEXT("PickerRegiment", "Командир полка")
            : Node.level == Level::Part ? LOCTEXT("PickerPart", "Командир соединения")
            : LOCTEXT("PickerGroup", "Командир группы");
        if (Node.commander)
        {
            auto* Card = Session->CommanderCards.Find(Node.commander.value);
            if (!Card)
            {
                const FStringView EraId = Mission ? FStringView(Mission->GetPreset().Era.Id) : FStringView();
                Card = &Session->CommanderCards.Add(Node.commander.value,
                    RegimentCommanderProfiles::Describe(Battle, Node.commander, EraId));
            }
            Entry.CommanderName = FText::FromString(Card->Name);
            Entry.RankIcon = Card->RoleIcon;
            Entry.Portrait = Card->Portrait;
            Entry.Traits = Card->Traits;
            Entry.TacticalSkill = Card->TacticalSkill;
        }
        Entry.MeleeRegiments = EngagedRegiments.FindRef(Entry.Node);
        const auto Officer = std::find_if(Battle.officers.begin(), Battle.officers.end(),
            [&](const auto& Spec) { return Spec.id == Node.commander; });
        const auto* Commander = Officer == Battle.officers.end() ? nullptr : battle::FindUnit(Battle, Officer->unit);
        if (Commander && Commander->alive)
        {
            Entry.Commander = Commander->id.value;
            Entry.bIndividualMage = !Entry.bGeneral && !Officer->magic_circle &&
                Officer->magic_school != battle::MagicSchool::None;
            if (Officer->magic_circle)
            {
                const auto Roster = battle::MagicCircleRoster(Battle, Commander->id);
                const bool bBroken = battle::MagicCircleHasCasualties(Battle, Roster);
                Entry.Duty = bBroken ? BrokenMagicCircleName()
                    : LOCTEXT("CircleUnitType", "Магический отряд");
                Entry.CommanderName = bBroken
                    ? (Commander->name.empty() ? MagicSchoolName(Officer->magic_school)
                        : FText::AsCultureInvariant(UTF8_TO_TCHAR(Commander->name.c_str())))
                    : MagicCircleName(Officer->magic_school);
                Entry.RankIcon = TEXT("✦");
            }
            else if (Session->EraId == TEXT("magical_medieval") && Node.level == Level::Group &&
                std::ranges::find(Node.succession, Officer->id) != Node.succession.end())
                Entry.Duty = LOCTEXT("PickerLieutenant", "Лейтенант · командир группы");
            else if (Session->ZombieNecromancers.Contains(Commander->id.value))
                Entry.Duty = LOCTEXT("PickerZombieNecromancer", "Некромант · командир полка");
            else if (Officer->magic_school == battle::MagicSchool::Crown || Officer->magic_school == battle::MagicSchool::Fire)
                Entry.Duty = LOCTEXT("PickerCrownMage", "Маг огня");
            else if (Officer->magic_school == battle::MagicSchool::Grave)
                Entry.Duty = LOCTEXT("PickerGraveMage", "Некромант Долгой Ночи");
            else if (Officer->magic_school == battle::MagicSchool::Nature)
                Entry.Duty = LOCTEXT("PickerNatureMage", "Маг природы");
            else if (Officer->magic_school == battle::MagicSchool::Air)
                Entry.Duty = LOCTEXT("PickerMageAir", "Маг воздуха");
            else if (Officer->magic_school == battle::MagicSchool::Water)
                Entry.Duty = LOCTEXT("PickerMageWater", "Маг воды");
            else if (Officer->magic_school == battle::MagicSchool::Illusion)
                Entry.Duty = LOCTEXT("PickerMageIllusion", "Мастер иллюзий");
            else if (Officer->magic_school == battle::MagicSchool::Wolf)
                Entry.Duty = LOCTEXT("PickerMageWolf", "Шаман · Снежный Волк");
            else if (Officer->magic_school == battle::MagicSchool::Tiger)
                Entry.Duty = LOCTEXT("PickerMageTiger", "Шаман · Саблезубый Тигр");
            else if (Officer->magic_school == battle::MagicSchool::Aurochs)
                Entry.Duty = LOCTEXT("PickerMageAurochs", "Шаман · Каменный Тур");
        }

        const auto* Regiment = battle::FindRegiment(Battle, Node.regiment);
        const auto& Name = Node.name.empty() && Regiment ? Regiment->name : Node.name;
        if (!Name.empty())
            Entry.Name = FText::AsCultureInvariant(UTF8_TO_TCHAR(Name.c_str()));
        else
        {
            FText Level;
            switch (Node.level)
            {
                case battle::command::Level::Army: Level = LOCTEXT("ArmyLevel", "Армия"); break;
                case battle::command::Level::Part: Level = LOCTEXT("PartLevel", "Соединение"); break;
                case battle::command::Level::Group: Level = LOCTEXT("GroupLevel", "Группа"); break;
                default: Level = LOCTEXT("RegimentLevel", "Полк"); break;
            }
            Entry.Name = FText::Format(LOCTEXT("UnnamedCommand", "{0} {1}"), Level, Node.id.value);
        }
        const auto& Memory = Runtime->memory;
        Entry.State = Entry.Commander ? DecisionState(Memory.state) : LOCTEXT("CommanderLost", "Командир выбыл");
        using battle::command::FsmState;
        Entry.bPreferOrderState = Memory.state == FsmState::Failed || Memory.state == FsmState::Complete ||
            Memory.state == FsmState::Reserve;
        const auto* LastMelee = Regiment ? Session->RecentMelee.Find(Regiment->id.value) : nullptr;
        if (Entry.MeleeRegiments && Regiment)
        {
            Entry.Contact = LOCTEXT("RegimentMelee", "Ближний бой");
            if (LastMelee && LastMelee->Tick <= Battle.tick &&
                Battle.tick - LastMelee->Tick <= 2 * FRegimentBattlePlayback::StepsPerSecond)
                if (const auto* Opponent = battle::FindRegiment(Battle, LastMelee->Opponent))
                    Entry.Contact = FText::Format(LOCTEXT("RegimentMeleeOpponent", "Ближний бой · {0}"),
                        RegimentName(*Opponent));
        }
        else if (Entry.MeleeRegiments)
            Entry.Contact = FText::Format(LOCTEXT("SubordinateMelee", "Полков в ближнем бою · {0}"),
                Entry.MeleeRegiments);
        if (Entry.Commander)
        {
            using namespace RegimentTacticalKnowledge;
            const auto Latest = FindEnemyContact(Command, *Runtime, {}, Battle.tick);
            const auto* Observed = Latest ? battle::FindRegiment(Battle, Latest->Regiment) : nullptr;
            if (Observed)
            {
                const double Age = double(Battle.tick - Latest->ObservedTick) * FRegimentBattlePlayback::StepSeconds;
                const FText Elapsed = FText::AsCultureInvariant(FString::Printf(TEXT("%.1f с"), Age));
                const auto Reporter = FindNode(Latest->Reporter);
                if (Latest->Reporter && Reporter != Command.hierarchy.nodes.end())
                {
                    const FText Origin = Reporter->name.empty()
                        ? FText::Format(LOCTEXT("ReportNode", "Офицер №{0}"), Reporter->id.value)
                        : FText::AsCultureInvariant(UTF8_TO_TCHAR(Reporter->name.c_str()));
                    Entry.Intel = FText::Format(Latest->Kind == EContactKind::StaleReport
                        ? LOCTEXT("OldEnemyReport", "Устаревший доклад от {0} · {1} · наблюдение {2} назад")
                        : LOCTEXT("EnemyReport", "Доклад от {0} · {1} · наблюдение {2} назад"),
                        Origin, RegimentName(*Observed), Elapsed);
                }
                else
                    Entry.Intel = FText::Format(Latest->Kind == EContactKind::Direct
                        ? LOCTEXT("DirectEnemyContact", "Личное наблюдение · {0} · {1} назад")
                        : LOCTEXT("StaleEnemyContact", "Устаревшие сведения · {0} · наблюдение {1} назад"),
                        RegimentName(*Observed), Elapsed);
            }
            else
                Entry.Intel = LOCTEXT("NoKnownContact", "Нет сведений о противнике");
        }
        Entry.Detail = LOCTEXT("DecisionPending", "Командир ещё не принял решения.");
        if (!Entry.Commander)
            Entry.Detail = LOCTEXT("NoCurrentOrder", "Командир выбыл.");
        else if (!Memory.recent_decisions.empty())
        {
            const auto& Decision = Memory.recent_decisions.back();
            const FText Reason = DecisionReason(Decision.explanation);
            Entry.Action = DecisionAction(Decision.selected.action);
            const auto TargetId = Memory.target ? Memory.target : Decision.selected.target_regiment;
            const bool bTargetKnown = !TargetId ||
                bool(RegimentTacticalKnowledge::FindEnemyContact(Command, *Runtime, TargetId, Battle.tick));
            Entry.Detail = bTargetKnown ? FText::Format(LOCTEXT("DecisionExplanation", "{0}\nТочка назначения  {1}"),
                Reason, BattlePoint(Memory.goal)) : Reason;
            if (const auto* Target = bTargetKnown && TargetId ? battle::FindRegiment(Battle, TargetId) : nullptr)
                Entry.Detail = FText::Format(LOCTEXT("DecisionWithTarget", "{0}\nНазначенная цель  {1}"),
                    Entry.Detail, RegimentName(*Target));
            if (Memory.recent_decisions.size() > 1)
            {
                const auto& Previous = Memory.recent_decisions[Memory.recent_decisions.size() - 2];
                Entry.Detail = FText::Format(LOCTEXT("DecisionWithHistory", "{0}\nДо этого  {1}"),
                    Entry.Detail, DecisionAction(Previous.selected.action));
            }
        }
        if (!Entry.MeleeRegiments && LastMelee && LastMelee->Tick <= Battle.tick)
            if (const auto* Opponent = battle::FindRegiment(Battle, LastMelee->Opponent))
            {
                const double Age = double(Battle.tick - LastMelee->Tick) * FRegimentBattlePlayback::StepSeconds;
                const FText Elapsed = FText::AsCultureInvariant(FString::Printf(TEXT("%.1f с"), Age));
                Entry.Detail = FText::Format(LOCTEXT("LastRegimentMelee", "{0}\nПоследняя рукопашная атака · {1} · {2} назад"),
                    Entry.Detail, RegimentName(*Opponent), Elapsed);
            }
        if (Regiment && Battle.scenario.rules.regiment_tactics)
        {
            const auto IsRally = [Regiment](const battle::Order& Order)
            {
                return Order.recipient == Regiment->id && Order.type == battle::OrderType::Rally;
            };
            Entry.bCanRally = Node.team == 0 && !Regiment->units.empty() && Regiment->panic &&
                Battle.outcome == battle::BattleOutcome::Running &&
                !(Regiment->order && Regiment->order->status == battle::OrderStatus::Active && IsRally(*Regiment->order)) &&
                !std::ranges::any_of(Battle.pending_orders, IsRally);
            const bool bDeploying = battle::IsDeploying(Battle, *Regiment);
            const FText Status = Regiment->units.empty() ? LOCTEXT("RegimentDefeated", "Полк разбит")
                : Regiment->panic ? LOCTEXT("RegimentRouted", "Паника · отход")
                : bDeploying ? LOCTEXT("BattleDeployment", "Колонна развёртывается")
                : Regiment->disordered ? LOCTEXT("RegimentDisordered", "Строй смешался")
                : LOCTEXT("RegimentOrdered", "Полк в строю");
            if (Regiment->panic || bDeploying || Regiment->disordered || Regiment->units.empty())
                Entry.Contact = Status;
            Entry.Detail = FText::Format(LOCTEXT("RegimentTacticalCondition",
                "{0}\n{1}\nДух {2}% · строй {3}% · усталость {4}%"), Entry.Detail, Status,
                FMath::RoundToInt(Regiment->morale * 100.f), FMath::RoundToInt(Regiment->cohesion * 100.f),
                FMath::RoundToInt(Regiment->fatigue * 100.f));
            if (const auto* Incoming = Session->IncomingStrikes.Find(Regiment->id.value))
            {
                const FText Direction = StrikeDirection(Incoming->Aspect);
                if (const auto* Opponent = battle::FindRegiment(Battle, Incoming->Contact.Opponent))
                    Entry.Detail = FText::Format(LOCTEXT("IncomingStrike", "{0}\n{1} · {2}"),
                        Entry.Detail, Direction, RegimentName(*Opponent));
            }
            if (const int32 Hits = Session->FriendlyHits.FindRef(Regiment->id.value); Hits > 0)
                Entry.Detail = FText::Format(LOCTEXT("FriendlyVolleyHits", "{0}\nПопаданий своих стрел · {1}"), Entry.Detail, Hits);
        }
        for (const auto& Task : Runtime->sent_tasks)
        {
            const auto Recipient = FindNode(Task.recipient);
            if (Recipient == Command.hierarchy.nodes.end())
                continue;
            const FText RecipientName = Recipient->name.empty()
                ? FText::Format(LOCTEXT("NumberedSubordinate", "Подчинённый {0}"), Recipient->id.value)
                : FText::AsCultureInvariant(UTF8_TO_TCHAR(Recipient->name.c_str()));
            Entry.Detail = FText::Format(LOCTEXT("AssignedDecision", "{0}\n→ {1} · {2}"),
                Entry.Detail, RecipientName, DecisionAction(Task.action));
            if (Task.intent.flank_waypoint && (!Task.intent.target_regiment ||
                RegimentTacticalKnowledge::FindEnemyContact(Command, *Runtime, Task.intent.target_regiment, Battle.tick)))
                Entry.Detail = FText::Format(LOCTEXT("AssignedFlankPoint", "{0} · обход через {1}"),
                    Entry.Detail, BattlePoint(Task.intent.flank_waypoint->position));
        }
        if (Regiment && Regiment->skirmisher_count > 0)
        {
            Entry.bCanDetach = Session->bCampaign && Node.team == 0 && Entry.Commander != 0 &&
                Battle.outcome == battle::BattleOutcome::Running;
            int32 ScreenOutside = 0;
            for (auto Id : Regiment->units)
                if (const auto* Unit = battle::FindUnit(Battle, Id); Unit && Unit->alive && Unit->skirmisher)
                {
                    ++Entry.Skirmishers;
                    if (IsOutsideFormation(*Unit, *Regiment))
                        ++ScreenOutside;
                }
            if (Entry.Skirmishers > 0)
                Entry.Detail = FText::Format(LOCTEXT("ScreenPosition", "{0}\nЗастрельщики вне строя  {1} / {2}"),
                    Entry.Detail, ScreenOutside, Entry.Skirmishers);
            Entry.bSkirmishersEnabled = Regiment->skirmishers_enabled;
            Entry.bSkirmisherOrderQueued = std::ranges::any_of(Session->VisibleCommands(),
                [&](const auto& Packet) { return Packet.command.regiment == Node.regiment; });
        }
    }
    }

    // Independent figures have no command node. Show each ring through its first living member.
    for (const auto& Officer : Battle.officers)
    {
        const bool bCaster = Officer.magic_school != battle::MagicSchool::None;
        if (!bCaster && !IsMissionIndividualId(Officer.unit))
            continue;
        const auto* Member = battle::FindUnit(Battle, Officer.unit);
        if (!Member || !Member->alive || battle::UnitTeam(Battle, *Member) != 0)
            continue;
        const auto Roster = battle::MagicCircleRoster(Battle, Officer.unit);
        const auto IsAlive = [&](battle::UnitId Id)
        {
            const auto* Candidate = battle::FindUnit(Battle, Id);
            return Candidate && Candidate->alive;
        };
        const bool bBrokenCircle = battle::MagicCircleHasCasualties(Battle, Roster);
        const bool bCircle = !Roster.empty() && !bBrokenCircle;
        if ((bCircle && Member->regiment) || (bCircle ? *std::ranges::find_if(Roster, IsAlive) != Officer.unit
            : Entries.ContainsByPredicate([&](const auto& Entry) { return Entry.Commander == Officer.unit.value; })))
            continue;
        auto& Entry = Entries.AddDefaulted_GetRef();
        Entry.Node = RegimentOfficerOrders::MagicPickerNode(Officer.unit);
        Entry.bIndividualMage = bCaster && !bCircle;
        Entry.Commander = Officer.unit.value;
        Entry.Regiment = Member->regiment.value;
        Entry.Team = 0;
        Entry.CommandTier = 2;
        Entry.Name = bCircle ? LOCTEXT("IndependentCircleUnitType", "Магический отряд")
            : !bCaster ? FText::AsCultureInvariant(UTF8_TO_TCHAR(Member->name.c_str()))
            : Officer.magic_school == battle::MagicSchool::Time ? LOCTEXT("PickerTimeSorceress", "Волшебница времени")
            : MagicSchoolName(Officer.magic_school);
        Entry.CommanderName = bCircle ? MagicCircleName(Officer.magic_school)
            : Member->name.empty() ? Entry.Name : FText::AsCultureInvariant(UTF8_TO_TCHAR(Member->name.c_str()));
        Entry.RankIcon = bCaster ? TEXT("✦") : TEXT("");
        Entry.Duty = bCircle ? FText::Format(LOCTEXT("CircleMembers", "Маги в строю · {0} / {1}"),
            FText::AsNumber(std::ranges::count_if(Roster, IsAlive)), FText::AsNumber(Roster.size())) : Entry.Name;
        Entry.Detail = bCircle
            ? LOCTEXT("CirclePickerDetail", "Управление всем кругом. Нажмите колесо мыши для выбора школы.")
            : bCaster ? LOCTEXT("MagePickerDetail", "Доступные заклинания появятся после вселения.")
                      : LOCTEXT("IndividualPickerDetail", "Персонаж действует самостоятельно.");
    }
    for (const auto& Dragon : Battle.units)
    {
        if (!Dragon.dragon_body_wound_limit || !Session->IsOfficerAvailable(Dragon.id))
            continue;
        auto& Entry = Entries.AddDefaulted_GetRef();
        Entry.Node = RegimentOfficerOrders::DragonPickerNode(Dragon.id);
        Entry.Commander = Dragon.id.value;
        Entry.Regiment = Dragon.regiment.value;
        Entry.Team = 0;
        Entry.CommandTier = 4;
        Entry.Name = Dragon.dragon_body_wound_limit == 4 ? LOCTEXT("PickerFireDragon", "Огненный дракон")
                                                        : LOCTEXT("PickerIceDragon", "Ледяной дракон");
        Entry.CommanderName = Entry.Name;
        Entry.Duty = LOCTEXT("PickerDragonDuty", "Чудовище");
        Entry.Detail = LOCTEXT("PickerDragonDetail", "Управление драконом. Пробел — выше, Ctrl — ниже.");
    }
    for (const auto& Figure : Battle.regiments)
    {
        if (!Figure.autonomous_single_figure || Figure.flight_capable || Figure.units.size() != 1 || Figure.team != 0)
            continue;
        const auto* Unit = battle::FindUnit(Battle, Figure.units.front());
        if (!Unit || !battle::IsIndependentMeleeFigure(Battle, *Unit) || !Session->IsOfficerAvailable(Unit->id))
            continue;
        auto& Entry = Entries.AddDefaulted_GetRef();
        Entry.Node = RegimentOfficerOrders::IndependentMeleePickerNode(Unit->id);
        Entry.Commander = Unit->id.value;
        Entry.Regiment = Figure.id.value;
        Entry.Team = 0;
        Entry.CommandTier = 1;
        Entry.Name = Entry.CommanderName = RegimentName(Figure);
        Entry.Duty = LOCTEXT("PickerBerserkerDuty", "Берсерк");
        Entry.Detail = LOCTEXT("PickerBerserkerDetail", "Подойдите к союзной пехоте и нажмите F, чтобы присоединиться.");
    }
}

bool ARegimentBattleField::CanPossessOfficer(uint64 NodeId) const
{
    if (!Session || Session->IsOpening() || Session->Simulation.outcome != battle::BattleOutcome::Running)
        return false;
    if (Session->CanQueueOfficerPossession(RegimentOfficerOrders::ResolvePickerUnit(Session->Simulation, NodeId)))
        return true;
    return !NodeId && std::ranges::any_of(Session->Simulation.units, [this](const auto& Unit)
    {
        return (Unit.dragon_body_wound_limit || battle::IsIndependentMeleeFigure(Session->Simulation, Unit)) &&
            Session->CanQueueOfficerPossession(Unit.id);
    });
}

bool ARegimentBattleField::IsChoosingOfficer() const
{
    return Session && Session->Playback.IsSelectingOfficer();
}

void ARegimentBattleField::OpenOfficerPicker(uint64 FocusNode)
{
    if (!Session || Session->IsOpening() || IsChoosingOfficer() ||
        Session->Simulation.outcome != battle::BattleOutcome::Running)
        return;
    Session->LastDecisionPresentation.Reset();
    RefreshDecisionEntries();
    if (!Session->DecisionEntries.ContainsByPredicate([this](const auto& Entry)
        { return Entry.Commander && CanPossessOfficer(Entry.Node); }))
        return;
    ClearPreparedMagic();
    ++OfficerPickerRevision;
    PreferredOfficerNode = FocusNode;
    if (PreviousBattleView.IsValid() && Session->Simulation.controlled)
    {
        if (auto* Player = GetWorld()->GetFirstPlayerController())
        {
            Session->PickerPreviousView = Player->GetViewTarget();
            Player->SetViewTarget(PreviousBattleView.Get());
        }
    }
    Session->Playback.SetOfficerSelection(true);
    Session->Audio.SetPaused(true);
    Session->VoiceOrderRelays.Reset();
    Session->UpdateMagicRingFeedback(*GetWorld());
    ClearOfficerDirectInput();
    SetOfficerMouseCapture(false);
}

void ARegimentBattleField::CloseOfficerPicker()
{
    if (!IsChoosingOfficer())
        return;
    Session->Playback.SetOfficerSelection(false);
    Session->Audio.SetPaused(IsBattlePaused());
    if (Session->PickerPreviousView.IsValid())
        if (auto* Player = GetWorld()->GetFirstPlayerController())
            Player->SetViewTarget(Session->PickerPreviousView.Get());
    Session->PickerPreviousView.Reset();
    PreferredOfficerNode = 0;
    SetOfficerMouseCapture(Session->Simulation.controlled && CanDirectControlOfficer());
    if (FSlateApplication::IsInitialized())
        FSlateApplication::Get().SetAllUserFocusToGameViewport();
}

void ARegimentBattleField::ChooseOfficer(uint64 NodeId)
{
    if (!IsChoosingOfficer() || !NodeId || !CanPossessOfficer(NodeId))
        return;
    CloseOfficerPicker();
    PossessOfficer(NodeId);
}

void ARegimentBattleField::PossessOfficer(uint64 NodeId)
{
    if (Session && Session->QueueOfficerPossession(RegimentOfficerOrders::ResolvePickerUnit(Session->Simulation, NodeId)))
        OnOfficerPossessionQueued();
}

bool ARegimentBattleField::HasBattleCrisisContext() const
{
    if (!Session || Session->IsOpening() || Session->IsScriptedPerf() || bSmokeRun ||
        (Mission && (!Mission->TacticalScenario || Mission->bSmoke || Mission->IsBattleReportOpen())) ||
        bSetupRequested || bRestartRequested || HudState.Status == ERegimentBattleStatus::Failed ||
        Session->Simulation.outcome != battle::BattleOutcome::Running || !GetWorld()->IsGameWorld() ||
        GetNetMode() != NM_Standalone || GetWorld()->IsPlayingReplay())
        return false;
    const auto* Controller = GetWorld()->GetFirstPlayerController();
    if (!Controller || !Controller->IsLocalController() ||
        (Controller->PlayerState && Controller->PlayerState->IsOnlyASpectator()))
        return false;
    if (const auto* Unit = battle::FindUnit(Session->Simulation, Session->Simulation.controlled))
        return battle::UnitTeam(Session->Simulation, *Unit) == 0;
    return !Session->Simulation.controlled;
}

void ARegimentBattleField::ObserveBattleCrisis()
{
    if (!HasBattleCrisisContext())
    {
        if (Session && Session->LastCrisisTick)
        {
            Session->CrisisObserver.Reset();
            Session->LastCrisisTick.Reset();
            Session->CrisisResult.reset();
            Session->CrisisCard = {};
        }
        return;
    }
    const auto& World = Session->Simulation;
    if (Session->LastCrisisTick && Session->LastCrisisTick.GetValue() == World.tick)
        return;
    Session->LastCrisisTick = World.tick;
    auto Situation = Session->CrisisObserver.Update(World, 0, [this](battle::RegimentId Id)
    {
        return Session->IsCrisisRegimentVisible(Id);
    });
#if WITH_DEV_AUTOMATION_TESTS
    if (Session->bBuildCrisisPreview)
    {
        Session->bBuildCrisisPreview = false;
        Session->CrisisPreview = Session->MakeCrisisPreview();
        if (Session->CrisisPreview)
            UE_LOG(LogRegimentBattle, Display, TEXT("RegimentBattle crisis preview: isolated observer returned active distress."));
    }
    if (Session->CrisisPreview)
        Situation = Session->CrisisPreview;
#endif
    const auto Previous = Session->CrisisResult;
    Session->CrisisResult = Situation;
    auto& Card = Session->CrisisCard;
    if (!Situation)
    {
        Card = {};
        return;
    }
    const auto Officer = Session->FindCrisisOfficer(*Situation);
    const bool bNewSituation = !Previous || Previous->kind != Situation->kind ||
        Previous->regiment != Situation->regiment || Previous->state != Situation->state ||
        Previous->actionable != Situation->actionable || Previous->siege_contact != Situation->siege_contact;
    if (bNewSituation || Previous->flank != Situation->flank || Card.Officer != Officer.value)
    {
        Card = RegimentBattleCrisisPresentation::Describe(*Situation);
        if (const auto* Regiment = battle::FindRegiment(World, Situation->regiment))
            Card.Regiment = RegimentName(*Regiment);
        Card.Revision = ++BattleCrisisRevision;
        Card.Officer = Officer.value;
    }
    Card.Position = Session->WorldLocation(Situation->position, GetBattleOrigin());
}

const FRegimentBattleCrisisCard* ARegimentBattleField::GetBattleCrisisCard() const
{
    return HasBattleCrisisContext() && Session->CrisisResult && !IsChoosingOfficer() &&
        (!Session->LastCrisisTick || Session->Simulation.tick >= Session->LastCrisisTick.GetValue())
        ? &Session->CrisisCard : nullptr;
}

uint64 ARegimentBattleField::GetActiveCrisisRegiment() const
{
    const auto* Card = GetBattleCrisisCard();
    return Card && Card->State == RegimentBattleCrisis::State::Active ? Session->CrisisResult->regiment.value : 0;
}

TOptional<FRegimentOfficerMap> ARegimentBattleField::GetOfficerMap() const
{
    if (!Session || !OfficerHudState.bActive || !OfficerCommandsOpen())
        return {};
    const auto& World = Session->Simulation;
    const auto* Officer = battle::FindUnit(World, World.controlled);
    if (!Officer || !Officer->alive)
        return {};
    const auto Field = Mission ? Mission->GetPreset().Field : battle::MarchField{};
    const auto Bounds = World.scenario.field_bounds.value_or(battle::TerrainFieldBounds{Field.HalfWidth(), Field.HalfHeight()});
    const auto Origin = GetBattleOrigin();
    return FRegimentOfficerMap{Origin, {Bounds.half_width_m, Bounds.half_height_m},
        Session->PresentedUnitLocation(*Officer, Origin),
        MakeArrayView(World.scenario.obstacles.data(), int32(World.scenario.obstacles.size())), Session->GetHill()};
}

FText ARegimentBattleField::GetBattleCrisisDestination() const
{
    const auto* Card = GetBattleCrisisCard();
    if (!Card)
        return FText::GetEmpty();
    const auto Camera = PlayerPresentationCamera(GetWorld()->GetFirstPlayerController(), false);
    const auto* Unit = battle::FindUnit(Session->Simulation, Session->Simulation.controlled);
    const FVector Origin = Unit ? Session->WorldLocation(Unit->pose.position, GetBattleOrigin()) : Camera.Location;
    return RegimentBattleCrisisPresentation::Destination(Card->Position, Origin, Camera.Rotation.Yaw);
}

bool ARegimentBattleField::HasBattleCrisisCursor() const
{
    const auto* Controller = GetWorld()->GetFirstPlayerController();
    return Controller && Controller->bShowMouseCursor;
}

bool ARegimentBattleField::CanUseBattleCrisisAction() const
{
    const auto* Card = GetBattleCrisisCard();
    return Card && Card->Officer && HasBattleCrisisCursor() &&
        (!Session->Simulation.controlled || OfficerCommandsOpen()) && !PreparedSpell &&
        !Session->PlotOrder && !Session->Ladder && OfficerHudState.MagicPicker == ERegimentMagicPicker::Closed &&
        !std::ranges::any_of(Session->VisibleCommands(), ChangesControlledUnit);
}

bool ARegimentBattleField::IsPointerOverBattleCrisis() const
{
    return BattleHud && HasBattleCrisisCursor() && GetBattleCrisisCard() && BattleHud->IsPointerOverBattleCrisis();
}

void ARegimentBattleField::AcceptBattleCrisis(uint64 Revision, uint64 Officer)
{
#if WITH_DEV_AUTOMATION_TESTS
    if (Session && Session->CrisisPreview)
        return;
#endif
    if (!CanUseBattleCrisisAction())
        return;
    const auto& Card = Session->CrisisCard;
    if (Card.Revision != Revision || Card.Officer != Officer)
        return;
    const auto Current = Session->CrisisObserver.Revalidate(Session->Simulation, 0, [this](battle::RegimentId Id)
    {
        return Session->IsCrisisRegimentVisible(Id);
    });
    if (Current && Session->FindCrisisOfficer(*Current).value == Officer && Session->QueueOfficerPossession({Officer}))
        OnOfficerPossessionQueued();
    else
        ShowOfficerNotice(Current
            ? LOCTEXT("CrisisOfficerUnavailable", "Офицер у участка больше недоступен.")
            : LOCTEXT("CrisisContactChanged", "Обстановка на участке изменилась."));
}

void ARegimentBattleField::OnOfficerPossessionQueued()
{
    Session->VoiceOrderRelays.Reset();
    if (Mission)
        Mission->StopMapFlyover();
    CloseOfficerPicker();
    CloseMagicPicker();
    ClearPreparedMagic();
    CancelOfficerTarget();
    ShowOfficerNotice(IsBattlePaused()
        ? LOCTEXT("PossessWhilePaused", "Вселение при продолжении боя.")
        : LOCTEXT("PossessQueued", "Переключаю управление."));
}

void ARegimentBattleField::ShowOfficerNotice(FText Notice)
{
    OfficerHudState.Notice = MoveTemp(Notice);
    OfficerNoticeSeconds = OfficerHudState.Notice.IsEmpty() ? 0.f : 4.f;
}

void ARegimentBattleField::RequestArmyAdjutant()
{
    if (!Session || !Session->Simulation.controlled)
        return;
    const auto& World = Session->Simulation;
    if (World.outcome != battle::BattleOutcome::Running ||
        std::ranges::any_of(Session->VisibleCommands(), [](const auto& Entry)
        {
            return ChangesControlledUnit(Entry) || Entry.command.kind == battle::CommandKind::RecruitArmyAdjutant;
        }))
        return;
    const auto Staff = battle::command::InspectArmyAdjutants(World, World.controlled);
    if (!Staff || !Staff->donor)
    {
        ShowOfficerNotice(LOCTEXT("AdjutantNoDonor", "Рядом нет доступного кавалерийского полка."));
        return;
    }
    battle::Command Command;
    Command.kind = battle::CommandKind::RecruitArmyAdjutant;
    Command.unit = World.controlled;
    Session->QueueCommand(Command);
    OfficerHudState.bCanRequestAdjutant = false;
    ShowOfficerNotice(IsBattlePaused() ? LOCTEXT("AdjutantRequestPaused", "Запрос адъютанта выполнится при продолжении боя.")
        : LOCTEXT("AdjutantRequestQueued", "Запрошен всадник для штаба."));
}

void ARegimentBattleField::SetStationaryThreatFacing(bool bEnabled)
{
    RegimentOfficerSettings().SetStationaryThreatFacing(bEnabled);
    SaveRegimentOfficerSettings();
    if (Session && Session->Simulation.outcome == battle::BattleOutcome::Running)
    {
        battle::Command Command;
        Command.kind = battle::CommandKind::SetStationaryThreatFacing;
        Command.stationary_threat_facing = bEnabled;
        Session->QueueCommand(Command);
    }
}

bool ARegimentBattleField::HasPlayerMagicCircle(bool bDeath) const
{
    if (!Session || !Session->Simulation.scenario.rules.automatic_magic)
        return false;
    const auto& World = Session->Simulation;
    return std::ranges::any_of(World.officers, [&](const battle::OfficerSpec& Officer)
    {
        if (!Officer.magic_circle || (Officer.magic_school == battle::MagicSchool::Grave) != bDeath)
            return false;
        const auto* Mage = battle::FindUnit(World, Officer.unit);
        return Mage && battle::UnitTeam(World, *Mage) == 0;
    });
}

void ARegimentBattleField::SetMagicCircleAutomation(bool bManualPower, bool bDeathApproach)
{
    RegimentOfficerSettings().SetMagicCircleAutomation(bManualPower, bDeathApproach);
    SaveRegimentOfficerSettings();
    if (Session && Session->Simulation.outcome == battle::BattleOutcome::Running)
    {
        battle::Command Command;
        Command.kind = battle::CommandKind::SetMagicCircleAutomation;
        if (bManualPower)
            Command.manual_power_ring_team = 0;
        if (!bDeathApproach)
            Command.stationary_death_ring_team = 0;
        Session->QueueCommand(Command);
    }
}

namespace
{
bool IsSelectedArtillery(const battle::World& World, const battle::RegimentState* Regiment)
{
    return Regiment && std::ranges::any_of(Regiment->units, [&](battle::UnitId Id)
    {
        const auto* Unit = battle::FindUnit(World, Id);
        return Unit && battle::IsSiegeEngine(Unit->platform);
    });
}
}

uint64 ARegimentBattleField::StaffSelection() const
{
    if (!Session || OfficerHudState.CommandTier != 3)
        return SelectedOfficerRegiment;
    return RegimentStaffOrders::ArmyMember(Session->Simulation, OfficerHudState.SelectedArmyGroup,
        Session->ProtectedReserves()).value;
}

void ARegimentBattleField::SelectArmyGroup(uint64 Node)
{
    if (!Session || OfficerHudState.CommandTier != 3 || !OfficerHudState.bActive ||
        !RegimentStaffOrders::ArmyMember(Session->Simulation, Node, Session->ProtectedReserves()))
        return;
    if (OfficerHudState.SelectedArmyGroup != Node)
    {
        CancelOfficerTarget();
        OfficerHudState.SelectedArmyGroup = Node;
        OfficerHudState.bCanRetryDispatch = false;
        Session->LastStatusOfficer = {};
        ShowOfficerNotice(FText::GetEmpty());
    }
}

static FText ArmySectorName(battle::command::SectorRole Role)
{
    using RoleType = battle::command::SectorRole;
    switch (Role)
    {
    case RoleType::Vanguard: return LOCTEXT("ArmySectorVanguard", "Авангард");
    case RoleType::Center: return LOCTEXT("ArmySectorCenter", "Центр");
    case RoleType::LeftFlank: return LOCTEXT("ArmySectorLeft", "Левый фланг");
    case RoleType::RightFlank: return LOCTEXT("ArmySectorRight", "Правый фланг");
    case RoleType::Reserve: return LOCTEXT("ArmySectorReserve", "Резерв");
    case RoleType::Detached: return LOCTEXT("ArmySectorDetached", "Отдельная группа");
    default: return LOCTEXT("ArmySectorMain", "Основные силы");
    }
}

void ARegimentBattleField::RefreshArmyGroups()
{
    using namespace battle::command;
    auto& State = OfficerHudState;
    auto& Groups = State.ArmyGroups;
    const auto& World = Session->Simulation;
    Groups.Reset();
    const auto* Army = RegimentStaffOrders::PlayerArmy(World);
    if (!Army)
        return;
    const auto& Command = *World.command_state;
    const auto Excluded = Session->ProtectedReserves();
    int32 Living = 0, Losses = 0;
    for (const auto& Node : Command.hierarchy.nodes)
    {
        if (!RegimentStaffOrders::ArmyOwnsGroup(Command.hierarchy, *Army, Node))
            continue;
        FRegimentArmyGroup Row;
        Row.Node = Node.id.value;
        double Morale = 0.;
        bool bVisible = false;
        for (const auto Id : OwnedRegiments(Command.hierarchy, Node.id))
        {
            const auto* Regiment = battle::FindRegiment(World, Id);
            if (!Regiment || Regiment->team != Army->team ||
                (Session->MissionProgress && Session->MissionProgress->HidesRegiment(Id)))
                continue;
            bVisible = true;
            const int32 Count = int32(Regiment->units.size());
            Row.Living += Count;
            Row.Losses += FMath::Max(0, int32(Regiment->initial_count) - Count);
            Morale += Count * Regiment->morale;
        }
        if (!bVisible)
            continue;
        Living += Row.Living;
        Losses += Row.Losses;
        Row.Morale = Row.Living ? FMath::RoundToInt(100. * Morale / Row.Living) : 0;
        Row.bAvailable = bool(RegimentStaffOrders::ArmyMember(World, Row.Node, Excluded));
        Row.Name = Node.name.empty() ? FText::Format(LOCTEXT("ArmyGroup", "Группа {0}"), Row.Node)
            : FText::AsCultureInvariant(UTF8_TO_TCHAR(Node.name.c_str()));
        const auto* Part = FindNode(Command.hierarchy, Node.parent);
        const bool bHasPart = Part && Part->level == Level::Part;
        const auto GroupSector = Node.sector_role == SectorRole::MainBody && bHasPart ? Part->sector_role : Node.sector_role;
        Row.Sector = ArmySectorName(GroupSector);
        if (bHasPart && !Part->name.empty())
            Row.Sector = FText::Format(LOCTEXT("ArmySectorAndPart", "{0} · {1}"), Row.Sector,
                FText::AsCultureInvariant(UTF8_TO_TCHAR(Part->name.c_str())));
        Row.Strength = FText::Format(LOCTEXT("ArmyStrength", "В строю {0} · Потери {1}"), Row.Living, Row.Losses);
        const auto Runtime = std::ranges::find(Command.nodes, Node.id, &NodeRuntime::node);
        Row.Status = !Row.Living ? LOCTEXT("ArmyGroupLost", "Выбыла из боя")
            : !Row.bAvailable ? LOCTEXT("ArmyGroupUnavailable", "Недоступна для приказов")
            : Runtime != Command.nodes.end() ? DecisionState(Runtime->memory.state) : LOCTEXT("UnknownGroupState", "Нет донесения");
        Groups.Add(MoveTemp(Row));
    }
    State.CommandScope = FText::Format(LOCTEXT("ArmyCommandScope", "Группы · {0}     В строю · {1}     Потери · {2}"),
        Groups.Num(), Living, Losses);
    const auto* Current = State.FindArmyGroup(State.SelectedArmyGroup);
    if (!Current || !Current->bAvailable)
    {
        if (State.SelectedArmyGroup)
            CancelOfficerTarget();
        const auto* First = Groups.FindByPredicate([](const auto& Group) { return Group.bAvailable; });
        State.SelectedArmyGroup = First ? First->Node : 0;
    }
}

static uint64 NextAvailableArmyGroup(const FRegimentOfficerHudState& State)
{
    const auto& Groups = State.ArmyGroups;
    const int32 Current = Groups.IndexOfByPredicate([&State](const auto& Group)
        { return Group.Node == State.SelectedArmyGroup; });
    if (Current == INDEX_NONE || !Groups[Current].bAvailable)
        return 0;
    for (int32 Step = 1; Step < Groups.Num(); ++Step)
    {
        const auto& Next = Groups[(Current + Step) % Groups.Num()];
        if (Next.bAvailable)
            return Next.Node;
    }
    return 0;
}

bool ARegimentBattleField::IsOfficerOrderVisible(ERegimentPlayerOrder Order) const
{
    using O = ERegimentPlayerOrder;
    const auto& State = OfficerHudState;
    if (Order == O::NextArmyGroup)
        return State.CommandTier == 3 && NextAvailableArmyGroup(State) != 0;
    if (State.CommandTier == 3 && Order != O::Release && Order != O::AscendFortress &&
        Order != O::DescendFortress && !RegimentStaffOrders::IsStaffOrder(Order))
        return false;
    if (State.DragonTorsoLimit)
        return Order == O::Release || Order == O::FlightGround ||
            ((Order == O::FlightLow || Order == O::FlightHigh) && State.DragonWoundCounts[3] < 2);
    if (State.bMagicCircle)
        return Order == O::Release || Order == O::Hold || Order == O::HoldLine ||
            Order == O::Maneuver || Order == O::Withdraw || Order == O::Follow || Order == O::Pace;
    switch (Order)
    {
    case O::NextWallPost: return State.bFortress && !State.bSiegeAttacker;
    case O::ReinforceWall: return State.bFortress && !State.bSiegeAttacker && State.bCanCommand && !State.bWallPost;
    case O::ClaimSiegeLadder: case O::RaiseSiegeLadder: case O::ClaimSiegeRam: case O::StrikeSiegeGate:
        return State.bSiegeAttacker;
    case O::AttackSiegeSegment: return State.bSiegeAttacker && State.bCatapult;
    case O::AscendFortress: return State.bFortress;
    case O::DescendFortress: return State.bFortress && State.bOnFortressWall;
    case O::Release: return true;
    case O::NextRegiment: return State.bAdditionalRegiments;
    default: break;
    }
    if (State.bWallPost && !RegimentOfficerOrders::IsWallOrder(Order))
        return false;
    if (const int32 Tier = RegimentOrderCommandTier(Order))
        return State.CommandTier == Tier;
    if (Order == O::StaffRelease || Order == O::StaffRetry || Order == O::CommandHold ||
        Order == O::CommandAttackNearest)
        return State.CommandTier >= 2;
    if (Order == O::WingHold)
        return State.CommandTier == 3;
    if (const uint8 Special = RegimentSpecialFormationBit(Order))
        return (State.SpecialFormations & Special) != 0;
    if (IsRegimentRankOrder(Order))
        return State.Order.bCanSetRanks;
    switch (Order)
    {
    case O::GroupManeuver:
        return State.CommandTier == 2 && State.bAdditionalRegiments && !State.bTemporaryCommand;
    case O::MeleeAssault: case O::Brace: case O::Pursue: return !State.bBattery;
    case O::DeployBattery: case O::LimberBattery: return State.bCanLimberBattery;
    case O::FlightGround: return State.bFlightCapable && !State.bTimeSkiff;
    case O::FlightLow: case O::FlightHigh: return State.bFlightCapable;
    case O::FireArea: return State.bFieldBattery;
    case O::Attack: case O::MoveToFirePosition: case O::FireAtWill: case O::ConserveFire:
    case O::CeaseFire: case O::ClearFireTarget:
        return State.bRangedRegiment;
    case O::FireScreen: return State.bRangedRegiment && !State.bBattery;
    case O::Skirmishers: return State.bCanDeploySkirmishers;
    case O::WidenFrontage: case O::NarrowFrontage: return !State.bBattery;
    default: return true;
    }
}

FText ARegimentBattleField::GetStaffOrderPreview(ERegimentPlayerOrder Order) const
{
    if (!Session || !RegimentStaffOrders::IsStaffOrder(Order))
        return FText::GetEmpty();
    return RegimentStaffOrders::Describe(Session->Simulation, Order, {StaffSelection()}, {}, {}, Session->ProtectedReserves());
}

bool ARegimentBattleField::IsGeneralOrderOverview() const
{
    return Session && Session->PlotOrder && RegimentUsesOrderOverview(OfficerHudState.CommandTier, *Session->PlotOrder);
}

bool ARegimentBattleField::IsOfficerTacticalOverview() const
{
    return IsGeneralOrderOverview() || (PreparedSpell && Session && !Session->SpellTargetCamera.IsAtPersonalView());
}

void ARegimentBattleField::CancelOfficerTarget()
{
    bOfficerPresentationDirty |= IsGeneralOrderOverview();
    Session->PlotOrder.Reset();
    Session->DragAnchor.Reset();
    Session->FieldLines.Reset();
    Session->NextFieldRefresh = 0.0;
    OfficerHudState.bPlanning = false;
    OfficerHudState.TargetInstruction = OfficerHudState.TargetPreview = FText::GetEmpty();
}

void ARegimentBattleField::IssueOfficerOrder(ERegimentPlayerOrder Order)
{
    if (!Session || !Session->Simulation.controlled || !IsOfficerOrderVisible(Order))
        return;
    if (Order == ERegimentPlayerOrder::GeneralReinforce && !OfficerHudState.bCanReinforceSector)
        return;
    auto& World = Session->Simulation;
    if (Order != ERegimentPlayerOrder::Release &&
        std::ranges::any_of(Session->VisibleCommands(), ChangesControlledUnit))
    {
        ShowOfficerNotice(IsBattlePaused()
            ? LOCTEXT("CommandDuringPossessionChangePaused", "Продолжите бой, чтобы завершить смену управления.")
            : LOCTEXT("CommandDuringPossessionChange", "Смена управления ещё выполняется."));
        return;
    }
    if (Order == ERegimentPlayerOrder::NextArmyGroup)
    {
        SelectArmyGroup(NextAvailableArmyGroup(OfficerHudState));
        return;
    }
    if (Order == ERegimentPlayerOrder::Release)
    {
        ClearPreparedMagic();
        ClearOfficerDirectInput();
        CancelOfficerTarget();
        std::erase_if(Session->PendingCommands, ChangesControlledUnit);
        battle::Command Command;
        Command.kind = battle::CommandKind::ReleaseControl;
        Command.unit = World.controlled;
        Session->QueueCommand(Command);
        ShowOfficerNotice(IsBattlePaused()
            ? LOCTEXT("ReleaseWhilePaused", "Выход при продолжении боя.")
            : LOCTEXT("ReleaseQueued", "Возвращаюсь к свободной камере."));
        return;
    }
    using O = ERegimentPlayerOrder;
    if (Order == O::Follow)
    {
        const auto* Unit = battle::FindUnit(World, World.controlled);
        if (Unit && battle::IsIndependentMeleeFigure(World, *Unit))
        {
            const auto* Figure = battle::FindRegiment(World, Unit->regiment);
            const auto Attached = battle::AttachedInfantry(*Figure);
            const auto Target = Attached ? Attached : battle::NearbyInfantryRegiment(World, *Unit);
            if (!Target)
            {
                ShowOfficerNotice(LOCTEXT("BerserkerNeedsNearbyInfantry", "Подойдите к союзной пехоте, чтобы присоединиться."));
                return;
            }
            battle::Command Command{battle::CommandKind::SetRegimentFollowing};
            Command.unit = Unit->id;
            Command.regiment = Target;
            Command.follow_enabled = !Attached;
            Session->QueueCommand(Command);
            return;
        }
    }
    if (Order == O::FlightGround || Order == O::FlightLow || Order == O::FlightHigh)
    {
        if (const auto* Unit = battle::FindUnit(World, World.controlled); Unit && Unit->dragon_body_wound_limit)
        {
            battle::Command Command;
            Command.kind = battle::CommandKind::SetFlightAltitude;
            Command.unit = Unit->id;
            Command.regiment = Unit->regiment;
            Command.flight_altitude = Order == O::FlightHigh ? battle::FlightAltitude::High :
                Order == O::FlightLow ? battle::FlightAltitude::Low : battle::FlightAltitude::Ground;
            Session->QueueCommand(Command);
            return;
        }
        if (const auto* Unit = battle::FindUnit(World, World.controlled); Unit && Unit->time_skiff)
        {
            if (Order == O::FlightGround)
                return;
            battle::Command Command;
            Command.kind = battle::CommandKind::SetFlightAltitude;
            Command.unit = Unit->id;
            Command.flight_altitude = Order == O::FlightHigh ? battle::FlightAltitude::High : battle::FlightAltitude::Low;
            Session->QueueCommand(Command);
            return;
        }
        const auto Signal = battle::AssessLocalSignal(World, World.controlled, {SelectedOfficerRegiment});
        if (World.scenario.rules.local_player_signals && Signal.status != battle::LocalSignalStatus::Ready)
        {
            ShowOfficerNotice(RegimentOfficerOrders::LocalSignalBlocker(Signal.status));
            return;
        }
        battle::Command Command;
        Command.kind = battle::CommandKind::SetFlightAltitude;
        Command.unit = World.controlled;
        Command.regiment = {SelectedOfficerRegiment};
        Command.flight_altitude = Order == O::FlightHigh ? battle::FlightAltitude::High :
            Order == O::FlightLow ? battle::FlightAltitude::Low : battle::FlightAltitude::Ground;
        Session->QueueCommand(Command);
        ShowOfficerNotice(Order == O::FlightGround ? LOCTEXT("PegasiLanding", "Пегасы получили приказ садиться при наличии свободного места.") :
            Order == O::FlightLow ? LOCTEXT("PegasiLowFlight", "Пегасы получили приказ лететь на высоте 1 м.") :
            LOCTEXT("PegasiHighFlight", "Пегасы получили приказ лететь на высоте 6 м."));
        return;
    }
    if (Order == O::AscendFortress || Order == O::DescendFortress)
    {
        const auto Destination = battle::FortressLadderDestination(World, World.controlled, Order == O::AscendFortress);
        if (Session->Ladder)
            return;
        if (!Destination)
        {
            ShowOfficerNotice(LOCTEXT("FortressLadderOutOfReach", "Подойдите ближе к лестнице на вашем уровне."));
            return;
        }
        CancelOfficerTarget();
        ClearOfficerDirectInput();
        constexpr auto ClimbDuration = 2 * FRegimentBattlePlayback::StepsPerSecond;
        Session->Ladder = FRegimentBattleSession::FPendingLadder{
            World.controlled, *Destination, World.tick + ClimbDuration};
        return;
    }
    if (Order == O::NextWallPost)
    {
        const auto Posts = RegimentOfficerOrders::WallPosts(World, World.controlled);
        if (Posts.empty())
            return;
        auto Current = std::ranges::find(Posts, battle::RegimentId{SelectedOfficerRegiment});
        if (Current == Posts.end() || ++Current == Posts.end())
            Current = Posts.begin();
        CancelOfficerTarget();
        SelectedOfficerRegiment = Current->value;
        ShowOfficerNotice(FText::GetEmpty());
        return;
    }
    if (Order == O::ReinforceWall)
    {
        if (!OfficerHudState.bCanReinforceWall)
            return;
        const auto Signal = battle::AssessLocalSignal(World, World.controlled, {SelectedOfficerRegiment});
        const auto Blocker = RegimentOfficerOrders::LocalSignalBlocker(Signal.status);
        if (!Blocker.IsEmpty())
        {
            ShowOfficerNotice(Blocker);
            return;
        }
        battle::Command Command;
        Command.kind = battle::CommandKind::ReinforceWall;
        Command.unit = World.controlled;
        Command.regiment = {SelectedOfficerRegiment};
        Session->QueueCommand(Command);
        return;
    }
    const bool bClaim = Order == O::ClaimSiegeLadder || Order == O::ClaimSiegeRam;
    const bool bOperate = Order == O::RaiseSiegeLadder || Order == O::StrikeSiegeGate;
    if (bClaim || bOperate)
    {
        battle::Command Command;
        Command.kind = bClaim ? battle::CommandKind::ClaimSiegeEquipment : battle::CommandKind::OperateSiegeEquipment;
        Command.unit = World.controlled;
        Command.regiment = {SelectedOfficerRegiment};
        const bool bLadder = Order == O::ClaimSiegeLadder || Order == O::RaiseSiegeLadder;
        const auto Choice = battle::ChooseFortressEquipment(World, Command.unit, Command.regiment, bLadder
            ? battle::SiegeEquipmentKind::Ladder : battle::SiegeEquipmentKind::Ram);
        Command.siege_segment = bClaim ? Choice.pickup : Choice.operation;
        if (bClaim)
        {
            switch (Choice.pickup_status)
            {
            case battle::FortressPickupStatus::NeedInfantry:
                ShowOfficerNotice(bLadder
                    ? LOCTEXT("SiegePickupLadderCrew", "Выберите пехоту, в которой есть два свободных бойца.")
                    : LOCTEXT("SiegePickupRamCrew", "Выберите пехоту, в которой есть четыре свободных бойца."));
                return;
            case battle::FortressPickupStatus::SignalBlocked:
                ShowOfficerNotice(RegimentOfficerOrders::LocalSignalBlocker(
                    battle::AssessLocalSignal(World, Command.unit, Command.regiment).status));
                return;
            case battle::FortressPickupStatus::Unavailable:
                ShowOfficerNotice(LOCTEXT("SiegePickupUnavailable", "Подбор сейчас недоступен. Проверьте состояние полка и снаряжения."));
                return;
            case battle::FortressPickupStatus::Ready:
                break;
            }
        }
        else if (!Choice.operation)
            return;
        CancelOfficerTarget();
        Session->QueueCommand(Command);
        if (IsBattlePaused() && bClaim)
            ShowOfficerNotice(LOCTEXT("SiegePickupPaused", "Полк получит приказ после продолжения боя."));
        return;
    }
    const bool bStaff = RegimentStaffOrders::IsStaffOrder(Order);
    const bool bArmyWide = Order == O::CommandHold || Order == O::CommandAttackNearest;
    const bool bIndependentStaffOrder = bArmyWide || Order == O::GeneralAllAdvance || Order == O::GeneralReinforce;
    if (bStaff && OfficerHudState.CommandTier == 3 && !bIndependentStaffOrder && !StaffSelection())
    {
        CancelOfficerTarget();
        ShowOfficerNotice(LOCTEXT("ArmyUnavailable", "Нет доступной группы"));
        return;
    }
    if (!bStaff && !OfficerHudState.bCanCommand)
        return;
    if (Order == ERegimentPlayerOrder::Pace)
    {
        switch (Session->Pace)
        {
        case battle::MovementPace::Walk: Session->Pace = battle::MovementPace::March; break;
        case battle::MovementPace::March: Session->Pace = battle::MovementPace::Run; break;
        case battle::MovementPace::Run: Session->Pace = battle::MovementPace::Walk; break;
        }
        return;
    }
    if (Order == ERegimentPlayerOrder::FireSector)
    {
        Session->bFireSector = !Session->bFireSector;
        const auto* Regiment = battle::FindRegiment(World, {SelectedOfficerRegiment});
        ShowOfficerNotice(!Session->bFireSector ? FText::GetEmpty()
            : Regiment && FireSectorReach(World, *Regiment) > 0.f
                ? LOCTEXT("FireSectorVisible", "Жёлтый — огонь, синий — свои, фиолетовый — рукопашная, красный — преграда или недостижимая цель, оранжевый — риск или укрытие.")
                : LOCTEXT("NoReadyArchers", "В полку сейчас нет стрелков, готовых к стрельбе."));
        return;
    }
    if (Order == ERegimentPlayerOrder::NextRegiment)
    {
        const auto Regiments = RegimentOfficerOrders::Regiments(World, World.controlled);
        if (Regiments.empty())
            return;
        auto Selected = std::ranges::find(Regiments, battle::RegimentId{SelectedOfficerRegiment});
        if (Selected == Regiments.end() || ++Selected == Regiments.end())
            Selected = Regiments.begin();
        if (SelectedOfficerRegiment != Selected->value)
            CancelOfficerTarget();
        SelectedOfficerRegiment = Selected->value;
        ShowOfficerNotice(FText::GetEmpty());
        return;
    }
    const auto* Regiment = battle::FindRegiment(World, {SelectedOfficerRegiment});
    const auto Target = RegimentOrderTarget(Order);
    if (!bStaff && Session->MissionProgress && Session->MissionProgress->AwaitsReserveRelease({SelectedOfficerRegiment}))
    {
        ShowOfficerNotice(Mission && Mission->GetPreset().Tutorial == ERegimentTutorial::Cavalry
            ? LOCTEXT("AcademyReserveWaits", "Пехота остаётся в резерве до завершения кавалерийского этапа.")
            : LOCTEXT("ReserveWaitsForExerciseOrder", "Нажмите «Ввести резерв» и дождитесь доставки приказа."));
        return;
    }
    if (Target == ERegimentOrderTarget::Enemy && Mission &&
        Mission->GetPreset().Tutorial == ERegimentTutorial::Infantry && Session->MissionProgress &&
        Session->MissionProgress->HidesRegiment({MissionRegimentsPerTeam + 2}))
    {
        ShowOfficerNotice(LOCTEXT("AcademyAttackAfterTargets", "Полк противника появится после стрельбы по мишеням."));
        return;
    }
    if (Order == ERegimentPlayerOrder::GroupManeuver &&
        !battle::CanCommandRegiment(World, World.controlled, {SelectedOfficerRegiment}))
    {
        ShowOfficerNotice(LOCTEXT("GroupOfficerRequired", "Возьмите управление командиром группы или армии."));
        return;
    }
    const bool bEmergencyWithdraw = Order == ERegimentPlayerOrder::Withdraw && Regiment &&
        (Regiment->panic || Regiment->melee_engaged);
    if (Target != ERegimentOrderTarget::None && !bEmergencyWithdraw)
    {
        if (Session->PlotOrder == Order)
        {
            CancelOfficerTarget();
            return;
        }
        if (!bStaff && World.scenario.rules.local_player_signals)
        {
            const auto Blocker = RegimentOfficerOrders::LocalSignalBlocker(
                battle::AssessLocalSignal(World, World.controlled, {SelectedOfficerRegiment}).status);
            if (!Blocker.IsEmpty())
            {
                ShowOfficerNotice(Blocker);
                return;
            }
        }
        ClearPreparedMagic();
        CancelOfficerTarget();
        Session->PlotOrder = Order;
        bOfficerPresentationDirty |= IsGeneralOrderOverview();
        OfficerHudState.bPlanning = true;
        OfficerInput.bCommandsOpen = false;
        ClearOfficerDirectInput();
        SetOfficerMouseCapture(false);
        ShowOfficerNotice(FText::GetEmpty());
        OfficerHudState.TargetInstruction = Order == O::GeneralMainAttack
            ? LOCTEXT("ChooseMainAttackEnemy", "Щёлкните по вражескому полку на карте · Esc — отмена")
            : Target == ERegimentOrderTarget::Enemy
            ? LOCTEXT("ChooseOrderEnemy", "Щёлкните по видимому противнику · Esc — отмена")
            : Order == ERegimentPlayerOrder::Cover
            ? LOCTEXT("ChooseFortification", "Выберите редут, стену или изгородь · Esc — отмена")
            : Order == ERegimentPlayerOrder::Withdraw
            ? LOCTEXT("ChooseFallback", "Укажите рубеж отхода позади полка · Esc — отмена")
            : Order == O::AttackSiegeSegment
            ? LOCTEXT("ChooseSiegeTarget", "Щёлкните по воротам или участку стены · Esc — отмена")
            : Order == ERegimentPlayerOrder::FireArea
            ? LOCTEXT("ChooseFireArea", "Укажите точку обстрела · Esc — отмена")
            : Target == ERegimentOrderTarget::Frontage
            ? LOCTEXT("ChooseMove", "ЛКМ — точка или линия · Esc — отмена")
            : LOCTEXT("ChooseStaffPosition", "Укажите точку на местности · Esc — отмена");
        OfficerHudState.TargetPreview = bStaff ? GetStaffOrderPreview(Order)
            : Regiment ? FText::Format(LOCTEXT("CommandPreviewRecipient", "Получатель · {0}"), RegimentName(*Regiment))
                       : FText::GetEmpty();
        return;
    }
    CancelOfficerTarget();
    const auto Excluded = bStaff ? Session->ProtectedReserves() : std::vector<battle::RegimentId>{};
    const auto Before = Session->NextCommandSequence;
    ShowOfficerNotice(bStaff
        ? RegimentStaffOrders::Queue(World, *Session->Navigation, Order, {StaffSelection()}, {}, {},
            Session->PendingCommands, Session->NextCommandSequence, Excluded)
        : RegimentOfficerOrders::QueueOrder(World, *Session->Navigation, {SelectedOfficerRegiment}, Order, {},
            Session->PendingCommands, Session->NextCommandSequence, Session->FormationContext(Regiment ? Regiment->team : 0)));
    if (bStaff && Session->NextCommandSequence != Before)
        Session->LastStatusOfficer = {};
}

TConstArrayView<FRegimentFieldLine> ARegimentBattleField::GetFieldLines() const
{
    return Session ? TConstArrayView<FRegimentFieldLine>(Session->FieldLines) : TConstArrayView<FRegimentFieldLine>();
}

TConstArrayView<FRegimentFieldLine> ARegimentBattleField::GetArtilleryLines() const
{
    return Session ? TConstArrayView<FRegimentFieldLine>(Session->ArtilleryLines) : TConstArrayView<FRegimentFieldLine>();
}

TConstArrayView<FVector> ARegimentBattleField::GetArtillerySector() const
{
    return Session ? TConstArrayView<FVector>(Session->ArtillerySector) : TConstArrayView<FVector>();
}

const RegimentSiegePotential::FView* ARegimentBattleField::GetSiegePotentialView() const
{
    if (!Session || Session->SiegePotential.Mode == RegimentSiegePotential::EMode::Off ||
        IsConfirmingDefeat() || (Mission && Mission->IsBattleReportOpen()))
        return nullptr;
    return &Session->SiegePotential;
}

bool ARegimentBattleField::IsSiegePotentialMapOpen() const
{
    const auto* View = GetSiegePotentialView();
    return View && RegimentSiegePotential::IsMapMode(View->Mode);
}

TConstArrayView<FRegimentFieldCard> ARegimentBattleField::GetRegimentCards() const
{
    if (!Session)
        return {};
    Session->PresentFieldCards(GetBattleOrigin());
    return Session->FieldCards;
}

FRegimentMagicCastResult ARegimentBattleField::GetMagicCastResult() const
{
    return Session && FPlatformTime::Seconds() < Session->MagicCastResultEnd
        ? Session->MagicCastResult : FRegimentMagicCastResult{};
}

void RegimentSpellStatuses::Collect(const battle::World& World, TArray<FTarget>& Out)
{
    Out.Reset();
    for (const auto& Effect : World.magic_effects)
    {
        if (Effect.expires_tick && Effect.expires_tick <= World.tick)
            continue;
        const auto* Spell = battle::FindSpellSpec(Effect.spell);
        if (!Spell || Spell->target == battle::SpellTarget::Structure)
            continue;
        const FText Name = RegimentAreaSpells::IsBlizzardBackfire(Effect)
            ? LOCTEXT("BlizzardBackfireStatus", "Неудачный каст · магия заблокирована")
            : MagicSpellName(Effect.spell);
        if (Name.IsEmpty())
            continue;

        const auto Append = [&](battle::UnitId Unit, battle::RegimentId Regiment, battle::Vec3 Position)
        {
            auto* Target = Out.FindByPredicate([&](const auto& Entry)
            {
                return Entry.Unit == Unit && Entry.Regiment == Regiment;
            });
            if (!Target)
                Target = &Out.Add_GetRef({Unit, Regiment, Position, {}});
            if (!Target->Names.ContainsByPredicate([&](const FText& Existing) { return Existing.EqualTo(Name); }))
                Target->Names.Add(Name);
        };
        if (Effect.unit)
        {
            if (const auto* Unit = battle::FindUnit(World, Effect.unit); Unit && Unit->alive)
                Append(Unit->id, Unit->regiment, Unit->pose.position);
            continue;
        }

        const bool bArmy = Spell->target == battle::SpellTarget::ArmyAlly;
        const bool bGround = Spell->target == battle::SpellTarget::Ground;
        if (bGround)
        {
            const auto* Book = battle::FindBookSpell(Effect.spell);
            if (!Book || Book->action != battle::BookAction::Status)
                continue;
        }
        if (bArmy || bGround)
        {
            const bool bBlizzard = Effect.spell == battle::SpellKind::BookWolfBlizzard;
            for (const auto& Regiment : World.regiments)
            {
                if (Regiment.units.empty())
                    continue;
                if (const auto* Monster = bBlizzard ? battle::FindSolitaryMonster(World, Regiment) : nullptr)
                {
                    if (Monster->alive && battle::MagicEffectHasModifiers(World, Effect, Regiment.id, Monster->id))
                        Append(Monster->id, Regiment.id, Monster->pose.position);
                }
                else if (battle::MagicEffectHasModifiers(World, Effect, Regiment.id))
                    Append({}, Regiment.id, Regiment.pose.position);
            }
            if (bArmy || bBlizzard)
                for (const auto& Unit : World.units)
                    if (Unit.alive && !Unit.regiment && battle::MagicEffectHasModifiers(World, Effect, {}, Unit.id))
                        Append(Unit.id, {}, Unit.pose.position);
            continue;
        }

        const auto* Regiment = battle::FindRegiment(World, Effect.target);
        if (!Regiment || Regiment->units.empty())
            continue;
        if (Effect.spell == battle::SpellKind::BookWolfWerewolf)
        {
            for (battle::UnitId Id : Regiment->units)
                if (const auto* Unit = battle::FindUnit(World, Id);
                    Unit && Unit->alive && battle::IsTransformedWolf(World, Effect, Regiment->id, Id))
                    Append(Id, Regiment->id, Unit->pose.position);
        }
        else
            Append({}, Regiment->id, Regiment->pose.position);
    }
}

TConstArrayView<FRegimentSpellStatus> ARegimentBattleField::GetSpellStatuses() const
{
    if (!Session || Session->IsOpening())
        return {};
    const auto& World = Session->Simulation;
    auto& Statuses = Session->SpellStatuses;
    if (Session->SpellStatusTick && *Session->SpellStatusTick == World.tick)
        return Statuses;

    Session->SpellStatusTick = World.tick;
    RegimentSpellStatuses::Collect(World, Session->SpellStatusTargets);
    Statuses.Reset();
    const FVector Origin = GetBattleOrigin();
    for (const auto& Target : Session->SpellStatusTargets)
    {
        if (Session->MissionProgress && Session->MissionProgress->HidesRegiment(Target.Regiment))
            continue;
        double Height = 330.0;
        if (const auto* Unit = battle::FindUnit(World, Target.Unit))
            Height = Session->CommandFigure(Unit->id) == ECommandFigure::General ? 320.0
                : Unit->troop == battle::UnitTroop::Mounted ? 266.0 : 222.0;
        Statuses.Add({Session->WorldLocation(Target.Position, Origin) + FVector(0, 0, Height), Target.Names});
    }
    return Statuses;
}

void ARegimentBattleField::GatherMagicCooldowns(TArray<FRegimentMagicCooldown, TInlineAllocator<16>>& Cooldowns) const
{
    if (!Session || Session->IsOpening())
        return;
    const auto& World = Session->Simulation;
    const FVector Origin = GetBattleOrigin();
    for (const auto& Cast : World.magic_casts)
    {
        if (Cast.due_tick || Cast.ready_tick <= World.tick)
            continue;
        if (const auto* Unit = battle::FindUnit(World, Cast.caster); Unit && Unit->alive)
        {
            const float Fraction = float(Cast.ready_tick - World.tick) / float(battle::MagicRecoveryTicks);
            Cooldowns.Add({Session->WorldLocation(Unit->pose.position, Origin) + FVector(0, 0, 210),
                FMath::Clamp(1.f - Fraction, 0.f, 1.f)});
        }
    }
}

bool ARegimentBattleField::IsCardOfficerQueued(uint64 Id) const
{
    if (!Session)
        return false;
    const auto Officer = RegimentOfficerOrders::PendingOfficer(Session->Simulation, Session->VisibleCommands());
    const auto* Unit = Officer ? battle::FindUnit(Session->Simulation, Officer) : nullptr;
    const auto* Card = Session->FieldCards.FindByPredicate([Id](const auto& Row) { return Row.Id == Id; });
    if (Card)
    {
        if (RegimentDirectPossession::Kind(Card->Command) != RegimentDirectPossession::EKind::None)
            return Officer && Officer.value == RegimentDirectPossession::Unit(Card->Command);
        if (Card->bMagic)
            return Officer && Card->Command == RegimentOfficerOrders::MagicPickerNode(Officer);
    }
    return Unit && Unit->regiment.value == Id;
}

const FRegimentDecisionHudEntry* ARegimentBattleField::GetPendingOfficerPreview() const
{
    if (!Session)
        return nullptr;
    const auto Officer = RegimentOfficerOrders::PendingOfficer(Session->Simulation, Session->VisibleCommands());
    return Officer ? Session->DecisionEntries.FindByPredicate([Officer](const auto& Entry)
        { return Entry.Commander == Officer.value; }) : nullptr;
}

void ARegimentBattleField::EnterRegimentCardOfficer(uint64 Id)
{
    if (!Session || Session->IsOpening()) return;
    const auto* Card = Session->FieldCards.FindByPredicate([Id](const auto& Row) { return Row.Id == Id; });
    if (Card && Card->bCanEnterOfficer)
    {
        if (RegimentDirectPossession::Kind(Card->Command) != RegimentDirectPossession::EKind::None)
        {
            if (Session->QueueDirectCardPossession(*Card))
                OnOfficerPossessionQueued();
        }
        else if (Card->bMagic)
            PossessOfficer(Card->Command);
        else
            OpenOfficerPicker(Card->Command);
    }
}

uint64 ARegimentBattleField::GetSelectedRegimentCard() const
{
    if (!Session)
        return 0;
    if (!Session->Simulation.controlled)
        return Session->OverviewRegiment.Get(0);
    if (OfficerHudState.CommandTier == 3)
        return 0;
    if (SelectedOfficerRegiment)
        return SelectedOfficerRegiment;
    if (const auto* Direct = Session->FieldCards.FindByPredicate([](const auto& Card)
        { return Card.bInCommand && Card.Id == Card.Command &&
            RegimentDirectPossession::Kind(Card.Command) != RegimentDirectPossession::EKind::None; }))
        return Direct->Id;
    const auto* Magic = Session->FieldCards.FindByPredicate([](const auto& Card) { return Card.bMagic && Card.bInCommand; });
    return Magic ? Magic->Id : 0;
}

bool ARegimentBattleField::CanSelectBattleMarker() const
{
    return Session && !Session->IsOpening() && !IsChoosingOfficer() && !Session->Simulation.controlled;
}

void ARegimentBattleField::SelectRegimentCard(uint64 Id, bool bFollowCamera)
{
    if (!Session)
        return;
    const auto& World = Session->Simulation;
    if (!Id && World.scenario.fortress && World.scenario.fortress->castle_town && CanSelectBattleMarker())
    {
        const uint64 Previous = Session->OverviewRegiment.Get(0);
        if (Session->FieldCards.ContainsByPredicate([Previous](const auto& Card) { return Card.Id == Previous && Card.bMagic; }))
        {
            StopFollowingRegiment();
            Session->OverviewRegiment = 0;
        }
        return;
    }
    const auto* Card = Session->FieldCards.FindByPredicate([Id](const auto& Row) { return Row.Id == Id; });
    if (!Card || Card->Living == 0)
        return;
    if (!World.controlled)
    {
        if (CanSelectBattleMarker())
        {
            if (Session->OverviewRegiment.Get(0) != Id && GetCameraRegiment())
                StopFollowingRegiment();
            Session->OverviewRegiment = Id;
            if (bFollowCamera && Mission)
                Mission->FollowRegiment(Id, Card->Starting);
        }
        return;
    }
    if (RegimentStaffOrders::PlayerArmy(World) || Card->bMagic ||
        RegimentDirectPossession::Kind(Card->Command) != RegimentDirectPossession::EKind::None)
        return;
    if (!RegimentOfficerOrders::CanSelectRegiment(World, World.controlled, {Id}))
    {
        ShowOfficerNotice(LOCTEXT("CardRegimentOutsideCommand", "Этот полк не подчиняется выбранному офицеру."));
        return;
    }
    if (SelectedOfficerRegiment != Id)
    {
        ClearPreparedMagic();
        CancelOfficerTarget();
    }
    SelectedOfficerRegiment = Id;
    ShowOfficerNotice(FText::GetEmpty());
}

uint64 ARegimentBattleField::GetCameraRegiment() const
{
    return Mission && Session && !Session->Simulation.controlled ? Mission->CameraRegiment() : 0;
}

void ARegimentBattleField::StopFollowingRegiment()
{
    if (Mission)
        Mission->StopFollowingRegiment();
}

void ARegimentBattleField::RefreshRegimentCards()
{
    auto& World = Session->Simulation;
    auto& Cards = Session->FieldCards;
    Cards.Reset();
    Session->UnitCardAnchors.Reset();
    Session->FieldCardPresentation.Reset();
    for (const auto& Regiment : World.regiments)
    {
        if (Regiment.team != 0 || Regiment.wall_detachment ||
            (Session->MissionProgress && Session->MissionProgress->AwaitsReinforcement(Regiment.id)))
            continue;
        auto& Card = Cards.AddDefaulted_GetRef();
        Card.Id = Regiment.id.value;
        Card.Name = RegimentName(Regiment);
        Card.Living = int32(Regiment.units.size());
        Card.bTemporaryCommand = World.controlled && World.scenario.rules.local_player_signals &&
            battle::CanTemporarilyCommandRegiment(World, World.controlled, Regiment.id);
        Card.bInCommand = World.controlled && (Card.bTemporaryCommand ||
            battle::CanCommandRegiment(World, World.controlled, Regiment.id));
        Card.Starting = int32(Regiment.initial_count);
        Card.Morale = FMath::RoundToInt(100 * Regiment.morale);
        Card.Cohesion = FMath::RoundToInt(100 * Regiment.cohesion);
        Card.Fatigue = FMath::RoundToInt(100 * Regiment.fatigue);
        Card.bDisordered = Regiment.disordered || Regiment.panic;
        Card.bWithdrawing = Regiment.panic || Regiment.ai_action == battle::OrderType::Withdraw ||
            Regiment.ai_action == battle::OrderType::FallBack;
        Card.bContact = Regiment.melee_engaged;
        const auto Presentation = RegimentOfficerOrders::DescribeOrder(World, Regiment, {}, false);
        Card.Activity = Presentation.Activity;
        if (Presentation.Delivery == ERegimentOrderDelivery::Blocked ||
            (Presentation.Delivery == ERegimentOrderDelivery::Unapplied && Regiment.order &&
                Regiment.order->status == battle::OrderStatus::Failed))
            Card.OrderWarning = Presentation.OrderDetail;
        if (Card.Living == 0)
            Card.Activity = LOCTEXT("CardRegimentLost", "Выбыл из боя");
        Card.FlagState = Session->Feedback.FlagState(Regiment, World.tick);
        if (World.command_state)
        {
            const auto& Nodes = World.command_state->hierarchy.nodes;
            const auto Node = std::ranges::find(Nodes, Regiment.id, &battle::command::CommandNode::regiment);
            if (Node != Nodes.end())
            {
                Card.Command = Node->id.value;
                Card.bCanEnterOfficer = CanPossessOfficer(Card.Command) &&
                    bool(FRegimentFieldFeedback::CardOfficer(World, Regiment.id, Node->id.value));
            }
        }
        int32 Mounted = 0;
        bool bMonster = false;
        for (auto Id : Regiment.units)
            if (const auto* Unit = battle::FindUnit(World, Id); Unit && Unit->alive)
            {
                if (Unit->dragon_body_wound_limit || Regiment.units.size() == 1)
                    Session->SetDirectPossessionCard(Card, *Unit);
                bMonster |= battle::EffectiveMonsterKind(*Unit) != battle::MonsterKind::None;
                Mounted += Unit->troop == battle::UnitTroop::Mounted;
                Card.bArtillery |= battle::IsSiegeEngine(Unit->platform);
                if (Unit->ammunition != 0)
                {
                    Card.bFiniteAmmo = true;
                    Card.Ammo += int32(Unit->ammunition_remaining);
                }
            }
        Card.bMounted = Mounted > Card.Living / 2;
        if (bMonster)
            Card.Name = FText::Format(LOCTEXT("MonsterCardName", "{0} · Чудовище"), Card.Name);
    }
    const auto* Preset = Mission ? &Mission->GetPreset() : nullptr;
    for (const auto& Unit : World.units)
    {
        if (Unit.regiment)
            continue;
        FRegimentFieldCard Direct;
        if (!Session->SetDirectPossessionCard(Direct, Unit, Preset))
            continue;
        auto& Card = Cards.Emplace_GetRef(MoveTemp(Direct));
        Card.Id = Card.Command;
        Card.Name = Unit.name.empty() ? (RegimentDirectPossession::Kind(Card.Command) == RegimentDirectPossession::EKind::Monster
            ? LOCTEXT("StandaloneMonster", "Монстр") : LOCTEXT("StandaloneHero", "Герой"))
            : FText::AsCultureInvariant(UTF8_TO_TCHAR(Unit.name.c_str()));
        Card.Living = Card.Starting = 1;
        Session->UnitCardAnchors.Add(Card.Id, {Unit.id, Card.Living, 300.});
    }
    for (const auto& Officer : World.officers)
    {
        if (battle::SpellsForSchool(Officer.magic_school).empty())
            continue;
        const auto* Unit = battle::FindUnit(World, Officer.unit);
        if (!Unit || !Unit->alive || battle::UnitTeam(World, *Unit) != 0 ||
            (Session->MissionProgress && Session->MissionProgress->AwaitsReinforcement(Unit->regiment)))
            continue;
        const auto Roster = battle::MagicCircleRoster(World, Unit->id);
        const auto IsAlive = [&](battle::UnitId Id)
        {
            const auto* Member = battle::FindUnit(World, Id);
            return Member && Member->alive;
        };
        const bool bBrokenCircle = battle::MagicCircleHasCasualties(World, Roster);
        const bool bCircle = !Roster.empty() && !bBrokenCircle;
        const auto FirstLiving = std::ranges::find_if(Roster, IsAlive);
        if (bCircle && (FirstLiving == Roster.end() || *FirstLiving != Unit->id))
            continue;

        const auto* Regiment = battle::FindRegiment(World, Unit->regiment);
        const size_t MageCount = Roster.empty() ? 1 : Roster.size();
        const auto IsRepresentedMage = [&](battle::UnitId Id)
        {
            return Roster.empty() ? Id == Unit->id : std::ranges::find(Roster, Id) != Roster.end();
        };
        // A dedicated mage regiment already has a row. Its starting strength keeps a mixed
        // regiment separate even after its ordinary soldiers have fallen.
        auto* RegimentCard = (!bBrokenCircle || FirstLiving == std::ranges::find(Roster, Unit->id)) &&
            Regiment && Regiment->initial_count == MageCount &&
            std::ranges::all_of(Regiment->units, IsRepresentedMage)
            ? Cards.FindByPredicate([&](const auto& Row) { return Row.Id == Regiment->id.value; })
            : nullptr;
        const uint64 CardId = RegimentCard ? RegimentCard->Id
            : RegimentOfficerOrders::MagicPickerNode(bCircle ? Roster.front() : Unit->id);
        auto& Card = RegimentCard ? *RegimentCard : Cards.AddDefaulted_GetRef();
        Card = FRegimentFieldCard{};
        Card.Id = CardId;
        Card.Command = RegimentOfficerOrders::MagicPickerNode(Unit->id);
        Card.bMagic = true;
        Card.bShaman = battle::IsShamanSchool(Officer.magic_school);
        const auto Pool = battle::PreviewSpellCast(World, Unit->id, battle::SpellsForSchool(Officer.magic_school).front());
        Card.Mana = Pool.mana;
        Card.ManaCap = Pool.mana_cap;
        Card.LanternMana = Pool.lantern_mana;
        Card.LanternManaCap = Pool.lantern_mana_cap;
        Card.bInCommand = bCircle ? std::ranges::find(Roster, World.controlled) != Roster.end()
                                  : World.controlled == Unit->id;
        Card.bCanEnterOfficer = !Card.bInCommand && CanPossessOfficer(Card.Command);
        Card.Living = bCircle ? int32(std::ranges::count_if(Roster, IsAlive)) : 1;
        Card.Starting = bCircle ? int32(Roster.size()) : 1;
        Card.Name = bCircle ? MagicCircleName(Officer.magic_school)
            : Unit->name.empty() ? MagicSchoolName(Officer.magic_school)
                                 : FText::AsCultureInvariant(UTF8_TO_TCHAR(Unit->name.c_str()));
        Card.Activity = bBrokenCircle ? BrokenMagicCircleName()
            : bCircle ? LOCTEXT("BattleRosterMagicCircle", "Магический отряд") : MagicSchoolName(Officer.magic_school);
        Session->UnitCardAnchors.Add(Card.Id, {Unit->id, Card.Living, 210.});
    }
    const uint64 Overview = Session->OverviewRegiment.Get(0);
    if (!Session->OverviewRegiment ||
        (Overview && !Cards.ContainsByPredicate([Overview](const auto& Card) { return Card.Id == Overview; })))
    {
        const auto* First = Cards.FindByPredicate([](const auto& Card) { return Card.Living > 0; });
        if (First)
            Session->OverviewRegiment = First->Id;
        else
            Session->OverviewRegiment.Reset();
    }
}

void ARegimentBattleField::UpdateManeuverInput(APlayerController& Controller)
{
    auto& World = Session->Simulation;
    const bool bStaff = Session->PlotOrder && RegimentStaffOrders::IsStaffOrder(*Session->PlotOrder);
    const auto* Regiment = battle::FindRegiment(World, {SelectedOfficerRegiment});
    if (!Regiment && !bStaff)
        return;
    const battle::RegimentId StaffMember{bStaff ? StaffSelection() : 0};
    if (bStaff && (!IsOfficerOrderVisible(*Session->PlotOrder) || (OfficerHudState.CommandTier == 3 && !StaffMember)))
    {
        CancelOfficerTarget();
        return;
    }
    const bool bRelease = Session->PlotOrder && Session->DragAnchor &&
        Controller.WasInputKeyJustReleased(EKeys::LeftMouseButton);
    // Repeated press events during a held gesture must not move the first endpoint.
    // If capture was lost without a release, discard the stale gesture without issuing it.
    if (!bRelease && !Controller.IsInputKeyDown(EKeys::LeftMouseButton))
        Session->DragAnchor.Reset();
    const bool bStart = Session->PlotOrder && !Session->DragAnchor &&
        Controller.WasInputKeyJustPressed(EKeys::LeftMouseButton);
    if ((bStart || bRelease) && IsPointerOverBattleCrisis())
    {
        Session->DragAnchor.Reset();
        return;
    }
    const double Now = FPlatformTime::Seconds();
    if (!bStart && !bRelease && Now < Session->NextFieldRefresh)
        return;
    Session->NextFieldRefresh = Now + .12;
    const FVector BattleOrigin = GetBattleOrigin();
    const auto GroundAt = [&](battle::Vec3 Point)
    {
        return Session->WorldLocation(Point, BattleOrigin) + FVector(0, 0, 15);
    };
    const auto GroundLine = [&](battle::Vec3 From, battle::Vec3 To, ERegimentFieldLineKind Kind)
    {
        Session->AddGroundLine(From, To, BattleOrigin, Kind);
    };
    const auto MarkConflict = [&](const RegimentOfficerOrders::FManeuverRoute& Route)
    {
        if (Route.TrafficConflict)
        {
            const auto P = Route.TrafficConflict->Position;
            for (float Sign : {-1.f, 1.f})
            {
                const battle::Vec3 Arm{.7f, Sign * .7f, 0.f};
                Session->FieldLines.Add({GroundAt(P - Arm), GroundAt(P + Arm), ERegimentFieldLineKind::Conflict});
            }
        }
    };
    Session->FieldLines.Reset();

    if (Session->PlotOrder)
    {
        const auto Mode = *Session->PlotOrder;
        const auto Target = RegimentOrderTarget(Mode);
        const bool bOrderOverview = IsGeneralOrderOverview();
        const bool bMainAttack = Mode == ERegimentPlayerOrder::GeneralMainAttack;
        if (bMainAttack)
            OfficerHudState.TargetPreview = FText::GetEmpty();
        FVector ViewOrigin = FVector::ZeroVector;
        if (bOrderOverview)
        {
            // Mouse deprojection uses the controller's last rendered view. A command hotkey and a mouse
            // press can arrive together before that view has moved from the officer to the map.
            FRotator ViewRotation;
            Controller.GetPlayerViewPoint(ViewOrigin, ViewRotation);
            if (!FMath::IsNearlyEqual(ViewRotation.Pitch, -90.0, 2.0))
                return;
        }
        const auto MarkFormation = [&](const battle::RegimentState& Unit, ERegimentFieldLineKind Kind)
        {
            const auto Size = battle::Footprint(Unit);
            const auto Forward = battle::Forward(Unit.pose.yaw);
            const auto Right = battle::Right(Unit.pose.yaw);
            auto Center = Unit.pose.position;
            float Depth = FMath::Max(.6f, Size.depth_m * .5f);
            float Width = FMath::Max(.6f, Size.width_m * .5f);
            if (Kind == ERegimentFieldLineKind::OrderTarget)
            {
                const auto Occupied = RegimentStaffOrders::OccupiedOrderTarget(World, Unit);
                if (Occupied.bIsValid)
                {
                    const auto Midpoint = Occupied.GetCenter();
                    Center = Center + Forward * float(Midpoint.X) + Right * float(Midpoint.Y);
                    const auto Extent = Occupied.GetExtent();
                    Depth = float(Extent.X);
                    Width = float(Extent.Y);
                }
            }
            const auto HalfDepth = Forward * Depth;
            const auto HalfWidth = Right * Width;
            for (float Sign : {-1.f, 1.f})
            {
                const auto Front = Center + HalfDepth * Sign;
                const auto Flank = Center + HalfWidth * Sign;
                Session->FieldLines.Add({GroundAt(Front - HalfWidth), GroundAt(Front + HalfWidth), Kind});
                Session->FieldLines.Add({GroundAt(Flank - HalfDepth), GroundAt(Flank + HalfDepth), Kind});
            }
        };
        const auto OutlineRecipients = [&](std::optional<battle::Vec3> Point)
        {
            constexpr int32 MaxOutlinedRegiments = 24;
            int32 Outlined = 0;
            for (const auto Id : RegimentStaffOrders::PreviewRecipients(World, Mode, StaffMember, Session->ProtectedReserves(), Point))
            {
                if (const auto* Recipient = battle::FindRegiment(World, Id);
                    Recipient && !Recipient->units.empty() && !Recipient->panic)
                {
                    MarkFormation(*Recipient, ERegimentFieldLineKind::OrderRecipient);
                    if (++Outlined == MaxOutlinedRegiments)
                        break;
                }
            }
        };
        if (!bStaff)
            MarkFormation(*Regiment, ERegimentFieldLineKind::OrderRecipient);

        FVector RayOrigin, Ray;
        const bool bHasRay = Controller.DeprojectMousePositionToWorld(RayOrigin, Ray);
        if (Mode == ERegimentPlayerOrder::AttackSiegeSegment)
        {
            const uint32 Segment = bHasRay
                ? RegimentSiegePresentation::PointedSegment(World, BattleOrigin, RayOrigin, Ray) : 0;
            if (Segment)
            {
                const auto& Section = World.scenario.siege_segments[Segment - 1];
                const auto& Box = Section.bounds;
                const float Z = World.scenario.fortress->walk_height;
                const FVector Corners[] = {
                    GroundAt({Box.min_x, Box.min_y, Z}), GroundAt({Box.min_x, Box.max_y, Z}),
                    GroundAt({Box.max_x, Box.max_y, Z}), GroundAt({Box.max_x, Box.min_y, Z})
                };
                for (int32 Corner = 0; Corner < UE_ARRAY_COUNT(Corners); ++Corner)
                    Session->FieldLines.Add({Corners[Corner], Corners[(Corner + 1) % UE_ARRAY_COUNT(Corners)],
                        ERegimentFieldLineKind::OrderTarget});
                OfficerHudState.TargetPreview = RegimentOfficerOrders::DescribeSiegeTarget(World, *Regiment, Segment, true);
            }
            else
                OfficerHudState.TargetPreview = FText::GetEmpty();
            if (bStart)
            {
                if (!Segment)
                {
                    ShowOfficerNotice(LOCTEXT("SiegeSelectTarget", "Наведите указатель на целые ворота или стену."));
                    return;
                }
                const auto Before = Session->NextCommandSequence;
                ShowOfficerNotice(RegimentOfficerOrders::QueueOrder(World, *Session->Navigation, Regiment->id,
                    Mode, std::nullopt, Session->PendingCommands, Session->NextCommandSequence,
                    Session->FormationContext(Regiment->team), {}, false, {}, Segment));
                if (Session->NextCommandSequence != Before)
                    CancelOfficerTarget();
            }
            return;
        }
        const auto Hit = bHasRay ? Session->PickGround(RayOrigin, Ray, BattleOrigin) : TOptional<FVector>();
        const bool bEnemy = Target == ERegimentOrderTarget::Enemy;
        if (!bHasRay || (!Hit && !bEnemy))
        {
            if (Target == ERegimentOrderTarget::Frontage)
                OfficerHudState.TargetPreview = LOCTEXT("ManeuverGround", "Наведите указатель на землю");
            if (bRelease)
                Session->DragAnchor.Reset();
            return;
        }
        auto Cursor = Hit ? TOptional<FVector>((*Hit - BattleOrigin) / CentimetersPerMeter) : TOptional<FVector>();
        double CursorMargin = 0.;
        if (bOrderOverview && Cursor)
        {
            int32 Width = 0, Height = 0;
            Controller.GetViewportSize(Width, Height);
            if (World.scenario.field_bounds)
                Cursor = RegimentOrderOverviewCursor(*Hit, BattleOrigin, *World.scenario.field_bounds, ViewOrigin.Z, Width);
            if (!Cursor)
            {
                if (bRelease)
                    Session->DragAnchor.Reset();
                return;
            }
            if (bMainAttack)
                CursorMargin = FMath::Min(2., 3. * RegimentMetersPerHorizontalPixel(ViewOrigin.Z - Hit->Z,
                    RegimentOrderOverviewFov, Width));
        }
        battle::Vec3 Point = Cursor ? battle::Vec3{float(Cursor->X), float(Cursor->Y), 0.f} : battle::Vec3{};
        if (bStaff || bEnemy || Mode == ERegimentPlayerOrder::FireArea)
        {
            const bool bScreen = Mode == ERegimentPlayerOrder::FireScreen;
            if (bStaff)
                OutlineRecipients(Point);
            const auto Excluded = bStaff
                ? Session->ProtectedReserves() : std::vector<battle::RegimentId>{};
            const auto EnemyPick = bEnemy && !bMainAttack ? RegimentOfficerOrders::PointedEnemyRay(World,
                (RayOrigin - BattleOrigin) / CentimetersPerMeter, Ray, Cursor, Mode == ERegimentPlayerOrder::Pursue,
                bScreen, Session->MergonFortress)
                : std::nullopt;
            const auto MainAttackPick = bMainAttack && Cursor
                ? RegimentStaffOrders::PointedMainAttack(World, StaffMember, Point, CursorMargin, Excluded)
                : RegimentStaffOrders::FMainAttackTarget{};
            const auto Enemy = EnemyPick ? EnemyPick->Regiment : MainAttackPick.Regiment;
            const auto* TargetRegiment = battle::FindRegiment(World, Enemy);
            const bool bAboveArtillery = !bStaff && Mode == ERegimentPlayerOrder::Attack && TargetRegiment &&
                RegimentOfficerOrders::FireTargetAboveArtillery(World, *Regiment, *TargetRegiment,
                    EnemyPick ? EnemyPick->Unit : battle::UnitId{});
            const FText AirborneTarget = bAboveArtillery
                ? LOCTEXT("ArtilleryCannotAimAtAirborneTarget", "Артиллерия не может обстреливать пегасов в воздухе.")
                : FText::GetEmpty();
            const bool bCanAim = !bAboveArtillery && (!bEnemy || (TargetRegiment && MainAttackPick.Blocker.IsEmpty()));
            if (EnemyPick)
                Point = EnemyPick->Point;
            if (TargetRegiment && !bScreen && bCanAim)
                MarkFormation(*TargetRegiment, ERegimentFieldLineKind::OrderTarget);
            if (EnemyPick || Hit)
            {
                const auto Marker = GroundAt(Point);
                const double ArmLength = bOrderOverview && OfficerCamera.IsValid()
                    ? FMath::Max(68.0, (OfficerCamera->GetActorLocation().Z - Marker.Z) * .007) : 68.0;
                for (float Sign : {-1.f, 1.f})
                {
                    const FVector Arm(ArmLength, ArmLength * Sign, 0);
                    Session->FieldLines.Add({Marker - Arm, Marker + Arm, bCanAim
                        ? ERegimentFieldLineKind::OrderTarget : ERegimentFieldLineKind::Blocked});
                }
            }
            if (bStaff)
                OfficerHudState.TargetPreview = bMainAttack && !bCanAim ? MainAttackPick.Blocker
                    : RegimentStaffOrders::Describe(World, Mode, StaffMember,
                        bEnemy ? std::nullopt : std::optional{Point}, Enemy, Excluded);
            else
                OfficerHudState.TargetPreview = bAboveArtillery ? AirborneTarget : TargetRegiment
                    ? FText::Format(bScreen
                        ? LOCTEXT("FireScreenOrderPreview", "Получатель · {0}\nЦель · застрельщики {1}")
                        : LOCTEXT("EnemyOrderPreview", "Получатель · {0}\nЦель · {1}"),
                        RegimentName(*Regiment), RegimentName(*TargetRegiment))
                    : FText::Format(LOCTEXT("CommandPreviewRecipient", "Получатель · {0}"), RegimentName(*Regiment));
            if (bStart)
                Session->DragAnchor = Point;
            if (bRelease)
            {
                Session->DragAnchor.Reset();
                if (!bCanAim)
                {
                    ShowOfficerNotice(bAboveArtillery ? AirborneTarget :
                        !MainAttackPick.Blocker.IsEmpty() ? MainAttackPick.Blocker : bMainAttack
                        ? LOCTEXT("NoMainAttackTargetUnderCursor", "Укажите видимый командующему вражеский полк.")
                        : LOCTEXT("NoTargetUnderCursor", "Под указателем нет подходящей видимой цели."));
                    return;
                }
                const auto Before = Session->NextCommandSequence;
                ShowOfficerNotice(bStaff
                    ? RegimentStaffOrders::Queue(World, *Session->Navigation, Mode, StaffMember,
                        bEnemy ? std::nullopt : std::optional{Point}, Enemy,
                        Session->PendingCommands, Session->NextCommandSequence, Excluded)
                    : RegimentOfficerOrders::QueueOrder(World, *Session->Navigation, Regiment->id,
                        bScreen ? ERegimentPlayerOrder::Attack : Mode, Point, Session->PendingCommands,
                        Session->NextCommandSequence, Session->FormationContext(Regiment->team), Enemy, bScreen,
                        EnemyPick ? EnemyPick->Unit : battle::UnitId{}));
                if (Session->NextCommandSequence != Before)
                {
                    if (bStaff)
                        Session->LastStatusOfficer = {};
                    CancelOfficerTarget();
                }
            }
            return;
        }
        if (Mode == ERegimentPlayerOrder::Cover)
        {
            const battle::Obstacle* Cover = nullptr;
            float Best = 3.f;
            for (const auto& Box : World.scenario.obstacles)
            {
                using T = battle::TerrainFeature;
                if (Box.feature != T::StoneWall && Box.feature != T::Hedge && Box.feature != T::RedoubtInterior)
                    continue;
                const float Distance = std::hypot(Point.x - FMath::Clamp(Point.x, Box.min_x, Box.max_x),
                    Point.y - FMath::Clamp(Point.y, Box.min_y, Box.max_y));
                if (Box.feature == T::RedoubtInterior && Distance == 0.f)
                {
                    Cover = &Box;
                    break;
                }
                if (Distance < Best)
                {
                    Cover = &Box;
                    Best = Distance;
                }
            }
            if (Cover && Cover->feature == battle::TerrainFeature::RedoubtInterior)
            {
                Point.x = FMath::Clamp(Point.x, Cover->min_x, Cover->max_x);
                Point.y = FMath::Clamp(Point.y, Cover->min_y, Cover->max_y);
            }
            else
            {
                const auto Size = battle::Footprint(*Regiment);
                const auto Position = Cover ? battle::TerrainCoverPosition(*Cover, {Point, Regiment->pose.yaw},
                    Size.depth_m * .5f, Size.width_m * .5f) : std::nullopt;
                if (!Position)
                {
                    GroundLine(Regiment->pose.position, Point, ERegimentFieldLineKind::Blocked);
                    if (bRelease)
                    {
                        Session->DragAnchor.Reset();
                        ShowOfficerNotice(LOCTEXT("NoFortificationHere", "Выберите площадку редута, край стены или изгороди."));
                    }
                    if (bStart)
                        Session->DragAnchor = Point;
                    return;
                }
                Point = Position->position;
                const auto Front = battle::Right(Position->yaw);
                auto Routes = RegimentOfficerOrders::PreviewManeuver(World, *Session->Navigation,
                    Regiment->id, Point, {}, false);
                if (!Routes.empty())
                {
                    auto& Route = Routes.front();
                    Route.Goal = *Position;
                    auto Path = battle::FindFormationRoute(*Session->Navigation, World, *Regiment, *Position);
                    Route.bReachable = !Regiment->panic && !Regiment->melee_engaged &&
                        !battle::IsDeploying(World, *Regiment) && Path.status == battle::Status::Ok &&
                        (!Session->MissionProgress || !Session->MissionProgress->AwaitsReserveRelease(Regiment->id));
                    Route.Path = MoveTemp(Path.waypoints);
                    RegimentOfficerOrders::CheckManeuverConflicts(World, *Session->Navigation, Routes,
                        battle::OrderType::MoveTo, Session->Pace, Session->PendingCommands);
                    auto Previous = Route.Start.position;
                    MarkConflict(Route);
                    const auto RouteKind = Route.bReachable ? ERegimentFieldLineKind::Route : ERegimentFieldLineKind::Blocked;
                    if (Route.bReachable || Route.TrafficConflict)
                        for (const auto& Waypoint : Route.Path)
                        {
                            GroundLine(Previous, Waypoint.position, RouteKind);
                            Previous = Waypoint.position;
                        }
                    GroundLine(Previous, Point, RouteKind);
                    const auto Side = Front * (Size.width_m * .5f);
                    GroundLine(Point - Side, Point + Side,
                        Route.bReachable ? ERegimentFieldLineKind::Front : ERegimentFieldLineKind::BlockedFront);
                    GroundLine(Point, Point + battle::Forward(Route.Goal.yaw) * 2.f,
                        Route.bReachable ? ERegimentFieldLineKind::Heading : ERegimentFieldLineKind::BlockedHeading);
                    if (bRelease)
                    {
                        const auto Before = Session->NextCommandSequence;
                        ShowOfficerNotice(RegimentOfficerOrders::QueueManeuver(World, Routes, battle::OrderType::MoveTo,
                            Session->Pace, Session->PendingCommands, Session->NextCommandSequence, *Session->Navigation));
                        Session->DragAnchor.Reset();
                        if (Session->NextCommandSequence != Before)
                            CancelOfficerTarget();
                    }
                }
                if (bStart)
                    Session->DragAnchor = Point;
                OfficerHudState.bPlanning = Session->PlotOrder.IsSet();
                return;
            }
        }

        if (bStart)
        {
            Session->DragAnchor = Point;
            ShowOfficerNotice(FText::GetEmpty());
        }
        const auto Begin = Session->DragAnchor.Get(Point);
        auto Routes = RegimentOfficerOrders::PreviewManeuver(World, *Session->Navigation, Regiment->id,
            Mode == ERegimentPlayerOrder::Withdraw || Mode == ERegimentPlayerOrder::Cover ? Point : Begin,
            Session->DragAnchor && Mode != ERegimentPlayerOrder::Withdraw && Mode != ERegimentPlayerOrder::Cover
                ? std::optional{Point} : std::nullopt,
            Mode == ERegimentPlayerOrder::GroupManeuver, Mode == ERegimentPlayerOrder::Withdraw, Session->PendingCommands,
            Mode == ERegimentPlayerOrder::Maneuver);
        if (Routes.empty() && Target == ERegimentOrderTarget::Frontage)
            OfficerHudState.TargetPreview = LOCTEXT("ManeuverUnavailable", "Выберите доступный полк");
        if (Mode == ERegimentPlayerOrder::Withdraw)
            for (auto& Route : Routes)
                if (battle::Dot(Route.Goal.position - Route.Start.position, battle::Forward(Route.Start.yaw)) >= 0.f)
                    Route.bReachable = false;
        if (Session->MissionProgress)
            for (auto& Route : Routes)
                if (Session->MissionProgress->AwaitsReserveRelease(Route.Id))
                    Route.bReachable = false;
        const auto Type = Mode == ERegimentPlayerOrder::Withdraw ? battle::OrderType::FallBack : battle::OrderType::MoveTo;
        RegimentOfficerOrders::CheckManeuverConflicts(World, *Session->Navigation, Routes, Type,
            Session->Pace, Session->PendingCommands);
        for (const auto& Route : Routes)
        {
            auto Previous = Route.Start.position;
            MarkConflict(Route);
            const auto RouteKind = Route.bReachable ? ERegimentFieldLineKind::Route : ERegimentFieldLineKind::Blocked;
            if (Route.bReachable || Route.TrafficConflict)
                for (const auto& Waypoint : Route.Path)
                {
                    GroundLine(Previous, Waypoint.position, RouteKind);
                    Previous = Waypoint.position;
                }
            GroundLine(Previous, Route.Goal.position, RouteKind);
            const auto* Member = battle::FindRegiment(World, Route.Id);
            const auto Foot = RegimentOfficerOrders::ManeuverArrivalFootprint(*Member, Route);
            const auto Side = battle::Right(Route.Goal.yaw) * (.5f * Foot.width_m);
            const auto Outline = Route.bReachable ? ERegimentFieldLineKind::Front : ERegimentFieldLineKind::BlockedFront;
            if (Target == ERegimentOrderTarget::Frontage && Route.Id == Regiment->id)
                OfficerHudState.TargetPreview = RegimentOfficerOrders::DescribeManeuver(World, *Member, Route);
            if (Target == ERegimentOrderTarget::Frontage || Route.bRedoubtStation)
            {
                const auto Depth = battle::Forward(Route.Goal.yaw) * (.5f * Foot.depth_m);
                const auto A = Route.Goal.position + Depth, B = Route.Goal.position - Depth;
                for (float Sign : {-1.f, 1.f})
                {
                    GroundLine(A + Side * Sign, B + Side * Sign, Outline);
                    const auto Edge = Route.Goal.position + Depth * Sign;
                    GroundLine(Edge - Side, Edge + Side, Outline);
                }
            }
            else
                GroundLine(Route.Goal.position - Side, Route.Goal.position + Side, Outline);
            GroundLine(Route.Goal.position, Route.Goal.position + battle::Forward(Route.Goal.yaw) * 2.f,
                Route.bReachable ? ERegimentFieldLineKind::Heading : ERegimentFieldLineKind::BlockedHeading);
        }
        if (bRelease)
        {
            const auto Before = Session->NextCommandSequence;
            ShowOfficerNotice(RegimentOfficerOrders::QueueManeuver(World, Routes, Type, Session->Pace,
                Session->PendingCommands, Session->NextCommandSequence, *Session->Navigation));
            Session->DragAnchor.Reset();
            if (Session->NextCommandSequence != Before)
                CancelOfficerTarget();
        }
        OfficerHudState.bPlanning = Session->PlotOrder.IsSet();
        return;
    }

    auto Previous = Regiment->pose.position;
    for (size_t Index = Regiment->waypoint; Index < Regiment->route.size(); ++Index)
    {
        const auto Point = Regiment->route[Index].position;
        GroundLine(Previous, Point, ERegimentFieldLineKind::Route);
        Previous = Point;
    }
    const battle::Order* Pending = nullptr;
    for (const auto& Order : World.pending_orders)
        if (Order.recipient == Regiment->id && Order.player_direct && Order.status == battle::OrderStatus::Pending &&
            (!Pending || Pending->id < Order.id))
            Pending = &Order;
    for (const auto& Envelope : Session->VisibleCommands())
        if (const auto& Command = Envelope.command; Command.kind == battle::CommandKind::IssueOrder &&
            Command.order.recipient == Regiment->id && Command.order.priority == battle::PlayerOrderPriority)
            Pending = &Command.order;
    if (Pending && (Pending->type == battle::OrderType::MoveTo || Pending->type == battle::OrderType::FallBack))
        GroundLine(Regiment->pose.position, Pending->point, ERegimentFieldLineKind::Pending);
    if (Session->bFireSector)
    {
        if (Session->SectorTick != World.tick || Session->SectorRegiment != Regiment->id)
        {
            Session->SectorSamples = battle::SampleFireSector(World, *Regiment);
            Session->SectorTick = World.tick;
            Session->SectorRegiment = Regiment->id;
        }
        for (const auto& Segment : Session->SectorSamples)
        {
            auto Kind = ERegimentFieldLineKind::Fire;
            switch (Segment.mask)
            {
            case battle::FireLaneMask::Friendly: Kind = ERegimentFieldLineKind::FireFriendly; break;
            case battle::FireLaneMask::Melee: Kind = ERegimentFieldLineKind::FireMelee; break;
            case battle::FireLaneMask::Terrain:
            case battle::FireLaneMask::ImpossibleShot: Kind = ERegimentFieldLineKind::FireBlocked; break;
            case battle::FireLaneMask::Cover:
            case battle::FireLaneMask::Risky: Kind = ERegimentFieldLineKind::FireRisk; break;
            default: break;
            }
            Session->FieldLines.Add({GroundAt(Segment.from), GroundAt(Segment.to), Kind});
        }
    }
}

void ARegimentBattleField::SetOfficerMouseCapture(bool bCapture)
{
    if (bOfficerMouseCaptured == bCapture)
        return;
    auto* Controller = GetWorld()->GetFirstPlayerController();
    const auto* Player = Controller ? Controller->GetLocalPlayer() : nullptr;
    if (!Player || !Player->ViewportClient)
        return;

    bOfficerMouseCaptured = bCapture;
    Controller->bShowMouseCursor = !bCapture;
    if (bCapture)
    {
        FInputModeGameOnly Mode;
        Mode.SetConsumeCaptureMouseDown(false);
        Controller->SetInputMode(Mode);
    }
    else
    {
        FInputModeGameAndUI Mode;
        Mode.SetWidgetToFocus(Player->ViewportClient->GetGameViewportWidget());
        Mode.SetHideCursorDuringCapture(false);
        Controller->SetInputMode(Mode);
    }
}

void ARegimentBattleField::ToggleOfficerCommands()
{
    if (!Session || !OfficerHudState.bActive)
        return;
    CloseMagicPicker();
    ClearPreparedMagic();
    if (Session->PlotOrder)
    {
        CancelOfficerTarget();
        ShowOfficerNotice(FText::GetEmpty());
    }
    else
    {
        OfficerInput.ToggleCommands(false);
        UpdateVoiceOrderReadiness();
    }
    ClearOfficerDirectInput();
    SetOfficerMouseCapture(CanDirectControlOfficer());
}

FText ARegimentBattleField::VoiceOrderInputBlocker() const
{
    if (!Session || !Session->Simulation.controlled || Session->IsOpening() ||
        Session->Simulation.outcome != battle::BattleOutcome::Running || Session->IsScriptedPerf() ||
        bSmokeRun || (Mission && (Mission->bSmoke || Mission->IsBattleReportOpen())))
        return LOCTEXT("VoiceOrderInactive", "Нужен действующий офицер");
    if (IsBattlePaused() || IsChoosingOfficer())
        return LOCTEXT("VoiceOrderPaused", "Бой на паузе");
    if (PreparedSpell || Session->PlotOrder || Session->Ladder || OfficerHudState.MagicPicker != ERegimentMagicPicker::Closed ||
        (FSlateApplication::IsInitialized() && (FSlateApplication::Get().AnyMenusVisible() ||
            FSlateApplication::Get().GetActiveModalWindow())))
        return LOCTEXT("VoiceOrderInputBusy", "Завершите действие");
    return FText::GetEmpty();
}

void ARegimentBattleField::UpdateVoiceOrderReadiness()
{
    const auto& Rules = Session->Simulation.scenario.rules;
    const bool bFullSheet = OfficerCommandsOpen();
    if (OfficerHudState.CommandTier == 3 || (!bFullSheet && (!OfficerHudState.bActive || !Rules.local_player_signals ||
        OfficerHudState.bMage || OfficerHudState.DragonTorsoLimit || !SelectedOfficerRegiment)))
    {
        Session->VoiceOrderReadiness.Reset();
        return;
    }
    auto& Cached = Session->VoiceOrderReadiness;
    const auto& World = Session->Simulation;
    const battle::RegimentId Recipient{SelectedOfficerRegiment};
    const auto* Regiment = battle::FindRegiment(World, Recipient);
    const auto Active = Regiment && Regiment->officer_order.active_until > World.tick
        ? Regiment->officer_order.action : battle::OfficerOrderAction::None;
    if (Cached && Cached->Officer == World.controlled && Cached->Regiment == Recipient && Cached->bFullSheet == bFullSheet &&
        Cached->NextRefresh > World.tick && Cached->View.active == Active)
        return;
    auto View = bFullSheet ? battle::InspectOfficerOrders(World, World.controlled, Recipient, *Session->Navigation)
        : battle::InspectFieldOfficerOrders(World, World.controlled, Recipient);
    battle::Tick NextRefresh = World.tick + 4;
    for (const auto& Entry : View.actions)
        if (Entry.ready_tick > World.tick)
            NextRefresh = FMath::Min(NextRefresh, Entry.ready_tick);
    Cached.Emplace(FRegimentBattleSession::FVoiceOrderReadiness{World.controlled, Recipient, NextRefresh, bFullSheet, MoveTemp(View)});
}

FRegimentVoiceOrderRow ARegimentBattleField::GetVoiceOrderRow(battle::OfficerOrderAction Action) const
{
    using namespace RegimentVoiceOrders;
    using S = battle::OfficerOrderStatus;
    if (!Session || !battle::IsOfficerOrderAction(Action))
        return {};
    const auto& World = Session->Simulation;
    if (!World.scenario.rules.local_player_signals)
        return {Reason(S::Disabled)};
    const battle::RegimentId Recipient{SelectedOfficerRegiment};
    const auto& Cached = Session->VoiceOrderReadiness;
    if (!Cached || Cached->Regiment != Recipient || Cached->Officer != World.controlled)
        return {LOCTEXT("VoiceOrderChecking", "Проверяем")};
    const size_t Index = size_t(Action) - 1;
    const auto& Available = Cached->View.actions[Index];
    if (const auto* Regiment = battle::FindRegiment(World, Recipient);
        Regiment && Cached->View.signal.status != battle::LocalSignalStatus::EnemyRegiment &&
        Cached->View.signal.status != battle::LocalSignalStatus::NoOfficer)
    {
        const auto& Timing = Regiment->officer_order;
        if (Timing.action == Action && Timing.active_until > World.tick)
        {
            const auto Time = Seconds(World.tick, Timing.active_until);
            if (Action == battle::OfficerOrderAction::Volley && Cached->View.volley_tick > World.tick)
                return {FText::Format(LOCTEXT("VoiceOrderVolleyTimer", "Залп через {0}"),
                    Seconds(World.tick, Cached->View.volley_tick)), false, true};
            return {FText::Format(LOCTEXT("VoiceOrderActive", "Действует {0}"), Time), false, true};
        }
        if (Timing.ready_ticks[Index] > World.tick && Available.status != S::OutOfRange &&
            Available.status != S::OutsideCommand)
            return {FText::Format(LOCTEXT("VoiceOrderCooldown", "Снова через {0}"), Seconds(World.tick, Timing.ready_ticks[Index]))};
    }
    if (const auto Blocker = VoiceOrderInputBlocker(); !Blocker.IsEmpty())
        return {Blocker};
    return {Reason(Available.status), Available.status == S::Ready};
}

FText ARegimentBattleField::GetVoiceOrderRange() const
{
    if (!Session || !Session->VoiceOrderReadiness || Session->VoiceOrderReadiness->Regiment.value != SelectedOfficerRegiment ||
        Session->VoiceOrderReadiness->Officer != Session->Simulation.controlled)
        return FText::GetEmpty();
    const auto& Signal = Session->VoiceOrderReadiness->View.signal;
    return Signal.receiver && Signal.range_m > 0.f ? FText::Format(LOCTEXT("VoiceOrderRange", "Голос · {0} / {1} м"),
        FText::AsNumber(FMath::RoundToInt(Signal.distance_m)), FText::AsNumber(FMath::RoundToInt(Signal.range_m))) : FText::GetEmpty();
}

void ARegimentBattleField::IssueVoiceOrder(battle::OfficerOrderAction Action)
{
    if (OfficerHudState.CommandTier == 3 || !battle::IsOfficerOrderAction(Action) || !VoiceOrderInputBlocker().IsEmpty())
        return;
    const auto& World = Session->Simulation;
    const battle::RegimentId Recipient{SelectedOfficerRegiment};
    for (const auto& Entry : Session->VisibleCommands())
        if (ChangesControlledUnit(Entry) ||
            (Entry.command.kind == battle::CommandKind::OfficerOrder && Entry.command.regiment == Recipient))
            return;
    const auto View = battle::InspectOfficerOrders(World, World.controlled, Recipient, *Session->Navigation);
    const auto& Available = View.actions[size_t(Action) - 1];
    if (Available.status != battle::OfficerOrderStatus::Ready)
    {
        Session->VoiceOrderReceipt.Emplace(FRegimentBattleSession::FVoiceOrderReceipt{
            {}, World.controlled, Recipient, Action, FPlatformTime::Seconds() + 3., RegimentVoiceOrders::Reason(Available.status)});
        return;
    }
    battle::Command Command;
    Command.kind = battle::CommandKind::OfficerOrder;
    Command.unit = World.controlled;
    Command.regiment = Recipient;
    Command.officer_order = Action;
    Session->QueueCommand(Command);
}

FText ARegimentBattleField::GetHeroNotice() const
{
    return Session ? Session->HeroResponse.Notice(GetBattleNoticeTick()) : FText::GetEmpty();
}

FText ARegimentBattleField::GetHeroEraTip() const
{
    return Session ? RegimentHeroism::Tip(Session->Simulation.scenario.rules.hero_era) : FText::GetEmpty();
}

FText ARegimentBattleField::GetVoiceOrderCue() const
{
    using namespace RegimentVoiceOrders;
    if (!Session || OfficerHudState.CommandTier == 3 || IsChoosingOfficer() || PreparedSpell || Session->PlotOrder ||
        OfficerHudState.MagicPicker != ERegimentMagicPicker::Closed || (Mission && Mission->IsBattleReportOpen()))
        return FText::GetEmpty();
    const auto& World = Session->Simulation;
    if (!World.controlled || World.outcome != battle::BattleOutcome::Running)
        return FText::GetEmpty();
    const auto& Receipt = Session->VoiceOrderReceipt;
    const bool bRecent = Receipt && Receipt->Officer == World.controlled && FPlatformTime::Seconds() < Receipt->ExpiresAt;
    const battle::RegimentId Selected{SelectedOfficerRegiment};
    const auto* Regiment = battle::FindRegiment(World, bRecent ? Receipt->Regiment : Selected);
    const auto Name = Regiment ? RegimentName(*Regiment) : LOCTEXT("VoiceOrderNoSelectedName", "Без полка");
    if (bRecent && !Receipt->Rejection.IsEmpty())
        return FText::Format(LOCTEXT("VoiceOrderRejectedCue", "{0} · {1}"), Phrase(Receipt->Action), Receipt->Rejection);
    auto Detail = bRecent && Receipt->bRelayed ? LOCTEXT("VoiceOrderRelayed", "Младший командир подтвердил")
        : LOCTEXT("VoiceOrderAccepted", "Приказ принят");
    const auto* Timing = Regiment ? &Regiment->officer_order : nullptr;
    const bool bActive = Timing && Timing->issuer == World.controlled && Timing->active_until > World.tick &&
        (!bRecent || Timing->action == Receipt->Action);
    if (!bRecent && !bActive)
        return FText::GetEmpty();
    if (bActive)
    {
        const auto Left = Seconds(World.tick, Timing->active_until);
        Detail = bRecent && Receipt->bRelayed
            ? FText::Format(LOCTEXT("VoiceOrderRelayedTimer", "Младший командир подтвердил · {0}"), Left)
            : FText::Format(LOCTEXT("VoiceOrderActive", "Действует {0}"), Left);
    }
    return FText::Format(LOCTEXT("VoiceOrderCue", "{0} · {1}\n{2}"), Phrase(bActive ? Timing->action : Receipt->Action), Detail, Name);
}

void ARegimentBattleField::ObserveVoiceOrder(const battle::BattleEvent& Event)
{
    const auto& World = Session->Simulation;
    if (Event.source != World.controlled || !battle::IsOfficerOrderAction(Event.officer_order))
        return;
    const double Now = FPlatformTime::Seconds();
    if (Event.kind == battle::EventKind::CommandRejected)
    {
        Session->VoiceOrderReceipt.Emplace(FRegimentBattleSession::FVoiceOrderReceipt{
            Event.id, Event.source, Event.regiment, Event.officer_order, Now + 3., RegimentVoiceOrders::Rejection(Event.reason)});
        return;
    }
    if (!RegimentVoiceOrders::IsVoiceAcceptance(Event))
        return;
    Session->VoiceOrderReceipt.Emplace(FRegimentBattleSession::FVoiceOrderReceipt{
        Event.id, Event.source, Event.regiment, Event.officer_order, Now + 3., FText::GetEmpty()});
    if (bSmokeRun || (Mission && Mission->bSmoke))
        return;
    const auto* Issuer = battle::FindUnit(World, Event.source);
    if (!Issuer || !Issuer->alive)
        return;
    const auto* Clip = RegimentVoiceOrders::FindClip(Event.officer_order);
    const FVector Mouth = Session->WorldLocation(Issuer->pose.position, GetBattleOrigin()) +
        FVector(0., 0., Issuer->troop == battle::UnitTroop::Mounted ? 205. : 146.);
    const double Started = Session->Audio.PlayOfficerCall(*GetWorld(), Mouth, Event.source.value, Event.tick,
        Event.officer_order, false, Clip != nullptr);
    const double Duration = Started > 0. ? Started : Clip ? double(Clip->Samples.Num()) / Clip->SampleRate : .28;
    if (const auto* Junior = battle::FindUnit(World, Event.target); Junior && Junior->alive && Session->VoiceOrderRelays.Num() < 4)
        Session->VoiceOrderRelays.Add({Event, Junior->regiment, Now + Duration + .22, Clip != nullptr});
}

void ARegimentBattleField::UpdateVoiceOrderRelays()
{
    if (Session->VoiceOrderRelays.IsEmpty())
        return;
    const auto& World = Session->Simulation;
    if (IsBattlePaused() || World.outcome != battle::BattleOutcome::Running)
    {
        Session->VoiceOrderRelays.Reset();
        return;
    }
    const double Now = FPlatformTime::Seconds();
    Session->VoiceOrderRelays.RemoveAll([&](const FRegimentBattleSession::FVoiceOrderRelay& Relay)
    {
        if (Relay.Accepted.source != World.controlled)
            return true;
        if (Now < Relay.DueAt)
            return false;
        if (Now <= Relay.DueAt + .75)
            if (const auto* Speaker = RegimentVoiceOrders::RelaySpeaker(World, Relay.Accepted, Relay.OriginalJuniorRegiment))
            {
                const FVector Mouth = Session->WorldLocation(Speaker->pose.position, GetBattleOrigin()) +
                    FVector(0., 0., Speaker->troop == battle::UnitTroop::Mounted ? 205. : 146.);
                Session->Audio.PlayOfficerCall(*GetWorld(), Mouth, Speaker->id.value, World.tick,
                    Relay.Accepted.officer_order, true, Relay.bAllowSpeech);
                if (auto& Receipt = Session->VoiceOrderReceipt; Receipt && Receipt->Event == Relay.Accepted.id)
                {
                    Receipt->bRelayed = true;
                    Receipt->ExpiresAt = Now + 2.5;
                }
            }
        return true;
    });
}

void ARegimentBattleField::ToggleOfficerView()
{
    if (!OfficerHudState.bActive || OfficerHudState.bPlanning || PreparedSpell || (Session && Session->Station))
        return;
    auto& Settings = RegimentOfficerSettings();
    Settings.SetFirstPerson(!Settings.IsFirstPerson());
    SaveRegimentOfficerSettings();
    OfficerCameraPitch = RegimentOfficerView::Pitch(OfficerCameraPitch, Settings.IsFirstPerson());
    if (OfficerHudState.bMagicCircle && !Settings.IsFirstPerson())
    {
        OfficerCameraPitch = FMath::Min(OfficerCameraPitch, MagicCircleCameraPitch);
        OfficerCameraDistance = FMath::Max(OfficerCameraDistance, MagicCircleCameraDistance);
        OfficerCameraZoom = FMath::Max(OfficerCameraZoom, MagicCircleCameraDistance);
    }
    ClearOfficerDirectInput();
    bOfficerPresentationDirty = true;
}

bool ARegimentBattleField::CanDirectControlOfficer() const
{
    return Session && Session->Simulation.outcome == battle::BattleOutcome::Running &&
        !OfficerCommandsOpen() && OfficerHudState.MagicPicker == ERegimentMagicPicker::Closed &&
        !Session->PlotOrder && !PreparedSpell && !IsBattlePaused();
}

const battle::RegimentStandardState* ARegimentBattleField::StandardPickupTarget() const
{
    if (!Session || !Session->Simulation.controlled || Session->IsOpening() || IsChoosingOfficer() ||
        IsBattlePaused() || Session->Simulation.outcome != battle::BattleOutcome::Running ||
        OfficerHudState.MagicPicker != ERegimentMagicPicker::Closed || Session->PlotOrder || PreparedSpell ||
        Session->Ladder || Session->IsScriptedPerf() || bSmokeRun ||
        (Mission && (Mission->bSmoke || Mission->IsBattleReportOpen())))
        return nullptr;
    const auto& World = Session->Simulation;
    const auto Bearer = Session->MissionProgress
        ? battle::NearbyStandardPickup(World, World.controlled, [](battle::RegimentId OwnerId, const void* Context)
        {
            return static_cast<const FRegimentBattleSession*>(Context)->IsCrisisRegimentVisible(OwnerId);
        }, Session.Get())
        : battle::NearbyStandardPickup(World, World.controlled);
    if (!Bearer)
        return nullptr;
    if (std::ranges::any_of(Session->VisibleCommands(), [](const auto& Entry)
        { return ChangesControlledUnit(Entry) || Entry.command.kind == battle::CommandKind::PickUpStandard; }))
        return nullptr;
    const auto Standards = battle::RegimentStandards(World);
    const auto It = std::ranges::lower_bound(Standards, *Bearer, {}, &battle::RegimentStandardState::original_bearer);
    return It != Standards.end() && It->original_bearer == *Bearer ? &*It : nullptr;
}

FRegimentStandardPickupOffer ARegimentBattleField::GetStandardPickupOffer() const
{
    const auto* Target = StandardPickupTarget();
    if (!Target)
        return {};
    const auto& World = Session->Simulation;
    const auto* OwnerRegiment = battle::FindRegiment(World, Target->owner);
    const auto* Actor = battle::FindUnit(World, World.controlled);
    if (!OwnerRegiment || !Actor)
        return {};
    const int32 Team = battle::UnitTeam(World, *Actor);
    const auto Label = Team == Target->owner_team && Target->capturing_team
        ? LOCTEXT("ReturnStandard", "Вернуть знамя · {0}")
        : Team != Target->owner_team && Target->capturing_team != Team
            ? LOCTEXT("CaptureStandard", "Захватить знамя · {0}")
            : LOCTEXT("LiftStandard", "Поднять знамя · {0}");
    return {Actor->id.value, Target->original_bearer.value, FText::Format(Label, RegimentName(*OwnerRegiment))};
}

bool ARegimentBattleField::IsStandardPickupCursorVisible() const
{
    const auto* Controller = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    return Controller && Controller->bShowMouseCursor;
}

void ARegimentBattleField::ClickStandardPickup(uint64 ExpectedActor, uint64 ExpectedBearer)
{
    if (ExpectedActor && ExpectedBearer && IsStandardPickupCursorVisible())
        QueueStandardPickup(ExpectedActor, ExpectedBearer);
}

void ARegimentBattleField::QueueStandardPickup(uint64 ExpectedActor, uint64 ExpectedBearer)
{
    if (const auto* Target = StandardPickupTarget())
    {
        if (ExpectedActor && (Session->Simulation.controlled.value != ExpectedActor ||
            Target->original_bearer.value != ExpectedBearer))
            return;
        battle::Command Command;
        Command.kind = battle::CommandKind::PickUpStandard;
        Command.unit = Session->Simulation.controlled;
        Command.target = Target->original_bearer;
        Command.regiment = Target->owner;
        Session->QueueCommand(Command);
    }
}

namespace
{
battle::MagicSchool UnitMagicSchool(const battle::World& World, battle::UnitId Unit)
{
    const auto Officer = std::ranges::find(World.officers, Unit, &battle::OfficerSpec::unit);
    return Officer == World.officers.end() ? battle::MagicSchool::None : Officer->magic_school;
}

battle::MagicSchool ControlledMagicSchool(const battle::World& World)
{
    return UnitMagicSchool(World, World.controlled);
}

bool SpellCasterBusy(const battle::World& World, battle::UnitId Caster)
{
    const auto Active = std::ranges::find(World.magic_casts, Caster, &battle::MagicCastState::caster);
    return Active != World.magic_casts.end() && (Active->due_tick || World.tick < Active->ready_tick);
}

bool HasSharedMagicMana(const battle::World& World, battle::UnitId Caster, battle::MagicSchool School)
{
    const auto Spells = battle::SpellsForSchool(School);
    const auto CircleSpell = std::ranges::find_if(Spells, [](battle::SpellKind Spell)
    {
        const auto* Book = battle::FindBookSpell(Spell);
        return Book && Book->circle_only;
    });
    // The core's unboosted preview of a circle-only spell uses the same circle check as its mana pool.
    return CircleSpell != Spells.end() && battle::PreviewSpellCast(World, Caster, *CircleSpell).boost_valid;
}

bool IsMagicCasterTempted(const battle::World& World, battle::UnitId Caster)
{
    return std::ranges::any_of(World.magic_effects, [Caster](const battle::MagicEffectState& Effect)
    {
        return Effect.unit == Caster && Effect.spell == battle::SpellKind::BookGraveTemptation && Effect.result < 0;
    });
}

FText MagicCasterStatus(const battle::World& World, battle::UnitId Caster)
{
    if (IsMagicCasterTempted(World, Caster))
        return LOCTEXT("MagicCasterTemptedStatus", "Под действием «Искушения»");
    const auto Cast = std::ranges::find(World.magic_casts, Caster, &battle::MagicCastState::caster);
    const auto Remaining = [&](battle::Tick Deadline)
    {
        FNumberFormattingOptions Format;
        Format.SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
        return FText::AsNumber(double(Deadline - World.tick) * FRegimentBattlePlayback::StepSeconds, &Format);
    };
    if (Cast != World.magic_casts.end() && Cast->due_tick > World.tick)
        return FText::Format(LOCTEXT("MagicCasterCasting", "Произнесение · {0} с"), Remaining(Cast->due_tick));
    if (Cast != World.magic_casts.end() && Cast->ready_tick > World.tick)
        return FText::Format(LOCTEXT("MagicCasterRecovery", "Восстановление · {0} с"), Remaining(Cast->ready_tick));
    return LOCTEXT("MagicCasterReady", "Готов к заклинанию");
}

const battle::UnitState* SpellCaster(const battle::World& World, TOptional<battle::MagicSchool> School,
    TOptional<battle::SpellKind> Spell = {})
{
    const auto Match = [&](battle::UnitId Id) -> const battle::UnitState*
    {
        return (!School || UnitMagicSchool(World, Id) == *School) &&
            (!Spell || battle::HasSpellSchool(World, Id, *Spell)) && battle::CanDirectSpellCaster(World, Id)
            ? battle::FindUnit(World, Id) : nullptr;
    };
    const auto IsReady = [&](const battle::UnitState& Unit)
    {
        if (!Spell)
            return true;
        const auto Preview = battle::PreviewSpellCast(World, Unit.id, *Spell);
        return !SpellCasterBusy(World, Unit.id) && Preview.boost_valid && Preview.mana >= Preview.mana_cost;
    };
    const auto* Preferred = Match(World.controlled);
    if (Preferred && IsReady(*Preferred))
        return Preferred;
    for (const auto Member : battle::MagicCircleRoster(World, World.controlled))
    {
        const auto* Candidate = Match(Member);
        if (!Candidate)
            continue;
        if (IsReady(*Candidate))
            return Candidate;
        if (!Preferred)
            Preferred = Candidate;
    }
    return Preferred;
}

FText MagicSpellName(battle::SpellKind Spell)
{
    if (const auto* Card = battle::FindBookSpell(Spell))
        return FText::FromString(FString(UTF8_TO_TCHAR(std::string(Card->name).c_str())));
    switch (Spell)
    {
    case battle::SpellKind::Ward: return LOCTEXT("SpellWard", "Медный заслон");
    case battle::SpellKind::Mend: return LOCTEXT("SpellMend", "Шов рассвета");
    case battle::SpellKind::Dread: return LOCTEXT("SpellDread", "Холод могилы");
    case battle::SpellKind::Wither: return LOCTEXT("SpellWither", "Пепельная порча");
    case battle::SpellKind::GraveRaise: return LOCTEXT("SpellGraveRaise", "Возвращение легионера");
    case battle::SpellKind::GraveGloom: return LOCTEXT("SpellGraveGloom", "Тоска могил");
    case battle::SpellKind::GraveSurge: return LOCTEXT("SpellGraveSurge", "Порыв тьмы");
    case battle::SpellKind::FireBolt: return LOCTEXT("SpellFireBolt", "Огненный шар");
    case battle::SpellKind::FireRing: return LOCTEXT("SpellFireRing", "Кольцо пламени");
    case battle::SpellKind::FireEdge: return LOCTEXT("SpellFireEdge", "Пламенный клинок");
    case battle::SpellKind::NatureSnare: return LOCTEXT("SpellNatureSnare", "Цепкая трава");
    case battle::SpellKind::NatureBark: return LOCTEXT("SpellNatureBark", "Древесная кожа");
    case battle::SpellKind::NatureBear: return LOCTEXT("SpellNatureBear", "Медвежья стойка");
    default: return FText::GetEmpty();
    }
}

FText MagicRange(float Range)
{
    return Range >= 10000.f ? LOCTEXT("MagicUnlimited", "∞")
        : FText::Format(LOCTEXT("MagicMetres", "{0} м"), FText::AsNumber(Range));
}

FText FireSpellEffect(battle::SpellKind Spell)
{
    using S = battle::SpellKind;
    switch (Spell)
    {
    case S::BookFireWall: return LOCTEXT("FireWallEffect", "Точка на земле · огонь обжигает при пересечении.");
    case S::FireBolt: return LOCTEXT("FireBoltEffect", "Враг · удар по ближнему ряду или герою.");
    case S::FireRing: return LOCTEXT("FireRingEffect", "Враг · до трёх ударов по ряду или герою.");
    case S::BookFireArmor: return LOCTEXT("FireArmorEffect", "Союзник · защита и ответный огонь вблизи.");
    case S::FireEdge: return LOCTEXT("FireEdgeEffect", "Союзник · сильнее удары в ближнем бою.");
    case S::BookFirePillar: return LOCTEXT("FirePillarEffect", "Только круг · удар по одной фигуре.");
    case S::BookFireLightImmunity: return LOCTEXT("FireImmunityEffect", "Союзник · выше устойчивость к магии.");
    case S::BookFireDispel: return LOCTEXT("FireDispelEffect", "Цель под чарами · попытка снять их.");
    case S::BookFireSerpent: return LOCTEXT("FireSerpentEffect", "Враг · огонь переходит на соседних врагов.");
    default: return {};
    }
}

FText MagicSpellHelp(battle::SpellKind Spell)
{
    using S = battle::SpellKind;
    switch (Spell)
    {
    case S::BookFireWall: case S::BookFireArmor: case S::BookFirePillar: case S::BookFireLightImmunity:
    case S::BookFireDispel: case S::BookFireSerpent: return FireSpellEffect(Spell);
    case S::BookTimeRift: return LOCTEXT("TimeRiftHelp", "Выберите вражеского мага во время произнесения. Дальность его заклинания уменьшается на 10 шагов.");
    case S::BookTimeLoop: return LOCTEXT("TimeLoopHelp", "Даёт союзной цели дополнительное действие: движение, выстрел или удар.");
    case S::BookTimeStasis: return LOCTEXT("TimeStasisHelp", "Останавливает действия в области и блокирует выстрелы через неё. Нельзя накрыть бойца в рукопашной.");
    case S::BookTimeGhostArrows: return LOCTEXT("TimeGhostArrowsHelp", "Позволяет стрелкам вести огонь навесом и из задних рядов без обычных штрафов.");
    case S::BookTimeSlow: return LOCTEXT("TimeSlowHelp", "Уменьшает подвижность цели. Действие повторных замедлений складывается.");
    case S::BookTimeWinds: return LOCTEXT("TimeWindsHelp", "До конца боя ослабляет рукопашный бой или стрельбу выбранного полка.");
    case S::BookTimeReturn: return LOCTEXT("TimeReturnHelp", "Временно возвращает павшего героя или чудовище на поле боя.");
    case S::BookTimeCorridor: return LOCTEXT("TimeCorridorHelp", "Временно скрывает союзный полк и возвращает его на прежнюю позицию.");
    default: break;
    }
    if (const auto* Card = battle::FindBookSpell(Spell); Card && Spell > battle::SpellKind::NatureBear)
    {
        using Action = battle::BookAction;
        FText Effect;
        switch (Card->action)
        {
        case Action::FrontHits: Effect = LOCTEXT("BookFrontHits", "Магический удар по передней шеренге."); break;
        case Action::SingleHit:
            Effect = Spell == battle::SpellKind::BookThunderLightning
                ? LOCTEXT("HelpThunderLightning", "Поражает выбранного бойца, героя или чудовище. Цель проверяет магическую устойчивость.")
                : LOCTEXT("BookSingleHit", "Поражает одного бойца или героя.");
            break;
        case Action::ChainHit: Effect = LOCTEXT("BookChainHit", "Переходит от поражённого бойца к ближайшему противнику."); break;
        case Action::Heal: Effect = LOCTEXT("BookHeal", "Восстанавливает здоровье выбранной цели."); break;
        case Action::Raise: Effect = LOCTEXT("BookRaise", "Возвращает недавно павшего скелета-командира в строй."); break;
        case Action::GiveMana: Effect = LOCTEXT("BookGiveMana", "Прибавляет к запасу маны заклинателя результат D20."); break;
        case Action::TakeMana: Effect = LOCTEXT("BookTakeMana", "Переносит часть маны выбранного заклинателя в ваш запас."); break;
        case Action::Dispel: Effect = LOCTEXT("BookDispel", "Снимает действующие чары с выбранной цели."); break;
        case Action::Barrier: Effect = LOCTEXT("BookBarrier", "Создаёт преграду в точке прицеливания."); break;
        case Action::Forest: Effect = LOCTEXT("BookForest", "В выбранной точке вырастает роща, закрывающая обзор."); break;
        case Action::DestroyStructure: Effect = LOCTEXT("BookDestroyStructure", "Со временем разрушает выбранную секцию укрепления."); break;
        case Action::Teleport: Effect = LOCTEXT("BookTeleport", "Переносит цель к точке, указанной взглядом."); break;
        case Action::Reflect: Effect = LOCTEXT("BookReflect", "Отражает входящие чары на подходящую цель."); break;
        case Action::Deflect: Effect = LOCTEXT("BookDeflect", "Перехватывает следующий каст выбранного мага."); break;
        case Action::Redirect: Effect = LOCTEXT("BookRedirect", "Переносит чары на другую допустимую цель."); break;
        case Action::Compel: Effect = LOCTEXT("BookCompel", "Вынуждает выбранного мага потратить ману и применить заклинание."); break;
        case Action::Control: Effect = LOCTEXT("BookControl", "Подавляет обычные действия цели и обращает её против своих."); break;
        case Action::MoveAway: Effect = LOCTEXT("BookMoveAway", "Заставляет вражеский полк отойти."); break;
        case Action::DepleteAmmo: Effect = LOCTEXT("BookDepleteAmmo", "Лишает стрелков части их боевых возможностей."); break;
        case Action::Status: Effect = LOCTEXT("BookStatus", "Накладывает чары на цель."); break;
        }
        return FText::Format(Card->circle_only
            ? LOCTEXT("BookCircleSourcePage", "{0}\nКнига, стр. PDF {1} · пять союзных заклинателей в радиусе 14 м")
            : LOCTEXT("BookSourcePage", "{0}\nКнига, стр. PDF {1}"), Effect, FText::AsNumber(int32(Card->page)));
    }
    switch (Spell)
    {
    case battle::SpellKind::GraveRaise: return LOCTEXT("HelpGraveRaise", "Возвращает недавно павшего скелета в его полк при броске D20 до 13 включительно.");
    case battle::SpellKind::GraveGloom: return LOCTEXT("HelpGraveGloom", "Снижает боевой дух вражеского полка.");
    case battle::SpellKind::GraveSurge: return LOCTEXT("HelpGraveSurge", "Усиливает удары союзного полка ценой его защиты.");
    case battle::SpellKind::FireBolt: return LOCTEXT("HelpFireBolt", "Враг · поражает одного бойца ближайшего ряда или героя. Кольцо Власти даёт до двух попаданий с отдельными проверками устойчивости.");
    case battle::SpellKind::FireRing: return LOCTEXT("HelpFireRing", "Враг · поражает до трёх бойцов ближайшего ряда или до трёх раз героя. Кольцо Власти даёт до пяти попаданий с отдельными проверками устойчивости.");
    case battle::SpellKind::FireEdge: return LOCTEXT("HelpFireEdge", "Усиливает ближний бой союзного полка.");
    case battle::SpellKind::NatureSnare: return LOCTEXT("HelpNatureSnare", "Вдвое замедляет врага, если он провалил проверку устойчивости.");
    case battle::SpellKind::NatureBark: return LOCTEXT("HelpNatureBark", "Повышает защиту союзного полка.");
    case battle::SpellKind::NatureBear: return LOCTEXT("HelpNatureBear", "Усиливает удары и защиту союзного полка. На время действия полк остаётся на месте.");
    default: return FText::GetEmpty();
    }
}
}

FKey ARegimentBattleField::OfficerSpellShortcut(int32 SpellIndex)
{
    const FKey Keys[] = {EKeys::Z, EKeys::X, EKeys::C, EKeys::N, EKeys::Comma, EKeys::Period,
        EKeys::Slash, EKeys::Semicolon};
    if (SpellIndex < 0 || SpellIndex >= UE_ARRAY_COUNT(Keys))
        return {};
    const FKey& Key = Keys[SpellIndex];
    const auto& Bindings = RegimentOfficerSettings();
    for (int32 Action = 0; Action < FRegimentOfficerSettings::ActionCount; ++Action)
        if (Bindings.Key(ERegimentOfficerInputAction(Action)) == Key)
            return {};
    return Key;
}

FText ARegimentBattleField::GetOfficerSpellTargetPreview(int32 SpellIndex) const
{
    if (!Session || !OfficerHudState.bMage)
        return FText::GetEmpty();
    const auto& World = Session->Simulation;
    const auto School = SelectedMagicSchool.Get(ControlledMagicSchool(World));
    const auto Book = battle::SpellsForSchool(School);
    const int32 Index = OfficerHudState.bTimeSpellBook ? SpellIndex
        : OfficerHudState.MagicPage * FRegimentOfficerHudState::SpellsPerPage + SpellIndex;
    if (Index < 0 || size_t(Index) >= Book.size())
        return FText::GetEmpty();
    const auto* Caster = SpellCaster(World, School, Book[Index]);
    if (!Caster)
        return LOCTEXT("MagicNoCaster", "В круге нет доступного мага этой школы.");
    const auto* Profile = battle::FindSpellSpec(Book[Index]);
    return Profile && Profile->target == battle::SpellTarget::Self
        ? LOCTEXT("MagicTargetSelf", "Цель · сам заклинатель")
        : LOCTEXT("MagicMapTarget", "Цель выбирается на поле боя.");
}

void ARegimentBattleField::ChangeOfficerSpellPage(int32 Delta)
{
    auto& State = OfficerHudState;
    if (State.bMage && State.MagicPageCount > 1)
        State.MagicPage = FMath::Clamp(State.MagicPage + Delta, 0, State.MagicPageCount - 1);
}

void ARegimentBattleField::CastOfficerSpell(int32 SpellIndex)
{
    if (!Session || SpellIndex < 0 ||
        (!OfficerHudState.bTimeSpellBook && SpellIndex >= FRegimentOfficerHudState::SpellsPerPage))
        return;
    const auto& World = Session->Simulation;
    const auto Book = battle::SpellsForSchool(SelectedMagicSchool.Get(ControlledMagicSchool(World)));
    if (!OfficerHudState.bTimeSpellBook)
        SpellIndex += OfficerHudState.MagicPage * FRegimentOfficerHudState::SpellsPerPage;
    if (size_t(SpellIndex) < Book.size())
        SelectOfficerSpell(Book[SpellIndex]);
}

void ARegimentBattleField::SelectOfficerSpell(battle::SpellKind Spell)
{
    const auto* Profile = battle::FindSpellSpec(Spell);
    if (!Profile || !Session || Session->IsOpening() || !OfficerHudState.bActive ||
        Session->Simulation.outcome != battle::BattleOutcome::Running || !Session->Simulation.controlled ||
        IsChoosingOfficer() || Session->PlotOrder ||
        std::ranges::any_of(Session->VisibleCommands(), ChangesControlledUnit))
        return;

    ClearPreparedMagic();
    if (Profile->target == battle::SpellTarget::Self)
    {
        CloseMagicPicker();
        if (TryCastOfficerSpell(Spell))
            ShowOfficerNotice(FText::GetEmpty());
        return;
    }

    if (OfficerCommandsOpen())
        OfficerInput.ToggleCommands(false);
    if (const auto* Controller = GetWorld()->GetFirstPlayerController())
    {
        const auto Current = PlayerPresentationCamera(Controller, false);
        Session->SpellTargetCamera.Begin({Current.Location, Current.Rotation, Current.FieldOfView});
        if (const auto* Camera = OfficerCamera.Get())
        {
            const auto* View = Camera->GetCameraComponent();
            if (View->bOverrideAspectRatioAxisConstraint)
                Session->SpellTargetPersonalAspectConstraint = EAspectRatioAxisConstraint(View->AspectRatioAxisConstraint);
        }
        else if (const auto* Manager = Controller->PlayerCameraManager.Get())
        {
            const auto& Constraint = Manager->GetCameraCacheView().AspectRatioAxisConstraint;
            if (Constraint)
                Session->SpellTargetPersonalAspectConstraint = EAspectRatioAxisConstraint(*Constraint);
        }
    }
    PreparedSpell = Spell;
    Session->SetSpellTargeting(true);
    OfficerHudState.PreparedMagic = MagicSpellName(Spell);
    OfficerHudState.PreparedSpellKind = Spell;
    OfficerHudState.PreparedOption = Spell == battle::SpellKind::BookTimeLoop
        ? battle::SpellOption::TimeLoopMelee : battle::SpellOption::Default;
    UpdatePreparedMagic();
    bOfficerPresentationDirty = true;
    CloseMagicPicker();
    ClearOfficerDirectInput();
    SetOfficerMouseCapture(false);
    ShowOfficerNotice(FText::GetEmpty());
}

void ARegimentBattleField::UpdatePreparedMagic()
{
    auto& State = OfficerHudState;
    if (!Session || !PreparedSpell)
        return;
    const auto& World = Session->Simulation;
    const auto Spell = *PreparedSpell;
    const auto* Profile = battle::FindSpellSpec(Spell);
    const auto* Caster = Profile ? SpellCaster(World, {}, Spell) : nullptr;
    if (!Caster)
        return;
    const bool bTime = Profile->school == battle::MagicSchool::Time;
    const auto PreviewAt = [&](int32 PowerMana, int32 RangeMana)
    {
        if (bTime && RangeMana > 0)
            return battle::PreviewSpellCast(World, Caster->id, Spell, battle::SpellBoost::Range, RangeMana);
        return battle::PreviewSpellCast(World, Caster->id, Spell,
            PowerMana ? battle::SpellBoost::Power : battle::SpellBoost::None, PowerMana, RangeMana);
    };
    const auto Preview = PreparedAreaExtraMana
        ? battle::PreviewSpellCast(World, Caster->id, Spell, PreparedAreaBoost, PreparedAreaExtraMana)
        : PreviewAt(PreparedPowerExtraMana, PreparedRangeExtraMana);
    const auto Power = PreviewAt(PreparedPowerExtraMana + Preview.minimum_power_mana, PreparedRangeExtraMana);
    const auto Range = PreviewAt(PreparedPowerExtraMana, PreparedRangeExtraMana + Preview.minimum_range_mana);
    State.PreparedPowerMana = Preview.minimum_power_mana;
    State.PreparedRangeMana = Preview.minimum_range_mana;
    State.PreparedAreaMana = Preview.minimum_area_mana;
    State.PreparedExtraMana = PreparedPowerExtraMana + PreparedRangeExtraMana + PreparedAreaExtraMana;
    const auto CanBoostArea = [&](battle::SpellBoost Boost)
    {
        if (State.bChoosingMagicDestination || State.PreparedAreaMana == 0)
            return false;
        const auto Next = battle::PreviewSpellCast(World, Caster->id, Spell, Boost,
            (PreparedAreaBoost == Boost ? PreparedAreaExtraMana : 0) + State.PreparedAreaMana);
        return Next.boost_valid && Next.mana >= Next.mana_cost;
    };
    State.bCanBoostLength = CanBoostArea(battle::SpellBoost::AreaLength);
    State.bCanBoostWidth = CanBoostArea(battle::SpellBoost::AreaWidth);
    State.bCanBoostPower = !State.bChoosingMagicDestination && State.PreparedPowerMana > 0 &&
        Power.boost_valid && Power.mana >= Power.mana_cost;
    State.bCanBoostRange = !State.bChoosingMagicDestination && State.PreparedRangeMana > 0 &&
        Range.boost_valid && Range.mana >= Range.mana_cost;
    State.bCanCastOnSelf = !State.bChoosingMagicDestination &&
        RegimentTacticalSpellSelfTarget(World, *Caster, Spell,
            PreparedPowerExtraMana ? battle::SpellBoost::Power :
                bTime && PreparedRangeExtraMana ? battle::SpellBoost::Range : battle::SpellBoost::None,
            PreparedPowerExtraMana + (bTime ? PreparedRangeExtraMana : 0),
            bTime ? 0 : PreparedRangeExtraMana, State.PreparedOption).has_value();
    State.PreparedMagicDetails = FText::Format(
        LOCTEXT("PreparedMagicDetails", "Мана {0} · Дальность {1}"),
        FText::AsNumber(Preview.mana_cost), MagicRange(Preview.range_m));
    if (const auto Effect = FireSpellEffect(Spell); !Effect.IsEmpty())
        State.PreparedMagicDetails = FText::Format(LOCTEXT("PreparedFireTarget", "{0}\n{1}"),
            State.PreparedMagicDetails, Effect);
    if (Preview.power_ring)
        State.PreparedMagicDetails = FText::Format(LOCTEXT("PreparedPowerRing", "{0} · Кольцо Власти"),
            State.PreparedMagicDetails);
    if (Preview.area_length_m > 0.f)
        State.PreparedMagicDetails = FText::Format(LOCTEXT("TimeStasisDimensions", "{0} · {1} × {2} м"),
            State.PreparedMagicDetails, FText::AsNumber(Preview.area_length_m), FText::AsNumber(Preview.area_width_m));
    if (PreparedPowerExtraMana > 0)
    {
        const auto Base = battle::PreviewSpellCast(World, Caster->id, Spell);
        State.PreparedMagicDetails = FText::Format(LOCTEXT("PreparedMagicPower", "{0} · Сила +{1}"),
            State.PreparedMagicDetails, FText::AsNumber(Preview.power - Base.power));
    }
}

void ARegimentBattleField::AdjustPreparedMagicBoost(battle::SpellBoost Boost)
{
    if (!PreparedSpell || OfficerHudState.bChoosingMagicDestination)
        return;
    UpdatePreparedMagic();
    const auto& State = OfficerHudState;
    if (Boost == battle::SpellBoost::None)
    {
        PreparedPowerExtraMana = 0;
        PreparedRangeExtraMana = 0;
        PreparedAreaExtraMana = 0;
        PreparedAreaBoost = battle::SpellBoost::None;
    }
    else if ((Boost == battle::SpellBoost::AreaLength && State.bCanBoostLength) ||
        (Boost == battle::SpellBoost::AreaWidth && State.bCanBoostWidth))
    {
        if (Boost != PreparedAreaBoost)
            PreparedAreaExtraMana = 0;
        PreparedAreaBoost = Boost;
        PreparedAreaExtraMana += State.PreparedAreaMana;
    }
    else if (Boost == battle::SpellBoost::Power && State.bCanBoostPower)
        PreparedPowerExtraMana += State.PreparedPowerMana;
    else if (Boost == battle::SpellBoost::Range && State.bCanBoostRange)
        PreparedRangeExtraMana += State.PreparedRangeMana;
    UpdatePreparedMagic();
}

void ARegimentBattleField::ChoosePreparedTimeOption(battle::SpellOption Option)
{
    using S = battle::SpellKind;
    using O = battle::SpellOption;
    if (!PreparedSpell)
        return;
    if ((*PreparedSpell == S::BookTimeLoop && (Option == O::TimeLoopMove || Option == O::TimeLoopRanged || Option == O::TimeLoopMelee)) ||
        (*PreparedSpell == S::BookTimeWinds && (Option == O::Default || Option == O::TimeWindsRanged)))
    {
        OfficerHudState.PreparedOption = Option;
        UpdatePreparedMagic();
    }
}

void ARegimentBattleField::CastPreparedMagicOnSelf()
{
    if (!PreparedSpell || !OfficerHudState.bCanCastOnSelf)
        return;
    if (TryCastOfficerSpell(*PreparedSpell, nullptr, true))
    {
        ClearPreparedMagic();
        ShowOfficerNotice(FText::GetEmpty());
        SetOfficerMouseCapture(CanDirectControlOfficer());
    }
}

bool ARegimentBattleField::TryCastOfficerSpell(battle::SpellKind Spell, const APlayerController* TacticalController,
    bool bExplicitSelf)
{
    if (!Session || Session->IsOpening() || !Mission || Mission->GetPreset().Era.Id != TEXT("magical_medieval") ||
        IsChoosingOfficer() || Session->PlotOrder || OfficerHudState.MagicPicker != ERegimentMagicPicker::Closed)
        return false;
    const auto& World = Session->Simulation;
    if (World.outcome != battle::BattleOutcome::Running || !World.controlled ||
        PossessedOfficer != World.controlled.value ||
        std::ranges::any_of(Session->VisibleCommands(), ChangesControlledUnit))
        return false;
    const auto* Profile = battle::FindSpellSpec(Spell);
    if (!Profile)
        return false;
    const auto* Caster = SpellCaster(World, {}, Spell);
    if (!Caster)
    {
        ShowOfficerNotice(LOCTEXT("MagicNoCasterNotice", "Маг этой школы выбыл или отошёл от круга."));
        return false;
    }
    if (IsBattlePaused())
    {
        ShowOfficerNotice(LOCTEXT("MagicPaused", "Возобновите бой, чтобы произнести заклинание."));
        return false;
    }
    if (IsMagicCasterTempted(World, Caster->id))
    {
        ShowOfficerNotice(LOCTEXT("MagicCasterTemptedNotice", "Маг под действием «Искушения» и не может произнести заклинание. Выберите другую школу."));
        return false;
    }
    if (SpellCasterBusy(World, Caster->id) ||
        std::ranges::any_of(World.magic_casts, [&](const auto& Cast)
        {
            return !Cast.automatic && Cast.due_tick && battle::CanDirectSpellCaster(World, Cast.caster);
        }) ||
        std::ranges::any_of(Session->VisibleCommands(), [](const auto& Entry)
        {
            return Entry.command.kind == battle::CommandKind::CastSpell;
        }))
    {
        ShowOfficerNotice(LOCTEXT("MagicBusy", "Маг ещё занят предыдущим заклинанием."));
        return false;
    }
    const bool bTime = Profile->school == battle::MagicSchool::Time;
    const auto Boost = PreparedAreaExtraMana ? PreparedAreaBoost
        : PreparedPowerExtraMana ? battle::SpellBoost::Power
        : bTime && PreparedRangeExtraMana ? battle::SpellBoost::Range : battle::SpellBoost::None;
    const int32 ExtraMana = PreparedAreaExtraMana + PreparedPowerExtraMana + (bTime ? PreparedRangeExtraMana : 0);
    const int32 RangeMana = bTime ? 0 : PreparedRangeExtraMana;
    const auto Preview = battle::PreviewSpellCast(World, Caster->id, Spell, Boost, ExtraMana, RangeMana);
    if (!Preview.boost_valid || Preview.mana < Preview.mana_cost)
    {
        const auto* Card = battle::FindBookSpell(Spell);
        ShowOfficerNotice(Card && Card->circle_only
            ? FText::Format(LOCTEXT("MagicCircleRequirement", "Нужны пять магов в круге и {0} общей маны."),
                FText::AsNumber(Preview.mana_cost))
            : FText::Format(LOCTEXT("MagicInsufficientMana", "Не хватает маны. Нужно {0}."),
                FText::AsNumber(Preview.mana_cost)));
        return false;
    }
    std::optional<battle::Command> Target;
    if (Profile->target == battle::SpellTarget::Self || bExplicitSelf)
        Target = RegimentTacticalSpellSelfTarget(World, *Caster, Spell, Boost, ExtraMana,
            RangeMana, OfficerHudState.PreparedOption);
    else if (TacticalController)
    {
        FVector RayOrigin, Ray;
        if (!TacticalController->DeprojectMousePositionToWorld(RayOrigin, Ray))
            return false;

        const auto Current = PlayerPresentationCamera(TacticalController, false);
        const FRegimentView View{Current.Location, Current.Rotation, Current.FieldOfView};
        const auto Origin = GetBattleOrigin();
        const auto Ground = Session->PickGround(RayOrigin, Ray, Origin);
        const bool bRequiresFigure = Spell == battle::SpellKind::BookThunderLightning;
        const bool bChoosingDestination = !bRequiresFigure && Session->SpellDestinationTarget.has_value();
        const auto* Figure = bChoosingDestination ? nullptr : RegimentSpellTargetFigureRay(
            World, Spell, RayOrigin, Ray, Ground,
            [&](battle::Vec3 Point) { return Session->WorldLocation(Point, Origin); },
            [&](const battle::UnitState& Unit) { return Session->FallenDragonBounds(Unit, Origin); });
        if (Figure)
            Target = RegimentTacticalSpellTarget(World, *Caster, Spell, Figure->pose.position, 0.f, 0,
                Boost, ExtraMana, RangeMana, Figure->id, OfficerHudState.PreparedOption);
        else if (Ground && !bRequiresFigure)
        {
            const auto Field = Mission->GetPreset().Field;
            const auto Bounds = World.scenario.field_bounds.value_or(
                battle::TerrainFieldBounds{Field.HalfWidth(), Field.HalfHeight()});
            int32 Width = 0, Height = 0;
            TacticalController->GetViewportSize(Width, Height);
            if (const auto Cursor = RegimentSpellTargetCursor(*Ground, Origin, Bounds, View, Width))
            {
                const battle::Vec3 Point{float(Cursor->X), float(Cursor->Y), 0.f};
                if (bChoosingDestination)
                    Target = RegimentTacticalSpellDestination(World, *Caster, *Session->SpellDestinationTarget, Point);
                else
                {
                    const uint32 Segment = Profile->target == battle::SpellTarget::Structure
                        ? RegimentSiegePresentation::PointedSegment(World, Origin, RayOrigin, Ray) : 0;
                    constexpr double PickPixels = 5.0;
                    const float Radius = float(FMath::Clamp(
                        PickPixels * RegimentSpellTargetMetersPerPixel(*Ground, View, Width), .7, 3.0));
                    Target = RegimentTacticalSpellTarget(World, *Caster, Spell, Point, Radius, Segment,
                        Boost, ExtraMana, RangeMana, {}, OfficerHudState.PreparedOption);
                }
            }
        }
    }
    if (!Target)
    {
        ShowOfficerNotice(FText::Format(LOCTEXT("MagicAimUnavailable", "{0} · нет подходящей цели. Дальность · {1}"),
            MagicSpellName(Spell), MagicRange(Preview.range_m)));
        return false;
    }
    if (const auto* Book = battle::FindBookSpell(Spell);
        Book && Book->action == battle::BookAction::Teleport && !Session->SpellDestinationTarget)
    {
        Session->SpellDestinationTarget = *Target;
        OfficerHudState.bChoosingMagicDestination = true;
        OfficerHudState.bChoosingMagicDirection = Spell == battle::SpellKind::BookGraveDemonPortal;
        UpdatePreparedMagic();
        ShowOfficerNotice(FText::GetEmpty());
        return false;
    }
    Session->QueueCommand(*Target);
    Session->PendingMagicResultCaster = Caster->id;
    Session->PendingMagicResultDeadline = World.tick + battle::MagicWindupTicks + 2 +
        (Spell == battle::SpellKind::BookGraveWingedDemon ? battle::WingedDemonContactDelayTicks : 0);
    return true;
}

void ARegimentBattleField::RefreshMagicPicker(ERegimentMagicPicker Mode, bool bSkipSingleSchool)
{
    auto& State = OfficerHudState;
    ++State.MagicPickerRevision;
    State.MagicPickerEntries.Reset();
    MagicPickerSchools.Reset();
    MagicPickerSpells.Reset();
    const auto& World = Session->Simulation;
    if (Mode != ERegimentMagicPicker::Recent)
    {
        const auto AddSchool = [&](battle::UnitId Id)
        {
            const auto School = UnitMagicSchool(World, Id);
            if (MagicPickerSchools.Contains(School) || battle::SpellsForSchool(School).empty() ||
                !battle::CanDirectSpellCaster(World, Id))
                return;
            MagicPickerSchools.Add(School);
            State.MagicPickerEntries.Add({MagicSchoolName(School), MagicCasterStatus(World, Id)});
        };
        AddSchool(World.controlled);
        for (const auto Member : battle::MagicCircleRoster(World, World.controlled))
            AddSchool(Member);
    }
    if (Mode == ERegimentMagicPicker::Schools && bSkipSingleSchool && MagicPickerSchools.Num() == 1)
    {
        SelectedMagicSchool = MagicPickerSchools[0];
        State.MagicPage = 0;
        Mode = ERegimentMagicPicker::Spells;
    }
    State.MagicPicker = Mode;
    State.bMagicPickerCanGoBack = Mode == ERegimentMagicPicker::Spells && MagicPickerSchools.Num() > 1;
    if (Mode == ERegimentMagicPicker::Schools)
    {
        State.MagicPickerTitle = State.bMagicCircle
            ? MagicCircleName(ControlledMagicSchool(World)) : LOCTEXT("ChooseMagicSchool", "Школы магии");
        return;
    }

    State.MagicPickerEntries.Reset();
    const auto School = SelectedMagicSchool.Get(ControlledMagicSchool(World));
    State.MagicPickerTitle = Mode == ERegimentMagicPicker::Recent
        ? LOCTEXT("RecentMagic", "Недавние заклинания") : MagicSchoolName(School);
    const bool bSharedMana = State.bMagicCircle && HasSharedMagicMana(World, World.controlled, ControlledMagicSchool(World));
    const auto AddSpell = [&](battle::SpellKind Spell)
    {
        const auto* Profile = battle::FindSpellSpec(Spell);
        if (!Profile)
            return;
        const auto* Caster = SpellCaster(World, Mode == ERegimentMagicPicker::Recent
            ? TOptional<battle::MagicSchool>{} : TOptional<battle::MagicSchool>{School}, Spell);
        if (!Caster)
            return;
        const auto Preview = battle::PreviewSpellCast(World, Caster->id, Spell);
        const auto Price = FText::Format(bSharedMana
            ? LOCTEXT("SpellChoiceCirclePrice", "Мана кольца {0} · {1}")
            : LOCTEXT("SpellChoicePrice", "Мана {0} · {1}"),
            FText::AsNumber(Preview.mana_cost), MagicRange(Preview.range_m));
        FText Cost = Price;
        if (Profile->school == battle::MagicSchool::Fire)
        {
            if (const auto* Card = battle::FindBookSpell(Spell); Card && Card->circle_only && !Preview.boost_valid)
                Cost = FText::Format(LOCTEXT("PickerCircleNeeded", "{0} · нужен круг"), Price);
            else if (Preview.mana < Preview.mana_cost)
                Cost = FText::Format(LOCTEXT("PickerManaNeeded", "{0} · не хватает маны"), Price);
        }
        MagicPickerSpells.Add(Spell);
        State.MagicPickerEntries.Add({MagicSpellName(Spell),
            FText::Format(LOCTEXT("MagicPickerSpellEffect", "{0}\n{1}"), Cost, MagicSpellHelp(Spell))});
    };
    if (Mode == ERegimentMagicPicker::Recent)
    {
        for (const auto Spell : RecentMagicSpells)
        {
            AddSpell(Spell);
            if (MagicPickerSpells.Num() == RecentMagicLimit)
                break;
        }
    }
    else
    {
        for (const auto Spell : battle::SpellsForSchool(School))
            AddSpell(Spell);
    }
}

void ARegimentBattleField::ToggleMagicPicker(bool bRecent)
{
    if (!Session || !OfficerHudState.bActive || !OfficerHudState.bMage ||
        IsChoosingOfficer() || Session->PlotOrder || Session->Simulation.outcome != battle::BattleOutcome::Running)
        return;
    const auto Current = OfficerHudState.MagicPicker;
    if ((bRecent && Current == ERegimentMagicPicker::Recent) ||
        (!bRecent && (Current == ERegimentMagicPicker::Schools || Current == ERegimentMagicPicker::Spells)))
    {
        CloseMagicPicker();
        return;
    }
    if (OfficerCommandsOpen())
        OfficerInput.ToggleCommands(false);
    ClearPreparedMagic();
    ClearOfficerDirectInput();
    RefreshMagicPicker(bRecent ? ERegimentMagicPicker::Recent : ERegimentMagicPicker::Schools, !bRecent);
    SetOfficerMouseCapture(false);
}

void ARegimentBattleField::ChooseMagicPickerEntry(int32 Index)
{
    if (!Session)
        return;
    const auto Mode = OfficerHudState.MagicPicker;
    const auto& World = Session->Simulation;
    if (Mode == ERegimentMagicPicker::Schools && MagicPickerSchools.IsValidIndex(Index))
    {
        const auto School = MagicPickerSchools[Index];
        if (!SpellCaster(World, School))
        {
            RefreshMagicPicker(Mode);
            return;
        }
        SelectedMagicSchool = School;
        OfficerHudState.MagicPage = 0;
        RefreshMagicPicker(ERegimentMagicPicker::Spells);
    }
    else if ((Mode == ERegimentMagicPicker::Spells || Mode == ERegimentMagicPicker::Recent) &&
        MagicPickerSpells.IsValidIndex(Index))
    {
        const auto Spell = MagicPickerSpells[Index];
        const auto* Caster = SpellCaster(World, {}, Spell);
        if (!Caster)
        {
            RefreshMagicPicker(Mode);
            return;
        }
        const auto School = UnitMagicSchool(World, Caster->id);
        SelectedMagicSchool = School;
        const auto Book = battle::SpellsForSchool(School);
        OfficerHudState.MagicPage = int32(std::ranges::find(Book, Spell) - Book.begin()) /
            FRegimentOfficerHudState::SpellsPerPage;
        SelectOfficerSpell(Spell);
    }
}

void ARegimentBattleField::BackMagicPicker()
{
    if (Session && OfficerHudState.bMagicPickerCanGoBack)
        RefreshMagicPicker(ERegimentMagicPicker::Schools);
    else
        CloseMagicPicker();
}

void ARegimentBattleField::CloseMagicPicker()
{
    if (OfficerHudState.MagicPicker == ERegimentMagicPicker::Closed)
        return;
    OfficerHudState.MagicPicker = ERegimentMagicPicker::Closed;
    OfficerHudState.bMagicPickerCanGoBack = false;
    ++OfficerHudState.MagicPickerRevision;
    OfficerHudState.MagicPickerEntries.Reset();
    MagicPickerSchools.Reset();
    MagicPickerSpells.Reset();
    ClearOfficerDirectInput();
    SetOfficerMouseCapture(Session && Session->Simulation.controlled && CanDirectControlOfficer());
}

void ARegimentBattleField::ClearPreparedMagic()
{
    bOfficerPresentationDirty |= PreparedSpell.IsSet();
    PreparedSpell.Reset();
    if (Session)
    {
        Session->SpellDestinationTarget.reset();
        Session->SpellTargetCamera.Reset();
        Session->SpellTargetPersonalAspectConstraint.Reset();
        Session->SetSpellTargeting(false);
        Session->SpellTargetWheel = 0.f;
        Session->SpellTargetMovement = FVector2D::ZeroVector;
    }
    PreparedPowerExtraMana = 0;
    PreparedRangeExtraMana = 0;
    OfficerHudState.PreparedMagic = FText::GetEmpty();
    OfficerHudState.PreparedMagicDetails = FText::GetEmpty();
    OfficerHudState.bCanCastOnSelf = false;
    OfficerHudState.bCanBoostPower = false;
    OfficerHudState.bCanBoostRange = false;
    OfficerHudState.PreparedPowerMana = 0;
    OfficerHudState.PreparedRangeMana = 0;
    OfficerHudState.PreparedExtraMana = 0;
    OfficerHudState.PreparedAreaMana = 0;
    OfficerHudState.bCanBoostLength = OfficerHudState.bCanBoostWidth = false;
    OfficerHudState.PreparedSpellKind = {};
    OfficerHudState.PreparedOption = {};
    PreparedAreaExtraMana = 0;
    PreparedAreaBoost = {};
    OfficerHudState.bChoosingMagicDestination = false;
    OfficerHudState.bChoosingMagicDirection = false;
}

void ARegimentBattleField::ClearOfficerDirectInput()
{
    OfficerMotionTap = FIntVector(0, 0, 0);
    bOfficerRunTap = false;
    OfficerInput.ClearActions();
    if (Session)
    {
        Session->bDragonBreathPressed = false;
        Session->PilotAltitudeKeys = {};
        SuspendPersonalOfficerInput();
    }
}

void ARegimentBattleField::SuspendPersonalOfficerInput()
{
    Session->PersonalInput.Suspend();
    Session->ParryFocus.Clear();
    Session->ParryContact.Clear();
    Session->OfficerImpactAt = -1.;
    Session->OfficerGuardContactAt = -1.;
    Session->OfficerGesture.Reset();
}

namespace
{
bool OfficerViewportFocused(const APlayerController* Controller)
{
    const auto* Player = Controller ? Controller->GetLocalPlayer() : nullptr;
    return Player && Player->ViewportClient && Player->ViewportClient->Viewport &&
        FSlateApplication::IsInitialized() && FSlateApplication::Get().IsActive() &&
        Player->ViewportClient->Viewport->HasFocus();
}
}

bool ARegimentBattleField::CanUsePersonalOfficerInput() const
{
    return CanUsePersonalOfficerInput(OfficerViewportFocused(GetWorld()->GetFirstPlayerController()));
}

bool ARegimentBattleField::CanUsePersonalOfficerInput(bool bViewportFocused) const
{
    return bViewportFocused && CanDirectControlOfficer() && !IsChoosingOfficer() && !Session->IsOpening() && !Session->Ladder &&
        !Session->IsScriptedPerf() && !bSmokeRun && !(Mission && (Mission->bSmoke || Mission->IsBattleReportOpen())) &&
        !std::ranges::any_of(Session->VisibleCommands(), ChangesControlledUnit);
}

void ARegimentBattleField::LeaveFieldGun()
{
    if (!Session || !Session->Station)
        return;
    OfficerCameraYaw = Session->BeforeStationYaw;
    OfficerCameraPitch = Session->BeforeStationPitch;
    Session->Station = Session->StationOfficer = {};
    Session->GunAim = {};
    Session->GunAimSeconds = 0.f;
    Session->ArtilleryLines.Reset();
    Session->ArtillerySector.Reset();
    OfficerHudState.bOperatingFieldGun = false;
    OfficerHudState.FieldGunAimPoint.Reset();
    OfficerHudState.FieldGunStatus = FText::GetEmpty();
    OfficerHudState.FieldGunDetails = FText::GetEmpty();
    OfficerHudState.FieldGunName = FText::GetEmpty();
    ClearOfficerDirectInput();
}

battle::ManualFieldGunAim ARegimentBattleField::ReadOfficerGunAim() const
{
    if (const auto* Camera = OfficerCamera.Get())
        return Session->AimFieldGun(Camera->GetActorLocation(), Camera->GetActorForwardVector(), GetBattleOrigin());
    return {};
}

void ARegimentBattleField::QueuePersonalOfficerActions(bool bDirect)
{
    const auto& World = Session->Simulation;
    if (!bDirect)
        SuspendPersonalOfficerInput();
    const auto Aim = Session->PersonalInput.NeedsGunAim() ? ReadOfficerGunAim() : battle::ManualFieldGunAim{};
    const auto Status = Session->PersonalInput.HasGuardInput()
        ? battle::InspectPersonalCombat(World, World.controlled) : battle::PersonalCombatStatus{};
    const auto AimYaw = OfficerCamera.IsValid()
        ? std::optional<float>(float(FMath::DegreesToRadians(OfficerCameraYaw))) : std::nullopt;
    for (const auto& Intent : Session->PersonalInput.TakeStep(World.controlled, GunOwnsPrimary(Aim),
        World.tick, Status, AimYaw))
    {
        if (!Intent.bGun)
            Session->QueueCommand(Intent.Command);
        else if (Aim.status == battle::ManualFieldGunStatus::Ready)
        {
            battle::Command Fire;
            Fire.kind = battle::CommandKind::FireFieldGun;
            Fire.unit = World.controlled;
            Fire.target = Aim.target;
            Fire.order.target_unit = Aim.gun;
            Session->QueueCommand(Fire);
        }
        else
            ShowOfficerNotice(FieldGunStatusText(Aim, World.tick));
    }
}

void ARegimentBattleField::QueueOfficerActions(float AimYaw, bool bDirect)
{
    const bool bBreathOnly = bDirect && Session->bDragonBreathPressed;
    Session->bDragonBreathPressed = false;
    const auto& World = Session->Simulation;
    const auto* Officer = battle::FindUnit(World, World.controlled);
    const auto* Regiment = Officer ? battle::FindRegiment(World, Officer->regiment) : nullptr;
    const bool bSoloFigure = Regiment && Regiment->autonomous_single_figure;
    const bool bDragon = Officer && Officer->dragon_body_wound_limit;
    if (bDirect && bSoloFigure)
        if (const auto* Controller = GetWorld()->GetFirstPlayerController())
            OfficerInput.RememberActions(Session->OfficerKeyHeld(*Controller,
                RegimentOfficerSettings().Key(ERegimentOfficerInputAction::Attack)), false, false);
    const auto Actions = OfficerInput.ConsumeActions(bDirect);
    if (Actions.bJump && !bDragon)
    {
        battle::Command Jump;
        Jump.kind = battle::CommandKind::JumpControlledUnit;
        Jump.unit = World.controlled;
        Session->QueueCommand(Jump);
    }
    if (Actions.bParry && !bDragon)
    {
        battle::Command Parry;
        Parry.kind = battle::CommandKind::ParryControlledUnit;
        Parry.unit = World.controlled;
        Parry.pose.yaw = AimYaw;
        Session->QueueCommand(Parry);
    }
    if (Actions.Attack != FRegimentOfficerInput::EAttack::None)
    {
        battle::Command Attack;
        Attack.kind = battle::CommandKind::AttackControlledUnit;
        Attack.unit = World.controlled;
        if (Actions.Attack == FRegimentOfficerInput::EAttack::Strike)
        {
            Attack.target = RegimentOfficerOrders::PersonalTarget(World, AimYaw, bBreathOnly, bDragon);
            if (bDragon && !Attack.target)
            {
                if (Officer->pose.position.z > battle::FlightHeight(battle::FlightAltitude::Low) + .05f)
                    ShowOfficerNotice(LOCTEXT("DragonAttackTooHigh", "Снизьтесь для атаки."));
                else if (bBreathOnly && !Officer->ammunition_remaining)
                    ShowOfficerNotice(LOCTEXT("DragonBreathEmpty", "Дыхание исчерпано."));
                else if (RegimentOfficerOrders::PersonalTarget(World, AimYaw, bBreathOnly))
                    ShowOfficerNotice(LOCTEXT("DragonAttackCooldown", "Восстановление после атаки."));
                else if (bBreathOnly && RegimentOfficerOrders::PersonalTarget(World, AimYaw))
                    ShowOfficerNotice(LOCTEXT("DragonBreathClawRange", "Цель близко. Атакуйте когтями или увеличьте дистанцию."));
                else
                    ShowOfficerNotice(LOCTEXT("DragonAttackNoTarget", "Наведитесь на противника в пределах досягаемости."));
            }
            if ((bDragon || bSoloFigure) && Attack.target &&
                std::abs(std::remainder(AimYaw - Officer->pose.yaw, 2.f * battle::Pi)) > .001f)
            {
                battle::Command Face;
                Face.kind = battle::CommandKind::FaceControlledUnit;
                Face.unit = World.controlled;
                Face.pose.yaw = AimYaw;
                Session->QueueCommand(Face);
            }
            if (!bDragon && !bSoloFigure && Officer && (!Officer->archer || Officer->dagger_drawn) && OfficerHudState.bAttackReady)
                Session->AttemptedMeleeWindup = FMath::Max<battle::Tick>(1, Officer->weapon.windup_ticks);
        }
        // An input release must clear the target even when the displayed state has yet to show the strike.
        if (Actions.Attack == FRegimentOfficerInput::EAttack::Clear || !bSoloFigure ||
            Attack.target != Officer->attack_target)
            Session->QueueCommand(Attack);
    }
}

void ARegimentBattleField::ProcessOfficerInput()
{
    auto* Controller = GetWorld()->GetFirstPlayerController();
    ProcessOfficerInput(Controller, RegimentOfficerSettings(), OfficerViewportFocused(Controller));
}

const TCHAR* RegimentSiegePotential::DeviceSourceLabel(EMode Mode, const battle::World& World,
    const battle::SiegePotentialPoint& Point)
{
    using namespace battle;
    using Kind = SiegePotentialKind;
    const bool bEquipment = Mode == EMode::Attack && Point.kind == Kind::Equipment;
    const bool bEntrance = Mode == EMode::Attack && Point.kind == Kind::Entrance;
    // Ordinary exterior pressure in DefensePosts is at most 80. The stronger posts come from active crossings.
    const bool bDefense = Mode == EMode::Defense && Point.kind == Kind::Threat && Point.value > 80.f;
    if ((!bEquipment && !bEntrance && !bDefense) || !World.scenario.fortress)
        return nullptr;

    const auto& Fort = *World.scenario.fortress;
    const auto Matches = [&](Vec3 Source) { return Distance(Point.position, Source) < .02f; };
    const auto MatchesDefense = [&](Vec3 Landing, Vec3 Inward)
    {
        // DefensePosts projects the landing to ground and places the marker inside the curtain.
        Landing.z = Fort.center.z;
        return Matches(Landing + Inward * (3.5f * (Fort.wall_half_thickness / .8f)));
    };

    bool bLadder = false;
    bool bRam = false;
    for (const auto& Device : World.siege_equipment)
    {
        if (bEquipment)
        {
            const bool bUnclaimed = Device.phase == SiegeEquipmentPhase::Parked && !Device.crew_regiment;
            const bool bWorking = Device.crew_regiment && Device.phase != SiegeEquipmentPhase::Parked &&
                Device.phase != SiegeEquipmentPhase::Emplaced && Device.phase != SiegeEquipmentPhase::Withdrawing &&
                (!Device.siege_segment || SiegeSegmentIntact(World, Device.siege_segment));
            if ((bUnclaimed || bWorking) && Matches(Device.pose.position))
            {
                bLadder |= Device.kind == SiegeEquipmentKind::Ladder;
                bRam |= Device.kind == SiegeEquipmentKind::Ram;
            }
        }
        else if (Device.kind == SiegeEquipmentKind::Ladder && Device.phase == SiegeEquipmentPhase::Emplaced &&
            (Device.outer_landing || SiegeSegmentIntact(World, Device.siege_segment)))
        {
            const auto Inward = Forward(Device.pose.yaw);
            const auto Landing = Device.outer_landing.value_or(Device.pose.position + Inward * SiegeExteriorLadderRunM);
            bLadder |= bEntrance ? Matches(Device.pose.position) : MatchesDefense(Landing, Inward);
        }
    }

    const bool bTower = !bEntrance && std::ranges::any_of(World.siege_towers, [&](const SiegeTowerState& Tower)
    {
        return bEquipment ? Tower.phase != SiegeTowerPhase::Destroyed && Matches(Tower.pose.position) :
            Tower.phase == SiegeTowerPhase::Deployed && Tower.remaining_hits &&
                MatchesDefense(Tower.landing, Forward(Tower.pose.yaw));
    });
    if (int(bLadder) + int(bRam) + int(bTower) != 1)
        return nullptr;
    if (bLadder)
        return bDefense ? TEXT("У лестницы") : TEXT("Лестница");
    if (bTower)
        return bDefense ? TEXT("У осадной башни") : TEXT("Осадная башня");
    return TEXT("Таран");
}

FString RegimentSiegePotential::GateRoofSourceLabel(EMode Mode, const std::vector<battle::SiegeGateRoofManning>& Gates,
    const battle::SiegePotentialPoint& Point)
{
    // A broken gate produces a maximum-strength Gatehouse source without a roof defense assignment.
    if (Mode != EMode::Defense || Point.kind != battle::SiegePotentialKind::Gatehouse || Point.value >= 100.f)
        return {};
    const battle::SiegeGateRoofManning* Closest = nullptr;
    float ClosestDistance = 0.f;
    for (const auto& Gate : Gates)
    {
        const float Distance = battle::Distance(Point.position, Gate.threshold);
        if (Distance <= Gate.shoulder_reach && (!Closest || Distance < ClosestDistance))
        {
            Closest = &Gate;
            ClosestDistance = Distance;
        }
    }
    return Closest ? FString::Printf(TEXT("Ворота · крыша %d/%d"), int32(Closest->occupants), int32(Closest->capacity)) : FString{};
}

FString RegimentSiegePotential::FClimbJam::Label() const
{
    const int32 Seconds = FMath::RoundToInt(LongestStallTicks * FRegimentBattlePlayback::StepSeconds);
    return FString::Printf(TEXT("%s · %d чел. · %d с"), bGoingUp ? TEXT("Подъём") : TEXT("Спуск"), Count, Seconds);
}

void RegimentSiegePotential::UpdateJamMarkers(FView& View, const battle::World& World,
    TFunctionRef<FVector(const battle::Vec3&)> WorldLocation)
{
    View.JamMarkers.Reset();
    if (View.Mode == EMode::Off || !World.scenario.fortress)
        return;

    constexpr double ClearanceSeconds = 2.;
    TMap<uint32, int32> MarkerIndices;
    for (const auto& Jam : World.gate_jams)
    {
        if (!Jam.marked_tick || Jam.marked_tick > World.tick || !Jam.segment ||
            Jam.segment > World.siege_segments.size() || Jam.segment > World.scenario.siege_segments.size() ||
            battle::SiegeSegmentIntact(World, Jam.segment) ||
            World.scenario.siege_segments[Jam.segment - 1].kind == battle::SiegeSegmentKind::Wall)
            continue;
        if (Jam.cleared_tick && (Jam.cleared_tick > World.tick ||
            double(World.tick - Jam.cleared_tick) * FRegimentBattlePlayback::StepSeconds >= ClearanceSeconds))
            continue;

        int32 Index;
        if (const int32* Found = MarkerIndices.Find(Jam.segment))
            Index = *Found;
        else
        {
            const FVector Location = WorldLocation(battle::SiegeSegmentAimPoint(World, Jam.segment));
            Index = View.JamMarkers.Add({Location});
            MarkerIndices.Add(Jam.segment, Index);
        }
        auto& Marker = View.JamMarkers[Index];
        if (Jam.cleared_tick)
            ++Marker.Cleared;
        else if (battle::IsGateJamImmobilized(World, Jam))
            ++Marker.Immobilized;
        else
            ++Marker.Blocked;
    }

    struct FLandingMarkers
    {
        int32 Ascent = INDEX_NONE;
        int32 Descent = INDEX_NONE;
    };
    TMap<FVector, FLandingMarkers> LandingMarkers;
    for (const auto& Jam : battle::SiegeClimbJamsDebug(World))
    {
        auto& Landing = LandingMarkers.FindOrAdd(FVector(Jam.landing.x, Jam.landing.y, Jam.landing.z));
        int32& Index = Jam.going_up ? Landing.Ascent : Landing.Descent;
        if (Index == INDEX_NONE)
        {
            Index = View.JamMarkers.AddDefaulted();
            View.JamMarkers[Index].Climb.Emplace(FClimbJam{.bGoingUp = Jam.going_up});
        }
        auto& Marker = View.JamMarkers[Index];
        auto& Climb = Marker.Climb.GetValue();
        ++Climb.Count;
        if (Jam.stalled_ticks > Climb.LongestStallTicks)
        {
            Climb.LongestStallTicks = Jam.stalled_ticks;
            Marker.Location = WorldLocation(Jam.from);
        }
    }
}

void ARegimentBattleField::UpdateSiegePotential()
{
    using namespace RegimentSiegePotential;
    using Kind = battle::SiegePotentialKind;
    const auto& World = Session->Simulation;
    const bool bSiege = World.scenario.fortress && !World.siege_segments.empty();
    auto& View = Session->SiegePotential;
    if (const auto* Controller = GetWorld()->GetFirstPlayerController();
        Controller && (Controller->WasInputKeyJustPressed(EKeys::F8) || Controller->WasInputKeyJustPressed(EKeys::F7)) &&
        (Controller->IsInputKeyDown(EKeys::LeftControl) || Controller->IsInputKeyDown(EKeys::RightControl)) &&
        !IsChoosingOfficer() && OfficerViewportFocused(Controller))
    {
        const EMode Mode = Controller->WasInputKeyJustPressed(EKeys::F8) ? NextMode(View.Mode, bSiege)
            : View.Mode == EMode::Motion ? EMode::Off : EMode::Motion;
        View = FView{};
        View.Mode = Mode;
    }
    if (View.Mode == EMode::Field)
    {
        const auto* Regiment = battle::FindRegiment(World, {GetSelectedRegimentCard()});
        if (!Regiment)
            if (const auto* Unit = battle::FindUnit(World, World.controlled); Unit && Unit->alive)
                Regiment = battle::FindRegiment(World, Unit->regiment);
        const uint64 RegimentId = Regiment ? Regiment->id.value : 0;
        if (!ShouldSampleField(View, World.tick, RegimentId))
            return;

        View.LastPotentialTick = World.tick;
        View.LastFieldRegiment = RegimentId;
        const bool bFieldEnabled = World.scenario.rules.tactical_command && World.scenario.rules.local_melee &&
            !World.scenario.fortress && World.siege_segments.empty();
        // Simulation is the game-thread publication. The worker steps a separate world using
        // the same read-only navigation service, whose pathfinding caches are thread local.
        const auto Potential = bFieldEnabled && Regiment && !Regiment->units.empty()
            ? battle::InspectFieldPotential(World, *Session->Navigation, Regiment->id) : battle::FieldPotential{};
        const FVector Origin = GetBattleOrigin();
        BuildFieldView(View, Potential, Regiment ? Regiment->pose.position : battle::Vec3{}, bFieldEnabled,
            [&](const battle::Vec3& Position) { return Session->WorldLocation(Position, Origin); });
        return;
    }
    if (View.Mode == EMode::Off || !bSiege)
    {
        View.JamMarkers.Reset();
        return;
    }
    const FVector Origin = GetBattleOrigin();
    UpdateJamMarkers(View, World, [&](const battle::Vec3& Position)
    {
        return Session->WorldLocation(Position, Origin);
    });
    if (View.Mode == EMode::Motion)
        return;

    const double Now = FPlatformTime::Seconds();
    if (Now < View.NextSample || (View.LastPotentialTick.IsSet() && View.LastPotentialTick.GetValue() == World.tick))
        return;
    View.NextSample = Now + .25;
    View.LastPotentialTick = World.tick;

    using Layer = battle::SiegePotentialLayer;
    const bool bWalls = View.Mode == EMode::Walls;
    const auto Points = battle::SiegePotentialDebug(World, bWalls ? Layer::Ramparts
        : View.Mode == EMode::Attack ? Layer::Attack : Layer::Defense);
    const auto GateRoofs = View.Mode == EMode::Defense ? battle::SiegeGateRoofManningDebug(World)
        : std::vector<battle::SiegeGateRoofManning>{};
    const auto NameOf = [Mode = View.Mode](Kind Type) -> const TCHAR*
    {
        switch (Type)
        {
        case Kind::Equipment: return TEXT("Осадная техника");
        case Kind::Breach: return Mode == EMode::Defense ? TEXT("Оборона пролома") : TEXT("Пролом");
        case Kind::Entrance: return TEXT("Подход к воротам");
        case Kind::Gatehouse: return Mode == EMode::Defense ? TEXT("Оборона ворот") : TEXT("Ворота");
        case Kind::BallistaTower: return TEXT("Баллиста");
        case Kind::ArcherTower: return TEXT("Башня лучников");
        case Kind::WallArchers: return TEXT("Лучники на стене");
        case Kind::DefendedWall: return TEXT("Гарнизон стены");
        case Kind::EmptyWall: return TEXT("Пустая стена");
        case Kind::OuterCourt: return TEXT("Внешний двор");
        case Kind::InnerCourt: return TEXT("Внутренний двор");
        case Kind::CitadelCourt: return TEXT("Двор цитадели");
        case Kind::Threat: return TEXT("Стена под угрозой");
        case Kind::Intruder: return TEXT("Перехват во дворе");
        default: return nullptr;
        }
    };
    const FVector Lift(0., 0., FieldLiftCm);
    View.Points.Reset();
    View.Patches.Reset();
    View.SurfaceVertices.Reset();
    View.SurfaceTriangles.Reset();
    TMap<FIntPoint, int32> TerrainGrid;
    if (!bWalls)
    {
        const int32 Count = int32(Points.size());
        TerrainGrid.Reserve(Count);
        View.SurfaceVertices.Reserve(Count);
        View.SurfaceTriangles.Reserve(2 * Count);
    }

    for (const auto& Point : Points)
    {
        const float Intensity = Heat(View.Mode, Point.value);
        const FLinearColor Color = SiegeHeatColor(Intensity);
        if (Point.kind == Kind::Terrain && Point.spacing > 0.f)
        {
            const FIntPoint GridPoint(FMath::RoundToInt(Point.position.x / Point.spacing),
                FMath::RoundToInt(Point.position.y / Point.spacing));
            const FColor Tint = Color.CopyWithNewOpacity(FMath::Lerp(.30f, .62f, Intensity)).ToFColor(true);
            const FVector Location = Session->WorldLocation(Point.position, Origin) + Lift;
            TerrainGrid.Add(GridPoint, View.SurfaceVertices.Add({Location, Tint, Point.enclosure}));
            continue;
        }
        // The core includes individual targets as sources; the ground surface already includes their contribution.
        const auto RoofLabel = GateRoofSourceLabel(View.Mode, GateRoofs, Point);
        const TCHAR* Name = RoofLabel.IsEmpty() ? DeviceSourceLabel(View.Mode, World, Point) : *RoofLabel;
        if (!Name)
            Name = NameOf(Point.kind);
        if (!Name)
            continue;
        const auto Location = Session->WorldLocation(Point.position, Origin) + Lift;
        const bool bCourt = Point.kind == Kind::OuterCourt || Point.kind == Kind::InnerCourt || Point.kind == Kind::CitadelCourt;
        View.Points.Add({Location, FString::Printf(TEXT("%s%s%d"), Name, RoofLabel.IsEmpty() ? TEXT("  ") : TEXT(" · "),
            FMath::RoundToInt(Point.value)), Intensity, bCourt});
        if (bWalls)
            View.Patches.Add(Session->FieldPatch(Point.position, Origin, Point.kind == Kind::EmptyWall ? 3.8f : 3.2f,
                Color.CopyWithNewOpacity(Point.kind == Kind::EmptyWall ? .61f : .75f)));
    }
    View.Points.StableSort([](const FPoint& A, const FPoint& B)
    {
        if (A.bCourt != B.bCourt)
            return A.bCourt;
        return A.Heat > B.Heat;
    });

    // Each square has one consistent diagonal. A single missing (blocked) corner
    // leaves the triangle across the other three samples.
    for (const auto& Entry : TerrainGrid)
    {
        const FIntPoint Cell = Entry.Key;
        const int32* East = TerrainGrid.Find(Cell + FIntPoint(1, 0));
        const int32* North = TerrainGrid.Find(Cell + FIntPoint(0, 1));
        const int32* Diagonal = TerrainGrid.Find(Cell + FIntPoint(1, 1));
        if (East && North)
            AddTerrainTriangle(View, Entry.Value, *East, *North);
        else if (Diagonal && East)
            AddTerrainTriangle(View, Entry.Value, *East, *Diagonal);
        else if (Diagonal && North)
            AddTerrainTriangle(View, Entry.Value, *Diagonal, *North);
        if (East && North && Diagonal)
            AddTerrainTriangle(View, *East, *Diagonal, *North);
        // With the southwest corner blocked no sample will visit that square.
        const FIntPoint Southwest = Cell - FIntPoint(1, 1);
        if (!TerrainGrid.Contains(Southwest))
        {
            const int32* West = TerrainGrid.Find(Cell - FIntPoint(1, 0));
            const int32* South = TerrainGrid.Find(Cell - FIntPoint(0, 1));
            if (West && South)
                AddTerrainTriangle(View, *South, Entry.Value, *West);
        }
    }
}

void ARegimentBattleField::ProcessOfficerInput(APlayerController* Controller,
    const FRegimentOfficerSettings& Bindings, bool bViewportFocused)
{
    bool bPersonalSampled = false;
    ON_SCOPE_EXIT
    {
        if (!bPersonalSampled)
            SuspendPersonalOfficerInput();
    };
    if (!Controller || Session->IsOpening() || Session->Simulation.outcome != battle::BattleOutcome::Running)
        return;

    const bool bControlHeld = Controller->IsInputKeyDown(EKeys::LeftControl) ||
        Controller->IsInputKeyDown(EKeys::RightControl);
    const bool bOrdersOpen = OfficerCommandsOpen() || Controller->WasInputKeyJustPressed(EKeys::Tab);
    const bool bStationPressed = Controller->WasInputKeyJustPressed(EKeys::E);
    if (bStationPressed || !Controller->IsInputKeyDown(EKeys::E))
        Session->bStationKeyConsumed = false;
    const auto& World = Session->Simulation;
    const bool bLeftAlt = Controller->IsInputKeyDown(EKeys::LeftAlt) || Controller->WasInputKeyJustPressed(EKeys::LeftAlt) ||
        (bViewportFocused && Controller->GetLocalPlayer() && FSlateApplication::IsInitialized() &&
            FSlateApplication::Get().GetModifierKeys().IsLeftAltDown());
    std::array<RegimentVoiceOrders::FDigitKey, UE_ARRAY_COUNT(OfficerDigitKeys())> Digits;
    for (size_t Index = 0; Index < Digits.size(); ++Index)
    {
        const auto& Key = OfficerDigitKeys()[Index];
        Digits[Index] = {Controller->IsInputKeyDown(Key), Controller->WasInputKeyJustPressed(Key)};
    }
    const auto VoiceShortcut = Session->VoiceDigits.Sample(Digits, bLeftAlt, bool(World.controlled), bControlHeld,
        bLeftAlt && Bindings.HasBinding(EKeys::LeftAlt));
    const auto ConsumedByVoice = [this](const FKey& Key)
    {
        const auto* Digit = Algo::Find(OfficerDigitKeys(), Key);
        return Digit && Session->VoiceDigits.Consumes(size_t(Digit - OfficerDigitKeys()));
    };
    const auto* Pilot = World.controlled ? battle::FindUnit(World, World.controlled) : nullptr;
    const auto* PilotRegiment = Pilot && Pilot->regiment ? battle::FindRegiment(World, Pilot->regiment) : nullptr;
    const bool bFlightPilot = Pilot && Pilot->alive && (Pilot->time_skiff || (PilotRegiment && PilotRegiment->flight_capable));
    const bool bPilotAltitude = bFlightPilot && CanDirectControlOfficer() && !IsChoosingOfficer() && !bOrdersOpen;
    const bool bControlPressed = Controller->WasInputKeyJustPressed(EKeys::LeftControl) ||
        Controller->WasInputKeyJustPressed(EKeys::RightControl);
    const bool bControlReleased = Controller->WasInputKeyJustReleased(EKeys::LeftControl) ||
        Controller->WasInputKeyJustReleased(EKeys::RightControl);
    const bool bDigit = (bControlPressed || bControlHeld || bControlReleased) &&
        std::ranges::any_of(OfficerDigitKeys(), [Controller](const FKey& Key)
    {
        return Controller->IsInputKeyDown(Key) || Controller->WasInputKeyJustPressed(Key);
    });
    const auto AltitudeInput = Session->PilotAltitudeKeys.Sample(
        bPilotAltitude ? Pilot->id : battle::UnitId{},
        Controller->WasInputKeyJustPressed(EKeys::SpaceBar), Controller->IsInputKeyDown(EKeys::SpaceBar),
        bControlPressed, bControlHeld, bControlReleased, bDigit);
    for (size_t Digit = 0; Digit < Digits.size(); ++Digit)
    {
        if (!Digits[Digit].bPressed || Session->VoiceDigits.Consumes(Digit))
            continue;
        const auto& Key = OfficerDigitKeys()[Digit];
        const auto Press = Session->PressOfficerHotkey(Key, bControlHeld, bOrdersOpen, Bindings);
        switch (Press.Action)
        {
        case EOfficerHotkeyAction::None:
            continue;
        case EOfficerHotkeyAction::Saved:
            ShowOfficerNotice(FText::Format(LOCTEXT("OfficerHotkeySaved", "Офицер назначен на клавишу {0}."),
                FText::AsNumber(Press.Digit)));
            break;
        case EOfficerHotkeyAction::NoOfficerToSave:
            ShowOfficerNotice(LOCTEXT("OfficerHotkeyNoOfficer", "Сначала возьмите управление офицером."));
            break;
        case EOfficerHotkeyAction::Queued:
            OnOfficerPossessionQueued();
            break;
        case EOfficerHotkeyAction::AlreadyControlled:
            CloseOfficerPicker();
            ShowOfficerNotice(LOCTEXT("OfficerHotkeyAlreadyControlled", "Этот офицер уже под вашим управлением."));
            break;
        case EOfficerHotkeyAction::Unavailable:
            ShowOfficerNotice(FText::Format(LOCTEXT("OfficerHotkeyUnavailable", "Офицер на клавише {0} недоступен."),
                FText::AsNumber(Press.Digit)));
            break;
        case EOfficerHotkeyAction::PersonalKey:
            ShowOfficerNotice(LOCTEXT("OfficerHotkeyPersonalZero", "Клавиша 0 занята в настройках управления."));
            break;
        }
        return;
    }

    if (IsChoosingOfficer())
    {
        if (Controller->WasInputKeyJustPressed(EKeys::Escape) || Controller->WasInputKeyJustPressed(EKeys::G))
            CloseOfficerPicker();
        return;
    }
    if (!Session->Simulation.controlled)
    {
        if (Controller->WasInputKeyJustPressed(EKeys::G))
            OpenOfficerPicker();
        else if (Controller->WasInputKeyJustPressed(EKeys::H))
        {
            const auto Selected = GetSelectedRegimentCard();
            const auto* Card = Session->FieldCards.FindByPredicate([Selected](const auto& Row) { return Row.Id == Selected; });
            if (Card && Card->bCanEnterOfficer &&
                RegimentDirectPossession::Kind(Card->Command) != RegimentDirectPossession::EKind::None)
                EnterRegimentCardOfficer(Selected);
        }
        return;
    }

    if (OfficerHudState.bMage)
    {
        if (Controller->WasInputKeyJustPressed(EKeys::MiddleMouseButton))
        {
            ToggleMagicPicker(false);
            return;
        }
        if (Controller->WasInputKeyJustPressed(EKeys::U))
        {
            ToggleMagicPicker(true);
            return;
        }
        if (OfficerHudState.MagicPicker != ERegimentMagicPicker::Closed)
        {
            if (Controller->WasInputKeyJustPressed(EKeys::Escape) || Controller->WasInputKeyJustPressed(EKeys::Tab))
                CloseMagicPicker();
            return;
        }
    }

    if (Controller->WasInputKeyJustPressed(EKeys::G))
    {
        IssueOfficerOrder(ERegimentPlayerOrder::Release);
        return;
    }
    float Wheel = Controller->GetInputAnalogKeyState(EKeys::MouseWheelAxis);
    if (FMath::IsNearlyZero(Wheel))
        Wheel = float(Controller->WasInputKeyJustPressed(EKeys::MouseScrollUp)) -
            float(Controller->WasInputKeyJustPressed(EKeys::MouseScrollDown));
    if (PreparedSpell)
    {
        Session->SpellTargetWheel = Wheel;
        using Action = ERegimentOfficerInputAction;
        const auto Held = [&](Action Key, const FKey& Arrow)
        {
            return int32(Session->OfficerKeyHeld(*Controller, Bindings.Key(Key)) || Controller->IsInputKeyDown(Arrow));
        };
        Session->SpellTargetMovement = FVector2D(Held(Action::Right, EKeys::Right) - Held(Action::Left, EKeys::Left),
            Held(Action::Forward, EKeys::Up) - Held(Action::Backward, EKeys::Down));
        const bool bCancel = Controller->WasInputKeyJustPressed(EKeys::Escape) ||
            Controller->WasInputKeyJustPressed(EKeys::RightMouseButton);
        if (bCancel || (Controller->WasInputKeyJustPressed(EKeys::LeftMouseButton) && !IsPointerOverBattleCrisis() &&
            TryCastOfficerSpell(*PreparedSpell, Controller)))
        {
            ClearPreparedMagic();
            ShowOfficerNotice(FText::GetEmpty());
            SetOfficerMouseCapture(CanDirectControlOfficer());
        }
        return;
    }
    if (Controller->WasInputKeyJustPressed(EKeys::Tab) ||
        (OfficerCommandsOpen() && Controller->WasInputKeyJustPressed(EKeys::Escape)))
    {
        ToggleOfficerCommands();
        return;
    }
    using InputAction = ERegimentOfficerInputAction;
    if (OfficerHudState.bMage)
    {
        if (Controller->WasInputKeyJustPressed(EKeys::PageUp))
            ChangeOfficerSpellPage(-1);
        else if (Controller->WasInputKeyJustPressed(EKeys::PageDown))
            ChangeOfficerSpellPage(1);
        const int32 ShortcutCount = OfficerHudState.bTimeSpellBook ? OfficerHudState.MagicSpells.Num()
            : FRegimentOfficerHudState::SpellsPerPage;
        for (int32 Index = 0; Index < ShortcutCount; ++Index)
        {
            const auto Shortcut = OfficerSpellShortcut(Index);
            if (Shortcut.IsValid() && Controller->WasInputKeyJustPressed(Shortcut))
            {
                CastOfficerSpell(Index);
                if (PreparedSpell)
                    return;
                break;
            }
        }
    }
    const bool bShift = Controller->IsInputKeyDown(EKeys::LeftShift) || Controller->IsInputKeyDown(EKeys::RightShift);
    if (OfficerHudState.bFortress && !Session->PlotOrder &&
        Controller->WasInputKeyJustPressed(EKeys::L))
    {
        IssueOfficerOrder(bShift ? ERegimentPlayerOrder::DescendFortress : ERegimentPlayerOrder::AscendFortress);
        return;
    }
    const TPair<FKey, ERegimentPlayerOrder> Keys[] = {
        {EKeys::Zero, ERegimentPlayerOrder::Attack},
        {EKeys::One, ERegimentPlayerOrder::Line}, {EKeys::Two, ERegimentPlayerOrder::Column},
        {EKeys::Three, ERegimentPlayerOrder::Hold}, {EKeys::Four, ERegimentPlayerOrder::MeleeAssault},
        {EKeys::Five, ERegimentPlayerOrder::Withdraw}, {EKeys::Six, ERegimentPlayerOrder::Skirmishers},
        {EKeys::Seven, ERegimentPlayerOrder::HoldLine}, {EKeys::Eight, ERegimentPlayerOrder::Brace},
        {EKeys::Nine, ERegimentPlayerOrder::Pursue}, {EKeys::M, ERegimentPlayerOrder::Maneuver},
        {EKeys::H, RegimentHigherManeuverShortcut(OfficerHudState.CommandTier)}, {EKeys::T, ERegimentPlayerOrder::Pace},
        {EKeys::B, ERegimentPlayerOrder::Cover}, {EKeys::Y, ERegimentPlayerOrder::FireSector},
        {EKeys::F, bShift ? ERegimentPlayerOrder::FollowRearRank : ERegimentPlayerOrder::Follow},
        {EKeys::R, OfficerHudState.CommandTier == 3 ? ERegimentPlayerOrder::NextArmyGroup : ERegimentPlayerOrder::NextRegiment},
        {EKeys::J, bShift && OfficerHudState.CommandTier == 3
            ? ERegimentPlayerOrder::CommandAttackNearest : ERegimentPlayerOrder::CommandHold},
        {EKeys::K, bShift && OfficerHudState.CommandTier == 3
            ? ERegimentPlayerOrder::ArmyGroupHold : ERegimentPlayerOrder::WingHold}
    };
    if (bStationPressed && CanUsePersonalOfficerInput(bViewportFocused))
    {
        if (Session->Station)
        {
            Session->bStationKeyConsumed = true;
            LeaveFieldGun();
            return;
        }
        if (const auto* Gun = Session->NearbyStation())
        {
            ClearOfficerDirectInput();
            Session->bStationKeyConsumed = true;
            Session->Station = Gun->id;
            Session->StationOfficer = World.controlled;
            Session->BeforeStationYaw = OfficerCameraYaw;
            Session->BeforeStationPitch = OfficerCameraPitch;
            OfficerCameraYaw = FMath::RadiansToDegrees(double(Gun->pose.yaw));
            OfficerCameraPitch = -.5;
            Session->GunAimSeconds = 0.f;
            return;
        }
    }
    const auto& CameraKey = Bindings.Key(InputAction::Camera);
    if (!Session->Station && Controller->WasInputKeyJustPressed(CameraKey) &&
        !ConsumedByVoice(CameraKey) && !Session->PlotOrder &&
        !(bPilotAltitude && CameraKey == EKeys::SpaceBar) &&
        !(OfficerCommandsOpen() && std::ranges::any_of(Keys, [&CameraKey](const auto& Entry)
        {
            return Entry.Key == CameraKey;
        })))
    {
        ToggleOfficerView();
        return;
    }
    const bool bDirectAtStart = CanDirectControlOfficer();
    if (Controller->WasInputKeyJustPressed(EKeys::Escape))
    {
        if (Session->PlotOrder)
        {
            CancelOfficerTarget();
            ShowOfficerNotice(FText::GetEmpty());
            SetOfficerMouseCapture(CanDirectControlOfficer());
            return;
        }
        ToggleBattlePause();
    }
    else if (battle::IsOfficerOrderAction(VoiceShortcut))
        IssueVoiceOrder(VoiceShortcut);
    if (AltitudeInput != EPilotAltitudeInput::None && CanDirectControlOfficer())
    {
        using Altitude = battle::FlightAltitude;
        const auto Current = Pilot->time_skiff
            ? (Pilot->pose.position.z > battle::FlightHeight(Altitude::Low) ? Altitude::High : Altitude::Low)
            : PilotRegiment->flight_altitude;
        if (const auto Next = NextPilotAltitude(Current, Pilot->time_skiff, AltitudeInput);
            Next && (!Pilot->dragon_body_wound_limit || Pilot->dragon_wounds.wings < 2 || *Next == Altitude::Ground))
        {
            battle::Command Command;
            Command.kind = battle::CommandKind::SetFlightAltitude;
            Command.unit = Pilot->id;
            Command.regiment = Pilot->time_skiff ? battle::RegimentId{} : Pilot->regiment;
            Command.flight_altitude = *Next;
            if (!std::ranges::any_of(Session->VisibleCommands(), ChangesControlledUnit))
                Session->QueueCommand(Command);
        }
    }
    float MouseX = 0.f;
    if (bDirectAtStart || (!Session->Station && !IsOfficerTacticalOverview() &&
        Controller->IsInputKeyDown(EKeys::RightMouseButton)))
    {
        float MouseY = 0.f;
        Controller->GetInputMouseDelta(MouseX, MouseY);
        const auto Look = RegimentOfficerView::MouseLook(OfficerCameraYaw, OfficerCameraPitch,
            MouseX, MouseY, Bindings.Mouse(), Session->Station || Bindings.IsFirstPerson());
        OfficerCameraYaw = Look.Yaw;
        OfficerCameraPitch = Look.Pitch;
    }

    for (const auto& Key : Keys)
    {
        if (!Controller->WasInputKeyJustPressed(Key.Key) || ConsumedByVoice(Key.Key))
            continue;
        bool bPersonalKey = false;
        if (bDirectAtStart)
            for (int32 Action = 0; Action < FRegimentOfficerSettings::ActionCount; ++Action)
                bPersonalKey |= Key.Key == Bindings.Key(InputAction(Action));
        if (!bPersonalKey)
            IssueOfficerOrder(Key.Value);
    }
    if (!OfficerCommandsOpen())
        UpdateManeuverInput(*Controller);

    const bool bDirect = CanDirectControlOfficer();
    SetOfficerMouseCapture(bDirect);
    if (!bDirectAtStart || !bDirect)
    {
        ClearOfficerDirectInput();
        return;
    }

    const bool bDragon = OfficerHudState.DragonTorsoLimit > 0;
    const auto ActionPressed = [&](InputAction Action)
    {
        const auto& Key = Bindings.Key(Action);
        return !(bPilotAltitude && Key == EKeys::SpaceBar) && Controller->WasInputKeyJustPressed(Key);
    };
    if (!Session->Station && bViewportFocused && !bOrdersOpen && ActionPressed(InputAction::PickUpStandard))
        QueueStandardPickup();
    const bool bPrimaryPressed = ActionPressed(InputAction::Attack);
    const bool bSecondaryPressed = ActionPressed(InputAction::Parry);
    if (Session->Station || battle::InspectPersonalCombat(World, World.controlled).eligible)
    {
        if (!CanUsePersonalOfficerInput(bViewportFocused))
            return;
        const std::array<FKey, RegimentPersonalCombat::Count> CombatKeys{
            Session->Station ? Bindings.StationPrimary() : Bindings.Key(InputAction::Attack),
            Bindings.Key(InputAction::Parry),
            Bindings.Key(InputAction::Shove), Bindings.Key(InputAction::BattleCry),
            Bindings.Key(InputAction::Forward), Bindings.Key(InputAction::Backward),
            Bindings.Key(InputAction::Left), Bindings.Key(InputAction::Right)};
        if (CombatKeys != Session->PersonalBindings)
        {
            SuspendPersonalOfficerInput();
            Session->PersonalBindings = CombatKeys;
        }
        RegimentPersonalCombat::FFrame Frame;
        Frame.Officer = World.controlled;
        Frame.Now = FPlatformTime::Seconds();
        Frame.AimYaw = float(FMath::DegreesToRadians(OfficerCameraYaw));
        Frame.HorizontalMouse = MouseX;
        Frame.bGun = bool(Session->Station);
        for (size_t Index = 0; Index < CombatKeys.size(); ++Index)
        {
            if (Frame.bGun && Index != RegimentPersonalCombat::Primary)
                continue;
            const auto& Key = CombatKeys[Index];
            Frame.Keys[Index] = {Session->OfficerKeyHeld(*Controller, Key), Controller->WasInputKeyJustPressed(Key),
                Controller->WasInputKeyJustReleased(Key)};
        }
        Session->PersonalInput.Sample(Frame);
        bPersonalSampled = true;
        if (Session->Station)
            return;
        OfficerInput.RememberActions(false, false, ActionPressed(InputAction::Jump));
    }
    else
    {
        Session->bDragonBreathPressed |= bDragon && bSecondaryPressed && !bPrimaryPressed;
        OfficerInput.RememberActions(bPrimaryPressed || (bDragon && bSecondaryPressed),
            !bDragon && bSecondaryPressed, ActionPressed(InputAction::Jump));
    }
    const auto RememberTap = [Controller](int32& Axis, const FKey& Positive, const FKey& Negative)
    {
        const int32 Tap = int32(Controller->WasInputKeyJustPressed(Positive)) -
            int32(Controller->WasInputKeyJustPressed(Negative));
        if (Tap)
            Axis = Tap;
    };
    // Retain key taps that fall between two BattleCore ticks.
    RememberTap(OfficerMotionTap.X, Bindings.Key(InputAction::Forward), Bindings.Key(InputAction::Backward));
    RememberTap(OfficerMotionTap.Y, Bindings.Key(InputAction::Right), Bindings.Key(InputAction::Left));
    RememberTap(OfficerMotionTap.Z, Bindings.Key(InputAction::TurnRight), Bindings.Key(InputAction::TurnLeft));
    const FKey& Run = Bindings.Key(InputAction::Run);
    bOfficerRunTap |= Controller->WasInputKeyJustPressed(Run) ||
        (Run == EKeys::LeftShift && Controller->WasInputKeyJustPressed(EKeys::RightShift));

    if (!Bindings.IsFirstPerson() && !FMath::IsNearlyZero(Wheel))
        OfficerCameraDistance = RegimentOfficerView::ZoomDistance(OfficerCameraDistance, Wheel);
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialDeckTest, "RegimentBattle.Tutorials.CrossingDeck",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialDeckTest::RunTest(const FString&)
{
    using Map = battle::MarchTerrain;
    const FVector Origin(300., 200., -50.);
    for (auto Terrain : {Map::River, Map::StirlingBridge, Map::Bouvines})
    {
        battle::World World;
        World.scenario.hill = battle::MarchHill(Terrain, {});
        World.scenario.obstacles = battle::MarchTerrainAreas(Terrain);
        FRegimentBattleSession Session(std::move(World), false, {}, Terrain);
        int32 Decks = 0;
        for (const auto& Area : Session.Simulation.scenario.obstacles)
        {
            if (Area.feature != battle::TerrainFeature::Bridge && Area.feature != battle::TerrainFeature::Ford)
                continue;
            const float X = .5f * (Area.min_x + Area.max_x);
            const float Y = .5f * (Area.min_y + Area.max_y);
            if (Area.feature == battle::TerrainFeature::Ford)
            {
                TestEqual(TEXT("The ford stays at original ground level"), Session.WorldLocation({X, Y, 0.f}, Origin).Z, Origin.Z);
                continue;
            }
            ++Decks;
            FRegimentFieldScenery Scenery;
            if (Terrain == Map::Bouvines)
                FRegimentBridgeDeck(Area, Session.GetHill()).Place(Scenery);
            else
                Scenery.Crossing({Y, .5f * (Area.max_y - Area.min_y), false});
            const auto& Span = Scenery.Instances.FindChecked(TEXT("BridgeSpan"))[1];
            TestTrue(TEXT("Rail posts clear the entire traversable width"),
                Span.TransformPosition({0., 169., 0.}).Y - 100. * Y >= 50. * (Area.max_y - Area.min_y));
            const auto Bank = [&](float Side)
            {
                return RegimentTerrainLocation({Side, Y, 0.f}, Origin, Session.GetHill()).Z;
            };
            const double MidHeight = Origin.Z + Span.TransformPosition({0., 0., 102.5}).Z;
            const auto& Ramps = Scenery.Instances.FindChecked(TEXT("BridgeApproach"));
            for (float Row : {Area.min_y + .15f, Y, Area.max_y - .15f})
            {
                battle::UnitState Figure;
                Figure.pose.position = {X, Row, 0.f};
                TestTrue(TEXT("The figure stands on the span, including the outer files"),
                    FMath::Abs(Session.VisualUnitLocation(Figure, Origin).Z - MidHeight) < 1.);
                for (float Side : {-1.f, 1.f})
                {
                    const float Edge = Side < 0.f ? Area.min_x : Area.max_x;
                    const auto Z = [&](float Offset) { return Session.WorldLocation({Edge + Side * Offset, Row, 0.f}, Origin).Z; };
                    const auto& Ramp = Ramps[Side < 0.f ? 0 : 1];
                    const double RampCenter = Origin.Z + Ramp.TransformPosition({0., 0., 58.25}).Z;
                    TestTrue(TEXT("Both ramps join the deck and follow the bank without inverted boards"),
                        Ramp.GetScale3D().Z > 0. && Z(0.f) > Bank(Edge) + 50. &&
                        FMath::Abs(Z(.01f) - Z(-.01f)) < 2. && FMath::Abs(Z(1.45f) - RampCenter) < 1. &&
                        FMath::Abs(Z(2.9f) - Bank(Edge + Side * 2.9f)) < 6.);
                }
            }
        }
        TestTrue(TEXT("The map has a physical bridge"), Decks > 0);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDragonImpactTest, "RegimentBattle.Tutorials.DragonImpact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDragonImpactTest::RunTest(const FString&)
{
    FDragonImpact Impact;
    battle::BattleEvent Event{.tick = 50, .kind = battle::EventKind::Hit, .source = {7}, .target = {11},
        .amount = 1.f, .projectile = true, .cause = {15}};
    Impact.Observe(Event);
    Event.kind = battle::EventKind::Miss;
    Event.target = {12};
    Event.amount = 0.f;
    Impact.Observe(Event);
    const auto Recovery = FText::FromString(TEXT("До выдоха · 2 с"));
    const auto Empty = FText::FromString(TEXT("Дыхание исчерпано"));
    const auto DuringRecovery = Impact.Status(Event.source, 51, Recovery).ToString();
    TestTrue(TEXT("Hit survives a miss from the same launch"), Impact.Status(Event.source, 51, {}).ToString().Contains(TEXT("попало")));
    TestTrue(TEXT("Recovery includes result and timer"), DuringRecovery.Contains(TEXT("попало")) && DuringRecovery.Contains(TEXT("2 с")));
    Event.cause = {16};
    Event.tick = 70;
    Impact.Observe(Event);
    const auto LastBreath = Impact.Status(Event.source, 70, Empty).ToString();
    TestTrue(TEXT("A separate miss is visible even on the last charge"), LastBreath.Contains(TEXT("Промах")) &&
        LastBreath.Contains(TEXT("исчерпано")) && !LastBreath.Contains(TEXT("попало")));
    TestTrue(TEXT("Result is scoped to the dragon and expires"), Impact.Status({8}, 70, {}).IsEmpty() &&
        Impact.Status(Event.source, 270, {}).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentVoluntaryDefeatTest, "RegimentBattle.Results.VoluntaryDefeat",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentVoluntaryDefeatTest::RunTest(const FString&)
{
    FRegimentCrisisAutomationFixture Fixture;
    if (!TestTrue(TEXT("Battle fixture starts"), Fixture.Start()))
        return false;
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(Fixture.World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(Fixture.World); };
    auto* Field = Fixture.Field;
    const FString StatsFile = FPaths::AutomationTransientDir() /
        (TEXT("VoluntaryDefeat-") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".txt"));
    ON_SCOPE_EXIT { IFileManager::Get().Delete(*StatsFile); IFileManager::Get().Delete(*(StatsFile + TEXT(".bak"))); };
    Field->Mission.Reset(new FRegimentMissionRuntime(*Field, false, TEXT("-RegimentTutorial=5"), StatsFile));
    auto& Mission = *Field->Mission;
    auto& World = Fixture.Session().Simulation;
    World.tick = 20;
    Mission.TacticalScenario = World.scenario;
    Mission.BeginBattleReport(&World);
    const auto LossesBefore = Mission.PlayerStatistics.Defeats;
    Field->ToggleBattlePause();
    Field->ConfirmDefeat();
    TestTrue(TEXT("An unprompted click cannot end battle"), World.outcome == battle::BattleOutcome::Running);
    Field->RequestDefeat();
    TestTrue(TEXT("A paused battle opens confirmation"), Field->IsConfirmingDefeat());
    Field->CancelDefeat();
    Field->ConfirmDefeat();
    TestTrue(TEXT("Cancel preserves the report, battle and pause"), !Field->IsConfirmingDefeat() &&
        Mission.HasBattleReport() && World.outcome == battle::BattleOutcome::Running && Field->IsBattlePaused());

    if (!Fixture.Controller->PlayerCameraManager)
        Fixture.Controller->SpawnPlayerCameraManager();
    const auto SetOfficerView = [&]
    {
        Field->PossessedOfficer = 11;
        Field->OfficerHudState.bActive = true;
        Field->OfficerCamera = Fixture.World->SpawnActor<ACameraActor>();
        Field->PreviousBattleView = Fixture.World->SpawnActor<ACameraActor>();
        Fixture.Controller->SetViewTarget(Field->OfficerCamera.Get());
        TestTrue(TEXT("Fixture is looking through the officer camera"),
            Fixture.Controller->GetViewTarget() == Field->OfficerCamera.Get());
        return Field->PreviousBattleView.Get();
    };
    // A natural lesson win can release the unit before the presentation has restored its camera.
    Field->RequestDefeat();
    auto* Previous = SetOfficerView();
    World.outcome = battle::BattleOutcome::Victory;
    World.winner_team = 0;
    Field->ConfirmDefeat();
    TestTrue(TEXT("A late confirmation preserves an earned victory and its pending report"),
        World.winner_team == 0 && Mission.HasBattleReport());
    Field->ObserveMissionOutcome(nullptr);
    TestTrue(TEXT("A normal lesson finish restores the overview before opening results"),
        !Mission.HasBattleReport() && !Field->OfficerCamera.IsValid() && Fixture.Controller->GetViewTarget() == Previous);

    World.outcome = battle::BattleOutcome::Running;
    Mission.BeginBattleReport(&World);
    Previous = SetOfficerView();
    World.controlled = {11};
    Field->RequestDefeat();
    Field->ConfirmDefeat();
    TestTrue(TEXT("The opposing side wins immediately on the displayed tick"),
        World.outcome == battle::BattleOutcome::Victory && World.winner_team == 1 && World.tick == 20);
    TestTrue(TEXT("Debrief consumes the report and closes battle controls"),
        !Mission.HasBattleReport() && !Field->IsConfirmingDefeat() && !Field->CanRequestDefeat());
    TestFalse(TEXT("The debrief removes the first-person camera"), Field->OfficerCamera.IsValid());
    TestFalse(TEXT("The debrief drops officer input"), Field->OfficerHudState.bActive);
    TestTrue(TEXT("The debrief restores the previous view"), Fixture.Controller->GetViewTarget() == Previous);
    TestEqual(TEXT("Tutorial losses stay out of player records"), Mission.PlayerStatistics.Defeats, LossesBefore);
    Field->ConfirmDefeat();
    TestFalse(TEXT("Duplicate submit cannot reopen the report"), Mission.HasBattleReport());

    for (const bool bVictoryInFlight : {false, true})
    {
        battle::Scenario Scenario;
        for (uint32 Id : {1u, 2u})
        {
            auto& Regiment = Scenario.regiments.emplace_back();
            Regiment.id = {Id};
            Regiment.team = int32(Id - 1);
            Regiment.pose.position.x = 20.f * Id;
            auto& Unit = Scenario.units.emplace_back();
            Unit.id = {Id};
            Unit.regiment = Regiment.id;
            Unit.pose = Regiment.pose;
        }
        auto Created = battle::CreateWorld(Scenario, 42);
        if (!TestTrue(TEXT("Worker battle starts"), bool(Created)))
            return false;
        Field->Session.Reset(new FRegimentBattleSession(MoveTemp(Created.value), true, {}, battle::MarchTerrain::OpenField));
        auto& Session = Fixture.Session();
        auto& Pending = Session.Simulation;
        Session.HistoricalFigures.Init(ERegimentHistoricalFigure::None, int32(Pending.units.size()));
        Mission.TacticalScenario = Scenario;
        Mission.BeginBattleReport(&Pending);
        if (bVictoryInFlight)
        {
            Pending.regiments.back().units.clear();
            Pending.units.back().alive = false;
            Pending.units.back().control = battle::ControlMode::Dead;
        }
        Session.Worker = MakeUnique<FRegimentStepWorker>();
        Session.Worker->Start(Pending, Session.PendingCommands, {}, *Session.Navigation, false, nullptr, true);
        Field->ToggleBattlePause();
        const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!Session.Worker->Ready() && std::chrono::steady_clock::now() < Deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (!TestTrue(TEXT("The worker has a result to publish"), Session.Worker->Ready()))
            return false;
        Field->AdvanceBattleSimulation(0.f);
        TestTrue(TEXT("Ordinary pause retains the completed step"), Pending.tick == 0 && Session.Worker->Ready());
        Field->RequestDefeat();
        Field->ConfirmDefeat();
        TestTrue(TEXT("The request waits for the in-flight outcome"),
            Mission.HasBattleReport() && Pending.outcome == battle::BattleOutcome::Running && !Field->CanRequestDefeat());
        Field->AdvanceBattleSimulation(0.f);
        TestTrue(TEXT("Exactly one step publishes while paused and a prior victory takes precedence"),
            Field->IsBattlePaused() && !Session.Worker->Busy() && Pending.tick == 1 && !Mission.HasBattleReport() &&
            Pending.outcome == battle::BattleOutcome::Victory && Pending.winner_team == (bVictoryInFlight ? 0 : 1));
    }

    // Start another battle with the same profile. A normal defeat is saved exactly once.
    Field->Session.Reset(new FRegimentBattleSession({}, true, {}, battle::MarchTerrain::OpenField));
    auto& NextWorld = Fixture.Session().Simulation;
    Mission.Preset.Tutorial = ERegimentTutorial::None;
    Mission.BeginBattleReport(&NextWorld);
    Field->RequestDefeat();
    Field->ConfirmDefeat();
    Field->ConfirmDefeat();
    Field->ObserveMissionOutcome(nullptr);
    TestFalse(TEXT("An unpaused terminal battle cannot recapture direct officer input"), Field->CanDirectControlOfficer());
    FRegimentPlayerStats Reloaded;
    Reloaded.Load(StatsFile);
    TestEqual(TEXT("One defeat is saved across duplicate clicks and late observation"), Reloaded.Defeats, uint64(1));
    TestEqual(TEXT("Tutorials and cancellation created no saved results"), Reloaded.Completed(), uint64(1));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialSkillsTest, "RegimentBattle.Tutorials.SkillControls",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialSkillsTest::RunTest(const FString&)
{
    FRegimentCrisisAutomationFixture Fixture;
    if (!TestTrue(TEXT("Input fixture"), Fixture.Start()))
        return false;
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(Fixture.World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(Fixture.World); };
    auto* Field = Fixture.Field;
    auto* Controller = Fixture.Controller;
    Controller->PlayerInput = NewObject<UPlayerInput>(Controller);
    auto& Bindings = RegimentOfficerSettings();
    TGuardValue<FRegimentOfficerSettings> ResetBindings(Bindings, FRegimentOfficerSettings{});
    const auto Key = [&](const FKey& Button, EInputEvent Edge)
    {
        Controller->PlayerInput->InputKey(FInputKeyEventArgs::CreateSimulated(Button, Edge,
            Edge == IE_Released ? 0.f : 1.f, 0, INPUTDEVICEID_NONE));
        Controller->PlayerInput->ProcessInputStack({}, 1.f / 60.f, false);
        Field->ProcessOfficerInput(Controller, Bindings, true);
    };
    for (auto Lesson : {ERegimentTutorial::Mage, ERegimentTutorial::Heroism, ERegimentTutorial::Charge})
    {
        Field->Mission.Reset(new FRegimentMissionRuntime(*Field, false,
            Lesson == ERegimentTutorial::Mage ? TEXT("-RegimentTutorial=5") :
            Lesson == ERegimentTutorial::Charge ? TEXT("-RegimentTutorial=8") : TEXT("-RegimentTutorial=7")));
        const auto& Preset = Field->Mission->GetPreset();
        if (!TestTrue(TEXT("The command line opens the correct lesson"), Preset.Tutorial == Lesson))
            return false;
        auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
        if (!Created)
            return false;
        Field->Session.Reset(new FRegimentBattleSession(MoveTemp(Created.value), true, Preset.Field, Preset.Terrain));
        auto& Session = Fixture.Session();
        auto& Simulation = Session.Simulation;
        Session.HistoricalFigures.Init(ERegimentHistoricalFigure::None, int32(Simulation.units.size()));
        auto& Progress = Session.MissionProgress.Emplace(Preset, Simulation);
        const auto Officer = RegimentOfficerOrders::ResolvePickerUnit(Simulation, Progress.InitialCommander());
        if (!TestTrue(TEXT("The lesson starts in direct control"), battle::AcquireControl(Simulation, Officer) == battle::Status::Ok))
            return false;
        // Deliver the opening hold before sampling player input, as in the actual field session.
        if (!battle::Step(Simulation, {}, {}, *Session.Navigation))
            return false;
        Progress.Update(Simulation);
        Field->UpdateOfficerCamera(.1f);
        const auto& State = Field->GetOfficerControlState();
        if (Lesson == ERegimentTutorial::Mage)
        {
            Key(EKeys::MiddleMouseButton, IE_Pressed);
            Key(EKeys::MiddleMouseButton, IE_Released);
            if (!TestTrue(TEXT("Middle mouse opens fire spells directly"), State.bMage &&
                State.MagicPicker == ERegimentMagicPicker::Spells && State.MagicPickerEntries.Num() >= 3))
                return false;
            const int32 Wall = Field->MagicPickerSpells.IndexOfByKey(battle::SpellKind::BookFireWall);
            const int32 Bolt = Field->MagicPickerSpells.IndexOfByKey(battle::SpellKind::FireBolt);
            if (!TestTrue(TEXT("Wall and fireball are offered"), State.MagicPickerEntries.IsValidIndex(Wall) &&
                State.MagicPickerEntries.IsValidIndex(Bolt)))
                return false;
            TestTrue(TEXT("An unaffordable wall explains the mana shortage"),
                State.MagicPickerEntries[Wall].Detail.ToString().Contains(TEXT("не хватает")));
            TestTrue(FString::Printf(TEXT("The fireball card explains the target and scaled range (%s)"),
                *State.MagicPickerEntries[Bolt].Detail.ToString()),
                State.MagicPickerEntries[Bolt].Detail.ToString().Contains(TEXT("Враг")) &&
                State.MagicPickerEntries[Bolt].Detail.ToString().Contains(TEXT("120")));
            Field->ChooseMagicPickerEntry(Bolt);
            TestTrue(TEXT("Choosing the card enters targeted aiming and keeps effect help"),
                State.PreparedSpellKind == battle::SpellKind::FireBolt && State.PreparedMagicDetails.ToString().Contains(TEXT("ряд")));
            Key(EKeys::RightMouseButton, IE_Pressed);
            Key(EKeys::RightMouseButton, IE_Released);
            TestTrue(TEXT("Cancel clears the aim without a cast"), State.PreparedMagic.IsEmpty() && Session.PendingCommands.empty());
            // A world flight label would linger over the result after this short cast.
            auto SavedCasts = Simulation.magic_casts;
            Simulation.magic_casts = {{.caster = Officer, .target = {MissionRegimentsPerTeam + 1},
                .spell = battle::SpellKind::FireBolt, .due_tick = Simulation.tick + battle::MagicWindupTicks * 3 / 10}};
            const auto ObserveFlight = [&]()
            {
                Session.RecordCombatEvents(*Fixture.World, FVector::ZeroVector, FVector::ZeroVector, false);
                return std::ranges::any_of(Session.Notices.GetEntries(), [](const auto& Entry)
                { return Entry.Kind == ERegimentBattleNotice::SpellFlight; });
            };
            TestFalse(TEXT("The mage HUD already describes the player's own spell"), ObserveFlight());
            {
                TGuardValue<battle::UnitId> MapView(Simulation.controlled, battle::UnitId{});
                TestTrue(TEXT("An observer still sees the flight"), ObserveFlight());
            }
            Simulation.magic_casts = MoveTemp(SavedCasts);
        }
        else if (Lesson == ERegimentTutorial::Charge)
        {
            TestTrue(TEXT("The opening horse officer sees the charge requirement"), !State.ChargeActivity.IsEmpty());
            Key(EKeys::Tab, IE_Pressed);
            Key(EKeys::Tab, IE_Released);
            Key(EKeys::Four, IE_Pressed);
            Key(EKeys::Four, IE_Released);
            TestTrue(TEXT("Plain 4 selects enemy targeting without issuing a voice order"),
                State.bPlanning && Session.PlotOrder == ERegimentPlayerOrder::MeleeAssault && Session.PendingCommands.empty());
            Key(EKeys::Escape, IE_Pressed);
            Key(EKeys::Escape, IE_Released);
            TestTrue(TEXT("Cancel clears aim with no residual drag or attack"),
                !State.bPlanning && !Session.DragAnchor && Session.PendingCommands.empty());
        }
        else
        {
            Key(EKeys::Tab, IE_Pressed);
            Key(EKeys::Tab, IE_Released);
            TestTrue(TEXT("The hero can inspect current influence"), Field->OfficerCommandsOpen() && !State.PresenceSummary.IsEmpty());
            Key(EKeys::Tab, IE_Pressed);
            Key(EKeys::Tab, IE_Released);
            Key(EKeys::LeftAlt, IE_Pressed);
            Key(EKeys::Two, IE_Pressed);
            Key(EKeys::Two, IE_Released);
            Key(EKeys::LeftAlt, IE_Released);
            TestTrue(TEXT("Left Alt+2 addresses the first line"), std::ranges::any_of(Session.PendingCommands,
                [&](const auto& Packet)
                {
                    const auto& Order = Packet.command;
                    return Order.kind == battle::CommandKind::OfficerOrder && Order.regiment == battle::RegimentId{1} &&
                        Order.officer_order == battle::OfficerOrderAction::HoldFormation && Order.unit == Officer;
                }));
        }
        Key(EKeys::G, IE_Pressed);
        Key(EKeys::G, IE_Released);
        TestTrue(TEXT("G queues an explicit exit, without opening the picker"),
            !Field->IsChoosingOfficer() && std::ranges::any_of(Session.PendingCommands, [&](const auto& Packet)
            { return Packet.command.kind == battle::CommandKind::ReleaseControl && Packet.command.unit == Officer; }));
        battle::ReleaseControl(Simulation, Officer);
        Field->UpdateOfficerCamera(.1f);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialStationTest, "RegimentBattle.Tutorials.StationInput",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialStationTest::RunTest(const FString&)
{
    FRegimentCrisisAutomationFixture Fixture;
    if (!TestTrue(TEXT("Input fixture"), Fixture.Start()))
        return false;
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(Fixture.World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(Fixture.World); };
    auto* Field = Fixture.Field;
    auto* Controller = Fixture.Controller;
    Controller->PlayerInput = NewObject<UPlayerInput>(Controller);
    FMissionPreset Preset;
    if (!RegimentMissionTutorial::Load(ERegimentTutorial::Artillery, Preset))
        return false;
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
    if (!Created)
        return false;
    Field->Session.Reset(new FRegimentBattleSession(MoveTemp(Created.value), true, Preset.Field, Preset.Terrain));
    auto& Session = Fixture.Session();
    auto& Simulation = Session.Simulation;
    Session.HistoricalFigures.Init(ERegimentHistoricalFigure::None, int32(Simulation.units.size()));
    const auto Officer = RegimentOfficerOrders::FindOfficer(Simulation, 1);
    if (battle::AcquireControl(Simulation, Officer) != battle::Status::Ok)
        return false;
    auto* Leader = battle::FindUnit(Simulation, Officer);
    auto* Gun = battle::FindUnit(Simulation, battle::AssessManualFieldGun(Simulation, Officer).gun);
    if (!TestNotNull(TEXT("The officer has a station"), Gun))
        return false;
    TestTrue(TEXT("The initial station is within reach"), Session.NearbyStation() == Gun);
    auto& Bindings = RegimentOfficerSettings();
    TGuardValue<FRegimentOfficerSettings> ResetBindings(Bindings, FRegimentOfficerSettings{});
    auto* Camera = Fixture.World->SpawnActor<ACameraActor>();
    Field->OfficerCamera = Camera;
    Field->PossessedOfficer = Officer.value;
    Field->OfficerHudState.bActive = true;
    Field->OfficerCameraYaw = 16.;
    Field->OfficerCameraPitch = -4.;
    const auto Key = [&](const FKey& Button, EInputEvent Edge)
    {
        Controller->PlayerInput->InputKey(FInputKeyEventArgs::CreateSimulated(Button, Edge,
            Edge == IE_Released ? 0.f : 1.f, 0, INPUTDEVICEID_NONE));
        Controller->PlayerInput->ProcessInputStack({}, 1.f / 60.f, false);
        Field->ProcessOfficerInput(Controller, Bindings, true);
    };
    Leader->pose.position = Gun->pose.position + battle::Vec3{0.f, 9.f, 0.f};
    Key(EKeys::E, IE_Pressed);
    TestTrue(TEXT("Away from the station E still turns the officer"), !Session.Station && Field->OfficerMotionTap.Z == 1);
    Key(EKeys::E, IE_Released);
    Leader->pose.position = Gun->pose.position + battle::Vec3{0.f, 2.f, 0.f};
    Field->UpdateArtilleryAim(.1f, *Camera);
    TestFalse(TEXT("Proximity alone does not capture primary"), Field->OfficerHudState.bOperatingFieldGun);
    Key(EKeys::E, IE_Pressed);
    Key(EKeys::E, IE_Released);
    Field->UpdateOfficerCamera(.1f);
    TestTrue(TEXT("E captures the station and anchors the camera to its model"), Field->OfficerHudState.bOperatingFieldGun &&
        FVector::Dist2D(Camera->GetActorLocation(), Session.WorldLocation(Gun->pose.position, Fixture.Origin())) < 160.);
    for (const bool bPause : {true, false})
    {
        const auto Toggle = [&]
        {
            if (bPause)
                Field->ToggleBattlePause();
            else
            {
                Key(EKeys::Tab, IE_Pressed);
                Key(EKeys::Tab, IE_Released);
            }
            Field->UpdateOfficerCamera(.1f);
        };
        const double Yaw = Field->OfficerCameraYaw;
        const double Pitch = Field->OfficerCameraPitch;
        const auto Target = Session.GunAim.target;
        Toggle();
        TestFalse(TEXT("Pause or Tab blocks direct controls"), Field->CanDirectControlOfficer());
        Key(EKeys::LeftMouseButton, IE_Pressed);
        Field->QueueOfficerMotion();
        Toggle();
        Field->QueueOfficerMotion();
        Key(EKeys::LeftMouseButton, IE_Released);
        TestTrue(TEXT("The blocked click does not fire or carry over"), Session.PendingCommands.empty());
        TestTrue(bPause ? TEXT("Pause preserves station and aim") : TEXT("Tab preserves station and aim"),
            Field->CanDirectControlOfficer() && Session.Station == Gun->id &&
            Field->OfficerCameraYaw == Yaw && Field->OfficerCameraPitch == Pitch &&
            Target && Session.GunAim.target == Target);
    }
    Key(EKeys::LeftMouseButton, IE_Pressed);
    Field->QueueOfficerMotion();
    TestTrue(TEXT("The primary press is routed only to this station"), Session.PendingCommands.size() == 1 &&
        Session.PendingCommands.front().command.kind == battle::CommandKind::FireFieldGun &&
        Session.PendingCommands.front().command.order.target_unit == Gun->id);
    Session.PendingCommands.clear();
    Key(EKeys::E, IE_Pressed);
    Field->QueueOfficerMotion();
    Key(EKeys::E, IE_Released);
    Field->UpdateOfficerCamera(.1f);
    TestTrue(TEXT("Exit restores the previous view without an E turn"), !Field->OfficerHudState.bOperatingFieldGun &&
        Field->OfficerCameraYaw == 16. && Field->OfficerCameraPitch == -4.);
    Key(EKeys::LeftMouseButton, IE_Released);
    Field->QueueOfficerMotion();
    TestTrue(TEXT("A held click cannot become an officer strike on exit"), Session.PendingCommands.empty());

    Key(EKeys::E, IE_Pressed);
    Key(EKeys::E, IE_Released);
    Key(EKeys::Q, IE_Pressed);
    Key(EKeys::E, IE_Pressed);
    Field->QueueOfficerMotion();
    TestTrue(TEXT("Consuming E leaves simultaneous Q turning available"), Field->OfficerCameraYaw < 16.);
    Key(EKeys::E, IE_Released);
    Key(EKeys::Q, IE_Released);
    Session.PendingCommands.clear();
    Field->OfficerCameraYaw = 16.;

    using Action = ERegimentOfficerInputAction;
    if (!TestTrue(TEXT("Camera can be rebound to E"), Bindings.Bind(Action::TurnRight, EKeys::Z) &&
        Bindings.Bind(Action::Camera, EKeys::E)))
        return false;
    Key(EKeys::E, IE_Pressed);
    Key(EKeys::E, IE_Released);
    TestTrue(TEXT("Contextual entry takes precedence over the camera key"), Session.Station == Gun->id);
    Key(EKeys::E, IE_Pressed);
    Key(EKeys::E, IE_Released);
    TestTrue(TEXT("Contextual exit takes precedence over the camera key"), !Session.Station);

    if (!TestTrue(TEXT("Movement can also be rebound to E"), Bindings.Bind(Action::Camera, EKeys::V) &&
        Bindings.Bind(Action::Forward, EKeys::E)))
        return false;
    Key(EKeys::E, IE_Pressed);
    Key(EKeys::E, IE_Released);
    Key(EKeys::E, IE_Pressed);
    Field->QueueOfficerMotion();
    TestTrue(TEXT("Held exit E cannot move the officer"), !Session.Station && Session.PendingCommands.empty());
    Key(EKeys::E, IE_Released);
    Leader->pose.position = Gun->pose.position + battle::Vec3{0.f, 9.f, 0.f};
    Key(EKeys::E, IE_Pressed);
    Field->QueueOfficerMotion();
    TestTrue(TEXT("After release E moves the officer away from the station"), Session.PendingCommands.size() == 1 &&
        Session.PendingCommands.front().command.kind == battle::CommandKind::MoveControlledUnit);
    Key(EKeys::E, IE_Released);
    Leader->pose.position = Gun->pose.position + battle::Vec3{0.f, 2.f, 0.f};
    Session.PendingCommands.clear();
    if (!TestTrue(TEXT("E and the primary button can be assigned to attack and camera"),
        Bindings.Bind(Action::Forward, EKeys::W) && Bindings.Bind(Action::Attack, EKeys::E) &&
        Bindings.Bind(Action::Camera, EKeys::LeftMouseButton)))
        return false;
    Key(EKeys::E, IE_Pressed);
    Key(EKeys::E, IE_Released);
    Field->UpdateOfficerCamera(.1f);
    Key(EKeys::LeftMouseButton, IE_Pressed);
    Field->QueueOfficerMotion();
    TestTrue(TEXT("E still toggles and primary still fires when attack is remapped to E"),
        Session.Station == Gun->id && Session.PendingCommands.size() == 1 &&
        Session.PendingCommands.front().command.kind == battle::CommandKind::FireFieldGun &&
        Bindings.Key(Action::Attack) == EKeys::E);
    FRegimentTutorialProgress Progress(ERegimentTutorial::Artillery, Simulation);
    Progress.Update(Simulation, false, Session.Station);
    TestTrue(TEXT("The lesson shows the station binding"), Progress.Status().ToString().Contains(TEXT("ЛКМ")));
    Key(EKeys::LeftMouseButton, IE_Released);
    Key(EKeys::E, IE_Pressed);
    Key(EKeys::E, IE_Released);
    Session.PendingCommands.clear();
    Bindings = FRegimentOfficerSettings{};
    Key(EKeys::E, IE_Pressed);
    Key(EKeys::E, IE_Released);
    Field->ToggleBattlePause();
    Gun->alive = false;
    Field->UpdateOfficerCamera(.1f);
    Field->ToggleBattlePause();
    TestTrue(TEXT("Losing the station restores direct officer control"), !Field->OfficerHudState.bOperatingFieldGun &&
        Field->OfficerCameraYaw == 16. && Field->OfficerCameraPitch == -4.);
    Gun->alive = true;
    Key(EKeys::E, IE_Pressed);
    Key(EKeys::E, IE_Released);
    Field->UpdateOfficerCamera(.1f);
    if (!TestTrue(TEXT("The station can be entered again"), Session.Station == Gun->id))
        return false;
    battle::ReleaseControl(Simulation, Officer);
    Field->UpdateOfficerCamera(.1f);
    TestTrue(TEXT("Leaving possession clears the station, overlay and camera"), !Session.Station &&
        !Field->OfficerHudState.bOperatingFieldGun && !Field->OfficerCamera.IsValid() && Session.ArtilleryLines.IsEmpty());
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMergonAmbushOrderTest, "RegimentBattle.Mergon.AmbushOrders",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMergonAmbushOrderTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The real First Encounter preset loads"),
            RegimentMissionPresets::LoadBuiltIn(MissionFirstEncounterId, Preset)))
        return false;
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("The authored encounter creates its tactical world"), bool(Created)))
        return false;
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Ambush command game world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Field = World->SpawnActor<ARegimentBattleField>();
    if (!TestNotNull(TEXT("Battlefield"), Field))
        return false;
    Field->Session.Reset(new FRegimentBattleSession(std::move(Created.value), false, Preset.Field, Preset.Terrain));
    auto& Session = *Field->Session;
    auto& Simulation = Session.Simulation;
    Session.Opening.Reset();
    Session.MissionProgress.Emplace(Preset, Simulation);
    const battle::RegimentId Recipient{1};
    const battle::RegimentId Hidden{MissionRegimentsPerTeam + 2};
    const battle::RegimentId Scout{MissionRegimentsPerTeam + 4};
    const auto* HiddenCompany = battle::FindRegiment(Simulation, Hidden);
    const auto* ScoutCompany = battle::FindRegiment(Simulation, Scout);
    if (!TestTrue(TEXT("Attack orders have a live scout and a separate hidden company"),
            HiddenCompany && Session.MissionProgress->HidesRegiment(Hidden) && ScoutCompany && !ScoutCompany->units.empty()))
        return false;
    const auto& Nodes = Simulation.command_state->hierarchy.nodes;
    const auto Leaf = std::ranges::find(Nodes, Recipient, &battle::command::CommandNode::regiment);
    if (!TestTrue(TEXT("The vanguard can be commanded by its own officer"), Leaf != Nodes.end()))
        return false;
    const auto Officer = std::ranges::find(Simulation.officers, Leaf->commander, &battle::OfficerSpec::id);
    if (!TestTrue(TEXT("The vanguard officer is deployed"), Officer != Simulation.officers.end()))
        return false;
    Simulation.controlled = Officer->unit;
    battle::FindUnit(Simulation, Simulation.controlled)->control = battle::ControlMode::PlayerControlled;
    Field->OfficerHudState.bActive = true;
    Field->SelectedOfficerRegiment = Recipient.value;
    Field->OfficerHudState.bCanCommand = battle::CanCommandRegiment(Simulation, Simulation.controlled, Recipient);
    Field->IssueOfficerOrder(ERegimentPlayerOrder::MeleeAssault);
    TestTrue(TEXT("The officer enters target selection with ambush companies concealed"),
        Session.PlotOrder == ERegimentPlayerOrder::MeleeAssault);
    TestTrue(TEXT("The target picker accepts the exposed road scout"),
        RegimentOfficerOrders::PointedEnemy(Simulation, ScoutCompany->pose.position) == Scout);
    TestFalse(TEXT("The target picker masks the unreleased formation"),
        bool(RegimentOfficerOrders::PointedEnemy(Simulation, HiddenCompany->pose.position)));

    const battle::RegimentId Flank{uint64(MissionRosterIndex(0, 7) + 1)};
    const battle::RegimentId HiddenFlank{uint64(MissionRosterIndex(1, 8) + 1)};
    const auto FlankLeaf = std::ranges::find(Nodes, Flank, &battle::command::CommandNode::regiment);
    if (!TestTrue(TEXT("The second-block flank has a command leaf"), FlankLeaf != Nodes.end()))
        return false;
    const auto FlankOfficer = std::ranges::find(Simulation.officers, FlankLeaf->commander, &battle::OfficerSpec::id);
    if (!TestTrue(TEXT("The second-block flank officer can take control"), FlankOfficer != Simulation.officers.end() &&
            battle::AcquireControl(Simulation, FlankOfficer->unit) == battle::Status::Ok))
        return false;
    Field->RefreshRegimentCards();
    Field->SelectRegimentCard(Flank.value, false);
    TestEqual(TEXT("The tactical HUD selects the second-block flank card"), Field->GetSelectedRegimentCard(), Flank.value);
    Field->OfficerHudState.bCanCommand = battle::CanCommandRegiment(Simulation, FlankOfficer->unit, Flank);
    Field->IssueOfficerOrder(ERegimentPlayerOrder::MeleeAssault);
    TestTrue(TEXT("The second-block flank can enter target selection"), Session.PlotOrder == ERegimentPlayerOrder::MeleeAssault);
    const auto* Ambushers = battle::FindRegiment(Simulation, HiddenFlank);
    if (!TestTrue(TEXT("The second-block enemy remains off the field before release"),
            Ambushers && Session.MissionProgress->HidesRegiment(HiddenFlank) &&
            !RegimentOfficerOrders::PointedEnemy(Simulation, Ambushers->pose.position)))
        return false;
    Simulation.tick = battle::Tick(Preset.Roster[MissionRosterIndex(1, 8)].ArrivalSeconds) *
        FRegimentBattlePlayback::StepsPerSecond;
    Session.MissionProgress->Update(Simulation);
    if (!TestTrue(TEXT("The second-block ambush has deployed"), !Ambushers->units.empty()))
        return false;
    TestTrue(TEXT("The tactical target picker accepts the released second-block flank"), std::ranges::any_of(Ambushers->units,
        [&](const auto Member)
        {
            const auto* Unit = battle::FindUnit(Simulation, Member);
            return Unit && RegimentOfficerOrders::PointedEnemy(Simulation, Unit->pose.position) == HiddenFlank;
        }));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentVoiceOrdersInputContextTest, "RegimentBattle.VoiceOrders.InputContext",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentVoiceOrdersInputContextTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Input fixture world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Field = World->SpawnActor<ARegimentBattleField>();
    auto* Controller = World->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("Battlefield"), Field) || !TestNotNull(TEXT("Player controller"), Controller))
        return false;
    Controller->PlayerInput = NewObject<UPlayerInput>(Controller);

    battle::World Simulation;
    Simulation.tick = 20;
    Simulation.scenario.rules.local_player_signals = true;
    Simulation.scenario.rules.regiment_tactics = true;
    Simulation.controlled = {1};
    auto& Regiment = Simulation.regiments.emplace_back();
    Regiment.id = {1};
    Regiment.units = {{1}, {2}};
    Simulation.units.resize(2);
    Simulation.units[0].id = {1};
    Simulation.units[0].regiment = {1};
    Simulation.units[0].control = battle::ControlMode::PlayerControlled;
    Simulation.units[1].id = {2};
    Simulation.units[1].regiment = {1};
    Simulation.units[1].pose.position.x = 2.f;
    Simulation.officers.push_back({{1}, {1}, 2, .8f, .8f, .8f, 18.f});
    Field->Session.Reset(new FRegimentBattleSession(std::move(Simulation), false, {}, battle::MarchTerrain::OpenField));
    auto& Session = *Field->Session;
    Session.Opening.Reset();
    Field->OfficerHudState.bActive = true;
    Field->SelectedOfficerRegiment = 1;
    // This fixture polls input without the normal officer HUD refresh.
    Field->OfficerHudState.bCanCommand = battle::CanCommandRegiment(
        Session.Simulation, Session.Simulation.controlled, {Field->SelectedOfficerRegiment});

    {
        battle::OfficerPresenceDisplay Display;
        Display.position = battle::OfficerPresencePosition::Ahead;
        Display.order_response = .14f;
        Display.panic_risk = -.08f;
        Display.melee_pressure = .21f;
        FRegimentOfficerHudState Card;
        DescribeOfficerPresence(Display, Card);
        TestTrue(TEXT("The ahead bonus survives beside a second live effect"),
            Card.PresenceEffects.ToString().StartsWith(FText::Format(LOCTEXT("PresenceAssaultShort", "натиск {0}"),
                PresenceValue(Display.melee_pressure)).ToString()));
        Display.position = battle::OfficerPresencePosition::Front;
        Display.morale_loss = -.16f;
        DescribeOfficerPresence(Display, Card);
        TestTrue(TEXT("The front rank shows its morale effect before general response and panic bonuses"),
            Card.PresenceEffects.ToString().StartsWith(FText::Format(LOCTEXT("PresenceMoraleShort", "потеря духа {0}"),
                PresenceValue(Display.morale_loss)).ToString()));
    }
    using VoiceAction = battle::OfficerOrderAction;
    auto& Rules = Session.Simulation.scenario.rules;
    Rules.local_player_signals = false;
    Field->UpdateVoiceOrderReadiness();
    TestFalse(TEXT("Disabled signals offer no field voice shortcut"), Field->GetVoiceOrderRow(VoiceAction::FollowMe).bReady);
    Rules.local_player_signals = true;
    Rules.regiment_tactics = false;
    Session.VoiceOrderReadiness.Reset();
    Field->UpdateVoiceOrderReadiness();
    TestTrue(TEXT("Field shortcuts use per-action readiness even while the command sheet is closed"),
        !Field->OfficerCommandsOpen() && Field->GetVoiceOrderRow(VoiceAction::FollowMe).bReady &&
        !Field->GetVoiceOrderRow(VoiceAction::HoldFormation).bReady && Field->GetVoiceOrderRow(VoiceAction::CloseRanks).bReady);
    Field->ToggleOfficerCommands();
    TestTrue(TEXT("Opening Tab refreshes the other orders before another simulation tick"),
        Field->OfficerCommandsOpen() && Field->GetVoiceOrderRow(VoiceAction::Advance).bReady);
    Field->ToggleOfficerCommands();
    TestTrue(TEXT("Closing Tab restores the field-only action set on the same tick"),
        !Field->OfficerCommandsOpen() && !Field->GetVoiceOrderRow(VoiceAction::Advance).bReady &&
        Field->GetVoiceOrderRow(VoiceAction::CloseRanks).bReady);
    Rules.regiment_tactics = true;
    Session.VoiceOrderReadiness.Reset();

    FRegimentOfficerSettings Bindings;
    const auto Key = [&](const FKey& Button, EInputEvent Edge)
    {
        Controller->PlayerInput->InputKey(FInputKeyEventArgs::CreateSimulated(Button, Edge,
            Edge == IE_Released ? 0.f : 1.f, 0, INPUTDEVICEID_NONE));
    };
    const auto Frame = [&]
    {
        Controller->PlayerInput->ProcessInputStack({}, 1.f / 60.f, false);
        Field->ProcessOfficerInput(Controller, Bindings, true);
    };
    using A = battle::PersonalCombatAction;
    Frame();
    Key(EKeys::LeftMouseButton, IE_Pressed);
    Frame();
    auto Personal = Session.PersonalInput.TakeStep({1}, false);
    if (!TestTrue(TEXT("A regular primary press has started a real strike"),
        Personal.size() == 1 && Personal.front().Command.personal_action == A::BeginStrike))
        return false;

    Session.OfficerImpactAt = 12.;
    Key(EKeys::LeftAlt, IE_Pressed);
    Key(EKeys::Four, IE_Pressed);
    Key(EKeys::Five, IE_Pressed);
    Key(EKeys::LeftMouseButton, IE_Released);
    Frame();
    const auto IsCloseRanks = [](const battle::CommandEnvelope& Entry)
    {
        return Entry.command.kind == battle::CommandKind::OfficerOrder &&
            Entry.command.officer_order == battle::OfficerOrderAction::CloseRanks && Entry.command.regiment == battle::RegimentId{1};
    };
    TestTrue(TEXT("Two digit edges dispatch one voice order and no legacy order"),
        Session.PendingCommands.size() == 1 && IsCloseRanks(Session.PendingCommands.front()) && !Session.PlotOrder);
    Personal = Session.PersonalInput.TakeStep({1}, false);
    TestTrue(TEXT("A voice shortcut delivers the same-frame strike release"),
        Personal.size() == 1 && Personal.front().Command.personal_action == A::ReleaseStrike);
    TestEqual(TEXT("The shortcut preserves ongoing personal feedback"), Session.OfficerImpactAt, 12.);

    Session.PendingCommands.clear();
    Key(EKeys::LeftAlt, IE_Released);
    Key(EKeys::Four, IE_Pressed);
    Key(EKeys::Five, IE_Pressed);
    Frame();
    TestTrue(TEXT("Repeated press events cannot leak through after Alt is released first"),
        Session.PendingCommands.empty() && !Session.PlotOrder);
    Key(EKeys::Four, IE_Released);
    Key(EKeys::Five, IE_Released);
    Frame();

    Field->SelectedOfficerRegiment = 0;
    Key(EKeys::LeftAlt, IE_Pressed);
    Key(EKeys::Four, IE_Pressed);
    Key(EKeys::RightMouseButton, IE_Pressed);
    Frame();
    Personal = Session.PersonalInput.TakeStep({1}, false);
    TestTrue(TEXT("An unavailable voice order still keeps a simultaneous guard press"),
        Session.PendingCommands.empty() && Session.VoiceOrderReceipt && !Session.VoiceOrderReceipt->Rejection.IsEmpty() &&
        Personal.size() == 1 && Personal.front().Command.personal_action == A::Parry);
    Key(EKeys::LeftAlt, IE_Released);
    Key(EKeys::Four, IE_Released);
    Key(EKeys::RightMouseButton, IE_Released);
    Frame();

    Field->SelectedOfficerRegiment = 1;
    TestTrue(TEXT("An existing standalone Alt binding is legal"), Bindings.Bind(ERegimentOfficerInputAction::BattleCry, EKeys::LeftAlt));
    Frame();
    Key(EKeys::LeftAlt, IE_Pressed);
    Key(EKeys::Four, IE_Pressed);
    Frame();
    Personal = Session.PersonalInput.TakeStep({1}, false);
    TestTrue(TEXT("A remapped Alt keeps its personal action and the digits cannot dispatch"),
        Session.PendingCommands.empty() && !Session.PlotOrder && Personal.size() == 1 &&
        Personal.front().Command.personal_action == A::BattleCry);
    Key(EKeys::LeftAlt, IE_Released);
    Key(EKeys::Four, IE_Released);
    Frame();
    Key(EKeys::Four, IE_Pressed);
    Frame();
    TestTrue(TEXT("A fresh plain Four restores legacy melee targeting"),
        Session.PlotOrder && *Session.PlotOrder == ERegimentPlayerOrder::MeleeAssault);
    Bindings = {};
    Key(EKeys::Four, IE_Released);
    Field->ToggleOfficerCommands();
    Field->ToggleOfficerCommands();
    Frame();
    TestTrue(TEXT("Tab cancels melee targeting then opens the order sheet"),
        Field->OfficerCommandsOpen() && !Session.PlotOrder && Session.PendingCommands.empty());
    Key(EKeys::LeftAlt, IE_Pressed);
    Key(EKeys::Four, IE_Pressed);
    Frame();
    TestTrue(TEXT("The same shortcut dispatches from Tab without a melee plot"),
        Field->OfficerCommandsOpen() && !Session.PlotOrder && Session.PendingCommands.size() == 1 &&
        IsCloseRanks(Session.PendingCommands.front()));
    return !HasAnyErrors();
}
#endif

void ARegimentBattleField::QueueOfficerMotion()
{
    auto* Controller = GetWorld()->GetFirstPlayerController();
    auto& World = Session->Simulation;
    const auto* Unit = battle::FindUnit(World, World.controlled);
    if (!Controller || !Unit || !Unit->alive || std::ranges::any_of(Session->VisibleCommands(), ChangesControlledUnit))
    {
        Session->Ladder.Reset();
        if (Unit && Unit->alive)
            QueuePersonalOfficerActions(false);
        else
            SuspendPersonalOfficerInput();
        return;
    }
    if (Session->Ladder)
    {
        const auto& Ladder = Session->Ladder.GetValue();
        if (Ladder.Officer == Unit->id)
        {
            ClearOfficerDirectInput();
            QueuePersonalOfficerActions(false);
            battle::Command Command;
            Command.unit = Unit->id;
            if (World.tick >= Ladder.EndsAt)
            {
                Command.kind = battle::CommandKind::UseFortressLadder;
                Command.pose.position = Ladder.Destination;
                Session->Ladder.Reset();
            }
            else
                Command.kind = battle::CommandKind::MoveControlledUnit;
            Session->QueueCommand(Command);
            return;
        }
        Session->Ladder.Reset();
    }

    const bool bMovingAllowed = CanDirectControlOfficer();
    if (Session->Station)
    {
        if (!Session->NearbyStation())
            LeaveFieldGun();
        else
        {
            QueuePersonalOfficerActions(bMovingAllowed);
            if (battle::Length(Unit->desired_velocity) > .01f)
            {
                battle::Command Stop;
                Stop.unit = Unit->id;
                Stop.kind = battle::CommandKind::MoveControlledUnit;
                Session->QueueCommand(Stop);
            }
            return;
        }
    }
    const auto Axis = [this, Controller, bMovingAllowed](const FKey& Positive, const FKey& Negative, int32 Tap)
    {
        if (!bMovingAllowed)
            return 0;
        const bool bPositive = Session->OfficerKeyHeld(*Controller, Positive);
        const bool bNegative = Session->OfficerKeyHeld(*Controller, Negative);
        return bPositive || bNegative ? int32(bPositive) - int32(bNegative) : Tap;
    };
    using InputAction = ERegimentOfficerInputAction;
    const auto& Bindings = RegimentOfficerSettings();
    const int32 Turn = Axis(Bindings.Key(InputAction::TurnRight), Bindings.Key(InputAction::TurnLeft), OfficerMotionTap.Z);
    const bool bDragon = Unit->dragon_body_wound_limit > 0;
    const bool bFirstPerson = Bindings.IsFirstPerson();
    const bool bIntactMagicCircle = bool(battle::ControlledMagicCircleRegiment(World));
    const double TurnDegrees = double(Turn) * 180.0 * FRegimentBattlePlayback::StepSeconds;
    if ((bFirstPerson || bIntactMagicCircle || bDragon) && Turn)
        OfficerCameraYaw = FMath::UnwindDegrees(OfficerCameraYaw + TurnDegrees);
    const float Yaw = OfficerCamera.IsValid() || bIntactMagicCircle
        ? float(FMath::DegreesToRadians(OfficerCameraYaw)) : Unit->pose.yaw;
    if (bMovingAllowed && bDragon && FMath::Abs(std::remainder(Yaw - Unit->pose.yaw, 2.f * battle::Pi)) > .002f)
    {
        battle::Command Face;
        Face.kind = battle::CommandKind::FaceControlledUnit;
        Face.unit = Unit->id;
        Face.pose.yaw = Yaw;
        Session->QueueCommand(Face);
    }
    QueueOfficerActions(Yaw, bMovingAllowed);
    QueuePersonalOfficerActions(bMovingAllowed && CanUsePersonalOfficerInput());
    const auto Follower = std::ranges::find(World.regiments, Unit->id, &battle::RegimentState::following_officer);
    const bool bFollowing = Follower != World.regiments.end() && !Follower->panic && !Follower->melee_engaged &&
        !battle::IsDeploying(World, *Follower);
    const bool bInCommandRank = bFollowing && Follower->follow_position != battle::RegimentFollowPosition::BehindOfficer;
    const float CommandYaw = bInCommandRank && !bFirstPerson && !bIntactMagicCircle
        ? std::remainder(Unit->pose.yaw + float(FMath::DegreesToRadians(TurnDegrees)), 2.f * battle::Pi)
        : Yaw;
    const int32 Advance = Axis(Bindings.Key(InputAction::Forward), Bindings.Key(InputAction::Backward), OfficerMotionTap.X);
    const int32 Strafe = bInCommandRank ? 0 :
        Axis(Bindings.Key(InputAction::Right), Bindings.Key(InputAction::Left), OfficerMotionTap.Y);
    const auto Direction = battle::Forward(CommandYaw) * float(bInCommandRank ? FMath::Max(0, Advance) : Advance) +
        battle::Right(Yaw) * float(Strafe);
    OfficerMotionTap = FIntVector(0, 0, 0);
    const FKey& Run = Bindings.Key(InputAction::Run);
    const bool bRunning = bOfficerRunTap || Session->OfficerKeyHeld(*Controller, Run) ||
        (Run == EKeys::LeftShift && Controller->IsInputKeyDown(EKeys::RightShift));
    bOfficerRunTap = false;
    battle::Command Command;
    Command.unit = Unit->id;
    if (battle::Length(Direction) > .01f)
    {
        float Speed = FRegimentOfficerInput::Speed(Unit->speed, bRunning);
        if (!bRunning && bFollowing && !bInCommandRank)
            Speed = FMath::Min(Speed, battle::FormationTravelSpeed(World, *Follower) * .85f);
        Command.kind = battle::CommandKind::MoveControlledUnit;
        Command.velocity = Direction * (Speed / battle::Length(Direction));
        Command.rear_rank_march = bInCommandRank && Advance > 0;
    }
    else if (Turn && !bIntactMagicCircle && !bDragon)
    {
        Command.kind = battle::CommandKind::FaceControlledUnit;
        Command.pose.yaw = bFirstPerson || bDragon ? Yaw : std::remainder(Unit->pose.yaw +
            float(FMath::DegreesToRadians(TurnDegrees)), 2.f * battle::Pi);
    }
    else if (Unit->rear_rank_march || battle::Length(Unit->desired_velocity) > .01f)
    {
        Command.kind = battle::CommandKind::MoveControlledUnit;
    }
    else
        return;
    Session->QueueCommand(Command);
}

void ARegimentBattleField::RestoreOfficerCamera()
{
    LeaveFieldGun();
    if (auto* Camera = OfficerCamera.Get())
    {
        if (auto* Controller = GetWorld()->GetFirstPlayerController(); Controller && Controller->GetViewTarget() == Camera)
            if (auto* Previous = PreviousBattleView.Get())
                Controller->SetViewTarget(Previous);
        Camera->Destroy();
        bOfficerPresentationDirty = true;
    }
    OfficerCamera.Reset();
    OfficerViewBlade.Reset();
    OfficerGuardAlpha = 0.0;
    OfficerAimSeconds = OfficerCueSeconds = 0.f;
    OfficerHudState.AimPoint.Reset();
    OfficerHudState.ImpactPoint.Reset();
    OfficerHudState.CombatText = FText::GetEmpty();
    OfficerHudState.CombatCue = ERegimentOfficerCombatCue::None;
    OfficerHudState.bIncomingArrow = false;
    if (Session)
    {
        Session->OfficerViewOffhandAxe.Reset();
        Session->OfficerViewShield.Reset();
        Session->OfficerSwing.Reset();
        Session->TrackOfficerMotion({});
    }
    PreviousBattleView.Reset();
    ClearOfficerDirectInput();
    OfficerInput = {};
    SetOfficerMouseCapture(false);
}

void ARegimentBattleField::UpdateOfficerViewShield(ACameraActor& Camera, const battle::UnitState& Officer,
    const FVector& Deflection)
{
    auto* Shield = Session->OfficerViewShield.Get();
    const int32 Index = int32(&Officer - Session->Simulation.units.data());
    const int32 Team = battle::UnitTeam(Session->Simulation, Officer) ? 1 : 0;
    const auto Style = OfficerHudState.PersonalCombat.bEligible && Session->HistoricalFigures.IsValidIndex(Index)
        ? Session->EquippedShield(Team, Session->HistoricalFigures[Index], false, Officer, Session->CommandFigure(Officer.id))
        : TOptional<ERegimentAncientShield>{};
    const auto* Painted = Style ? Session->AncientShields.Find(*Style) : nullptr;
    if (!Painted || !Painted->Mesh)
    {
        if (Shield)
            Shield->SetVisibility(false);
        return;
    }
    if (!Shield)
    {
        Shield = NewFigureProp(Camera, *Camera.GetCameraComponent(), *Painted->Mesh, nullptr);
        Shield->SetCastShadow(false);
        Session->OfficerViewShield = Shield;
    }
    if (Shield->GetStaticMesh() != Painted->Mesh.Get())
    {
        Shield->SetStaticMesh(Painted->Mesh.Get());
        Shield->EmptyOverrideMaterials();
    }
    if (Painted->PaintSlot != INDEX_NONE)
    {
        auto* Paint = Session->ShieldPaint[Team] ? Session->ShieldPaint[Team].Get() : FactionMaterials[Team].Get();
        if (Shield->GetMaterial(Painted->PaintSlot) != Paint)
            Shield->SetMaterial(Painted->PaintSlot, Paint);
    }
    const auto Bounds = Painted->Mesh->GetBounds();
    Shield->SetRelativeTransform(RegimentOfficerView::ShieldPose(OfficerGuardAlpha, Deflection,
        Bounds.Origin, Bounds.BoxExtent.Z * 2.));
    Shield->SetVisibility(true);
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOfficerShieldViewTest, "RegimentBattle.Presentation.PersonalCombat.ShieldView",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOfficerShieldViewTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Shield fixture world"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Field = World->SpawnActor<ARegimentBattleField>();
    auto* Camera = World->SpawnActor<ACameraActor>();
    if (!TestNotNull(TEXT("Battlefield"), Field) || !TestNotNull(TEXT("Officer camera"), Camera))
        return false;
    battle::World Simulation;
    Simulation.controlled = {1};
    auto& Officer = Simulation.units.emplace_back();
    Officer.id = {1};
    Officer.alive = true;
    Officer.control = battle::ControlMode::PlayerControlled;
    Simulation.officers.push_back({{1}, {1}, 2, .8f, .8f, .8f, 18.f});
    Field->Session.Reset(new FRegimentBattleSession(std::move(Simulation), false, {}, battle::MarchTerrain::OpenField));
    auto& Session = *Field->Session;
    const auto& Unit = Session.Simulation.units.front();
    TestTrue(TEXT("The shield fixture uses a real command officer"), Session.CommandFigure(Unit.id) == ECommandFigure::Officer);
    Field->OfficerHudState.PersonalCombat.bEligible = battle::InspectPersonalCombat(Session.Simulation, Unit.id).eligible;
    const auto Dress = RegimentHistoricalOfficerStyle(TEXT("rome"), Unit, TEXT("ancient"), true);
    Session.HistoricalFigures.Add(Dress);
    const auto Style = Session.EquippedShield(0, Dress, false, Unit, Session.CommandFigure(Unit.id));
    if (!TestTrue(TEXT("The Roman officer wears the historical scutum"), Style == ERegimentAncientShield::Scutum))
        return false;
    auto& Gear = Session.AncientShields.Add(*Style);
    Gear.Create(*Field, BuildRegimentAncientShield(*Style), nullptr);
    Field->OfficerGuardAlpha = 1.;
    Field->UpdateOfficerViewShield(*Camera, Unit, FVector::ZeroVector);
    auto* Shield = Session.OfficerViewShield.Get();
    if (!TestNotNull(TEXT("The first-person view mounts the actual shield"), Shield))
        return false;
    TestTrue(TEXT("The camera shield uses the same mesh as the officer's kit"),
        Shield->IsVisible() && Shield->GetStaticMesh() == Gear.Mesh.Get());
    const FVector Origin = Gear.Mesh->GetBounds().Origin;
    const auto Rest = Shield->GetRelativeTransform();
    Field->UpdateOfficerViewShield(*Camera, Unit, FVector(-.8, .6, 0.));
    const auto Deflected = Shield->GetRelativeTransform();
    TestTrue(TEXT("First-person impact moves the shield back and to the side"),
        Deflected.TransformPosition(Origin).X < Rest.TransformPosition(Origin).X - 5. &&
        Deflected.TransformPosition(Origin).Y > Rest.TransformPosition(Origin).Y + 4.);
    Session.HistoricalFigures[0] = RegimentHistoricalOfficerStyle(TEXT("france"), Unit, TEXT("napoleonic"), true);
    Field->UpdateOfficerViewShield(*Camera, Unit, FVector::ZeroVector);
    TestFalse(TEXT("A Napoleonic officer does not inherit the Roman shield"), Shield->IsVisible());
    return !HasAnyErrors();
}
#endif

void ARegimentBattleField::UpdateOfficerViewBlade(ACameraActor& Camera, double Swing)
{
    const auto* Officer = battle::FindUnit(Session->Simulation, Session->Simulation.controlled);
    const FVector Deflection = Officer ? FRotator(0., OfficerCameraYaw, 0.).UnrotateVector(
        Session->ParryContact.Deflection(Officer->id, FPlatformTime::Seconds())) : FVector::ZeroVector;
    if (Officer)
        UpdateOfficerViewShield(Camera, *Officer, Deflection);
    bool bDagger = Officer && Officer->dagger_drawn;
    const FAncientMeshBatch* Authored = nullptr;
    bool bStaff = false;
    bool bDualAxes = false;
    if (Officer)
    {
        const int32 Index = int32(Officer - Session->Simulation.units.data());
        if (Session->HistoricalFigures.IsValidIndex(Index))
        {
            const auto Dress = Session->HistoricalFigures[Index];
            const bool bBansrotWeapon = UsesBansrotWeapon(Session->CommandFigure(Officer->id), Dress);
            if (bBansrotWeapon)
                bDagger = false;
            bDualAxes = !bDagger && Dress == ERegimentHistoricalFigure::BerserkerDualAxes;
            bStaff = (Session->ZombieNecromancers.Contains(Officer->id.value) || OfficerHudState.bMage) &&
                RegimentFantasyMageFigure(Dress);
            if (bDualAxes || bStaff || bBansrotWeapon || (!bDagger && UsesWardenBlade(Session->CommandFigure(Officer->id), Dress)))
                Authored = Session->RiggedWeapons.Find(Dress);
        }
    }
    const bool bAuthored = Authored && Authored->Mesh;
    bDualAxes &= bAuthored;
    if (auto* Offhand = Session->OfficerViewOffhandAxe.Get(); Offhand && !bDualAxes)
        Offhand->SetVisibility(false);
    auto* Weapon = bAuthored ? Authored->Mesh.Get() : bDagger && SwordsmanWeapon ? SwordsmanWeapon.Get()
        : CaptainWeapon ? CaptainWeapon.Get() : SwordsmanWeapon.Get();
    if (!Weapon)
        return;
    if (!OfficerViewBlade.IsValid())
    {
        auto* Blade = NewFigureProp(Camera, *Camera.GetCameraComponent(), *Weapon,
            bAuthored ? nullptr : WeaponMaterial.Get());
        Blade->SetCastShadow(false);
        OfficerViewBlade = Blade;
    }
    auto* Blade = OfficerViewBlade.Get();
    if (Blade->GetStaticMesh() != Weapon)
    {
        Blade->SetStaticMesh(Weapon);
        Blade->EmptyOverrideMaterials();
        if (!bAuthored)
            Blade->SetMaterial(0, WeaponMaterial.Get());
    }
    const auto Bounds = Weapon->GetBounds();
    if (bDualAxes)
    {
        if (!Session->OfficerViewOffhandAxe.IsValid())
        {
            auto* Offhand = NewFigureProp(Camera, *Camera.GetCameraComponent(), *Weapon, nullptr);
            Offhand->SetCastShadow(false);
            Session->OfficerViewOffhandAxe = Offhand;
        }
        const auto* Attack = Session->Attacks.Find(Officer->id.value);
        const double Tick = double(Session->Simulation.tick) - 1. + Session->VisualAlpha();
        const double Phase = Officer->parry_until > Session->Simulation.tick ? 0. : DualAxeAttackPhase(Attack, Tick);
        const double Scale = 58. / FMath::Max(1., 2. * Bounds.BoxExtent.Z);
        const FQuat ViewAngle(FVector::UpVector, FMath::DegreesToRadians(12.));
        const auto Present = [&](UStaticMeshComponent& Axe, bool bOffhand)
        {
            const auto Pose = RegimentDualAxePose(Phase, bOffhand);
            const auto Rest = RegimentDualAxePose(0., bOffhand);
            const FVector Travel = (Pose.GetLocation() - Rest.GetLocation()) * .52;
            const FQuat Rotation = ViewAngle * Pose.GetRotation();
            const FVector Center = FVector(53, bOffhand ? -29. : 29., -24.) + Travel;
            Axe.SetRelativeTransform(FTransform(Rotation, Center - Rotation.RotateVector(Bounds.Origin * Scale), FVector(Scale)));
            Axe.SetVisibility(true);
        };
        Present(*Blade, false);
        Present(*Session->OfficerViewOffhandAxe.Get(), true);
        return;
    }
    const int32 Longest = Bounds.BoxExtent.GetAbsMax() == Bounds.BoxExtent.Z ? 2
        : Bounds.BoxExtent.X >= Bounds.BoxExtent.Y ? 0 : 1;
    FVector MeshAxis = FVector::ZeroVector;
    MeshAxis[Longest] = 1.0;
    const FVector Rest(.12, -.24, .96);
    const FVector Guard(.11, -.96, .26);
    const auto Variant = Session->OfficerSwing ? Session->OfficerSwing->Variant : ERegimentStrikeVariant::First;
    static const FVector BladeDirections[] = {{.45, -1.0, .15}, {.66, -.05, -.74}, {.47, .83, .43}};
    static const FVector DaggerDirections[] = {{1.0, -.17, .08}, {.65, .02, -.76}, {.78, -.42, .47}};
    static const FVector BladeTravel[] = {{12, -38, 17}, {15, -12, 38}, {13, 14, 24}};
    static const FVector DaggerTravel[] = {{19, -17, 7}, {11, -7, 26}, {13, -32, 12}};
    const int32 Index = int32(Variant);
    const FVector Attack = (bDagger ? DaggerDirections : BladeDirections)[Index];
    const FVector Travel = (bDagger ? DaggerTravel : BladeTravel)[Index];
    const FVector Direction = (FMath::Lerp(FMath::Lerp(Rest, Attack, Swing), Guard, OfficerGuardAlpha) +
        Deflection * .35).GetSafeNormal();
    const FQuat Rotation = FQuat::FindBetweenNormals(MeshAxis, Direction);
    const double Scale = (bStaff && bAuthored ? 74.0 : bDagger ? 27.0 : 56.0) /
        FMath::Max(1.0, 2.0 * Bounds.BoxExtent[Longest]);
    const FVector Center = FMath::Lerp(FVector(56, 33, -29) + Travel * Swing, FVector(54, 8, -14), OfficerGuardAlpha) +
        Deflection * 8.;
    Blade->SetRelativeTransform(FTransform(Rotation, Center - Rotation.RotateVector(Bounds.Origin * Scale), FVector(Scale)));
    Blade->SetVisibility(true);
}

bool ARegimentBattleField::UpdateOfficerCombatEvents()
{
    auto& World = Session->Simulation;
    auto& GunShots = Session->PersonalGunShots;
    for (auto Shot = GunShots.CreateIterator(); Shot; ++Shot)
        if (Shot.Value().Value < World.tick)
            Shot.RemoveCurrent();
    const auto Windup = Session->AttemptedMeleeWindup;
    Session->AttemptedMeleeWindup = 0;
    if (!World.controlled || PossessedOfficer != World.controlled.value)
        return false;

    using ECue = ERegimentOfficerCombatCue;
    using Result = battle::PersonalCombatResult;
    const bool bDirect = CanUsePersonalOfficerInput();
    const double Now = FPlatformTime::Seconds();
    bool bFocusStarted = false;
    const auto Kick = [this, bDirect, Now](double Strength)
    {
        if (bDirect && Strength > 0.)
        {
            if (Session->OfficerImpactAt == Now)
                Strength = FMath::Max(Strength, Session->OfficerImpactStrength);
            Session->OfficerImpactAt = Now;
            Session->OfficerImpactStrength = Strength;
        }
    };
    ECue Cue = ECue::None;
    battle::UnitId Impact;
    bool bLaunched = false;
    for (const auto& Event : World.events)
    {
        if (Event.kind == battle::EventKind::AttackLaunched && Event.projectile)
            if (const auto* Gun = battle::FindUnit(World, Event.source); Gun && Gun->platform == battle::BattlePlatform::FieldGun)
                if (const auto* Officer = battle::FindUnit(World, World.controlled);
                    Officer && Officer->regiment == Gun->regiment && battle::CanCommandRegiment(World, Officer->id, Gun->regiment))
                    GunShots.Add(Event.id.value, TPair<battle::UnitId, battle::Tick>{Officer->id, Event.due_tick});
        const auto* GunShot = Event.cause ? GunShots.Find(Event.cause.value) : nullptr;
        const bool bOwnAttack = Event.source == World.controlled || (GunShot && GunShot->Key == World.controlled);
        const bool bIncoming = Event.target == World.controlled;
        switch (Event.kind)
        {
        case battle::EventKind::AttackLaunched:
            if (bOwnAttack)
            {
                bLaunched = true;
                if (!Event.projectile)
                    Session->OfficerSwing = FOfficerSwingVisual{Event.tick,
                        FMath::Max<battle::Tick>(1, Event.due_tick - Event.tick), OfficerStrikeVariant(Event),
                        Event.personal_result};
            }
            break;
        case battle::EventKind::Hit:
            if (bOwnAttack || (bIncoming && Event.amount > 0.f))
            {
                Cue = bOwnAttack ? (Event.amount > 0.f ? ECue::Hit : ECue::Armour) : ECue::Wounded;
                Impact = bOwnAttack ? Event.target : battle::UnitId{};
                const bool bPersonalWound = bIncoming &&
                    (OfficerHudState.PersonalCombat.bEligible || battle::IsPersonalStrike(Event.personal_result));
                Kick(RegimentOfficerView::HitKick(Event, bOwnAttack, bPersonalWound));
            }
            break;
        case battle::EventKind::Parried:
            if (bOwnAttack || bIncoming)
            {
                Cue = bOwnAttack ? ECue::Parried : ECue::Blocked;
                Impact = bOwnAttack ? Event.target : Event.source;
                if (bOwnAttack && (Event.personal_result == Result::Parry || Event.personal_result == Result::PerfectParry))
                {
                    Kick(Event.personal_result == Result::PerfectParry ? .70 : .48);
                    if (bDirect)
                    {
                        Session->OfficerGuardContactAt = Now;
                        if (const auto* Defender = battle::FindUnit(World, Event.source))
                        {
                            const auto* Attacker = battle::FindUnit(World, Event.target);
                            const auto Delta = Attacker ? Defender->pose.position - Attacker->pose.position : battle::Vec3{};
                            const FVector Away(Delta.x, Delta.y, 0.);
                            const FVector Back = -FRotator(0., FMath::RadiansToDegrees(double(Defender->pose.yaw)), 0.).Vector();
                            Session->ParryContact.Observe(Event, Defender->id, Away.IsNearlyZero() ? Back : Away, Now);
                        }
                        bFocusStarted |= Session->ParryFocus.Observe(Event, World.controlled,
                            GetNetMode() == NM_Standalone, Now);
                    }
                    if (Event.personal_result == Result::PerfectParry)
                        Cue = ECue::PerfectParry;
                }
            }
            break;
        case battle::EventKind::PersonalCombat:
            if (bOwnAttack)
            {
                if (Event.personal_result == Result::Shove)
                {
                    Cue = ECue::Shove;
                    Impact = Event.target;
                    Kick(.65);
                }
                else if (Event.personal_result == Result::Dodge)
                    Kick(.32);
                if (bDirect && (Event.personal_result == Result::Shove || Event.personal_result == Result::BattleCry))
                    Session->OfficerGesture = TPair<battle::Tick, Result>{Event.tick, Event.personal_result};
            }
            else if (bIncoming && Event.personal_result == Result::Shove)
                Kick(.77);
            break;
        case battle::EventKind::Miss:
            if (bOwnAttack && Cue == ECue::None)
                Cue = ECue::Miss;
            else if (bIncoming && Event.reason == battle::OfficerArrowDodgeReason &&
                (Cue == ECue::None || Cue == ECue::Miss))
                Cue = ECue::ArrowDodged;
            break;
        default:
            break;
        }
    }
    if (Windup && !bLaunched)
    {
        Session->OfficerSwing = FOfficerSwingVisual{World.tick - 1, Windup,
            RegimentStrikeVariant((World.tick - 1) ^ World.controlled.value)};
        if (Cue == ECue::None)
            Cue = ECue::Miss;
    }
    if (Cue == ECue::None)
        return bFocusStarted;
    OfficerHudState.CombatCue = Cue;
    OfficerCueSeconds = 1.12f;
    OfficerHudState.ImpactPoint.Reset();
    if (const auto* Target = battle::FindUnit(World, Impact))
        OfficerHudState.ImpactPoint = Session->WorldLocation(Target->pose.position, GetBattleOrigin()) +
            FVector(0, 0, Target->troop == battle::UnitTroop::Mounted ? 176.0 : 113.0);
    switch (Cue)
    {
    case ECue::Hit:
        OfficerHudState.CombatText = LOCTEXT("OfficerContactHit", "Попадание");
        break;
    case ECue::Armour:
        OfficerHudState.CombatText = LOCTEXT("OfficerContactArmour", "Броня выдержала");
        break;
    case ECue::Miss:
        OfficerHudState.CombatText = LOCTEXT("OfficerContactMiss", "Промах");
        break;
    case ECue::Blocked:
        OfficerHudState.CombatText = LOCTEXT("OfficerContactBlocked", "Противник парировал");
        break;
    case ECue::Parried:
        OfficerHudState.CombatText = LOCTEXT("OfficerContactParried", "Удар отражён");
        break;
    case ECue::PerfectParry:
        OfficerHudState.CombatText = LOCTEXT("OfficerPerfectParry", "Точное парирование");
        break;
    case ECue::Shove:
        OfficerHudState.CombatText = LOCTEXT("OfficerSuccessfulShove", "Противник сбит с шага");
        break;
    case ECue::ArrowDodged:
        OfficerHudState.CombatText = LOCTEXT("OfficerContactArrowDodged", "Вы уклонились от стрелы");
        break;
    case ECue::Wounded:
        OfficerHudState.CombatText = LOCTEXT("OfficerContactWounded", "Вы ранены");
        break;
    default:
        break;
    }
    return bFocusStarted;
}

void ARegimentBattleField::UpdateArtilleryAim(float DeltaSeconds, const ACameraActor& Camera)
{
    using Status = battle::ManualFieldGunStatus;
    const auto& World = Session->Simulation;
    if (!CanDirectControlOfficer())
    {
        Session->GunAimSeconds = 0.f;
        Session->ArtilleryLines.Reset();
        Session->ArtillerySector.Reset();
        OfficerHudState.FieldGunAimPoint.Reset();
        return;
    }
    Session->GunAimSeconds -= DeltaSeconds;
    if (Session->GunAimOfficer != World.controlled || Session->GunAimSeconds <= 0.f)
    {
        Session->GunAimSeconds = .075f;
        Session->GunAimOfficer = World.controlled;
        const FVector Origin = GetBattleOrigin();
        Session->GunAim = Session->AimFieldGun(Camera.GetActorLocation(), Camera.GetActorForwardVector(), Origin);
        const auto& Aim = Session->GunAim;
        auto& Lines = Session->ArtilleryLines;
        auto& Sector = Session->ArtillerySector;
        Lines.Reset();
        Sector.Reset();
        OfficerHudState.FieldGunStatus = Session->Station
            ? FText::Format(LOCTEXT("StationExit", "{0} · E — выйти"), FieldGunStatusText(Aim, World.tick))
            : Session->NearbyStation() ? LOCTEXT("StationEnter", "E — занять орудие") : FText::GetEmpty();
        OfficerHudState.FieldGunName = FText::GetEmpty();
        OfficerHudState.FieldGunDetails = FText::GetEmpty();
        OfficerHudState.FieldGunAimPoint.Reset();
        OfficerHudState.bOperatingFieldGun = Aim.gun && Aim.status != Status::Distant;
        if (const auto* Gun = battle::FindUnit(World, Aim.gun))
        {
            OfficerHudState.FieldGunName = Gun->name.empty() ? LOCTEXT("FieldGun", "Полевая пушка")
                : FText::AsCultureInvariant(UTF8_TO_TCHAR(Gun->name.c_str()));
            OfficerHudState.FieldGunDetails = FText::Format(
                LOCTEXT("FieldGunDetails", "Заряды {0} · дальность {1} м"),
                FText::AsNumber(Aim.ammunition), FText::AsNumber(FMath::RoundToInt(Aim.range_m)));
            if (const auto* Battery = battle::FindRegiment(World, Gun->regiment); Battery && Battery->artillery_supply)
            {
                using Supply = battle::ArtillerySupplyStatus;
                const auto State = Battery->artillery_supply->status;
                const FText SupplyText = State == Supply::EnRoute ? LOCTEXT("FieldGunSupplyEnRoute", "Повозка с зарядами в пути")
                    : State == Supply::Destroyed ? LOCTEXT("FieldGunSupplyLost", "Повозка с зарядами уничтожена")
                    : FText::GetEmpty();
                if (!SupplyText.IsEmpty())
                    OfficerHudState.FieldGunDetails = FText::Format(LOCTEXT("FieldGunWithSupply", "{0} · {1}"),
                        OfficerHudState.FieldGunDetails, SupplyText);
            }
            if (OfficerHudState.bOperatingFieldGun)
            {
                if (Aim.target)
                {
                    const FVector AimGround = Session->WorldLocation(Aim.point, Origin);
                    const auto Flight = FieldGunFlightLine(Session->WorldLocation(Gun->pose.position, Origin),
                        Gun->pose.yaw, AimGround);
                    OfficerHudState.FieldGunAimPoint = Flight.Aim;
                    if (Aim.status == Status::Ready)
                        Lines.Add({Flight.Muzzle, Flight.Aim, ERegimentFieldLineKind::ArtilleryForecast});
                }
                const auto FloorPoint = [&](float Yaw, float Fraction)
                {
                    const auto Direction = battle::Forward(Yaw);
                    const auto At = Gun->pose.position;
                    float Range = battle::MaxProjectileRange(World, *Gun);
                    if (const auto& Bounds = World.scenario.field_bounds)
                    {
                        if (FMath::Abs(Direction.x) > .0001f)
                            Range = FMath::Min(Range, ((Direction.x > 0.f ? Bounds->half_width_m :
                                -Bounds->half_width_m) - At.x) / Direction.x);
                        if (FMath::Abs(Direction.y) > .0001f)
                            Range = FMath::Min(Range, ((Direction.y > 0.f ? Bounds->half_height_m :
                                -Bounds->half_height_m) - At.y) / Direction.y);
                    }
                    return Session->WorldLocation(At + Direction * (FMath::Max(0.f, Range) * Fraction), Origin) +
                        FVector(0, 0, 10);
                };
                const float Left = Gun->pose.yaw - battle::FieldGunSectorHalfAngle;
                const float Right = Gun->pose.yaw + battle::FieldGunSectorHalfAngle;
                const auto AddSector = [&](const FVector& From, const FVector& To)
                {
                    Lines.Add({From, To, ERegimentFieldLineKind::ArtillerySector});
                };
                for (const float Side : {Left, Right})
                    for (int32 Index = 0; Index < 12; ++Index)
                        AddSector(FloorPoint(Side, Index / 12.f), FloorPoint(Side, (Index + 1) / 12.f));
                Sector.Add(FloorPoint(Left, 0.f));
                for (int32 Index = 0; Index <= 24; ++Index)
                {
                    const auto Outer = FloorPoint(FMath::Lerp(Left, Right, Index / 24.f), 1.f);
                    if (Index > 0)
                        AddSector(Sector.Last(), Outer);
                    Sector.Add(Outer);
                }
            }
        }
    }
    if (OfficerHudState.bOperatingFieldGun)
        OfficerHudState.bAttackReady = Session->GunAim.status == Status::Ready;
}

void ARegimentBattleField::UpdateOfficerCamera(float DeltaSeconds)
{
    auto& World = Session->Simulation;
    if (Session->Station && (World.outcome != battle::BattleOutcome::Running || !Session->NearbyStation()))
        LeaveFieldGun();
    OfficerHudState.bCanPossess = CanPossessOfficer(0);
    OfficerHudState.bMage = false;
    OfficerHudState.bTimeSpellBook = false;
    OfficerHudState.DragonTorsoLimit = 0;
    OfficerHudState.PersonalCombat = {};
    const auto* Unit = battle::FindUnit(World, World.controlled);
    if (!Unit || !Unit->alive || World.outcome != battle::BattleOutcome::Running)
    {
        if (PossessedOfficer)
        {
            const auto* Previous = battle::FindUnit(World, {PossessedOfficer});
            ShowOfficerNotice(!Previous || !Previous->alive ? LOCTEXT("PossessedOfficerFell", "Офицер выбыл.")
                : World.outcome == battle::BattleOutcome::Running ? LOCTEXT("OfficerReleased", "Свободная камера.")
                                                                : FText::GetEmpty());
            RestoreOfficerCamera();
        }
        PossessedOfficer = SelectedOfficerRegiment = 0;
        OfficerHudState.ArmyGroups.Reset();
        OfficerHudState.SelectedArmyGroup = 0;
        CloseMagicPicker();
        ClearPreparedMagic();
        SelectedMagicSchool.Reset();
        PresentedMagicSchool.Reset();
        OfficerHudState.bMage = false;
        OfficerHudState.bFlightCapable = OfficerHudState.bTimeSkiff = false;
        OfficerHudState.bMagicCircle = false;
        OfficerHudState.MagicCircleStatus = FText::GetEmpty();
        CancelOfficerTarget();
        Session->LastStatusOfficer = {};
        Session->LastOfficerPresenceTick.Reset();
        OfficerHudState.PresencePosition = OfficerHudState.PresenceEffects = FText::GetEmpty();
        OfficerHudState.PresenceSummary = OfficerHudState.PresenceDetails = FText::GetEmpty();
        OfficerHudState.ChargeActivity = FText::GetEmpty();
        OfficerHudState.StaffOrderStatus = OfficerHudState.FireActivity = OfficerHudState.BatteryActivity = FText::GetEmpty();
        OfficerHudState.bActive = OfficerHudState.bCanCommand = OfficerHudState.bAdditionalRegiments = false;
        OfficerHudState.bFortress = false;
        Session->Ladder.Reset();
        OfficerHudState.ContextHint = ERegimentContextHint::None;
        Session->ContextHintMotion.Reset();
        Session->ContextHintSampleTick = 0;
        Session->bHintSeesEnemy = false;
        OfficerHudState.bParryActive = false;
        OfficerHudState.HealthFraction.Reset();
        OfficerHudState.FieldGunStatus = FText::GetEmpty();
        OfficerHudState.FieldGunName = FText::GetEmpty();
        OfficerHudState.FieldGunDetails = FText::GetEmpty();
        OfficerHudState.FieldGunAimPoint.Reset();
        OfficerHudState.bOperatingFieldGun = false;
        Session->ArtilleryLines.Reset();
        Session->ArtillerySector.Reset();
        Session->GunAimOfficer = {};
        Session->GunAimSeconds = 0.f;
        OfficerHudState.RegimentCondition = FText::GetEmpty();
        OfficerHudState.SignalStatus = OfficerHudState.SignalWarning = OfficerHudState.SignalSupport = FText::GetEmpty();
        OfficerHudState.IncomingOrderAction = OfficerHudState.IncomingOrderSender = FText::GetEmpty();
        OfficerHudState.bTemporaryCommand = false;
        OfficerHudState.Order = {};
        return;
    }

    auto* Controller = GetWorld()->GetFirstPlayerController();
    const bool bDragon = Unit->dragon_body_wound_limit > 0;
    const bool bBerserker = battle::IsIndependentMeleeFigure(World, *Unit);
    const bool bFirstPerson = (Session->Station || RegimentOfficerSettings().IsFirstPerson()) && !bDragon;
    const bool bNewOfficer = PossessedOfficer != Unit->id.value;
    const auto MagicRoster = battle::MagicCircleRoster(World, Unit->id);
    const bool bBrokenCircle = battle::MagicCircleHasCasualties(World, MagicRoster);
    OfficerHudState.bMagicCircle = !MagicRoster.empty() && !bBrokenCircle;
    if (OfficerHudState.bActive && OfficerHudState.bFirstPerson != bFirstPerson)
    {
        OfficerCameraPitch = RegimentOfficerView::Pitch(OfficerCameraPitch, bFirstPerson);
        bOfficerPresentationDirty = true;
    }
    if (bNewOfficer)
    {
        PossessedOfficer = Unit->id.value;
        CloseMagicPicker();
        ClearPreparedMagic();
        SelectedMagicSchool.Reset();
        PresentedMagicSchool.Reset();
        CancelOfficerTarget();
        ClearOfficerDirectInput();
        SelectedOfficerRegiment = Unit->regiment.value;
        OfficerCameraYaw = FMath::RadiansToDegrees(double(Unit->pose.yaw));
        OfficerCameraPitch = bFirstPerson ? 0.0 : bDragon ? DragonCameraPitch :
            (OfficerHudState.bMagicCircle ? MagicCircleCameraPitch : OfficerDefaultCameraPitch);
        OfficerCameraDistance = OfficerCameraZoom = bDragon ? DragonCameraDistance : OfficerHudState.bMagicCircle ?
            MagicCircleCameraDistance : OfficerDefaultCameraDistance;
        OfficerInput = {};
        Session->OfficerSwing.Reset();
        Session->TrackOfficerMotion(Unit->id);
        OfficerGuardAlpha = 0.0;
        OfficerAimSeconds = OfficerCueSeconds = 0.f;
        OfficerHudState.AimPoint.Reset();
        OfficerHudState.ImpactPoint.Reset();
        OfficerHudState.CombatCue = ERegimentOfficerCombatCue::None;
        OfficerHudState.CombatText = FText::GetEmpty();
        SetOfficerMouseCapture(CanDirectControlOfficer());
        ShowOfficerNotice(FText::GetEmpty());
        if (FSlateApplication::IsInitialized())
            FSlateApplication::Get().SetAllUserFocusToGameViewport();
    }
    OfficerHudState.bActive = true;
    OfficerHudState.bFirstPerson = bFirstPerson;
    if (bDragon)
    {
        OfficerHudState.DragonTorsoLimit = Unit->dragon_body_wound_limit;
        OfficerHudState.DragonWoundCounts[0] = Unit->dragon_wounds.head;
        OfficerHudState.DragonWoundCounts[1] = Unit->dragon_wounds.torso;
        OfficerHudState.DragonWoundCounts[2] = Unit->dragon_wounds.forelegs;
        OfficerHudState.DragonWoundCounts[3] = Unit->dragon_wounds.wings;
        OfficerHudState.DragonWoundCounts[4] = Unit->dragon_wounds.tail;
        OfficerHudState.DragonBreaths = int32(Unit->ammunition_remaining);
        OfficerHudState.DragonBreathCapacity = int32(Unit->ammunition);
        OfficerHudState.DragonHeight = Unit->pose.position.z;
        const auto Breath = std::ranges::find_if(World.attacks, [&](const auto& Attack)
        { return Attack.source == Unit->id && Attack.projectile; });
        const bool bReviewed = Session->MissionProgress && Session->MissionProgress->AwaitingTutorialReport();
        if (bReviewed)
            OfficerHudState.DragonBreathState = LOCTEXT("DragonBreathCredit", "Выдох засчитан · G — отчёт");
        else if (Breath != World.attacks.end())
            OfficerHudState.DragonBreathState = LOCTEXT("DragonBreathFlying", "Выдох · ждите попадания");
        else if (!Unit->ammunition_remaining)
            OfficerHudState.DragonBreathState = LOCTEXT("DragonBreathSpent", "Дыхание исчерпано · остаются когти");
        else if (Unit->ranged_ready_tick == std::numeric_limits<battle::Tick>::max())
            OfficerHudState.DragonBreathState = LOCTEXT("DragonWaitLesson", "Для атаки пролетите через метку");
        else if (Unit->ranged_ready_tick > World.tick)
            OfficerHudState.DragonBreathState = FText::Format(LOCTEXT("DragonBreathRest", "До выдоха · {0} с"),
                FMath::CeilToInt((Unit->ranged_ready_tick - World.tick) * FRegimentBattlePlayback::StepSeconds));
        else
            OfficerHudState.DragonBreathState = FText::GetEmpty();
        if (!bReviewed && Breath == World.attacks.end())
            OfficerHudState.DragonBreathState = Session->DragonImpact.Status(Unit->id, World.tick, OfficerHudState.DragonBreathState);
    }
    if (bNewOfficer || !Session->LastIncomingOrderTick.IsSet() || *Session->LastIncomingOrderTick != World.tick)
    {
        Session->LastIncomingOrderTick = World.tick;
        OfficerHudState.IncomingOrderAction = OfficerHudState.IncomingOrderSender = FText::GetEmpty();
        if (const auto Incoming = RegimentOfficerOrders::IncomingOrder(World, Unit->id))
        {
            OfficerHudState.IncomingOrderAction = RegimentStaffOrders::Action(Incoming->StaffDirective);
            if (OfficerHudState.IncomingOrderAction.IsEmpty())
                OfficerHudState.IncomingOrderAction = DecisionAction(Incoming->Action);
            const auto* Sender = Session->DecisionEntries.FindByPredicate(
                [&](const auto& Decision) { return Decision.Node == Incoming->Sender.value; });
            const auto SenderName = Sender && !Sender->CommanderName.IsEmpty()
                ? FText::Format(LOCTEXT("IncomingCommandIdentity", "{0} · {1}"), Sender->Duty, Sender->CommanderName)
                : Sender ? Sender->Name : LOCTEXT("IncomingOrderCommand", "Командование");
            OfficerHudState.IncomingOrderSender = Incoming->Channel == battle::command::DeliveryChannel::Courier
                ? FText::Format(LOCTEXT("IncomingOrderWithCourier", "{0} · через адъютанта"), SenderName) : SenderName;
        }
    }
    // BattleCore stores the defining unit specs sorted by id and tracks damage on UnitState.
    const auto Initial = std::ranges::lower_bound(World.scenario.units, Unit->id, {}, &battle::UnitSpec::id);
    if (Initial != World.scenario.units.end() && Initial->id == Unit->id && Initial->health > 0.f)
        OfficerHudState.HealthFraction = FMath::Clamp(Unit->health / Initial->health, 0.f, 1.f);
    else
        OfficerHudState.HealthFraction.Reset();
    OfficerHudState.bParryReady = !Unit->jump_started_tick &&
        World.tick >= Unit->parry_ready_tick;
    OfficerHudState.bParryActive = World.tick < Unit->parry_until;
    const bool bBreathReady = bDragon && Unit->ranged_attack && Unit->ammunition_remaining &&
        World.tick >= Unit->ranged_ready_tick;
    OfficerHudState.bAttackReady = (bBreathReady || World.tick >= Unit->ready_tick) && !OfficerHudState.bParryActive;
    const auto Personal = battle::InspectPersonalCombat(World, Unit->id);
    if (Personal.eligible)
    {
        const auto Remaining = [&World](battle::Tick Until)
        {
            return Until > World.tick ? float((Until - World.tick) * FRegimentBattlePlayback::StepSeconds) : 0.f;
        };
        auto& Hud = OfficerHudState.PersonalCombat;
        Hud.bEligible = true;
        Hud.bCharging = Personal.charging;
        Hud.bHeavyReady = Personal.heavy_ready;
        Hud.bDodgeReady = Personal.can_dodge;
        Hud.bShoveReady = Personal.can_shove;
        Hud.bCryReady = Personal.can_cry;
        Hud.bPerfectGuard = OfficerHudState.bParryActive && World.tick < Personal.perfect_parry_until;
        Hud.bGuardRepress = Session->PersonalInput.NeedsGuardRepress(World.tick, Personal);
        Hud.Charge = Personal.charging ? FMath::Min(1.f, float(World.tick - Personal.charge_started_tick) /
            float(battle::PersonalChargeThresholdTicks)) : 0.f;
        Hud.StrikeWait = Remaining(Personal.strike_ready_tick);
        Hud.ParryWait = Remaining(Personal.parry_ready_tick);
        Hud.DodgeWait = Remaining(Personal.dodge_ready_tick);
        Hud.ShoveWait = Remaining(Personal.shove_ready_tick);
        Hud.CryWait = Remaining(Personal.cry_ready_tick);
        Hud.CryActive = Remaining(Personal.cry_until);
        Hud.Counter = Personal.counter_target ? Remaining(Personal.counter_until) : 0.f;
        OfficerHudState.bAttackReady = Personal.can_attack && !OfficerHudState.bParryActive;
        OfficerHudState.bParryReady = Personal.can_parry && !OfficerHudState.bParryActive && !Hud.bGuardRepress;
    }
    OfficerHudState.Pace = Session->Pace == battle::MovementPace::Walk ? LOCTEXT("PaceWalk", "Шаг")
        : Session->Pace == battle::MovementPace::March ? LOCTEXT("PaceMarch", "Марш") : LOCTEXT("PaceRun", "Бег");
    const auto* Entry = Session->DecisionEntries.FindByPredicate(
        [Unit](const auto& Decision) { return Decision.Commander == Unit->id.value; });
    OfficerHudState.Officer = (bDragon || bBerserker) && Entry ? Entry->Name
        : OfficerHudState.bMagicCircle ? MagicCircleName(ControlledMagicSchool(World))
        : Entry ? FText::Format(LOCTEXT("OfficerIdentity", "{0} · {1}"), Entry->Duty, Entry->CommanderName)
        : LOCTEXT("RegimentOfficerCaption", "Командир полка");
    if (Entry)
        OfficerHudState.Traits = Entry->Traits;
    else
        OfficerHudState.Traits.Reset();
    OfficerHudState.TacticalSkill = Entry ? Entry->TacticalSkill : FText::GetEmpty();
    OfficerHudState.RankIcon = FText::FromString(Entry ? Entry->RankIcon : TEXT("◆"));
    OfficerHudState.Portrait = Entry ? Entry->Portrait : TWeakObjectPtr<UTexture2D>{};
    const bool bArmy = RegimentStaffOrders::PlayerArmy(World) != nullptr;
    if (bNewOfficer || bArmy != (OfficerHudState.CommandTier == 3))
    {
        OfficerHudState.ArmyGroups.Reset();
        OfficerHudState.SelectedArmyGroup = 0;
        Session->LastStatusOfficer = {};
        if (bArmy)
        {
            Session->bFireSector = false;
            Session->VoiceOrderReadiness.Reset();
            Session->VoiceOrderReceipt.Reset();
        }
        CancelOfficerTarget();
    }
    OfficerHudState.CommandTier = bArmy ? 3 : Entry && !Entry->bGeneral ? Entry->CommandTier : 1;
    OfficerHudState.CommandTitle = OfficerHudState.CommandTier == 3 ? LOCTEXT("ArmyOrders", "Управление армией")
        : OfficerHudState.CommandTier == 2 ? LOCTEXT("GroupOrders", "Приказы группе") : LOCTEXT("RegimentOrders", "Приказы полку");
    if (bNewOfficer || !Session->LastAdjutantStatus.IsSet() ||
        World.tick - *Session->LastAdjutantStatus >= 10)
    {
        Session->LastAdjutantStatus = World.tick;
        OfficerHudState.AdjutantStatus = OfficerHudState.AdjutantDonor = FText::GetEmpty();
        OfficerHudState.bCanRequestAdjutant = false;
        if (OfficerHudState.CommandTier == 3)
            if (const auto Staff = battle::command::InspectArmyAdjutants(World, Unit->id))
            {
                OfficerHudState.AdjutantStatus = FText::Format(LOCTEXT("ArmyStaffStatus",
                    "Готовы {0} · В пути {1} · К штабу {2}\nВыбыли {3} · Из кавалерии {4}"),
                    Staff->ready, Staff->delivering, Staff->coming_to_staff, Staff->lost, Staff->recruited);
                const auto* Donor = battle::FindRegiment(World, Staff->donor);
                OfficerHudState.AdjutantDonor = Donor
                    ? LOCTEXT("ArmyAdjutantDonor", "Пополнение · из ближайшей конницы")
                    : LOCTEXT("AdjutantNoAvailableDonor", "Пополнение · нет доступного кавалерийского полка");
                OfficerHudState.bCanRequestAdjutant = Donor && World.outcome == battle::BattleOutcome::Running;
            }
    }
    const auto Regiments = bArmy ? std::vector<battle::RegimentId>{} :
        bDragon ? std::vector<battle::RegimentId>{Unit->regiment} : RegimentOfficerOrders::Regiments(World, Unit->id);
    const auto Posts = !bArmy && World.scenario.fortress && !OfficerHudState.bMagicCircle
        ? RegimentOfficerOrders::WallPosts(World, Unit->id)
        : std::vector<battle::RegimentId>{};
    const battle::RegimentId Selected{SelectedOfficerRegiment};
    OfficerHudState.bWallPost = std::ranges::find(Posts, Selected) != Posts.end();
    if (bArmy)
        SelectedOfficerRegiment = 0;
    else if (!OfficerHudState.bWallPost && std::ranges::find(Regiments, Selected) == Regiments.end())
    {
        if (SelectedOfficerRegiment)
        {
            ClearPreparedMagic();
            ShowOfficerNotice(FText::GetEmpty());
        }
        CancelOfficerTarget();
        SelectedOfficerRegiment = Regiments.empty() ? 0 : Regiments.front().value;
    }
    const auto* Regiment = battle::FindRegiment(World, {SelectedOfficerRegiment});
    OfficerHudState.ManaCycleSeconds.Reset();
    if (Mission && Mission->GetPreset().Era.Id == TEXT("magical_medieval"))
    {
        if (PreparedSpell)
        {
            if (!SpellCaster(World, {}, *PreparedSpell))
            {
                ClearPreparedMagic();
                ShowOfficerNotice(LOCTEXT("MagicTargetingCasterLeft", "Маг этой школы выбыл или отошёл от круга."));
                SetOfficerMouseCapture(CanDirectControlOfficer());
            }
        }
        const auto LeaderSchool = ControlledMagicSchool(World);
        OfficerHudState.bTimeSpellBook = LeaderSchool == battle::MagicSchool::Time;
        auto School = SelectedMagicSchool.Get(LeaderSchool);
        const auto* Caster = SpellCaster(World, School);
        if (!Caster)
        {
            SelectedMagicSchool.Reset();
            School = LeaderSchool;
            Caster = SpellCaster(World, School);
        }
        const auto Book = battle::SpellsForSchool(School);
        OfficerHudState.bMage = !Book.empty();
        OfficerHudState.MagicPageCount = FMath::DivideAndRoundUp(int32(Book.size()), FRegimentOfficerHudState::SpellsPerPage);
        if (bNewOfficer || OfficerHudState.MagicPage >= OfficerHudState.MagicPageCount)
            OfficerHudState.MagicPage = 0;
        if (OfficerHudState.bMage)
        {
            OfficerHudState.MagicSchoolName = MagicSchoolName(School);
            if (Caster)
            {
                const auto Pool = battle::PreviewSpellCast(World, Caster->id, Book.front());
                if (School == battle::MagicSchool::Fire && OfficerHudState.Mana != Pool.mana &&
                    (OfficerHudState.MagicPicker == ERegimentMagicPicker::Spells ||
                     OfficerHudState.MagicPicker == ERegimentMagicPicker::Recent))
                    RefreshMagicPicker(OfficerHudState.MagicPicker);
                OfficerHudState.Mana = Pool.mana;
                OfficerHudState.ManaCap = Pool.mana_cap;
                OfficerHudState.LanternMana = Pool.lantern_mana;
                OfficerHudState.LanternManaCap = Pool.lantern_mana_cap;
                OfficerHudState.MagicSchoolStatus = MagicCasterStatus(World, Caster->id);
                if (battle::IsShamanSchool(School))
                {
                    const auto Cycle = battle::MagicCycleTicks(World);
                    const auto Remaining = Cycle - World.tick % Cycle;
                    OfficerHudState.ManaCycleSeconds = FMath::CeilToInt(Remaining * FRegimentBattlePlayback::StepSeconds);
                }
            }
            const bool bSharedMana = OfficerHudState.bMagicCircle && Caster && HasSharedMagicMana(World, Caster->id, School);
            OfficerHudState.ManaPoolName = bSharedMana ? LOCTEXT("SharedMagePool", "Общая мана")
                : School == battle::MagicSchool::Time ? LOCTEXT("TimeCrystalReserve", "Кристаллы маны")
                : LOCTEXT("SoloMagePool", "Личная мана");
            OfficerHudState.MagicCircleStatus = bBrokenCircle
                ? LOCTEXT("BrokenCircle", "Кольцо разомкнуто") : FText::GetEmpty();
            if (OfficerHudState.bMagicCircle)
            {
                const auto Nearby = std::ranges::count_if(MagicRoster,
                    [&](battle::UnitId Member) { return battle::CanDirectSpellCaster(World, Member); });
                OfficerHudState.MagicCircleStatus = FText::Format(
                    LOCTEXT("CircleAvailability", "{0} · маги рядом {1}/{2}"),
                    bSharedMana ? MagicCircleName(LeaderSchool) : BrokenMagicCircleName(),
                    FText::AsNumber(Nearby), FText::AsNumber(MagicRoster.size()));
            }
            UpdatePreparedMagic();
            if (!PresentedMagicSchool || *PresentedMagicSchool != School)
            {
                PresentedMagicSchool = School;
                OfficerHudState.MagicSpells.Reset(int32(Book.size()));
                for (const auto Spell : Book)
                    if (battle::FindSpellSpec(Spell))
                    {
                        auto& Listed = OfficerHudState.MagicSpells.AddDefaulted_GetRef();
                        Listed.Name = MagicSpellName(Spell);
                        const auto Preview = battle::PreviewSpellCast(World, Caster ? Caster->id : Unit->id, Spell);
                        Listed.ManaCost = Preview.mana_cost;
                        Listed.Effect = FireSpellEffect(Spell);
                        Listed.Range = MagicRange(Preview.range_m);
                        Listed.Details = FText::Format(LOCTEXT("MagicSpellRangeTooltip", "{0}\nДальность · {1}"),
                            MagicSpellHelp(Spell), MagicRange(Preview.range_m));
                    }
            }
            const int32 FirstSlot = OfficerHudState.bTimeSpellBook ? 0
                : OfficerHudState.MagicPage * FRegimentOfficerHudState::SpellsPerPage;
            const int32 LastSlot = OfficerHudState.bTimeSpellBook ? OfficerHudState.MagicSpells.Num()
                : FMath::Min(OfficerHudState.MagicSpells.Num(), FirstSlot + FRegimentOfficerHudState::SpellsPerPage);
            for (int32 Slot = FirstSlot; Slot < LastSlot; ++Slot)
            {
                auto& Listed = OfficerHudState.MagicSpells[Slot];
                const auto* AvailableCaster = SpellCaster(World, School, Book[Slot]);
                const auto Preview = AvailableCaster
                    ? battle::PreviewSpellCast(World, AvailableCaster->id, Book[Slot]) : battle::SpellCastPreview{};
                if (AvailableCaster)
                    Listed.ManaCost = Preview.mana_cost;
                const auto* Card = battle::FindBookSpell(Book[Slot]);
                Listed.bNeedsCircle = Card && Card->circle_only && !Preview.boost_valid;
                Listed.bHasMana = Preview.boost_valid && Preview.mana >= Preview.mana_cost;
                Listed.Range = MagicRange(Preview.range_m);
            }
            const battle::MagicCastState* Cast = nullptr;
            for (const auto& Attempt : World.magic_casts)
                if (battle::CanDirectSpellCaster(World, Attempt.caster) &&
                    (!Cast || (Attempt.due_tick && !Cast->due_tick) ||
                        (bool(Attempt.due_tick) == bool(Cast->due_tick) && Attempt.ready_tick > Cast->ready_tick)))
                    Cast = &Attempt;
            const bool bCasting = Cast && Cast->due_tick;
            const bool bRecovering = Cast && Caster && Cast->caster == Caster->id && World.tick < Cast->ready_tick;
            const auto* CastTarget = bCasting ? battle::FindRegiment(World, Cast->target) : nullptr;
            OfficerHudState.MagicTarget = CastTarget
                ? FText::Format(LOCTEXT("MagicCastingTarget", "Цель заклинания · {0}"), RegimentName(*CastTarget))
                : OfficerHudState.bTimeSpellBook ? FText::GetEmpty()
                : LOCTEXT("MagicTargetHint", "Выберите заклинание, чтобы указать цель.");
            if (!bCasting && School == battle::MagicSchool::Fire)
            {
                const auto Cycle = battle::MagicCycleTicks(World);
                if (Cycle && !OfficerHudState.bMagicCircle && OfficerHudState.Mana < OfficerHudState.ManaCap)
                    OfficerHudState.MagicTarget = FText::Format(LOCTEXT("FireManaRecharge", "Мана +1 через {0} с"),
                        FMath::CeilToInt((Cycle - World.tick % Cycle) * FRegimentBattlePlayback::StepSeconds));
            }
            const auto TimeLeft = [&](battle::Tick Deadline)
            {
                FNumberFormattingOptions Format;
                Format.SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
                return FText::AsNumber(double(Deadline > World.tick ? Deadline - World.tick : 0)
                    * FRegimentBattlePlayback::StepSeconds, &Format);
            };
            if (bCasting && battle::WingedDemonInFlight(*Cast, World.tick))
                OfficerHudState.MagicActivity = FText::Format(LOCTEXT("MagicDemonDiving", "{0} · удар через {1} с"),
                    MagicSpellName(Cast->spell), TimeLeft(Cast->due_tick + battle::WingedDemonContactDelayTicks));
            else if (bCasting)
                OfficerHudState.MagicActivity = FText::Format(LOCTEXT("MagicWindup", "{0} · произнесение {1} с"),
                    MagicSpellName(Cast->spell), TimeLeft(Cast->due_tick));
            else if (bRecovering)
                OfficerHudState.MagicActivity = FText::Format(LOCTEXT("MagicRecovery", "Восстановление · {0} с"),
                    TimeLeft(Cast->ready_tick));
            else
                OfficerHudState.MagicActivity = OfficerHudState.bTimeSpellBook
                    ? LOCTEXT("TimeMagicReady", "Готова к заклинанию") : LOCTEXT("MagicReady", "Готов к заклинанию");
            if (IsBattlePaused())
                OfficerHudState.MagicActivity = FText::Format(LOCTEXT("MagicPausedActivity", "Пауза · {0}"),
                    OfficerHudState.MagicActivity);
            OfficerHudState.MagicRoll = LOCTEXT("MagicAwaitRoll", "Бросок · —");
            if (Cast && Cast->last_roll > 0 && !(bCasting && Cast->spell == battle::SpellKind::BookGraveWingedDemon))
            {
                const auto Roll = FText::AsNumber(Cast->last_roll);
                const auto Threshold = FText::AsNumber(Cast->last_threshold);
                const auto Result = Cast->last_succeeded ? LOCTEXT("MagicRollSuccess", "сработало")
                    : Cast->last_roll_is_resistance ? LOCTEXT("MagicRollResisted", "цель устояла")
                                                   : LOCTEXT("MagicRollFailure", "неудача");
                if (Cast->last_die == 6)
                    OfficerHudState.MagicRoll = FText::Format(
                        LOCTEXT("BookRoll", "D{0} · выпало {1} · {2}"), FText::AsNumber(int32(Cast->last_die)), Roll, Result);
                else if (Cast->last_roll_is_resistance)
                    OfficerHudState.MagicRoll = FText::Format(
                        LOCTEXT("MagicResistanceRoll", "D20 цели · {0} · устойчивость до {1} · {2}"), Roll, Threshold, Result);
                else if (Cast->spell == battle::SpellKind::GraveRaise || Cast->spell == battle::SpellKind::BookGraveRaiseCommander)
                    OfficerHudState.MagicRoll = FText::Format(
                        LOCTEXT("MagicRollAgainstThreshold", "D20 мага · {0} · успех до {1} · {2}"), Roll, Threshold, Result);
                else if (Cast->last_threshold > 0)
                    OfficerHudState.MagicRoll = FText::Format(
                        LOCTEXT("MagicLegacyRollThreshold", "D20 мага · {0} · успех от {1} · {2}"), Roll, Threshold, Result);
                else
                    OfficerHudState.MagicRoll = FText::Format(LOCTEXT("MagicLastRoll", "D20 · {0} · {1}"), Roll, Result);
            }
            else if (!bCasting && Cast && Cast->last_succeeded)
                OfficerHudState.MagicRoll = LOCTEXT("MagicAutomaticResult", "Заклинание сработало без броска");
        }
    }
    OfficerHudState.bCanCommand = Regiment != nullptr && !bDragon;
    OfficerHudState.bBattery = IsSelectedArtillery(World, Regiment);
    OfficerHudState.bTimeSkiff = Unit->time_skiff;
    OfficerHudState.bFlightCapable = Unit->time_skiff || (Regiment && Regiment->flight_capable);
    const auto Altitude = Unit->time_skiff ? (Unit->pose.position.z > 3.f ? battle::FlightAltitude::High : battle::FlightAltitude::Low)
        : Regiment ? Regiment->flight_altitude : battle::FlightAltitude::Ground;
    OfficerHudState.FlightOrder = Altitude == battle::FlightAltitude::Ground
        ? ERegimentPlayerOrder::FlightGround : Altitude == battle::FlightAltitude::Low
            ? ERegimentPlayerOrder::FlightLow : ERegimentPlayerOrder::FlightHigh;
    OfficerHudState.bFieldBattery = Regiment && std::ranges::any_of(Regiment->units, [&](const auto Id)
    {
        const auto* Gun = battle::FindUnit(World, Id);
        return Gun && Gun->alive && Gun->platform == battle::BattlePlatform::FieldGun;
    });
    OfficerHudState.bCanLimberBattery = OfficerHudState.bFieldBattery && std::ranges::none_of(Regiment->units, [&](const auto Id)
    {
        const auto* Gun = battle::FindUnit(World, Id);
        return Gun && Gun->platform == battle::BattlePlatform::FieldGun && Gun->field_gun_class == battle::FieldGunClass::Heavy;
    });
    OfficerHudState.bBatteryLimbered = Regiment && Regiment->battery_limbered;
    OfficerHudState.bRangedRegiment = OfficerHudState.bBattery || (Regiment && std::ranges::any_of(
        Regiment->units, [&](battle::UnitId Id)
        {
            const auto* Member = battle::FindUnit(World, Id);
            return Member && Member->alive && (Member->archer || Member->ranged_attack.has_value());
        }));
    const auto PresenceRecipient = Regiment && !OfficerHudState.bMagicCircle ? Regiment->id : battle::RegimentId{};
    if (bNewOfficer || Session->LastOfficerPresenceRegiment != PresenceRecipient ||
        !Session->LastOfficerPresenceTick.IsSet() || *Session->LastOfficerPresenceTick != World.tick)
    {
        Session->LastOfficerPresenceTick = World.tick;
        Session->LastOfficerPresenceRegiment = PresenceRecipient;
        OfficerHudState.ChargeActivity = Regiment ? RegimentOfficerOrders::DescribeCharge(World, *Regiment)
            : FText::GetEmpty();
        DescribeOfficerPresence(battle::InspectOfficerPresence(World, PresenceRecipient, OfficerHudState.bRangedRegiment),
            OfficerHudState);
    }
    OfficerHudState.bCanDeploySkirmishers = Regiment && World.scenario.rules.local_melee && Regiment->skirmisher_count > 0;
    OfficerHudState.FireMode = ERegimentPlayerOrder::FireAtWill;
    if (Regiment && Regiment->fire_discipline == battle::FireDiscipline::Cease)
        OfficerHudState.FireMode = ERegimentPlayerOrder::CeaseFire;
    else if (Regiment && Regiment->fire_discipline == battle::FireDiscipline::Conserve)
        OfficerHudState.FireMode = ERegimentPlayerOrder::ConserveFire;
    if (Session->LastStatusOfficer != Unit->id || Session->LastStatusRegiment.value != SelectedOfficerRegiment ||
        World.tick - Session->LastOfficerStatusTick >= 6)
    {
        Session->LastStatusOfficer = Unit->id;
        Session->LastStatusRegiment = {SelectedOfficerRegiment};
        Session->LastOfficerStatusTick = World.tick;
        if (bArmy)
            RefreshArmyGroups();
        const battle::RegimentId StaffMember{StaffSelection()};
        const auto Excluded = Session->ProtectedReserves();
        const auto Link = RegimentStaffOrders::DescribeLink(World, bArmy ? OfficerHudState.SelectedArmyGroup :
            Entry && Entry->CommandTier == 2 ? Entry->Node : 0);
        OfficerHudState.StaffLink = Link.Summary;
        OfficerHudState.StaffLinkDetails = Link.Details;
        OfficerHudState.bStaffLinkLimited = Link.bLimited;
        OfficerHudState.StaffOrderStatus = OfficerHudState.CommandTier >= 2
            ? RegimentStaffOrders::Latest(World, StaffMember, Session->PendingCommands) : FText::GetEmpty();
        // A destination changes which reserve is closest. Availability only needs the planner's preview.
        OfficerHudState.bCanReinforceSector = bArmy &&
            !RegimentStaffOrders::PreviewRecipients(World, ERegimentPlayerOrder::GeneralReinforce,
                StaffMember, Excluded).empty();
        OfficerHudState.bCanRetryDispatch = OfficerHudState.CommandTier >= 2 &&
            !RegimentStaffOrders::PreviewRecipients(World, ERegimentPlayerOrder::StaffRetry,
                StaffMember, Excluded).empty();
        OfficerHudState.FireActivity = Regiment ? RegimentOfficerOrders::DescribeFireActivity(World, *Regiment)
            : FText::GetEmpty();
        OfficerHudState.BatteryActivity = FText::GetEmpty();
        if (OfficerHudState.bFieldBattery)
        {
            const bool bDeploying = std::ranges::any_of(Regiment->units, [&](const auto Id)
            {
                const auto* Gun = battle::FindUnit(World, Id);
                return Gun && Gun->alive && Gun->platform == battle::BattlePlatform::FieldGun &&
                    Gun->field_gun_deploy_until > World.tick;
            });
            OfficerHudState.BatteryActivity = OfficerHudState.bBatteryLimbered
                ? LOCTEXT("BatteryStatusLimbered", "Батарея в походном положении") : bDeploying
                ? LOCTEXT("BatteryStatusDeploying", "Батарея развёртывается")
                : LOCTEXT("BatteryStatusDeployed", "Батарея развёрнута");
        }
    }
    OfficerHudState.bFortress = World.scenario.fortress.has_value();
    OfficerHudState.bSiegeAttacker = battle::IsSiegeAttacker(World, battle::UnitTeam(World, *Unit));
    OfficerHudState.bCatapult = OfficerHudState.bSiegeAttacker && Regiment &&
        std::ranges::any_of(Regiment->units, [&](const auto Id)
        {
            const auto* Engine = battle::FindUnit(World, Id);
            return Engine && Engine->alive && Engine->platform == battle::BattlePlatform::Catapult;
        });
    OfficerHudState.bCanClaimLadder = OfficerHudState.bCanRaiseLadder = false;
    OfficerHudState.bCanClaimRam = OfficerHudState.bCanStrikeGate = false;
    FText EquipmentStatus;
    if (OfficerHudState.bSiegeAttacker && Regiment)
    {
        const auto Ladder = battle::ChooseFortressEquipment(World, Unit->id, Regiment->id, battle::SiegeEquipmentKind::Ladder);
        const auto Ram = battle::ChooseFortressEquipment(World, Unit->id, Regiment->id, battle::SiegeEquipmentKind::Ram);
        OfficerHudState.bCanClaimLadder = Ladder.pickup_status == battle::FortressPickupStatus::Ready;
        OfficerHudState.bCanRaiseLadder = Ladder.operation != 0;
        OfficerHudState.bCanClaimRam = Ram.pickup_status == battle::FortressPickupStatus::Ready;
        OfficerHudState.bCanStrikeGate = Ram.operation != 0;

        TArray<FText, TInlineAllocator<2>> Actions;
        for (const auto& Equipment : World.siege_equipment)
        {
            if (Equipment.crew_regiment != Regiment->id)
                continue;
            const auto Name = SiegeEquipmentName(Equipment.kind);
            if (Equipment.phase == battle::SiegeEquipmentPhase::Approaching)
                Actions.Add(FText::Format(LOCTEXT("SiegePickupApproachStatus", "{0} · полк идёт за снаряжением."), Name));
            else if (Equipment.phase == battle::SiegeEquipmentPhase::Carrying)
                Actions.Add(FText::Format(LOCTEXT("SiegePickupCarryingStatus", "{0} · прикажите полку двигаться, и расчёт пойдёт с ним."), Name));
        }
        if (!Actions.IsEmpty())
        {
            EquipmentStatus = Actions[0];
            if (Actions.Num() > 1)
                EquipmentStatus = FText::Format(LOCTEXT("SiegePickupTwoActions", "{0}\n{1}"), Actions[0], Actions[1]);
        }
        else if (Ladder.pickup_status == battle::FortressPickupStatus::NeedInfantry &&
                 Ram.pickup_status == battle::FortressPickupStatus::NeedInfantry)
            EquipmentStatus = LOCTEXT("SiegePickupChooseInfantry", "Для подбора выберите полк со свободными пехотинцами.");
    }
    OfficerHudState.bNearbyWallPost = !Posts.empty();
    OfficerHudState.bOnFortressWall = OfficerHudState.bFortress &&
        Unit->pose.position.z >= World.scenario.fortress->walk_height - .05f;
    OfficerHudState.bLadderInUse = Session->Ladder.IsSet();
    OfficerHudState.bCanAscendFortress = !OfficerHudState.bLadderInUse &&
        bool(battle::FortressLadderDestination(World, Unit->id, true));
    OfficerHudState.bCanDescendFortress = !OfficerHudState.bLadderInUse &&
        bool(battle::FortressLadderDestination(World, Unit->id, false));
    OfficerHudState.bCanReinforceWall = false;
    OfficerHudState.FortressStatus = FText::GetEmpty();
    if (const auto& Fortress = World.scenario.fortress)
    {
        const auto Offset = Regiment ? Regiment->pose.position - Fortress->center : battle::Vec3{};
        const bool bInside = Regiment && !Regiment->wall_detachment && !Regiment->panic &&
            FMath::Abs(Offset.x) < Fortress->half_width - Fortress->wall_half_thickness &&
            FMath::Abs(Offset.y) < Fortress->half_height - Fortress->wall_half_thickness;
        const bool bVacancies = std::ranges::any_of(World.regiments, [](const auto& Post)
        {
            return Post.wall_detachment && Post.team == 0 && Post.units.size() < Post.slots.size();
        });
        OfficerHudState.bCanReinforceWall = bInside && bVacancies &&
            battle::AssessLocalSignal(World, Unit->id, Regiment->id).status == battle::LocalSignalStatus::Ready;
        if (OfficerHudState.bLadderInUse)
            OfficerHudState.FortressStatus = Session->Ladder->Destination.z < Unit->pose.position.z
                ? LOCTEXT("FortressDescending", "Офицер спускается…")
                : LOCTEXT("FortressAscending", "Офицер поднимается…");
        else if (Unit->troop == battle::UnitTroop::Mounted)
            OfficerHudState.FortressStatus = LOCTEXT("FortressClimbOnFoot", "Лестница доступна пешему офицеру.");
        else if (OfficerHudState.bCanAscendFortress && OfficerHudState.bCanDescendFortress)
            OfficerHudState.FortressStatus = LOCTEXT("FortressBothLadderDirections", "L — подняться · Shift+L — спуститься.");
        else if (OfficerHudState.bCanAscendFortress)
            OfficerHudState.FortressStatus = LOCTEXT("FortressAscendShortcut", "L — подняться по лестнице.");
        else if (OfficerHudState.bCanDescendFortress)
            OfficerHudState.FortressStatus = LOCTEXT("FortressDescendShortcut", "Shift+L — спуститься по лестнице.");
        else if (OfficerHudState.bOnFortressWall)
            OfficerHudState.FortressStatus = LOCTEXT("FortressApproachLadderTop", "Подойдите к лестнице на стене или на башне.");
        else if (OfficerHudState.bSiegeAttacker)
            OfficerHudState.FortressStatus = LOCTEXT("FortressUseExteriorLadder",
                "Подойдите к лестнице. Приставную лестницу сперва нужно поднять.");
        else
            OfficerHudState.FortressStatus = LOCTEXT("FortressApproachLadderBottom", "Подойдите к подножию внутренней лестницы.");
        if (!EquipmentStatus.IsEmpty() && !OfficerHudState.bLadderInUse &&
            !OfficerHudState.bCanAscendFortress && !OfficerHudState.bCanDescendFortress)
            OfficerHudState.FortressStatus = EquipmentStatus;
        if (!bVacancies && !OfficerHudState.bSiegeAttacker)
        {
            const FText Full = LOCTEXT("FortressGarrisonFull", "Все посты укомплектованы.");
            OfficerHudState.FortressStatus = OfficerHudState.FortressStatus.IsEmpty() ? Full :
                FText::Format(LOCTEXT("FortressStatusWithFull", "{0}\n{1}"), OfficerHudState.FortressStatus, Full);
        }
    }
    OfficerHudState.bAdditionalRegiments = Regiments.size() > 1 || (OfficerHudState.bWallPost && !Regiments.empty());
    if (!bArmy)
        OfficerHudState.CommandScope = FText::Format(LOCTEXT("OfficerScope", "{0} · полков доступно: {1}"),
            Entry ? Entry->Name : OfficerHudState.Officer, int32(Regiments.size()));
    const auto PreviousSignalWarning = MoveTemp(OfficerHudState.SignalWarning);
    OfficerHudState.SignalStatus = OfficerHudState.SignalWarning = OfficerHudState.SignalSupport = FText::GetEmpty();
    OfficerHudState.bTemporaryCommand = false;
    if (OfficerHudState.bCanCommand && World.scenario.rules.local_player_signals)
    {
        const auto Signal = battle::AssessLocalSignal(World, Unit->id, Regiment->id);
        OfficerHudState.bTemporaryCommand = Signal.temporary_command;
        OfficerHudState.SignalStatus = RegimentOfficerOrders::LocalSignalText(Signal);
        OfficerHudState.SignalWarning = RegimentOfficerOrders::LocalSignalBlocker(Signal.status);
        FText StandardTitle = LOCTEXT("SignalStandardBearerRole", "Знаменосец");
        if (const auto* Bearer = battle::FindUnit(World, Signal.standard_bearer))
        {
            const auto* Faction = Session->FigureFaction(*Bearer, battle::UnitTeam(World, *Bearer));
            if (Faction && RegimentFieldStandard(Session->EraId, Faction->Id) == ERegimentFieldStandard::Signum)
                StandardTitle = LOCTEXT("SignalSigniferRole", "Сигнифер");
        }
        if (const auto* Musician = battle::FindUnit(World, Signal.musician))
        {
            const auto MusicianTitle = RegimentMusicians::RoleName(
                Session->MusicianInstrument(*Musician, battle::UnitTeam(World, *Musician)));
            OfficerHudState.SignalSupport = Signal.standard_bearer
                ? FText::Format(LOCTEXT("SignalWithNamedStaff", "{0} +25% · {1} +50% к радиусу"),
                    StandardTitle, MusicianTitle)
                : FText::Format(LOCTEXT("SignalWithMusic", "{0} +50% к радиусу"), MusicianTitle);
        }
        else if (Signal.standard_bearer)
            OfficerHudState.SignalSupport = FText::Format(
                LOCTEXT("SignalWithNamedStandard", "{0} +25% к радиусу"), StandardTitle);
    }
    if (!PreviousSignalWarning.IsEmpty() && OfficerHudState.SignalWarning.IsEmpty() &&
        OfficerHudState.Notice.EqualTo(PreviousSignalWarning))
        ShowOfficerNotice(FText::GetEmpty());
    OfficerHudState.Order = Regiment
        ? RegimentOfficerOrders::DescribeOrder(World, *Regiment, Session->PendingCommands, IsBattlePaused(),
            &Session->PlayerOrderJournal)
        : FRegimentOrderPresentation{};
    OfficerHudState.ContextHint = ERegimentContextHint::None;
    const bool bCanSuggest = OfficerHudState.bCanCommand && !Regiment->wall_detachment &&
        RegimentOfficerSettings().ShowContextHints() &&
        OfficerHudState.CommandTier == 1 && !OfficerHudState.bPlanning && !Regiment->panic &&
        !Regiment->melee_engaged && !Regiment->following_officer && !IsSelectedArtillery(World, Regiment) &&
        (!Mission || Mission->GetPreset().Tutorial == ERegimentTutorial::None) &&
        (!Regiment->order || (!battle::IsAttacking(Regiment->order->type) && !battle::IsWithdrawing(Regiment->order->type)));
    if (!bCanSuggest || bNewOfficer)
    {
        Session->ContextHintMotion.Reset();
        Session->ContextHintSampleTick = 0;
        Session->bHintSeesEnemy = false;
    }
    if (bCanSuggest)
    {
        const bool bIdle = Session->ContextHintMotion.IsStationary(SelectedOfficerRegiment,
            {Regiment->pose.position.x, Regiment->pose.position.y}, World.tick * FRegimentBattlePlayback::StepSeconds);
        if (!IsBattlePaused() && (bNewOfficer || World.tick >= Session->ContextHintSampleTick))
        {
            Session->ContextHintSampleTick = World.tick + 10;
            const FVector Facing = FRotator(0.0, OfficerCameraYaw, 0.0).Vector();
            Session->bHintSeesEnemy = RegimentOfficerOrders::SeesEnemyAhead(World, *Unit,
                {float(Facing.X), float(Facing.Y), 0.f});
        }
        if (bIdle || Session->bHintSeesEnemy)
        {
            OfficerHudState.ContextHint = !OfficerHudState.SignalWarning.IsEmpty() ? ERegimentContextHint::OutsideSignal
                : Session->bHintSeesEnemy ? ERegimentContextHint::Enemy : ERegimentContextHint::Maneuver;
        }
    }
    OfficerHudState.Regiment = bArmy ? FText::GetEmpty() : OfficerHudState.bMagicCircle ? MagicSchoolName(ControlledMagicSchool(World))
        : Regiment ? RegimentName(*Regiment) : OfficerHudState.bMage ? LOCTEXT("IndependentMage", "Самостоятельный маг")
        : LOCTEXT("NoSubordinateRegiment", "Нет боеспособных полков");
    OfficerHudState.RegimentCondition = Regiment ? FText::Format(LOCTEXT("OfficerRegimentCondition",
        "{0}/{1} в строю  ·  Дух {2}  ·  Усталость {3}"), int32(Regiment->units.size()), int32(Regiment->initial_count),
        FText::AsPercent(Regiment->morale), FText::AsPercent(Regiment->fatigue)) : FText::GetEmpty();
    if (bBerserker)
    {
        const auto* Figure = battle::FindRegiment(World, Unit->regiment);
        const auto* Infantry = battle::FindRegiment(World, battle::AttachedInfantry(*Figure));
        OfficerHudState.Order.FollowMode = Infantry ? ERegimentFollowMode::LeaveInfantry : ERegimentFollowMode::JoinInfantry;
        OfficerHudState.Regiment = FText::GetEmpty();
        OfficerHudState.RegimentCondition = Infantry
            ? FText::Format(LOCTEXT("BerserkerWithInfantry", "Рядом с {0} · F — отделиться"), RegimentName(*Infantry))
            : LOCTEXT("BerserkerJoinInfantry", "Рядом с союзной пехотой · F — присоединиться");
    }
    OfficerHudState.Formation = Regiment ? RegimentOfficerOrders::FormationName(Regiment->formation.shape) : FText::GetEmpty();
    OfficerHudState.ActiveSpecialFormation = Regiment ? RegimentSpecialFormationBit(
        RegimentOfficerOrders::FormationOrder(Regiment->formation.shape)) : 0;
    OfficerHudState.SpecialFormations = Regiment && OfficerInput.bCommandsOpen ? RegimentOfficerOrders::SpecialFormations(
        World, *Regiment, Session->FormationContext(Regiment->team)) : 0;

    if (!Controller)
        return;
    const bool bSnapCamera = bNewOfficer || bOfficerPresentationDirty || !OfficerCamera.IsValid();
    if (!OfficerCamera.IsValid())
    {
        PreviousBattleView = Controller->GetViewTarget();
        OfficerCamera = GetWorld()->SpawnActor<ACameraActor>();
        if (auto* Camera = OfficerCamera.Get())
        {
            auto* View = Camera->GetCameraComponent();
            View->bConstrainAspectRatio = false;
            if (Mission)
                ApplyRegimentBattleCameraExposure(*View);
            View->PostProcessSettings.bOverride_MotionBlurAmount = true;
            View->PostProcessSettings.MotionBlurAmount = 0.f;
            Controller->SetViewTarget(Camera);
            bOfficerPresentationDirty = true;
        }
    }
    if (auto* Camera = OfficerCamera.Get())
    {
        auto* View = Camera->GetCameraComponent();
        if (PreparedSpell || IsGeneralOrderOverview())
        {
            const auto Field = Mission ? Mission->GetPreset().Field : battle::MarchField{};
            const auto Bounds = World.scenario.field_bounds.value_or(battle::TerrainFieldBounds{Field.HalfWidth(), Field.HalfHeight()});
            int32 Width = 0, Height = 0;
            Controller->GetViewportSize(Width, Height);
            const double Aspect = Width > 0 && Height > 0 ? double(Width) / Height : 16.0 / 9.0;
            const FVector Origin = GetBattleOrigin();
            const auto& Hill = World.scenario.hill;
            const auto Overview = RegimentOrderOverviewView(Origin, Bounds, Hill, Aspect);
            auto TacticalView = Overview;
            if (PreparedSpell)
            {
                auto& SpellCamera = Session->SpellTargetCamera;
                const bool bWasPersonal = SpellCamera.IsAtPersonalView();
                TacticalView = SpellCamera.Advance(Overview, Origin, Bounds,
                    Session->SpellTargetWheel, Session->SpellTargetMovement, DeltaSeconds);
                Session->SpellTargetWheel = 0.f;
                Session->SpellTargetMovement = FVector2D::ZeroVector;
                bOfficerPresentationDirty |= bWasPersonal != SpellCamera.IsAtPersonalView();
                if (!SpellCamera.IsAtPersonalView())
                    TacticalView.Location.Z = FMath::Max(TacticalView.Location.Z,
                        Session->TerrainZAt(TacticalView.Location, Origin) + 85.);
            }

            const bool bAtSpellStart = PreparedSpell && Session->SpellTargetCamera.IsAtPersonalView();
            const auto& PersonalConstraint = Session->SpellTargetPersonalAspectConstraint;
            View->bOverrideAspectRatioAxisConstraint = !bAtSpellStart || PersonalConstraint.IsSet();
            View->SetAspectRatioAxisConstraint(bAtSpellStart && PersonalConstraint
                ? *PersonalConstraint : AspectRatio_MaintainXFOV);
            View->SetFieldOfView(TacticalView.FieldOfView);
            Camera->SetActorLocationAndRotation(TacticalView.Location, TacticalView.Rotation);
            if (auto* Blade = OfficerViewBlade.Get())
                Blade->SetVisibility(false);
            if (auto* Axe = Session->OfficerViewOffhandAxe.Get())
                Axe->SetVisibility(false);
            if (auto* Shield = Session->OfficerViewShield.Get())
                Shield->SetVisibility(false);
            OfficerHudState.AimPoint.Reset();
            OfficerAimSeconds = 0.f;
            UpdateArtilleryAim(DeltaSeconds, *Camera);
            return;
        }
        View->bOverrideAspectRatioAxisConstraint = false;
        const double Now = FPlatformTime::Seconds();
        const double FocusWeight = Session->ParryFocus.Weight(Now);
        const double Impact = Session->OfficerImpactStrength *
            (1. - FMath::SmoothStep(0., .16, Now - Session->OfficerImpactAt));
        const double GuardContact = 1. - FMath::SmoothStep(0., .14, Now - Session->OfficerGuardContactAt);
        const FRotator Rotation(OfficerCameraPitch + 1.35 * Impact, OfficerCameraYaw, .75 * Impact);
        const bool bMounted = Unit->troop == battle::UnitTroop::Mounted;
        const FVector Origin = GetBattleOrigin();
        const double Alpha = Session->VisualAlpha();
        const FVector CurrentFooting = Session->VisualUnitLocation(*Unit, Origin);
        const FVector Footing = Session->PreviousControlledOfficer == Unit->id && !bNewOfficer
            ? FMath::Lerp(Session->WorldLocation(Session->PreviousOfficerPosition, Origin) +
                FVector(0., 0., Session->PreviousOfficerAirClearance), CurrentFooting, Alpha)
            : CurrentFooting;
        View->SetFieldOfView(RegimentOfficerView::FieldOfView(bFirstPerson) - float(3. * FocusWeight));

        OfficerAimSeconds -= DeltaSeconds;
        if (!CanDirectControlOfficer())
        {
            OfficerHudState.AimPoint.Reset();
            OfficerAimSeconds = 0.f;
        }
        else if (OfficerAimSeconds <= 0.f || (OfficerHudState.PersonalCombat.Counter > 0.f && OfficerHudState.AimPoint.IsSet()))
        {
            OfficerAimSeconds = .05f;
            OfficerHudState.AimPoint.Reset();
            // The core locks a counter to the attacker whose blow was parried.
            if (OfficerHudState.bAttackReady && !OfficerHudState.bOperatingFieldGun && OfficerHudState.PersonalCombat.Counter <= 0.f)
                if (const auto* Aim = battle::FindUnit(World,
                    RegimentOfficerOrders::PersonalTarget(World, float(FMath::DegreesToRadians(OfficerCameraYaw)),
                        false, bDragon)))
                    OfficerHudState.AimPoint = Session->VisualUnitLocation(*Aim, Origin) +
                        FVector(0, 0, Aim->troop == battle::UnitTroop::Mounted ? 176.0 : 113.0);
            OfficerHudState.bIncomingArrow = std::ranges::any_of(World.attacks, [Unit, &World](const auto& Attack)
            {
                return Attack.officer_arrow && Attack.target == Unit->id &&
                    Attack.due_tick <= World.tick + 18;
            });
        }
        if (bFirstPerson)
        {
            FVector Eyes = bDragon ? RegimentOfficerView::DragonEyes(Footing, OfficerCameraYaw)
                                  : RegimentOfficerView::Eyes(Footing, bMounted);
            if (const auto* Station = battle::FindUnit(World, Session->Station))
            {
                const auto Forward = FRotator(0., FMath::RadiansToDegrees(double(Station->pose.yaw)), 0.).Vector();
                Eyes = Session->VisualUnitLocation(*Station, Origin) - Forward * 135. + FVector(0., 0., 182.);
            }
            if (bDragon)
            {
                const auto Terrain = Mission ? Mission->GetPreset().Terrain : battle::MarchTerrain::StoneWalls;
                Eyes = Session->LimitOfficerCamera(Footing + FVector(0., 0., 485.), Eyes, Origin, Terrain);
            }
            Camera->SetActorLocationAndRotation(Eyes, Rotation);
            UpdateArtilleryAim(DeltaSeconds, *Camera);
            const auto& Swing = Session->OfficerSwing;
            double Reach = Swing ? RegimentOfficerView::BladeReach(Swing->Age(World.tick, Alpha), Swing->Windup()) : 0.0;
            if (Swing && Swing->Result == battle::PersonalCombatResult::HeavyStrike)
                Reach *= 1.22;
            else if (Swing && Swing->Result == battle::PersonalCombatResult::CounterStrike)
                Reach *= .82;
            if (OfficerHudState.PersonalCombat.bCharging)
                Reach = -.12 - .24 * OfficerHudState.PersonalCombat.Charge;
            if (!IsBattlePaused())
                OfficerGuardAlpha = FMath::Lerp(OfficerGuardAlpha,
                    OfficerHudState.bParryActive ? 1.0 : FMath::Max(GuardContact, FocusWeight),
                    1.0 - FMath::Exp(-34.0 * DeltaSeconds));
            if (!bDragon && Unit->platform == battle::BattlePlatform::None && !OfficerHudState.bOperatingFieldGun)
                UpdateOfficerViewBlade(*Camera, Reach);
            else
            {
                if (auto* Blade = OfficerViewBlade.Get())
                    Blade->SetVisibility(false);
                if (auto* Axe = Session->OfficerViewOffhandAxe.Get())
                    Axe->SetVisibility(false);
                if (auto* Shield = Session->OfficerViewShield.Get())
                    Shield->SetVisibility(false);
            }
            return;
        }
        if (auto* Blade = OfficerViewBlade.Get())
            Blade->SetVisibility(false);
        if (auto* Axe = Session->OfficerViewOffhandAxe.Get())
            Axe->SetVisibility(false);
        if (auto* Shield = Session->OfficerViewShield.Get())
            Shield->SetVisibility(false);
        const FVector Pivot = Footing + (bDragon ? FVector(0, 0, 370.0)
                                                : FVector(0, 0, bMounted ? 207.0 : 143.0));
        const double Follow = bSnapCamera ? 1.0 : 1.0 - FMath::Exp(-18.0 * DeltaSeconds);
        OfficerCameraPivot = FMath::Lerp(OfficerCameraPivot, Pivot, Follow);
        OfficerCameraZoom = FMath::Lerp(OfficerCameraZoom, OfficerCameraDistance, Follow);
        const double Far = FMath::SmoothStep(650.0, 2700.0, OfficerCameraZoom);
        const FRotator Orbit(FMath::Lerp(Rotation.Pitch, FMath::Min(Rotation.Pitch, -30.0), Far), Rotation.Yaw, 0.0);
        const FVector Shoulder = bDragon ? FVector::ZeroVector : FRotationMatrix(Orbit).GetScaledAxis(EAxis::Y) *
            (OfficerShoulderOffsetCm * (1.0 - Far));
        const FVector Focus = OfficerCameraPivot + Shoulder;
        FVector Wanted = Focus - Orbit.Vector() * (OfficerCameraZoom + (bMounted ? 80.0 : 0.0));
        FRotator CameraRotation = Orbit;
        CameraRotation.Roll = Rotation.Roll;
        const double MinimumZ = Session->TerrainZAt(Wanted, Origin) + 85.0;
        if (Wanted.Z < MinimumZ)
        {
            Wanted.Z = MinimumZ;
            CameraRotation = (Focus - Wanted).Rotation();
        }
        const auto Terrain = Mission ? Mission->GetPreset().Terrain : battle::MarchTerrain::StoneWalls;
        const FVector Position = Session->LimitOfficerCamera(OfficerCameraPivot, Wanted, Origin, Terrain);
        Camera->SetActorLocationAndRotation(Position, CameraRotation);
        UpdateArtilleryAim(DeltaSeconds, *Camera);
    }
}

void ARegimentBattleField::AttachHud()
{
    auto* Controller = GetWorld()->GetFirstPlayerController();
    auto* Player = Controller ? Controller->GetLocalPlayer() : nullptr;
    if (!Player || !Player->ViewportClient || !Player->ViewportClient->GetGameLayerManager())
        return;

    auto Widget = SNew(SRegimentBattleHud).Field(this);
    Player->ViewportClient->AddViewportWidgetForPlayer(Player, Widget, 10);
    BattleHud = Widget;
    HudPlayer = Player;
    FInputModeGameAndUI InputMode;
    InputMode.SetWidgetToFocus(Player->ViewportClient->GetGameViewportWidget());
    InputMode.SetHideCursorDuringCapture(false);
    Controller->SetInputMode(InputMode);
    Controller->bShowMouseCursor = true;
}

void ARegimentBattleField::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!RegimentAuth::CanPlay())
    {
        if (bGameplayStarted)
        {
            RemoveHud();
            if (Session)
                ClearBattle();
            Mission.Reset();
            StandaloneBoard.Reset();
            bGameplayStarted = false;
        }
        return;
    }
    if (!bGameplayStarted)
        StartAdmittedGameplay();
    if (IsConfirmingDefeat())
    {
        if (auto* Player = GetWorld()->GetFirstPlayerController(); Player && Player->WasInputKeyJustPressed(EKeys::Escape))
            CancelDefeat();
        return;
    }
    if (OfficerNoticeSeconds > 0.f)
    {
        OfficerNoticeSeconds -= DeltaSeconds;
        if (OfficerNoticeSeconds <= 0.f)
            ShowOfficerNotice(FText::GetEmpty());
    }
    if (OfficerCueSeconds > 0.f)
    {
        OfficerCueSeconds -= DeltaSeconds;
        if (OfficerCueSeconds <= 0.f)
        {
            OfficerHudState.CombatCue = ERegimentOfficerCombatCue::None;
            OfficerHudState.CombatText = FText::GetEmpty();
            OfficerHudState.ImpactPoint.Reset();
        }
    }
    if (Mission && !Mission->TacticalScenario)
    {
        Mission->TickMarch(DeltaSeconds);
        if (Mission->TacticalScenario)
        {
            if (StartBattle())
            {
                Mission->BeginTactical();
                bCameraApplied = true;
            }
            else
                Mission->ReturnToSetup();
        }
        return;
    }
    const bool bSubmittingDefeat = Session && Session->Defeat == FRegimentBattleSession::EDefeat::Submitted;
    const bool bTickOverviewCamera = Mission && !bSubmittingDefeat && !Mission->IsBattleReportOpen() && !IsChoosingOfficer() &&
        !OfficerHudState.bActive && (!Session || !Session->IsScriptedPerf());
    if (Mission && (bSetupRequested || (bTickOverviewCamera && Mission->TickCamera(DeltaSeconds))))
    {
        if (auto* Mass = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
            Mass && Mass->GetEntityManager().IsProcessing())
            return;
        ClearBattle();
        RemoveHud();
        Mission->ReturnToSetup();
        bRestartRequested = false;
        bSetupRequested = false;
        bCameraApplied = false;
        return;
    }
    if (!bSmokeRun && !(Mission && Mission->bSmoke) && !BattleHud.IsValid())
        AttachHud();

    if (bRestartRequested)
    {
        auto* Mass = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
        if (Mass && Mass->GetEntityManager().IsProcessing())
            return;
        bRestartRequested = false;
        if (!StartBattle())
            return;
        DeltaSeconds = 0.f;
    }
    if (!Session)
        return;
    ObserveBattleCrisis();
    const bool bFallenModeChanged = Session->UpdateFallenMode(!bSmokeRun && !(Mission && Mission->bSmoke) &&
        Session->PerfKeepFallen.Get(RegimentFallenSettings::KeepFallen()));
    if (PresentedTick.IsSet() && Session->Perf && Session->Perf->IsMeasuring())
        Session->Perf->RecordGameFrame(Session->IsPerfOfficerView(), FPlatformTime::Seconds(), Session->Simulation.tick);
    if (!bSubmittingDefeat && !Session->IsScriptedPerf() && !bSmokeRun && !(Mission && (Mission->bSmoke || Mission->IsBattleReportOpen())))
    {
        UpdateSiegePotential();
        ProcessOfficerInput();
    }
    else
        SuspendPersonalOfficerInput();

    if (!bCameraApplied && OverviewCamera)
    {
        if (auto* Controller = GetWorld()->GetFirstPlayerController())
        {
            Controller->SetViewTarget(OverviewCamera);
            bCameraApplied = true;
        }
    }

    if (Session->bQueueInitialPossession && !bSubmittingDefeat && GetWorld()->GetFirstPlayerController())
    {
        const uint64 Commander = Session->MissionProgress ? Session->MissionProgress->InitialCommander() : 0;
        if (CanPossessOfficer(Commander))
        {
            PossessOfficer(Commander);
            Session->bQueueInitialPossession = false;
        }
    }

    if (!PresentedTick.IsSet())
    {
        if (!PresentFrame())
            return;
        // These records are used only by the headless scene check.
        if (bSmokeRun)
        {
            for (const auto& Entry : Session->Units)
                Session->InitialHandles.Add(Entry.Key, Entry.Value.Entity);
            const auto& Simulation = Session->Simulation;
            const auto Blue = ReadUnitTransform(1);
            const auto Orange = ReadUnitTransform(51);
            UE_LOG(LogRegimentBattle, Display,
                   TEXT("RegimentBattle ready: units=%d entities=%d meshes=%d commands=%d poses=%d x1=%.2f x51=%.2f y1=%.2f y51=%.2f yaw1=%.2f yaw51=%.2f"),
                   int32(Simulation.units.size()), CountValidEntities(), CountFigures(),
                   int32(Simulation.command_state->nodes.size()), CountMatchingPoses(),
                   Blue.GetLocation().X, Orange.GetLocation().X, Blue.GetLocation().Y,
                   Orange.GetLocation().Y, Blue.Rotator().Yaw, Orange.Rotator().Yaw);
        }
        if (Mission && Mission->bSmoke)
        {
            int32 Staff[int32(ECommandFigure::Count)] = {};
            int32 MountedStaff[int32(ECommandFigure::Count)] = {};
            for (const auto& Entry : Session->Units)
            {
                const auto Figure = Session->CommandFigure({Entry.Key});
                const bool bNeedsInsignia = Figure == ECommandFigure::Standard ||
                    Figure == ECommandFigure::Musician || Figure == ECommandFigure::General;
                if (Entry.Value.Figure.IsValid() && Entry.Value.Weapon.IsValid() &&
                    (!bNeedsInsignia || Entry.Value.Insignia.IsValid()))
                {
                    ++Staff[int32(Figure)];
                    if (Entry.Value.Mount.IsValid())
                        ++MountedStaff[int32(Figure)];
                }
            }
            UE_LOG(LogRegimentBattle, Display,
                TEXT("RegimentMission tactical: regiments=%d figures=%d mass=%d blue=%d orange=%d commands=%d"),
                int32(Session->Simulation.regiments.size()), CountFigures(), CountValidEntities(),
                HudState.BlueAlive, HudState.OrangeAlive, int32(Session->Simulation.command_state->nodes.size()));
            UE_LOG(LogRegimentBattle, Display, TEXT("RegimentMission staff: officers=%d banners=%d musicians=%d leaders=%d generals=%d"),
                Staff[int32(ECommandFigure::Officer)], Staff[int32(ECommandFigure::Standard)],
                Staff[int32(ECommandFigure::Musician)], Staff[int32(ECommandFigure::Commander)],
                Staff[int32(ECommandFigure::General)]);
            UE_LOG(LogRegimentBattle, Display, TEXT("RegimentMission mounted staff: officers=%d banners=%d musicians=%d leaders=%d generals=%d"),
                MountedStaff[int32(ECommandFigure::Officer)], MountedStaff[int32(ECommandFigure::Standard)],
                MountedStaff[int32(ECommandFigure::Musician)], MountedStaff[int32(ECommandFigure::Commander)],
                MountedStaff[int32(ECommandFigure::General)]);
            int32 Spears = 0, Mounted = 0;
            for (const auto& Unit : Session->Simulation.units)
                if (const auto* View = Session->Units.Find(Unit.id.value))
                {
                    Spears += Unit.troop == battle::UnitTroop::Spearman &&
                        View->Weapon.IsValid() && View->Insignia.IsValid();
                    Mounted += Unit.troop == battle::UnitTroop::Mounted &&
                        View->Figure.IsValid() && View->Mount.IsValid();
                }
            UE_LOG(LogRegimentBattle, Display, TEXT("RegimentMission troops: spears=%d mounted=%d"), Spears, Mounted);
        }
    }

    auto& Simulation = Session->Simulation;
    if (Mission && Simulation.scenario.fortress)
    {
        battle::UnitId OverviewMage;
        if (Simulation.scenario.fortress->castle_town && !Simulation.controlled)
        {
            const uint64 Selected = Session->OverviewRegiment.Get(0);
            if (const auto* Card = Session->FieldCards.FindByPredicate([Selected](const auto& Row)
                { return Row.Id == Selected && Row.bMagic; }))
                OverviewMage = RegimentOfficerOrders::ResolvePickerUnit(Simulation, Card->Command);
        }
        Mission->PresentFortressDamage(Simulation, OverviewMage.value);
        Session->PresentSiegeEquipment(*this, GetBattleOrigin(), StaffBlock.Get(), StaffCylinder.Get(), FigurePartMaterial.Get());
    }
    if (AdvanceBattleSimulation(DeltaSeconds))
        PresentBattleSimulation(DeltaSeconds, bTickOverviewCamera, bFallenModeChanged);
}

bool ARegimentBattleField::AdvanceBattleSimulation(float DeltaSeconds)
{
    auto& Simulation = Session->Simulation;
    const bool bLargeBattle = Simulation.units.size() > 1000;
    if (!Session->Worker && bLargeBattle && !Session->IsOpening() && !bSmokeRun &&
        !(Mission && Mission->bSmoke) && FPlatformProcess::SupportsMultithreading())
        Session->Worker = MakeUnique<FRegimentStepWorker>();
    auto* Worker = Session->Worker.Get();
    const double PlaybackSeconds = FRegimentBattlePlayback::BattleSeconds(
        Session->ParryFocus.ScaleDelta(FPlatformTime::Seconds(), DeltaSeconds));
    if (Worker)
        Session->VisualClock.Advance(PlaybackSeconds * Session->Playback.SpeedMultiplier(),
            FRegimentBattlePlayback::StepSeconds, IsBattlePaused());
    // In async mode one pass can publish the previous result, another can start the next step.
    const int32 StepsPerFrame = Worker && Worker->Busy() ? 2 : bLargeBattle ? 1 : 8;
    if (Simulation.outcome == battle::BattleOutcome::Running && HudState.Status != ERegimentBattleStatus::Failed)
        Session->Playback.AddTime(PlaybackSeconds, bLargeBattle ? 2 : 0);
    for (int32 Steps = 0; Steps < StepsPerFrame && Simulation.outcome == battle::BattleOutcome::Running &&
         HudState.Status != ERegimentBattleStatus::Failed &&
         (!bSmokeRun || Simulation.tick < SmokeEndTick) &&
         (!Session->Playback.IsPaused() || Session->Defeat == FRegimentBattleSession::EDefeat::Submitted); ++Steps)
    {
        const bool bPublishing = Worker && Worker->Busy();
        if (!bPublishing && Session->CommandCapture && Session->Perf &&
            Session->Perf->IsMeasuring() && Session->Perf->IsReady())
            break;
        if (bPublishing ? !Worker->Ready() : !Session->Playback.TakeStep())
            break;
        const bool bSampleMotion = (bPublishing || !Worker || Session->IsOpening()) && Session->IsMotionSampleDue();
        TMap<uint64, FVector> MotionBeforeStep;
        if (bSampleMotion)
        {
            MotionBeforeStep.Reserve(int32(Simulation.units.size()));
            for (const auto& Unit : Simulation.units)
                if (Unit.alive)
                    MotionBeforeStep.Add(Unit.id.value, FVector(Unit.pose.position.x, Unit.pose.position.y, Unit.pose.position.z));
        }
        if (Session->IsOpening())
        {
            Session->Opening->Advance(Simulation);
            if (bSampleMotion)
                Session->PublishMotionField(MotionBeforeStep, GetBattleOrigin());
            if (bSmokeRun)
                Session->LogOpeningCheckpoint();
            continue;
        }
        const auto Options = RegimentGroupPolicy::SimulationOptions(Session->GroupPolicy ? &*Session->GroupPolicy : nullptr);
        const bool bMeasureStep = Session->Perf && Session->Perf->IsMeasuring() && !Session->Perf->IsReady();
        auto* Contribution = Mission && Mission->HasBattleReport() ? &Session->StepContribution : nullptr;
        if (!bPublishing)
        {
            if (Simulation.controlled)
                QueueOfficerMotion();
            if (Contribution)
                Mission->PrepareBattleReportStep(Simulation, Session->PendingCommands);
            Session->Trace.BeforeStep(Simulation);
            if (Worker)
            {
                Worker->Start(Simulation, Session->PendingCommands, Options, *Session->Navigation,
                    bMeasureStep, Session->CommandCapture.Get(), Contribution != nullptr, Session->Trace.Observer());
                break;
            }
        }
        // The published world still contains all pre-step positions until Commit.
        const auto* ReadyRearRank = Simulation.controlled ? battle::ReadyRearRankRegiment(Simulation) : nullptr;
        const auto RearRankBeforeStep = ReadyRearRank ? ReadyRearRank->id : battle::RegimentId{};
        Session->PreviousControlledOfficer = Simulation.controlled;
        if (const auto* Unit = battle::FindUnit(Simulation, Simulation.controlled))
        {
            Session->PreviousOfficerPosition = Unit->pose.position;
            Session->PreviousOfficerAirClearance = Session->AirClearanceCm(*Unit);
        }
        const double StepStart = bMeasureStep ? FPlatformTime::Seconds() : 0.0;
        // Sample ring anchors before resolution can move or revive any of its members.
        Session->UpdateMagicRingWindups(GetBattleOrigin());
        // GraveRaise clears its selected corpse on resolution, and moves that same unit on success.
        TMap<uint64, battle::Vec3> CorpsesBeforeStep;
        for (const auto& Cast : Simulation.magic_casts)
            if (Cast.due_tick && Cast.due_tick <= Simulation.tick + 1 && Cast.fallen_unit)
                if (const auto* Corpse = battle::FindUnit(Simulation, Cast.fallen_unit))
                    CorpsesBeforeStep.Add(Cast.caster.value, Corpse->pose.position);
        battle::StepProfile StepProfile{};
        const size_t ObstacleCountBeforeStep = Simulation.scenario.obstacles.size();
        auto& StepCommands = Worker ? Worker->Commands : Session->PendingCommands;
        // Combat launches before the step resolves casts or removes expired enchantments.
        Session->CaptureFlamingBowLaunchers();
        auto* Profile = bMeasureStep ? &StepProfile : nullptr;
        bool bStepped;
        if (Worker)
            bStepped = Worker->Commit(Simulation, Contribution);
        else
        {
            const auto Observer = Session->Trace.Observer();
            const battle::command::ScopedExecutionObserver Audit(Observer.get());
            if (Session->CommandCapture)
                bStepped = Session->CommandCapture->Step(Simulation, StepCommands, Options, *Session->Navigation,
                    Profile, Contribution);
            else if (Contribution)
                bStepped = bool(battle::StepWithPersonalContribution(Simulation, StepCommands, Options, *Session->Navigation,
                    *Contribution, Profile));
            else
                bStepped = bool(battle::Step(Simulation, StepCommands, Options, *Session->Navigation, Profile));
        }
        if (bMeasureStep && bStepped)
        {
            Session->Perf->RecordStep(Session->IsPerfOfficerView(),
                Worker ? Worker->Milliseconds : (FPlatformTime::Seconds() - StepStart) * 1000.0,
                Worker ? Worker->Profile : StepProfile, Simulation.tick);
            Session->Perf->ObserveCombat(Simulation.tick, Simulation.events);
        }
        if (!bStepped)
        {
            UE_LOG(LogRegimentBattle, Error, TEXT("BattleCore rejected a simulation tick."));
            Session->ReportPerf();
            if (bSmokeRun || (Mission && Mission->bSmoke))
                FPlatformMisc::RequestExitWithStatus(false, 1);
            HudState.Status = ERegimentBattleStatus::Failed;
            return false;
        }
        if (bSampleMotion)
            Session->PublishMotionField(MotionBeforeStep, GetBattleOrigin());
        Session->UpdateMagicRingWindups(GetBattleOrigin(), Simulation.events);
        if (Session->GroupPolicy && !Session->bLoggedGroupPolicyOverride)
            Session->bLoggedGroupPolicyOverride = LogGroupPolicyOverride(Simulation, Session->GroupPolicy->FeatureSchema());
        for (const auto& Event : Simulation.events)
        {
            if (Event.kind == battle::EventKind::HeroicDeed || Event.kind == battle::EventKind::PersonalCombat)
                Session->HeroResponse.Observe(Simulation, Event);
            if (Session->bAncient && Event.kind == battle::EventKind::OfficerSucceeded)
                if (const auto* Regiment = battle::FindRegiment(Simulation, Event.regiment);
                    Regiment && (!Regiment->order || Regiment->order->type != battle::OrderType::Rally))
                    if (const auto* Musician = Session->LivingMusician(*Regiment))
                        Session->Units.FindOrAdd(Musician->id.value).InstrumentCueTick = Event.tick;
            if (Event.projectile && Event.source == Simulation.controlled && OfficerHudState.DragonTorsoLimit)
            {
                Session->DragonImpact.Observe(Event);
            }
            if (Event.source && Event.source == Session->PreviousControlledOfficer &&
                (Event.kind == battle::EventKind::StandardDropped ||
                 (Event.kind == battle::EventKind::StandardCaptured && Simulation.scenario.rules.hero_era == battle::HeroEra::None) ||
                 Event.kind == battle::EventKind::StandardRecovered))
            {
                if (const auto* OwnerRegiment = battle::FindRegiment(Simulation, Event.regiment))
                {
                    const auto Message = Event.kind == battle::EventKind::StandardDropped
                        ? LOCTEXT("OfficerStandardDropped", "Вы уронили знамя · {0}")
                        : Event.kind == battle::EventKind::StandardCaptured
                            ? LOCTEXT("OfficerStandardCaptured", "Вы захватили знамя · {0}")
                            : LOCTEXT("OfficerStandardRecovered", "Вы вернули знамя · {0}");
                    ShowOfficerNotice(FText::Format(Message, RegimentName(*OwnerRegiment)));
                }
            }
            if (battle::IsOfficerOrderAction(Event.officer_order))
            {
                ObserveVoiceOrder(Event);
                continue;
            }
            if (Event.kind == battle::EventKind::SpellResolved &&
                (battle::CanDirectSpellCaster(Simulation, Event.source) ||
                 (Event.source == Session->PendingMagicResultCaster && Event.tick <= Session->PendingMagicResultDeadline)))
            {
                if (const auto Cast = std::ranges::find(Simulation.magic_casts, Event.source, &battle::MagicCastState::caster);
                    Cast != Simulation.magic_casts.end())
                {
                    const bool bCancelled = Event.reason == "spell cancelled";
                    if (Event.source == Session->PendingMagicResultCaster)
                        Session->PendingMagicResultCaster = {};
                    auto& Result = Session->MagicCastResult;
                    Result.bSucceeded = Event.hit;
                    Result.Title = FText::Format(bCancelled
                        ? LOCTEXT("MagicCastInterruptedCenter", "{0} · прервано")
                        : Event.hit ? LOCTEXT("MagicCastSuccessCenter", "{0} · успех")
                                    : LOCTEXT("MagicCastFailureCenter", "{0} · неудача"),
                        MagicSpellName(Cast->spell));
                    Result.Roll = Cast->last_roll > 0
                        ? FText::Format(LOCTEXT("MagicCastCenterRoll", "{0} · D{1} · выпало {2}"),
                            Cast->last_roll_is_resistance ? LOCTEXT("MagicRollDefender", "Бросок цели") : LOCTEXT("MagicRollCaster", "Бросок мага"),
                            FText::AsNumber(Cast->last_die == 6 ? 6 : 20), FText::AsNumber(Cast->last_roll))
                        : bCancelled ? FText::GetEmpty() : LOCTEXT("MagicCastCenterNoRoll", "Без броска");
                    if (Cast->spell == battle::SpellKind::BookGraveWingedDemon && !bCancelled)
                    {
                        const bool bKilled = Event.hit && std::ranges::any_of(Simulation.events, [&](const auto& Death)
                        {
                            return Death.kind == battle::EventKind::Died && Death.source == Event.source && Death.target == Event.target;
                        });
                        Result.Roll = bKilled ? LOCTEXT("WingedDemonVictimFell", "Цель погибла") :
                            Event.hit ? LOCTEXT("WingedDemonVictimHeld", "Цель пережила атаку") :
                                LOCTEXT("WingedDemonFailed", "Атака не удалась");
                    }
                    Session->MagicCastResultEnd = FPlatformTime::Seconds() + 3.5;
                    if (bCancelled)
                    {
                        ShowOfficerNotice(LOCTEXT("SpellCancelled", "Заклинание прервано. Проверьте дальность до цели."));
                        continue;
                    }
                    RecentMagicSpells.Remove(Cast->spell);
                    RecentMagicSpells.Insert(Cast->spell, 0);
                    if (OfficerHudState.MagicPicker == ERegimentMagicPicker::Recent)
                        RefreshMagicPicker(ERegimentMagicPicker::Recent);
                }
            }
            if (Event.siege_segment > 0 && Event.siege_segment <= Simulation.siege_equipment.size() &&
                (Event.source == Simulation.controlled ||
                 (Event.regiment.value == SelectedOfficerRegiment && Simulation.controlled)))
            {
                const auto Name = SiegeEquipmentName(Simulation.siege_equipment[Event.siege_segment - 1].kind);
                if (Event.reason == battle::FortressPickupOrdered)
                    ShowOfficerNotice(FText::Format(LOCTEXT("SiegePickupOrderNotice", "{0} · полк получил приказ подойти."), Name));
                else if (Event.reason == battle::FortressPickupClaimed)
                    ShowOfficerNotice(FText::Format(LOCTEXT("SiegePickupClaimedNotice", "{0} · расчёт назначен."), Name));
                else if (Event.reason == battle::FortressPickupFailed)
                    ShowOfficerNotice(FText::Format(LOCTEXT("SiegePickupFailedNotice", "{0} · полк не может добраться до снаряжения."), Name));
                else if (Event.reason == battle::FortressPickupCancelled)
                    ShowOfficerNotice(FText::Format(LOCTEXT("SiegePickupCancelledNotice", "{0} · приказ на подбор отменён."), Name));
            }
            if (Event.kind == battle::EventKind::DecisionTrace && Event.reason == battle::command::ArmyAdjutantRecruitedReason)
            {
                Session->OfficerUnits.Add(Event.target.value, ECommandFigure::Adjutant);
                if (Event.source == Simulation.controlled)
                {
                    Session->OfficerMotion.FindOrAdd(Event.target.value);
                    Session->LastAdjutantStatus.Reset();
                    if (const auto* Donor = battle::FindRegiment(Simulation, Event.regiment))
                        ShowOfficerNotice(FText::Format(LOCTEXT("AdjutantEnRoute", "Новый адъютант едет к штабу · {0}"), RegimentName(*Donor)));
                }
            }
            if (Event.kind == battle::EventKind::OrderChanged && Event.source == Simulation.controlled)
            {
                if (Event.reason == battle::FortressLadderAscended)
                    ShowOfficerNotice(LOCTEXT("FortressLadderTop", "Офицер на стене."));
                else if (Event.reason == battle::FortressLadderDescended)
                    ShowOfficerNotice(LOCTEXT("FortressLadderBottom", "Офицер во дворе."));
                else if (Event.reason == "catapult target designated")
                    ShowOfficerNotice(LOCTEXT("BombardmentTargetDelivered", "Расчёты катапульт получили цель."));
                else if (Event.reason == "wall detachment reinforced")
                    ShowOfficerNotice(FText::Format(LOCTEXT("FortressReinforced", "На стену направлено бойцов: {0}."),
                        FText::AsNumber(FMath::RoundToInt(Event.amount))));
            }
            if (Event.kind != battle::EventKind::CommandRejected ||
                (Event.source != Simulation.controlled && !battle::CanDirectSpellCaster(Simulation, Event.source)))
                continue;
            const auto RejectRegimentOrder = [&](const FText& Reason)
            {
                const auto* Regiment = battle::FindRegiment(Simulation, Event.regiment);
                ShowOfficerNotice(Regiment ? FText::Format(LOCTEXT("NamedRegimentOrderRejection", "{0}\n{1}"),
                    RegimentName(*Regiment), Reason) : Reason);
            };
            if (Event.reason == "unavailable or invalid command target" &&
                std::ranges::any_of(StepCommands, [&Event](const auto& Entry)
                {
                    return Entry.command.kind == battle::CommandKind::PickUpStandard &&
                        Entry.command.unit == Event.source && Entry.command.regiment == Event.regiment;
                }))
                RejectRegimentOrder(LOCTEXT("OfficerStandardPickupRejected", "Знамя недоступно для подбора."));
            else if (Event.reason == "unavailable or invalid command target" &&
                std::ranges::any_of(StepCommands, [&Event](const auto& Entry)
                {
                    return Entry.command.kind == battle::CommandKind::CastSpell &&
                        Entry.command.unit == Event.source && Entry.command.regiment == Event.regiment;
                }))
                ShowOfficerNotice(LOCTEXT("SpellRejected", "Заклинание отклонено. Цель вышла из зоны действия или выбыла."));
            else if (Event.reason == battle::command::ArmyAdjutantUnavailableReason)
            {
                Session->LastAdjutantStatus.Reset();
                ShowOfficerNotice(LOCTEXT("AdjutantRequestRejected", "Не удалось выделить всадника с доступным путём к штабу."));
            }
            else if (Event.reason == battle::FieldGunRejectedReason)
                ShowOfficerNotice(LOCTEXT("FieldGunBlocked", "Огонь невозможен · проверьте сектор, препятствия и положение орудия"));
            else if (Event.reason == battle::FieldGunImpossibleShotReason)
                ShowOfficerNotice(LOCTEXT("FieldGunImpossibleShot", "Шанс попадания 0% · цель недостижима"));
            else if (Event.reason == "no nearby compatible wall vacancies")
                RejectRegimentOrder(LOCTEXT("FortressNoAvailableVacancy", "У ближайших постов нет мест для бойцов этого резерва."));
            else if (Event.reason == battle::PlayerReformBlockedReason)
                RejectRegimentOrder(LOCTEXT("LateReformBlocker", "Перестроение отменено. Полк уже не может занять этот строй."));
            else if (Event.regiment && Event.reason == "unavailable or invalid command target")
                RejectRegimentOrder(LOCTEXT("LateCommandBlocker", "Приказ отклонён. Получатель или цель больше недоступны."));
            else
                for (const auto Status : {battle::LocalSignalStatus::OutOfRange, battle::LocalSignalStatus::OutsideCommand,
                    battle::LocalSignalStatus::EnemyRegiment, battle::LocalSignalStatus::NoRegiment, battle::LocalSignalStatus::NoOfficer})
                    if (Event.reason == battle::LocalSignalRejectionReason(Status))
                    {
                        RejectRegimentOrder(RegimentOfficerOrders::LocalSignalBlocker(Status));
                        break;
                    }
        }
        const bool bBreach = Simulation.scenario.fortress && std::ranges::any_of(Simulation.events,
            [](const auto& Event) { return Event.kind == battle::EventKind::SiegeBreached; });
        const bool bGateOpened = Simulation.scenario.fortress && std::ranges::any_of(Simulation.events,
            [](const auto& Event) { return Event.kind == battle::EventKind::SiegeGateOpened; });
        const bool bTerrainSpell = std::ranges::any_of(Simulation.events, [&](const auto& Event)
        {
            if (Event.kind != battle::EventKind::SpellResolved || !Event.hit)
                return false;
            const auto Cast = std::ranges::find(Simulation.magic_casts, Event.source, &battle::MagicCastState::caster);
            return Cast != Simulation.magic_casts.end() &&
                (Cast->spell == battle::SpellKind::BookNatureForest || Cast->spell == battle::SpellKind::BookAurochsStoneSquall);
        });
        if (Mission && (bBreach || bGateOpened || bTerrainSpell || ObstacleCountBeforeStep != Simulation.scenario.obstacles.size()))
        {
            auto Grid = MakeMissionNavigation(Simulation.scenario.obstacles, Mission->GetPreset().Field);
            Session->Navigation = MakeUnique<battle::GridNavigationService>(std::move(Grid));
            if (const auto* Officer = battle::FindUnit(Simulation, Simulation.controlled);
                (bBreach || bGateOpened) && Officer && battle::IsSiegeAttacker(Simulation, battle::UnitTeam(Simulation, *Officer)))
                ShowOfficerNotice(bGateOpened
                    ? LOCTEXT("FortressCapturedGateColumn", "Ворота открыты. Постройте пехоту в колонну (2), затем укажите точку за воротами (M).")
                    : LOCTEXT("FortressBreachColumn", "Открыт проход. Постройте пехоту в колонну (2), затем укажите точку за проломом (M)."));
        }
        const battle::io::BattleTraceOutcome StepOutcome{Simulation.outcome, Simulation.winner_team};
        if (Session->MissionProgress)
        {
            Session->MissionProgress->Update(Simulation, OfficerCommandsOpen(), Session->Station, StepCommands);
            if (StepOutcome.outcome == battle::BattleOutcome::Running &&
                Simulation.outcome != battle::BattleOutcome::Running)
                battle::ExpireTimeReturns(Simulation);
            if (Session->MissionProgress->ReinforcementsArrivedAt(Simulation.tick))
            {
                HudState.BlueStarting += Session->MissionProgress->ArrivedFigureCount(0);
                HudState.OrangeStarting += Session->MissionProgress->ArrivedFigureCount(1);
            }
        }
        ObserveBattleCrisis();
        Session->Trace.AfterStep(Simulation, StepCommands, StepOutcome);
        if (Session->CommandCapture)
            Session->CommandCapture->Checkpoint(Simulation.tick, Simulation.outcome != battle::BattleOutcome::Running,
                Session->Perf && Session->Perf->IsMeasuring());
        ObserveMissionOutcome(Contribution);
        if (!StepCommands.empty())
        {
            for (const auto& Entry : StepCommands)
            {
                const auto& Command = Entry.command;
                if (Command.kind != battle::CommandKind::PickUpStandard || Command.unit != Simulation.controlled)
                    continue;
                const auto Standards = battle::RegimentStandards(Simulation);
                const auto Standard = std::ranges::lower_bound(Standards, Command.target, {},
                    &battle::RegimentStandardState::original_bearer);
                if (Standard != Standards.end() && Standard->original_bearer == Command.target &&
                    Standard->carrier == Command.unit && Standard->capturing_team &&
                    !std::ranges::any_of(Simulation.events, [&Command](const auto& Event)
                    {
                        return Event.kind == battle::EventKind::StandardCaptured &&
                            Event.source == Command.unit && Event.target == Command.target;
                    }))
                {
                    if (const auto* OwnerRegiment = battle::FindRegiment(Simulation, Standard->owner))
                        ShowOfficerNotice(FText::Format(LOCTEXT("OfficerTrophyLifted", "Вы снова подняли трофей · {0}"),
                            RegimentName(*OwnerRegiment)));
                }
            }
            if (std::ranges::any_of(StepCommands, [&](const auto& Packet)
            {
                return Packet.command.kind == battle::CommandKind::IssueCommandTask &&
                    Packet.command.unit == Simulation.controlled;
            }))
                Session->LastStatusOfficer = {};
            StepCommands.clear();
            Session->LastDecisionPresentation.Reset();
        }
        if (Worker)
        {
            Session->VisualClock.Publish();
            // Input sampled against the displayed tick belongs to the first unstarted step.
            for (auto& Packet : Session->PendingCommands)
            {
                FRegimentStepWorker::Retarget(Packet, Simulation.tick);
                if (Packet.command.kind == battle::CommandKind::ReleaseControl && Simulation.controlled)
                    Packet.command.unit = Simulation.controlled;
            }
            if (Session->bDeferredReserve)
            {
                Session->bDeferredReserve = false;
                IntroduceReserve();
            }
            for (const uint64 Node : Session->DeferredRallies)
                RallyRegiment(Node);
            Session->DeferredRallies.Reset();
        }
        if (Mission && Mission->bSmoke)
        {
            const auto& Command = *Simulation.command_state;
            for (const auto& Node : Command.hierarchy.nodes)
                if (Node.level == battle::command::Level::Army)
                {
                    const auto Runtime = std::find_if(Command.nodes.begin(), Command.nodes.end(),
                        [&](const auto& Item) { return Item.node == Node.id; });
                    if (Runtime == Command.nodes.end())
                        continue;
                    for (const auto& Task : Runtime->sent_tasks)
                        if (Task.action == battle::command::TaskKind::Flank && Task.intent.flank_waypoint)
                            Session->SmokeFlankGroups.Add(Task.recipient.value);
                }
        }
        if (Mission && Mission->bSmoke && Simulation.tick <= 3)
        {
            Session->LastDecisionPresentation.Reset();
            RefreshDecisionEntries();
            if (Simulation.tick == 1)
                if (const auto* Initial = Session->DecisionEntries.FindByPredicate([](const auto& Entry)
                    {
                        // The second regiment starts on the bank, with room to leave its ranks.
                        return Entry.Regiment == 2 && Entry.bCanDetach &&
                            Entry.bSkirmishersEnabled && Entry.Skirmishers > 0;
                    }))
                {
                    Session->SmokeSkirmisherNode = Initial->Node;
                    ToggleSkirmishers(Initial->Node);
                }
            const auto* Screen = Session->DecisionEntries.FindByPredicate([this](const auto& Entry)
            {
                return Entry.Node == Session->SmokeSkirmisherNode;
            });
            if (Screen && Simulation.tick == 2)
            {
                Session->bSmokeRecalled = !Screen->bSkirmishersEnabled && Screen->Skirmishers == 0;
                if (Session->bSmokeRecalled)
                    ToggleSkirmishers(Screen->Node);
            }
            else if (Screen && Simulation.tick == 3)
                Session->bSmokeDeployed = Screen->bSkirmishersEnabled && Screen->Skirmishers > 0;
        }
        const FVector Origin = GetBattleOrigin();
        FVector CameraLocation = Origin;
        if (const auto* Controller = GetWorld()->GetFirstPlayerController())
        {
            CameraLocation = PlayerPresentationCamera(Controller, false).Location;
            Session->Smoke.ObserveStep(Simulation, Origin,
                Mission ? Mission->GetPreset().Terrain : battle::MarchTerrain::StoneWalls, CameraLocation);
        }
        Session->AirClearance.Rebuild(Simulation);
        Session->RecordCombatEvents(*GetWorld(), Origin, CameraLocation,
            Mission && Mission->GetPreset().Tutorial == ERegimentTutorial::Infantry, CorpsesBeforeStep);
        const bool bFocusStarted = UpdateOfficerCombatEvents();
        if (bFocusStarted)
            Session->Playback.TrimBacklogForFocus();
        if (!bSmokeRun && !(Mission && Mission->bSmoke))
            Session->PlayBattleSounds(*GetWorld(), Origin, RearRankBeforeStep,
                Mission && Mission->GetPreset().Tutorial == ERegimentTutorial::Infantry
                    ? battle::RegimentId{MissionRegimentsPerTeam + 1} : battle::RegimentId{});
        for (const auto& Regiment : Simulation.regiments)
            Session->Notices.ObserveRegiment(Regiment, Simulation.tick,
                Session->WorldLocation(Regiment.pose.position, Origin));
        if (bFocusStarted || (bSmokeRun && Simulation.tick == SmokeAdvanceTick) ||
            (Session->Perf && Session->Perf->IsMeasuring() && Session->Perf->IsReady()))
            break;
    }

    return true;
}

void ARegimentBattleField::PresentBattleSimulation(float DeltaSeconds, bool bTickOverviewCamera, bool bFallenModeChanged)
{
    auto& Simulation = Session->Simulation;
    Session->SampleMagicRingPhase();
    Session->UpdateMagicRingFeedback(*GetWorld());
    if (Session->IsScriptedPerf())
    {
        if (Session->Perf->IsMeasuring())
            Session->UpdatePerfCamera(*GetWorld(), GetBattleOrigin(),
                Mission ? Mission->GetPreset().Terrain : battle::MarchTerrain::StoneWalls);
    }
    else if (!bSmokeRun && !(Mission && (Mission->bSmoke || Mission->IsBattleReportOpen())))
        UpdateOfficerCamera(DeltaSeconds);
    if (!bSmokeRun && !(Mission && Mission->bSmoke))
        Session->UpdateAcoustics(*GetWorld(), GetBattleOrigin(),
            Mission ? Mission->GetPreset().Terrain : battle::MarchTerrain::OpenField,
            Mission ? Mission->GetPreset().Field : battle::MarchField{});
    const bool bSimulationFrame = PresentedTick.GetValue() != Session->GetDisplayTick();
    UpdateVoiceOrderRelays();
    bool bCameraFrame = false;
    if (!bSimulationFrame && !bSmokeRun && !(Mission && Mission->bSmoke) && !Session->bPerfFullDetail &&
        FPlatformTime::Seconds() - Session->LastPresentationTime >= .08)
    {
        const auto Camera = PlayerPresentationCamera(GetWorld()->GetFirstPlayerController(), false,
            Session->IsScriptedPerf() ? Session->PerfCamera.Get() : OfficerCamera.Get());
        const auto& Previous = Session->LastPresentationCamera;
        bCameraFrame = Session->LastDetailPreset != RegimentDetailPreset() || Session->bRichPromotionPending || !Camera.Location.Equals(Previous.Location, 35.0) ||
            !Camera.Rotation.Equals(Previous.Rotation, .65) || !FMath::IsNearlyEqual(Camera.FieldOfView, Previous.FieldOfView, .2f);
    }
    if ((bSimulationFrame || bCameraFrame || bOfficerPresentationDirty || bFallenModeChanged) && !PresentFrame())
        return;
    UpdateVoiceOrderReadiness();
    Session->VisualFrame.Present(Session->VisualAlpha());
    Session->PresentOfficerMotion(Session->VisualAlpha());
    if (bTickOverviewCamera && !IsChoosingOfficer() && !OfficerHudState.bActive && !Mission->IsBattleReportOpen())
        Mission->PresentFollowCamera(DeltaSeconds);
    if (Simulation.outcome == battle::BattleOutcome::Running && !Session->DragonBreaths.IsEmpty())
        Session->PresentDragonBreaths(*this, &Session->LastPresentationCamera);
    Session->PresentMagicRing();
    Session->PresentAreaSpells(*this, GetBattleOrigin());
    if (Session->HasAnimatedWindup() ||
        (Simulation.outcome == battle::BattleOutcome::Running && !Session->GraveHarvests.IsEmpty()))
        Session->PresentMagicEffects(GetBattleOrigin());
    bOfficerPresentationDirty = false;
    if (Session->Perf && (Session->Perf->IsReady() || Simulation.outcome != battle::BattleOutcome::Running))
        Session->ReportPerf();
    const bool bCheckMission = Mission && Mission->bSmoke && Simulation.tick >= 20;
    const bool bDaggersDrawn = bCheckMission && std::any_of(Simulation.units.begin(), Simulation.units.end(),
        [](const auto& Unit) { return Unit.dagger_drawn; });
    int32 DeployedScreens = 0;
    if (bCheckMission && Session->SmokeSkirmisherNode)
    {
        const auto* Screen = Session->DecisionEntries.FindByPredicate([this](const auto& Entry)
        {
            return Entry.Node == Session->SmokeSkirmisherNode;
        });
        if (const auto* Regiment = Screen ? battle::FindRegiment(Simulation, {Screen->Regiment}) : nullptr)
            for (const auto Id : Regiment->units)
                if (const auto* Unit = battle::FindUnit(Simulation, Id);
                    Unit && Unit->alive && Unit->skirmisher && IsOutsideFormation(*Unit, *Regiment))
                    ++DeployedScreens;
    }
    const bool bMeleeShown = bCheckMission && Session->DecisionEntries.ContainsByPredicate(
        [](const auto& Entry) { return Entry.MeleeRegiments > 0 && !Entry.Contact.IsEmpty(); });
    if (bCheckMission && ((bDaggersDrawn && bMeleeShown && DeployedScreens > 0) || Simulation.tick >= 260 ||
        Simulation.outcome != battle::BattleOutcome::Running))
    {
        int32 Generals = 0, Groups = 0, Leaves = 0, Active = 0, Moved = 0, Screens = 0, Daggers = 0;
        int32 GeneralPlans = 0, GroupOrders = 0, ContactCards = 0, OwnCards = 0, OpposingCards = 0;
        const auto& Command = *Simulation.command_state;
        // Validate the two-army simulation independently of the friendly-only player presentation.
        for (const auto& Node : Command.hierarchy.nodes)
        {
            Groups += Node.level == battle::command::Level::Group;
            Leaves += Node.level == battle::command::Level::Regiment;
            if (Node.level != battle::command::Level::Army)
                continue;
            const auto Officer = std::ranges::find(Simulation.officers, Node.commander, &battle::OfficerSpec::id);
            const auto* Unit = Officer != Simulation.officers.end() ? battle::FindUnit(Simulation, Officer->unit) : nullptr;
            Generals += Unit && Unit->alive;
            const auto Runtime = std::find_if(Command.nodes.begin(), Command.nodes.end(),
                [&](const auto& Item) { return Item.node == Node.id; });
            if (Runtime == Command.nodes.end() || Runtime->sent_tasks.empty())
                continue;
            ++GeneralPlans;
            for (const auto& Task : Runtime->sent_tasks)
            {
                const auto* Recipient = battle::command::FindNode(Command.hierarchy, Task.recipient);
                if (Recipient && Recipient->parent == Node.id)
                    ++GroupOrders;
            }
        }
        for (const auto& Entry : Session->DecisionEntries)
        {
            OwnCards += Entry.Team == 0;
            OpposingCards += Entry.Team != 0;
            Active += !Entry.Action.IsEmpty() && !Entry.Detail.IsEmpty() &&
                (!Entry.Contact.IsEmpty() || !Entry.Intel.IsEmpty());
            ContactCards += Entry.MeleeRegiments > 0 && !Entry.Contact.IsEmpty();
        }
        for (size_t Index = 0; Index < Simulation.units.size(); ++Index)
        {
            const auto& Unit = Simulation.units[Index];
            Moved += !Unit.regiment && Unit.pose.position != Simulation.scenario.units[Index].pose.position;
            Screens += Unit.skirmisher;
            Daggers += Unit.dagger_drawn;
        }
        UE_LOG(LogRegimentBattle, Display,
            TEXT("RegimentMission decisions: generals=%d groups=%d leaves=%d active=%d moved=%d screens=%d daggers=%d contact=%d"),
            Generals, Groups, Leaves, Active, Moved, Screens, Daggers, ContactCards);
        UE_LOG(LogRegimentBattle, Display,
            TEXT("RegimentMission army orders: plans=%d groups=%d flankRoutes=%d"),
            GeneralPlans, GroupOrders, Session->SmokeFlankGroups.Num());
        UE_LOG(LogRegimentBattle, Display, TEXT("RegimentMission decision display: own=%d opposing=%d"), OwnCards, OpposingCards);
        UE_LOG(LogRegimentBattle, Display, TEXT("RegimentMission skirmisher orders: recalled=%d deployed=%d outside=%d"),
            int32(Session->bSmokeRecalled), int32(Session->bSmokeDeployed), DeployedScreens);
        const bool bAction = Simulation.combat_events > 0 ||
            !std::equal(Simulation.regiments.begin(), Simulation.regiments.end(),
                Simulation.scenario.regiments.begin(), [](const auto& Active, const auto& Initial)
                {
                    return Active.pose == Initial.pose;
                });
        const bool bValid = CountMatchingPoses() == CountValidEntities() && OwnCards == 10 && OpposingCards == 0 &&
            Generals == 2 && Groups == 6 && Leaves == 12 && GeneralPlans == 2 && GroupOrders == Groups &&
            Active > Generals && ContactCards > 0 && Moved > 0 && Daggers > 0 && bAction &&
            Session->bSmokeRecalled && Session->bSmokeDeployed && DeployedScreens > 0;
        UE_LOG(LogRegimentBattle, Display, TEXT("RegimentMission advanced: tick=%llu aligned=%d action=%d"),
            static_cast<unsigned long long>(Simulation.tick), int32(bValid), int32(bAction));
        FPlatformMisc::RequestExitWithStatus(false, bValid ? 0 : 1);
        return;
    }
    const bool bBattleEnded = Simulation.outcome != battle::BattleOutcome::Running;
    const bool bRecoveringDragon = bBattleEnded && Session->LastDragonHitTick &&
        double(Simulation.tick) - double(Session->LastDragonHitTick) + FMath::FloorToDouble(Session->PostBattleTicks) <
            FDragonHitVisual::RecoveryTicks;
    const bool bLingeringEffects = bBattleEnded &&
        (Session->Smoke.HasActivePuffs(Simulation.tick, Session->PostBattleTicks) || Session->Smoke.HasVisiblePuffs() ||
            !Session->MagicPulses.IsEmpty() || !Session->GraveHarvests.IsEmpty() || !Session->MagicRingCues.IsEmpty());
    const auto BeforeHeroTick = GetBattleNoticeTick();
    if (bBattleEnded && (Session->HasFallen() || !GetBattleNotices().IsEmpty() || bLingeringEffects ||
        Session->HeroResponse.NeedsTimeAt(BeforeHeroTick, Session->bAncient) ||
        !Session->DragonBreaths.IsEmpty() || bRecoveringDragon) && !IsBattlePaused())
    {
        const double Rate = Session->Playback.SpeedMultiplier();
        const double PreviousTicks = Session->PostBattleTicks;
        Session->PostBattleTicks += Rate * FRegimentBattlePlayback::BattleSeconds(DeltaSeconds) / FRegimentBattlePlayback::StepSeconds;
        Session->SampleMagicRingPhase();
        Session->UpdateMagicRingFeedback(*GetWorld());
        Session->PresentMagicRing();
        const bool bSpellPoseFrame = uint64(PreviousTicks) != uint64(Session->PostBattleTicks) &&
            Session->MagicPulses.ContainsByPredicate([&](const FRegimentMagicPulse& Pulse)
            {
                const double PreviousAge = Session->MagicPulseAge(Pulse, PreviousTicks);
                return (Pulse.RaisedUnit && PreviousAge < RegimentMagicEffects::DurationTicks) || PreviousAge < 0.;
            });
        Session->Notices.Expire(GetBattleNoticeTick());
        // Finish figure animations tied to impacts even after the battle ends.
        const bool bBreathPoseFrame = !Session->DragonBreaths.IsEmpty() &&
            uint64(PreviousTicks) != uint64(Session->PostBattleTicks);
        const bool bHitPoseFrame = bRecoveringDragon && uint64(PreviousTicks) != uint64(Session->PostBattleTicks);
        // Test the old sample so crossing the cue deadline also draws the restored pose.
        const bool bHeroPoseFrame = BeforeHeroTick != GetBattleNoticeTick() && Session->HeroResponse.HasPoseAt(BeforeHeroTick, Session->bAncient);
        const bool bResampleFigures = bSpellPoseFrame || bBreathPoseFrame || bHitPoseFrame || bHeroPoseFrame;
        if (bResampleFigures)
        {
            if (!PresentFrame())
                return;
        }
        else if (bLingeringEffects)
            if (const auto* Controller = GetWorld()->GetFirstPlayerController())
                Session->PresentEffects(*this, GetBattleOrigin(), PlayerPresentationCamera(Controller, true), OfficerCamera.IsValid());
        if (!Session->DragonBreaths.IsEmpty())
            Session->PresentDragonBreaths(*this, &Session->LastPresentationCamera);
        if (!bResampleFigures && !bSimulationFrame && !bCameraFrame && Session->HasFallen())
            Session->PresentFallen(*this, nullptr, GetBattleOrigin(),
                FactionMaterials[0] ? FactionMaterials[0].Get() : BlueMarkerMaterial.Get(),
                FactionMaterials[1] ? FactionMaterials[1].Get() : OrangeMarkerMaterial.Get(), FigurePartMaterial.Get());
    }

    if (bSmokeRun && Simulation.tick == SmokeAdvanceTick && bSimulationFrame)
    {
        bool bStable = Session->Units.Num() == Session->InitialHandles.Num();
        int32 Equipped = 0;
        int32 Painted = 0;
        int32 Rigs = 0;
        for (const auto& Rig : Session->Rigs)
            Rigs += Rig && Rig->IsValid() ? 1 : 0;
        for (const auto& Entry : Session->Units)
        {
            const auto* First = Session->InitialHandles.Find(Entry.Key);
            bStable &= First && *First == Entry.Value.Entity;
            Equipped += Entry.Value.Weapon.IsValid() ? 1 : 0;
            if (const auto* Figure = Entry.Value.Figure.Get())
            {
                const auto* Team = Entry.Key <= UnitsPerTeam ? BlueFigureMaterial.Get() : OrangeFigureMaterial.Get();
                Painted += Team && Team == Figure->GetMaterial(0) ? 1 : 0;
            }
        }
        UE_LOG(LogRegimentBattle, Display,
               TEXT("RegimentBattle advanced: tick=100 units=%d entities=%d meshes=%d poses=%d stable=%d x1=%.2f x51=%.2f"),
               int32(Session->Simulation.units.size()), CountValidEntities(), CountFigures(),
               CountMatchingPoses(), bStable ? 1 : 0,
               ReadUnitTransform(1).GetLocation().X, ReadUnitTransform(51).GetLocation().X);
        UE_LOG(LogRegimentBattle, Display, TEXT("RegimentBattle figures: rigs=%d equipped=%d painted=%d arrowSlots=%d"),
            Rigs, Equipped, Painted, ArrowVisuals->GetInstanceCount());
    }
    if (bSmokeRun)
    {
        const auto& Check = Session->MeleeSmoke.GetValue();
        const bool bSuccess = Check.Hits > 0 && Check.Reactions > 0 && Check.Deaths > 0 &&
            Check.bCollapsed && Check.bExpired && Simulation.tick >= SmokeAdvanceTick;
        if (!bSuccess && Simulation.tick < SmokeEndTick &&
            (Simulation.outcome == battle::BattleOutcome::Running || !Session->Fallen.IsEmpty()))
            return;
        UE_LOG(LogRegimentBattle, Display,
            TEXT("RegimentBattle combat: meleeHits=%d reactions=%d meleeDeaths=%d collapsed=%d expired=%d aligned=%d firstMeleeOnFlank=%d"),
            Check.Hits, Check.Reactions, Check.Deaths, int32(Check.bCollapsed), int32(Check.bExpired), int32(bSuccess),
            int32(Check.FirstMeleeTick.IsSet() && Check.bFirstMeleeOnFlank));
        SetActorTickEnabled(false);
        FPlatformMisc::RequestExitWithStatus(false, bSuccess ? 0 : 1);
    }
}

bool ARegimentBattleField::PresentFrame()
{
    auto* Subsystem = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
    if (!Subsystem)
        return false;
    auto& Mass = Subsystem->GetMutableEntityManager();
    if (Mass.IsProcessing())
        return false;

    ObserveBattleCrisis();
    const bool bMeasureFrame = Session->Perf && Session->Perf->IsMeasuring();
    const double StartTime = bMeasureFrame ? FPlatformTime::Seconds() : 0.0;
    double PhaseStart = StartTime;
    FRegimentPresentationProfile Profile;
    const auto MeasurePhase = [&](double& Milliseconds)
    {
        if (bMeasureFrame)
        {
            const double Now = FPlatformTime::Seconds();
            Milliseconds = (Now - PhaseStart) * 1000.0;
            PhaseStart = Now;
        }
    };
    bool bHasLifecycleCommands = false;
    const auto& Simulation = Session->Simulation;
    const FVector Origin = GetBattleOrigin();
    const uint64 DisplayTick = Session->GetDisplayTick();
    const auto HeroTick = GetBattleNoticeTick();
    const double IdleSeconds = double(DisplayTick) * FRegimentBattlePlayback::StepSeconds;
    // Slow breathing remains visible at distance without uploading every instance every simulation step.
    const double ProxyIdleSeconds = double(RegimentIdle::ProxyTick(DisplayTick)) * FRegimentBattlePlayback::StepSeconds;
    const bool bSimulationFrame = !PresentedTick.IsSet() || PresentedTick.GetValue() != DisplayTick;
    if (!PresentedTick.IsSet())
        Session->AirClearance.Rebuild(Simulation);
    const bool bMassOriginChanged = Origin != Session->LastMassOrigin;
    auto& VisualFrame = Session->VisualFrame;
    const bool bInterpolate = !bSmokeRun && !(Mission && Mission->bSmoke) && !bMassOriginChanged;
    VisualFrame.Begin(bInterpolate ? Session->VisualAlpha() : 1., !bSimulationFrame);
    const uint64 FrameTicks = DisplayTick - PresentedTick.Get(DisplayTick);
    const double FrameSeconds = FrameTicks * FRegimentBattlePlayback::StepSeconds;
    const bool bAllRich = Simulation.units.size() <= 500 &&
        (bSmokeRun || (Mission && Mission->bSmoke) || Session->bPerfFullDetail);
    const bool bCacheLocations = !bAllRich && !Session->bPerfBaselinePresentation;
    const bool bTrainingInfantry = Mission && Mission->GetPreset().Tutorial == ERegimentTutorial::Infantry;
    constexpr battle::RegimentId PracticeTargets{MissionRegimentsPerTeam + 1};
    const auto HiddenOfficer = OfficerCamera.IsValid() && OfficerHudState.bFirstPerson && !IsOfficerTacticalOverview()
        ? Simulation.controlled : battle::UnitId{};
    if (bCacheLocations)
        Session->PresentationLocations.SetNumUninitialized(int32(Simulation.units.size()));
    for (auto& Entry : Session->Platforms)
        Entry.Value.Reset();
    for (auto& Entry : Session->PlatformIdle)
        Entry.Value.Reset();
    for (auto& Entry : Session->FantasyCreatures)
        Entry.Value.Reset();
    for (auto& Entry : Session->FantasyCrews)
        Entry.Value.Reset();
    for (auto& Vehicle : Session->FieldGunTrain)
        Vehicle.Reset();
    for (auto& Vehicle : Session->FieldGunTrainIdle)
        Vehicle.Reset();
    Session->LightGunCarriage.Reset();
    Session->LightGunCrew.Reset();
    Session->TimeSkiff.Reset();
    for (auto& Entry : Session->AncientShields)
        Entry.Value.Reset();
    for (auto& Entry : Session->OfficerShields)
        Entry.Value.Reset();
    for (auto& Entry : Session->Instruments)
        Entry.Value.Reset();
    for (auto& Flag : Session->FieldStandards)
        Flag.Value.Reset();
    for (auto& Entry : Session->EraHeadgear)
        Entry.Value.Reset();
    for (auto& Entry : Session->HistoricalDress)
        for (auto& Segment : Entry.Value.Segments)
            Segment.Reset();
    Session->AdjutantKit.Reset();
    for (auto& Kit : Session->CommandKits)
        Kit.Reset();
    for (auto& Face : Session->CostumeFaces)
        Face.Reset();
    for (auto& Entry : Session->HistoricalProxies)
        Entry.Value.Reset();
    for (auto& Entry : Session->MusicianProxies)
        Entry.Value.Reset();
    for (auto& Entry : Session->FlyingProxies)
        Entry.Value.Reset();
    for (auto& Rank : Session->SarissaProxies)
        Rank.Reset();
    for (auto& Entry : Session->HistoricalTack)
        Entry.Value.Reset();
    for (auto& Entry : Session->LooseWeapons)
        Entry.Value.Reset();
    for (auto& Entry : Session->RiggedWeapons)
        Entry.Value.Reset();
    for (auto& Banner : Session->SengokuBanners)
        Banner.Reset();
    if (!bAllRich || bTrainingInfantry)
        for (FInstanceBatch& Batch : Session->ProxyBatches)
        {
            Batch.Transforms.Reset();
            Batch.PartData.Reset();
        }
    if (!bAllRich)
    {
        Session->LastPresentationCamera = PlayerPresentationCamera(GetWorld()->GetFirstPlayerController(), true,
            Session->IsScriptedPerf() ? Session->PerfCamera.Get() : OfficerCamera.Get());
        Session->LastPresentationTime = FPlatformTime::Seconds();
        Session->LastDetailPreset = RegimentDetailPreset();
        const double DetailScale = RegimentDetailScale(Session->LastDetailPreset);
        Session->LodCandidates.Reset();
        Session->VisibleUnits.Init(false, int32(Simulation.units.size()));
        const auto& Camera = Session->LastPresentationCamera;
        const battle::UnitId CameraUnit = Session->IsScriptedPerf() ? Session->PerfOfficer : Simulation.controlled;
        const auto* Officer = battle::FindUnit(Simulation, CameraUnit);
        const bool bOfficerView = Officer && Officer->alive && !IsOfficerTacticalOverview() &&
            (Session->IsScriptedPerf() ? Session->PerfCamera.IsValid() : OfficerCamera.IsValid());
        const FVector DetailOrigin = bOfficerView ? Session->WorldLocation(Officer->pose.position, Origin) : Camera.Location;
        const int32 FigureCount = int32(Simulation.units.size());
        for (int32 Index = 0; Index < int32(Simulation.units.size()); ++Index)
        {
            const auto& Unit = Simulation.units[Index];
            if (!Unit.alive)
                continue;
            const bool bControlled = CameraUnit == Unit.id;
            const FVector Ground = Session->WorldLocation(Unit.pose.position, Origin);
            if (bCacheLocations)
                Session->PresentationLocations[Index] = Ground;
            if (Unit.id == HiddenOfficer)
                continue;
            const FVector VisualGround = Ground + FVector(0., 0., Session->AirClearanceCm(Unit));
            if (const auto* Platform = Session->PlatformModel(Unit); Platform && Platform->Mesh)
            {
                const auto Bounds = Platform->Mesh->GetBounds();
                const FQuat Facing(FVector::UpVector, Unit.pose.yaw);
                const double RecoilPadding = Unit.platform == battle::BattlePlatform::FieldGun
                    ? (Unit.field_gun_class == battle::FieldGunClass::Light ? 330.0 : RegimentFieldGun::MaxRecoilCm) : 0.0;
                const double CrewPadding = Session->FantasyCrew(Unit, battle::UnitTeam(Simulation, Unit)) ? 115.0 : 0.0;
                Session->VisibleUnits[Index] = bControlled || Camera.Sees(
                    VisualGround + Facing.RotateVector(Bounds.Origin), Bounds.SphereRadius + RecoilPadding + CrewPadding);
                continue;
            }
            const auto Command = Session->CommandFigure(Unit.id);
            const bool bTall = Unit.troop == battle::UnitTroop::Mounted || Command == ECommandFigure::Standard;
            const FVector Center = VisualGround + FVector(0, 0, bTall ? 150.0 : 105.0);
            const auto* Previous = Session->Units.Find(Unit.id.value);
            const bool bAlreadyRich = Previous && Previous->Figure.IsValid();
            const float Radius = Unit.time_skiff ? 440.f : (bAlreadyRich ? 300.f : 225.f) + (bTall ? 30.f : 0.f);
            if (!bControlled && !Camera.Sees(Center, Radius))
                continue;

            Session->VisibleUnits[Index] = true;
            const double DistanceSquared = bOfficerView ? FVector::DistSquaredXY(Center, DetailOrigin)
                : FVector::DistSquared(Center, DetailOrigin);
            const bool bCloseEscort = bOfficerView && DistanceSquared < FMath::Square(2200.0) &&
                Session->OfficerMotion.Contains(Unit.id.value);
            const auto Priority = bControlled ? ERegimentLodPriority::Controlled : bCloseEscort || Unit.time_skiff
                ? ERegimentLodPriority::Escort : FigurePriority(Command);
            const double NearDistance = RegimentRichFigureDistance(FigureCount, Priority) * DetailScale;
            const double Limit = bAlreadyRich ? NearDistance * 1.19 : NearDistance;
            if (Priority >= ERegimentLodPriority::Escort || DistanceSquared <= FMath::Square(Limit))
                Session->LodCandidates.Add({Unit.id.value, DistanceSquared, bAlreadyRich, Priority});
        }
        SelectRegimentRichFigures(Session->LodCandidates, RichFigureLimit, RichPromotionsPerFrame, Session->RichUnitIds);
        Session->bRichPromotionPending = false;
        for (int32 Index = 0; Index < FMath::Min(RichFigureLimit, Session->LodCandidates.Num()); ++Index)
            if (!Session->RichUnitIds.Contains(Session->LodCandidates[Index].Id))
            {
                Session->bRichPromotionPending = true;
                break;
            }
    }
    MeasurePhase(Profile.VisibilityMs);
    int32 BlueAlive = 0;
    int32 OrangeAlive = 0;
    int32 Rich = 0;
    int32 Proxy = 0;
    int32 Culled = 0;
    const auto ProxyTeamColor = [&](int32 Side, const FLinearColor& Default)
    {
        const auto* Faction = Session->Factions[Side];
        return Faction && (Session->bAncient || Faction->Visual != ERegimentEraVisual::Classic) ? Faction->Heraldry : Default;
    };
    const FLinearColor ProxyColors[2] = {
        ProxyTeamColor(0, FLinearColor(.045f, .24f, .78f)), ProxyTeamColor(1, FLinearColor(.76f, .20f, .045f))
    };
    UMaterialInterface* const BannerMaterials[2] = {
        FactionMaterials[0] ? FactionMaterials[0].Get() : BlueFigureMaterial.Get(),
        FactionMaterials[1] ? FactionMaterials[1].Get() : OrangeFigureMaterial.Get()
    };
    const FVector StandardCameraLocation = bAllRich
        ? PlayerPresentationCamera(GetWorld()->GetFirstPlayerController(), false).Location
        : Session->LastPresentationCamera.Location;
    UMaterialInterface* WoodProp = Session->FigureWood.Get();
    if (!WoodProp)
        WoodProp = TimberMaterial;
    UMaterialInterface* SteelProp = Session->FigureSteel.Get();
    if (!SteelProp)
        SteelProp = WeaponMaterial;

    const bool bHasTestudo = std::ranges::any_of(Simulation.regiments, [](const auto& Regiment)
    {
        return Regiment.formation.shape == battle::FormationShape::Testudo;
    });
    for (int32 Index = 0; Index < int32(Simulation.units.size()); ++Index)
    {
        const auto& Unit = Simulation.units[Index];
        if (bTrainingInfantry && Session->MissionProgress && Session->MissionProgress->HidesRegiment(Unit.regiment))
            continue;
        const uint64 Id = Unit.id.value;
        auto* Motion = Unit.time_skiff && Unit.alive ? &Session->OfficerMotion.FindOrAdd(Id) : Session->OfficerMotion.Find(Id);
        const bool bBlue = battle::UnitTeam(Simulation, Unit) == 0;
        const bool bTrainingTarget = bTrainingInfantry && Unit.regiment == PracticeTargets;
        if (!Unit.alive)
        {
            FUnitView Removed;
            if (Session->Units.RemoveAndCopyValue(Id, Removed))
            {
                if (Removed.bOriginalStandardProps && Session->HasMovedStandard(Unit.id))
                    Removed.RemoveOriginalStandardProps();
                if (IsBuiltEntity(Mass, Removed.Entity))
                {
                    Mass.Defer().DestroyEntity(Removed.Entity);
                    bHasLifecycleCommands = true;
                }
                if (auto* Deck = Removed.Skiff.Get())
                {
                    Deck->DestroyComponent();
                    Removed.Skiff.Reset();
                }
                const bool bDragon = Unit.dragon_body_wound_limit && Session->FantasyCreature(Unit);
                if (!bDragon && !Session->FallenArchive.IsEnabled() && Removed.Death && Removed.Figure.IsValid() &&
                    (bAllRich || Session->Fallen.Num() < RichFallenLimit))
                {
                    const auto& Rig = Session->Rigs[Session->FigureRole(Unit)];
                    const FQuat Upright(FVector::UpVector,
                        FMath::DegreesToRadians(Removed.Facing) - Rig->GetMeshForwardYaw());
                    const FQuat MountRotation(FVector::UpVector, FMath::DegreesToRadians(Removed.Facing));
                    PresentAttachedOutfit(*this, Removed, Removed.OutfitPose, FactionMaterials[bBlue ? 0 : 1],
                        FigurePartMaterial.Get());
                    Session->Fallen.Add(Id, FFallenFigure{ Removed, *Removed.Death, Removed.MeshScale, Upright, MountRotation });
                }
                else
                {
                    if (!bDragon && !bTrainingTarget && Removed.Death &&
                        (!Session->FallenArchive.IsEnabled() || Unit.platform != battle::BattlePlatform::None ||
                            Session->FantasyCreature(Unit)))
                        Session->AddFallenProxy(*this, TimberMaterial ? TimberMaterial->GetMaterial() : nullptr,
                            bBlue ? 0 : 1, Index, Removed, Origin);
                    Removed.DestroyFigure();
                }
                Session->Attacks.Remove(Id);
            }
            continue;
        }

        if (Unit.alive)
            ++(bBlue ? BlueAlive : OrangeAlive);
        FUnitView& View = Session->Units.FindOrAdd(Id);
        View.PresentationRoot = INDEX_NONE;
        View.bLastDaggerDrawn = Unit.dagger_drawn;
        const auto& Position = Unit.pose.position;
        FVector Location = bCacheLocations ? Session->PresentationLocations[Index] : Session->WorldLocation(Position, Origin);
        FQuat Rotation(FVector::UpVector, Unit.pose.yaw);
        FTransform Transform(Rotation, Location);
        const double Clearance = Session->AirClearanceCm(Unit);
        if (IsBuiltEntity(Mass, View.Entity))
        {
            if (bSimulationFrame)
            {
                View.PreviousVisualPose = bMassOriginChanged ? Unit.pose : View.LastMassPose;
                View.PreviousVisualFacing = View.Facing;
                View.PreviousAirClearance = bMassOriginChanged ? Clearance : View.AirClearance;
                View.bIdleWalking = View.LastMassPose.position != Unit.pose.position;
                if (bMassOriginChanged || View.LastMassPose != Unit.pose)
                {
                    Mass.GetFragmentDataChecked<FTransformFragment>(View.Entity).GetMutableTransform() = Transform;
                    View.LastMassPose = Unit.pose;
                    Profile.MassUpdates += bMeasureFrame;
                }
                else
                    Profile.MassUnchanged += bMeasureFrame;
            }
        }
        else
        {
            View.Entity = Mass.ReserveEntity();
            View.PreviousVisualPose = Unit.pose;
            View.PreviousAirClearance = Clearance;
            View.Facing = View.PreviousVisualFacing = FMath::RadiansToDegrees(double(Unit.pose.yaw));
            View.LastMassPose = Unit.pose;
            View.Appearance = RegimentFigureAppearance(Id);
            const auto AppearanceStyle = Session->HistoricalFigures[Index];
            if (RegimentOrcSkinFigure(AppearanceStyle))
                View.Appearance.Skin = RegimentOrcSkin(Id, RegimentUsesFantasyBow(AppearanceStyle));
            else if (AppearanceStyle == ERegimentHistoricalFigure::OrcTroll)
                View.Appearance.Skin = FLinearColor::FromSRGBColor(FColor(42, 91, 55));
            else if (RegimentZombieFigure(AppearanceStyle))
                View.Appearance.Skin = RegimentZombieSkin(Id);
            View.IdlePhase = RegimentInitialStridePhase(Id);
            View.StridePhase = View.IdlePhase;
            FRegimentBattleUnitFragment Identity;
            Identity.CoreUnitId = Id;
            Identity.CoreRegimentId = Unit.regiment.value;
            FTransformFragment Pose;
            Pose.GetMutableTransform() = Transform;
            Mass.Defer().PushCommand<FMassCommandBuildEntity>(View.Entity, Identity, Pose);
            bHasLifecycleCommands = true;
        }

        View.AirClearance = Clearance;
        Location.Z += Clearance;
        const bool bControlledYaw = Simulation.controlled == Unit.id;
        const auto Creature = Session->FantasyCreature(Unit);
        const auto* FigureAttack = Session->Attacks.Find(Id);
        const bool bDragon = Creature && *Creature != ERegimentFantasyCreature::OrcSiegeLizard;
        const bool bDragonShot = bDragon && FigureAttack && FigureAttack->bProjectile &&
            DisplayTick >= FigureAttack->StartTick &&
            FDragonBreathFlight::AnimationAge((double(DisplayTick - FigureAttack->StartTick) + Session->PostBattleTicks) *
                FRegimentBattlePlayback::StepSeconds, FigureAttack->StartTick, FigureAttack->ProjectileImpactTick) <=
                RegimentDragonBreathEndSeconds;
        const bool bCreatureShot = bDragonShot || (Creature && !bDragon && FigureAttack && FigureAttack->bProjectile &&
            DisplayTick >= FigureAttack->StartTick && DisplayTick <= FigureAttack->ProjectileImpactTick);
        const double NativeFacing = FMath::RadiansToDegrees(double(Unit.pose.yaw));
        const double DesiredYaw = bCreatureShot
            ? AncientArtilleryFacing(Location, FigureAttack->Target, Unit.pose.yaw).Rotator().Yaw : NativeFacing;
        const bool bSnapYaw = bMassOriginChanged ||
            (bSimulationFrame && battle::Length(Position - View.PreviousVisualPose.position) > 5.f);
        if (bSimulationFrame || bSnapYaw)
        {
            const double TurnRate = bCreatureShot ? 320. : bControlledYaw && Creature ? 390.
                : Unit.platform != battle::BattlePlatform::None ? 150.
                : Unit.troop == battle::UnitTroop::Mounted ? 210. : 360.;
            View.Facing = bSnapYaw || (bControlledYaw && !Creature) ? DesiredYaw
                : AdvanceVisualFacing(View.PreviousVisualFacing, DesiredYaw, FrameSeconds, TurnRate);
        }
        Rotation = FQuat(FVector::UpVector, FMath::DegreesToRadians(View.Facing));
        Transform = FTransform(Rotation, Location);

        double RiseWeight = 0.;
        FQuat RiseTilt = FQuat::Identity;
        const auto* Rise = Session->MagicPulses.FindByPredicate([&](const FRegimentMagicPulse& Pulse)
            { return Pulse.RaisedUnit == Unit.id; });
        if (Rise)
        {
            const double Progress = Session->MagicPulseAge(*Rise, Session->PostBattleTicks) /
                RegimentMagicEffects::DurationTicks;
            RiseWeight = 1. - FMath::SmoothStep(.08, .95, Progress);
            RiseTilt = FQuat(Rotation.GetAxisY(), FMath::DegreesToRadians(-75. * RiseWeight));
            Location.Z += 18. * RiseWeight;
            Rotation = RiseTilt * Rotation;
            Transform = FTransform(Rotation, Location);
        }

        const float Knockdown = Session->HeroResponse.Knockdown(Unit.id, HeroTick);
        if (Knockdown > 0.f && !Rise)
        {
            // Feet pivot with the body in both LODs. Lift the prone torso slightly clear of the terrain.
            RiseTilt = FQuat(Rotation.GetAxisY(), FMath::DegreesToRadians(-86. * Knockdown));
            Location.Z += 14. * Knockdown;
            Rotation = RiseTilt * Rotation;
            Transform = FTransform(Rotation, Location);
        }
        const float Cheer = Knockdown > 0.f || Rise || bControlledYaw ? 0.f : Session->HeroResponse.Cheer(Unit, HeroTick);
        const double Wave = Cheer > 0.f ? 16. * Cheer * FMath::Sin(double(HeroTick - Session->HeroResponse.Start) * .55) : 0.;
        int32 VisualRoot = INDEX_NONE;
        const auto TrackRoot = [&](double OldYaw, double NewYaw)
        {
            if (VisualFrame.Alpha >= 1. || Rise || Knockdown > 0.f || !Unit.alive ||
                (View.PreviousVisualPose.position == Position && OldYaw == NewYaw && View.PreviousAirClearance == Clearance))
                return;
            const FVector Previous = Session->WorldLocation(View.PreviousVisualPose.position, Origin);
            // Never draw a teleport, reinforcement or time return as a sprint.
            if (FVector::DistSquared(Previous, Location - FVector(0., 0., Clearance)) > FMath::Square(MaxVisualBlendTravelCm))
                return;
            VisualRoot = VisualFrame.AddRoot(FTransform(FQuat(FVector::UpVector, OldYaw),
                Previous + FVector(0., 0., View.PreviousAirClearance)),
                FTransform(FQuat(FVector::UpVector, NewYaw), Location), Unit.id);
            View.PresentationRoot = VisualRoot;
        };
        TOptional<FRegimentCreatureMotion> BreathMotion;
        View.BreathMouth.Reset();
        View.BreathRoot = INDEX_NONE;
        if (bDragonShot)
        {
            TrackRoot(FMath::DegreesToRadians(View.PreviousVisualFacing), FMath::DegreesToRadians(View.Facing));
            BreathMotion = Session->CreatureMotionAt(Unit, *Creature, &View, FigureAttack, DisplayTick);
            View.BreathMouth = Transform.TransformPosition(RegimentCreatureLaunchAt(*Creature, *BreathMotion));
            View.BreathRoot = VisualRoot;
        }
        if (Unit.id == HiddenOfficer || battle::IsInTimeCorridor(Simulation, Unit.regiment))
        {
            if (View.Figure.IsValid())
                View.ReleaseRichFigure();
            if (Motion)
                Motion->bSampled = false;
            View.LastLocation = Location;
            ++Culled;
            continue;
        }

        const int32 Side = bBlue ? 0 : 1;
        if (bTrainingTarget && StaffBlock)
        {
            if (bAllRich || Session->VisibleUnits[Index])
                AddTrainingTarget(Session->ProxyBatches[Side], Transform);
            View.LastLocation = Location;
            ++Proxy;
            continue;
        }
        const auto* Preparing = Session->AnimatedWindup(Unit.id);
        const bool bStanding = !View.bIdleWalking && RiseWeight == 0. && !Unit.jump_started_tick &&
            Unit.parry_until <= Simulation.tick && !Unit.kneeling_fire_tick && !Preparing;
        const bool bStandingInProxy = bStanding && (!FigureAttack ||
            (Simulation.tick - FigureAttack->StartTick >= (Unit.kneeling_fire && FigureAttack->bProjectile
                ? RegimentKneelingMusketDurationSeconds / FRegimentBattlePlayback::StepSeconds : AttackPoseTicks) &&
             Simulation.tick > FigureAttack->MeleeImpactTick));
        const auto ProxyBreath = [&] { return bStandingInProxy ? RegimentIdle::BreathAt(ProxyIdleSeconds, View.IdlePhase) : 0.0; };
        const ECommandFigure CommandFigure = Session->CommandFigure(Unit.id);
        const bool bCarriesOriginalStandard = CommandFigure == ECommandFigure::Standard && !Session->HasMovedStandard(Unit.id);
        if (!bCarriesOriginalStandard && View.bOriginalStandardProps)
            View.RemoveOriginalStandardProps();
        if (auto* Platform = Session->PlatformModel(Unit); Platform && Platform->Mesh)
        {
            const TOptional<double> IdleBreath = bStandingInProxy ? TOptional<double>{ProxyBreath()} : TOptional<double>{};
            const bool bLight = Unit.field_gun_class == battle::FieldGunClass::Light;
            if (bLight)
            {
                const battle::Tick Remaining = Unit.field_gun_deploy_until > Simulation.tick
                    ? Unit.field_gun_deploy_until - Simulation.tick : 0;
                const auto* Battery = battle::FindRegiment(Simulation, Unit.regiment);
                const bool bTravelling = (Battery && Battery->battery_limbered) ||
                    Remaining >= battle::LightFieldGunDeployTicks - 1;
                View.GunCoupling = RegimentFieldGun::AdvanceCoupling(View.GunCoupling,
                    bTravelling, FrameSeconds / FRegimentBattlePlayback::StepSeconds);
            }
            if (Unit.platform == battle::BattlePlatform::FieldGun)
                Session->StageFieldGunTrain(Unit, Transform, Origin, Side, View.GunCoupling,
                    bAllRich ? nullptr : &Session->LastPresentationCamera, IdleBreath);
            View.bPlatformVisible = bAllRich || Session->VisibleUnits[Index];
            View.LastLocation = Location;
            if (View.bPlatformVisible)
            {
                if (!BreathMotion)
                    TrackRoot(FMath::DegreesToRadians(View.PreviousVisualFacing), FMath::DegreesToRadians(View.Facing));
                FTransform ModelPose = bLight ? RegimentFieldGun::CarriagePose(View.GunCoupling) * Transform : Transform;
                if (bLight && Session->LightGunCrew.Mesh)
                {
                    FTransform Crew = RegimentFieldGun::CrewPose(View.GunCoupling) * Transform;
                    auto Feet = Crew.GetLocation();
                    Feet.Z = Session->TerrainZAt(Feet, Origin);
                    Crew.SetLocation(Feet);
                    Session->LightGunCrew.Batches[Side].Transforms.Add(RegimentStandingFigurePose(Crew, IdleBreath.Get(0.0), .018));
                    Session->LightGunCrew.Batches[Side].TrackLast(VisualFrame, VisualRoot);
                    auto Axle = ModelPose.GetLocation();
                    Axle.Z += Session->TerrainZAt(Axle, Origin) - Location.Z;
                    ModelPose.SetLocation(Axle);
                }
                if (Unit.platform == battle::BattlePlatform::FieldGun)
                    if (const auto* Shot = Session->Attacks.Find(Id);
                        Shot && Shot->bProjectile && DisplayTick >= Shot->StartTick)
                    {
                        const double Recoil = RegimentFieldGun::RecoilAt(double(DisplayTick - Shot->StartTick));
                        ModelPose.AddToTranslation(-Rotation.GetForwardVector() * Recoil);
                    }
                const bool bAimModel = !Creature && !Simulation.siege_segments.empty() && IsAncientArtillery(Unit.platform);
                const bool bAncientShot = bAimModel &&
                    FigureAttack && FigureAttack->bProjectile && DisplayTick >= FigureAttack->StartTick &&
                    DisplayTick <= FigureAttack->ProjectileImpactTick;
                if (bAncientShot)
                    ModelPose.SetRotation(AncientArtilleryFacing(Location, FigureAttack->Target, Unit.pose.yaw));
                if (Creature)
                {
                    const auto CreatureMotion = BreathMotion ? *BreathMotion
                        : Session->CreatureMotionAt(Unit, *Creature, &View, FigureAttack, DisplayTick);
                    Session->FantasyCreatures.FindChecked(*Creature).AddPose(Side, *Creature, CreatureMotion, ModelPose,
                        &VisualFrame, VisualRoot);
                    ++Proxy;
                    continue;
                }
                const auto Crew = Session->FantasyCrew(Unit, Side);
                if (auto* Personnel = Crew ? Session->FantasyCrews.Find(*Crew) : nullptr)
                {
                    const FTransform Stations[] = {
                        FTransform(FRotator(0, 38, 0), FVector(-127, -79, 0)),
                        FTransform(FRotator(0, -96, 0), FVector(57, 95, 0)),
                    };
                    for (const auto& Station : Stations)
                    {
                        auto Pose = Station * ModelPose;
                        auto Feet = Pose.GetLocation();
                        if (Position.z < .1f)
                            Feet.Z = Session->TerrainZAt(Feet, Origin);
                        Pose.SetLocation(Feet);
                        Personnel->Batches[Side].Transforms.Add(RegimentStandingFigurePose(Pose, IdleBreath.Get(0.), .018));
                        Personnel->Batches[Side].TrackLast(VisualFrame, VisualRoot);
                    }
                }
                auto* IdleModel = !Creature && !bLight && IdleBreath && !bAncientShot
                    ? Session->PlatformIdle.Find(Unit.platform) : nullptr;
                if (!IdleModel || !IdleModel->AddIdle(Side, ModelPose, *IdleBreath, .018))
                {
                    if (battle::IsElephant(Unit.platform))
                        ModelPose = RegimentStandingFigurePose(ModelPose, IdleBreath.Get(0.0), .016);
                    Platform->Batches[Side].Transforms.Add(ModelPose);
                    Platform->Batches[Side].TrackLast(VisualFrame, VisualRoot);
                }
                ++Proxy;
            }
            else
                ++Culled;
            continue;
        }
        const bool bMounted = Unit.troop == battle::UnitTroop::Mounted;
        const auto* EraFaction = Session->FigureFaction(Unit, Side);
        const auto Instrument = CommandFigure == ECommandFigure::Musician
            ? Session->MusicianInstrument(Unit, Side) : ERegimentInstrument::Count;
        auto* InstrumentModel = Instrument != ERegimentInstrument::Count ? Session->Instruments.Find(Instrument) : nullptr;
        const auto StandardStyle = bCarriesOriginalStandard && EraFaction
            ? RegimentFieldStandard(Session->EraId, EraFaction->Id) : ERegimentFieldStandard::Generic;
        auto* FieldStandard = bCarriesOriginalStandard ? Session->FieldStandards.Find(StandardStyle) : nullptr;
        const bool bPatternedStandard = FieldStandard && FieldStandard->Mesh.Get();
        const auto* MountedProfile = bMounted && Unit.regiment && Unit.regiment.value <= MissionRosterCapacity
            ? Session->MountedProfiles[Unit.regiment.value - 1] : nullptr;
        const auto* MountedFirearm = CommandFigure == ECommandFigure::None ? RegimentMountedFirearm(Unit, MountedProfile) : nullptr;
        const auto* MountedAttack = MountedFirearm ? Session->Attacks.Find(Id) : nullptr;
        const battle::Tick MountedAttackAge = MountedAttack ? Simulation.tick - MountedAttack->StartTick : 0;
        const bool bMountedShot = MountedAttack && RegimentShowsMountedFirearm(MountedFirearm, MountedAttack->bProjectile, MountedAttackAge);
        const auto Visual = EraFaction ? EraFaction->Visual : ERegimentEraVisual::Classic;
        const double EraScale = RegimentEraFigureScale(Visual);
        const auto Dress = Session->HistoricalFigures[Index];
        const bool bBareHands = RegimentZombieFigure(Dress);
        const bool bBansrot = RegimentBansrotFigure(Dress);
        const bool bBansrotMarshal = Dress == ERegimentHistoricalFigure::BansrotMarshal;
        const bool bCompleteElvenOutfit = UsesCompleteElvenOutfit(Dress);
        const bool bTintSkin = bBareHands || RegimentOrcSkinFigure(Dress);
        const bool bOrcChief = Dress == ERegimentHistoricalFigure::OrcChief;
        const bool bDualAxes = Dress == ERegimentHistoricalFigure::BerserkerDualAxes;
        const double Stature = FigureStature(CommandFigure, Dress);
        const bool bPegasusFlying = bMounted && Position.z > .18f && IsPegasusFigure(Dress);
        const auto* HistoricalMount = bMounted ?
            (bPegasusFlying ? Session->FlyingMounts : Session->HistoricalMounts).Find(Dress) : nullptr;
        const bool bHistoricalMount = HistoricalMount && HistoricalMount->Mesh;
        const auto MountedTack = RegimentHistoricalRiderTack(Dress);
        const double MountScale = bHistoricalMount ? EraScale : 1.0;
        const double ProxyPelvisHeight = Dress == ERegimentHistoricalFigure::None ? 53.0 : 65.0;
        const double RiderHeight = bMounted ?
            MountedTack.Seat.Z * MountScale - ProxyPelvisHeight * EraScale * Stature : 0.0;
        const bool bAdjutant = CommandFigure == ECommandFigure::Adjutant;
        auto* CommandKit = Session->CommandKit(CommandFigure, Dress);
        auto* HistoricalDress = Session->HistoricalDress.Find(Dress);
        if (HistoricalDress && !HistoricalDress->Segments[int32(ERegimentFigureAnchor::Torso)].Mesh)
            HistoricalDress = nullptr;
        if (RegimentCrawlingZombie(Dress))
        {
            const bool bNear = bAllRich || Session->RichUnitIds.Contains(Id);
            auto* Crawler = bNear && HistoricalDress
                ? &HistoricalDress->Segments[int32(ERegimentFigureAnchor::Torso)]
                : Session->HistoricalProxies.Find(Dress);
            if ((bAllRich || Session->VisibleUnits[Index]) && Crawler && Crawler->Mesh)
            {
                const double Phase = double(DisplayTick) * .28 + View.IdlePhase;
                const double Drag = FMath::Clamp(double(battle::Length(Unit.desired_velocity)) * .5, 0., 1.);
                const FQuat Pull = FRotator(2.5 * Drag * FMath::Sin(Phase), 0.,
                    5. * Drag * FMath::Cos(Phase)).Quaternion();
                auto& Batch = Crawler->Batches[Side];
                Batch.Transforms.Add(RegimentStandingFigurePose(FTransform(Rotation * Pull, Location, FVector(EraScale * Stature)),
                    ProxyBreath(), .035));
                TrackRoot(FMath::DegreesToRadians(View.PreviousVisualFacing), FMath::DegreesToRadians(View.Facing));
                Batch.TrackLast(VisualFrame, VisualRoot);
                if (Crawler->CoatSlot != INDEX_NONE && FigurePartMaterial.IsValid())
                    Batch.AddPartData(View.Appearance.Skin, ERegimentFigureSurface::Leather);
                ++Proxy;
            }
            else
                ++Culled;
            View.LastLocation = Location;
            continue;
        }
        auto* EraHat = Session->EraHeadgear.Find(Visual);
        const bool bHistoricalHeadgear = HistoricalDress &&
            HistoricalDress->Segments[int32(ERegimentFigureAnchor::Head)].Mesh;
        auto* Headgear = bHistoricalHeadgear ? nullptr : EraHat;
        const bool bAuthoredHeadgear = bHistoricalHeadgear || (Headgear && Headgear->Mesh);
        const auto Costume = bHistoricalHeadgear ? Dress : ERegimentHistoricalFigure::None;
        const bool bCustomFace = RegimentHistoricalHasCustomFace(Costume);
        auto* CostumeFace = bAuthoredHeadgear && !bCustomFace
            ? &Session->CostumeFaces[int32(RegimentCostumeFaceStyle(Costume, Visual))] : nullptr;
        auto* Tack = bMounted ? Session->HistoricalTack.Find(Dress) : nullptr;
        const auto HandWeapon = HistoricalHandProp(Session->bAncient, Dress, Unit);
        auto* RiggedWeapon = Session->RiggedWeapons.Find(Dress);
        const bool bFantasyBow = HandWeapon == battle::RangedWeapon::Bow && RegimentUsesFantasyBow(Dress) &&
            RiggedWeapon && RiggedWeapon->Mesh;
        const bool bOrcBow = bFantasyBow &&
            (Dress == ERegimentHistoricalFigure::OrcBow || Dress == ERegimentHistoricalFigure::OrcVeteranBow);
        auto* HandProp = bFantasyBow ? RiggedWeapon : Session->LooseWeapons.Find(HandWeapon);
        const bool bHandProp = HandProp && HandProp->Mesh && CommandFigure == ECommandFigure::None;
        const bool bPilum = bHandProp && Unit.ranged_attack && HandWeapon == battle::RangedWeapon::Javelin;
        const bool bMountedArchery = bHandProp && battle::IsMountedArchery(Unit);
        const bool bHeldLoose = bHandProp && !bPilum && !bMountedArchery && HandWeapon != battle::RangedWeapon::Bow;
        const bool bPrimaryJavelin = bHeldLoose && HandWeapon == battle::RangedWeapon::Javelin;
        const bool bHasJavelinReserve = !bPrimaryJavelin || Unit.ranged_weapon != battle::RangedWeapon::Javelin ||
            battle::HasProjectileAmmunition(Simulation, Unit);
        const bool bOrcTroll = Dress == ERegimentHistoricalFigure::OrcTroll;
        const bool bTrollMotion = bOrcTroll || bBansrotMarshal;
        const bool bWardenBlade = UsesWardenBlade(CommandFigure, Dress);
        const bool bElvenSword = UsesElvenSword(Dress);
        const bool bRiggedWeapon = !bFantasyBow && (CommandFigure == ECommandFigure::None || bOrcChief || bOrcTroll ||
            bWardenBlade || UsesBansrotWeapon(CommandFigure, Dress) || RegimentFantasyMageFigure(Dress)) &&
            RiggedWeapon && RiggedWeapon->Mesh;
        const bool bSengokuYumi = bRiggedWeapon && Dress == ERegimentHistoricalFigure::SengokuArcher;
        const bool bSengokuGun = bRiggedWeapon && Dress == ERegimentHistoricalFigure::SengokuArquebusier;
        auto* Sashimono = CommandFigure == ECommandFigure::None &&
            Visual == ERegimentEraVisual::Sengoku && HistoricalDress && Unit.id.value % 6 == 0
            ? &Session->SengokuBanners[RegimentSengokuBannerVariant(Unit.id.value)] : nullptr;
        const auto AddOutfitPart = [&](FAncientMeshBatch* Part, const FTransform& Pose)
        {
            if (Part && Part->Mesh)
            {
                Part->Batches[Side].Transforms.Add(Pose);
                Part->Batches[Side].TrackLast(VisualFrame, VisualRoot);
            }
        };
        const bool bMusket = CommandFigure == ECommandFigure::None && RegimentShowsBayonetMusket(Unit, EraFaction);
        const auto ShieldStyle = Session->EquippedShield(Side, Dress, bMounted, Unit, CommandFigure);
        const bool bFallbackShield = !bMounted &&
            (Dress == ERegimentHistoricalFigure::None || Visual == ERegimentEraVisual::Sengoku);
        const bool bUsesShield = !bBareHands && !Unit.archer && !bMusket && !bMountedArchery &&
            (ShieldStyle.IsSet() || (CommandFigure == ECommandFigure::None && bFallbackShield));
        const bool bOfficerGrip = Session->bAncient && bUsesShield && ShieldStyle && WearsOfficerShield(CommandFigure, Unit);
        const bool bHandGrip = bOfficerGrip || ShieldStyle == ERegimentAncientShield::RoundMedieval;
        auto* PaintedShield = bUsesShield && ShieldStyle
            ? (bOfficerGrip ? Session->OfficerShields : Session->AncientShields).Find(*ShieldStyle) : nullptr;
        const FVector ShieldAt = bMounted ? FVector(17, -30, 106 + RiderHeight)
            : ShieldStyle == ERegimentAncientShield::ElvenLeaf ? FVector(29, -29, 100) : FVector(26, -24, 104);
        const auto* ShieldRegiment = bHasTestudo && PaintedShield && !bMounted &&
            Unit.control == battle::ControlMode::FormationControlled && !Unit.skirmisher && !Unit.skirmisher_returning
            ? battle::FindRegiment(Simulation, Unit.regiment) : nullptr;
        const bool bRoofShield = ShieldRegiment && ShieldRegiment->formation.shape == battle::FormationShape::Testudo &&
            !ShieldRegiment->panic && !ShieldRegiment->melee_engaged && Unit.slot_index >= ShieldRegiment->formation.columns;
        const FVector RoofShieldAt(10, 0, 172);
        const double BasePikeLength = Dress == ERegimentHistoricalFigure::SengokuAshigaru
            ? FMath::Clamp(Unit.weapon.range * 100.0, 245.0, 320.0)
            : Session->PikeLength(Side, bMounted, Dress, Unit);
        const double PikeLength = Session->bAncient ? RegimentAncientSpearLength(BasePikeLength, Unit.id.value)
            : BasePikeLength;
        auto SarissaRank = ERegimentSarissaRank::None;
        if (Dress == ERegimentHistoricalFigure::Sarissa && Unit.troop == battle::UnitTroop::Spearman &&
            CommandFigure == ECommandFigure::None && !bHeldLoose)
        {
            SarissaRank = ERegimentSarissaRank::Carry;
            const auto* Phalanx = battle::FindRegiment(Simulation, Unit.regiment);
            if (Phalanx && (Phalanx->melee_engaged || Phalanx->braced) && !Phalanx->panic && !Phalanx->disordered &&
                Phalanx->formation.shape == battle::FormationShape::Rectangle && Phalanx->formation.columns > 1 &&
                Unit.control == battle::ControlMode::FormationControlled && !Unit.skirmisher && !Unit.skirmisher_returning)
            {
                const uint32 Row = Unit.slot_index / Phalanx->formation.columns;
                if (Row < 3)
                    SarissaRank = ERegimentSarissaRank(Row + uint32(ERegimentSarissaRank::Front));
            }
        }
        const auto AddProxy = [&]
        {
            TrackRoot(FMath::DegreesToRadians(View.PreviousVisualFacing), FMath::DegreesToRadians(View.Facing));
            FTransform ProxyPose = Unit.time_skiff ? Transform : RegimentStandingFigurePose(Transform, ProxyBreath(), bMounted ? .012 : .017);
            double TrollWindup = 0.;
            double TrollImpact = 0.;
            if (bTrollMotion)
            {
                if (FigureAttack && FigureAttack->MeleeImpactTick > FigureAttack->StartTick && DisplayTick >= FigureAttack->StartTick)
                {
                    const double Age = double(DisplayTick - FigureAttack->StartTick);
                    const double Hit = double(FigureAttack->MeleeImpactTick - FigureAttack->StartTick);
                    TrollWindup = FMath::SmoothStep(0., .62 * Hit, Age) * (1. - FMath::SmoothStep(.70 * Hit, Hit, Age));
                    TrollImpact = FMath::SmoothStep(.70 * Hit, Hit, Age) * (1. - FMath::SmoothStep(Hit + 2., Hit + 12., Age));
                }
                const double Time = ProxyIdleSeconds * 3.8 + View.IdlePhase;
                const double WalkShift = View.bIdleWalking ? 4. * FMath::Sin(Time) : 1.3 * FMath::Sin(Time * .54);
                ProxyPose.SetRotation(Rotation * FRotator(5. * TrollWindup - 10. * TrollImpact,
                    -3. * TrollWindup + 6. * TrollImpact, WalkShift).Quaternion());
            }
            const auto Stretch = ProxyPose.GetScale3D();
            const FQuat ProxyRotation = bTrollMotion ? ProxyPose.GetRotation() : Rotation;
            const FVector ElvenRiderOffset = bMounted
                ? FVector(MountedTack.Seat.X, 0, RegimentHistoricalSeatOffset(Dress)) : FVector::ZeroVector;
            auto* HistoricalProxy = SarissaRank == ERegimentSarissaRank::None
                ? (bPegasusFlying ? Session->FlyingProxies : Session->HistoricalProxies).Find(Dress)
                : &Session->SarissaProxies[int32(SarissaRank) - 1];
            auto* MusicianProxy = InstrumentModel && Session->bAncient
                ? Session->MusicianProxies.Find({Dress, Instrument}) : nullptr;
            if (MusicianProxy && MusicianProxy->Mesh)
                HistoricalProxy = MusicianProxy;
            const bool bBakedBody = HistoricalProxy && HistoricalProxy->Mesh;
            auto* ProxyHat = !bBakedBody && EraHat && EraHat->Mesh ? EraHat : nullptr;
            const auto ProxyFaceStyle = RegimentCostumeFaceStyle(ERegimentHistoricalFigure::None, Visual);
            auto* ProxyFace = ProxyHat ? &Session->CostumeFaces[int32(ProxyFaceStyle)] : nullptr;
            const bool bShowProxyFace = ProxyFace && ProxyFace->Mesh;
            if (bBakedBody)
            {
                auto& Batch = HistoricalProxy->Batches[Side];
                Batch.Transforms.Emplace(ProxyRotation, Location, FVector(EraScale * Stature) * Stretch);
                Batch.TrackLast(VisualFrame, VisualRoot);
                if (HistoricalProxy->CoatSlot != INDEX_NONE && FigurePartMaterial.IsValid())
                    Batch.AddPartData(bTintSkin ? View.Appearance.Skin : View.Appearance.Coat.Body,
                        ERegimentFigureSurface::Leather);
            }
            const bool bShowHandProp = bHandProp && !Unit.dagger_drawn &&
                (!(bPilum || bMountedArchery) || Unit.ammunition_remaining > 0) && ShowsHeldJavelin(bHasJavelinReserve);
            const bool bEmptyJavelinHand = bPrimaryJavelin && !Unit.dagger_drawn && !bHasJavelinReserve;
            const bool bShowRiggedWeapon = bRiggedWeapon && (!Unit.dagger_drawn || bBareHands || bBansrot);
            const int32 FirstPart = Session->ProxyBatches[Side].Transforms.Num();
            AddProxyFigure(Session->ProxyBatches[Side], ProxyPose, Unit, CommandFigure,
                bBakedBody, bShowProxyFace || (ProxyHat && ProxyFaceStyle == ERegimentCostumeFace::Covered),
                bBareHands || bShowHandProp || bEmptyJavelinHand || bShowRiggedWeapon || (bWardenBlade && !Unit.dagger_drawn),
                bMusket, PikeLength, EraScale, RiderHeight, MountedTack, MountScale,
                Session->bAncient || Dress >= ERegimentHistoricalFigure::Egyptian, SarissaRank, MountedProfile,
                bMountedShot ? MountedFirearm : nullptr,
                ProxyColors[Side], View.Appearance, bCarriesOriginalStandard, bPatternedStandard, Stature);
            Session->ProxyBatches[Side].Track(VisualFrame, VisualRoot, FirstPart);
            if (bPatternedStandard)
            {
                const FVector Hoist(-10 * EraScale, 8 * EraScale, RiderHeight + 210 * EraScale);
                const double Time = double(DisplayTick) * FRegimentBattlePlayback::StepSeconds;
                const double DistanceSquared = FVector::DistSquared(StandardCameraLocation, Location);
                const FQuat Flutter = RegimentFieldStandardFlutters(StandardStyle)
                    ? RegimentStandardFlutter(Time, View.IdlePhase, DistanceSquared).Quaternion() : FQuat::Identity;
                const FQuat Across(FVector::UpVector, FMath::DegreesToRadians(90.0));
                AddOutfitPart(FieldStandard, FTransform(Rotation * Across * FRotator(0., Wave, 0.).Quaternion() * Flutter,
                    ProxyPose.TransformPosition(Hoist), FVector(EraScale) * Stretch));
            }
            if (ProxyHat || CommandKit)
            {
                const FVector ProxyFeet = ProxyPose.TransformPosition(FVector(
                    bMounted ? MountedTack.Seat.X * MountScale : 0.0, 0, RiderHeight));
                const FTransform ProxyDress(Rotation, ProxyFeet, FVector(EraScale * Stature) * Stretch);
                AddOutfitPart(ProxyHat, RegimentEraHeadgearPose(ProxyDress));
                if (bShowProxyFace)
                {
                    AddOutfitPart(ProxyFace, ProxyDress);
                    if (ProxyFace->CoatSlot != INDEX_NONE && FigurePartMaterial.IsValid())
                        ProxyFace->Batches[Side].AddPartData(View.Appearance.Skin, ERegimentFigureSurface::Leather);
                }
                AddOutfitPart(CommandKit, ProxyDress);
            }
            if (InstrumentModel && InstrumentModel->Mesh && !(MusicianProxy && MusicianProxy->Mesh))
            {
                const auto Carry = RegimentMusicians::Carry(Instrument, bMounted);
                const double Scale = EraScale * Stature;
                const FVector Feet(bMounted ? MountedTack.Seat.X * MountScale : 0.0, 0.0, RiderHeight);
                AddOutfitPart(InstrumentModel, FTransform(Rotation * Carry.GetRotation(),
                    ProxyPose.TransformPosition(Feet + Carry.GetLocation() * Scale), FVector(Scale) * Stretch));
            }
            if (PaintedShield && PaintedShield->Mesh && bHandGrip && !bRoofShield)
            {
                const double Scale = EraScale * Stature;
                const FVector Grip = FVector(19, -29, 93) + (bMounted
                    ? FVector(MountedTack.Seat.X, 0, RegimentHistoricalSeatOffset(Dress)) : FVector::ZeroVector);
                const FVector Center = Grip * Scale - RegimentShieldGrip;
                AddOutfitPart(PaintedShield, FTransform(ProxyRotation, ProxyPose.TransformPosition(Center), Stretch));
            }
            else if (PaintedShield && PaintedShield->Mesh)
                AddOutfitPart(PaintedShield, FTransform(
                    bRoofShield ? Rotation * FRotator(90, 0, 0).Quaternion() : Rotation,
                    ProxyPose.TransformPosition(bRoofShield ? RoofShieldAt : ShieldAt), Stretch));
            if (bShowHandProp)
            {
                const bool bBowProp = HandWeapon == battle::RangedWeapon::Bow;
                const bool bElvenBow = bFantasyBow && bCompleteElvenOutfit;
                const double SeatX = bMounted ? MountedTack.Seat.X * MountScale : 0.;
                const bool bSkeletonBow = bBowProp && RegimentSkeletonArcher(Dress);
                const FVector ProxyGrip = bElvenBow ? (RegimentElvenProxyGrip(true) + ElvenRiderOffset) * (EraScale * Stature) :
                    bOrcBow ? RegimentOrcProxyBowGrip * (EraScale * Stature) : FVector(
                    (bSkeletonBow ? 20. : 22.) + SeatX, bBowProp ? (bSkeletonBow ? -24. : -29.) : 29.,
                    (bSkeletonBow ? 93. : 92.) + RiderHeight);
                const FVector Grip = ProxyPose.TransformPosition(ProxyGrip);
                const double CarryPitch = HandWeapon == battle::RangedWeapon::Crossbow ? 0.0 :
                    HandWeapon == battle::RangedWeapon::Sling ? -156.0 : bBowProp ? 13.0 : -33.0;
                FQuat Pitch = FRotator(CarryPitch, 0, 0).Quaternion();
                if (bOrcBow)
                    Pitch *= FQuat(FVector::ForwardVector, FMath::DegreesToRadians(RegimentOrcBowCantDegrees));
                HandProp->Batches[Side].Transforms.Emplace(Rotation * Pitch, Grip,
                    FVector(EraScale * (bElvenBow ? Stature : bBowProp && !bFantasyBow ? RegimentAncientBowScale : 1.)) * Stretch);
                HandProp->Batches[Side].TrackLast(VisualFrame, VisualRoot);
            }
            if (bShowRiggedWeapon)
            {
                const FVector Grip = ProxyPose.TransformPosition(
                    bOrcChief ? RegimentOrcProxyAxeGrip * (EraScale * Stature) :
                    bOrcTroll ? FVector(19, 38, 82) * (EraScale * Stature) :
                    bBansrot ? RegimentBansrotProxyGrip(Dress) * (EraScale * Stature) :
                    Dress == ERegimentHistoricalFigure::ElfSorceress ? FVector(21, 28, 93) * (EraScale * Stature) :
                    bCompleteElvenOutfit ? (RegimentElvenProxyGrip(false) + ElvenRiderOffset) * (EraScale * Stature) :
                    bDualAxes ? FVector(21, 28, 93) * (EraScale * Stature) :
                    (bBareHands ? FVector(19, 29, 93) : FVector(21, bSengokuYumi ? -28 : 28, 94)) * Stature);
                const auto Pitch = Dress == ERegimentHistoricalFigure::ElfSorceress
                    ? FQuat::FindBetweenNormals(FVector::UpVector, RegimentHourglassCarryAxis())
                    : bElvenSword ? FQuat::FindBetweenNormals(FVector::UpVector, ElvenSwordCarryAxis.GetSafeNormal())
                    : Dress == ERegimentHistoricalFigure::ElfSpear ? FRotator(15, 0, 0).Quaternion()
                    : bTrollMotion ? FRotator((bBansrotMarshal ? 15. : -27.) + 59. * TrollWindup - 111. * TrollImpact,
                        0., -9. - 19. * TrollWindup + 30. * TrollImpact).Quaternion()
                    : bBansrot ? FRotator(Dress == ERegimentHistoricalFigure::BansrotSword ? -131. : -9.,
                        0., -9.).Quaternion()
                    : bDualAxes ? RegimentDualAxePose(0., false).GetRotation()
                    : FRotator(bSengokuGun ? 8.0 : bSengokuYumi ? -12.0 : -35.0, 0, 0).Quaternion();
                RiggedWeapon->Batches[Side].Transforms.Emplace(ProxyRotation * Pitch, Grip, FVector(EraScale * Stature) * Stretch);
                RiggedWeapon->Batches[Side].TrackLast(VisualFrame, VisualRoot);
                if (bOrcChief)
                {
                    FVector Offhand = RegimentOrcProxyAxeGrip;
                    Offhand.Y = -Offhand.Y;
                    const auto AxeTilt = FRotationMatrix::MakeFromZY(FVector(.45, -.12, 1.), FVector::ForwardVector).ToQuat();
                    AddOutfitPart(RiggedWeapon, FTransform(ProxyRotation * AxeTilt,
                        ProxyPose.TransformPosition(Offhand * (EraScale * Stature)), FVector(EraScale * Stature) * Stretch));
                }
            }
            if (Unit.time_skiff && Session->TimeSkiff.Mesh)
                AddOutfitPart(&Session->TimeSkiff, Transform);
            AddOutfitPart(Sashimono, FTransform(Rotation,
                ProxyPose.TransformPosition(FVector(bMounted ? MountedTack.Seat.X * MountScale : 0.0, 0, RiderHeight)),
                FVector(EraScale) * Stretch));
            ++Proxy;
        };
        if (!bAllRich && !Session->RichUnitIds.Contains(Id))
        {
            if (View.Figure.IsValid())
                View.ReleaseRichFigure();
            if (Motion)
                Motion->bSampled = false;
            if (Session->VisibleUnits[Index])
                AddProxy();
            else
                ++Culled;
            continue;
        }
        const ERegimentFigureRole UnitRole = Session->FigureRole(Unit);
        const bool bDagger = !bBareHands && !bBansrot && Unit.dagger_drawn && CommandFigure != ECommandFigure::Standard &&
            CommandFigure != ECommandFigure::Musician && !bAdjutant;
        const bool bGunpowder = bMusket || (CommandFigure == ECommandFigure::None && Unit.archer &&
            battle::UsesGunpowder(Unit.ranged_weapon));
        const bool bArcane = CommandFigure == ECommandFigure::None && Unit.archer &&
            Unit.ranged_weapon == battle::RangedWeapon::Arcane;
        const double Height = EraScale * Stature * RegimentFigureReferenceHeight;
        const bool bPolearm = !bHeldLoose && CommandFigure == ECommandFigure::None && StaffCylinder && SpearPoint &&
            RegimentShowsPolearm(Unit, bMusket, MountedProfile);
        auto& Rig = Session->Rigs[UnitRole];
        const bool bNewRich = !View.Figure.IsValid();
        if (bNewRich)
        {
            auto* Asset = UnitRole == Captain ? CaptainMesh.Get()
                         : UnitRole == Archer ? ArcherMesh.Get() : SwordsmanMesh.Get();
            if (Asset)
            {
                if (!Rig)
                {
                    Rig = MakeUnique<FRegimentFigureRig>(Asset->GetRefSkeleton());
                    if (UnitRole == Archer && Rig->IsValid())
                    {
                        TArray<FTransform> ReleasePose;
                        Session->ReleasedBowGrip = Rig->Evaluate({ 0.f, 0.f, 0.1f, true }, ReleasePose).GetLocation();
                        FRegimentFigureMotion ThrowPose;
                        ThrowPose.bLooseRelease = true;
                        ThrowPose.LooseWeapon = ERegimentLooseThrow::Javelin;
                        Session->ReleasedJavelinGrip = Rig->Evaluate(ThrowPose, ReleasePose).GetLocation();
                        ThrowPose.LooseWeapon = ERegimentLooseThrow::Sling;
                        Session->ReleasedSlingGrip = Rig->Evaluate(ThrowPose, ReleasePose).GetLocation();
                    }
                }
                const bool bHasValidOutfit = HistoricalDress && Rig->IsValid();
                const bool bElvenPoseDriver = bCompleteElvenOutfit && bHasValidOutfit;
                const auto Bounds = bElvenPoseDriver && SwordsmanMesh ? SwordsmanMesh->GetBounds() : Asset->GetBounds();
                // Match the authored elf skeleton across stock meshes with different hat bounds.
                const double ReferenceHeight = bElvenPoseDriver ? 155.0 : FMath::Max(1.0, 2.0 * Bounds.BoxExtent.Z);
                View.MeshScale = FMath::Clamp(Height / ReferenceHeight, 0.01, 100.0);
                View.FeetOffset = (Bounds.BoxExtent.Z - Bounds.Origin.Z) * View.MeshScale;
                View.LastLocation = Location;
                auto* Figure = NewFigureComponent<UPoseableMeshComponent>(*this, *GetRootComponent());
                Figure->SetSkinnedAssetAndUpdate(Asset);
                auto* Material = AncientFigureMaterials[Side].Get();
                if (!Material)
                    Material = bBlue ? BlueFigureMaterial.Get() : OrangeFigureMaterial.Get();
                if (Material)
                    Figure->SetMaterial(0, Material);
                const auto& Skin = View.Appearance.Skin;
                Figure->SetDefaultCustomPrimitiveDataVector4f(0, FVector4f(Skin.R, Skin.G, Skin.B, 1.f));
                Figure->SetDefaultCustomPrimitiveDataVector4f(4,
                    FVector4f(View.Appearance.ClothShade, View.Appearance.LeatherShade, 0.f, 0.f));
                ConfigureStockFigureRender(*Figure, Dress, bHasValidOutfit);
                Figure->RegisterComponent();
                Figure->SetComponentTickEnabled(false);
                View.Figure = Figure;
                if (Unit.time_skiff && Session->TimeSkiff.Mesh)
                {
                    auto* Deck = NewFigureComponent<UStaticMeshComponent>(*this, *Figure);
                    Deck->SetStaticMesh(Session->TimeSkiff.Mesh.Get());
                    if (Session->TimeSkiff.PaintSlot != INDEX_NONE && FactionMaterials[Side])
                        Deck->SetMaterial(Session->TimeSkiff.PaintSlot, FactionMaterials[Side].Get());
                    Deck->SetRelativeTransform(FTransform(FQuat(FVector::UpVector, Rig->GetMeshForwardYaw()),
                        FVector(0., 0., -View.FeetOffset / View.MeshScale), FVector(1. / View.MeshScale)));
                    Deck->RegisterComponent();
                    Deck->SetComponentTickEnabled(false);
                    View.Skiff = Deck;
                }
                if (bHistoricalMount)
                {
                    View.Mount = NewHistoricalMount(*this, *GetRootComponent(), *HistoricalMount,
                        FactionMaterials[Side].Get(), FigurePartMaterial.Get(), View.Appearance.Coat);
                    View.FeetOffset += RiderHeight;
                }
                else if (bMounted && StaffBlock)
                {
                    View.Mount = NewMount(*this, *GetRootComponent(), *StaffBlock, FigurePartMaterial.Get(),
                        TimberMaterial, View.Appearance.Coat);
                    View.FeetOffset += RiderHeight;
                }
                if (Rig->IsValid())
                {
                    const int32 Team = bBlue ? 0 : 1;
                    auto* Heraldry = FactionMaterials[Team].Get();
                    auto* BannerMaterial = BannerMaterials[Team];
                    if (const auto* Faction = Session->FigureFaction(Unit, Team); Faction && bUsesShield)
                    {
                        const FVector Forward = Rig->GetMeshForward();
                        const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
                        const FVector ShieldPosition = (Forward * ShieldAt.X + Right * ShieldAt.Y +
                            FVector::UpVector * (ShieldAt.Z - View.FeetOffset)) / View.MeshScale;
                        auto* Mesh = StaffBlock.Get();
                        FQuat Orientation = FRotationMatrix::MakeFromXZ(Forward, FVector::UpVector).ToQuat();
                        FVector Scale(.09, .47, .64);
                        if (Faction->Shield == ERegimentEraShield::Round)
                        {
                            Mesh = StaffCylinder.Get();
                            Orientation = FRotationMatrix::MakeFromZX(Forward, FVector::UpVector).ToQuat();
                            Scale = FVector(.56, .56, .09);
                        }
                        else if (Faction->Shield == ERegimentEraShield::Kite)
                        {
                            Mesh = SpearPoint.Get();
                            Orientation = FRotationMatrix::MakeFromZX(-FVector::UpVector, Forward).ToQuat();
                            Scale = FVector(.085, .57, .8);
                        }
                        if (PaintedShield && PaintedShield->Mesh)
                        {
                            auto* Shield = NewFigureProp(*this, *Figure, *PaintedShield->Mesh, nullptr);
                            auto* Paint = Session->ShieldPaint[Team] ? Session->ShieldPaint[Team].Get() : Heraldry;
                            if (PaintedShield->PaintSlot != INDEX_NONE && Paint)
                                Shield->SetMaterial(PaintedShield->PaintSlot, Paint);
                            Shield->SetCastShadow(false);
                            Shield->SetRelativeTransform(FTransform(
                                FRotationMatrix::MakeFromXZ(Forward, FVector::UpVector).ToQuat(),
                                ShieldPosition, FVector(1.0 / View.MeshScale)));
                            View.Shield = Shield;
                        }
                        else if (Mesh)
                        {
                            auto* Shield = NewFigureProp(*this, *Figure, *Mesh, BannerMaterial);
                            Shield->SetCastShadow(false);
                            Shield->SetRelativeTransform(FTransform(Orientation, ShieldPosition, Scale / View.MeshScale));
                            View.Shield = Shield;
                        }
                    }
                    if (auto* Shield = View.Shield.Get())
                        View.ShieldRestPose = Shield->GetRelativeTransform();
                    if (bRiggedWeapon)
                    {
                        View.Weapon = NewFigureProp(*this, *Figure, *RiggedWeapon->Mesh, nullptr);
                        View.Weapon->SetVisibility(!bDagger);
                        if (bOrcChief || bDualAxes)
                        {
                            View.OffhandAxe = NewFigureProp(*this, *Figure, *RiggedWeapon->Mesh, nullptr);
                            View.OffhandAxe->SetVisibility(!bDagger);
                        }
                    }
                    else if (bGunpowder && StaffBlock)
                    {
                        if (bMusket)
                            View.Weapon = NewBayonetMusket(*this, *Figure, *StaffBlock, FigurePartMaterial.Get(), WoodProp);
                        else
                            View.Weapon = NewFigureProp(*this, *Figure, *StaffBlock, SteelProp);
                        View.Weapon->SetVisibility(!bDagger);
                        if (bMusket && SpearPoint)
                            View.Insignia = NewFigureProp(*this, *Figure, *SpearPoint, SteelProp);
                    }
                    else if (bArcane && StaffCylinder && ProjectileSphere)
                    {
                        View.Weapon = NewFigureProp(*this, *Figure, *StaffCylinder, WoodProp);
                        View.Insignia = NewFigureProp(*this, *Figure, *ProjectileSphere, Heraldry);
                        View.Weapon->SetVisibility(!bDagger);
                        View.Insignia->SetVisibility(!bDagger);
                    }
                    else if (bHeldLoose)
                    {
                        View.Weapon = NewFigureProp(*this, *Figure, *HandProp->Mesh, nullptr);
                        View.Weapon->SetVisibility(!bDagger && ShowsHeldJavelin(bHasJavelinReserve));
                    }
                    else if (bFantasyBow && !bMounted)
                    {
                        View.Weapon = NewFigureProp(*this, *Figure, *HandProp->Mesh, nullptr);
                        View.Weapon->SetVisibility(!bDagger);
                    }
                    else if (CommandFigure == ECommandFigure::None && Unit.archer && ArcherWeapon)
                    {
                        auto* Bow = NewFigureComponent<USkeletalMeshComponent>(*this, *Figure);
                        Bow->SetSkeletalMeshAsset(ArcherWeapon);
                        if (WeaponMaterial)
                            Bow->SetMaterial(0, WeaponMaterial);
                        Bow->RegisterComponent();
                        Bow->SetComponentTickEnabled(false);
                        View.Weapon = Bow;
                        Bow->SetVisibility(!bDagger);
                    }
                    else if (bCarriesOriginalStandard && StaffCylinder && (bPatternedStandard || StaffBlock))
                    {
                        View.bOriginalStandardProps = true;
                        View.Weapon = NewFigureProp(*this, *Figure, *StaffCylinder, WoodProp);
                        if (bPatternedStandard)
                        {
                            View.Insignia = NewFigureProp(*this, *Figure, *FieldStandard->Mesh, nullptr);
                            if (FieldStandard->PaintSlot != INDEX_NONE && BannerMaterial)
                                View.Insignia->SetMaterial(FieldStandard->PaintSlot, BannerMaterial);
                        }
                        else
                            View.Insignia = NewFigureProp(*this, *Figure, *StaffBlock, BannerMaterial);
                    }
                    else if (CommandFigure == ECommandFigure::Musician)
                    {
                        if (InstrumentModel && InstrumentModel->Mesh)
                        {
                            auto* Prop = NewFigureProp(*this, *Figure, *InstrumentModel->Mesh, nullptr);
                            if (InstrumentModel->PaintSlot != INDEX_NONE && BannerMaterial)
                                Prop->SetMaterial(InstrumentModel->PaintSlot, BannerMaterial);
                            View.Weapon = Prop;
                        }
                    }
                    else if (bPolearm)
                    {
                        View.Weapon = NewFigureProp(*this, *Figure, *StaffCylinder, WoodProp);
                        View.Insignia = NewFigureProp(*this, *Figure, *SpearPoint, SteelProp);
                    }
                    else if (!bAdjutant && !bBareHands && !bWardenBlade)
                    {
                        if (auto* Sword = UnitRole == Captain ? CaptainWeapon.Get()
                                         : UnitRole == Swordsman ? SwordsmanWeapon.Get() : nullptr)
                            View.Weapon = NewFigureProp(*this, *Figure, *Sword, WeaponMaterial);
                    }
                    if ((bPilum || bMountedArchery) && !bPolearm)
                        View.Insignia = NewFigureProp(*this, *Figure, *HandProp->Mesh, nullptr);
                }
            }
        }

        if (View.Figure.IsValid())
            ++Rich;
        else if (!bAllRich)
        {
            AddProxy();
            continue;
        }
        const double HeroPlaying = Session->bAncient && InstrumentModel && Session->HeroResponse.Musician == Unit.id &&
            Session->HeroResponse.IsLocal(Unit) ? Session->HeroResponse.MusicianPlayingWeight(HeroTick) : 0.;
        const bool bHeroPose = Cheer > 0.f || Knockdown > 0.f || HeroPlaying > 0.;
        const bool bRefreshHero = View.bHeroPose || bHeroPose;
        View.bHeroPose = bHeroPose;
        if (auto* Figure = View.Figure.Get(); Figure &&
            (bSimulationFrame || Rise || bRefreshHero || bNewRich || (Motion && !Motion->bSampled)))
        {
            if (auto* Shield = View.Shield.Get(); PaintedShield && Shield && bRoofShield != View.bRoofShield)
            {
                const FVector Forward = Rig->GetMeshForward();
                const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
                const auto& Local = bRoofShield ? RoofShieldAt : ShieldAt;
                const FVector ShieldLocation = (Forward * Local.X + Right * Local.Y +
                    FVector::UpVector * (Local.Z - View.FeetOffset)) / View.MeshScale;
                const FQuat ShieldRotation = FRotationMatrix::MakeFromXZ(Forward, FVector::UpVector).ToQuat();
                Shield->SetRelativeTransform(FTransform(
                    bRoofShield ? ShieldRotation * FRotator(90, 0, 0).Quaternion() : ShieldRotation,
                    ShieldLocation, FVector(1.0 / View.MeshScale)));
                View.ShieldRestPose = Shield->GetRelativeTransform();
                View.bRoofShield = bRoofShield;
            }
            const auto* Attack = FigureAttack;
            const bool bLightInfantry = Unit.archer && Unit.regiment && Unit.regiment.value <= MissionRosterCapacity &&
                Session->bKneelingFireProfiles[Unit.regiment.value - 1];
            const bool bKneelingCarry = bMusket && !bMounted && !bDagger &&
                Unit.ranged_weapon == battle::RangedWeapon::Musket && Session->EraId == TEXT("napoleonic") &&
                (bLightInfantry || Unit.skirmisher || Unit.skirmisher_returning);
            const bool bKneelingShot = bKneelingCarry && Attack && Attack->bProjectile;
            constexpr double KneelingShotTicks = RegimentKneelingMusketDurationSeconds / FRegimentBattlePlayback::StepSeconds;
            const bool bClub = bTrollMotion || Dress == ERegimentHistoricalFigure::BansrotFlail;
            const bool bPersonalStrike = Attack && battle::IsPersonalStrike(Attack->PersonalResult);
            const bool bTimedMelee = (bPersonalStrike || bPolearm || bClub || bOrcChief || (bDualAxes && !bDagger)) &&
                Attack && Attack->MeleeImpactTick != 0;
            const bool bTelegraphTiming = Attack && Attack->TargetId == Simulation.controlled && Attack->MeleeImpactTick != 0;
            const double WindupTicks = bTimedMelee || bTelegraphTiming
                ? double(Attack->MeleeImpactTick - Attack->StartTick) : 0.0;
            const double MeleeScale = Simulation.paced_playback && Attack && !Attack->bProjectile ? .65 : 1.;
            const double RecoverTicks = MeleeScale * (bDualAxes && !bDagger ? DualAxeRecoveryTicks :
                bPersonalStrike ? (Attack->PersonalResult == battle::PersonalCombatResult::HeavyStrike ? 7.0 : 4.0)
                : bClub ? 12.0 : bOrcChief ? 5.0 : bTimedMelee ? 7.0 : 5.0);
            const double AttackDuration = WindupTicks > 0.0
                ? WindupTicks + RecoverTicks : bKneelingShot ? KneelingShotTicks : AttackPoseTicks * MeleeScale;
            const bool bRecentAttack = Attack && Simulation.tick - Attack->StartTick < AttackDuration;
            const bool bRangedSidearm = (bPilum || bMountedArchery) && !bPolearm;
            const bool bShowSidearm = bRangedSidearm &&
                (bRecentAttack ? Attack->bProjectile : Unit.ammunition_remaining > 0);
            const bool bShowPilum = bShowSidearm && bPilum;
            const bool bShowMountedBow = bShowSidearm && bMountedArchery;
            bool bWeaponChanged = bDagger != View.bDagger;
            if (auto* Sidearm = bRangedSidearm ? View.Insignia.Get() : nullptr;
                Sidearm && Sidearm->IsVisible() != bShowSidearm)
            {
                Sidearm->SetVisibility(bShowSidearm);
                bWeaponChanged = true;
            }
            if (auto* Sword = bRangedSidearm ? View.Weapon.Get() : nullptr; Sword && Sword->IsVisible() == bShowSidearm)
                Sword->SetVisibility(!bShowSidearm);
            if (bDagger && !View.Dagger.IsValid() && SwordsmanWeapon)
                View.Dagger = NewFigureProp(*this, *Figure, *SwordsmanWeapon, WeaponMaterial);
            if (bWeaponChanged)
            {
                if (auto* Bow = bRangedSidearm ? nullptr : View.Weapon.Get())
                    Bow->SetVisibility(!bDagger);
                if (auto* Axe = View.OffhandAxe.Get())
                    Axe->SetVisibility(!bDagger);
                if ((bArcane || bMusket) && View.Insignia.IsValid())
                    View.Insignia->SetVisibility(!bDagger);
                if (auto* Dagger = View.Dagger.Get())
                    Dagger->SetVisibility(bDagger);
                View.bDagger = bDagger;
            }
            if (bMountedShot && StaffBlock && !View.MountedGun.IsValid())
                View.MountedGun = NewMountedFirearm(*this, *Figure, *StaffBlock, FigurePartMaterial.Get(), WoodProp, MountedFirearm->Kind);
            auto* MountedGun = View.MountedGun.Get();
            const bool bShowMountedGun = bMountedShot && MountedGun;
            if (MountedGun)
            {
                if (MountedGun->IsVisible() != bShowMountedGun)
                {
                    MountedGun->SetVisibility(bShowMountedGun);
                    bWeaponChanged = true;
                }
                if (auto* Blade = View.Weapon.Get(); Blade && Blade->IsVisible() == bShowMountedGun)
                    Blade->SetVisibility(!bShowMountedGun);
            }
            const double Distance = FVector::Dist2D(Location, View.LastLocation);
            View.LastLocation = Location;
            const bool bControlled = Simulation.controlled == Unit.id;
            const bool bAirborne = !Unit.time_skiff && Unit.jump_started_tick != 0;
            const bool bParrying = Simulation.tick < Unit.parry_until;
            const bool bKneelingPreparing = bKneelingCarry && Unit.kneeling_fire_tick &&
                Simulation.tick <= Unit.kneeling_fire_tick && !bAirborne && !bParrying;
            const double FullGaitSpeed = bControlled || bMounted ? FMath::Max(170.0, Unit.speed * 90.0) : 170.0;
            const float Gait = FrameSeconds > 0.0 && !bAirborne && !Unit.time_skiff
                ? FMath::Clamp(float(Distance / FrameSeconds / FullGaitSpeed), 0.f, 1.f) : 0.f;
            const double StrideLength = bClub ? 130.0 * EraScale * Stature : 130.0;
            View.StridePhase = FMath::Fmod(View.StridePhase + float(Distance * (2.0 * PI / StrideLength)), 2.0f * UE_PI);

            float AttackPhase = 0.f;
            float Windup = 0.f;
            float KneelingMusket = 0.f;
            float KneelingMusketAim = 0.f;
            float MusketRecoil = 0.f;
            float MountedFirearmAim = 0.f;
            ERegimentStrikeWeapon StrikeWeapon = ERegimentStrikeWeapon::None;
            ERegimentStrikeVariant StrikeVariant = ERegimentStrikeVariant::First;
            const auto LooseWeapon = bHeldLoose && !bDagger && !bMounted ? LooseThrowFor(HandWeapon)
                : ERegimentLooseThrow::None;
            bool bLooseRelease = false;
            const bool bFormedSarissa = SarissaRank == ERegimentSarissaRank::Front ||
                SarissaRank == ERegimentSarissaRank::Second || SarissaRank == ERegimentSarissaRank::Third;
            double DesiredFacing = FMath::RadiansToDegrees(double(bFormedSarissa ? Unit.slot.yaw : Unit.pose.yaw));
            const bool bBow = (Unit.archer && !bDagger) || bShowMountedBow;
            const bool bGunStrike = !bDagger && (bGunpowder || bSengokuGun);
            const auto MeleeWeapon = [&]
            {
                using W = ERegimentStrikeWeapon;
                if (bDagger)
                    return W::Dagger;
                if (bClub)
                    return W::Club;
                if (bGunStrike)
                    return W::Bayonet;
                if (bPolearm)
                    return !bMounted && BasePikeLength >= 300.0 ? W::Pike : W::Spear;
                if (bHeldLoose && HandWeapon == battle::RangedWeapon::Javelin)
                    return W::Spear;
                return W::Blade;
            };
            const auto* Regiment = battle::FindRegiment(Simulation, Unit.regiment);
            if (bKneelingPreparing && !(Regiment && Regiment->panic) &&
                Simulation.outcome == battle::BattleOutcome::Running)
            {
                // Simulation.tick advances after processing; the scheduled tick has yet to fire.
                const double TimeToShot = (double(Unit.kneeling_fire_tick - Simulation.tick) + 1.) *
                    FRegimentBattlePlayback::StepSeconds;
                const auto Pose = RegimentKneelingMusketPose(-TimeToShot, Gait);
                KneelingMusket = Pose.Kneel;
                KneelingMusketAim = Pose.Aim;
            }
            else if (bRecentAttack && !(Regiment && Regiment->panic) &&
                (Attack->bProjectile ? (bBow || bShowPilum || bKneelingShot) : (!bBow || bGunStrike)) &&
                Simulation.outcome == battle::BattleOutcome::Running)
            {
                const double Age = double(Simulation.tick - Attack->StartTick) +
                    (Attack->bProjectile ? 0. : Session->VisualAlpha());
                bLooseRelease = Attack->bProjectile && LooseWeapon != ERegimentLooseThrow::None;
                if (!Attack->bProjectile)
                {
                    StrikeWeapon = MeleeWeapon();
                    StrikeVariant = Attack->StrikeVariant;
                }
                if (bKneelingShot && !bAirborne && !bParrying)
                {
                    const auto Pose = RegimentKneelingMusketPose(Age * FRegimentBattlePlayback::StepSeconds, Gait);
                    KneelingMusket = Pose.Kneel;
                    KneelingMusketAim = Pose.Aim;
                    MusketRecoil = Pose.Recoil;
                }
                else if (bDualAxes && !bDagger)
                    AttackPhase = DualAxeAttackPhase(Attack, double(Simulation.tick));
                else if (Age < WindupTicks && bTimedMelee)
                    AttackPhase = float(.5 * Age / WindupTicks);
                else if (Age < WindupTicks)
                    Windup = float(FMath::SmoothStep(0.0, WindupTicks * .76, Age));
                else
                    AttackPhase = WindupTicks > 0.0
                        ? .5f + float(.5 * (Age - WindupTicks) / RecoverTicks) : float(Age / AttackDuration);
                const auto* Target = battle::FindUnit(Simulation, Attack->TargetId);
                const FVector AimPosition = Target ? Session->WorldLocation(Target->pose.position, Origin)
                                                   : Attack->Target;
                const FVector Aim = (AimPosition - Location).GetSafeNormal2D();
                if (!bMounted && !bFormedSarissa && (!bKneelingShot || KneelingMusketAim > 0.f) && !Aim.IsNearlyZero())
                    DesiredFacing = FMath::RadiansToDegrees(FMath::Atan2(Aim.Y, Aim.X));
            }
            if (bShowMountedGun)
            {
                const double Age = double(MountedAttackAge);
                MountedFirearmAim = float(1.0 - .52 * FMath::SmoothStep(3.0, double(RegimentMountedFirearmPoseTicks), Age));
                MusketRecoil = float(1.0 - FMath::SmoothStep(1.0, 4.0, Age));
            }
            if (bControlled && !bShowMountedGun && AttackPhase == 0.f && Windup == 0.f && KneelingMusketAim == 0.f && Session->OfficerSwing)
            {
                const auto& Swing = *Session->OfficerSwing;
                const double Age = Swing.Age(Simulation.tick, 1.0);
                const double Duration = Swing.Windup() + .24;
                if (Age > 0.0 && Age < Duration)
                {
                    StrikeWeapon = MeleeWeapon();
                    StrikeVariant = Swing.Variant;
                    AttackPhase = float(Age / Duration);
                    DesiredFacing = OfficerCameraYaw;
                }
            }
            if (bParrying)
                DesiredFacing = FMath::RadiansToDegrees(double(Unit.parry_yaw));
            const bool bRingMage = RegimentFantasyMageFigure(Dress) && Regiment &&
                battle::IsIntactMagicCircleRegiment(Simulation, *Regiment);
            if (bRingMage || bControlled || bSnapYaw)
                View.Facing = bRingMage ? NativeFacing : DesiredFacing;
            else if (bSimulationFrame)
            {
                const double TurnRate = AttackPhase > 0.f || Windup > 0.f || bParrying ? 540. : bMounted ? 210. : 360.;
                View.Facing = AdvanceVisualFacing(View.PreviousVisualFacing, DesiredFacing, FrameSeconds, TurnRate);
            }
            const double Recoil = View.HitWeight(Simulation.tick);
            const double HitWeight = Simulation.outcome == battle::BattleOutcome::Running && Knockdown == 0.f ? Recoil : 0.;
            const FVector GuardRecoil = bControlled ? FRotator(0., View.Facing, 0.).UnrotateVector(
                Session->ParryContact.Deflection(Unit.id, FPlatformTime::Seconds())) : FVector::ZeroVector;
            FVector StaggerRecoil = FVector::ZeroVector;
            if (View.Hit && View.Hit->StaggerTicks && Simulation.tick < View.Hit->Tick + View.Hit->StaggerTicks &&
                Simulation.outcome == battle::BattleOutcome::Running)
            {
                const double Age = double(Simulation.tick - View.Hit->Tick);
                const double Weight = 1. - FMath::SmoothStep(0., double(View.Hit->StaggerTicks), Age);
                const FVector Direction = FVector::CrossProduct(View.Hit->LeanAxis, FVector::UpVector);
                StaggerRecoil = FRotator(0., View.Facing, 0.).UnrotateVector(Direction) * Weight;
            }
            const auto& Gesture = Session->OfficerGesture;
            const double GestureAge = bControlled && Gesture ? double(Simulation.tick - Gesture->Key) : 8.;
            const double GestureWeight = 1. - FMath::SmoothStep(0., 6., GestureAge);
            const auto* Finishing = Preparing ? nullptr : Session->MagicPulses.FindByPredicate([&](const FRegimentMagicPulse& Pulse)
            {
                return Pulse.Caster == Unit.id && Session->MagicPulseAge(Pulse, Session->PostBattleTicks) < 0.;
            });
            const bool bCastGesture = Preparing || Finishing;
            const double OrdinaryPlaying = Session->bAncient && InstrumentModel && View.InstrumentCueTick
                ? RegimentMusicians::SignalPoseWeight(double(Simulation.tick - *View.InstrumentCueTick)) : 0.;
            const double Playing = FMath::Max(OrdinaryPlaying, HeroPlaying);
            const auto WindHold = Session->bAncient && InstrumentModel
                ? RegimentMusicians::AncientWindHold(Instrument, Playing) : TOptional<FRegimentInstrumentHold>{};
            const bool bPoseIsMoving = (WindHold && Playing > 0.) || bCastGesture || Cheer > 0.f || Knockdown > 0.f || GestureWeight > 0. || RiseWeight > 0. || Gait > 0.f || AttackPhase > 0.f ||
                Windup > 0.f || KneelingMusketAim > 0.f || bLooseRelease || bShowMountedGun || bAirborne || bParrying ||
                (bMounted && HitWeight > 0.0) || !GuardRecoil.IsNearlyZero() || !StaggerRecoil.IsNearlyZero();
            const bool bAnimateIdle = bStanding && !bPoseIsMoving && HitWeight == 0. && !bRecentAttack;
            const double IdleWeight = RegimentFantasyMageFigure(Dress) ? 1.0 : bClub ? .85 : .46;
            const uint64 IdleTick = Simulation.units.size() > 1000 && !Motion
                ? RegimentIdle::RichTick(DisplayTick, Id) : DisplayTick;
            const bool bIdleChanged = View.bIdlePose != bAnimateIdle ||
                (bAnimateIdle && View.IdlePoseTick != IdleTick);
            const auto Idle = RegimentIdle::Sample(IdleTick * FRegimentBattlePlayback::StepSeconds, View.IdlePhase, bAnimateIdle ? IdleWeight : 0.);
            FTransform FigureTransform = Transform;
            const double MotionLift = bMounted ? FMath::Sin(View.StridePhase * 2.0) * Gait * 3.0 : 0.0;
            FigureTransform.AddToTranslation(RiseTilt.RotateVector(FVector(0, 0, View.FeetOffset + MotionLift)));
            const FTransform HorseTransform = RegimentStandingFigurePose(FTransform(FRotator(0.0, View.Facing, 0.0),
                Location + FVector(0, 0, MotionLift), FVector(bHistoricalMount ? EraScale : 1.0)), bMounted ? Idle.Breath : 0., .027);
            if (auto* Horse = View.Mount.Get())
            {
                if (bHistoricalMount && Horse->GetStaticMesh() != HistoricalMount->Mesh.Get())
                    Horse->SetStaticMesh(HistoricalMount->Mesh.Get());
                if (!HorseTransform.Equals(Horse->GetComponentTransform(), 0.0))
                    Horse->SetWorldTransform(HorseTransform);
            }
            FigureTransform.SetScale3D(FVector(View.MeshScale));
            FQuat FigureRotation(FVector::UpVector,
                FMath::DegreesToRadians(View.Facing) - Rig->GetMeshForwardYaw());
            if (HitWeight > 0.0)
            {
                const FVector Axis = View.Hit ? View.Hit->LeanAxis : FRotator(0., View.Facing - 90., 0.).Vector();
                FigureRotation = FQuat(Axis, FMath::DegreesToRadians(15.0 * HitWeight)) * FigureRotation;
                if (Session->MeleeSmoke && Session->MeleeSmoke->ReactionId == Id)
                {
                    ++Session->MeleeSmoke->Reactions;
                    Session->MeleeSmoke->ReactionId = 0;
                }
            }
            FigureTransform.SetRotation(RiseTilt * FigureRotation);
            if (bMounted && View.Mount.IsValid())
                FigureTransform.SetTranslation(Rig->SeatMountedRider(HorseTransform, FigureTransform, MountedTack.Seat));
            if (!FigureTransform.Equals(Figure->GetComponentTransform(), 0.0))
                Figure->SetWorldTransform(FigureTransform);
            if (Motion)
                Motion->Sample(FigureTransform, HorseTransform, bNewRich || ((Rise || bRefreshHero) && !bSimulationFrame));
            if (bPrimaryJavelin && !bDagger)
                if (auto* InHand = View.Weapon.Get())
                {
                    const bool bVisible = ShowsHeldJavelin(bHasJavelinReserve, bLooseRelease, AttackPhase);
                    if (InHand->IsVisible() != bVisible)
                        InHand->SetVisibility(bVisible);
                }
            if ((bPoseIsMoving || View.bPoseWasMoving || bIdleChanged ||
                !View.bPoseInitialized || bWeaponChanged ||
                bKneelingCarry != View.bKneelingCarry ||
                SarissaRank != View.SarissaRank) &&
                Rig->IsValid() && Figure->BoneSpaceTransforms.Num() > 0)
            {
                const bool bGunSwing = StrikeWeapon == ERegimentStrikeWeapon::Bayonet && !bParrying &&
                    (AttackPhase > 0.f || Windup > 0.f);
                const bool bThrust = bPolearm || bKneelingCarry || (bMusket && !bDagger && !bBow) || (bSengokuGun && !bDagger) ||
                    (!bDagger && bHeldLoose && HandWeapon == battle::RangedWeapon::Javelin) || bShowPilum;
                const bool bElvenHorn = Instrument == ERegimentInstrument::ElvenHorn;
                const bool bBowPose = bBow && !bHeldLoose && !bSengokuGun && !bGunSwing && !bKneelingCarry && !bElvenHorn;
                FRegimentFigureMotion Pose{ View.StridePhase, Gait, AttackPhase, bBowPose,
                    bMounted, bThrust, bAirborne, bParrying, Windup };
                Pose.GuardRecoil = GuardRecoil;
                Pose.StaggerRecoil = StaggerRecoil;
                Pose.bElfTimeSorceress = Dress == ERegimentHistoricalFigure::ElfSorceress;
                Pose.bGreatsword = Dress == ERegimentHistoricalFigure::BerserkerGreatsword && !bDagger;
                Pose.bDualAxes = bDualAxes && !bDagger;
                if (Unit.time_skiff)
                {
                    Pose.GaitWeight = 0.f;
                    Pose.bAirborne = false;
                }
                if (bMounted && View.Mount.IsValid())
                    Pose.MountedBoots = Rig->MountedBoots(HorseTransform, FigureTransform, MountedTack.RightAnkle);
                if (bCastGesture)
                {
                    const auto Spell = Preparing ? Preparing->spell : Finishing->Spell;
                    const double Progress = Preparing ? Session->WindupProgress(*Preparing) : RegimentMagicEffects::WindupPhase(
                        double(Simulation.tick - Finishing->Start) + Session->PostBattleTicks);
                    const auto* Book = RegimentMagicEffects::BookVisual(Spell);
                    Pose.CastingHand = Book ? RegimentBookMagic::CastingHand(Book->Gesture, Progress)
                        : RegimentMagicEffects::CastingHand(Spell, Progress);
                    Pose.CastWeight = FMath::SmoothStep(0., .18, Progress);
                    if (Pose.bElfTimeSorceress)
                        Pose.CastWeight *= 1. - FMath::SmoothStep(.67, 1., Progress);
                    Pose.bCastingWithStaff = bRiggedWeapon && RegimentFantasyMageFigure(Dress);
                }
                if (GestureWeight > 0. && !bParrying && !bCastGesture)
                {
                    Pose.CastingHand = Gesture->Value == battle::PersonalCombatResult::Shove
                        ? FVector(57., -24., 111.) : FVector(12., -42., 151.);
                    Pose.CastWeight = GestureWeight;
                }
                Pose.IdleSway = Idle.Sway;
                Pose.IdleBreath = Idle.Breath;
                Pose.RisingKneel = RiseWeight;
                Pose.bCourier = bAdjutant;
                Pose.bOrcGait = Visual == ERegimentEraVisual::Orcish || bBansrotMarshal;
                Pose.bHideStockHead = bCustomFace || (CostumeFace && CostumeFace->Mesh);
                Pose.SarissaRank = SarissaRank;
                Pose.StrikeWeapon = bClub && StrikeWeapon == ERegimentStrikeWeapon::None
                    ? ERegimentStrikeWeapon::Club : StrikeWeapon;
                Pose.StrikeVariant = StrikeVariant;
                Pose.KneelingMusket = KneelingMusket;
                Pose.KneelingMusketAim = KneelingMusketAim;
                Pose.MusketRecoil = MusketRecoil;
                Pose.MountedFirearmAim = MountedFirearmAim;
                Pose.bMountedPistol = bShowMountedGun && MountedFirearm->Kind == ERegimentFirearmKind::Pistol;
                Pose.LooseWeapon = LooseWeapon;
                Pose.bLooseRelease = bLooseRelease;
                Pose.bAncientBow = bBow && bHandProp && HandWeapon == battle::RangedWeapon::Bow;
                Pose.bOrcBow = bOrcBow;
                if (WindHold)
                {
                    Pose.InstrumentHold = &WindHold.GetValue();
                    Pose.InstrumentScale = EraScale * Stature / View.MeshScale;
                }
                if (!View.Anchors && (HistoricalDress || View.Shield.IsValid() || Pose.bHideStockHead ||
                    CommandFigure == ECommandFigure::Musician || View.OffhandAxe.IsValid()))
                    View.Anchors = MakeUnique<FRegimentFigureAnchors>();
                if (Cheer > 0.f && HitWeight == 0. && CommandFigure != ECommandFigure::Musician && !bRoofShield &&
                    SarissaRank == ERegimentSarissaRank::None && !bShowMountedGun && !bKneelingCarry)
                    RegimentHeroism::Salute(Pose, Cheer);
                auto Grip = Rig->Evaluate(Pose, Figure->BoneSpaceTransforms, View.Anchors.Get());
                if (auto* Axe = View.OffhandAxe.Get(); Axe && View.Anchors)
                {
                    auto OffhandGrip = Rig->LeftAxeGrip(*View.Anchors, Pose);
                    OffhandGrip.SetScale3D(FVector(EraScale * Stature / View.MeshScale));
                    Axe->SetRelativeTransform(OffhandGrip);
                }
                if (!WindHold && !bElvenHorn && HandWeapon == battle::RangedWeapon::Crossbow && !bDagger && (!bRangedSidearm || bShowSidearm))
                    Grip.SetRotation(FRotationMatrix::MakeFromXZ(Rig->GetMeshForward(), FVector::UpVector).ToQuat());
                Figure->RefreshBoneTransforms();
                if (View.bOriginalStandardProps && View.Insignia.IsValid())
                {
                    const auto Hand = Grip.GetLocation();
                    const double Scale = View.MeshScale;
                    View.StandardHand = Hand;
                    const FVector StaffCenter(0, 0, bPatternedStandard ? 76 : 70);
                    const FVector StaffScale(.031, .031, bPatternedStandard ? 2.07 : 1.85);
                    View.Weapon->SetRelativeTransform(FTransform(FQuat::Identity,
                        Hand + StaffCenter / Scale, StaffScale / Scale));
                }
                else if (CommandFigure == ECommandFigure::Musician && View.Weapon.IsValid())
                {
                    const double Scale = EraScale * Stature / View.MeshScale;
                    if (WindHold)
                        View.Weapon->SetRelativeTransform(Grip);
                    else if (bElvenHorn)
                        View.Weapon->SetRelativeTransform(ElvenHornGripPose(Grip, Scale));
                    else
                    {
                        const auto Carry = RegimentMusicians::Carry(Instrument, bMounted);
                        const FQuat MeshAxes(FVector::UpVector, Rig->GetMeshForwardYaw());
                        FTransform InstrumentPose(MeshAxes * Carry.GetRotation(),
                            MeshAxes.RotateVector(Carry.GetLocation() * Scale), FVector(Scale));
                        if (View.Anchors && bAnimateIdle)
                            InstrumentPose *= View.Anchors->At(ERegimentFigureAnchor::Torso);
                        View.Weapon->SetRelativeTransform(InstrumentPose);
                    }
                }
                else if (bShowMountedGun)
                {
                    const auto GunRotation = FRotationMatrix::MakeFromXZ(Grip.GetRotation().GetAxisZ(), FVector::UpVector).ToQuat();
                    MountedGun->SetRelativeTransform(FTransform(GunRotation, Grip.GetLocation(), FVector(1.0 / View.MeshScale)));
                    if (MountedAttackAge <= FrameTicks)
                    {
                        const auto& Gun = MountedGun->GetComponentTransform();
                        const double Muzzle = RegimentMountedFirearmModel(MountedFirearm->Kind).Muzzle;
                        Session->Smoke.PlaceMusketMuzzle(Id, MountedAttack->StartTick + 1,
                            Gun.TransformPosition(FVector(Muzzle, 0, 0)), Gun.GetRotation().GetAxisX());
                    }
                }
                else if (bPolearm && View.Weapon.IsValid() && View.Insignia.IsValid())
                {
                    const auto Axis = Grip.GetRotation().GetAxisZ();
                    const double Scale = View.MeshScale;
                    const auto Hand = Grip.GetLocation();
                    const double Length = PikeLength;
                    View.Weapon->SetRelativeTransform(FTransform(Grip.GetRotation(),
                        Hand + Axis * (Length * .24 / Scale), FVector(.048, .048, Length / 100.0) / Scale));
                    View.Insignia->SetRelativeTransform(FTransform(Grip.GetRotation(),
                        Hand + Axis * ((Length * .74 + 10.0) / Scale), FVector(.17, .17, .29) / Scale));
                }
                else if (bRiggedWeapon && !bDagger && View.Weapon.IsValid())
                {
                    if (bSengokuGun || bSengokuYumi)
                    {
                        const auto Up = bSengokuYumi ? Grip.GetRotation().GetAxisZ() : FVector::UpVector;
                        const auto Forward = bGunSwing ? Grip.GetRotation().GetAxisZ() : Rig->GetMeshForward();
                        Grip.SetRotation(FRotationMatrix::MakeFromXZ(Forward, Up).ToQuat());
                    }
                    if (bElvenSword)
                        Grip.SetRotation(ElvenSwordGripRotation(Grip.GetRotation(), Rig->GetMeshForward(), Pose));
                    Grip.SetScale3D(FVector(EraScale * Stature / View.MeshScale));
                    View.Weapon->SetRelativeTransform(Grip);
                }
                else if (bGunpowder && !bDagger && View.Weapon.IsValid())
                {
                    const auto Forward = bGunSwing || KneelingMusketAim > 0.f ? Grip.GetRotation().GetAxisZ() : Rig->GetMeshForward();
                    const auto GunRotation = FRotationMatrix::MakeFromXZ(Forward, FVector::UpVector).ToQuat();
                    if (bMusket)
                    {
                        View.Weapon->SetRelativeTransform(FTransform(GunRotation, Grip.GetLocation(),
                            FVector(1.0 / View.MeshScale)));
                        if (KneelingMusketAim > 0.f && !bKneelingPreparing && bKneelingShot &&
                            Simulation.tick - Attack->StartTick <= FrameTicks)
                        {
                            const FTransform& Gun = View.Weapon->GetComponentTransform();
                            Session->Smoke.PlaceMusketMuzzle(Id, Attack->StartTick + 1,
                                Gun.TransformPosition(FVector(MusketMuzzleCm, 0, 0)), Gun.GetRotation().GetAxisX());
                        }
                    }
                    else
                        View.Weapon->SetRelativeTransform(FTransform(GunRotation,
                            Grip.GetLocation() + Forward * 30.0 / View.MeshScale,
                            FVector(.88, .052, .063) / View.MeshScale));
                    if (bMusket && View.Insignia.IsValid())
                        View.Insignia->SetRelativeTransform(FTransform(
                            FRotationMatrix::MakeFromZ(Forward).ToQuat(),
                            Grip.GetLocation() + Forward * 83.0 / View.MeshScale,
                            FVector(.035, .035, .24) / View.MeshScale));
                }
                else if (bArcane && !bDagger && View.Weapon.IsValid() && View.Insignia.IsValid())
                {
                    const FVector Hand = Grip.GetLocation();
                    const auto Axis = Grip.GetRotation().GetAxisZ();
                    View.Weapon->SetRelativeTransform(FTransform(Grip.GetRotation(),
                        Hand + Axis * (19.0 / View.MeshScale), FVector(.065, .065, 1.18) / View.MeshScale));
                    View.Insignia->SetRelativeTransform(FTransform(FQuat::Identity,
                        Hand + Axis * (83.0 / View.MeshScale), FVector(.16 / View.MeshScale)));
                }
                else if (bShowSidearm && View.Insignia.IsValid())
                {
                    const double Scale = !bFantasyBow && bShowMountedBow && HandWeapon == battle::RangedWeapon::Bow
                        ? RegimentAncientBowScale : bFantasyBow && bCompleteElvenOutfit ? Stature : 1.0;
                    Grip.SetScale3D(FVector(Scale * EraScale / View.MeshScale));
                    View.Insignia->SetRelativeTransform(Grip);
                }
                else if (bHeldLoose && !bDagger && View.Weapon.IsValid())
                {
                    Grip.SetScale3D(FVector(EraScale / View.MeshScale));
                    View.Weapon->SetRelativeTransform(Grip);
                }
                else if (auto* Props = bDagger ? static_cast<UMeshComponent*>(View.Dagger.Get()) : View.Weapon.Get())
                {
                    if (bDagger)
                        Grip.SetScale3D(Grip.GetScale3D() * .42);
                    else if (Pose.bAncientBow)
                        Grip.SetScale3D(FVector((bFantasyBow ? (bCompleteElvenOutfit ? Stature : 1.0) : RegimentAncientBowScale)
                            * EraScale / View.MeshScale));
                    Props->SetRelativeTransform(Grip);
                }
                View.bPoseInitialized = true;
                View.bPoseWasMoving = bPoseIsMoving;
                View.bIdlePose = bAnimateIdle;
                View.IdlePoseTick = IdleTick;
                View.bKneelingCarry = bKneelingCarry;
                View.SarissaRank = SarissaRank;
            }
            if (auto* Shield = View.Shield.Get(); Shield && View.Anchors && !View.bRoofShield)
            {
                const FTransform ShieldPose = bHandGrip
                    ? Rig->HandShieldPose(*View.Anchors, 1. / View.MeshScale)
                    : View.ShieldRestPose * Rig->LeftShieldDelta(*View.Anchors);
                if (!ShieldPose.Equals(Shield->GetRelativeTransform()))
                    Shield->SetRelativeTransform(ShieldPose);
            }
        }
        if (View.bOriginalStandardProps && View.bPoseInitialized && View.Insignia.IsValid())
        {
            const double DistanceSquared = FVector::DistSquared(StandardCameraLocation, Location);
            const double Time = double(DisplayTick) * FRegimentBattlePlayback::StepSeconds;
            const FQuat Flutter = RegimentFieldStandardFlutters(StandardStyle)
                ? RegimentStandardFlutter(Time, View.IdlePhase, DistanceSquared).Quaternion() : FQuat::Identity;
            const auto Across = FVector::CrossProduct(FVector::UpVector, Rig->GetMeshForward());
            const auto FlagRotation = FRotationMatrix::MakeFromXZ(Across, FVector::UpVector).ToQuat() *
                FRotator(0., Wave, 0.).Quaternion() * Flutter;
            const FVector Center = bPatternedStandard ? FVector(0, 0, RegimentStandardGripToCloth)
                : FVector(0, 0, 131) + FlagRotation.GetAxisX() * 36.0;
            const FVector ClothScale = bPatternedStandard ? FVector(1.0) : FVector(.72, .045, .52);
            View.Insignia->SetRelativeTransform(FTransform(FlagRotation, View.StandardHand + Center / View.MeshScale,
                ClothScale / View.MeshScale));
        }
        if (auto* Figure = View.Figure.Get())
        {
            const bool bInterpolated = Motion && Motion->bSampled;
            if (!bInterpolated)
                TrackRoot(FMath::DegreesToRadians(View.PreviousVisualFacing), FMath::DegreesToRadians(View.Facing));
            const auto& FigurePose = bInterpolated ? Motion->Body : Figure->GetComponentTransform();
            const FTransform Dressed = RegimentHistoricalDressPose(FigurePose, Rig->GetMeshForwardYaw(),
                View.FeetOffset - RiderHeight, Height);
            auto* Horse = View.Mount.Get();
            View.OutfitPose.Reset();
            const auto PresentPart = [&](FAncientMeshBatch* Asset, const FTransform& WorldPose,
                const FTransform& ParentPose, bool bOnMount = false, const FLinearColor* Tint = nullptr)
            {
                if (!Asset || !Asset->Mesh)
                    return;
                View.OutfitPose.Add({Asset->Mesh.Get(), WorldPose.GetRelativeTransform(ParentPose), Asset->PaintSlot,
                    bOnMount, Tint ? Asset->CoatSlot : INDEX_NONE, Tint ? *Tint : FLinearColor::White});
                if (!bInterpolated)
                {
                    AddOutfitPart(Asset, WorldPose);
                    if (Tint && Asset->CoatSlot != INDEX_NONE)
                        Asset->Batches[Side].AddPartData(*Tint, ERegimentFigureSurface::Leather);
                }
            };
            if (HistoricalDress)
                for (int32 Anchor = 0; Anchor < int32(ERegimentFigureAnchor::Count); ++Anchor)
                {
                    auto& Segment = HistoricalDress->Segments[Anchor];
                    if (!Segment.Mesh)
                        continue;
                    FTransform Posed = Dressed;
                    if (View.Anchors)
                        Posed = (Dressed.GetRelativeTransform(FigurePose) * View.Anchors->At(ERegimentFigureAnchor(Anchor))) * FigurePose;
                    PresentPart(&Segment, Posed, FigurePose, false, bTintSkin ? &View.Appearance.Skin : nullptr);
                }
            FTransform HeadPose = Dressed;
            if (CostumeFace && CostumeFace->Mesh && Rig->HasStockHead())
            {
                if (View.Anchors)
                    HeadPose = (Dressed.GetRelativeTransform(FigurePose) * View.Anchors->At(ERegimentFigureAnchor::Head)) * FigurePose;
                PresentPart(CostumeFace, HeadPose, FigurePose, false, &View.Appearance.Skin);
            }
            PresentPart(Headgear, RegimentEraHeadgearPose(HeadPose), FigurePose);
            const FTransform TorsoPose = View.Anchors
                ? (Dressed.GetRelativeTransform(FigurePose) * View.Anchors->At(ERegimentFigureAnchor::Torso)) * FigurePose : Dressed;
            PresentPart(Sashimono, TorsoPose, FigurePose);
            PresentPart(CommandKit, TorsoPose, FigurePose);
            if (Horse && !bHistoricalMount && Tack)
            {
                const auto MountPose = bInterpolated ? Motion->Mount : Horse->GetComponentTransform();
                FTransform TackPose = MountPose;
                TackPose.SetScale3D(FVector(EraScale));
                PresentPart(Tack, TackPose, MountPose, true);
            }
            if (bInterpolated)
                PresentAttachedOutfit(*this, View, View.OutfitPose, FactionMaterials[Side], FigurePartMaterial.Get());
            else
            {
                View.DestroyAttachedOutfit();
                if (VisualRoot != INDEX_NONE)
                {
                    VisualFrame.AddBody(*Figure, VisualRoot);
                    if (Horse)
                        VisualFrame.AddBody(*Horse, VisualRoot);
                }
            }
        }
    }
    if (bHasLifecycleCommands)
        Mass.FlushCommands();
    if (bMeasureFrame)
        PhaseStart = FPlatformTime::Seconds();
    if (!bAllRich || bTrainingInfantry)
        for (int32 Side = 0; Side < 2; ++Side)
        {
            auto& Proxies = Session->ProxyBatches[Side];
            if (!Session->ProxyMeshes[Side].IsValid() && StaffBlock && !Proxies.Transforms.IsEmpty())
            {
                auto* Mesh = NewFigureComponent<UInstancedStaticMeshComponent>(*this, *GetRootComponent());
                Mesh->SetStaticMesh(StaffBlock);
                Mesh->SetCastShadow(false);
                const auto* Faction = Session->Factions[Side];
                auto* Material = Session->bAncient || (Faction && Faction->Visual != ERegimentEraVisual::Classic)
                    ? FactionMaterials[Side].Get() : nullptr;
                if (FigurePartMaterial.IsValid())
                {
                    Material = FigurePartMaterial.Get();
                    Mesh->SetNumCustomDataFloats(RegimentFigurePartDataCount);
                }
                else if (!Material)
                    Material = Side == 0 ? BlueMarkerMaterial.Get() : OrangeMarkerMaterial.Get();
                if (Material)
                    Mesh->SetMaterial(0, Material);
                Mesh->RegisterComponent();
                Mesh->SetComponentTickEnabled(false);
                Session->ProxyMeshes[Side] = Mesh;
            }
            if (auto* Mesh = Session->ProxyMeshes[Side].Get())
                Proxies.Present(*Mesh);
        }
    for (auto& Entry : Session->Platforms)
        Entry.Value.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    for (auto& Entry : Session->PlatformIdle)
        Entry.Value.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    for (auto& Entry : Session->FantasyCreatures)
        Entry.Value.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    if (Simulation.tick == 0)
        Session->PresentFallenDragons(*this, Origin, FactionMaterials[0], FactionMaterials[1]);
    for (auto& Entry : Session->FantasyCrews)
        Entry.Value.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    Session->StageSupplyWagons(Origin, bAllRich ? nullptr : &Session->LastPresentationCamera, ProxyIdleSeconds);
    for (auto& Vehicle : Session->FieldGunTrain)
        Vehicle.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    for (auto& Vehicle : Session->FieldGunTrainIdle)
        Vehicle.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    Session->LightGunCarriage.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    Session->LightGunCrew.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    Session->TimeSkiff.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    for (auto& Entry : Session->AncientShields)
    {
        auto* Blue = Session->ShieldPaint[0] ? Session->ShieldPaint[0].Get() : FactionMaterials[0].Get();
        auto* Orange = Session->ShieldPaint[1] ? Session->ShieldPaint[1].Get() : FactionMaterials[1].Get();
        if (Entry.Key == ERegimentAncientShield::ElvenLeaf)
            Entry.Value.PresentEquipment(*this, *GetRootComponent(), Blue, Orange);
        else
            Entry.Value.Present(*this, *GetRootComponent(), Blue, Orange);
    }
    for (auto& Entry : Session->OfficerShields)
        Entry.Value.Present(*this, *GetRootComponent(),
            Session->ShieldPaint[0] ? Session->ShieldPaint[0].Get() : FactionMaterials[0].Get(),
            Session->ShieldPaint[1] ? Session->ShieldPaint[1].Get() : FactionMaterials[1].Get());
    for (auto& Entry : Session->Instruments)
        Entry.Value.Present(*this, *GetRootComponent(),
            FactionMaterials[0] ? FactionMaterials[0].Get() : BlueMarkerMaterial.Get(),
            FactionMaterials[1] ? FactionMaterials[1].Get() : OrangeMarkerMaterial.Get());
    for (auto& Flag : Session->FieldStandards)
        Flag.Value.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    Session->PresentMovedStandards(*this, bAllRich ? nullptr : &Session->LastPresentationCamera, Origin, HiddenOfficer,
        TimberMaterial ? TimberMaterial->GetMaterial() : nullptr, BannerMaterials[0], BannerMaterials[1]);
    for (auto& Entry : Session->EraHeadgear)
        Entry.Value.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    for (auto& Entry : Session->HistoricalDress)
        for (auto& Segment : Entry.Value.Segments)
            Segment.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1], FigurePartMaterial.Get());
    Session->AdjutantKit.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    for (auto& Kit : Session->CommandKits)
        Kit.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    for (auto& Face : Session->CostumeFaces)
        Face.Present(*this, *GetRootComponent(), nullptr, nullptr, FigurePartMaterial.Get());
    for (auto& Entry : Session->HistoricalProxies)
        Entry.Value.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1],
            FigurePartMaterial.Get());
    for (auto& Entry : Session->MusicianProxies)
        Entry.Value.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    for (auto& Entry : Session->FlyingProxies)
        Entry.Value.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1],
            FigurePartMaterial.Get());
    for (auto& Rank : Session->SarissaProxies)
        Rank.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    for (auto& Entry : Session->HistoricalTack)
        Entry.Value.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    for (auto& Entry : Session->LooseWeapons)
        Entry.Value.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    for (auto& Entry : Session->RiggedWeapons)
    {
        if (UsesElvenSword(Entry.Key) || Entry.Key == ERegimentHistoricalFigure::ElfSpear)
            Entry.Value.PresentEquipment(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
        else
            Entry.Value.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    }
    for (auto& Banner : Session->SengokuBanners)
        Banner.Present(*this, *GetRootComponent(), FactionMaterials[0], FactionMaterials[1]);
    MeasurePhase(Profile.InstanceSubmitMs);
    if (Simulation.tick > 0)
    {
        const auto* Camera = bAllRich ? nullptr : &Session->LastPresentationCamera;
        Session->PresentArrows(*ArrowVisuals, Camera);
        MeasurePhase(Profile.ProjectilesMs);
        auto* Blue = FactionMaterials[0] ? FactionMaterials[0].Get() : BlueMarkerMaterial.Get();
        auto* Orange = FactionMaterials[1] ? FactionMaterials[1].Get() : OrangeMarkerMaterial.Get();
        Session->PresentFallen(*this, Camera, Origin, Blue, Orange, FigurePartMaterial.Get());
        Session->FallenArchive.Present(*this, TimberMaterial ? TimberMaterial->GetMaterial() : nullptr,
            Blue, Orange, FigurePartMaterial.Get());
        MeasurePhase(Profile.FallenMs);
        if (const auto* Controller = GetWorld()->GetFirstPlayerController())
        {
            const auto Fallback = Camera ? FPresentationCamera{} : PlayerPresentationCamera(Controller, true);
            Session->PresentEffects(*this, Origin, Camera ? *Camera : Fallback, OfficerCamera.IsValid());
        }
        if (Session->MeleeSmoke)
        {
            auto& Check = Session->MeleeSmoke.GetValue();
            if (const auto* Fall = Session->Fallen.Find(Check.DeathId))
            {
                const auto* Body = Fall->Components.Figure.Get();
                Check.bCollapsed |= Body && Body == Check.DeadModel.Get()
                    && FVector::Dist2D(Body->GetComponentLocation(), Check.DeathLocation) < 0.02
                    && Body->GetComponentQuat().AngularDistance(Fall->UprightRotation) > 0.35
                    && !IsBuiltEntity(Mass, Check.DeadEntity) && !Session->Units.Contains(Check.DeathId);
            }
        }
    }
    if (bSimulationFrame || bMassOriginChanged)
        Session->CaptureFormationAnchors(Origin, bInterpolate);
    if (bSimulationFrame)
        Session->LastMassOrigin = Origin;
    PresentedTick = DisplayTick;
    HudState.BlueAlive = BlueAlive;
    HudState.OrangeAlive = OrangeAlive;
    HudState.ElapsedSeconds = DisplayTick / FRegimentBattlePlayback::StepsPerSecond;
    if (HudState.Status != ERegimentBattleStatus::Failed)
        HudState.Status = Session->IsOpening() && Simulation.outcome == battle::BattleOutcome::Running
            ? ERegimentBattleStatus::FormingUp : BattleStatus(Simulation);
    if (bMeasureFrame)
        PhaseStart = FPlatformTime::Seconds();
    RefreshDecisionEntries();
    MeasurePhase(Profile.HudMs);
    if (bMeasureFrame)
        Session->Perf->RecordFrame(Session->IsPerfOfficerView(), (FPlatformTime::Seconds() - StartTime) * 1000.0,
            {int32(Simulation.units.size()), BlueAlive + OrangeAlive, Rich, Proxy, Culled,
                int32(Simulation.regiments.size()), Session->FallenArchive.Count(),
                Session->FallenArchive.IsEnabled() ? Session->FallenArchive.RenderedCount() :
                    Session->Fallen.Num() + Session->FallenProxies[0].GetBodies().Num() + Session->FallenProxies[1].GetBodies().Num(),
                Session->FallenArchive.IsEnabled()}, Simulation.tick, Profile);
    return true;
}

int32 ARegimentBattleField::CountFigures() const
{
    int32 Count = 0;
    for (const auto& Entry : Session->Units)
    {
        if (const auto* Figure = Entry.Value.Figure.Get(); Entry.Value.bPlatformVisible || (Figure && Figure->IsRegistered()))
            ++Count;
    }
    return Count;
}

int32 ARegimentBattleField::CountValidEntities() const
{
    const auto& Mass = GetWorld()->GetSubsystem<UMassEntitySubsystem>()->GetEntityManager();
    TSet<FMassEntityHandle> Unique;
    for (const auto& Entry : Session->Units)
    {
        if (IsBuiltEntity(Mass, Entry.Value.Entity) &&
            Mass.GetFragmentDataChecked<FRegimentBattleUnitFragment>(Entry.Value.Entity).CoreUnitId == Entry.Key)
            Unique.Add(Entry.Value.Entity);
    }
    return Unique.Num();
}

int32 ARegimentBattleField::CountMatchingPoses() const
{
    const auto& Mass = GetWorld()->GetSubsystem<UMassEntitySubsystem>()->GetEntityManager();
    int32 Count = 0;
    for (const auto& Unit : Session->Simulation.units)
    {
        const auto* View = Session->Units.Find(Unit.id.value);
        if (!Unit.alive || !View || !IsBuiltEntity(Mass, View->Entity))
            continue;

        const auto& MapPose = Unit.pose;
        const FVector ExpectedLocation = Session->WorldLocation(MapPose.position, GetBattleOrigin());
        const FQuat CoreRotation(FRotator(0, FMath::RadiansToDegrees(MapPose.yaw), 0));
        const FTransform Actual = ReadUnitTransform(Unit.id.value);
        if (!Actual.GetLocation().Equals(ExpectedLocation, 0.02) || !Actual.GetRotation().Equals(CoreRotation, 0.001))
            continue;
        if (View->bPlatformVisible)
        {
            ++Count;
            continue;
        }
        if (!View->Figure.IsValid())
            continue;
        const auto& Rig = *Session->Rigs[Session->FigureRole(Unit)];
        const auto& FigurePose = View->Figure->GetComponentTransform();
        const FVector FigureForward = FigurePose.GetRotation().RotateVector(Rig.GetMeshForward());
        const FVector ExpectedForward = FRotator(0.0, View->Facing, 0.0).Vector();
        const bool bFacingMatches = View->HitWeight(Session->Simulation.tick) > 0.0
            ? FVector::DotProduct(FigureForward, ExpectedForward) > 0.96
            : FigureForward.Equals(ExpectedForward, 0.001);
        FVector PositionedAt = Actual.GetLocation() + FVector(0, 0, View->FeetOffset);
        const auto* Horse = View->Mount.Get();
        const auto Dress = Session->HistoricalFigures[int32(&Unit - Session->Simulation.units.data())];
        if (Horse)
            PositionedAt = Rig.SeatMountedRider(Horse->GetComponentTransform(), FigurePose, RegimentHistoricalRiderTack(Dress).Seat);
        if (FigurePose.GetTranslation().Equals(PositionedAt, Horse ? 3.1 : .02) && bFacingMatches)
            ++Count;
    }
    return Count;
}

FTransform ARegimentBattleField::ReadUnitTransform(uint64 UnitId) const
{
    const auto& Mass = GetWorld()->GetSubsystem<UMassEntitySubsystem>()->GetEntityManager();
    const auto* View = Session->Units.Find(UnitId);
    return View && IsBuiltEntity(Mass, View->Entity)
        ? Mass.GetFragmentDataChecked<FTransformFragment>(View->Entity).GetTransform()
        : FTransform::Identity;
}

void ARegimentBattleField::ClearBattle()
{
    RestoreOfficerCamera();
    OfficerHudState = {};
    MagicPickerSchools.Reset();
    MagicPickerSpells.Reset();
    RecentMagicSpells.Reset();
    SelectedMagicSchool.Reset();
    PresentedMagicSchool.Reset();
    ClearPreparedMagic();
    OfficerNoticeSeconds = 0.f;
    PossessedOfficer = SelectedOfficerRegiment = 0;
    if (Session)
    {
        Session->Trace.Finish(Session->Simulation);
        if (Session->CommandCapture)
        {
            Session->Worker.Reset();
            Session->CommandCapture->Flush(Session->Simulation.tick);
        }
        if (auto* Kick = Session->ArtilleryKick.Get())
        {
            Kick->ResetKick();
            if (const auto* Controller = GetWorld()->GetFirstPlayerController(); Controller && Controller->PlayerCameraManager)
                Controller->PlayerCameraManager->RemoveCameraModifier(Kick);
        }
        if (auto* Modifier = Session->MagicRingCamera.Get())
            if (const auto* Controller = GetWorld()->GetFirstPlayerController(); Controller && Controller->PlayerCameraManager)
                Controller->PlayerCameraManager->RemoveCameraModifier(Modifier);
        if (auto* Camera = Session->PerfCamera.Get())
            Camera->Destroy();
        Session->Smoke.Clear();
        Session->AreaSpells.Clear();
        Session->ReportPerf();
        if (auto* Subsystem = GetWorld()->GetSubsystem<UMassEntitySubsystem>())
        {
            auto& Mass = Subsystem->GetMutableEntityManager();
            for (const auto& Entry : Session->Units)
            {
                if (IsBuiltEntity(Mass, Entry.Value.Entity))
                    Mass.Defer().DestroyEntity(Entry.Value.Entity);
            }
            if (!Mass.IsProcessing())
                Mass.FlushCommands();
        }
        for (auto& Entry : Session->Units)
            Entry.Value.DestroyFigure();
        for (auto& Entry : Session->Fallen)
            Entry.Value.Components.DestroyFigure();
        for (const auto& Entry : Session->FallenDraw)
            Entry.Value.Destroy();
        Session->FallenArchive.Destroy();
        for (const auto& Mesh : Session->ProxyMeshes)
            if (auto* Component = Mesh.Get())
                Component->DestroyComponent();
        for (const auto& Entry : Session->Platforms)
            Entry.Value.Destroy();
        for (const auto& Entry : Session->PlatformIdle)
            Entry.Value.Destroy();
        for (const auto& Entry : Session->FantasyCreatures)
            Entry.Value.Destroy();
        for (const auto& Entry : Session->FantasyCrews)
            Entry.Value.Destroy();
        for (const auto& Vehicle : Session->FieldGunTrain)
            Vehicle.Destroy();
        for (const auto& Vehicle : Session->FieldGunTrainIdle)
            Vehicle.Destroy();
        Session->LightGunCarriage.Destroy();
        Session->LightGunCrew.Destroy();
        for (const auto& Part : Session->GunWreckParts)
            Part.Destroy();
        for (const auto& Entry : Session->AncientShields)
            Entry.Value.Destroy();
        for (const auto& Entry : Session->OfficerShields)
            Entry.Value.Destroy();
        for (const auto& Entry : Session->Instruments)
            Entry.Value.Destroy();
        for (const auto& Flag : Session->FieldStandards)
            Flag.Value.Destroy();
        for (const auto& Flag : Session->FallenFieldStandards)
            Flag.Value.Destroy();
        for (const auto& Entry : Session->EraHeadgear)
            Entry.Value.Destroy();
        for (const auto& Entry : Session->HistoricalDress)
            for (const auto& Segment : Entry.Value.Segments)
                Segment.Destroy();
        Session->AdjutantKit.Destroy();
        for (const auto& Kit : Session->CommandKits)
            Kit.Destroy();
        for (const auto& Face : Session->CostumeFaces)
            Face.Destroy();
        for (const auto& Entry : Session->HistoricalProxies)
            Entry.Value.Destroy();
        for (const auto& Entry : Session->MusicianProxies)
            Entry.Value.Destroy();
        for (const auto& Entry : Session->FlyingProxies)
            Entry.Value.Destroy();
        for (const auto& Rank : Session->SarissaProxies)
            Rank.Destroy();
        for (const auto& Entry : Session->HistoricalTack)
            Entry.Value.Destroy();
        for (const auto& Entry : Session->LooseWeapons)
            Entry.Value.Destroy();
        for (const auto& Entry : Session->RiggedWeapons)
            Entry.Value.Destroy();
        for (const auto& Banner : Session->SengokuBanners)
            Banner.Destroy();
        if (auto* Stones = Session->StoneVisuals.Get())
            Stones->DestroyComponent();
        if (auto* SlingShots = Session->SlingShotVisuals.Get())
            SlingShots->DestroyComponent();
        if (auto* Javelins = Session->JavelinVisuals.Get())
            Javelins->DestroyComponent();
        if (auto* Arcane = Session->ArcaneVisuals.Get())
            Arcane->DestroyComponent();
        for (const auto& Flame : Session->ArrowFlameVisuals)
            if (auto* Component = Flame.Get())
                Component->DestroyComponent();
        Session->DragonBreathSprites.Clear();
        for (const auto& Mesh : Session->MagicPulseMeshes)
            if (auto* Component = Mesh.Get())
                Component->DestroyComponent();
        for (const auto& Mesh : Session->MagicRingMeshes)
            if (auto* Component = Mesh.Get())
                Component->DestroyComponent();
        ArrowVisuals->ClearInstances();
        for (const auto& Visual : Session->SiegeMeshes)
        {
            if (auto* Component = Visual.Mesh.Get())
                Component->DestroyComponent();
            for (const auto& Part : Visual.LightRam)
                if (auto* Component = Part.Get())
                    Component->DestroyComponent();
        }
        for (const auto& Tower : Session->SiegeTowers)
        {
            if (auto* Body = Tower.Body.Get())
                Body->DestroyComponent();
            if (auto* Bridge = Tower.Bridge.Get())
                Bridge->DestroyComponent();
            for (const auto& Strand : Tower.Ropes)
                if (auto* Rope = Strand.Get())
                    Rope->DestroyComponent();
        }
        if (auto* Mantlets = Session->SiegeMantlets.Get())
            Mantlets->DestroyComponent();
        Session.Reset();
    }
}

void ARegimentBattleField::RemoveHud()
{
    if (auto* Player = HudPlayer.Get(); Player && Player->ViewportClient && BattleHud.IsValid())
        Player->ViewportClient->RemoveViewportWidgetForPlayer(Player, BattleHud.ToSharedRef());
    BattleHud.Reset();
    HudPlayer.Reset();
}

void ARegimentBattleField::EndPlay(const EEndPlayReason::Type Reason)
{
    RemoveHud();
    ClearBattle();
    Mission.Reset();
    StandaloneBoard.Reset();
    Super::EndPlay(Reason);
}

#undef LOCTEXT_NAMESPACE
