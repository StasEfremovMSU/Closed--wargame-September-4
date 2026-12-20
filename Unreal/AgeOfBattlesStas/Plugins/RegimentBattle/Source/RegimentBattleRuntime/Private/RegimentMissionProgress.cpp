#include "RegimentMissionProgress.h"

#include "Algo/AllOf.h"

#include "RegimentBattlePlayback.h"
#include "RegimentMergon.h"
#include "RegimentOfficerOrders.h"
#include "RegimentMissionScenario.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Formation.h"
#include "battle/FortressSiege.h"
THIRD_PARTY_INCLUDES_END

#define LOCTEXT_NAMESPACE "RegimentMissionProgress"

namespace
{
constexpr int32 ReserveOrderPriority = 120;
constexpr battle::Tick DeliveryDelay = FRegimentBattlePlayback::StepsPerSecond;
constexpr battle::Tick HillHoldTicks = MissionHillHoldSeconds * FRegimentBattlePlayback::StepsPerSecond;
constexpr uint64 RoutSurvivorRatio = 5; // Recoverable panic decides the battle at a fifth of the original force or less.

uint64 HalfInitialStrength(const battle::RegimentState& Regiment)
{
    return (Regiment.initial_count + 1) / 2;
}

bool CanFieldHalfInitialStrength(const battle::RegimentState& Regiment)
{
    return !Regiment.units.empty() && Regiment.units.size() >= HalfInitialStrength(Regiment);
}

bool DeployedTeamEliminated(const battle::World& World, int32 Team)
{
    bool bDeployed = false;
    for (const auto& Regiment : World.regiments)
    {
        if (Regiment.team != Team)
            continue;
        if (!Regiment.units.empty())
            return false;
        bDeployed |= Regiment.initial_count != 0;
    }
    return bDeployed;
}

FText SideName(battle::MarchTerrain Terrain, int32 Side)
{
    if (Terrain == battle::MarchTerrain::StirlingBridge)
        return Side == 0 ? LOCTEXT("Scotland", "Шотландия (синие)") : LOCTEXT("England", "Англия (оранжевые)");
    if (Terrain == battle::MarchTerrain::SinenaBridge)
        return Side == 0 ? LOCTEXT("Elagon", "Элагон") : LOCTEXT("CursedLegion", "Проклятый легион");
    return Side == 0 ? LOCTEXT("Blue", "Синие") : LOCTEXT("Orange", "Оранжевые");
}

std::optional<battle::Pose> ReservePosition(const battle::World& World, const battle::RegimentState& Regiment)
{
    if (!World.scenario.hill)
        return std::nullopt;
    const auto Crest = battle::HillObjectiveCrest(*World.scenario.hill);
    if (!Crest)
        return std::nullopt;

    const float Rearward = Regiment.pose.position.x < Crest->center.x ? -1.f : 1.f;
    const auto Size = battle::Footprint(Regiment);
    for (const float Lateral : {0.f, -.44f, .44f})
    {
        const battle::Pose Position{{Crest->center.x + Rearward * .82f * Crest->radius_x_m,
            Crest->center.y + Lateral * Crest->radius_y_m, 0.f}, Rearward > 0.f ? battle::Pi : 0.f};
        const bool Used = std::ranges::any_of(World.regiments, [&](const auto& Other)
        {
            return Other.id != Regiment.id && !Other.units.empty() &&
                battle::RectanglesOverlap(Position, Size, Other.pose, battle::Footprint(Other));
        });
        const bool Blocked = std::ranges::any_of(World.scenario.obstacles, [&](const auto& Area)
        {
            return battle::TerrainBlocksMovement(Area) &&
                battle::TerrainAreaOverlaps(Area, Position, Size.depth_m * .5f, Size.width_m * .5f);
        });
        if (!Used && !Blocked)
            return Position;
    }
    return std::nullopt;
}

battle::FormationFootprint ArrivalStaffSize(const battle::UnitState& Unit)
{
    return Unit.troop == battle::UnitTroop::Mounted ? battle::FormationFootprint{.75f, 1.65f}
        : battle::FormationFootprint{.6f, .6f};
}

std::optional<battle::Vec3> ClearReinforcementOffset(const battle::World& World,
    const battle::GridNavigationService& Navigation, const battle::RegimentState& Regiment,
    TConstArrayView<battle::UnitId> Staff, bool bStayOnAttackingBank)
{
    std::vector<battle::FormationBlock> Occupied;
    for (const auto& Other : World.regiments)
        if (!Other.units.empty())
            Occupied.push_back({Other.pose, battle::Footprint(Other)});
    for (const auto& Unit : World.units)
        if (Unit.alive && (!Unit.regiment || Unit.skirmisher || Unit.control != battle::ControlMode::FormationControlled))
            Occupied.push_back({Unit.pose, ArrivalStaffSize(Unit)});

    const auto Footprint = battle::Footprint(Regiment);
    const auto Fits = [&](battle::Vec3 Offset)
    {
        const battle::Pose Arrival{Regiment.pose.position + Offset, Regiment.pose.yaw};
        if (bStayOnAttackingBank &&
            Arrival.position.x < battle::MarchCrossingBankX(battle::MarchTerrain::River) + 2.f)
            return false;
        if (!Navigation.CanTraverse(Arrival, Arrival, Footprint, Occupied))
            return false;
        return Algo::AllOf(Staff, [&](battle::UnitId Id)
        {
            const auto* Unit = battle::FindUnit(World, Id);
            if (!Unit)
                return false;
            const battle::Pose Position{Unit->pose.position + Offset, Unit->pose.yaw};
            return Navigation.CanTraverse(Position, Position, ArrivalStaffSize(*Unit), Occupied) &&
                !battle::RectanglesOverlap(Arrival, Footprint, Position, ArrivalStaffSize(*Unit));
        });
    };
    if (Fits({}))
        return battle::Vec3{};

    // Keep the arrival in its own sector. Retry on later ticks if every nearby position is blocked.
    constexpr int32 MaxShift = 24;
    for (int32 Radius = 1; Radius <= MaxShift; ++Radius)
        for (int32 X = -Radius; X <= Radius; ++X)
        {
            const int32 StepY = FMath::Abs(X) == Radius ? 1 : 2 * Radius;
            for (int32 Y = -Radius; Y <= Radius; Y += StepY)
                if (const battle::Vec3 Offset{float(X), float(Y), 0.f}; Fits(Offset))
                    return Offset;
        }
    return std::nullopt;
}

FText EventTime(TOptional<battle::Tick> Tick)
{
    return Tick ? FText::AsCultureInvariant(FString::Printf(TEXT("%.1f с"),
        double(*Tick) * FRegimentBattlePlayback::StepSeconds)) : LOCTEXT("NoEvent", "—");
}
}

