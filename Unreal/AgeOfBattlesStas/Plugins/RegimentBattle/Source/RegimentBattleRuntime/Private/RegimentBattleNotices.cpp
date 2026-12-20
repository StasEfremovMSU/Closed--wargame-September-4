#include "RegimentBattleNotices.h"

#include "battle/RegimentStandards.h"
#include <algorithm>

namespace
{
constexpr uint64 StrikeCooldownTicks = 100;
constexpr int32 MaxNotices = 24;

FText IndependentAttackerName(const battle::World& World, const battle::UnitState& Unit)
{
    if (World.command_state)
    {
        const auto Officer = std::ranges::find(World.officers, Unit.id, &battle::OfficerSpec::unit);
        if (Officer != World.officers.end())
        {
            const auto& Nodes = World.command_state->hierarchy.nodes;
            const auto Node = std::ranges::find(Nodes, Officer->id, &battle::command::CommandNode::commander);
            if (Node != Nodes.end() && !Node->name.empty())
            {
                const FText Name = FText::AsCultureInvariant(UTF8_TO_TCHAR(Node->name.c_str()));
                return Node->level == battle::command::Level::Army ? Name
                    : FText::Format(NSLOCTEXT("RegimentBattle", "NoticeGroupOfficer", "Командир · {0}"), Name);
            }
        }
    }
    if (!Unit.name.empty())
        return FText::AsCultureInvariant(UTF8_TO_TCHAR(Unit.name.c_str()));
    return FText::Format(NSLOCTEXT("RegimentBattle", "NoticeIndependentOfficer", "Офицер №{0}"), Unit.id.value);
}
}

FText RegimentName(const battle::RegimentState& Regiment)
{
    return Regiment.name.empty()
        ? FText::Format(NSLOCTEXT("RegimentBattle", "NumberedRegiment", "Полк {0}"), Regiment.id.value)
        : FText::AsCultureInvariant(UTF8_TO_TCHAR(Regiment.name.c_str()));
}

