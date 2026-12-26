#include "RegimentTacticalPresentation.h"

#include "RegimentUiText.h"

#define LOCTEXT_NAMESPACE "RegimentTacticalPresentation"

namespace RegimentTacticalPresentation
{
using namespace battle::command;

namespace
{
const CommandNode* FindNode(const CommandState& State, NodeId Id)
{
    const auto Result = std::ranges::find(State.hierarchy.nodes, Id, &CommandNode::id);
    return Result == State.hierarchy.nodes.end() ? nullptr : &*Result;
}

const NodeRuntime* FindRuntime(const CommandState& State, NodeId Id)
{
    const auto Result = std::ranges::find(State.nodes, Id, &NodeRuntime::node);
    return Result == State.nodes.end() ? nullptr : &*Result;
}

bool InScope(const CommandState& State, const CommandNode& Recipient, NodeId Scope)
{
    for (const CommandNode* Node = &Recipient; Node; Node = FindNode(State, Node->parent))
        if (Node->id == Scope)
            return true;
    return false;
}

bool WaitingForPassage(const battle::World& World, const battle::RegimentState& Regiment)
{
    const auto& Lane = Regiment.march_lane;
    return std::ranges::any_of(World.gate_jams, [&](const auto& Jam)
        { return Jam.waiting == Regiment.id && Jam.marked_tick && !Jam.cleared_tick; }) ||
        (Regiment.order && Lane && Lane->order == Regiment.order->id && Lane->detour.empty() &&
            !Regiment.melee_engaged && Lane->stalled_seconds >= battle::MarchLane::StallSeconds);
}

EPhase PersonalPhase(const battle::World& World, const battle::RegimentState* Regiment)
{
    if (!Regiment)
        return EPhase::None;
    const auto& Current = Regiment->order;
    const auto& Personal = Regiment->personal_order;
    if (std::ranges::any_of(World.pending_orders, [&](const auto& Pending)
        { return Pending.recipient == Regiment->id && Pending.player_revision &&
            (!Current || Pending.player_revision > Current->player_revision); }))
        return EPhase::Sent;
    if (Personal)
    {
        if (Personal->end == battle::PersonalOrderEnd::Completed)
            return EPhase::Complete;
        if (Personal->end == battle::PersonalOrderEnd::Unreachable)
            return EPhase::Help;
        if (Personal->end != battle::PersonalOrderEnd::None)
            return EPhase::Interrupted;
        if (!Personal->order && Regiment->following_officer)
            return EPhase::Executing;
    }
    if (!Current || !Current->player_revision)
        return EPhase::None;
    switch (Current->status)
    {
    case battle::OrderStatus::Pending: return EPhase::Sent;
    case battle::OrderStatus::Completed: return EPhase::Complete;
    case battle::OrderStatus::Failed: return EPhase::Help;
    case battle::OrderStatus::Cancelled: return EPhase::Interrupted;
    case battle::OrderStatus::Active:
        return Regiment->panic ? EPhase::Help :
            WaitingForPassage(World, *Regiment) ? EPhase::Passage : EPhase::Executing;
    }
    return EPhase::None;
}
}

NodeId ControlledNode(const battle::World& World)
{
    if (!World.scenario.rules.tactical_command || !World.command_state || !World.controlled)
        return {};
    const auto Officer = std::ranges::find(World.officers, World.controlled, &battle::OfficerSpec::unit);
    if (Officer == World.officers.end())
        return {};
    const auto& Nodes = World.command_state->hierarchy.nodes;
    const auto Commander = std::ranges::find_if(Nodes, [&](const auto& Node)
    { return Node.team == 0 && Node.commander == Officer->id; });
    return Commander == Nodes.end() ? NodeId{} : Commander->id;
}

EPhase Phase(const battle::World& World, NodeId RecipientId)
{
    if (!World.scenario.rules.tactical_command || !World.command_state)
        return EPhase::None;
    const auto& State = *World.command_state;
    const auto* Recipient = FindNode(State, RecipientId);
    const auto Scope = ControlledNode(World);
    if (!Recipient || Recipient->team != 0 || (World.controlled && (!Scope || !InScope(State, *Recipient, Scope))))
        return EPhase::None;
    const auto* Runtime = FindRuntime(State, RecipientId);
    if (!Runtime)
        return EPhase::None;

    const auto* Regiment = Recipient->regiment ? battle::FindRegiment(World, Recipient->regiment) : nullptr;
    if (Scope == RecipientId && Regiment)
        if (const auto Local = PersonalPhase(World, Regiment); Local != EPhase::None)
            return Local;

    const CommandTask* Latest = nullptr;
    const MessageEnvelope* Dispatch = nullptr;
    const auto IsNewer = [&](const CommandTask& Task)
    {
        return Task.player_revision && (!Latest || Task.player_revision > Latest->player_revision ||
            (Task.player_revision == Latest->player_revision && Task.id > Latest->id));
    };
    for (const auto& Task : Runtime->orders)
        if (IsNewer(Task))
            Latest = &Task;
    for (const auto& Message : State.communications.messages)
        if (Message.recipient == RecipientId)
            if (const auto* Task = std::get_if<CommandTask>(&Message.payload); Task && IsNewer(*Task))
            {
                Latest = Task;
                Dispatch = &Message;
            }
    if (!Latest)
        return EPhase::None;
    if (Dispatch)
    {
        switch (Dispatch->status)
        {
        case DeliveryStatus::Queued:
        case DeliveryStatus::InTransit: return EPhase::Sent;
        case DeliveryStatus::Delivered: return EPhase::Received;
        default: return EPhase::Interrupted;
        }
    }

    const bool bActive = Runtime->memory.active_task == Latest->id;
    const auto Status = bActive ? Runtime->memory.task_status : Latest->status;
    if (Status == TaskStatus::Completed ||
        (bActive && Regiment && Regiment->order && Regiment->order->id == Runtime->last_order_id &&
            Regiment->order->status == battle::OrderStatus::Completed))
        return EPhase::Complete;
    if (Status == TaskStatus::Cancelled)
        return EPhase::Interrupted;
    const auto* Observer = FindRuntime(State, Scope ? Scope : Recipient->parent);
    if (Status == TaskStatus::Failed || (Observer && std::ranges::any_of(Observer->reports, [&](const auto& Report)
        { return Report.sender == RecipientId && Report.about_task == Latest->id &&
            (Report.kind == ReportKind::NeedSupport || Report.kind == ReportKind::CannotExecute); })))
        return EPhase::Help;
    if (bActive && Status == TaskStatus::Active)
    {
        if (Regiment && WaitingForPassage(World, *Regiment))
            return EPhase::Passage;
        if (!Regiment || (Regiment->order && Regiment->order->id == Runtime->last_order_id))
            return EPhase::Executing;
    }
    return EPhase::Received;
}

FText Caption(EPhase Phase)
{
    using RegimentUiText::ForLanguage;
    switch (Phase)
    {
    case EPhase::Sent: return ForLanguage(LOCTEXT("Sent", "Отправлено"), LOCTEXT("SentEn", "Sent"));
    case EPhase::Received: return ForLanguage(LOCTEXT("Received", "Получено"), LOCTEXT("ReceivedEn", "Received"));
    case EPhase::Executing: return ForLanguage(LOCTEXT("Executing", "Выполняется"), LOCTEXT("ExecutingEn", "In progress"));
    case EPhase::Passage: return ForLanguage(LOCTEXT("Passage", "Ждёт прохода · путь занят"), LOCTEXT("PassageEn", "Waiting at passage · route occupied"));
    case EPhase::Help: return ForLanguage(LOCTEXT("Help", "Нужна помощь"), LOCTEXT("HelpEn", "Needs help"));
    case EPhase::Complete: return ForLanguage(LOCTEXT("Complete", "Выполнено"), LOCTEXT("CompleteEn", "Complete"));
    case EPhase::Interrupted: return ForLanguage(LOCTEXT("Interrupted", "Приказ прерван"), LOCTEXT("InterruptedEn", "Order interrupted"));
    default: return FText::GetEmpty();
    }
}

FText Describe(const battle::World& World, NodeId Recipient)
{
    return Caption(Phase(World, Recipient));
}
}

#undef LOCTEXT_NAMESPACE