FRegimentMissionProgress::FRegimentMissionProgress(const FMissionPreset& Preset, battle::World& World)
    : MissionId(Preset.Id), Objective(Preset.Objective), Terrain(Preset.Terrain), Field(Preset.Field)
{
    ScheduleReinforcements(Preset.Roster, World);
    if (Preset.Tutorial != ERegimentTutorial::None)
    {
        Tutorial.Emplace(Preset.Tutorial, World);
        if (Preset.Tutorial == ERegimentTutorial::Mage)
            ReserveCommander = RegimentOfficerOrders::MagicPickerNode(MissionIndividualId(0, 0));
    }
    else if (Objective.Goal == EMissionGoal::Crossing)
    {
        const float Direction = Objective.CrossingTeam == 0 ? 1.f : -1.f;
        const float ExitX = battle::MarchCrossingBankX(Terrain) + 2.f;
        for (const auto& Regiment : World.regiments)
            if (Regiment.team == Objective.CrossingTeam && Regiment.pose.position.x * Direction <= -ExitX)
                StartsOnAttackingBank.Add(Regiment.id);
    }
    else if (Objective.Goal == EMissionGoal::Breakthrough && Objective.Breakthrough)
    {
        for (int32 Slot = 0; Slot < MissionRosterCapacity; ++Slot)
            if (IsMissionBreakthroughInfantry(Slot, Preset.Roster[Slot], Objective.Breakthrough->Group))
                BreakthroughInfantry.Add({uint64(Slot + 1)});
    }
    else if ((IsReserveExercise() || IsHillDefense()) && World.command_state)
    {
        const auto& Hierarchy = World.command_state->hierarchy;
        const auto PickPair = [&](bool bCenterOnly)
        {
            for (const auto& Group : Hierarchy.nodes)
            {
                if (Group.team != 0 || Group.level != battle::command::Level::Group || Group.children.size() < 2 ||
                    (bCenterOnly && Group.sector_role != battle::command::SectorRole::Center))
                    continue;
                const auto RegimentInGroup = [&](battle::command::NodeId Id) -> const battle::RegimentState*
                {
                    const auto It = std::ranges::find(Hierarchy.nodes, Id, &battle::command::CommandNode::id);
                    return It == Hierarchy.nodes.end() ? nullptr : battle::FindRegiment(World, It->regiment);
                };
                const auto* Front = RegimentInGroup(Group.children[0]);
                const auto* Rear = RegimentInGroup(Group.children[1]);
                if (!Front || !Rear)
                    continue;
                if (IsHillDefense() && World.scenario.objective &&
                    battle::Length(Rear->pose.position - World.scenario.objective->center) <
                    battle::Length(Front->pose.position - World.scenario.objective->center))
                    std::swap(Front, Rear);
                Lead = Front->id;
                Reserve = Rear->id;
                ReserveCommander = IsHillDefense() ? Group.id.value : 0;
                return;
            }
        };
        PickPair(IsHillDefense());
        if (!Reserve)
            PickPair(false);
        if (const auto* Regiment = battle::FindRegiment(World, Lead))
            LeadInitial = Regiment->initial_count;
        if (const auto* Regiment = battle::FindRegiment(World, Reserve))
        {
            battle::Order Hold;
            Hold.recipient = Regiment->id;
            Hold.point = Regiment->pose.position;
            Hold.type = battle::OrderType::Hold;
            Hold.priority = ReserveOrderPriority;
            battle::SubmitOrder(World, Hold);
        }
    }
}

bool FRegimentMissionProgress::AwaitsReinforcement(battle::RegimentId Regiment) const
{
    return Reinforcements.ContainsByPredicate([Regiment](const auto& Entry) { return Entry.Regiment.id == Regiment; });
}

