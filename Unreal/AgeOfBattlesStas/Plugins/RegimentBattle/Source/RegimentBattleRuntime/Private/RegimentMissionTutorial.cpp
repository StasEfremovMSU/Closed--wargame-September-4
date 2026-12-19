#include "RegimentMissionTutorial.h"

#include "RegimentBattlePlayback.h"
#include "RegimentEraCatalog.h"
#include "RegimentOfficerSettings.h"

THIRD_PARTY_INCLUDES_START
#include "battle/CavalryTuning.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/OfficerPresence.h"
THIRD_PARTY_INCLUDES_END

#define LOCTEXT_NAMESPACE "RegimentMissionTutorial"

namespace
{
constexpr battle::RegimentId Lead{1}, Reserve{2}, FirstEnemy{MissionRegimentsPerTeam + 1},
    SecondEnemy{MissionRegimentsPerTeam + 2};
constexpr battle::Tick TrainingSafety = std::numeric_limits<battle::Tick>::max();
constexpr float BridgeY = battle::MarchCrossings.back().y;
constexpr float BridgeWidth = battle::MarchCrossings.back().half_width;
constexpr float FarBank = battle::MarchRiverHalfWidth + 2.f;
constexpr float LongShotDistance = 80.f;
constexpr battle::Vec3 BridgeEntry{-12.f, BridgeY, 0.f};
constexpr battle::Vec3 BridgeExit{24.f, BridgeY, 0.f};
constexpr battle::UnitId TrainingMage = MissionIndividualId(0, 0);
constexpr battle::Vec3 DragonFlightPoint{-11.f, 0.f, 0.f};
constexpr float DragonFlightRadius = 4.f;

bool IsMagicLesson(ERegimentTutorial Id)
{
    return Id == ERegimentTutorial::Mage || Id == ERegimentTutorial::Dragon;
}

void Place(FMissionPreset& Preset, battle::RegimentId Regiment, FMissionRosterEntry Entry, float X, float Y, int32 Group = 2)
{
    Entry.StartX = X;
    Entry.StartY = Y;
    Entry.Group = Group;
    Preset.Roster[int32(Regiment.value - 1)] = Entry.Clamped();
}

void Rename(battle::Scenario& Scenario, battle::RegimentId Id, const FText& Name)
{
    const std::string Label = TCHAR_TO_UTF8(*Name.ToString());
    for (auto& Regiment : Scenario.regiments)
        if (Regiment.id == Id)
            Regiment.name = Label;
    if (Scenario.command_setup)
        for (auto& Node : Scenario.command_setup->hierarchy.nodes)
            if (Node.regiment == Id)
                Node.name = Label;
}

void SetGunSafety(battle::World& World, battle::RegimentId Id, bool bOn)
{
    for (auto& Unit : World.units)
        if (Unit.regiment == Id && (Unit.archer || Unit.ranged_attack))
        {
            auto& Ready = Unit.ranged_attack ? Unit.ranged_ready_tick : Unit.ready_tick;
            if (bOn)
                Ready = TrainingSafety;
            else if (Ready == TrainingSafety)
                Ready = World.tick;
        }
}

void SetExerciseWeapons(battle::UnitState& Unit, battle::Tick Tick, bool bEnabled)
{
    for (auto* Ready : {&Unit.ready_tick, &Unit.ranged_ready_tick, &Unit.dagger_ready_tick})
        if (!bEnabled)
            *Ready = TrainingSafety;
        else if (*Ready == TrainingSafety)
            *Ready = Tick;
}

const battle::UnitState* ControlledOfficer(const battle::World& World, battle::RegimentId Id)
{
    const auto* Unit = battle::FindUnit(World, World.controlled);
    return Unit && Unit->alive && Unit->regiment == Id ? Unit : nullptr;
}

void HoldExercisePosition(battle::World& World, const battle::RegimentState& Regiment,
    int32 Priority = battle::PlayerOrderPriority - 1, std::optional<float> Facing = {})
{
    battle::Order Hold;
    Hold.recipient = Regiment.id;
    Hold.point = Regiment.pose.position;
    Hold.facing = Facing.value_or(Regiment.pose.yaw);
    Hold.type = battle::OrderType::Hold;
    Hold.priority = Priority;
    Hold.created_tick = Hold.delivery_tick = World.tick;
    Hold.player_direct = true;
    battle::SubmitOrder(World, Hold);
}

bool HasPlayerOrder(const battle::RegimentState& Regiment, battle::Tick Since, battle::OrderType Type)
{
    const auto& Order = Regiment.order;
    return Order && Order->created_tick >= Since && Order->type == Type && Order->issuer &&
        Order->priority == battle::PlayerOrderPriority &&
        (Order->status == battle::OrderStatus::Active || Order->status == battle::OrderStatus::Completed);
}

bool FiredOn(const battle::World& World, const battle::BattleEvent& Event, battle::RegimentId Shooter,
    battle::RegimentId Target, bool bProjectile)
{
    const auto* Attacker = battle::FindUnit(World, Event.source);
    const auto* Defender = battle::FindUnit(World, Event.target);
    return Event.projectile == bProjectile && Attacker && Defender &&
        Attacker->regiment == Shooter && Defender->regiment == Target;
}

void Rout(battle::RegimentState& Regiment)
{
    Regiment.morale = 0.f;
    Regiment.cannot_rally = true;
}

void PlaceRoutedFormationAtExit(battle::World& World, battle::RegimentState& Regiment)
{
    if (!World.scenario.field_bounds)
        return;
    const auto Shape = battle::Footprint(Regiment);
    const auto Limit = battle::TerrainFieldInset(*World.scenario.field_bounds, Regiment.pose.yaw,
        Shape.depth_m * .5f, Shape.width_m * .5f);
    const float ExitY = FMath::Sign(Regiment.pose.position.y) * Limit.y;
    const auto Offset = battle::Vec3{0.f, ExitY - Regiment.pose.position.y, 0.f};
    Regiment.route.clear();
    Regiment.waypoint = 0;
    Regiment.retreat_waypoint.reset();
    Regiment.pose.position = Regiment.pose.position + Offset;
    for (auto& Slot : Regiment.slots)
        Slot.position = Slot.position + Offset;
    for (const auto Id : Regiment.units)
        if (auto* Unit = battle::FindUnit(World, Id))
        {
            Unit->pose.position = Unit->pose.position + Offset;
            Unit->slot.position = Unit->slot.position + Offset;
        }
}

battle::ScenarioObjective Zone(battle::Vec3 Point, float Radius)
{
    return {Point, Radius};
}

FText TutorialKey(const FKey& Key)
{
    if (Key == EKeys::LeftMouseButton)
        return LOCTEXT("LeftMouse", "ЛКМ");
    if (Key == EKeys::RightMouseButton)
        return LOCTEXT("RightMouse", "ПКМ");
    if (Key == EKeys::MiddleMouseButton)
        return LOCTEXT("MiddleMouse", "СКМ");
    return Key.GetDisplayName();
}

const battle::command::CommandNode* ControlledCommand(const battle::World& World, battle::command::Level Level)
{
    if (!World.controlled || !World.command_state)
        return nullptr;
    const auto Officer = std::ranges::find(World.officers, World.controlled, &battle::OfficerSpec::unit);
    if (Officer == World.officers.end())
        return nullptr;
    const auto& Nodes = World.command_state->hierarchy.nodes;
    const auto Node = std::ranges::find_if(Nodes, [&](const auto& Entry)
    { return Entry.team == 0 && Entry.level == Level && Entry.commander == Officer->id; });
    return Node == Nodes.end() ? nullptr : &*Node;
}
}

