#include "RegimentStaffOrders.h"

#include "RegimentBattleField.h"
#include "RegimentBattleNotices.h"
#include "RegimentBattlePlayback.h"

THIRD_PARTY_INCLUDES_START
#include "battle/command/FrontPlan.h"
#include "battle/command/Services.h"
#include "battle/command/Runtime.h"
#include "battle/Control.h"
#include "battle/DragonOrders.h"
#include "battle/Combat.h"
THIRD_PARTY_INCLUDES_END

#define LOCTEXT_NAMESPACE "RegimentStaffOrders"

namespace RegimentStaffOrders
{
namespace
{
namespace cmd = battle::command;
using O = ERegimentPlayerOrder;
using D = cmd::StaffDirective;

D Directive(O Order)
{
    switch (Order)
    {
    case O::GroupLine: return D::GroupLine;
    case O::GroupFocusFire: return D::GroupFocusFire;
    case O::GroupAssault: return D::GroupAssault;
    case O::GroupAssaultAdvance: return D::GroupAssaultAdvance;
    case O::GroupAssaultWait: return D::GroupAssaultWait;
    case O::GroupFlankLeft: return D::GroupFlankLeft;
    case O::GroupFlankRight: return D::GroupFlankRight;
    case O::GroupReserve: return D::GroupReserve;
    case O::GroupCommitReserve: return D::GroupCommitReserve;
    case O::GroupWithdraw: return D::GroupWithdraw;
    case O::GroupAttackNearest: return D::GroupAttackNearest;
    case O::GeneralAdvanceLine: return D::GeneralAdvanceLine;
    case O::GeneralDefend: return D::GeneralDefend;
    case O::GeneralMainAttack: return D::GeneralMainAttack;
    case O::GeneralReinforce: return D::GeneralReinforce;
    case O::GeneralWithdraw: return D::GeneralWithdraw;
    case O::GeneralAllAdvance: return D::GeneralAllAdvance;
    case O::CommandHold: case O::ArmyGroupHold: return D::HoldScope;
    case O::WingHold: return D::HoldWing;
    case O::CommandAttackNearest: case O::ArmyGroupAttackNearest: return D::AttackScope;
    case O::StaffRelease: return D::Release;
    case O::StaffRetry: return D::Retry;
    default: return D::None;
    }
}

FText NodeName(const battle::World& World, cmd::NodeId Id)
{
    const auto* Node = cmd::FindNode(World.command_state->hierarchy, Id);
    if (!Node)
        return FText::GetEmpty();
    if (!Node->name.empty())
        return FText::AsCultureInvariant(UTF8_TO_TCHAR(Node->name.c_str()));
    if (const auto* Regiment = battle::FindRegiment(World, Node->regiment); Regiment && !Regiment->name.empty())
        return FText::AsCultureInvariant(UTF8_TO_TCHAR(Regiment->name.c_str()));
    return Node->level == cmd::Level::Regiment
        ? FText::Format(LOCTEXT("RegimentName", "Полк {0}"), Id.value)
        : FText::Format(LOCTEXT("GroupName", "Группа {0}"), Id.value);
}

const cmd::NodeRuntime* Runtime(const cmd::CommandState& State, cmd::NodeId Node)
{
    const auto Found = std::ranges::find(State.nodes, Node, &cmd::NodeRuntime::node);
    return Found == State.nodes.end() ? nullptr : &*Found;
}

std::vector<battle::Command> Plan(const battle::World& World, O Order, battle::RegimentId Selected,
    std::optional<battle::Vec3> Point, battle::RegimentId Enemy, std::span<const battle::RegimentId> Excluded)
{
    // Both reserve ranking and frontage depend on the complete set of eligible groups.
    std::vector<cmd::NodeId> Unavailable;
    const bool bSingleGroup = Order == O::ArmyGroupHold || Order == O::ArmyGroupAttackNearest;
    if ((bSingleGroup || Order == O::GeneralReinforce || Order == O::GeneralAllAdvance) && World.command_state)
    {
        const auto& Nodes = World.command_state->hierarchy.nodes;
        const auto Leaf = std::ranges::find(Nodes, Selected, &cmd::CommandNode::regiment);
        if (bSingleGroup && (Leaf == Nodes.end() || !ArmyMember(World, Leaf->parent.value, Excluded)))
            return {};
        for (const auto& Node : Nodes)
            if (Node.level == cmd::Level::Group && (bSingleGroup ? Node.id != Leaf->parent :
                !ArmyMember(World, Node.id.value, Excluded)))
                Unavailable.push_back(Node.id);
    }
    return cmd::PlanStaffOrders(World, World.controlled, Directive(Order), Selected, Point, Enemy, Unavailable);
}

std::vector<battle::Command> Preview(const battle::World& World, O Order, battle::RegimentId Selected,
    std::optional<battle::Vec3> Point, battle::RegimentId Enemy, std::span<const battle::RegimentId> Excluded)
{
    if (!Enemy && RegimentOrderTarget(Order) == ERegimentOrderTarget::Enemy)
    {
        const auto* Officer = battle::FindUnit(World, World.controlled);
        if (!Officer)
            return {};
        const auto Team = battle::UnitTeam(World, *Officer);
        for (const auto& Regiment : World.regiments)
        {
            if (Regiment.team == Team || Regiment.units.empty() || Regiment.panic)
                continue;
            auto Packets = cmd::PlanStaffOrders(World, World.controlled, Directive(Order), Selected,
                Point.value_or(battle::Vec3{}), Regiment.id);
            if (!Packets.empty())
                return Packets;
        }
        return {};
    }
    return Plan(World, Order, Selected, Point.value_or(battle::Vec3{}), Enemy, Excluded);
}

bool HasProtectedReserve(const battle::World& World, const battle::Command& Packet,
    std::span<const battle::RegimentId> Excluded)
{
    if (Excluded.empty() || !World.command_state)
        return false;
    const auto Members = cmd::OwnedRegiments(World.command_state->hierarchy, Packet.command_task.recipient);
    return std::ranges::any_of(Members, [&](battle::RegimentId Id)
    {
        return std::ranges::find(Excluded, Id) != Excluded.end();
    });
}

FText RestrictedReserve()
{
    return LOCTEXT("RestrictedReserve", "Группа ждёт разрешения на ввод резерва");
}

FText DeliveryText(cmd::DeliveryStatus Status)
{
    switch (Status)
    {
    case cmd::DeliveryStatus::Queued: return LOCTEXT("AwaitCourier", "ожидает адъютанта");
    case cmd::DeliveryStatus::InTransit: return LOCTEXT("InTransit", "в пути");
    case cmd::DeliveryStatus::Delivered: return LOCTEXT("Received", "получен");
    case cmd::DeliveryStatus::Expired: return LOCTEXT("Expired", "истекло время доставки");
    case cmd::DeliveryStatus::Lost: return LOCTEXT("Lost", "посыльный потерян");
    case cmd::DeliveryStatus::RecipientUnavailable: return LOCTEXT("Unavailable", "нет связи или получатель выбыл");
    }
    return FText::GetEmpty();
}

FText RegimentExecution(const battle::World& World, const cmd::CommandTask& Task,
    cmd::DeliveryStatus Delivery, battle::RegimentId Selected)
{
    if (Delivery != cmd::DeliveryStatus::Delivered)
        return DeliveryText(Delivery);
    const auto& State = *World.command_state;
    const auto* Node = cmd::FindNode(State.hierarchy, Task.recipient);
    const auto* Regiment = Node ? battle::FindRegiment(World, Node->regiment) : nullptr;
    if (!Regiment || Regiment->units.empty())
        return LOCTEXT("RegimentLost", "полк выбыл");
    if (Regiment->panic)
        return LOCTEXT("RegimentRouting", "полк отступает в панике");
    const auto* Receiver = Runtime(State, Task.recipient);
    if (!Receiver)
        return DeliveryText(Delivery);
    const auto Received = std::ranges::find(Receiver->orders, Task.id, &cmd::CommandTask::id);
    if (Received == Receiver->orders.end())
        return DeliveryText(Delivery);
    if (Received->status == cmd::TaskStatus::Failed)
        return LOCTEXT("Failed", "задача не выполнена");
    if (Received->status == cmd::TaskStatus::Cancelled)
        return LOCTEXT("Cancelled", "заменён");
    if (Received->status == cmd::TaskStatus::Completed)
        return LOCTEXT("Complete", "выполнен");
    if (Regiment->following_officer || (Regiment->order && Regiment->order->player_direct &&
            (Regiment->order->status == battle::OrderStatus::Active ||
             Regiment->order->status == battle::OrderStatus::Completed)) ||
        (Task.staff_directive == D::RegimentFocus && Regiment->manual_fire_control))
        return LOCTEXT("Manual", "действует личный приказ");
    if (Task.staff_directive == D::RegimentFocus && Regiment->staff_fire_target)
    {
        if (Regiment->id != Selected)
            return LOCTEXT("FocusOrderActive", "цель огня назначена");
        switch (battle::AssessRegimentFireDirective(World, Regiment->id))
        {
        case battle::RegimentFireStatus::NoTarget: return LOCTEXT("FireTargetLost", "цель огня потеряна");
        case battle::RegimentFireStatus::NoAmmunition: return LOCTEXT("AmmunitionSpent", "боеприпасы израсходованы");
        case battle::RegimentFireStatus::Blocked: return LOCTEXT("FireBlocked", "нет чистой линии огня");
        case battle::RegimentFireStatus::OutOfRange: return LOCTEXT("FireOutOfRange", "цель вне дальности огня");
        case battle::RegimentFireStatus::ImpossibleShot: return LOCTEXT("FireImpossibleShot", "цель недостижима · шанс попадания 0%");
        case battle::RegimentFireStatus::OutsideArc: return LOCTEXT("FireOutsideArc", "цель вне сектора огня");
        case battle::RegimentFireStatus::TerrainObstruction: return LOCTEXT("FireTerrain", "местность перекрывает огонь");
        case battle::RegimentFireStatus::FriendlyObstruction: return LOCTEXT("FireFriendly", "свои перекрывают огонь");
        case battle::RegimentFireStatus::MeleeObstruction: return LOCTEXT("FireMelee", "рукопашная мешает открыть огонь");
        case battle::RegimentFireStatus::Ceased: return LOCTEXT("FireCeased", "огонь прекращён");
        case battle::RegimentFireStatus::Waiting: return LOCTEXT("FireWaiting", "готовится открыть огонь");
        default: return LOCTEXT("FocusAssigned", "держит назначенную цель под огнём");
        }
    }
    if (Receiver->memory.active_task != Task.id)
        return DeliveryText(Delivery);
    if (Receiver->memory.state == cmd::FsmState::Reserve || Receiver->memory.state == cmd::FsmState::Holding)
        return LOCTEXT("AtPost", "на позиции");
    if (Receiver->memory.state == cmd::FsmState::Attacking && Regiment->melee_engaged)
        return LOCTEXT("Engaged", "в бою");
    return LOCTEXT("Executing", "выполняется");
}
}

const cmd::CommandNode* PlayerArmy(const battle::World& World)
{
    if (!World.command_state || !World.controlled)
        return nullptr;
    const auto* Unit = battle::FindUnit(World, World.controlled);
    const auto Officer = std::ranges::find(World.officers, World.controlled, &battle::OfficerSpec::unit);
    if (!Unit || !Unit->alive || Officer == World.officers.end())
        return nullptr;
    const auto& Nodes = World.command_state->hierarchy.nodes;
    const auto Root = std::ranges::find_if(Nodes, [&](const auto& Node)
    {
        return Node.level == cmd::Level::Army && Node.commander == Officer->id &&
            Node.team == battle::UnitTeam(World, *Unit);
    });
    return Root == Nodes.end() ? nullptr : &*Root;
}

bool ArmyOwnsGroup(const cmd::CommandHierarchy& Hierarchy, const cmd::CommandNode& Army, const cmd::CommandNode& Group)
{
    if (Group.level != cmd::Level::Group || Group.team != Army.team)
        return false;
    const auto* Parent = cmd::FindNode(Hierarchy, Group.parent);
    return Parent && (Parent->id == Army.id || (Parent->level == cmd::Level::Part &&
        Parent->parent == Army.id && Parent->team == Army.team));
}

// Only the legacy staff planner needs a leaf. Resolve it from the live group at the point of use.
battle::RegimentId ArmyMember(const battle::World& World, uint64 GroupId, std::span<const battle::RegimentId> Excluded)
{
    const auto* Army = PlayerArmy(World);
    if (!Army || !GroupId)
        return {};
    const auto& Hierarchy = World.command_state->hierarchy;
    const auto* Group = cmd::FindNode(Hierarchy, {GroupId});
    if (!Group || !ArmyOwnsGroup(Hierarchy, *Army, *Group))
        return {};
    const auto Officer = std::ranges::find(World.officers, Group->commander, &battle::OfficerSpec::id);
    const auto* Commander = Officer == World.officers.end() ? nullptr : battle::FindUnit(World, Officer->unit);
    if (!Commander || !Commander->alive)
        return {};
    battle::RegimentId Member;
    for (const auto Child : Group->children)
    {
        const auto* Leaf = cmd::FindNode(Hierarchy, Child);
        if (!Leaf || Leaf->parent != Group->id || Leaf->team != Army->team || !Leaf->regiment)
            continue;
        if (std::ranges::find(Excluded, Leaf->regiment) != Excluded.end())
            return {};
        const auto* Regiment = battle::FindRegiment(World, Leaf->regiment);
        if (!Member && Regiment && Regiment->team == Army->team && !Regiment->panic && !Regiment->units.empty())
            Member = Regiment->id;
    }
    return Member;
}

static void FilterRecipients(const battle::World& World, O Order, battle::RegimentId Selected,
    std::span<const battle::RegimentId> Excluded, std::vector<battle::Command>& Packets)
{
    const bool bArmy = PlayerArmy(World) != nullptr;
    std::erase_if(Packets, [&](const auto& Packet)
    {
        if (!bArmy)
            return HasProtectedReserve(World, Packet, Excluded);
        const auto Group = Packet.command_task.recipient;
        if (!ArmyMember(World, Group.value, Excluded))
            return true;
        // The planner can fall back to another group's lost message if this one has no history.
        if (Order == O::StaffRetry)
        {
            const auto& Nodes = World.command_state->hierarchy.nodes;
            const auto Leaf = std::ranges::find(Nodes, Selected, &cmd::CommandNode::regiment);
            if (Leaf == Nodes.end() || Leaf->parent != Group)
                return true;
            if (Packet.command_task.staff_directive == D::GeneralReinforce)
            {
                const auto& Hierarchy = World.command_state->hierarchy;
                const auto* Target = cmd::FindNode(Hierarchy, Packet.command_task.intent.target_command);
                const auto* Reserve = Target ? battle::FindRegiment(World, Target->regiment) : nullptr;
                return !Reserve || Target->parent != Group || Reserve->units.empty() || Reserve->panic;
            }
        }
        return false;
    });
}

FText NoReserveAvailable()
{
    return LOCTEXT("NoReserveAvailable", "Нет доступного резерва");
}

bool IsStaffOrder(O Order)
{
    return Directive(Order) != D::None;
}

FOrderLink DescribeLink(const battle::World& World, uint64 Group)
{
    if (!World.command_state || !World.controlled || !Group)
        return {};
    const auto& Hierarchy = World.command_state->hierarchy;
    const auto* Target = cmd::FindNode(Hierarchy, {Group});
    if (!Target || (Target->level != cmd::Level::Group && Target->level != cmd::Level::Part))
        return {};
    const auto* Army = PlayerArmy(World);
    if (Army && cmd::UsesStaffCourier(World, Army->id, Target->id))
        return {LOCTEXT("CourierRoute", "Приказ везёт адъютант. Командир группы подаёт сигнал полкам."),
            LOCTEXT("CourierHelp", "Выберите группу и приказ. Если все адъютанты заняты, приказ ждёт отправки в штабе."), false};
    if (!World.scenario.rules.local_player_signals)
        return {Army ? LOCTEXT("ArmySignal", "Штаб передаёт сигнал группам, группы — полкам.")
            : LOCTEXT("GroupSignal", "Полки группы получают приказ по сигналу без ограничения дальности."), {}, false};

    // StaffSignalReady checks one reachable regiment for the army-to-group leg,
    // then checks each recipient independently for a group officer.
    TArray<FText> Rows;
    int32 Ready = 0;
    float Radius = 0.f;
    FNumberFormattingOptions Metres;
    Metres.SetMaximumFractionalDigits(1);
    for (const auto Id : cmd::OwnedRegiments(Hierarchy, Target->id))
    {
        const auto* Regiment = battle::FindRegiment(World, Id);
        if (!Regiment || Regiment->units.empty())
            continue;
        const auto Signal = battle::AssessLocalSignal(World, World.controlled, Id);
        if (!Signal.receiver)
        {
            Rows.Add(FText::Format(LOCTEXT("NoSignalReceiver", "{0} · нет связи"), RegimentName(*Regiment)));
            continue;
        }
        const bool bInRange = Signal.status == battle::LocalSignalStatus::Ready;
        Ready += bInRange ? 1 : 0;
        Radius = Signal.range_m;
        Rows.Add(FText::Format(bInRange ? LOCTEXT("InSignalRange", "{0} · {1} м · в радиусе")
            : LOCTEXT("OutOfSignalRange", "{0} · {1} м · вне радиуса"),
            RegimentName(*Regiment), FText::AsNumber(Signal.distance_m, &Metres)));
    }
    if (Rows.IsEmpty() || Radius <= 0.f)
        return {LOCTEXT("NoSignalUnits", "Нет связи с полками группы. Подойдите к строю."), FText::Join(FText::FromString(TEXT("\n")), Rows), true};
    const auto Caption = Army
        ? FText::Format(Ready ? LOCTEXT("ArmyHasSignal", "Группа в радиусе сигнала · {0} м")
            : LOCTEXT("ArmyNeedsSignal", "Приблизьтесь к любому полку группы на {0} м"), FText::AsNumber(Radius, &Metres))
        : FText::Format(LOCTEXT("GroupHasSignal", "Сигнал · {0} м   |   В радиусе {1} из {2}"),
            FText::AsNumber(Radius, &Metres), Ready, Rows.Num());
    return {Caption, FText::Join(FText::FromString(TEXT("\n")), Rows), Army ? !Ready : Ready < Rows.Num()};
}

const battle::command::CommandNode* TacticalScope(const battle::World& World)
{
    using namespace battle::command;
    const auto* Unit = battle::FindUnit(World, World.controlled);
    if (!World.command_state || !Unit || !Unit->alive || Unit->control != battle::ControlMode::PlayerControlled)
        return nullptr;
    const auto Officer = std::ranges::find(World.officers, Unit->id, &battle::OfficerSpec::unit);
    if (Officer == World.officers.end() || (Officer->role != 1 && Officer->role != 2))
        return nullptr;
    const CommandNode* Scope = nullptr;
    for (const auto& Node : World.command_state->hierarchy.nodes)
        if (Node.commander == Officer->id && Node.level != Level::Regiment &&
            Node.team == battle::UnitTeam(World, *Unit) &&
            (!Scope || std::pair(Node.level, Node.id) < std::pair(Scope->level, Scope->id)))
            Scope = &Node;
    return Scope;
}

FText Action(D Directive)
{
    switch (Directive)
    {
    case D::GroupLine: return LOCTEXT("StaffGroupLine", "Занять рубеж");
    case D::GroupFocusFire: case D::RegimentFocus: return LOCTEXT("StaffFocusFire", "Сосредоточить огонь");
    case D::GroupAssault: case D::GroupAssaultAdvance: case D::GroupAssaultWait: case D::RegimentAssault:
        return LOCTEXT("StaffAssault", "Штурмовать");
    case D::GroupFlankLeft: return LOCTEXT("StaffFlankLeft", "Обойти слева");
    case D::GroupFlankRight: return LOCTEXT("StaffFlankRight", "Обойти справа");
    case D::GroupReserve: case D::RegimentReserve: return LOCTEXT("StaffReserve", "Оставаться в резерве");
    case D::GroupCommitReserve: return LOCTEXT("StaffCommitReserve", "Ввести резерв");
    case D::GroupWithdraw: case D::GeneralWithdraw: return LOCTEXT("StaffWithdraw", "Отойти на рубеж");
    case D::GroupAttackNearest: case D::AttackScope: return LOCTEXT("StaffAttackNearest", "Атаковать ближайшего");
    case D::GeneralAdvanceLine: case D::GeneralAllAdvance: case D::RegimentAdvanceLine:
        return LOCTEXT("StaffAdvanceLine", "Выдвинуться на рубеж");
    case D::DrawnFront: return LOCTEXT("StaffDrawnFront", "План фронта");
    case D::RegimentFront: return LOCTEXT("StaffRegimentFront", "Участок фронта");
    case D::GeneralDefend: return LOCTEXT("StaffDefend", "Защищать участок");
    case D::GeneralMainAttack: return LOCTEXT("StaffMainAttack", "Нанести главный удар");
    case D::GeneralReinforce: return LOCTEXT("StaffReinforce", "Усилить участок резервом");
    case D::HoldScope: case D::HoldWing: case D::RegimentHoldPost:
        return LOCTEXT("StaffHold", "Удерживать позиции");
    case D::Release: case D::RegimentRelease: return LOCTEXT("StaffRelease", "Взять инициативу");
    default: return FText::GetEmpty();
    }
}

FText TacticalFrontRejection(const battle::command::FrontPlan& Plan)
{
    if (Plan.reason.find("placement") != std::string::npos)
        return LOCTEXT("TacticalPlacementRejected", "Полк не помещается на назначенном отрезке. Перетащите его на свободную часть рубежа.");
    if (Plan.reason.find("reserve") != std::string::npos)
        return LOCTEXT("TacticalReserveRejected", "Проверьте состав резерва и доступность района сбора.");
    if (Plan.reason.find("available") != std::string::npos)
        return LOCTEXT("TacticalNoRegiments", "В этом подчинении нет доступных полков.");
    return LOCTEXT("TacticalFrontRejected", "Рубеж недоступен. Проверьте длину отрезков, пересечения и препятствия.");
}

std::vector<battle::RegimentId> PreviewRecipients(const battle::World& World, O Order, battle::RegimentId Selected,
    std::span<const battle::RegimentId> Excluded, std::optional<battle::Vec3> Point)
{
    std::vector<battle::RegimentId> Result;
    auto Packets = Preview(World, Order, Selected, Point, {}, Excluded);
    FilterRecipients(World, Order, Selected, Excluded, Packets);
    for (const auto& Packet : Packets)
    {
        const auto& Task = Packet.command_task;
        const auto& State = *World.command_state;
        if (Task.staff_directive == D::GroupReserve || Task.staff_directive == D::GroupCommitReserve ||
            Task.staff_directive == D::GeneralReinforce)
        {
            const auto Node = Task.intent.target_command;
            if (const auto* Leaf = cmd::FindNode(State.hierarchy, Node))
                Result.push_back(Leaf->regiment);
            continue;
        }
        auto Members = cmd::OwnedRegiments(State.hierarchy, Task.recipient);
        Result.insert(Result.end(), Members.begin(), Members.end());
    }
    return Result;
}

FBox2D OccupiedOrderTarget(const battle::World& World, const battle::RegimentState& Regiment)
{
    const auto Forward = battle::Forward(Regiment.pose.yaw);
    const auto Right = battle::Right(Regiment.pose.yaw);
    FBox2D Bounds(ForceInit);
    for (const auto Id : Regiment.units)
        if (const auto* Unit = battle::FindUnit(World, Id); Unit && Unit->alive && !Unit->skirmisher)
        {
            const auto Offset = Unit->pose.position - Regiment.pose.position;
            Bounds += FVector2D(battle::Dot(Offset, Forward), battle::Dot(Offset, Right));
        }
    return Bounds.bIsValid ? Bounds.ExpandBy(.6) : Bounds;
}

FMainAttackTarget PointedMainAttack(const battle::World& World, battle::RegimentId Selected,
    battle::Vec3 Point, double CursorMargin, std::span<const battle::RegimentId> Excluded)
{
    const auto* Officer = battle::FindUnit(World, World.controlled);
    if (!Officer || !battle::Finite(Point))
        return {};
    const auto Team = battle::UnitTeam(World, *Officer);
    FMainAttackTarget Best;
    std::pair<double, battle::RegimentId> BestScore;
    for (const auto& Regiment : World.regiments)
    {
        if (Regiment.team == Team || Regiment.panic)
            continue;
        const auto Bounds = OccupiedOrderTarget(World, Regiment);
        const auto Offset = Point - Regiment.pose.position;
        const FVector2D Local(battle::Dot(Offset, battle::Forward(Regiment.pose.yaw)),
            battle::Dot(Offset, battle::Right(Regiment.pose.yaw)));
        if (!Bounds.bIsValid || !Bounds.ExpandBy(CursorMargin).IsInsideOrOn(Local))
            continue;
        const auto Score = std::pair(FVector2D::DistSquared(Local, Bounds.GetCenter()), Regiment.id);
        if (Best.Regiment && Score >= BestScore)
            continue;
        const auto Packets = cmd::PlanStaffOrders(World, Officer->id, D::GeneralMainAttack, Selected, {}, Regiment.id);
        if (Packets.empty())
            continue;
        Best = {Regiment.id, HasProtectedReserve(World, Packets.front(), Excluded) ? RestrictedReserve() : FText::GetEmpty()};
        BestScore = Score;
    }
    return Best;
}

FText Describe(const battle::World& World, O Order, battle::RegimentId Selected,
    std::optional<battle::Vec3> Point, battle::RegimentId Enemy, std::span<const battle::RegimentId> Excluded)
{
    auto Packets = Preview(World, Order, Selected, Point, Enemy, Excluded);
    FilterRecipients(World, Order, Selected, Excluded, Packets);
    if (Packets.empty())
        return LOCTEXT("NoPreview", "Нет доступного получателя");
    TArray<FText> Groups;
    for (const auto& Packet : Packets)
        Groups.Add(NodeName(World, Packet.command_task.recipient));
    const auto& Task = Packets.front().command_task;
    const auto& State = *World.command_state;
    if (Task.staff_directive == D::GeneralMainAttack)
        if (const auto* Target = battle::FindRegiment(World, Enemy))
            return FText::Format(LOCTEXT("MainAttackPreview", "Получатель · {0}\nЦель · {1}"),
                Groups[0], RegimentName(*Target));
    if (Task.staff_directive == D::GroupReserve || Task.staff_directive == D::GroupCommitReserve ||
        Task.staff_directive == D::GeneralReinforce)
    {
        if (Task.staff_directive == D::GeneralReinforce)
            return FText::Format(LOCTEXT("ReserveGroup", "Резерв · {0}"), Groups[0]);
        const auto Reserve = Task.intent.target_command;
        return Reserve ? FText::Format(LOCTEXT("SelectedReserve", "Резерв — {0}"), NodeName(World, Reserve)) :
            LOCTEXT("NoReserve", "Сначала назначьте полк в резерв");
    }
    if (Task.staff_directive == D::GroupAssault || Task.staff_directive == D::GroupAssaultAdvance ||
        Task.staff_directive == D::GroupAssaultWait || Task.staff_directive == D::GroupFlankLeft ||
        Task.staff_directive == D::GroupFlankRight)
    {
        const auto Lead = Task.intent.target_command;
        std::vector<const cmd::CommandNode*> Others;
        for (const auto& Node : State.hierarchy.nodes)
            if (Node.parent == Task.recipient && Node.id != Lead && Node.regiment)
                if (const auto* Regiment = battle::FindRegiment(World, Node.regiment);
                    Regiment && !Regiment->units.empty() && !Regiment->panic)
                    Others.push_back(&Node);
        const auto Goal = Task.intent.objective_position;
        const auto Situation = cmd::BuildSituation(World, State.hierarchy, Task.recipient, World.tick);
        const auto Center = Situation.value ? Situation.value->own.pose.position : Goal;
        const auto Axis = battle::Right(std::atan2(Goal.y - Center.y, Goal.x - Center.x));
        const bool bFlank = Task.staff_directive == D::GroupFlankLeft || Task.staff_directive == D::GroupFlankRight;
        std::ranges::sort(Others, [&](const auto* A, const auto* B)
        {
            const auto Score = [&](const auto* Node)
            {
                const auto Pos = battle::FindRegiment(World, Node->regiment)->pose.position;
                return std::pair(bFlank ? battle::Dot(Pos - Center, Axis) :
                    battle::Distance(Pos, Goal), Node->id);
            };
            return Score(A) < Score(B);
        });
        if (Others.empty())
            return FText::Format(LOCTEXT("LeadOnly", "Ведущий полк — {0}"), NodeName(World, Lead));
        if (Task.staff_directive == D::GroupAssaultAdvance)
            return FText::Format(LOCTEXT("AdvanceSupport", "{0} — удар · {1} — выдвижение рядом"),
                NodeName(World, Lead), NodeName(World, Others.front()->id));
        if (Task.staff_directive == D::GroupAssaultWait)
            return FText::Format(LOCTEXT("WaitSupport", "{0} — удар · {1} — ожидание в резерве"),
                NodeName(World, Lead), NodeName(World, Others.front()->id));
        const auto& Support = *battle::FindRegiment(World, Others.front()->regiment);
        const bool bRanged = std::ranges::any_of(Support.units, [&](battle::UnitId Id)
        {
            const auto* Unit = battle::FindUnit(World, Id);
            return Unit && Unit->alive && (Unit->archer || Unit->ranged_attack);
        });
        return FText::Format(bRanged ? LOCTEXT("LeadFire", "{0} — удар · {1} — огневое прикрытие") :
            LOCTEXT("LeadSupport", "{0} — удар · {1} — поддержка на соседнем участке"),
            NodeName(World, Lead), NodeName(World, Others.front()->id));
    }
    return FText::Join(LOCTEXT("RecipientSeparator", ", "), Groups);
}

static FText DescribeDispatch(const battle::World& World, const cmd::CommandTask& Task,
    const cmd::MessageEnvelope& Envelope, battle::RegimentId Selected)
{
    const auto& State = *World.command_state;
    const auto Name = NodeName(World, Task.recipient);
    if (Envelope.status != cmd::DeliveryStatus::Delivered)
        return FText::Format(LOCTEXT("DispatchState", "{0} · приказ {1}"), Name, DeliveryText(Envelope.status));

    TMap<uint64, const cmd::MessageEnvelope*> Recipients;
    for (const auto& Message : State.communications.messages)
        if (const auto* Child = std::get_if<cmd::CommandTask>(&Message.payload); Child && Child->parent_task == Task.id)
            Recipients.Add(Child->recipient.value, &Message);
    TArray<FText> Details;
    const auto* Group = cmd::FindNode(State.hierarchy, Task.recipient);
    const bool bArmy = PlayerArmy(World) != nullptr;
    if (Group && !bArmy)
        for (const auto Child : Group->children)
            if (const auto* const* Receipt = Recipients.Find(Child.value))
            {
                const auto& Subtask = std::get<cmd::CommandTask>((*Receipt)->payload);
                Details.Add(FText::Format(LOCTEXT("UnitReceipt", "{0} · {1}"),
                    NodeName(World, Child), RegimentExecution(World, Subtask, (*Receipt)->status, Selected)));
            }
    auto Summary = DeliveryText(Envelope.status);
    if (const auto* Recipient = Runtime(State, Task.recipient))
    {
        const auto Received = std::ranges::find(Recipient->orders, Task.id, &cmd::CommandTask::id);
        if (Received != Recipient->orders.end())
        {
            if (Received->status == cmd::TaskStatus::Failed)
                Summary = bArmy ? LOCTEXT("ArmyExecutionFailed", "сорван")
                    : Details.IsEmpty() ? LOCTEXT("NoExecution", "нет полка, способного выполнить приказ")
                    : LOCTEXT("PartialFailure", "не все полки выполнили приказ");
            else if (Received->status == cmd::TaskStatus::Completed)
                Summary = LOCTEXT("StaffComplete", "выполнен");
            else if (Received->status == cmd::TaskStatus::Cancelled)
                Summary = LOCTEXT("StaffCancelled", "заменён");
        }
    }
    if (Details.IsEmpty())
        return FText::Format(LOCTEXT("GroupReceipt", "{0} · приказ {1}"), Name, Summary);
    return FText::Format(LOCTEXT("DetailedReceipt", "{0} · приказ {1}\n{2}"), Name, Summary,
        FText::Join(FText::FromString(TEXT("\n")), Details));
}

static FText MainAttackPrepared(const battle::World& World, const cmd::CommandTask& Task)
{
    const auto* Target = battle::FindRegiment(World, Task.intent.target_regiment);
    return FText::Format(LOCTEXT("MainAttackPrepared", "Главный удар подготовлен · {0}\nЦель · {1}"),
        NodeName(World, Task.recipient), Target ? RegimentName(*Target) : FText::GetEmpty());
}

FText Latest(const battle::World& World, battle::RegimentId Selected,
    std::span<const battle::CommandEnvelope> Pending)
{
    if (!World.command_state || !World.controlled)
        return FText::GetEmpty();
    const auto Officer = std::ranges::find(World.officers, World.controlled, &battle::OfficerSpec::unit);
    if (Officer == World.officers.end())
        return FText::GetEmpty();
    for (auto It = Pending.rbegin(); It != Pending.rend(); ++It)
    {
        const auto& Command = It->command;
        if (Command.kind == battle::CommandKind::IssueCommandTask && Command.unit == World.controlled)
        {
            if (Command.command_task.staff_directive == D::GeneralMainAttack)
                return MainAttackPrepared(World, Command.command_task);
            if (Command.command_task.staff_directive != D::None)
            {
                const auto& Task = Command.command_task;
                if (PlayerArmy(World))
                {
                    TArray<FText> Recipients;
                    for (auto Packet = It; Packet != Pending.rend(); ++Packet)
                    {
                        const auto& Previous = Packet->command;
                        if (Previous.kind != battle::CommandKind::IssueCommandTask ||
                            Previous.unit != World.controlled || Previous.command_task.staff_directive != Task.staff_directive)
                            break;
                        Recipients.Add(NodeName(World, Previous.command_task.recipient));
                    }
                    return FText::Format(LOCTEXT("ArmyStaffPending", "{0} · ожидает отправки\n{1}"),
                        Action(Task.staff_directive), FText::Join(LOCTEXT("RecipientSeparator", ", "), Recipients));
                }
                return FText::Format(LOCTEXT("StaffPending", "{0} · ожидает отправки"), Action(Task.staff_directive));
            }
            break;
        }
    }
    const auto& State = *World.command_state;
    const auto Leaf = std::ranges::find(State.hierarchy.nodes, Selected, &cmd::CommandNode::regiment);
    const auto SelectedGroup = Leaf == State.hierarchy.nodes.end() ? cmd::NodeId{} : Leaf->parent;
    const cmd::MessageEnvelope* Last = nullptr;
    const cmd::MessageEnvelope* LastSelected = nullptr;
    for (const auto& Message : State.communications.messages)
    {
        const auto* Task = std::get_if<cmd::CommandTask>(&Message.payload);
        if (!Task || Task->parent_task || Task->author != Officer->id || Task->staff_directive == D::None)
            continue;
        if (!Last || Last->id < Message.id)
            Last = &Message;
        if (SelectedGroup == Task->recipient && (!LastSelected || LastSelected->id < Message.id))
            LastSelected = &Message;
    }
    if (!Last)
        return FText::GetEmpty();
    const auto& MostRecent = std::get<cmd::CommandTask>(Last->payload);
    if (MostRecent.staff_directive == D::GeneralMainAttack)
    {
        const auto* Target = battle::FindRegiment(World, MostRecent.intent.target_regiment);
        const auto Dispatch = DescribeDispatch(World, MostRecent, *Last, Selected);
        return Target ? FText::Format(LOCTEXT("MainAttackReceipt", "Главный удар по полку «{0}»\n{1}"),
            RegimentName(*Target), Dispatch) : Dispatch;
    }
    if (MostRecent.staff_directive == D::GeneralAllAdvance || MostRecent.staff_directive == D::HoldScope ||
        MostRecent.staff_directive == D::HoldWing || MostRecent.staff_directive == D::AttackScope)
    {
        TArray<FText> Receipts;
        for (const auto& Message : State.communications.messages)
            if (const auto* Task = std::get_if<cmd::CommandTask>(&Message.payload);
                Task && Task->author == Officer->id && Task->staff_directive == MostRecent.staff_directive &&
                Task->created_tick == MostRecent.created_tick)
                Receipts.Add(PlayerArmy(World) || Task->recipient == SelectedGroup ? DescribeDispatch(World, *Task, Message, Selected) :
                    FText::Format(LOCTEXT("GroupAdvanceReceipt", "{0} · {1}"), NodeName(World, Task->recipient),
                        DeliveryText(Message.status)));
        return FText::Format(LOCTEXT("ScopeReceipt", "{0}\n{1}"), Action(MostRecent.staff_directive),
            FText::Join(FText::FromString(TEXT("\n")), Receipts));
    }
    if (LastSelected && !PlayerArmy(World) && MostRecent.staff_directive != D::GeneralReinforce &&
        MostRecent.staff_directive != D::DrawnFront)
        Last = LastSelected;
    const auto& Dispatch = std::get<cmd::CommandTask>(Last->payload);
    return FText::Format(LOCTEXT("ScopeReceipt", "{0}\n{1}"), Action(Dispatch.staff_directive),
        DescribeDispatch(World, Dispatch, *Last, Selected));
}

static std::vector<battle::Command> PlanDragonOrders(const battle::World& World,
    const battle::NavigationService& Navigation, O Order, std::span<const battle::RegimentId> Excluded)
{
    if (Order != O::CommandHold && Order != O::CommandAttackNearest)
        return {};
    const auto* Army = PlayerArmy(World);
    if (!Army)
        return {};

    std::vector<battle::RegimentId> Dragons;
    for (const auto& Regiment : World.regiments)
        if (!Regiment.panic && std::ranges::find(Excluded, Regiment.id) == Excluded.end() &&
            battle::CanCommandUnassignedDragon(World, World.controlled, Regiment.id))
            Dragons.push_back(Regiment.id);
    if (Dragons.empty())
        return {};

    if (Order == O::CommandAttackNearest)
    {
        std::vector<battle::RegimentId> OtherRegiments;
        for (const auto& Regiment : World.regiments)
            if (std::ranges::find(Dragons, Regiment.id) == Dragons.end())
                OtherRegiments.push_back(Regiment.id);
        auto Plan = cmd::PlanScopedAttacks(World, Navigation, World.controlled, OtherRegiments);
        std::erase_if(Plan, [](const auto& Command) { return Command.kind != battle::CommandKind::IssueOrder; });
        return Plan;
    }

    std::vector<battle::Command> Plan;
    for (const auto Id : Dragons)
    {
        if (World.scenario.rules.local_player_signals &&
            battle::AssessLocalSignal(World, World.controlled, Id).status != battle::LocalSignalStatus::Ready)
            continue;
        const auto* Regiment = battle::FindRegiment(World, Id);
        auto& Command = Plan.emplace_back();
        Command.kind = battle::CommandKind::IssueOrder;
        Command.unit = World.controlled;
        Command.regiment = Id;
        Command.order = {
            .issuer = Army->commander,
            .recipient = Id,
            .type = battle::OrderType::Hold,
            .priority = battle::PlayerOrderPriority,
            .point = Regiment->pose.position,
            .created_tick = World.tick,
            .delivery_tick = World.tick + FRegimentBattlePlayback::StepsPerSecond
        };
    }
    return Plan;
}

FText Queue(const battle::World& World, const battle::NavigationService& Navigation, O Order, battle::RegimentId Selected,
    std::optional<battle::Vec3> Point, battle::RegimentId Enemy,
    std::vector<battle::CommandEnvelope>& Pending, uint64& Sequence, std::span<const battle::RegimentId> Excluded)
{
    auto Packets = Plan(World, Order, Selected, Point, Enemy, Excluded);
    const auto Before = Packets.size();
    const bool bProtected = std::ranges::any_of(Packets, [&](const auto& Packet)
        { return HasProtectedReserve(World, Packet, Excluded); });
    FilterRecipients(World, Order, Selected, Excluded, Packets);
    const auto DragonOrders = PlanDragonOrders(World, Navigation, Order, Excluded);
    for (const auto& Packet : DragonOrders)
        Pending.push_back({World.tick, Sequence++, Packet});
    const auto DragonNotice = FText::Format(LOCTEXT("DragonOrdersPrepared", "Приказ подготовлен · драконов {0}"),
        FText::AsNumber(DragonOrders.size()));
    if (Packets.empty() && !DragonOrders.empty())
        return DragonNotice;
    if (Packets.empty() && Before && bProtected)
        return RestrictedReserve();
    if (Packets.empty())
    {
        switch (Order)
        {
        case O::StaffRetry: return LOCTEXT("NoFailedDispatch", "У получателя нет приказа для повторной отправки");
        case O::GeneralReinforce: return NoReserveAvailable();
        default: return LOCTEXT("CannotDispatch", "Проверьте получателя и цель приказа");
        }
    }
    for (auto& Packet : Packets)
    {
        // The simulation's rejection event names the regiment from the envelope.
        if (Packet.command_task.staff_directive == D::GeneralMainAttack)
            Packet.regiment = Packet.command_task.intent.target_regiment;
        Pending.push_back({World.tick, Sequence++, Packet});
    }
    if (Order == O::GeneralMainAttack)
        return MainAttackPrepared(World, Packets.front().command_task);
    const auto& Task = Packets.front().command_task;
    const auto DispatchNotice = Packets.size() == 1
        ? FText::Format(LOCTEXT("DispatchPrepared", "{0} · {1}\nПриказ подготовлен"), NodeName(World, Task.recipient), Action(Task.staff_directive))
        : FText::Format(LOCTEXT("ScopePrepared", "{0} · групп {1}\nПриказ подготовлен"), Action(Task.staff_directive), int32(Packets.size()));
    if (!DragonOrders.empty())
        return FText::Format(LOCTEXT("DispatchWithDragons", "{0}\n{1}"), DispatchNotice, DragonNotice);
    return DispatchNotice;
}
}

#undef LOCTEXT_NAMESPACE