void FRegimentMissionProgress::ScheduleReinforcements(const FMissionRoster& Roster, battle::World& World)
{
    using namespace battle::command;
    const auto Park = [&](battle::UnitId Id)
    {
        auto* Unit = battle::FindUnit(World, Id);
        Unit->alive = false;
        Unit->control = battle::ControlMode::Dead;
    };
    const auto Detach = [&](FReinforcement& Waiting, CommandNode& Node)
    {
        auto& State = *World.command_state;
        auto& Hierarchy = State.hierarchy;
        const auto Id = Node.id;
        if (auto Parent = std::ranges::find(Hierarchy.nodes, Node.parent, &CommandNode::id);
            Parent != Hierarchy.nodes.end())
            std::erase(Parent->children, Id);
        auto& Deferred = Waiting.Commands.emplace_back();
        Deferred.Node = std::move(Node);
        std::erase_if(Hierarchy.nodes, [Id](const auto& Item) { return Item.id == Id; });
        if (auto Brain = std::ranges::find(State.nodes, Id, &NodeRuntime::node); Brain != State.nodes.end())
        {
            Deferred.Brain = std::move(*Brain);
            State.nodes.erase(Brain);
        }
        std::erase_if(Hierarchy.support, [&](const auto& Support)
        {
            if (Support.command != Id)
                return false;
            Deferred.Support.push_back(Support);
            return true;
        });
    };

    for (auto& Regiment : World.regiments)
    {
        const int32 Slot = MissionAuthoredRegimentSlot(Regiment.id);
        if (Slot == INDEX_NONE || Regiment.wall_detachment)
            continue;
        const auto& Entry = Roster[Slot];
        if (Entry.ArrivalSeconds <= 0)
            continue;

        auto& Waiting = Reinforcements.AddDefaulted_GetRef();
        Waiting.Arrival = battle::Tick(Entry.ArrivalSeconds) * FRegimentBattlePlayback::StepsPerSecond;
        Waiting.Regiment = Regiment;
        // Keep units in the same slots as their scenario specs and presentation assets.
        // Dead control excludes parked units from sensing and collisions without creating casualties.
        for (const auto Id : Regiment.units)
            Park(Id);
        Regiment.units.clear();
        Regiment.initial_count = 0;
        if (World.command_state)
        {
            auto& Nodes = World.command_state->hierarchy.nodes;
            auto Leaf = std::ranges::find(Nodes, Regiment.id, &CommandNode::regiment);
            if (Leaf != Nodes.end())
                Detach(Waiting, *Leaf);
        }
    }

    // Staff for an otherwise empty group arrive with its first regiment.
    if (!World.command_state || Reinforcements.IsEmpty())
        return;
    auto& Nodes = World.command_state->hierarchy.nodes;
    for (size_t Index = Nodes.size(); Index-- > 0;)
    {
        auto& Group = Nodes[Index];
        if (Group.level != Level::Group || !Group.children.empty())
            continue;
        FReinforcement* First = nullptr;
        for (auto& Waiting : Reinforcements)
            if (!Waiting.Commands.empty() && Waiting.Commands.front().Node.parent == Group.id &&
                (!First || Waiting.Arrival < First->Arrival))
                First = &Waiting;
        if (!First)
            continue;
        const auto ParkStaff = [&](battle::OfficerId Id)
        {
            if (const auto Officer = std::ranges::find(World.officers, Id, &battle::OfficerSpec::id);
                Officer != World.officers.end())
            {
                Park(Officer->unit);
                First->Staff.AddUnique(Officer->unit);
            }
        };
        ParkStaff(Group.commander);
        if (MissionId == MissionFirstEncounterId || MissionId == MissionLargeSoLeylId)
            for (const auto Deputy : Group.succession)
                ParkStaff(Deputy);
        Detach(*First, Group);
    }
}

void FRegimentMissionProgress::ActivateReinforcements(battle::World& World)
{
    using namespace battle::command;
    LastArrivalStrength[0] = LastArrivalStrength[1] = 0;
    const bool bFord = MissionId == MissionLargeSoLeylId;
    std::optional<battle::GridNavigationService> Navigation;
    if ((bFord || MissionId == MissionFirstEncounterId) &&
        Reinforcements.ContainsByPredicate([&](const auto& Waiting) { return Waiting.Arrival <= World.tick; }))
        Navigation.emplace(MakeMissionNavigation(World.scenario.obstacles, Field));
    const int32 Arrived = Reinforcements.RemoveAll([&](FReinforcement& Waiting)
    {
        if (World.tick < Waiting.Arrival)
            return false;
        battle::Vec3 Offset{};
        if (Navigation)
        {
            if (World.command_state && !Waiting.Commands.empty())
            {
                const auto Parent = Waiting.Commands.front().Node.parent;
                const auto& Nodes = World.command_state->hierarchy.nodes;
                if (Parent && std::ranges::find(Nodes, Parent, &CommandNode::id) == Nodes.end() &&
                    std::ranges::none_of(Waiting.Commands, [Parent](const auto& Entry) { return Entry.Node.id == Parent; }))
                    return false;
            }
            const auto Cleared = ClearReinforcementOffset(World, *Navigation, Waiting.Regiment, Waiting.Staff, bFord);
            if (!Cleared)
                return false;
            Offset = *Cleared;
            Waiting.Regiment.pose.position = Waiting.Regiment.pose.position + Offset;
            for (auto& Slot : Waiting.Regiment.slots)
                Slot.position = Slot.position + Offset;
        }
        const auto RegimentId = Waiting.Regiment.id;
        // An order sent while the regiment was off the field cannot carry over.
        std::erase_if(World.pending_orders, [&](const auto& Order) { return Order.recipient == RegimentId; });
        const auto Deploy = [&](battle::UnitId Id)
        {
            auto* Unit = battle::FindUnit(World, Id);
            if (Offset != battle::Vec3{})
            {
                Unit->pose.position = Unit->pose.position + Offset;
                Unit->slot.position = Unit->slot.position + Offset;
            }
            Unit->alive = true;
            Unit->control = battle::ControlMode::FormationControlled;
        };
        for (const auto Id : Waiting.Regiment.units)
            Deploy(Id);
        for (const auto Id : Waiting.Staff)
            Deploy(Id);
        LastArrivalStrength[Waiting.Regiment.team] += int32(Waiting.Regiment.units.size()) + Waiting.Staff.Num();
        *battle::FindRegiment(World, RegimentId) = std::move(Waiting.Regiment);
        if (World.command_state)
        {
            auto& State = *World.command_state;
            auto& Hierarchy = State.hierarchy;
            for (auto& Deferred : Waiting.Commands)
            {
                auto& Node = Deferred.Node;
                if (auto Parent = std::ranges::find(Hierarchy.nodes, Node.parent, &CommandNode::id);
                    Parent != Hierarchy.nodes.end())
                {
                    Parent->children.push_back(Node.id);
                    if (auto Brain = std::ranges::find(State.nodes, Parent->id, &NodeRuntime::node);
                        Brain != State.nodes.end())
                        Brain->schedule.next_think_tick = World.tick;
                }
                for (const auto& Child : Hierarchy.nodes)
                    if (Child.parent == Node.id)
                        Node.children.push_back(Child.id);
                Hierarchy.nodes.push_back(std::move(Node));
                Hierarchy.support.insert(Hierarchy.support.end(), Deferred.Support.begin(), Deferred.Support.end());
                if (Deferred.Brain)
                {
                    Deferred.Brain->schedule.next_think_tick = World.tick;
                    State.nodes.push_back(std::move(*Deferred.Brain));
                }
            }
        }
        LastReinforcementArrival = World.tick;
        return true;
    });
    if (Arrived && World.command_state && World.scenario.command_setup)
    {
        const auto& Original = World.scenario.command_setup->hierarchy.nodes;
        for (auto& Node : World.command_state->hierarchy.nodes)
            if (const auto Authored = std::ranges::find(Original, Node.id, &CommandNode::id); Authored != Original.end())
                std::ranges::sort(Node.children, [&](NodeId A, NodeId B)
                {
                    return std::ranges::find(Authored->children, A) < std::ranges::find(Authored->children, B);
                });
    }
}