TConstArrayView<RegimentMissionTutorial::FLesson> RegimentMissionTutorial::Lessons()
{
    static const FLesson Catalogue[] = {
        { ERegimentTutorial::Infantry, LOCTEXT("Infantry", "Пехота и переправа"),
          LOCTEXT("InfantryDescription", "Возьмите полк из 30 человек, проведите его через мост и отработайте атаку и отход.") },
        { ERegimentTutorial::Cavalry, LOCTEXT("Cavalry", "Кавалерия и резерв"),
          LOCTEXT("CavalryDescription", "Возьмите конный полк с карты, обойдите противника и введите резервную пехоту.") },
        { ERegimentTutorial::Artillery, LOCTEXT("Artillery", "Артиллерийская батарея"),
          LOCTEXT("ArtilleryDescription", "Вручную наведите полевую пушку и поразите отряд вдалеке.") },
        { ERegimentTutorial::Command, LOCTEXT("Command", "Группа и армия"),
          LOCTEXT("CommandDescription", "Откройте панели группы и армии и передайте приказы нескольким полкам.") },
        { ERegimentTutorial::Mage, LOCTEXT("Mage", "Маг огня"),
          LOCTEXT("MageDescription", "Изучите книгу мага Медного Двора и поразите учебный отряд огненным шаром.") },
        { ERegimentTutorial::Dragon, LOCTEXT("Dragon", "Огненный дракон"),
          LOCTEXT("DragonDescription", "Взлетите на драконе, на малой высоте пролетите к отметке и поразите мишени огненным дыханием.") },
        { ERegimentTutorial::Heroism, LOCTEXT("Heroism", "Подвиг офицера"),
          LOCTEXT("HeroismDescription", "Античность. Поддержите соседний полк голосовым приказом и заслужите «Стену щитов».") },
        { ERegimentTutorial::Charge, LOCTEXT("Charge", "Натиск кавалерии"),
          LOCTEXT("ChargeDescription", "Вы командуете кирасирами. Научитесь набирать скорость для удара с разбега и собирать полк для нового захода.") },
    };
    return MakeArrayView(Catalogue);
}

bool RegimentMissionTutorial::Load(ERegimentTutorial Id, FMissionPreset& Out)
{
    const auto* Lesson = Lessons().FindByPredicate([Id](const auto& Entry) { return Entry.Id == Id; });
    const auto* Era = RegimentEraCatalog::Find(IsMagicLesson(Id) ? MagicalMedievalEraId :
        Id == ERegimentTutorial::Heroism ? TEXT("ancient") : TEXT("napoleonic"));
    if (!Lesson || !Era)
        return false;

    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, *Era);
    Preset.Tutorial = Id;
    Preset.Name = Lesson->Name.ToString();
    Preset.Briefing = Lesson->Description.ToString();
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.bDirectDeployment = true;
    for (auto& Entry : Preset.Roster)
        Entry.bEnabled = false;

    switch (Id)
    {
    case ERegimentTutorial::Infantry:
        Preset.Terrain = battle::MarchTerrain::River;
        Preset.Field = {260, 96};
        Place(Preset, Lead, {7, 20}, -22.f, BridgeY);
        Place(Preset, FirstEnemy, {9, 0}, 34.f, BridgeY);
        Place(Preset, SecondEnemy, {37, 0}, 65.f, BridgeY);
        break;
    case ERegimentTutorial::Charge:
    {
        Preset.Field = {120, 80};
        FMissionRosterEntry Horse{0, 0};
        Horse.bCavalry = true;
        Horse.MountedClass = ERegimentMountClass::Heavy;
        Horse.Mounted = 3;
        Horse.FormationFiles = Horse.Total();
        Place(Preset, Lead, Horse, -10.f, 0.f);
        FMissionRosterEntry Infantry{23, 0};
        Infantry.FormationFiles = Infantry.Total();
        Place(Preset, FirstEnemy, Infantry, 10.f, 0.f);
        break;
    }
    case ERegimentTutorial::Cavalry:
    {
        Preset.Field = {132, 96};
        FMissionRosterEntry Horse{0, 0};
        Horse.bCavalry = true;
        Horse.Mounted = 21;
        Place(Preset, Lead, Horse, -21.f, -16.f, 1);
        FMissionRosterEntry Infantry{12, 20};
        Infantry.FormationFiles = 5;
        Place(Preset, Reserve, Infantry, -28.f, 0.f, 2);
        Place(Preset, FirstEnemy, {36, 0}, 10.f, 0.f);
        Place(Preset, SecondEnemy, {25, 0}, 33.f, 12.f);
        break;
    }
    case ERegimentTutorial::Artillery:
    {
        Preset.Field = {240, 90};
        FMissionRosterEntry Battery{0, 0};
        Battery.Platform = battle::BattlePlatform::FieldGun;
        Battery.PlatformCount = 1;
        Place(Preset, Lead, Battery, -60.f, 0.f);
        Place(Preset, FirstEnemy, {54, 0}, 50.f, 0.f);
        break;
    }
    case ERegimentTutorial::Command:
        Preset.Field = {216, 150};
        for (int32 Team = 0; Team < 2; ++Team)
            for (int32 Slot = 0; Slot < MissionRegimentsPerTeam; ++Slot)
            {
                const int32 Group = Slot / 2 + 1;
                const float Side = Team == 0 ? -1.f : 1.f;
                const int32 Index = MissionRosterIndex(Team, Slot);
                Place(Preset, {uint64(Index + 1)}, {38, 20}, Side * (63.f + 12.f * (Slot % 2)),
                    float(Group - 2) * 37.f, Group);
            }
        break;
    case ERegimentTutorial::Heroism:
        Preset.Field = {120, 80};
        Preset.bRegimentTactics = true;
        Place(Preset, Lead, {16, 0}, -20.f, 0.f);
        Place(Preset, Reserve, {16, 0}, -20.f, 12.f);
        Place(Preset, FirstEnemy, {16, 0}, 35.f, 0.f);
        break;
    case ERegimentTutorial::Mage:
        Preset.Era.BlueFaction = Preset.Era.OrangeFaction = TEXT("humans");
        Preset.Field = {96, 72};
        Preset.Individuals[0][0] = {EMissionIndividualKind::Fire, false, -15.f, 0.f};
        Place(Preset, Lead, {8, 0}, -25.f, -22.f);
        Place(Preset, FirstEnemy, {16, 0}, 9.f, 0.f);
        break;
    case ERegimentTutorial::Dragon:
    {
        Preset.Era.BlueFaction = Preset.Era.OrangeFaction = TEXT("humans");
        Preset.Field = {96, 72};
        FMissionRosterEntry Dragon{1, 0};
        Dragon.InfantryProfile = TEXT("fire_dragon");
        Place(Preset, Lead, Dragon, -22.f, 0.f);
        Place(Preset, FirstEnemy, {16, 0}, 5.f, 0.f);
        break;
    }
    case ERegimentTutorial::None:
        return false;
    }
    Out = MoveTemp(Preset);
    return true;
}

