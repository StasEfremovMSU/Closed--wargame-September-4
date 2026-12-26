#include "RegimentOfficerOrders.h"

#include "RegimentBattleField.h"
#include "RegimentBattleNotices.h"
#include "RegimentBattlePlayback.h"
#include "RegimentMergon.h"
#include "RegimentMissionIndividuals.h"
#include "Math/Box.h"
#include <iterator>
#include <map>
#include <tuple>

THIRD_PARTY_INCLUDES_START
#include "battle/CavalryTuning.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/FortressSiege.h"
#include "battle/Formation.h"
#include "battle/OfficerPresence.h"
#include "battle/Officers.h"
#include "battle/Terrain.h"
#include "battle/command/Services.h"
THIRD_PARTY_INCLUDES_END

#define LOCTEXT_NAMESPACE "RegimentOfficerOrders"

namespace RegimentOfficerOrders
{
namespace
{
constexpr float DefaultSightRadius = 60.f;
constexpr float CursorRegimentReach = 2.5f;

const battle::OfficerSpec* OfficerRecord(const battle::World& World, battle::UnitId Unit)
{
    const auto Record = std::ranges::find(World.officers, Unit, &battle::OfficerSpec::unit);
    return Record == World.officers.end() ? nullptr : &*Record;
}

const battle::UnitState* LivingBlueUnit(const battle::World& World, battle::UnitId Id)
{
    const auto* Unit = battle::FindUnit(World, Id);
    return Unit && Unit->alive && battle::UnitTeam(World, *Unit) == 0 ? Unit : nullptr;
}

bool HasLivingUnit(const battle::World& World, const battle::RegimentState& Regiment)
{
    return std::ranges::any_of(Regiment.units, [&](battle::UnitId Id)
    {
        const auto* Unit = battle::FindUnit(World, Id);
        return Unit && Unit->alive;
    });
}

battle::UnitId OfficerForNode(const battle::World& World, const battle::command::CommandNode& Node)
{
    if (Node.team != 0 || !Node.commander)
        return {};

    const auto Record = std::ranges::find(World.officers, Node.commander, &battle::OfficerSpec::id);
    if (Record == World.officers.end() || !LivingBlueUnit(World, Record->unit) ||
        (Record->magic_school == battle::MagicSchool::None && Regiments(World, Record->unit).empty()))
        return {};
    return Record->unit;
}

const battle::Command* MostRecentCommand(const std::vector<battle::CommandEnvelope>& Pending, battle::Tick Tick,
    battle::RegimentId Regiment, battle::CommandKind Kind)
{
    const auto Packet = std::find_if(Pending.rbegin(), Pending.rend(), [&](const auto& Entry)
    {
        return Entry.tick == Tick && Entry.command.kind == Kind && Entry.command.regiment == Regiment;
    });
    return Packet == Pending.rend() ? nullptr : &Packet->command;
}

std::optional<battle::RegimentFollowPosition> IntendedFollow(const battle::World& World,
    const battle::RegimentState& Regiment, battle::UnitId Officer, std::span<const battle::CommandEnvelope> Pending)
{
    if (!Officer)
        return std::nullopt;
    // Enabling follow on another regiment also stops this one.
    const auto Packet = std::find_if(Pending.rbegin(), Pending.rend(), [&](const auto& Entry)
    {
        return Entry.tick == World.tick && Entry.command.kind == battle::CommandKind::SetRegimentFollowing &&
            Entry.command.unit == Officer && (Entry.command.regiment == Regiment.id || Entry.command.follow_enabled);
    });
    if (Packet != Pending.rend())
        return Packet->command.regiment == Regiment.id && Packet->command.follow_enabled
            ? std::optional(Packet->command.follow_position) : std::nullopt;
    if (Regiment.following_officer != Officer)
        return std::nullopt;
    return Regiment.follow_position == battle::RegimentFollowPosition::FrontRank
        ? battle::RegimentFollowPosition::BehindOfficer : Regiment.follow_position;
}

float SightRadius(const battle::World& World, battle::OfficerId Officer)
{
    if (World.command_state)
        if (const auto* Profile = battle::command::FindProfile(World.command_state->hierarchy, Officer))
            return Profile->command_radius_m.value_or(DefaultSightRadius);
    return DefaultSightRadius;
}

bool HasSight(const battle::World& World, battle::Vec3 From, battle::Vec3 To)
{
    return !battle::SmokeObscures(World, From, To) &&
        (!World.scenario.hill || battle::HillHasLineOfSight(*World.scenario.hill, From, To)) &&
        battle::command::HasLineOfSight(From, To, World.scenario.obstacles);
}

bool IsDirectPlayerOrder(const battle::Order& Order)
{
    // Direct orders have a delivery delay. The immediate holds issued by a delivered group task
    // are its effects on the regiments and should leave the group's delivery status visible.
    return Order.issuer && Order.priority == battle::PlayerOrderPriority && Order.delivery_tick > Order.created_tick;
}

FText ScheduledMoveDetail(const battle::Order& Order, battle::Tick Now)
{
    constexpr auto Rate = FRegimentBattlePlayback::StepsPerSecond;
    if (Order.type != battle::OrderType::MoveTo || Order.delivery_tick <= Now ||
        Order.delivery_tick <= Order.created_tick || Order.delivery_tick - Order.created_tick <= Rate)
        return {};
    return FText::Format(LOCTEXT("ManeuverWaitingTime", "Начало движения через {0} с"),
        FText::AsNumber(1 + (Order.delivery_tick - Now - 1) / Rate));
}

FText FormationOrderBlocker(const battle::World& World, const battle::RegimentState& Regiment)
{
    if (Regiment.panic)
        return LOCTEXT("FormationOrderPanic", "Полк паникует. Сначала соберите его.");
    if (battle::IsDeploying(World, Regiment))
        return LOCTEXT("FormationOrderDeploying", "Полк ещё развёртывается.");
    if (Regiment.melee_engaged)
        return LOCTEXT("FormationOrderMelee", "Полк в рукопашной.");
    return {};
}

FText OrderAction(battle::OrderType Type)
{
    using battle::OrderType;
    switch (Type)
    {
    case OrderType::Hold: return LOCTEXT("OrderHoldAction", "Удерживать позицию");
    case OrderType::MoveTo: return LOCTEXT("OrderMoveAction", "Манёвр");
    case OrderType::Attack: return LOCTEXT("OrderAttackAction", "Атака");
    case OrderType::MeleeAssault: return LOCTEXT("OrderMeleeAssaultAction", "В рукопашную");
    case OrderType::AttachToInfantry: return LOCTEXT("OrderAttachToInfantry", "Присоединиться к пехоте");
    case OrderType::Withdraw:
    case OrderType::FallBack: return LOCTEXT("OrderWithdrawAction", "Отход");
    case OrderType::Rally: return LOCTEXT("OrderRallyAction", "Сбор");
    case OrderType::HoldLine: return LOCTEXT("OrderHoldLineAction", "Держать строй");
    case OrderType::Brace: return LOCTEXT("OrderBraceAction", "Упор");
    case OrderType::Pursue: return LOCTEXT("OrderPursueAction", "Погоня");
    }
    return {};
}

ERegimentPlayerOrder RankOrder(battle::RankPriority Priority)
{
    switch (Priority)
    {
    case battle::RankPriority::RangedFront: return ERegimentPlayerOrder::RankRanged;
    case battle::RankPriority::MeleeFront: return ERegimentPlayerOrder::RankMelee;
    default: return ERegimentPlayerOrder::RankAuto;
    }
}

FText RankActivity(battle::RankPriority Priority)
{
    switch (Priority)
    {
    case battle::RankPriority::RangedFront: return LOCTEXT("RanksRangedFront", "Стрелки впереди");
    case battle::RankPriority::MeleeFront: return LOCTEXT("RanksMeleeFront", "Стрелки под прикрытием");
    default: return LOCTEXT("RanksFromFormation", "По исходному строю");
    }
}

FText FireAction(battle::RegimentFireMode Mode)
{
    using M = battle::RegimentFireMode;
    switch (Mode)
    {
    case M::AtWill: return LOCTEXT("FireOrderAtWill", "Огонь по готовности");
    case M::Conserve: return LOCTEXT("FireOrderConserve", "Беречь боеприпасы");
    case M::Cease: return LOCTEXT("FireOrderCease", "Огонь прекращён");
    case M::TargetRegiment: return LOCTEXT("FireOrderTargetRegiment", "Огонь по полку");
    case M::TargetScreen: return LOCTEXT("FireOrderTargetScreen", "Огонь по застрельщикам");
    case M::TargetArea: return LOCTEXT("FireOrderTargetArea", "Обстрел точки");
    case M::ClearTarget: return LOCTEXT("FireOrderClearTarget", "Снять назначение цели");
    }
    return {};
}

FText PendingRegimentAction(const battle::Command& Command, battle::UnitId Officer,
    battle::OfficerId Issuer, battle::RegimentId Regiment)
{
    if (Command.unit != Officer)
        return {};
    if (Command.kind == battle::CommandKind::IssueOrder)
        return IsDirectPlayerOrder(Command.order) && Command.order.recipient == Regiment && Command.order.issuer == Issuer
            ? OrderAction(Command.order.type) : FText{};
    if (Command.regiment != Regiment)
        return {};
    switch (Command.kind)
    {
    case battle::CommandKind::ReformRegiment:
        return Command.formation.shape == battle::FormationShape::Rectangle ? LOCTEXT("OrderReformAction", "Перестроение")
                                                                          : FormationName(Command.formation.shape);
    case battle::CommandKind::SetRankPriority:
        return Command.rank_priority == battle::RankPriority::Automatic
            ? LOCTEXT("OrderAutoRanks", "Шеренги по обстановке") : RankActivity(Command.rank_priority);
    case battle::CommandKind::SetSkirmishers:
        return Command.skirmishers_enabled ? LOCTEXT("OrderSkirmisherAction", "Выслать застрельщиков")
                                          : LOCTEXT("OrderRecallAction", "Отозвать застрельщиков");
    case battle::CommandKind::SetRegimentFireDirective:
        return FireAction(Command.fire_directive.mode);
    case battle::CommandKind::OrderSiegeAttack:
        return LOCTEXT("OrderBombardmentAction", "Обстрел укреплений");
    case battle::CommandKind::ResumeRegimentInitiative:
        return LOCTEXT("OrderResumeInitiative", "Инициатива полка");
    case battle::CommandKind::SetRegimentBatteryDeployed:
        return Command.battery_deployed ? LOCTEXT("OrderDeployBattery", "Развернуть батарею")
            : LOCTEXT("OrderLimberBattery", "Свернуть батарею");
    case battle::CommandKind::SetRegimentFollowing:
        if (!Command.follow_enabled)
            return LOCTEXT("OrderStopFollowAction", "Прекратить следование");
        return Command.follow_position == battle::RegimentFollowPosition::RearRank
            ? LOCTEXT("OrderFollowRearAction", "Командовать из задней шеренги") : LOCTEXT("OrderFollowAction", "За мной");
    default: return {};
    }
}

struct FCourierAddress
{
    battle::command::NodeId Army, Group;
    battle::OfficerId General;
};

std::optional<FCourierAddress> CourierAddress(const battle::World& World, battle::RegimentId Regiment)
{
    const auto* General = OfficerRecord(World, World.controlled);
    if (!World.command_state || !General || !Regiment || !LivingBlueUnit(World, General->unit))
        return {};
    const auto& Hierarchy = World.command_state->hierarchy;
    const auto Leaf = std::ranges::find(Hierarchy.nodes, Regiment, &battle::command::CommandNode::regiment);
    const auto Army = std::ranges::find(Hierarchy.nodes, General->id, &battle::command::CommandNode::commander);
    if (Leaf == Hierarchy.nodes.end() || Army == Hierarchy.nodes.end() ||
        !battle::command::UsesStaffCourier(World, Army->id, Leaf->parent))
        return {};
    return FCourierAddress{Army->id, Leaf->parent, General->id};
}

bool IsPlayerDispatch(const battle::command::CommandTask& Task, const FCourierAddress& Address)
{
    return Task.author == Address.General && Task.issuer == Address.Army && Task.recipient == Address.Group &&
        Task.priority == battle::PlayerOrderPriority && (Task.action == battle::command::TaskKind::HoldArea ||
            Task.action == battle::command::TaskKind::Attack);
}

void SetCourierRecipient(FRegimentOrderPresentation& Result, const battle::World& World,
    const FCourierAddress& Address, battle::command::TaskKind Action)
{
    const auto* Group = battle::command::FindNode(World.command_state->hierarchy, Address.Group);
    Result.bCourier = true;
    Result.Recipient = Group && !Group->name.empty() ? FText::AsCultureInvariant(UTF8_TO_TCHAR(Group->name.c_str()))
        : FText::Format(LOCTEXT("UnnamedCourierGroup", "Группа {0}"), Address.Group.value);
    Result.Action = OrderAction(Action == battle::command::TaskKind::Attack ? battle::OrderType::Attack : battle::OrderType::Hold);
}

const battle::command::MessageEnvelope* LatestDispatch(const battle::World& World, const FCourierAddress& Address)
{
    const battle::command::MessageEnvelope* Latest = nullptr;
    for (const auto& Message : World.command_state->communications.messages)
    {
        const auto* Task = std::get_if<battle::command::CommandTask>(&Message.payload);
        if (Message.channel == battle::command::DeliveryChannel::Courier && Task && IsPlayerDispatch(*Task, Address) &&
            (!Latest || Message.id.value > Latest->id.value))
            Latest = &Message;
    }
    return Latest;
}

void DescribeDispatchPhase(FRegimentOrderPresentation& Result, battle::command::DeliveryStatus Status, bool bPaused)
{
    using battle::command::DeliveryStatus;
    using Delivery = ERegimentOrderDelivery;
    switch (Status)
    {
    case DeliveryStatus::Queued: Result.Delivery = Delivery::AwaitingCourier; break;
    case DeliveryStatus::InTransit: Result.Delivery = bPaused ? Delivery::Paused : Delivery::InTransit; break;
    case DeliveryStatus::Delivered: Result.Delivery = Delivery::Delivered; break;
    case DeliveryStatus::Expired:
        Result.Delivery = Delivery::Unapplied;
        Result.OrderDetail = LOCTEXT("CourierExpired", "Срок доставки истёк");
        break;
    case DeliveryStatus::Lost:
        Result.Delivery = Delivery::Unapplied;
        Result.OrderDetail = LOCTEXT("CourierLost", "Адъютант не доставил приказ");
        break;
    case DeliveryStatus::RecipientUnavailable:
        Result.Delivery = Delivery::Unapplied;
        Result.OrderDetail = LOCTEXT("CourierNoRecipient", "Командир группы недоступен");
        break;
    }
}

void QueueCourierTask(const battle::World& World, const FCourierAddress& Address,
    battle::command::TaskKind Action, battle::Vec3 Objective,
    std::vector<battle::CommandEnvelope>& Pending, uint64& Sequence)
{
    battle::Command Command;
    Command.kind = battle::CommandKind::IssueCommandTask;
    Command.unit = World.controlled;
    auto& Task = Command.command_task;
    Task.issuer = Address.Army;
    Task.recipient = Address.Group;
    Task.author = Address.General;
    Task.action = Action;
    Task.priority = battle::PlayerOrderPriority;
    Task.intent.objective_position = Objective;
    Pending.push_back({World.tick, Sequence++, Command});
}
}

std::optional<FText> QueueStaffHold(const battle::World& World, std::span<const battle::RegimentId> Recipients,
    std::vector<battle::CommandEnvelope>& Pending, uint64& Sequence)
{
    struct FGroup
    {
        FCourierAddress Address;
        battle::Vec3 Total;
        int32 Count = 0;
    };
    std::map<battle::command::NodeId, FGroup> Groups;
    for (const auto Id : Recipients)
    {
        const auto Address = CourierAddress(World, Id);
        const auto* Regiment = battle::FindRegiment(World, Id);
        if (!Address || !Regiment)
            return {};
        auto& Group = Groups.try_emplace(Address->Group, FGroup{*Address, {}, 0}).first->second;
        Group.Total = Group.Total + Regiment->pose.position;
        ++Group.Count;
    }
    if (Groups.empty())
        return {};
    for (const auto& [Id, Group] : Groups)
        QueueCourierTask(World, Group.Address, battle::command::TaskKind::HoldArea,
            Group.Total * (1.f / float(Group.Count)), Pending, Sequence);
    return FText::Format(LOCTEXT("HoldByCourier", "Удерживать позицию · приказ подготовлен для групп: {0}"),
        int32(Groups.size()));
}

FText QueueScopedAttack(const battle::World& World, const battle::NavigationService& Navigation,
    std::span<const battle::RegimentId> Excluded, std::vector<battle::CommandEnvelope>& Pending, uint64& Sequence)
{
    if (!LivingBlueUnit(World, World.controlled) || !battle::command::CanOrderScopedAttack(World, World.controlled))
        return LOCTEXT("ScopedAttackNeedsHigherOfficer", "Этот приказ доступен командиру группы или армии.");
    const auto Orders = battle::command::PlanScopedAttacks(World, Navigation, World.controlled, Excluded);
    if (Orders.empty())
    {
        if (World.scenario.rules.local_player_signals)
        {
            auto Recipients = Regiments(World, World.controlled);
            std::erase_if(Recipients, [&](auto Id)
            {
                return !battle::CanCommandRegiment(World, World.controlled, Id) ||
                    std::ranges::find(Excluded, Id) != Excluded.end();
            });
            if (!Recipients.empty() && std::ranges::all_of(Recipients, [&](auto Id)
                {
                    return !CourierAddress(World, Id) &&
                        battle::AssessLocalSignal(World, World.controlled, Id).status == battle::LocalSignalStatus::OutOfRange;
                }))
                return LOCTEXT("ScopedAttackOutOfRange", "Полки слишком далеко для прямого приказа. Подойдите ближе.");
        }
        return LOCTEXT("ScopedAttackNoTarget", "Подчинённые части не могут достичь ни одного известного противника.");
    }
    int32 Groups = 0;
    int32 Regiments = 0;
    for (const auto& Order : Orders)
    {
        if (!World.scenario.rules.local_player_signals && Order.kind == battle::CommandKind::IssueOrder)
            if (const auto* Recipient = battle::FindRegiment(World, Order.order.recipient);
                Recipient && IntendedFollow(World, *Recipient, World.controlled, Pending))
            {
                battle::Command Release;
                Release.kind = battle::CommandKind::SetRegimentFollowing;
                Release.unit = World.controlled;
                Release.regiment = Recipient->id;
                Pending.push_back({World.tick, Sequence++, Release});
            }
        Groups += Order.kind == battle::CommandKind::IssueCommandTask;
        Regiments += Order.kind == battle::CommandKind::IssueOrder;
        Pending.push_back({World.tick, Sequence++, Order});
    }
    if (!Groups)
        return FText::Format(LOCTEXT("ScopedAttackRegiments", "Приказ атаковать подготовлен для полков: {0}"), Regiments);
    if (!Regiments)
        return FText::Format(LOCTEXT("ScopedAttackGroups", "Приказ атаковать подготовлен для групп: {0}"), Groups);
    return FText::Format(LOCTEXT("ScopedAttackMixed", "Приказ атаковать подготовлен для групп: {0}, полков: {1}"), Groups, Regiments);
}

battle::RegimentId EnemyAhead(const battle::World& World, const battle::UnitState& Officer, battle::Vec3 Forward)
{
    const auto* Record = OfficerRecord(World, Officer.id);
    if (!Record)
        return {};
    const auto Team = battle::UnitTeam(World, Officer);
    float BestDistance = SightRadius(World, Record->id);
    battle::RegimentId Best;
    for (const auto& Regiment : World.regiments)
    {
        const auto Offset = Regiment.pose.position - Officer.pose.position;
        const auto Distance = battle::Length(Offset);
        if (Regiment.team != Team && Distance <= BestDistance &&
            (!Best || Distance < BestDistance || Regiment.id < Best) &&
            battle::Dot(Offset, Forward) >= .65f * Distance && HasLivingUnit(World, Regiment) &&
            HasSight(World, Officer.pose.position, Regiment.pose.position))
        {
            Best = Regiment.id;
            BestDistance = Distance;
        }
    }
    return Best;
}

bool SeesEnemyAhead(const battle::World& World, const battle::UnitState& Officer, battle::Vec3 Forward)
{
    return bool(EnemyAhead(World, Officer, Forward));
}

static std::optional<FEnemyOrderPick> PointedEnemyOnGround(const battle::World& World, battle::Vec3 Cursor,
    bool bFleeingOnly, bool bDetachedScreen)
{
    const auto* Officer = LivingBlueUnit(World, World.controlled);
    const auto* Record = Officer ? OfficerRecord(World, Officer->id) : nullptr;
    if (!Record || !battle::Finite(Cursor))
        return {};
    const auto Radius = SightRadius(World, Record->id);
    const auto Team = battle::UnitTeam(World, *Officer);
    std::optional<FEnemyOrderPick> Best;
    float BestCursor = CursorRegimentReach;
    float BestSight = Radius;
    for (const auto& Unit : World.units)
    {
        if (!Unit.alive || !Unit.regiment || Unit.skirmisher != bDetachedScreen)
            continue;
        const auto Offset = Cursor - Unit.pose.position;
        const auto CursorDistance = std::hypot(Offset.x, Offset.y);
        if (CursorDistance > BestCursor)
            continue;
        const auto Distance = battle::Distance(Officer->pose.position, Unit.pose.position);
        if (Distance > Radius || (Best && std::tuple(CursorDistance, Distance, Unit.regiment.value, Unit.id.value) >=
            std::tuple(BestCursor, BestSight, Best->Regiment.value, Best->Unit.value)))
            continue;
        const auto* Regiment = battle::FindRegiment(World, Unit.regiment);
        if (!Regiment || Regiment->team == Team || (bFleeingOnly && !Regiment->panic) ||
            !HasSight(World, Officer->pose.position, Unit.pose.position))
            continue;
        Best = FEnemyOrderPick{Unit.regiment, Unit.id, Unit.pose.position};
        BestCursor = CursorDistance;
        BestSight = Distance;
    }
    return Best;
}

battle::RegimentId PointedEnemy(const battle::World& World, battle::Vec3 Cursor, bool bFleeingOnly, bool bDetachedScreen)
{
    const auto Pick = PointedEnemyOnGround(World, Cursor, bFleeingOnly, bDetachedScreen);
    return Pick ? Pick->Regiment : battle::RegimentId{};
}

void FPlayerOrderJournal::Observe(const battle::World& World)
{
    const auto Record = [this](const battle::Order& Order)
    {
        if (!Order.id || !IsDirectPlayerOrder(Order))
            return;
        auto& Latest = Orders.FindOrAdd(Order.issuer.value).FindOrAdd(Order.recipient.value);
        if (Latest.id.value <= Order.id.value)
            Latest = Order;
    };
    for (const auto& Order : World.pending_orders)
        Record(Order);
    for (const auto& Regiment : World.regiments)
        if (Regiment.team == 0 && Regiment.order)
            Record(*Regiment.order);
}

const battle::Order* FPlayerOrderJournal::Latest(battle::RegimentId Regiment, battle::OfficerId Issuer) const
{
    const auto* ByRecipient = Orders.Find(Issuer.value);
    return ByRecipient ? ByRecipient->Find(Regiment.value) : nullptr;
}

std::optional<FIncomingOrder> IncomingOrder(const battle::World& World, battle::UnitId Receiver)
{
    const auto* Officer = OfficerRecord(World, Receiver);
    if (!World.command_state || !Officer)
        return {};
    const auto& Command = *World.command_state;
    const auto Node = std::ranges::find(Command.hierarchy.nodes, Officer->id, &battle::command::CommandNode::commander);
    if (Node == Command.hierarchy.nodes.end() || !Node->parent)
        return {};
    const auto Runtime = std::ranges::find_if(Command.nodes, [&](const auto& Candidate) { return Candidate.node == Node->id; });
    if (Runtime == Command.nodes.end())
        return {};

    using namespace battle::command;
    const CommandTask* Latest = nullptr;
    for (const auto& Task : Runtime->orders)
    {
        if (!Task.received_tick || *Task.received_tick > World.tick ||
            World.tick - *Task.received_tick > 5 * FRegimentBattlePlayback::StepsPerSecond ||
            (Task.issuer != Node->parent && (Task.staff_directive == StaffDirective::None ||
                Task.issuer == Node->id || !StaffTaskAddress(Command.hierarchy, Task))) ||
            Task.status == TaskStatus::Cancelled || Task.status == TaskStatus::Failed)
            continue;
        if (!Latest || std::pair(*Task.received_tick, Task.id) > std::pair(*Latest->received_tick, Latest->id))
            Latest = &Task;
    }
    if (!Latest)
        return {};
    const auto Message = std::ranges::find_if(Command.communications.messages, [&](const auto& Entry)
    {
        const auto* Task = std::get_if<CommandTask>(&Entry.payload);
        return Entry.recipient == Node->id && Entry.sender == Latest->issuer && Task && Task->id == Latest->id;
    });
    if (Message != Command.communications.messages.end() && Message->status != DeliveryStatus::Delivered)
        return {};
    const auto Channel = Message == Command.communications.messages.end() ? DeliveryChannel::Signal : Message->channel;
    return FIncomingOrder{Latest->issuer, Latest->action, Channel, Latest->staff_directive};
}

FText DescribeSiegeTarget(const battle::World& World, const battle::RegimentState& Regiment,
    uint32 Segment, bool bPreview)
{
    if (!Segment || Segment > World.siege_segments.size() || Segment > World.scenario.siege_segments.size())
        return {};
    const auto& Section = World.scenario.siege_segments[Segment - 1];
    const auto Name = Section.kind == battle::SiegeSegmentKind::Gate
        ? LOCTEXT("BatteryGate", "Ворота") : LOCTEXT("BatteryWallSection", "Участок стены");
    const auto Hits = World.siege_segments[Segment - 1].remaining_hits;
    if (!Hits)
        return FText::Format(LOCTEXT("BatteryBreach", "{0} · пролом открыт"), Name);

    using Status = battle::RegimentFireStatus;
    const auto StatusCode = !bPreview && Regiment.fire_discipline == battle::FireDiscipline::Cease
        ? Status::Ceased : battle::AssessRegimentSiegeTarget(World, Regiment.id, Segment);
    FText Activity;
    switch (StatusCode)
    {
    case Status::Ceased: Activity = LOCTEXT("SiegeFireCeased", "Огонь прекращён"); break;
    case Status::NoAmmunition: Activity = LOCTEXT("SiegeFireNoAmmo", "Боеприпасы исчерпаны"); break;
    case Status::OutOfRange: Activity = LOCTEXT("SiegeFireOutOfRange", "Цель вне дальности · смените огневую позицию"); break;
    case Status::ImpossibleShot: Activity = LOCTEXT("SiegeFireImpossibleShot", "Шанс попадания 0% · смените огневую позицию"); break;
    case Status::Waiting: Activity = LOCTEXT("SiegeFireWaiting", "Ожидает остановки или перезарядки"); break;
    case Status::Ready: Activity = LOCTEXT("SiegeFireReady", "Цель в пределах дальности"); break;
    default: break;
    }
    return FText::Format(LOCTEXT("BatterySiegeTarget", "{0} · прочность {1}\n{2}"), Name, FText::AsNumber(Hits), Activity);
}

FText DescribeFireActivity(const battle::World& World, const battle::RegimentState& Regiment)
{
    if (Regiment.siege_target)
        return DescribeSiegeTarget(World, Regiment, Regiment.siege_target, false);
    const auto& Directive = Regiment.fire_directive;
    if (!battle::IsFireDesignation(Directive.mode))
    {
        if (!Regiment.manual_fire_control)
            return FText::GetEmpty();
        const auto Mode = Regiment.fire_discipline == battle::FireDiscipline::Cease ? battle::RegimentFireMode::Cease
            : Regiment.fire_discipline == battle::FireDiscipline::Conserve ? battle::RegimentFireMode::Conserve
            : battle::RegimentFireMode::AtWill;
        return FireAction(Mode);
    }

    FText Designation = FireAction(Directive.mode);
    if (const auto* Target = battle::FindRegiment(World, Directive.target))
        Designation = FText::Format(LOCTEXT("FireDesignation", "{0} · {1}"), Designation, RegimentName(*Target));

    FText Activity;
    using Status = battle::RegimentFireStatus;
    switch (battle::AssessRegimentFireDirective(World, Regiment.id))
    {
    case Status::Ceased: Activity = LOCTEXT("FireStatusCeased", "Огонь прекращён"); break;
    case Status::NoTarget: Activity = LOCTEXT("FireStatusNoTarget", "Цель потеряна"); break;
    case Status::NoAmmunition: Activity = LOCTEXT("FireStatusNoAmmo", "Боеприпасы исчерпаны"); break;
    case Status::Waiting: Activity = LOCTEXT("FireStatusWaiting", "Ожидает возможности открыть огонь"); break;
    case Status::Blocked: Activity = LOCTEXT("FireStatusBlocked", "Линия огня перекрыта"); break;
    case Status::OutOfRange: Activity = LOCTEXT("FireStatusOutOfRange", "Цель вне дальности огня"); break;
    case Status::ImpossibleShot: Activity = LOCTEXT("FireStatusImpossibleShot", "Шанс попадания 0% · цель недостижима"); break;
    case Status::OutsideArc: Activity = LOCTEXT("FireStatusOutsideArc", "Цель вне сектора огня"); break;
    case Status::TerrainObstruction: Activity = LOCTEXT("FireStatusTerrain", "Местность перекрывает линию огня"); break;
    case Status::FriendlyObstruction: Activity = LOCTEXT("FireStatusFriendly", "Свои перекрывают линию огня"); break;
    case Status::MeleeObstruction: Activity = LOCTEXT("FireStatusMelee", "Рукопашная мешает открыть огонь"); break;
    case Status::Ready: Activity = LOCTEXT("FireStatusReady", "Цель в секторе огня"); break;
    case Status::NoDesignation: break;
    }
    return Activity.IsEmpty() ? Designation
        : FText::Format(LOCTEXT("FireDesignationActivity", "{0}\n{1}"), Designation, Activity);
}

FRegimentOrderPresentation DescribeOrder(const battle::World& World, const battle::RegimentState& Regiment,
    std::span<const battle::CommandEnvelope> Pending, bool bPaused, const FPlayerOrderJournal* Journal)
{
    FRegimentOrderPresentation Result;
    const auto* Record = OfficerRecord(World, World.controlled);
    if (const auto Follow = IntendedFollow(World, Regiment, World.controlled, Pending))
        Result.FollowMode = *Follow == battle::RegimentFollowPosition::RearRank
            ? ERegimentFollowMode::OfficerAtRear : ERegimentFollowMode::OfficerInFront;
    const bool bDeploying = battle::IsDeploying(World, Regiment);
    Result.bCanSetRanks = battle::SupportsRankPriority(World, Regiment);
    Result.RankOrder = RankOrder(Regiment.rank_priority);
    if (Result.bCanSetRanks)
        Result.RankActivity = RankActivity(Regiment.rank_layout);
    const auto Address = Regiment.team == 0 ? CourierAddress(World, Regiment.id) : std::nullopt;
    using Delivery = ERegimentOrderDelivery;
    if (Record)
    {
        for (auto It = Pending.rbegin(); It != Pending.rend(); ++It)
        {
            const auto& Command = It->command;
            if (Address && Command.kind == battle::CommandKind::IssueCommandTask && IsPlayerDispatch(Command.command_task, *Address))
                SetCourierRecipient(Result, World, *Address, Command.command_task.action);
            else
                Result.Action = PendingRegimentAction(Command, World.controlled, Record->id, Regiment.id);
            if (!Result.Action.IsEmpty())
            {
                Result.Delivery = bPaused ? Delivery::Paused : Delivery::Queued;
                if (Command.kind == battle::CommandKind::IssueOrder)
                    Result.OrderDetail = ScheduledMoveDetail(Command.order, World.tick);
                if (Command.kind == battle::CommandKind::SetRankPriority)
                    Result.RankOrder = RankOrder(Command.rank_priority);
                break;
            }
        }
    }

    const battle::Order* Latest = nullptr;
    if (Record && Result.Delivery == Delivery::None)
    {
        const auto Newest = [&](const battle::Order& Order)
        {
            if (IsDirectPlayerOrder(Order) && Order.recipient == Regiment.id && Order.issuer == Record->id &&
                (!Latest || Order.id.value > Latest->id.value))
                Latest = &Order;
        };
        if (Regiment.order)
            Newest(*Regiment.order);
        for (const auto& Order : World.pending_orders)
            Newest(Order);
    }
    else if (!Record && Result.Delivery == Delivery::None && Regiment.order)
        Latest = &*Regiment.order;
    const auto* Previous = Journal && Record && Result.Delivery == Delivery::None
        ? Journal->Latest(Regiment.id, Record->id) : nullptr;
    const bool bDisappeared = Previous && (!Latest || Previous->id.value > Latest->id.value);
    if (bDisappeared)
        Latest = Previous;
    const auto* Dispatch = Address && Result.Delivery == Delivery::None ? LatestDispatch(World, *Address) : nullptr;
    if (Dispatch && (!Latest || Dispatch->created_tick > Latest->created_tick))
    {
        SetCourierRecipient(Result, World, *Address, std::get<battle::command::CommandTask>(Dispatch->payload).action);
        DescribeDispatchPhase(Result, Dispatch->status, bPaused);
    }
    else if (Latest)
    {
        using battle::OrderStatus;
        Result.OrderId = Latest->id.value;
        Result.Action = OrderAction(Latest->type);
        if (!bDisappeared && Latest->status == OrderStatus::Pending)
        {
            Result.Delivery = bPaused ? Delivery::Paused : Delivery::InTransit;
            Result.OrderDetail = ScheduledMoveDetail(*Latest, World.tick);
        }
        else if (Latest->status == OrderStatus::Completed)
            Result.Delivery = Delivery::Complete;
        else if (!bDisappeared && Latest->status == OrderStatus::Active)
        {
            Result.Delivery = Delivery::Executing;
            if (Regiment.panic && Latest->type != battle::OrderType::Rally && Latest->type != battle::OrderType::Withdraw)
            {
                Result.Delivery = Delivery::Blocked;
                Result.OrderDetail = LOCTEXT("OrderPausedByPanic", "Полк паникует");
            }
            else if (bDeploying && !Regiment.panic)
            {
                Result.Delivery = Delivery::Blocked;
                Result.OrderDetail = LOCTEXT("OrderPausedByDeployment", "Полк развёртывается");
            }
            else if (!Regiment.melee_engaged && Regiment.march_lane && Regiment.march_lane->order == Latest->id &&
                Regiment.march_lane->detour.empty() && Regiment.march_lane->stalled_seconds >= battle::MarchLane::StallSeconds)
            {
                Result.Delivery = Delivery::Blocked;
                Result.OrderDetail = LOCTEXT("OrderPausedByTraffic", "Полк ждёт, когда освободится проход");
            }
        }
        else
        {
            Result.Delivery = Delivery::Unapplied;
            if (Latest->expiry_tick && Latest->expiry_tick <= World.tick &&
                (Latest->status == OrderStatus::Cancelled || (bDisappeared && Latest->status == OrderStatus::Pending &&
                    Latest->expiry_tick <= Latest->delivery_tick)))
                Result.OrderDetail = LOCTEXT("PlayerOrderExpired", "Истёк срок действия.");
            else if (Latest->status == OrderStatus::Failed)
                Result.OrderDetail = LOCTEXT("PlayerOrderFailed", "Полк не смог выполнить приказ.");
            else if (Latest->status == OrderStatus::Cancelled)
                Result.OrderDetail = LOCTEXT("PlayerOrderCancelled", "Приказ отменён.");
            else
                Result.OrderDetail = LOCTEXT("PlayerOrderUnconfirmed", "Подтверждение от полка не получено.");
        }
    }
    if (!Result.bCourier && Result.Delivery != Delivery::None)
        Result.Recipient = RegimentName(Regiment);

    const bool bFollowing = World.controlled && Regiment.following_officer == World.controlled;
    if (Regiment.panic)
    {
        Result.Follow = bFollowing ? ERegimentFollowStatus::Panic : ERegimentFollowStatus::Off;
        Result.Activity = bFollowing ? LOCTEXT("FollowPanic", "Следование приостановлено · паника")
                                    : LOCTEXT("ActivityPanic", "Паника · отход");
    }
    else if (bDeploying)
    {
        Result.Follow = bFollowing ? ERegimentFollowStatus::Deploying : ERegimentFollowStatus::Off;
        Result.Activity = bFollowing ? LOCTEXT("FollowDeployment", "Следование приостановлено · развёртывание")
                                    : LOCTEXT("ActivityDeploy", "Развёртывается");
    }
    else if (Regiment.melee_engaged)
    {
        Result.Follow = bFollowing ? ERegimentFollowStatus::Melee : ERegimentFollowStatus::Off;
        Result.Activity = bFollowing ? LOCTEXT("FollowMelee", "Следование приостановлено · рукопашная")
                                    : LOCTEXT("ActivityMelee", "В рукопашной");
    }
    else if (battle::IsRecoveringFromMelee(World, Regiment))
    {
        Result.Follow = bFollowing ? ERegimentFollowStatus::Active : ERegimentFollowStatus::Off;
        Result.Activity = LOCTEXT("ActivityMeleeRecovery", "Собирается после рукопашной");
    }
    else if (bFollowing)
    {
        Result.Follow = ERegimentFollowStatus::Active;
        switch (Regiment.follow_position)
        {
        case battle::RegimentFollowPosition::FrontRank:
            Result.Activity = LOCTEXT("ActivityFrontFollow", "Командование из первой шеренги");
            break;
        case battle::RegimentFollowPosition::RearRank:
            Result.Activity = LOCTEXT("ActivityRearFollow", "Командование из задней шеренги");
            break;
        default:
            Result.Activity = LOCTEXT("ActivityFollow", "Следует за вами");
            break;
        }
    }
    else
    {
        switch (Regiment.ai_action)
        {
        case battle::OrderType::Attack:
            if (battle::UsesLinearInfantry(World, Regiment))
                Result.Activity = !battle::IsLinearFiringLine(Regiment)
                    ? LOCTEXT("ActivityBayonetColumn", "Наступает колонной")
                    : Regiment.waypoint < Regiment.route.size()
                        ? LOCTEXT("ActivityFiringLineAdvances", "Линия выходит на огневую позицию")
                        : LOCTEXT("ActivityFiringLineReady", "Линия на огневой позиции");
            else
                Result.Activity = LOCTEXT("ActivityAttack", "Атакует");
            break;
        case battle::OrderType::MoveTo: Result.Activity = LOCTEXT("ActivityMove", "Движется к позиции"); break;
        case battle::OrderType::Withdraw: Result.Activity = LOCTEXT("ActivityWithdraw", "Отходит"); break;
        case battle::OrderType::Rally: Result.Activity = LOCTEXT("ActivityRally", "Собирается"); break;
        case battle::OrderType::Hold: Result.Activity = LOCTEXT("ActivityHold", "Удерживает позицию"); break;
        case battle::OrderType::HoldLine: Result.Activity = LOCTEXT("ActivityLine", "Держит линию"); break;
        case battle::OrderType::FallBack: Result.Activity = LOCTEXT("ActivityFallback", "Отходит"); break;
        case battle::OrderType::Brace: Result.Activity = LOCTEXT("ActivityBrace", "Готов против конницы"); break;
        case battle::OrderType::Pursue: Result.Activity = LOCTEXT("ActivityPursuit", "Преследует"); break;
        case battle::OrderType::MeleeAssault:
            Result.Activity = LOCTEXT("ActivityMeleeAssault", "Идёт в рукопашную");
            break;
        }
    }
    return Result;
}

battle::UnitId PendingOfficer(const battle::World& World, std::span<const battle::CommandEnvelope> Pending)
{
    if (World.outcome != battle::BattleOutcome::Running)
        return {};
    for (auto It = Pending.rbegin(); It != Pending.rend(); ++It)
    {
        const auto& Command = It->command;
        if (Command.kind == battle::CommandKind::ReleaseControl)
            return {};
        if (Command.kind == battle::CommandKind::AcquireControl)
        {
            const auto* Candidate = battle::FindUnit(World, Command.unit);
            return Candidate && Candidate->alive && Candidate->id != World.controlled ? Candidate->id : battle::UnitId{};
        }
    }
    return {};
}

std::optional<FEnemyOrderPick> PointedEnemyRay(const battle::World& World, const FVector& Origin,
    const FVector& Direction, const TOptional<FVector>& Ground, bool bFleeingOnly, bool bDetachedScreen,
    const FMergonFortress* Fortress)
{
    const auto* Officer = LivingBlueUnit(World, World.controlled);
    const auto* Record = Officer ? OfficerRecord(World, Officer->id) : nullptr;
    if (!Record || Origin.ContainsNaN() || Direction.ContainsNaN() || Direction.IsNearlyZero())
        return {};
    const int32 Team = battle::UnitTeam(World, *Officer);
    const float Radius = SightRadius(World, Record->id);
    const auto Ray = Direction.GetSafeNormal();
    const auto CameraPoint = battle::Vec3{float(Origin.X), float(Origin.Y), float(Origin.Z)};
    const bool bOverhead = Ray.Z <= -.6;
    double Length = FVector::Dist(Origin, FVector(Officer->pose.position.x, Officer->pose.position.y,
        Officer->pose.position.z)) + Radius + 4.;
    if (Ground)
        Length = FMath::Min(Length, FVector::Dist(Origin, *Ground) + .05);
    const auto End = Origin + Ray * Length;
    const auto CameraCanSee = [&](battle::Vec3 Feet, double Distance)
    {
        if (!bOverhead && !battle::command::HasLineOfSight(CameraPoint, Feet, World.scenario.obstacles))
            return false;
        // A near-horizontal ray has no ground hit to clip against. Check intervening relief
        // at the actual camera height before accepting a body at the cursor.
        if (!Ground && World.scenario.hill)
        {
            const int32 Steps = FMath::Clamp(FMath::CeilToInt(Distance * 2.), 2, 128);
            for (int32 Step = 1; Step < Steps; ++Step)
            {
                const auto P = Origin + Ray * (Distance * Step / Steps);
                if (P.Z < battle::HillHeight(*World.scenario.hill, {float(P.X), float(P.Y), 0.f}))
                    return false;
            }
        }
        return true;
    };
    float Closest = 1.f;
    std::optional<FEnemyOrderPick> Best;
    for (const auto& Unit : World.units)
    {
        if (!Unit.alive || !Unit.regiment || Unit.skirmisher != bDetachedScreen ||
            battle::Distance(Officer->pose.position, Unit.pose.position) > Radius)
            continue;
        const auto* Regiment = battle::FindRegiment(World, Unit.regiment);
        if (!Regiment || Regiment->team == Team || (bFleeingOnly && !Regiment->panic))
            continue;

        const auto P = Unit.pose.position;
        constexpr double FootRadius = .42;
        const bool bMounted = Unit.troop == battle::UnitTroop::Mounted;
        const bool bEngine = battle::IsSiegeEngine(Unit.platform);
        const double Width = bEngine ? 1.05 : bMounted ? .68 : FootRadius;
        const double Height = bEngine ? 1.45 : bMounted ? 2.55 : 1.85;
        const double GroundZ = Fortress ? Fortress->WalkingHeightCm({100. * P.x, 100. * P.y}) / 100.
            : World.scenario.hill ? battle::HillHeight(*World.scenario.hill, P) : 0.;
        const FVector Feet(P.x, P.y, GroundZ + P.z);
        const FBox Body(Feet - FVector(Width, Width, .08), Feet + FVector(Width, Width, Height));
        FVector Hit, Normal;
        float Fraction = 0.f;
        if (FMath::LineExtentBoxIntersection(Body, Origin, End, FVector::ZeroVector, Hit, Normal, Fraction) &&
            Fraction < Closest && HasSight(World, Officer->pose.position, P) && CameraCanSee(P, Length * Fraction))
        {
            Closest = Fraction;
            Best = FEnemyOrderPick{Regiment->id, Unit.id, P};
        }
    }
    if (Best || !bOverhead || !Ground)
        return Best;
    const battle::Vec3 Point{float(Ground->X), float(Ground->Y), 0.f};
    return PointedEnemyOnGround(World, Point, bFleeingOnly, bDetachedScreen);
}

bool FireTargetAboveArtillery(const battle::World& World, const battle::RegimentState& Source,
    const battle::RegimentState& Target, battle::UnitId TargetUnit)
{
    const auto IsAirborne = [&](battle::UnitId Id)
    {
        const auto* Unit = battle::FindUnit(World, Id);
        return Unit && Unit->alive && battle::IsAirbornePegasus(World, *Unit);
    };
    if (TargetUnit ? !IsAirborne(TargetUnit) :
        (Target.units.empty() || !std::ranges::all_of(Target.units, IsAirborne)))
        return false;
    bool bArtillery = false;
    for (const auto Id : Source.units)
        if (const auto* Unit = battle::FindUnit(World, Id); Unit && Unit->alive)
        {
            if (battle::IsSiegeEngine(Unit->platform))
                bArtillery = true;
            else if (Unit->archer || Unit->ranged_attack.has_value())
                return false;
        }
    return bArtillery;
}

static battle::RegimentId ConfirmEnemyPick(const battle::World& World, const battle::UnitState& Officer,
    const battle::OfficerSpec& Record, std::optional<battle::Vec3> Cursor, battle::RegimentId Target,
    battle::UnitId TargetUnit, bool bFleeingOnly, bool bDetachedScreen)
{
    if (!Cursor)
        return {};
    if (!TargetUnit)
    {
        const auto Pointed = PointedEnemy(World, *Cursor, bFleeingOnly, bDetachedScreen);
        return !Target || Target == Pointed ? Pointed : battle::RegimentId{};
    }
    const auto* Unit = battle::FindUnit(World, TargetUnit);
    const auto* Regiment = battle::FindRegiment(World, Target);
    return Unit && Unit->alive && Regiment && Unit->regiment == Target &&
        Unit->skirmisher == bDetachedScreen && Unit->pose.position == *Cursor &&
        Regiment->team != battle::UnitTeam(World, Officer) && (!bFleeingOnly || Regiment->panic) &&
        battle::Distance(Officer.pose.position, Unit->pose.position) <= SightRadius(World, Record.id) &&
        HasSight(World, Officer.pose.position, Unit->pose.position) ? Target : battle::RegimentId{};
}

battle::UnitId FindOfficer(const battle::World& World, uint64 NodeId)
{
    if (World.command_state)
    {
        const auto& Hierarchy = World.command_state->hierarchy;
        if (NodeId)
        {
            const auto* Node = battle::command::FindNode(Hierarchy, {NodeId});
            return Node ? OfficerForNode(World, *Node) : battle::UnitId{};
        }
        for (auto Level : {battle::command::Level::Regiment, battle::command::Level::Group,
                battle::command::Level::Part, battle::command::Level::Army})
            for (const auto& Node : Hierarchy.nodes)
                if (Node.level == Level)
                    if (const auto Officer = OfficerForNode(World, Node))
                        return Officer;
        return {};
    }
    if (!NodeId)
        for (const auto& Record : World.officers)
            if (!Regiments(World, Record.unit).empty())
                return Record.unit;
    return {};
}

namespace
{
constexpr uint64 MagicPickerFlag = uint64(1) << 63;
constexpr uint64 DragonPickerFlag = uint64(1) << 62;
constexpr uint64 IndependentMeleePickerFlag = uint64(1) << 61;
}

uint64 MagicPickerNode(battle::UnitId Caster)
{
    return MagicPickerFlag | Caster.value;
}

uint64 DragonPickerNode(battle::UnitId Dragon)
{
    return DragonPickerFlag | Dragon.value;
}

uint64 IndependentMeleePickerNode(battle::UnitId Unit)
{
    return IndependentMeleePickerFlag | Unit.value;
}

bool IsDragonPickerNode(uint64 NodeId)
{
    return (NodeId & (MagicPickerFlag | DragonPickerFlag | IndependentMeleePickerFlag)) == DragonPickerFlag;
}

battle::UnitId ResolvePickerUnit(const battle::World& World, uint64 NodeId)
{
    if (IsDragonPickerNode(NodeId))
    {
        const auto* Dragon = LivingBlueUnit(World, {NodeId & ~DragonPickerFlag});
        return Dragon && Dragon->dragon_body_wound_limit ? Dragon->id : battle::UnitId{};
    }
    if ((NodeId & (MagicPickerFlag | DragonPickerFlag | IndependentMeleePickerFlag)) == IndependentMeleePickerFlag)
    {
        const auto* Unit = LivingBlueUnit(World, {NodeId & ~IndependentMeleePickerFlag});
        return Unit && battle::IsIndependentMeleeFigure(World, *Unit) ? Unit->id : battle::UnitId{};
    }
    if (!(NodeId & MagicPickerFlag))
        return FindOfficer(World, NodeId);
    const battle::UnitId Caster{NodeId & ~MagicPickerFlag};
    if (!LivingBlueUnit(World, Caster))
        return {};
    const auto Officer = std::ranges::find(World.officers, Caster, &battle::OfficerSpec::unit);
    return Officer != World.officers.end() &&
        (Officer->magic_school != battle::MagicSchool::None || IsMissionIndividualId(Caster))
        ? Caster : battle::UnitId{};
}

bool CanSelectRegiment(const battle::World& World, battle::UnitId Officer, battle::RegimentId Regiment)
{
    const auto* Target = battle::FindRegiment(World, Regiment);
    return Target && !Target->wall_detachment && (battle::CanCommandRegiment(World, Officer, Regiment) ||
        (World.scenario.rules.local_player_signals && battle::CanTemporarilyCommandRegiment(World, Officer, Regiment)));
}

std::vector<battle::RegimentId> Regiments(const battle::World& World, battle::UnitId Officer)
{
    std::vector<battle::RegimentId> Result;
    if (!LivingBlueUnit(World, Officer))
        return Result;
    for (const auto& Regiment : World.regiments)
        if (Regiment.team == 0 && HasLivingUnit(World, Regiment) &&
            CanSelectRegiment(World, Officer, Regiment.id))
            Result.push_back(Regiment.id);
    return Result;
}

bool IsWallOrder(ERegimentPlayerOrder Order)
{
    using O = ERegimentPlayerOrder;
    return Order == O::Hold || Order == O::HoldLine || Order == O::Attack ||
        Order == O::FireAtWill || Order == O::ConserveFire || Order == O::CeaseFire ||
        Order == O::ClearFireTarget || Order == O::FireSector;
}

std::vector<battle::RegimentId> WallPosts(const battle::World& World, battle::UnitId Officer)
{
    std::vector<std::pair<float, battle::RegimentId>> Nearby;
    for (const auto& Post : World.regiments)
        if (Post.wall_detachment && Post.team == 0)
        {
            const auto Signal = battle::AssessLocalSignal(World, Officer, Post.id);
            if (Signal.status == battle::LocalSignalStatus::Ready)
                Nearby.emplace_back(Signal.distance_m, Post.id);
        }
    std::ranges::sort(Nearby);
    std::vector<battle::RegimentId> Posts;
    for (const auto& [Distance, Id] : Nearby)
        Posts.push_back(Id);
    return Posts;
}

std::vector<battle::RegimentId> HoldRecipients(const battle::World& World, battle::RegimentId Selected, bool bWing)
{
    if (!World.command_state)
        return {};
    const auto* Officer = OfficerRecord(World, World.controlled);
    if (!Officer)
        return {};
    const auto& Nodes = World.command_state->hierarchy.nodes;
    const auto Leader = std::ranges::find(Nodes, Officer->id, &battle::command::CommandNode::commander);
    using battle::command::Level;
    if (Leader == Nodes.end() || Leader->level == Level::Regiment || (bWing && Leader->level != Level::Army))
        return {};
    auto Owned = Regiments(World, World.controlled);
    std::erase_if(Owned, [&](auto Id) { return !battle::CanCommandRegiment(World, World.controlled, Id); });
    if (!bWing)
        return Owned;
    if (std::ranges::find(Owned, Selected) == Owned.end())
        return {};
    // The branch directly beneath the army may contain intermediate command levels.
    const auto Branch = [&](battle::RegimentId Id)
    {
        const auto Leaf = std::ranges::find(Nodes, Id, &battle::command::CommandNode::regiment);
        const auto* Node = Leaf != Nodes.end() ? &*Leaf : nullptr;
        for (size_t Depth = 0; Node && Depth < Nodes.size(); ++Depth)
        {
            if (Node->parent == Leader->id)
                return Node->id;
            Node = battle::command::FindNode(World.command_state->hierarchy, Node->parent);
        }
        return battle::command::NodeId{};
    };
    const auto Wing = Branch(Selected);
    std::erase_if(Owned, [&](battle::RegimentId Id) { return !Wing || Branch(Id) != Wing; });
    return Owned;
}

ERegimentPlayerOrder FormationOrder(battle::FormationShape Shape)
{
    using ShapeType = battle::FormationShape;
    switch (Shape)
    {
    case ShapeType::Wedge: return ERegimentPlayerOrder::Wedge;
    case ShapeType::Square: return ERegimentPlayerOrder::Square;
    case ShapeType::Testudo: return ERegimentPlayerOrder::Testudo;
    case ShapeType::Circle: return ERegimentPlayerOrder::Circle;
    case ShapeType::OpenOrder: return ERegimentPlayerOrder::OpenOrder;
    case ShapeType::Avalanche: return ERegimentPlayerOrder::Avalanche;
    default: return ERegimentPlayerOrder::Line;
    }
}

FText FormationName(battle::FormationShape Shape)
{
    using ShapeType = battle::FormationShape;
    switch (Shape)
    {
    case ShapeType::Wedge: return LOCTEXT("FormationWedge", "Клин");
    case ShapeType::Square: return LOCTEXT("FormationSquare", "Каре");
    case ShapeType::Testudo: return LOCTEXT("FormationTestudo", "Черепаха");
    case ShapeType::Circle: return LOCTEXT("FormationCircle", "Круг");
    case ShapeType::OpenOrder: return LOCTEXT("FormationOpenOrder", "Рассыпной строй");
    case ShapeType::Avalanche: return LOCTEXT("FormationAvalanche", "Лавина");
    default: return FText::GetEmpty();
    }
}

uint8 SpecialFormations(const battle::World& World, const battle::RegimentState& Regiment, FFormationContext Context)
{
    const bool bAncient = Context.Era == TEXT("ancient");
    const bool bMedieval = Context.Era == TEXT("high_medieval") || Context.Era == TEXT("late_medieval");
    const bool bColumnOfHorse = bMedieval || (bAncient && (Context.Faction == TEXT("macedon") || Context.Faction == TEXT("diadochi")));
    const bool bRoman = bAncient && Context.Faction == TEXT("rome");
    const bool bLegion = Context.Era == TEXT("magical_medieval") && Regiment.siege_testudo;
    const bool bNapoleonic = Context.Era == TEXT("napoleonic");
    const bool bSquare = World.scenario.rules.linear_infantry || bNapoleonic ||
        Context.Era == TEXT("great_northern_war");
    const auto Authored = std::ranges::find(World.scenario.regiments, Regiment.id, &battle::RegimentSpec::id);
    if (Authored != World.scenario.regiments.end() &&
        Authored->formation.shape == battle::FormationShape::Avalanche &&
        !Regiment.units.empty() && !Regiment.wall_detachment)
        return RegimentSpecialFormationBit(ERegimentPlayerOrder::Avalanche);
    if (Regiment.loose_skirmish || Regiment.wall_detachment || (!bAncient && !bMedieval && !bSquare && !bLegion))
        return 0;

    size_t Living = 0, HeavyHorse = 0, Swords = 0, Spears = 0, Muskets = 0;
    for (const auto Id : Regiment.units)
    {
        const auto* Unit = battle::FindUnit(World, Id);
        if (!Unit || !Unit->alive)
            continue;
        // A formation of horsemen or infantry cannot be built around a siege platform.
        if (Unit->platform != battle::BattlePlatform::None)
            return 0;
        ++Living;
        if (Unit->troop == battle::UnitTroop::Mounted)
            HeavyHorse += Unit->cavalry == battle::CavalryClass::Heavy;
        else
        {
            Spears += Unit->troop == battle::UnitTroop::Spearman;
            Swords += Unit->troop == battle::UnitTroop::Infantry && !Unit->archer;
            Muskets += battle::UsesGunpowder(Unit->ranged_weapon);
        }
    }

    uint8 Mask = 0;
    if (bColumnOfHorse && Living >= 3 && HeavyHorse == Living)
        Mask |= RegimentSpecialFormationBit(ERegimentPlayerOrder::Wedge);
    if (bSquare && Living >= 2 && Muskets > Living / 2 &&
        std::ranges::none_of(World.scenario.units, [&](const battle::UnitSpec& Unit)
        {
            return Unit.regiment == Regiment.id && !battle::CanUseFormationShape(battle::FormationShape::Square, Unit);
        }))
    {
        if (Living >= 4)
            Mask |= RegimentSpecialFormationBit(ERegimentPlayerOrder::Square);
        if (bNapoleonic)
            Mask |= RegimentSpecialFormationBit(ERegimentPlayerOrder::OpenOrder);
    }
    if ((bRoman || bLegion) && !Regiment.disallow_testudo && Living >= 4 && Swords > Living / 2)
        Mask |= RegimentSpecialFormationBit(ERegimentPlayerOrder::Testudo);
    if ((bAncient || bMedieval) && Living >= 4 && Spears > Living / 2)
        Mask |= RegimentSpecialFormationBit(ERegimentPlayerOrder::Circle);
    return Mask;
}

FText LocalSignalBlocker(battle::LocalSignalStatus Status)
{
    switch (Status)
    {
    case battle::LocalSignalStatus::Ready:
        return {};
    case battle::LocalSignalStatus::OutOfRange:
        return LOCTEXT("LocalSignalTooFar", "Слишком далеко от полка. Подойдите ближе для прямого приказа.");
    case battle::LocalSignalStatus::NoOfficer:
        return LOCTEXT("NeedControlledOfficer", "Возьмите управление офицером.");
    case battle::LocalSignalStatus::NoRegiment:
        return LOCTEXT("NeedLivingRegiment", "Выберите полк, в котором остались бойцы.");
    case battle::LocalSignalStatus::EnemyRegiment:
    case battle::LocalSignalStatus::OutsideCommand:
        return LOCTEXT("RegimentOutsideCommand", "Этот полк не подчиняется выбранному офицеру.");
    }
    return {};
}

FText LocalSignalText(const battle::LocalSignalAssessment& Signal)
{
    if (Signal.status != battle::LocalSignalStatus::Ready && Signal.status != battle::LocalSignalStatus::OutOfRange)
        return LocalSignalBlocker(Signal.status);
    FNumberFormattingOptions Metres;
    Metres.SetMaximumFractionalDigits(1);
    return FText::Format(LOCTEXT("LocalSignalDistance", "До полка {0} м · радиус {1} м"),
        FText::AsNumber(Signal.distance_m, &Metres), FText::AsNumber(Signal.range_m, &Metres));
}

FText QueueOrder(const battle::World& World, const battle::NavigationService&,
    battle::RegimentId RegimentId, ERegimentPlayerOrder Order, std::optional<battle::Vec3> Cursor,
    std::vector<battle::CommandEnvelope>& Pending, uint64& NextSequence, FFormationContext FormationContext,
    battle::RegimentId Target, bool bDetachedScreen, battle::UnitId TargetUnit, uint32 SiegeSegment)
{
    if (World.outcome != battle::BattleOutcome::Running)
        return LOCTEXT("BattleFinished", "Бой завершён.");
    const auto* Officer = LivingBlueUnit(World, World.controlled);
    const auto* Record = Officer ? OfficerRecord(World, Officer->id) : nullptr;
    if (!Record)
        return LOCTEXT("NeedControlledOfficer", "Возьмите управление офицером.");
    const auto* Regiment = battle::FindRegiment(World, RegimentId);
    if (!Regiment || !HasLivingUnit(World, *Regiment))
        return LOCTEXT("NeedLivingRegiment", "Выберите полк, в котором остались бойцы.");
    if (Regiment->team != 0 || (!Regiment->wall_detachment && !CanSelectRegiment(World, Officer->id, RegimentId)))
        return LOCTEXT("RegimentOutsideCommand", "Этот полк не подчиняется выбранному офицеру.");
    if (Regiment->wall_detachment && (!World.scenario.rules.local_player_signals || !IsWallOrder(Order)))
        return LOCTEXT("StationaryWallOrders", "Пост на стене принимает только приказы удержания и огня.");

    const auto Follow = IntendedFollow(World, *Regiment, Officer->id, Pending);
    const auto RequestedFollow = Order == ERegimentPlayerOrder::FollowRearRank
        ? battle::RegimentFollowPosition::RearRank : battle::RegimentFollowPosition::BehindOfficer;
    const bool bFrontLead = Order == ERegimentPlayerOrder::TacticalLeadFront;
    const bool bStopFollow = (Order == ERegimentPlayerOrder::Follow || Order == ERegimentPlayerOrder::FollowRearRank ||
        (bFrontLead && Regiment->follow_position == battle::RegimentFollowPosition::FrontRank)) &&
        Follow == RequestedFollow;
    if (World.scenario.rules.local_player_signals && !bStopFollow)
    {
        const auto Blocker = LocalSignalBlocker(battle::AssessLocalSignal(World, Officer->id, RegimentId).status);
        if (!Blocker.IsEmpty())
            return Blocker;
    }

    if (bFrontLead && !bStopFollow && !battle::CanEnterFrontRank(World, *Regiment, *Officer))
        return LOCTEXT("TacticalFrontRankDistance", "Подойдите к передней шеренге своего полка.");

    if (Cursor && !battle::Finite(*Cursor))
        Cursor.reset();

    const auto Queue = [&](battle::Command Command)
    {
        Command.unit = Officer->id;
        Command.regiment = RegimentId;
        Pending.push_back({World.tick, NextSequence++, Command});
    };
    const auto SetFollow = [&](bool bEnable, battle::RegimentFollowPosition Position = battle::RegimentFollowPosition::BehindOfficer)
    {
        battle::Command Command;
        Command.kind = battle::CommandKind::SetRegimentFollowing;
        Command.follow_enabled = bEnable;
        Command.follow_position = Position;
        Queue(Command);
    };
    const bool bDeploying = battle::IsDeploying(World, *Regiment);

    switch (Order)
    {
    case ERegimentPlayerOrder::AttackSiegeSegment:
    {
        if (!battle::IsSiegeAttacker(World, Regiment->team) || !battle::SiegeSegmentIntact(World, SiegeSegment))
            return LOCTEXT("BombardmentNeedsTarget", "Укажите целые ворота или участок стены.");
        if (std::ranges::none_of(Regiment->units, [&](const auto Id)
            {
                const auto* Unit = battle::FindUnit(World, Id);
                return Unit && Unit->alive && Unit->platform == battle::BattlePlatform::Catapult;
            }))
            return LOCTEXT("BombardmentNeedsCatapult", "Выберите батарею с действующей катапультой.");
        battle::Command Command;
        Command.kind = battle::CommandKind::OrderSiegeAttack;
        Command.siege_segment = SiegeSegment;
        Queue(Command);
        return LOCTEXT("BombardmentQueued", "Цель передаётся расчётам катапульт.");
    }
    case ERegimentPlayerOrder::Attack:
    case ERegimentPlayerOrder::FireAtWill:
    case ERegimentPlayerOrder::ConserveFire:
    case ERegimentPlayerOrder::CeaseFire:
    case ERegimentPlayerOrder::ClearFireTarget:
    case ERegimentPlayerOrder::FireArea:
    {
        const bool bArea = Order == ERegimentPlayerOrder::FireArea;
        const bool bFireCapable = std::ranges::any_of(Regiment->units, [&](const auto Id)
        {
            const auto* Unit = battle::FindUnit(World, Id);
            return Unit && Unit->alive && (bArea ? Unit->platform == battle::BattlePlatform::FieldGun
                : Unit->archer || Unit->ranged_attack.has_value() || battle::IsSiegeEngine(Unit->platform));
        });
        if (!bFireCapable)
            return LOCTEXT("FireOrderRequiresWeapons", "В полку нет действующих стрелков или орудий.");
        using Mode = battle::RegimentFireMode;
        battle::Command Command;
        Command.kind = battle::CommandKind::SetRegimentFireDirective;
        auto& Directive = Command.fire_directive;
        switch (Order)
        {
        case ERegimentPlayerOrder::Attack:
        {
            const auto Pointed = ConfirmEnemyPick(World, *Officer, *Record, Cursor, Target, TargetUnit,
                false, bDetachedScreen);
            if (!Pointed)
                return LOCTEXT("FireNeedsExplicitTarget", "Выберите видимого противника для обстрела.");
            if (const auto* Enemy = battle::FindRegiment(World, Pointed);
                Enemy && FireTargetAboveArtillery(World, *Regiment, *Enemy, TargetUnit))
                return LOCTEXT("ArtilleryCannotAimAtAirborneTarget", "Артиллерия не может обстреливать пегасов в воздухе.");
            Directive.mode = bDetachedScreen ? Mode::TargetScreen : Mode::TargetRegiment;
            Directive.target = Pointed;
            break;
        }
        case ERegimentPlayerOrder::FireArea:
            if (!Cursor)
                return LOCTEXT("FireNeedsArea", "Укажите точку обстрела.");
            Directive.mode = Mode::TargetArea;
            Directive.point = *Cursor;
            break;
        case ERegimentPlayerOrder::ConserveFire: Directive.mode = Mode::Conserve; break;
        case ERegimentPlayerOrder::CeaseFire: Directive.mode = Mode::Cease; break;
        case ERegimentPlayerOrder::ClearFireTarget: Directive.mode = Mode::ClearTarget; break;
        default: Directive.mode = Mode::AtWill; break;
        }
        Queue(Command);
        return {};
    }
    case ERegimentPlayerOrder::ResumeInitiative:
    {
        battle::Command Command;
        Command.kind = battle::CommandKind::ResumeRegimentInitiative;
        Queue(Command);
        return {};
    }
    case ERegimentPlayerOrder::DeployBattery:
    case ERegimentPlayerOrder::LimberBattery:
    {
        bool bLight = false, bHeavy = false;
        for (const auto Id : Regiment->units)
            if (const auto* Unit = battle::FindUnit(World, Id); Unit && Unit->platform == battle::BattlePlatform::FieldGun)
            {
                bLight |= Unit->alive && Unit->field_gun_class == battle::FieldGunClass::Light;
                bHeavy |= Unit->field_gun_class == battle::FieldGunClass::Heavy;
            }
        if (!bLight || bHeavy)
            return LOCTEXT("LimberNeedsLightBattery", "В походное положение переводятся лёгкие полевые орудия.");
        if (Regiment->panic || Regiment->melee_engaged)
            return FormationOrderBlocker(World, *Regiment);
        battle::Command Command;
        Command.kind = battle::CommandKind::SetRegimentBatteryDeployed;
        Command.battery_deployed = Order == ERegimentPlayerOrder::DeployBattery;
        Queue(Command);
        return {};
    }
    case ERegimentPlayerOrder::RankAuto:
    case ERegimentPlayerOrder::RankRanged:
    case ERegimentPlayerOrder::RankMelee:
    {
        if (!battle::SupportsRankPriority(World, *Regiment))
            return LOCTEXT("RanksNeedMixedRegiment", "Для смены шеренг в полку нужны стрелки и прикрытие.");
        const auto Priority = Order == ERegimentPlayerOrder::RankRanged ? battle::RankPriority::RangedFront
            : Order == ERegimentPlayerOrder::RankMelee ? battle::RankPriority::MeleeFront : battle::RankPriority::Automatic;
        battle::Command Command;
        Command.kind = battle::CommandKind::SetRankPriority;
        Command.rank_priority = Priority;
        Queue(Command);
        return FText::GetEmpty();
    }
    case ERegimentPlayerOrder::Line:
    case ERegimentPlayerOrder::Column:
    case ERegimentPlayerOrder::NarrowFrontage:
    case ERegimentPlayerOrder::WidenFrontage:
    case ERegimentPlayerOrder::Wedge:
    case ERegimentPlayerOrder::Square:
    case ERegimentPlayerOrder::Testudo:
    case ERegimentPlayerOrder::Circle:
    case ERegimentPlayerOrder::OpenOrder:
    case ERegimentPlayerOrder::Avalanche:
    {
        if (Regiment->panic)
            return LOCTEXT("ReformDuringPanic", "Сначала соберите паникующий полк.");
        if (Regiment->melee_engaged)
            return LOCTEXT("ReformDuringMelee", "Полк в рукопашной. Перестроение невозможно.");
        if (bDeploying)
            return LOCTEXT("ReformDuringDeployment", "Дождитесь окончания развёртывания.");

        const auto Living = std::ranges::count_if(Regiment->units, [&](battle::UnitId Id)
        {
            const auto* Unit = battle::FindUnit(World, Id);
            return Unit && Unit->alive;
        });
        const auto* PendingReform = MostRecentCommand(Pending, World.tick, RegimentId, battle::CommandKind::ReformRegiment);
        const auto& Current = PendingReform ? PendingReform->formation : Regiment->formation;
        using ShapeType = battle::FormationShape;
        const auto Special = RegimentSpecialFormationBit(Order);
        const bool bLine = Order == ERegimentPlayerOrder::Line;
        const bool bWiden = Order == ERegimentPlayerOrder::WidenFrontage;
        const bool bAdjustFrontage = bWiden || Order == ERegimentPlayerOrder::NarrowFrontage;
        auto Formation = Current;
        if (bAdjustFrontage)
        {
            if (Current.shape != ShapeType::Rectangle && Current.shape != ShapeType::OpenOrder)
                return LOCTEXT("FrontageRequiresRectangle", "Ширину можно менять в линии, колонне и рассыпном строю.");
            if (std::ranges::any_of(Regiment->units, [&](battle::UnitId Id)
                {
                    const auto* Unit = battle::FindUnit(World, Id);
                    return Unit && battle::IsSiegeEngine(Unit->platform);
                }))
                return LOCTEXT("ArtilleryFixedFrontage", "Орудия батареи стоят в один ряд.");

            const uint32 MaxFiles = uint32(Living);
            const uint32 Files = FMath::Clamp(Current.columns, 1u, MaxFiles);
            if (bWiden && Files == MaxFiles)
                return LOCTEXT("FrontageAtMaximum", "Каждый боец уже занимает место в первой шеренге.");
            if (!bWiden && Files == 1)
                return LOCTEXT("FrontageAtMinimum", "Полк уже выстроен по одному.");
            Formation.columns = bWiden ? Files + 1 : Files - 1;
        }
        else
        {
            const auto Authored = std::ranges::find(World.scenario.regiments, RegimentId, &battle::RegimentSpec::id);
            if (Authored == World.scenario.regiments.end())
                return LOCTEXT("NoAuthoredFormation", "Для этого полка не задан строй.");
            if (Special && !(SpecialFormations(World, *Regiment, FormationContext) & Special))
                return LOCTEXT("FormationNotAvailable", "Этот строй недоступен выбранному полку.");
            const auto Shape = Order == ERegimentPlayerOrder::Wedge ? ShapeType::Wedge
                : Order == ERegimentPlayerOrder::Square ? ShapeType::Square
                : Order == ERegimentPlayerOrder::Testudo ? ShapeType::Testudo
                : Order == ERegimentPlayerOrder::Circle ? ShapeType::Circle
                : Order == ERegimentPlayerOrder::OpenOrder ? ShapeType::OpenOrder
                : Order == ERegimentPlayerOrder::Avalanche ? ShapeType::Avalanche
                : bLine && Authored->formation.shape == ShapeType::Avalanche ? ShapeType::Avalanche
                : ShapeType::Rectangle;
            Formation = Order == ERegimentPlayerOrder::Column
                ? battle::TravelColumnFormation(Authored->formation) : Authored->formation;
            Formation.columns = std::min(Formation.columns, uint32(Living));
            if (Order == ERegimentPlayerOrder::Column && battle::IsSiegeAttacker(World, Regiment->team))
                Formation.columns = std::min(Formation.columns, 2u);
            if (Shape == ShapeType::Testudo)
                Formation.columns = uint32(FMath::CeilToInt(FMath::Sqrt(double(Living))));
            if (Shape == ShapeType::OpenOrder ||
                (!Special && Shape != ShapeType::Avalanche && battle::UsesLinearInfantry(World, *Regiment)))
                Formation = battle::LinearInfantryFormation(Authored->formation, uint32(Living),
                    bLine || Shape == ShapeType::OpenOrder);
            Formation.shape = Shape;
        }
        const bool bPinAutomaticFormation = World.scenario.rules.tactical_command &&
            Regiment->march_corridor && !PendingReform;
        if (Formation == Current && !bPinAutomaticFormation)
            return LOCTEXT("FormationAlreadySet", "Этот строй уже выбран.");
        if (!battle::CanReformRegimentHere(World, *Regiment, Formation))
            return LOCTEXT("FormationObstructed", "Здесь недостаточно места для выбранного строя.");

        battle::Command Command;
        Command.kind = battle::CommandKind::ReformRegiment;
        Command.formation = Formation;
        Queue(Command);
        if (bAdjustFrontage)
            return FText::Format(LOCTEXT("FrontageOrdered", "Позиций по фронту — {0}."), FText::AsNumber(Formation.columns));
        if (Special || Formation.shape == ShapeType::Avalanche)
            return FText::Format(LOCTEXT("SpecialFormationOrdered", "Новый строй — {0}."), FormationName(Formation.shape));
        return bLine ? LOCTEXT("LineOrdered", "Приказано развернуться в линию.")
                     : LOCTEXT("ColumnOrdered", "Приказано построиться в колонну.");
    }
    case ERegimentPlayerOrder::Follow:
    case ERegimentPlayerOrder::FollowRearRank:
    case ERegimentPlayerOrder::TacticalLeadFront:
        if (!bStopFollow && (Regiment->panic || Regiment->melee_engaged || bDeploying))
            return FormationOrderBlocker(World, *Regiment);
        SetFollow(!bStopFollow, RequestedFollow);
        if (bStopFollow)
            return LOCTEXT("FollowStopped", "Следование отменено.");
        if (Order == ERegimentPlayerOrder::Follow && battle::CanEnterFrontRank(World, *Regiment, *Officer))
            return LOCTEXT("FollowFrontStarted", "Займите первую шеренгу со свитой. Клавиша движения вперёд ведёт полк.");
        return Order == ERegimentPlayerOrder::FollowRearRank
            ? LOCTEXT("FollowRearStarted", "Полк подведёт заднюю шеренгу к вам и свите. Клавиша движения вперёд ведёт полк.")
            : LOCTEXT("FollowStarted", "Приказано следовать за офицером.");

    case ERegimentPlayerOrder::Skirmishers:
    {
        if (!World.scenario.rules.local_melee || Regiment->skirmisher_count == 0)
            return LOCTEXT("NoSkirmishers", "В этом полку нет отряда застрельщиков.");
        const auto* PendingScreen = MostRecentCommand(Pending, World.tick, RegimentId, battle::CommandKind::SetSkirmishers);
        const bool bEnabled = PendingScreen ? PendingScreen->skirmishers_enabled : Regiment->skirmishers_enabled;
        if (!bEnabled)
        {
            if (!battle::Commander(World, RegimentId))
                return LOCTEXT("SkirmishersNeedCaptain", "Для выдвижения застрельщиков нужен командир полка.");
            if (Regiment->panic || bDeploying || Regiment->melee_engaged)
                return LOCTEXT("SkirmishersUnavailable", "Полк сейчас не может выдвинуть застрельщиков.");
            if (!std::ranges::any_of(Regiment->units, [&](battle::UnitId Id)
                {
                    const auto* Unit = battle::FindUnit(World, Id);
                    return Unit && Unit->alive && Unit->archer && Unit->control != battle::ControlMode::PlayerControlled;
                }))
                return LOCTEXT("NoLivingArchers", "В полку не осталось стрелков для отряда застрельщиков.");
        }
        battle::Command Command;
        Command.kind = battle::CommandKind::SetSkirmishers;
        Command.skirmishers_enabled = !bEnabled;
        Queue(Command);
        return bEnabled ? LOCTEXT("SkirmishersRecalled", "Приказано вернуть застрельщиков в строй.")
                        : LOCTEXT("SkirmishersSent", "Приказано выдвинуть застрельщиков.");
    }
    case ERegimentPlayerOrder::Hold:
    case ERegimentPlayerOrder::HoldLine:
    case ERegimentPlayerOrder::Brace:
    case ERegimentPlayerOrder::MeleeAssault:
    case ERegimentPlayerOrder::Pursue:
    case ERegimentPlayerOrder::Withdraw:
    case ERegimentPlayerOrder::Rally:
        break;
    default:
        return {};
    }

    if (Regiment->panic && Order != ERegimentPlayerOrder::Withdraw && Order != ERegimentPlayerOrder::Rally)
        return LOCTEXT("OrderDuringPanic", "Полк паникует. Отдайте приказ на сбор.");

    battle::Command Command;
    Command.kind = battle::CommandKind::IssueOrder;
    auto& Direct = Command.order;
    Direct.issuer = Record->id;
    Direct.recipient = RegimentId;
    Direct.priority = battle::PlayerOrderPriority;
    Direct.created_tick = World.tick;
    Direct.delivery_tick = World.tick + FRegimentBattlePlayback::StepsPerSecond;
    if (Order == ERegimentPlayerOrder::MeleeAssault || Order == ERegimentPlayerOrder::Pursue)
    {
        if (std::ranges::any_of(Regiment->units, [&](const auto Id)
            {
                const auto* Unit = battle::FindUnit(World, Id);
                return Unit && Unit->alive && battle::IsSiegeEngine(Unit->platform);
            }))
            return LOCTEXT("BatteryCannotAssault", "Батарея не может атаковать врукопашную.");
        const bool bPursue = Order == ERegimentPlayerOrder::Pursue;
        const auto Pointed = ConfirmEnemyPick(World, *Officer, *Record, Cursor, Target, TargetUnit, bPursue, false);
        const auto* Enemy = battle::FindRegiment(World, Pointed);
        if (!Enemy)
            return bPursue ? LOCTEXT("NoVisibleFleeingEnemy", "Укажите видимый отступающий вражеский полк.")
                : LOCTEXT("NoVisibleEnemy", "Укажите видимый вражеский полк.");
        Direct.type = bPursue ? battle::OrderType::Pursue : battle::OrderType::MeleeAssault;
        Direct.target_regiment = Enemy->id;
        Direct.point = Enemy->pose.position;
    }
    else if (Order == ERegimentPlayerOrder::Withdraw || Order == ERegimentPlayerOrder::Rally)
    {
        Direct.type = Order == ERegimentPlayerOrder::Rally || Regiment->panic
            ? battle::OrderType::Rally : battle::OrderType::Withdraw;
        Direct.point = Regiment->rally_point;
    }
    else
    {
        Direct.type = Order == ERegimentPlayerOrder::Brace ? battle::OrderType::Brace :
            Order == ERegimentPlayerOrder::HoldLine ? battle::OrderType::HoldLine : battle::OrderType::Hold;
        Direct.point = Regiment->pose.position;
    }
    if (Follow && !World.scenario.rules.local_player_signals)
        SetFollow(false);
    Queue(Command);
    return {};
}

namespace
{
uint32 ManeuverFileLimit(const battle::World& World, const battle::RegimentState& Regiment)
{
    const auto Count = uint32(Regiment.units.size());
    if (Regiment.formation.shape == battle::FormationShape::Avalanche)
        return Count;
    const auto Authored = std::ranges::find(World.scenario.regiments, Regiment.id, &battle::RegimentSpec::id);
    if (Authored != World.scenario.regiments.end() &&
        Authored->formation.shape == battle::FormationShape::Avalanche)
        return std::min(Count, battle::TravelColumnFormation(Authored->formation).columns);
    return Count;
}

battle::FormationSpec ArrivalFormation(const battle::RegimentState& Regiment, uint32 Columns)
{
    auto Form = Regiment.formation;
    Form.columns = Columns;
    if (Form.shape != battle::FormationShape::Avalanche)
        Form.shape = battle::FormationShape::Rectangle;
    if (Regiment.loose_skirmish)
        battle::OpenSkirmishSpacing(Form);
    return Form;
}
}

battle::FormationFootprint ManeuverArrivalFootprint(const battle::RegimentState& Regiment,
    const FManeuverRoute& Route)
{
    if (!Route.Columns || Regiment.units.empty())
        return battle::Footprint(Regiment);
    const auto Count = uint32(Regiment.units.size());
    return battle::Footprint(ArrivalFormation(Regiment, FMath::Clamp(*Route.Columns, 1u, Count)), Count);
}

FText DescribeCharge(const battle::World& World, const battle::RegimentState& Regiment)
{
    if (!World.scenario.rules.regiment_tactics || Regiment.units.empty())
        return {};
    const auto* Rider = battle::FindUnit(World, Regiment.units.front());
    if (!Rider || !battle::IsHorseCavalry(*Rider))
        return {};
    using Phase = battle::CavalryPhase;
    const auto Stage = Regiment.cavalry_phase;
    const float Needed = battle::HorseCavalryTuning(*Rider).charge_runup_m;
    const float Run = Regiment.charge_runup_m;
    if (Regiment.flight_capable && Regiment.pose.position.z > 0.f)
        return LOCTEXT("ChargeLand", "Для натиска опуститесь на землю");
    if (Regiment.panic || Regiment.disordered || battle::IsDeploying(World, Regiment))
        return LOCTEXT("ChargeDisorder", "Натиск недоступен · соберите строй");
    if (Stage == Phase::Impact)
        return LOCTEXT("ChargeImpact", "Контакт · первая волна натиска");
    if (Stage == Phase::Reform || battle::IsRecoveringFromMelee(World, Regiment))
        return Regiment.melee_engaged ? LOCTEXT("ChargeRecover", "Для нового натиска отойдите · Tab → 5")
            : LOCTEXT("ChargeReform", "Сбор после боя · дождитесь строя");
    if (Regiment.melee_engaged)
        return LOCTEXT("ChargeStalled", "Ближний бой · отойдите для разгона");
    if (battle::IsWithdrawing(Regiment.ai_action))
        return LOCTEXT("ChargeDeparting", "Отход · дайте полку развернуться");
    if (Regiment.officer_order.action == battle::OfficerOrderAction::Advance)
        return LOCTEXT("ChargeVoice", "Рывок без удара · для атаки Tab → 4");
    if (Stage == Phase::Approach)
    {
        const auto Pace = Run >= Needed ? LOCTEXT("ChargePace", "Разгон набран · держите курс")
            : Run > .01f ? LOCTEXT("ChargeKeepPace", "Разгон · двигайтесь по прямой")
            : LOCTEXT("ChargeNoPace", "Нет скорости · освободите путь");
        return FText::Format(LOCTEXT("ChargeProgress", "{0}\n{1} / {2} м"), Pace,
            FText::AsNumber(FMath::FloorToFloat(Run * 10.f) / 10.f), FText::AsNumber(Needed));
    }
    return FText::Format(LOCTEXT("ChargeReady", "Натиск · Tab → 4 и цель\nНужно {0} м разгона по прямой"), FText::AsNumber(Needed));
}

FText DescribeManeuver(const battle::World& World, const battle::RegimentState& Regiment, const FManeuverRoute& Route)
{
    const auto Foot = ManeuverArrivalFootprint(Regiment, Route);
    const auto Files = Route.Columns.value_or(Regiment.formation.columns);
    FNumberFormattingOptions Meters;
    Meters.SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
    const auto Size = FText::Format(LOCTEXT("ManeuverSize", "По фронту {0}/{1} · {2} × {3} м\nДо цели {4} м"),
        Files, uint32(Regiment.units.size()), FText::AsNumber(Foot.width_m, &Meters),
        FText::AsNumber(Foot.depth_m, &Meters),
        FText::AsNumber(battle::Distance(Route.Start.position, Route.Goal.position), &Meters));
    auto Detail = FormationOrderBlocker(World, Regiment);
    if (Detail.IsEmpty() && World.scenario.rules.local_player_signals)
        Detail = LocalSignalBlocker(battle::AssessLocalSignal(World, World.controlled, Route.Id).status);
    if (Detail.IsEmpty())
    {
        if (Route.TrafficConflict)
            Detail = LOCTEXT("ManeuverConflict", "Путь пересекается с другим приказом");
        else if (Route.bFrontageBlocked)
            Detail = LOCTEXT("ManeuverSizeBlocked", "Здесь тесно. Сузьте строй или смените точку.");
        else if (!Route.bReachable)
            Detail = Route.bRedoubtStation ? LOCTEXT("RedoubtUnavailable", "Для этого строя нет свободной доступной позиции в редуте.")
                : LOCTEXT("ManeuverBlocked", "Для выбранного строя нет прохода.");
        else if (Route.CorridorColumns)
            Detail = FText::Format(LOCTEXT("ManeuverCorridor", "В теснине полк пойдёт колонной · бойцов по фронту {0}"),
                Route.CorridorColumns);
        else if (Route.bFixedFrontage)
            Detail = LOCTEXT("BatteryWidth", "Батарея разворачивается в одну шеренгу");
        else if (Route.Columns && Files == Regiment.units.size())
            Detail = LOCTEXT("ManeuverFullWidth", "Предел ширины · все в одной шеренге");
        else if (Route.Columns && Files == ManeuverFileLimit(World, Regiment))
            Detail = LOCTEXT("ManeuverColumnLimit", "Предел ширины походной колонны");
        else if (Route.Columns && Files == 1)
            Detail = LOCTEXT("ManeuverOneFile", "Минимум · один боец по фронту");
    }
    return Detail.IsEmpty() ? Size : FText::Format(LOCTEXT("ManeuverDetail", "{0}\n{1}"), Size, Detail);
}

namespace
{
std::optional<battle::World> FieldManeuverPlanningWorld(const battle::World& World,
    const battle::RegimentState& Mover, bool bGrouped)
{
    if (!World.scenario.rules.tactical_command || World.scenario.fortress || bGrouped)
        return {};

    // A plotting officer knows the terrain and friendly traffic. Live enemy poses
    // are used only by the simulation when the order reaches the regiment.
    battle::World Planning;
    Planning.tick = World.tick;
    Planning.scenario.rules = World.scenario.rules;
    Planning.scenario.field_bounds = World.scenario.field_bounds;
    Planning.scenario.hill = World.scenario.hill;
    Planning.scenario.obstacles = World.scenario.obstacles;
    const auto Friendly = [&](const auto& Regiment) { return Regiment.team == Mover.team; };
    std::ranges::copy_if(World.scenario.regiments, std::back_inserter(Planning.scenario.regiments), Friendly);
    std::ranges::copy_if(World.regiments, std::back_inserter(Planning.regiments), Friendly);
    // Keep the mover's roster for reform checks. The other regiments need their
    // footprints plus their lead and any bodies with special passage rules.
    std::vector<battle::UnitId> Leads;
    for (const auto& Regiment : Planning.regiments)
        if (!Regiment.units.empty())
            Leads.push_back(Regiment.units.front());
    std::ranges::sort(Leads);
    for (const auto& Unit : World.units)
    {
        if (Unit.regiment == Mover.id || std::ranges::binary_search(Leads, Unit.id) ||
            ((Unit.platform != battle::BattlePlatform::None || Unit.dragon_body_wound_limit || Unit.time_skiff) &&
                battle::FindRegiment(Planning, Unit.regiment)))
            Planning.units.push_back(Unit);
    }
    return Planning;
}

battle::PathResult PlottedMarch(const battle::NavigationService& Navigation, const battle::World& World,
    const battle::RegimentState& Regiment, battle::Pose Goal, bool bFallback, bool bGrouped, bool bExplicitFrontage)
{
    const bool bPassAllies = !bFallback && !bGrouped &&
        battle::CanPlanAlliedGroundPassage(World, Regiment, Goal.position);
    if (World.scenario.rules.tactical_command && !World.scenario.fortress &&
        !bFallback && !bGrouped && !bExplicitFrontage)
        return battle::FindCorridorMarchRoute(Navigation, World, Regiment, Goal.position, Goal.yaw, bPassAllies);
    if (bPassAllies)
        return battle::FindGroundMarchRoute(Navigation, World, Regiment, Goal.position, Goal.yaw);
    return battle::FindFormationRoute(Navigation, World, Regiment, Goal,
        bFallback && battle::PreserveFallbackFacing(World, Regiment, Goal.position));
}
}

std::vector<FManeuverRoute> PreviewManeuver(const battle::World& World, const battle::NavigationService& Navigation,
    battle::RegimentId Reference, battle::Vec3 Begin, std::optional<battle::Vec3> End, bool bGroup, bool bPreserveFacing,
    std::span<const battle::CommandEnvelope> Pending, bool bAllowFortressTransit)
{
    const auto* Anchor = battle::FindRegiment(World, Reference);
    const auto Owned = Regiments(World, World.controlled);
    if (!Anchor || Anchor->units.empty() || std::ranges::find(Owned, Reference) == Owned.end() ||
        (bGroup && !battle::CanCommandRegiment(World, World.controlled, Reference)) ||
        !battle::Finite(Begin) || (End && !battle::Finite(*End)))
        return {};

    battle::Pose Destination{Begin, Anchor->pose.yaw};
    std::optional<uint32> Columns;
    bool bFixedFrontage = false;
    if (End && !bGroup && !bPreserveFacing)
    {
        const auto Edge = *End - Begin;
        const float Width = std::hypot(Edge.x, Edge.y);
        if (Width >= 1.f)
        {
            // Snap the dragged edge to a whole file. Extra mouse travel must not displace
            // the first end, even when every rider is already in the front rank.
            const uint32 Count = uint32(Anchor->units.size());
            bFixedFrontage = std::ranges::any_of(Anchor->units, [&](const auto Id)
            {
                const auto* Unit = battle::FindUnit(World, Id);
                return Unit && battle::IsSiegeEngine(Unit->platform);
            });
            const auto WidthFor = [&](uint32 Files)
            {
                return battle::Footprint(ArrivalFormation(*Anchor, Files), Count).width_m;
            };
            uint32 Low = bFixedFrontage ? Count : 1;
            uint32 High = bFixedFrontage ? Count : ManeuverFileLimit(World, *Anchor);
            while (Low < High)
            {
                const uint32 Mid = Low + (High - Low + 1) / 2;
                if (WidthFor(Mid) <= Width + .0001f)
                    Low = Mid;
                else
                    High = Mid - 1;
            }
            Columns = Low;
            Destination.position = Begin + Edge * (.5f * WidthFor(Low) / Width);
            Destination.yaw = std::atan2(Edge.y, Edge.x) - battle::Pi * .5f;
            if (battle::Dot(battle::Forward(Destination.yaw), Destination.position - Anchor->pose.position) < 0)
                Destination.yaw = std::remainder(Destination.yaw + battle::Pi, 2.f * battle::Pi);
        }
    }

    const auto* Redoubt = bPreserveFacing ? nullptr :
        battle::RedoubtInteriorAt(World.scenario.obstacles, Destination.position);
    std::vector<battle::FormationBlock> Stations;
    if (Redoubt)
    {
        std::map<battle::RegimentId, const battle::Order*> Latest;
        for (const auto& Envelope : Pending)
            if (Envelope.command.kind == battle::CommandKind::IssueOrder)
                Latest[Envelope.command.order.recipient] = &Envelope.command.order;
        for (const auto& [Id, Order] : Latest)
        {
            const auto* Other = battle::FindRegiment(World, Id);
            if (Other && Id != Reference && Order->type == battle::OrderType::MoveTo &&
                battle::RedoubtInteriorAt(World.scenario.obstacles, Order->point) == Redoubt)
                Stations.push_back({{Order->point, Order->facing.value_or(Other->pose.yaw)},
                    battle::RedoubtStationFootprint(*Other, Order->move_columns)});
        }
    }

    const auto Parent = [&](battle::RegimentId Id) -> battle::command::NodeId
    {
        if (!World.command_state)
            return {};
        const auto& Nodes = World.command_state->hierarchy.nodes;
        const auto Node = std::ranges::find(Nodes, Id, &battle::command::CommandNode::regiment);
        return Node == Nodes.end() ? battle::command::NodeId{} : Node->parent;
    };
    const auto Group = Parent(Reference);
    const bool bSeparateRoutes = Redoubt || (bGroup && std::ranges::any_of(Owned, [&](const auto Id)
    {
        const auto* Member = battle::FindRegiment(World, Id);
        return (Id == Reference || (Group && Parent(Id) == Group && battle::CanCommandRegiment(World, World.controlled, Id))) &&
            Member && battle::RedoubtInteriorAt(World.scenario.obstacles, Member->pose.position);
    }));
    std::vector<FManeuverRoute> Routes;
    std::vector<battle::RegimentId> Members;
    const auto Translation = Destination.position - Anchor->pose.position;
    for (auto Id : Owned)
    {
        if (Id != Reference && (!bGroup || !Group || Parent(Id) != Group ||
            !battle::CanCommandRegiment(World, World.controlled, Id)))
            continue;
        Members.push_back(Id);
        const auto* Regiment = battle::FindRegiment(World, Id);
        battle::Pose Goal{Regiment->pose.position + Translation, bGroup ? Regiment->pose.yaw : Destination.yaw};
        auto& Route = Routes.emplace_back(FManeuverRoute{Id, Regiment->pose, Goal, {}, {}, false});
        Route.bIndependentRoute = bSeparateRoutes;
        Route.Columns = Columns;
        Route.bFixedFrontage = bFixedFrontage;
        if (Regiment->panic || Regiment->melee_engaged || battle::IsDeploying(World, *Regiment))
            continue;
        if (bGroup && !bSeparateRoutes)
        {
            Route.bReachable = true;
            Route.Path = {Goal};
            continue;
        }
        Route.bRedoubtStation = Redoubt != nullptr;
        const auto Field = FieldManeuverPlanningWorld(World, *Regiment, bGroup || Redoubt != nullptr);
        const auto& Planning = Field ? *Field : World;
        auto Path = Redoubt ? battle::FindRedoubtRoute(Navigation, World, *Regiment, *Redoubt,
            Destination.position, Stations, Route.Columns) :
            PlottedMarch(Navigation, Planning, *Regiment, Goal, bPreserveFacing,
                bGroup && !bSeparateRoutes, Route.Columns.has_value());
        if ((Path.status != battle::Status::Ok || Path.waypoints.empty()) &&
            bAllowFortressTransit && !bGroup && !bPreserveFacing && !Redoubt)
        {
            Path = battle::FindFortressTransitRoute(World, *Regiment, Goal);
            Route.bFortressTransit = Path.status == battle::Status::Ok;
        }
        if (Path.status != battle::Status::Ok || Path.waypoints.empty())
        {
            Route.bFrontageBlocked = bool(Field) && Route.Columns.has_value();
            continue;
        }
        if (Redoubt)
            Route.Goal = Goal = Path.waypoints.back();
        battle::RegimentState AtGoal;
        AtGoal.id = Regiment->id;
        AtGoal.pose = Goal;
        AtGoal.formation = Regiment->formation;
        if (Route.Columns)
            AtGoal.formation = ArrivalFormation(*Regiment, *Route.Columns);
        AtGoal.units = Regiment->units;
        if (!Redoubt && (Route.Columns || Route.bFortressTransit) &&
            ((Route.Columns && Regiment->wall_detachment) ||
                battle::FindFormationRoute(Navigation, Planning, AtGoal, Goal).status != battle::Status::Ok ||
                !battle::FormationRouteSegmentClear(Planning, AtGoal, Goal)))
        {
            Route.bFrontageBlocked = Route.Columns.has_value();
            continue;
        }
        Route.CorridorColumns = Path.corridor_columns;
        Route.Path = std::move(Path.waypoints);
        Route.bReachable = true;
        if (Redoubt)
            Stations.push_back({Goal, battle::RedoubtStationFootprint(*Regiment, Route.Columns)});
    }
    if (bGroup && !bSeparateRoutes && Members.size() == 1)
        return PreviewManeuver(World, Navigation, Reference, Begin, {}, false, bPreserveFacing, Pending);
    if (bGroup && !bSeparateRoutes && !Members.empty())
    {
        const auto Shared = battle::FindFormationGroupRoute(Navigation, World, Members, Translation);
        for (auto& Route : Routes)
        {
            Route.Path.clear();
            Route.bReachable = Shared.status == battle::Status::Ok;
            const auto Offset = Route.Start.position - Routes.front().Start.position;
            for (const auto& Point : Shared.waypoints)
                Route.Path.push_back({Point.position + Offset, Route.Start.yaw});
        }
    }
    return Routes;
}

namespace
{
using FTimePath = std::vector<battle::TimedFormationPose>;

bool ValidPlottedRoute(const battle::World& World, const FManeuverRoute& R)
{
    const auto* Regiment = battle::FindRegiment(World, R.Id);
    return Regiment && !Regiment->units.empty() && !Regiment->panic && !Regiment->melee_engaged &&
        !battle::IsDeploying(World, *Regiment) && R.Start == Regiment->pose && battle::Finite(R.Goal) &&
        !R.Path.empty() && battle::Distance(R.Path.back().position, R.Goal.position) < .001f &&
        std::ranges::all_of(R.Path, [](const auto& P) { return battle::Finite(P); }) &&
        (!R.Columns || (*R.Columns > 0 && *R.Columns <= Regiment->units.size()));
}

std::vector<FTimePath> TimePaths(const battle::World& World, std::span<const FManeuverRoute> Routes,
    battle::OrderType Type, battle::MovementPace Pace, float Delay, bool bSynchronized)
{
    std::vector<FTimePath> Paths(Routes.size());
    if (Routes.size() == 1 && Routes.front().bFortressTransit)
    {
        const auto& Route = Routes.front();
        const auto& Regiment = *battle::FindRegiment(World, Route.Id);
        // The breach queue controls arrival time. Treat the destination as reserved while the order is live.
        Paths.front().push_back({0.f, Route.Goal, ManeuverArrivalFootprint(Regiment, Route)});
        return Paths;
    }
    std::vector<float> Speeds;
    for (size_t I = 0; I < Routes.size(); ++I)
    {
        const auto& Regiment = *battle::FindRegiment(World, Routes[I].Id);
        Speeds.push_back(battle::PreviewManeuverTravelSpeed(World, Regiment, Type, Pace, bSynchronized));
        auto& Path = Paths[I];
        Path.push_back({0.f, Routes[I].Start, battle::Footprint(Regiment)});
        if (Delay > 0.f)
            Path.push_back({Delay, Routes[I].Start, Path.front().footprint});
    }
    // Each group member has the same waypoint count and translates at the slowest member's pace.
    for (size_t K = 0; K < Routes.front().Path.size(); ++K)
    {
        const auto From = Paths.front().back().pose;
        const auto To = Routes.front().Path[K];
        const float Turn = std::remainder(To.yaw - From.yaw, 2.f * battle::Pi);
        if (std::abs(Turn) > .0001f)
        {
            const auto& Regiment = *battle::FindRegiment(World, Routes.front().Id);
            const bool bTactics = World.scenario.rules.regiment_tactics;
            const float Pressure = 1.f - .35f * Regiment.artillery_pressure;
            float Rate = Regiment.turn_rate * Pressure * (bTactics
                ? (1.f - .35f * Regiment.fatigue) * (Regiment.disordered ? .65f : 1.f) : 1.f);
            if (bTactics && !Regiment.panic && Speeds.front() > 0.f)
            {
                // Estimate the same outer-file pace as the simulation on level ground.
                const auto Footprint = Paths.front().back().footprint;
                const float Body = Regiment.formation.body_radius_m;
                const float Radius = std::hypot(Footprint.width_m * .5f - Body, Footprint.depth_m * .5f - Body);
                if (Radius > 0.f)
                    Rate = FMath::Min(Rate, Speeds.front() * Pressure / Radius);
            }
            if (Rate <= 0.f)
                return Paths;
            const int Steps = FMath::CeilToInt(std::abs(Turn) / .08f);
            for (int Step = 1; Step <= Steps; ++Step)
            {
                const auto Last = Paths.front().back();
                Paths.front().push_back({Last.seconds + std::abs(Turn) / (Rate * Steps),
                    {From.position, From.yaw + Turn * float(Step) / Steps}, Last.footprint});
            }
        }
        const float Distance = battle::Distance(From.position, To.position);
        const int Steps = FMath::CeilToInt(Distance); // Resolve local terrain speed along long straight legs.
        for (int Step = 1; Step <= Steps; ++Step)
        {
            float Duration = 0.f;
            std::vector<battle::Pose> Ends;
            for (size_t I = 0; I < Routes.size(); ++I)
            {
                const auto& Regiment = *battle::FindRegiment(World, Routes[I].Id);
                const auto Start = Paths[I].back().pose;
                const auto Goal = Routes[I].Path[K];
                const auto End = Step == Steps ? Goal.position :
                    Start.position + (Goal.position - Start.position) * (1.f / (Steps - Step + 1));
                const auto Troop = battle::FindUnit(World, Regiment.units.front())->troop;
                float Speed = Speeds[I] * battle::TerrainSpeedMultiplier(Start.position, End,
                    World.scenario.obstacles, Troop, Speeds[I]);
                if (World.scenario.hill)
                    Speed *= battle::HillUphillSpeedMultiplier(*World.scenario.hill, Start.position, End, Troop, Speeds[I]);
                if (Speed <= 0.f)
                    return Paths;
                Duration = std::max(Duration, battle::Distance(Start.position, End) / Speed);
                Ends.push_back({End, Goal.yaw});
            }
            if (Duration > 0.f)
                for (size_t I = 0; I < Routes.size(); ++I)
                {
                    const auto Last = Paths[I].back();
                    Paths[I].push_back({Last.seconds + Duration, Ends[I], Last.footprint});
                }
        }
    }
    for (size_t I = 0; I < Routes.size(); ++I)
        if (Routes[I].Columns)
            Paths[I].back().footprint = ManeuverArrivalFootprint(*battle::FindRegiment(World, Routes[I].Id), Routes[I]);
    return Paths;
}

struct FReservedPath
{
    battle::RegimentId Id;
    FTimePath Path;
    bool bFortressTransit = false;
};

float PlottedDepartureDelay(const battle::World& World, battle::RegimentId Id, battle::OrderType Type)
{
    const auto* Officer = LivingBlueUnit(World, World.controlled);
    const auto* Record = Officer ? OfficerRecord(World, Officer->id) : nullptr;
    if (!Record)
        return 1.f;
    battle::Command Command{battle::CommandKind::IssueOrder};
    Command.unit = Officer->id;
    Command.order.type = Type;
    Command.order.recipient = Id;
    Command.order.issuer = Record->id;
    Command.order.priority = battle::PlayerOrderPriority;
    Command.order.created_tick = World.tick;
    Command.order.delivery_tick = World.tick + FRegimentBattlePlayback::StepsPerSecond;
    const auto Launch = battle::PreviewPersonalOrderDelivery(World, Command);
    return float(Launch - World.tick) / FRegimentBattlePlayback::StepsPerSecond;
}

std::vector<FReservedPath> PendingManeuverPaths(const battle::World& World, const battle::NavigationService& Navigation,
    std::span<const FManeuverRoute> Routes, std::span<const battle::CommandEnvelope> Pending)
{
    struct FPendingRoute
    {
        const battle::Order* Order;
        battle::Tick Delivery;
    };
    std::map<battle::RegimentId, FPendingRoute> Latest;
    const auto Remember = [&](const battle::Order& Order, battle::Tick Delivery)
    {
        const auto* Regiment = battle::FindRegiment(World, Order.recipient);
        if (Regiment && Regiment->team == 0 && !Regiment->units.empty() &&
            std::ranges::find(Routes, Order.recipient, &FManeuverRoute::Id) == Routes.end())
            Latest[Order.recipient] = {&Order, Delivery};
    };
    if (World.scenario.fortress)
        for (const auto& Regiment : World.regiments)
            if (Regiment.fortress_transit && Regiment.order &&
                Regiment.order->status == battle::OrderStatus::Active &&
                Regiment.fortress_transit->order == Regiment.order->id)
                Remember(*Regiment.order, Regiment.order->delivery_tick);
    for (const auto& Order : World.pending_orders)
        Remember(Order, Order.delivery_tick);
    for (const auto& Envelope : Pending)
        if (Envelope.command.kind == battle::CommandKind::IssueOrder)
            Remember(Envelope.command.order,
                std::max(Envelope.tick, battle::PreviewPersonalOrderDelivery(World, Envelope.command)));
    using FGroupKey = std::tuple<battle::OfficerId, battle::Tick, uint64, battle::RegimentId>;
    std::map<FGroupKey, std::vector<battle::RegimentId>> Groups;
    for (const auto& [Id, Route] : Latest)
    {
        const auto* Order = Route.Order;
        if (Order->type == battle::OrderType::MoveTo || Order->type == battle::OrderType::FallBack)
            Groups[{Order->issuer, Route.Delivery, Order->maneuver_group,
                Order->maneuver_group ? battle::RegimentId{} : Id}].push_back(Id);
    }
    std::vector<FReservedPath> Reserved;
    for (const auto& [Key, Members] : Groups)
    {
        const auto& FirstRoute = Latest.at(Members.front());
        const auto& First = *FirstRoute.Order;
        const auto& Lead = *battle::FindRegiment(World, Members.front());
        const auto Shared = Members.size() > 1 ? battle::FindFormationGroupRoute(Navigation, World, Members,
            First.point - Lead.pose.position) : battle::PathResult{};
        std::vector<FManeuverRoute> Other;
        for (const auto Id : Members)
        {
            const auto& Order = *Latest.at(Id).Order;
            const auto& Regiment = *battle::FindRegiment(World, Id);
            const battle::Pose Goal{Order.point, Order.facing.value_or(Regiment.pose.yaw)};
            auto& R = Other.emplace_back(FManeuverRoute{Id, Regiment.pose, Goal, Order.move_columns, {}, true});
            if (Members.size() == 1)
            {
                R.bFortressTransit = Regiment.fortress_transit && Regiment.order && &Order == &*Regiment.order;
                if (!R.bFortressTransit)
                {
                    const auto Field = FieldManeuverPlanningWorld(World, Regiment, Order.maneuver_group != 0);
                    auto Path = PlottedMarch(Navigation, Field ? *Field : World, Regiment, Goal,
                        Order.type == battle::OrderType::FallBack, Order.maneuver_group != 0, Order.move_columns.has_value());
                    if ((Path.status != battle::Status::Ok || Path.waypoints.empty()) &&
                        Order.type == battle::OrderType::MoveTo && !Order.maneuver_group)
                        R.bFortressTransit = battle::FindFortressTransitRoute(World, Regiment, Goal).status == battle::Status::Ok;
                    R.Path = std::move(Path.waypoints);
                }
            }
            else
                for (const auto& P : Shared.waypoints)
                    R.Path.push_back({P.position + (Regiment.pose.position - Lead.pose.position), Regiment.pose.yaw});
        }
        const auto DelayTicks = FirstRoute.Delivery - std::min(FirstRoute.Delivery, World.tick);
        auto Occupied = TimePaths(World, Other, First.type, First.pace,
            float(DelayTicks) / FRegimentBattlePlayback::StepsPerSecond, First.maneuver_group != 0);
        for (size_t J = 0; J < Occupied.size(); ++J)
            Reserved.push_back({Other[J].Id, std::move(Occupied[J]), Other[J].bFortressTransit});
    }
    return Reserved;
}

std::optional<FManeuverConflict> FirstConflict(const FTimePath& Path, std::span<const FReservedPath> Reserved,
    bool bFortressTransit = false)
{
    std::optional<FManeuverConflict> First;
    for (const auto& [Id, Other, bOtherFortressTransit] : Reserved)
    {
        if (bFortressTransit && bOtherFortressTransit)
        {
            // BattleCore schedules both crossings. Only the two arrival formations can conflict here.
            const auto& Goal = Path.back();
            const auto& OtherGoal = Other.back();
            if (battle::RectanglesOverlap(Goal.pose, Goal.footprint, OtherGoal.pose, OtherGoal.footprint))
                return FManeuverConflict{Id, Goal.pose.position, 0.f, true};
        }
        else if (const auto Hit = battle::FirstFormationRouteConflict(Path, Other);
            Hit && (!First || Hit->seconds < First->Seconds))
            First = FManeuverConflict{Id, Hit->position, Hit->seconds};
    }
    return First;
}
}

void CheckManeuverConflicts(const battle::World& World, const battle::NavigationService& Navigation,
    std::span<FManeuverRoute> Routes, battle::OrderType Type, battle::MovementPace Pace,
    std::span<const battle::CommandEnvelope> Pending)
{
    for (auto& Route : Routes)
    {
        Route.WaitTicks = 0;
        if (Route.TrafficConflict)
        {
            Route.TrafficConflict.reset();
            Route.bReachable = true;
        }
    }
    if (Routes.empty())
        return;
    const bool bSeparate = Routes.size() > 1 && Routes.front().bIndependentRoute;
    if ((!bSeparate && !World.scenario.fortress && Pending.empty() && World.pending_orders.empty()) ||
        std::ranges::any_of(Routes, [&](const auto& R) { return !R.bReachable ||
            (!bSeparate && R.Path.size() != Routes.front().Path.size()) || !ValidPlottedRoute(World, R); }))
        return;
    auto Reserved = PendingManeuverPaths(World, Navigation, Routes, Pending);
    if (!bSeparate)
    {
        if (Reserved.empty())
            return;
        const bool bSynchronized = Routes.size() > 1;
        const float Delay = bSynchronized ? 1.f : PlottedDepartureDelay(World, Routes.front().Id, Type);
        const auto Paths = TimePaths(World, Routes, Type, Pace, Delay, bSynchronized);
        for (size_t I = 0; I < Routes.size(); ++I)
        {
            auto& Route = Routes[I];
            if ((Route.TrafficConflict = FirstConflict(Paths[I], Reserved, Route.bFortressTransit)))
                Route.bReachable = false;
        }
        return;
    }

    std::vector<FTimePath> Paths;
    std::vector<float> Delays;
    for (auto& Route : Routes)
    {
        Delays.push_back(PlottedDepartureDelay(World, Route.Id, Type));
        Paths.emplace_back(std::move(TimePaths(World, {&Route, 1}, Type, Pace, Delays.back(), false).front()));
    }
    const auto External = Reserved.size();
    // Try both entrance orders: the formation nearest the gate may have to leave its post first.
    for (bool bReverse : {false, true})
    {
        Reserved.resize(External);
        for (size_t J = 0; J < Routes.size(); ++J)
        {
            const size_t I = bReverse ? Routes.size() - 1 - J : J;
            auto& Route = Routes[I];
            auto Path = Paths[I];
            Route.WaitTicks = 0;
            Route.bReachable = true;
            const auto Permanent = std::ranges::any_of(Reserved, [&](const auto& Entry) {
                const auto& End = Entry.Path.back();
                return battle::RectanglesOverlap(Path.back().pose, Path.back().footprint, End.pose, End.footprint);
            });
            // Keep the preview responsive even when nobody can clear the entrance.
            constexpr unsigned MaxWaitSeconds = 60;
            while ((Route.TrafficConflict = FirstConflict(Path, Reserved)))
            {
                if (Permanent || Route.WaitTicks >= MaxWaitSeconds * FRegimentBattlePlayback::StepsPerSecond)
                {
                    Route.bReachable = false;
                    break;
                }
                // As soon as we schedule a deliberate wait, delivery uses the full
                // signal delay plus that wait, just as the submitted packet does.
                const float DelayChange = Route.WaitTicks ? 1.f : 2.f - Delays[I];
                Route.WaitTicks += FRegimentBattlePlayback::StepsPerSecond;
                for (size_t K = 1; K < Path.size(); ++K)
                    Path[K].seconds += DelayChange;
            }
            if (!Route.bReachable)
                break;
            Reserved.push_back({Route.Id, std::move(Path)});
        }
        if (Reserved.size() == External + Routes.size())
            return;
        if (!bReverse)
            for (auto& Route : Routes)
            {
                Route.bReachable = true;
                Route.TrafficConflict.reset();
                Route.WaitTicks = 0;
            }
    }
}

FText QueueManeuver(const battle::World& World, std::span<const FManeuverRoute> Routes, battle::OrderType Type,
    battle::MovementPace Pace, std::vector<battle::CommandEnvelope>& Pending, uint64& Sequence,
    const battle::NavigationService& Navigation)
{
    if (World.scenario.rules.local_player_signals)
        for (const auto& Route : Routes)
        {
            const auto Blocker = LocalSignalBlocker(battle::AssessLocalSignal(World, World.controlled, Route.Id).status);
            if (!Blocker.IsEmpty())
                return Blocker;
        }

    std::vector<FManeuverRoute> Checked(Routes.begin(), Routes.end());
    CheckManeuverConflicts(World, Navigation, Checked, Type, Pace, Pending);
    const FManeuverConflict* First = nullptr;
    for (const auto& R : Checked)
        if (R.TrafficConflict && (!First || R.TrafficConflict->Seconds < First->Seconds))
            First = &*R.TrafficConflict;
    if (First && First->bDestinationOverlap)
        return FText::Format(LOCTEXT("ManeuverDestinationOccupied", "Позиция уже назначена полку №{0}."), First->Other.value);
    if (First)
        return FText::Format(LOCTEXT("ManeuverTraffic", "Через {0} с путь займёт полк №{1}."),
            FMath::RoundToInt(First->Seconds), First->Other.value);
    if (Checked.empty() || (Type != battle::OrderType::MoveTo && Type != battle::OrderType::FallBack) ||
        (Routes.size() > 1 && Type != battle::OrderType::MoveTo) ||
        std::ranges::any_of(Checked, [&](const auto& R) { return !R.bReachable ||
            (!R.bIndependentRoute && R.Path.size() != Routes.front().Path.size()) || !ValidPlottedRoute(World, R); }))
    {
        for (const auto& Route : Routes)
            if (const auto* Regiment = battle::FindRegiment(World, Route.Id))
            {
                const auto Reason = FormationOrderBlocker(World, *Regiment);
                if (!Reason.IsEmpty())
                    return FText::Format(LOCTEXT("ManeuverBlocker", "{0} · {1}"), RegimentName(*Regiment), Reason);
            }
        if (std::ranges::any_of(Routes, [](const auto& R) { return R.bRedoubtStation && !R.bReachable; }))
            return LOCTEXT("RedoubtUnavailable", "Для этого строя нет свободной доступной позиции в редуте.");
        if (World.scenario.rules.tactical_command &&
            std::ranges::any_of(Routes, [](const auto& R) { return R.bFrontageBlocked; }))
            return LOCTEXT("ManeuverFrontageBlocked", "Маршрут или точка развёртывания не подходят для заданной ширины.");
        return LOCTEXT("ManeuverBlocked", "Для выбранного строя нет прохода.");
    }
    const auto* Officer = LivingBlueUnit(World, World.controlled);
    const auto* Record = Officer ? OfficerRecord(World, Officer->id) : nullptr;
    if (!Record || World.outcome != battle::BattleOutcome::Running)
        return LOCTEXT("NeedControlledOfficer", "Возьмите управление офицером.");
    const auto Owned = Regiments(World, Officer->id);
    if (std::ranges::any_of(Routes, [&](const auto& Route) { return std::ranges::find(Owned, Route.Id) == Owned.end(); }))
        return LOCTEXT("RegimentOutsideCommand", "Этот полк не подчиняется выбранному офицеру.");

    const uint64 ManeuverGroup = Routes.size() > 1 && !Routes.front().bIndependentRoute ? Sequence + 1 : 0;
    for (const auto& Route : Checked)
    {
        if (const auto* Regiment = battle::FindRegiment(World, Route.Id);
            !World.scenario.rules.local_player_signals && IntendedFollow(World, *Regiment, Officer->id, Pending))
        {
            battle::Command Release;
            Release.kind = battle::CommandKind::SetRegimentFollowing;
            Release.unit = Officer->id;
            Release.regiment = Route.Id;
            Pending.push_back({World.tick, Sequence++, Release});
        }
        battle::Command Command;
        Command.kind = battle::CommandKind::IssueOrder;
        Command.unit = Officer->id;
        Command.regiment = Route.Id;
        auto& Order = Command.order;
        Order.type = Type;
        Order.issuer = Record->id;
        Order.recipient = Route.Id;
        Order.point = Route.Goal.position;
        Order.facing = Route.Goal.yaw;
        Order.move_columns = Route.Columns;
        Order.pace = Pace;
        Order.maneuver_group = ManeuverGroup;
        Order.priority = battle::PlayerOrderPriority;
        Order.created_tick = World.tick;
        Order.delivery_tick = World.tick + FRegimentBattlePlayback::StepsPerSecond + Route.WaitTicks;
        if (Route.WaitTicks)
        {
            // A regiment may already be marching. Hold its plotted start until its turn to enter.
            auto Hold = Command;
            Hold.order.type = battle::OrderType::Hold;
            Hold.order.point = Route.Start.position;
            Hold.order.facing = Route.Start.yaw;
            Hold.order.delivery_tick = World.tick;
            Hold.order.move_columns.reset();
            Pending.push_back({World.tick, Sequence++, std::move(Hold)});
        }
        Pending.push_back({World.tick, Sequence++, Command});
    }
    const auto LastDeparture = std::ranges::max_element(Checked, {}, &FManeuverRoute::WaitTicks);
    if (LastDeparture != Checked.end() && LastDeparture->WaitTicks)
        return FText::Format(LOCTEXT("ManeuverQueuedInSequence", "Приказ передан. Последний полк подождёт перед началом движения ещё {0} с."),
            FMath::CeilToInt(float(LastDeparture->WaitTicks) / FRegimentBattlePlayback::StepsPerSecond));
    return FText::Format(LOCTEXT("ManeuverQueued", "Манёвр передаётся. Полков {0}."), Routes.size());
}

battle::UnitId PersonalTarget(const battle::World& World, float AimYaw, bool bDragonBreathOnly, bool bReadyOnly)
{
    const auto* Officer = LivingBlueUnit(World, World.controlled);
    if (!Officer || !std::isfinite(AimYaw))
        return {};
    const bool bDragon = Officer->dragon_body_wound_limit > 0;
    if (!bDragon)
    {
        if (bDragonBreathOnly)
            return {};
        const auto* Regiment = battle::FindRegiment(World, Officer->regiment);
        if (Regiment && Regiment->autonomous_single_figure)
            return battle::SelectControlledFigureTarget(World, *Officer, AimYaw);
        if (!OfficerRecord(World, Officer->id))
            return {};
    }
    const bool bLow = Officer->pose.position.z <= battle::FlightHeight(battle::FlightAltitude::Low) + .05f;
    const bool bCanBreathe = bDragon && bLow && Officer->ranged_attack && Officer->ammunition_remaining;
    if ((bDragon && !bLow) || (bDragonBreathOnly && !bCanBreathe))
        return {};
    const float ClawRange = Officer->weapon.range;
    if (ClawRange <= 0.f && !bCanBreathe)
        return {};
    const auto Forward = battle::Forward(AimYaw);
    battle::UnitId Target;
    std::pair<bool, float> BestRank{true, 1.f};
    for (const auto& Candidate : World.units)
    {
        if (!Candidate.alive)
            continue;
        const auto Offset = Candidate.pose.position - Officer->pose.position;
        const float Distance = battle::Length(Offset);
        const bool bClawReach = ClawRange > 0.f && Distance <= ClawRange;
        if ((bDragonBreathOnly && bClawReach) || (!bClawReach && !bCanBreathe))
            continue;
        if (bReadyOnly && World.tick < (bClawReach ? Officer->ready_tick : Officer->ranged_ready_tick))
            continue;
        const float Horizontal = battle::ProjectileDistance(Officer->pose.position, Candidate.pose.position);
        const float Alignment = Horizontal > .001f ? battle::Dot(Offset, Forward) / Horizontal : 1.f;
        if (Alignment < .5f || battle::UnitTeam(World, Candidate) == 0)
            continue;
        const float Range = bClawReach ? ClawRange : battle::ProjectileRange(World, *Officer, Candidate.pose.position);
        const float Reach = bClawReach ? Distance : Horizontal;
        if (Range <= 0.f || Reach > Range)
            continue;
        // Ready claws take priority for a dragon's primary attack. Breath-only targeting already excludes them.
        const std::pair Rank{!bClawReach, 1.f - Alignment + .35f * Reach / Range};
        if (Rank >= BestRank ||
            !battle::command::HasLineOfSight(Officer->pose.position, Candidate.pose.position, World.scenario.obstacles))
            continue;
        Target = Candidate.id;
        BestRank = Rank;
    }
    return Target;
}
}

#undef LOCTEXT_NAMESPACE