bool FRegimentMissionProgress::CanReleaseReserve(const battle::World& World) const
{
    const auto* Regiment = battle::FindRegiment(World, Reserve);
    return Regiment && !Regiment->units.empty() && (!IsHillDefense() || !Regiment->panic) &&
        (!Issued || bReserveOrderFailed) && Result.IsEmpty() &&
        World.outcome == battle::BattleOutcome::Running;
}

bool FRegimentMissionProgress::AwaitsReserveRelease(battle::RegimentId Regiment) const
{
    if (AwaitsReinforcement(Regiment))
        return true;
    if (Tutorial)
        return Tutorial->AwaitsReserveRelease(Regiment);
    return Reserve && Regiment == Reserve && !Delivered && !bReserveOrderFailed;
}

void FRegimentMissionProgress::ReleaseReserve(battle::World& World)
{
    if (!CanReleaseReserve(World))
        return;
    battle::Order Release;
    Release.id = { World.next_order_id };
    Release.recipient = Reserve;
    Release.type = battle::OrderType::Attack;
    if (IsHillDefense())
    {
        const auto* Regiment = battle::FindRegiment(World, Reserve);
        const auto Position = ReservePosition(World, *Regiment);
        if (!Position)
        {
            bReserveOrderFailed = true;
            return;
        }
        Release.type = battle::OrderType::MoveTo;
        Release.point = Position->position;
        Release.facing = Position->yaw;
        Release.player_direct = true;
        Release.expiry_tick = World.tick + 35 * DeliveryDelay;
    }
    Release.priority = ReserveOrderPriority;
    Release.created_tick = World.tick;
    Release.delivery_tick = World.tick + DeliveryDelay;
    if (battle::SubmitOrder(World, Release) == battle::Status::Ok)
    {
        Issued = World.tick;
        ReleaseOrder = Release.id;
        Delivered.Reset();
        bReserveOrderFailed = false;
    }
}

void FRegimentMissionProgress::Finish(battle::World& World, int32 Winner, FText Explanation)
{
    Result = MoveTemp(Explanation);
    World.outcome = battle::BattleOutcome::Victory;
    World.winner_team = Winner;
}

void FRegimentMissionProgress::UpdateElimination(battle::World& World, battle::Tick Deadline)
{
    struct FStrength
    {
        uint64 Initial = 0;
        uint64 OnField = 0;
        uint64 Ready = 0;
        bool bCanRally = false;
        bool bRallying = false;
    };
    FStrength Strength[2];
    for (const auto& Regiment : World.regiments)
    {
        if (Regiment.team != 0 && Regiment.team != 1)
            continue;
        auto& Side = Strength[Regiment.team];
        Side.Initial += Regiment.initial_count;
        Side.OnField += Regiment.units.size();
        if (!Regiment.panic)
            Side.Ready += Regiment.units.size();
        else if (!Regiment.units.empty() && !Regiment.cannot_rally)
        {
            Side.bCanRally = true;
            Side.bRallying |= Regiment.order && Regiment.order->type == battle::OrderType::Rally &&
                Regiment.order->status == battle::OrderStatus::Active;
        }
    }
    const auto& Blue = Strength[0];
    const auto& Orange = Strength[1];
    if (!Blue.Initial || !Orange.Initial)
        return;

    const auto AttritionReason = [](int32 Team)
    {
        return Team == 0 ? LOCTEXT("BlueArmyBroken", "Синие потеряли не менее 98 % исходного состава.")
                         : LOCTEXT("OrangeArmyBroken", "Оранжевые потеряли не менее 98 % исходного состава.");
    };
    if (World.outcome != battle::BattleOutcome::Running)
    {
        if (World.outcome == battle::BattleOutcome::Victory &&
            (World.winner_team == 0 || World.winner_team == 1))
        {
            const int32 LosingTeam = 1 - World.winner_team;
            if (Strength[LosingTeam].OnField * 50 <= Strength[LosingTeam].Initial)
                Result = AttritionReason(LosingTeam);
        }
        return;
    }

    bool Defeated[2] = {};
    bool Routed[2] = {};
    const auto CourtyardDefender = battle::LivingCourtyardArmyCommand(World);
    for (int32 Team = 0; Team < 2; ++Team)
    {
        const auto& Side = Strength[Team];
        if (CourtyardDefender == Team ||
            Reinforcements.ContainsByPredicate([Team](const auto& Entry) { return Entry.Regiment.team == Team; }))
            continue;
        Routed[Team] = Side.OnField != 0 && Side.Ready == 0 &&
            (!Side.bCanRally || (!Side.bRallying && Side.OnField * RoutSurvivorRatio <= Side.Initial));
        Defeated[Team] = Routed[Team] || Side.OnField * 50 <= Side.Initial;
    }
    if (Defeated[0] || Defeated[1])
    {
        if (Defeated[0] && Defeated[1])
        {
            World.outcome = battle::BattleOutcome::Draw;
            World.winner_team = 0;
            Result = LOCTEXT("MutualRout", "Обе армии разгромлены. Ничья.");
        }
        else
        {
            const int32 LosingTeam = Defeated[0] ? 0 : 1;
            const FText Reason = Routed[LosingTeam]
                ? (LosingTeam == 0
                    ? LOCTEXT("BlueArmyRouted", "Синие разбежались. Боеспособных полков не осталось.")
                    : LOCTEXT("OrangeArmyRouted", "Оранжевые разбежались. Боеспособных полков не осталось."))
                : AttritionReason(LosingTeam);
            Finish(World, 1 - LosingTeam, Reason);
        }
        return;
    }
    if (World.tick < Deadline)
        return;

    const uint64 BlueShare = Blue.Ready * Orange.Initial;
    const uint64 OrangeShare = Orange.Ready * Blue.Initial;
    if (BlueShare == OrangeShare)
    {
        World.outcome = battle::BattleOutcome::Draw;
        World.winner_team = 0;
        Result = LOCTEXT("EliminationDeadlineDraw", "Время вышло. Доли войск в строю равны. Ничья.");
    }
    else
        Finish(World, BlueShare > OrangeShare ? 0 : 1,
            LOCTEXT("EliminationDeadlineWinner", "Время вышло. Победила сторона, сохранившая большую долю войск в строю."));
}