void RegimentMissionTutorial::PrepareScenario(ERegimentTutorial Id, battle::Scenario& Scenario)
{
    if (Id == ERegimentTutorial::None || Id == ERegimentTutorial::Command)
        return;
    if (Scenario.command_setup)
        Scenario.command_setup->missions.clear();
    if (Id == ERegimentTutorial::Infantry)
    {
        Rename(Scenario, Lead, LOCTEXT("TrainingInfantry", "Учебный пехотный полк"));
        Rename(Scenario, FirstEnemy, LOCTEXT("PracticeTargets", "Мишени · учебный отряд"));
        for (auto& Regiment : Scenario.regiments)
            if (Regiment.id == FirstEnemy)
            {
                Regiment.formation.columns = uint32(std::ranges::count(Scenario.units, FirstEnemy, &battle::UnitSpec::regiment));
                Regiment.formation.spacing_m = 1.65f;
            }
        Rename(Scenario, SecondEnemy, LOCTEXT("OpposingInfantry", "Полк противника"));
    }
    else if (Id == ERegimentTutorial::Charge)
    {
        Rename(Scenario, Lead, LOCTEXT("ChargeHorse", "Кирасиры"));
        Rename(Scenario, FirstEnemy, LOCTEXT("ChargeTargets", "Учебная шеренга"));
        // Practice targets must survive ordinary melee long enough to retry a short approach.
        for (auto& Unit : Scenario.units)
            if (Unit.regiment == FirstEnemy)
                Unit.health = 1000.f;
    }
    else if (Id == ERegimentTutorial::Cavalry)
    {
        Rename(Scenario, Lead, LOCTEXT("TrainingCavalry", "Учебный кавалерийский полк"));
        Rename(Scenario, Reserve, LOCTEXT("TrainingReserve", "Пехотный резерв"));
    }
    else if (Id == ERegimentTutorial::Artillery)
        Rename(Scenario, Lead, LOCTEXT("TrainingBattery", "Учебная полевая батарея"));
    else if (Id == ERegimentTutorial::Heroism)
    {
        Scenario.rules.local_player_signals = true;
        Rename(Scenario, Lead, LOCTEXT("TrainingShields", "Первый полк"));
        Rename(Scenario, Reserve, LOCTEXT("TrainingSupport", "Соседний полк"));
        for (auto& Regiment : Scenario.regiments)
            if (Regiment.id == Lead || Regiment.id == Reserve)
            {
                Regiment.initial_morale = .65f;
                Regiment.formation.spacing_m = 1.2f;
                Regiment.formation.columns = 5;
            }
    }
    else if (IsMagicLesson(Id))
    {
        Scenario.rules.automatic_magic = false;
        for (auto& Officer : Scenario.officers)
            if (Officer.unit != TrainingMage)
                Officer.magic_school = battle::MagicSchool::None;
        if (Id == ERegimentTutorial::Dragon)
            Rename(Scenario, Lead, LOCTEXT("TrainingDragon", "Огненный дракон"));
        Rename(Scenario, FirstEnemy, LOCTEXT("MagicPracticeTargets", "Учебные мишени"));
        for (auto& Unit : Scenario.units)
            if (Unit.regiment == FirstEnemy)
            {
                if (!Unit.d20)
                    Unit.d20.emplace();
                Unit.d20->magic_resistance = 0;
            }
    }
}

FRegimentTutorialProgress::FRegimentTutorialProgress(ERegimentTutorial Id, battle::World& World)
    : Lesson(Id), Step(EStep::InfantryMove)
{
    switch (Lesson)
    {
    case ERegimentTutorial::Infantry:
        if (auto* Targets = battle::FindRegiment(World, FirstEnemy))
            Targets->manual_frontage = true;
        SetGunSafety(World, Lead, true);
        break;
    case ERegimentTutorial::Charge:
        Step = EStep::ChargeAim;
        if (auto* Targets = battle::FindRegiment(World, FirstEnemy))
        {
            Targets->manual_frontage = true;
            TargetZone = Zone(Targets->pose.position, 2.f);
        }
        if (auto* Horse = battle::FindRegiment(World, Lead))
            Horse->rally_point = Horse->pose.position;
        break;
    case ERegimentTutorial::Cavalry:
        Step = EStep::CavalryPossess;
        SetGunSafety(World, Reserve, true);
        if (auto* Infantry = battle::FindRegiment(World, Reserve))
            Infantry->manual_frontage = true;
        break;
    case ERegimentTutorial::Artillery:
        Step = EStep::ArtilleryEnter;
        SetGunSafety(World, Lead, true);
        UpdateArtillery(World, {}, {});
        break;
    case ERegimentTutorial::Command:
        Step = EStep::GroupPossess;
        return;
    case ERegimentTutorial::Heroism:
        Step = EStep::HeroPresence;
        break;
    case ERegimentTutorial::Mage:
        Step = EStep::MagePossess;
        break;
    case ERegimentTutorial::Dragon:
        Step = EStep::DragonPossess;
        if (auto* Mount = battle::FindRegiment(World, Lead))
            Mount->manual_flight_control = true;
        break;
    case ERegimentTutorial::None:
        return;
    }
    // Hold permits attacks, even by figures that are still hidden or drawn as boards.
    for (auto& Unit : World.units)
        if (IsMagicLesson(Lesson) || battle::UnitTeam(World, Unit) != 0)
            SetExerciseWeapons(Unit, World.tick, false);
    for (const auto& Regiment : World.regiments)
        HoldExercisePosition(World, Regiment);
}

bool FRegimentTutorialProgress::StartsPossessed() const
{
    return Lesson == ERegimentTutorial::Charge || Lesson == ERegimentTutorial::Infantry || Lesson == ERegimentTutorial::Artillery ||
        Lesson == ERegimentTutorial::Mage || Lesson == ERegimentTutorial::Heroism;
}

bool FRegimentTutorialProgress::AwaitsReserveRelease(battle::RegimentId Regiment) const
{
    return Lesson == ERegimentTutorial::Cavalry && Regiment == Reserve && Step < EStep::ReservePossess;
}

bool FRegimentTutorialProgress::HidesRegiment(battle::RegimentId Regiment) const
{
    return Lesson == ERegimentTutorial::Infantry && Regiment == SecondEnemy && Step < EStep::InfantryAttack;
}

void FRegimentTutorialProgress::Advance(EStep Next, const battle::World& World)
{
    Step = Next;
    StepStarted = World.tick;
    TargetZone.reset();
    StartLocation.reset();
}

void FRegimentTutorialProgress::Finish(battle::World& World)
{
    Result = LOCTEXT("Completed", "Урок пройден.");
    TargetZone.reset();
    World.outcome = battle::BattleOutcome::Victory;
    World.winner_team = 0;
}

void FRegimentTutorialProgress::Fail(battle::World& World)
{
    Result = LOCTEXT("Interrupted", "Урок прерван. Нажмите «Сначала», чтобы повторить упражнение.");
    TargetZone.reset();
    World.outcome = battle::BattleOutcome::Victory;
    World.winner_team = 1;
}

void FRegimentTutorialProgress::Update(battle::World& World, bool bOfficerCommandsOpen,
    battle::UnitId Station, std::span<const battle::CommandEnvelope> Commands)
{
    if (!Result.IsEmpty())
        return;
    if (AwaitingReport())
    {
        // Only a new release command after the effect counts. Death, changing control,
        // a spell resolving on the map or a held attack must not dismiss the explanation.
        bAway = !World.controlled;
        if (bAway && World.tick > StepStarted && std::ranges::any_of(Commands, [](const auto& Entry)
            { return Entry.command.kind == battle::CommandKind::ReleaseControl; }))
            Finish(World);
    }
    else switch (Lesson)
    {
    case ERegimentTutorial::Infantry: UpdateInfantry(World); break;
    case ERegimentTutorial::Charge: UpdateCharge(World); break;
    case ERegimentTutorial::Cavalry: UpdateCavalry(World); break;
    case ERegimentTutorial::Artillery: UpdateArtillery(World, Station, Commands); break;
    case ERegimentTutorial::Command: UpdateCommand(World, bOfficerCommandsOpen); break;
    case ERegimentTutorial::Mage: UpdateMage(World); break;
    case ERegimentTutorial::Dragon: UpdateDragon(World); break;
    case ERegimentTutorial::Heroism: UpdateHeroism(World, bOfficerCommandsOpen); break;
    case ERegimentTutorial::None: return;
    }
    if (!Result.IsEmpty() || World.outcome == battle::BattleOutcome::Running)
        return;

    // The last target may flee on the impact tick or while the player reads the result.
    // Keep accepting commands until the player acknowledges this successful exercise.
    if (IsMagicLesson(Lesson) && AwaitingReport() &&
        World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0)
        World.outcome = battle::BattleOutcome::Running;
    else
        Fail(World);
}