FText CompactFieldName(const FText& Name)
{
    const FString Full = Name.ToString();
    if (Full.StartsWith(TEXT("Командующий · ")))
        return NSLOCTEXT("RegimentBattle", "FieldGeneral", "Главком");
    const int32 Cut = Full.Find(TEXT(" · "), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
    // Default armies put a mounted suffix after the numbered name instead of a faction before it.
    FString Unit = Cut <= 0 ? Full : FChar::IsDigit(Full[Cut-1]) ? Full.Left(Cut) : Full.Mid(Cut + 3).TrimStartAndEnd();
    if (Unit.Len() > 19)
    {
        int32 Space;
        if (Unit.FindLastChar(TEXT(' '), Space))
        {
            const FString Number = Unit.Mid(Space + 1);
            if (Number.IsNumeric())
            {
                const FString Type = Unit.Left(Space);
                const int32 FirstSpace = Type.Find(TEXT(" "));
                if (FirstSpace > 0)
                {
                    const FString First = Type.Left(FirstSpace);
                    // E.g. French cuirassiers keep "cuirassiers", not just their nationality.
                    const bool Adjective = First.EndsWith(TEXT("ие")) || First.EndsWith(TEXT("ые")) ||
                        First.EndsWith(TEXT("ая")) || First.EndsWith(TEXT("ий")) || First.EndsWith(TEXT("ый"));
                    Unit = (Adjective ? Type.Mid(FirstSpace+1) : First) + TEXT(" ") + Number;
                    Unit = FText::FromString(Unit.Left(1)).ToUpper().ToString() + Unit.Mid(1);
                }
            }
        }
    }
    return Unit.IsEmpty() || Unit == Full ? Name : FText::AsCultureInvariant(MoveTemp(Unit));
}

void FRegimentBattleNotices::ObserveHit(const battle::World& World, const battle::BattleEvent& Hit,
    const battle::UnitState& Target, const FVector& Location)
{
    const bool bCharge = Hit.kind == battle::EventKind::CavalryImpact;
    if (Hit.projectile || Hit.amount <= 0.f || !Hit.regiment ||
        (!bCharge && (Hit.kind != battle::EventKind::DirectionalMeleeShock ||
                     Hit.aspect == battle::AttackAspect::Front)))
        return;

    const auto* Source = battle::FindUnit(World, Hit.source);
    const auto* Defender = battle::FindRegiment(World, Target.regiment);
    if (!Source || !Defender)
        return;
    const auto* Attacker = battle::FindRegiment(World, Source->regiment);
    const int32 AttackerTeam = Attacker ? Attacker->team : Source->independent_team;
    if (AttackerTeam == Defender->team)
        return;

    if (bCharge)
    {
        const FStrikeKey Pair{Attacker ? Attacker->id.value : Source->id.value, Defender->id.value,
            battle::AttackAspect::Front, !Attacker, true};
        if (const auto* Last = LastStrikes.Find(Pair); Last && Hit.tick - *Last < StrikeCooldownTicks)
            return;
        LastStrikes.Add(Pair, Hit.tick);
    }

    const auto Kind = bCharge ? ERegimentBattleNotice::Charge
        : Hit.aspect == battle::AttackAspect::Rear ? ERegimentBattleNotice::Rear : ERegimentBattleNotice::Flank;
    const FText AttackerName = Attacker ? RegimentName(*Attacker) : IndependentAttackerName(World, *Source);
    Add({Kind, Location, Hit.tick,
        {AttackerName, AttackerTeam}, {RegimentName(*Defender), Defender->team}, 0, 0, Hit.aspect});
}

void FRegimentBattleNotices::ObserveStaff(const battle::World& World, const battle::BattleEvent& Event,
    const battle::UnitState& Fallen, const FVector& Location)
{
    const auto Officer = std::ranges::find(World.officers, Fallen.id, &battle::OfficerSpec::unit);
    if (Officer == World.officers.end())
        return;
    const auto* Regiment = battle::FindRegiment(World, Fallen.regiment);
    FRegimentNoticeParticipant Command{Regiment ? RegimentName(*Regiment) : IndependentAttackerName(World, Fallen),
        battle::UnitTeam(World, Fallen)};
    if (Event.kind == battle::EventKind::Died)
    {
        if (Officer->role == 3 &&
            !std::ranges::binary_search(battle::RegimentStandards(World), Fallen.id, {}, &battle::RegimentStandardState::original_bearer))
            Add({ERegimentBattleNotice::StandardLost, Location, Event.tick, Command, {}});
        else if (Officer->role == 1 || Officer->role == 2)
        {
            OfficerLosses.Add(Fallen.id.value, {Event.tick, Command});
            Add({ERegimentBattleNotice::OfficerLost, Location, Event.tick, Command, {}, Fallen.id.value});
        }
        return;
    }
    const bool bHandover = Event.kind == battle::EventKind::OfficerSucceeded;
    if (!bHandover && Event.kind != battle::EventKind::CommandVacant)
        return;
    FCommandLoss Loss{Event.tick, Command};
    OfficerLosses.RemoveAndCopyValue(Fallen.id.value, Loss);
    Entries.RemoveAll([&](const auto& Entry)
    {
        return Entry.Kind == ERegimentBattleNotice::OfficerLost && Entry.FallenUnit == Fallen.id.value;
    });
    FRegimentNoticeParticipant NewOfficer;
    if (bHandover)
    {
        const auto* Replacement = battle::FindUnit(World, Event.source);
        if (!Replacement)
            return;
        NewOfficer.Name = FText::Format(NSLOCTEXT("RegimentBattle", "NoticeNewOfficerId", "Офицер №{0}"),
            FText::AsCultureInvariant(FString::Printf(TEXT("%llu"), static_cast<unsigned long long>(Replacement->id.value))));
        NewOfficer.Team = battle::UnitTeam(World, *Replacement);
    }
    Add({bHandover ? ERegimentBattleNotice::Handover : ERegimentBattleNotice::Vacant, Location,
        Event.tick, Loss.Command, NewOfficer, Fallen.id.value, Event.tick - FMath::Min(uint64(Event.tick), Loss.Tick)});
}

void FRegimentBattleNotices::ObserveStandard(const battle::World& World, const battle::BattleEvent& Event,
    const FVector& Location)
{
    const auto* Owner = battle::FindRegiment(World, Event.regiment);
    if (!Owner)
        return;
    const FRegimentNoticeParticipant Standard{RegimentName(*Owner), Owner->team};
    if (Event.kind == battle::EventKind::StandardDropped)
    {
        Add({ERegimentBattleNotice::StandardDropped, Location, Event.tick, Standard, {}});
        return;
    }
    if (Event.kind != battle::EventKind::StandardCaptured && Event.kind != battle::EventKind::StandardRecovered)
        return;
    const auto* Carrier = battle::FindUnit(World, Event.source);
    if (!Carrier)
        return;
    const auto* CarrierRegiment = battle::FindRegiment(World, Carrier->regiment);
    const auto Kind = Event.kind == battle::EventKind::StandardCaptured
        ? ERegimentBattleNotice::StandardCaptured : ERegimentBattleNotice::StandardRecovered;
    if (CarrierRegiment == Owner)
        Add({Kind, Location, Event.tick, Standard, {}});
    else
        Add({Kind, Location, Event.tick,
            {CarrierRegiment ? RegimentName(*CarrierRegiment) : IndependentAttackerName(World, *Carrier),
                battle::UnitTeam(World, *Carrier)}, Standard});
}

void FRegimentBattleNotices::ObserveRegiment(
    const battle::RegimentState& Regiment, uint64 Tick, const FVector& Location)
{
    if (Regiment.units.empty())
        return;

    auto& State = States.FindOrAdd(Regiment.id.value);
    const bool bMoved = State.LastPosition &&
        FVector::DistSquared2D(Location, State.LastPosition.GetValue()) > FMath::Square(.25);
    const bool bRetreating = !Regiment.panic &&
        (Regiment.ai_action == battle::OrderType::Withdraw || Regiment.ai_action == battle::OrderType::FallBack) &&
        (State.bRetreating || bMoved);
    const bool bRallying = Regiment.order && Regiment.order->type == battle::OrderType::Rally &&
        Regiment.order->status == battle::OrderStatus::Active;
    const auto AddForRegiment = [&](ERegimentBattleNotice Kind)
    {
        Add({Kind, Location, Tick, {RegimentName(Regiment), Regiment.team}, {}});
    };
    if (Regiment.panic && !State.bPanicking)
        AddForRegiment(ERegimentBattleNotice::Rout);
    else if (!Regiment.panic && State.bPanicking)
        AddForRegiment(ERegimentBattleNotice::Rallied);
    else if (bRetreating && !State.bRetreating)
        AddForRegiment(ERegimentBattleNotice::Retreat);
    if (bRallying && !State.bRallying)
        AddForRegiment(ERegimentBattleNotice::Rally);

    State.bRetreating = bRetreating;
    State.bPanicking = Regiment.panic;
    State.bRallying = bRallying;
    State.LastPosition = Location;
}

void FRegimentBattleNotices::ObserveSpell(FText Spell, int32 Team, uint64 Tick, const FVector& Location, bool bFlight)
{
    Add({bFlight ? ERegimentBattleNotice::SpellFlight : ERegimentBattleNotice::SpellCasting,
        Location, Tick, {MoveTemp(Spell), Team}, {}});
}

void FRegimentBattleNotices::Expire(uint64 Tick)
{
    Entries.RemoveAll([Tick](const auto& Notice)
    {
        return Tick - Notice.Tick >= LifetimeTicks;
    });
    for (auto It = LastStrikes.CreateIterator(); It; ++It)
        if (Tick - It.Value() >= StrikeCooldownTicks)
            It.RemoveCurrent();
}

void FRegimentBattleNotices::Add(FRegimentBattleNotice Notice)
{
    if (Entries.Num() == MaxNotices)
        Entries.RemoveAt(0, EAllowShrinking::No);
    Entries.Add(MoveTemp(Notice));
}