void FRegimentMissionProgress::UpdateHillHold(battle::World& World, battle::Tick Deadline)
{
    if (DeployedTeamEliminated(World, 0) ||
        (World.outcome == battle::BattleOutcome::Victory && World.winner_team != 0))
    {
        Finish(World, 1, LOCTEXT("HillBlueDefeated", "Синие полки разгромлены. Высота не удержана."));
        return;
    }
    if (!IsHillDefense() && std::ranges::none_of(World.regiments, [](const auto& Regiment)
        { return Regiment.team == 0 && CanFieldHalfInitialStrength(Regiment); }))
    {
        Finish(World, 1, LOCTEXT("HillInsufficientStrength", "Синим не хватает бойцов, чтобы занять вершину."));
        return;
    }
    if (!World.scenario.hill)
    {
        Finish(World, 1, LOCTEXT("HillMissing", "На поле нет вершины для удержания."));
        return;
    }

    if (World.tick > 0 && (!LastHillSample || World.tick != *LastHillSample))
    {
        bBlueOnCrest = false;
        bHillContested = false;
        for (const auto& Regiment : World.regiments)
        {
            bool& bControlsCrest = Regiment.team == 0 ? bBlueOnCrest : bHillContested;
            if (Regiment.panic || Regiment.disordered || battle::IsDeploying(World, Regiment) ||
                Regiment.units.empty() || bControlsCrest)
                continue;
            // Staff in formation count. A possessed or returning officer and detached
            // skirmishers cannot hold or contest the crest on behalf of their formation.
            const uint64 Required = IsHillDefense() ? (Regiment.units.size() + 1) / 2
                : Regiment.team == 0 ? HalfInitialStrength(Regiment) : 1;
            if (Regiment.units.size() < Required)
                continue;
            uint64 InCrest = 0;
            for (const auto Id : Regiment.units)
            {
                const auto* Fighter = battle::FindUnit(World, Id);
                if (!Fighter || !Fighter->alive || Fighter->control != battle::ControlMode::FormationControlled ||
                    Fighter->skirmisher || Fighter->skirmisher_returning ||
                    !battle::OnHillCrest(*World.scenario.hill, Fighter->pose.position))
                    continue;
                if (++InCrest >= Required)
                {
                    bControlsCrest = true;
                    break;
                }
            }
            if (bBlueOnCrest && bHillContested)
                break;
        }

        if (bBlueOnCrest && !bHillContested)
        {
            HillHeldTicks = LastHillSample && World.tick - 1 == *LastHillSample ? HillHeldTicks + 1 : 1;
            BestHillHeldTicks = FMath::Max(BestHillHeldTicks, HillHeldTicks);
            if (!FirstHillControl)
                FirstHillControl = World.tick;
        }
        else
            HillHeldTicks = 0;
        if (IsHillDefense())
        {
            HillLostTicks = bHillContested && !bBlueOnCrest
                ? (LastHillSample && World.tick - 1 == *LastHillSample ? HillLostTicks + 1 : 1) : 0;
        }
        LastHillSample = World.tick;
    }

    if (IsHillDefense())
    {
        if (HillLostTicks >= HillHoldTicks)
            Finish(World, 1, LOCTEXT("SenlacLost", "Противник закрепился на гребне."));
        else if (bBlueOnCrest && DeployedTeamEliminated(World, 1))
            Finish(World, 0, LOCTEXT("SenlacAttackDefeated", "Наступающие разгромлены. Гребень удержан."));
        else if (World.tick >= Deadline)
        {
            if (bBlueOnCrest)
                Finish(World, 0, LOCTEXT("SenlacDefended", "Гребень удержан до конца боя."));
            else
                Finish(World, 1, LOCTEXT("SenlacAbandoned", "К концу боя на гребне не осталось вашего полка в строю."));
        }
        else if (World.outcome == battle::BattleOutcome::Victory)
            World.outcome = battle::BattleOutcome::Running;
        return;
    }

    if (HillHeldTicks >= HillHoldTicks)
        Finish(World, 0, LOCTEXT("HillHeld", "Синие заняли и удержали высоту."));
    else if (World.tick >= Deadline)
        Finish(World, 1, LOCTEXT("HillTimeExpired", "Синие не успели удержать вершину."));
    else if (World.outcome == battle::BattleOutcome::Victory)
        // Eliminating the defenders opens the crest. The surviving blue troops still have to hold it.
        World.outcome = battle::BattleOutcome::Running;
}