void FRegimentTutorialProgress::UpdateInfantry(battle::World& World)
{
    const auto* Officer = ControlledOfficer(World, Lead);
    auto* Infantry = battle::FindRegiment(World, Lead);
    auto* Targets = battle::FindRegiment(World, FirstEnemy);
    const auto* Opponent = battle::FindRegiment(World, SecondEnemy);
    if (!Officer || !Infantry || !Targets || !Opponent)
        return;

    const auto PlayerWithdrew = [&]
    {
        return HasPlayerOrder(*Infantry, StepStarted, battle::OrderType::FallBack) ||
            HasPlayerOrder(*Infantry, StepStarted, battle::OrderType::Withdraw);
    };
    switch (Step)
    {
    case EStep::InfantryMove:
        if (!StartLocation)
            StartLocation = Officer->pose.position;
        if (battle::Distance(*StartLocation, Officer->pose.position) >= 2.f)
            Advance(EStep::InfantryFollow, World);
        break;
    case EStep::InfantryFollow:
        if (Infantry->following_officer == Officer->id)
            Advance(EStep::InfantryColumn, World);
        break;
    case EStep::InfantryColumn:
        if (Infantry->manual_frontage && !battle::IsLinearFiringLine(*Infantry))
        {
            Advance(EStep::InfantryCross, World);
            TargetZone = Zone(BridgeEntry, 1.f);
        }
        break;
    case EStep::InfantryCross:
    {
        if (TargetZone->center == BridgeEntry &&
            FMath::Abs(Officer->pose.position.x - BridgeEntry.x) <= 1.f &&
            FMath::Abs(Officer->pose.position.y - BridgeY) <= .45f)
            TargetZone = Zone(BridgeExit, 3.5f);

        int32 Across = 0;
        for (const auto Id : Infantry->units)
        {
            const auto* Soldier = battle::FindUnit(World, Id);
            if (!Soldier || !Soldier->alive || Soldier->control != battle::ControlMode::FormationControlled)
                continue;
            const auto Position = Soldier->pose.position;
            if (Position.x <= -FarBank)
                CrossedBridge.Remove(Id.value);
            else if (FMath::Abs(Position.x) <= .8f && FMath::Abs(Position.y - BridgeY) <= BridgeWidth)
                CrossedBridge.Add(Id.value);
            if (Position.x >= FarBank && CrossedBridge.Contains(Id.value))
                ++Across;
        }
        if (Infantry->pose.position.x >= 13.f && uint64(Across * 2) >= Infantry->initial_count)
            Advance(EStep::InfantryLine, World);
        break;
    }
    case EStep::InfantryLine:
        if (battle::IsLinearFiringLine(*Infantry) && Infantry->manual_frontage && !battle::IsDeploying(World, *Infantry))
        {
            Advance(EStep::InfantryFront, World);
            bFollowing = Infantry->following_officer == Officer->id;
            TargetZone = Zone(battle::RankCommandPost(*Infantry, battle::RegimentFollowPosition::FrontRank).position, 1.f);
        }
        break;
    case EStep::InfantryFront:
    case EStep::InfantryRear:
    {
        using Position = battle::RegimentFollowPosition;
        const auto Rank = Step == EStep::InfantryFront ? Position::FrontRank : Position::RearRank;
        bFollowing = Infantry->following_officer == Officer->id && Infantry->follow_position != Rank;
        TargetZone = Zone(battle::RankCommandPost(*Infantry, Rank).position, 1.f);
        if (Infantry->follow_position == Rank && battle::ReadyCommandRankRegiment(World) == Infantry)
        {
            if (Rank == Position::FrontRank)
                Advance(EStep::InfantryRear, World);
            else
            {
                Advance(EStep::InfantryShoot, World);
                TargetZone = Zone(Targets->pose.position, 3.f);
            }
        }
        break;
    }
    case EStep::InfantryShoot:
        if (HasPlayerOrder(*Infantry, StepStarted, battle::OrderType::Hold))
            SetGunSafety(World, Lead, false);
        if (std::ranges::any_of(World.events, [&](const auto& Event)
            { return Event.kind == battle::EventKind::Hit && FiredOn(World, Event, Lead, FirstEnemy, true); }))
        {
            SetGunSafety(World, Lead, true);
            Rout(*Targets);
            PlaceRoutedFormationAtExit(World, *Targets);
            battle::Order Approach;
            Approach.recipient = Opponent->id;
            Approach.type = battle::OrderType::MoveTo;
            Approach.point = {39.f, BridgeY, 0.f};
            Approach.facing = Opponent->pose.yaw;
            Approach.created_tick = Approach.delivery_tick = World.tick;
            Approach.priority = battle::PlayerOrderPriority + 1;
            Approach.player_direct = true;
            Approach.pace = battle::MovementPace::March;
            battle::SubmitOrder(World, Approach);
            Advance(EStep::InfantryEnemyApproaches, World);
        }
        break;
    case EStep::InfantryEnemyApproaches:
        if (battle::Distance(Opponent->pose.position, Infantry->pose.position) < 42.f ||
            World.tick - StepStarted >= 6 * FRegimentBattlePlayback::StepsPerSecond)
        {
            Advance(EStep::InfantryAttack, World);
            TargetZone = Zone(Opponent->pose.position, 4.f);
        }
        break;
    case EStep::InfantryAttack:
        if (Opponent->units.empty())
            return;
        TargetZone = Zone(Opponent->pose.position, 4.f);
        if (HasPlayerOrder(*Infantry, StepStarted, battle::OrderType::MeleeAssault) &&
            Infantry->order->target_regiment == SecondEnemy &&
            std::ranges::any_of(World.events, [&](const auto& Event)
            { return Event.kind == battle::EventKind::Hit && FiredOn(World, Event, Lead, SecondEnemy, false); }))
        {
            SetGunSafety(World, Lead, false);
            Advance(EStep::InfantryWithdraw, World);
            StartLocation = Infantry->pose.position;
            // The officer can approach the rank facing either way. Retreat towards the bridge.
            auto Fallback = *StartLocation - battle::Vec3{9.f, 0.f, 0.f};
            Fallback.x = FMath::Max(10.f, Fallback.x);
            // An engaged regiment falls back to its rally point when the player presses 5.
            Infantry->rally_point = Fallback;
            TargetZone = Zone(Fallback, 3.f);
        }
        break;
    case EStep::InfantryWithdraw:
        if (PlayerWithdrew() && StartLocation && battle::Distance(*StartLocation, Infantry->pose.position) >= 2.f)
            Finish(World);
        break;
    default: break;
    }
}

void FRegimentTutorialProgress::UpdateCharge(battle::World& World)
{
    const auto* Horse = battle::FindRegiment(World, Lead);
    const auto* Target = battle::FindRegiment(World, FirstEnemy);
    if (!Horse || !Target || Horse->units.empty() || Target->units.empty())
    {
        Fail(World);
        return;
    }
    bAway = !ControlledOfficer(World, Lead);
    const bool bWithdraw = HasPlayerOrder(*Horse, 0, battle::OrderType::Withdraw) ||
        HasPlayerOrder(*Horse, 0, battle::OrderType::FallBack);
    const float Distance = battle::Distance(Horse->pose.position, Target->pose.position);
    if (Step == EStep::ChargeWithdraw)
    {
        if (bWithdraw && !Horse->melee_engaged && Horse->cavalry_phase == battle::CavalryPhase::None &&
            Distance >= 10.f)
            Advance(EStep::ChargeReview, World);
        return;
    }

    const bool bAttack = HasPlayerOrder(*Horse, 0, battle::OrderType::MeleeAssault) &&
        Horse->order->target_regiment == FirstEnemy;
    const auto* Rider = battle::FindUnit(World, Horse->units.front());
    const bool bPace = Rider && bAttack && Horse->cavalry_target == FirstEnemy &&
        Horse->charge_runup_m >= battle::HorseCavalryTuning(*Rider).charge_runup_m;
    if (bPace && Horse->cavalry_phase == battle::CavalryPhase::Impact &&
        std::ranges::any_of(World.events, [&](const auto& Event)
        {
            return Event.kind == battle::EventKind::CavalryImpact && Event.tick == World.tick &&
                Event.source != World.controlled && FiredOn(World, Event, Lead, FirstEnemy, false);
        }))
    {
        Advance(EStep::ChargeWithdraw, World);
        TargetZone = Zone(Horse->rally_point, 3.f);
        return;
    }

    // A long withdrawal turns the horses away from the target. For a retry, use a real
    // hold-and-face order at the start line so the new run never starts backwards.
    const auto Bearing = Target->pose.position - Horse->pose.position;
    if (bWithdraw && !Horse->melee_engaged && Distance >= 15.f && !Horse->panic)
        HoldExercisePosition(World, *Horse, battle::PlayerOrderPriority, std::atan2(Bearing.y, Bearing.x));
    bChargeTurning = !bAttack && Distance >= 12.f &&
        battle::Dot(Bearing, battle::Forward(Horse->pose.yaw)) < .999f * Distance;
    bMissed = !bPace && (Horse->melee_engaged || (Distance < 12.f && !bAttack));
    const auto Next = bAttack && !bMissed ? EStep::ChargeRun : EStep::ChargeAim;
    if (Step != Next)
        Advance(Next, World);
    TargetZone = Zone(bMissed ? Horse->rally_point : Target->pose.position, 2.f);
}