void FRegimentMissionProgress::Update(battle::World& World, bool bOfficerCommandsOpen,
    battle::UnitId Station, std::span<const battle::CommandEnvelope> Commands)
{
    if (Tutorial)
    {
        Tutorial->Update(World, bOfficerCommandsOpen, Station, Commands);
        return;
    }
    if (!Result.IsEmpty())
        return;
    const auto Deadline = battle::Tick(Objective.TimeLimitSeconds) * FRegimentBattlePlayback::StepsPerSecond;
    const bool bMergonWaves = MissionId == MissionLargeSoLeylId;
    const auto EnemyWaiting = [this]
    {
        return Reinforcements.ContainsByPredicate([](const auto& Entry) { return Entry.Regiment.team == 1; });
    };
    const bool bEnemyArrivalsPending = (bMergonWaves || MissionId == MissionFirstEncounterId) && EnemyWaiting();
    ActivateReinforcements(World);
    // BattleCore only sees deployed units. Preserve the battle through a gap between enemy arrivals.
    if (bEnemyArrivalsPending && World.tick < Deadline &&
        (World.outcome == battle::BattleOutcome::Draw ||
            (World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0)))
    {
        if (DeployedTeamEliminated(World, 0))
        {
            Finish(World, 1, LOCTEXT("MergonDefendersLost", "Оборона разгромлена."));
            return;
        }
        World.outcome = battle::BattleOutcome::Running;
    }
    const bool bAwaitingWave = bMergonWaves && EnemyWaiting();
    if (!IsReserveExercise() && (World.outcome == battle::BattleOutcome::Draw ||
        (Objective.Goal != EMissionGoal::Eliminate && DeployedTeamEliminated(World, 0) && DeployedTeamEliminated(World, 1))))
    {
        World.outcome = battle::BattleOutcome::Draw;
        World.winner_team = 0;
        Result = LOCTEXT("HistoricalMutualDefeat", "Обе армии уничтожены. Ничья.");
        return;
    }
    if (Objective.Goal == EMissionGoal::Eliminate)
    {
        UpdateElimination(World, Deadline);
        return;
    }
    if (IsCrestObjective(Objective.Goal))
    {
        if (IsHillDefense())
            ObserveReserve(World);
        UpdateHillHold(World, Deadline);
        return;
    }
    if (Objective.Goal == EMissionGoal::Breakthrough)
    {
        UpdateBreakthrough(World, Deadline);
        return;
    }
    if (Objective.Goal == EMissionGoal::Crossing)
    {
        const float Direction = Objective.CrossingTeam == 0 ? 1.f : -1.f;
        const float ExitX = battle::MarchCrossingBankX(Terrain) + 2.f;
        const auto Crossings = battle::MarchCrossingsFor(Terrain);
        const int32 CrossingIndex = Terrain == battle::MarchTerrain::StirlingBridge ? 0 : Objective.Crossing;
        if (CrossingIndex < 0 || size_t(CrossingIndex) >= Crossings.size())
        {
            Finish(World, 1 - Objective.CrossingTeam, LOCTEXT("CrossingMissing", "Выбранная переправа отсутствует."));
            return;
        }
        const auto& Crossing = Crossings[CrossingIndex];
        int32 CanStillCross = 0;
        for (const auto Id : StartsOnAttackingBank)
        {
            const auto* Regiment = battle::FindRegiment(World, Id);
            if (!Regiment || Passed.Contains(Id.value))
                continue;
            if (bAwaitingWave && AwaitsReinforcement(Id))
            {
                ++CanStillCross;
                continue;
            }
            if (!CanFieldHalfInitialStrength(*Regiment))
                continue;
            uint64 Beyond = 0;
            for (const auto Fighter : Regiment->units)
            {
                const auto* Unit = battle::FindUnit(World, Fighter);
                if (!Unit || !Unit->alive || Unit->skirmisher)
                    continue;
                const float X = Unit->pose.position.x * Direction;
                const float YOffset = FMath::Abs(Unit->pose.position.y - Crossing.y);
                if (X <= -ExitX)
                    UsedCrossing.Remove(Fighter.value);
                else if (FMath::Abs(X) <= 0.75f && YOffset <= Crossing.half_width)
                    UsedCrossing.Add(Fighter.value);
                if (X >= ExitX && YOffset <= Crossing.half_width + 5.f && UsedCrossing.Contains(Fighter.value))
                    ++Beyond;
            }
            if (!Regiment->panic && Regiment->pose.position.x * Direction >= ExitX &&
                FMath::Abs(Regiment->pose.position.y - Crossing.y) <= Crossing.half_width + 5.f &&
                Beyond >= HalfInitialStrength(*Regiment))
                Passed.Add(Id.value);
            else
                ++CanStillCross;
        }
        if (Passed.Num() >= Objective.RequiredRegiments)
            Finish(World, Objective.CrossingTeam, LOCTEXT("Crossed", "Нужное число полков вышло на другой берег."));
        else if (World.outcome == battle::BattleOutcome::Victory && World.winner_team == Objective.CrossingTeam)
            Finish(World, Objective.CrossingTeam, LOCTEXT("OpenedBridge", "Оборона разгромлена. Выход к переправе открыт."));
        else if (!bAwaitingWave && Passed.Num() + CanStillCross < Objective.RequiredRegiments)
            Finish(World, 1 - Objective.CrossingTeam,
                LOCTEXT("CrossingInsufficientStrength", "У наступающих осталось слишком мало полков, способных завершить переправу."));
        else if (World.tick >= Deadline || World.outcome != battle::BattleOutcome::Running)
            Finish(World, 1 - Objective.CrossingTeam, LOCTEXT("Held", "Выход к переправе удержан. Цель наступающих не выполнена."));
        return;
    }

    ObserveReserve(World);
    const auto* Regiment = battle::FindRegiment(World, Reserve);
    if (FirstContact)
    {
        if (!Delivered)
            Finish(World, 1, LOCTEXT("TooLate", "Резерв вступил в контакт до доставки приказа."));
        else if (LeadAtContact * 2 < LeadInitial)
            Finish(World, 1, LOCTEXT("LeadWeakened", "Резерв вступил слишком поздно. Передовой полк потерял больше половины состава."));
        else
            Finish(World, 0, LOCTEXT("ReserveSuccess", "Цель выполнена. Резерв вступил в бой, пока передовой полк держался."));
    }
    else if (!Regiment || Regiment->units.empty() || World.tick >= Deadline ||
             World.outcome != battle::BattleOutcome::Running)
        Finish(World, 1, LOCTEXT("ReserveNotEngaged", "Цель не выполнена. Резерв не вступил в бой вовремя."));
}

void FRegimentMissionProgress::ObserveReserve(const battle::World& World)
{
    const auto* Regiment = battle::FindRegiment(World, Reserve);
    if (!Regiment)
        return;
    const auto At = World.tick > 0 ? World.tick - 1 : 0;
    if (ReleaseOrder && Regiment->order && Regiment->order->id == ReleaseOrder)
    {
        if (!Delivered && (Regiment->order->status == battle::OrderStatus::Active ||
            Regiment->order->status == battle::OrderStatus::Completed))
            Delivered = At;
        bReserveAtLine |= Regiment->order->status == battle::OrderStatus::Completed;
        bReserveOrderFailed |= IsHillDefense() && (Regiment->order->status == battle::OrderStatus::Failed ||
            Regiment->order->status == battle::OrderStatus::Cancelled);
    }
    if (Regiment->melee_engaged && !FirstContact)
    {
        FirstContact = At;
        if (const auto* Main = battle::FindRegiment(World, Lead))
            LeadAtContact = uint64(Main->units.size());
    }
}