void FRegimentTutorialProgress::UpdateCavalry(battle::World& World)
{
    auto* Horse = battle::FindRegiment(World, Lead);
    const auto* Infantry = battle::FindRegiment(World, Reserve);
    const auto* Opponent = battle::FindRegiment(World, FirstEnemy);
    if (!Horse || !Infantry || !Opponent)
        return;
    if (Horse->units.empty())
    {
        if (Step < EStep::CavalryWithdraw)
        {
            Fail(World);
            return;
        }
        if (Step < EStep::ReservePossess)
            Advance(EStep::ReservePossess, World);
    }

    switch (Step)
    {
    case EStep::CavalryPossess:
        if (ControlledOfficer(World, Lead))
        {
            Advance(EStep::CavalryFlank, World);
            TargetZone = Zone(Opponent->pose.position + battle::Right(Opponent->pose.yaw) * 28.f, 4.f);
        }
        break;
    case EStep::CavalryFlank:
        if (battle::Distance(Horse->pose.position, TargetZone->center) <= TargetZone->radius_m)
        {
            Advance(EStep::CavalryFlankAttack, World);
            TargetZone = Zone(Opponent->pose.position, 4.f);
        }
        break;
    case EStep::CavalryFlankAttack:
    {
        const bool bAttack = HasPlayerOrder(*Horse, StepStarted, battle::OrderType::MeleeAssault) &&
            Horse->order->target_regiment == FirstEnemy;
        const auto Bearing = Horse->pose.position - Opponent->pose.position;
        if (!bAttack)
            StartLocation.reset();
        else if (!StartLocation &&
            FMath::Abs(battle::Dot(Bearing, battle::Forward(Opponent->pose.yaw))) <= .5f * battle::Length(Bearing))
            StartLocation = Horse->pose.position;
        if (StartLocation && battle::Distance(*StartLocation, Horse->pose.position) >= 2.5f)
        {
            // End the first run-up before the ranks meet so the next route can peel away.
            HoldExercisePosition(World, *Horse, battle::PlayerOrderPriority);
            Advance(EStep::CavalryRear, World);
            TargetZone = Zone(Opponent->pose.position - battle::Forward(Opponent->pose.yaw) * 26.f +
                battle::Right(Opponent->pose.yaw) * 8.f, 4.f);
        }
        break;
    }
    case EStep::CavalryRear:
        if (battle::Distance(Horse->pose.position, TargetZone->center) <= TargetZone->radius_m)
        {
            Advance(EStep::CavalryAttack, World);
            TargetZone = Zone(Opponent->pose.position, 4.f);
        }
        break;
    case EStep::CavalryAttack:
    {
        const bool bAttack = HasPlayerOrder(*Horse, StepStarted, battle::OrderType::MeleeAssault) &&
            Horse->order->target_regiment == FirstEnemy;
        const auto Bearing = Horse->pose.position - Opponent->pose.position;
        bRearAttackOrdered |= bAttack &&
            battle::Dot(Bearing, battle::Forward(Opponent->pose.yaw)) <= -.45f * battle::Length(Bearing);
        if (bAttack && std::ranges::any_of(World.events, [&](const auto& Event)
        {
            return Event.kind == battle::EventKind::AttackLaunched && FiredOn(World, Event, Lead, FirstEnemy, false) &&
                (bRearAttackOrdered || Event.aspect == battle::AttackAspect::Rear);
        }))
        {
            Advance(EStep::CavalryWithdraw, World);
            StartLocation = Horse->pose.position;
            TargetZone = Zone(*StartLocation - battle::Forward(Horse->pose.yaw) * 12.f, 4.f);
        }
        break;
    }
    case EStep::CavalryWithdraw:
        if ((HasPlayerOrder(*Horse, StepStarted, battle::OrderType::FallBack) ||
             HasPlayerOrder(*Horse, StepStarted, battle::OrderType::Withdraw)) &&
             StartLocation && battle::Distance(*StartLocation, Horse->pose.position) >= 3.f)
        {
            Rout(*Horse);
            Advance(EStep::CavalryLoss, World);
        }
        break;
    case EStep::CavalryLoss:
        // A routed exercise unit normally runs off the field. If its native route
        // stalls, put it at the exit and let BattleCore remove it on the next tick.
        if (Horse->panic && World.tick - StepStarted >= 30 * FRegimentBattlePlayback::StepsPerSecond)
            PlaceRoutedFormationAtExit(World, *Horse);
        break;
    case EStep::ReservePossess:
        if (ControlledOfficer(World, Reserve))
            Advance(EStep::ReserveLine, World);
        break;
    case EStep::ReserveLine:
        if (Infantry->manual_frontage && battle::IsLinearFiringLine(*Infantry) && !battle::IsDeploying(World, *Infantry))
        {
            Advance(EStep::ReserveShoot, World);
            const auto* Target = Opponent->units.empty() ? battle::FindRegiment(World, SecondEnemy) : Opponent;
            if (Target)
                TargetZone = Zone(Target->pose.position, 4.f);
        }
        break;
    case EStep::ReserveShoot:
        if (HasPlayerOrder(*Infantry, StepStarted, battle::OrderType::Hold))
            SetGunSafety(World, Reserve, false);
        if (std::ranges::any_of(World.events, [&](const auto& Event)
            {
                return Event.kind == battle::EventKind::AttackLaunched &&
                    (FiredOn(World, Event, Reserve, FirstEnemy, true) || FiredOn(World, Event, Reserve, SecondEnemy, true));
            }))
            Finish(World);
        break;
    default: break;
    }
}

void FRegimentTutorialProgress::UpdateArtillery(battle::World& World, battle::UnitId Station,
    std::span<const battle::CommandEnvelope> Commands)
{
    const auto Gun = std::ranges::find_if(World.units, [](const auto& Unit)
    { return Unit.alive && Unit.regiment == Lead && Unit.platform == battle::BattlePlatform::FieldGun; });
    const auto* Targets = battle::FindRegiment(World, FirstEnemy);
    if (Gun == World.units.end() || !Targets)
    {
        Fail(World);
        return;
    }
    const auto* Officer = ControlledOfficer(World, Lead);
    // The core suppresses automatic fire while the officer is possessed.
    SetGunSafety(World, Lead, !Officer);
    const bool bOperating = Officer && Station == Gun->id;
    const auto Next = bOperating ? EStep::ArtilleryShoot : EStep::ArtilleryEnter;
    if (Step != Next)
        Advance(Next, World);
    TargetZone = bOperating ? Zone(Targets->pose.position, 4.f) : Zone(Gun->pose.position, 2.f);
    for (const auto& Event : World.events)
    {
        // Misses carry the resolution reason. The cause still names the original launch.
        if (Event.kind == battle::EventKind::Miss)
        {
            ArtilleryLaunches.Remove(Event.cause.value);
            continue;
        }
        if (!FiredOn(World, Event, Lead, FirstEnemy, true) || Event.reason != battle::FieldGunRoundShotReason)
            continue;
        if (Event.kind == battle::EventKind::AttackLaunched && bOperating && Event.source == Station &&
            std::ranges::any_of(Commands, [&](const auto& Packet)
            {
                const auto& Action = Packet.command;
                return Action.kind == battle::CommandKind::FireFieldGun && Action.unit == Officer->id &&
                    Action.order.target_unit == Station && Action.target == Event.target;
            }))
        {
            const auto* Target = battle::FindUnit(World, Event.target);
            if (battle::Distance(Gun->pose.position, Target->pose.position) >= LongShotDistance)
                ArtilleryLaunches.Add(Event.id.value);
        }
        else if (Event.kind == battle::EventKind::Hit && ArtilleryLaunches.Contains(Event.cause.value))
            Finish(World);
    }
    if (!Gun->ammunition_remaining && ArtilleryLaunches.IsEmpty() && Result.IsEmpty())
        Gun->ammunition_remaining = Gun->ammunition;
}

void FRegimentTutorialProgress::UpdateCommand(battle::World& World, bool bOfficerCommandsOpen)
{
    using namespace battle::command;
    const auto* Group = ControlledCommand(World, Level::Group);
    const auto* Army = ControlledCommand(World, Level::Army);
    switch (Step)
    {
    case EStep::GroupPossess:
        if (Group)
            Advance(EStep::GroupPanel, World);
        break;
    case EStep::GroupPanel:
        if (Group && bOfficerCommandsOpen)
            Advance(EStep::GroupOrder, World);
        break;
    case EStep::GroupOrder:
        if (Group && std::ranges::any_of(Group->children, [&](const auto Child)
        {
            const auto* Regiment = battle::FindRegiment(World, {Child.value});
            return Regiment && HasPlayerOrder(*Regiment, StepStarted, battle::OrderType::Hold) &&
                Regiment->order->issuer == Group->commander;
        }))
            Advance(EStep::ArmyPossess, World);
        break;
    case EStep::ArmyPossess:
        if (Army)
            Advance(EStep::ArmyPanel, World);
        break;
    case EStep::ArmyPanel:
        if (Army && bOfficerCommandsOpen)
            Advance(EStep::ArmyOrder, World);
        break;
    case EStep::ArmyOrder:
        if (Army && std::ranges::any_of(World.command_state->communications.messages, [&](const auto& Message)
        {
            const auto* Task = std::get_if<CommandTask>(&Message.payload);
            return Task && Task->author == Army->commander && Task->created_tick >= StepStarted &&
                Task->priority == battle::PlayerOrderPriority && Task->action == TaskKind::HoldArea &&
                Message.status == DeliveryStatus::Delivered;
        }))
            Finish(World);
        break;
    default: break;
    }
}

void FRegimentTutorialProgress::UpdateMage(battle::World& World)
{
    const auto* Mage = battle::FindUnit(World, TrainingMage);
    const auto* Targets = battle::FindRegiment(World, FirstEnemy);
    if (!Mage || !Mage->alive || !Targets)
    {
        Fail(World);
        return;
    }

    if (Step == EStep::MagePossess && World.controlled == TrainingMage)
    {
        Advance(EStep::MageCast, World);
        TargetZone = Zone(Targets->pose.position, 4.f);
    }
    if (Step != EStep::MageCast)
        return;

    // Fireball needs a controlled caster through resolution. Leaving during
    // windup cancels the cast and allows a fresh attempt after re-entry.
    const auto Cast = std::ranges::find(World.magic_casts, TrainingMage, &battle::MagicCastState::caster);
    if (World.controlled == TrainingMage && Cast != World.magic_casts.end() &&
        Cast->spell == battle::SpellKind::FireBolt && Cast->target == FirstEnemy &&
        std::ranges::any_of(World.events, [this](const auto& Event)
        {
            return Event.kind == battle::EventKind::SpellResolved && Event.tick >= StepStarted &&
                Event.source == TrainingMage && Event.regiment == FirstEnemy && Event.hit;
        }))
    {
        Advance(EStep::MageReview, World);
    }
    else if (Targets->units.empty() || Targets->panic)
    {
        Fail(World);
    }
    else if (World.controlled != TrainingMage && (Cast == World.magic_casts.end() || !Cast->due_tick))
    {
        bMissed = std::ranges::any_of(World.events, [](const auto& Event)
        { return Event.kind == battle::EventKind::SpellResolved && Event.source == TrainingMage && !Event.hit; });
        Advance(EStep::MagePossess, World);
    }
}

void FRegimentTutorialProgress::UpdateDragon(battle::World& World)
{
    const auto* Mount = battle::FindRegiment(World, Lead);
    const auto* Targets = battle::FindRegiment(World, FirstEnemy);
    auto* Dragon = Mount && !Mount->units.empty() ? battle::FindUnit(World, Mount->units.front()) : nullptr;
    if (!Dragon || !Dragon->alive || !Dragon->dragon_body_wound_limit || !Targets)
    {
        Fail(World);
        return;
    }

    const bool bControlled = World.controlled == Dragon->id;
    // Do not let a premature breath rout the exercise targets before the attack stage.
    SetExerciseWeapons(*Dragon, World.tick, bControlled && Step == EStep::DragonAttack);
    if (!bControlled)
    {
        Breath = {};
        bMissed = false;
        if (Step != EStep::DragonPossess)
            Advance(EStep::DragonPossess, World);
        return;
    }

    const auto Position = Dragon->pose.position;
    const auto Low = battle::FlightHeight(battle::FlightAltitude::Low);
    bTooHigh = Position.z > Low + .05f;
    bOnGround = Position.z < Low - .05f;
    const bool bFlying = !bTooHigh && !bOnGround;
    switch (Step)
    {
    case EStep::DragonPossess:
        Advance(EStep::DragonClimb, World);
        break;
    case EStep::DragonClimb:
        if (bFlying)
        {
            Advance(EStep::DragonFly, World);
            StartLocation = Position;
            TargetZone = Zone(DragonFlightPoint, DragonFlightRadius);
        }
        break;
    case EStep::DragonFly:
        if (bFlying && StartLocation &&
            std::hypot(Position.x - StartLocation->x, Position.y - StartLocation->y) >= 2.f &&
            std::hypot(Position.x - DragonFlightPoint.x, Position.y - DragonFlightPoint.y) <= DragonFlightRadius)
        {
            Advance(EStep::DragonAttack, World);
            SetExerciseWeapons(*Dragon, World.tick, true);
            TargetZone = Zone(Targets->pose.position, 4.f);
        }
        break;
    case EStep::DragonAttack:
        for (const auto& Event : World.events)
        {
            if (Event.tick < StepStarted || Event.source != Dragon->id || !Event.projectile)
                continue;
            if (Event.kind == battle::EventKind::AttackLaunched && Event.id &&
                FiredOn(World, Event, Lead, FirstEnemy, true))
            {
                Breath = Event.id;
                bMissed = false;
            }
            if (Breath && Event.cause == Breath && Event.kind == battle::EventKind::Hit && Event.amount > 0.f &&
                FiredOn(World, Event, Lead, FirstEnemy, true))
            {
                SetExerciseWeapons(*Dragon, World.tick, false);
                Advance(EStep::DragonReview, World);
                return;
            }
        }
        // A breath can hit several figures. Examine all impacts before declaring a miss.
        if (Breath && std::ranges::find(World.attacks, Breath, &battle::PendingAttack::id) == World.attacks.end())
        {
            Breath = {};
            bMissed = true;
        }
        if (!Breath && (!Dragon->ammunition_remaining || Targets->units.empty() || Targets->panic))
            Fail(World);
        break;
    default: break;
    }
}