FLinearColor FRegimentMissionProgress::CrestTint() const
{
    if (!IsHillDefense())
        return FLinearColor(1.f, .73f, .32f);
    if (HillLostTicks > 0)
        return FLinearColor(1.f, .34f, .22f);
    if (bHillContested || !bBlueOnCrest)
        return FLinearColor(1.f, .73f, .32f);
    return FLinearColor(.38f, .75f, 1.f);
}

void FRegimentMissionProgress::UpdateBreakthrough(battle::World& World, battle::Tick Deadline)
{
    if (!World.scenario.objective ||
        (World.outcome == battle::BattleOutcome::Victory && World.winner_team != 0))
    {
        Finish(World, 1, LOCTEXT("BreakthroughDefeated", "Наступление сорвано. Рубеж не пройден."));
        return;
    }

    const auto& Zone = *World.scenario.objective;
    const auto Inside = [&Zone](battle::Vec3 Point)
    {
        return FMath::Square(Point.x - Zone.center.x) + FMath::Square(Point.y - Zone.center.y) <=
            FMath::Square(Zone.radius_m);
    };
    InBreakthrough = 0;
    int32 CanStillBreakThrough = 0;
    for (const auto Id : BreakthroughInfantry)
    {
        const auto* Regiment = battle::FindRegiment(World, Id);
        if (!Regiment || !CanFieldHalfInitialStrength(*Regiment))
            continue;
        ++CanStillBreakThrough;
        if (Regiment->panic || Regiment->disordered || battle::IsDeploying(World, *Regiment) ||
            !Inside(Regiment->pose.position))
            continue;
        const uint64 Required = HalfInitialStrength(*Regiment);
        uint64 InsideCount = 0;
        for (const auto Fighter : Regiment->units)
        {
            const auto* Unit = battle::FindUnit(World, Fighter);
            if (Unit && Unit->alive && Unit->control == battle::ControlMode::FormationControlled &&
                !Unit->skirmisher && !Unit->skirmisher_returning && Inside(Unit->pose.position) &&
                ++InsideCount >= Required)
            {
                ++InBreakthrough;
                break;
            }
        }
    }

    if (InBreakthrough >= Objective.RequiredRegiments)
        Finish(World, 0, LOCTEXT("BreakthroughReached", "Пехота прошла через рубеж прорыва."));
    else if (CanStillBreakThrough < Objective.RequiredRegiments)
        Finish(World, 1, LOCTEXT("BreakthroughInsufficientStrength", "У наступающих осталось слишком мало полков для прорыва."));
    else if (World.tick >= Deadline)
        Finish(World, 1, LOCTEXT("BreakthroughExpired", "Время вышло. Нужные полки не прошли рубеж."));
    else if (World.outcome == battle::BattleOutcome::Victory)
        World.outcome = battle::BattleOutcome::Running;
}

FText FRegimentMissionProgress::Status(const battle::World& World) const
{
    const FText Status = ObjectiveStatus(World);
    if (LastReinforcementArrival && Result.IsEmpty() &&
        World.tick - *LastReinforcementArrival < 8 * FRegimentBattlePlayback::StepsPerSecond)
    {
        const FText Arrival = MissionId == MissionFirstEncounterId ? LOCTEXT("AmbushArrived", "Эльфы атакуют из засады.") :
            MissionId == MissionLargeSoLeylId ? LOCTEXT("FordWaveArrived", "Новая волна Легиона у брода.") :
            LOCTEXT("ReinforcementsArrived", "Подкрепление прибыло.");
        return FText::Format(LOCTEXT("ReinforcementStatus", "{0}\n{1}"), Status, Arrival);
    }
    if (MissionId == MissionFirstEncounterId || MissionId == MissionLargeSoLeylId)
        return Status;
    if (!Reinforcements.IsEmpty() && Result.IsEmpty() && World.outcome == battle::BattleOutcome::Running)
    {
        battle::Tick Next = Reinforcements[0].Arrival;
        for (const auto& Entry : Reinforcements)
            Next = FMath::Min(Next, Entry.Arrival);
        const auto Delay = Next > World.tick ? Next - World.tick : 0;
        const auto Seconds = (Delay + FRegimentBattlePlayback::StepsPerSecond - 1) /
            FRegimentBattlePlayback::StepsPerSecond;
        return FText::Format(LOCTEXT("ReinforcementsAwaited", "{0}\nПодкрепление прибудет через {1} с."), Status, Seconds);
    }
    return Status;
}