void FRegimentTutorialProgress::UpdateHeroism(battle::World& World, bool bOfficerCommandsOpen)
{
    const auto* Officer = ControlledOfficer(World, Lead);
    const auto* Line = battle::FindRegiment(World, Lead);
    const auto* Ally = battle::FindRegiment(World, Reserve);
    if (!Line || !Ally || Line->units.empty() || Ally->units.empty())
    {
        Fail(World);
        return;
    }
    bAway = !Officer || battle::InspectOfficerPresence(World, Lead, false).influence <= 0.f;
    if (bAway)
    {
        if (Step != EStep::HeroPresence)
            Advance(EStep::HeroPresence, World);
        return;
    }
    using Order = battle::OfficerOrderAction;
    const auto& Active = Line->officer_order;
    const bool bHolding = Active.issuer == Officer->id && Active.action == Order::HoldFormation &&
        Active.active_until > World.tick;
    if (Step == EStep::HeroPresence && bOfficerCommandsOpen)
        Advance(EStep::HeroOrder, World);
    if (Step == EStep::HeroOrder && bHolding && std::ranges::any_of(World.events, [&](const auto& Event)
        {
            return Event.kind == battle::EventKind::OfficerOrder && Event.tick >= StepStarted &&
                Event.source == Officer->id && Event.regiment == Lead && Event.officer_order == Order::HoldFormation;
        }))
        Advance(EStep::HeroHold, World);
    if (Step != EStep::HeroHold)
        return;
    if (!bHolding)
        Advance(EStep::HeroOrder, World);
    else if (Line->hero.push_until > World.tick && Ally->hero.push_until > World.tick &&
        std::ranges::any_of(World.events, [&](const auto& Event)
        {
            return Event.kind == battle::EventKind::HeroicDeed && Event.tick > StepStarted && Event.tick == World.tick &&
                Event.deed == battle::HeroicDeed::ShieldLine && Event.source == Officer->id &&
                Event.regiment == Reserve && Event.amount > 0.f;
        }))
        Advance(EStep::HeroReview, World);
}

FText FRegimentTutorialProgress::Status() const
{
    const auto* Info = RegimentMissionTutorial::Lessons().FindByPredicate(
        [this](const auto& Entry) { return Entry.Id == Lesson; });
    if (!Info)
        return FText::GetEmpty();
    if (!Result.IsEmpty())
        return FText::Format(LOCTEXT("LessonResult", "{0}\n{1}"), Info->Name, Result);
    const auto Index = int32(Step);
    EStep First = EStep::InfantryMove;
    EStep Last = EStep::InfantryWithdraw;
    switch (Lesson)
    {
    case ERegimentTutorial::Charge: First = EStep::ChargeAim; Last = EStep::ChargeReview; break;
    case ERegimentTutorial::Cavalry: First = EStep::CavalryPossess; Last = EStep::ReserveShoot; break;
    case ERegimentTutorial::Artillery: First = EStep::ArtilleryEnter; Last = EStep::ArtilleryShoot; break;
    case ERegimentTutorial::Command: First = EStep::GroupPossess; Last = EStep::ArmyOrder; break;
    case ERegimentTutorial::Mage: First = EStep::MagePossess; Last = EStep::MageReview; break;
    case ERegimentTutorial::Dragon: First = EStep::DragonPossess; Last = EStep::DragonReview; break;
    case ERegimentTutorial::Heroism: First = EStep::HeroPresence; Last = EStep::HeroReview; break;
    default: break;
    }
    return FText::Format(LOCTEXT("LessonProgress", "{0} · {1}/{2}\n{3}"),
        Info->Name, Index - int32(First) + 1, int32(Last) - int32(First) + 1, Instruction());
}

FText FRegimentTutorialProgress::Instruction() const
{
    using Action = ERegimentOfficerInputAction;
    const auto& Keys = RegimentOfficerSettings();
    switch (Step)
    {
    case EStep::InfantryMove:
        return FText::Format(LOCTEXT("Walk", "Вы командуете полком из 30 человек. Пройдите несколько шагов клавишами {0}, {1}, {2}, {3}. Мышь управляет взглядом."),
            TutorialKey(Keys.Key(Action::Forward)), TutorialKey(Keys.Key(Action::Left)),
            TutorialKey(Keys.Key(Action::Backward)), TutorialKey(Keys.Key(Action::Right)));
    case EStep::InfantryFollow:
        return LOCTEXT("Follow", "Нажмите F, чтобы полк пошёл за вами.");
    case EStep::InfantryColumn:
        return LOCTEXT("Column", "В панели приказов (Tab) нажмите 2, чтобы перестроить полк в колонну. Закройте панель клавишей Tab перед переправой.");
    case EStep::InfantryCross:
        return TargetZone && TargetZone->center == BridgeEntry
            ? LOCTEXT("BridgeApproach", "Встаньте на золотую метку перед мостом, чтобы вывести колонну точно к началу переправы.")
            : LOCTEXT("Cross", "Идите прямо по мосту к золотой метке на дальнем берегу. Подождите, пока полк переправится.");
    case EStep::InfantryLine:
        return LOCTEXT("Line", "В панели приказов (Tab) нажмите 1, чтобы развернуть полк в широкую огневую линию.");
    case EStep::InfantryFront:
        return bFollowing ? LOCTEXT("StopFollowing", "Линия развёрнута. Закройте панель (Tab) и нажмите F, чтобы остановить следование.")
            : LOCTEXT("FrontRank", "Подойдите к метке у первой шеренги и нажмите F. Дождитесь, пока строй освободит вам место.");
    case EStep::InfantryRear:
        return LOCTEXT("RearRank", "Вы в первой шеренге. Нажмите Shift+F и дождитесь, пока полк подведёт к вам заднюю шеренгу.");
    case EStep::InfantryShoot:
        return LOCTEXT("ShootTargets", "Вы в задней шеренге. Нажмите Tab, затем 3 «Удерживать позицию». Дождитесь попадания по мишеням.");
    case EStep::InfantryEnemyApproaches:
        return LOCTEXT("WaitEnemy", "Мишени отходят. К переправе движется полк противника.");
    case EStep::InfantryAttack:
        return LOCTEXT("MeleeAssaultEnemy", "В панели приказов (Tab) нажмите 4 «Рукопашная атака», затем щёлкните по отмеченному полку. Дождитесь удара по противнику в ближнем бою.");
    case EStep::InfantryWithdraw:
        return LOCTEXT("WithdrawAfterMelee", "В панели приказов (Tab) нажмите 5 для отхода. Если появится указатель цели, щёлкните по метке у переправы. Дождитесь, пока полк отойдёт.");
    case EStep::CavalryPossess:
        return LOCTEXT("ChooseCavalry", "На тактической карте нажмите G, выберите офицера учебного кавалерийского полка и нажмите «Взять управление». Резервная пехота ждёт.");
    case EStep::CavalryFlank:
        return LOCTEXT("CavalryFlank", "Нажмите M и щёлкните по золотой метке сбоку от противника. Доведите до неё конный полк.");
    case EStep::CavalryFlankAttack:
        return LOCTEXT("CavalryFlankMelee", "С фланговой позиции нажмите 4 «Рукопашная атака» в панели приказов (Tab) и щёлкните по пехоте. Дождитесь, пока кавалерия начнёт сближение.");
    case EStep::CavalryRear:
        return LOCTEXT("CavalryRear", "Первый заход остановлен перед строем. Нажмите M и обойдите противника до золотой метки в тылу.");
    case EStep::CavalryAttack:
        return LOCTEXT("CavalryMeleeCharge", "В панели приказов (Tab) нажмите 4 «Рукопашная атака», затем щёлкните по отмеченной пехоте. Дождитесь, пока кавалерия вступит в бой.");
    case EStep::CavalryWithdraw:
        return LOCTEXT("CavalryWithdraw", "В панели приказов (Tab) нажмите 5 для отхода. Если появится указатель цели, щёлкните позади конного полка. Дождитесь выхода из боя.");
    case EStep::CavalryLoss:
        return LOCTEXT("CavalryLost", "По сценарию упражнения кавалерия выбыла. Полк покидает поле. Приготовьтесь взять резерв.");
    case EStep::ReservePossess:
        return LOCTEXT("ChooseReserve", "Кавалерия вышла из боя. Нажмите G на карте и возьмите офицера пехотного резерва.");
    case EStep::ReserveLine:
        return LOCTEXT("ReserveLine", "В панели приказов (Tab) нажмите 1, чтобы развернуть резерв в широкую огневую линию.");
    case EStep::ReserveShoot:
        return LOCTEXT("ReserveShoot", "В панели приказов (Tab) нажмите 3, чтобы удерживать рубеж, и дождитесь первого залпа резервной пехоты.");
    case EStep::ArtilleryEnter:
        return LOCTEXT("ArtilleryEnter", "Подойдите к отмеченному орудию и нажмите E. Камера переключится на него.");
    case EStep::ArtilleryShoot:
        return FText::Format(LOCTEXT("ArtilleryShoot", "Наведите прицел на отмеченный отряд и нажмите {0}. Зачёт после попадания. При промахе повторите. E — выйти."),
            TutorialKey(Keys.StationPrimary()));
    case EStep::GroupPossess:
        return LOCTEXT("ChooseGroup", "Нажмите G и возьмите офицера одной из синих групп. В списке видны его навыки и черты.");
    case EStep::GroupPanel:
        return LOCTEXT("OpenGroup", "Нажмите Tab, чтобы открыть панель группы. Посмотрите, какие полки вам подчиняются и какие приказы они выполняют.");
    case EStep::GroupOrder:
        return LOCTEXT("GroupOrder", "Нажмите J, чтобы приказать группе удерживать позицию. Дождитесь исполнения приказа.");
    case EStep::ArmyPossess:
        return LOCTEXT("ChooseArmy", "Нажмите G, чтобы выйти на карту. Снова нажмите G и возьмите командующего синей армией.");
    case EStep::ArmyPanel:
        return LOCTEXT("OpenArmy", "Нажмите Tab, чтобы открыть панель армии и посмотреть подчинённые группы, навыки и черты командующего.");
    case EStep::ArmyOrder:
        return LOCTEXT("ArmyOrder", "Нажмите K, чтобы приказать крылу армии удерживать позицию. Дождитесь, пока адъютант доставит приказ.");
    case EStep::MagePossess:
        return bMissed ? LOCTEXT("MageInterrupted", "Заклинание прервано. Возьмите мага снова и дождитесь попадания перед выходом.")
            : LOCTEXT("ChooseMage", "На карте справа выберите «Маг огня» и нажмите «К офицеру». G — вернуться на карту.");
    case EStep::MageCast:
        return LOCTEXT("AimFireball", "СКМ — книга. Выберите «Огненный шар». Нажмите ЛКМ по отряду в золотом круге. Оставайтесь магом до попадания.");
    case EStep::MageReview:
        return bAway ? LOCTEXT("MageReturn", "Шар попал! Снова возьмите мага и нажмите G для отчёта.")
            : LOCTEXT("MageDone", "Огненный шар попал! Следите за восстановлением. U — недавние чары. G — к отчёту.");
    case EStep::DragonPossess:
        return LOCTEXT("ChooseDragon", "На карте выберите «Огненный дракон» и нажмите H.");
    case EStep::DragonClimb:
        return bTooHigh ? LOCTEXT("DragonDescend", "Слишком высоко. Нажмите Ctrl до высоты «Низко» (1 м).")
            : LOCTEXT("ClimbDragon", "Коротко нажмите пробел. Поднимитесь на 1 м до высоты «Низко».");
    case EStep::DragonFly:
        if (bTooHigh)
            return LOCTEXT("DragonDescend", "Слишком высоко. Нажмите Ctrl до высоты «Низко» (1 м).");
        if (bOnGround)
            return LOCTEXT("ClimbDragon", "Коротко нажмите пробел. Поднимитесь на 1 м до высоты «Низко».");
        return FText::Format(LOCTEXT("FlyDragon", "Поверните мышью и летите {0} в золотой круг на высоте 1 м. Атака откроется у метки."),
            TutorialKey(Keys.Key(Action::Forward)));
    case EStep::DragonAttack:
        if (Breath)
            return LOCTEXT("DragonInFlight", "Огонь в полёте. Отпустите кнопку и дождитесь попадания.");
        if (bTooHigh)
            return LOCTEXT("DragonDescend", "Слишком высоко. Нажмите Ctrl до высоты «Низко» (1 м).");
        return FText::Format(bMissed
            ? LOCTEXT("DragonRetry", "Промах. Дождитесь восстановления, наведитесь на отряд дальше 5 м и снова нажмите {0}.")
            : LOCTEXT("AttackDragon", "Остановитесь. Наведитесь на отряд дальше 5 м и нажмите {0} для выдоха. Для повторных атак удерживайте {1}. Вблизи дракон бьёт когтями."),
            TutorialKey(Keys.Key(Action::Parry)), TutorialKey(Keys.Key(Action::Attack)));
    case EStep::DragonReview:
        return LOCTEXT("DragonDone", "Огненное дыхание попало в цель! Атака завершена. Отпустите кнопку и нажмите G для отчёта.");
    case EStep::ChargeAim:
        if (bAway)
            return LOCTEXT("ChargeReturn", "Нажмите G и выберите командира кирасир.");
        if (bChargeTurning)
            return LOCTEXT("ChargeFace", "Дождитесь разворота к пехоте. Для ручного разворота нажмите M и протяните линию поперёк курса.");
        if (bMissed)
            return LOCTEXT("ChargeRetry", "Разгон сорван. Tab → 5 — отойти. Если нужен рубеж, укажите метку в тылу. Дождитесь разворота и повторите атаку.");
        return LOCTEXT("ChargeAim", "Tab → 4, затем ЛКМ по пехоте впереди. Кирасирам нужно 5,5 м по прямой. Tab → 3 — удерживать позицию.");
    case EStep::ChargeRun:
        return LOCTEXT("ChargeRun", "Держите курс. Для удара передней шеренге нужны разгон и скорость от 1,25 м/с. Поворот или остановка срывают натиск.");
    case EStep::ChargeWithdraw:
        if (bAway)
            return LOCTEXT("ChargeWithdrawAway", "Нажмите G и вернитесь к кирасирам, чтобы завершить отход.");
        return LOCTEXT("ChargeWithdraw", "Удар засчитан! Tab → 5 — отойти. Если нужен рубеж, щёлкните у метки в тылу. Отойдите на 10 м и дождитесь сбора.");
    case EStep::ChargeReview:
        if (bAway)
            return LOCTEXT("ChargeReviewAway", "Полк собран. Нажмите G, выберите кирасир и снова нажмите G для отчёта.");
        return LOCTEXT("ChargeReview", "Полк собран. Alt+3 — рывок до 15 м без атаки. Для натиска нужен приказ 4 с целью. Нажмите G для отчёта.");
    case EStep::HeroPresence:
        return bAway ? LOCTEXT("HeroReturn", "Вернитесь к строю «Первого полка». На карте G — выбор командира полка.")
            : LOCTEXT("HeroInspect", "Ваше место в строю меняет усиление полка. Откройте Tab и проверьте влияние командира.");
    case EStep::HeroOrder:
        return LOCTEXT("HeroVoice", "Выберите «Первый полк». Отдайте «Держать строй!» в панели или закройте её и нажмите левый Alt+2.");
    case EStep::HeroHold:
        return LOCTEXT("HeroMaintain", "Приказ действует. Останьтесь у строя 1 с. Оба полка должны стоять сомкнуто рядом.");
    case EStep::HeroReview:
        return LOCTEXT("HeroDone", "«Стена щитов»! Оба полка получили усиление натиска на 4 с. G — к отчёту.");
    }
    return FText::GetEmpty();
}

#undef LOCTEXT_NAMESPACE