FText FRegimentMissionProgress::ObjectiveStatus(const battle::World& World) const
{
    if (Tutorial)
        return Tutorial->Status();
    if (!Result.IsEmpty())
        return Result;
    const uint64 Elapsed = World.tick / FRegimentBattlePlayback::StepsPerSecond;
    const int32 Remaining = FMath::Max(0, Objective.TimeLimitSeconds -
        int32(FMath::Min<uint64>(Elapsed, uint64(Objective.TimeLimitSeconds))));
    if (Objective.Goal == EMissionGoal::Eliminate)
    {
        if (battle::FortressOuterGateSegment(World))
        {
            const bool bOuterBreached = battle::FortressOuterLineBreached(World);
            const bool bCitadelBreached = !battle::SiegeSegmentIntact(World, battle::FortressGateSegment(World));
            const FText Stage = !bOuterBreached
                ? LOCTEXT("DaykanOuterDefense", "Рубеж 1/2 · удержите внешние ворота")
                : bCitadelBreached ? LOCTEXT("DaykanCourtyardDefense", "Рубеж 2/2 · бой за двор цитадели")
                                   : LOCTEXT("DaykanCitadelDefense", "Рубеж 2/2 · удержите ворота цитадели");
            return FText::Format(LOCTEXT("DaykanDefenseClock", "{0} · осталось {1} с"), Stage, Remaining);
        }
        return FText::Format(LOCTEXT("HistoricalEliminationClock", "Разгром противника · осталось {0} с"), Remaining);
    }
    if (Objective.Goal == EMissionGoal::Breakthrough && Objective.Breakthrough)
    {
        if (const auto* Episode = RegimentMergon::FindEpisode(MissionId))
            return FText::Format(LOCTEXT("EpisodeBreakthroughProgress",
                "{0} · пехота синей группы {1}\nНа рубеже {2}/{3} · осталось {4} с"),
                Episode->ObjectiveLabel, Objective.Breakthrough->Group, InBreakthrough, Objective.RequiredRegiments, Remaining);
        return FText::Format(LOCTEXT("BreakthroughProgress",
            "Прорыв · пехота синей группы {0}\nНа рубеже {1}/{2} · осталось {3} с"),
            Objective.Breakthrough->Group, InBreakthrough, Objective.RequiredRegiments, Remaining);
    }
    if (Objective.Goal == EMissionGoal::Crossing)
        return FText::Format(LOCTEXT("CrossingProgress",
            "{0} переправляют полки · {1}/{2}\n{3} удерживают выход · осталось {4} с"),
            SideName(Terrain, Objective.CrossingTeam), Passed.Num(), Objective.RequiredRegiments,
            SideName(Terrain, 1 - Objective.CrossingTeam), Remaining);
    if (IsHillDefense())
    {
        const auto* Line = battle::FindRegiment(World, Lead);
        const auto* Rear = battle::FindRegiment(World, Reserve);
        const FText Stage = HillLostTicks ? FText::Format(LOCTEXT("SenlacEnemyProgress", "Враг на гребне · {0}/{1} с"),
            HillLostTicks / FRegimentBattlePlayback::StepsPerSecond, MissionHillHoldSeconds)
            : bHillContested ? LOCTEXT("SenlacContested", "Бой на гребне")
            : bBlueOnCrest ? LOCTEXT("SenlacSecure", "Гребень под вашим контролем")
            : LOCTEXT("SenlacOpen", "Верните полк на гребень");
        const int32 Strength = Line && LeadInitial ? int32(100 * Line->units.size() / LeadInitial) : 0;
        const FText LineStatus = !Line || Line->units.empty() ? LOCTEXT("SenlacLeadLost", "Первая линия разгромлена")
            : Line->panic ? LOCTEXT("SenlacLeadRout", "Первая линия отступает")
            : FText::Format(Line->disordered ? LOCTEXT("SenlacLeadDisordered", "Первая линия {0}% · строй нарушен")
                : LOCTEXT("SenlacLeadStrength", "Первая линия {0}%"), Strength);
        const FText ReserveStatus = !Rear || Rear->units.empty() ? LOCTEXT("SenlacReserveLost", "резерв разгромлен")
            : Rear->panic ? LOCTEXT("SenlacReserveRout", "резерв отступает")
            : FirstContact ? LOCTEXT("SenlacReserveContact", "резерв вступил в бой")
            : bReserveAtLine ? LOCTEXT("SenlacReserveInPlace", "резерв занял позицию")
            : bReserveOrderFailed ? LOCTEXT("SenlacReserveBlocked", "путь резерва перекрыт · повторите приказ")
            : Delivered ? LOCTEXT("SenlacReserveMoving", "приказ получен · резерв идёт на гребень")
            : Issued ? LOCTEXT("SenlacReserveTransit", "приказ передаётся резерву")
            : (Strength < 65 || HillLostTicks || (Line && Line->panic)) ? LOCTEXT("SenlacReserveNeeded", "пора ввести резерв · Tab")
            : LOCTEXT("SenlacReserveWaiting", "резерв ждёт приказа · Tab");
        return FText::Format(LOCTEXT("SenlacProgress", "{0} · осталось {1} с\n{2} · {3}"),
            Stage, Remaining, LineStatus, ReserveStatus);
    }
    if (Objective.Goal == EMissionGoal::HillHold)
    {
        const FText Stage = bHillContested ? LOCTEXT("HillContested", "Противник оспаривает вершину.")
            : HillHeldTicks ? LOCTEXT("HillOccupied", "Синие удерживают вершину.")
                           : LOCTEXT("HillAwaiting", "Выведите на вершину хотя бы половину исходного состава полка.");
        return FText::Format(LOCTEXT("HillProgress", "{0}\nУдержание {1} из {2} с · осталось {3} с"),
            Stage, EventTime(TOptional<battle::Tick>(HillHeldTicks)), MissionHillHoldSeconds, Remaining);
    }
    const FText Stage = Delivered ? LOCTEXT("Arrived", "Приказ доставлен. Резерв выдвигается.")
        : Issued ? LOCTEXT("EnRoute", "Приказ передаётся резерву.")
                 : LOCTEXT("Waiting", "Передовой полк действует. Резерв ждёт твоего приказа.");
    return FText::Format(LOCTEXT("ReserveProgress", "{0}\nДо конца упражнения {1} с"), Stage, Remaining);
}

FText FRegimentMissionProgress::Report() const
{
    if (Objective.Goal == EMissionGoal::HillHold)
        return FText::Format(LOCTEXT("HillReport", "Первое удержание · {0}\nЛучший непрерывный отрезок · {1}"),
            EventTime(FirstHillControl), EventTime(TOptional<battle::Tick>(BestHillHeldTicks)));
    if (IsHillDefense())
        return FText::Format(LOCTEXT("SenlacDebrief", "Приказ резерву · {0}\nДоставлен · {1}\nПервый контакт резерва · {2}"),
            EventTime(Issued), EventTime(Delivered), EventTime(FirstContact));
    if (!IsReserveExercise())
        return FText::GetEmpty();
    const FText Timeline = FText::Format(LOCTEXT("ReportTimeline",
        "Приказ отдан · {0}\nДоставлен · {1}\nПервый контакт резерва · {2}"),
        EventTime(Issued), EventTime(Delivered), EventTime(FirstContact));
    if (!FirstContact)
        return Timeline;
    return FText::Format(LOCTEXT("ReportStrength", "{0}\nВ передовом полку осталось {1} из {2}"),
        Timeline, LeadAtContact, LeadInitial);
}

#undef LOCTEXT_NAMESPACE
